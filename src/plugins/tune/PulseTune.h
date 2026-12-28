#pragma once

#include "../OwnProcessor.h"
#include "Retune.h"
#include <memory>
#include <vector>

namespace pd::tune
{

/** Pulse Tune: 노래의 음정을 키 · 스케일의 가장 가까운 음으로 (Retune.h). 목소리의 굵기는 그대로 두고 음만 옮긴다.
    모노로 처리해 두 채널에 같이 내보낸다. */
class PulseTuneProcessor final : public own::Processor
{
public:
    // 앞의 여덟은 예전 판의 순서 · 이름 · 범위 그대로 (저장된 곡과 오토메이션이 그대로 맞는다)
    enum { root, scale, amount, speed, hold, offset, reference, live, vibrato, shift, formant, mix };

    static juce::StringArray scaleNames()
    {
        juce::StringArray names;
        const auto all = table(); // 줄 안에서 바로 쓰면 도는 동안 이미 지워져 있다
        for (const auto* n : all[scale].choices)
            names.add (juce::String::fromUTF8 (n));
        return names;
    }
    /** 스케일의 반음 (근음 0 기준) */
    static std::vector<int> scaleDegrees (int index)
    {
        switch (index)
        {
            case 1: return { 0, 2, 4, 5, 7, 9, 11 };
            case 2: return { 0, 2, 3, 5, 7, 8, 10 };
            case 3: return { 0, 2, 3, 5, 7, 8, 11 };
            case 4: return { 0, 2, 4, 7, 9 };
            case 5: return { 0, 3, 5, 7, 10 };
            case 6: return { 0, 3, 5, 6, 7, 10 };
            case 7: return { 0, 2, 3, 5, 7, 9, 10 };
            case 8: return { 0, 1, 3, 5, 7, 8, 10 };
            case 9: return { 0, 2, 4, 5, 7, 9, 10 };
            default: return { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
        }
    }
    static constexpr int ownNotes = 10; // '직접 고르기'
    /** 비트 i = 음 i (C = 0) 허용 */
    static int noteMask (int key, int index)
    {
        int mask = 0;
        for (auto d : scaleDegrees (index))
            mask |= 1 << ((key + d) % 12);
        return mask;
    }

    static std::vector<own::Knob> table()
    {
        using U = own::Knob::Unit;
        return {
            { "root", "조", 0, 11, 0, U::plain, 0, { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" } },
            { "scale", "음계", 0, 10, 0, U::plain, 0, { "반음 전부", "장조", "단조 (자연)", "화성 단조", "장조 펜타토닉", "단조 펜타토닉", "블루스", "도리안", "프리지안", "믹솔리디안", "직접 고르기" } },
            { "amount", "고치는 양", 0, 1, 1, U::percent },
            { "speed", "따라가는 시간", 0.02f, 0.5f, 0.1f, U::seconds, 0.14f, {}, false, "바로" },
            { "bias", "음 붙들기", 0, 1, 0.5f, U::percent },
            { "offset", "살짝 높게 · 낮게", -2, 2, 0, U::semitones },
            { "reference", "기준 A4", 400, 480, 440, U::hertz },
            { "fast", "연주용 (늦지 않게)", 0, 1, 0, U::plain, 0, {}, true },
            { "vibrato", "비브라토 살리기", 0, 1, 0.3f, U::percent },
            { "shift", "음 옮기기", -12, 12, 0, U::semitones },
            { "formant", "목소리 굵기", -12, 12, 0, U::semitones },
            { "mix", "섞기", 0, 1, 1, U::percent },
        };
    }
    static std::vector<own::Preset> presets()
    {
        return {
            { "자연스럽게", { { "speed", 0.1f }, { "vibrato", 0.3f } } },
            { "아주 살짝", { { "speed", 0.22f }, { "amount", 0.7f }, { "vibrato", 0.7f }, { "bias", 0.7f } } },
            { "또렷한 팝 보컬", { { "speed", 0.045f }, { "vibrato", 0.1f } } },
            { "딱딱하게 (기계 소리)", { { "speed", 0.02f }, { "vibrato", 0 }, { "bias", 0.2f } } },
            { "랩 · 싱잉랩", { { "speed", 0.03f }, { "vibrato", 0 }, { "bias", 0.35f }, { "formant", -0.5f } } },
            { "녹음하며 듣기 (연주용)", { { "speed", 0.06f }, { "fast", 1 } } },
            { "한 옥타브 아래로", { { "speed", 0.05f }, { "shift", -12 }, { "formant", -2 } } },
            { "한 옥타브 위로", { { "speed", 0.05f }, { "shift", 12 }, { "formant", 3 } } },
            { "3도 위 화음 (섞어서)", { { "speed", 0.05f }, { "shift", 4 }, { "formant", 0.7f }, { "mix", 0.45f } } },
            { "다람쥐", { { "speed", 0.05f }, { "shift", 7 }, { "formant", 7 } } },
            { "거인", { { "speed", 0.08f }, { "shift", -5 }, { "formant", -6 } } },
            { "목소리만 굵게", { { "amount", 0 }, { "formant", -3 } } },
        };
    }

    PulseTuneProcessor() : own::Processor ("pulse-tune", "Pulse Tune", false, table(), presets()) {}

    double getTailLengthSeconds() const override { return 0.05; }
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono()) && (in == out || in == juce::AudioChannelSet::mono());
    }

    void prepareToPlay (double rate, int blockSize) override
    {
        engine_.prepare (rate);
        mono_.assign ((size_t) juce::jmax (1, blockSize), 0.0f);
        ready_ = true;
        wasLive_ = -1;
        updateLatency();
    }
    void releaseResources() override { ready_ = false; }
    void reset() override { engine_.reset(); }

    int notes() const { return (int) get (scale) == ownNotes ? own_.load (std::memory_order_relaxed) : noteMask ((int) get (root), (int) get (scale)); }

    Settings settings() const
    {
        Settings s;
        s.notes = notes();
        s.amount = get (amount);
        s.speed = get (speed) <= 0.0205f ? 0.0f : get (speed);
        s.hold = get (hold);
        s.vibrato = get (vibrato);
        s.offset = get (offset);
        s.shift = get (shift);
        s.formant = get (formant);
        s.reference = get (reference);
        s.mix = get (mix);
        s.live = get (live) > 0.5f;
        return s;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (! ready_ || n == 0 || (int) mono_.size() < n) // 준비한 크기보다 큰 블록은 오지 않는다 (호스트 약속)
            return;
        updateLatency();
        const auto inputs = getTotalNumInputChannels();
        std::fill (mono_.begin(), mono_.begin() + n, 0.0f);
        for (int ch = 0; ch < juce::jmin (2, inputs); ++ch)
            juce::FloatVectorOperations::addWithMultiply (mono_.data(), buffer.getReadPointer (ch), inputs > 1 ? 0.5f : 1.0f, n);
        engine_.process (mono_.data(), n, settings());
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            buffer.copyFrom (ch, 0, mono_.data(), n);
    }

    /** 화면에 보일 것: 들은 음 · 갈 음 · 어긋난 정도 */
    const Engine::Shown& shown() const { return engine_.shown; }
    /** '직접 고르기' 의 음들 (비트 i = 음 i) */
    int ownMask() const { return own_.load(); }
    void setOwnMask (int mask) { own_.store (mask & 0xfff); }

    /** 시험용 */
    void setKey (int key, int index) { set ("root", (float) key); set ("scale", (float) index); }
    int lastNote() const { const auto n = shown().note.load(); return n < 0 ? -1 : n % 12; }
    float lastError() const { return shown().cents.load(); }

private:
    bool keepsOnPreset (const own::Knob& k) const override
    {
        const juce::String id (k.id);
        return id == "root" || id == "scale" || id == "reference"; // 곡의 조는 프리셋이 바꾸지 않는다
    }
    void saveMore (juce::XmlElement& xml) override { xml.setAttribute ("notes", own_.load()); }
    void loadMore (const juce::XmlElement& xml) override { own_.store (xml.getIntAttribute ("notes", 0xfff)); }
    /** 0.19 까지의 저장 모양 */
    void loadOld (const juce::XmlElement& xml) override
    {
        if (! xml.hasTagName ("PulseTune"))
            return;
        for (const auto* id : { "root", "scale", "amount", "speed", "bias", "offset", "reference" })
            if (xml.hasAttribute (id))
                set (id, (float) xml.getDoubleAttribute (id));
        set ("fast", xml.getBoolAttribute ("fast", false) ? 1.0f : 0.0f);
        set ("vibrato", 0.0f); // 예전 판에는 없던 손잡이: 전처럼
    }

    void updateLatency()
    {
        const auto now = get (live) > 0.5f ? 1 : 0;
        if (std::exchange (wasLive_, now) != now)
            setLatencySamples (engine_.latency (now == 1));
    }

    Engine engine_;
    std::vector<float> mono_;
    std::atomic<int> own_ { 0xfff };
    int wasLive_ = -1;
    bool ready_ = false;
};

} // namespace pd::tune
