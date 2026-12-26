#pragma once

#include "PulseDelay.h"
#include "Shape.h"

namespace pd::mix
{

/** Pulse Shape: 박자마다 되풀이되는 곡선을 그려 음량 · 필터 · 좌우를 움직인다 (Shape.h). */
class PulseShapeProcessor final : public own::Processor
{
public:
    enum { length, volume, filter, highpass, ring, pan, smooth, shift, mix, key, sensitivity };

    /** 곡선의 꼭짓점. y: 1 = 그대로, 0 = 다 줄임. bend 는 다음 점까지의 휘어짐 (-1 빨리 … 1 늦게) */
    struct Node { float x = 0, y = 1, bend = 0; };
    using Nodes = std::vector<Node>;

    static std::vector<const char*> lengthNames() { return { "1/32", "1/16", "1/8", "1/8 점", "1/4", "1/4 점", "1/2", "1마디", "2마디", "4마디" }; }
    static double beats (int i)
    {
        static constexpr double all[] = { 0.125, 0.25, 0.5, 0.75, 1, 1.5, 2, 4, 8, 16 };
        return all[(size_t) std::clamp (i, 0, (int) std::size (all) - 1)];
    }

    static std::vector<own::Knob> table()
    {
        using U = own::Knob::Unit;
        return {
            { "length", "한 바퀴", 0, 9, 4, U::plain, 0, lengthNames() },
            { "volume", "음량", 0, 1, 1, U::percent },
            { "filter", "필터", 0, 1, 0, U::percent },
            { "highpass", "아래를 자르기", 0, 1, 0, U::plain, 0, {}, true },
            { "ring", "필터 울림", 0, 1, 0.2f, U::percent },
            { "pan", "좌우", -1, 1, 0, U::percent },
            { "smooth", "부드럽게", 0.0005f, 0.12f, 0.004f, U::seconds, 0.012f },
            { "shift", "앞뒤로 밀기", -0.5f, 0.5f, 0, U::percent },
            { "mix", "섞기", 0, 1, 1, U::percent },
            { "key", "다른 트랙이 칠 때마다", 0, 1, 0, U::plain, 0, {}, true },
            { "sensitivity", "알아듣는 정도", 0, 1, 0.5f, U::percent },
        };
    }

