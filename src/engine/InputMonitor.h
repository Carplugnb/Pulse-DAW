#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <atomic>
#include <vector>

namespace pd
{

namespace te = tracktion;

/** 입력 모니터링의 다리: 입력 장치(마이크·오디오 인터페이스)에서 들어온 소리를 재생 엔진 쪽 스레드로 넘긴다.

    입력과 재생은 따로 여는 두 장치라서 시계가 조금씩 다르고 표본화 주파수가 다를 수도 있다.
    - 입력 스레드는 고리 버퍼에 넣기만 한다 (push).
    - 재생 스레드는 필요한 만큼 꺼내며 주파수를 맞춘다 (pull, 직선 보간). 버퍼에 쌓인 양이 목표보다 많으면
      아주 조금 빠르게(최대 0.5%), 적으면 느리게 읽어서 두 시계의 차이를 흡수한다.
    - 바닥나면 다시 목표만큼 찰 때까지 조용히 기다리고, 너무 많이 밀리면(멈칫한 뒤) 목표까지 건너뛴다.
    지연은 대략 (입력 블록 + 출력 블록 + 여유) 만큼이다. */
class InputMonitorBus final : public juce::AudioIODeviceCallback
{
public:
    static InputMonitorBus& shared()
    {
        static InputMonitorBus bus;
        return bus;
    }

    /** 지금 입력을 받아 내보낼 플러그인 (EditItemID 의 raw 값, 0 = 없음). 다른 사본들은 조용히 있는다. */
    void setActive (juce::uint64 pluginId) { active_ = pluginId; }
    juce::uint64 activeId() const { return active_.load(); }

    /** 쌓인 것을 버리고 처음부터 (장치를 새로 열 때, 모니터를 다시 켤 때). 실제로 비우는 일은 재생 스레드가 다음 pull 에서 한다. */
    void reset()
    {
        resetRequested_ = true;
        peak_ = 0.0f;
    }

