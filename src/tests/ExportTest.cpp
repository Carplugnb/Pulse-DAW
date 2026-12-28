#include "ExportTest.h"
#include "BusySong.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#if JUCE_MODAL_LOOPS_PERMITTED
 #include <tracktion_engine/testing/tracktion_EnginePlayer.h>
#endif

namespace pd
{

namespace
{
    constexpr double bpm = 120.0, slot = 8.0; // 악기 하나에 여덟 박(4초): 0박과 4박에 한 박짜리 음, 나머지는 꼬리

    /** 칸(0.1초)마다의 크기, dB */
    std::vector<float> shapeOf (const juce::AudioBuffer<float>& a, double rate, double from, double seconds)
    {
        std::vector<float> out;
        const auto cell = (int) (rate * 0.1);
        for (int i = 0; i < juce::roundToInt (seconds * 10.0); ++i)
        {
            const auto at = (int) (rate * from) + i * cell;
            out.push_back (at + cell <= a.getNumSamples() ? juce::Decibels::gainToDecibels (test::rms (a, at, cell), -100.0f) : -100.0f);
        }
        return out;
    }

    /** 두 음(앞 반 · 뒤 반)마다: 한쪽에서 빠졌거나, 훨씬 작거나, 훨씬 짧게 끊겼는지. 무작위로 시작하는 신스는 그때마다 조금씩 다르다 */
    bool lostANote (const std::vector<float>& a, const std::vector<float>& b)
    {
        for (size_t half = a.size() / 2, from = 0; from < a.size(); from += half)
        {
            float loudest[2] { -100.0f, -100.0f };
            int cells[2] {};
            for (size_t i = from; i < from + half; ++i)
                for (int k = 0; k < 2; ++k)
                {
                    const auto v = k == 0 ? a[i] : b[i];
                    loudest[k] = juce::jmax (loudest[k], v);
                    cells[k] += v > -50.0f ? 1 : 0;
                }
            if (juce::jmax (loudest[0], loudest[1]) < -45.0f || std::abs (loudest[0] - loudest[1]) > 10.0f
                || std::abs (cells[0] - cells[1]) >= juce::jmax (3, juce::jmax (cells[0], cells[1]) * 2 / 5))
                return true;
        }
        return false;
    }

