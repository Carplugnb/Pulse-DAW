#pragma once

#include "../OwnProcessor.h"
#include "../wave/Effects.h"
#include "Eq.h"

namespace pd::mix
{

/** Pulse Drive: 따뜻한 포화부터 기타 · 베이스 앰프, 테이프, 비트 줄이기까지. 저음은 그대로 두고 위만 거칠게 할 수도 있다. */
class PulseDriveProcessor final : public own::Processor
{
public:
    enum { kind, amount, tone, bass, middle, treble, keepLow, squash, output, mix };
    static constexpr int firstAmp = 6;

    static std::vector<own::Knob> table()
    {
        using U = own::Knob::Unit;
        return {
            { "kind", "종류", 0, 10, 0, U::plain, 0, { "따뜻하게", "진공관", "딱딱하게", "접기", "비트 줄이기", "퍼즈", "맑은 앰프", "크런치 앰프", "센 앰프", "베이스 앰프", "테이프" } },
            { "amount", "거칠게", 0, 1, 0.35f, U::percent },
            { "tone", "밝기", 0, 1, 1, U::percent },
            { "bass", "저음", -12, 12, 0, U::db },
            { "middle", "중음", -12, 12, 0, U::db },
            { "treble", "고음", -12, 12, 0, U::db },
            { "keeplow", "저음은 그대로", 20, 500, 20, U::hertz, 120, {}, false, "끔" },
            { "squash", "꽉 누르기", 0, 1, 0, U::percent },
            { "output", "내보내는 크기", -24, 12, 0, U::db },
            { "mix", "섞기", 0, 1, 1, U::percent },
        };
    }
    static std::vector<own::Preset> presets()
    {
        // 종류: 0 따뜻하게 1 진공관 2 딱딱하게 3 접기 4 비트 줄이기 5 퍼즈 6 맑은 앰프 7 크런치 8 센 앰프 9 베이스 앰프 10 테이프
        return {
            { "살짝 따뜻하게", { { "kind", 0 }, { "amount", 0.2f } } },
            { "보컬 · 두껍게", { { "kind", 1 }, { "amount", 0.28f }, { "keeplow", 120 }, { "mix", 0.6f } } },
            { "드럼 · 눌러 터지게", { { "kind", 0 }, { "amount", 0.4f }, { "squash", 0.45f }, { "mix", 0.7f } } },
            { "드럼 · 낡은 샘플러", { { "kind", 4 }, { "amount", 0.22f }, { "tone", 0.75f } } },
            { "베이스 · 위만 거칠게", { { "kind", 1 }, { "amount", 0.55f }, { "keeplow", 180 }, { "tone", 0.7f } } },
            { "베이스 · 앰프", { { "kind", 9 }, { "amount", 0.35f }, { "bass", 1 }, { "treble", 1.5f } } },
            { "808 · 작은 스피커에서도", { { "kind", 0 }, { "amount", 0.6f }, { "keeplow", 70 }, { "tone", 0.6f } } },
            { "일렉기타 · 맑은 앰프", { { "kind", 6 }, { "amount", 0.2f }, { "treble", 1.5f } } },
            { "일렉기타 · 크런치", { { "kind", 7 }, { "amount", 0.45f }, { "middle", 1.5f } } },
            { "일렉기타 · 센 앰프", { { "kind", 8 }, { "amount", 0.6f }, { "bass", 1.5f }, { "middle", -2 }, { "treble", 1.5f } } },
            { "일렉기타 · 퍼즈", { { "kind", 5 }, { "amount", 0.6f }, { "tone", 0.55f } } },
            { "신스 · 테이프에 담은 듯", { { "kind", 10 }, { "amount", 0.4f } } },
            { "신스 · 접힌 금속", { { "kind", 3 }, { "amount", 0.45f }, { "tone", 0.8f } } },
            { "로파이 · 8비트", { { "kind", 4 }, { "amount", 0.55f }, { "tone", 0.6f } } },
            { "모두 꽉 차게", { { "kind", 0 }, { "amount", 0.1f }, { "squash", 0.8f }, { "mix", 0.5f }, { "output", -3 } } },
        };
    }

    PulseDriveProcessor() : own::Processor ("pulse-drive", "Pulse Drive", false, table(), presets()) {}

