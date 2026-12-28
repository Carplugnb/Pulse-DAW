#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace pd::master
{

/** Pulse Master: 마스터 끝에 거는 마스터링 체인 (입력 → 톤 4밴드 → 글루 컴프 → 넓이 → 앞보기 리미터).
    마스터링 도우미가 곡을 듣고 값을 정한다. 직접 돌려도 된다. */
class PulseMasterProcessor final : public juce::AudioProcessor
{
public:
    PulseMasterProcessor()
        : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                 .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        const auto db = [] (float v, int) { return juce::String (v, 1) + " dB"; };
        const auto pct = [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
        addParameter (input_ = new juce::AudioParameterFloat ({ "input", 1 }, "Input", juce::NormalisableRange<float> (-12.0f, 24.0f, 0.1f), 0.0f,
                                                              juce::AudioParameterFloatAttributes().withStringFromValueFunction (db)));
        addParameter (low_ = new juce::AudioParameterFloat ({ "low", 1 }, "Low", juce::NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f,
                                                            juce::AudioParameterFloatAttributes().withStringFromValueFunction (db)));
        addParameter (mid_ = new juce::AudioParameterFloat ({ "mid", 1 }, "Mid", juce::NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f,
                                                            juce::AudioParameterFloatAttributes().withStringFromValueFunction (db)));
        addParameter (presence_ = new juce::AudioParameterFloat ({ "presence", 1 }, "Presence", juce::NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f,
                                                                 juce::AudioParameterFloatAttributes().withStringFromValueFunction (db)));
        addParameter (air_ = new juce::AudioParameterFloat ({ "air", 1 }, "Air", juce::NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f,
                                                            juce::AudioParameterFloatAttributes().withStringFromValueFunction (db)));
        addParameter (glue_ = new juce::AudioParameterFloat ({ "glue", 1 }, "Glue", juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.3f,
                                                             juce::AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        addParameter (width_ = new juce::AudioParameterFloat ({ "width", 1 }, "Width", juce::NormalisableRange<float> (0.5f, 1.5f, 0.01f), 1.0f,
                                                              juce::AudioParameterFloatAttributes().withStringFromValueFunction (pct)));
        addParameter (ceiling_ = new juce::AudioParameterFloat ({ "ceiling", 1 }, "Ceiling", juce::NormalisableRange<float> (-3.0f, 0.0f, 0.1f), -1.0f,
                                                                juce::AudioParameterFloatAttributes().withStringFromValueFunction (db)));
    }

    const juce::String getName() const override { return "Pulse Master"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
    }

    // 값 (마스터링 도우미가 정한다)
    juce::AudioParameterFloat& input() { return *input_; }
    juce::AudioParameterFloat& low() { return *low_; }
    juce::AudioParameterFloat& mid() { return *mid_; }
    juce::AudioParameterFloat& presence() { return *presence_; }
    juce::AudioParameterFloat& air() { return *air_; }
    juce::AudioParameterFloat& glue() { return *glue_; }
    juce::AudioParameterFloat& width() { return *width_; }
    juce::AudioParameterFloat& ceiling() { return *ceiling_; }
    /** 리미터가 지금 줄이는 양 (dB, 0 이하). */
    float limiterReductionDb() const { return reduction_.load(); }

    void prepareToPlay (double sampleRate, int) override
    {
        rate_ = sampleRate;
        lookahead_ = juce::jmax (8, (int) std::round (sampleRate * 0.0015));
        setLatencySamples (lookahead_ + taps / 2 - 2);
        // h[taps/2 - 1] 과 h[taps/2] 사이 1/4 · 2/4 · 3/4 자리 (Hann 창 sinc)
        for (int k = 0; k < 3; ++k)
            for (int j = 0; j < taps; ++j)
            {
                const auto d = (double) (taps / 2 - 1) + (k + 1) * 0.25 - (double) j;
                const auto sinc = std::abs (d) < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * d) / (juce::MathConstants<double>::pi * d);
                const auto w = std::abs (d) < taps / 2 ? 0.5 * (1.0 + std::cos (juce::MathConstants<double>::pi * d / (taps / 2))) : 0.0;
                interp_[(size_t) k][(size_t) j] = (float) (sinc * w);
            }
        for (auto& d : delay_)
            d.assign ((size_t) lookahead_ * 2 + 4, 0.0f);
        // 붙잡기 창과 고르기 창은 같은 길이 L: 큰 소리가 지연 L 을 지나 나갈 때 고른 이득이 그 값 이하
        window_.resize ((size_t) lookahead_);
        box_.resize ((size_t) lookahead_);
        reset();
        lastEq_ = { 1.0e9f, 1.0e9f, 1.0e9f, 1.0e9f };
        updateEq();
    }
    /** 처음부터 다시: 앞에 튼 것의 끝이 지연에 남아 있다가 다음 곡의 첫머리에 나오지 않게 */
    void reset() override
    {
        for (auto& d : delay_)
            std::fill (d.begin(), d.end(), 0.0f);
        std::fill (window_.begin(), window_.end(), 1.0f);
        std::fill (box_.begin(), box_.end(), 1.0f);
        boxSum_ = (double) box_.size();
        boxPos_ = windowPos_ = boxRefresh_ = 0;
        hist_ = {};
        writePos_ = 0;
        limiterGain_ = 1.0f;
        compEnv_ = 0.0f;
        eqState_ = {};
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (buffer.getNumChannels() < 2 || n == 0 || delay_[0].empty())
            return;
        updateEq();
        auto* l = buffer.getWritePointer (0);
        auto* r = buffer.getWritePointer (1);
        const auto inGain = juce::Decibels::decibelsToGain (input_->get());
        const auto glue = glue_->get();
        const auto thresholdDb = -6.0f - 18.0f * glue;           // 글루를 올릴수록 더 일찍 누른다
        const auto ratio = 1.0f + 2.0f * glue;                    // 1 : 1 ~ 3 : 1
        const auto compAttack = std::exp (-1.0f / (0.020f * (float) rate_)), compRelease = std::exp (-1.0f / (0.180f * (float) rate_));
        const auto width = width_->get();
        const auto ceiling = juce::Decibels::decibelsToGain (ceiling_->get() - 0.2f);
        const auto release = std::exp (-1.0f / (0.080f * (float) rate_));
        const auto size = (int) delay_[0].size();
        float maxReduction = 1.0f;

        for (int i = 0; i < n; ++i)
        {
            float x[2] = { l[i] * inGain, r[i] * inGain };
            // 톤: 낮은 셸프 · 가운데 · 존재감 · 공기 (같은 필터를 양쪽에)
            for (int ch = 0; ch < 2; ++ch)
                for (int b = 0; b < 4; ++b)
                    x[ch] = biquad (eq_[(size_t) b], eqState_[(size_t) (ch * 4 + b)], x[ch]);
            // 글루 컴프: 두 채널 묶어 RMS 비슷하게 (부드럽게)
            const auto level = std::max (std::abs (x[0]), std::abs (x[1]));
            compEnv_ = level > compEnv_ ? compAttack * compEnv_ + (1.0f - compAttack) * level : compRelease * compEnv_ + (1.0f - compRelease) * level;
            const auto envDb = juce::Decibels::gainToDecibels (compEnv_ + 1.0e-9f);
            const auto over = envDb - thresholdDb;
            const auto compGain = over > 0.0f ? juce::Decibels::decibelsToGain (-over * (1.0f - 1.0f / ratio)) : 1.0f;
            x[0] *= compGain;
            x[1] *= compGain;
            // 넓이 (M/S)
            const auto m = 0.5f * (x[0] + x[1]), s = 0.5f * (x[0] - x[1]) * width;
            x[0] = m + s;
            x[1] = m - s;

            // 앞보기 리미터 (트루 피크): 샘플 사이 세 군데를 창 씌운 sinc(32탭)로 다시 만들어 본다 (4배 오버샘플과 같은 셈).
            // 필요한 이득을 앞보기 길이 동안 가장 작은 값으로 붙잡고, 그것을 같은 길이로 고르게 하면
            // 큰 소리가 나갈 때는 이득이 이미 그만큼 내려가 있다 (넘지 않는다). 올라갈 때만 천천히.
            float peak = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& h = hist_[(size_t) ch];
                std::copy (h.begin() + 1, h.end(), h.begin());
                h[taps - 1] = x[ch];
                peak = std::max (peak, std::abs (h[taps / 2]));
                for (int k = 0; k < 3; ++k)
                {
                    float v = 0.0f;
                    for (int j = 0; j < taps; ++j)
                        v += h[(size_t) j] * interp_[(size_t) k][(size_t) j];
                    peak = std::max (peak, std::abs (v));
                }
            }
            const auto need = peak > ceiling ? ceiling / peak : 1.0f;
            window_[(size_t) windowPos_] = need;
            windowPos_ = (windowPos_ + 1) % (int) window_.size();
            float held = 1.0f;
            for (auto v : window_)
                held = std::min (held, v);
            boxSum_ += held - box_[(size_t) boxPos_];
            box_[(size_t) boxPos_] = held;
            boxPos_ = (boxPos_ + 1) % (int) box_.size();
            const auto smooth = (float) (boxSum_ / (double) box_.size());
            limiterGain_ = smooth < limiterGain_ ? smooth : release * limiterGain_ + (1.0f - release) * smooth;
            limiterGain_ = std::min (limiterGain_, 1.0f);
            if (++boxRefresh_ >= 1 << 16) // 더하고 빼며 쌓인 오차를 가끔 지운다
            {
                boxRefresh_ = 0;
                boxSum_ = 0.0;
                for (auto v : box_)
                    boxSum_ += v;
            }

            // 보간 창 가운데 샘플을 지연에 넣는다: 지연 전체 = 앞보기 + taps/2 - 2
            delay_[0][(size_t) writePos_] = hist_[0][taps / 2];
            delay_[1][(size_t) writePos_] = hist_[1][taps / 2];
            const auto readPos = (writePos_ - lookahead_ + 1 + size) % size;
            writePos_ = (writePos_ + 1) % size;
            const auto g = limiterGain_;
            auto yl = delay_[0][(size_t) readPos] * g, yr = delay_[1][(size_t) readPos] * g;
            // 마지막 안전 (거의 안 쓰인다)
            const auto hard = juce::Decibels::decibelsToGain (ceiling_->get());
            yl = juce::jlimit (-hard, hard, yl);
            yr = juce::jlimit (-hard, hard, yr);
            l[i] = yl;
            r[i] = yr;
            maxReduction = std::min (maxReduction, g);
        }
        reduction_.store (juce::Decibels::gainToDecibels (maxReduction, -60.0f));
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("PulseMaster");
        for (auto* p : getParameters())
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p))
                xml.setAttribute (f->getParameterID(), (double) f->get());
        copyXmlToBinary (xml, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName ("PulseMaster"))
            for (auto* p : getParameters())
                if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p))
                    if (xml->hasAttribute (f->getParameterID()))
                        *f = (float) xml->getDoubleAttribute (f->getParameterID());
    }

