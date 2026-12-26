#pragma once

#include "../OwnProcessor.h"
#include "Eq.h"
#include "Tap.h"
#include <deque>

namespace pd::mix
{

/** Pulse EQ: 대역 여덟 개. 저마다 늘 그대로이거나, 소리가 커질 때만 움직이거나, 가운데나 양옆만 고친다 (Eq.h). */
class PulseEqProcessor final : public own::Processor
{
public:
    static constexpr int bands = Equalizer::bands;
    enum Part { on, kind, freq, gain, width, slope, range, threshold, where, numParts };
    enum { output = bands * numParts, level, numKnobs };
    static constexpr int index (int band, int part) { return band * numParts + part; }

    static const std::vector<own::Knob>& table()
    {
        static const std::vector<own::Knob> all = []
        {
            using U = own::Knob::Unit;
            static std::deque<std::string> texts; // 손잡이 표는 글자를 가리키기만 한다
            const auto keep = [] (const juce::String& s) { texts.push_back (s.toStdString()); return texts.back().c_str(); };
            struct Start { float on, kind, freq, width, slope; };
            static constexpr Start starts[bands] = { { 0, BandSettings::lowCut, 30, 0.71f, 2 },   { 1, BandSettings::lowShelf, 110, 0.71f, 1 }, { 1, BandSettings::bell, 280, 1.0f, 1 },
                                                     { 1, BandSettings::bell, 750, 1.0f, 1 },     { 1, BandSettings::bell, 2000, 1.0f, 1 },     { 1, BandSettings::bell, 4500, 1.0f, 1 },
                                                     { 1, BandSettings::highShelf, 9000, 0.71f, 1 }, { 0, BandSettings::highCut, 18000, 0.71f, 1 } };
            std::vector<own::Knob> k;
            for (int b = 0; b < bands; ++b)
            {
                const auto id = [&] (const char* name) { return keep ("b" + juce::String (b + 1) + "_" + name); };
                const auto label = [&] (const char* name) { return keep (juce::String (b + 1) + juce::String::fromUTF8 ("번 ") + juce::String::fromUTF8 (name)); };
                const auto& s = starts[b];
                k.push_back ({ id ("on"), label ("켜기"), 0, 1, s.on, U::plain, 0, {}, true });
                k.push_back ({ id ("kind"), label ("종류"), 0, 6, s.kind, U::plain, 0, { "봉우리", "저음 전체", "고음 전체", "저음 자르기", "고음 자르기", "한 음만 빼기", "기울이기" } });
                k.push_back ({ id ("freq"), label ("자리"), 20, 20000, s.freq, U::hertz, 640 });
                k.push_back ({ id ("gain"), label ("크기"), -24, 24, 0, U::db });
                k.push_back ({ id ("q"), label ("좁게"), 0.1f, 24, s.width, U::plain, 1.0f });
                k.push_back ({ id ("slope"), label ("가파름"), 0, 4, s.slope, U::plain, 0, { "6 dB", "12 dB", "24 dB", "36 dB", "48 dB" } });
                k.push_back ({ id ("range"), label ("움직임"), -24, 24, 0, U::db });
                k.push_back ({ id ("threshold"), label ("움직이는 크기"), -60, 0, -60, U::db, 0, {}, false, "저절로" });
                k.push_back ({ id ("where"), label ("어디를"), 0, 2, 0, U::plain, 0, { "전체", "가운데", "양옆" } });
            }
            k.push_back ({ "output", "내보내는 크기", -24, 24, 0, U::db });
            k.push_back ({ "level", "크기 맞추기", 0, 1, 1, U::plain, 0, {}, true });
            k.push_back ({ "key", "다른 트랙에 맞춰", 0, 1, 0, U::plain, 0, {}, true });
            return k;
        }();
        return all;
    }
    static constexpr int key = numKnobs;

    static std::vector<own::Preset> presets();

    PulseEqProcessor() : own::Processor ("pulse-eq", "Pulse EQ", false, table(), presets(), true) {}

    void prepareToPlay (double rate, int) override
    {
        rate_ = rate;
        engine_.prepare (rate);
    }
    void reset() override { engine_.clear(); }

