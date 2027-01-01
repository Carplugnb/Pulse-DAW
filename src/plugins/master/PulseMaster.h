#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "../sounds/Dsp.h"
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
        // 샘플 사이의 값은 아무리 커도 가장 큰 샘플의 이만큼까지다
        reach_ = 1.0f;
        for (const auto& row : interp_)
        {
            auto sum = 0.0f;
            for (auto v : row)
                sum += std::abs (v);
            reach_ = juce::jmax (reach_, sum * 1.0001f);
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
        past_ = {};
        held_ = 1.0f;
        writePos_ = 0;
        limiterGain_ = 1.0f;
        compEnv_ = 0.0f;
        for (auto& b : eq_)
            b.clear();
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
        Knobs k;
        k.inGain = juce::Decibels::decibelsToGain (input_->get());
        const auto glue = glue_->get();
        k.threshold = juce::Decibels::decibelsToGain (-6.0f - 18.0f * glue); // 글루를 올릴수록 더 일찍 누른다
        k.squeeze = 1.0f - 1.0f / (1.0f + 2.0f * glue);                      // 1 : 1 ~ 3 : 1
        k.compAttack = std::exp (-1.0f / (0.020f * (float) rate_));
        k.compRelease = std::exp (-1.0f / (0.180f * (float) rate_));
        k.width = width_->get();
        k.ceiling = juce::Decibels::decibelsToGain (ceiling_->get() - 0.2f);
        k.hard = juce::Decibels::decibelsToGain (ceiling_->get());
        k.release = std::exp (-1.0f / (0.080f * (float) rate_));
        float most = 1.0f;
        for (int at = 0; at < n; at += piece)
            most = std::min (most, run (l + at, r + at, juce::jmin (piece, n - at), k));
        reduction_.store (juce::Decibels::gainToDecibels (most, -60.0f));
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
    using Biquad = sounds::dsp::Biquad;
    using F4 = sounds::dsp::F4;
    struct Knobs { float inGain, threshold, squeeze, compAttack, compRelease, width, ceiling, hard, release; };
    static constexpr int taps = 32, piece = 64;

    /** 한 묶음. 가장 많이 줄인 이득을 돌려준다 */
    float run (float* l, float* r, int n, const Knobs& k)
    {
        namespace dsp = sounds::dsp;
        // 톤: 낮은 셸프 · 가운데 · 존재감 · 공기 (같은 필터를 양쪽에)
        juce::FloatVectorOperations::multiply (l, k.inGain, n);
        juce::FloatVectorOperations::multiply (r, k.inGain, n);
        Biquad::process ({ &eq_[0], &eq_[1], &eq_[2], &eq_[3] }, l, r, n);

        // 글루 컴프: 두 채널 묶어 RMS 비슷하게 (부드럽게)
        alignas (16) float env[piece] {}, gain[piece];
        auto loudest = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const auto level = std::max (std::abs (l[i]), std::abs (r[i]));
            compEnv_ = level > compEnv_ ? k.compAttack * compEnv_ + (1.0f - k.compAttack) * level : k.compRelease * compEnv_ + (1.0f - k.compRelease) * level;
            env[i] = compEnv_ + 1.0e-9f;
            loudest = std::max (loudest, env[i]);
        }
        // 샘플 사이 봉우리를 찾으려면 앞의 것이 이어져 있어야 한다: 지난 서른한 샘플 뒤에 새 것을 잇는다
        alignas (16) float x[2][taps - 1 + piece + 4];
        for (size_t c = 0; c < 2; ++c)
            std::copy (past_[c].begin(), past_[c].end(), x[c]);
        auto *xl = x[0] + taps - 1, *xr = x[1] + taps - 1;
        if (loudest > k.threshold)
        {
            // 넘은 만큼의 (1 - 1/비율) 을 줄인다: dB 로 하던 셈을 2 의 지수로
            const auto base = -std::log2 (k.threshold);
            for (int i = 0; i < n; i += 4)
            {
                const auto over = dsp::log2 (dsp::load (env + i)) + base;
                const auto down = dsp::exp (over * (-k.squeeze * 0.69314718f));
                dsp::store (gain + i, dsp::pick (over > 0.0f, down, dsp::splat (1.0f)));
            }
        }
        else
            std::fill (gain, gain + piece, 1.0f);
        // 넓이 (M/S)
        for (int i = 0; i < n; ++i)
        {
            const auto a = l[i] * gain[i], b = r[i] * gain[i];
            const auto m = 0.5f * (a + b), s = 0.5f * (a - b) * k.width;
            xl[i] = m + s;
            xr[i] = m - s;
        }

        // 앞보기 리미터 (트루 피크): 샘플 사이 세 군데를 창 씌운 sinc(32탭)로 다시 만들어 본다 (4배 오버샘플과 같은 셈).
        // 필요한 이득을 앞보기 길이 동안 가장 작은 값으로 붙잡고, 그것을 같은 길이로 고르게 하면
        // 큰 소리가 나갈 때는 이득이 이미 그만큼 내려가 있다 (넘지 않는다). 올라갈 때만 천천히.
        alignas (16) float peak[piece + 4] {};
        auto top = 0.0f;
        for (const auto& c : x)
            for (int i = 0; i < taps - 1 + n; ++i)
                top = std::max (top, std::abs (c[i]));
        if (top * reach_ > k.ceiling) // 작은 소리는 사이가 아무리 솟아도 넘지 않는다: 재지 않는다
            for (const auto& c : x)
                for (int i = 0; i < n; i += 4)
                {
                    const auto size = [] (F4 v) { return dsp::pick (v < 0.0f, -v, v); };
                    const auto larger = [] (F4 a, F4 b) { return dsp::pick (a < b, b, a); };
                    // n 이 넷의 배수가 아니면 뒤쪽은 아무 값이나 나오지만 쓰지 않는다
                    auto p = larger (dsp::load (peak + i), size (dsp::load (c + i + taps / 2)));
                    F4 between[3] {};
                    for (int j = 0; j < taps; ++j)
                    {
                        const auto h = dsp::load (c + i + j);
                        for (size_t q = 0; q < 3; ++q)
                            between[q] += h * interp_[q][(size_t) j];
                    }
                    for (const auto& v : between)
                        p = larger (p, size (v));
                    dsp::store (peak + i, p);
                }

        const auto window = (int) window_.size(), size = (int) delay_[0].size();
        float most = 1.0f;
        for (int i = 0; i < n; ++i)
        {
            const auto need = peak[i] > k.ceiling ? k.ceiling / peak[i] : 1.0f;
            const auto old = std::exchange (window_[(size_t) windowPos_], need);
            if (++windowPos_ == window)
                windowPos_ = 0;
            if (need <= held_)
                held_ = need;
            else if (old <= held_) // 가장 작던 것이 나갔다: 다시 찾는다
                held_ = juce::jmin (1.0f, juce::FloatVectorOperations::findMinimum (window_.data(), window));
            boxSum_ += held_ - box_[(size_t) boxPos_];
            box_[(size_t) boxPos_] = held_;
            if (++boxPos_ == window)
                boxPos_ = 0;
            const auto smooth = (float) (boxSum_ / (double) window);
            limiterGain_ = smooth < limiterGain_ ? smooth : k.release * limiterGain_ + (1.0f - k.release) * smooth;
            limiterGain_ = std::min (limiterGain_, 1.0f);
            if (++boxRefresh_ >= 1 << 16) // 더하고 빼며 쌓인 오차를 가끔 지운다
            {
                boxRefresh_ = 0;
                boxSum_ = 0.0;
                for (auto v : box_)
                    boxSum_ += v;
            }

            // 보간 창 가운데 샘플을 지연에 넣는다: 지연 전체 = 앞보기 + taps/2 - 2
            delay_[0][(size_t) writePos_] = x[0][i + taps / 2];
            delay_[1][(size_t) writePos_] = x[1][i + taps / 2];
            const auto behind = writePos_ - lookahead_ + 1;
            const auto readPos = (size_t) (behind < 0 ? behind + size : behind);
            if (++writePos_ == size)
                writePos_ = 0;
            // 마지막 안전 (거의 안 쓰인다)
            l[i] = juce::jlimit (-k.hard, k.hard, delay_[0][readPos] * limiterGain_);
            r[i] = juce::jlimit (-k.hard, k.hard, delay_[1][readPos] * limiterGain_);
            most = std::min (most, limiterGain_);
        }
        for (size_t c = 0; c < 2; ++c)
            std::copy (x[c] + n, x[c] + n + taps - 1, past_[c].begin());
        return most;
    }
    static void fromJuce (Biquad& b, const juce::IIRCoefficients& k)
    {
        b.active = true;
        b.b0 = k.coefficients[0]; b.b1 = k.coefficients[1]; b.b2 = k.coefficients[2];
        b.a1 = k.coefficients[3]; b.a2 = k.coefficients[4];
    }

    void updateEq()
    {
        const std::array<float, 4> now { low_->get(), mid_->get(), presence_->get(), air_->get() };
        if (now == lastEq_ || rate_ <= 0.0)
            return;
        lastEq_ = now;
        const auto g = [] (float db) { return juce::Decibels::decibelsToGain (db); };
        fromJuce (eq_[0], juce::IIRCoefficients::makeLowShelf (rate_, 90.0, 0.7, g (now[0])));
        fromJuce (eq_[1], juce::IIRCoefficients::makePeakFilter (rate_, 700.0, 0.7, g (now[1])));
        fromJuce (eq_[2], juce::IIRCoefficients::makePeakFilter (rate_, 3500.0, 0.8, g (now[2])));
        fromJuce (eq_[3], juce::IIRCoefficients::makeHighShelf (rate_, juce::jmin (10000.0, rate_ * 0.4), 0.7, g (now[3])));
    }

    juce::AudioParameterFloat *input_, *low_, *mid_, *presence_, *air_, *glue_, *width_, *ceiling_;
    double rate_ = 44100.0;
    int lookahead_ = 88, writePos_ = 0, windowPos_ = 0;
    std::array<std::vector<float>, 2> delay_;
    std::vector<float> window_, box_;
    double boxSum_ = 0.0;
    int boxPos_ = 0, boxRefresh_ = 0;
    std::array<std::array<float, taps - 1>, 2> past_ {}; // 지난 샘플 (보간 창이 걸치는 만큼)
    std::array<std::array<float, taps>, 3> interp_ {};
    float limiterGain_ = 1.0f, compEnv_ = 0.0f;
    float held_ = 1.0f, reach_ = 2.0f;
    std::array<Biquad, 4> eq_;
    std::array<float, 4> lastEq_ { 1.0e9f, 1.0e9f, 1.0e9f, 1.0e9f };
    std::atomic<float> reduction_ { 0.0f };
};

} // namespace pd::master
