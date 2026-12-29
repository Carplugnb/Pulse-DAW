#pragma once

#include "TestUtils.h"
#include "../plugins/drums/PulseDrums.h"
#include "../plugins/drums/DrumNames.h"

namespace pd::test
{

/** 드럼 킷: 모든 킷이 읽히고, 패드마다 소리가 나고, 세기 · 번갈아 치기 · 하이햇 끊기 · 방 울림이 맞고,
    옛 프로젝트는 옛 소리 그대로 난다. PD_SELFTEST_ONLY=drums */
inline void selfTestDrums (Checker& check)
{
    using drums::PulseDrumsProcessor;
    using drums::DrumKit;
    struct Strike { double at; int note, velocity; };

    // 정한 때에 친 것을 seconds 초만큼 받아 적는다 (기기처럼 256 표본씩)
    const auto play = [] (PulseDrumsProcessor& p, std::vector<Strike> strikes, double seconds)
    {
        const auto sr = p.getSampleRate();
        juce::AudioBuffer<float> out (2, (int) (seconds * sr)), block (2, 256);
        out.clear();
        for (int at = 0; at < out.getNumSamples(); at += 256)
        {
            juce::MidiBuffer midi;
            for (const auto& s : strikes)
                if (const auto pos = (int) (s.at * sr) - at; pos >= 0 && pos < 256)
                    midi.addEvent (juce::MidiMessage::noteOn (10, s.note, (juce::uint8) s.velocity), pos);
            p.processBlock (block, midi);
            const auto n = juce::jmin (256, out.getNumSamples() - at);
            for (int c = 0; c < 2; ++c)
                out.copyFrom (c, at, block, c, 0, n);
        }
        return out;
    };
    const auto db = [] (float x) { return juce::Decibels::gainToDecibels (x, -120.0f); };
    const auto rmsDb = [&] (const juce::AudioBuffer<float>& b, double from, double to, double sr)
    {
        const auto start = (int) (from * sr), n = juce::jmin (b.getNumSamples(), (int) (to * sr)) - start;
        return n > 0 ? db (juce::jmax (b.getRMSLevel (0, start, n), b.getRMSLevel (1, start, n))) : -120.0f;
    };
    // 음이 높을수록 부호가 자주 바뀐다
    const auto crossings = [] (const juce::AudioBuffer<float>& b, double from, double to, double sr)
    {
        int count = 0;
        for (int i = (int) (from * sr) + 1; i < (int) (to * sr) && i < b.getNumSamples(); ++i)
            count += (b.getSample (0, i) >= 0.0f) != (b.getSample (0, i - 1) >= 0.0f) ? 1 : 0;
        return count;
    };
    const auto make = [] (const juce::String& kit, double sr = 48000.0)
    {
        auto p = std::make_unique<PulseDrumsProcessor>();
        p->setRateAndBufferSizeDetails (sr, 256);
        p->setCurrentProgram (PulseDrumsProcessor::presetIndex (kit));
        p->prepareToPlay (sr, 256);
        return p;
    };

    // 1. 녹음 · 전자 킷 일곱: 읽히고, 패드 열여섯이 모두 난다
    for (const auto* id : { "studio", "vintage", "jazz", "tr808", "trap", "house", "lofi" })
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto p = make (id);
        const auto loaded = p->playsRecordedKit() && p->waitUntilLoaded (20000);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        if (! check (loaded, juce::String ("the ") + id + " kit loads (" + juce::String (ms, 0) + " ms)"))
            continue;
        juce::StringArray silent, loud;
        float peak = 0.0f;
        for (int note = 36; note <= 51; ++note)
        {
            const auto b = play (*p, { { 0.0, note, 110 } }, 0.4);
            if (rmsDb (b, 0.0, 0.05, 48000.0) < -46.0f)
                silent.add (juce::String (note));
            peak = juce::jmax (peak, b.getMagnitude (0, b.getNumSamples()));
            play (*p, {}, 0.01);
        }
        check (silent.isEmpty(), juce::String (id) + ": all sixteen pads sound" + (silent.isEmpty() ? "" : " (silent: " + silent.joinIntoString (" ") + ")"));
        check (peak > 0.25f && peak <= 1.01f, juce::String (id) + ": strong but not clipping (peak " + juce::String (db (peak), 1) + " dB)");
        const auto kick = play (*make (id), { { 0.0, 36, 110 } }, 0.3), hat = play (*make (id), { { 0.0, 42, 110 } }, 0.3);
        check (crossings (hat, 0.0, 0.05, 48000.0) > crossings (kick, 0.0, 0.05, 48000.0) * 4, juce::String (id) + ": the hi-hat is far brighter than the kick");
    }

    auto studio = make ("studio");
    studio->waitUntilLoaded (20000);

