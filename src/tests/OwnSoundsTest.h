#pragma once

#include "StandInsTest.h"
#include "TestUtils.h"
#include "../engine/PresetCatalog.h"
#include "../engine/Presets.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/reverb/PulseReverb.h"
#include "../plugins/tune/PulseTune.h"
#include "../plugins/wave/PulseWave.h"
#include "../ui/QuickView.h"

namespace pd
{

/** Pulse 가 직접 만든 악기 · 이펙트의 시험: Pulse Reverb · Pulse Tune · Pulse Wave. PD_SELFTEST_ONLY=own */
namespace ownsounds
{
    constexpr int block = 256;
    constexpr double rate = 48000.0;

    /** 곡이 흐르는 척하는 자리 */
    struct Song : public juce::AudioPlayHead
    {
        double beat = 0.0, bpm = 120.0;
        bool playing = false;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setBpm (bpm);
            p.setPpqPosition (beat);
            p.setTimeInSeconds (beat * 60.0 / bpm);
            p.setIsPlaying (playing);
            return p;
        }
    };

    /** 이만큼 돌리고 두 채널을 돌려준다. before (블록 번호, 소리, 미디) 에서 넣을 것을 넣는다 */
    inline juce::AudioBuffer<float> run (juce::AudioProcessor& p, double seconds, std::function<void (int, juce::AudioBuffer<float>&, juce::MidiBuffer&)> before, Song* song = nullptr)
    {
        const auto blocks = (int) std::ceil (seconds * rate / block);
        juce::AudioBuffer<float> all (2, blocks * block), b (2, block);
        juce::MidiBuffer midi;
        if (song != nullptr)
            p.setPlayHead (song);
        for (int i = 0; i < blocks; ++i)
        {
            b.clear();
            midi.clear();
            if (before)
                before (i, b, midi);
            p.processBlock (b, midi);
            for (int c = 0; c < 2; ++c)
                all.copyFrom (c, i * block, b, c, 0, block);
            if (song != nullptr)
                song->beat += block / rate * song->bpm / 60.0;
        }
        if (song != nullptr)
            p.setPlayHead (nullptr);
        return all;
    }
    inline float db (const juce::AudioBuffer<float>& b, double from, double to)
    {
        const auto a = (int) (from * rate), n = juce::jmin (b.getNumSamples(), (int) (to * rate)) - a;
        return n <= 0 ? -200.0f : juce::Decibels::gainToDecibels (0.5f * (b.getRMSLevel (0, a, n) + b.getRMSLevel (1, a, n)), -200.0f);
    }
    inline bool sane (const juce::AudioBuffer<float>& b)
    {
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (! std::isfinite (b.getSample (c, i)))
                    return false;
        return true;
    }
    /** 울림이 60 dB 줄어드는 시간 (임펄스 응답을 뒤에서부터 더해 -5 … -35 dB 의 기울기) */
    inline double decayTime (const juce::AudioBuffer<float>& b)
    {
        std::vector<double> left ((size_t) b.getNumSamples() + 1, 0.0);
        for (int i = b.getNumSamples(); --i >= 0;)
            left[(size_t) i] = left[(size_t) i + 1] + juce::square ((double) b.getSample (0, i)) + juce::square ((double) b.getSample (1, i));
        const auto at = [&] (double level)
        {
            const auto goal = left[0] * std::pow (10.0, level / 10.0);
            for (size_t i = 0; i < left.size(); ++i)
                if (left[i] < goal)
                    return (double) i / rate;
            return 0.0;
        };
        return (at (-35.0) - at (-5.0)) * 2.0;
    }
    /** 올라가는 영점 사이의 간격으로 잰 음높이 */
    inline double pitchOf (const juce::AudioBuffer<float>& b, double from, double to)
    {
        const auto* s = b.getReadPointer (0);
        std::vector<double> at;
        for (int i = (int) (from * rate); i + 1 < (int) (to * rate); ++i)
            if (s[i] <= 0.0f && s[i + 1] > 0.0f)
                at.push_back ((double) i + s[i] / (s[i] - s[i + 1]));
        return at.size() < 4 ? 0.0 : rate * (double) (at.size() - 1) / (at.back() - at.front());
    }
    inline void notes (juce::MidiBuffer& m, std::initializer_list<int> which, bool on)
    {
        for (auto n : which)
            m.addEvent (on ? juce::MidiMessage::noteOn (1, n, 0.8f) : juce::MidiMessage::noteOff (1, n), 0);
    }
}