    juce::String show (const std::vector<float>& s)
    {
        juce::String t;
        for (const auto v : s)
            t << (v > -20.0f ? "#" : v > -35.0f ? "+" : v > -50.0f ? "-" : ".");
        return t;
    }
} // namespace

/** 악기와 이펙트를 reset() 하면 아무 일도 없었던 것처럼 처음부터다: 새로 만든 것과, 다른 빠르기로 다른 것을 연주하다 reset() 한 것을 견준다 */
void selfTestResetForgets (test::Checker& check)
{
    struct Head : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setBpm (bpm);
            p.setTimeInSamples (at);
            p.setTimeInSeconds (at / rate);
            p.setPpqPosition (at / rate * bpm / 60.0);
            p.setIsPlaying (true);
            return p;
        }
        double bpm = 120.0, rate = 44100.0;
        juce::int64 at = 0;
    };
    constexpr int block = 512;
    const auto play = [] (juce::AudioProcessor& p, double tempo, const std::vector<std::pair<double, juce::MidiMessage>>& notes, double seconds, int seed)
    {
        Head head;
        head.bpm = tempo;
        p.setPlayHead (&head);
        juce::Random dice (seed);
        const auto blocks = (int) (seconds * head.rate) / block;
        juce::AudioBuffer<float> out (2, blocks * block);
        juce::AudioBuffer<float> b (juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), block);
        for (int i = 0; i < blocks; ++i)
        {
            head.at = (juce::int64) i * block;
            b.clear();
            if (p.getTotalNumInputChannels() > 0) // 이펙트에는 툭툭 끊기는 잡음과 음
                for (int c = 0; c < b.getNumChannels(); ++c)
                    for (int k = 0; k < block; ++k)
                    {
                        const auto t = (double) (head.at + k) / head.rate;
                        const auto on = std::fmod (t, 0.25) < 0.1 && t < seconds * 0.8;
                        b.setSample (c, k, on ? 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * (180.0 + 40.0 * c + seed) * t) + 0.05f * (dice.nextFloat() - 0.5f) : 0.0f);
                    }
            juce::MidiBuffer midi;
            for (const auto& [when, message] : notes)
                if (const auto s = (juce::int64) (when * head.rate); s >= head.at && s < head.at + block)
                    midi.addEvent (message, (int) (s - head.at));
            p.processBlock (b, midi);
            for (int c = 0; c < 2; ++c)
                out.copyFrom (c, i * block, b, c, 0, block);
        }
        p.setPlayHead (nullptr);
        return out;
    };
    using M = juce::MidiMessage;
    const std::vector<std::pair<double, M>> song { { 0.0, M::noteOn (1, 60, 0.8f) }, { 0.3, M::noteOff (1, 60) }, { 0.35, M::noteOn (1, 48, 0.6f) }, { 0.35, M::noteOn (1, 67, 0.6f) }, { 0.7, M::noteOff (1, 48) }, { 0.7, M::noteOff (1, 67) } };
    // 다른 것: 페달을 밟고, 음을 휘고, 끄지 않은 채 멈춘다
    const std::vector<std::pair<double, M>> other { { 0.0, M::controllerEvent (1, 64, 127) }, { 0.0, M::controllerEvent (1, 1, 90) }, { 0.05, M::pitchWheel (1, 11000) }, { 0.1, M::noteOn (1, 72, 1.0f) }, { 0.2, M::noteOff (1, 72) },
                                                    { 0.25, M::noteOn (1, 38, 0.9f) }, { 0.3, M::channelPressureChange (1, 80) }, { 0.4, M::noteOn (1, 79, 0.7f) } };
    juce::StringArray wrong;
    int tried = 0;
    const auto all = juce::SystemStats::getEnvironmentVariable ("PD_ALL", {}).isNotEmpty();
    for (const auto& info : builtInPlugins())
    {
        if (! info.ours() || info.id == "orchestra") // 오케스트라는 라이브러리가 있어야 한다 (OrchestraTest)
            continue;
        const auto programs = info.create()->getNumPrograms();
        juce::StringArray here;
        for (int program = 0; program < juce::jmax (1, programs); program += all || ! info.isInstrument ? 1 : juce::jmax (1, programs / 12))
        {
            WrappedProcessor fresh (info.create(), describe (info), &info), used (info.create(), describe (info), &info);
            for (auto* p : { &fresh, &used })
            {
                p->setNonRealtime (true); // 소리를 읽는 동안 기다린다
                p->setRateAndBufferSizeDetails (44100.0, block);
                if (programs > 1)
                    p->setCurrentProgram (program);
                p->prepareToPlay (44100.0, block);
            }
            fresh.reset();
            const auto a = play (fresh, 120.0, song, 1.2, 1);
            // 다른 곡 · 다른 손잡이로 쓰다가, 이펙트 하나는 조용해서 쉴 때까지 두었다가, 손잡이를 되돌리고 처음부터
            std::vector<float> knobs;
            juce::Random dice (3 + program);
            for (auto* k : used.getParameters())
            {
                knobs.push_back (k->getValue());
                k->setValue (dice.nextFloat());
            }
            play (used, 83.0, other, 1.1, 2);
            for (size_t k = 0; k < knobs.size(); ++k)
                used.getParameters()[(int) k]->setValue (knobs[k]);
            if (! info.isInstrument && program == 0)
            {
                juce::AudioBuffer<float> silence (juce::jmax (2, used.getTotalNumInputChannels(), used.getTotalNumOutputChannels()), block);
                juce::MidiBuffer none;
                for (int i = 0; i < 4000 && ! used.sleeping(); ++i)
                {
                    silence.clear();
                    used.processBlock (silence, none);
                }
            }
            used.reset();
            const auto b = play (used, 120.0, song, 1.2, 1);
            ++tried;
            auto most = 0.0f;
            auto from = a.getNumSamples();
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < a.getNumSamples(); ++k)
                    if (const auto d = std::abs (a.getSample (c, k) - b.getSample (c, k)); d > 1.0e-6f)
                    {
                        most = juce::jmax (most, d);
                        from = juce::jmin (from, k);
                    }
            if (most > 0.0f)
                here.add (fresh.getProgramName (program) + " " + juce::String (juce::Decibels::gainToDecibels (most), 0) + " dB from " + juce::String (from / 44100.0, 3) + " s");
        }
        if (! here.isEmpty())
            wrong.add (info.name + " (" + juce::String (here.size()) + "): " + here.joinIntoString (", ").substring (0, 300));
    }
    check (tried > 60 && wrong.isEmpty(), "reset() makes an instrument or an effect start all over again, " + juce::String (tried) + " presets of ours" + (wrong.isEmpty() ? juce::String() : "\n    " + wrong.joinIntoString ("\n    ")));
}

