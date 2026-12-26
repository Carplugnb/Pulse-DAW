#pragma once

#include "../OwnProcessor.h"
#include "Comp.h"

namespace pd::mix
{

/** Pulse Comp: 크기를 고르게 하는 네 가지와, 치찰음 누르기 · 소리 없는 틈 지우기 (Comp.h). */
class PulseCompProcessor final : public own::Processor
{
public:
    enum { style, threshold, ratio, attack, release, autoRelease, knee, range, makeup, autoMakeup, warmth, lowCut, focus, hold, mix, key, hearKey };

    static std::vector<own::Knob> table()
    {
        using U = own::Knob::Unit;
        return {
            { "style", "방식", 0, 5, 0, U::plain, 0, { "깨끗하게", "한 덩어리로", "세게 때리기", "부드럽게", "치찰음 누르기", "틈 지우기" } },
            { "threshold", "기준", -70, 0, -18, U::db },
            { "ratio", "세기", 1, 20, 3, U::times, 4 },
            { "attack", "누르는 빠르기", 0.0001f, 0.2f, 0.010f, U::seconds, 0.012f },
            { "release", "놓는 빠르기", 0.005f, 2, 0.120f, U::seconds, 0.15f },
            { "autorelease", "알아서 놓기", 0, 1, 0, U::plain, 0, {}, true },
            { "knee", "부드러운 꺾임", 0, 24, 6, U::decibels },
            { "range", "많아야", 1, 60, 40, U::decibels, 14 },
            { "makeup", "되키우기", -24, 24, 0, U::db },
            { "automakeup", "알아서 되키우기", 0, 1, 1, U::plain, 0, {}, true },
            { "warmth", "따뜻함", 0, 1, 0, U::percent },
            { "lowcut", "듣기에서 저음 빼기", 20, 600, 20, U::hertz, 110, {}, false, "끔" },
            { "focus", "치찰음 자리", 2500, 14000, 6500, U::hertz, 6500 },
            { "hold", "열어 두기", 0, 0.6f, 0.05f, U::seconds, 0.08f },
            { "mix", "섞기", 0, 1, 1, U::percent },
            { "key", "다른 트랙에 맞춰", 0, 1, 0, U::plain, 0, {}, true },
            { "hear", "듣는 소리 들어 보기", 0, 1, 0, U::plain, 0, {}, true },
        };
    }
    static std::vector<own::Preset> presets()
    {
        // 방식: 0 깨끗하게 1 한 덩어리로 2 세게 때리기 3 부드럽게 4 치찰음 5 틈 지우기
        return {
            { "보컬 · 고르게", { { "threshold", -22 }, { "ratio", 3 }, { "attack", 0.005f }, { "release", 0.08f }, { "autorelease", 1 }, { "knee", 8 }, { "lowcut", 80 } } },
            { "보컬 · 부드럽게 붙잡기", { { "style", 3 }, { "threshold", -26 }, { "ratio", 4 }, { "attack", 0.010f }, { "release", 0.12f }, { "warmth", 0.25f }, { "lowcut", 80 } } },
            { "보컬 · 바짝 앞으로", { { "style", 2 }, { "threshold", -24 }, { "ratio", 6 }, { "attack", 0.002f }, { "release", 0.06f }, { "warmth", 0.4f }, { "lowcut", 90 } } },
            { "보컬로이드 · 고르게", { { "threshold", -20 }, { "ratio", 2.5f }, { "attack", 0.012f }, { "release", 0.10f }, { "knee", 10 }, { "warmth", 0.35f } } },
            { "랩 · 단단하게", { { "style", 2 }, { "threshold", -20 }, { "ratio", 8 }, { "attack", 0.001f }, { "release", 0.05f }, { "warmth", 0.3f }, { "lowcut", 90 } } },
            { "드럼 · 한 덩어리", { { "style", 1 }, { "threshold", -16 }, { "ratio", 2.5f }, { "attack", 0.020f }, { "release", 0.12f }, { "autorelease", 1 }, { "lowcut", 90 } } },
            { "드럼 · 방이 터지게 (섞어서)", { { "style", 2 }, { "threshold", -38 }, { "ratio", 12 }, { "attack", 0.0008f }, { "release", 0.08f }, { "warmth", 0.7f }, { "mix", 0.3f } } },
            { "킥 · 때리는 맛", { { "threshold", -18 }, { "ratio", 4 }, { "attack", 0.025f }, { "release", 0.08f }, { "knee", 3 } } },
            { "스네어 · 딱", { { "style", 2 }, { "threshold", -20 }, { "ratio", 5 }, { "attack", 0.018f }, { "release", 0.07f }, { "warmth", 0.35f } } },
            { "베이스 · 고르게", { { "threshold", -22 }, { "ratio", 4 }, { "attack", 0.012f }, { "release", 0.12f }, { "autorelease", 1 }, { "warmth", 0.2f } } },
            { "베이스 · 손맛은 살려서", { { "style", 3 }, { "threshold", -24 }, { "ratio", 4 }, { "attack", 0.030f }, { "release", 0.15f }, { "warmth", 0.45f } } },
            { "일렉기타 · 길게 늘어지게", { { "style", 3 }, { "threshold", -32 }, { "ratio", 8 }, { "attack", 0.008f }, { "release", 0.20f }, { "warmth", 0.3f } } },
            { "통기타 · 반짝", { { "style", 2 }, { "threshold", -24 }, { "ratio", 4 }, { "attack", 0.015f }, { "release", 0.06f }, { "warmth", 0.15f }, { "lowcut", 120 } } },
            { "피아노 · 살짝", { { "style", 1 }, { "threshold", -20 }, { "ratio", 2 }, { "attack", 0.020f }, { "release", 0.15f }, { "autorelease", 1 }, { "range", 6 } } },
            { "신스 묶음 · 붙이기", { { "style", 1 }, { "threshold", -20 }, { "ratio", 3 }, { "attack", 0.010f }, { "release", 0.10f }, { "autorelease", 1 }, { "warmth", 0.2f }, { "lowcut", 100 } } },
            { "마스터 · 살짝 붙이기", { { "style", 1 }, { "threshold", -12 }, { "ratio", 2 }, { "attack", 0.030f }, { "release", 0.10f }, { "autorelease", 1 }, { "knee", 12 }, { "range", 4 }, { "lowcut", 100 } } },
            { "킥에 맞춰 펌핑 (다른 트랙)", { { "threshold", -30 }, { "ratio", 8 }, { "attack", 0.001f }, { "release", 0.16f }, { "knee", 3 }, { "automakeup", 0 }, { "key", 1 } } },
            { "보컬에 비켜 주기 (다른 트랙)", { { "threshold", -35 }, { "ratio", 3 }, { "attack", 0.010f }, { "release", 0.25f }, { "range", 5 }, { "automakeup", 0 }, { "key", 1 } } },
            { "치찰음 누르기", { { "style", 4 }, { "threshold", -30 }, { "ratio", 4 }, { "attack", 0.001f }, { "release", 0.05f }, { "range", 10 }, { "focus", 6500 } } },
            { "치찰음 누르기 · 높은 목소리", { { "style", 4 }, { "threshold", -32 }, { "ratio", 4 }, { "attack", 0.001f }, { "release", 0.05f }, { "range", 10 }, { "focus", 8500 } } },
            { "소리 없는 틈 지우기", { { "style", 5 }, { "threshold", -45 }, { "ratio", 8 }, { "attack", 0.0005f }, { "release", 0.12f }, { "hold", 0.06f }, { "range", 40 } } },
            { "드럼 울림 짧게", { { "style", 5 }, { "threshold", -28 }, { "ratio", 6 }, { "attack", 0.0002f }, { "release", 0.06f }, { "hold", 0.03f }, { "range", 30 } } },
        };
    }