    //==========================================================================
    // 입력 쪽
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override
    {
        if (device != nullptr)
            inputRate_ = device->getCurrentSampleRate();
        reset();
    }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* input, int numInputs, float* const* output, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOutputs; ++c)
            if (output[c] != nullptr)
                juce::FloatVectorOperations::clear (output[c], numSamples);
        if (numInputs > 0 && input[0] != nullptr)
            push (input[0], numInputs > 1 && input[1] != nullptr ? input[1] : input[0], numSamples, inputRate_.load());
    }

    /** 입력을 넣는다 (입력 스레드, 시험에서는 직접). 자리가 없으면 그 블록은 버린다. */
    void push (const float* left, const float* right, int numSamples, double sampleRate)
    {
        if (active_.load() == 0 || numSamples <= 0)
            return;
        inputRate_ = sampleRate;
        pushBlock_ = numSamples;

        float p = peak_.load();
        const auto range = juce::FloatVectorOperations::findMinAndMax (left, numSamples);
        peak_ = juce::jmin (1.0f, juce::jmax (p, -range.getStart(), range.getEnd()));

        if (fifo_.getFreeSpace() < numSamples)
            return;
        const auto scope = fifo_.write (numSamples);
        if (scope.blockSize1 > 0)
        {
            juce::FloatVectorOperations::copy (left_.data() + scope.startIndex1, left, scope.blockSize1);
            juce::FloatVectorOperations::copy (right_.data() + scope.startIndex1, right, scope.blockSize1);
        }
        if (scope.blockSize2 > 0)
        {
            juce::FloatVectorOperations::copy (left_.data() + scope.startIndex2, left + scope.blockSize1, scope.blockSize2);
            juce::FloatVectorOperations::copy (right_.data() + scope.startIndex2, right + scope.blockSize1, scope.blockSize2);
        }
    }

    //==========================================================================
    // 재생 쪽
    /** 입력을 꺼내 left/right 에 더한다 (right 는 없어도 된다). 재생 스레드에서만. */
    void pull (float* left, float* right, int numSamples, double outputRate)
    {
        const auto inRate = inputRate_.load();
        if (left == nullptr || numSamples <= 0 || inRate <= 0.0 || outputRate <= 0.0)
            return;

        if (resetRequested_.exchange (false))
        {
            discard (fifo_.getNumReady());
            primed_ = false;
            phase_ = 0.0;
            prevL_ = prevR_ = curL_ = curR_ = 0.0f;
            error_ = 0.0;
            margin_ = 64;
            underruns_ = 0;
        }

        const auto baseRatio = inRate / outputRate;
        // 목표로 쌓아 둘 양: 입력 한 블록 + 출력 한 블록(입력 표본 수로) + 여유.
        // 여유는 작게 시작해서 바닥날 때마다 늘린다 (입력이 몰아서 들어오는 기기에서는 저절로 넉넉해진다)
        const auto target = pushBlock_.load() + (int) std::ceil (numSamples * baseRatio) + margin_;

        if (! primed_)
        {
            if (fifo_.getNumReady() < target)
                return; // 아직 모으는 중: 조용히
            primed_ = true;
        }

        // 너무 많이 밀렸으면 (화면이 멈칫한 뒤 등) 목표까지 건너뛴다: 지연이 쌓인 채로 남지 않게
        if (const auto ready = fifo_.getNumReady(); ready > target * 4)
            discard (ready - target);

        int done = 0;
        while (done < numSamples)
        {
            const auto chunk = juce::jmin (numSamples - done, maxChunk);
            const auto ready = fifo_.getNumReady();
            // 쌓인 양은 블록마다 톱니처럼 오르내린다. 그대로 따라가면 음높이가 블록 주기로 떨리므로 1초쯤에 걸쳐 고르게 편다
            const auto error = juce::jlimit (-1.0, 1.0, (double) (ready - target) / (double) juce::jmax (1, target));
            error_ += (error - error_) * (1.0 - std::exp (-(double) chunk / outputRate));
            const auto ratio = baseRatio * (1.0 + 0.005 * error_);

            // 이번 조각에 필요한 입력 표본 수: 아래 보간 루프와 똑같은 계산으로 미리 센다 (하나라도 어긋나면 소리가 튄다)
            int needed = 0;
            {
                auto p = phase_;
                for (int i = 0; i < chunk; ++i)
                {
                    while (p >= 1.0)
                    {
                        ++needed;
                        p -= 1.0;
                    }
                    p += ratio;
                }
            }
            if (needed > ready || needed > (int) scratchL_.size())
            {
                // 바닥났다: 남은 구간은 조용히 두고 다시 모은다. 다음부터는 여유를 더 둔다
                primed_ = false;
                prevL_ = prevR_ = curL_ = curR_ = 0.0f;
                phase_ = 0.0;
                error_ = 0.0;
                margin_ = juce::jmin (8192, margin_ * 2 + 64);
                ++underruns_;
                return;
            }
            read (needed);

            int used = 0;
            for (int i = 0; i < chunk; ++i)
            {
                while (phase_ >= 1.0)
                {
                    prevL_ = curL_;
                    prevR_ = curR_;
                    curL_ = scratchL_[(size_t) used];
                    curR_ = scratchR_[(size_t) used];
                    ++used;
                    phase_ -= 1.0;
                }
                const auto a = (float) phase_;
                left[done + i] += prevL_ + (curL_ - prevL_) * a;
                if (right != nullptr)
                    right[done + i] += prevR_ + (curR_ - prevR_) * a;
                phase_ += ratio;
            }
            jassert (used == needed);
            done += chunk;
        }
    }

    /** 최근 입력 크기 0..1 (읽으면 조금씩 내려간다). */
    float level()
    {
        const auto p = peak_.load();
        peak_ = p * 0.85f;
        return p;
    }

    int numReady() const { return fifo_.getNumReady(); }
    /** 켠 뒤로 입력이 바닥난 횟수 (진단용). */
    int underruns() const { return underruns_.load(); }

