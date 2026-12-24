#pragma once

#include "../OwnProcessor.h"
#include "Space.h"
#include <atomic>

namespace pd::reverb
{

/** Pulse Reverb: 방 · 챔버 · 홀 · 대성당 · 플레이트 · 앞선 반사 · 끊기는 울림 · 용수철 (Space.h). */
class PulseReverbProcessor final : public own::Processor
{
public:
    enum { kind, size, decay, preDelay, preSync, early, density, lowDecay, highDecay, lowCut, highCut, motion, width, duck, shimmer, freeze, mix };

    static std::vector<own::Knob> table()
    {
        using U = own::Knob::Unit;
        return {
            { "kind", "종류", 0, 7, 2, U::plain, 0, { "방", "챔버", "홀", "대성당", "플레이트", "앞선 반사", "끊기는 울림", "용수철" } },
            { "size", "크기", 0, 1, 0.5f, U::percent },
            { "decay", "길이", 0.1f, 20.0f, 2.2f, U::seconds, 2.2f },
            { "predelay", "처음 틈", 0, 0.5f, 0.02f, U::seconds, 0.06f },
            { "presync", "틈을 박자에", 0, 6, 0, U::plain, 0, { "끔", "1/64", "1/32", "1/16", "1/16 점", "1/8", "1/4" } },
            { "early", "가까이 ↔ 멀리", 0, 1, 0.5f, U::percent },
            { "density", "촘촘함", 0, 1, 0.8f, U::percent },
            { "lowdecay", "저음 길이", 0.25f, 2.5f, 1.1f, U::times, 1.0f },
            { "highdecay", "고음 길이", 0.1f, 1.2f, 0.45f, U::times, 0.45f },
            { "lowcut", "저음 자르기", 20, 1000, 60, U::hertz, 150 },
            { "highcut", "고음 자르기", 1000, 20000, 14000, U::hertz, 7000 },
            { "motion", "흔들림", 0, 1, 0.3f, U::percent },
            { "width", "폭", 0, 1.5f, 1, U::percent },
            { "duck", "비키기", 0, 1, 0, U::percent },
            { "shimmer", "반짝임", 0, 1, 0, U::percent },
            { "freeze", "붙잡기", 0, 1, 0, U::plain, 0, {}, true },
            { "mix", "섞기", 0, 1, 0.3f, U::percent },
        };
    }
    static std::vector<own::Preset> presets()
    {
        // 종류: 0 방 1 챔버 2 홀 3 대성당 4 플레이트 5 앞선 반사 6 끊기는 울림 7 용수철
        return {
            { "보컬 · 부드러운 홀", { { "kind", 2 }, { "size", 0.45f }, { "decay", 2.1f }, { "predelay", 0.035f }, { "early", 0.6f }, { "lowcut", 180 }, { "highcut", 9000 }, { "highdecay", 0.4f }, { "duck", 0.15f } } },
            { "보컬 · 밝은 플레이트", { { "kind", 4 }, { "size", 0.5f }, { "decay", 1.7f }, { "predelay", 0.03f }, { "lowcut", 220 }, { "highcut", 15000 }, { "highdecay", 0.62f }, { "motion", 0.4f } } },
            { "보컬 · 가까이", { { "kind", 0 }, { "size", 0.3f }, { "decay", 0.55f }, { "predelay", 0.008f }, { "early", 0.3f }, { "lowcut", 160 }, { "highcut", 9000 } } },
            { "보컬 · 비키는 큰 홀", { { "kind", 2 }, { "size", 0.75f }, { "decay", 3.6f }, { "presync", 3 }, { "early", 0.75f }, { "lowcut", 200 }, { "highcut", 8500 }, { "duck", 0.55f } } },
            { "보컬로이드 · 또렷한 공간", { { "kind", 4 }, { "size", 0.35f }, { "decay", 1.2f }, { "predelay", 0.045f }, { "lowcut", 300 }, { "highcut", 12000 }, { "highdecay", 0.7f }, { "duck", 0.35f } } },
            { "발라드 · 긴 홀", { { "kind", 2 }, { "size", 0.65f }, { "decay", 3.2f }, { "predelay", 0.04f }, { "early", 0.65f }, { "lowcut", 120 }, { "highcut", 10000 }, { "motion", 0.45f } } },
            { "드럼 · 작은 방", { { "kind", 0 }, { "size", 0.22f }, { "decay", 0.45f }, { "predelay", 0 }, { "early", 0.35f }, { "lowcut", 80 }, { "highcut", 12000 } } },
            { "드럼 · 녹음실", { { "kind", 0 }, { "size", 0.5f }, { "decay", 0.8f }, { "predelay", 0.004f }, { "early", 0.45f }, { "lowcut", 60 } } },
            { "스네어 · 플레이트", { { "kind", 4 }, { "size", 0.4f }, { "decay", 1.1f }, { "predelay", 0.012f }, { "lowcut", 250 }, { "highdecay", 0.55f } } },
            { "스네어 · 80년대 끊김", { { "kind", 6 }, { "size", 0.6f }, { "decay", 0.32f }, { "predelay", 0 }, { "early", 0.7f }, { "lowcut", 200 }, { "highdecay", 0.8f } } },
            { "스네어 · 짧은 끊김", { { "kind", 6 }, { "size", 0.35f }, { "decay", 0.16f }, { "early", 0.7f }, { "lowcut", 250 } } },
            { "손뼉 · 넓은 방", { { "kind", 1 }, { "size", 0.45f }, { "decay", 1.0f }, { "predelay", 0.01f }, { "width", 1.3f }, { "lowcut", 300 } } },
            { "피아노 · 연주회장", { { "kind", 2 }, { "size", 0.6f }, { "decay", 2.4f }, { "predelay", 0.018f }, { "early", 0.55f }, { "highdecay", 0.5f }, { "motion", 0.15f } } },
            { "피아노 · 챔버", { { "kind", 1 }, { "size", 0.5f }, { "decay", 1.5f }, { "predelay", 0.01f }, { "motion", 0.15f } } },
            { "현악 · 큰 홀", { { "kind", 2 }, { "size", 0.8f }, { "decay", 2.9f }, { "predelay", 0.025f }, { "early", 0.55f }, { "highdecay", 0.4f } } },
            { "기타 · 용수철", { { "kind", 7 }, { "size", 0.5f }, { "decay", 1.9f }, { "predelay", 0 }, { "early", 0.75f }, { "highcut", 6000 }, { "lowcut", 120 } } },
            { "서프 기타 · 출렁이는 용수철", { { "kind", 7 }, { "size", 0.8f }, { "decay", 2.8f }, { "early", 0.85f }, { "motion", 0.6f }, { "highcut", 5500 } } },
            { "어쿠스틱 기타 · 나무 방", { { "kind", 0 }, { "size", 0.4f }, { "decay", 0.7f }, { "predelay", 0.006f }, { "highdecay", 0.55f }, { "lowcut", 120 } } },
            { "신스 패드 · 끝없는 하늘", { { "kind", 3 }, { "size", 0.8f }, { "decay", 9.0f }, { "early", 0.9f }, { "motion", 0.8f }, { "width", 1.3f }, { "highdecay", 0.5f } } },
            { "신스 · 반짝이는 하늘", { { "kind", 3 }, { "size", 0.7f }, { "decay", 6.0f }, { "early", 0.9f }, { "shimmer", 0.7f }, { "motion", 0.6f }, { "lowcut", 200 } } },
            { "플럭 · 넓은 플레이트", { { "kind", 4 }, { "size", 0.7f }, { "decay", 2.4f }, { "predelay", 0.02f }, { "width", 1.4f }, { "lowcut", 250 }, { "highdecay", 0.7f } } },
            { "하우스 · 스탭 울림", { { "kind", 1 }, { "size", 0.6f }, { "decay", 1.6f }, { "presync", 2 }, { "lowcut", 300 }, { "highcut", 8000 }, { "duck", 0.3f } } },
            { "개러지 · 어두운 방", { { "kind", 1 }, { "size", 0.35f }, { "decay", 0.9f }, { "lowcut", 250 }, { "highcut", 4500 }, { "highdecay", 0.3f } } },
            { "테크노 · 쇠 창고", { { "kind", 3 }, { "size", 0.55f }, { "decay", 4.2f }, { "density", 0.35f }, { "lowcut", 90 }, { "highcut", 6000 }, { "motion", 0.1f } } },
            { "로파이 · 낡은 복도", { { "kind", 0 }, { "size", 0.7f }, { "decay", 1.1f }, { "lowcut", 350 }, { "highcut", 3200 }, { "motion", 0.8f } } },
            { "대성당", { { "kind", 3 }, { "size", 0.7f }, { "decay", 5.5f }, { "predelay", 0.04f }, { "early", 0.7f } } },
            { "동굴", { { "kind", 3 }, { "size", 1.0f }, { "decay", 7.5f }, { "early", 0.6f }, { "density", 0.5f }, { "highdecay", 0.3f }, { "highcut", 6000 } } },
            { "욕실", { { "kind", 0 }, { "size", 0.15f }, { "decay", 0.9f }, { "predelay", 0 }, { "highdecay", 1.0f }, { "highcut", 16000 }, { "motion", 0.05f } } },
            { "공간만 살짝", { { "kind", 5 }, { "size", 0.45f }, { "early", 0 }, { "width", 1.2f }, { "lowcut", 120 } } },
            { "넓게 벌리기", { { "kind", 5 }, { "size", 0.15f }, { "early", 0 }, { "width", 1.5f }, { "lowcut", 300 } } },
        };
    }

