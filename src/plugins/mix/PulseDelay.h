#pragma once

#include "../OwnProcessor.h"
#include "Delay.h"

namespace pd::mix
{

/** 박자의 길이 (4분음표 = 1) */
struct Beats
{
    static std::vector<const char*> names() { return { "1/32", "1/16 셋잇단", "1/16", "1/8 셋잇단", "1/16 점", "1/8", "1/4 셋잇단", "1/8 점", "1/4", "1/4 점", "1/2", "1/2 점", "1마디" }; }
    static float length (int i)
    {
        static constexpr float all[] = { 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.375f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
        return all[(size_t) std::clamp (i, 0, (int) std::size (all) - 1)];
    }
};

/** Pulse Delay: 박자에 맞춘 메아리. 좌우로 튀기 · 테이프 · 거꾸로 · 번지기 · 비키기 · 붙잡기 (Delay.h). */
class PulseDelayProcessor final : public own::Processor
{
public:
    enum { style, sync, beatLeft, beatRight, left, right, feedback, bounce, lowCut, highCut, drive, wow, blur, duck, width, freeze, mix };

    static std::vector<own::Knob> table()
    {
        using U = own::Knob::Unit;
        auto other = Beats::names();
        other.insert (other.begin(), "왼쪽과 같이");
        return {
            { "style", "방식", 0, 2, 0, U::plain, 0, { "깨끗하게", "테이프", "거꾸로" } },
            { "sync", "박자에 맞추기", 0, 1, 1, U::plain, 0, {}, true },
            { "beat", "왼쪽 박자", 0, 12, 7, U::plain, 0, Beats::names() },
            { "beat2", "오른쪽 박자", 0, 13, 0, U::plain, 0, other },
            { "time", "왼쪽 시간", 0.005f, 3, 0.35f, U::seconds, 0.35f },
            { "time2", "오른쪽 시간", 0, 3, 0, U::seconds, 0.35f, {}, false, "왼쪽과 같이" },
            { "feedback", "되풀이", 0, 1.05f, 0.35f, U::percent },
            { "bounce", "좌우로 튀기", 0, 1, 0, U::percent },
            { "lowcut", "저음 자르기", 20, 2000, 150, U::hertz, 200 },
            { "highcut", "고음 자르기", 500, 20000, 6500, U::hertz, 5000 },
            { "drive", "거칠게", 0, 1, 0, U::percent },
            { "wow", "흔들림", 0, 1, 0, U::percent },
            { "blur", "번지기", 0, 1, 0, U::percent },
            { "duck", "비키기", 0, 1, 0, U::percent },
            { "width", "폭", 0, 1.5f, 1, U::percent },
            { "freeze", "붙잡기", 0, 1, 0, U::plain, 0, {}, true },
            { "mix", "섞기", 0, 1, 0.22f, U::percent },
        };
    }
    static std::vector<own::Preset> presets()
    {
        // 박자: 2 = 1/16, 4 = 1/16 점, 5 = 1/8, 7 = 1/8 점, 8 = 1/4, 10 = 1/2, 12 = 1마디. 오른쪽은 하나씩 밀린다 (0 = 왼쪽과 같이)
        return {
            { "점 8분 · 기본", { { "beat", 7 }, { "feedback", 0.35f } } },
            { "보컬 · 4분, 노래할 때 비키기", { { "beat", 8 }, { "feedback", 0.38f }, { "duck", 0.6f }, { "lowcut", 250 }, { "highcut", 5500 } } },
            { "보컬 · 짧게 두 겹", { { "sync", 0 }, { "time", 0.095f }, { "time2", 0.125f }, { "feedback", 0.08f }, { "highcut", 9000 }, { "width", 1.2f } } },
            { "보컬 · 마지막 말만 길게", { { "beat", 8 }, { "beat2", 8 }, { "bounce", 0.6f }, { "feedback", 0.62f }, { "duck", 0.85f }, { "lowcut", 300 }, { "blur", 0.25f } } },
            { "보컬로이드 · 통통", { { "beat", 5 }, { "bounce", 1 }, { "feedback", 0.32f }, { "duck", 0.4f }, { "lowcut", 350 }, { "highcut", 9000 } } },
            { "좌우로 튀기 · 8분", { { "beat", 5 }, { "bounce", 1 }, { "feedback", 0.5f } } },
            { "좌우로 튀기 · 점 8분", { { "beat", 7 }, { "bounce", 1 }, { "feedback", 0.48f } } },
            { "좌우 다른 박자", { { "beat", 7 }, { "beat2", 9 }, { "feedback", 0.4f }, { "width", 1.2f } } },
            { "기타 · 바로 붙는 메아리", { { "style", 1 }, { "sync", 0 }, { "time", 0.105f }, { "feedback", 0.12f }, { "drive", 0.3f }, { "highcut", 4500 } } },
            { "기타 · 낡은 테이프", { { "style", 1 }, { "sync", 0 }, { "time", 0.38f }, { "feedback", 0.45f }, { "drive", 0.45f }, { "wow", 0.35f }, { "highcut", 3200 }, { "lowcut", 200 } } },
            { "기타 · 하늘", { { "beat", 7 }, { "beat2", 9 }, { "feedback", 0.55f }, { "blur", 0.7f }, { "wow", 0.2f }, { "highcut", 7000 } } },
            { "신스 · 넓은 16분", { { "beat", 2 }, { "beat2", 5 }, { "feedback", 0.35f }, { "width", 1.4f }, { "highcut", 9000 } } },
            { "신스 · 끝없이 번지기", { { "beat", 8 }, { "feedback", 0.8f }, { "blur", 1 }, { "wow", 0.3f }, { "duck", 0.3f }, { "lowcut", 300 }, { "highcut", 5000 } } },
            { "하우스 · 스탭", { { "beat", 7 }, { "bounce", 0.7f }, { "feedback", 0.55f }, { "lowcut", 400 }, { "highcut", 4500 }, { "duck", 0.35f } } },
            { "개러지 · 어두운 메아리", { { "beat", 4 }, { "beat2", 8 }, { "feedback", 0.42f }, { "lowcut", 300 }, { "highcut", 2600 }, { "drive", 0.25f } } },
            { "덥 · 돌고 도는", { { "style", 1 }, { "beat", 7 }, { "feedback", 0.88f }, { "drive", 0.6f }, { "wow", 0.25f }, { "lowcut", 350 }, { "highcut", 2400 }, { "duck", 0.2f } } },
            { "거꾸로 · 1박", { { "style", 2 }, { "beat", 8 }, { "feedback", 0.35f }, { "blur", 0.3f } } },
            { "거꾸로 · 1마디", { { "style", 2 }, { "beat", 12 }, { "feedback", 0.25f }, { "blur", 0.4f }, { "width", 1.3f } } },
            { "로파이 · 흔들리는", { { "style", 1 }, { "beat", 5 }, { "feedback", 0.4f }, { "wow", 0.9f }, { "drive", 0.5f }, { "highcut", 2800 }, { "lowcut", 400 } } },
            { "넓게 벌리기", { { "sync", 0 }, { "time", 0.012f }, { "time2", 0.021f }, { "feedback", 0 }, { "highcut", 12000 }, { "width", 1.5f } } },
        };
    }