    PulseCompProcessor() : own::Processor ("pulse-comp", "Pulse Comp", false, table(), presets(), true) {}

    void prepareToPlay (double rate, int) override { rate_ = rate; engine_.prepare (rate); }
    void reset() override { engine_.clear(); }

    Compressor::Settings settings() const
    {
        Compressor::Settings s;
        s.style = (int) get (style);
        s.threshold = get (threshold);
        s.ratio = get (ratio);
        s.attack = get (attack);
        s.release = get (release);
        s.autoRelease = get (autoRelease) > 0.5f;
        s.knee = get (knee);
        s.range = get (range);
        s.makeup = get (makeup);
        s.autoMakeup = get (autoMakeup) > 0.5f;
        s.warmth = get (warmth);
        s.lowCut = get (lowCut);
        s.focus = get (focus);
        s.hold = get (hold);
        s.mix = get (mix);
        s.key = get (key) > 0.5f;
        s.hearKey = get (hearKey) > 0.5f;
        return s;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (buffer.getNumChannels() < 2 || n == 0)
            return;
        const auto s = settings();
        const auto keyed = s.key && buffer.getNumChannels() >= 4;
        // 화면에 흘러가는 그림의 한 칸은 1/100초: 긴 블록은 나눠서 셈한다
        const auto piece = std::max (32, (int) (rate_ * 0.01));
        for (int at = 0; at < n; at += piece)
        {
            const auto m = std::min (piece, n - at);
            engine_.process (buffer.getWritePointer (0) + at, buffer.getWritePointer (1) + at, keyed ? buffer.getReadPointer (2) + at : nullptr,
                             keyed ? buffer.getReadPointer (3) + at : nullptr, m, s);
            loudest_ = std::max (loudest_, engine_.heard());
            deepest_ = std::min (deepest_, engine_.reduction());
            if ((filled_ += m) >= piece)
            {
                filled_ = 0;
                const auto i = drawn_.load (std::memory_order_relaxed);
                heard_[(size_t) (i % history)].store (loudest_, std::memory_order_relaxed);
                reduced_[(size_t) (i % history)].store (deepest_, std::memory_order_relaxed);
                drawn_.store (i + 1, std::memory_order_release);
                loudest_ = -100.0f;
                deepest_ = 0.0f;
            }
        }
    }

    // ---- 화면 ----
    static constexpr int history = 512;
    unsigned drawn() const { return drawn_.load (std::memory_order_acquire); }
    float heardAt (unsigned i) const { return heard_[(size_t) (i % history)].load (std::memory_order_relaxed); }
    float reducedAt (unsigned i) const { return reduced_[(size_t) (i % history)].load (std::memory_order_relaxed); }
    /** 최근에 들은 소리에 맞춘 기준. 들은 것이 모자라면 지금 값 */
    float suggestThreshold (float amount) const { return Compressor::suggest (engine_.memory(), settings(), amount); }
    float listened() const { return engine_.memory().seconds(); }

private:
    Compressor engine_;
    double rate_ = 48000.0;
    float loudest_ = -100.0f, deepest_ = 0.0f;
    int filled_ = 0;
    std::array<std::atomic<float>, history> heard_ {}, reduced_ {};
    std::atomic<unsigned> drawn_ { 0 };
};

} // namespace pd::mix