    // 2. 세기: 세게 칠수록 크고, 아주 여리게 쳐도 들린다
    {
        std::vector<float> levels;
        for (auto v : { 20, 50, 80, 105, 127 })
        {
            auto p = make ("studio");
            p->waitUntilLoaded (20000);
            levels.push_back (rmsDb (play (*p, { { 0.0, 38, v } }, 0.3), 0.0, 0.05, 48000.0));
        }
        juce::StringArray shown;
        for (auto l : levels)
            shown.add (juce::String (l, 1));
        check (std::is_sorted (levels.begin(), levels.end()) && levels.back() - levels.front() > 14.0f && levels.front() > -60.0f,
               "snare: harder is louder at every step (" + shown.joinIntoString (" · ") + " dB)");
    }
    // 3. 번갈아 치기: 같은 세기로 이어 쳐도 똑같은 소리가 되풀이되지 않고, 크기는 고르다
    {
        const auto b = play (*studio, { { 0.0, 38, 100 }, { 0.5, 38, 100 }, { 1.0, 38, 100 }, { 1.5, 38, 100 } }, 2.0);
        double difference = 0.0, energy = 0.0;
        for (int i = 0; i < 4800; ++i)
        {
            const auto a = b.getSample (0, i), c = b.getSample (0, 24000 + i);
            difference += (a - c) * (a - c);
            energy += a * a;
        }
        std::vector<float> levels;
        for (int i = 0; i < 4; ++i)
            levels.push_back (rmsDb (b, i * 0.5, i * 0.5 + 0.05, 48000.0));
        const auto [lo, hi] = std::minmax_element (levels.begin(), levels.end());
        check (difference > energy * 0.02 && *hi - *lo < 2.5f, "repeated hits are different takes at an even level (spread " + juce::String (*hi - *lo, 1) + " dB)");
    }
    // 4. 하이햇: 닫으면 열린 소리가 멎는다. 크래시는 겹쳐 울린다
    {
        const auto open = play (*studio, { { 0.0, 46, 110 } }, 1.0);
        play (*studio, {}, 3.0);
        const auto closed = play (*studio, { { 0.0, 46, 110 }, { 0.3, 42, 60 } }, 1.0);
        check (rmsDb (open, 0.6, 0.9, 48000.0) - rmsDb (closed, 0.6, 0.9, 48000.0) > 12.0f,
               "the closed hi-hat stops the open one (" + juce::String (rmsDb (open, 0.6, 0.9, 48000.0), 1) + " → " + juce::String (rmsDb (closed, 0.6, 0.9, 48000.0), 1) + " dB)");
        play (*studio, {}, 3.0);
        const auto crash = play (*studio, { { 0.0, 49, 110 }, { 0.3, 36, 110 }, { 0.6, 49, 110 } }, 2.0);
        check (rmsDb (crash, 1.4, 1.8, 48000.0) > -55.0f, "a crash keeps ringing");
        play (*studio, {}, 5.0);
    }
    // 5. 손잡이: 방 울림 · 길이 · 음높이
    {
        const auto set = [] (PulseDrumsProcessor& p, const char* id, float value)
        {
            for (auto* a : p.getParameters())
                if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (a); f != nullptr && f->getParameterID() == id)
                    *f = value;
        };
        const auto tail = [&] (const char* id, float value)
        {
            auto p = make ("studio");
            p->waitUntilLoaded (20000);
            set (*p, id, value);
            return play (*p, { { 0.0, 38, 110 } }, 0.8);
        };
        check (rmsDb (tail ("room", 1.0f), 0.2, 0.5, 48000.0) - rmsDb (tail ("room", 0.0f), 0.2, 0.5, 48000.0) > 5.0f, "the room knob adds the room");
        check (rmsDb (tail ("decay", 1.0f), 0.2, 0.4, 48000.0) - rmsDb (tail ("decay", 0.4f), 0.2, 0.4, 48000.0) > 5.0f, "the length knob dampens the drum");
        const auto low = [&] (float tune, double sr)
        {
            auto p = make ("tr808", sr);
            p->waitUntilLoaded (20000);
            set (*p, "tune", tune);
            return crossings (play (*p, { { 0.0, 36, 110 } }, 0.7), 0.1, 0.6, sr);
        };
        const auto at0 = low (0.0f, 48000.0), up = low (12.0f, 48000.0), at44 = low (0.0f, 44100.0);
        check (up > at0 * 17 / 10 && std::abs (at44 - at0) <= 3,
               "tuning up an octave doubles the pitch, and the pitch is the same at 44.1 kHz (" + juce::String (at0) + " · " + juce::String (up) + " · " + juce::String (at44) + ")");
    }
    // 6. 타악기: 처음 필요할 때 읽고, 한 번 쓴 프로젝트는 다음에 바로 읽는다
    {
        auto p = make ("trap");
        p->waitUntilLoaded (20000);
        p->expectNote (63);
        p->waitUntilLoaded (20000);
        check (rmsDb (play (*p, { { 0.0, 63, 110 } }, 0.3), 0.0, 0.1, 48000.0) > -45.0f && rmsDb (play (*p, { { 0.0, 54, 110 } }, 0.3), 0.0, 0.1, 48000.0) > -50.0f,
               "the percussion (conga, tambourine) plays with every kit");
        juce::MemoryBlock state;
        p->getStateInformation (state);
        auto again = std::make_unique<PulseDrumsProcessor>();
        again->setRateAndBufferSizeDetails (48000.0, 256);
        again->setStateInformation (state.getData(), (int) state.getSize());
        again->prepareToPlay (48000.0, 256);
        again->waitUntilLoaded (20000);
        check (again->kitId() == "trap" && rmsDb (play (*again, { { 0.0, 63, 110 } }, 0.3), 0.0, 0.1, 48000.0) > -45.0f, "a saved project comes back with its kit and percussion");
        // 파일로 뽑을 때는 미리 말하지 않아도 기다려서 난다
        auto offline = make ("house");
        offline->setNonRealtime (true);
        check (rmsDb (play (*offline, { { 0.0, 36, 110 }, { 0.5, 62, 110 } }, 0.8), 0.5, 0.6, 48000.0) > -45.0f, "rendering waits for the sounds");
    }
    // 7. 옛 프로젝트 (킷 이름이 없는 상태): 그때의 합성 소리와 손잡이 그대로
    {
        juce::XmlElement old ("PulseDrums");
        old.setAttribute ("program", 1);
        old.setAttribute ("level", 0.7);
        old.setAttribute ("tune", 2.0);
        old.setAttribute ("decay", 0.6);
        old.setAttribute ("drive", 0.25);
        old.setAttribute ("tone", 0.75);
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary (old, state);
        auto p = std::make_unique<PulseDrumsProcessor>();
        p->setRateAndBufferSizeDetails (48000.0, 256);
        p->setStateInformation (state.getData(), (int) state.getSize());
        p->prepareToPlay (48000.0, 256);
        float level = 0.0f;
        for (auto* a : p->getParameters())
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (a); f != nullptr && f->getParameterID() == "level")
                level = f->get();
        check (p->kitId() == "synth1" && ! p->playsRecordedKit() && std::abs (level - 0.7f) < 1.0e-4f && rmsDb (play (*p, { { 0.0, 36, 110 } }, 0.3), 0.0, 0.1, 48000.0) > -30.0f,
               "a project from before keeps its old synthesised kit (" + p->kitId() + ")");
    }
    // 8. 같은 킷을 쓰는 트랙 둘은 메모리를 함께 쓰고, 아무도 안 쓰면 비운다
    {
        auto a = DrumKit::get ("vintage"), b = DrumKit::get ("vintage");
        const auto shared = a != nullptr && a == b;
        std::weak_ptr<const DrumKit> left (a);
        a.reset();
        b.reset();
        for (int i = 0; i < 2000 && ! left.expired(); ++i)
            juce::Thread::sleep (10); // 풀던 중이면 일꾼이 놓을 때까지 (검사기를 붙인 느린 실행에서는 몇 초)
        check (shared && left.expired(), "tracks share one copy of a kit, and it is freed when nobody plays it");
    }
    // 9. 가볍다: 촘촘한 박자 10초를 얼마 만에
    {
        std::vector<Strike> busy;
        for (int i = 0; i < 160; ++i)
        {
            const auto at = i * 0.0625;
            busy.push_back ({ at, 42, 70 + i % 50 });
            if (i % 4 == 0) busy.push_back ({ at, 36, 110 });
            if (i % 8 == 4) busy.push_back ({ at, 38, 110 });
            if (i % 32 == 0) busy.push_back ({ at, 49, 110 });
            if (i % 4 == 2) busy.push_back ({ at, 51, 90 });
        }
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto b = play (*studio, busy, 10.0);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        check (ms < 1000.0 && b.getMagnitude (0, b.getNumSamples()) <= 1.01f, "ten seconds of a busy beat take " + juce::String (ms, 0) + " ms to play");
    }
    check (drums::noteName (36) == juce::String::fromUTF8 ("킥") && drums::noteName (84).isNotEmpty() && drums::noteName (85).isEmpty() && drums::noteName (34).isEmpty()
               && drums::noteName (63) == juce::String::fromUTF8 ("높은 콩가") && drums::noteName (81) == juce::String::fromUTF8 ("트라이앵글"),
           "every drum note has its name");
}

} // namespace pd::test