inline void selfTestPulseReverb (test::Checker& check)
{
    using namespace ownsounds;
    using P = reverb::PulseReverbProcessor;
    const auto impulse = [] (int i, juce::AudioBuffer<float>& b, juce::MidiBuffer&) { if (i == 0) { b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f); } };
    juce::StringArray wrong;
    for (const auto goal : { 0.6f, 1.8f, 4.0f })
        for (const auto kind : { 0, 2, 4 })
        {
            P p;
            p.set ("kind", (float) kind);
            p.set ("decay", goal);
            p.set ("lowdecay", 1.0f);
            p.set ("highdecay", 1.0f);
            p.set ("lowcut", 20.0f);
            p.set ("highcut", 20000.0f);
            p.set ("motion", 0.0f);
            p.set ("mix", 1.0f);
            p.setPlayConfigDetails (2, 2, rate, block);
            p.prepareToPlay (rate, block);
            const auto got = decayTime (run (p, goal * 1.6 + 0.4, impulse));
            if (std::abs (got / goal - 1.0) > 0.15)
                wrong.add (juce::String (kind) + ": " + juce::String (goal, 1) + " -> " + juce::String (got, 2));
        }
    check (wrong.isEmpty(), "Pulse Reverb rings as long as its decay says (" + (wrong.isEmpty() ? juce::String ("9 cases within 15%") : wrong.joinIntoString (", ")) + ")");

    {
        // 붙잡기: 울리던 소리가 줄지 않고, 새 소리는 들어가지 않는다
        P p;
        p.set ("decay", 1.0f);
        p.set ("mix", 1.0f);
        p.setPlayConfigDetails (2, 2, rate, block);
        p.prepareToPlay (rate, block);
        juce::Random dice (3);
        const auto freezeAt = (int) (0.5 * rate / block), louder = (int) (6.0 * rate / block);
        const auto out = run (p, 8.0, [&] (int i, juce::AudioBuffer<float>& b, juce::MidiBuffer&)
        {
            if (i == freezeAt)
                p.set ("freeze", 1.0f);
            if (i < freezeAt || i >= louder)
                for (int s = 0; s < block; ++s)
                    for (int c = 0; c < 2; ++c)
                        b.setSample (c, s, (dice.nextFloat() - 0.5f) * (i >= louder ? 1.0f : 0.4f));
        });
        const auto early = db (out, 1.0, 2.0), late = db (out, 4.5, 5.5), pushed = db (out, 7.0, 8.0);
        check (sane (out) && std::abs (late - early) < 2.0f && std::abs (pushed - late) < 2.0f && early > -50.0f,
               "freeze holds the tail and lets nothing new in (" + juce::String (early, 1) + " / " + juce::String (late, 1) + " / " + juce::String (pushed, 1) + " dB)");
    }
    {
        // 프리셋 모두: 소리가 나고, 넘치지 않고, 멈추면 조용해진다. 섞는 양은 프리셋을 바꿔도 그대로
        P p;
        p.setPlayConfigDetails (2, 2, rate, block);
        p.prepareToPlay (rate, block);
        p.set ("mix", 0.43f);
        juce::Random dice (7);
        juce::StringArray bad;
        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            p.setCurrentProgram (i);
            p.reset();
            const auto out = run (p, 0.6, [&] (int, juce::AudioBuffer<float>& b, juce::MidiBuffer&)
            {
                for (int s = 0; s < block; ++s)
                    for (int c = 0; c < 2; ++c)
                        b.setSample (c, s, (dice.nextFloat() - 0.5f) * 0.5f);
            });
            const auto peak = out.getMagnitude (0, out.getNumSamples());
            if (! sane (out) || peak > 1.5f || peak < 0.05f)
                bad.add (p.getProgramName (i) + " " + juce::String (peak, 2));
        }
        check (bad.isEmpty() && p.getNumPrograms() >= 30, "every reverb preset sounds and stays in bounds (" + juce::String (p.getNumPrograms()) + ") " + bad.joinIntoString (", "));
        check (std::abs (p.get (P::mix) - 0.43f) < 0.005f, "choosing a reverb preset keeps how much is mixed in");

        juce::MemoryBlock state;
        p.set ("size", 0.77f);
        p.set ("shimmer", 0.31f);
        p.getStateInformation (state);
        P q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        check (std::abs (q.get (P::size) - 0.77f) < 0.005f && std::abs (q.get (P::shimmer) - 0.31f) < 0.005f && q.getCurrentProgram() == p.getCurrentProgram(), "a reverb's settings survive saving");
    }
}