    void prepareToPlay (double sampleRate, int block) override
    {
        rate_ = (float) sampleRate;
        drive_.prepare (rate_);
        amp_.prepare (rate_);
        squash_.prepare (rate_);
        for (auto& d : dry_)
            d.assign ((size_t) juce::jmax (block, 4096), 0.0f);
        for (auto& e : eq_)
            e.prepare (sampleRate);
        clear();
    }
    void reset() override { clear(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        if (buffer.getNumChannels() < 2)
            return;
        for (int at = 0; at < buffer.getNumSamples(); at += piece)
            run (buffer.getWritePointer (0) + at, buffer.getWritePointer (1) + at, juce::jmin (piece, buffer.getNumSamples() - at));
    }

private:
    static constexpr int piece = 256;
    void clear()
    {
        drive_.clear();
        amp_.clear();
        squash_.clear();
        for (auto& e : eq_)
            e.restart();
        for (auto& f : split_)
            f.z = 0.0f;
        lastCut_ = -1.0f;
        gain_ = -1.0f;
        mixed_ = -1.0f;
    }
    void run (float* l, float* r, int n)
    {
        const auto which = (int) get (kind);
        if (which != last_)
        {
            if ((which >= firstAmp) != (last_ >= firstAmp))
            {
                drive_.clear();
                amp_.clear();
            }
            last_ = which;
        }
        std::copy (l, l + n, dry_[0].begin());
        std::copy (r, r + n, dry_[1].begin());

        // 저음은 그대로: 아래를 떼어 두었다가 끝에 다시 더한다
        const auto cut = get (keepLow);
        const auto keeps = cut > 21.0f;
        float low[2][piece];
        if (keeps)
        {
            if (cut != lastCut_)
            {
                lastCut_ = cut;
                split_[0].setLow (cut, rate_);
                split_[1].setLow (cut, rate_);
                split_[2].setLow (cut, rate_);
                split_[3].setLow (cut, rate_);
            }
            for (int i = 0; i < n; ++i)
            {
                low[0][i] = split_[2].low (split_[0].low (l[i]));
                low[1][i] = split_[3].low (split_[1].low (r[i]));
                l[i] -= low[0][i];
                r[i] -= low[1][i];
            }
        }
        const auto a = get (amount);
        if (which >= firstAmp)
        {
            sounds::Fx f;
            f.amp = which - firstAmp + 1;
            f.drive = a * (which == firstAmp + 2 ? 42.0f : 34.0f);
            f.bass = get (bass);
            f.middle = get (middle);
            f.treble = get (treble);
            amp_.set (f);
            amp_.process (l, r, n);
            if (get (tone) < 0.999f)
                toneDown (l, r, n);
        }
        else
        {
            drive_.process (l, r, n, which, a, get (tone), 1.0f);
            tones (l, r, n);
        }
        squash_.process (l, r, n, get (squash));
        if (keeps)
            for (int i = 0; i < n; ++i)
            {
                l[i] += low[0][i];
                r[i] += low[1][i];
            }
        const auto g = dsp::lin (get (output)), m = get (mix);
        if (gain_ < 0.0f) gain_ = g;
        if (mixed_ < 0.0f) mixed_ = m;
        const auto g0 = gain_, m0 = mixed_;
        gain_ = g;
        mixed_ = m;
        for (int i = 0; i < n; ++i)
        {
            const auto t = (float) (i + 1) / (float) n, gain = g0 + (g - g0) * t, wet = m0 + (m - m0) * t;
            l[i] = dry_[0][(size_t) i] + (l[i] * gain - dry_[0][(size_t) i]) * wet;
            r[i] = dry_[1][(size_t) i] + (r[i] * gain - dry_[1][(size_t) i]) * wet;
        }
    }
    void tones (float* l, float* r, int n)
    {
        const std::tuple<int, float, float> all[] = { { BandSettings::lowShelf, 160.0f, get (bass) }, { BandSettings::bell, 700.0f, get (middle) }, { BandSettings::highShelf, 3200.0f, get (treble) } };
        for (size_t i = 0; i < 3; ++i)
        {
            BandSettings b;
            b.on = true;
            b.kind = std::get<0> (all[i]);
            b.freq = std::get<1> (all[i]);
            b.gain = std::get<2> (all[i]);
            b.q = 0.7f;
            eq_[i].set (b);
            for (int at = 0; at < n; at += BandRunner::step)
                eq_[i].process (l + at, r + at, std::min (BandRunner::step, n - at));
        }
    }
    void toneDown (float* l, float* r, int n)
    {
        BandSettings b;
        b.on = true;
        b.kind = BandSettings::highCut;
        b.freq = 500.0f * std::pow (40.0f, get (tone));
        eq_[3].set (b);
        for (int at = 0; at < n; at += BandRunner::step)
            eq_[3].process (l + at, r + at, std::min (BandRunner::step, n - at));
    }

    float rate_ = 48000.0f, lastCut_ = -1, gain_ = -1, mixed_ = -1;
    int last_ = 0;
    wave::Drive drive_;
    sounds::fx::Amp amp_;
    wave::Squash squash_;
    dsp::OnePole split_[4];
    BandRunner eq_[4];
    std::array<std::vector<float>, 2> dry_;
};

} // namespace pd::mix