    struct Drawn { const char* name; std::vector<std::pair<const char*, float>> values; Nodes nodes; };
    static const std::vector<Drawn>& shapes()
    {
        // 한 바퀴: 1 = 1/16, 2 = 1/8, 4 = 1/4, 6 = 1/2, 7 = 1마디, 9 = 4마디
        static const auto steps = [] (std::initializer_list<int> on, float hold)
        {
            Nodes n;
            const auto count = (float) on.size();
            auto i = 0.0f;
            for (const auto s : on)
            {
                n.push_back ({ i / count, s != 0 ? 1.0f : 0.0f, 0 });
                n.push_back ({ (i + hold) / count, s != 0 ? 1.0f : 0.0f, 0 });
                if (hold < 0.999f)
                {
                    n.push_back ({ (i + hold) / count, 0, 0 });
                    n.push_back ({ (i + 1.0f) / count, 0, 0 });
                }
                i += 1.0f;
            }
            n.back().x = 1.0f;
            return n;
        };
        static const Nodes wave { { 0, 1, 0.45f }, { 0.25f, 0.5f, -0.45f }, { 0.5f, 0, 0.45f }, { 0.75f, 0.5f, -0.45f }, { 1, 1, 0 } };
        static const std::vector<Drawn> all {
            { "펌핑 · 킥에 비켜 주기", { { "length", 4 } }, { { 0, 0, 0 }, { 0.10f, 0.02f, 0.25f }, { 0.55f, 1, 0 }, { 1, 1, 0 } } },
            { "펌핑 · 깊게", { { "length", 4 } }, { { 0, 0, 0.35f }, { 0.85f, 1, 0 }, { 1, 1, 0 } } },
            { "펌핑 · 살짝", { { "length", 4 }, { "volume", 0.45f } }, { { 0, 0, -0.2f }, { 0.5f, 1, 0 }, { 1, 1, 0 } } },
            { "펌핑 · 8분", { { "length", 2 } }, { { 0, 0, 0.1f }, { 0.6f, 1, 0 }, { 1, 1, 0 } } },
            { "펌핑 · 투스텝 개러지", { { "length", 7 } }, { { 0, 0, 0.2f }, { 0.13f, 1, 0 }, { 0.625f, 1, 0 }, { 0.625f, 0, 0.2f }, { 0.75f, 1, 0 }, { 1, 1, 0 } } },
            { "펌핑 · 필터로만", { { "length", 4 }, { "volume", 0.15f }, { "filter", 0.62f } }, { { 0, 0, 0.2f }, { 0.7f, 1, 0 }, { 1, 1, 0 } } },
            { "킥 트랙이 칠 때마다 비키기", { { "length", 4 }, { "key", 1 } }, { { 0, 0, 0 }, { 0.08f, 0.02f, 0.25f }, { 0.6f, 1, 0 }, { 1, 1, 0 } } },
            { "끊기 · 16분", { { "length", 2 } }, steps ({ 1, 1 }, 0.5f) },
            { "끊기 · 트랜스", { { "length", 7 } }, steps ({ 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 1, 0, 1, 1, 0 }, 0.7f) },
            { "끊기 · 점점 잘게", { { "length", 7 } }, { { 0, 1, 0 }, { 0.2f, 1, 0 }, { 0.2f, 0, 0 }, { 0.25f, 0, 0 }, { 0.25f, 1, 0 }, { 0.45f, 1, 0 }, { 0.45f, 0, 0 }, { 0.5f, 0, 0 }, { 0.5f, 1, 0 }, { 0.59f, 1, 0 }, { 0.59f, 0, 0 }, { 0.625f, 0, 0 },
                                                          { 0.625f, 1, 0 }, { 0.71f, 1, 0 }, { 0.71f, 0, 0 }, { 0.75f, 0, 0 }, { 0.75f, 1, 0 }, { 0.79f, 1, 0 }, { 0.79f, 0, 0 }, { 0.8125f, 0, 0 }, { 0.8125f, 1, 0 }, { 0.85f, 1, 0 }, { 0.85f, 0, 0 },
                                                          { 0.875f, 0, 0 }, { 0.875f, 1, 0 }, { 0.915f, 1, 0 }, { 0.915f, 0, 0 }, { 0.9375f, 0, 0 }, { 0.9375f, 1, 0 }, { 0.975f, 1, 0 }, { 0.975f, 0, 0 }, { 1, 0, 0 } } },
            { "짧게 끊어 치기", { { "length", 2 } }, { { 0, 1, 0 }, { 0.32f, 1, -0.3f }, { 0.55f, 0, 0 }, { 1, 0, 0 } } },
            { "떨림 · 부드럽게", { { "length", 2 }, { "volume", 0.5f }, { "smooth", 0.012f } }, wave },
            { "좌우로 오가기", { { "length", 6 }, { "volume", 0 }, { "pan", 0.8f }, { "smooth", 0.02f } }, wave },
            { "필터 여닫기 · 1마디", { { "length", 7 }, { "volume", 0 }, { "filter", 0.7f }, { "ring", 0.35f }, { "smooth", 0.02f } }, wave },
            { "필터 · 톱니 8분", { { "length", 2 }, { "volume", 0 }, { "filter", 0.65f }, { "ring", 0.5f } }, { { 0, 1, -0.4f }, { 1, 0, 0 } } },
            { "점점 차오르기 · 4마디", { { "length", 9 }, { "volume", 0.6f }, { "filter", 0.75f }, { "smooth", 0.02f } }, { { 0, 0, 0.4f }, { 1, 1, 0 } } },
            { "점점 멀어지기 · 4마디", { { "length", 9 }, { "volume", 0.7f }, { "filter", 0.7f }, { "smooth", 0.02f } }, { { 0, 1, 0.3f }, { 1, 0, 0 } } },
            { "거꾸로 빨려 들기", { { "length", 4 } }, { { 0, 0, 0.55f }, { 0.94f, 1, 0 }, { 0.96f, 0, 0 }, { 1, 0, 0 } } },
            { "아래를 걷어 내며 오르기", { { "length", 9 }, { "volume", 0 }, { "filter", 0.6f }, { "highpass", 1 }, { "smooth", 0.02f } }, { { 0, 1, 0.3f }, { 0.97f, 0, 0 }, { 1, 0, 0 } } },
        };
        return all;
    }
    static std::vector<own::Preset> presets()
    {
        std::vector<own::Preset> out;
        for (const auto& s : shapes())
        {
            own::Preset p;
            p.name = juce::String::fromUTF8 (s.name);
            for (const auto& [id, v] : s.values)
                p.values.push_back ({ id, v });
            out.push_back (std::move (p));
        }
        return out;
    }

    PulseShapeProcessor() : own::Processor ("pulse-shape", "Pulse Shape", false, table(), presets(), true) { setNodes (shapes().front().nodes); }