inline void selfTestPulseTune (test::Checker& check)
{
    using namespace ownsounds;
    using P = tune::PulseTuneProcessor;
    /** 목소리처럼 배음이 있는 톤을 넣고 나온 음높이를 잰다 */
    const auto measure = [] (std::function<void (P&)> setUp, double inputHz, double seconds = 2.0)
    {
        P p;
        p.setPlayConfigDetails (2, 2, rate, block);
        p.prepareToPlay (rate, block);
        setUp (p);
        double phase = 0.0;
        const auto out = run (p, seconds, [&] (int, juce::AudioBuffer<float>& b, juce::MidiBuffer&)
        {
            for (int i = 0; i < block; ++i)
            {
                const auto v = (float) (0.4 * std::sin (phase) + 0.15 * std::sin (2.0 * phase) + 0.08 * std::sin (3.0 * phase));
                phase += juce::MathConstants<double>::twoPi * inputHz / rate;
                b.setSample (0, i, v);
                b.setSample (1, i, v);
            }
        });
        return pitchOf (out, seconds - 1.0, seconds);
    };
    const auto cents = [] (double hz, double goal) { return hz > 0.0 ? 1200.0 * std::log2 (hz / goal) : 9999.0; };
    const auto near = [&] (double hz, double goal) { return std::abs (cents (hz, goal)) < 4.0; };

    const auto chromatic = measure ([] (P& p) { p.setKey (0, 0); }, 455.0);
    const auto major = measure ([] (P& p) { p.setKey (0, 1); }, 455.0);
    const auto off = measure ([] (P& p) { p.setKey (0, 1); p.set ("amount", 0.0f); }, 455.0);
    check (near (chromatic, 466.164), "Pulse Tune, every semitone: 455 Hz goes to A# 466 Hz (" + juce::String (chromatic, 1) + ")");
    check (near (major, 440.0), "Pulse Tune, C major: 455 Hz goes to A 440 Hz (" + juce::String (major, 1) + ")");
    check (near (off, 455.0), "amount 0 leaves the pitch alone (" + juce::String (off, 1) + ")");
    const auto live = measure ([] (P& p) { p.setKey (0, 1); p.set ("fast", 1.0f); }, 455.0);
    check (near (live, 440.0), "the low-latency way gets there too (" + juce::String (live, 1) + ")");
    const auto up = measure ([] (P& p) { p.setKey (0, 1); p.set ("shift", 5.0f); }, 220.0);
    check (near (up, 293.665), "shift moves it by semitones (" + juce::String (up, 1) + ")");
    const auto own = measure ([] (P& p) { p.setOwnMask (1 << 7); p.set ("scale", (float) P::ownNotes); }, 370.0);
    check (near (own, 391.995), "only the notes that are switched on are used (" + juce::String (own, 1) + ")");

    P p;
    p.setKey (9, 2);
    p.setOwnMask (0x123);
    p.set ("formant", 2.0f);
    juce::MemoryBlock state;
    p.getStateInformation (state);
    P q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    juce::MemoryBlock again;
    q.getStateInformation (again);
    check (state == again && q.ownMask() == 0x123, "Pulse Tune's settings survive save and load");
    {
        // 0.19 까지의 저장 형식도 그대로 열린다
        juce::XmlElement old ("PulseTune");
        for (auto [id, v] : { std::pair<const char*, double> { "root", 4.0 }, { "scale", 2.0 }, { "amount", 0.6 }, { "speed", 0.12 } })
            old.setAttribute (id, v);
        juce::MemoryBlock m;
        juce::AudioProcessor::copyXmlToBinary (old, m);
        P r;
        r.setStateInformation (m.getData(), (int) m.getSize());
        check (std::round (r.get (P::root)) == 4.0f && std::round (r.get (P::scale)) == 2.0f && std::abs (r.get (P::amount) - 0.6f) < 0.01f,
               "a project saved with the old pitch corrector opens with the same key and amount");
    }
    check (findBuiltIn ("pulse-tune") != nullptr && ! findBuiltIn ("pulse-tune")->isInstrument, "Pulse Tune is listed as a built-in effect");
}

