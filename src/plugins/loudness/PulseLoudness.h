#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "../../ui/Theme.h"
#include <array>
#include <atomic>
#include <cmath>

namespace pd::loudness
{

/** Pulse Loudness: 라우드니스 미터 (ITU-R BS.1770-4 · EBU R128 · EBU Tech 3342 를 보고 새로 짰다).
    소리는 그대로 지나가고, 순간(M, 400 ms) · 짧은(S, 3 s) · 통합(I, 게이트) 라우드니스, 라우드니스 범위(LRA),
    트루 피크(4배 오버샘플)를 잰다. 마스터나 버스 끝에 걸어 두고 본다. */
class PulseLoudnessProcessor final : public juce::AudioProcessor
{
public:
    static constexpr float silence = -200.0f;
    static constexpr int historySize = 600; // 100 ms 마다 하나, 1분

    PulseLoudnessProcessor()
        : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                 .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        addParameter (target_ = new juce::AudioParameterChoice ({ "target", 1 }, "Target",
                                                                juce::StringArray { "-14 LUFS", "-16 LUFS", "-23 LUFS" }, 0));
        clearAll();
    }

    const juce::String getName() const override { return "Pulse Loudness"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto out = l.getMainOutputChannelSet();
        return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono()) && l.getMainInputChannelSet() == out;
    }

    void prepareToPlay (double sampleRate, int blockSize) override
    {
        rate_ = sampleRate;
        makeKWeighting (sampleRate);
        subBlockLength_ = juce::jmax (1, juce::roundToInt (sampleRate / 10.0));
        oversampling_ = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, false, false);
        oversampling_->initProcessing ((size_t) juce::jmax (1, blockSize));
        scratch_.setSize (2, juce::jmax (1, blockSize));
        clearAll();
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        if (resetRequested_.exchange (false))
            clearAll();
        const auto n = buffer.getNumSamples();
        const auto channels = juce::jmin (2, buffer.getNumChannels());
        if (n == 0 || channels == 0)
            return;

        // 트루 피크: 4배로 올려 본 가장 큰 값
        if (oversampling_ != nullptr && n <= scratch_.getNumSamples())
        {
            for (int ch = 0; ch < 2; ++ch)
                scratch_.copyFrom (ch, 0, buffer, juce::jmin (ch, channels - 1), 0, n);
            juce::dsp::AudioBlock<float> block (scratch_.getArrayOfWritePointers(), 2, (size_t) n);
            auto up = oversampling_->processSamplesUp (block);
            float peak = 0.0f;
            for (size_t ch = 0; ch < up.getNumChannels(); ++ch)
            {
                const auto range = juce::FloatVectorOperations::findMinAndMax (up.getChannelPointer (ch), (int) up.getNumSamples());
                peak = juce::jmax (peak, std::abs (range.getStart()), std::abs (range.getEnd()));
            }
            truePeak_ = juce::jmax (truePeak_, peak);
            truePeakDb_.store (truePeak_ > 0.0f ? juce::Decibels::gainToDecibels (truePeak_) : silence);
        }

        // K-가중 → 100 ms 조각마다 평균 제곱
        for (int i = 0; i < n; ++i)
        {
            double sum = 0.0;
            for (int ch = 0; ch < channels; ++ch)
            {
                const auto y = filter (ch, buffer.getSample (ch, i));
                sum += y * y;
            }
            if (channels == 1)
                sum *= 2.0; // 모노는 두 귀에 같이 들리는 것으로 (스테레오와 같은 눈금)
            subSum_ += sum;
            if (++subCount_ >= subBlockLength_)
                finishSubBlock();
        }
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("PulseLoudness");
        xml.setAttribute ("target", target_->getIndex());
        copyXmlToBinary (xml, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName ("PulseLoudness"))
            *target_ = juce::jlimit (0, 2, xml->getIntAttribute ("target", 0));
    }

    // ---- 읽기 (아무 스레드) ----
    float momentary() const { return momentary_.load(); }
    float shortTerm() const { return shortTerm_.load(); }
    float integrated() const { return integrated_.load(); }
    float loudnessRange() const { return lra_.load(); }
    float truePeakDb() const { return truePeakDb_.load(); }
    float targetLufs() const { static const float t[] = { -14.0f, -16.0f, -23.0f }; return t[target_->getIndex()]; }
    juce::AudioParameterChoice& targetParameter() { return *target_; }
    /** 지난 S 값 (오래된 것부터), 없으면 silence */
    float history (int i) const { return history_[(size_t) ((historyWrite_.load() + i) % historySize)].load(); }
    /** 통합 · 범위 · 피크를 처음부터 다시 잰다 (다음 블록에서) */
    void requestReset() { resetRequested_ = true; }