private:
    static constexpr int capacity = 1 << 15, maxChunk = 1024;

    InputMonitorBus() : left_ ((size_t) capacity), right_ ((size_t) capacity), scratchL_ ((size_t) maxChunk * 8), scratchR_ ((size_t) maxChunk * 8) {}

    void read (int count)
    {
        const auto scope = fifo_.read (count);
        if (scope.blockSize1 > 0)
        {
            juce::FloatVectorOperations::copy (scratchL_.data(), left_.data() + scope.startIndex1, scope.blockSize1);
            juce::FloatVectorOperations::copy (scratchR_.data(), right_.data() + scope.startIndex1, scope.blockSize1);
        }
        if (scope.blockSize2 > 0)
        {
            juce::FloatVectorOperations::copy (scratchL_.data() + scope.blockSize1, left_.data() + scope.startIndex2, scope.blockSize2);
            juce::FloatVectorOperations::copy (scratchR_.data() + scope.blockSize1, right_.data() + scope.startIndex2, scope.blockSize2);
        }
    }

    void discard (int count)
    {
        while (count > 0)
        {
            const auto n = juce::jmin (count, (int) scratchL_.size());
            const auto scope = fifo_.read (n);
            const auto got = scope.blockSize1 + scope.blockSize2;
            if (got <= 0)
                break;
            count -= got;
        }
    }

    juce::AbstractFifo fifo_ { capacity };
    std::vector<float> left_, right_, scratchL_, scratchR_;
    std::atomic<double> inputRate_ { 48000.0 };
    std::atomic<int> pushBlock_ { 256 };
    std::atomic<juce::uint64> active_ { 0 };
    std::atomic<float> peak_ { 0.0f };
    std::atomic<bool> resetRequested_ { false };
    // 재생 스레드만 쓰는 값
    bool primed_ = false;
    double phase_ = 0.0, error_ = 0.0;
    int margin_ = 64;
    std::atomic<int> underruns_ { 0 };
    float prevL_ = 0.0f, prevR_ = 0.0f, curL_ = 0.0f, curR_ = 0.0f;
};

//==============================================================================
/** 트랙 맨 앞에 끼워 넣는 내부 플러그인: 모니터 버스의 입력을 그 트랙 신호에 더한다.
    그 뒤의 이펙트(앰프·리버브 등)와 볼륨·팬을 그대로 거친다. 오프라인 렌더(내보내기·얼리기)에서는 아무것도 하지 않는다. */
class InputMonitorPlugin final : public te::Plugin
{
public:
    explicit InputMonitorPlugin (te::PluginCreationInfo info) : te::Plugin (info) {}
    ~InputMonitorPlugin() override { notifyListenersOfDeletion(); }

    static const char* getPluginName() { return "Input Monitor"; }
    static constexpr const char* xmlTypeName = "pulseInputMonitor";

    juce::String getName() const override { return getPluginName(); }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return getPluginName(); }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }

    // 클립이 없는 트랙도 이 플러그인이 소리를 만들어 내므로 그래프에 넣어야 한다
    bool producesAudioWhenNoAudioInput() override { return true; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    bool canBeAddedToMaster() override { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override { sampleRate_ = info.sampleRate; }
    void deinitialise() override {}

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        if (fc.destBuffer == nullptr || fc.isRendering || fc.bufferNumSamples <= 0)
            return;
        auto& bus = InputMonitorBus::shared();
        if (bus.activeId() != itemID.getRawID())
            return;
        auto& buffer = *fc.destBuffer;
        bus.pull (buffer.getWritePointer (0, fc.bufferStartSample),
                  buffer.getNumChannels() > 1 ? buffer.getWritePointer (1, fc.bufferStartSample) : nullptr,
                  fc.bufferNumSamples, sampleRate_);
    }

private:
    double sampleRate_ = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InputMonitorPlugin)
};

} // namespace pd
