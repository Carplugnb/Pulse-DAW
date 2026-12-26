#pragma once

#include "../OwnProcessor.h"
#include "../sounds/SoundFx.h"
#include "PulseDelay.h"

namespace pd::mix
{

/** 플랜저: 짧은 지연이 오르내리며 빗살 모양으로 깎는다. 되먹임이 많을수록 금속처럼 운다 */
class Flanger
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        for (auto& l : line_)
            l.resize ((int) (0.02f * rate));
        clear();
    }
    void clear() { for (auto& l : line_) l.clear(); back_[0] = back_[1] = 0.0f; wave_.restart(); }
    void process (float* l, float* r, int n, float hz, float depth, float feedback, float spread, float mix) noexcept
    {
        wave_.rate (hz, rate_);
        for (int i = 0; i < n; ++i)
        {
            wave_.advance (1);
            for (int c = 0; c < 2; ++c)
            {
                auto& x = c == 0 ? l[i] : r[i];
                const auto up = 0.5f + 0.5f * wave_.sine (c == 0 ? 0.0f : 0.25f * spread);
                const auto time = (0.00025f + 0.0068f * depth * up * up) * rate_ + 2.0f;
                line_[c].push (x + back_[c]);
                const auto wet = line_[c].tap (time);
                back_[c] = dsp::soft (wet * feedback * 0.93f);
                x = x * (1.0f - 0.5f * mix) + wet * 0.5f * mix * 1.2f;
            }
        }
    }

private:
    float rate_ = 48000.0f, back_[2] {};
    dsp::Line line_[2];
    dsp::Wave wave_;
};

/** Pulse Motion: 코러스 · 합주기 · 플랜저 · 페이저 · 도는 스피커 · 비브라토. */
class PulseMotionProcessor final : public own::Processor
{
public:
    enum { kind, rate, sync, depth, feedback, width, fast, mix };
    enum Kind { chorus, ensemble, flanger, phaser, rotary, vibrato };

    static std::vector<own::Knob> table()
    {
        using U = own::Knob::Unit;
        auto lengths = Beats::names();
        lengths.insert (lengths.begin(), "끔");
        lengths.push_back ("2마디");
        lengths.push_back ("4마디");
        return {
            { "kind", "종류", 0, 5, 0, U::plain, 0, { "코러스", "합주기", "플랜저", "페이저", "도는 스피커", "비브라토" } },
            { "rate", "빠르기", 0.03f, 10, 0.6f, U::hertz, 0.8f },
            { "sync", "빠르기를 박자에", 0, 15, 0, U::plain, 0, lengths },
            { "depth", "깊이", 0, 1, 0.5f, U::percent },
            { "feedback", "울림", 0, 1, 0.35f, U::percent },
            { "width", "좌우 벌리기", 0, 1, 1, U::percent },
            { "fast", "빨리 돌기", 0, 1, 0, U::plain, 0, {}, true },
            { "mix", "섞기", 0, 1, 0.6f, U::percent },
        };
    }
    static std::vector<own::Preset> presets()
    {
        return {
            { "코러스 · 넓게", { { "kind", 0 }, { "rate", 0.5f }, { "depth", 0.45f }, { "mix", 0.55f } } },
            { "코러스 · 80년대 건반", { { "kind", 0 }, { "rate", 0.85f }, { "depth", 0.8f }, { "mix", 0.75f } } },
            { "보컬 · 살짝 두껍게", { { "kind", 0 }, { "rate", 0.25f }, { "depth", 0.25f }, { "mix", 0.3f } } },
            { "베이스 · 번들거리게", { { "kind", 0 }, { "rate", 0.35f }, { "depth", 0.3f }, { "mix", 0.4f } } },
            { "현악기 · 합주기", { { "kind", 1 }, { "mix", 0.8f } } },
            { "패드 · 안개", { { "kind", 1 }, { "mix", 1 } } },
            { "플랜저 · 제트기", { { "kind", 2 }, { "sync", 15 }, { "depth", 0.9f }, { "feedback", 0.75f }, { "mix", 0.9f } } },
            { "플랜저 · 하이햇에", { { "kind", 2 }, { "rate", 0.2f }, { "depth", 0.4f }, { "feedback", 0.55f }, { "mix", 0.6f } } },
            { "플랜저 · 금속 목소리", { { "kind", 2 }, { "rate", 0.05f }, { "depth", 0.15f }, { "feedback", 0.9f }, { "mix", 0.8f } } },
            { "페이저 · 천천히", { { "kind", 3 }, { "rate", 0.18f }, { "depth", 0.8f }, { "feedback", 0.35f }, { "mix", 0.8f } } },
            { "페이저 · 펑키 기타", { { "kind", 3 }, { "rate", 0.9f }, { "depth", 0.7f }, { "feedback", 0.5f }, { "mix", 0.9f } } },
            { "페이저 · 1마디마다", { { "kind", 3 }, { "sync", 13 }, { "depth", 1 }, { "feedback", 0.6f }, { "mix", 1 } } },
            { "오르간 · 천천히 도는 스피커", { { "kind", 4 }, { "fast", 0 }, { "mix", 1 } } },
            { "오르간 · 빨리 도는 스피커", { { "kind", 4 }, { "fast", 1 }, { "mix", 1 } } },
            { "비브라토 · 낡은 테이프", { { "kind", 5 }, { "rate", 0.7f }, { "depth", 0.35f }, { "mix", 1 } } },
            { "비브라토 · 떨리는 음", { { "kind", 5 }, { "rate", 5.6f }, { "depth", 0.3f }, { "mix", 1 } } },
        };
    }