private:
    static constexpr int bins = 1000;           // -70 .. +30 LUFS, 0.1 LU 칸
    static constexpr float histLow = -70.0f, binWidth = 0.1f;

    static float toLufs (double meanSquare) { return meanSquare > 0.0 ? (float) (-0.691 + 10.0 * std::log10 (meanSquare)) : silence; }
    static int binOf (float lufs) { return juce::jlimit (0, bins - 1, (int) std::floor ((lufs - histLow) / binWidth)); }

    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    void makeKWeighting (double fs)
    {
        // BS.1770 의 두 단 (고역 셸프 + 고역 통과) 을 표본 빠르기에 맞춰 다시 계산
        {
            const double f0 = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196;
            const auto k = std::tan (juce::MathConstants<double>::pi * f0 / fs);
            const auto vh = std::pow (10.0, g / 20.0), vb = std::pow (vh, 0.4996667741545416);
            const auto a0 = 1.0 + k / q + k * k;
            shelf_ = { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                       2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
        }
        {
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const auto k = std::tan (juce::MathConstants<double>::pi * f0 / fs);
            const auto a0 = 1.0 + k / q + k * k;
            highpass_ = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
        }
    }
    double filter (int ch, float x)
    {
        auto& s = state_[(size_t) ch];
        // 직접형 II (전치)
        const auto y1 = shelf_.b0 * x + s[0];
        s[0] = shelf_.b1 * x - shelf_.a1 * y1 + s[1];
        s[1] = shelf_.b2 * x - shelf_.a2 * y1;
        const auto y2 = highpass_.b0 * y1 + s[2];
        s[2] = highpass_.b1 * y1 - highpass_.a1 * y2 + s[3];
        s[3] = highpass_.b2 * y1 - highpass_.a2 * y2;
        return y2;
    }

    void finishSubBlock()
    {
        subBlocks_[(size_t) (subWrite_ % 30)] = subSum_ / (double) subCount_;
        ++subWrite_;
        subSum_ = 0.0;
        subCount_ = 0;

        const auto meanOf = [this] (int count)
        {
            double e = 0.0;
            for (int k = 0; k < count; ++k)
                e += subBlocks_[(size_t) ((subWrite_ - 1 - k) % 30)];
            return e / count;
        };
        if (subWrite_ >= 4)
        {
            const auto m = meanOf (4);
            const auto lufs = toLufs (m);
            momentary_ = lufs;
            if (lufs > histLow) // 절대 게이트 -70
            {
                const auto b = binOf (lufs);
                ++blockCount_[(size_t) b];
                blockEnergy_[(size_t) b] += m;
            }
            integrated_ = gatedIntegrated();
        }
        if (subWrite_ >= 30)
        {
            const auto lufs = toLufs (meanOf (30));
            shortTerm_ = lufs;
            if (lufs > histLow)
            {
                ++stCount_[(size_t) binOf (lufs)];
                stEnergy_ += std::pow (10.0, (lufs + 0.691) / 10.0);
                ++stTotal_;
            }
            lra_ = range();
            history_[(size_t) (historyWrite_.load() % historySize)] = lufs;
            historyWrite_ = (historyWrite_.load() + 1) % historySize;
        }
    }

    float gatedIntegrated() const
    {
        double energy = 0.0;
        long count = 0;
        for (int b = 0; b < bins; ++b)
        {
            energy += blockEnergy_[(size_t) b];
            count += blockCount_[(size_t) b];
        }
        if (count == 0)
            return silence;
        const auto gate = toLufs (energy / (double) count) - 10.0f; // 상대 게이트 -10 LU
        energy = 0.0;
        count = 0;
        for (int b = binOf (gate); b < bins; ++b)
        {
            if (histLow + (float) b * binWidth + binWidth * 0.5f < gate)
                continue;
            energy += blockEnergy_[(size_t) b];
            count += blockCount_[(size_t) b];
        }
        return count > 0 ? toLufs (energy / (double) count) : silence;
    }

    float range() const
    {
        if (stTotal_ < 2)
            return 0.0f;
        const auto gate = toLufs (stEnergy_ / (double) stTotal_) - 20.0f; // 상대 게이트 -20 LU
        long total = 0;
        const auto first = binOf (gate);
        for (int b = first; b < bins; ++b)
            total += stCount_[(size_t) b];
        if (total < 2)
            return 0.0f;
        const auto percentile = [&] (double p)
        {
            const auto want = (long) std::ceil (p * (double) total);
            long seen = 0;
            for (int b = first; b < bins; ++b)
                if ((seen += stCount_[(size_t) b]) >= want)
                    return histLow + ((float) b + 0.5f) * binWidth;
            return histLow + (float) bins * binWidth;
        };
        return juce::jmax (0.0f, percentile (0.95) - percentile (0.10));
    }

    void clearAll()
    {
        for (auto& s : state_)
            s.fill (0.0);
        subBlocks_.fill (0.0);
        subWrite_ = 0;
        subSum_ = 0.0;
        subCount_ = 0;
        blockCount_.fill (0);
        blockEnergy_.fill (0.0);
        stCount_.fill (0);
        stEnergy_ = 0.0;
        stTotal_ = 0;
        truePeak_ = 0.0f;
        momentary_ = shortTerm_ = integrated_ = truePeakDb_ = silence;
        lra_ = 0.0f;
        for (auto& h : history_)
            h = silence;
        if (oversampling_ != nullptr)
            oversampling_->reset();
    }

    juce::AudioParameterChoice* target_ = nullptr;
    double rate_ = 48000.0;
    Biquad shelf_, highpass_;
    std::array<std::array<double, 4>, 2> state_ {};
    int subBlockLength_ = 4800, subCount_ = 0;
    long subWrite_ = 0;
    double subSum_ = 0.0;
    std::array<double, 30> subBlocks_ {};
    std::array<long, bins> blockCount_ {}, stCount_ {};
    std::array<double, bins> blockEnergy_ {};
    double stEnergy_ = 0.0;
    long stTotal_ = 0;
    float truePeak_ = 0.0f;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling_;
    juce::AudioBuffer<float> scratch_;
    std::atomic<float> momentary_ { silence }, shortTerm_ { silence }, integrated_ { silence }, lra_ { 0.0f }, truePeakDb_ { silence };
    std::array<std::atomic<float>, historySize> history_;
    std::atomic<int> historyWrite_ { 0 };
    std::atomic<bool> resetRequested_ { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseLoudnessProcessor)
};