    PulseDelayProcessor() : own::Processor ("pulse-delay", "Pulse Delay", false, table(), presets()) {}

    void prepareToPlay (double rate, int) override { engine_.prepare (rate); }
    void reset() override { engine_.clear(); }
    double getTailLengthSeconds() const override
    {
        if (get (freeze) > 0.5f || get (feedback) > 0.97f)
            return 60.0;
        // 60 dB 가 줄 때까지 도는 횟수
        const auto s = settings (bpm_.load (std::memory_order_relaxed));
        return juce::jmin (60.0, (double) juce::jmax (s.left, s.right) * (1.0 + 3.0 / juce::jmax (0.02, -std::log10 (juce::jmax (0.01, (double) s.feedback)))));
    }

    double sleepsAfter() const override // 메아리 사이의 틈보다 넉넉히 길게 (거꾸로는 두 배까지 늦게 나온다)
    {
        const auto s = settings (bpm_.load (std::memory_order_relaxed));
        return 0.5 + 3.0 * (double) juce::jmax (s.left, s.right);
    }

    Delay::Settings settings (double bpm) const
    {
        Delay::Settings s;
        s.style = (int) get (style);
        if (get (sync) > 0.5f)
        {
            const auto one = 60.0f / (float) juce::jlimit (20.0, 400.0, bpm);
            const auto other = (int) get (beatRight);
            s.left = Beats::length ((int) get (beatLeft)) * one;
            s.right = other == 0 ? s.left : Beats::length (other - 1) * one;
        }
        else
        {
            s.left = get (left);
            s.right = get (right) < 0.001f ? s.left : get (right);
        }
        // 느린 곡의 긴 박자는 들어갈 때까지 반으로 줄인다
        while (s.left > Delay::longest) s.left *= 0.5f;
        while (s.right > Delay::longest) s.right *= 0.5f;
        s.feedback = get (feedback);
        s.bounce = get (bounce);
        s.lowCut = get (lowCut);
        s.highCut = get (highCut);
        s.drive = get (drive);
        s.wow = get (wow);
        s.blur = get (blur);
        s.duck = get (duck);
        s.width = get (width);
        s.freeze = get (freeze) > 0.5f;
        s.mix = get (mix);
        return s;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0)
            return;
        if (auto* head = getPlayHead())
            if (const auto at = head->getPosition())
                bpm_.store (at->getBpm().orFallback (120.0), std::memory_order_relaxed);
        engine_.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples(), settings (bpm_.load (std::memory_order_relaxed)));
    }
    double bpm() const { return bpm_.load (std::memory_order_relaxed); }

private:
    bool keepsOnPreset (const own::Knob& k) const override { return juce::String (k.id) == "mix" || juce::String (k.id) == "freeze"; }

    Delay engine_;
    std::atomic<double> bpm_ { 120.0 };
};

} // namespace pd::mix