void selfTestSameExport (test::Checker& check)
{
    const auto folder = test::freshFolder ("same-export");
    juce::StringArray different;
    int tried = 0;
    {
        Session session (folder, false);
        session.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session.tracks())
            session.deleteTrack (*t);
        session.setBpm (bpm);
        session.setLoopRange (0.0, slot);

        const auto compare = [&] (const BuiltInPlugin& instrument, const BuiltInPlugin* effect)
        {
            auto* t = session.addBuiltInTrack (instrument.id, instrument.name);
            if (t == nullptr)
                return;
            if (effect != nullptr)
                session.addEffectPlugin (*t, describe (*effect));
            if (auto* clip = session.createClip (*t, 0.0, slot))
                for (const auto beat : { 0.0, 1.0, 4.0 })
                    clip->getSequence().addNote (instrument.id == "drums" ? 38 : 60, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (0.9), 100, 0, nullptr);
            test::pumpMessages (100);

            double rate = 44100.0;
            const auto first = test::renderToBuffer (session, rate, true), second = test::renderToBuffer (session, rate, true);
            auto most = first.getNumSamples() == second.getNumSamples() && test::rms (first) > 0.0001f ? 0.0f : 1.0f;
            auto from = first.getNumSamples();
            for (int c = 0; c < first.getNumChannels() && most < 1.0f; ++c)
                for (int k = 0; k < first.getNumSamples(); ++k)
                    if (const auto d = std::abs (first.getSample (c, k) - second.getSample (c, k)); d > 0.0f)
                    {
                        most = juce::jmax (most, d);
                        from = juce::jmin (from, k);
                    }
            ++tried;
            if (most > 0.0f)
                different.add ((effect != nullptr ? effect->name : instrument.name) + " " + juce::String (juce::Decibels::gainToDecibels (most), 1) + " dB from " + juce::String (from / rate, 3) + " s");
            session.deleteTrack (*t);
        };
        for (const auto& b : builtInPlugins())
            if (b.isInstrument && b.ours() && b.id != "orchestra" && b.id != "vial")
                compare (b, nullptr);
        for (const auto* e : ourEffects())
            compare (*findBuiltIn ("sounds"), e);
    }
    check (tried > 10 && different.isEmpty(), "the same song gives the same file twice, " + juce::String (tried) + " instruments and effects of ours"
                                                  + (different.isEmpty() ? juce::String() : "\n    " + different.joinIntoString ("\n    ")));
    folder.deleteRecursively();
}

/** 트랙별로 내보낸 파일을 다시 더하면 곡이 된다: 함께 쓰는 울림 · 메아리는 저마다 한 파일이고,
    다른 트랙을 듣고 눌리는 트랙은 눌린 채로, 묶음의 구성원은 저만 나온다 */