private:
    struct Coeffs { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct State { float z1 = 0, z2 = 0; };
    static float biquad (const Coeffs& c, State& s, float x)
    {
        const auto y = c.b0 * x + s.z1;
        s.z1 = c.b1 * x - c.a1 * y + s.z2;
        s.z2 = c.b2 * x - c.a2 * y;
        return y;
    }
    static Coeffs fromJuce (const juce::IIRCoefficients& k)
    {
        return { k.coefficients[0], k.coefficients[1], k.coefficients[2], k.coefficients[3], k.coefficients[4] };
    }

    void updateEq()
    {
        const std::array<float, 4> now { low_->get(), mid_->get(), presence_->get(), air_->get() };
        if (now == lastEq_ || rate_ <= 0.0)
            return;
        lastEq_ = now;
        const auto g = [] (float db) { return juce::Decibels::decibelsToGain (db); };
        eq_[0] = fromJuce (juce::IIRCoefficients::makeLowShelf (rate_, 90.0, 0.7, g (now[0])));
        eq_[1] = fromJuce (juce::IIRCoefficients::makePeakFilter (rate_, 700.0, 0.7, g (now[1])));
        eq_[2] = fromJuce (juce::IIRCoefficients::makePeakFilter (rate_, 3500.0, 0.8, g (now[2])));
        eq_[3] = fromJuce (juce::IIRCoefficients::makeHighShelf (rate_, juce::jmin (10000.0, rate_ * 0.4), 0.7, g (now[3])));
    }

    juce::AudioParameterFloat *input_, *low_, *mid_, *presence_, *air_, *glue_, *width_, *ceiling_;
    double rate_ = 44100.0;
    int lookahead_ = 88, writePos_ = 0, windowPos_ = 0;
    std::array<std::vector<float>, 2> delay_;
    std::vector<float> window_, box_;
    double boxSum_ = 0.0;
    int boxPos_ = 0, boxRefresh_ = 0;
    static constexpr int taps = 32;
    std::array<std::array<float, taps>, 2> hist_ {};
    std::array<std::array<float, taps>, 3> interp_ {};
    float limiterGain_ = 1.0f, compEnv_ = 0.0f;
    std::array<Coeffs, 4> eq_;
    std::array<State, 8> eqState_ {};
    std::array<float, 4> lastEq_ { 1.0e9f, 1.0e9f, 1.0e9f, 1.0e9f };
    std::atomic<float> reduction_ { 0.0f };
};

} // namespace pd::master