    /** 곡선의 값 (화면과 소리가 같은 것을 쓴다) */
    static float curve (const Nodes& nodes, float x)
    {
        if (nodes.empty())
            return 1.0f;
        if (x <= nodes.front().x)
            return nodes.front().y;
        for (size_t i = 0; i + 1 < nodes.size(); ++i)
        {
            const auto &a = nodes[i], &b = nodes[i + 1];
            if (x < b.x)
            {
                const auto t = (x - a.x) / juce::jmax (1.0e-6f, b.x - a.x);
                return a.y + (b.y - a.y) * std::pow (t, std::exp2 (a.bend * 3.0f));
            }
        }
        return nodes.back().y;
    }

    const Nodes& nodes() const { return nodes_; }
    void setNodes (Nodes n)
    {
        std::stable_sort (n.begin(), n.end(), [] (const Node& a, const Node& b) { return a.x < b.x; });
        for (auto& p : n)
            p = { juce::jlimit (0.0f, 1.0f, p.x), juce::jlimit (0.0f, 1.0f, p.y), juce::jlimit (-1.0f, 1.0f, p.bend) };
        nodes_ = std::move (n);
        // 소리 스레드가 읽는 칸은 건드리지 않고 다음 칸에 적은 뒤 바꾼다
        const auto next = (live_.load (std::memory_order_relaxed) + 1) % (int) slots_.size();
        for (int i = 0; i <= Shaper::points; ++i)
            slots_[(size_t) next][(size_t) i] = curve (nodes_, (float) i / (float) Shaper::points);
        live_.store (next, std::memory_order_release);
    }

    void prepareToPlay (double rate, int) override { engine_.prepare (rate); }
    void reset() override { engine_.clear(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (buffer.getNumChannels() < 2 || n == 0)
            return;
        auto bpm = 120.0, beat = 0.0;
        auto playing = false;
        if (auto* head = getPlayHead())
            if (const auto at = head->getPosition())
            {
                bpm = at->getBpm().orFallback (120.0);
                beat = at->getPpqPosition().orFallback (0.0);
                playing = at->getIsPlaying();
            }
        Shaper::Settings s;
        s.beats = beats ((int) get (length));
        s.volume = get (volume);
        s.filter = get (filter);
        s.highpass = get (highpass) > 0.5f;
        s.ring = get (ring);
        s.pan = get (pan);
        s.smooth = get (smooth);
        s.shift = get (shift);
        s.mix = get (mix);
        s.sensitivity = get (sensitivity);
        const auto keyed = get (key) > 0.5f && buffer.getNumChannels() >= 4;
        s.trigger = keyed ? Shaper::hit : Shaper::beat;
        engine_.process (buffer.getWritePointer (0), buffer.getWritePointer (1), keyed ? buffer.getReadPointer (2) : nullptr, keyed ? buffer.getReadPointer (3) : nullptr, n, s,
                         slots_[(size_t) live_.load (std::memory_order_acquire)], beat, bpm, playing);
        position_.store (engine_.position(), std::memory_order_relaxed);
    }
    /** 지금 곡선의 어디인가 (0…1, 멈췄으면 -1) */
    float position() const { return position_.load (std::memory_order_relaxed); }

    static juce::String text (const Nodes& nodes)
    {
        juce::StringArray all;
        for (const auto& n : nodes)
            all.add (juce::String (n.x, 4) + "," + juce::String (n.y, 4) + "," + juce::String (n.bend, 3));
        return all.joinIntoString (";");
    }
    static Nodes read (const juce::String& s)
    {
        Nodes out;
        for (const auto& one : juce::StringArray::fromTokens (s, ";", {}))
        {
            const auto v = juce::StringArray::fromTokens (one, ",", {});
            if (v.size() >= 2 && out.size() < 128)
                out.push_back ({ v[0].getFloatValue(), v[1].getFloatValue(), v.size() > 2 ? v[2].getFloatValue() : 0.0f });
        }
        return out;
    }

private:
    void presetChosen (int i) override { setNodes (shapes()[(size_t) i].nodes); }
    void saveMore (juce::XmlElement& x) override { x.setAttribute ("curve", text (nodes_)); }
    void loadMore (const juce::XmlElement& x) override
    {
        if (auto n = read (x.getStringAttribute ("curve")); n.size() >= 2)
            setNodes (std::move (n));
    }

    Shaper engine_;
    Nodes nodes_;
    std::array<Shaper::Curve, 4> slots_ {};
    std::atomic<int> live_ { 0 };
    std::atomic<float> position_ { -1.0f };
};

} // namespace pd::mix