void selfTestStemsAddUp (test::Checker& check)
{
    const auto folder = test::freshFolder ("stems");
    {
        Session session (folder, false);
        const test::BusySong busy (session);

        Session::ExportOptions o;
        o.loopOnly = true;
        o.tailSeconds = 0.0;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const auto read = [&] (const juce::File& f)
        {
            juce::AudioBuffer<float> b;
            if (std::unique_ptr<juce::AudioFormatReader> r { formats.createReaderFor (f) })
            {
                b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&b, 0, b.getNumSamples(), 0, true, true);
            }
            return b;
        };
        const auto song = [&] (const char* name)
        {
            const auto f = folder.getChildFile (name);
            session.exportAudio (f, o);
            return read (f);
        };
        const auto mix = song ("mix.wav");
        const auto files = session.exportStems (folder.getChildFile ("stems"), o);
        juce::StringArray names;
        juce::AudioBuffer<float> all (2, mix.getNumSamples()), members (2, mix.getNumSamples()), grouped;
        all.clear();
        members.clear();
        for (const auto& f : files)
        {
            names.add (f.getFileNameWithoutExtension());
            auto b = read (f);
            if (b.getNumChannels() != 2 || b.getNumSamples() != mix.getNumSamples())
                continue;
            const auto number = names[names.size() - 1].getIntValue() - 1;
            auto* t = session.tracks()[number];
            const auto isMember = t != nullptr && session.stackOf (*t) == busy.group;
            for (int c = 0; c < 2; ++c)
                (isMember ? members : all).addFrom (c, 0, b, c, 0, b.getNumSamples());
            if (t == busy.group)
                grouped = b;
        }
        check (files.size() == session.tracks().size() - 1 + 2, "a file for every track that is heard and for every bus in use (" + names.joinIntoString (", ") + ")");
        check (test::apartDb (mix, all) < -100.0f, "the tracks and buses exported one by one add up to the song (off by " + juce::String (test::apartDb (mix, all), 1) + " dB)");
        check (test::apartDb (grouped, members) < -100.0f, "the tracks of a group add up to the group (off by " + juce::String (test::apartDb (grouped, members), 1) + " dB)");

        // 뮤트한 트랙은 누르는 데만 쓰인다: 울림으로 보내고 있어도 그 울림이 들리지 않는다
        session.setBusSend (*busy.ghost, Session::Bus::reverb, 0.8f, false);
        test::pumpMessages (100);
        const auto haunted = test::apartDb (mix, song ("ghost.wav"));
        check (haunted < -100.0f, "a muted track that ducks another is not heard through its send (" + juce::String (haunted, 1) + " dB)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_KEEP", {}).isEmpty())
        folder.deleteRecursively();
}

/** 무엇을 하고 난 뒤든 내보낸 소리는 같다: 곡을 통째로 내보낸 뒤, 다른 샘플레이트로 내보낸 뒤, 틀다가 멈춘 뒤 */
void selfTestExportAfterAnything (test::Checker& check)
{
    const auto folder = test::freshFolder ("export-after");
    {
        Session session (folder, false);
        const test::BusySong busy (session);
        // 사이클 뒤에도 곡이 이어진다: 다른 빠르기로, 다른 음으로
        session.addTempoPoint (12.0, 90.0);
        for (auto* t : session.tracks())
            if (! session.isStack (*t))
                if (auto* clip = session.createClip (*t, test::BusySong::beats, test::BusySong::beats))
                    for (int i = 0; i < 8; ++i)
                        clip->getSequence().addNote (36 + i * 5, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1.5), 120, 0, nullptr);
        test::pumpMessages (300);
        double rate = 44100.0;
        const auto stems = [&] (const char* name)
        {
            Session::ExportOptions o;
            o.loopOnly = true;
            o.tailSeconds = 0.0;
            std::map<juce::String, juce::AudioBuffer<float>> out;
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            for (const auto& f : session.exportStems (folder.getChildFile (name), o))
                if (std::unique_ptr<juce::AudioFormatReader> r { formats.createReaderFor (f) })
                {
                    auto& b = out[f.getFileNameWithoutExtension()];
                    b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
                    r->read (&b, 0, b.getNumSamples(), 0, true, true);
                }
            return out;
        };
        const auto before = test::renderToBuffer (session, rate, true);
        const auto apart = stems ("before");
        const auto sameAfter = [&] (const char* what, const std::function<void()>& act)
        {
            act();
            const auto off = test::apartDb (before, test::renderToBuffer (session, rate, true));
            juce::String who;
            if (off > -90.0f)
            {
                act();
                for (const auto& [name, sound] : stems ("after"))
                {
                    const auto& was = apart.at (name);
                    auto from = -1;
                    for (int i = 0; i < juce::jmin (was.getNumSamples(), sound.getNumSamples()) && from < 0; ++i)
                        if (std::abs (was.getSample (0, i) - sound.getSample (0, i)) > 1.0e-4f)
                            from = i;
                    if (from >= 0)
                        who << "\n    " << name << " " << juce::String (test::apartDb (was, sound), 1) << " dB from " << juce::String (from / rate, 3) << " s";
                }
            }
            check (off < -90.0f, juce::String (what) + ", the loop exports as before (off by " + juce::String (off, 1) + " dB)" + who);
        };
        const auto whole = [&] (double at)
        {
            Session::ExportOptions o;
            o.sampleRate = at;
            o.tailSeconds = 1.0;
            session.exportAudio (folder.getChildFile ("whole.wav"), o);
        };
        sameAfter ("after exporting the whole song", [&] { whole (0.0); });
        sameAfter ("after exporting it at 96 kHz", [&] { whole (96000.0); });
       #if JUCE_MODAL_LOOPS_PERMITTED
        sameAfter ("after playing and stopping in the middle", [&]
        {
            te::test_utilities::EnginePlayer player (session.engine(), { .sampleRate = 48000.0, .blockSize = 256, .inputChannels = 0, .outputChannels = 2, .inputNames = {}, .outputNames = {} });
            const auto run = [&] (int blocks)
            {
                for (int i = 0; i < blocks; ++i)
                {
                    player.process (4800);
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
                }
            };
            run (3);
            session.setLoopEnabled (false);
            session.seek (7.0);
            session.togglePlay();
            run (30);
            session.togglePlay();
            session.setLoopEnabled (true);
        });
       #endif
    }
    folder.deleteRecursively();
}