    PulseMotionProcessor() : own::Processor ("pulse-motion", "Pulse Motion", false, table(), presets()) {}

    void prepareToPlay (double sampleRate, int) override
    {
        rate_ = (float) sampleRate;
        chorus_.prepare (rate_);
        flanger_.prepare (rate_);
        phaser_.prepare (rate_);
        rotary_.prepare (rate_);
        for (auto& l : line_)
            l.resize ((int) (0.03f * rate_));
        last_ = -1;
    }
    void reset() override { clear(); }

    /** 지금 도는 빠르기 (Hz) */
    float speed (double bpm) const
    {
        const auto s = (int) get (sync);
        if (s == 0)
            return get (rate);
        const auto length = s == 14 ? 8.0f : s == 15 ? 16.0f : Beats::length (s - 1);
        return (float) (juce::jlimit (20.0, 400.0, bpm) / 60.0) / length;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (buffer.getNumChannels() < 2 || n == 0)
            return;
        auto bpm = 120.0;
        if (auto* head = getPlayHead())
            if (const auto at = head->getPosition())
                bpm = at->getBpm().orFallback (120.0);
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        const auto now = (int) get (kind);
        if (now != last_)
        {
            clear(); // 종류를 바꾸면 앞의 것이 남긴 소리를 비운다
            last_ = now;
        }
        const auto hz = speed (bpm), much = get (depth), wet = get (mix);
        speed_.store (hz, std::memory_order_relaxed);
        sounds::Fx f;
        switch (now)
        {
            case chorus:
                f.chorus = wet;
                f.chorusRate = hz;
                f.chorusDepth = much;
                chorus_.process (l, r, n, f);
                break;
            case ensemble:
                f.ensemble = wet;
                chorus_.process (l, r, n, f);
                break;
            case flanger: flanger_.process (l, r, n, hz, much, get (feedback), get (width), wet); break;
            case phaser:
                f.phaser = wet;
                f.phaserRate = hz;
                f.phaserDepth = much;
                f.phaserFeedback = get (feedback) * 0.85f;
                phaser_.process (l, r, n, f);
                break;
            case rotary:
                f.rotary = wet;
                f.fast = get (fast) > 0.5f;
                rotary_.process (l, r, n, f);
                break;
            default:
                wave_.rate (hz, rate_);
                for (int i = 0; i < n; ++i)
                {
                    wave_.advance (1);
                    const auto swing = much * much * 0.006f * rate_ / std::max (0.6f, hz * 0.6f); // 빨라도 음이 벗어나는 폭은 비슷하게
                    for (int c = 0; c < 2; ++c)
                    {
                        auto& x = c == 0 ? l[i] : r[i];
                        line_[c].push (x);
                        const auto y = line_[c].tap (3.0f + swing * (1.0f + wave_.sine (c == 0 ? 0.0f : 0.12f * get (width))));
                        x += (y - x) * wet;
                    }
                }
                break;
        }
        if (now != flanger && now != vibrato && get (width) < 0.999f)
        {
            const auto w = get (width);
            for (int i = 0; i < n; ++i)
            {
                const auto m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * w;
                l[i] = m + s;
                r[i] = m - s;
            }
        }
    }
    float shownSpeed() const { return speed_.load (std::memory_order_relaxed); }

private:
    void clear()
    {
        chorus_.clear();
        flanger_.clear();
        phaser_.clear();
        rotary_.clear();
        for (auto& l : line_)
            l.clear();
        wave_.restart();
    }
    float rate_ = 48000.0f;
    int last_ = -1;
    sounds::fx::Chorus chorus_;
    Flanger flanger_;
    sounds::fx::Phaser phaser_;
    sounds::fx::Rotary rotary_;
    dsp::Line line_[2];
    dsp::Wave wave_;
    std::atomic<float> speed_ { 0.6f };
};

} // namespace pd::mix