    BandSettings band (int b) const
    {
        BandSettings s;
        s.on = get (index (b, on)) > 0.5f;
        s.kind = (int) get (index (b, kind));
        s.freq = get (index (b, freq));
        s.gain = get (index (b, gain));
        s.q = get (index (b, width));
        s.slope = (int) get (index (b, slope));
        s.range = get (index (b, range));
        s.threshold = get (index (b, threshold));
        s.where = (int) get (index (b, where));
        return s;
    }
    Equalizer::Settings settings() const
    {
        Equalizer::Settings s;
        for (int b = 0; b < bands; ++b)
            s.band[(size_t) b] = band (b);
        s.output = get (output);
        s.level = get (level) > 0.5f;
        s.listen = listen_.load (std::memory_order_relaxed);
        return s;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (buffer.getNumChannels() < 2 || n == 0)
            return;
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        before_.push (l, r, n);
        const auto keyed = get (key) > 0.5f && buffer.getNumChannels() >= 4;
        engine_.process (l, r, n, settings(), keyed ? buffer.getReadPointer (2) : nullptr, keyed ? buffer.getReadPointer (3) : nullptr);
        after_.push (l, r, n);
        for (int b = 0; b < bands; ++b)
            offsets_[(size_t) b].store (engine_.offset (b), std::memory_order_relaxed);
    }