void selfTestColdExport (test::Checker& check)
{
    const auto folder = test::freshFolder ("cold-export");
    juce::StringArray names;
    juce::File file;
    {
        Session session (folder, false);
        session.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session.tracks())
            session.deleteTrack (*t);
        session.setBpm (bpm);
        for (const auto& b : builtInPlugins())
        {
            if (! b.isInstrument || b.id == "orchestra") // 오케스트라는 라이브러리가 있어야 한다 (OrchestraTest)
                continue;
            auto* t = session.addBuiltInTrack (b.id, b.name);
            if (t == nullptr)
                continue;
            auto* clip = session.createClip (*t, slot * names.size(), slot);
            for (const auto beat : { 0.0, 4.0 })
                clip->getSequence().addNote (b.id == "drums" ? 38 : 60, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            names.add (b.name);
        }
        test::pumpMessages (200);
        file = session.currentFile();
        check (names.size() >= 4 && session.save(), "a song with every built-in instrument is saved (" + names.joinIntoString (", ") + ")");
    }

    const auto times = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("PD_REPEAT", "2").getIntValue());
    juce::StringArray wrong;
    for (int round = 0; round < times; ++round)
    {
        Session session (folder, false);
        if (! session.open (file))
        {
            wrong.add ("not opened");
            break;
        }
        session.setLoopRange (0.0, slot * names.size());
        double rate = 44100.0;
        const auto cold = test::renderToBuffer (session, rate, true); // 열자마자
        test::pumpMessages (1500);
        const auto warm = test::renderToBuffer (session, rate, true);
        const auto length = slot * 60.0 / bpm;
        for (int i = 0; i < names.size(); ++i)
        {
            const auto a = shapeOf (cold, rate, i * length, length), b = shapeOf (warm, rate, i * length, length);
            if (lostANote (a, b))
                wrong.add (names[i] + "\n    cold " + show (a) + "\n    warm " + show (b));
        }
    }
    check (wrong.isEmpty(), "a song exported right after it is opened sounds as it does later, " + juce::String (names.size()) + " instruments"
                                + (wrong.isEmpty() ? juce::String() : "\n  " + wrong.joinIntoString ("\n  ")));
    folder.deleteRecursively();
}

} // namespace pd