    PulseReverbProcessor() : own::Processor ("pulse-reverb", "Pulse Reverb", false, table(), presets()) {}

    void prepareToPlay (double rate, int) override { engine_.prepare (rate); }
    void reset() override { engine_.clear(); }
    double sleepsAfter() const override { return 2.0; } // 처음 틈(박자에 맞추면 1초가 넘기도 한다)보다 길게
    double getTailLengthSeconds() const override { return get (freeze) > 0.5f ? 60.0 : juce::jmin (30.0, (double) get (decay) * 1.2 + 0.6); }

    Settings settings (double bpm) const
    {
        Settings s;
        s.kind = (int) get (kind);
        s.size = get (size);
        s.decay = get (decay);
        static constexpr float beats[] = { 0.0f, 0.0625f, 0.125f, 0.25f, 0.375f, 0.5f, 1.0f };
        const auto sync = juce::jlimit (0, 6, (int) get (preSync));
        s.preDelay = sync > 0 && bpm > 20.0 ? juce::jmin (0.5f, beats[sync] * 60.0f / (float) bpm) : get (preDelay);
        s.early = get (early);
        s.density = get (density);
        s.lowDecay = get (lowDecay);
        s.highDecay = get (highDecay);
        s.lowCut = get (lowCut);
        s.highCut = get (highCut);
        s.motion = get (motion);
        s.width = get (width);
        s.duck = get (duck);
        s.shimmer = get (shimmer);
        s.freeze = get (freeze) > 0.5f;
        s.mix = get (mix);
        return s;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0)
            return;
        auto bpm = 120.0;
        if (auto* head = getPlayHead())
            if (const auto at = head->getPosition())
                bpm = at->getBpm().orFallback (120.0);
        engine_.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples(), settings (bpm));
        level_.store (engine_.level(), std::memory_order_relaxed);
    }

    /** 지금 울리는 크기 (화면용) */
    float level() const { return level_.load (std::memory_order_relaxed); }

private:
    /** 섞는 양과 붙잡기는 곡에서 맞춰 둔 것이라 프리셋이 건드리지 않는다 (버스에서는 늘 100%) */
    bool keepsOnPreset (const own::Knob& k) const override { return juce::String (k.id) == "mix" || juce::String (k.id) == "freeze"; }

    Engine engine_;
    std::atomic<float> level_ { 0.0f };
};

} // namespace pd::reverb