    // ---- 화면 ----
    double rate() const { return rate_; }
    Tap& before() { return before_; }
    Tap& after() { return after_; }
    /** 움직이는 대역이 지금 더한 양 (dB) */
    float offset (int b) const { return offsets_[(size_t) b].load (std::memory_order_relaxed); }
    /** 이 대역만 들어 보기 (-1 = 끝) */
    void listenTo (int b) { listen_.store (b, std::memory_order_relaxed); }

private:
    Equalizer engine_;
    std::atomic<double> rate_ { 48000.0 };
    Tap before_, after_;
    std::array<std::atomic<float>, bands> offsets_ {};
    std::atomic<int> listen_ { -1 };
};

inline std::vector<own::Preset> PulseEqProcessor::presets()
{
    // 종류: 0 봉우리 1 저음 전체 2 고음 전체 3 저음 자르기 4 고음 자르기 5 한 음만 빼기 6 기울이기 · 어디를: 1 가운데 2 양옆
    return {
        { "처음 그대로", {} },
        { "보컬 · 또렷하게", { { "b1_on", 1 }, { "b1_freq", 90 }, { "b3_freq", 280 }, { "b3_gain", -2.5f }, { "b5_freq", 3200 }, { "b5_gain", 2.5f }, { "b5_q", 0.8f }, { "b7_freq", 11000 }, { "b7_gain", 2.5f } } },
        { "보컬 · 답답함 걷기", { { "b1_on", 1 }, { "b1_freq", 100 }, { "b3_freq", 350 }, { "b3_gain", -4 }, { "b3_q", 1.2f }, { "b4_freq", 800 }, { "b4_gain", -1.5f }, { "b7_gain", 1.5f } } },
        { "보컬 · 밝게, 치찰음은 눌러서", { { "b1_on", 1 }, { "b1_freq", 90 }, { "b6_freq", 7000 }, { "b6_q", 2 }, { "b6_range", -6 }, { "b7_freq", 12000 }, { "b7_gain", 3 } } },
        { "보컬로이드 · 부드럽게", { { "b1_on", 1 }, { "b1_freq", 120 }, { "b3_freq", 220 }, { "b3_gain", 1.5f }, { "b5_freq", 3000 }, { "b5_q", 1.4f }, { "b5_range", -5 }, { "b6_freq", 7500 }, { "b6_q", 1.8f }, { "b6_range", -6 } } },
        { "랩 · 앞으로", { { "b1_on", 1 }, { "b1_freq", 85 }, { "b3_freq", 240 }, { "b3_gain", -2 }, { "b4_freq", 1100 }, { "b4_gain", 1.5f }, { "b5_freq", 3800 }, { "b5_gain", 3 }, { "b5_q", 0.9f } } },
        { "킥 · 묵직하고 딱 맞게", { { "b1_on", 1 }, { "b1_freq", 28 }, { "b2_kind", 0 }, { "b2_freq", 58 }, { "b2_gain", 4 }, { "b2_q", 1.2f }, { "b3_freq", 320 }, { "b3_gain", -5 }, { "b5_freq", 3500 }, { "b5_gain", 3 } } },
        { "스네어 · 몸통과 딱", { { "b1_on", 1 }, { "b1_freq", 90 }, { "b3_freq", 200 }, { "b3_gain", 3 }, { "b3_q", 1.4f }, { "b4_freq", 480 }, { "b4_gain", -3 }, { "b4_q", 1.2f }, { "b6_freq", 5000 }, { "b6_gain", 3 }, { "b6_q", 0.8f } } },
        { "하이햇 · 깨끗하게", { { "b1_on", 1 }, { "b1_freq", 350 }, { "b6_freq", 8000 }, { "b6_gain", 1.5f }, { "b6_q", 0.7f } } },
        { "드럼 전체 · 또렷하게", { { "b2_freq", 70 }, { "b2_gain", 1.5f }, { "b3_freq", 350 }, { "b3_gain", -2.5f }, { "b3_q", 0.8f }, { "b7_freq", 8000 }, { "b7_gain", 2 } } },
        { "베이스 · 작은 스피커에서도", { { "b1_on", 1 }, { "b1_freq", 30 }, { "b2_freq", 80 }, { "b2_gain", 1.5f }, { "b3_freq", 250 }, { "b3_gain", -2 }, { "b4_freq", 900 }, { "b4_gain", 3 }, { "b4_q", 0.9f }, { "b8_on", 1 }, { "b8_freq", 9000 } } },
        { "베이스 · 킥이 칠 때만 비키기", { { "b1_on", 1 }, { "b1_freq", 30 }, { "b2_kind", 0 }, { "b2_freq", 62 }, { "b2_q", 0.9f }, { "b2_range", -9 }, { "b2_threshold", -30 }, { "key", 1 } } },
        { "일렉기타 · 뒤에 앉히기", { { "b1_on", 1 }, { "b1_freq", 100 }, { "b3_freq", 300 }, { "b3_gain", -2 }, { "b5_freq", 2500 }, { "b5_gain", -1.5f }, { "b8_on", 1 }, { "b8_freq", 9500 } } },
        { "통기타 · 손끝이 보이게", { { "b1_on", 1 }, { "b1_freq", 80 }, { "b3_freq", 200 }, { "b3_gain", -2.5f }, { "b7_freq", 9000 }, { "b7_gain", 2.5f } } },
        { "피아노 · 맑게", { { "b1_on", 1 }, { "b1_freq", 40 }, { "b3_freq", 300 }, { "b3_gain", -2 }, { "b5_freq", 3000 }, { "b5_gain", 1.5f }, { "b7_freq", 10000 }, { "b7_gain", 1.5f } } },
        { "현악 · 부드러운 공기", { { "b1_on", 1 }, { "b1_freq", 60 }, { "b5_freq", 2800 }, { "b5_gain", -1.5f }, { "b7_freq", 9500 }, { "b7_gain", 2 } } },
        { "패드 · 노래에 자리 내주기", { { "b1_on", 1 }, { "b1_freq", 120 }, { "b4_freq", 900 }, { "b4_gain", -2 }, { "b4_where", 1 }, { "b5_freq", 2800 }, { "b5_gain", -3.5f }, { "b5_q", 0.7f }, { "b5_where", 1 } } },
        { "리드 신스 · 앞으로", { { "b1_on", 1 }, { "b1_freq", 100 }, { "b5_freq", 2200 }, { "b5_gain", 2 }, { "b6_freq", 5000 }, { "b6_gain", 1.5f } } },
        { "쏘는 소리만 눌러 두기", { { "b5_freq", 3000 }, { "b5_q", 1.2f }, { "b5_range", -6 }, { "b6_freq", 6500 }, { "b6_q", 1.2f }, { "b6_range", -6 } } },
        { "마스터 · 살짝 웃는 곡선", { { "b2_freq", 90 }, { "b2_gain", 1 }, { "b4_freq", 700 }, { "b4_gain", -0.7f }, { "b4_q", 0.6f }, { "b7_freq", 10000 }, { "b7_gain", 1.2f } } },
        { "마스터 · 저음은 가운데로", { { "b1_on", 1 }, { "b1_freq", 110 }, { "b1_where", 2 } } },
        { "마스터 · 양옆을 밝게", { { "b7_freq", 8000 }, { "b7_gain", 2.5f }, { "b7_where", 2 } } },
        { "밝은 쪽으로 기울이기", { { "b4_kind", 6 }, { "b4_freq", 900 }, { "b4_gain", 2.5f } } },
        { "어두운 쪽으로 기울이기", { { "b4_kind", 6 }, { "b4_freq", 900 }, { "b4_gain", -2.5f } } },
        { "전화기", { { "b1_on", 1 }, { "b1_freq", 400 }, { "b1_slope", 4 }, { "b5_freq", 1500 }, { "b5_gain", 4 }, { "b8_on", 1 }, { "b8_freq", 3200 }, { "b8_slope", 4 } } },
        { "낡은 라디오", { { "b1_on", 1 }, { "b1_freq", 250 }, { "b4_freq", 900 }, { "b4_gain", 5 }, { "b4_q", 1.4f }, { "b8_on", 1 }, { "b8_freq", 5000 }, { "b8_slope", 2 } } },
        { "옆방에서 들리게", { { "b2_freq", 120 }, { "b2_gain", 2 }, { "b8_on", 1 }, { "b8_freq", 700 }, { "b8_slope", 2 } } },
        { "물속", { { "b8_on", 1 }, { "b8_freq", 400 }, { "b8_slope", 4 }, { "b8_q", 1.6f } } },
    };
}

} // namespace pd::mix