inline void selfTestPulseWave (test::Checker& check)
{
    using namespace ownsounds;
    using P = wave::PulseWaveProcessor;
    const auto ready = [] (P& p)
    {
        p.setPlayConfigDetails (0, 2, rate, block);
        p.prepareToPlay (rate, block);
    };
    // 오실레이터 하나만, 이펙트 없이 (처음 켜면 '슈퍼소우 리드' 다)
    const auto bare = [] (P& p)
    {
        for (const auto* id : { "b_on", "sub_level", "noise_level", "drift", "chorus_mix", "reverb_mix", "delay_mix", "phaser_mix", "drive", "squash", "a_warp", "a_random", "f1_kind" })
            p.set (id, 0.0f);
        p.set ("a_voices", 1.0f);
    };
    {
        // 프리셋 모두: 소리가 나고, 깨지지 않고, 손을 떼면 조용해진다
        P p;
        ready (p);
        juce::StringArray bad, names;
        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            p.setCurrentProgram (i);
            p.reset();
            names.add (p.getProgramName (i));
            const auto& category = wave::factoryPresets()[(size_t) i].category;
            const auto bass = category.contains (juce::String::fromUTF8 ("베이스"));
            const auto held = category == juce::String::fromUTF8 ("효과음") ? 4.0 : 0.8; // 서서히 올라가는 것이 있다
            const auto off = (int) (held * rate / block);
            const auto out = run (p, held + 0.4, [&] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m)
            {
                if (b == 0) notes (m, { bass ? 36 : 60 }, true);
                if (b == off) notes (m, { bass ? 36 : 60 }, false);
            });
            const auto peak = out.getMagnitude (0, out.getNumSamples());
            if (! sane (out) || peak > 1.0f || db (out, 0.0, held) < -45.0f)
                bad.add (p.getProgramName (i) + " " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + "/" + juce::String (db (out, 0.0, held), 1));
        }
        check (bad.isEmpty() && names.size() >= 90, "every Pulse Wave preset plays, without going over (" + juce::String (names.size()) + ") " + bad.joinIntoString (", "));
        const auto count = names.size();
        names.removeDuplicates (false);
        check (names.size() == count, "no two presets share a name");
    }
    {
        // 음높이 · 겹쳐 치기 · 놓으면 끝남
        P p;
        ready (p);
        p.setCurrentProgram (0);
        p.setTable (0, "basic");
        for (const auto* id : { "b_on", "sub_level", "noise_level", "a_detune", "drift", "chorus_mix", "reverb_mix", "delay_mix", "phaser_mix", "drive", "squash" })
            p.set (id, 0.0f);
        p.set ("a_voices", 1.0f);
        p.set ("a_pos", 0.0f);
        p.set ("a_warp", 0.0f);
        for (auto l : std::vector<wave::Link> (p.design().links))
            p.setLink (l.source, l.target, 0.0f);
        const auto a4 = pitchOf (run (p, 1.0, [] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m) { if (b == 0) notes (m, { 69 }, true); }), 0.4, 1.0);
        check (std::abs (a4 - 440.0) < 0.5, "A4 is 440 Hz (" + juce::String (a4, 2) + ")");
        p.reset();
        int most = 0;
        const auto crowd = run (p, 4.0, [&] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m)
        {
            if (b < 60) m.addEvent (juce::MidiMessage::noteOn (1, 30 + b, 0.7f), 0);
            if (b == 100) for (int n = 0; n < 60; ++n) m.addEvent (juce::MidiMessage::noteOff (1, 30 + n), 0);
            most = juce::jmax (most, p.shown().voices.load());
        });
        check (sane (crowd) && most > 8 && most <= 32 && db (crowd, 3.5, 4.0) < -60.0f,
               "sixty notes at once are capped at 32 and all end (" + juce::String (most) + ", " + juce::String (db (crowd, 3.5, 4.0), 0) + " dB after)");
    }
    {
        // 다 사라지면 이펙트까지 쉬고, 다시 치면 처음과 같은 크기로 난다
        P p;
        ready (p);
        juce::StringArray never, changed;
        for (int i = 0; i < p.getNumPrograms(); i += 9)
        {
            p.setCurrentProgram (i);
            for (const auto* id : { "a_random", "b_random", "drift" }) // 칠 때마다 다르게 나는 것은 끄고
                p.set (id, 0.0f);
            p.reset();
            const auto play = [&] { return db (run (p, 0.8, [] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m) { if (b == 0) notes (m, { 60 }, true); if (b == 100) notes (m, { 60 }, false); }), 0.0, 0.8); };
            const auto first = play();
            auto seconds = 0.0;
            for (; seconds < 60.0 && ! p.resting(); seconds += 0.5)
                run (p, 0.5, [] (int, juce::AudioBuffer<float>&, juce::MidiBuffer&) {});
            if (! p.resting())
                never.add (p.getProgramName (i));
            else if (const auto again = play(); std::abs (again - first) > 6.0f || p.resting())
                changed.add (p.getProgramName (i) + " " + juce::String (first, 1) + "/" + juce::String (again, 1));
        }
        check (never.isEmpty() && changed.isEmpty(), "a quiet Pulse Wave rests, tail and all, and wakes with the next note" + (never.isEmpty() ? juce::String() : " (never rests: " + never.joinIntoString (", ") + ")")
                   + (changed.isEmpty() ? juce::String() : " (changed: " + changed.joinIntoString (", ") + ")"));
    }
    {
        // 겹침(앨리어싱): 높은 톱니파에서 배음이 아닌 자리에 남는 것
        P p;
        ready (p);
        p.setTable (0, "basic");
        bare (p);
        p.set ("a_pos", 2.0f / 3.0f);
        constexpr int order = 15, n = 1 << order;
        const auto out = run (p, 1.2, [] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m) { if (b == 0) notes (m, { 96 }, true); });
        juce::dsp::FFT fft (order);
        std::vector<float> d ((size_t) n * 2, 0.0f);
        for (int i = 0; i < n; ++i)
        {
            // Blackman-Harris: 창의 옆가지가 재려는 것보다 낮아야 한다
            const auto x = juce::MathConstants<double>::twoPi * i / (n - 1);
            d[(size_t) i] = out.getSample (0, 12000 + i) * (float) (0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2 * x) - 0.01168 * std::cos (3 * x));
        }
        fft.performFrequencyOnlyForwardTransform (d.data());
        const auto f0 = 440.0 * std::pow (2.0, (96 - 69) / 12.0) * n / rate;
        float loud = 0.0f, stray = 0.0f;
        for (int i = 8; i < n / 2; ++i)
        {
            const auto away = std::abs (i / f0 - std::round (i / f0)) * f0;
            (away < 6.0 ? loud : stray) = juce::jmax (away < 6.0 ? loud : stray, d[(size_t) i]);
        }
        const auto rest = juce::Decibels::gainToDecibels (stray / juce::jmax (1.0e-9f, loud));
        check (loud > 0.0f && rest < -70.0f, "a saw at C7 has nothing between its harmonics (" + juce::String (rest, 0) + " dB)");
    }
    {
        // 가져온 표 · 이어 둔 것 · 그린 LFO 가 저장되고, 다시 열면 같은 소리
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pd-own-table.wav");
        file.deleteFile();
        {
            juce::AudioBuffer<float> b (1, 2048 * 3);
            for (int f = 0; f < 3; ++f)
                for (int i = 0; i < 2048; ++i)
                    b.setSample (0, f * 2048 + i, 0.8f * std::sin (juce::MathConstants<float>::twoPi * (float) ((f + 1) * i) / 2048.0f));
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (file);
            if (auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        P p;
        ready (p);
        bare (p);
        juce::String error;
        const auto got = p.importTable (0, file, error);
        file.deleteFile();
        check (got && p.table (0) != nullptr && p.table (0)->frames == 3 && p.tableName (0) == "pd-own-table", "a wavetable file opens as an oscillator (" + error + ")");
        p.set ("a_pos", 0.0f);
        const auto first = pitchOf (run (p, 0.6, [] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m) { if (b == 0) notes (m, { 57 }, true); }), 0.3, 0.6);
        check (std::abs (first - 220.0) < 0.5, "and sounds at the note's pitch (" + juce::String (first, 1) + ")");

        p.setPoints (1, { { 0.0f, -1.0f }, { 0.25f, 1.0f }, { 1.0f, 0.5f } });
        p.set ("l2_shape", 7.0f);
        p.setLink (wave::lfo2, wave::f1Cut, -0.4f);
        p.setLink (wave::macroA, wave::aPos, 0.7f);
        p.setLink (wave::macroA, wave::aPos, 0.5f); // 같은 짝은 양만 바뀐다
        p.set ("m1", 0.8f);
        juce::MemoryBlock state;
        p.getStateInformation (state);
        P q;
        ready (q);
        q.setStateInformation (state.getData(), (int) state.getSize());
        const auto& d = q.design();
        check (q.table (0) != nullptr && q.table (0)->frames == 3 && d.links.size() == p.design().links.size() && std::abs (q.linkAmount (wave::macroA, wave::aPos) - 0.5f) < 0.001f
                   && std::abs (q.linkAmount (wave::lfo2, wave::f1Cut) + 0.4f) < 0.001f && d.points[1].size() == 3 && std::abs (d.points[1][1].y - 1.0f) < 0.001f,
               "the table, the links and the drawn LFO are saved with the sound (" + juce::String (state.getSize() / 1024) + " KB)");
        const auto play = [] (P& synth) { synth.reset(); return run (synth, 1.0, [] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m) { if (b == 0) notes (m, { 57, 64 }, true); }); };
        p.reset();
        const auto x = play (p), y = play (q);
        check (std::abs (db (x, 0.0, 1.0) - db (y, 0.0, 1.0)) < 0.3f && db (x, 0.0, 1.0) > -50.0f, "and it sounds the same after opening (" + juce::String (db (x, 0.0, 1.0), 1) + " / " + juce::String (db (y, 0.0, 1.0), 1) + " dB)");
        p.setLink (wave::macroA, wave::aPos, 0.0f);
        check (p.linkAmount (wave::macroA, wave::aPos) == 0.0f && p.design().links.size() == d.links.size() - 1, "turning an amount to zero takes the link away");
    }
    {
        // 박자에 맞춘 LFO 는 곡의 자리를 따른다: 다른 때 쳐도 그 자리의 움직임은 같다
        const auto level = [&] (double startBeat, bool playing)
        {
            P p;
            ready (p);
            for (const auto* id : { "a_random", "drift", "chorus_mix", "reverb_mix", "delay_mix", "phaser_mix" })
                p.set (id, 0.0f);
            p.set ("l1_shape", 4.0f); // 네모
            p.set ("l1_sync", 4.0f);  // 한 마디
            p.set ("l1_mode", 1.0f);  // 계속 돌기
            p.set ("volume", -12.0f);
            p.setLink (wave::lfo1, wave::aLevel, 0.75f);
            p.set ("a_level", 0.5f);
            Song song;
            song.beat = startBeat;
            song.playing = playing;
            return run (p, 1.0, [] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m) { if (b == 0) notes (m, { 60 }, true); }, &song);
        };
        const auto up = level (4.0, true), down = level (6.0, true);
        check (db (up, 0.2, 0.9) > db (down, 0.2, 0.9) + 10.0f, "a beat-synced LFO follows the bar, wherever the note starts (" + juce::String (db (up, 0.2, 0.9), 1) + " / " + juce::String (db (down, 0.2, 0.9), 1) + " dB)");
    }
}

