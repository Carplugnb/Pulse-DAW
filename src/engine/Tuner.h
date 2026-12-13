#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <atomic>
#include <cmath>
#include <vector>

namespace pd
{

/** 튜너: 마이크·오디오 인터페이스 입력의 음높이를 잰다.
    오디오 스레드는 최근 입력을 고리 버퍼에 담기만 하고, 분석은 화면 쪽 타이머가 부를 때 한다 (YIN 방식).
    재생 장치와는 따로 입력 전용 장치를 연다 (녹음과 같은 방식). */
class Tuner final : public juce::AudioIODeviceCallback
{
public:
    struct Reading
    {
        bool valid = false;
        double hz = 0.0;
        int midiNote = 0;      // 가장 가까운 음
        double cents = 0.0;    // 그 음에서 벗어난 정도 (-50..+50)
        float level = 0.0f;    // 0..1
    };

    ~Tuner() override { stop(); }

    /** 입력 장치를 연다. 실패하면 이유를 돌려준다 (빈 문자열 = 성공). 마이크 권한은 부르는 쪽이 먼저 받는다. */
    juce::String start()
    {
        stop();
        device_ = std::make_unique<juce::AudioDeviceManager>();
        auto error = device_->initialise (1, 0, nullptr, true);
        if (error.isEmpty() && device_->getCurrentAudioDevice() == nullptr)
            error = "no input device";
        if (error.isNotEmpty())
        {
            device_.reset();
            return error;
        }
        device_->addAudioCallback (this);
        return {};
    }

    void stop()
    {
        if (device_ != nullptr)
        {
            device_->removeAudioCallback (this);
            device_->closeAudioDevice();
            device_.reset();
        }
    }

    bool running() const { return device_ != nullptr; }

    /** 기준 음 (A4). */
    void setReferenceHz (double hz) { reference_ = juce::jlimit (400.0, 480.0, hz); }
    double referenceHz() const { return reference_; }

    /** 가장 최근 입력으로 음높이를 잰다 (화면 타이머에서 부른다). */
    Reading read()
    {
        Reading r;
        const auto rate = sampleRate_.load();
        if (rate <= 0.0)
            return r;

        // 고리 버퍼에서 최근 window 개를 꺼낸다
        scratch_.resize ((size_t) window);
        const auto end = writePos_.load();
        float peak = 0.0f;
        for (int i = 0; i < window; ++i)
        {
            const auto v = ring_[(size_t) ((end - window + i + ringSize * 2) % ringSize)];
            scratch_[(size_t) i] = v;
            peak = juce::jmax (peak, std::abs (v));
        }
        r.level = juce::jmin (1.0f, peak);
        if (peak < 0.01f)
            return r; // 너무 작으면 재지 않는다

        const auto hz = detect (scratch_.data(), window, rate);
        if (hz <= 0.0)
            return r;

        const auto note = 69.0 + 12.0 * std::log2 (hz / reference_);
        r.valid = true;
        r.hz = hz;
        r.midiNote = (int) std::lround (note);
        r.cents = (note - (double) r.midiNote) * 100.0;
        return r;
    }

    /** 시험용: 장치 없이 입력을 넣는다. */
    void feed (const float* samples, int numSamples, double sampleRate)
    {
        sampleRate_ = sampleRate;
        push (samples, numSamples);
    }

    static juce::String noteName (int midiNote)
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return juce::String (names[((midiNote % 12) + 12) % 12]) + juce::String (midiNote / 12 - 2); // 60 = C3 (앱의 다른 곳과 같은 표기)
    }

    //==========================================================================
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override { sampleRate_ = d != nullptr ? d->getCurrentSampleRate() : 44100.0; }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const* input, int numInputs, float* const* output, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOutputs; ++c)
            if (output[c] != nullptr)
                juce::FloatVectorOperations::clear (output[c], numSamples);
        if (numInputs > 0 && input[0] != nullptr)
            push (input[0], numSamples);
    }

private:
    static constexpr int ringSize = 1 << 14, window = 4096;

    void push (const float* samples, int n)
    {
        auto pos = writePos_.load();
        for (int i = 0; i < n; ++i)
        {
            ring_[(size_t) pos] = samples[i];
            pos = (pos + 1) % ringSize;
        }
        writePos_ = pos;
    }

    /** YIN: 누적 평균으로 정규화한 차이 함수의 첫 골짜기. 27Hz(A0)~2kHz. 못 찾으면 0. */
    static double detect (const float* x, int n, double rate)
    {
        const auto minLag = juce::jmax (2, (int) (rate / 2000.0));
        const auto maxLag = juce::jmin (n / 2 - 1, (int) (rate / 27.0));
        if (maxLag <= minLag)
            return 0.0;

        std::vector<double> d ((size_t) maxLag + 1, 0.0);
        const auto span = n - maxLag;
        for (int lag = 1; lag <= maxLag; ++lag)
        {
            double sum = 0.0;
            for (int i = 0; i < span; ++i)
            {
                const auto diff = (double) x[i] - (double) x[i + lag];
                sum += diff * diff;
            }
            d[(size_t) lag] = sum;
        }
        // 누적 평균 정규화
        double running = 0.0;
        d[0] = 1.0;
        for (int lag = 1; lag <= maxLag; ++lag)
        {
            running += d[(size_t) lag];
            d[(size_t) lag] = running > 0.0 ? d[(size_t) lag] * (double) lag / running : 1.0;
        }
        // 문턱 아래로 처음 내려간 뒤의 골짜기
        int best = -1;
        for (int lag = minLag; lag < maxLag; ++lag)
            if (d[(size_t) lag] < 0.12)
            {
                while (lag + 1 < maxLag && d[(size_t) lag + 1] < d[(size_t) lag])
                    ++lag;
                best = lag;
                break;
            }
        if (best < 0)
            return 0.0;

        // 포물선 보간으로 표본 사이 자리까지
        const auto a = d[(size_t) best - 1], b = d[(size_t) best], c = d[(size_t) best + 1];
        const auto denom = a - 2.0 * b + c;
        const auto shift = std::abs (denom) > 1.0e-12 ? 0.5 * (a - c) / denom : 0.0;
        return rate / ((double) best + shift);
    }

    std::unique_ptr<juce::AudioDeviceManager> device_;
    std::array<float, (size_t) ringSize> ring_ {};
    std::atomic<int> writePos_ { 0 };
    std::atomic<double> sampleRate_ { 0.0 };
    std::vector<float> scratch_;
    double reference_ = 440.0;
};

} // namespace pd