//==============================================================================
/** 화면: 큰 숫자 셋 (M · S · I), 범위 · 트루 피크, 목표까지 남은 양, 지난 1분 S 그래프. */
class PulseLoudnessEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PulseLoudnessEditor (PulseLoudnessProcessor& p) : juce::AudioProcessorEditor (p), proc_ (p)
    {
        addAndMakeVisible (target_);
        target_.addItemList (proc_.targetParameter().choices, 1);
        target_.setSelectedItemIndex (proc_.targetParameter().getIndex(), juce::dontSendNotification);
        target_.onChange = [this] { proc_.targetParameter() = target_.getSelectedItemIndex(); repaint(); };
        addAndMakeVisible (reset_);
        reset_.onClick = [this] { proc_.requestReset(); };
        setResizable (true, false);
        setSize (520, 300);
        startTimerHz (10);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surfaceLow);
        auto r = getLocalBounds().reduced (theme::space::l);
        r.removeFromTop (target_.getHeight() + theme::space::m);

        // 큰 숫자 셋
        auto numbers = r.removeFromTop (78);
        const auto column = numbers.getWidth() / 3;
        const std::array<std::pair<const char*, float>, 3> values { { { "M", proc_.momentary() }, { "S", proc_.shortTerm() }, { "I", proc_.integrated() } } };
        for (size_t i = 0; i < values.size(); ++i)
        {
            auto c = numbers.removeFromLeft (column);
            g.setColour (theme::outline);
            g.setFont (juce::FontOptions (theme::type::label));
            g.drawText (juce::String (values[i].first) + " LUFS", c.removeFromTop (20), juce::Justification::centredLeft);
            g.setColour (i == 2 ? theme::primary : theme::text);
            g.setFont (juce::FontOptions (34.0f, juce::Font::bold));
            g.drawText (format (values[i].second), c, juce::Justification::centredLeft);
        }

        // 범위 · 피크 · 목표
        auto line = r.removeFromTop (24);
        g.setFont (juce::FontOptions (theme::type::body));
        g.setColour (theme::text);
        const auto tp = proc_.truePeakDb();
        juce::String info = "LRA " + juce::String (proc_.loudnessRange(), 1) + " LU    TP " + format (tp) + " dBTP";
        if (proc_.integrated() > PulseLoudnessProcessor::silence)
        {
            const auto gap = proc_.targetLufs() - proc_.integrated();
            info << juce::String::fromUTF8 ("    목표까지 ") << (gap >= 0 ? "+" : "") << juce::String (gap, 1) << " LU";
        }
        g.drawText (info, line, juce::Justification::centredLeft);
        if (tp > -1.0f)
        {
            g.setColour (theme::red);
            g.drawText (juce::String::fromUTF8 ("피크가 -1 dBTP 를 넘었어요"), line, juce::Justification::centredRight);
        }

        // 지난 1분 S 그래프 (-40 .. 0 LUFS), 목표 선
        r.removeFromTop (theme::space::s);
        g.setColour (theme::outlineVariant);
        g.drawRect (r, 1);
        const auto yOf = [r] (float lufs) { return juce::jmap (juce::jlimit (-40.0f, 0.0f, lufs), -40.0f, 0.0f, (float) r.getBottom() - 1.0f, (float) r.getY() + 1.0f); };
        g.setColour (theme::outline);
        g.drawHorizontalLine (juce::roundToInt (yOf (proc_.targetLufs())), (float) r.getX(), (float) r.getRight());
        juce::Path path;
        bool started = false;
        for (int i = 0; i < PulseLoudnessProcessor::historySize; ++i)
        {
            const auto v = proc_.history (i);
            if (v <= PulseLoudnessProcessor::silence)
            {
                started = false;
                continue;
            }
            const auto x = juce::jmap ((float) i, 0.0f, (float) (PulseLoudnessProcessor::historySize - 1), (float) r.getX(), (float) r.getRight());
            if (! started)
                path.startNewSubPath (x, yOf (v));
            else
                path.lineTo (x, yOf (v));
            started = true;
        }
        g.setColour (theme::primary);
        g.strokePath (path, juce::PathStrokeType (1.5f));
    }

    void resized() override
    {
        auto top = getLocalBounds().reduced (theme::space::l).removeFromTop (36);
        reset_.setBounds (top.removeFromRight (110));
        top.removeFromRight (theme::space::s);
        target_.setBounds (top.removeFromRight (140));
    }

private:
    static juce::String format (float v) { return v <= PulseLoudnessProcessor::silence + 1.0f ? juce::String::fromUTF8 ("—") : juce::String (v, 1); }
    void timerCallback() override { repaint(); }

    PulseLoudnessProcessor& proc_;
    juce::ComboBox target_;
    juce::TextButton reset_ { juce::String::fromUTF8 ("다시 재기") };
};

inline juce::AudioProcessorEditor* PulseLoudnessProcessor::createEditor() { return new PulseLoudnessEditor (*this); }

} // namespace pd::loudness