/** 곡 안에서: 트랙 · 프리셋 이름 · 간단히 보기의 매크로 · 저장 */
inline void selfTestOwnInSession (test::Checker& check)
{
    const auto folder = test::freshFolder ("own");
    Session session (folder, false);
    session.newProject (Session::ProjectTemplate::empty);
    double sr = 44100.0;
    auto* t = session.addBuiltInTrack ("pulse-wave", "Wave");
    auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
    if (! check (inst != nullptr && session.instrumentLabel (*t) == "Pulse Wave" && session.programNames (*inst).size() >= 90, "a Pulse Wave track is made, with its presets listed"))
        return;
    session.setProgram (*inst, wave::presetNamed ("슈퍼소우 리드"));
    auto* clip = session.createClip (*t, 0.0, 4.0);
    for (int i = 0; i < 4; ++i)
        clip->getSequence().addNote (60 + i * 3, te::BeatPosition::fromBeats (i * 1.0), te::BeatDuration::fromBeats (0.9), 110, 0, nullptr);
    session.setLoopRange (0.0, 4.0);
    const auto dry = test::renderToBuffer (session, sr, true);
    check (test::rms (dry) > 0.005f && dry.getMagnitude (0, dry.getNumSamples()) < 1.0f, "it plays in a song (rms " + juce::String (test::rms (dry), 3) + ")");
    const auto smart = smartParameters (*inst, 8);
    juce::StringArray names;
    for (const auto& s : smart)
        names.add (s.label);
    auto* synth = innerOf<wave::PulseWaveProcessor> (inst);
    check (synth != nullptr && smart.size() == 8 && names.contains (synth->macroName (0)), "the quick controls lead with the preset's own macros (" + names.joinIntoString (", ") + ")");

    // 무료 Vital 프리셋 묶음(zip): 읽을 수 있는 것만 풀고, 골라서 열면 소리가 난다
    {
        const auto zip = folder.getChildFile ("Free Vital Pack.zip");
        const auto data = standinstest::text (standinstest::vital ({ { "filter_1_on", 1 }, { "filter_1_cutoff", 80 } }, "Free Lead"));
        {
            juce::ZipFile::Builder b;
            b.addEntry (new juce::MemoryInputStream (data, true), 0, "Presets/Free Lead.vital", juce::Time::getCurrentTime());
            b.addEntry (new juce::MemoryInputStream ("readme", 6, true), 0, "README.txt", juce::Time::getCurrentTime());
            juce::FileOutputStream out (zip);
            b.writeToStream (out, nullptr);
        }
        juce::String error;
        const auto n = presets::importPack (*inst, zip, error);
        juce::File file;
        for (const auto& f : presets::list (*inst))
            if (f.getFileName() == "Free Lead.vital")
                file = f;
        const auto loaded = file.existsAsFile() && presets::load (*inst, file, error);
        check (n == 1 && loaded && presets::loadedName (*inst) == "Free Lead" && ! presetcatalog::sourcesFor ("pulse-wave").empty(), "a pack of free Vital presets unpacks into Pulse Wave, and one opens (" + error + ")");
        const auto moved = test::renderToBuffer (session, sr, true);
        check (test::rms (moved) > 0.005f, "and plays (rms " + juce::String (test::rms (moved), 3) + ")");
        presets::folderFor (*inst).getChildFile ("Free Vital Pack").deleteRecursively();
        session.setProgram (*inst, wave::presetNamed ("슈퍼소우 리드"));
    }

    auto* tuner = session.addEffectPlugin (*t, describe (*findBuiltIn ("pulse-tune")));
    auto* room = session.addEffectPlugin (*t, describe (*findBuiltIn ("pulse-reverb")));
    check (tuner != nullptr && room != nullptr && session.programNames (*room).size() >= 30, "Pulse Tune and Pulse Reverb go on a track");
    const auto wet = test::renderToBuffer (session, sr, true);
    check (test::rms (wet) > 0.003f && wet.getMagnitude (0, wet.getNumSamples()) < 1.5f, "and pass sound (rms " + juce::String (test::rms (wet), 3) + ")");
    folder.deleteRecursively();
}

inline void selfTestOwnSounds (test::Checker& check)
{
    selfTestPulseReverb (check);
    selfTestPulseTune (check);
    selfTestPulseWave (check);
    selfTestOwnInSession (check);
}

} // namespace pd
