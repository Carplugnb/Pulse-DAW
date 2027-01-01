#pragma once
#include <set>

#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"
#include "../bridge/WinScreen.h"
#include "../bridge/GpuInfo.h"

#include "SpliceTest.h"
#include "DrumTest.h"
#include "AudioPathTest.h"
#include "CoresTest.h"
#include "DawProjectTest.h"
#include "SoundTest.h"
#include "SynthVoicesTest.h"
#include "MixTest.h"
#include "OwnSoundsTest.h"
#include "StandInsTest.h"
#include "OrchestraTest.h"
#include "ExportTest.h"
#include "LifetimeTest.h"
#include "RoundTripTest.h"
#include "AiTest.h"
#include "VoiceTest.h"
#include "ScoreTest.h"
#include "../Edition.h"
#include "LinkTest.h"
#include "MidiDevicesTest.h"
#include "TestUtils.h"
#include "../engine/Tuner.h"
#include "../engine/InputMonitor.h"
#include "../engine/Metronome.h"
#include "../engine/StemSplitter.h"
#if JUCE_MODAL_LOOPS_PERMITTED
 #include <tracktion_engine/testing/tracktion_EnginePlayer.h> // 소리 장치 없이 엔진을 돌려 소리를 확인한다
#endif
#include "../engine/PluginCatalog.h"
#include "../engine/DeviceTuning.h"
#include "../ui/PluginImport.h"
#include "../ui/Haptics.h"
#include "../bridge/BinaryArch.h"
#include "../ui/SampleBrowser.h"
#include "../ui/Updater.h"
#include "../ui/PianoRoll.h"
#include "../ui/KeyboardPanel.h"
#include "../plugins/tune/PulseTune.h"
#include "../plugins/loudness/PulseLoudness.h"
#include "../plugins/master/PulseMaster.h"
#include "../engine/Score.h"
#include "../ui/Version.h"
#include "../engine/Presets.h"
#include "../ui/SystemInfo.h"
#include "DspTest.h"
#include "NamTestModel.h"
#include "../engine/PresetCatalog.h"
#include "../engine/Articulations.h"
#include "../plugins/orchestra/OrchestraProcessor.h"
#include "../plugins/orchestra/OrchestraEditor.h"
#include "../plugins/orchestra/OrchestraInstaller.h"

namespace pd
{

/** Loop Grid: 칸 만들기·틀기·멈추기·저장, 그리고 진짜 소리로 편곡 ↔ 칸 바꿈.
    `PD_SELFTEST_ONLY=liveloops PocketDAW --selftest` 로 이것만 돌릴 수 있다. */
inline void selfTestLiveLoops (test::Checker& check)
    {
        const auto llFolder = test::freshFolder ("live-loops");
        Session session (llFolder, false);
        session.newProject (true);
        session.setBpm (120.0);
        auto& um = session.undoManager();
        using Cell = Session::CellState;
        auto* keys = session.tracks()[1];
        auto* region = dynamic_cast<te::MidiClip*> (keys->getClips().getFirst());
        if (check (region != nullptr, "a MIDI region for the Loop Grid test"))
        {
            const auto regionBeats = session.clipLengthBeats (*region);
            const auto notes = region->getSequence().getNumNotes();
            const auto timelineClips = keys->getClips().size();
            auto* cell = dynamic_cast<te::MidiClip*> (session.copyToCell (*region, *keys, 2));
            check (cell != nullptr && cell->getClipSlot() != nullptr && session.cellClip (*keys, 2) == cell && session.sceneCount() >= 3
                       && std::abs (session.cellLengthBeats (*cell) - regionBeats) < 1.0e-6 && cell->getSequence().getNumNotes() == notes
                       && keys->getClips().size() == timelineClips && session.cellState (*keys, 2) == Cell::stopped,
                   "copy a region into a Loop Grid cell (" + juce::String (session.cellLengthBeats (cell != nullptr ? (te::Clip&) *cell : (te::Clip&) *region), 2) + " beats)");
            check (session.liveLoopColumns() >= 8 && session.cellClip (*session.tracks()[0], 2) == nullptr && session.cellState (*session.tracks()[0], 2) == Cell::empty,
                   "the grid shows at least eight scenes and other cells stay empty");
            um.undo();
            check (session.cellClip (*keys, 2) == nullptr, "undo takes the loop out of the cell");
            um.redo();
            check (session.cellClip (*keys, 2) != nullptr, "redo puts it back");

            // 빈 루프 (악기 트랙만) · 길이 · 다른 칸으로 · 편곡으로
            auto* bass = session.tracks()[0];
            auto* loop = session.createCellLoop (*bass, 0, 4.0);
            check (loop != nullptr && loop->getSequence().getNumNotes() == 0 && std::abs (session.cellLengthBeats (*loop) - 4.0) < 1.0e-6,
                   "an empty one-bar loop in a cell");
            session.setCellLength (*loop, 8.0);
            check (std::abs (session.cellLengthBeats (*session.cellClip (*bass, 0)) - 8.0) < 1.0e-6, "the loop length can change");
            check (session.copyCellToCell (*session.cellClip (*bass, 0), *bass, 1) != nullptr && session.cellClip (*bass, 1) != nullptr, "copy a loop to the next scene");
            auto* placed = session.copyCellToArrangement (*keys, 2, 16.0);
            check (placed != nullptr && placed->getClipSlot() == nullptr && placed->getTrack() == keys && std::abs (session.clipStartBeat (*placed) - 16.0) < 1.0e-6
                       && std::abs (session.clipLengthBeats (*placed) - regionBeats) < 1.0e-3 && keys->getClips().size() == timelineClips + 1,
                   "a loop goes back to the arrangement as one region");
            um.undo();

            // 소리 장치 없이: 틀면 재생이 시작되고 칸이 차례를 기다린다. 멈추면 칸도 멈추고 트랙은 편곡으로
            session.seek (5.0);
            check (session.launchCell (*keys, 2) && session.isPlaying() && std::abs (session.positionBeats() - 4.0) < 0.01
                       && (session.cellState (*keys, 2) == Cell::queued || session.cellState (*keys, 2) == Cell::playing),
                   "launching a cell while stopped starts playback from the bar");
            check (! session.launchCell (*bass, 7), "an empty cell does not launch");
            session.togglePlay();
            check (! session.isPlaying() && session.cellState (*keys, 2) == Cell::stopped && ! session.trackFollowsCells (*keys),
                   "stopping playback stops the cells and returns to the arrangement");
            session.setLaunchQuantisationBars (2.0);
            check (std::abs (session.launchQuantisationBars() - 2.0) < 1.0e-9, "launch quantisation can be set");
            session.setLaunchQuantisationBars (1.0);

            // 저장하고 다시 열어도 칸이 남는다
            check (session.save(), "save a project with loops");
            const auto file = session.currentFile();
            session.newProject (false);
            if (check (session.open (file), "and open it again"))
            {
                auto* k = session.tracks()[1];
                auto* c = dynamic_cast<te::MidiClip*> (session.cellClip (*k, 2));
                check (c != nullptr && c->getSequence().getNumNotes() == notes && session.cellClip (*session.tracks()[0], 1) != nullptr,
                       "the cells survive save and load");
            }
        }

       #if JUCE_MODAL_LOOPS_PERMITTED
        // 진짜 소리로: 칸을 틀면 다음 마디부터 그 트랙은 칸의 루프를 틀고(편곡 리전은 쉬고), 편곡으로 돌아가면 다음 마디부터 다시 리전을 튼다.
        // 편곡에서 길게 누른 노트는 칸으로 바뀌는 자리에서 꺼져야 한다 (걸려 남지 않게)
        {
            session.newProject (false); // 악기 트랙 하나 + 빈 리전 (0~16박)
            session.setBpm (120.0);     // 1박 = 0.5초, 1마디 = 2초
            session.setLoopEnabled (false);
            session.setMetronomeEnabled (false);
            auto* track = session.tracks()[0];
            auto* arranged = dynamic_cast<te::MidiClip*> (track->getClips().getFirst());
            if (check (arranged != nullptr, "(a region on an instrument track)"))
            {
                auto& seq = arranged->getSequence();
                seq.addNote (52, te::BeatPosition(), te::BeatDuration::fromBeats (16.0), 100, 0, nullptr); // E3 165 Hz, 길게
                for (int beat = 0; beat < 16; ++beat)
                    seq.addNote (57, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (0.5), 110, 0, nullptr); // A3 220 Hz, 박마다
                if (auto* loop = session.createCellLoop (*track, 0, 4.0))
                    for (int beat = 0; beat < 4; ++beat)
                        loop->getSequence().addNote (72, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (0.5), 110, 0, nullptr); // C5 523 Hz

                const double rate = 44100.0;
                te::test_utilities::EnginePlayer player (session.engine(), { .sampleRate = rate, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                                                .inputNames = {}, .outputNames = {} });
                juce::String trace;
                const auto run = [&] (double seconds)
                {
                    // 0.1초씩 돌리며 메시지 루프도 돌린다 (엔진과 앱의 타이머가 칸 상태를 바꾼다)
                    for (double done = 0.0; done < seconds - 1.0e-9; done += 0.1)
                    {
                        player.process ((int) std::round (rate * juce::jmin (0.1, seconds - done)));
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
                        trace << juce::String ((int) track->playSlotClips.get()) << (int) session.cellState (*track, 0) << " ";
                    }
                };
                const auto tone = [&] (double from, double to, double hz)
                {
                    const auto out = player.getOutput();
                    const auto a = (juce::int64) (from * rate), b = juce::jmin ((juce::int64) out.getNumFrames(), (juce::int64) (to * rate));
                    if (b <= a)
                        return 0.0f;
                    const auto coeff = 2.0 * std::cos (juce::MathConstants<double>::twoPi * hz / rate);
                    double s1 = 0.0, s2 = 0.0;
                    for (auto i = a; i < b; ++i)
                    {
                        const auto s0 = out.getSample (0, (choc::buffer::FrameCount) i) + coeff * s1 - s2;
                        s2 = s1;
                        s1 = s0;
                    }
                    return (float) (2.0 * std::sqrt (juce::jmax (0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2)) / (double) (b - a));
                };

                // 먼저 멈춘 채로 1초 돌려 그래프·악기를 데운다 (느린 기계에서 첫 소리가 늦게 나도 재는 구간에 걸리지 않게)
                run (1.0);
                const double t0 = 1.0;
                session.seek (0.0);
                session.togglePlay();
                run (1.0);                                         // 0~1초: 편곡
                check (session.launchCell (*track, 0), "launch the loop at 1 s (the next bar is at 2 s)");
                run (2.0);                                         // 2초부터 칸
                session.returnToArrangement();                     // 다음 마디(4초)에서 돌아간다
                run (2.0);
                session.togglePlay();

                const float e1 = tone (t0 + 0.2, t0 + 0.9, 164.81), a1 = tone (t0 + 0.2, t0 + 0.9, 220.0), c1 = tone (t0 + 0.2, t0 + 0.9, 523.25);
                const float e2 = tone (t0 + 2.2, t0 + 2.9, 164.81), a2 = tone (t0 + 2.2, t0 + 2.9, 220.0), c2 = tone (t0 + 2.2, t0 + 2.9, 523.25);
                const float a3 = tone (t0 + 4.2, t0 + 4.9, 220.0), c3 = tone (t0 + 4.2, t0 + 4.9, 523.25);
                const auto text = [] (std::initializer_list<float> values)
                {
                    juce::StringArray parts;
                    for (auto v : values)
                        parts.add (juce::String (v, 3));
                    return parts.joinIntoString ("/");
                };
                const auto ok1 = check (a1 > 0.004f && e1 > 0.004f && c1 < a1 * 0.2f, "before the launch the arrangement plays (" + text ({ e1, a1, c1 }) + ")");
                const auto ok2 = check (c2 > 0.004f && a2 < c2 * 0.15f && e2 < c2 * 0.15f,
                                        "from the next bar only the loop plays, and the held note is let go (" + text ({ e2, a2, c2 }) + ")");
                const auto ok3 = check (a3 > 0.004f && c3 < a3 * 0.2f, "after returning, the arrangement plays again from the bar (" + text ({ a3, c3 }) + ")");
                if (! (ok1 && ok2 && ok3))
                {
                    juce::String a, c;
                    for (double at = 0.0; at < 5.0; at += 0.1)
                    {
                        a << juce::String (tone (t0 + at, t0 + at + 0.1, 220.0), 3) << " ";
                        c << juce::String (tone (t0 + at, t0 + at + 0.1, 523.25), 3) << " ";
                    }
                    check.note ("track follows cells / cell state per 0.1 s: " + trace);
                    check.note ("A3 per 0.1 s from 1.5 s: " + a);
                    check.note ("C5 per 0.1 s from 1.5 s: " + c);
                }
            }
        }

        // 칸에 바로 녹음: 1마디를 녹음하면 그 칸의 루프가 되고 (편곡에는 남지 않는다) 곧바로 이어 돈다. 실제 시간대로 흘린다
        {
            session.newProject (false);
            session.setBpm (120.0);
            session.setLoopEnabled (false);
            session.setMetronomeEnabled (false);
            session.setCountInBars (0);
            auto* track = session.tracks()[0];
            const auto regionsBefore = track->getClips().size();
            const double rate = 44100.0;
            te::test_utilities::EnginePlayer player (session.engine(), { .sampleRate = rate, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                                            .inputNames = {}, .outputNames = {} });
            const auto runRealtime = [&] (double seconds, std::function<void (double)> atTime = {})
            {
                const auto startMs = juce::Time::getMillisecondCounterHiRes();
                for (double done = 0.0; done < seconds - 1.0e-9; done += 0.05)
                {
                    player.process ((int) std::round (rate * 0.05));
                    if (atTime)
                        atTime (done);
                    const auto due = startMs + (done + 0.05) * 1000.0;
                    while (juce::Time::getMillisecondCounterHiRes() < due)
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
                }
            };
            runRealtime (0.5);
            session.seek (0.0);
            check (session.recordIntoCell (*track, 1, 1) && session.isRecording() && session.isRecordingCell (*track, 1),
                   "recording into a cell starts at the bar");
            bool played1 = false, played2 = false, released1 = false, released2 = false;
            runRealtime (2.6, [&] (double t)
            {
                if (! played1 && t >= 0.25) { session.previewNoteOn (60, 100); played1 = true; }
                if (! released1 && t >= 0.7) { session.previewNoteOff (60); released1 = true; }
                if (! played2 && t >= 1.25) { session.previewNoteOn (67, 100); played2 = true; }
                if (! released2 && t >= 1.7) { session.previewNoteOff (67); released2 = true; }
            });
            auto* loop = dynamic_cast<te::MidiClip*> (session.cellClip (*track, 1));
            juce::StringArray notes;
            if (loop != nullptr)
                for (auto* n : loop->getSequence().getNotes())
                    notes.add (juce::String (n->getNoteNumber()) + "@" + juce::String (n->getStartBeat().inBeats(), 1));
            const auto state = session.cellState (*track, 1);
            check (loop != nullptr && ! session.isRecording() && notes.size() == 2 && std::abs (session.cellLengthBeats (*loop) - 4.0) < 1.0e-6
                       && track->getClips().size() == regionsBefore && (state == Session::CellState::playing || state == Session::CellState::queued),
                   "after the bar the take becomes the cell's loop and keeps playing (" + notes.joinIntoString (" ") + ")");
            session.togglePlay();
            session.undo();
            check (session.cellClip (*track, 1) == nullptr && track->getClips().size() == regionsBefore, "one undo takes the recorded loop away");

            // 오디오 트랙도: 마이크 소리를 1마디 녹음하면 그 칸의 오디오 루프가 된다 (앞뒤는 잘린다)
            auto* audioTrack = session.addAudioTrack();
            if (check (audioTrack != nullptr, "(an audio track)"))
            {
                session.setRecordTestInput (true);
                session.seek (0.0);
                check (session.recordIntoCell (*audioTrack, 0, 1) && session.isRecordingAudio(), "recording sound into a cell starts");
                int fed = 0;
                runRealtime (2.6, [&] (double t)
                {
                    juce::AudioBuffer<float> block (1, 512);
                    while (fed < (int) ((t + 0.05) * 44100.0))
                    {
                        for (int i = 0; i < 512; ++i)
                            block.setSample (0, i, 0.4f * std::sin (juce::MathConstants<float>::twoPi * 330.0f * (float) (fed + i) / 44100.0f));
                        session.feedRecordTestInput (block);
                        fed += 512;
                    }
                });
                auto* loop = dynamic_cast<te::WaveAudioClip*> (session.cellClip (*audioTrack, 0));
                const auto astate = session.cellState (*audioTrack, 0);
                check (loop != nullptr && ! session.isRecording() && audioTrack->getClips().isEmpty()
                           && std::abs (session.cellLengthBeats (*loop) - 4.0) < 0.1
                           && (astate == Session::CellState::playing || astate == Session::CellState::queued),
                       "the sound take becomes a one-bar audio loop in the cell and plays on ("
                           + (loop != nullptr ? juce::String (session.cellLengthBeats (*loop), 2) : juce::String ("-")) + " beats, "
                           + juce::String (audioTrack->getClips().size()) + " regions left" + (session.lastRecordError().isNotEmpty() ? ", " + session.lastRecordError() : juce::String()) + ")");
                if (session.isPlaying())
                    session.togglePlay();
                session.setRecordTestInput (false);
            }
        }
       #endif
        llFolder.deleteRecursively();
    }

/** 코드 트랙: 코드 이름·읽기, Chord Finder (MIDI·오디오), 코드 트랙 고치기·저장, 코드로 리전 만들기.
    `PD_SELFTEST_ONLY=chords PocketDAW --selftest` 로 이것만 돌릴 수 있다. */
inline void selfTestChords (test::Checker& check)
{
    using namespace chords;
    // 이름과 읽기
    {
        const std::pair<const char*, bool> names[] = { { "C", false }, { "Am7", false }, { "F#m7b5", false }, { "C/G", false }, { "Bbmaj7", true },
                                                       { "Dsus4", false }, { "Ebm", true }, { "G7sus4", false }, { "Cadd9", false }, { "Caug", false },
                                                       { "Bdim7", false }, { "Fm6", false }, { "A9", false }, { "Dm9", false }, { "EmMaj7", false }, { "C6", false } };
        juce::StringArray wrong;
        for (const auto& [text, flats] : names)
            if (const auto c = parse (text); ! c || name (*c, flats) != text)
                wrong.add (text);
        check (wrong.isEmpty(), "chord names read and write back the same (" + wrong.joinIntoString (" ") + ")");
        const auto as = [] (const char* text) { const auto c = parse (text); return c ? name (*c) : juce::String ("-"); };
        check (as ("CM7") == "Cmaj7" && as ("C-7") == "Cm7" && as ("Co7") == "Cdim7" && as ("C+") == "Caug" && as ("C/C") == "C" && as ("Dsus") == "Dsus4"
                   && as ("H7") == "-" && as ("") == "-" && as ("C/X") == "-",
               "other ways of writing chords are understood");
        check (keyPrefersFlats (5, false) && keyPrefersFlats (2, true) && ! keyPrefersFlats (7, false) && ! keyPrefersFlats (9, true), "keys with flats");
    }

    // Chord Finder: 음높이 무게로
    {
        const auto weights = [] (const std::vector<int>& pcs)
        {
            std::array<double, 12> w {};
            for (auto p : pcs)
                w[(size_t) (p % 12)] += 1.0;
            return w;
        };
        const auto found = [&] (std::array<double, 12> w, int lowest)
        {
            const auto c = detect (w, lowest);
            return c ? name (*c, true) : juce::String ("-");
        };
        juce::StringArray results;
        const std::tuple<std::vector<int>, int, const char*> cases[] = {
            { { 0, 4, 7 }, 0, "C" }, { { 9, 0, 4 }, 9, "Am" }, { { 9, 0, 4, 7 }, 9, "Am7" }, { { 0, 4, 7, 9 }, 0, "C6" }, { { 7, 11, 2, 5 }, 7, "G7" },
            { { 5, 9, 0 }, 0, "F/C" }, { { 11, 2, 5, 9 }, 11, "Bm7b5" }, { { 0, 5, 7 }, 0, "Csus4" }, { { 2, 6, 9, 0 }, 2, "D7" }, { { 0, 4, 7, 11 }, -1, "Cmaj7" },
            { { 3, 6, 9 }, 3, "Ebdim" }, { { 0, 4, 8 }, 0, "Caug" }, { { 2, 5, 9 }, -1, "Dm" } };
        bool all = true;
        for (const auto& [pcs, lowest, expected] : cases)
        {
            const auto got = found (weights (pcs), lowest);
            results.add (got);
            all = all && got == expected;
        }
        check (all, "Chord Finder names chords from their notes (" + results.joinIntoString (" ") + ")");
        auto passing = weights ({ 0, 4, 7 });
        passing[2] = 0.15; // 지나가는 음
        check (found (passing, 0) == "C" && found ({}, -1) == "-", "a passing note does not change the chord, and silence has none");
    }

    // 화음 소리 (성부 진행)
    {
        const auto c = voicing (*parse ("C"), 62);
        const auto f = voicing (*parse ("F"), 62, { 60, 64, 67 });
        const auto g = voicing (*parse ("G"), 62, { 60, 64, 67 });
        const auto text = [] (const std::vector<int>& v) { juce::StringArray a; for (auto n : v) a.add (juce::String (n)); return a.joinIntoString (","); };
        check (c.size() == 3 && std::abs ((c[0] + c[1] + c[2]) / 3.0 - 62.0) < 6.0 && f == std::vector<int> { 60, 65, 69 } && g == std::vector<int> { 59, 62, 67 },
               "chord voicings move by the smallest steps (" + text (c) + " | " + text (f) + " | " + text (g) + ")");
        check (bassNote (*parse ("F/C"), 36) == 36 && bassNote (*parse ("A"), 36) == 45 && voicing (*parse ("G9"), 62).size() == 4, "bass notes and four-note hands");
    }

    const auto folder = test::freshFolder ("chords");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    const auto undo = [&session] { session.undoManager().undo(); }; // 프로젝트를 새로 열면 되돌리기 기록도 새것이다
    const auto redo = [&session] { session.undoManager().redo(); };

    // 코드 트랙 고치기
    {
        check (! session.chordTrackShown() && session.chordEvents().empty() && session.chordIndexAt (0.0) == -1, "a new project has no chords");
        session.setChord (0.0, *parse ("C"));
        session.setChord (4.0, *parse ("Am"));
        session.setChord (8.0, *parse ("F"));
        session.setChord (12.0, *parse ("G"));
        auto all = session.chordEvents();
        check (all.size() == 4 && session.chordTrackShown() && session.chordIndexAt (5.0) == 1 && session.chordIndexAt (15.9) == 3 && session.chordIndexAt (16.0) == -1
                   && std::abs (session.chordEndBeat (3) - 16.0) < 1.0e-9 && std::abs (session.chordEndBeat (0) - 4.0) < 1.0e-9,
               "chords go on the chord track and last until the next one (the last one to the end of its bar)");
        session.setChord (4.0, *parse ("Am7"));
        check (session.chordEvents().size() == 4 && session.chordName (session.chordEvents()[1].chord) == "Am7", "a chord in the same place is replaced");
        check (session.moveChord (1, 6.0) == 1 && session.chordIndexAt (5.0) == 0 && std::abs (session.chordEvents()[1].beat - 6.0) < 1.0e-9, "a chord moves");
        undo();
        check (std::abs (session.chordEvents()[1].beat - 4.0) < 1.0e-9, "undo moves it back");
        session.removeChord (3);
        check (session.chordEvents().size() == 3, "a chord is deleted");
        undo();
        check (session.clearChords (4.0, 12.0) == 2 && session.chordEvents().size() == 2, "chords in a range are cleared");
        undo();
        check (session.chordEvents().size() == 4, "and undo brings them back");
        session.setKey (5, false); // F 장조: 내림표로
        session.setChord (16.0, *parse ("Bb"));
        check (session.chordName (session.chordEvents().back().chord) == "Bb", "chord names follow the project key (flats in F)");
        undo();
        session.setKey (0, false);

        check (session.save(), "save a project with chords");
        const auto file = session.currentFile();
        session.newProject (false);
        check (session.chordEvents().empty(), "(another project)");
        if (check (session.open (file), "open it again"))
        {
            all = session.chordEvents();
            check (all.size() == 4 && session.chordName (all[1].chord) == "Am7" && session.chordTrackShown(), "the chord track survives save and load");
        }
    }

    // Chord Finder: MIDI 리전에서 (마디마다, 반 마디에서 바뀌는 것도)
    {
        session.newProject (false);
        session.setBpm (120.0);
        auto* track = session.tracks()[0];
        auto* region = dynamic_cast<te::MidiClip*> (track->getClips().getFirst());
        if (check (region != nullptr, "(a MIDI region)"))
        {
            session.resizeClip (*region, 24.0);
            auto& seq = region->getSequence();
            const auto chordAt = [&] (double beat, double length, std::initializer_list<int> notes)
            {
                for (auto n : notes)
                    seq.addNote (n, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (length * 0.95), 96, 0, nullptr);
            };
            chordAt (0.0, 4.0, { 48, 60, 64, 67 });   // C
            chordAt (4.0, 4.0, { 45, 57, 60, 64 });   // Am
            chordAt (8.0, 4.0, { 48, 53, 57, 60 });   // F/C
            chordAt (12.0, 4.0, { 43, 55, 59, 62, 65 }); // G7
            chordAt (16.0, 2.0, { 50, 62, 65, 69 });  // Dm
            chordAt (18.0, 2.0, { 43, 59, 62, 67 });  // G
            seq.addNote (62, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (0.25), 70, 0, nullptr); // 지나가는 음
            const auto count = session.detectChords (*region);
            juce::StringArray got;
            for (const auto& e : session.chordEvents())
                got.add (juce::String (e.beat, 1) + ":" + session.chordName (e.chord));
            check (count == 6 && got.joinIntoString (" ") == "0.0:C 4.0:Am 8.0:F/C 12.0:G7 16.0:Dm 18.0:G",
                   "Chord Finder writes the chords of a MIDI region onto the chord track (" + got.joinIntoString (" ") + ")");
            undo();
            check (session.chordEvents().empty(), "undo takes them off again");
            redo();
        }
    }

    // Chord Finder: 오디오 리전에서 (사인파로 만든 화음)
    {
        const auto wav = folder.getChildFile ("chords.wav");
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
            auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
            const auto section = [] (std::initializer_list<double> hz, double seconds)
            {
                juce::AudioBuffer<float> b (1, (int) (44100.0 * seconds));
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    double v = 0.0;
                    for (auto f : hz)
                        v += 0.2 * std::sin (juce::MathConstants<double>::twoPi * f * i / 44100.0);
                    b.setSample (0, i, (float) v);
                }
                return b;
            };
            if (writer != nullptr)
            {
                auto am = section ({ 110.0, 220.0, 261.63, 329.63 }, 4.0); // A2 A3 C4 E4: 2마디 (120 BPM)
                auto f = section ({ 87.31, 174.61, 220.0, 261.63 }, 4.0);   // F2 F3 A3 C4
                writer->writeFromAudioSampleBuffer (am, 0, am.getNumSamples());
                writer->writeFromAudioSampleBuffer (f, 0, f.getNumSamples());
            }
        }
        session.clearChords (0.0, 1000.0);
        juce::FileInputStream in (wav);
        auto* audio = in.openedOk() ? session.importAudio (in, "chords.wav", 0.0, nullptr) : nullptr;
        if (check (audio != nullptr, "(an audio region of chords)"))
        {
            session.setClipFollowsTempo (*audio, false);
            const auto count = session.detectChords (*audio);
            juce::StringArray got;
            for (const auto& e : session.chordEvents())
                got.add (juce::String (e.beat, 1) + ":" + session.chordName (e.chord));
            check (count == 2 && got.joinIntoString (" ") == "0.0:Am 8.0:F", "Chord Finder hears the chords of an audio region (" + got.joinIntoString (" ") + ")");
        }
    }

    // 코드 진행 넣기 (조에 맞춰 마디마다)
    {
        session.clearChords (0.0, 1000.0);
        const auto names = [&]
        {
            juce::StringArray out;
            for (const auto& e : session.chordEvents())
                out.add (juce::String (e.beat, 0) + ":" + session.chordName (e.chord));
            return out.joinIntoString (" ");
        };
        session.addChordsPerBar (1.0, chordsOf (progressions (false)[0], 0)); // C 장조, 첫 마디부터 (1박을 눌러도 그 마디)
        const auto major = names();
        undo();
        session.setKey (9, true);                                            // A 단조
        session.addChordsPerBar (8.0, chordsOf (progressions (true)[0], 9));
        const auto minor = names();
        undo();
        session.setKey (0, false);
        check (major == "0:C 4:G 8:Am 12:F" && minor == "8:Am 12:F 16:C 20:G" && session.chordEvents().empty(),
               "progressions in the project key, one chord per bar (" + major + " | " + minor + ")");
    }

    // 코드 트랙으로 리전 만들기 (패드 · 리듬 · 아르페지오 · 베이스 · 근음-5도)
    {
        session.clearChords (0.0, 1000.0);
        session.setChord (0.0, *parse ("C"));
        session.setChord (4.0, *parse ("Am"));
        session.setChord (8.0, *parse ("F"));
        session.setChord (12.0, *parse ("G"));
        auto* track = session.addInstrumentTrack (InstrumentPreset::keys);
        const auto describe = [&] (te::MidiClip* clip)
        {
            if (clip == nullptr)
                return juce::String ("none");
            return juce::String (session.clipStartBeat (*clip), 1) + "+" + juce::String (session.clipLengthBeats (*clip), 1) + " notes "
                   + juce::String (clip->getSequence().getNumNotes());
        };
        const auto chordTonesOnly = [&] (te::MidiClip& clip)
        {
            for (auto* n : clip.getSequence().getNotes())
            {
                const auto beat = session.clipStartBeat (clip) + n->getStartBeat().inBeats();
                const auto index = session.chordIndexAt (beat);
                if (index < 0)
                    return false;
                const auto pcs = pitchClasses (session.chordEvents()[(size_t) index].chord);
                if (std::find (pcs.begin(), pcs.end(), n->getNoteNumber() % 12) == pcs.end())
                    return false;
            }
            return true;
        };
        if (check (track != nullptr, "(a track to play the chords)"))
        {
            juce::StringArray made;
            bool ok = true;
            const std::pair<Session::ChordStyle, int> styles[] = { { Session::ChordStyle::pad, 12 }, { Session::ChordStyle::rhythm, 96 },
                                                                   { Session::ChordStyle::arpeggio, 64 }, { Session::ChordStyle::bass, 16 },
                                                                   { Session::ChordStyle::bassFifth, 16 } };
            for (const auto& [style, notes] : styles)
            {
                auto* clip = session.createClipFromChords (*track, style);
                made.add (describe (clip));
                ok = ok && clip != nullptr && clip->getSequence().getNumNotes() == notes && std::abs (session.clipLengthBeats (*clip) - 16.0) < 1.0e-6
                     && chordTonesOnly (*clip);
                if (style == Session::ChordStyle::bass && clip != nullptr)
                    for (auto* n : clip->getSequence().getNotes())
                        ok = ok && n->getNoteNumber() >= 36 && n->getNoteNumber() < 48;
                undo();
            }
            check (ok && track->getClips().isEmpty(), "regions that play the chord track in five styles (" + made.joinIntoString (" | ") + ")");

            session.setLoopRange (4.0, 12.0);
            session.setLoopEnabled (true);
            auto* cycled = session.createClipFromChords (*track, Session::ChordStyle::pad);
            check (cycled != nullptr && std::abs (session.clipStartBeat (*cycled) - 4.0) < 1.0e-6 && std::abs (session.clipLengthBeats (*cycled) - 8.0) < 1.0e-6
                       && cycled->getSequence().getNumNotes() == 6,
                   "with the cycle on, only the cycle range (" + describe (cycled) + ")");
            session.setLoopEnabled (false);
        }
    }
    // MIDI 파일의 템포 변화 (마디 중간이어도 그 박 그대로): 빈 프로젝트로 가져오면 템포 지도가 따라온다
    {
        session.newProject (false);
        if (auto* c = session.tracks()[0]->getClips().getFirst())
            session.deleteClip (*c);
        juce::MidiMessageSequence conductor, notes;
        conductor.addEvent (juce::MidiMessage::tempoMetaEvent (500000)); // 120
        auto slower = juce::MidiMessage::tempoMetaEvent (666667);       // 90
        slower.setTimeStamp (6.0 * 480.0);
        conductor.addEvent (slower);
        auto on = juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), off = juce::MidiMessage::noteOff (1, 60);
        off.setTimeStamp (480.0);
        notes.addEvent (on);
        notes.addEvent (off);
        juce::MidiFile file;
        file.setTicksPerQuarterNote (480);
        file.addTrack (conductor);
        file.addTrack (notes);
        juce::MemoryOutputStream out;
        file.writeTo (out);
        juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
        session.importMidi (in, "tempo.mid");
        const auto points = session.tempoPoints();
        juce::StringArray text;
        for (const auto& p : points)
            text.add (juce::String (p.beat, 1) + ":" + juce::String (p.bpm, 0));
        check (points.size() == 2 && std::abs (points[1].beat - 6.0) < 1.0e-6 && std::abs (points[1].bpm - 90.0) < 0.1,
               "a MIDI file's tempo changes come in where they are (" + text.joinIntoString (" ") + ")");
    }
    folder.deleteRecursively();
}

/** MIDI 배우기: 화면의 조절기를 움직이고 CC 를 보내면 이어지고, 그 뒤로 CC 가 조절기를 움직인다.
    `PD_SELFTEST_ONLY=midilearn PocketDAW --selftest` 로 이것만 돌릴 수 있다. */
inline void selfTestMidiLearn (test::Checker& check)
{
    const auto folder = test::freshFolder ("midi-learn");
    Session session (folder, false);
    session.newProject (true);
    const auto cc = [] (int number, int value, int channel = 1) { return juce::MidiMessage::controllerEvent (channel, number, value); };
    auto* keys = session.tracks()[1];
    auto* vp = keys != nullptr ? keys->getVolumePlugin() : nullptr;
    auto* instrument = keys != nullptr ? session.instrumentOf (*keys) : nullptr;
    if (! check (vp != nullptr && instrument != nullptr && instrument->getNumAutomatableParameters() > 0, "(a track with volume and an instrument)"))
        return;
    auto instrumentParam = instrument->getAutomatableParameter (0);

    check (session.midiMappings().empty() && ! session.handleControllerMessage (cc (21, 64)), "a new project has no assignments and CCs do nothing");
    session.setMidiLearn (true);
    check (! session.handleControllerMessage (cc (21, 10)) && session.midiMappings().empty(), "learning waits until a control on screen moves");
    session.setVolumeDb (*keys, -12.0f, true); // 사람이 화면의 볼륨을 움직였다
    check (session.midiLearnTargetName().contains (keys->getName()), "the moved control is remembered (" + session.midiLearnTargetName() + ")");
    juce::String learnt;
    session.onMidiLearnt = [&learnt] (const juce::String& text) { learnt = text; };
    const auto assigned = session.handleControllerMessage (cc (21, 30));
    check (assigned && session.midiMappings().size() == 1 && session.midiMappings()[0].controller == 21 && learnt.contains ("CC 21"),
           "then turning a knob on the controller assigns it (" + learnt + ")");
    session.setPan (*keys, -0.5f, true);
    session.handleControllerMessage (cc (22, 64, 2));
    instrumentParam->setNormalisedParameter (0.3f, juce::sendNotificationSync);
    session.handleControllerMessage (cc (23, 64));
    check (session.midiMappings().size() == 3 && session.midiMappings()[1].channel == 2, "several assignments in one go (channels too)");
    // 같은 CC 를 다른 조절기에: 옛 할당은 떨어진다
    session.setVolumeDb (*session.tracks()[0], -6.0f, true);
    session.handleControllerMessage (cc (23, 90));
    auto maps = session.midiMappings();
    check (maps.size() == 3 && maps.back().controller == 23 && maps.back().name.contains (session.tracks()[0]->getName()), "one CC drives one control");
    session.setMidiLearn (false);
    session.undoManager().undo();
    check (session.midiMappings().size() == 3 && session.midiMappings().back().name.contains (instrument->getName()), "undo puts the previous assignment back");

    // 할당대로 움직인다
    session.handleControllerMessage (cc (21, 127));
    session.handleControllerMessage (cc (22, 0, 2));
    session.handleControllerMessage (cc (23, 0));
    check (std::abs (vp->volParam->getCurrentNormalisedValue() - 1.0f) < 0.01f && std::abs (vp->panParam->getCurrentNormalisedValue()) < 0.01f
               && std::abs (instrumentParam->getCurrentNormalisedValue()) < 0.01f,
           "the controller moves the assigned volume, pan and instrument knob");
    check (! session.handleControllerMessage (cc (22, 64, 1)), "the same CC on another channel is not assigned");

    // 손잡이를 돌린 것은 되돌리기 한 단계, 그다음 할당, 그다음 화면의 페이더 (UI 시험과 같은 순서)
    {
       #if JUCE_MODAL_LOOPS_PERMITTED
        // 엔진이 미뤄 둔 일(리전 순서 정리 같은)을 먼저 끝낸다: 앱에서는 메시지 루프가 늘 돌고 있다
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
       #endif
        session.clearMidiMappings();
        auto* first = session.tracks()[0];
        auto& volume = *first->getVolumePlugin()->volParam;
        const auto before = volume.getCurrentNormalisedValue();
        session.setMidiLearn (true);
        session.setVolumeDb (*first, -9.0f, true);
        const auto faded = volume.getCurrentNormalisedValue();
        session.handleControllerMessage (cc (74, 100));
        session.setMidiLearn (false);
        session.handleControllerMessage (cc (74, 0));
        session.handleControllerMessage (cc (74, 5));
        const auto turned = volume.getCurrentNormalisedValue();
        auto& um = session.undoManager();
        juce::StringArray steps;
        for (int i = 0; i < 3; ++i)
        {
            steps.add (um.getUndoDescription());
            session.undo();
           #if JUCE_MODAL_LOOPS_PERMITTED
            juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
           #endif
            if (um.getNumActionsInCurrentTransaction() > 0)
            {
                juce::Array<const juce::UndoableAction*> acts;
                um.getActionsInCurrentTransaction (acts);
                std::map<std::string, int> kinds;
                for (auto* a : acts)
                    ++kinds[typeid (*a).name()];
                juce::String text;
                for (auto& [k, n] : kinds)
                    text << k << " x" << n << " ";
                check.note ("something wrote after undo: " + text);
            }
            steps.add (juce::String (volume.getCurrentNormalisedValue(), 3) + "/" + juce::String ((int) session.midiMappings().size()));
        }
        check (std::abs (turned - 5.0f / 127.0f) < 0.01f && std::abs (volume.getCurrentNormalisedValue() - before) < 0.01f && session.midiMappings().empty(),
               "a controller turn, the assignment and the fader undo one by one (" + juce::String (before, 3) + " " + juce::String (faded, 3) + " | "
                   + steps.joinIntoString (" ") + ")");
        session.redo();
        session.redo();
        check (session.midiMappings().size() == 1 && std::abs (volume.getCurrentNormalisedValue() - faded) < 0.01f, "and redo brings the fader and the assignment back");
        session.undo();
        session.undo();
        session.setMidiLearn (true); // 아래 시험을 위해 할당 셋을 다시
        session.setVolumeDb (*keys, -12.0f, true);
        session.handleControllerMessage (cc (21, 30));
        session.setPan (*keys, -0.5f, true);
        session.handleControllerMessage (cc (22, 64, 2));
        instrumentParam->setNormalisedParameter (0.3f, juce::sendNotificationSync);
        session.handleControllerMessage (cc (23, 64));
        session.setMidiLearn (false);
    }

    // 저장하고 다시 열어도 (플러그인을 새로 만든 뒤에도) 이어져 있다
    check (session.save(), "save a project with assignments");
    const auto file = session.currentFile();
    session.newProject (false);
    check (session.midiMappings().empty(), "(another project has none)");
    if (check (session.open (file), "open it again"))
    {
        auto* k = session.tracks()[1];
        session.handleControllerMessage (cc (21, 0));
        check (session.midiMappings().size() == 3 && k->getVolumePlugin()->volParam->getCurrentNormalisedValue() < 0.01f,
               "assignments survive save and load and still work");
        session.removeMidiMapping (0);
        check (session.midiMappings().size() == 2 && ! session.handleControllerMessage (cc (21, 64)), "an assignment can be removed");
        session.clearMidiMappings();
        check (session.midiMappings().empty(), "and all of them cleared");
        session.undoManager().undo();
        check (session.midiMappings().size() == 2, "(undo brings them back)");
    }
    folder.deleteRecursively();
}

/** 오디오 리전 편집과 그 자리에서 오디오로 (따로 연 프로젝트에서). PD_SELFTEST_ONLY=audioedit */
inline void selfTestAudioEdit (test::Checker& check)
{
    const auto editFolder = test::freshFolder ("audio-edit");
    Session session (editFolder, false);
    session.newProject (true);
    auto& um = session.undoManager();
    session.setBpm (120.0);
    session.setLoopEnabled (false);
    const auto wav = editFolder.getChildFile ("sine.wav");
    test::writeSineWav (wav, 2.0, 440.0); // 진폭 0.5 (16비트)
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "sine.wav", 4.0);
    if (check (clip != nullptr, "an audio region to edit"))
    {
        const auto clipId = clip->itemID;
        const auto beats = session.clipLengthBeats (*clip);
        check (std::abs (beats - 4.0) < 0.01, "2 s at 120 BPM is 4 beats (" + juce::String (beats, 3) + ")");

        // 노멀라이즈: 0.5 → -0.3 dB 가 되게 게인 +5.72 dB
        const auto gain = session.normaliseClip (*clip);
        const auto expected = -0.3f - juce::Decibels::gainToDecibels (0.5f);
        check (gain.has_value() && std::abs (*gain - expected) < 0.05f && std::abs (clip->getGainDB() - expected) < 0.05f,
               "normalise sets the region gain so the peak is -0.3 dB (" + juce::String (gain.value_or (0.0f), 2) + " dB)");
        um.undo();
        check (std::abs (clip->getGainDB()) < 0.01f, "undo puts the gain back");

        // 뒤집기 · 음높이
        session.setClipReversed (*clip, true);
        session.setClipPitch (*clip, 3.0f);
        check (clip->getIsReversed() && std::abs (clip->getPitchChange() - 3.0f) < 1.0e-6 && clip->getTimeStretchMode() != te::TimeStretcher::disabled
                   && std::abs (session.clipLengthBeats (*clip) - beats) < 1.0e-6,
               "reverse and pitch keep the region length");
        um.undo();
        um.undo();
        check (! clip->getIsReversed() && std::abs (clip->getPitchChange()) < 1.0e-6, "undo both");

        // 속도: 반 속도면 리전이 두 배로 길어지고 음높이는 그대로
        session.setClipSpeed (*clip, 0.5);
        check (std::abs (session.clipSpeed (*clip) - 0.5) < 1.0e-6 && std::abs (session.clipLengthBeats (*clip) - 2.0 * beats) < 0.01
                   && std::abs (session.clipStartBeat (*clip) - 4.0) < 1.0e-6 && clip->getTimeStretchMode() != te::TimeStretcher::disabled,
               "half speed doubles the region from its start (" + juce::String (session.clipLengthBeats (*clip), 2) + " beats)");
        session.setClipSpeed (*clip, 2.0);
        check (std::abs (session.clipLengthBeats (*clip) - 0.5 * beats) < 0.01, "double speed halves it");
        um.undo();
        um.undo();
        check (std::abs (session.clipSpeed (*clip) - 1.0) < 1.0e-6 && std::abs (session.clipLengthBeats (*clip) - beats) < 0.01, "undo returns to normal speed");

        // 템포 따라가기: 켜면 템포를 바꿔도 박 길이를 지킨다 (끄면 초 길이를 지킨다)
        session.setClipFollowsTempo (*clip, true);
        check (session.clipFollowsTempo (*clip) && std::abs (session.clipLengthBeats (*clip) - beats) < 0.01, "follow tempo on: same beats");
        um.beginNewTransaction ("Tempo"); // 되돌리기 단계는 화면이 연다
        session.setBpm (60.0);
        check (std::abs (session.clipLengthBeats (*clip) - beats) < 0.02 && std::abs (session.clipStartBeat (*clip) - 4.0) < 0.01,
               "at half the tempo the region keeps its beats (" + juce::String (session.clipLengthBeats (*clip), 2) + ")");
        um.undo(); // 템포
        um.undo(); // 따라가기
        check (! session.clipFollowsTempo (*clip) && std::abs (session.bpm() - 120.0) < 0.01, "undo both");

        // 그 자리에서 오디오로: MIDI 리전 (악기 소리) → 바로 아래 새 오디오 트랙의 같은 자리, 원래 리전은 음소거
        auto* keys = session.tracks()[1];
        auto* midi = keys->getClips().getFirst();
        const auto tracksBefore = session.tracks().size();
        const auto midiStart = session.clipStartBeat (*midi), midiLength = session.clipLengthBeats (*midi);
        auto* bounced = session.bounceInPlace (*midi);
        if (check (bounced != nullptr && session.tracks().size() == tracksBefore + 1, "bounce in place makes an audio region on a new track"))
        {
            auto* newTrack = dynamic_cast<te::AudioTrack*> (bounced->getTrack());
            check (newTrack != nullptr && session.tracks().indexOf (newTrack) == 2 && session.isAudioTrack (*newTrack)
                       && newTrack->getName().startsWith (keys->getName()),
                   "the new track sits right below (" + (newTrack != nullptr ? newTrack->getName() : juce::String()) + ")");
            check (std::abs (session.clipStartBeat (*bounced) - midiStart) < 0.01 && std::abs (session.clipLengthBeats (*bounced) - midiLength) < 0.01
                       && session.isClipMuted (*keys->getClips().getFirst()),
                   "same place and length, and the MIDI region is muted");
            // 바운스한 소리가 들린다: 그 트랙만 솔로로 렌더
            double sr = 44100.0;
            session.setLoopRange (midiStart, midiStart + midiLength);
            session.setSolo (*newTrack, true);
            const auto level = test::rms (test::renderToBuffer (session, sr, true));
            session.setSolo (*newTrack, false); // 솔로는 되돌리기에 들지 않는다
            check (level > 0.003f, "the bounced audio plays (" + juce::String (level, 4) + ")");
            um.undo();
            check (session.tracks().size() == tracksBefore && ! session.isClipMuted (*keys->getClips().getFirst()), "one undo takes the whole bounce back");
        }

        // 함께 쓰는 울림으로 보내던 트랙이면 만든 오디오도 그만큼 보낸다 (마른 소리로 바뀌지 않게)
        session.setBusSend (*keys, Session::Bus::reverb, 0.5f, true);
        {
            auto* wet = session.bounceInPlace (*keys->getClips().getFirst());
            auto* newTrack = wet != nullptr ? dynamic_cast<te::AudioTrack*> (wet->getTrack()) : nullptr;
            const auto sent = newTrack != nullptr ? session.busSend (*newTrack, Session::Bus::reverb) : 0.0f;
            check (sent > 0.4f && std::abs (sent - session.busSend (*keys, Session::Bus::reverb)) < 0.01f, "the bounced track is sent to the shared reverb as before (" + juce::String (sent, 2) + ")");
            um.undo(); // 바운스
            um.undo(); // 보내기
            check (session.tracks().size() == tracksBefore && session.busSend (*keys, Session::Bus::reverb) < 0.01f, "(both undone)");
        }

        // 묶음 안의 트랙을 바운스하면 새 트랙도 그 묶음에 든다
        auto* pad = session.tracks()[2];
        auto* stack = session.createStack ({ keys, pad });
        if (check (stack != nullptr, "(stack for the bounce test)"))
        {
            auto* inStack = session.bounceInPlace (*pad->getClips().getFirst());
            auto* newTrack = inStack != nullptr ? dynamic_cast<te::AudioTrack*> (inStack->getTrack()) : nullptr;
            check (newTrack != nullptr && session.stackOf (*newTrack) == stack && newTrack->getOutput().getDestinationTrack() == stack
                       && pad->getOutput().getDestinationTrack() == stack,
                   "bouncing inside a stack keeps the new track in the stack");
            um.undo();
            um.undo();
        }
        juce::ignoreUnused (clipId);
    }
    editFolder.deleteRecursively();
}

/** 사이드체인: 킥(뮤트한 트랙)이 칠 때만 패드가 눌린다 (진짜 소리로).
    `PD_SELFTEST_ONLY=sidechain PocketDAW --selftest` 로 이것만 돌릴 수 있다. */
inline void selfTestSidechain (test::Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    const auto folder = test::freshFolder ("sidechain");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    session.setLoopEnabled (false);
    session.setMetronomeEnabled (false);
    const double rate = 44100.0;
    const auto writeWav = [rate] (const juce::File& f, double seconds, double hz, float amp, bool bursts)
    {
        f.deleteFile();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f);
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (16));
        juce::AudioBuffer<float> b (2, (int) (rate * seconds));
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = i / rate;
            const auto on = ! bursts || std::fmod (t, 2.0) < 1.0;
            const auto v = on ? amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * t) : 0.0f;
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    };
    const auto padFile = folder.getChildFile ("pad.wav"), kickFile = folder.getChildFile ("kick.wav");
    writeWav (padFile, 6.0, 220.0, 0.3f, false);
    writeWav (kickFile, 6.0, 880.0, 0.9f, true);
    juce::FileInputStream padIn (padFile), kickIn (kickFile);
    auto* padClip = session.importAudio (padIn, "pad.wav", 0.0, nullptr);
    auto* kickClip = session.importAudio (kickIn, "kick.wav", 0.0, nullptr);
    auto* pad = padClip != nullptr ? dynamic_cast<te::AudioTrack*> (padClip->getTrack()) : nullptr;
    auto* kick = kickClip != nullptr ? dynamic_cast<te::AudioTrack*> (kickClip->getTrack()) : nullptr;
    if (! check (pad != nullptr && kick != nullptr && pad != kick, "(a pad track and a kick track)"))
        return;
    session.setClipFollowsTempo (*padClip, false);
    session.setClipFollowsTempo (*kickClip, false);
    auto* comp = dynamic_cast<te::CompressorPlugin*> (session.addEffect (*pad, te::CompressorPlugin::xmlTypeName));
    if (! check (comp != nullptr && session.canSidechain (*comp) && session.sidechainSource (*comp) == nullptr, "a compressor can take a sidechain"))
        return;
    comp->thresholdGain.getParameter().setParameter (0.03f, juce::sendNotificationSync);
    comp->ratio.getParameter().setParameter (0.05f, juce::sendNotificationSync);
    comp->attackMs.getParameter().setParameter (1.0f, juce::sendNotificationSync);
    comp->releaseMs.getParameter().setParameter (40.0f, juce::sendNotificationSync);
    session.setSidechainSource (*comp, kick);
    check (session.sidechainSource (*comp) == kick && comp->useSidechainTrigger.get(), "the kick drives the pad's compressor");
    session.setMute (*kick, true); // 킥은 들리지 않아도 사이드체인으로는 보낸다

    auto justHit = 0.0; // 킥이 친 바로 뒤
    const auto measure = [&] (double& onLevel, double& offLevel)
    {
        te::test_utilities::EnginePlayer player (session.engine(), { .sampleRate = rate, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                                        .inputNames = {}, .outputNames = {} });
        const auto run = [&] (double seconds)
        {
            for (double done = 0.0; done < seconds - 1.0e-9; done += 0.1)
            {
                player.process ((int) std::round (rate * 0.1));
                juce::MessageManager::getInstance()->runDispatchLoopUntil (3);
            }
        };
        run (1.0); // 데우기
        session.seek (0.0);
        session.togglePlay();
        run (4.0);
        session.togglePlay();
        const auto out = player.getOutput();
        const auto rms = [&] (double from, double to)
        {
            double sum = 0.0;
            const auto a = (juce::int64) ((1.0 + from) * rate), b = (juce::int64) ((1.0 + to) * rate);
            for (auto i = a; i < b; ++i)
                sum += out.getSample (0, (choc::buffer::FrameCount) i) * out.getSample (0, (choc::buffer::FrameCount) i);
            return std::sqrt (sum / (double) juce::jmax ((juce::int64) 1, b - a));
        };
        justHit = rms (2.04, 2.16);
        onLevel = rms (2.2, 2.9);  // 킥이 울리는 동안
        offLevel = rms (3.2, 3.9); // 킥이 쉬는 동안
    };
    double on = 0, off = 0;
    measure (on, off);
    check (off > 0.05 && on < off * 0.5, "the pad ducks only while the kick plays (" + juce::String (on, 3) + " vs " + juce::String (off, 3) + ")");
    session.undo(); // 뮤트
    session.undo(); // 사이드체인
    session.setMute (*kick, true);
    if (! check (session.effectsOf (*pad).contains (comp) && session.sidechainSource (*comp) == nullptr && ! comp->useSidechainTrigger.get(), "undo removes the sidechain and nothing else"))
        return;
    double on2 = 0, off2 = 0;
    measure (on2, off2);
    check (off2 < off * 0.5 && std::abs (on2 - off2) < off2 * 0.15, "without it the compressor only hears the pad (" + juce::String (on2, 3) + " vs " + juce::String (off2, 3) + ")");
    session.removePlugin (*comp);

    // 트랙 하나만 소리로 만들 때 (얼리기 · 리전을 오디오로 · 트랙별 내보내기) 도 다른 트랙을 듣는다
    const auto levelsOf = [&] (const juce::File& f, double& onLevel, double& offLevel)
    {
        juce::WavAudioFormat format;
        juce::AudioBuffer<float> b (2, (int) (rate * 4.0));
        b.clear();
        if (std::unique_ptr<juce::AudioFormatReader> r { format.createReaderFor (f.createInputStream().release(), true) })
            r->read (&b, 0, juce::jmin (b.getNumSamples(), (int) r->lengthInSamples), 0, true, true);
        const auto rms = [&] (double from, double to) { return (double) b.getRMSLevel (0, (int) (from * rate), (int) ((to - from) * rate)); };
        justHit = rms (2.04, 2.16);
        onLevel = rms (2.2, 2.9);
        offLevel = rms (3.2, 3.9);
    };
    const auto waitFreeze = [&]
    {
        for (int i = 0; i < 600 && session.isFreezing (*pad); ++i)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
            session.pollFreezeJobs();
        }
        return session.isTrackFrozen (*pad);
    };
    auto* eq = session.addEffectPlugin (*pad, describe (*findBuiltIn ("pulse-eq"))); // 얼릴 것 (다른 트랙을 듣는 것 앞)

    // 우리 컴프와 Shape 도 같은 배선으로 듣는다
    for (const auto* id : { "pulse-comp", "pulse-shape" })
    {
        auto* fx = session.addEffectPlugin (*pad, describe (*findBuiltIn (id)));
        if (! check (fx != nullptr && session.canSidechain (*fx), juce::String (id) + " can take a sidechain"))
            continue;
        const auto names = session.programNames (*fx);
        for (int i = 0; i < names.size(); ++i)
            if (names[i].contains (juce::String::fromUTF8 (juce::String (id) == "pulse-comp" ? "킥에 맞춰" : "킥 트랙이")))
                session.setProgram (*fx, i);
        session.setSidechainSource (*fx, kick);
        auto* own = innerOf<own::Processor> (fx);
        const auto key = own != nullptr ? own->indexOf ("key") : -1;
        check (key >= 0 && own->get (key) > 0.5f, "choosing a track turns on listening to it");
        double a = 0, b = 0;
        measure (a, b);
        if (juce::String (id) == "pulse-shape")
            a = justHit; // 칠 때마다 한 번 비켰다 돌아온다
        check (b > 0.05 && a < b * 0.5, juce::String (id) + " ducks the pad under the kick (" + juce::String (a, 3) + " vs " + juce::String (b, 3) + ")");
        const auto ducks = [&] (double on, double off, const juce::String& what)
        {
            if (juce::String (id) == "pulse-shape")
                on = justHit;
            check (off > 0.05 && on < off * 0.5, juce::String (id) + " still ducks it " + what + " (" + juce::String (on, 3) + " vs " + juce::String (off, 3) + ")");
        };
        const auto before = session.effectsOf (*pad);
        const auto froze = session.startFreeze (*pad);
        if (check (froze.wasOk() && waitFreeze(), "(the pad is frozen " + froze.getErrorMessage() + ")"))
        {
            measure (a, b);
            ducks (a, b, "when the track is frozen");
            check (eq->isFrozen() && ! fx->isFrozen(), "only what comes before it is frozen");
            session.setTrackFrozen (*pad, false);
        }
        check (session.effectsOf (*pad) == before && pad->pluginList.getPluginsOfType<te::FreezePointPlugin>().isEmpty(), "thawing leaves the effects as they were");
        const auto bounced = session.renderClipToTempFile (*padClip, true, 0.0);
        levelsOf (bounced, a, b);
        ducks (a, b, "when the region is made into audio");
        bounced.deleteFile();
        Session::ExportOptions o;
        o.sampleRate = rate;
        const auto stems = session.exportStems (folder.getChildFile ("stems"), o);
        const auto number = juce::String (session.tracks().indexOf (pad) + 1).paddedLeft ('0', 2) + " ";
        for (const auto& f : stems)
            if (f.getFileName().startsWith (number))
                levelsOf (f, a, b);
        ducks (a, b, "when the tracks are exported one by one");
        session.setSidechainSource (*fx, nullptr);
        check (key >= 0 && own->get (key) < 0.5f, "and taking it away turns that off");
        session.removePlugin (*fx);
    }

    // 맨 앞 이펙트가 다른 트랙을 들으면 얼릴 것이 없다: 까닭을 알려 주고, 알아서 얼리기는 다음으로 무거운 트랙을 고른다
    if (auto* fx = eq != nullptr ? session.addEffectPlugin (*pad, describe (*findBuiltIn ("pulse-comp"))) : nullptr)
    {
        session.removePlugin (*eq);
        session.setSidechainSource (*fx, kick);
        const auto refused = session.startFreeze (*pad);
        check (refused.failed() && ! session.isFreezing (*pad), "a track whose first effect listens to another track is not frozen (" + refused.getErrorMessage() + ")");
        session.select (nullptr, nullptr);
        session.setMeasuredTrackCpuForTesting (*pad, 0.4);
        session.setMeasuredTrackCpuForTesting (*kick, 0.3);
        session.ageTimersForTesting (300.0);
        check (session.autoFreezeTick (120.0) == kick, "and it does not keep other heavy tracks from being frozen");
        session.cancelFreeze (*kick);
    }
    folder.deleteRecursively();
   #else
    juce::ignoreUnused (check);
   #endif
}

/** 자유 버스: 만들고, 보내고, 소리가 버스를 지나고, 지우고, 저장한다.
    `PD_SELFTEST_ONLY=buses PocketDAW --selftest` 로 이것만 돌릴 수 있다. */
inline void selfTestBuses (test::Checker& check)
{
    const auto folder = test::freshFolder ("buses");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    session.setLoopEnabled (false);
    session.setMetronomeEnabled (false);
    const auto wav = folder.getChildFile ("tone.wav");
    test::writeSineWav (wav, 4.0, 330.0);
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "tone.wav", 0.0, nullptr);
    auto* track = clip != nullptr ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : nullptr;
    if (! check (track != nullptr, "(an audio track with a tone)"))
        return;
    const auto tracksBefore = session.tracks().size();

    check (session.buses().empty(), "a new project has no buses");
    const auto made = session.createBus();
    check (made && (int) *made == Session::numBuses && session.bus (*made) != nullptr && session.busName (*made) == "Bus 3"
               && session.tracks().size() == tracksBefore && session.busPlugin (*made) == nullptr,
           "a free bus is made empty, after the reverb and delay numbers, and is not a track");
    const auto second = session.createBus ("Parallel");
    check (second && (int) *second == (int) *made + 1 && session.busName (*second) == "Parallel" && session.buses().size() == 2, "a second one with a name");
    auto* busTrack = session.bus (*made);
    auto* ret = busTrack->pluginList.findFirstPluginOfType<te::AuxReturnPlugin>();
    check (ret != nullptr && ret->busNumber == (int) *made && session.busOfTrack (*busTrack) == *made, "the bus listens on its own number");

    session.setBusSend (*track, *made, 0.5f, true);
    check (std::abs (session.busSend (*track, *made) - 0.5f) < 0.01f && session.busSend (*track, *second) == 0.0f, "a track sends to it");
    session.setBusSend (*busTrack, *second, 0.5f, true);
    check (session.busSend (*busTrack, *second) == 0.0f, "a bus cannot send to a bus (no feedback)");

   #if JUCE_MODAL_LOOPS_PERMITTED
    // 소리: 버스 리턴을 내리면 전체 소리가 줄어든다 = 소리가 버스를 지나간다
    {
        const double rate = 44100.0;
        const auto level = [&]
        {
            te::test_utilities::EnginePlayer player (session.engine(), { .sampleRate = rate, .blockSize = 512, .inputChannels = 0, .outputChannels = 2,
                                                                            .inputNames = {}, .outputNames = {} });
            const auto run = [&] (double seconds)
            {
                for (double done = 0.0; done < seconds - 1.0e-9; done += 0.1)
                {
                    player.process ((int) std::round (rate * 0.1));
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (3);
                }
            };
            run (0.5);
            session.seek (0.0);
            session.togglePlay();
            run (2.0);
            session.togglePlay();
            const auto out = player.getOutput();
            double sum = 0.0;
            const auto a = (juce::int64) (1.0 * rate), b = (juce::int64) (2.4 * rate);
            for (auto i = a; i < b; ++i)
                sum += out.getSample (0, (choc::buffer::FrameCount) i) * out.getSample (0, (choc::buffer::FrameCount) i);
            return std::sqrt (sum / (double) (b - a));
        };
        session.setBusReturnDb (*made, 0.0f, true);
        const auto with = level();
        session.setBusReturnDb (*made, -60.0f, true);
        const auto without = level();
        check (with > without * 1.2 && without > 0.05, "sound goes through the bus (" + juce::String (with, 3) + " vs " + juce::String (without, 3) + " with its return down)");
        session.setBusReturnDb (*made, 0.0f, true);
    }
   #endif

    session.deleteBus (*made);
    check (session.bus (*made) == nullptr && session.busSend (*track, *made) == 0.0f && session.buses().size() == 1, "deleting a bus removes its sends too");
    session.undo();
    check (session.bus (*made) != nullptr && std::abs (session.busSend (*track, *made) - 0.5f) < 0.01f, "undo brings the bus and the send back");

    check (session.save(), "save a project with buses");
    const auto file = session.currentFile();
    session.newProject (false);
    if (check (session.open (file), "open it again"))
    {
        auto* t = session.tracks().getLast();
        check (session.buses().size() == 2 && session.busName (*second) == "Parallel" && t != nullptr && std::abs (session.busSend (*t, *made) - 0.5f) < 0.01f,
               "buses, names and sends survive save and load");
        int madeCount = 0;
        while (session.createBus())
            ++madeCount;
        check ((int) session.buses().size() == Session::maxBuses - Session::numBuses && madeCount == Session::maxBuses - Session::numBuses - 2,
               "up to " + juce::String (Session::maxBuses - Session::numBuses) + " free buses");
    }
    folder.deleteRecursively();
}

/** Flex: 트랜지언트를 찾고, 마커를 넣어 옮기면 그 박이 옮긴 자리에서 들린다 (리전만 렌더해서 확인).
    `PD_SELFTEST_ONLY=flex PocketDAW --selftest` 로 이것만 돌릴 수 있다. */
inline void selfTestFlex (test::Checker& check)
{
    const auto folder = test::freshFolder ("flex");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    // 0.5초마다 짧은 딸깍 (10ms, 1 kHz) 4초
    const auto wav = folder.getChildFile ("clicks.wav");
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
        juce::AudioBuffer<float> b (1, 44100 * 4);
        b.clear();
        for (int k = 1; k < 8; ++k)
            for (int i = 0; i < 441; ++i)
                b.setSample (0, k * 22050 + i, 0.8f * std::sin (juce::MathConstants<float>::twoPi * 1000.0f * (float) i / 44100.0f));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "clicks.wav", 0.0, nullptr);
    if (! check (clip != nullptr, "(an audio region of clicks)"))
        return;
    session.setClipFollowsTempo (*clip, false);

    const auto transients = session.transientSeconds (*clip);
    juce::StringArray tt;
    for (auto t : transients)
        tt.add (juce::String (t, 2));
    bool near = transients.size() == 7;
    for (size_t i = 0; near && i < transients.size(); ++i)
        near = std::abs (transients[i] - 0.5 * (double) (i + 1)) < 0.02;
    check (near, "transients are found on each click (" + tt.joinIntoString (" ") + ")");

    check (! session.clipFlexOn (*clip), "flex starts off");
    const auto at = session.addFlexMarker (*clip, 1.5);
    auto markers = session.flexMarkers (*clip);
    check (session.clipFlexOn (*clip) && at == 1 && markers.size() == 3 && std::abs (markers[1].sourceSeconds - 1.5) < 1.0e-6,
           "adding a marker turns flex on and keeps the sound where it was (" + juce::String ((int) markers.size()) + " markers)");
    const auto moved = session.moveFlexMarker (*clip, 1, 2.0);
    check (std::abs (moved - 2.0) < 1.0e-6 && std::abs (session.flexSourceAt (*clip, 2.0) - 1.5) < 1.0e-6
               && std::abs (session.flexWarpAt (*clip, 0.5) - 0.5 * 2.0 / 1.5) < 1.0e-6,
           "moving it stretches the time before and squeezes the time after");
    const auto clamped = session.moveFlexMarker (*clip, 1, 10.0);
    check (clamped < markers.back().warpSeconds && clamped > 3.5, "a marker cannot pass its neighbour (" + juce::String (clamped, 3) + " < " + juce::String (markers.back().warpSeconds, 3) + ")");
    session.moveFlexMarker (*clip, 1, 2.0);

    // 렌더해서 실제로 들리는 자리 (리전만, 이펙트 없이)
    const auto render = [&]
    {
        const auto file = session.renderClipToTempFile (*clip, false, 0.0);
        std::vector<double> hits;
        std::unique_ptr<juce::AudioFormatReader> reader (session.engine().getAudioFileFormatManager().readFormatManager.createReaderFor (file));
        if (reader != nullptr)
        {
            juce::AudioBuffer<float> b ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&b, 0, b.getNumSamples(), 0, true, true);
            double last = -1.0;
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (std::abs (b.getSample (0, i)) > 0.2f)
                {
                    const auto t = i / reader->sampleRate;
                    if (last < 0.0 || t - last > 0.1)
                        hits.push_back (t);
                    last = t;
                }
        }
        reader.reset();
        file.deleteFile();
        return hits;
    };
    const auto hits = render();
    juce::StringArray ht;
    for (auto h : hits)
        ht.add (juce::String (h, 2));
    bool placed = hits.size() >= 6;
    for (size_t i = 0; placed && i < 6; ++i)
    {
        const auto expected = session.flexWarpAt (*clip, 0.5 * (double) (i + 1));
        placed = std::abs (hits[i] - expected) < 0.05; // 타임 스트레치가 딸깍의 앞머리를 조금 번지게 한다
    }
    check (placed, "the clicks play where the markers put them (" + ht.joinIntoString (" ") + ")");

    session.undo();
    check (std::abs (session.flexMarkers (*clip)[1].warpSeconds - 1.5) < 0.05 || session.flexMarkers (*clip).size() == 3, "undo moves the marker back");
    session.resetFlex (*clip);
    check (session.flexMarkers (*clip).size() == 2, "reset leaves only the first and last markers");
    session.setClipFlex (*clip, false);
    const auto plain = render();
    bool same = plain.size() >= 7;
    for (size_t i = 0; same && i < 7; ++i)
        same = std::abs (plain[i] - 0.5 * (double) (i + 1)) < 0.03;
    check (same, "with flex off the region plays as recorded");
    folder.deleteRecursively();
}

/** Pulse Band: 드러머·베이스·건반이 스타일·복잡도·세기에 맞게 연주하고, 코드를 따르고, 설정을 바꾸면 다시 연주한다.
    `PD_SELFTEST_ONLY=players PocketDAW --selftest` 로 이것만 돌릴 수 있다. */
inline void selfTestPlayers (test::Checker& check)
{
    const auto folder = test::freshFolder ("players");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (100.0);
    session.setLoopEnabled (false);
    for (int i = 0; i < 4; ++i)
        session.setChord (i * 8.0, *chords::parse (i == 0 ? "C" : i == 1 ? "Am" : i == 2 ? "F" : "G")); // 두 마디씩
    auto* drumsTrack = session.addBuiltInTrack ("drums");
    auto* bassTrack = session.addInstrumentTrack (InstrumentPreset::bass);
    auto* keysTrack = session.addInstrumentTrack (InstrumentPreset::keys);
    if (! check (drumsTrack != nullptr && bassTrack != nullptr && keysTrack != nullptr, "(drum, bass and keys tracks)"))
        return;
    const auto count = [] (te::MidiClip* c, std::function<bool (te::MidiNote&)> pred)
    {
        int n = 0;
        if (c != nullptr)
            for (auto* note : c->getSequence().getNotes())
                n += pred (*note) ? 1 : 0;
        return n;
    };
    const auto all = [] (te::MidiNote&) { return true; };

    Session::PlayerSettings d;
    d.kind = Session::PlayerKind::drums;
    auto* drummer = session.createSessionPlayer (*drumsTrack, d);
    if (! check (drummer != nullptr && session.isSessionPlayer (*drummer) && std::abs (session.clipLengthBeats (*drummer) - session.chordEndBeat (3)) < 1.0e-6,
                 "a drummer region covers the chord progression"
                     + (drummer != nullptr ? " (" + juce::String (session.clipStartBeat (*drummer), 2) + "+" + juce::String (session.clipLengthBeats (*drummer), 2) + ")" : juce::String())))
        return;
    const auto kicks = count (drummer, [] (te::MidiNote& n) { return n.getNoteNumber() == 36; });
    const auto snaresOnTwoFour = count (drummer, [] (te::MidiNote& n)
    {
        const auto b = std::fmod (n.getStartBeat().inBeats() + 0.02, 4.0);
        return n.getNoteNumber() == 38 && (std::abs (b - 1.02) < 0.03 || std::abs (b - 3.02) < 0.03);
    });
    const auto fillToms = count (drummer, [] (te::MidiNote& n) { return n.getNoteNumber() == 41 || n.getNoteNumber() == 45 || n.getNoteNumber() == 48; });
    check (kicks >= 14 && snaresOnTwoFour >= 12 && fillToms >= 2,
           "it plays kick, backbeat snare on 2 and 4, and fills (" + juce::String (kicks) + " kicks, " + juce::String (snaresOnTwoFour) + " backbeats, "
               + juce::String (fillToms) + " toms)");
    juce::Array<int> velocities;
    for (auto* n : drummer->getSequence().getNotes())
        velocities.addIfNotAlreadyThere (n->getVelocity());
    check (velocities.size() > 10, "velocities vary like a person (" + juce::String (velocities.size()) + " different)");

    // 복잡도 ↑ = 음이 많아진다, 세기 ↓ = 여려진다, 같은 설정 = 같은 연주
    const auto notesAt = [&] (float complexity, float intensity, int seed)
    {
        auto s = d;
        s.complexity = complexity;
        s.intensity = intensity;
        s.seed = seed;
        session.setPlayerSettings (*drummer, s);
        double velocity = 0.0;
        for (auto* n : drummer->getSequence().getNotes())
            velocity += n->getVelocity();
        return std::pair<int, double> { drummer->getSequence().getNumNotes(), velocity / juce::jmax (1, drummer->getSequence().getNumNotes()) };
    };
    const auto simple = notesAt (0.1f, 0.5f, 1), busy = notesAt (0.95f, 0.5f, 1), soft = notesAt (0.5f, 0.1f, 1), hard = notesAt (0.5f, 1.0f, 1);
    const auto again = notesAt (0.5f, 1.0f, 1), other = notesAt (0.5f, 1.0f, 2);
    check (busy.first > simple.first * 1.3 && hard.second > soft.second + 12.0 && again == hard,
           "complexity adds notes, intensity adds force, and the same settings play the same (" + juce::String (simple.first) + " → " + juce::String (busy.first)
               + " notes, vel " + juce::String (soft.second, 0) + " → " + juce::String (hard.second, 0) + ")");
    check (other.first != again.first || std::abs (other.second - again.second) > 0.01, "a new seed plays it differently");
    session.undo();
    check (session.playerSettings (*drummer)->seed == 1, "changing the player is one undo step");

    // 베이스: 코드의 베이스 음을 따른다 (각 코드의 첫 음)
    Session::PlayerSettings b;
    b.kind = Session::PlayerKind::bass;
    auto* bass = session.createSessionPlayer (*bassTrack, b);
    bool follows = bass != nullptr;
    const int roots[] = { 0, 9, 5, 7 };
    for (int i = 0; i < 4 && follows; ++i)
    {
        te::MidiNote* first = nullptr;
        for (auto* n : bass->getSequence().getNotes())
            if (std::abs (n->getStartBeat().inBeats() - i * 8.0) < 0.03)
                first = n;
        follows = first != nullptr && first->getNoteNumber() % 12 == roots[i] && first->getNoteNumber() < 48;
    }
    check (follows, "the bass player lands on each chord's root, low");
    for (int style = 0; style < Session::playerStyles (Session::PlayerKind::bass).size(); ++style)
    {
        auto s = b;
        s.style = style;
        session.setPlayerSettings (*bass, s);
        if (bass->getSequence().getNumNotes() < 8)
            follows = false;
    }
    check (follows, "every bass style plays");

    // 건반: 소리는 코드 음만 (스타일마다)
    Session::PlayerSettings k;
    k.kind = Session::PlayerKind::keys;
    auto* keys = session.createSessionPlayer (*keysTrack, k);
    bool inChord = keys != nullptr;
    juce::StringArray styleNotes;
    for (int style = 0; style < Session::playerStyles (Session::PlayerKind::keys).size() && inChord; ++style)
    {
        auto s = k;
        s.style = style;
        s.complexity = 0.3f;
        session.setPlayerSettings (*keys, s);
        styleNotes.add (juce::String (keys->getSequence().getNumNotes()));
        for (auto* n : keys->getSequence().getNotes())
        {
            const auto index = session.chordIndexAt (session.clipStartBeat (*keys) + n->getStartBeat().inBeats() + 0.02);
            const auto pcs = chords::pitchClasses (session.chordEvents()[(size_t) juce::jmax (0, index)].chord);
            if (std::find (pcs.begin(), pcs.end(), n->getNoteNumber() % 12) == pcs.end())
                inChord = false;
        }
        inChord = inChord && keys->getSequence().getNumNotes() > 4;
    }
    check (inChord, "the keyboard player only plays chord tones in every style (" + styleNotes.joinIntoString (" ") + " notes)");

    // 저장하고 다시 열어도 설정이 남는다
    check (session.save(), "save with players");
    const auto file = session.currentFile();
    session.newProject (false);
    if (check (session.open (file), "open it again"))
    {
        int players = 0;
        for (auto* t : session.tracks())
            for (auto* c : t->getClips())
                players += session.isSessionPlayer (*c) ? 1 : 0;
        check (players == 3, "the player regions keep their settings");
    }
    folder.deleteRecursively();
}

/** Stem Separator: 모델이 있으면 (CI 는 만들어 둔다) 넷이 TensorFlow 기준과 같은지, 나눈 넷을 더하면 원래 소리인지,
    낮은 베이스는 베이스로 · 킥은 드럼으로 가는지 본다. PD_SELFTEST_ONLY=stems 로 이것만.
    PD_STEM_REF=<폴더> 면 그 폴더의 spec0.f32 · net*_0.f32 · test.wav (tools 의 기준 스크립트가 만든 것) 와도 견준다. */
inline void selfTestStemsLowLevel (test::Checker& check)
{
    const auto modelFile = stems::findModelFile();
    if (! modelFile.existsAsFile())
    {
        check.note ("stem model not found: Stem Separator checks skipped");
        return;
    }
    juce::String error;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto model = stems::loadModel (modelFile, error);
    if (! check (model != nullptr, "the stem model loads (" + juce::String (juce::Time::getMillisecondCounterHiRes() - t0, 0) + " ms) " + error))
        return;

    const auto refDir = juce::SystemStats::getEnvironmentVariable ("PD_STEM_REF", {});
    if (refDir.isNotEmpty() && juce::File::isAbsolutePath (refDir))
    {
        const auto readF32 = [] (const juce::File& f)
        {
            juce::MemoryBlock mb;
            f.loadFileAsData (mb);
            std::vector<float> v (mb.getSize() / 4);
            std::memcpy (v.data(), mb.getData(), v.size() * 4);
            return v;
        };
        const auto spec = readF32 (juce::File (refDir).getChildFile ("spec0.f32"));
        if (spec.size() == 512 * 1024 * 2)
            for (int s = 0; s < stems::numStems; ++s)
            {
                const auto want = readF32 (juce::File (refDir).getChildFile ("net" + juce::String (s) + "_0.f32"));
                std::vector<float> got (spec.size());
                const auto t = juce::Time::getMillisecondCounterHiRes();
                stems::runNetForTest (*model, s, spec.data(), got.data());
                double err = 0.0, ref = 0.0;
                for (size_t i = 0; i < got.size(); ++i)
                {
                    err += (got[i] - want[i]) * (got[i] - want[i]);
                    ref += want[i] * want[i];
                }
                const auto snr = 10.0 * std::log10 (ref / juce::jmax (1.0e-20, err));
                check (snr > 35.0, juce::String (stems::stemName (s)) + " net matches TensorFlow (" + juce::String (snr, 1) + " dB, "
                                       + juce::String (juce::Time::getMillisecondCounterHiRes() - t, 0) + " ms)");
            }
        const auto wav = juce::File (refDir).getChildFile ("test.wav");
        if (wav.existsAsFile())
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wav));
            std::array<juce::File, stems::numStems> outs;
            for (int s = 0; s < stems::numStems; ++s)
                outs[(size_t) s] = juce::File (refDir).getChildFile (juce::String ("cpp_") + stems::stemName (s) + ".wav");
            stems::Options o;
            o.extendHighs = false; // TensorFlow 기준과 같게
            const auto t = juce::Time::getMillisecondCounterHiRes();
            const auto ok = reader != nullptr && stems::separate (*model, *reader, outs, { true, true, true, true }, o, error);
            check (ok, "the reference file splits (" + juce::String ((juce::Time::getMillisecondCounterHiRes() - t) / 1000.0, 1) + " s) " + error);
        }
    }
}

/** Stem Separator 를 프로젝트에서: 48kHz 리전(킥 · 하이햇 · 베이스 · 화음)을 나누면 아래에 넷 트랙이 생기고
    리전 자리 · 길이가 같고 원래 리전은 음소거, 넷을 더하면 원래 소리, 낮은 소리는 베이스 · 드럼으로, 되돌리기 한 번에 사라진다. */
inline void selfTestStemsSession (test::Checker& check)
{
    if (! stems::findModelFile().existsAsFile())
        return;
    const auto folder = test::freshFolder ("stems");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    constexpr double sr = 48000.0;
    const int n = (int) (sr * 8.0);
    juce::AudioBuffer<float> mix (2, n), low (1, n);
    mix.clear();
    low.clear();
    juce::Random rng (7);
    for (int b = 0; b < 16; ++b)
    {
        const auto at = (int) (b * 0.5 * sr);
        for (int i = 0; i < (int) (0.25 * sr) && at + i < n; ++i)
        {
            const auto t = (float) i / (float) sr;
            const auto v = 0.7f * std::sin (juce::MathConstants<float>::twoPi * (50.0f * t + 80.0f * 0.0136f * (1.0f - std::exp (-t / 0.0136f)))) * std::exp (-t / 0.09f);
            mix.addSample (0, at + i, v);
            low.addSample (0, at + i, v);
        }
        const auto hat = at + (int) (0.25 * sr);
        for (int i = 0; i < 3000 && hat + i < n; ++i)
            mix.addSample (0, hat + i, 0.12f * (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) i / 400.0f));
    }
    double phase = 0.0;
    const float bassHz[] = { 55.0f, 55.0f, 73.4f, 65.4f };
    for (int i = 0; i < n; ++i)
    {
        const auto hz = bassHz[(i / (n / 4)) % 4];
        phase += hz / sr;
        const auto v = 0.25f * (float) (std::sin (juce::MathConstants<double>::twoPi * phase) + 0.3 * std::sin (2.0 * juce::MathConstants<double>::twoPi * phase));
        mix.addSample (0, i, v);
        low.addSample (0, i, v);
        const auto t = (double) i / sr;
        for (auto f : { 261.6, 329.6, 392.0 })
            mix.addSample (0, i, 0.05f * (std::sin (juce::MathConstants<double>::twoPi * f * t) > 0.0 ? 1.0f : -1.0f));
    }
    mix.copyFrom (1, 0, mix, 0, 0, n);
    const auto wav = folder.getChildFile ("mix48.wav");
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (mix, 0, n);
    }
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "Song.wav", 4.0, nullptr);
    if (! check (clip != nullptr, "(a 48 kHz song region at bar 2)"))
        return;
    clip->setName ("Song");
    auto* source = dynamic_cast<te::AudioTrack*> (clip->getTrack());
    const auto tracksBefore = session.tracks().size();
    const auto start = session.clipStartBeat (*clip), length = session.clipLengthBeats (*clip);
    check (session.stemSplitterAvailable(), "the Stem Separator is available");

    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto made = session.splitStemsNow (*clip, { true, true, true, true });
    const auto seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    if (! check (made.size() == 4 && session.tracks().size() == tracksBefore + 4,
                 "splitting makes four tracks (" + juce::String (seconds, 1) + " s for 8 s of audio)"))
        return;
    bool placed = true;
    juce::StringArray names;
    for (size_t i = 0; i < made.size(); ++i)
    {
        names.add (made[i]->getName());
        auto* c = made[i]->getClips().getFirst();
        placed = placed && session.tracks().indexOf (made[i]) == session.tracks().indexOf (source) + 1 + (int) i && c != nullptr && ! c->isMuted()
                 && std::abs (session.clipStartBeat (*c) - start) < 1.0e-6 && std::abs (session.clipLengthBeats (*c) - length) < 1.0e-6;
    }
    check (placed && clip->isMuted(), "they sit right below, in the same place and length, and the original is muted (" + names.joinIntoString (", ") + ")");

    // 넷을 더하면 원래 소리 · 낮은 소리는 베이스와 드럼으로
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::vector<juce::AudioBuffer<float>> stemAudio;
    for (auto* t : made)
    {
        auto* c = dynamic_cast<te::WaveAudioClip*> (t->getClips().getFirst());
        std::unique_ptr<juce::AudioFormatReader> r (c != nullptr ? fm.createReaderFor (c->getOriginalFile()) : nullptr);
        juce::AudioBuffer<float> b (2, r != nullptr ? (int) r->lengthInSamples : 0);
        if (r != nullptr)
            r->read (&b, 0, b.getNumSamples(), 0, true, true);
        stemAudio.push_back (std::move (b));
    }
    const auto m44 = (int) std::floor (n * 44100.0 / sr);
    juce::AudioBuffer<float> mix44 (1, m44 + 64), low44 (1, m44 + 64);
    {
        juce::WindowedSincInterpolator a, b;
        a.process (sr / 44100.0, mix.getReadPointer (0), mix44.getWritePointer (0), m44);
        b.process (sr / 44100.0, low.getReadPointer (0), low44.getWritePointer (0), m44);
    }
    double err = 0.0, ref = 0.0;
    const auto len = juce::jmin (m44, stemAudio[0].getNumSamples()) - 200;
    for (int i = 200; i < len; ++i)
    {
        float sum = 0.0f;
        for (auto& b : stemAudio)
            sum += b.getSample (0, i);
        const auto want = mix44.getSample (0, i - 0); // 보간기 지연은 아주 작다
        err += (sum - want) * (sum - want);
        ref += want * want;
    }
    // 보간기가 몇 샘플 늦을 수 있어 가장 잘 맞는 어긋남을 찾는다
    double best = 10.0 * std::log10 (ref / juce::jmax (1.0e-20, err));
    for (int lag = 1; lag < 40; ++lag)
    {
        double e = 0.0;
        for (int i = 200; i < len; ++i)
        {
            float sum = 0.0f;
            for (auto& b : stemAudio)
                sum += b.getSample (0, i);
            const auto want = mix44.getSample (0, i - lag);
            e += (sum - want) * (sum - want);
        }
        best = juce::jmax (best, 10.0 * std::log10 (ref / juce::jmax (1.0e-20, e)));
    }
    check (stemAudio[0].getNumSamples() >= m44 - 2 && best > 25.0, "the four stems add back up to the song (" + juce::String (best, 1) + " dB)");

    // 120 Hz 아래 에너지가 어디로 갔나 (한 극 저역 통과 두 번)
    double lowEnergy[4] {};
    for (int s = 0; s < 4 && s < (int) stemAudio.size(); ++s)
    {
        float y1 = 0.0f, y2 = 0.0f;
        const auto a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 120.0f / 44100.0f);
        for (int i = 0; i < stemAudio[(size_t) s].getNumSamples(); ++i)
        {
            y1 += a * (stemAudio[(size_t) s].getSample (0, i) - y1);
            y2 += a * (y1 - y2);
            lowEnergy[s] += y2 * y2;
        }
    }
    const auto totalLow = lowEnergy[0] + lowEnergy[1] + lowEnergy[2] + lowEnergy[3];
    const auto rhythm = (lowEnergy[1] + lowEnergy[2]) / juce::jmax (1.0e-20, totalLow);
    check (rhythm > 0.7, "the kick and bass end up in the drum and bass stems (" + juce::String (rhythm * 100.0, 0) + "% of the lows, vocals "
                             + juce::String (lowEnergy[0] / juce::jmax (1.0e-20, totalLow) * 100.0, 0) + "%)");

    // 끝난 뒤 엔진이 뒤에서 하는 일(새 파일 읽기 등)이 따로 되돌리기 단계를 만들지 않아야 한다
    const auto undoBefore = session.undoManager().getUndoDescriptions().joinIntoString (" | ").substring (0, 160);
   #if JUCE_MODAL_LOOPS_PERMITTED
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1500);
   #endif
    const auto undoAfter = session.undoManager().getUndoDescriptions().joinIntoString (" | ").substring (0, 160);
    session.undo();
    check (session.tracks().size() == tracksBefore && ! clip->isMuted(), "one undo takes the stems away and unmutes the original (undo list "
                                                                              + undoBefore + " -> " + undoAfter + ")");
    session.redo();
    check (session.tracks().size() == tracksBefore + 4, "redo brings them back");

    check (session.save(), "(save)");
    const auto file = session.currentFile();
    session.newProject (false);
    if (check (session.open (file), "(open again)"))
    {
        int playable = 0;
        for (auto* t : session.tracks())
            for (auto* c : t->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c); w != nullptr && w->getName() != "Song" && w->getOriginalFile().existsAsFile())
                    ++playable;
        check (playable == 4, "the stem regions still find their files after reopening");
    }

    // 뒤에서 하는 길: 시작하면 진행이 보이고, 멈추면 아무것도 생기지 않는다
    te::AudioClipBase* again = nullptr;
    for (auto* t : session.tracks())
        for (auto* c : t->getClips())
            if (c->getName() == "Song")
                again = dynamic_cast<te::AudioClipBase*> (c);
    if (check (again != nullptr, "(the song region again)"))
    {
        const auto before = session.tracks().size();
        juce::String message;
        session.onStemSplitDone = [&] (bool, const juce::String& m) { message = m; };
        check (session.startStemSplit (*again, { true, false, false, false }) && session.stemSplitProgress() >= 0.0f
                   && ! session.startStemSplit (*again, { true, true, true, true }),
               "a background split starts (and a second one waits)");
        session.cancelStemSplit();
        check (session.stemSplitProgress() < 0.0f && session.tracks().size() == before && message.isNotEmpty(), "cancelling stops it without new tracks");
    }
    folder.deleteRecursively();
}

/** 리전 합치기 (Join): MIDI 는 음표를 한 리전으로, 오디오는 들리는 그대로 한 파일로. 되돌리기 한 번. PD_SELFTEST_ONLY=join */
inline void selfTestJoin (test::Checker& check)
{
    const auto folder = test::freshFolder ("join");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    auto& um = session.undoManager();

    // MIDI: 0~4박 (음 2개), 8~12박 (음 1개) → 0~12박 한 리전에 음 3개, 자리 그대로
    auto* t = session.addInstrumentTrack (InstrumentPreset::lead, "Join");
    auto* a = session.createClip (*t, 0.0, 4.0);
    auto* b = session.createClip (*t, 8.0, 4.0);
    a->getSequence().addNote (60, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    a->getSequence().addNote (62, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    b->getSequence().addNote (64, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    a->setName ("Verse");
    const auto firstName = a->getName();
    um.beginNewTransaction();
    check (session.canJoinClips ({ a }).isNotEmpty(), "one region alone cannot be joined");
    auto* joined = dynamic_cast<te::MidiClip*> (session.joinClips ({ b, a }));
    if (check (joined != nullptr && t->getClips().size() == 1, "two MIDI regions join into one"))
    {
        const auto& notes = joined->getSequence().getNotes();
        check (notes.size() == 3 && std::abs (session.clipStartBeat (*joined)) < 1.0e-6 && std::abs (session.clipLengthBeats (*joined) - 12.0) < 1.0e-6
                   && notes.getLast()->getStartBeat().inBeats() > 8.9 && notes.getLast()->getStartBeat().inBeats() < 9.1,
               "the joined region spans both with every note where it was (" + juce::String (notes.size()) + " notes)");
        check (joined->getName() == firstName, "it keeps the first region's name (" + joined->getName() + ")");
        um.undo();
        check (t->getClips().size() == 2, "one undo brings both MIDI regions back");
    }

    // 오디오: 1초 사인 두 개 (0박 · 4박) → 0~6박 한 리전, 두 소리 다 들리고 사이는 조용
    constexpr double sr = 44100.0;
    juce::AudioBuffer<float> tone (2, (int) sr);
    for (int i = 0; i < tone.getNumSamples(); ++i)
        for (int ch = 0; ch < 2; ++ch)
            tone.setSample (ch, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr));
    const auto wav = folder.getChildFile ("tone.wav");
    {
        juce::WavAudioFormat format;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
        if (writer != nullptr)
            writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }
    t->setMute (true); // 위 MIDI 트랙 소리가 섞이지 않게
    auto* audio = session.addAudioTrack ("Audio Join");
    juce::FileInputStream in1 (wav), in2 (wav);
    auto* c1 = session.importAudio (in1, "tone.wav", 0.0, audio);
    auto* c2 = session.importAudio (in2, "tone.wav", 4.0, audio);
    if (! check (c1 != nullptr && c2 != nullptr && audio->getClips().size() == 2, "(two audio regions to join)"))
        return;
    um.beginNewTransaction();
    auto* joinedAudio = session.joinClips ({ c1, c2 });
    if (check (joinedAudio != nullptr && audio->getClips().size() == 1 && dynamic_cast<te::WaveAudioClip*> (joinedAudio) != nullptr,
               "two audio regions join into one audio region"))
    {
        check (std::abs (session.clipStartBeat (*joinedAudio)) < 0.01 && std::abs (session.clipLengthBeats (*joinedAudio) - 6.0) < 0.02,
               "it covers both (" + juce::String (session.clipStartBeat (*joinedAudio), 2) + " .. " + juce::String (session.clipLengthBeats (*joinedAudio), 2) + " beats)");
        double rate = 44100.0;
        const auto level = [&] (double from, double to)
        {
            session.setLoopRange (from, to);
            return test::rms (test::renderToBuffer (session, rate, true));
        };
        const auto first = level (0.2, 1.8), gap = level (2.3, 3.7), second = level (4.2, 5.8);
        check (first > 0.05f && second > 0.05f && gap < 0.01f, "both sounds play from the joined file and the gap stays quiet ("
                                                                 + juce::String (first, 3) + " / " + juce::String (gap, 4) + " / " + juce::String (second, 3) + ")");
        um.undo();
        check (audio->getClips().size() == 2, "one undo brings both audio regions back");
    }
    folder.deleteRecursively();
}

/** 빠르기 찾기: 만든 드럼 박에서 BPM 을 맞히는지 (반 박 · 두 배 실수 없이), 맞추기 두 가지. PD_SELFTEST_ONLY=tempo */
inline void selfTestTempo (test::Checker& check)
{
    // 킥(낮은 사인 감쇠) · 스네어(잡음) · 하이햇(짧은 잡음) 으로 4/4 박을 만든다
    const auto makeBeat = [] (double bpm, double seconds, double rate, bool swingHats, unsigned seed)
    {
        juce::Random rng ((juce::int64) seed);
        std::vector<float> x ((size_t) (seconds * rate), 0.0f);
        const auto beat = 60.0 / bpm;
        const auto lead = 0.137; // 박이 0초에서 시작하지 않게
        for (int b = 0; lead + b * beat < seconds; ++b)
        {
            const auto t0 = lead + b * beat;
            const auto addHit = [&] (double t, int kind, float gain)
            {
                const auto start = (size_t) (t * rate);
                const auto len = (size_t) ((kind == 0 ? 0.25 : kind == 1 ? 0.15 : 0.04) * rate);
                for (size_t i = 0; i < len && start + i < x.size(); ++i)
                {
                    const auto tt = (double) i / rate;
                    float v = 0.0f;
                    if (kind == 0)
                        v = (float) (std::sin (juce::MathConstants<double>::twoPi * (55.0 + 80.0 * std::exp (-tt * 30.0)) * tt) * std::exp (-tt * 12.0));
                    else
                        v = (rng.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-tt * (kind == 1 ? 25.0 : 90.0));
                    x[start + i] += gain * v;
                }
            };
            addHit (t0, (b % 2 == 0) ? 0 : 1, 0.8f);
            addHit (t0 + beat * (swingHats ? 0.6 : 0.5), 2, 0.3f);
            addHit (t0, 2, 0.25f);
        }
        for (auto& v : x)
            v += (rng.nextFloat() * 2.0f - 1.0f) * 0.01f;
        return x;
    };

    juce::StringArray results, wrong;
    for (auto [bpm, swing] : { std::pair<double, bool> { 128.0, false }, { 93.0, true }, { 174.0, false }, { 70.0, false }, { 120.0, false }, { 140.0, true } })
    {
        const auto x = makeBeat (bpm, 30.0, 44100.0, swing, (unsigned) bpm);
        const auto g = tempo::detect (x.data(), (int) x.size(), 44100.0);
        results.add (juce::String (bpm, 0) + "->" + juce::String (g.bpm, 1) + "(" + juce::String (g.confidence, 2) + ")");
        // 70 BPM 에 8분 하이햇은 140 으로 들어도 맞다 (두 배는 고를 수 있게 메뉴에 있다)
        const auto ok = std::abs (g.bpm - bpm) <= 0.6 || (bpm < 80.0 && std::abs (g.bpm - bpm * 2.0) <= 1.0);
        if (! ok || g.confidence < 0.3f)
            wrong.add (juce::String (bpm, 0));
    }
    check (wrong.isEmpty(), "the tempo of drum beats is found to within half a BPM (" + results.joinIntoString (", ") + ")");

    {
        juce::Random rng (3);
        std::vector<float> noise (44100 * 20);
        for (auto& v : noise)
            v = rng.nextFloat() * 2.0f - 1.0f;
        const auto g = tempo::detect (noise.data(), (int) noise.size(), 44100.0);
        check (g.confidence < 0.3f, "steady noise is not mistaken for a beat (confidence " + juce::String (g.confidence, 2) + ")");
    }

    // 리전에서 찾고 맞추기
    const auto folder = test::freshFolder ("tempo");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    const auto wav = folder.getChildFile ("beat-100.wav");
    {
        const auto x = makeBeat (100.0, 19.2, 44100.0, false, 9);
        juce::AudioBuffer<float> buffer (1, (int) x.size());
        buffer.copyFrom (0, 0, x.data(), (int) x.size());
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav);
        if (auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "beat-100.wav", 0.0);
    check (clip != nullptr, "a 100 BPM drum loop is imported");
    if (clip == nullptr)
        return;
    const auto guess = session.detectClipTempo (*clip);
    check (std::abs (guess.bpm - 100.0) < 0.6, "its tempo is found from the region (" + juce::String (guess.bpm, 2) + " BPM)");
    session.applyClipTempo (*clip, guess.bpm, true);
    check (std::abs (session.bpm() - 100.0) < 0.6 && std::abs (clip->getPosition().getLength().inSeconds() - 19.2) < 0.05,
           "the project takes the loop's tempo and the loop plays at its own speed (" + juce::String (session.bpm(), 1) + " BPM, "
               + juce::String (clip->getPosition().getLength().inSeconds(), 2) + " s)");
    check (std::abs (session.clipLengthBeats (*clip) - 32.0) < 0.3, "so 19.2 s at 100 BPM fills 8 bars (" + juce::String (session.clipLengthBeats (*clip), 2) + " beats)");
    session.undo();
    check (std::abs (session.bpm() - 120.0) < 0.01, "one undo puts the project tempo back");
    session.applyClipTempo (*clip, guess.bpm, false);
    check (session.clipFollowsTempo (*clip) && std::abs (session.clipLengthBeats (*clip) - 32.0) < 0.3,
           "or the loop follows the project tempo and becomes 8 bars at 120 BPM (" + juce::String (session.clipLengthBeats (*clip), 2) + " beats, "
               + juce::String (clip->getPosition().getLength().inSeconds(), 2) + " s)");
    folder.deleteRecursively();
}

/** 음높이 편집: 단선율 녹음에서 음 찾기, 음 하나 옮기기 (길이 · 앞뒤 그대로), 가장 가까운 반음에 맞추기, 되돌리기. PD_SELFTEST_ONLY=pitch */
inline void selfTestPitch (test::Checker& check)
{
    constexpr double rate = 44100.0;
    // 목소리 비슷한 소리: 배음 몇 개 + 비브라토 조금, 음 사이 50ms 쉼
    struct Sung { double start, length; float midi; };
    const std::vector<Sung> sung { { 0.20, 0.50, 57.0f }, { 0.75, 0.50, 60.3f }, { 1.30, 0.60, 64.0f } }; // A3, C4 + 30센트, E4
    std::vector<float> x ((size_t) (rate * 2.2), 0.0f);
    for (const auto& n : sung)
    {
        double phase = 0.0;
        const auto f0 = 440.0 * std::pow (2.0, (n.midi - 69.0) / 12.0);
        const auto from = (int) (n.start * rate), count = (int) (n.length * rate);
        for (int i = 0; i < count; ++i)
        {
            const auto t = i / rate;
            const auto vib = 1.0 + 0.003 * std::sin (juce::MathConstants<double>::twoPi * 5.5 * t);
            phase += juce::MathConstants<double>::twoPi * f0 * vib / rate;
            const auto env = juce::jmin (1.0, t / 0.02) * juce::jmin (1.0, (n.length - t) / 0.03);
            x[(size_t) (from + i)] = (float) (env * 0.3 * (std::sin (phase) + 0.5 * std::sin (2 * phase) + 0.25 * std::sin (3 * phase)));
        }
    }
    const auto found = pitch::detectNotes (x.data(), (int) x.size(), rate);
    {
        juce::StringArray text;
        bool ok = found.size() == sung.size();
        for (size_t i = 0; i < found.size(); ++i)
        {
            text.add (pitch::noteName (found[i].nearest()) + juce::String (found[i].cents() >= 0 ? "+" : "") + juce::String (juce::roundToInt (found[i].cents())));
            if (i < sung.size())
                ok = ok && std::abs (found[i].midi - sung[i].midi) < 0.15f && std::abs (found[i].start - sung[i].start) < 0.05
                     && std::abs (found[i].end - (sung[i].start + sung[i].length)) < 0.06;
        }
        check (ok, "the notes of a sung line are found with their pitch and timing (" + text.joinIntoString (" ") + ")");
    }

    const auto folder = test::freshFolder ("pitch");
    Session session (folder, false);
    session.newProject (false);
    const auto wav = folder.getChildFile ("voice.wav");
    {
        juce::AudioBuffer<float> buffer (1, (int) x.size());
        buffer.copyFrom (0, 0, x.data(), (int) x.size());
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav);
        if (auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "voice.wav", 0.0);
    check (clip != nullptr, "a sung line is imported");
    if (clip == nullptr)
        return;
    const auto originalFile = clip->getAudioFile().getFile();
    const auto notes = session.pitchNotes (*clip);
    check (notes.size() == 3, "the region shows its three notes (" + juce::String ((int) notes.size()) + ")");
    if (notes.size() != 3)
        return;

    const auto readBack = [&] (te::AudioClipBase& c)
    {
        std::vector<float> y;
        std::unique_ptr<juce::AudioFormatReader> r (session.engine().getAudioFileFormatManager().readFormatManager.createReaderFor (c.getAudioFile().getFile()));
        if (r == nullptr)
            return y;
        juce::AudioBuffer<float> b (1, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, false);
        y.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
        return y;
    };
    const auto freqAt = [&] (const std::vector<float>& y, double t)
    {
        const auto from = (int) (t * rate);
        return from + 4096 < (int) y.size() ? pitch::frequencyOf (y.data() + from, 4096, rate) : 0.0f;
    };

    // 가운데 음 (C4+30) 을 2 반음 올린다 → D4+30 (약 298 Hz), 앞뒤 음은 그대로
    check (session.shiftPitchNotes (*clip, { { notes[1], 2.0f } }), "moving the middle note up two semitones works");
    const auto y = readBack (*clip);
    const auto expected = 440.0 * std::pow (2.0, (62.3 - 69.0) / 12.0);
    const auto f0 = freqAt (y, 0.35), f1 = freqAt (y, 0.95), f2 = freqAt (y, 1.55);
    check (clip->getAudioFile().getFile() != originalFile && std::abs (f1 - expected) < expected * 0.01
               && std::abs (f0 - 220.0f) < 2.5f && std::abs (f2 - 329.6f) < 3.5f,
           "only that note moves (" + juce::String (f0, 1) + " · " + juce::String (f1, 1) + " (want " + juce::String (expected, 1) + ") · " + juce::String (f2, 1) + " Hz)");
    {
        // 길이 그대로, 다른 음 자리의 소리는 원래와 같다 (구간 밖은 손대지 않는다)
        double diff = 0.0;
        for (int i = (int) (0.25 * rate); i < (int) (0.65 * rate); ++i)
            diff = juce::jmax (diff, (double) std::abs (y[(size_t) i] - x[(size_t) i]));
        check (y.size() == x.size() && diff < 0.002, "the length and the other notes stay exactly as they were (max diff " + juce::String (diff, 4) + ")");
        // 이음매에 튀는 소리가 없다 (이웃 샘플 차가 원래 소리 최대치보다 많이 크지 않다)
        double jump = 0.0, jumpOrig = 0.0;
        for (size_t i = 1; i < y.size(); ++i)
        {
            jump = juce::jmax (jump, (double) std::abs (y[i] - y[i - 1]));
            jumpOrig = juce::jmax (jumpOrig, (double) std::abs (x[i] - x[i - 1]));
        }
        check (jump < jumpOrig * 2.0 + 0.01, "no clicks where the moved note joins (" + juce::String (jump, 3) + " vs " + juce::String (jumpOrig, 3) + ")");
    }
    session.undo();
    check (clip->getAudioFile().getFile() == originalFile, "one undo brings the original recording back");

    // 가장 가까운 반음에 맞추기: C4+30 → C4
    const auto fixedCount = session.correctPitch (*clip, 1.0f);
    const auto after = session.pitchNotes (*clip);
    juce::String cents;
    for (auto& n : after)
        cents << juce::roundToInt (n.cents()) << " ";
    check (fixedCount >= 1 && after.size() == 3 && std::abs (after[1].cents()) < 6.0f,
           "correcting pitch pulls the sharp note onto C4 (" + juce::String (fixedCount) + " fixed, cents " + cents.trim() + ")");
    folder.deleteRecursively();
}

/** 테이크 쓸어 고르기 (컴핑): 구간을 다른 테이크로, 이어지는 같은 테이크는 다시 하나로, 들리는 소리, 되돌리기. PD_SELFTEST_ONLY=comp */
inline void selfTestComp (test::Checker& check)
{
    constexpr double rate = 44100.0;
    const auto folder = test::freshFolder ("comp");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    // 테이크 셋 (2초씩, 4박): 220 · 330 · 440 Hz
    const float freqs[] = { 220.0f, 330.0f, 440.0f };
    const auto wav = folder.getChildFile ("takes.wav");
    {
        juce::AudioBuffer<float> b (1, (int) (rate * 6.0));
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < (int) (rate * 2.0); ++i)
                b.setSample (0, k * (int) (rate * 2.0) + i, 0.4f * std::sin (juce::MathConstants<float>::twoPi * freqs[k] * (float) i / (float) rate));
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav);
        if (auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "takes.wav", 0.0);
    if (! check (clip != nullptr, "(a recording with three takes)"))
        return;
    session.setClipFollowsTempo (*clip, false);
    // 루프 녹음이 남기는 것과 같게: 마지막 테이크를 들려준다
    clip->state.setProperty ("pdTakeBase", 0.0, nullptr);
    clip->state.setProperty ("pdTakeLen", 2.0, nullptr);
    clip->state.setProperty ("pdTakeCount", 3, nullptr);
    clip->state.setProperty ("pdTake", 2, nullptr);
    clip->setPosition ({ { te::TimePosition(), te::TimePosition::fromSeconds (2.0) }, te::TimeDuration::fromSeconds (4.0) });
    session.undoManager().clearUndoHistory();

    const auto takesNow = [&]
    {
        juce::StringArray t;
        for (auto* p : session.takeGroup (*clip))
            t.add (juce::String (session.clipStartBeat (*p), 1) + ":" + juce::String (session.clipTake (*p) + 1));
        return t.joinIntoString (" ");
    };
    const auto heard = [&] (double seconds)
    {
        auto group = session.takeGroup (*clip);
        std::vector<te::Clip*> clips (group.begin(), group.end());
        const auto file = session.renderClipsToTempFile (clips, 0.0, 4.0, false, 0.0);
        std::unique_ptr<juce::AudioFormatReader> r (session.engine().getAudioFileFormatManager().readFormatManager.createReaderFor (file));
        float f = 0.0f;
        if (r != nullptr)
        {
            juce::AudioBuffer<float> b ((int) r->numChannels, 4096);
            r->read (&b, 0, 4096, (juce::int64) (seconds * r->sampleRate), true, true);
            f = pitch::frequencyOf (b.getReadPointer (0), 4096, r->sampleRate);
        }
        file.deleteFile();
        return f;
    };

    session.compTake (*clip, 1.0, 2.0, 0);
    check (takesNow() == "0.0:3 1.0:1 2.0:3", "sweeping beats 2~3 on take 1 cuts the region and plays take 1 there (" + takesNow() + ")");
    const auto a = heard (0.1), b = heard (0.6), c = heard (1.4);
    check (std::abs (a - 440.0f) < 4.0f && std::abs (b - 220.0f) < 3.0f && std::abs (c - 440.0f) < 4.0f,
           "you hear take 3, then take 1, then take 3 again (" + juce::String (a, 0) + " · " + juce::String (b, 0) + " · " + juce::String (c, 0) + " Hz)");
    session.compTake (*clip, 2.0, 4.0, 1);
    check (takesNow() == "0.0:3 1.0:1 2.0:2", "sweeping the rest on take 2 (" + takesNow() + ")");
    session.compTake (*session.takeGroup (*clip).front(), 0.0, 4.0, 2);
    check (takesNow() == "0.0:3", "sweeping it all on one take joins the pieces back into one region (" + takesNow() + ")");
    session.undo();
    check (takesNow() == "0.0:3 1.0:1 2.0:2", "one undo brings back the comp before (" + takesNow() + ")");
    folder.deleteRecursively();
}

/** 마스터링 도우미: 음량을 목표에 맞추고 피크를 천장 아래로, 밝은 곡은 고역을 줄이고 어두운 곡은 올린다. PD_SELFTEST_ONLY=master */
inline void selfTestMaster (test::Checker& check)
{
    constexpr double rate = 44100.0;
    // 킥 · 화음 · 하이햇이 있는 12초 믹스. tone: 하이햇(고역) 크기
    const auto makeMix = [&] (float hats, float chordGain, float level)
    {
        juce::AudioBuffer<float> b (2, (int) (rate * 12.0));
        juce::Random rnd (7);
        float hp = 0.0f, lastNoise = 0.0f;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto t = (float) i / (float) rate;
            const auto beat = std::fmod (t, 0.5f);
            const auto kick = std::sin (juce::MathConstants<float>::twoPi * (55.0f + 60.0f * std::exp (-beat * 30.0f)) * beat) * std::exp (-beat * 9.0f);
            float chord = 0.0f;
            for (auto f : { 220.0f, 277.2f, 329.6f, 440.0f })
                for (int h = 1; h <= 6; ++h)
                    chord += std::sin (juce::MathConstants<float>::twoPi * f * (float) h * t) / (float) (h * h);
            const auto noise = rnd.nextFloat() * 2.0f - 1.0f;
            hp = 0.5f * (hp + noise - lastNoise); // 아주 거친 고역 통과
            lastNoise = noise;
            const auto hatPos = std::fmod (t + 0.25f, 0.25f);
            const auto hat = hp * std::exp (-hatPos * 40.0f) * hats;
            const auto c = chord * 0.12f * chordGain;
            b.setSample (0, i, level * (0.6f * kick + c + hat));
            b.setSample (1, i, level * (0.6f * kick + c * 0.9f - hat * 0.7f));
        }
        return b;
    };

    const auto mix = makeMix (0.6f, 1.0f, 0.12f);
    auto plan = Session::planMaster (mix, rate, -14.0f, -1.0f);
    check (plan.ok && plan.beforeLufs < -20.0f, "the assistant hears a quiet mix (" + juce::String (plan.beforeLufs, 1) + " LUFS)");
    check (plan.ok && std::abs (plan.afterLufs + 14.0f) < 0.5f, "and brings it to -14 LUFS (" + juce::String (plan.afterLufs, 1) + ", input +" + juce::String (plan.input, 1) + " dB)");
    check (plan.ok && plan.afterPeakDb <= -0.8f, "the true peak stays under the -1 dB ceiling (" + juce::String (plan.afterPeakDb, 2) + " dBTP)");
    const auto loud = Session::planMaster (mix, rate, -9.0f, -1.0f);
    check (loud.ok && std::abs (loud.afterLufs + 9.0f) < 1.2f && loud.afterPeakDb <= -0.8f,
           "a loud master (-9 LUFS) still keeps the ceiling (" + juce::String (loud.afterLufs, 1) + " LUFS, " + juce::String (loud.afterPeakDb, 2) + " dBTP)");

    const auto bright = Session::planMaster (makeMix (6.0f, 0.5f, 0.05f), rate, -14.0f);
    const auto dull = Session::planMaster (makeMix (0.0f, 1.0f, 0.12f), rate, -14.0f);
    check (bright.ok && bright.air < 0.0f, "a harsh, hat-heavy mix gets less air (" + juce::String (bright.air, 1) + " dB, presence " + juce::String (bright.presence, 1) + ")");
    check (dull.ok && dull.air + dull.presence > 0.0f, "a dull mix gets more top (air " + juce::String (dull.air, 1) + ", presence " + juce::String (dull.presence, 1) + ")");
    juce::AudioBuffer<float> silent (2, (int) rate * 4);
    silent.clear();
    check (! Session::planMaster (silent, rate, -14.0f).ok, "silence is refused with a message");

    // 프로젝트에서: 렌더 → 마스터에 Pulse Master → 내보낸 곡이 목표 음량
    const auto folder = test::freshFolder ("master");
    Session session (folder, false);
    session.newProject (false);
    const auto wav = folder.getChildFile ("mix.wav");
    {
        juce::WavAudioFormat fmt;
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav);
        if (auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (mix, 0, mix.getNumSamples());
    }
    juce::FileInputStream in (wav);
    auto* clip = session.importAudio (in, "mix.wav", 0.0);
    if (! check (clip != nullptr, "(a mix in a project)"))
        return;
    session.setClipFollowsTempo (*clip, false);
    session.undoManager().clearUndoHistory();
    const auto exportedLufs = [&]
    {
        const auto f = folder.getChildFile ("out.wav");
        Session::ExportOptions o;
        o.bitDepth = 32;
        session.exportAudio (f, o);
        std::unique_ptr<juce::AudioFormatReader> r (session.engine().getAudioFileFormatManager().readFormatManager.createReaderFor (f));
        if (r == nullptr)
            return -100.0f;
        juce::AudioBuffer<float> b (2, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        loudness::PulseLoudnessProcessor meter;
        meter.setPlayConfigDetails (2, 2, r->sampleRate, b.getNumSamples());
        meter.prepareToPlay (r->sampleRate, b.getNumSamples());
        juce::MidiBuffer midi;
        meter.processBlock (b, midi);
        return meter.integrated();
    };
    const auto first = session.masterAssist (-14.0f);
    auto* chain = session.masterChainPlugin();
    check (first.ok && chain != nullptr, "the assistant puts Pulse Master on the master" + (first.error.isNotEmpty() ? " (" + first.error + ")" : juce::String()));
    auto& list = session.edit().getMasterPluginList();
    check (chain != nullptr && list.indexOf (chain) < list.size() - 1 && dynamic_cast<te::LevelMeterPlugin*> (list[list.size() - 1]) != nullptr,
           "before the master meter");
    const auto out = exportedLufs();
    check (std::abs (out + 14.0f) < 0.8f, "the exported song is at -14 LUFS (" + juce::String (out, 1) + ")");
    const auto second = session.masterAssist (-9.0f);
    int count = 0;
    for (auto* p : list)
        count += builtInIdOf (*p) == "pulse-master" ? 1 : 0;
    check (second.ok && count == 1, "asking again changes the same Pulse Master, no second copy");
    session.undo();
    check (session.masterChainPlugin() != nullptr, "one undo goes back to the first settings");
    session.undo();
    check (session.masterChainPlugin() == nullptr, "another undo takes it off");
    folder.deleteRecursively();
}

/** 악보: 마디 나누기 · 쉼표 · 붙임줄 · 높은/낮은음자리표 · 조표에 맞춘 음 이름. PD_SELFTEST_ONLY=score */
inline void selfTestScore (test::Checker& check)
{
    BarMap bars;
    std::vector<score::InNote> notes {
        { 0.0, 1.0, 60 }, { 1.0, 0.98, 64 }, { 2.03, 1.97, 67 },  // 도 미 솔(2분) — 살짝 어긋나도 16분에 맞춘다
        { 6.0, 4.0, 72 },                                          // 2마디 셋째 박부터 3마디까지 (붙임줄)
        { 0.0, 4.0, 48 }                                           // 낮은 도 온음표
    };
    const auto sc = score::build (notes, bars, 0.0, 12.0, 0, false);
    check (sc.treble && sc.bass && sc.measures.size() == 3, "three bars on a grand staff (" + juce::String ((int) sc.measures.size()) + ")");
    const auto line = [] (const std::vector<score::Item>& items)
    {
        juce::StringArray t;
        for (auto& it : items)
            t.add ((it.rest ? juce::String ("r") : juce::String (it.pitches.empty() ? 0 : it.pitches.front())) + "/" + juce::String (it.value * (it.dotted ? 1.5 : 1.0), 2) + (it.tieToNext ? "~" : ""));
        return t.joinIntoString (" ");
    };
    if (sc.measures.size() == 3)
    {
        check (line (sc.measures[0].staves[0]) == "60/1.00 64/1.00 67/2.00", "bar 1: C E quarter notes, G half (" + line (sc.measures[0].staves[0]) + ")");
        check (line (sc.measures[1].staves[0]) == "r/2.00 72/2.00~", "bar 2: half rest, then C5 tied over the bar line (" + line (sc.measures[1].staves[0]) + ")");
        check (line (sc.measures[2].staves[0]) == "72/2.00 r/2.00", "bar 3: the tied half and a half rest (" + line (sc.measures[2].staves[0]) + ")");
        check (line (sc.measures[0].staves[1]) == "48/4.00" && line (sc.measures[1].staves[1]) == "r/4.00", "the low C is a whole note in the bass clef, then whole rests");
    }
    const auto dotted = score::build ({ { 0.0, 1.5, 62 }, { 1.5, 0.5, 64 } }, bars, 0.0, 4.0, 0, false);
    check (! dotted.measures.empty() && line (dotted.measures[0].staves[0]) == "62/1.50 64/0.50 r/2.00" && dotted.measures[0].staves[0][0].dotted,
           "a dotted quarter and an eighth (" + (dotted.measures.empty() ? juce::String() : line (dotted.measures[0].staves[0])) + ")");
    check (! dotted.bass, "notes above middle C need only the treble clef");
    // 조표: F 장조는 플랫 하나, Bb 은 조표로 (임시표 없이); G 장조에서는 A#
    check (score::fifthsForKey (5, false) == -1 && score::fifthsForKey (7, false) == 1 && score::fifthsForKey (9, true) == 0 && score::fifthsForKey (2, true) == -1,
           "key signatures: F = 1 flat, G = 1 sharp, A minor = none, D minor = 1 flat");
    const auto bb = score::spell (70, -1);
    const auto as = score::spell (70, 1);
    check (bb.step == 6 && bb.alter == -1 && score::keyAlter (6, -1) == -1 && as.step == 5 && as.alter == 1,
           "70 is Bb in F major (in the key signature) and A# in G major");
    check (score::staffPosition (score::spell (64, 0), true) == 0 && score::staffPosition (score::spell (43, 0), false) == 0 && score::staffPosition (score::spell (60, 0), true) == -2,
           "E4 sits on the treble bottom line, G2 on the bass bottom line, middle C one ledger line below");
    // 3/4 박자
    BarMap waltz;
    waltz.segments.front().numerator = 3;
    const auto w = score::build ({ { 0.0, 3.0, 67 } }, waltz, 0.0, 6.0, 0, false);
    check (w.measures.size() == 2 && line (w.measures[0].staves[0]) == "67/3.00" && w.measures[0].staves[0][0].dotted && line (w.measures[1].staves[0]) == "r/4.00" && std::abs (w.measures[1].staves[0][0].length - 3.0) < 1.0e-6,
           "in 3/4 a full bar is a dotted half, an empty one a whole-bar rest");
}

/** 리전·노트 편집 묶음: 빈틈 없애기 · 음높이별로 나누기 · 노트 반복 · 스케일에 맞추기. PD_SELFTEST_ONLY=edits */
inline void selfTestEdits (test::Checker& check)
{
    const auto folder = test::freshFolder ("edits");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    auto& um = session.undoManager();

    // 샘플 목록의 .mid 파일: 목록에 보이고, 새 MIDI 트랙으로 들어간다
    {
        const auto lib = folder.getChildFile ("MidiLib");
        lib.createDirectory();
        juce::MidiMessageSequence seq;
        for (int i = 0; i < 4; ++i)
        {
            seq.addEvent (juce::MidiMessage::noteOn (1, 60 + i * 2, (juce::uint8) 100), i * 480.0);
            seq.addEvent (juce::MidiMessage::noteOff (1, 60 + i * 2), i * 480.0 + 400.0);
        }
        seq.updateMatchedPairs();
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (480);
        mf.addTrack (seq);
        const auto midi = lib.getChildFile ("Chord Riff 120.mid");
        {
            juce::FileOutputStream out (midi);
            mf.writeTo (out);
        }
        const auto list = samples::scan (lib);
        check (list.size() == 1 && list.front().file == midi, "a .mid file shows up in the sample list");
        const auto before = session.tracks().size();
        check (session.importMidiFile (midi, 8.0) == 1 && session.tracks().size() == before + 1,
               "dropping a .mid from the sample list makes a new MIDI track");
        if (auto* added = session.tracks().getLast())
        {
            auto* mc = added->getClips().isEmpty() ? nullptr : dynamic_cast<te::MidiClip*> (added->getClips().getFirst());
            check (mc != nullptr && std::abs (mc->getPosition().getStart().inSeconds() - session.edit().tempoSequence.toTime (te::BeatPosition::fromBeats (8.0)).inSeconds()) < 0.01
                       && mc->getSequence().getNotes().size() == 4,
                   "the MIDI region starts where it was dropped with all 4 notes");
            session.deleteTrack (*added);
        }
    }

    // 빈틈 없애기: 0~4, 8~10, 16~20 → 0~4, 4~6, 6~10
    auto* t = session.addInstrumentTrack (InstrumentPreset::lead, "Gaps");
    auto* a = session.createClip (*t, 0.0, 4.0);
    auto* b = session.createClip (*t, 8.0, 2.0);
    auto* c = session.createClip (*t, 16.0, 4.0);
    um.beginNewTransaction();
    const auto moved = session.removeGaps (*t);
    check (moved == 2 && std::abs (session.clipStartBeat (*b) - 4.0) < 1.0e-6 && std::abs (session.clipStartBeat (*c) - 6.0) < 1.0e-6
               && std::abs (session.clipStartBeat (*a)) < 1.0e-6,
           "removing gaps pulls later regions back to back (" + juce::String (session.clipStartBeat (*b)) + ", " + juce::String (session.clipStartBeat (*c)) + ")");
    um.undo();
    check (std::abs (session.clipStartBeat (*b) - 8.0) < 1.0e-6 && std::abs (session.clipStartBeat (*c) - 16.0) < 1.0e-6, "one undo puts the gaps back");

    // 음높이별로 나누기: 킥 36 ×2, 스네어 38 ×1, 하이햇 42 ×2 → 리전 3개
    auto* d = session.addInstrumentTrack (InstrumentPreset::lead, "Drums");
    auto* beat = session.createClip (*d, 0.0, 4.0);
    for (const auto& [pitch, at] : std::vector<std::pair<int, double>> { { 36, 0.0 }, { 36, 2.0 }, { 38, 1.0 }, { 42, 0.5 }, { 42, 1.5 } })
        beat->getSequence().addNote (pitch, te::BeatPosition::fromBeats (at), te::BeatDuration::fromBeats (0.25), 100, 0, nullptr);
    um.beginNewTransaction();
    const auto parts = session.separateByPitch (*beat);
    bool everyNoteKept = parts.size() == 3;
    int total = 0;
    for (auto* part : parts)
    {
        const auto& notes = part->getSequence().getNotes();
        total += notes.size();
        for (auto* n : notes)
            everyNoteKept = everyNoteKept && n->getNoteNumber() == notes.getFirst()->getNoteNumber();
        everyNoteKept = everyNoteKept && std::abs (session.clipStartBeat (*part)) < 1.0e-6;
    }
    check (everyNoteKept && total == 5 && d->getClips().size() == 3, "separating by pitch makes one region per pitch with every note in place ("
                                                                     + juce::String ((int) parts.size()) + " regions, " + juce::String (total) + " notes)");
    um.undo();
    check (d->getClips().size() == 1 && dynamic_cast<te::MidiClip*> (d->getClips()[0])->getSequence().getNotes().size() == 5, "one undo brings the original region back");

    // 피아노롤: 노트 반복 · 스케일에 맞추기
    auto* k = session.addInstrumentTrack (InstrumentPreset::lead, "Keys");
    auto* clip = session.createClip (*k, 0.0, 16.0);
    auto& seq = clip->getSequence();
    seq.addNote (60, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    seq.addNote (61, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr); // C# — C장조 밖
    seq.addNote (66, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (1.5), 100, 0, nullptr); // F# — C장조 밖
    session.select (k, clip);
    {
        PianoRoll roll (session);
        roll.setSize (800, 500);
        roll.perform (Action::selectAll);
        um.beginNewTransaction();
        roll.repeatSelection (2);
        const auto& notes = seq.getNotes();
        bool placed = notes.size() == 9;
        for (auto* n : notes)
            if (n->getNoteNumber() == 66)
                placed = placed && (std::abs (std::fmod (n->getStartBeat().inBeats() - 2.0, 4.0)) < 1.0e-6);
        check (placed && roll.selectedNotes().size() == 6, "repeating 3 selected notes twice adds 6 copies one span apart (" + juce::String (notes.size()) + " notes)");
        um.undo();
        check (seq.getNotes().size() == 3, "one undo removes the repeats");

        roll.perform (Action::selectAll);
        um.beginNewTransaction();
        const auto fixed = roll.scaleQuantize (0, 0); // C 장조
        bool inKey = true;
        for (auto* n : seq.getNotes())
            inKey = inKey && juce::String ("024579B").containsChar (juce::String::toHexString (n->getNoteNumber() % 12).toUpperCase()[0]);
        check (fixed == 2 && inKey, "scale quantize moves the 2 notes outside C major to the nearest scale tone (" + juce::String (fixed) + ")");
        um.undo();
        check (seq.getNotes()[1]->getNoteNumber() == 61, "one undo puts the original pitches back");
        check (roll.scaleQuantize (0, 9) >= 1, "minor pentatonic also works");
    }

    // 방금 연주 넣기: 멈춰 있을 때 친 것 → 재생 위치(4박)부터 지금 빠르기(120)로. 4초 넘게 쉰 앞의 연주는 빼고.
    {
        auto* p = session.addInstrumentTrack (InstrumentPreset::lead, "Flash");
        session.select (p, nullptr);
        session.seek (4.0);
        session.clearFlashback();
        session.flashbackNote (40, 90, true, 1000.0);   // 앞 연주 (버려진다)
        session.flashbackNote (40, 0, false, 1200.0);
        session.flashbackNote (60, 100, true, 10000.0);
        session.flashbackController (1, 64, 10100.0);
        session.flashbackNote (60, 0, false, 10400.0);
        session.flashbackNote (64, 80, true, 10500.0);
        session.flashbackNote (64, 0, false, 10900.0);
        check (session.flashbackNoteCount() == 2, "only the last phrase counts (" + juce::String (session.flashbackNoteCount()) + " notes)");
        um.beginNewTransaction();
        auto* made = session.captureFlashback();
        if (check (made != nullptr && made->getTrack() == p, "the phrase lands as a region on the selected track"))
        {
            const auto& notes = made->getSequence().getNotes();
            const auto clipStart = session.clipStartBeat (*made);
            check (notes.size() == 2 && std::abs (clipStart - 4.0) < 1.0e-6
                       && std::abs (notes[0]->getStartBeat().inBeats()) < 1.0e-3 && std::abs (notes[1]->getStartBeat().inBeats() - 1.0) < 1.0e-3
                       && std::abs (notes[0]->getLengthBeats().inBeats() - 0.8) < 1.0e-3 && notes[1]->getVelocity() == 80,
                   "notes start at the playhead at the current tempo with their lengths and velocities");
            check (made->getSequence().getControllerEvents().size() == 1, "the mod wheel move comes along");
            check (session.flashbackNoteCount() == 0, "the same phrase is not offered twice");
            um.undo();
            check (p->getClips().isEmpty(), "one undo removes the captured region");
        }
        check (session.captureFlashback() == nullptr, "nothing to capture → nothing happens");
    }

    // 템포 곡선: 120 → (16박) 60, 서서히 켜면 중간이 그 사이 빠르기, 리전은 박 자리 그대로
    {
        auto* tt = session.addInstrumentTrack (InstrumentPreset::lead, "Tempo");
        auto* later = session.createClip (*tt, 16.0, 4.0);
        session.setBpm (120.0);
        const auto at = session.addTempoPoint (16.0, 60.0);
        const auto stepMid = session.bpmAt (8.0);
        const auto stepSeconds = session.beatsToSeconds (16.0);
        um.beginNewTransaction();
        session.setTempoRamp (0, true);
        const auto rampMid = session.bpmAt (8.0);
        check (at == 1 && std::abs (stepMid - 120.0) < 0.01 && rampMid > 70.0 && rampMid < 110.0,
               "a ramp moves the tempo gradually toward the next change (" + juce::String (stepMid, 1) + " → " + juce::String (rampMid, 1) + " BPM at beat 8)");
        check (session.beatsToSeconds (16.0) > stepSeconds + 1.0 && std::abs (session.clipStartBeat (*later) - 16.0) < 1.0e-6,
               "slowing down takes longer and the region stays on its beat");
        check (std::abs (session.tempoPoints()[0].curve) < 0.01f, "the tempo list reports the ramp");
        session.setTempoPoint (1, 16.0, 70.0);
        check (std::abs (session.tempoPoints()[0].curve) < 0.01f, "changing the next tempo keeps the ramp");
        um.undo();
        um.undo();
        check (std::abs (session.tempoPoints()[0].curve - 1.0f) < 0.01f, "undo makes it a jump again");
        session.removeTempoPoint (1);
    }

    // 트랙 설정: 조옮김 · 세기 · 건반 범위 (재생 시퀀스에서만, 노트는 그대로)
    {
        auto* kt = session.addInstrumentTrack (InstrumentPreset::keys, "TrackParams");
        auto* mc = session.createClip (*kt, 0.0, 4.0);
        mc->getSequence().addNote (48, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (1.0), 80, 0, nullptr);
        mc->getSequence().addNote (72, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (1.0), 80, 0, nullptr);
        const auto played = [&]
        {
            auto seq = session.engine().getEngineBehaviour().createPlaybackMidiSequence (mc->getSequence(), *mc, te::MidiList::TimeBase::beats, false);
            std::vector<std::pair<int, int>> ons;
            for (int i = 0; i < seq.getNumEvents(); ++i)
                if (seq.getEventPointer (i)->message.isNoteOn())
                    ons.push_back ({ seq.getEventPointer (i)->message.getNoteNumber(), (int) seq.getEventPointer (i)->message.getVelocity() });
            return ons;
        };
        um.beginNewTransaction();
        session.setTrackPlayParams (*kt, { 12, 20, 0, 127 });
        auto ons = played();
        check (ons.size() == 2 && ons[0].first == 60 && ons[0].second == 100 && ons[1].first == 84 && mc->getSequence().getNotes()[0]->getNoteNumber() == 48,
               "track transpose and velocity apply on playback and leave the notes alone");
        session.setTrackPlayParams (*kt, { 12, 20, 0, 72 });
        ons = played();
        check (ons.size() == 1 && ons[0].first == 60, "notes above the key limit are left out");
        session.undo();
        check (session.trackPlayParams (*kt).isDefault() && played().size() == 2, "one undo resets the whole slider run");
    }

    // 코드 띠 묶음: 코드 트랙의 코드로 채우기 · 띠마다 바꾸기 · 프로젝트에 저장
    {
        session.setChord (0.0, *chords::parse ("Am7"));
        session.setChord (4.0, *chords::parse ("D7"));
        session.setChord (8.0, *chords::parse ("Am7"));
        session.setChord (12.0, *chords::parse ("Gmaj7"));
        KeyboardPanel kp (session);
        kp.setSize (900, 300);
        kp.setSurface (KeyboardPanel::Surface::chords);
        const auto filled = kp.fillStripsFromChordTrack();
        auto& strips = kp.chords();
        check (filled == 3 && strips.chordName (0) == "Am7" && strips.chordName (1) == "D7" && strips.chordName (2) == "Gmaj7"
                   && ! strips.customChord (3).has_value(),
               "filling chord strips from the chord track uses each chord once in order (" + strips.chordName (0) + " " + strips.chordName (1) + " " + strips.chordName (2) + ")");
        const auto am7 = strips.notesFor (0, 1);
        check (am7.size() == 4 && am7[0] == 57 && am7[1] == 60 && strips.notesFor (0, 0).front() == 45, "a custom strip plays its chord and bass (" + juce::String (am7[0]) + ")");
        strips.setCustomChord (4, chords::parse ("Bbmaj7"));
        kp.saveStripChords();
        KeyboardPanel again (session);
        again.setSurface (KeyboardPanel::Surface::chords);
        check (again.chords().chordName (1) == "D7" && again.chords().customChord (4).has_value(), "strip chords are kept with the project");
        strips.setEditMode (true);
        int edited = -1;
        strips.onEditStrip = [&] (int i) { edited = i; };
        strips.press (0, strips.zoneBounds (2, 2).getCentre());
        check (edited == 2, "in change mode a tap picks the strip instead of playing");
    }

    // Loop Grid: 장면 고치기 · 누를 때 동작 · 공연 녹음
    {
        auto* lt = session.addInstrumentTrack (InstrumentPreset::lead, "Grid");
        auto* a0 = session.createCellLoop (*lt, 0, 4.0);
        auto* a1 = session.createCellLoop (*lt, 1, 4.0);
        a0->setName ("A");
        a1->setName ("B");
        const auto nameAt = [&] (int scene) { auto* c = session.cellClip (*lt, scene); return c != nullptr ? c->getName() : juce::String ("-"); };
        um.beginNewTransaction();
        session.insertScene (0);
        check (nameAt (0) == "-" && nameAt (1) == "A" && nameAt (2) == "B", "inserting a scene shifts the cells right (" + nameAt (0) + nameAt (1) + nameAt (2) + ")");
        session.duplicateScene (1);
        check (nameAt (2) == "A" && nameAt (3) == "B" && session.cellClip (*lt, 2) != session.cellClip (*lt, 1), "duplicating a scene copies its cells right after it");
        session.moveScene (3, 0);
        check (nameAt (0) == "B" && nameAt (1) == "-", "moving a scene moves its cells");
        session.deleteScene (1);
        check (nameAt (0) == "B" && nameAt (1) == "A" && nameAt (2) == "A", "deleting a scene pulls the next ones left");
        session.undo(); session.undo(); session.undo(); session.undo();
        check (nameAt (0) == "A" && nameAt (1) == "B", "undo brings the scenes back in order");

        auto* cell = session.cellClip (*lt, 0);
        um.beginNewTransaction();
        session.setCellTrigger (*cell, Session::CellTrigger::oneShot);
        check (session.cellTrigger (*cell) == Session::CellTrigger::oneShot && cell->followActionNumLoops.get() >= 1.0, "a one-shot cell stops after one pass in the engine");
        session.setCellTrigger (*cell, Session::CellTrigger::gate);
        check (session.cellTrigger (*cell) == Session::CellTrigger::gate && cell->followActionNumLoops.get() < 0.5, "switching to hold-to-play clears the one-pass stop");
        session.setCellTrigger (*cell, Session::CellTrigger::toggle);

        // 공연 녹음: 0박에 A, 6박에 B, 14박에 끝 → A 두 바퀴(0~4, 4~6 잘림) · B 두 바퀴 (6~10, 10~14)
        session.seek (0.0);
        session.setPerformanceRecording (true);
        session.launchCell (*lt, 0);
        session.notePerformance (*lt, session.cellClip (*lt, 1), std::nullopt);
        session.performanceEventsForTesting().back().beat = 6.0;
        um.beginNewTransaction();
        const auto made = session.finishPerformanceRecording (14.0);
        session.stopAndRewind();
        juce::StringArray placed;
        for (auto* c : lt->getClips())
            placed.add (c->getName() + "@" + juce::String (session.clipStartBeat (*c)) + "+" + juce::String (session.clipLengthBeats (*c)));
        check (made == 4 && placed.joinIntoString (" ") == "A@0+4 A@4+2 B@6+4 B@10+4",
               "performance recording writes each played loop as regions (" + placed.joinIntoString (" ") + ")");
        check (! session.performanceRecording(), "performance recording turns itself off when written");
    }

    // 여러 트랙 같이 녹음: 녹음 대기한 오디오 트랙 둘, 입력 1 · 입력 2 → 트랙마다 제 채널만
    {
        auto* vox = session.addAudioTrack ("Vox");
        auto* gtr = session.addAudioTrack ("Gtr");
        session.setInputChannel (*vox, 1);
        session.setInputChannel (*gtr, 2);
        session.setRecordArmed (*vox, true);
        session.setRecordArmed (*gtr, true);
        check (session.armedAudioTracks().size() == 2 && session.inputChannelOf (*gtr) == 2, "two audio tracks are armed with their own inputs");
        session.setRecordTestInput (true, 2);
        session.select (vox, nullptr);
        session.seek (0.0);
        check (session.startRecording() && session.isRecordingAudio(), "recording starts for the armed tracks");
        juce::AudioBuffer<float> block (2, 512);
        for (int fed = 0; fed < 44100; fed += 512)
            for (int i = 0; i < 512; ++i)
            {
                const auto v = std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) (fed + i) / 44100.0f);
                block.setSample (0, i, 0.5f * v);
                block.setSample (1, i, 0.1f * v);
                if (i == 511)
                    session.feedRecordTestInput (block);
            }
        session.stopRecording();
        if (session.isPlaying())
            session.togglePlay();
        session.setRecordTestInput (false);
        const auto peakOf = [] (te::AudioTrack& t)
        {
            auto* c = t.getClips().isEmpty() ? nullptr : dynamic_cast<te::WaveAudioClip*> (t.getClips()[0]);
            if (c == nullptr)
                return -1.0f;
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (c->getAudioFile().getFile()));
            if (reader == nullptr)
                return -2.0f;
            juce::Range<float> range[2];
            reader->readMaxLevels (0, reader->lengthInSamples, range, (int) juce::jmin (2u, reader->numChannels));
            return juce::jmax (std::abs (range[0].getStart()), range[0].getEnd());
        };
        const auto voxPeak = peakOf (*vox), gtrPeak = peakOf (*gtr);
        check (std::abs (voxPeak - 0.5f) < 0.05f && std::abs (gtrPeak - 0.1f) < 0.03f,
               "each armed track gets only its own input channel (" + juce::String (voxPeak, 2) + " / " + juce::String (gtrPeak, 2) + ")");
        session.setRecordArmed (*vox, false);
        session.setRecordArmed (*gtr, false);
    }

    // Pulse Band 세부: 드럼 하프타임 · 간단한 킷, 베이스 음역
    {
        session.setLoopEnabled (false);
        auto* dt = session.addInstrumentTrack (InstrumentPreset::lead, "BandD");
        session.seek (0.0);
        Session::PlayerSettings ds;
        ds.kind = Session::PlayerKind::drums;
        ds.style = 0;
        ds.fills = false;
        auto* drums = session.createSessionPlayer (*dt, ds);
        const auto snareBeats = [&]
        {
            std::set<int> where;
            for (auto* n : drums->getSequence().getNotes())
                if (n->getNoteNumber() == 38 && n->getVelocity() > 70)
                    where.insert ((int) std::floor (std::fmod (n->getStartBeat().inBeats() + 0.05, 4.0)));
            return where;
        };
        const auto normal = snareBeats();
        auto half = ds;
        half.halfTime = true;
        half.simpleKit = true;
        session.setPlayerSettings (*drums, half);
        const auto halved = snareBeats();
        bool onlyKit = true;
        for (auto* n : drums->getSequence().getNotes())
            onlyKit = onlyKit && juce::Array<int> { 35, 36, 37, 38, 39, 40, 42, 44, 46 }.contains (n->getNoteNumber());
        check (normal.count (1) == 1 && normal.count (3) == 1 && halved.count (2) == 1 && halved.count (1) == 0 && halved.count (3) == 0,
               "half-time moves the backbeat snare to beat 3");
        check (onlyKit && session.playerSettings (*drums)->halfTime, "the simple kit plays only kick, snare and hats");

        auto* bt = session.addInstrumentTrack (InstrumentPreset::bass, "BandB");
        Session::PlayerSettings bs;
        bs.kind = Session::PlayerKind::bass;
        auto* bass = session.createSessionPlayer (*bt, bs);
        const auto meanPitch = [&]
        {
            double sum = 0.0;
            for (auto* n : bass->getSequence().getNotes())
                sum += n->getNoteNumber();
            return sum / juce::jmax (1, bass->getSequence().getNumNotes());
        };
        const auto before = meanPitch();
        auto up = bs;
        up.octave = 1;
        session.setPlayerSettings (*bass, up);
        check (std::abs (meanPitch() - before - 12.0) < 0.01, "the bass register control moves the part up an octave");
    }

    // 채널 스트립 복사 · 붙여넣기
    {
        auto* from = session.addInstrumentTrack (InstrumentPreset::pad, "Strip A");
        auto* to = session.addInstrumentTrack (InstrumentPreset::bass, "Strip B");
        auto* comp = dynamic_cast<te::CompressorPlugin*> (session.addEffect (*from, te::CompressorPlugin::xmlTypeName));
        session.addEffect (*from, "4bandEq");
        session.addEffect (*to, te::ReverbPlugin::xmlTypeName);
        if (comp != nullptr)
            comp->thresholdGain.getParameter().setParameter (0.25f, juce::sendNotificationSync);
        const auto threshold = comp != nullptr ? comp->thresholdGain.getParameter().getCurrentValue() : 0.0f;
        const auto typeOf = [] (te::Plugin* p) { return p != nullptr ? p->getPluginType() : juce::String(); };
        const auto beforeInst = session.instrumentOf (*to);
        const auto beforeInstState = beforeInst != nullptr ? beforeInst->state.toXmlString() : juce::String();
        session.copyChannelStrip (*from);
        um.beginNewTransaction();
        check (session.pasteChannelStrip (*to, false), "effects-only paste works");
        auto fx = session.effectsOf (*to);
        check (fx.size() == 2 && typeOf (fx[0]) == te::CompressorPlugin::xmlTypeName && typeOf (fx[1]) == "4bandEq"
                   && session.instrumentOf (*to) != nullptr && session.instrumentOf (*to)->state.toXmlString() == beforeInstState,
               "effects-only paste replaces the effect chain in order and keeps the instrument");
        auto* pastedComp = fx.size() > 0 ? dynamic_cast<te::CompressorPlugin*> (fx[0]) : nullptr;
        check (pastedComp != nullptr && std::abs (pastedComp->thresholdGain.getParameter().getCurrentValue() - threshold) < 1.0e-3 && pastedComp != comp,
               "the pasted compressor keeps its settings and is a separate copy");
        um.undo();
        fx = session.effectsOf (*to);
        check (fx.size() == 1 && typeOf (fx[0]) == te::ReverbPlugin::xmlTypeName, "one undo brings the old chain back");
        um.beginNewTransaction();
        session.pasteChannelStrip (*to, true);
        check (typeOf (session.instrumentOf (*to)) == typeOf (session.instrumentOf (*from)) && session.instrumentOf (*to) != session.instrumentOf (*from)
                   && session.effectsOf (*to).size() == 2,
               "a full paste copies the instrument too (" + typeOf (session.instrumentOf (*to)) + ")");
        um.undo();
    }
    folder.deleteRecursively();
}

/** Pulse Loudness (BS.1770 · R128): -20 dBFS 1 kHz 사인 스테레오 = -20 LUFS, 피크 -20 dBTP, 범위 0.
    10초 -20 + 10초 -30 → 통합 ≈ -22.6 (에너지 평균), 범위 ≈ 10 LU. PD_SELFTEST_ONLY=tune */
inline void selfTestLoudness (test::Checker& check)
{
    loudness::PulseLoudnessProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 480);
    p.prepareToPlay (48000.0, 480);
    juce::AudioBuffer<float> block (2, 480);
    juce::MidiBuffer midi;
    double phase = 0.0;
    const auto feed = [&] (double seconds, float dbfs)
    {
        const auto amp = juce::Decibels::decibelsToGain (dbfs);
        for (int b = 0; b < juce::roundToInt (seconds * 100.0); ++b)
        {
            for (int i = 0; i < 480; ++i)
            {
                const auto v = amp * (float) std::sin (phase);
                phase += juce::MathConstants<double>::twoPi * 997.0 / 48000.0;
                block.setSample (0, i, v);
                block.setSample (1, i, v);
            }
            const auto copy = block.getSample (0, 100);
            p.processBlock (block, midi);
            jassert (block.getSample (0, 100) == copy);
            juce::ignoreUnused (copy);
        }
    };
    feed (5.0, -20.0f);
    check (std::abs (p.momentary() + 20.0f) < 0.2f && std::abs (p.shortTerm() + 20.0f) < 0.2f && std::abs (p.integrated() + 20.0f) < 0.2f,
           "a -20 dBFS 1 kHz sine reads -20 LUFS (M " + juce::String (p.momentary(), 2) + " S " + juce::String (p.shortTerm(), 2) + " I " + juce::String (p.integrated(), 2) + ")");
    check (std::abs (p.truePeakDb() + 20.0f) < 0.3f, "its true peak is -20 dBTP (" + juce::String (p.truePeakDb(), 2) + ")");
    check (p.loudnessRange() < 0.5f, "a steady tone has no loudness range (" + juce::String (p.loudnessRange(), 2) + ")");
    feed (5.0, -20.0f);
    feed (10.0, -30.0f);
    check (std::abs (p.integrated() + 22.6f) < 0.4f, "integrated loudness averages the energy of both halves (" + juce::String (p.integrated(), 2) + ")");
    check (p.loudnessRange() > 8.0f && p.loudnessRange() < 10.6f, "the loudness range spans the 10 dB step (" + juce::String (p.loudnessRange(), 2) + " LU)");
    p.requestReset();
    feed (1.0, -100.0f);
    check (p.integrated() <= loudness::PulseLoudnessProcessor::silence && p.truePeakDb() < -90.0f, "reset starts the measurement again and silence is gated out");
    check (findBuiltIn ("pulse-loudness") != nullptr, "Pulse Loudness is listed as a built-in effect");
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    check (editor != nullptr && editor->getWidth() > 0, "it has its own screen");
    editor.reset();
}

/** 표현 덧입히기: 재생하며 슬라이더로 쓴 CC 가 지나간 구간만 바꾸고, 되돌리기 한 번에 돌아온다. PD_SELFTEST_ONLY=expression */
inline void selfTestExpression (test::Checker& check)
{
    const auto folder = test::freshFolder ("expression");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    auto* t = session.addInstrumentTrack (InstrumentPreset::lead, "Strings");
    auto* clip = session.createClip (*t, 4.0, 8.0); // 4~12박
    auto& seq = clip->getSequence();
    seq.addNote (60, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (8.0), 100, 0, nullptr);
    // 원래 익스프레션: 리전 전체에 100, 6~8박(절대 10~12박)에 70
    seq.addControllerEvent (te::BeatPosition::fromBeats (0.0), 11, 100 << 7, nullptr);
    seq.addControllerEvent (te::BeatPosition::fromBeats (6.0), 11, 70 << 7, nullptr);
    session.select (t, clip);
    session.undoManager().beginNewTransaction();

    session.seek (6.0);
    check (session.beginExpressionWrite (11, 0.5f), "expression write starts on an instrument track");
    // 6~9박을 지나며 0.5 → 1.0 → 0.2
    for (int i = 0; i <= 30; ++i)
    {
        const auto beat = 6.0 + 0.1 * i;
        const auto v = i < 15 ? 0.5f + 0.5f * (float) i / 15.0f : 1.0f - 0.8f * (float) (i - 15) / 15.0f;
        session.expressionValueAt (beat, v);
    }
    if (session.isPlaying())
        session.togglePlay();
    const auto written = session.endExpressionWrite (9.0);
    check (written > 5 && ! session.isWritingExpression(), "lifting writes the controller points (" + juce::String (written) + ")");

    const auto valueAt = [&] (double absBeat)
    {
        int v = -1;
        for (auto* e : seq.getControllerEvents())
            if (e->getType() == 11 && e->getBeatPosition().inBeats() + 4.0 <= absBeat + 1.0e-6)
                v = e->getControllerValue() >> 7;
        return v;
    };
    int before = 0, inside = 0;
    for (auto* e : seq.getControllerEvents())
        if (e->getType() == 11)
        {
            const auto b = e->getBeatPosition().inBeats() + 4.0;
            before += b < 6.0 - 1.0e-6 ? 1 : 0;
            inside += b >= 6.0 - 1.0e-6 && b <= 9.0 + 1.0e-6 ? 1 : 0;
        }
    check (before == 1 && valueAt (5.0) == 100, "points before the written span stay (" + juce::String (valueAt (5.0)) + ")");
    check (inside >= 5 && std::abs (valueAt (6.0) - 64) <= 2 && valueAt (7.45) >= 120 && valueAt (8.95) <= 35,
           "the span holds the new curve (" + juce::String (valueAt (6.0)) + " / " + juce::String (valueAt (7.45)) + " / " + juce::String (valueAt (8.95)) + ")");
    check (valueAt (11.0) == 70 && valueAt (9.5) == 100, "after the span the old curve comes back (" + juce::String (valueAt (9.5)) + ", " + juce::String (valueAt (11.0)) + ")");
    session.undoManager().undo();
    check (valueAt (7.0) == 100 && valueAt (11.0) == 70, "one undo restores the old expression");

    // 오디오 트랙이 골라져 있으면 시작하지 않는다
    auto* audio = session.addAudioTrack ("Vox");
    session.select (audio, nullptr);
    check (! session.beginExpressionWrite (11, 0.5f) && ! session.isWritingExpression(), "an audio track cannot take expression");
    folder.deleteRecursively();
}

/** 리전 설정 (원래 노트는 그대로, 재생할 때만): 세기 더하기 · 조옮김 · 딜레이 · 비파괴 퀀타이즈 · 오디오 미세 조정. PD_SELFTEST_ONLY=regionparams */
inline void selfTestRegionParams (test::Checker& check)
{
    const auto folder = test::freshFolder ("regionparams");
    Session session (folder, false);
    session.newProject (false);
    session.setBpm (120.0);
    auto* t = session.addInstrumentTrack (InstrumentPreset::lead, "Lead");
    auto* clip = session.createClip (*t, 4.0, 4.0);
    clip->getSequence().addNote (60, te::BeatPosition::fromBeats (0.1), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
    const auto firstOn = [&]
    {
        auto seq = clip->getSequenceLooped().exportToPlaybackMidiSequence (*clip, te::MidiList::TimeBase::beats, false);
        for (int i = 0; i < seq.getNumEvents(); ++i)
            if (seq.getEventPointer (i)->message.isNoteOn())
                return seq.getEventPointer (i)->message;
        return juce::MidiMessage();
    };
    const auto before = firstOn();
    check (before.getNoteNumber() == 60 && before.getVelocity() == 100 && std::abs (before.getTimeStamp() - 0.1) < 1.0e-3,
           "a plain region plays its note as written (" + juce::String (before.getTimeStamp(), 3) + ")");

    auto p = session.clipPlayParams (*clip);
    p.velocity = 15;
    p.transpose = 2;
    p.delayMs = 100.0; // 120 BPM 에서 0.2박
    session.setClipPlayParams (*clip, p);
    const auto after = firstOn();
    check (after.getNoteNumber() == 62 && after.getVelocity() == 115 && std::abs (after.getTimeStamp() - 0.3) < 1.0e-3,
           "velocity, transpose and delay change playback (" + juce::String (after.getNoteNumber()) + ", " + juce::String (after.getVelocity()) + ", "
               + juce::String (after.getTimeStamp(), 3) + ")");
    check (clip->getSequence().getNotes().getFirst()->getNoteNumber() == 60 && clip->getSequence().getNotes().getFirst()->getVelocity() == 100,
           "the written note stays as it was");

    p.velocity = 0; p.transpose = 0; p.delayMs = 0.0;
    p.quantize = 3; // 1/16
    p.strength = 1.0f;
    session.setClipPlayParams (*clip, p);
    const auto q100 = firstOn().getTimeStamp();
    p.strength = 0.5f;
    session.setClipPlayParams (*clip, p);
    const auto q50 = firstOn().getTimeStamp();
    check (std::abs (q100 - 0.0) < 0.01 && std::abs (q50 - 0.05) < 0.01, "quantize moves the note to the grid by its strength ("
                                                                           + juce::String (q100, 3) + ", " + juce::String (q50, 3) + ")");
    check (session.clipPlayParams (*clip).quantize == 3 && std::abs (session.clipPlayParams (*clip).strength - 0.5f) < 1.0e-3, "the settings read back");
    session.undo();
    const auto undone = session.clipPlayParams (*clip);
    check (undone.velocity == 0 && undone.quantize == 0 && std::abs (firstOn().getTimeStamp() - 0.1) < 1.0e-3,
           "one undo takes back the whole run of changes on the region");
    // 스텝 확률 · 반복: 반복 4 = 한 칸 안에 네 번, 확률 0 = 안 들린다 (원래 노트는 그대로)
    {
        auto* steps = session.createClip (*t, 16.0, 4.0);
        auto& sq = steps->getSequence();
        sq.addNote (36, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (0.25), 100, 0, nullptr);
        sq.addNote (38, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (0.25), 100, 0, nullptr);
        sq.getNotes()[0]->state.setProperty (Session::idStepRepeat, 4, nullptr);
        sq.getNotes()[1]->state.setProperty (Session::idStepChance, 0, nullptr);
        auto played = steps->getSequenceLooped().exportToPlaybackMidiSequence (*steps, te::MidiList::TimeBase::beats, false);
        int kicks = 0, snares = 0;
        for (int i = 0; i < played.getNumEvents(); ++i)
            if (auto& m = played.getEventPointer (i)->message; m.isNoteOn())
                (m.getNoteNumber() == 36 ? kicks : snares) += 1;
        check (kicks == 4 && snares == 0 && sq.getNumNotes() == 2, "step repeat plays four hits and chance 0 stays silent ("
                                                                      + juce::String (kicks) + ", " + juce::String (snares) + ")");
        sq.getNotes()[1]->state.setProperty (Session::idStepChance, 50, nullptr);
        int heard = 0;
        for (int seed = 0; seed < 40; ++seed)
        {
            steps->state.setProperty (Session::idStepSeed, seed, nullptr);
            auto again = steps->getSequenceLooped().exportToPlaybackMidiSequence (*steps, te::MidiList::TimeBase::beats, false);
            for (int i = 0; i < again.getNumEvents(); ++i)
                heard += again.getEventPointer (i)->message.isNoteOn() && again.getEventPointer (i)->message.getNoteNumber() == 38 ? 1 : 0;
        }
        check (heard > 8 && heard < 32, "chance 50 plays about half the time across rerolls (" + juce::String (heard) + " of 40)");
    }
    folder.deleteRecursively();
}

/** 오토메이션 그리기 도구: 붓(구간 바꾸기) · 곡선 · 여러 점 옮기기 · 지우기 · 계단. PD_SELFTEST_ONLY=autodraw */
inline void selfTestAutomationDraw (test::Checker& check)
{
    const auto folder = test::freshFolder ("autodraw");
    Session session (folder, false);
    session.newProject (false);
    auto* t = session.addInstrumentTrack (InstrumentPreset::pad, "Pad");
    auto* p = session.volumeOrPanParam (*t, Session::AutoParam::volume);
    session.addAutomationPointFor (p, 0.0, 0.5f);
    session.addAutomationPointFor (p, 8.0, 0.5f);
    std::vector<Session::AutoPoint> brush;
    for (int i = 0; i <= 8; ++i)
        brush.push_back ({ 2.0 + 0.25 * i, (float) i / 8.0f, 0.0f });
    session.writeAutomationRangeFor (p, 2.0, 4.0, brush, true);
    auto pts = session.automationFor (p);
    check (pts.size() == 11 && std::abs (session.automationValueAtFor (p, 3.0) - 0.5f) < 0.02f && session.automationValueAtFor (p, 4.0) > 0.95f,
           "the brush replaces the range with its stroke (" + juce::String ((int) pts.size()) + " points)");
    session.undo();
    check (session.automationFor (p).size() == 2, "one undo takes the stroke back");

    session.setAutomationCurveFor (p, 0, 0.8f, true);
    check (std::abs (session.automationFor (p)[0].curve - 0.8f) < 1.0e-3f, "a segment can be bent");
    session.addAutomationPointFor (p, 4.0, 1.0f);
    pts = session.automationFor (p); // 0, 4, 8
    const auto moved = session.moveAutomationPointsFor (p, { 1, 2 }, 1.0, -0.25f, true);
    pts = session.automationFor (p);
    check (moved.size() == 2 && pts.size() == 3 && std::abs (pts[1].beat - 5.0) < 1.0e-6 && std::abs (pts[1].value - 0.75f) < 0.01f
               && std::abs (pts[2].beat - 9.0) < 1.0e-6,
           "chosen points move together (" + juce::String (pts[1].beat, 2) + ", " + juce::String (pts[2].beat, 2) + ")");
    session.makeAutomationSteppedFor (p, 0.0, 9.0);
    pts = session.automationFor (p);
    check (pts.size() == 5 && std::abs (session.automationValueAtFor (p, 4.9) - pts[0].value) < 0.02f,
           "stepped holds the previous value right up to each point (" + juce::String ((int) pts.size()) + " points)");
    session.removeAutomationPointsFor (p, { 1, 2 });
    check (session.automationFor (p).size() == 3, "chosen points can be deleted together");
    folder.deleteRecursively();
}

/** `PocketDAW --selftest`: 화면 없이 엔진·프로젝트 기능을 점검한다. 성공하면 0. */
inline int runSelfTest()
{
    test::Checker check;
    const auto folder = test::freshFolder ("selftest");

    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "drums")
    {
        test::selfTestDrums (check);
        return check.finish ("SELFTEST(drums)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "sounds")
    {
        test::selfTestSounds (check);
        return check.finish ("SELFTEST(sounds)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "cores")
    {
        test::selfTestCores (check);
        return check.finish ("SELFTEST(cores)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "stream")
    {
        test::selfTestStream (check);
        return check.finish ("SELFTEST(stream)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "link")
    {
        test::selfTestLink (check);
        return check.finish ("SELFTEST(link)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "midi")
    {
        test::selfTestMidiDevices (check);
        return check.finish ("SELFTEST(midi)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "voices")
    {
        test::selfTestSynthVoices (check);
        return check.finish ("SELFTEST(voices)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "daw")
    {
        test::selfTestDawProject (check);
        return check.finish ("SELFTEST(daw)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "files")
    {
        test::selfTestFiles (check);
        return check.finish ("SELFTEST(files)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "delta")
    {
        test::selfTestApkDelta (check);
        return check.finish ("SELFTEST(delta)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "stems")
    {
        selfTestStemsLowLevel (check);
        selfTestStemsSession (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "canon")
    {
        // 캐논 데모의 소리 크기: 전체 · 트랙마다 (깨짐 · 클리핑 확인)
        Session session (test::freshFolder ("canon"), false);
        session.newProject (Session::ProjectTemplate::canon);
        double rate = 44100.0;
        const auto peakOf = [] (const juce::AudioBuffer<float>& b)
        {
            float p = 0.0f;
            for (int c = 0; c < b.getNumChannels(); ++c)
                p = juce::jmax (p, b.getMagnitude (c, 0, b.getNumSamples()));
            return p;
        };
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto all = test::renderToBuffer (session, rate);
        const auto secs = all.getNumSamples() / rate;
        std::cout << "canon: " << secs << " s rendered in " << (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0
                  << " s, master peak " << juce::Decibels::gainToDecibels (peakOf (all)) << " dB, rms " << juce::Decibels::gainToDecibels (test::rms (all)) << " dB" << std::endl;
        auto tracks = session.tracks();
        for (auto* solo : tracks)
        {
            for (auto* t : tracks)
                t->setMute (t != solo);
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            const auto b = test::renderToBuffer (session, rate);
            int clipped = 0;
            for (int c = 0; c < b.getNumChannels(); ++c)
                for (int i = 0; i < b.getNumSamples(); ++i)
                    clipped += std::abs (b.getSample (c, i)) >= 0.999f ? 1 : 0;
            std::cout << "  " << solo->getName() << ": peak " << juce::Decibels::gainToDecibels (peakOf (b)) << " dB, rms "
                      << juce::Decibels::gainToDecibels (test::rms (b)) << " dB, clipped samples " << clipped
                      << ", render " << (juce::Time::getMillisecondCounterHiRes() - t1) / 1000.0 << " s" << std::endl;
            juce::WavAudioFormat wav;
            const auto f = juce::File ("/tmp/qa/canon-" + solo->getName().removeCharacters (" ") + ".wav");
            f.deleteFile();
            if (auto w = std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (new juce::FileOutputStream (f), rate, 2, 24, {}, 0)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "autodraw")
    {
        selfTestAutomationDraw (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "regionparams")
    {
        selfTestRegionParams (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "expression")
    {
        selfTestExpression (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "mix")
    {
        selfTestMixEffects (check);
        selfTestMixInSession (check);
        selfTestSidechain (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "orchestra")
    {
        selfTestOrchestraRepeat (check);
        selfTestOrchestraChord (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(orchestra)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "audioedit")
    {
        selfTestAudioEdit (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(audioedit)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "ai")
    {
        selfTestAiText (check);
        selfTestAiTools (check);
        selfTestAiListening (check);
        selfTestAiEndpoint (check);
        selfTestAiLink (check);
        selfTestAiChat (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(ai)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "chat")
    {
        selfTestAiChat (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(chat)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "undo")
    {
        selfTestUndoExact (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(undo)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "roundtrip")
    {
        selfTestSavedSong (check);
        selfTestFrozenPlayback (check);
        selfTestHearWhatYouExport (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(roundtrip)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "lifetime")
    {
        selfTestParamLifetime (check);
        selfTestWaitingJobs (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(lifetime)");
    }
    if (const auto one = juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}); one == "reset" || one == "after")
    {
        one == "reset" ? selfTestResetForgets (check) : selfTestExportAfterAnything (check);
        folder.deleteRecursively();
        return check.finish (one == "reset" ? "SELFTEST(reset)" : "SELFTEST(after)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "export")
    {
        selfTestColdExport (check);
        selfTestResetForgets (check);
        selfTestSameExport (check);
        selfTestStemsAddUp (check);
        selfTestExportAfterAnything (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(export)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "standins")
    {
        selfTestStandIns (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "dsp")
    {
        test::selfTestDsp (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST(dsp)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "own")
    {
        selfTestOwnSounds (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "score_files")
    {
        selfTestScoreFiles (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "voice")
    {
        selfTestVoice (check);
        selfTestVoiceInSession (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "tune")
    {
        selfTestPulseTune (check);
        selfTestLoudness (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "edits")
    {
        selfTestEdits (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "comp")
    {
        selfTestComp (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "pitch")
    {
        selfTestPitch (check);
    selfTestComp (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "tempo")
    {
        selfTestTempo (check);
    selfTestPitch (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "score")
    {
        selfTestScore (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "master")
    {
        selfTestMaster (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "join")
    {
        selfTestJoin (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "players")
    {
        selfTestPlayers (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "flex")
    {
        selfTestFlex (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "buses")
    {
        selfTestBuses (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "sidechain")
    {
        selfTestSidechain (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "midilearn")
    {
        selfTestMidiLearn (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "chords")
    {
        selfTestChords (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_SELFTEST_ONLY", {}) == "liveloops")
    {
        selfTestLiveLoops (check);
        folder.deleteRecursively();
        return check.finish ("SELFTEST");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_DUMP_PARAMS", {}) == "1")
    {
        Session dump (test::freshFolder ("dump"), false);
        for (auto* id : { "pulse-wave", "dexed", "obxf", "vial" })
            if (auto* t = dump.addBuiltInTrack (id))
                if (auto* inst = dump.instrumentOf (*t))
                {
                    juce::StringArray names;
                    for (auto* p : inst->getAutomatableParameters())
                        names.add (p->getParameterName());
                    std::cout << "PARAMS " << id << ": " << names.joinIntoString (" | ").toStdString() << "\n";
                }
        return 0;
    }

    //==========================================================================
    // 플러그인 바이너리 종류 (PE·ELF·Mach-O 머리)
    {
        const auto pe = [] (int machine, size_t peAt)
        {
            juce::MemoryBlock m (peAt + 64, true);
            auto* d = static_cast<juce::uint8*> (m.getData());
            d[0] = 'M'; d[1] = 'Z';
            d[0x3c] = (juce::uint8) (peAt & 0xff); d[0x3d] = (juce::uint8) ((peAt >> 8) & 0xff);
            d[peAt] = 'P'; d[peAt + 1] = 'E';
            d[peAt + 4] = (juce::uint8) (machine & 0xff); d[peAt + 5] = (juce::uint8) (machine >> 8);
            return m;
        };
        const auto elf = [] (int machine)
        {
            juce::MemoryBlock m (64, true);
            auto* d = static_cast<juce::uint8*> (m.getData());
            d[0] = 0x7f; d[1] = 'E'; d[2] = 'L'; d[3] = 'F'; d[18] = (juce::uint8) machine;
            return m;
        };
        const auto of = [] (const juce::MemoryBlock& m) { return bridge::archOfBytes (m.getData(), m.getSize()); };
        check (of (pe (0x8664, 0x80)) == bridge::Arch::windowsX64 && of (pe (0xAA64, 0x80)) == bridge::Arch::windowsArm64
                   && of (pe (0x014C, 0x80)) == bridge::Arch::windowsX86 && of (elf (0xB7)) == bridge::Arch::linuxArm64
                   && of (elf (0x3E)) == bridge::Arch::linuxX64,
               "plugin binaries: Windows x64/ARM64/x86 and Linux ARM64/x64 headers are told apart");

        // PE 머리가 4KB 너머에 있는 큰 DLL
        const auto far = test::freshFolder ("arch");
        const auto bigPe = pe (0xAA64, 6000);
        far.getChildFile ("far.dll").replaceWithData (bigPe.getData(), bigPe.getSize());
        check (bridge::archOfFile (far.getChildFile ("far.dll")) == bridge::Arch::windowsArm64, "PE header past the first 4 KB is found");

        // VST3 묶음: x64와 ARM64가 같이 들어 있으면 ARM64를 고른다
        const auto bundle = far.getChildFile ("Fat.vst3");
        for (auto [dir, m] : { std::pair<const char*, int> { "x86_64-win", 0x8664 }, { "arm64-win", 0xAA64 } })
        {
            const auto bin = pe (m, 0x80);
            bundle.getChildFile ("Contents").getChildFile (dir).createDirectory();
            bundle.getChildFile ("Contents").getChildFile (dir).getChildFile ("Fat.vst3").replaceWithData (bin.getData(), bin.getSize());
        }
        juce::Array<bridge::Arch> found;
        check (bridge::archOfPlugin (bundle, &found) == bridge::Arch::windowsArm64 && found.size() == 2, "a fat VST3 bundle prefers its ARM64 binary");

        // 실제로 빌드한 시험용 VST3 (이 컴퓨터의 Linux 바이너리). 플러그인을 스스로 돌리지 않는 판에는 없다
        const auto real = bridge::archOfPlugin (test::bridgeTestPlugin());
       #if JUCE_LINUX && (defined (__x86_64__) || defined (_M_X64))
        if constexpr (edition::windowsHere)
            check (real == bridge::Arch::linuxX64, "the test synth bundle reads as Linux x64 (" + bridge::archLabel (real) + ")");
       #else
        check.note ("test synth arch: " + bridge::archLabel (real));
       #endif
        far.deleteRecursively();

       #if JUCE_LINUX && ! JUCE_ANDROID && (defined (__x86_64__) || defined (_M_X64))
        if (auto r = bridge::runtimeForArch ("linux-x64"))
            check (r->archs.contains ("native"), "a Linux x64 plugin goes to the native runtime (" + r->name + ")");
       #endif
    }

    //==========================================================================
    // 오디오 인터페이스 꽂기·빼기
    {
        const juce::StringArray builtIn { "Speaker", "Headphones" };
        auto plugged = builtIn;
        plugged.add ("USB Audio Device");
        auto c1 = tuning::onDeviceListChanged (builtIn, plugged, "Speaker");
        check (c1.switchTo == "USB Audio Device" && ! c1.lostCurrent, "plugging a USB interface switches to it");
        auto c2 = tuning::onDeviceListChanged (plugged, builtIn, "USB Audio Device");
        check (c2.lostCurrent && c2.switchTo == "Speaker", "unplugging falls back to the built-in speaker");
        auto bt = builtIn;
        bt.add ("Galaxy Buds");
        check (tuning::onDeviceListChanged (builtIn, bt, "Speaker").switchTo.isEmpty(), "a Bluetooth headset does not steal the output");
    }

    //==========================================================================
    // 메트로놈 진동: 박을 넘을 때 한 번, 마디 첫 박은 세게, 출력 지연만큼 늦게
    {
        haptics::MetronomePulse pulse;
        pulse.setManual (true);
        haptics::MetronomePulse::State st;
        st.active = true;
        st.beat = -0.1;
        st.bpm = 120.0; // 1박 500ms
        pulse.update (st);
        const auto t = pulse.anchorMs();
        pulse.stepAt (t);
        const auto first = pulse.stepAt (t + 100.0);   // 0.1박 → 첫 박
        const auto none = pulse.stepAt (t + 300.0);    // 0.5박
        const auto second = pulse.stepAt (t + 600.0);  // 1.1박
        check (first == (int) haptics::Kind::heavy && none == -1 && second == (int) haptics::Kind::click,
               "metronome pulse: strong on the downbeat, light on the others");

        st.beat = -0.1;
        st.latencyMs = 100.0; // 0.2박 늦게
        pulse.update (st);
        const auto t2 = pulse.anchorMs();
        pulse.stepAt (t2);
        const auto early = pulse.stepAt (t2 + 120.0);  // 들리는 위치 -0.06박 (지연 없으면 0.14박)
        const auto onTime = pulse.stepAt (t2 + 260.0); // 0.22박
        check (early == -1 && onTime == (int) haptics::Kind::heavy, "metronome pulse waits for the output latency");

        st = {};
        st.active = true;
        st.beat = 0.4;
        st.unit = 0.5;   // 6/8
        st.perBar = 3.0;
        pulse.update (st);
        const auto t3 = pulse.anchorMs();
        pulse.stepAt (t3);
        const auto eighth = pulse.stepAt (t3 + 60.0);  // 0.52 → 둘째 8분
        check (eighth == (int) haptics::Kind::click, "metronome pulse follows 6/8 eighths");
        st.active = false;
        pulse.update (st);
        check (pulse.stepAt (t3 + 2000.0) == -1, "no pulse when stopped");
    }

    //==========================================================================
    // 플러그인 추가: 파일·묶음·zip을 앱 안 Plugins 폴더로
    {
        const auto src = test::freshFolder ("import-src");
        const auto winBundle = src.getChildFile ("TestWin.vst3");
        winBundle.getChildFile ("Contents/x86_64-win").createDirectory();
        winBundle.getChildFile ("Contents/x86_64-win/TestWin.vst3").replaceWithText ("x");
        const auto linBundle = src.getChildFile ("TestLin.vst3");
        linBundle.getChildFile ("Contents/x86_64-linux").createDirectory();
        linBundle.getChildFile ("Contents/x86_64-linux/TestLin.so").replaceWithText ("x");
        const auto dll = src.getChildFile ("Old.dll");
        dll.replaceWithText ("x");
        const auto zipFile = src.getChildFile ("Zipped.zip");
        {
            juce::ZipFile::Builder zb;
            const auto inner = src.getChildFile ("ZipWin.vst3/Contents/x86_64-win/ZipWin.vst3");
            inner.getParentDirectory().createDirectory();
            inner.replaceWithText ("x");
            zb.addFile (inner, 0, "ZipWin.vst3/Contents/x86_64-win/ZipWin.vst3");
            juce::FileOutputStream out (zipFile);
            zb.writeToStream (out, nullptr);
        }

        const auto win = bridge::userPluginsFolder (true), nat = bridge::userPluginsFolder (false);
        check (plugin_import::importLocal (winBundle).ok && win.getChildFile ("TestWin.vst3/Contents/x86_64-win/TestWin.vst3").existsAsFile(),
               "import a Windows VST3 bundle into Plugins/Windows");
        check (plugin_import::importLocal (linBundle).ok && nat.getChildFile ("TestLin.vst3").isDirectory(), "import a native VST3 bundle into Plugins/Native");
        const auto dllResult = plugin_import::importLocal (dll);
        check (dllResult.ok && win.getChildFile ("Old.dll").existsAsFile() && dllResult.message.contains ("VST2"), "import a .dll and say VST2 goes through the bridge");
        check (plugin_import::importLocal (zipFile).ok && win.getChildFile ("ZipWin.vst3").isDirectory(), "import a zipped Windows VST3");
        check (! plugin_import::importLocal (src.getChildFile ("readme.txt")).ok, "other files are refused");
        check (plugin_import::installed().size() >= 4, "installed plugins are listed");
        bool runtimesScanIt = false;
        for (auto& r : bridge::findRuntimes())
            runtimesScanIt = runtimesScanIt || r.pluginFolders.contains (bridge::userPluginsFolder (r.windowsPaths));
        check (runtimesScanIt, "runtimes scan the imported plugins folder");
        for (auto* n : { "TestWin.vst3", "Old.dll", "ZipWin.vst3" })
            win.getChildFile (n).deleteRecursively();
        nat.getChildFile ("TestLin.vst3").deleteRecursively();
        src.deleteRecursively();
    }

    //==========================================================================
    // 설치 프로그램(.exe·.msi)에서 플러그인 꺼내기 (src/bridge/Installer.h)
    if constexpr (edition::windowsHere)
    {
        using installer::Kind;
        const auto fx = test::installerFixtures();
        const auto tmp = test::freshFolder ("installers");
        if (check (fx.getChildFile ("pd-fake-nsis-setup.exe").existsAsFile(), "installer test files are there"))
        {
            const auto nsis = fx.getChildFile ("pd-fake-nsis-setup.exe"), msi = fx.getChildFile ("pd-fake.msi"),
                       sfx = fx.getChildFile ("pd-fake-zipsfx.exe");
            // 만든 가짜 설치 프로그램 머리
            const auto fake = [&] (const char* name, const juce::String& marker)
            {
                auto f = tmp.getChildFile (name);
                juce::MemoryOutputStream m;
                m << "MZ";
                for (int i = 0; i < 4000; ++i)
                    m.writeByte (0);
                m << marker;
                f.replaceWithData (m.getData(), m.getDataSize());
                return f;
            };
            const auto inno = fake ("inno.exe", "Inno Setup Setup Data (6.2.2)"), burn = fake ("burn.exe", ".wixburn"),
                       shield = fake ("shield.exe", "InstallShield"), plainExe = fake ("tool.exe", "hello");
            tmp.getChildFile ("notes.exe").replaceWithText ("not a program");
            check (installer::detect (nsis) == Kind::nsis && installer::detect (msi) == Kind::msi && installer::detect (sfx) == Kind::zipSfx
                       && installer::detect (inno) == Kind::innoSetup && installer::detect (burn) == Kind::wixBurn
                       && installer::detect (shield) == Kind::installShield && installer::detect (plainExe) == Kind::otherExe
                       && installer::detect (tmp.getChildFile ("notes.exe")) == Kind::notInstaller,
                   "installer kinds are told apart (NSIS, MSI, zip SFX, Inno, WiX Burn, InstallShield, other)");
            const auto innoCmd = installer::silentCommands (Kind::innoSetup, "C:\\setup.exe");
            const auto nsisCmd = installer::silentCommands (Kind::nsis, "C:\\setup.exe");
            const auto msiCmd = installer::silentCommands (Kind::msi, "C:\\setup.msi");
            check (innoCmd.size() == 1 && innoCmd[0].contains ("/VERYSILENT") && nsisCmd[0].contains ("/S")
                       && msiCmd[0][0] == "msiexec" && msiCmd[0].contains ("/qn") && installer::silentCommands (Kind::otherExe, "x").size() >= 2,
                   "each installer kind gets its silent install arguments");

            // zip SFX: 실행하지 않고 푼다. 플러그인이 아닌 .dll은 빠진다.
            const auto sfxResult = installer::run (sfx, tmp.getChildFile ("out"), nullptr);
            check (sfxResult.ok && sfxResult.plugins.size() == 1 && sfxResult.plugins[0].getFileName() == "PDFakeSfxVst2.dll",
                   "a zip SFX installer is unpacked without running it (" + sfxResult.message + ")");
            check (! installer::run (nsis, tmp.getChildFile ("out"), nullptr).ok, "without a Windows runtime an NSIS installer says it needs one");
            const auto viaImport = plugin_import::importLocal (nsis);
            check (viaImport.ok && viaImport.installers.size() == 1, "the plug-in import page takes .exe installers");

           #if JUCE_LINUX
            // Wine이 있으면 진짜로 창 없이 설치하고 새 플러그인을 찾는다 (따로 둔 시험용 Wine 폴더에서)
            const auto oldPrefix = juce::SystemStats::getEnvironmentVariable ("WINEPREFIX", {});
            const auto prefix = juce::File ("~/.cache/pocketdaw-test-wine");
            ::setenv ("WINEPREFIX", prefix.getFullPathName().toRawUTF8(), 1);
            ::setenv ("WINEDEBUG", "-all", 1);
            if (auto runner = bridge::windowsProgramRunner())
            {
                const auto c = prefix.getChildFile ("drive_c");
                for (auto* p : { "Program Files/VSTPlugins/PocketDAW Fake", "Program Files/VSTPlugins/PocketDAW Fake MSI", "Program Files/Common Files/VST3/PDFake.vst3" })
                    c.getChildFile (p).deleteRecursively();
                const auto t0 = juce::Time::getMillisecondCounter();
                const auto nr = installer::run (nsis, tmp.getChildFile ("out"), &*runner);
                juce::StringArray names;
                for (auto& p : nr.plugins)
                    names.add (p.getFileName());
                names.sort (true);
                check (nr.ok && names.joinIntoString (",") == "PDFake.vst3,PDFakeVst2.dll",
                       "an NSIS installer runs silently in Wine and its new VST2 and VST3 are found (" + names.joinIntoString (",") + ", "
                           + juce::String ((juce::Time::getMillisecondCounter() - t0) / 1000.0, 1) + " s)");
                if (! nr.ok)
                    for (auto& l : nr.log)
                        std::cout << "       " << l << std::endl;

                const auto mr = plugin_import::runInstaller (msi);
                check (mr.ok && mr.plugins.size() == 1 && mr.plugins[0].getFileName() == "PDFakeMsiVst2.dll",
                       "an MSI installs silently in Wine (" + mr.message + ")");
                const auto remembered = bridge::rememberedPluginLocations();
                bool scanned = false;
                for (auto& r : bridge::findRuntimes())
                    scanned = scanned || (r.windowsPaths && ! mr.plugins.isEmpty() && r.pluginFolders.contains (mr.plugins[0]));
                check (! mr.plugins.isEmpty() && remembered.contains (mr.plugins[0]) && scanned,
                       "plug-ins installed in Wine are remembered and scanned where they are");
                check (plugin_import::installed().contains (mr.plugins[0]) && ! plugin_import::isAppCopy (mr.plugins[0]),
                       "installed plug-ins are listed (and only taken off the list, not deleted)");
                for (auto& p : mr.plugins)
                    bridge::forgetPluginLocation (p);
                check (! bridge::rememberedPluginLocations().contains (mr.plugins.isEmpty() ? juce::File() : mr.plugins[0]), "an installed plug-in can be taken off the list");
            }
            else
                std::cout << "       (Wine이 없어 실제 설치 시험은 건너뜀)" << std::endl;
            if (oldPrefix.isNotEmpty())
                ::setenv ("WINEPREFIX", oldPrefix.toRawUTF8(), 1);
            else
                ::unsetenv ("WINEPREFIX");
           #endif
        }
        tmp.deleteRecursively();
    }

    //==========================================================================
    // 자체 업데이트 (Updater.h): 버전 비교와 latest.json 읽기
    {
        using namespace updater;
        check (compareVersions ("0.14.0", "0.13.9") > 0 && compareVersions ("0.13.0", "0.13.0") == 0 && compareVersions ("1.2", "1.10") < 0
                   && compareVersions ("0.14.0-beta", "0.14.0") == 0,
               "versions compare by number (0.14.0 > 0.13.9, 1.2 < 1.10)");
        check (versionCodeFor ("0.14.2") == 1402 && versionCodeFor (appVersion) == versionCodeFor (juce::String (appVersion)), "version code is major·10000 + minor·100 + patch");
        juce::String error;
        const auto ok = parse (juce::String::fromUTF8 (R"({"version":"9.0.0","versionCode":90000,"apk":"https://example.org/a.apk","size":123,"notes":"새 기능"})"), error);
        check (ok && ok->version == "9.0.0" && ok->size == 123 && ok->notes == juce::String::fromUTF8 ("새 기능") && isNewer (*ok),
               "latest.json is read and a higher version is an update");
        Info same;
        same.version = appVersion;
        check (! isNewer (same), "the same version is not an update");
        check (! parse (R"({"version":"1.0.0","apk":"http://insecure/a.apk"})", error) && ! parse ("not json", error),
               "update info without an https APK is refused");
    }

    //==========================================================================
    // 모바일 SoC 맞춤 (DeviceTuning.h)
    {
        check (tuning::pickSampleRate ({ 44100.0, 48000.0 }, 44100.0) == 48000.0, "48 kHz (Android native) is preferred");
        check (tuning::pickSampleRate ({ 44100.0 }, 44100.0) == 44100.0, "keeps current rate when 48 kHz is missing");
        check (tuning::pickBufferSize ({ 192, 384, 576, 768, 1920 }, 48000.0) == 576, "buffer: smallest burst multiple >= 10 ms");
        check (tuning::pickBufferSize ({ 960, 1920 }, 48000.0) == 960, "buffer: big bursts still pick the smallest");
        using tuning::DeviceClass;
        check (tuning::classify (12000, 4320000, 6) == DeviceClass::recommended     // 스냅드래곤 8 Elite급
                   && tuning::classify (8000, 2850000, 4) == DeviceClass::capable  // 한두 세대 전 플래그십
                   && tuning::classify (4000, 2000000, 2) == DeviceClass::low      // 보급형
                   && tuning::classify (8000, 2400000, 4, 4.8) == DeviceClass::low  // 클럭은 높아도 옛 코어 (스냅드래곤 680, A73)
                   && tuning::classify (8000, 2200000, 2, 6.6) == DeviceClass::capable // 헬리오 G99 (A76)
                   && tuning::classify (0, 0, 0) == DeviceClass::recommended       // 모르면 막지 않는다 (데스크톱)
                   && tuning::adviceFor (DeviceClass::low).size() > tuning::adviceFor (DeviceClass::capable).size()
                   && tuning::adviceFor (DeviceClass::recommended).isEmpty()
                   && tuning::bufferTargetMs (DeviceClass::low) > tuning::bufferTargetMs (DeviceClass::recommended)
                   // 삼성 태블릿: 갤럭시 탭 S10 (디멘시티 9300+, 큰 코어만 8개) · S9 FE (엑시노스 1380)
                   && tuning::classify (12000, 3400000, 8) == DeviceClass::recommended
                   && tuning::classify (8000, 2400000, 4) == DeviceClass::capable,
               "device classes: Snapdragon 8 Elite class is recommended, budget phones get bigger buffers and advice");
        check (systeminfo::chipFamily ("MediaTek MT6989") == "Dimensity" && systeminfo::chipFamily ("Qualcomm SM8750") == "Snapdragon"
                   && systeminfo::chipFamily ("Samsung s5e9945") == "Exynos",
               "chip families are recognised");
    }

    {
        Session session (folder, true); // 폴더가 비어 있으므로 데모 프로젝트로 시작
        auto& edit = session.edit();

        //======================================================================
        // 데모 프로젝트
        const auto tracks = session.tracks();
        check (tracks.size() == 4, "demo has 4 tracks");

        int expectedNotes[] = { 32, 48, 12, 14 };
        for (int i = 0; i < juce::jmin (4, tracks.size()); ++i)
        {
            auto* clip = dynamic_cast<te::MidiClip*> (tracks[i]->getClips().getFirst());
            check (clip != nullptr && clip->getSequence().getNumNotes() == expectedNotes[i],
                   tracks[i]->getName() + " clip has " + juce::String (expectedNotes[i]) + " notes");
            check (session.sound (*tracks[i]).isNotEmpty(), tracks[i]->getName() + " plays a stock sound (" + session.sound (*tracks[i]) + ")");
        }

        check (session.currentFile().existsAsFile(), "new project is saved immediately");
        check (! session.hasUnsavedChanges(), "no unsaved changes after creating project");
        check (session.selectedClip() != nullptr, "a clip is selected at start");

        //======================================================================
        // 렌더링
        double sr = 44100.0;
        auto audio = test::renderToBuffer (session, sr);
        const auto expectedSeconds = (session.songLengthBeats() + 4.0) * 60.0 / session.bpm();
        const auto seconds = audio.getNumSamples() / sr;
        check (std::abs (seconds - expectedSeconds) < 0.05, "song renders with expected length ("
                                                            + juce::String (seconds, 2) + " s)");
        const auto peak = audio.getNumSamples() > 0 ? audio.getMagnitude (0, audio.getNumSamples()) : 0.0f;
        check (peak > 0.05f && peak < 1.0f, "mix is audible and not clipping (peak " + juce::String (peak, 3) + ")");

        const auto beatSamples = (int) (sr * 60.0 / session.bpm());
        int audible = 0;
        for (int i = 0; i < 32; ++i)
            audible += test::rms (audio, i * beatSamples / 2, beatSamples / 4) > 0.003f ? 1 : 0;
        check (audible == 32, "every eighth note of the 4 bars has sound (" + juce::String (audible) + "/32)");

        //======================================================================
        // 내보내기 형식·노멀라이즈·스템
        {
            const auto dir = test::freshFolder ("export");
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const auto readInfo = [&] (const juce::File& f, double& rate, int& bits, float& peak)
            {
                std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
                if (reader == nullptr)
                    return false;
                rate = reader->sampleRate;
                bits = (int) reader->bitsPerSample;
                juce::AudioBuffer<float> b ((int) reader->numChannels, (int) reader->lengthInSamples);
                reader->read (&b, 0, b.getNumSamples(), 0, true, true);
                peak = b.getMagnitude (0, b.getNumSamples());
                return b.getNumSamples() > 0;
            };

            Session::ExportOptions o;
            o.format = Session::ExportOptions::Format::flac;
            o.bitDepth = 16;
            o.sampleRate = 48000.0;
            o.loopOnly = false;
            o.normalise = true;
            double rate = 0; int bits = 0; float peak = 0;
            const auto flac = dir.getChildFile ("mix.flac");
            const auto flacOk = session.exportAudio (flac, o) && readInfo (flac, rate, bits, peak);
            check (flacOk && rate == 48000.0 && bits == 16
                       && std::abs (peak - juce::Decibels::decibelsToGain (-0.3f)) < 0.02f,
                   "FLAC 16-bit 48k export normalised to -0.3 dB (" + juce::String (rate) + " Hz, " + juce::String (bits) + " bit, peak " + juce::String (peak, 3) + ")");

            o.format = Session::ExportOptions::Format::ogg;
            o.normalise = false;
            const auto ogg = dir.getChildFile ("mix.ogg");
            check (session.exportAudio (ogg, o) && readInfo (ogg, rate, bits, peak) && peak > 0.01f, "OGG export plays back");

            o.format = Session::ExportOptions::Format::wav;
            o.bitDepth = 24;
            o.sampleRate = 0;
            const auto stems = session.exportStems (dir.getChildFile ("stems"), o);
            int audible = 0;
            for (auto& f : stems)
                if (readInfo (f, rate, bits, peak) && peak > 0.001f)
                    ++audible;
            check (stems.size() == session.tracks().size() && audible >= 3 && stems[0].getFileName().startsWith ("01 "),
                   "stems: one numbered file per track (" + juce::String (stems.size()) + " files, " + juce::String (audible) + " audible)");

            // 다른 DAW로: DAWproject zip (project.xml + metadata.xml) / Reaper zip (.rpp)
            {
                const auto dawFile = dir.getChildFile ("song.dawproject");
                {
                    juce::FileOutputStream fo (dawFile);
                    check (fo.openedOk() && session.exportDawProject (fo), "DAWproject export writes a file");
                }
                juce::ZipFile zip (dawFile);
                std::unique_ptr<juce::XmlElement> xml;
                if (auto* e = zip.getEntry ("project.xml"))
                    if (std::unique_ptr<juce::InputStream> in { zip.createStreamForEntry (*e) })
                        xml = juce::parseXML (in->readEntireStreamAsString());
                int tracksFound = 0, notesFound = 0, expectedNotes = 0;
                if (xml != nullptr)
                {
                    if (auto* st = xml->getChildByName ("Structure"))
                        for (auto* t : st->getChildWithTagNameIterator ("Track"))
                            tracksFound += t->getChildByName ("Channel") != nullptr && t->getChildByName ("Channel")->getStringAttribute ("role") == "regular" ? 1 : 0;
                    std::function<void (juce::XmlElement&)> countNotes = [&] (juce::XmlElement& x)
                    {
                        for (auto* c : x.getChildIterator())
                        {
                            if (c->hasTagName ("Note"))
                                ++notesFound;
                            countNotes (*c);
                        }
                    };
                    countNotes (*xml);
                }
                for (auto* t : session.tracks())
                    for (auto* c : t->getClips())
                        if (auto* m = dynamic_cast<te::MidiClip*> (c))
                            for (auto* n : m->getSequence().getNotes())
                                expectedNotes += n->getStartBeat().inBeats() < session.clipLengthBeats (*m) ? 1 : 0;
                check (xml != nullptr && xml->hasTagName ("Project") && zip.getEntry ("metadata.xml") != nullptr
                           && tracksFound == session.tracks().size() && notesFound == expectedNotes
                           && xml->getChildByName ("Transport")->getChildByName ("TimeSignature")->getIntAttribute ("numerator") == session.timeSigNumerator(),
                       "DAWproject has every track and note (" + juce::String (tracksFound) + " tracks, " + juce::String (notesFound) + "/" + juce::String (expectedNotes) + " notes)");

                const auto rppFile = dir.getChildFile ("song-reaper.zip");
                {
                    juce::FileOutputStream fo (rppFile);
                    check (fo.openedOk() && session.exportReaperProject (fo), "Reaper export writes a file");
                }
                juce::ZipFile rz (rppFile);
                juce::String rpp;
                for (int i = 0; i < rz.getNumEntries(); ++i)
                    if (rz.getEntry (i)->filename.endsWith (".rpp"))
                        if (std::unique_ptr<juce::InputStream> in { rz.createStreamForEntry (i) })
                            rpp = in->readEntireStreamAsString();
                const auto trackCount = juce::StringArray::fromLines (rpp).joinIntoString ("\n").indexOf ("<TRACK") >= 0
                                            ? rpp.length() - rpp.replace ("<TRACK", "").length() : 0;
                check (rpp.startsWith ("<REAPER_PROJECT") && trackCount / 6 == session.tracks().size() && rpp.contains ("<SOURCE MIDI")
                           && rpp.contains ("TEMPO " + juce::String ((int) session.bpm())),
                       "Reaper project has every track with MIDI items (" + juce::String (trackCount / 6) + ")");

                // 검증용으로 남기기 (xmllint로 Project.xsd 대조)
                if (auto keep = juce::SystemStats::getEnvironmentVariable ("PD_KEEP_EXCHANGE", {}); keep.isNotEmpty())
                {
                    dawFile.copyFileTo (juce::File (keep).getChildFile ("song.dawproject"));
                    rppFile.copyFileTo (juce::File (keep).getChildFile ("song-reaper.zip"));
                }
            }
            dir.deleteRecursively();
        }

        //======================================================================
        // 샘플 라이브러리: 이름 읽기 · 가져오기(파일·zip) · 거르기 · 트랙에 넣기(템포 맞춤) · 미리듣기 늘이기
        {
            using namespace samples;
            check (bpmFromName ("Bass Loop 128 BPM Fm") == 128.0 && bpmFromName ("vox_chop_90_C#min") == 90.0
                       && bpmFromName ("Kick_Hard_01") == 0.0 && bpmFromName ("drum_loop_100bpm") == 100.0,
                   "sample names: BPM is read and numbering is ignored");
            check (keyFromName ("Bass Loop 128 BPM Fm") == "Fm" && keyFromName ("vox_chop_90_C#min") == "C#m"
                       && keyFromName ("Pad_Ebmaj_01") == "Eb" && keyFromName ("Kick_Hard_01").isEmpty() && keyFromName ("Bass_A_minor") == "Am",
                   "sample names: key is read (" + keyFromName ("Pad_Ebmaj_01") + ", " + keyFromName ("Bass_A_minor") + ")");
            check (categoryFromName ("Kick_Hard_01") == Category::drums && categoryFromName ("808 Glide") == Category::bass
                       && categoryFromName ("vox_chop") == Category::vocal && categoryFromName ("Riser 8 bar") == Category::fx
                       && categoryFromName ("Piano Chords 90") == Category::melodic,
                   "sample names: category is guessed");

            const auto src = test::freshFolder ("sample-src");
            test::writeSineWav (src.getChildFile ("Kick_Hard_01.wav"), 0.3, 60.0);
            test::writeSineWav (src.getChildFile ("Chord Loop 120 BPM Am.wav"), 4.0, 220.0); // 120 BPM 8박
            const auto packDir = src.getChildFile ("pack");
            packDir.getChildFile ("Drums").createDirectory();
            test::writeSineWav (packDir.getChildFile ("Drums/Snare 01.wav"), 0.2);
            test::writeSineWav (packDir.getChildFile ("Bass 808 Long.wav"), 1.0, 55.0);
            const auto zipFile = src.getChildFile ("Pocket Pack.zip");
            {
                juce::ZipFile::Builder zb;
                zb.addFile (packDir.getChildFile ("Drums/Snare 01.wav"), 0, "Drums/Snare 01.wav");
                zb.addFile (packDir.getChildFile ("Bass 808 Long.wav"), 0, "Bass 808 Long.wav");
                juce::FileOutputStream out (zipFile);
                zb.writeToStream (out, nullptr);
            }
            const auto lib = session.samplesFolder();
            lib.deleteRecursively();
            const auto n = importInto (lib, src.getChildFile ("Kick_Hard_01.wav")) + importInto (lib, src.getChildFile ("Chord Loop 120 BPM Am.wav"))
                           + importInto (lib, zipFile);
            const auto all = scan (lib);
            check (n == 4 && all.size() == 4 && lib.getChildFile ("Pocket Pack/Drums/Snare 01.wav").existsAsFile(),
                   "samples import from files and a zip pack (" + juce::String (n) + " imported, " + juce::String ((int) all.size()) + " listed)");
            check (filter (all, Category::drums, {}).size() == 2 && filter (all, Category::all, "am chord").size() == 1
                       && filter (all, Category::bass, "pocket").size() == 1,
                   "samples filter by category and search words");

            const auto loopInfo = filter (all, Category::all, "chord")[0];
            check (loopInfo.isLoop && std::abs (loopInfo.seconds - 4.0) < 0.01, "loop length is read (" + juce::String (loopInfo.seconds, 2) + " s)");
            const auto oldBpm = session.bpm();
            session.setBpm (100.0);
            auto* clip = session.addSample (loopInfo.file, 4.0, loopInfo.bpm, true);
            if (check (clip != nullptr, "sample goes onto an audio track (" + session.lastImportError() + ")"))
            {
                // 8박 루프를 100 BPM에 맞추면 8박 = 4.8초
                const auto len = session.clipLengthBeats (*clip);
                check (std::abs (session.clipStartBeat (*clip) - 4.0) < 1.0e-3 && std::abs (len - 8.0) < 0.05 && clip->getAutoTempo(),
                       "tempo-matched loop keeps its 8 beats at 100 BPM (" + juce::String (len, 3) + " beats)");
                session.undoManager().undo();
            }
            const auto countClips = [&]
            {
                int n = 0;
                for (auto* t : te::getAudioTracks (session.edit()))
                    n += t->getClips().size();
                return n;
            };
            const auto clipsBefore = countClips();
            auto* plain = session.addSample (loopInfo.file, 0.0, loopInfo.bpm, false);
            if (check (plain != nullptr, "sample goes in without tempo matching"))
            {
                // 되돌리기에 템포 변경이 같이 묶일 수 있어 지금 템포로 잰다
                check (std::abs (session.clipLengthBeats (*plain) - 4.0 * session.bpm() / 60.0) < 0.05,
                       "unmatched sample keeps its seconds (" + juce::String (session.clipLengthBeats (*plain), 3) + " beats at "
                           + juce::String (session.bpm(), 1) + " BPM, auto " + juce::String ((int) plain->getAutoTempo())
                           + ", " + juce::String (plain->getPosition().getLength().inSeconds(), 3) + " s)");
                session.undoManager().undo();
                check (countClips() == clipsBefore, "one undo takes the sample out again");
            }
            session.setBpm (oldBpm);

            juce::AudioBuffer<float> one (2, 44100);
            for (int i = 0; i < one.getNumSamples(); ++i)
                one.setSample (0, i, std::sin ((float) i * 0.05f)), one.setSample (1, i, one.getSample (0, i));
            const auto slow = SamplePreview::stretch (one, 44100.0, 1.5f);
            check (std::abs (slow.getNumSamples() - 66150) < 200 && slow.getMagnitude (0, 0, slow.getNumSamples()) > 0.3f,
                   "preview stretch makes 1 s into 1.5 s (" + juce::String (slow.getNumSamples()) + " samples)");
            src.deleteRecursively();
            lib.deleteRecursively();
        }

        //======================================================================
        // 뮤트 / 솔로
        for (auto* t : tracks)
            session.setMute (*t, true);
        audio = test::renderToBuffer (session, sr);
        check (audio.getNumSamples() > 0 && audio.getMagnitude (0, audio.getNumSamples()) < 1.0e-4f, "muting all tracks gives silence");
        for (auto* t : tracks)
            session.setMute (*t, false);

        session.setSolo (*tracks[1], true);
        const auto soloKeys = test::renderToBuffer (session, sr);
        session.setSolo (*tracks[1], false);
        session.setSolo (*tracks[0], true);
        const auto soloBass = test::renderToBuffer (session, sr);
        session.setSolo (*tracks[0], false);
        check (test::rms (soloKeys) > 0.001f && test::rms (soloBass) > 0.001f, "soloed tracks are audible on their own");
        check (std::abs (test::rms (soloKeys) - test::rms (soloBass)) > 1.0e-4f, "solo actually changes the mix");

        // 리버브 센드: 처음 보낼 때 숨은 버스 트랙(리턴 + 홀 리버브, 잔향만)이 생기고, 보낸 만큼 잔향이 더해진다
        {
            auto& t = *tracks[0];
            const auto visibleBefore = session.tracks().size();
            session.setSolo (t, true);
            const auto dry = test::renderToBuffer (session, sr);
            check (session.reverbBus() == nullptr && session.reverbSend (t) == 0.0f, "no reverb bus until something is sent");
            session.setReverbSend (t, 0.0f, true);
            check (session.reverbBus() == nullptr, "setting a send to zero does not create the bus");

            session.setReverbSend (t, 0.8f, true);
            check (session.reverbBus() != nullptr && session.reverbBusPlugin() != nullptr, "the first send creates the reverb bus with a reverb on it");
            check (session.tracks().size() == visibleBefore && ! session.tracks().contains (session.reverbBus()), "the bus is not listed as a user track");
            check (std::abs (session.reverbSend (t) - 0.8f) < 0.02f, "send amount reads back (" + juce::String (session.reverbSend (t), 3) + ")");
            check (session.effectsOf (t).isEmpty() || ! session.effectsOf (t).contains (session.reverbBusPlugin()), "the send does not show up as an effect on the track");

            const auto wet = test::renderToBuffer (session, sr);
            // 마지막 노트가 끝난 뒤의 꼬리: 원음은 조용하고, 센드를 올리면 잔향이 남는다 (솔로 중에도 버스는 들린다)
            const auto beat = (int) (sr * 60.0 / session.bpm());
            const auto tailStart = juce::jmin (wet.getNumSamples() - beat, juce::roundToInt (session.clipStartBeat (*t.getClips().getLast()) * beat
                                                                                              + session.clipLengthBeats (*t.getClips().getLast()) * beat + beat / 2));
            const auto dryTail = test::rms (dry, tailStart, beat), wetTail = test::rms (wet, tailStart, beat);
            check (wetTail > dryTail * 3.0f + 1.0e-4f, "the reverb tail rings on after the notes while the track is soloed ("
                       + juce::String (dryTail, 5) + " dry vs " + juce::String (wetTail, 5) + " with send)");

            session.setReverbReturnDb (-60.0f, true);
            const auto returned = test::renderToBuffer (session, sr);
            check (test::rms (returned, tailStart, beat) < wetTail * 0.2f, "pulling the return down removes the reverb");
            session.setReverbReturnDb (0.0f, true);

            // 두 번째 버스: 딜레이. 리버브와 따로 보내고, 꼬리에 반복음이 남는다
            {
                using B = Session::Bus;
                session.setReverbSend (t, 0.0f, true);
                check (session.bus (B::delay) == nullptr && session.busSend (t, B::delay) == 0.0f, "no delay bus until something is sent to it");
                session.setBusSend (t, B::delay, 0.7f, true);
                check (session.bus (B::delay) != nullptr && session.bus (B::delay) != session.reverbBus() && session.busPlugin (B::delay) != nullptr
                           && session.tracks().size() == visibleBefore,
                       "the delay send creates its own hidden bus");
                check (std::abs (session.busSend (t, B::delay) - 0.7f) < 0.02f && session.reverbSend (t) == 0.0f, "the two sends are independent");
                const auto echoed = test::renderToBuffer (session, sr);
                check (test::rms (echoed, tailStart, beat) > dryTail * 3.0f + 1.0e-4f, "delay repeats ring on after the notes ("
                           + juce::String (test::rms (echoed, tailStart, beat), 5) + ")");
                session.setBusSend (t, B::delay, 0.0f, true);
                session.setReverbSend (t, 0.8f, true);
            }
            session.setReverbSend (t, 0.0f, true);
            const auto off = test::renderToBuffer (session, sr);
            check (test::rms (off, tailStart, beat) < wetTail * 0.2f && session.reverbSend (t) == 0.0f, "send back at zero is dry again");
            session.setSolo (t, false);
        }

       #if JUCE_MODAL_LOOPS_PERMITTED // 메시지 루프를 돌려야 해서 데스크톱에서만
        // 샘플러 트랙: 샘플 하나를 건반으로 연주한다 (C3 = 원래 높이, 한 옥타브 위는 두 배 빠르게)
        {
            const auto wavFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pd-sampler-test.wav");
            wavFile.deleteFile();
            {
                juce::WavAudioFormat fmt;
                std::unique_ptr<juce::OutputStream> out = wavFile.createOutputStream();
                auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
                juce::AudioBuffer<float> b (1, 44100);
                for (int i = 0; i < b.getNumSamples(); ++i)
                    b.setSample (0, i, 0.5f * std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) i / 44100.0f));
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            const auto before = session.tracks().size();
            auto* st = session.addSamplerTrack (wavFile);
            check (st != nullptr && session.instrumentOf (*st) != nullptr && ! session.isAudioTrack (*st) && st->getName() == "pd-sampler-test",
                   "a sample becomes a sampler instrument track" + (st == nullptr ? " (" + session.lastImportError() + ")" : juce::String()));
            if (st != nullptr)
            {
                auto* clip = session.createClip (*st, 0.0, 8.0);
                clip->getSequence().addNote (60, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (1.0), 110, 0, nullptr);
                clip->getSequence().addNote (72, te::BeatPosition::fromBeats (4.0), te::BeatDuration::fromBeats (1.0), 110, 0, nullptr);
                session.setSolo (*st, true);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // 샘플러는 소리를 비동기로 읽어 들인다
                const auto audio = test::renderToBuffer (session, sr);
                const auto beat = (int) (sr * 60.0 / session.bpm());
                const auto crossings = [&] (int start)
                {
                    int count = 0;
                    for (int i = start + beat / 8; i < start + beat / 2 && i < audio.getNumSamples(); ++i)
                        count += (audio.getSample (0, i - 1) < 0.0f) != (audio.getSample (0, i) < 0.0f) ? 1 : 0;
                    return count;
                };
                const auto low = crossings (0), high = crossings (4 * beat);
                check (test::rms (audio, 0, beat / 2) > 0.02f && test::rms (audio, 4 * beat, beat / 2) > 0.02f, "the sampler plays the sample on both notes");
                check (low > 10 && std::abs ((double) high / low - 2.0) < 0.25, "an octave up plays at twice the pitch (" + juce::String (low) + " vs " + juce::String (high) + " zero crossings)");
                check (test::rms (audio, 3 * beat, beat * 3 / 4) < 0.005f, "and it is quiet once the one-shot has rung out");
                session.setSolo (*st, false);
                session.deleteTrack (*st);
            }
            check (session.tracks().size() == before && session.addSamplerTrack (juce::File ("/nonexistent.wav")) == nullptr && session.lastImportError().isNotEmpty(),
                   "a missing sample is refused with a reason");
            wavFile.deleteFile();
        }

       #endif

        // Pulse Drums: 샘플 없이 합성하는 드럼 킷. 패드 음(C1~)마다 서로 다른 소리가 난다.
        {
            auto* dt = session.addBuiltInTrack ("drums");
            check (dt != nullptr && session.instrumentOf (*dt) != nullptr, "Pulse Drums loads as a built-in instrument");
            if (dt != nullptr)
            {
                auto* clip = session.createClip (*dt, 0.0, 16.0);
                const int notes[] = { 36, 38, 42, 46, 39, 49 }; // 킥 스네어 햇 오픈햇 클랩 크래시
                for (int i = 0; i < 6; ++i)
                    clip->getSequence().addNote (notes[i], te::BeatPosition::fromBeats (i * 2.0), te::BeatDuration::fromBeats (0.25), 110, 0, nullptr);
                session.setSolo (*dt, true);
                const auto audio = test::renderToBuffer (session, sr);
                const auto beat = (int) (sr * 60.0 / session.bpm());
                std::vector<float> levels;
                bool finite = true;
                for (int i = 0; i < 6; ++i)
                    levels.push_back (test::rms (audio, i * 2 * beat, beat));
                for (int c = 0; c < audio.getNumChannels(); ++c)
                    for (int i = 0; i < audio.getNumSamples(); i += 97)
                        finite = finite && std::isfinite (audio.getSample (c, i));
                check (finite && audio.getMagnitude (0, audio.getNumSamples()) < 1.5f, "drum output is finite and not clipping wildly");
                check (std::all_of (levels.begin(), levels.end(), [] (float l) { return l > 0.003f; }),
                       "kick, snare, hats, clap and crash are all audible (kick " + juce::String (levels[0], 3) + ", hat " + juce::String (levels[2], 3) + ")");
                // 킥은 저음, 하이햇은 고음: 부호가 바뀌는 횟수로 본다
                const auto crossings = [&] (int start)
                {
                    int count = 0;
                    for (int i = start + 1; i < start + beat / 4 && i < audio.getNumSamples(); ++i)
                        count += (audio.getSample (0, i - 1) < 0.0f) != (audio.getSample (0, i) < 0.0f) ? 1 : 0;
                    return count;
                };
                check (crossings (4 * beat) > crossings (0) * 8, "the hi-hat is far brighter than the kick ("
                           + juce::String (crossings (0)) + " vs " + juce::String (crossings (4 * beat)) + " zero crossings)");
                session.setSolo (*dt, false);
                session.deleteTrack (*dt);
            }
        }

        // 오토메이션: 음량 곡선을 그리면 렌더에 그대로 반영된다 (앞은 크게, 뒤는 무음으로)
        {
            using AP = Session::AutoParam;
            auto& t = *tracks[0];
            session.setSolo (t, true);
            const auto flat = test::renderToBuffer (session, sr);
            const auto before = session.automationValueAt (t, AP::volume, 0.0);
            const auto i1 = session.addAutomationPoint (t, AP::volume, 4.0, before);
            check (session.automation (t, AP::volume).size() == 2 && i1 == 1, "the first automation point also anchors the start at the current value");
            const auto i2 = session.addAutomationPoint (t, AP::volume, 8.0, 0.0f);
            check (i2 == 2 && std::abs (session.automationValueAt (t, AP::volume, 6.0) - before * 0.5f) < 0.02f, "automation interpolates between points (" + juce::String (session.automationValueAt (t, AP::volume, 6.0), 3) + " vs " + juce::String (before * 0.5f, 3) + ")");
            const auto moved = session.moveAutomationPoint (t, AP::volume, 2, 2.0, 0.0f, true);
            check (moved == 2 && std::abs (session.automation (t, AP::volume)[2].beat - 4.0) < 1.0e-6, "a point cannot be dragged past its neighbour");
            session.moveAutomationPoint (t, AP::volume, 2, 8.0, 0.0f, true);

            const auto shaped = test::renderToBuffer (session, sr);
            const auto beat = (int) (sr * 60.0 / session.bpm());
            const auto head = test::rms (shaped, 0, beat * 4), headFlat = test::rms (flat, 0, beat * 4);
            const auto tail = test::rms (shaped, beat * 9, beat * 4), tailFlat = test::rms (flat, beat * 9, beat * 4);
            check (std::abs (head - headFlat) < headFlat * 0.1f + 1.0e-5f, "before the ramp the level is unchanged");
            check (tailFlat > 1.0e-4f && tail < tailFlat * 0.05f, "after the ramp to zero the track is silent ("
                       + juce::String (tail, 5) + " vs " + juce::String (tailFlat, 5) + ")");
            check (session.automationText (t, AP::volume, 0.0f) == "-inf dB" && session.automationText (t, AP::pan, 0.5f) == "C",
                   "automation values read as dB and pan positions");

            session.removeAutomationPoint (t, AP::volume, 2);
            check (session.automation (t, AP::volume).size() == 2, "removing an automation point");
            session.undoManager().undo();
            check (session.automation (t, AP::volume).size() == 3, "undo brings the point back");
            session.clearAutomation (t, AP::volume);
            check (session.automation (t, AP::volume).empty(), "clearing automation");
            const auto restored = test::renderToBuffer (session, sr);
            check (std::abs (test::rms (restored, beat * 9, beat * 4) - tailFlat) < tailFlat * 0.1f + 1.0e-5f, "without automation the fader value applies again");
            session.setSolo (t, false);
        }

        //======================================================================
        // 프리셋마다 소리가 다르다
        {
            auto* t = session.addInstrumentTrack (InstrumentPreset::bass, "Preset test");
            auto* clip = session.createClip (*t, 0.0, 4.0);
            clip->getSequence().addNote (57, beatPos (0.0), beatLen (2.0), 100, 0, nullptr);
            session.setSolo (*t, true);
            session.setLoopRange (0.0, 4.0);

            juce::Array<float> levels;
            std::vector<juce::AudioBuffer<float>> renders;
            bool allAudible = true;
            for (int p = 0; p < numPresets; ++p)
            {
                session.applyPreset (*t, (InstrumentPreset) p);
                const auto b = test::renderToBuffer (session, sr, true);
                const auto level = test::rms (b, 0, (int) (sr * 0.8));
                levels.add (level);
                renders.push_back (b);
                allAudible = allAudible && level > 0.001f;
                check.note (presetName ((InstrumentPreset) p) + " rms " + juce::String (level, 4));
            }
            check (allAudible, "every preset makes sound");

            // 음량만 비교하면 우연히 비슷할 수 있어(CI에서 가끔 실패), 파형 차이로 본다
            const auto differ = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
            {
                const auto n = juce::jmin (a.getNumSamples(), b.getNumSamples());
                double sum = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    const auto d = a.getSample (0, i) - b.getSample (0, i);
                    sum += d * d;
                }
                return n > 0 && std::sqrt (sum / n) > 1.0e-3;
            };
            bool allDifferent = true;
            for (size_t i = 0; i < renders.size(); ++i)
                for (size_t j = i + 1; j < renders.size(); ++j)
                    allDifferent = allDifferent && differ (renders[i], renders[j]);
            check (allDifferent, "presets sound different from each other");

            session.deleteTrack (*t);
            check (session.tracks().size() == 4, "delete track");
            session.setLoopRange (0.0, 16.0);
        }

        //======================================================================
        // 내장 이펙트 (Tracktion + Airwindows): 전부 만들어지고, 소리가 나고, 터지지 않는지
        {
            auto* t = session.addInstrumentTrack (InstrumentPreset::keys, "FX test");
            auto* clip = session.createClip (*t, 0.0, 4.0);
            clip->getSequence().addNote (60, beatPos (0.0), beatLen (1.0), 100, 0, nullptr);
            session.setSolo (*t, true);
            session.setLoopRange (0.0, 4.0);

            int created = 0, audible = 0;
            juce::StringArray failed;
            for (const auto& e : builtInEffects())
            {
                auto* fx = session.addEffect (*t, e.type);
                if (fx == nullptr)
                {
                    failed.add (e.name);
                    continue;
                }

                ++created;
                const auto b = test::renderToBuffer (session, sr, true);
                const auto peak = b.getNumSamples() > 0 ? b.getMagnitude (0, b.getNumSamples()) : 0.0f;
                const auto finite = std::isfinite (peak);
                if (finite && peak > 0.0005f && peak < 4.0f)
                    ++audible;
                else
                    failed.add (juce::String (e.name) + " (peak " + juce::String (peak, 4) + ")");

                session.removePlugin (*fx);
            }

            check ((size_t) created == builtInEffects().size(), "all " + juce::String ((int) builtInEffects().size()) + " built-in effects load");
            check ((size_t) audible == builtInEffects().size(), "every effect passes sound without blowing up"
                                                                + (failed.isEmpty() ? juce::String() : ": " + failed.joinIntoString (", ")));

            auto* eq = session.addEffect (*t, "4bandEq");
            auto* verb = session.addEffect (*t, "airwindows_pocketverbs");
            if (! check (eq != nullptr && verb != nullptr && session.effectsOf (*t).size() == 2 && session.effectsOf (*t)[0] == eq,
                         "effects chain keeps insertion order"))
                return check.finish ("SELFTEST");
            session.movePlugin (*verb, -1);
            check (session.effectsOf (*t)[0] == verb, "move effect earlier in the chain");
            auto plugins = t->pluginList.getPlugins();
            check (plugins.getFirst()->isSynth() && dynamic_cast<te::VolumeAndPanPlugin*> (plugins[plugins.size() - 2].get()) != nullptr,
                   "effects sit between the instrument and the volume plug-in");
            session.setPluginEnabled (*verb, false);
            check (! verb->isEnabled(), "bypass an effect");

            session.deleteTrack (*t);
            session.setLoopRange (0.0, 16.0);
        }

        //======================================================================
        // 내장 오픈소스 신스 (Dexed, 공개판에만): 트랙 만들기, 소리, 프로그램, 악기 바꾸기 + 되돌리기
        // 아래에서 '다른 내장 악기로 바꾸기' 에 쓰는 것
        const juce::String swapId = edition::gplParts ? "dexed" : "pulse-wave";
        const auto swapName = findBuiltIn (swapId)->name;
        {
            auto* t = edition::gplParts ? session.addBuiltInTrack ("dexed") : nullptr;
            auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
            if (edition::gplParts && check (inst != nullptr && builtInIdOf (*inst) == "dexed" && session.instrumentLabel (*t) == "Dexed",
                                            "Dexed track is created with the built-in plug-in"))
            {
                check (juce::Logger::getCurrentLogger() == nullptr, "Dexed does not take over the app's log");
                const auto programs = session.programNames (*inst);
                check (programs.size() == 32, "Dexed exposes its 32 cartridge programs (" + juce::String (programs.size()) + ")");
                check (inst->getAutomatableParameters().size() > 100, "Dexed parameters are visible to the engine ("
                                                                        + juce::String (inst->getAutomatableParameters().size()) + ")");

                auto* clip = session.createClip (*t, 0.0, 4.0);
                for (int i = 0; i < 4; ++i)
                    clip->getSequence().addNote (48 + i * 4, beatPos (i * 1.0), beatLen (0.8), 110, 0, nullptr);
                session.setSolo (*t, true);
                session.setLoopRange (0.0, 4.0);

                const auto a = test::renderToBuffer (session, sr, true);
                const auto peakA = a.getNumSamples() > 0 ? a.getMagnitude (0, a.getNumSamples()) : 0.0f;
                check (std::isfinite (peakA) && test::rms (a) > 0.002f && peakA < 1.5f,
                       "Dexed plays notes (rms " + juce::String (test::rms (a), 4) + ", peak " + juce::String (peakA, 3) + ")");

                session.setProgram (*inst, 5);
                check (session.currentProgram (*inst) == 5, "change Dexed program");
                const auto b = test::renderToBuffer (session, sr, true);
                check (test::rms (b) > 0.002f && test::colourDifference (a, b, sr) > 1.0f,
                       "another program sounds different (" + programs[5].trim() + ", by " + juce::String (test::colourDifference (a, b, sr), 1) + " dB)");

                if (auto* wrapped = dynamic_cast<WrappedProcessor*> (dynamic_cast<te::ExternalPlugin*> (inst)->getAudioPluginInstance()))
                {
                    auto editor = wrapped->createInnerEditor();
                    check (editor != nullptr && editor->getWidth() > 300 && editor->getHeight() > 200, "Dexed editor opens");
                    check (wrapped->createInnerEditor() == nullptr, "only one Dexed editor at a time");
                    editor.reset();
                    editor = wrapped->createInnerEditor();
                    check (editor != nullptr, "Dexed editor can be reopened after closing");
                }
                else
                {
                    check (false, "Dexed is hosted through the built-in wrapper");
                }

                session.deleteTrack (*t);
            }

            //==================================================================
            // Pulse Orchestra (sfizz) + 노트마다 주법
            {
                namespace orc = orchestra;
                const auto pump = []
                {
                   #if JUCE_MODAL_LOOPS_PERMITTED
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
                   #endif
                };
                // 파일 이름 읽기: VSCO 2 CE · VPO · NBO
                const auto parsed = [] (const char* n) { auto r = orc::parseSfzName (n); return r.skip ? juce::String ("skip") : r.stem + "|" + r.artId; };
                check (parsed ("ViolinEnsSusVib") == "ViolinEns|sustain-vib" && parsed ("ViolinEnsSusVib-Quiet") == "ViolinEns|sustain-vib+quiet"
                           && parsed ("CelloEnsPizz") == "CelloEns|pizzicato" && parsed ("TrumpetHarmonMuteSus") == "Trumpet|harmon-mute"
                           && parsed ("ViolinEns-KS") == "skip" && parsed ("Harp") == "Harp|default" && parsed ("TimpaniRolls") == "Timpani|roll",
                       "VSCO 2 CE file names give instrument + articulation (" + parsed ("ViolinEnsSusVib-Quiet") + ")");
                check (parsed ("1st-violins-SEC-staccato") == "1st-violins-SEC|staccato" && parsed ("oboe-SOLO-PERF") == "oboe-SOLO|perf"
                           && parsed ("trumpet-SEC-sustain-DXF") == "trumpet-SEC|sustain-dxf" && parsed ("1st-violins-SEC-KS-C2") == "skip"
                           && parsed ("cellos_pizzi") == "cellos|pizzicato" && parsed ("cellos_legsus") == "cellos|legato-sustain",
                       "VPO / NBO file names give instrument + articulation (" + parsed ("trumpet-SEC-sustain-DXF") + ")");
                check (orc::instrumentName ("ViolinEns") == juce::String::fromUTF8 ("바이올린 섹션") && orc::instrumentName ("SViolin") == juce::String::fromUTF8 ("바이올린 솔로")
                           && orc::instrumentName ("FHorn") == juce::String::fromUTF8 ("호른") && orc::instrumentName ("1st-violins-SEC") == juce::String::fromUTF8 ("1st 바이올린 섹션"),
                       "instrument names read in Korean (" + orc::instrumentName ("1st-violins-SEC") + ")");
                bool noticesOk = orc::knownPacks().size() >= 3 && orc::engineNotice().contains ("BSD");
                for (auto& pack : orc::knownPacks())
                    noticesOk = noticesOk && pack.notice.isNotEmpty() && pack.licence.isNotEmpty();
                check (noticesOk && orc::findPack ("vpo")->notice.contains ("Philharmonia") && orc::findPack ("vsco2ce")->notice.contains ("CC0")
                           && orc::findPack ("vpo")->downloadUrl.isEmpty(),
                       "every library has a licence notice, VPO is import-only");

                // 시험용 라이브러리: 같은 소리, 서스테인은 -24 dB · 피치카토는 0 dB → 주법이 바뀌면 크기가 달라진다
                const auto lib = test::freshFolder ("orchestra-lib");
                test::writeSineWav (lib.getChildFile ("tone.wav"), 1.5, 262.0);
                const auto sfz = [&] (const char* name, int volume)
                {
                    lib.getChildFile (name).replaceWithText ("<region> sample=tone.wav lokey=0 hikey=127 pitch_keycenter=60 ampeg_release=0.02 volume="
                                                             + juce::String (volume) + "\n");
                };
                sfz ("TestStrSus.sfz", -24);
                sfz ("TestStrPizz.sfz", 0);
                sfz ("TestStr-KS.sfz", 0);
                const auto scanned = orc::Library::scanFolder (lib, "user");
                const auto okScan = scanned.size() == 1 && scanned[0].articulations.size() == 2 && scanned[0].articulations[0].id == "sustain"
                                    && scanned[0].articulations[1].id == "pizzicato";
                check (okScan, "a folder of per-articulation SFZ files becomes one instrument (sustain, pizzicato; -KS skipped)");

                // 압축 풀기: 폴더 밖으로 나가는 이름은 건너뛴다
                {
                    const auto zipDir = test::freshFolder ("orchestra-zip");
                    juce::ZipFile::Builder b;
                    b.addEntry (new juce::MemoryInputStream (juce::String ("<region> sample=a.wav").toRawUTF8(), 20, true), 0, "Pack/A-sustain.sfz", {});
                    b.addEntry (new juce::MemoryInputStream (juce::String ("evil").toRawUTF8(), 4, true), 0, "../evil.txt", {});
                    {
                        juce::FileOutputStream out (zipDir.getChildFile ("p.zip"));
                        b.writeToStream (out, nullptr);
                    }
                    juce::String err;
                    const auto ok = orc::Installer::extract (zipDir.getChildFile ("p.zip"), zipDir.getChildFile ("out"), nullptr, err);
                    check (ok && zipDir.getChildFile ("out/Pack/A-sustain.sfz").existsAsFile() && ! zipDir.getChildFile ("evil.txt").exists(),
                           "library zips are extracted inside the pack folder only");
                }

                auto* t = session.addBuiltInTrack ("orchestra");
                auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
                auto* wrapped = inst != nullptr ? dynamic_cast<WrappedProcessor*> (dynamic_cast<te::ExternalPlugin*> (inst)->getAudioPluginInstance()) : nullptr;
                auto* orch = wrapped != nullptr ? dynamic_cast<orc::OrchestraProcessor*> (&wrapped->inner()) : nullptr;
                if (check (orch != nullptr && okScan && articulations::sourceFor (session, *t) == orch, "Pulse Orchestra track exposes articulations")
                    && orch != nullptr && okScan)
                {
                    orch->loadInstrumentDirect (scanned[0]);
                    check (orch->waitUntilLoaded (20000) && orch->articulationNames().size() == 2 && orch->lastError().isEmpty(),
                           "the test instrument loads both articulations (" + orch->articulationNames().joinIntoString (", ") + ")");

                    auto* clip = session.createClip (*t, 0.0, 4.0);
                    auto& seq = clip->getSequence();
                    auto* quiet = seq.addNote (60, beatPos (0.0), beatLen (1.0), 100, 0, nullptr);
                    auto* loud = seq.addNote (60, beatPos (2.0), beatLen (1.0), 100, 0, nullptr);
                    articulations::set (*quiet, 1, nullptr); // 서스테인
                    articulations::set (*loud, 2, nullptr);  // 피치카토
                    pump();

                    const auto generated = [&]
                    {
                        juce::Array<double> beats;
                        for (auto* c : seq.getControllerEvents())
                            if (c->getType() == te::MidiControllerEvent::aftertouchType && (bool) c->state.getProperty (articulations::generatedProperty, false))
                                beats.add (c->getBeatPosition().inBeats());
                        return beats;
                    };
                    for (int i = 0; i < 100 && generated().size() < 2; ++i) // 메시지로 한 박자 늦게 만든다: 느린 기계에서는 더 늦다
                        test::pumpMessages (20);
                    const auto g1 = generated();
                    check (g1.size() == 2 && g1.contains (0.0) && g1.contains (2.0), "each note with an articulation gets a hidden poly aftertouch at its start");

                    session.setSolo (*t, true);
                    session.setLoopRange (0.0, 4.0);
                    double osr = 44100.0;
                    const auto a = test::renderToBuffer (session, osr, true);
                    const auto beat = (int) (osr * 0.5); // 120 BPM
                    const auto first = test::rms (a, beat / 8, beat / 2), third = test::rms (a, 2 * beat + beat / 8, beat / 2);
                    check (first > 0.0005f && third > first * 6.0f,
                           "notes play their own articulation (sustain " + juce::String (first, 4) + " vs pizzicato " + juce::String (third, 4) + ")");

                    // 노트를 옮기면 숨은 이벤트도 따라간다
                    loud->setStartAndLength (beatPos (3.0), beatLen (0.5), nullptr);
                    for (int i = 0; i < 100 && ! generated().contains (3.0); ++i)
                        test::pumpMessages (20);
                    const auto g2 = generated();
                    check (g2.size() == 2 && g2.contains (3.0) && ! g2.contains (2.0), "moving a note moves its articulation event");

                    // 번호 없는 노트는 악기의 현재 주법을 쓴다
                    articulations::set (*quiet, 0, nullptr);
                    orch->setCurrentArticulation (1);
                    pump();
                    const auto b = test::renderToBuffer (session, osr, true);
                    check (test::rms (b, beat / 8, beat / 2) > first * 6.0f && generated().size() == 1,
                           "a note without an articulation follows the current articulation");

                    // 상태 저장: 악기 열쇠와 현재 주법
                    juce::MemoryBlock state;
                    orch->getStateInformation (state);
                    const auto saved = juce::ValueTree::readFromData (state.getData(), state.getSize());
                    check (saved.getProperty ("instrument").toString() == scanned[0].key && (int) saved.getProperty ("articulation") == 1,
                           "Pulse Orchestra saves its instrument and current articulation");

                    {
                        auto editor = wrapped->createInnerEditor();
                        auto* oe = dynamic_cast<orc::OrchestraEditor*> (editor.get());
                        if (check (oe != nullptr && oe->getWidth() >= 360, "Pulse Orchestra editor opens"))
                        {
                            oe->showNotice ("vpo");
                            check (oe->isShowingNotice(), "the editor shows a library's licence notice");
                        }
                    }
                }
                if (t != nullptr)
                    session.deleteTrack (*t);
                session.setLoopRange (0.0, 16.0);
            }

            {
                const auto before = session.tracks().size();
                session.addBuiltInTrack (swapId);
                session.undoManager().undo();
                check (session.tracks().size() == before, "undo removes a new " + swapName + " track in one step");
            }

            auto* keys = session.addInstrumentTrack (InstrumentPreset::keys, "Swap test");
            check (session.setBuiltInInstrument (*keys, swapId) && session.synthOf (*keys) == nullptr
                       && session.instrumentLabel (*keys) == swapName && ! session.presetOf (*keys).has_value(),
                   "swap a 4OSC track to " + swapName);
            session.undoManager().undo();
            int synths = 0;
            for (auto* p : keys->pluginList.getPlugins())
                synths += p->isSynth() ? 1 : 0;
            check (session.synthOf (*keys) != nullptr && synths == 1 && session.presetOf (*keys) == InstrumentPreset::keys,
                   "undo brings the 4OSC preset back");
            session.undoManager().redo();
            session.applyPreset (*keys, InstrumentPreset::bass);
            synths = 0;
            for (auto* p : keys->pluginList.getPlugins())
                synths += p->isSynth() ? 1 : 0;
            check (session.synthOf (*keys) != nullptr && synths == 1, "choosing a 4OSC preset replaces " + swapName);
            check (! session.setBuiltInInstrument (*keys, "nope"), "unknown built-in id is refused");
            session.deleteTrack (*keys);
            session.setLoopRange (0.0, 16.0);
            session.undoManager().clearUndoHistory(); // 아래 '전부 되돌리기' 검사가 데모 상태에서 멈추게
        }

        //======================================================================
        // 내장 오픈소스 신스 OB-Xf: 공장 패치, 소리, 패치 바꾸기, 자체 화면
        if (edition::gplParts)
        {
            auto* t = session.addBuiltInTrack ("obxf");
            auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
            if (check (inst != nullptr && builtInIdOf (*inst) == "obxf", "OB-Xf track is created"))
            {
                const auto programs = session.programNames (*inst);
                check (programs.size() > 100, "OB-Xf factory patches are listed (" + juce::String (programs.size()) + ")");

                auto* clip = session.createClip (*t, 0.0, 4.0);
                for (int i = 0; i < 4; ++i)
                    clip->getSequence().addNote (48 + i * 3, beatPos (i * 1.0), beatLen (0.8), 110, 0, nullptr);
                session.setSolo (*t, true);
                session.setLoopRange (0.0, 4.0);

                const auto a = test::renderToBuffer (session, sr, true);
                const auto peakA = a.getNumSamples() > 0 ? a.getMagnitude (0, a.getNumSamples()) : 0.0f;
                check (std::isfinite (peakA) && test::rms (a) > 0.002f && peakA < 2.0f,
                       "OB-Xf plays notes (rms " + juce::String (test::rms (a), 4) + ", peak " + juce::String (peakA, 3) + ")");
                {
                    volatile double x = 1.2, y = 4.0; // x86: OB-Xf가 MMX 상태를 남기면 x87 계산이 NaN이 된다
                    check (std::abs (std::fmod (x, y) - 1.2) < 1.0e-9, "math on the render thread is still sane after OB-Xf (no MMX leftovers)");
                }

                int target = programs.size() > 10 ? 10 : 0;
                for (int i = 0; i < programs.size(); ++i)
                    if (programs[i].containsIgnoreCase ("Bass"))
                    {
                        target = i;
                        break;
                    }
                session.setProgram (*inst, target);
                check (session.currentProgram (*inst) == target, "load an OB-Xf patch (" + programs[target] + ")");
                const auto b = test::renderToBuffer (session, sr, true);
                check (test::rms (b) > 0.002f && test::colourDifference (a, b, sr) > 1.0f,
                       "another OB-Xf patch sounds different (by " + juce::String (test::colourDifference (a, b, sr), 1) + " dB)");

                if (auto* wrapped = dynamic_cast<WrappedProcessor*> (dynamic_cast<te::ExternalPlugin*> (inst)->getAudioPluginInstance()))
                {
                    auto editor = wrapped->createInnerEditor();
                    check (editor != nullptr && editor->getWidth() > 300, "OB-Xf editor opens");
                }

                session.deleteTrack (*t);
            }
            session.setLoopRange (0.0, 16.0);
            session.undoManager().clearUndoHistory();
        }

        //======================================================================
        // 앱 전용 폴더 (한 곳에서 정함) + 플러그인 프리셋 저장·불러오기·가져오기
        {
            check (Session::defaultProjectsFolder() == folders::projects() && bridge::userPluginsFolder (true) == folders::plugins (true)
                       && (bridge::runtimesFolder() == folders::runtimes() || juce::SystemStats::getEnvironmentVariable ("POCKETDAW_RUNTIMES", {}).isNotEmpty()),
                   "projects, plug-ins and runtimes all use the app folder helpers");

            const auto appRoot = test::freshFolder ("app-root");
            folders::setRootForTesting (appRoot);
            check (folders::ensureAll() && folders::presets().isDirectory() && folders::plugins (true).isDirectory()
                       && folders::content().isDirectory() && folders::exports().isDirectory() && folders::cache().isDirectory(),
                   "ensureAll makes every app folder under one root");

            const auto oldApk = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("PocketDAW-update.apk");
            oldApk.replaceWithText ("old");
            const auto first = folders::migrateOnce();
            const auto second = folders::migrateOnce();
            check (first >= 1 && ! oldApk.exists() && second == 0 && folders::layoutMarker().existsAsFile(),
                   "migrateOnce tidies the old spot once and leaves a marker (" + juce::String (first) + ", " + juce::String (second) + ")");

            // 이름이 바뀐 신스 (Vial → VitaRM): 사용자가 넣어 둔 프리셋 폴더가 따라온다
            folders::presets ("Vial").getChildFile ("Mine.vital").create();
            const auto renamed = folders::renameLegacyFolders();
            check (renamed == 1 && folders::presets ("VitaRM").getChildFile ("Mine.vital").existsAsFile() && ! folders::presets ("Vial").exists()
                       && folders::renameLegacyFolders() == 0,
                   "the old Vial preset folder moves to VitaRM once");
            folders::presets ("VitaRM").deleteRecursively();

            const juce::String presetId = edition::gplParts ? "dexed" : "pulse-wave";
            const auto presetName = findBuiltIn (presetId)->name;
            auto* t = session.addBuiltInTrack (presetId);
            auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
            if (check (inst != nullptr, "a " + presetName + " track for the preset test"))
            {
                check (presets::folderFor (*inst) == folders::presets().getChildFile (presetName)
                           && presets::extensionsFor (*inst).contains ("pdpreset") && presets::extensionsFor (*inst).contains ("syx") == edition::gplParts,
                       presetName + " presets live in their own folder, and Dexed takes .syx cartridges (" + presets::patternsFor (*inst) + ")");

                // 파라미터 하나를 바꿔 저장 → 다르게 바꿈 → 불러오면 저장한 값
                auto params = inst->getAutomatableParameters();
                auto* param = params.size() > 10 ? params[10] : nullptr;
                if (check (param != nullptr, presetName + " has a parameter to change"))
                {
                    param->setParameter (0.2f, juce::sendNotificationSync);
                    juce::String error;
                    const auto saved = presets::save (*inst, "Bright Bell", error);
                    param->setParameter (0.9f, juce::sendNotificationSync);
                    const auto listed = presets::list (*inst);
                    const auto loaded = saved.existsAsFile() && presets::load (*inst, saved, error);
                   #if JUCE_MODAL_LOOPS_PERMITTED
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (100); // 플러그인 → 엔진 값 알림은 비동기
                   #endif
                    const auto value = param->getCurrentNormalisedValue();
                    check (saved.getFileName() == "Bright Bell.pdpreset" && listed.contains (saved) && loaded
                               && std::abs (value - 0.2f) < 0.02f && presets::loadedName (*inst) == "Bright Bell",
                           "a saved preset is listed and brings the sound back (" + juce::String (value, 2) + " " + error + ")");

                    session.setProgram (*inst, 3);
                    check (presets::loadedName (*inst).isEmpty(), "choosing a program forgets the loaded preset name");

                    // 다른 플러그인의 프리셋은 거절
                    if (auto* fx = session.addEffect (*t, te::ReverbPlugin::xmlTypeName))
                    {
                        juce::String fxError;
                        const auto refused = ! presets::load (*fx, saved, fxError);
                        check (refused && fxError.contains (juce::String::fromUTF8 ("다른 플러그인")),
                               "a preset from another plug-in is refused (" + fxError + ")");

                        // 엔진 내장 이펙트도 같은 방식으로 저장·불러오기
                        auto* room = fx->getAutomatableParameters()[0];
                        room->setParameter (0.3f, juce::sendNotificationSync);
                        const auto fxSaved = presets::save (*fx, "Small", fxError);
                        room->setParameter (0.95f, juce::sendNotificationSync);
                        const auto fxLoaded = presets::load (*fx, fxSaved, fxError);
                        const auto roomValue = room->getCurrentNormalisedValue();
                        check (fxLoaded && std::abs (roomValue - 0.3f) < 0.02f,
                               "engine effects save and load presets too (" + juce::String (roomValue, 2) + ")");
                        session.removePlugin (*fx);
                    }
                }

                // DX7 카트리지(.syx) 가져오기: 프리셋 폴더에 복사되고 32개 음색이 프로그램이 된다
                if (edition::gplParts)
                {
                    juce::MemoryBlock syx;
                    const juce::uint8 head[] = { 0xF0, 0x43, 0x00, 0x09, 0x20, 0x00 };
                    syx.append (head, sizeof (head));
                    juce::MemoryBlock voices (4096, true);
                    auto* v = static_cast<juce::uint8*> (voices.getData());
                    for (int i = 0; i < 32; ++i)
                    {
                        const auto name = ("PULSE " + juce::String (i + 1).paddedLeft ('0', 2)).paddedRight (' ', 10);
                        for (int c = 0; c < 10; ++c)
                            v[i * 128 + 118 + c] = (juce::uint8) name[c];
                    }
                    int sum = 0;
                    for (size_t i = 0; i < voices.getSize(); ++i)
                        sum += v[i];
                    syx.append (voices.getData(), voices.getSize());
                    const juce::uint8 tail[] = { (juce::uint8) ((128 - (sum & 127)) & 127), 0xF7 };
                    syx.append (tail, sizeof (tail));

                    juce::MemoryInputStream in (syx, false);
                    juce::String error;
                    const auto stored = presets::importStream (*inst, in, "Pulse Cart.syx", error);
                    const auto names = session.programNames (*inst);
                    check (stored.existsAsFile() && stored.getParentDirectory() == presets::folderFor (*inst)
                               && names.size() == 32 && names[0].trim() == "PULSE 01" && presets::loadedName (*inst) == "Pulse Cart",
                           "an imported .syx cartridge is kept in the preset folder and becomes the program list (" + names[0] + " " + error + ")");

                    // 무료 프리셋 팩 zip: 읽을 수 있는 파일만 프리셋 폴더/<팩 이름>/ 아래로 (폴더 구조 유지)
                    {
                        const auto zipFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Free DX7 Pack.zip");
                        {
                            juce::ZipFile::Builder b;
                            b.addEntry (new juce::MemoryInputStream (syx, true), 0, "Banks/Brass/brass1.syx", juce::Time::getCurrentTime());
                            b.addEntry (new juce::MemoryInputStream ("readme", 6, true), 0, "README.txt", juce::Time::getCurrentTime());
                            b.addEntry (new juce::MemoryInputStream (syx, true), 0, "Banks/rom1a.syx", juce::Time::getCurrentTime());
                            b.addEntry (new juce::MemoryInputStream (syx, true), 0, "__MACOSX/Banks/._brass1.syx", juce::Time::getCurrentTime());
                            zipFile.deleteFile();
                            juce::FileOutputStream out (zipFile);
                            b.writeToStream (out, nullptr);
                        }
                        juce::String packError;
                        const auto skipRoms = presetcatalog::downloadsFor ("dexed").front().skip;
                        const auto n = presets::importPack (*inst, zipFile, packError, skipRoms);
                        const auto unpacked = presets::folderFor (*inst).getChildFile ("Free DX7 Pack/Banks/Brass/brass1.syx");
                        check (n == 1 && unpacked.existsAsFile() && presets::list (*inst).contains (unpacked),
                               "a free preset pack (zip) unpacks only the files the plug-in reads, without Yamaha's factory ROM banks ("
                                   + juce::String (n) + " " + packError + ")");
                        check (! presetcatalog::sourcesFor ("dexed").empty() && ! presetcatalog::sourcesFor ("vial").empty(),
                               "Dexed and VitaRM list where to get free presets");
                        presets::folderFor (*inst).getChildFile ("Free DX7 Pack").deleteRecursively();
                        zipFile.deleteFile();
                    }

                    juce::MemoryInputStream bad ("not a preset", 12, false);
                    juce::String badError;
                    check (! presets::importStream (*inst, bad, "notes.txt", badError).exists() && badError.isNotEmpty(),
                           "a file type the plug-in cannot read is refused with a message");
                }

                // 내보내기: .pdpreset 내용을 다른 트랙의 같은 플러그인에 그대로 불러올 수 있다
                {
                    juce::MemoryBlock out;
                    const auto ext = presets::write (*inst, out, false);
                    auto* t2 = session.addBuiltInTrack (presetId);
                    auto* inst2 = t2 != nullptr ? session.instrumentOf (*t2) : nullptr;
                    juce::String error;
                    check (ext == "pdpreset" && inst2 != nullptr && presets::loadData (*inst2, "Shared.pdpreset", out, {}, error),
                           "an exported preset loads on another track's copy of the plug-in (" + error + ")");
                    if (t2 != nullptr)
                        session.deleteTrack (*t2);
                }
                session.deleteTrack (*t);
            }
            folders::setRootForTesting ({});
            session.undoManager().clearUndoHistory();
        }

        //======================================================================
        // mda 내장 악기·이펙트 (MIT): 하나하나 만들고 소리를 낸다
        {
            const auto notesOn = [&] (te::AudioTrack& track)
            {
                auto* clip = session.createClip (track, 0.0, 4.0);
                for (int i = 0; i < 4; ++i)
                    clip->getSequence().addNote (52 + i * 3, beatPos (i * 1.0), beatLen (0.9), 110, 0, nullptr);
                session.setSolo (track, true);
                session.setLoopRange (0.0, 4.0);
            };

            int instruments = 0, effects = 0;
            juce::StringArray quiet;
            for (const auto& b : builtInPlugins())
            {
                if (! b.id.startsWith ("mda-") || ! b.isInstrument)
                    continue;
                ++instruments;
                auto* t = session.addBuiltInTrack (b.id);
                auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
                if (inst == nullptr)
                {
                    quiet.add (b.name + " (not created)");
                    continue;
                }
                notesOn (*t);
                const auto out = test::renderToBuffer (session, sr, true);
                const auto peak = out.getNumSamples() > 0 ? out.getMagnitude (0, out.getNumSamples()) : 0.0f;
                if (! (std::isfinite (peak) && test::rms (out) > 0.001f && peak < 4.0f && session.programNames (*inst).size() >= 8))
                    quiet.add (b.name + " rms " + juce::String (test::rms (out), 4) + " programs " + juce::String (session.programNames (*inst).size()));
                session.deleteTrack (*t);
            }
            check (instruments == 4 && quiet.isEmpty(), "mda instruments play and list their programs (" + juce::String (instruments) + ") " + quiet.joinIntoString (", "));

            quiet.clear();
            if (auto* t = session.addBuiltInTrack ("mda-epiano"))
            {
                notesOn (*t);
                const auto dry = test::rms (test::renderToBuffer (session, sr, true));
                for (const auto& b : builtInPlugins())
                {
                    if (! (b.id.startsWith ("mda-") || b.id.startsWith ("dragonfly-") || b.id == "pulse-reverb") || b.isInstrument)
                        continue;
                    ++effects;
                    auto* fx = session.addEffectPlugin (*t, describe (b));
                    if (fx == nullptr)
                    {
                        quiet.add (b.name + " (not created)");
                        continue;
                    }
                    const auto out = test::renderToBuffer (session, sr, true);
                    const auto peak = out.getNumSamples() > 0 ? out.getMagnitude (0, out.getNumSamples()) : 0.0f;
                    if (! (std::isfinite (peak) && test::rms (out) > 0.0005f && peak < 8.0f))
                        quiet.add (b.name + " rms " + juce::String (test::rms (out), 4));
                    session.removePlugin (*fx);
                }
                check (effects == (edition::gplParts ? 19 : 15) && quiet.isEmpty() && dry > 0.001f,
                       "the built-in effects process sound without blowing up (" + juce::String (effects) + ") " + quiet.joinIntoString (", "));
                session.deleteTrack (*t);
            }

            // NAM 앰프: .nam 모델을 arm64에서 그대로 돌린다. 선형 모델로 배선을, LSTM 모델로 신경망 경로를 확인하고,
            // 모델이 프리셋(.pdpreset) 안에 통째로 들어가 다른 기기에서도 같은 소리가 나는지 본다.
            if (auto* t = session.addBuiltInTrack ("mda-epiano"))
            {
                notesOn (*t);
                const BuiltInPlugin* namInfo = nullptr;
                for (const auto& b : builtInPlugins())
                    if (b.id == "nam")
                        namInfo = &b;
                const auto dry = test::rms (test::renderToBuffer (session, sr, true));
                auto* amp = namInfo != nullptr ? session.addEffectPlugin (*t, describe (*namInfo)) : nullptr;
                if (check (amp != nullptr && presets::extensionsFor (*amp).contains ("nam") && presets::extensionsFor (*amp).contains ("wav"),
                           "NAM Amp is a built-in effect that takes .nam models and .wav cabinet IRs"))
                {
                    auto linear = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pd-half.nam");
                    linear.replaceWithText (R"({"version":"0.5.4","architecture":"Linear","config":{"receptive_field":4,"bias":false},"weights":[0.0,0.0,0.0,0.5],"sample_rate":48000})");
                    juce::String error;
                    const auto loaded = presets::load (*amp, linear, error);
                    const auto half = test::rms (test::renderToBuffer (session, sr, true));
                    check (loaded && half > dry * 0.2f && half < dry * 0.9f,
                           "a linear .nam model scales the sound as its weights say (" + juce::String (half / juce::jmax (1.0e-6f, dry), 2) + " " + error + ")");
                    linear.deleteFile();

                    juce::MemoryInputStream lstm (test::namLstmModel, std::strlen (test::namLstmModel), false);
                    const auto stored = presets::importStream (*amp, lstm, "Test LSTM.nam", error);
                    const auto out = test::renderToBuffer (session, sr, true);
                    const auto peak = out.getNumSamples() > 0 ? out.getMagnitude (0, out.getNumSamples()) : 0.0f;
                    check (stored.existsAsFile() && std::isfinite (peak) && test::rms (out) > 0.0005f && peak < 8.0f,
                           "an LSTM amp model plays cleanly (rms " + juce::String (test::rms (out), 4) + " " + error + ")");

                    // 프리셋으로 저장 → 새 NAM에 불러오기: 모델 파일 없이도 같은 소리
                    const auto preset = presets::save (*amp, "Pulse NAM Test", error);
                    stored.deleteFile();
                    const auto before = test::rms (out);
                    session.removePlugin (*amp);
                    amp = session.addEffectPlugin (*t, describe (*namInfo));
                    const auto reloaded = amp != nullptr && presets::load (*amp, preset, error);
                    const auto after = test::rms (test::renderToBuffer (session, sr, true));
                    check (reloaded && std::abs (after - before) < before * 0.02f,
                           "the amp model travels inside the preset, so it sounds the same without the .nam file ("
                               + juce::String (before, 4) + " / " + juce::String (after, 4) + " " + error + ")");
                    preset.deleteFile();
                }
                session.deleteTrack (*t);
            }

            session.setLoopRange (0.0, 16.0);
            session.undoManager().clearUndoHistory();
        }

        //======================================================================
        // 트랙 얼리기 (프리즈): 같은 소리, 프로젝트 쪽 파일, 자동 프리즈와 고르면 녹기, 다시 열어도 그대로
        {
            auto* t = session.addBuiltInTrack ("mda-jx10");
            auto* other = session.addBuiltInTrack ("mda-epiano");
            if (check (t != nullptr && other != nullptr, "two tracks for the freeze test"))
            {
                auto* clip = session.createClip (*t, 0.0, 4.0);
                for (int i = 0; i < 4; ++i)
                    clip->getSequence().addNote (48 + i * 5, beatPos (i * 1.0), beatLen (0.9), 110, 0, nullptr);
                session.createClip (*other, 0.0, 4.0)->getSequence().addNote (60, beatPos (0.0), beatLen (2.0), 100, 0, nullptr);
                session.setSolo (*t, true);
                session.setLoopRange (0.0, 4.0);
                const auto live = test::rms (test::renderToBuffer (session, sr, true));

                const auto r = session.setTrackFrozen (*t, true);
                const auto file = te::TemporaryFileManager::getFreezeFileForTrack (*t);
                const auto frozenRms = test::rms (test::renderToBuffer (session, sr, true));
                check (r.wasOk() && session.isTrackFrozen (*t) && file.existsAsFile() && session.freezeFolder().getChildFile (file.getFileName()).existsAsFile()
                           && session.effectsOf (*t).isEmpty(),
                       "freezing renders the track into the project's .freeze folder (" + r.getErrorMessage() + ")");
                check (live > 0.001f && std::abs (frozenRms - live) < live * 0.15f,
                       "a frozen track sounds the same (live " + juce::String (live, 4) + ", frozen " + juce::String (frozenRms, 4) + ")");

                session.setTrackFrozen (*t, false);
                check (! session.isTrackFrozen (*t) && ! file.existsAsFile() && ! session.freezeFolder().getChildFile (file.getFileName()).existsAsFile(),
                       "thawing removes the freeze files");

                // 뒤에서 얼리기: 재생이 멈추지 않고, 끝나면 다시 렌더하지 않고 끼운다
                const auto waitFreeze = [&] (te::AudioTrack& tr)
                {
                    for (int i = 0; i < 600 && session.isFreezing (tr); ++i)
                    {
                       #if JUCE_MODAL_LOOPS_PERMITTED
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
                       #else
                        juce::Thread::sleep (50);
                       #endif
                        session.pollFreezeJobs();
                    }
                    return ! session.isFreezing (tr);
                };
                session.togglePlay();
                const auto started = session.startFreeze (*t);
                const auto keptPlaying = session.isPlaying();
                check (started.wasOk() && session.isFreezing (*t) && ! session.isTrackFrozen (*t) && keptPlaying,
                       "freezing starts in the background and playback keeps going (" + started.getErrorMessage() + ")");
                session.togglePlay();
                juce::String finishMessage = "-";
                session.onFreezeFinished = [&] (te::AudioTrack&, bool ok, const juce::String& m) { finishMessage = (ok ? "ok " : "fail ") + m; };
                const auto waited = waitFreeze (*t);
                check (waited && session.isTrackFrozen (*t) && file.existsAsFile()
                           && session.freezeFolder().getChildFile (file.getFileName()).existsAsFile(),
                       "the background render is put in place as the freeze file (" + finishMessage + (waited ? "" : ", timeout")
                           + (session.isTrackFrozen (*t) ? ", frozen" : "") + (file.existsAsFile() ? ", file" : "") + ")");
                session.onFreezeFinished = nullptr;
                const auto bgRms = test::rms (test::renderToBuffer (session, sr, true));
                check (std::abs (bgRms - live) < live * 0.15f,
                       "a track frozen in the background sounds the same (live " + juce::String (live, 4) + ", frozen " + juce::String (bgRms, 4) + ")");
                bool instrumentResting = false;
                if (auto* inst = session.instrumentOf (*t))
                    instrumentResting = inst->isFrozen();
                check (instrumentResting, "the instrument rests while the track is frozen");
                session.setTrackFrozen (*t, false);
                bool instrumentBack = false;
                if (auto* inst = session.instrumentOf (*t))
                    instrumentBack = ! inst->isFrozen();
                check (! session.isTrackFrozen (*t) && instrumentBack && ! file.existsAsFile(), "thawing a background freeze brings the instrument back");

                // 얼리는 동안 트랙을 고치면 그 렌더는 버리고 고친 상태로 다시 얼린다
                session.startFreeze (*t);
                clip->getSequence().addNote (72, beatPos (2.0), beatLen (0.5), 100, 0, nullptr);
                check (waitFreeze (*t) && (session.isFreezing (*t) || session.isTrackFrozen (*t)), "an edit during the render restarts it");
                check (waitFreeze (*t) && session.isTrackFrozen (*t), "the restarted freeze finishes with the edited track");
                session.setTrackFrozen (*t, false);

                // 그만두기
                session.startFreeze (*t);
                session.cancelFreeze (*t);
                check (! session.isFreezing (*t) && ! session.isTrackFrozen (*t), "a background freeze can be cancelled");

                // 자동 프리즈: 쉬고 있을 때만, 무거운 트랙 하나, 고른 트랙은 빼고
                session.setSolo (*t, false);
                session.select (other, nullptr);
                session.setMeasuredTrackCpuForTesting (*t, 0.3);
                session.setMeasuredTrackCpuForTesting (*other, 0.01);
                session.ageTimersForTesting (300.0);
                check (session.autoFreezeTick (1.0) == nullptr, "auto-freeze waits while the user is touching the screen");
                auto* picked = session.autoFreezeTick (120.0);
                check (picked == t && session.isFreezing (*t) && waitFreeze (*t) && session.isAutoFrozen (*t) && ! session.isTrackFrozen (*other),
                       "auto-freeze picks the heavy track when the system is idle (in the background)");
                session.select (t, nullptr);
                check (! session.isTrackFrozen (*t), "selecting an auto-frozen track thaws it for editing");

                // 손으로 얼린 트랙은 저장·다시 열기 뒤에도 얼린 채로
                session.setTrackFrozen (*t, true);
                const auto id = t->itemID, otherId = other->itemID;
                session.save();
                const auto projectFile = session.currentFile();
                session.engine().getTemporaryFileManager().getTempDirectory().deleteRecursively(); // 앱을 껐다 켠 것처럼 엔진 임시 폴더를 비운다
                session.open (projectFile);
                auto* reopened = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id));
                check (reopened != nullptr && session.isTrackFrozen (*reopened)
                           && te::TemporaryFileManager::getFreezeFileForTrack (*reopened).existsAsFile(),
                       "a frozen track stays frozen after saving and reopening the project (no re-render)");
                if (reopened != nullptr)
                {
                    session.setTrackFrozen (*reopened, false);
                    if (auto* o = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), otherId)))
                        session.deleteTrack (*o);
                    session.deleteTrack (*reopened);
                }
            }
            session.setLoopRange (0.0, 16.0);
            session.undoManager().clearUndoHistory();
        }

        //======================================================================
        // 앱이 죽어도: 저장은 바꿔치기로(반쯤 쓴 파일 없음), 백업은 최근 10개, 깨진 프로젝트는 백업으로 되살림
        {
            session.save();
            const auto project = session.currentFile();
            check (! project.getSiblingFile (project.getFileName() + ".saving").exists() && project.getSize() > 0,
                   "saving writes beside the project and swaps it in (no half-written file left)");

            for (int i = 0; i < Session::maxBackups + 3; ++i)
            {
                // 이름(시각)이 겹치지 않게 1초 단위가 아니라 직접 만든다
                const auto dir = session.backupFolder (project);
                dir.createDirectory();
                project.copyFileTo (dir.getChildFile ("20000101-0000" + juce::String (i).paddedLeft ('0', 2) + Session::fileExtension));
            }
            session.backupIfDue (true);
            const auto backups = session.backupsOf (project);
            check (backups.size() == Session::maxBackups && ! backups[0].getFileName().startsWith ("2000"),
                   "backups keep the newest " + juce::String (Session::maxBackups) + " copies (" + juce::String (backups.size()) + ")");

            // 프로젝트 파일을 망가뜨리고 다시 열면 백업으로
            const auto tracksBefore = session.tracks().size();
            project.replaceWithText ("<EDIT broken");
            const auto reopened = session.open (project);
            const auto message = session.takeRecoveryMessage();
            check (reopened && session.tracks().size() == tracksBefore && message.isNotEmpty()
                       && project.getSiblingFile (project.getFileName() + ".broken").existsAsFile(),
                   "a broken project file opens from its newest backup and says so (" + message + ")");
            project.getSiblingFile (project.getFileName() + ".broken").deleteFile();
        }

        // 내장 웨이브테이블 신스 Vial: 기본 프리셋, 소리, 프리셋마다 다른 소리, 상태 저장, 자체 화면
        if (edition::gplParts)
        {
            auto* t = session.addBuiltInTrack ("vial");
            auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
            if (check (inst != nullptr && builtInIdOf (*inst) == "vial" && session.instrumentLabel (*t) == "VitaRM", "VitaRM (Vial) track is created"))
            {
                const auto programs = session.programNames (*inst);
                check (programs.size() >= 6 && programs[0] == "Pulse / Init",
                       "Vial lists its built-in presets (" + juce::String (programs.size()) + ")");
                check (session.currentProgram (*inst) == 0, "Vial starts on Init");
                check (inst->getAutomatableParameters().size() > 100,
                       "Vial parameters are visible to the engine (" + juce::String (inst->getAutomatableParameters().size()) + ")");

                auto* clip = session.createClip (*t, 0.0, 4.0);
                for (int i = 0; i < 4; ++i)
                    clip->getSequence().addNote (48 + i * 4, beatPos (i * 1.0), beatLen (0.8), 110, 0, nullptr);
                session.setSolo (*t, true);
                session.setLoopRange (0.0, 4.0);

                const auto a = test::renderToBuffer (session, sr, true);
                const auto peakA = a.getNumSamples() > 0 ? a.getMagnitude (0, a.getNumSamples()) : 0.0f;
                check (std::isfinite (peakA) && test::rms (a) > 0.002f && peakA < 2.0f,
                       "Vial plays notes (rms " + juce::String (test::rms (a), 4) + ", peak " + juce::String (peakA, 3) + ")");

                juce::Array<float> levels;
                for (int p = 1; p < juce::jmin (6, programs.size()); ++p)
                {
                    session.setProgram (*inst, p);
                    const auto b = test::renderToBuffer (session, sr, true);
                    const auto peakB = b.getNumSamples() > 0 ? b.getMagnitude (0, b.getNumSamples()) : 0.0f;
                    check (session.currentProgram (*inst) == p && std::isfinite (peakB) && test::rms (b) > 0.001f && peakB < 2.0f
                               && test::colourDifference (a, b, sr) > 1.0f,
                           "Vial preset " + programs[p] + " sounds (rms " + juce::String (test::rms (b), 4) + ", " + juce::String (test::colourDifference (a, b, sr), 1) + " dB from the first)");
                }

                // 상태(프리셋 이름 포함)가 플러그인 상태로 저장되고 되돌아오는지
                session.setProgram (*inst, 4);
                if (auto* ext = dynamic_cast<te::ExternalPlugin*> (inst))
                {
                    juce::MemoryBlock state;
                    ext->getAudioPluginInstance()->getStateInformation (state);
                    session.setProgram (*inst, 0);
                    ext->getAudioPluginInstance()->setStateInformation (state.getData(), (int) state.getSize());
                    check (session.currentProgram (*inst) == 4, "Vial state restores its preset (" + juce::String (session.currentProgram (*inst)) + ")");
                }

                if (auto* wrapped = dynamic_cast<WrappedProcessor*> (dynamic_cast<te::ExternalPlugin*> (inst)->getAudioPluginInstance()))
                {
                    auto editor = wrapped->createInnerEditor();
                    check (editor != nullptr && editor->getWidth() > 300 && editor->getHeight() > 200, "Vial editor opens");
                    editor.reset();
                    editor = wrapped->createInnerEditor();
                    check (editor != nullptr, "Vial editor can be reopened");
                }

                session.deleteTrack (*t);
            }
            session.setLoopRange (0.0, 16.0);
            session.undoManager().clearUndoHistory();
        }

        //======================================================================
        // 플러그인 브리지: VST2 (.so, FST 헤더로 만든 검사 신스 PDTestVst2)
        {
            const auto vst2 = test::bridgeTestVst2();
            const auto runtime = bridge::findRuntime ("native");
            if (! vst2.existsAsFile() || ! runtime || ! runtime->isAvailable())
                check.note ("VST2 bridge test skipped (" + vst2.getFullPathName() + ")");
            else
            {
                const auto scanned = bridge::scan (session.engine(), *runtime, vst2);
                if (check (scanned.found.size() == 1 && scanned.found[0].name == "PDTestVst2" && scanned.found[0].isInstrument,
                           "VST2 plug-in is found through the bridge (" + scanned.failed.joinIntoString ("; ") + ")"))
                {
                    auto* t = session.addPluginTrack (scanned.found[0]);
                    if (check (t != nullptr && session.instrumentOf (*t) != nullptr, "VST2 synth loads on a track (" + session.lastPluginError() + ")"))
                    {
                        auto* clip = session.createClip (*t, 0.0, 4.0);
                        clip->getSequence().addNote (60, beatPos (0.0), beatLen (3.0), 110, 0, nullptr);
                        session.setSolo (*t, true);
                        session.setLoopRange (0.0, 4.0);
                        double vsr = 44100.0;
                        const auto audio = test::renderToBuffer (session, vsr, true);
                        const auto peak = audio.getNumSamples() > 0 ? audio.getMagnitude (0, audio.getNumSamples()) : 0.0f;
                        check (peak > 0.05f, "VST2 synth renders through the bridge (peak " + juce::String (peak, 3) + ")");
                        session.setSolo (*t, false);
                        session.deleteTrack (*t);
                    }
                }
            }
        }

        // 플러그인 브리지: LV2 묶음 (시스템에 있으면: 예 blop-lv2)
        {
            const auto runtime = bridge::findRuntime ("native");
            juce::File bundle;
            for (auto* dir : { "/usr/lib/lv2", "/usr/local/lib/lv2" })
                for (auto& f : juce::File (dir).findChildFiles (juce::File::findDirectories, false, "*.lv2"))
                    if (bundle == juce::File() && f.getChildFile ("manifest.ttl").existsAsFile())
                        bundle = f;
            if (bundle == juce::File() || ! runtime || ! runtime->isAvailable())
                check.note ("LV2 bridge test skipped (no LV2 bundle in /usr/lib/lv2)");
            else
            {
                const auto scanned = bridge::scan (session.engine(), *runtime, bundle.getParentDirectory());
                juce::Array<juce::PluginDescription> lv2;
                for (auto& d : scanned.found)
                    if (d.fileOrIdentifier.contains (".lv2"))
                        lv2.add (d);
                if (check (! lv2.isEmpty(), "LV2 plug-ins are found through the bridge (" + juce::String (lv2.size()) + " in " + bundle.getParentDirectory().getFullPathName() + ")"))
                {
                    juce::String error;
                    auto inst = bridge::BridgedInstance::create (*runtime, lv2[0], 44100.0, 256, error);
                    bool processed = false;
                    if (inst != nullptr)
                    {
                        inst->prepareToPlay (44100.0, 256);
                        juce::AudioBuffer<float> buf (juce::jmax (2, juce::jmax (inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels())), 256);
                        buf.clear();
                        juce::MidiBuffer midi;
                        for (int i = 0; i < 4; ++i)
                            inst->processBlock (buf, midi);
                        processed = true;
                        inst->releaseResources();
                    }
                    check (inst != nullptr && processed, "an LV2 plug-in loads and processes through the bridge (" + lv2[0].name + (error.isNotEmpty() ? ": " + error : juce::String()) + ")");
                }
            }
        }

        // PC 브리지: 같은 기계에서 서버(PocketDAWBridge --serve)를 띄워 네트워크 길을 끝까지 (짝짓기·목록·로딩·소리)
        {
            const auto vst = test::bridgeTestPlugin();
            const auto exe = bridge::executableFolder().getChildFile ("PocketDAWBridge");
            if (! exe.existsAsFile() || ! vst.exists())
                check.note ("PC bridge test skipped");
            else
            {
                const auto portFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pd-pc-port", ".txt");
                juce::ChildProcess server;
                server.start (juce::StringArray { exe.getFullPathName(), "--serve", "--port", "0", "--code", "246810", "--headless",
                                                  "--folder", vst.getParentDirectory().getFullPathName(), "--port-file", portFile.getFullPathName() }, 0);
                int port = 0;
                for (int i = 0; i < 200 && port == 0; ++i)
                {
                    juce::Thread::sleep (50);
                    port = portFile.loadFileAsString().trim().getIntValue();
                }
                portFile.deleteFile();
                const auto oldConfig = bridge::loadPcConfig();
                if (check (port > 0, "PC bridge server starts (port " + juce::String (port) + ")"))
                {
                    bridge::PcConfig cfg;
                    cfg.host = "127.0.0.1";
                    cfg.port = port;
                    cfg.code = "000000";
                    juce::String name, error;
                    check (! bridge::pcHello (cfg, name, error) && error.contains (juce::String::fromUTF8 ("코드")), "a wrong pairing code is refused (" + error + ")");
                    cfg.code = "246810";
                    check (bridge::pcHello (cfg, name, error) && name.isNotEmpty(), "the right pairing code pairs with the PC (" + name + error + ")");

                    juce::Array<juce::PluginDescription> list;
                    bool scanning = true;
                    for (int i = 0; i < 120 && (scanning || list.isEmpty()); ++i)
                    {
                        list = bridge::pcList (cfg, scanning, error);
                        if (scanning || list.isEmpty())
                            juce::Thread::sleep (500);
                    }
                    const juce::PluginDescription* synth = nullptr;
                    for (auto& d : list)
                        if (d.name == "PDTestSynth")
                            synth = &d;
                    if (check (synth != nullptr && synth->fileOrIdentifier.startsWith ("bridge:pc|VST3|"),
                               "the PC's plug-in list comes over the network (" + juce::String (list.size()) + ")"))
                    {
                        cfg.latencyMs = 40;
                        bridge::savePcConfig (cfg);
                        bridge::registerPcPlugins (session.engine(), list);
                        auto* t = session.addPluginTrack (*synth);
                        if (check (t != nullptr && session.instrumentOf (*t) != nullptr, "a PC plug-in loads on a track (" + session.lastPluginError() + ")"))
                        {
                            auto* inst = session.instrumentOf (*t);
                            auto* ext = dynamic_cast<te::ExternalPlugin*> (inst);
                            auto* api = ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
                            check (api != nullptr && api->getLatencySamples() >= 40 * 44100 / 1000 - 1,
                                   "the network delay is reported as plug-in latency (" + juce::String (api != nullptr ? api->getLatencySamples() : -1) + " samples)");
                            auto* clip = session.createClip (*t, 0.0, 4.0);
                            clip->getSequence().addNote (60, beatPos (0.0), beatLen (3.0), 110, 0, nullptr);
                            session.setSolo (*t, true);
                            session.setLoopRange (0.0, 4.0);
                            double psr = 44100.0;
                            const auto audio = test::renderToBuffer (session, psr, true);
                            const auto peak = audio.getNumSamples() > 0 ? audio.getMagnitude (0, audio.getNumSamples()) : 0.0f;
                            check (peak > 0.05f, "a PC plug-in renders through the network (peak " + juce::String (peak, 3) + ")");
                            session.setSolo (*t, false);
                            session.deleteTrack (*t);
                        }

                        // 서버가 검사한 목록 밖의 파일은 열지 않는다
                        auto fake = *synth;
                        fake.fileOrIdentifier = "bridge:pc|VST3|/tmp/not-in-the-list.vst3";
                        juce::String refuse;
                        const auto pcRuntime = bridge::findRuntime ("pc");
                        auto refused = pcRuntime ? bridge::BridgedInstance::create (*pcRuntime, fake, 44100.0, 256, refuse) : nullptr;
                        check (pcRuntime && refused == nullptr && refuse.contains ("list"), "a file outside the PC's list is refused (" + refuse + ")");
                        bridge::registerPcPlugins (session.engine(), {});
                    }
                }
                server.kill();
                if (oldConfig.isSet())
                    bridge::savePcConfig (oldConfig);
                else
                    bridge::userPluginsFolder (true).getParentDirectory().getChildFile ("pc-bridge.json").deleteFile();
            }
        }

        // 플러그인 브리지: 별도 프로세스의 VST3 (리눅스용 검사 신스 PDTestSynth)
        {
            const auto vst = test::bridgeTestPlugin();

            const auto runtimeId = juce::SystemStats::getEnvironmentVariable ("POCKETDAW_TEST_RUNTIME", "native");
            const auto runtime = bridge::findRuntime (runtimeId);
            if (! vst.exists())
            {
                check.note ("bridge test skipped: no test plug-in at " + vst.getFullPathName());
            }
            else if (check (runtime && runtime->isAvailable(), "bridge runtime '" + runtimeId + "' is available"
                                                                  + (runtime ? " " + runtime->problem : juce::String())))
            {
                const auto scanned = bridge::scan (session.engine(), *runtime, vst.getParentDirectory());
                check (scanned.found.size() == 1 && scanned.found[0].name == "PDTestSynth" && scanned.found[0].isInstrument
                           && bridge::knownBridgedPlugins (session.engine()).size() >= 1,
                       "folder scan finds the test synth through the bridge" + scanned.failed.joinIntoString ("; "));

                // 뒤에서 띄우기 (안드로이드 기본): 넣는 순간 화면이 멈추지 않고, 다 뜨면 붙어서 소리가 난다
               #if JUCE_MODAL_LOOPS_PERMITTED
                if (! scanned.found.isEmpty())
                {
                    bridge::BridgeFormat::asyncCreation = true;
                    juce::String loadedName, loadedError;
                    bridge::BridgeFormat::onLoaded = [&] (const juce::String& n, const juce::String& e) { loadedName = n; loadedError = e; };
                    const auto t0 = juce::Time::getMillisecondCounterHiRes();
                    auto* at = session.addPluginTrack (scanned.found[0]);
                    const auto took = juce::Time::getMillisecondCounterHiRes() - t0;
                    auto* aext = at != nullptr ? dynamic_cast<te::ExternalPlugin*> (session.instrumentOf (*at)) : nullptr;
                    check (aext != nullptr && took < 500.0 && aext->isInitialisingAsync(),
                           "adding a bridged plug-in returns at once while it starts in the background (" + juce::String (took, 0) + " ms)");
                    for (int i = 0; i < 600 && aext != nullptr && aext->getAudioPluginInstance() == nullptr; ++i)
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
                    check (aext != nullptr && dynamic_cast<bridge::BridgedInstance*> (aext->getAudioPluginInstance()) != nullptr
                               && loadedName == "PDTestSynth" && loadedError.isEmpty() && bridge::BridgeFormat::loadingCount.load() == 0,
                           "the background plug-in attaches when it is ready and says so (" + loadedError + ")");
                    if (at != nullptr && aext != nullptr && aext->getAudioPluginInstance() != nullptr)
                    {
                        auto* clip = session.createClip (*at, 0.0, 2.0);
                        clip->getSequence().addNote (60, beatPos (0.0), beatLen (1.5), 110, 0, nullptr);
                        session.setSolo (*at, true);
                        session.setLoopRange (0.0, 2.0);
                        const auto b = test::renderToBuffer (session, sr, true);
                        check (b.getNumSamples() > 0 && b.getMagnitude (0, b.getNumSamples()) > 0.05f, "the background-loaded plug-in plays");
                        session.setSolo (*at, false);
                    }
                    if (at != nullptr)
                        session.deleteTrack (*at);
                    bridge::BridgeFormat::onLoaded = nullptr;
                    bridge::BridgeFormat::asyncCreation = false;
                }
               #endif

                // 같은 브리지 프로세스에 플러그인 여럿 (Wine 에서 메모리 아끼기): 이 시험에서는 이 기기 런타임도 묶는다
                {
                   #if JUCE_WINDOWS
                    _putenv_s ("PD_BRIDGE_SHARE_ALL", "1");
                   #else
                    ::setenv ("PD_BRIDGE_SHARE_ALL", "1", 1);
                   #endif
                }
                auto* t = scanned.found.isEmpty() ? nullptr : session.addPluginTrack (scanned.found[0]);
                auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session.instrumentOf (*t)) : nullptr;
                auto* inst = ext != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) : nullptr;
                if (check (inst != nullptr && inst->isAlive() && inst->getParameters().size() >= 2,
                           "bridged synth loads in its own process (" + session.lastPluginError() + ")"))
                {
                    check (session.programNames (*ext) == juce::StringArray { "Init", "Soft", "Loud" }, "bridged programs are listed");
                    check (session.instrumentLabel (*t) == "PDTestSynth", "track shows the bridged synth name");

                    auto* clip = session.createClip (*t, 0.0, 4.0);
                    for (int i = 0; i < 4; ++i)
                        clip->getSequence().addNote (57 + i * 2, beatPos (i * 1.0), beatLen (0.8), 110, 0, nullptr);
                    session.setSolo (*t, true);
                    session.setLoopRange (0.0, 4.0);

                    const auto peakOf = [] (const juce::AudioBuffer<float>& b) { return b.getNumSamples() > 0 ? b.getMagnitude (0, b.getNumSamples()) : 0.0f; };
                    const auto a = test::renderToBuffer (session, sr, true);
                    // Gain 0.5 × 벨로시티(110/127) × 0.5 ≈ 0.217, 트랙 팬(가운데, -3 dB)을 거쳐 ≈ 0.153
                    check (peakOf (a) > 0.13f && peakOf (a) < 0.18f && test::rms (a) > 0.03f,
                           "bridged synth renders the notes (peak " + juce::String (peakOf (a), 3) + ")");

                    te::AutomatableParameter* gain = nullptr;
                    for (auto* p : ext->getAutomatableParameters())
                        if (p->getParameterName() == "Gain")
                            gain = p;

                    if (check (gain != nullptr, "bridged parameters are visible to the engine"))
                    {
                        gain->setParameter (0.0f, juce::sendNotificationSync);
                        check (peakOf (test::renderToBuffer (session, sr, true)) < 1.0e-4f, "setting Gain to 0 through the bridge silences it");
                        gain->setParameter (1.0f, juce::sendNotificationSync);
                        const auto loud = peakOf (test::renderToBuffer (session, sr, true));
                        check (loud > 0.26f && loud < 0.36f, "Gain 1.0 doubles the level (peak " + juce::String (loud, 3) + ")");

                        session.setProgram (*ext, 1);
                        juce::Thread::sleep (300);
                        check (session.currentProgram (*ext) == 1 && std::abs (gain->getCurrentValue() - 0.2f) < 0.01f,
                               "program change on the plug-in side comes back (Gain " + juce::String (gain->getCurrentValue(), 3) + ")");
                    }

                    // 한 블록 늦게 받아 쓰기 (Wine · Box64 길): 오디오 스레드가 기다리지 않고, 지연으로 알리고, 소리는 그대로 나온다
                    {
                        inst->setPipelined (true);
                        inst->setNonRealtime (false);
                        const auto oldLatency = inst->getLatencySamples();
                        inst->prepareToPlay (44100.0, 512);
                        const auto ahead = inst->anticipationSamples();
                        check (ahead >= 1024 && inst->getLatencySamples() == oldLatency + ahead,
                               "the bridged path reports its look-ahead as latency (" + juce::String (inst->getLatencySamples()) + ", ahead "
                                   + juce::String (ahead) + ")");
                        juce::AudioBuffer<float> block (2, 512);
                        float peak = 0.0f;
                        double worstMs = 0.0;
                        const auto lateBefore = inst->numLateBlocks();
                        for (int b = 0; b < 60; ++b)
                        {
                            juce::MidiBuffer m;
                            if (b == 0)
                                m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 10);
                            if (b == 40)
                                m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                            block.clear();
                            const auto t0 = juce::Time::getMillisecondCounterHiRes();
                            inst->processBlock (block, m);
                            worstMs = juce::jmax (worstMs, juce::Time::getMillisecondCounterHiRes() - t0);
                            if (b >= 1)
                                peak = juce::jmax (peak, block.getMagnitude (0, 512));
                            juce::Thread::sleep (11); // 블록 길이(11.6 ms)만큼 쉰다: 그동안 호스트가 처리한다
                        }
                        check (peak > 0.05f, "the one-block-late path plays the note (peak " + juce::String (peak, 3) + ")");
                        check (worstMs < 2.0, "the audio thread never waits for the bridge (" + juce::String (worstMs, 2) + " ms worst)");
                        check (inst->numLateBlocks() - lateBefore <= 2, "the bridge keeps up one block behind (" + juce::String (inst->numLateBlocks() - lateBefore) + " late)");

                        // 재생 중 미리 처리: 소리가 알린 지연만큼 정확히 늦게 나오고, 브리지가 잠깐 멈춰도(블록 세 개 동안 답이 없음)
                        // 끊기지 않고, 밀린 블록은 한꺼번에 따라잡는다
                        struct FakeHead : juce::AudioPlayHead
                        {
                            juce::int64 at = 0;
                            juce::Optional<PositionInfo> getPosition() const override
                            {
                                PositionInfo p;
                                p.setIsPlaying (true);
                                p.setBpm (120.0);
                                p.setTimeInSamples (at);
                                p.setTimeInSeconds ((double) at / 44100.0);
                                p.setPpqPosition ((double) at / 44100.0 * 2.0);
                                return p;
                            }
                        } head;
                        inst->setPlayHead (&head);
                        inst->prepareToPlay (44100.0, 512);
                        const auto delay = inst->getLatencySamples(); // 플러그인 자체 지연 + 미리 처리
                        juce::AudioBuffer<float> all (1, 512 * 80);
                        all.clear();
                        const auto lateBefore2 = inst->numLateBlocks();
                        double worst2 = 0.0;
                        for (int b = 0; b < 80; ++b)
                        {
                            juce::MidiBuffer m;
                            if (b == 4)
                                m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 100);
                            if (b == 60)
                                m.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                            block.clear();
                            const auto t0 = juce::Time::getMillisecondCounterHiRes();
                            inst->processBlock (block, m);
                            worst2 = juce::jmax (worst2, juce::Time::getMillisecondCounterHiRes() - t0);
                            all.copyFrom (0, b * 512, block, 0, 0, 512);
                            head.at += 512;
                            // 20~22 번째 블록: 브리지가 멈춘 것처럼 (오디오 스레드가 빨리 돈다) → 미리 받아 둔 것으로 버틴다
                            juce::Thread::sleep (b >= 20 && b <= 22 ? 0 : 11);
                        }
                        inst->setPlayHead (nullptr);
                        int first = -1;
                        for (int i = 0; i < all.getNumSamples() && first < 0; ++i)
                            if (std::abs (all.getSample (0, i)) > 0.01f)
                                first = i;
                        const auto expected = 4 * 512 + 100 + delay;
                        check (first >= expected - 8 && first <= expected + 64,
                               "look-ahead keeps the note on time (" + juce::String (first) + " vs " + juce::String (expected) + ")");
                        int silentRuns = 0;
                        for (int b = expected / 512 + 2; b < 58; ++b)
                            if (all.getMagnitude (0, b * 512, 512) < 0.01f)
                                ++silentRuns;
                        check (silentRuns == 0 && inst->numLateBlocks() - lateBefore2 <= 1,
                               "a short stall does not cut the sound (" + juce::String (silentRuns) + " silent blocks, "
                                   + juce::String (inst->numLateBlocks() - lateBefore2) + " late)");
                        check (worst2 < 2.0, "the audio thread still never waits (" + juce::String (worst2, 2) + " ms worst)");

                        // 녹음 대기(직접 연주): 지연이 한 블록으로 줄어든다
                        check (inst->setLivePlaying (true) && inst->getLatencySamples() == oldLatency + 512,
                               "a live (armed) track gets the short path (" + juce::String (inst->getLatencySamples()) + ")");
                        inst->setLivePlaying (false);
                        inst->setNonRealtime (true);
                        inst->setPipelined (false);
                        inst->prepareToPlay (44100.0, 512);
                    }

                    // 둘째 플러그인은 같은 프로세스에 연결만 하나 더 (새 프로세스 없이), 따로 소리를 내고, 하나를 지워도 다른 쪽은 산다
                    {
                        auto* t2 = session.addPluginTrack (scanned.found[0]);
                        auto* e2 = t2 != nullptr ? dynamic_cast<te::ExternalPlugin*> (session.instrumentOf (*t2)) : nullptr;
                        auto* i2 = e2 != nullptr ? dynamic_cast<bridge::BridgedInstance*> (e2->getAudioPluginInstance()) : nullptr;
                        check (i2 != nullptr && i2->isAlive() && i2->sharedSessions() == 2 && inst->sharedSessions() == 2,
                               "a second bridged plug-in joins the same host process (" + juce::String (i2 != nullptr ? i2->sharedSessions() : -1) + ")");
                        if (i2 != nullptr)
                        {
                            auto* c2 = session.createClip (*t2, 0.0, 4.0);
                            c2->getSequence().addNote (64, beatPos (0.0), beatLen (2.0), 110, 0, nullptr);
                            session.setSolo (*t, false);
                            session.setSolo (*t2, true);
                            check (peakOf (test::renderToBuffer (session, sr, true)) > 0.05f, "the second plug-in in the shared process plays on its own");
                            session.setSolo (*t2, false);
                            session.deleteTrack (*t2);
                            juce::Thread::sleep (300);
                            session.setSolo (*t, true);
                            const auto peakAfter = peakOf (test::renderToBuffer (session, sr, true));
                            check (inst->isAlive() && peakAfter > 0.02f,
                                   "removing one plug-in leaves the other running in the shared process (alive "
                                       + juce::String (inst->isAlive() ? "yes" : "no") + ", sessions " + juce::String (inst->sharedSessions())
                                       + ", peak " + juce::String (peakAfter, 3) + ")");
                        }
                    }
                    {
                   #if JUCE_WINDOWS
                    _putenv_s ("PD_BRIDGE_SHARE_ALL", "0");
                   #else
                    ::setenv ("PD_BRIDGE_SHARE_ALL", "0", 1);
                   #endif
                }

                    // 지울 때 화면은 그 프로세스가 끝나기를 기다리지 않는다 (0.7초 뒤에야 말을 듣는 프로세스로 본다)
                    {
                        juce::String error;
                        auto alone = session.engine().getPluginManager().pluginFormatManager.createPluginInstance (scanned.found[0], 44100.0, 512, error);
                        auto* bridged = dynamic_cast<bridge::BridgedInstance*> (alone.get());
                        bridge::waitForLeavingHosts (3000);
                        if (bridged != nullptr)
                            bridged->holdHostForTesting (700);
                        juce::Thread::sleep (50);
                        const auto from = juce::Time::getMillisecondCounterHiRes();
                        alone.reset();
                        const auto took = juce::Time::getMillisecondCounterHiRes() - from;
                        const auto leaving = ! bridge::waitForLeavingHosts (0), gone = bridge::waitForLeavingHosts (3000);
                        check (bridged != nullptr && took < 300.0 && leaving && gone,
                               "removing a bridged plug-in does not hold up the screen until its process ends (" + juce::String (took, 0) + " ms, ended after "
                                   + juce::String (juce::Time::getMillisecondCounterHiRes() - from, 0) + " ms) " + error);
                    }

                    check (inst->showRemoteEditor(), "plug-in window opens in the bridge process");
                    check (inst->numLateBlocks() == 0, "offline render never waited too long ("
                                                       + juce::String (inst->numLateBlocks()) + " late blocks)");

                    // 상태 다시 쓰기: 바뀐 것이 없으면 호스트에 묻지 않고, 손잡이를 바꾸면 새 상태를 받는다
                    if (auto* gain = [&]() -> te::AutomatableParameter*
                        {
                            for (auto* p : ext->getAutomatableParameters())
                                if (p->getParameterName() == "Gain")
                                    return p;
                            return nullptr;
                        }())
                    {
                        const auto original = gain->getCurrentValue();
                        juce::MemoryBlock a, b, c;
                        gain->setParameter (0.7f, juce::sendNotificationSync);
                        juce::ignoreUnused (test::renderToBuffer (session, sr, true)); // 바꾼 값이 플러그인에 닿게
                        inst->getStateInformation (a);
                        inst->getStateInformation (b);
                        gain->setParameter (original, juce::sendNotificationSync);
                        juce::ignoreUnused (test::renderToBuffer (session, sr, true));
                        inst->getStateInformation (c);
                        check (a.getSize() > 0 && a == b && ! (a == c), "a bridged plug-in's state is reused until something changes, then read again");
                    }

                    // 답이 없는 플러그인: 화면 스레드는 정한 만큼만 기다리고 지난번 상태를 쓴다. 늦게 온 답도 버리지 않는다
                    // (미디어텍 태블릿: 멈춘 플러그인의 상태를 10초 기다리다 앱이 '응답 없음' 으로 닫혔다)
                    {
                        auto* gain = inst->getParameters()[0];
                        for (auto* p : inst->getParameters())
                            if (p->getName (32) == "Gain")
                                gain = p;
                        const auto original = gain->getValue();
                        const auto patience = bridge::BridgedInstance::uiPatienceMs.exchange (500);
                        const auto playBlocks = [inst] (int blocks)
                        {
                            juce::AudioBuffer<float> block (2, 512);
                            auto peak = 0.0f;
                            for (int b = 0; b < blocks; ++b)
                            {
                                juce::MidiBuffer m;
                                if (b == 0)
                                    m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 110), 0);
                                block.clear();
                                inst->processBlock (block, m);
                                peak = juce::jmax (peak, block.getMagnitude (0, 512));
                                juce::Thread::sleep (2);
                            }
                            return peak;
                        };
                        const auto waitFor = [] (const std::function<bool()>& done, int ms)
                        {
                            const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
                            while (! done() && juce::Time::getMillisecondCounter() < until)
                                test::pumpMessages (10);
                            return done();
                        };
                        const auto timed = [] (const std::function<void()>& fn)
                        {
                            const auto start = juce::Time::getMillisecondCounterHiRes();
                            fn();
                            return juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - start);
                        };
                        inst->prepareToPlay (44100.0, 512);
                        juce::MemoryBlock before, during, after;
                        inst->getStateInformation (before);
                        inst->holdHostForTesting (2500);
                        gain->setValue (original > 0.5f ? 0.25f : 0.75f);
                        playBlocks (4); // 소리 쪽은 멈추지 않는다: 바꾼 값이 플러그인에 닿는다
                        const auto first = timed ([&] { inst->getStateInformation (during); });
                        const auto quick = timed ([&] { inst->getStateInformation (after); gain->getText (0.5f, 32); });
                        check (first >= 450 && first < 1500 && quick < 450 && during == before && inst->isAlive() && ! inst->isAnswering(),
                               "a bridged plug-in that does not answer holds the app up only briefly, once (" + juce::String (first) + " ms, then "
                                   + juce::String (quick) + " ms), and its last known state is kept");
                        const auto arrived = waitFor ([&] { return inst->isAnswering() && ! inst->isStatePending(); }, 8000);
                        {
                            const bridge::StatePatience noWaiting (0);
                            inst->getStateInformation (after);
                        }
                        check (arrived && ! (after == before), "the state that arrives late is used for the next save");

                        inst->refreshState();
                        const auto noWait = timed ([&] { const bridge::StatePatience noWaiting (0); inst->getStateInformation (during); });
                        check (noWait < 50, "autosave takes what has been asked for before without waiting (" + juce::String (noWait) + " ms)");

                        // 준비(prepare)가 늦어도 끝나면 소리가 난다
                        waitFor ([&] { return ! inst->isStatePending(); }, 4000);
                        bridge::BridgedInstance::uiPatienceMs = 450;
                        inst->holdHostForTesting (1200);
                        const auto prepareMs = timed ([&] { inst->prepareToPlay (44100.0, 512); });
                        const auto tooEarly = playBlocks (6);
                        waitFor ([&] { return inst->isAnswering(); }, 8000);
                        test::pumpMessages (60);
                        const auto later = playBlocks (20);
                        check (prepareMs < 1000 && tooEarly < 1.0e-6f && later > 0.02f,
                               "a plug-in that gets ready late plays from then on (" + juce::String (prepareMs) + " ms, peak " + juce::String (tooEarly, 3)
                                   + " -> " + juce::String (later, 3) + ")");
                        bridge::BridgedInstance::uiPatienceMs = patience;
                        gain->setValue (original);
                        playBlocks (4);
                        inst->releaseResources();
                    }

                    // 저장하고 다시 열면 새 프로세스에서 상태가 돌아온다.
                    const auto trackName = t->getName();
                    check (session.save(), "save project with a bridged plug-in");
                    check (session.open (session.currentFile()), "reopen project with a bridged plug-in");
                    te::AudioTrack* again = nullptr;
                    for (auto* tr : session.tracks())
                        if (tr->getName() == trackName)
                            again = tr;
                    auto* ext2 = again != nullptr ? dynamic_cast<te::ExternalPlugin*> (session.instrumentOf (*again)) : nullptr;
                    auto* inst2 = ext2 != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext2->getAudioPluginInstance()) : nullptr;
                    float restoredGain = -1.0f;
                    if (ext2 != nullptr)
                        for (auto* p : ext2->getAutomatableParameters())
                            if (p->getParameterName() == "Gain")
                                restoredGain = p->getCurrentValue();
                    check (inst2 != nullptr && inst2->isAlive() && std::abs (restoredGain - 0.2f) < 0.01f,
                           "bridged plug-in state survives save/load (Gain " + juce::String (restoredGain, 3) + ")");

                    // 플러그인 프로세스가 죽어도 DAW는 살아 있고, 그 트랙만 조용해진다.
                    if (inst2 != nullptr)
                    {
                        inst2->killHost();
                        juce::Thread::sleep (200);
                        const auto dead = test::renderToBuffer (session, sr, true);
                        check (! inst2->isAlive() && dead.getNumSamples() > 0 && peakOf (dead) < 1.0e-6f,
                               "a crashed bridge process only silences its own track");
                        session.setSolo (*again, false);
                        check (peakOf (test::renderToBuffer (session, sr, true)) > 0.01f, "other tracks keep playing after the crash");

                        // 꺼진 플러그인은 저절로 다시 켜진다 (마지막 설정으로). 자꾸 꺼지면 5분에 두 번까지만
                        const auto gainNow = [ext2]
                        {
                            for (auto* p : ext2->getAutomatableParameters())
                                if (p->getParameterName() == "Gain")
                                    return p->getCurrentValue();
                            return -1.0f;
                        };
                        const auto live = [ext2] { return dynamic_cast<bridge::BridgedInstance*> (ext2->getAudioPluginInstance()); };
                        const auto undoBefore = session.undoManager().getUndoDescriptions().size();
                        session.pollBridged();
                        test::pumpMessages (300); // 옛 인스턴스가 지워진다
                        session.setSolo (*again, true);
                        const auto back = live() != nullptr && live()->isAlive() ? peakOf (test::renderToBuffer (session, sr, true)) : 0.0f;
                        check (back > 0.01f && std::abs (gainNow() - 0.2f) < 0.01f && session.undoManager().getUndoDescriptions().size() == undoBefore,
                               "a bridged plug-in that ended is started again by itself with its settings (peak " + juce::String (back, 3) + ", Gain "
                                   + juce::String (gainNow(), 3) + ")");
                        const auto endAndPoll = [&]
                        {
                            if (live() == nullptr)
                                return false;
                            live()->killHost();
                            juce::Thread::sleep (100);
                            session.pollBridged();
                            test::pumpMessages (300);
                            return live() != nullptr && live()->isAlive();
                        };
                        const auto second = endAndPoll(), third = endAndPoll();
                        check (second && ! third, "a plug-in that keeps ending is not started over and over");
                        session.restartBridged (*ext2);
                        check (live() != nullptr && live()->isAlive() && std::abs (gainNow() - 0.2f) < 0.01f, "it can still be started again by hand");
                        session.setSolo (*again, false);
                        session.deleteTrack (*again);
                    }
                }
                else if (t != nullptr)
                {
                    session.deleteTrack (*t);
                }
            }

            session.setLoopRange (0.0, 16.0);
            session.undoManager().clearUndoHistory();

           #if JUCE_LINUX
            // Wine 런타임 준비 (box64 + Wine 검증에서 찾은 것): XDG_RUNTIME_DIR이 없으면 런타임 안에 만들어 넘기고,
            // Serum 데이터 폴더를 앱 프리셋 폴더에 잇는다 (이미 진짜 폴더가 있으면 그대로)
            {
                const auto rtRoot = test::freshFolder ("wine-rt");
                const auto user = rtRoot.getChildFile ("prefix/drive_c/users/tester");
                user.createDirectory();
                rtRoot.getChildFile ("prefix/drive_c/users/Public").createDirectory();
                bridge::Runtime rt;
                rt.windowsPaths = true;
                rt.root = rtRoot;
                rt.env.add ("WINEPREFIX=" + rtRoot.getChildFile ("prefix").getFullPathName());
                const juce::String oldXdg = juce::SystemStats::getEnvironmentVariable ("XDG_RUNTIME_DIR", {});
                ::setenv ("XDG_RUNTIME_DIR", "/nonexistent-run-dir", 1);
                const auto cmd = rt.programCommand ({ "true" });
                ::setenv ("XDG_RUNTIME_DIR", oldXdg.toRawUTF8(), 1);
                const auto link = user.getChildFile ("Documents/Xfer/Serum 2 Presets");
                check (cmd.contains ("XDG_RUNTIME_DIR=" + rtRoot.getChildFile ("run").getFullPathName()) && rtRoot.getChildFile ("run").isDirectory(),
                       "a Wine runtime gets its own XDG_RUNTIME_DIR when the system one is missing (Wine 9 crashes without it)");
                check (link.isSymbolicLink() && link.getLinkedTarget() == folders::presets ("Serum 2")
                           && ! rtRoot.getChildFile ("prefix/drive_c/users/Public/Documents").exists(),
                       "the Serum 2 data folder in the Wine prefix opens the app's Presets/Serum 2 folder");
                rtRoot.deleteRecursively();
            }
           #endif

           #if JUCE_LINUX
            // 런타임 묶음: zip 안의 runtime.json(환경 변수·실행기·호스트)으로 브리지를 띄운다.
            // (안드로이드의 Wine + Box64 묶음과 같은 방식. 여기선 리눅스용 호스트를 env로 감싸 실행)
            if (vst.exists())
            {
                const auto runtimes = test::freshFolder ("runtimes");
                ::setenv ("POCKETDAW_RUNTIMES", runtimes.getFullPathName().toRawUTF8(), 1);

                juce::MemoryOutputStream zipData;
                {
                    juce::ZipFile::Builder builder;
                    const auto manifest = runtimes.getSiblingFile ("runtime.json");
                    manifest.replaceWithText (R"({ "id": "test-manifest", "name": "Manifest test",
                                                   "host": "{appDir}/PocketDAWBridge",
                                                   "env": { "POCKETDAW_RUNTIME_TEST": "{root}", "WINEDEBUG": "-all" },
                                                   "requires": ["{appDir}/PocketDAWBridge"],
                                                   "patchRoot": ["bin/fake-box64"] })");
                    builder.addFile (manifest, 9, "pack/runtime.json");
                    // 실행 파일 안의 자리표시 경로가 설치 경로로 바뀌는지 (Box64의 ELF 인터프리터 경로처럼)
                    const auto fake = runtimes.getSiblingFile ("fake-box64");
                    fake.replaceWithText (juce::String ("ELF...") + bridge::rootPlaceholder + "/aarch64/ld-linux-aarch64.so.1" + juce::String::charToString (0) + "...");
                    builder.addFile (fake, 9, "pack/bin/fake-box64");
                    builder.writeToStream (zipData, nullptr);
                    manifest.deleteFile();
                    fake.deleteFile();
                }

                juce::MemoryInputStream in (zipData.getData(), zipData.getDataSize(), false);
                juce::String error;
                const auto id = bridge::installRuntime (in, "Test pack", error);
                const auto installed = bridge::findRuntime ("test-manifest");
                check (id == "test-manifest" && installed && installed->isAvailable() && installed->env.size() == 2
                           && installed->root == runtimes.getChildFile ("Test pack"),
                       "runtime pack installs from a zip and its runtime.json is read " + error);
                {
                    const auto patched = runtimes.getChildFile ("Test pack/bin/fake-box64").loadFileAsString();
                    const auto expected = runtimes.getChildFile ("Test pack").getFullPathName();
                    check (! patched.contains ("placeholder") && patched.contains (expected + "/")
                               && patched.contains ("/aarch64/ld-linux-aarch64.so.1"),
                           "placeholder paths inside runtime binaries are patched to the install folder");
                }

                if (installed && installed->isAvailable())
                {
                    const auto found = bridge::scan (session.engine(), *installed, vst);
                    auto* t = found.found.isEmpty() ? nullptr : session.addPluginTrack (found.found[0]);
                    check (t != nullptr && found.found[0].fileOrIdentifier.startsWith ("bridge:test-manifest|"),
                           "a plug-in loads through the runtime pack's launcher " + session.lastPluginError());
                    if (t != nullptr)
                    {
                        auto* clip = session.createClip (*t, 0.0, 4.0);
                        clip->getSequence().addNote (60, beatPos (0.0), beatLen (2.0), 110, 0, nullptr);
                        session.setSolo (*t, true);
                        session.setLoopRange (0.0, 4.0);
                        check (test::rms (test::renderToBuffer (session, sr, true)) > 0.01f, "runtime pack plug-in makes sound");
                        session.deleteTrack (*t);
                    }
                }

                // 런타임을 새 판으로 갈아도 깔아 둔 Windows 플러그인(접두)은 그대로여야 하고, 열려 있는 플러그인의 발밑을 갈면 안 된다
                {
                    const auto install = [&] (juce::String& why)
                    {
                        juce::MemoryInputStream zip (zipData.getData(), zipData.getDataSize(), false);
                        return bridge::installRuntime (zip, "Update pack", why);
                    };
                    juce::String why;
                    const auto pack = runtimes.getChildFile ("Update pack");
                    const auto firstId = install (why);
                    const auto mine = pack.getChildFile ("prefix/drive_c/Program Files/Common Files/VST3/Mine.vst3");
                    mine.create();
                    pack.getChildFile ("home").createDirectory();
                    pack.getChildFile ("home/keep.txt").replaceWithText ("mine");
                    pack.getChildFile ("left-over.txt").create();

                    bridge::Runtime running;
                    running.root = pack;
                    auto open = bridge::holdRuntime (running); // 플러그인이 열려 있다
                    const auto refused = install (why);
                    check (firstId == "test-manifest" && refused.isEmpty() && why.isNotEmpty() && mine.exists() && pack.getChildFile ("left-over.txt").exists(),
                           "a runtime update does not replace the files under an open Windows plug-in");

                    open.reset(); // 닫았다 (또는 앱을 다시 켰다): 풀어 둔 것으로 갈아 끼운다
                    why.clear();
                    const auto swapped = bridge::swapInRuntime ("Update pack", why);
                    bridge::removeOldRuntimes();
                    const auto leftovers = runtimes.findChildFiles (juce::File::findDirectories, false, "Update pack.*").size();
                    const auto binary = pack.getChildFile ("bin/fake-box64").loadFileAsString();
                    check (swapped == bridge::RuntimeSwap::done && pack.getChildFile ("runtime.json").existsAsFile() && binary.contains (pack.getFullPathName() + "/")
                               && ! pack.getChildFile ("left-over.txt").exists() && mine.exists()
                               && pack.getChildFile ("home/keep.txt").loadFileAsString() == "mine" && leftovers == 0
                               && bridge::swapInRuntime ("Update pack", why) == bridge::RuntimeSwap::nothing,
                           "the update goes in once the plug-in is closed and keeps the installed plug-ins (" + juce::String ((int) swapped) + ", "
                               + juce::String (leftovers) + " left, " + (mine.exists() ? "kept" : "lost") + ") " + why);
                    pack.deleteRecursively();
                }

                // 플러그인 화면(Direct3D)을 그릴 DXVK: GPU 를 보고 고르고, 고른 판의 dll 을 호스트 옆에 둔다
                {
                    const auto gpu = [] (int minor, bool robust)
                    {
                        bridge::GpuInfo g;
                        g.found = true;
                        g.version = (std::uint32_t) ((1 << 22) | (minor << 12));
                        g.robustness2 = robust;
                        return g.dxvk();
                    };
                    check (gpu (3, true) == "2.4.1" && gpu (4, true) == "2.4.1" && gpu (3, false) == "1.10.3" && gpu (1, false) == "1.10.3"
                               && gpu (1, true) == "1.10.3" && gpu (0, false).isEmpty() && bridge::GpuInfo().dxvk().isEmpty(),
                           "the DXVK version follows the GPU driver (Mali has no VK_EXT_robustness2)");

                    bridge::Runtime r;
                    r.root = runtimes.getChildFile ("dxvk-test");
                    r.hostExecutable = r.root.getChildFile ("Host.exe");
                    r.root.createDirectory();
                    const auto beside = r.root.getChildFile ("d3d11.dll");
                    beside.replaceWithText ("as shipped");
                    const auto oldPack = bridge::placeDxvk (r, "1.10.3") == "2.4.1" && beside.loadFileAsString() == "as shipped";
                    for (const auto* v : { "2.4.1", "1.10.3" })
                    {
                        r.root.getChildFile ("dxvk").getChildFile (v).createDirectory();
                        r.root.getChildFile ("dxvk").getChildFile (v).getChildFile ("d3d11.dll").replaceWithText (v);
                    }
                    const auto first = bridge::placeDxvk (r, "1.10.3"), one = beside.loadFileAsString();
                    const auto second = bridge::placeDxvk (r, "2.4.1"), two = beside.loadFileAsString();
                    check (oldPack && first == "1.10.3" && one == "1.10.3" && second == "2.4.1" && two == "2.4.1" && bridge::placeDxvk (r, {}).isEmpty()
                               && bridge::placeDxvk (r, "9.9").isEmpty(),
                           "the chosen DXVK is put next to the plug-in host");
                    r.root.deleteRecursively();
                }

                // 시험용 런타임으로 찾은 플러그인은 목록에서 다시 뺀다 (목록은 기기에 저장되므로, 남겨 두면
                // 런타임이 사라진 뒤에도 브라우저에 떠서 열 수 없는 항목이 된다)
                {
                    auto& known = session.engine().getPluginManager().knownPluginList;
                    for (auto& type : known.getTypes())
                        if (type.fileOrIdentifier.startsWith ("bridge:test-manifest|"))
                            known.removeType (type);
                }
                ::unsetenv ("POCKETDAW_RUNTIMES");
                runtimes.deleteRecursively();
                session.setLoopRange (0.0, 16.0);
                session.undoManager().clearUndoHistory();
            }
           #endif
        }

        //======================================================================
        // 클립 편집 + 되돌리기
        {
            auto& um = session.undoManager();
            auto* bass = session.tracks()[0];
            auto* keys = session.tracks()[1];
            const auto before = bass->getClips().size();

            auto* clip = session.createClip (*bass, 16.0, 4.0);
            check (clip != nullptr && bass->getClips().size() == before + 1, "create clip at bar 5");
            check (session.selectedClip() == clip, "new clip becomes selected");

            session.moveClip (*clip, 20.0, keys);
            clip = session.selectedClip();
            check (clip != nullptr && clip->getTrack() == keys && std::abs (session.clipStartBeat (*clip) - 20.0) < 1.0e-6,
                   "move clip to another track and bar 6");

            session.resizeClip (*clip, 8.0);
            check (std::abs (session.clipLengthBeats (*clip) - 8.0) < 1.0e-6, "resize clip to 2 bars");

            clip->getSequence().addNote (60, beatPos (1.0), beatLen (1.0), 100, 0, &um);
            auto* copy = session.duplicateClip (*clip);
            check (copy != nullptr && std::abs (session.clipStartBeat (*copy) - 28.0) < 1.0e-6
                       && copy->getSequence().getNumNotes() == 1,
                   "duplicate clip lands right after the original with its notes");
            check (session.songLengthBeats() == 36.0, "song length follows the last clip (36 beats)");

            {
                // 마디 지도: 박자 변화가 있는 곡에서 마디 ↔ 박 (박은 언제나 4분음표)
                {
                    const BarMap plain;
                    check (plain.barAt (0.0) == 0 && plain.barAt (3.99) == 0 && plain.barAt (4.0) == 1 && plain.barStart (3) == 12.0
                               && plain.floorToBar (7.0) == 4.0 && plain.ceilToBar (7.0) == 8.0 && plain.ceilToBar (8.0) == 8.0
                               && plain.roundToBar (5.9) == 4.0 && plain.roundToBar (6.1) == 8.0 && plain.isUniform()
                               && plain.barAt (-0.5) == -1 && plain.barStart (-2) == -8.0,
                           "bar map: plain 4/4, also before the song start");

                    // 0마디 4/4, 2마디부터 3/4, 4마디부터 7/8
                    const BarMap map ({ { 4, 7, 8 }, { 0, 4, 4 }, { 2, 3, 4 } });
                    check (map.segments.size() == 3 && map.segments[1].beat == 8.0 && map.segments[2].beat == 14.0,
                           "bar map: changes are sorted and placed on bar lines (" + juce::String (map.segments[1].beat) + ", " + juce::String (map.segments[2].beat) + ")");
                    check (map.barAt (7.99) == 1 && map.barAt (8.0) == 2 && map.barAt (10.9) == 2 && map.barAt (11.0) == 3 && map.barAt (14.0) == 4
                               && map.barAt (17.4) == 4 && map.barAt (17.5) == 5 && map.barStart (5) == 17.5 && map.barStart (3) == 11.0,
                           "bar map: bars follow the changes");
                    check (map.perBarAt (9.0) == 3.0 && map.perBarAt (15.0) == 3.5 && map.unitAt (15.0) == 0.5 && map.unitAt (1.0) == 1.0
                               && map.floorToBar (12.5) == 11.0 && map.ceilToBar (12.5) == 14.0 && map.ceilToBar (14.2) == 17.5,
                           "bar map: bar length and snapping per section");
                    check (map.positionText (0.0) == "1.1.1" && map.positionText (9.5) == "3.2.3" && map.positionText (15.0) == "5.3.1" && map.positionText (17.5) == "6.1.1",
                           "bar map: position text (" + map.positionText (9.5) + ", " + map.positionText (15.0) + ")");
                    int barLines = 0, unitLines = 0;
                    map.forEachLine (0.0, 17.5, true, [&] (double, bool isBar, int) { ++(isBar ? barLines : unitLines); });
                    check (barLines == 5 && unitLines == 3 + 3 + 2 + 2 + 6, "bar map: grid lines (" + juce::String (barLines) + " bars, " + juce::String (unitLines) + " beats)");

                    const BarMap merged ({ { 0, 3, 4 }, { 2, 3, 4 }, { 4, 6, 8 }, { 4, 5, 8 } });
                    check (merged.segments.size() == 2 && merged.segments[1].numerator == 5 && merged.segments[1].beat == 12.0,
                           "bar map: a change that changes nothing is ignored and the last one on a bar wins");
                    const BarMap late ({ { 3, 6, 8 } });
                    check (late.segments.size() == 2 && late.segments[0].numerator == 4 && late.segments[1].beat == 12.0, "bar map: starts in 4/4 when nothing is set for the first bar");
                }

                // 입력 모니터 다리: 48k 로 들어온 사인파를 44.1k 재생 쪽으로 끊김 없이 넘긴다 (두 장치의 블록 크기도 다르다)
                {
                    auto& bus = InputMonitorBus::shared();
                    bus.setActive (1);
                    bus.reset();
                    const double inRate = 48000.0, outRate = 44100.0, freq = 440.0;
                    std::vector<float> in (480), out;
                    juce::int64 inPos = 0;
                    double tIn = 0.0, tOut = 0.0;
                    while (tOut < 3.0)
                    {
                        if (tIn <= tOut)
                        {
                            for (size_t i = 0; i < in.size(); ++i)
                                in[i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * freq * (double) (inPos + (juce::int64) i) / inRate);
                            inPos += (juce::int64) in.size();
                            bus.push (in.data(), in.data(), (int) in.size(), inRate);
                            tIn += in.size() / inRate;
                        }
                        else
                        {
                            float block[512] = {};
                            bus.pull (block, nullptr, 512, outRate);
                            out.insert (out.end(), block, block + 512);
                            tOut += 512 / outRate;
                        }
                    }
                    size_t first = 0;
                    while (first < out.size() && out[first] == 0.0f)
                        ++first;
                    // 소리가 나기 시작하고 조금 뒤부터 1초를 본다
                    const auto from = first + 4096, to = from + (size_t) outRate;
                    float peak = 0.0f, maxStep = 0.0f;
                    int crossings = 0;
                    if (to < out.size())
                        for (size_t i = from; i < to; ++i)
                        {
                            peak = juce::jmax (peak, std::abs (out[i]));
                            maxStep = juce::jmax (maxStep, std::abs (out[i + 1] - out[i]));
                            if (out[i] < 0.0f && out[i + 1] >= 0.0f)
                                ++crossings;
                        }
                    const auto smooth = 0.5f * (float) (juce::MathConstants<double>::twoPi * freq / outRate) * 1.25f;
                    check (to < out.size() && first > 0 && first < 4096 && peak > 0.48f && peak < 0.51f && maxStep < smooth
                               && std::abs (crossings - 440) <= 3 && bus.underruns() == 0,
                           "the input monitor bridge resamples 48k input to 44.1k without gaps or clicks (starts after "
                               + juce::String ((int) first) + " samples, " + juce::String (crossings) + " Hz, step "
                               + juce::String (maxStep / smooth, 2) + ", peak " + juce::String (peak, 3) + ")");

                    // 입력이 끊기면 조용해졌다가, 다시 들어오면 이어진다 (바닥날 때마다 여유를 늘린다)
                    float gap[512] = {};
                    for (int i = 0; i < 8; ++i)
                        bus.pull (gap, nullptr, 512, outRate);
                    std::fill (std::begin (gap), std::end (gap), 0.0f);
                    bus.pull (gap, nullptr, 512, outRate);
                    float gapPeak = 0.0f;
                    for (auto v : gap)
                        gapPeak = juce::jmax (gapPeak, std::abs (v));
                    float after = 0.0f;
                    for (int i = 0; i < 40; ++i)
                    {
                        bus.push (in.data(), in.data(), (int) in.size(), inRate);
                        float block[441] = {};
                        bus.pull (block, nullptr, 441, outRate);
                        for (auto v : block)
                            after = juce::jmax (after, std::abs (v));
                    }
                    check (gapPeak == 0.0f && bus.underruns() >= 1 && after > 0.4f, "it goes quiet when the input stops and picks up again");
                    bus.setActive (0);
                    bus.reset();
                }

                // 튜너: 사인파의 음높이를 1센트 안쪽으로 잰다 (배음이 섞여도 기본음을 잡는다)
                Tuner tuner;
                const auto feedTone = [&] (double hz, double rate, bool harmonics)
                {
                    std::vector<float> buf (8192);
                    for (size_t i = 0; i < buf.size(); ++i)
                    {
                        const auto t = (double) i / rate;
                        auto v = std::sin (juce::MathConstants<double>::twoPi * hz * t);
                        if (harmonics)
                            v = 0.6 * v + 0.3 * std::sin (juce::MathConstants<double>::twoPi * hz * 2.0 * t) + 0.2 * std::sin (juce::MathConstants<double>::twoPi * hz * 3.0 * t);
                        buf[i] = (float) (0.5 * v);
                    }
                    tuner.feed (buf.data(), (int) buf.size(), rate);
                    return tuner.read();
                };
                auto r = feedTone (440.0, 48000.0, false);
                check (r.valid && r.midiNote == 69 && std::abs (r.cents) < 1.0, "tuner reads A 440 (" + juce::String (r.hz, 2) + " Hz, " + juce::String (r.cents, 2) + " cents)");
                r = feedTone (82.41 * std::pow (2.0, 20.0 / 1200.0), 44100.0, true);
                check (r.valid && r.midiNote == 40 && std::abs (r.cents - 20.0) < 2.0, "a low E string 20 cents sharp, with overtones (" + juce::String (r.cents, 1) + ")");
                std::vector<float> quiet (8192, 0.0f);
                tuner.feed (quiet.data(), (int) quiet.size(), 44100.0);
                check (! tuner.read().valid, "silence gives no reading");
            }

            {
                // 템포 트랙: 곡 중간에 템포를 바꿔도 리전은 박 자리를 지키고, 그 뒤 구간만 길이(초)가 달라진다
                const auto startBeat = session.clipStartBeat (*copy), lengthBeats = session.clipLengthBeats (*copy);
                const auto baseBpm = session.bpm();
                const auto secondsBefore = session.beatsToSeconds (32.0) - session.beatsToSeconds (16.0);
                const auto index = session.addTempoPoint (16.0, baseBpm * 2.0);
                check (index == 1 && session.tempoPoints().size() == 2 && std::abs (session.bpmAt (20.0) - baseBpm * 2.0) < 1.0e-6
                           && std::abs (session.bpmAt (8.0) - baseBpm) < 1.0e-6,
                       "add a tempo change at bar 5: the tempo doubles from there on");
                check (std::abs (session.clipStartBeat (*copy) - startBeat) < 1.0e-6 && std::abs (session.clipLengthBeats (*copy) - lengthBeats) < 1.0e-6,
                       "regions keep their bar positions when the tempo map changes");
                const auto secondsAfter = session.beatsToSeconds (32.0) - session.beatsToSeconds (16.0);
                check (std::abs (secondsAfter - secondsBefore * 0.5) < 1.0e-3, "bars after the change take half as long ("
                           + juce::String (secondsBefore, 3) + " -> " + juce::String (secondsAfter, 3) + " s)");
                session.setTempoPoint (index, 24.0, baseBpm * 2.0);
                check (std::abs (session.tempoPoints()[1].beat - 24.0) < 1.0e-6 && std::abs (session.clipStartBeat (*copy) - startBeat) < 1.0e-6,
                       "move the tempo change to bar 7");
                session.removeTempoPoint (index);
                check (session.tempoPoints().size() == 1 && std::abs (session.clipStartBeat (*copy) - startBeat) < 1.0e-6
                           && std::abs ((session.beatsToSeconds (32.0) - session.beatsToSeconds (16.0)) - secondsBefore) < 1.0e-3,
                       "remove it: timing and regions are back");
                session.removeTempoPoint (0);
                check (session.tempoPoints().size() == 1, "the first tempo cannot be removed");
                um.undo();
                um.undo();
                um.undo();

                session.setKey (9, true);
                check (session.keyName() == "Am", "set the project key (Am)");
                um.undo();
                check (session.keyName() == "C", "undo returns to C");
            }

            {
                // 리전 반복·음소거·색: 모두 되돌리기 한 번으로 돌아온다
                const auto clipsBefore = keys->getClips().size();
                auto* last = session.repeatClip (*copy, 3);
                check (last != nullptr && keys->getClips().size() == clipsBefore + 3
                           && std::abs (session.clipStartBeat (*last) - (28.0 + 8.0 * 3.0)) < 1.0e-6 && dynamic_cast<te::MidiClip*> (last)->getSequence().getNumNotes() == 1,
                       "repeat a region three times: copies follow one another with their notes");
                um.undo();
                check (keys->getClips().size() == clipsBefore, "one undo removes all the repeats");

                session.setClipMuted (*copy, true);
                check (session.isClipMuted (*copy), "mute a region");
                um.undo();
                check (! session.isClipMuted (*copy), "undo unmutes it");

                check (session.clipColour (*copy).isTransparent(), "a region follows its track colour by default");
                session.setClipColour (*copy, Session::palette()[4]);
                check (session.clipColour (*copy) == Session::palette()[4], "give a region its own colour");
                session.setClipColour (*copy, {});
                check (session.clipColour (*copy).isTransparent(), "and let it follow the track again");
                um.undo();
                um.undo();
            }

            auto* tail = session.splitClip (*clip, 22.0);
            check (tail != nullptr && keys->getClips().size() == 4 && std::abs (session.clipStartBeat (*tail) - 22.0) < 1.0e-6,
                   "split a clip at a beat");
            // 나눈 뒤쪽 조각: 안에 든 노트는 제자리에 있고(앞은 가려졌을 뿐), 내보낸 파일도 들리는 대로다
            if (auto* second = dynamic_cast<te::MidiClip*> (tail); second != nullptr)
            {
                const auto start = session.clipStartBeat (*second), end = start + session.clipLengthBeats (*second);
                const auto addAt = [&] (double beat, int pitch)
                {
                    second->getSequence().addNote (pitch, beatPos (beat - session.clipContentStart (*second)), beatLen (0.5), 100, 0, &um);
                };
                addAt (end - 1.0, 60);                                 // 이 조각 안
                addAt (session.clipContentStart (*second) + 0.25, 62); // 앞 조각에 있던 것 (가려졌다)
                int inside = 0, exported = 0;
                auto shifted = false;
                for (auto* n : second->getSequence().getNotes())
                {
                    const auto from = session.clipContentStart (*second) + n->getStartBeat().inBeats();
                    inside += from < end - 1.0e-6 && from + n->getLengthBeats().inBeats() > start + 1.0e-6 ? 1 : 0;
                }
                juce::MemoryOutputStream out;
                session.exportMidi (out, second);
                juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
                juce::MidiFile file;
                file.readFrom (in);
                for (int t = 0; t < file.getNumTracks(); ++t)
                    for (const auto* e : *file.getTrack (t))
                        if (e->message.isNoteOn())
                        {
                            ++exported;
                            shifted = shifted || e->message.getTimeStamp() / file.getTimeFormat() >= end - start;
                        }
                check (std::abs (session.clipContentStart (*second) - session.clipStartBeat (*clip)) < 1.0e-6 && inside > 0 && exported == inside && ! shifted,
                       "the second half of a split shows and exports its own notes, not the first half's (" + juce::String (inside) + " inside, "
                           + juce::String (exported) + " exported)");
            }
            um.undo();
            check (keys->getClips().size() == 3, "undo the split");

            session.deleteClip (*copy);
            check (keys->getClips().size() == 2 && session.selectedClip() == nullptr, "delete clip clears selection");

            um.undo();
            check (keys->getClips().size() == 3, "undo brings the deleted clip back");
            um.redo();
            check (keys->getClips().size() == 2, "redo deletes it again");
            um.undo();

            while (um.canUndo())
                um.undo();
            check (bass->getClips().size() == 1 && keys->getClips().size() == 1, "undo all edits returns to the demo");
        }

        //======================================================================
        // 박자표
        {
            auto& um = session.undoManager();
            check (session.timeSigNumerator() == 4 && session.timeSigDenominator() == 4 && session.positionText (5.25) == "2.2.2",
                   "4/4 position text (" + session.positionText (5.25) + ")");
            session.setTimeSignature (3, 4);
            check (session.beatsPerBar() == 3.0 && session.positionText (3.0) == "2.1.1" && session.positionText (4.5) == "2.2.3"
                       && session.floorToBar (7.0) == 6.0 && session.ceilToBar (7.0) == 9.0,
                   "3/4: three beats a bar (" + session.positionText (4.5) + ")");
            session.setTimeSignature (6, 8);
            check (session.beatsPerBar() == 3.0 && session.beatUnit() == 0.5 && session.positionText (1.25) == "1.3.3" && session.positionText (3.5) == "2.2.1",
                   "6/8: counted in eighths (" + session.positionText (1.25) + ", " + session.positionText (3.5) + ")");
            session.setTimeSignature (7, 8);
            check (session.beatsPerBar() == 3.5 && session.positionText (3.5) == "2.1.1", "7/8: bars of three and a half beats");
            {
                juce::MemoryOutputStream out;
                session.exportMidi (out, nullptr);
                juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
                juce::MidiFile f;
                int n = 0, d = 0;
                if (f.readFrom (in))
                    for (auto* e : *f.getTrack (0))
                        if (e->message.isTimeSignatureMetaEvent())
                            e->message.getTimeSignatureInfo (n, d);
                check (n == 7 && d == 8, "MIDI export writes the time signature (" + juce::String (n) + "/" + juce::String (d) + ")");
            }
            um.undo();
            um.undo();
            um.undo();
            check (session.timeSigNumerator() == 4 && session.timeSigDenominator() == 4, "undo returns to 4/4");
        }

        //======================================================================
        // 박은 언제나 4분음표, 박자 변화, 메트로놈
        {
            auto& um = session.undoManager();
            const auto bpmWas = session.bpm();
            session.seek (0.0);
            session.setBpm (120.0);

            // 6/8 로 바꿔도 박의 길이는 그대로다 (한 마디 = 3박 = 1.5초). 엔진의 박자표는 늘 4/4 로 남는다
            session.setTimeSignature (6, 8);
            auto* engineSig = session.edit().tempoSequence.getTimeSig (0);
            check (std::abs (session.beatsToSeconds (3.0) - 1.5) < 1.0e-6 && std::abs (session.beatsToSeconds (16.0) - 8.0) < 1.0e-6
                       && engineSig->numerator.get() == 4 && engineSig->denominator.get() == 4,
                   "in 6/8 a beat is still a quarter note: one bar lasts 1.5 s at 120 (" + juce::String (session.beatsToSeconds (3.0), 3) + ")");
            um.undo();

            // 박자 변화: 2마디(8박)부터 3/4, 그 뒤 5마디부터 7/8
            const auto first = session.addTimeSignature (9.0, 3, 4); // 9박이 든 마디 = 2마디(0부터)
            auto sigs = session.timeSignatures();
            check (first == 1 && sigs.size() == 2 && sigs[1].bar == 2 && sigs[1].beat == 8.0 && sigs[1].numerator == 3,
                   "a time signature change lands on the bar that holds the position");
            check (session.floorToBar (10.0) == 8.0 && session.ceilToBar (10.0) == 11.0 && session.barIndexAt (11.0) == 3
                       && session.positionText (11.0) == "4.1.1" && session.beatsPerBarAt (9.0) == 3.0 && session.beatsPerBarAt (2.0) == 4.0,
                   "bars after the change are three beats long (" + session.positionText (11.0) + ")");
            session.seek (9.0);
            check (session.timeSigNumerator() == 3 && session.beatsPerBar() == 3.0, "the LCD shows the signature at the playhead");
            session.setTimeSignature (5, 4); // 재생 위치에 걸린 구간을 바꾼다 (새 변화는 만들지 않는다)
            sigs = session.timeSignatures();
            check (sigs.size() == 2 && sigs[1].numerator == 5 && sigs[0].numerator == 4, "changing it there edits that section only");
            um.undo();
            session.seek (0.0);
            const auto second = session.addTimeSignature (session.barStartBeat (5), 7, 8);
            sigs = session.timeSignatures();
            check (second == 2 && sigs.size() == 3 && sigs[2].bar == 5 && std::abs (sigs[2].beat - 17.0) < 1.0e-9 && session.beatsPerBarAt (18.0) == 3.5,
                   "a second change (" + juce::String (sigs.size() == 3 ? sigs[2].beat : -1.0) + ")");
            // 앞의 변화를 한 마디 뒤로 옮기면 뒤의 변화는 제 마디 번호를 지킨다 (박 자리는 달라진다)
            check (session.moveTimeSignature (1, 3) == 1 && session.timeSignatures()[1].beat == 12.0 && std::abs (session.timeSignatures()[2].beat - 18.0) < 1.0e-9,
                   "moving a change keeps later changes on their bar numbers");
            check (session.moveTimeSignature (1, 5) == 1 && session.timeSignatures()[1].bar == 3, "a change cannot move onto another one");
            um.undo();

            // MIDI 파일로 나갔다 들어와도 박자 변화가 남는다
            {
                juce::MemoryOutputStream out;
                session.exportMidi (out, nullptr);
                juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
                juce::MidiFile f;
                juce::String found;
                if (f.readFrom (in))
                    for (auto* e : *f.getTrack (0))
                        if (e->message.isTimeSignatureMetaEvent())
                        {
                            int n = 0, d = 0;
                            e->message.getTimeSignatureInfo (n, d);
                            found << juce::String (e->message.getTimeStamp() / (double) f.getTimeFormat(), 1) << ":" << n << "/" << d << " ";
                        }
                check (found.trim() == "0.0:4/4 8.0:3/4 17.0:7/8", "MIDI export writes every time signature change (" + found.trim() + ")");
            }

            // 카운트인: 마디 선에서 시작하면 바로 앞 마디의 길이만큼 센다 (3/4 구간의 마디에서는 3박)
            session.setCountInBars (1);
            session.stopAndRewind();
            session.select (session.tracks()[2], nullptr);
            session.seek (11.0);
            {
                const auto started = session.startRecording();
                const auto from = session.positionBeats();
                check (started && std::abs (from - 8.0) < 0.05, "count-in before a 3/4 bar is three beats long (" + juce::String (from, 2) + ")");
                session.stopRecording();
                session.stopAndRewind();
            }
            session.setCountInBars (0);

            session.removeTimeSignature (2);
            session.removeTimeSignature (1);
            check (session.timeSignatures().size() == 1 && session.barMap().isUniform(), "changes can be removed again");
            um.undo();
            um.undo();
            check (session.timeSignatures().size() == 3, "and undo brings them back");
            um.undo(); // 둘째 변화
            um.undo(); // 첫 변화
            check (session.timeSignatures().size() == 1 && session.timeSigNumerator() == 4, "undo removes the changes one by one");

            // 사이클을 켠 채로 카운트인: 구간 처음에서 녹음해도 그 앞 마디부터 센다 (세는 동안만 사이클을 잠깐 내려 둔다)
            {
                const auto loopWas = session.loopEnabled();
                const auto loopA = session.loopStartBeat(), loopB = session.loopEndBeat();
                session.setLoopRange (8.0, 16.0);
                session.setLoopEnabled (true);
                session.setCountInBars (1);
                session.stopAndRewind();
                check (std::abs (session.positionBeats() - 8.0) < 0.01, "(rewind goes to the cycle start)");
                const auto started = session.startRecording();
                const auto from = session.positionBeats();
                check (started && std::abs (from - 4.0) < 0.05 && session.loopEnabled() && ! session.edit().getTransport().looping.get(),
                       "count-in with the cycle on starts a bar before the cycle (" + juce::String (from, 2) + ")");
                session.stopRecording();
                check (session.loopEnabled() && session.edit().getTransport().looping.get(), "and the cycle is back on afterwards");
                session.stopAndRewind();
                session.setCountInBars (0);
                session.setLoopRange (loopA, loopB);
                session.setLoopEnabled (loopWas);
            }

            // 곡 맨 앞에서 긴 마디 두 개를 세려면 재생 위치가 갈 수 있는 곳을 넘는다: 들어가는 한 마디만 센다
            session.setLoopEnabled (false);
            session.setTimeSignature (7, 4);
            session.setCountInBars (2);
            session.stopAndRewind();
            {
                const auto started = session.startRecording();
                const auto from = session.positionBeats();
                check (started && std::abs (from + 7.0) < 0.05, "a two-bar count-in in 7/4 at the song start falls back to one bar (" + juce::String (from, 2) + ")");
                session.stopRecording();
                session.stopAndRewind();
            }
            session.setCountInBars (0);
            um.undo();
            check (session.timeSigNumerator() == 4, "(back to 4/4)");

            // 메트로놈: 숨은 트랙의 플러그인이 박자표대로 센다. 박자 단위마다 울리고 마디 첫 박은 센박
            {
                MetronomePlugin* click = nullptr;
                int hiddenClickTracks = 0;
                for (auto* t : te::getAudioTracks (session.edit()))
                    if (auto* p = t->pluginList.findFirstPluginOfType<MetronomePlugin>())
                    {
                        click = p;
                        ++hiddenClickTracks;
                        check (! session.tracks().contains (t) && t->isSoloIsolate (false), "the metronome sits on a hidden track that plays through solos");
                    }
                check (click != nullptr && hiddenClickTracks == 1, "there is exactly one metronome track");
                if (click != nullptr)
                {
                    auto& bus = MetronomeBus::shared();
                    const double rate = 44100.0;
                    te::PluginInitialisationInfo info;
                    info.sampleRate = rate;
                    info.blockSizeSamples = 512;
                    click->initialise (info);
                    // from~to 초를 512 표본씩 돌리고, 울린 (센박, 여린박) 수와 소리 크기를 본다
                    struct Counted { int accents = 0, beats = 0; float peak = 0.0f; int firstSample = -1; };
                    const auto run = [&] (double fromSeconds, double toSeconds, bool rendering = false)
                    {
                        session.syncMetronomeForTest();
                        Counted c;
                        const auto a0 = bus.accents.load(), b0 = bus.beats.load();
                        juce::AudioBuffer<float> buffer (2, 512);
                        te::MidiMessageArray midi;
                        const auto total = (juce::int64) std::round ((toSeconds - fromSeconds) * rate);
                        for (juce::int64 done = 0; done < total; done += 512)
                        {
                            const auto n = (int) juce::jmin ((juce::int64) 512, total - done);
                            buffer.clear();
                            const te::TimeRange range (te::TimePosition::fromSeconds (fromSeconds + (double) done / rate),
                                                       te::TimePosition::fromSeconds (fromSeconds + (double) (done + n) / rate));
                            click->applyToBuffer (te::PluginRenderContext (&buffer, 0, n, &midi, 0.0, range, true, false, rendering, false));
                            const auto mag = buffer.getMagnitude (0, 0, n);
                            if (c.firstSample < 0 && mag > 0.0f)
                                for (int i = 0; i < n; ++i)
                                    if (buffer.getSample (0, i) != 0.0f)
                                    {
                                        c.firstSample = (int) done + i;
                                        break;
                                    }
                            c.peak = juce::jmax (c.peak, mag);
                        }
                        c.accents = bus.accents.load() - a0;
                        c.beats = bus.beats.load() - b0;
                        return c;
                    };
                    const auto text = [] (const Counted& c) { return juce::String (c.accents) + " + " + juce::String (c.beats); };

                    session.setMetronomeEnabled (false);
                    auto c = run (0.0, 4.0);
                    check (c.accents + c.beats == 0 && c.peak == 0.0f, "metronome off: silence");
                    session.setMetronomeEnabled (true);
                    session.setMetronomeAccent (true);
                    check (session.metronomeEnabled() && ! session.edit().clickTrackEnabled.get(), "turning it on leaves the engine's own click off (no double click)");
                    c = run (0.0, 4.0); // 120 BPM 4/4: 두 마디
                    // (소리의 첫 표본은 0 이라 둘째 표본부터 들린다)
                    check (c.accents == 2 && c.beats == 6 && c.peak > 0.1f && c.firstSample <= 1, "4/4: one accent and three beats a bar (" + text (c) + ", peak " + juce::String (c.peak, 2) + ", from " + juce::String (c.firstSample) + ")");
                    c = run (0.4, 0.6); // 둘째 박은 0.5초 = 22050 번째 표본
                    check (c.accents == 0 && c.beats == 1 && std::abs (c.firstSample - (22050 - 17640)) <= 2, "a click starts on its exact sample (" + juce::String (c.firstSample) + ")");
                    c = run (-2.0, 0.0); // 곡 처음보다 앞 (카운트인)
                    check (c.accents == 1 && c.beats == 3, "the count-in before the song start is counted too (" + text (c) + ")");
                    c = run (0.0, 4.0, true);
                    check (c.accents + c.beats == 0 && c.peak == 0.0f, "an export render gets no click");

                    session.setTimeSignature (6, 8);
                    c = run (0.0, 3.0); // 6/8: 한 마디 1.5초에 8분음표 여섯
                    check (c.accents == 2 && c.beats == 10, "6/8: six eighth-note clicks a bar (" + text (c) + ")");
                    um.undo();
                    session.addTimeSignature (8.0, 3, 4);
                    c = run (0.0, 7.0); // 4/4 두 마디 + 3/4 두 마디
                    check (c.accents == 4 && c.beats == 10, "the click follows a time signature change (" + text (c) + ")");
                    um.undo();

                    session.setMetronomeRecordingOnly (true);
                    c = run (0.0, 2.0);
                    const auto quiet = c.accents + c.beats;
                    bus.recording = true;
                    c = run (0.0, 2.0);
                    bus.recording = false;
                    check (quiet == 0 && c.accents == 1 && c.beats == 3, "'only while recording' really clicks while recording (" + text (c) + ")");
                    session.setMetronomeRecordingOnly (false);
                    session.setMetronomeEnabled (false);
                }
            }
            session.setBpm (bpmWas);
        }

        //======================================================================
        // MIDI 녹음 (시각을 직접 넣어서 시계와 상관없이 확인)
        {
            auto& um = session.undoManager();
            auto* track = session.tracks()[2];
            const auto clipsBefore = track->getClips().size();
            session.setBpm (120.0); // 1박 = 500ms
            session.setLoopEnabled (false);
            session.select (track, nullptr);
            session.seek (5.0); // 2마디 둘째 박

            check (session.startRecording() && session.isRecording() && session.recordingTrack() == track, "recording starts on the selected track");
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            session.recordEventAt (t0 + 0.0, 60, 100, true);
            session.recordEventAt (t0 + 500.0, 60, 0, false);
            session.recordEventAt (t0 + 1000.0, 64, 80, true);
            session.recordEventAt (t0 + 1250.0, 64, 0, false);
            session.recordEventAt (t0 + 1400.0, 67, 90, true); // 안 뗀 노트 (7.8박)
            session.previewController (1, 90);  // Play Panel 모드휠
            session.previewController (te::MidiControllerEvent::pitchWheelType, 12000); // 피치벤드
            check (session.recordedSoFar().size() == 3 && session.recordedControllersSoFar().size() == 2, "notes and controllers show while recording");
            auto* clip = session.stopRecording();
            session.stopAndRewind();
            check (! session.isRecording() && clip != nullptr && clip->getTrack() == track && track->getClips().size() == clipsBefore + 1,
                   "stopping creates one clip on the track");
            if (clip != nullptr)
            {
                auto& seq = clip->getSequence();
                const auto note = [&] (int i) { return seq.getNotes()[i]; };
                check (std::abs (session.clipStartBeat (*clip) - 4.0) < 1.0e-6 && std::abs (session.clipLengthBeats (*clip) - 4.0) < 1.0e-6,
                       "recorded clip snaps to whole bars (" + juce::String (session.clipStartBeat (*clip)) + " + " + juce::String (session.clipLengthBeats (*clip)) + ")");
                check (seq.getNumNotes() == 3
                           && note (0)->getNoteNumber() == 60 && std::abs (note (0)->getStartBeat().inBeats() - 1.0) < 0.02
                           && std::abs (note (0)->getLengthBeats().inBeats() - 1.0) < 0.02 && note (0)->getVelocity() == 100
                           && note (1)->getNoteNumber() == 64 && std::abs (note (1)->getStartBeat().inBeats() - 3.0) < 0.02
                           && std::abs (note (1)->getLengthBeats().inBeats() - 0.5) < 0.02,
                       "recorded notes keep their timing, length and velocity");
                int mod = -1, bend = -1;
                for (auto* e : seq.getControllerEvents())
                {
                    if (e->getType() == 1)
                        mod = e->getControllerValue() >> 7;
                    if (e->getType() == te::MidiControllerEvent::pitchWheelType)
                        bend = e->getControllerValue();
                }
                check (mod == 90 && bend == 12000, "played mod wheel and pitch bend are recorded too (" + juce::String (mod) + ", " + juce::String (bend) + ")");
                um.undo();
                check (track->getClips().size() == clipsBefore, "one undo removes the whole recording");
            }

            // 병합 녹음: 켜면 이미 있는 리전 위에 녹음한 음이 그 리전에 더해진다
            {
                auto* base = session.createClip (*track, 8.0, 4.0);
                base->getSequence().addNote (48, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
                const auto clips0 = track->getClips().size();
                session.setMidiMergeRecording (true);
                session.select (track, nullptr);
                session.seek (9.0);
                session.startRecording();
                const auto tm = juce::Time::getMillisecondCounterHiRes();
                session.recordEventAt (tm, 72, 90, true);
                session.recordEventAt (tm + 250.0, 72, 0, false);
                auto* merged = session.stopRecording();
                session.stopAndRewind();
                session.setMidiMergeRecording (false);
                check (merged == base && track->getClips().size() == clips0 && base->getSequence().getNumNotes() == 2,
                       "merge recording adds the notes to the region already there (" + juce::String (base->getSequence().getNumNotes()) + " notes, "
                           + juce::String (track->getClips().size() - clips0) + " new regions)");
                um.undo();
                check (base->getSequence().getNumNotes() == 1, "one undo takes the merged notes back");
                base->removeFromParent();
            }

            // 루프 녹음: 루프 끝을 넘어간 노트는 루프 처음으로 접혀 한 클립에 겹쳐 쌓인다
            session.setLoopRange (0.0, 4.0);
            session.setLoopEnabled (true);
            session.seek (0.0);
            check (session.startRecording(), "loop recording starts");
            const auto t1 = juce::Time::getMillisecondCounterHiRes();
            session.recordEventAt (t1 + 1800.0, 62, 100, true);  // 3.6박
            session.recordEventAt (t1 + 2400.0, 62, 0, false);   // 4.8박 → 루프 끝에서 자름
            session.recordEventAt (t1 + 2600.0, 65, 100, true);  // 5.2박 → 1.2박
            session.recordEventAt (t1 + 2800.0, 65, 0, false);
            for (const auto& n : session.recordedSoFar())
                check.note ("recorded " + juce::String (n.pitch) + " @" + juce::String (n.startBeat, 3) + " +" + juce::String (n.lengthBeats, 3));
            auto* loopClip = session.stopRecording();
            session.stopAndRewind();
            if (check (loopClip != nullptr, "loop recording makes a clip"))
            {
                auto& seq = loopClip->getSequence();
                bool ok = seq.getNumNotes() == 2 && std::abs (session.clipStartBeat (*loopClip)) < 1.0e-6
                          && std::abs (session.clipLengthBeats (*loopClip) - 4.0) < 1.0e-6;
                for (auto* n : seq.getNotes())
                {
                    if (n->getNoteNumber() == 62)
                        ok = ok && std::abs (n->getStartBeat().inBeats() - 3.6) < 0.02 && std::abs (n->getLengthBeats().inBeats() - 0.4) < 0.02;
                    if (n->getNoteNumber() == 65)
                        ok = ok && std::abs (n->getStartBeat().inBeats() - 1.2) < 0.02;
                }
                juce::String desc;
                for (auto* n : seq.getNotes())
                    desc << n->getNoteNumber() << "@" << juce::String (n->getStartBeat().inBeats(), 2) << "+" << juce::String (n->getLengthBeats().inBeats(), 2) << " ";
                check (ok, "loop takes fold into the loop range (clip " + juce::String (session.clipStartBeat (*loopClip)) + "+"
                               + juce::String (session.clipLengthBeats (*loopClip)) + ": " + desc + ")");
                um.undo();
            }

            // 아무것도 안 치면 클립을 만들지 않는다
            session.startRecording();
            check (session.stopRecording() == nullptr && track->getClips().size() == clipsBefore, "an empty recording leaves nothing");

            // 카운트인 1마디: 4박(2초) 앞에서 재생을 시작하고, 시작점 전 입력은 버린다 (직전 1/8박 안은 시작점으로)
            session.stopAndRewind();
            session.setLoopEnabled (false);
            session.setMetronomeEnabled (false);
            session.setCountInBars (1);
            session.seek (4.0);
            check (session.startRecording() && session.isCountingIn() && session.metronomeSounding() && ! session.metronomeEnabled(),
                   "count-in starts with the click even when the metronome is off");
            check (session.positionBeats() < 0.5, "count-in rolls back one bar before the record point (" + juce::String (session.positionBeats(), 2) + ")");
            const auto t2 = juce::Time::getMillisecondCounterHiRes();
            session.recordEventAt (t2 + 500.0, 70, 100, true);   // 세는 중 → 버림
            session.recordEventAt (t2 + 700.0, 70, 0, false);
            session.recordEventAt (t2 + 1960.0, 60, 100, true);  // 0.08박 일찍 → 시작점
            session.recordEventAt (t2 + 2200.0, 60, 0, false);
            session.recordEventAt (t2 + 2500.0, 64, 100, true);  // 시작점 + 1박
            session.recordEventAt (t2 + 2750.0, 64, 0, false);
            auto* countClip = session.stopRecording();
            session.stopAndRewind();
            check (! session.metronomeSounding(), "the click goes back off after recording");
            if (check (countClip != nullptr, "count-in recording makes a clip"))
            {
                auto& seq = countClip->getSequence();
                bool ok = seq.getNumNotes() == 2 && std::abs (session.clipStartBeat (*countClip) - 4.0) < 1.0e-6;
                for (auto* n : seq.getNotes())
                    ok = ok && (n->getNoteNumber() == 60 ? std::abs (n->getStartBeat().inBeats()) < 0.02
                                                         : n->getNoteNumber() == 64 && std::abs (n->getStartBeat().inBeats() - 1.0) < 0.02);
                check (ok, "count-in drops early notes and keeps the take aligned to the record point");
                um.undo();
            }
            // 곡 맨 처음에서도 카운트인이 한 마디를 다 센다 (재생 위치가 곡 시작보다 한 마디 앞에서 출발한다)
            session.stopAndRewind();
            {
                const auto started = session.startRecording();
                const auto from = session.positionBeats();
                check (started && std::abs (from + 4.0) < 0.05, "count-in at the very start of the song rolls back a whole bar (" + juce::String (from, 2) + ")");
                session.stopRecording();
                session.stopAndRewind();
                session.setCountInBars (2);
                const auto startedTwo = session.startRecording();
                const auto fromTwo = session.positionBeats();
                check (startedTwo && std::abs (fromTwo + 8.0) < 0.05, "and two bars when set to two (" + juce::String (fromTwo, 2) + ")");
                session.stopRecording();
            }
            session.setCountInBars (0);
            session.stopAndRewind();

            // 펀치 녹음: 사이클 구간(4~8박)에서만 받는다. 그 한 마디 앞에서 재생을 시작하고, 구간 앞뒤로 친 것은 버린다
            session.setLoopEnabled (false);
            session.setLoopRange (4.0, 8.0);
            session.setPunchEnabled (true);
            session.seek (12.0);
            check (session.startRecording() && session.isPunchRecording() && session.isCountingIn(), "punch recording starts with a pre-roll");
            check (std::abs (session.positionBeats()) < 0.1 && std::abs (session.recordingStartBeat() - 4.0) < 1.0e-6,
                   "playback starts one bar before the punch-in point (" + juce::String (session.positionBeats(), 2) + ")");
            const auto t3 = juce::Time::getMillisecondCounterHiRes(); // 프리롤 4박 = 2000ms 뒤가 펀치 인, 4000ms 뒤가 펀치 아웃
            session.recordEventAt (t3 + 1000.0, 50, 100, true);  // 들어가기 전 → 버림
            session.recordEventAt (t3 + 1200.0, 50, 0, false);
            session.recordEventAt (t3 + 2500.0, 60, 100, true);  // 구간 안 (5박)
            session.recordEventAt (t3 + 3000.0, 60, 0, false);
            session.recordEventAt (t3 + 3750.0, 64, 100, true);  // 7.5박에 눌러 구간 뒤에 뗌 → 8박에서 끊긴다
            session.recordEventAt (t3 + 4500.0, 64, 0, false);
            session.recordEventAt (t3 + 4600.0, 67, 100, true);  // 구간 뒤 → 버림
            session.recordEventAt (t3 + 4800.0, 67, 0, false);
            auto* punchClip = session.stopRecording();
            session.stopAndRewind();
            if (check (punchClip != nullptr && ! session.isPunchRecording(), "punch recording makes a clip"))
            {
                auto& seq = punchClip->getSequence();
                bool ok = seq.getNumNotes() == 2 && std::abs (session.clipStartBeat (*punchClip) - 4.0) < 1.0e-6
                          && std::abs (session.clipLengthBeats (*punchClip) - 4.0) < 1.0e-6;
                juce::String desc;
                for (auto* n : seq.getNotes())
                {
                    desc << n->getNoteNumber() << "@" << juce::String (n->getStartBeat().inBeats(), 2) << "+" << juce::String (n->getLengthBeats().inBeats(), 2) << " ";
                    if (n->getNoteNumber() == 60)
                        ok = ok && std::abs (n->getStartBeat().inBeats() - 1.0) < 0.02 && std::abs (n->getLengthBeats().inBeats() - 1.0) < 0.02;
                    else
                        ok = ok && n->getNoteNumber() == 64 && std::abs (n->getStartBeat().inBeats() - 3.5) < 0.02 && std::abs (n->getLengthBeats().inBeats() - 0.5) < 0.03;
                }
                check (ok, "only what was played inside the punch range is kept, cut at the punch-out (" + desc + ")");
                um.undo();
            }
            session.setPunchEnabled (false);

            // 템포가 바뀌는 곳을 지나며 녹음해도 노트가 제 박에 놓인다 (0~4박 120, 4박부터 240)
            session.setLoopRange (0.0, 16.0);
            session.addTempoPoint (4.0, 240.0);
            session.seek (0.0);
            check (session.startRecording(), "recording across a tempo change");
            const auto t4 = juce::Time::getMillisecondCounterHiRes();
            session.recordEventAt (t4 + 1000.0, 60, 100, true);  // 2박 (120에서 1초)
            session.recordEventAt (t4 + 1500.0, 60, 0, false);
            session.recordEventAt (t4 + 2500.0, 64, 100, true);  // 2초에 4박, 그 뒤 0.5초 = 240에서 2박 → 6박
            session.recordEventAt (t4 + 2750.0, 64, 0, false);   // 0.25초 = 1박
            auto* tempoClip = session.stopRecording();
            session.stopAndRewind();
            if (check (tempoClip != nullptr, "it makes a clip"))
            {
                bool ok = tempoClip->getSequence().getNumNotes() == 2;
                juce::String desc;
                for (auto* n : tempoClip->getSequence().getNotes())
                {
                    const auto beat = session.clipStartBeat (*tempoClip) + n->getStartBeat().inBeats();
                    desc << n->getNoteNumber() << "@" << juce::String (beat, 2) << "+" << juce::String (n->getLengthBeats().inBeats(), 2) << " ";
                    ok = ok && (n->getNoteNumber() == 60 ? std::abs (beat - 2.0) < 0.03 && std::abs (n->getLengthBeats().inBeats() - 1.0) < 0.03
                                                         : std::abs (beat - 6.0) < 0.03 && std::abs (n->getLengthBeats().inBeats() - 1.0) < 0.03);
                }
                check (ok, "notes follow the tempo map (" + desc + ")");
                um.undo();
            }
            session.removeTempoPoint (1);
            um.undo(); // 템포 변화 넣은 것과 지운 것을 되돌리기 기록에서도 정리
            um.undo();
            check (session.tempoPoints().size() == 1, "the tempo change is gone again");

            session.setLoopEnabled (false);
            session.setLoopRange (0.0, 16.0);
            session.setBpm (140.0);
        }

        //======================================================================
        // 파일 주고받기: MIDI 내보내기 → 가져오기, 오디오 가져오기, 복사·붙여넣기, 트랙 복제
        {
            auto& um = session.undoManager();
            const auto trackCount = session.tracks().size();

            // 곡 전체 MIDI로 내보내고 다시 가져오면 같은 노트가 생긴다
            int midiTracks = 0, totalNotes = 0;
            for (auto* t : session.tracks())
            {
                int n = 0;
                for (auto* c : t->getClips())
                    if (auto* m = dynamic_cast<te::MidiClip*> (c))
                        n += m->getSequence().getNumNotes();
                if (n > 0) { ++midiTracks; totalNotes += n; }
            }
            juce::MemoryOutputStream midiOut;
            const auto exported = session.exportMidi (midiOut);
            check (exported && midiOut.getDataSize() > 100, "export the song as a MIDI file (" + juce::String ((int) midiOut.getDataSize()) + " bytes)");
            {
                juce::MemoryInputStream midiIn (midiOut.getData(), midiOut.getDataSize(), false);
                const auto made = session.importMidi (midiIn, "song.mid", 64.0);
                int importedNotes = 0;
                for (int i = trackCount; i < session.tracks().size(); ++i)
                    for (auto* c : session.tracks()[i]->getClips())
                        if (auto* m = dynamic_cast<te::MidiClip*> (c))
                            importedNotes += m->getSequence().getNumNotes();
                check (made == midiTracks && session.tracks().size() == trackCount + midiTracks && importedNotes == totalNotes,
                       "import the MIDI file back (" + juce::String (made) + " tracks, " + juce::String (importedNotes) + "/" + juce::String (totalNotes) + " notes)");
                if (auto* t = session.tracks()[trackCount])
                    if (auto* c = t->getClips().getFirst())
                        check (session.clipStartBeat (*c) >= 64.0 - 1.0e-6 && t->getName() == session.tracks()[0]->getName() + " 2",
                               "imported MIDI lands at the given bar and keeps track names (" + t->getName() + ")");
                um.undo();
                check (session.tracks().size() == trackCount, "one undo removes the whole MIDI import");
            }

            // 클립 하나만 MIDI로
            if (auto* first = dynamic_cast<te::MidiClip*> (session.tracks()[0]->getClips().getFirst()))
            {
                juce::MemoryOutputStream one;
                session.exportMidi (one, first);
                juce::MemoryInputStream in (one.getData(), one.getDataSize(), false);
                juce::MidiFile mf;
                mf.readFrom (in);
                int ons = 0;
                for (int i = 0; i < mf.getNumTracks(); ++i)
                    for (auto* e : *mf.getTrack (i))
                        ons += e->message.isNoteOn() ? 1 : 0;
                check (ons == first->getSequence().getNumNotes() && mf.getTimeFormat() == 960, "export one clip as MIDI (" + juce::String (ons) + " notes)");
            }

            // 컨트롤러·피치 벤드도 MIDI 파일로 나가고 다시 들어온다
            if (auto* first = dynamic_cast<te::MidiClip*> (session.tracks()[0]->getClips().getFirst()))
            {
                auto& seq = first->getSequence();
                um.beginNewTransaction ("Controllers for the MIDI file test");
                seq.addControllerEvent (beatPos (0.0), 1, 30 << 7, &um);
                seq.addControllerEvent (beatPos (1.0), 1, 90 << 7, &um);
                seq.addControllerEvent (beatPos (2.0), te::MidiControllerEvent::pitchWheelType, 12000, &um);
                juce::MemoryOutputStream one;
                session.exportMidi (one, first);
                juce::MemoryInputStream in (one.getData(), one.getDataSize(), false);
                juce::MidiFile mf;
                mf.readFrom (in);
                int controllers = 0, bends = 0, bendValue = 0;
                for (int i = 0; i < mf.getNumTracks(); ++i)
                    for (auto* e : *mf.getTrack (i))
                    {
                        controllers += e->message.isController() && e->message.getControllerNumber() == 1 ? 1 : 0;
                        if (e->message.isPitchWheel())
                        {
                            ++bends;
                            bendValue = e->message.getPitchWheelValue();
                        }
                    }
                check (controllers == 2 && bends == 1 && bendValue == 12000, "controllers and pitch bend go out in the MIDI file ("
                           + juce::String (controllers) + " CC, bend " + juce::String (bendValue) + ")");

                const auto tracksBefore = session.tracks().size();
                juce::MemoryInputStream again (one.getData(), one.getDataSize(), false);
                check (session.importMidi (again, "cc.mid", 128.0) == 1, "and the file imports back");
                int importedCc = 0, importedBend = -1;
                if (session.tracks().size() > tracksBefore)
                    for (auto* c : session.tracks().getLast()->getClips())
                        if (auto* m = dynamic_cast<te::MidiClip*> (c))
                            for (auto* e : m->getSequence().getControllerEvents())
                            {
                                importedCc += e->getType() == 1 ? 1 : 0;
                                if (e->getType() == te::MidiControllerEvent::pitchWheelType)
                                    importedBend = e->getControllerValue();
                            }
                check (importedCc == 2 && importedBend == 12000, "with its controllers (" + juce::String (importedCc) + " CC, bend " + juce::String (importedBend) + ")");
                um.undo(); // 가져온 것
                um.undo(); // 넣은 컨트롤러
                check (session.tracks().size() == tracksBefore && seq.getNumControllerEvents() == 0, "undo leaves the clip as it was");
            }

            // 오디오 가져오기: 1초짜리 440Hz WAV
            {
                juce::MemoryBlock wavData;
                {
                    juce::WavAudioFormat fmt;
                    // 쓰는 쪽(writer)이 스트림을 가지고 지운다
                    std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::MemoryOutputStream> (wavData, false);
                    auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (24));
                    juce::AudioBuffer<float> b (2, 44100);
                    for (int i = 0; i < b.getNumSamples(); ++i)
                    {
                        b.setSample (0, i, 0.5f * std::sin (juce::MathConstants<float>::twoPi * 440.0f * (float) i / 44100.0f));
                        b.setSample (1, i, b.getSample (0, i));
                    }
                    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                }
                juce::MemoryOutputStream wav;
                wav.write (wavData.getData(), wavData.getSize());
                session.setBpm (120.0);
                juce::MemoryInputStream in (wav.getData(), wav.getDataSize(), false);
                auto* clip = session.importAudio (in, "tone", 8.0); // 확장자 없는 이름 = 안드로이드 content:// 와 같은 경우
                auto* audioTrack = clip != nullptr ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : nullptr;
                check (clip != nullptr && audioTrack != nullptr && session.isAudioTrack (*audioTrack) && session.instrumentLabel (*audioTrack) == "Audio",
                       "import audio onto a new audio track" + (clip == nullptr ? " (" + session.lastImportError() + ")" : juce::String()));
                if (clip != nullptr)
                {
                    check (std::abs (session.clipStartBeat (*clip) - 8.0) < 1.0e-6 && std::abs (session.clipLengthBeats (*clip) - 2.0) < 0.02
                               && clip->getAudioFile().getFile().isAChildOf (session.audioFolder()),
                           "audio clip is 1 s = 2 beats at 120 BPM and lives in the project audio folder");
                    // 오디오 트랙에서 녹음 버튼 = 소리 녹음. 입력 1초를 흘려 넣으면 그 트랙에 리전이 생긴다.
                    {
                        session.setRecordTestInput (true);
                        session.select (audioTrack, nullptr);
                        session.seek (4.0);
                        const auto clipsBefore = audioTrack->getClips().size();
                        check (session.startRecording() && session.isRecording() && session.isRecordingAudio(),
                               "the record button on an audio track starts audio recording");
                        juce::AudioBuffer<float> block (1, 512);
                        int fed = 0;
                        while (fed < 44100)
                        {
                            for (int i = 0; i < block.getNumSamples(); ++i)
                                block.setSample (0, i, 0.4f * std::sin (juce::MathConstants<float>::twoPi * 330.0f * (float) (fed + i) / 44100.0f));
                            session.feedRecordTestInput (block);
                            fed += block.getNumSamples();
                        }
                        check (session.recordInputLevel() > 0.2f, "the input level shows while recording");
                        check (session.stopRecording() == nullptr && ! session.isRecording() && ! session.isRecordingAudio(), "stopping ends the audio recording");
                        if (session.isPlaying())
                            session.togglePlay();
                        auto* recorded = dynamic_cast<te::WaveAudioClip*> (session.selectedAnyClip());
                        check (audioTrack->getClips().size() == clipsBefore + 1 && recorded != nullptr && recorded != clip,
                               "the take lands as a new region on that track" + (session.lastRecordError().isNotEmpty() ? " (" + session.lastRecordError() + ")" : juce::String()));
                        if (recorded != nullptr)
                        {
                            check (std::abs (session.clipLengthBeats (*recorded) - 2.0) < 0.1 && session.clipStartBeat (*recorded) >= 0.0
                                       && std::abs (session.clipStartBeat (*recorded) - 4.0) < 1.0,
                                   "the take is as long as what was played (1 s = 2 beats) and sits where recording began ("
                                       + juce::String (session.clipStartBeat (*recorded), 2) + ", " + juce::String (session.clipLengthBeats (*recorded), 2) + ")");
                            check (recorded->getAudioFile().getFile().isAChildOf (session.audioFolder())
                                       && ! session.audioFolder().getChildFile (".recording.wav").existsAsFile(),
                                   "the take is kept in the project audio folder and the scratch file is gone");
                            session.undoManager().undo(); // 뒤 시험이 되돌리기 횟수를 세므로 녹음한 리전은 되돌려 둔다
                            check (audioTrack->getClips().size() == clipsBefore, "undo removes the take");
                        }

                        // 입력이 안 들어오면 리전을 만들지 않고 알려 준다
                        check (session.startRecording(), "recording again");
                        session.stopRecording();
                        if (session.isPlaying())
                            session.togglePlay();
                        check (audioTrack->getClips().size() == clipsBefore && session.lastRecordError().isNotEmpty(), "an empty take leaves nothing behind and says why");
                        // 빈 오디오 트랙을 만들어 바로 녹음할 수 있다
                        const auto tracksBefore = session.tracks().size();
                        auto* empty = session.addAudioTrack();
                        check (empty != nullptr && session.isAudioTrack (*empty) && session.selectedTrack() == empty && session.instrumentLabel (*empty) == "Audio",
                               "an empty audio track can be added for recording");
                        if (empty != nullptr)
                        {
                            check (session.startRecording() && session.isRecordingAudio(), "and the record button records audio onto it");
                            session.stopRecording();
                            if (session.isPlaying())
                                session.togglePlay();
                            session.deleteTrack (*empty);
                            session.undoManager().undo();
                            session.undoManager().undo();
                        }
                        check (session.tracks().size() == tracksBefore, "the empty audio track is gone again");
                        session.seek (0.0);
                        session.select (audioTrack, clip);
                    }

                    for (auto* t : session.tracks())
                        session.setSolo (*t, t == audioTrack);
                    session.setLoopRange (8.0, 10.0);
                    const auto out = test::renderToBuffer (session, sr, true);
                    check (test::rms (out) > 0.05f, "the audio clip plays (rms " + juce::String (test::rms (out), 3) + ")");

                    // 페이드: 앞 1박은 서서히 커지고 뒤 1박은 서서히 작아진다 (가운데는 그대로)
                    {
                        session.setClipFades (*clip, 1.0, 1.0, true);
                        check (std::abs (session.clipFadeInBeats (*clip) - 1.0) < 0.01 && std::abs (session.clipFadeOutBeats (*clip) - 1.0) < 0.01,
                               "audio clip fades read back in beats");
                        const auto faded = test::renderToBuffer (session, sr, true);
                        const auto quarter = (int) (sr * 0.125); // 1/4 박 (120 BPM)
                        const auto headPlain = test::rms (out, 0, quarter), headFaded = test::rms (faded, 0, quarter);
                        const auto mid = test::rms (faded, quarter * 3, quarter), midPlain = test::rms (out, quarter * 3, quarter);
                        const auto tailFaded = test::rms (faded, quarter * 7, quarter - 64), tailPlain = test::rms (out, quarter * 7, quarter - 64);
                        check (headFaded < headPlain * 0.4f && tailFaded < tailPlain * 0.4f, "the start and end are quieter with fades ("
                                   + juce::String (headFaded, 3) + " / " + juce::String (tailFaded, 3) + " vs " + juce::String (headPlain, 3) + ")");
                        check (std::abs (mid - midPlain) < midPlain * 0.6f && mid > headFaded, "and the level rises towards the middle");
                        session.setClipFades (*clip, 1.5, -1.0, true);
                        check (session.clipFadeInBeats (*clip) + session.clipFadeOutBeats (*clip) <= session.clipLengthBeats (*clip) + 0.01
                                   && std::abs (session.clipFadeInBeats (*clip) - 1.5) < 0.01,
                               "a longer fade-in shortens the fade-out instead of overlapping it");
                        session.setClipFades (*clip, 0.0, 0.0, true);
                        check (session.clipFadeInBeats (*clip) < 0.01 && session.clipFadeOutBeats (*clip) < 0.01, "fades can be removed");
                        for (int i = 0; i < 3; ++i)
                            session.undoManager().undo(); // 뒤 시험이 되돌리기 횟수를 세므로 페이드 세 번을 되돌려 둔다
                        check (session.clipFadeInBeats (*clip) < 0.01, "undo steps back through the fade edits");
                    }
                    for (auto* t : session.tracks())
                        session.setSolo (*t, false);
                    session.setLoopRange (0.0, 16.0);

                    // 복사·붙여넣기 (오디오 클립도 같이)
                    session.copyClips ({ clip });
                    const auto pasted = session.pasteClips (*audioTrack, 20.0);
                    check (pasted.size() == 1 && dynamic_cast<te::WaveAudioClip*> (pasted[0]) != nullptr
                               && std::abs (session.clipStartBeat (*pasted[0]) - 20.0) < 1.0e-6 && audioTrack->getClips().size() == 2,
                           "copy and paste an audio clip");
                    um.undo();
                    check (audioTrack->getClips().size() == 1, "undo the paste");
                }
                um.undo();
                check (session.tracks().size() == trackCount, "undo the audio import");
                session.setBpm (140.0);
            }

            // MIDI 클립 복사 → 다른 트랙에 붙이기, 트랙 복제
            {
                auto* src = session.tracks()[0];
                auto* clip = src->getClips().getFirst();
                session.copyClips ({ clip });
                const auto pasted = session.pasteClips (*session.tracks()[1], 32.0);
                auto* midi = pasted.empty() ? nullptr : dynamic_cast<te::MidiClip*> (pasted[0]);
                check (midi != nullptr && midi->getTrack() == session.tracks()[1]
                           && midi->getSequence().getNumNotes() == dynamic_cast<te::MidiClip*> (clip)->getSequence().getNumNotes(),
                       "paste a MIDI clip onto another track with its notes");
                um.undo();

                auto* copy = session.duplicateTrack (*src);
                check (copy != nullptr && session.tracks().size() == trackCount + 1 && session.tracks()[1] == copy
                           && copy->getClips().size() == src->getClips().size() && session.instrumentLabel (*copy) == session.instrumentLabel (*src)
                           && copy->getName() != src->getName(),
                       "duplicate a track right below with its instrument and clips (" + (copy != nullptr ? copy->getName() : juce::String()) + ")");
                um.undo();
                check (session.tracks().size() == trackCount, "undo the track duplicate");

           #if JUCE_MODAL_LOOPS_PERMITTED // 메시지 루프를 돌려야 해서 데스크톱에서만
            // 오디오 녹음 카운트인: 세는 한 마디 동안 들어온 소리는 버리고, 녹음은 시작한 자리에 놓인다
            // (메시지 루프를 돌리므로 되돌리기 횟수를 세는 시험들 뒤에 둔다)
            {
                session.setBpm (120.0);
                session.setRecordTestInput (true);
                auto* recTrack = session.addAudioTrack();
                if (check (recTrack != nullptr, "audio track for the count-in test"))
                {
                    juce::AudioBuffer<float> block (1, 512);
                    const auto feed = [&] (int samplesToFeed)
                    {
                        for (int done = 0; done < samplesToFeed; done += block.getNumSamples())
                        {
                            for (int i = 0; i < block.getNumSamples(); ++i)
                                block.setSample (0, i, 0.4f * std::sin (juce::MathConstants<float>::twoPi * 330.0f * (float) (done + i) / 44100.0f));
                            session.feedRecordTestInput (block);
                            if ((done / block.getNumSamples()) % 16 == 15)
                                juce::Thread::sleep (4); // 파일에 쓰는 쪽이 따라올 틈 (실제 입력보다 훨씬 빨리 넣으므로)
                        }
                    };
                    session.setCountInBars (1);
                    session.seek (4.0);
                    check (session.startRecording() && session.positionBeats() < 4.0 - 3.0, "audio count-in rolls back a bar before recording");
                    feed (22050); // 세는 동안 친 것
                    juce::MessageManager::getInstance()->runDispatchLoopUntil (2150); // 120 BPM 한 마디 = 2초
                    feed (44100);
                    session.stopRecording();
                    if (session.isPlaying())
                        session.togglePlay();
                    auto* take = dynamic_cast<te::WaveAudioClip*> (session.selectedAnyClip());
                    check (take != nullptr && std::abs (session.clipLengthBeats (*take) - 2.0) < 0.1 && std::abs (session.clipStartBeat (*take) - 4.0) < 0.5,
                           "what was played during the count-in is dropped and the take starts at the record point ("
                               + (take != nullptr ? juce::String (session.clipStartBeat (*take), 2) + ", " + juce::String (session.clipLengthBeats (*take), 2) : juce::String ("no take")) + ")");
                    check (! session.metronomeEnabled(), "the count-in click goes back off");
                    session.setCountInBars (0);

                    // 루프 녹음 = 테이크: 2박 루프를 세 바퀴 녹음하면 리전 하나에 테이크 셋, 마지막 것이 들린다
                    {
                        session.setLoopRange (8.0, 10.0);
                        session.setLoopEnabled (true);
                        session.seek (0.0);
                        const auto before = recTrack->getClips().size();
                        check (session.startRecording() && std::abs (session.positionBeats() - 8.0) < 0.3, "loop recording starts at the loop start");
                        feed (44100 * 3); // 120 BPM: 2박 = 1초, 세 바퀴
                        session.stopRecording();
                        if (session.isPlaying())
                            session.togglePlay();
                        auto* takes = dynamic_cast<te::WaveAudioClip*> (session.selectedAnyClip());
                        if (check (takes != nullptr && recTrack->getClips().size() == before + 1, "it lands as one region"))
                        {
                            check (session.clipTakeCount (*takes) == 3 && session.clipTake (*takes) == 2,
                                   "with three takes, the last one chosen (" + juce::String (session.clipTakeCount (*takes)) + ", " + juce::String (session.clipTake (*takes)) + ")");
                            check (std::abs (session.clipStartBeat (*takes) - 8.0) < 1.0e-6 && std::abs (session.clipLengthBeats (*takes) - 2.0) < 1.0e-6,
                                   "the region covers exactly the loop");
                            const auto offsetLast = takes->getPosition().getOffset().inSeconds();
                            session.setClipTake (*takes, 0);
                            check (session.clipTake (*takes) == 0 && std::abs (offsetLast - takes->getPosition().getOffset().inSeconds() - 2.0) < 0.05,
                                   "choosing take 1 plays the first pass (2 s earlier in the file)");
                            auto* tail = session.splitClip (*takes, 9.0);
                            if (check (tail != nullptr && session.clipTakeCount (*tail) == 3, "a split piece keeps its takes"))
                            {
                                session.setClipTake (*tail, 1);
                                check (session.clipTake (*tail) == 1 && session.clipTake (*takes) == 0
                                           && std::abs (tail->getPosition().getOffset().inSeconds() - (takes->getPosition().getOffset().inSeconds() + 0.5 + 1.0)) < 0.05,
                                       "each piece can play a different take (comping)");
                            }
                        }
                        session.setLoopEnabled (false);
                    }

                    // 오디오 펀치: 바탕 테이크(0~8박) 위에 2~4박만 다시 녹음한다.
                    // 그 구간의 옛 소리는 도려내고, 들어가기 전에 낸 소리는 버리고, 구간 끝에서 녹음이 저절로 끝난다
                    {
                        session.seek (0.0);
                        session.select (recTrack, nullptr);
                        for (auto* c : juce::Array<te::Clip*> (recTrack->getClips()))
                            session.deleteClip (*c);
                        check (session.startRecording(), "base take for the punch test");
                        feed (44100 * 4);
                        session.stopRecording();
                        if (session.isPlaying())
                            session.togglePlay();
                        const auto waveClips = [&]
                        {
                            juce::String d;
                            for (auto* c : recTrack->getClips())
                                d << juce::String (session.clipStartBeat (*c), 2) << "~" << juce::String (session.clipStartBeat (*c) + session.clipLengthBeats (*c), 2) << " ";
                            return d;
                        };
                        check (recTrack->getClips().size() == 1 && std::abs (session.clipLengthBeats (*recTrack->getClips()[0]) - 8.0) < 0.1,
                               "the base take is 8 beats long (" + waveClips() + ")");

                        session.setLoopRange (2.0, 4.0);
                        session.setPunchEnabled (true);
                        session.select (recTrack, nullptr);
                        session.seek (6.0);
                        const auto punchStarted = session.startRecording() && session.isPunchRecording();
                        const auto punchFrom = session.positionBeats();
                        check (punchStarted && std::abs (punchFrom + 2.0) < 0.1, "audio punch starts a bar before the range (" + juce::String (punchFrom, 2) + ")");
                        feed (22050); // 들어가기 전에 낸 소리 → 버린다
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (2100); // 프리롤 한 마디 = 2초
                        feed (44100 * 2); // 구간은 1초인데 2초를 흘려 넣는다 → 넘친 만큼은 잘린다
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (1200);
                        check (! session.isRecording() && ! session.isPunchRecording(), "recording stops by itself at the punch-out");
                        if (session.isPlaying())
                            session.togglePlay();

                        auto* punched = dynamic_cast<te::WaveAudioClip*> (session.selectedAnyClip());
                        bool left = false, right = false, overlap = false;
                        for (auto* c : recTrack->getClips())
                        {
                            const auto a = session.clipStartBeat (*c), b = a + session.clipLengthBeats (*c);
                            if (c == punched)
                                continue;
                            left = left || (std::abs (a) < 0.05 && std::abs (b - 2.0) < 0.01);
                            right = right || (std::abs (a - 4.0) < 0.01 && std::abs (b - 8.0) < 0.1);
                            overlap = overlap || (a < 4.0 - 0.01 && b > 2.0 + 0.01);
                        }
                        check (punched != nullptr && recTrack->getClips().size() == 3 && left && right && ! overlap,
                               "the old audio inside the range is cut out, the rest stays (" + waveClips() + ")");
                        if (punched != nullptr)
                        {
                            const auto a = session.clipStartBeat (*punched), b = a + session.clipLengthBeats (*punched);
                            check (a >= 2.0 - 0.01 && a < 2.6 && std::abs (b - 4.0) < 0.01,
                                   "the new take sits inside the range and ends at the punch-out (" + juce::String (a, 2) + "~" + juce::String (b, 2) + ")");
                        }
                        um.undo();
                        check (recTrack->getClips().size() == 1 && std::abs (session.clipLengthBeats (*recTrack->getClips()[0]) - 8.0) < 0.1,
                               "one undo brings the whole base take back (" + waveClips() + ")");
                        session.setPunchEnabled (false);
                        session.setLoopRange (0.0, 16.0);
                    }

                    // 입력 모니터링: 들어오는 소리를 그 트랙의 이펙트를 거쳐 바로 듣는다
                    {
                        auto& bus = InputMonitorBus::shared();
                        const auto monitorOn = [] (te::AudioTrack& t) -> te::Plugin*
                        {
                            for (auto* p : t.pluginList.getPlugins())
                                if (dynamic_cast<InputMonitorPlugin*> (p) != nullptr)
                                    return p;
                            return nullptr;
                        };
                        auto* other = session.addAudioTrack();
                        const auto effectsBefore = session.effectsOf (*recTrack).size();
                        check (session.setInputMonitor (recTrack) && session.inputMonitorTrack() == recTrack && session.isInputMonitoring (*recTrack),
                               "input monitoring turns on for an audio track");
                        auto* plugin = monitorOn (*recTrack);
                        check (plugin != nullptr && recTrack->pluginList.getPlugins().getFirst().get() == plugin
                                   && session.effectsOf (*recTrack).size() == effectsBefore && bus.activeId() == plugin->itemID.getRawID(),
                               "the monitor sits first in the chain and stays out of the effect list");

                        // 들어온 소리가 그 플러그인을 지나 트랙으로 나온다 (모으는 동안은 조용하고, 그 뒤로 이어진다)
                        juce::AudioBuffer<float> out (2, 512);
                        float peak = 0.0f;
                        if (plugin != nullptr)
                        {
                            for (int i = 0; i < 12; ++i)
                            {
                                feed (512);
                                out.clear();
                                te::MidiMessageArray midi;
                                plugin->applyToBuffer (te::PluginRenderContext (&out, 0, 512, &midi, 0.0, {}, true, false, false, false));
                                peak = juce::jmax (peak, out.getMagnitude (0, 512));
                            }
                        }
                        check (peak > 0.3f && peak < 0.45f && session.inputMonitorLevel() > 0.3f,
                               "the input comes out of the track and its level shows (" + juce::String (peak, 2) + ")");

                        // 오프라인 렌더(내보내기·얼리기)에는 섞이지 않는다
                        if (plugin != nullptr)
                        {
                            feed (2048);
                            out.clear();
                            te::MidiMessageArray midi;
                            plugin->applyToBuffer (te::PluginRenderContext (&out, 0, 512, &midi, 0.0, {}, true, false, true, false));
                            check (out.getMagnitude (0, 512) == 0.0f, "an export or freeze render does not pick up the live input");
                        }

                        // 다른 트랙으로 옮기면 하나만 남는다
                        check (other != nullptr && session.setInputMonitor (other) && session.inputMonitorTrack() == other
                                   && monitorOn (*recTrack) == nullptr && monitorOn (*other) != nullptr,
                               "moving it to another track leaves only one");
                        // 되돌리면 앞서 듣던 트랙으로 돌아간다
                        um.undo();
                        session.pollInputMonitor();
                        check (session.inputMonitorTrack() == recTrack && monitorOn (*other) == nullptr, "undo moves the monitor back");
                        // 한 번 더 되돌리면 꺼진다
                        um.undo();
                        session.pollInputMonitor();
                        check (session.inputMonitorTrack() == nullptr && bus.activeId() == 0 && monitorOn (*recTrack) == nullptr, "undoing the first one turns it off");

                        // 끄기, 트랙을 지우면 저절로 꺼지기
                        check (session.setInputMonitor (recTrack) && session.setInputMonitor (nullptr) && session.inputMonitorTrack() == nullptr
                                   && monitorOn (*recTrack) == nullptr,
                               "it turns off again");
                        if (other != nullptr)
                        {
                            session.setInputMonitor (other);
                            session.deleteTrack (*other);
                            session.pollInputMonitor();
                            check (session.inputMonitorTrack() == nullptr && bus.activeId() == 0, "deleting the monitored track turns it off");
                        }
                    }
                    session.seek (0.0);
                    session.deleteTrack (*recTrack);
                }
                session.setRecordTestInput (false);
            }
           #endif

                // 트랙 순서 바꾸기, 클립 이름
                auto* second = session.tracks()[1];
                session.moveTrack (*second, -1);
                check (session.tracks()[0] == second && session.tracks()[1] == src, "move a track up");
                session.moveTrack (*second, 1);
                check (session.tracks()[1] == second, "and back down");
                um.undo();
                um.undo();
                check (session.tracks()[0] == src, "undo track moves");
                session.setClipName (*clip, "Intro Bass");
                check (clip->getName() == "Intro Bass", "rename a clip");
                um.undo();
            }
        }

        //======================================================================
        // 오토메이션 실시간 쓰기 (터치 · 래치). 시험에는 소리 장치가 없어 재생 위치가 저절로 가지 않으므로 seek 으로 시간을 보낸다.
        {
            using Mode = Session::AutoWriteMode;
            const auto volume = Session::AutoParam::volume;
            auto* track = session.tracks()[0];
            auto* param = session.volumeOrPanParam (*track, volume);
            session.clearAutomation (*track, volume);
            const auto loopWas = session.loopEnabled();
            session.setLoopEnabled (false);
            session.setVolumeDb (*track, 0.0f, true);
            const auto norm = [&] (float db) { return param->valueRange.convertTo0to1 (te::decibelsToVolumeFaderPosition (db)); };
            const auto at = [&] (double beat) { return session.automationValueAt (*track, volume, beat); };
            const auto near = [] (float a, float b) { return std::abs (a - b) < 0.01f; };

            session.seek (2.0);
            session.togglePlay();
            check (session.isPlaying() && std::abs (session.positionBeats() - 2.0) < 0.05, "transport runs for the automation write test ("
                       + juce::String (session.positionBeats(), 2) + ")");

            // 읽기 모드: 재생 중에 움직여도 곡선은 그대로
            session.beginParamGesture (param);
            session.setVolumeDb (*track, -12.0f, true);
            session.automationWriteTick();
            session.endParamGesture (param);
            check (session.automation (*track, volume).empty() && ! session.isWritingAnyAutomation(), "read mode: moving a fader writes no automation");
            session.setVolumeDb (*track, 0.0f, true);

            // 터치: 잡고 있는 동안만 쓰고, 놓으면 원래 값으로 돌아간다
            session.setAutomationWriteMode (Mode::touch);
            session.seek (4.0);
            session.beginParamGesture (param);
            check (session.isWritingAutomation (param) && param->isCurrentlyRecording(), "touch mode: grabbing a fader while playing starts writing");
            session.setVolumeDb (*track, -6.0f, true);
            session.seek (5.0);
            session.automationWriteTick();
            session.seek (6.0);
            session.automationWriteTick(); // 같은 값으로 머문다
            session.setVolumeDb (*track, -12.0f, false);
            session.seek (7.0);
            session.automationWriteTick();
            session.seek (8.0);
            session.endParamGesture (param);
            check (! session.isWritingAnyAutomation() && ! param->isCurrentlyRecording(), "letting go ends the write");
            check (near (at (3.0), norm (0.0f)) && near (at (4.0), norm (0.0f)), "nothing changes before the touch (" + juce::String (at (3.0), 3) + ")");
            check (near (at (5.0), norm (-6.0f)) && near (at (5.9), norm (-6.0f)), "the held value is written (" + juce::String (at (5.5), 3) + " vs " + juce::String (norm (-6.0f), 3) + ")");
            check (near (at (7.0), norm (-12.0f)) && near (at (8.0), norm (-12.0f)), "and the next move after it");
            check (near (at (9.0), norm (0.0f)) && near (at (30.0), norm (0.0f)), "after letting go the curve returns to where it was (" + juce::String (at (9.0), 3) + ")");
            const auto touchPoints = session.automation (*track, volume).size();
            check (touchPoints >= 5 && touchPoints <= 7, "a held value costs one point, not one per tick (" + juce::String ((int) touchPoints) + " points)");
            session.undoManager().undo();
            check (session.automation (*track, volume).empty(), "one undo takes back the whole write (" + juce::String ((int) session.automation (*track, volume).size()) + " points left)");

            // 이미 곡선이 있는 곳을 터치로 덮어쓰면 그 구간의 옛 점은 사라지고, 놓은 뒤에는 옛 곡선으로 이어진다
            session.addAutomationPoint (*track, volume, 20.0, norm (-3.0f));
            session.addAutomationPoint (*track, volume, 22.0, norm (-30.0f));
            session.addAutomationPoint (*track, volume, 24.0, norm (-3.0f));
            session.addAutomationPoint (*track, volume, 40.0, norm (-3.0f));
            session.seek (21.0);
            session.beginParamGesture (param);
            session.setVolumeDb (*track, -9.0f, true);
            session.seek (21.05);
            session.automationWriteTick();
            session.seek (23.0);
            session.automationWriteTick();
            session.seek (26.0);
            session.endParamGesture (param);
            check (near (at (22.0), norm (-9.0f)) && near (at (25.0), norm (-9.0f)), "writing over existing automation replaces it (" + juce::String (at (22.0), 3) + ")");
            check (near (at (20.5), norm (-3.0f) + 0.25f * (norm (-30.0f) - norm (-3.0f))), "the curve before the touch keeps its shape (" + juce::String (at (20.5), 3) + ")");
            check (near (at (27.0), norm (-3.0f)) && near (at (35.0), norm (-3.0f)), "and it rejoins the old curve after the touch (" + juce::String (at (27.0), 3) + ")");

            // 래치: 놓아도 그 값으로 계속 쓰다가, 멈추면 끝난다
            session.setAutomationWriteMode (Mode::latch);
            session.seek (50.0);
            session.beginParamGesture (param);
            session.setVolumeDb (*track, -18.0f, true);
            session.seek (51.0);
            session.automationWriteTick();
            session.endParamGesture (param);
            check (session.isWritingAutomation (param), "latch mode keeps writing after the fader is released");
            session.seek (54.0);
            session.automationWriteTick();
            session.togglePlay();
            check (! session.isPlaying() && ! session.isWritingAnyAutomation(), "stopping ends a latched write");
            check (near (at (51.0), norm (-18.0f)) && near (at (54.0), norm (-18.0f)), "the latched value runs up to where playback stopped (" + juce::String (at (53.0), 3) + ")");

            // 멈춰 있을 때는 쓰지 않는다
            const auto pointsBefore = session.automation (*track, volume).size();
            session.beginParamGesture (param);
            session.setVolumeDb (*track, -1.0f, true);
            session.endParamGesture (param);
            check (! session.isWritingAnyAutomation() && session.automation (*track, volume).size() == pointsBefore, "nothing is written while stopped");

            session.setAutomationWriteMode (Mode::read);
            session.clearAutomation (*track, volume);
            session.setVolumeDb (*track, 0.0f, true);
            session.setLoopEnabled (loopWas);
            session.seek (0.0);
        }

        //======================================================================
        // 템포 / 루프
        session.setLoopRange (0.0, 16.0);
        session.setBpm (70.0);
        check (std::abs (session.loopEndBeat() - 16.0) < 0.01, "loop keeps 16 beats after tempo change");
        auto* firstClip = session.tracks()[0]->getClips().getFirst();
        check (std::abs (firstClip->getEndBeat().inBeats() - 16.0) < 0.01, "clip keeps 16 beats after tempo change");
        session.setBpm (140.0);

        //======================================================================
        // 저장 / 불러오기
        session.addEffect (*session.tracks()[2], "airwindows_tapedelay");
        session.setVolumeDb (*session.tracks()[2], -9.0f, true);
        session.setPan (*session.tracks()[3], -0.5f, true);
        // 순정 소리와 그 노브, 4OSC 프리셋이 저장되고 다시 열리는지 (패드 트랙 · 리드 트랙)
        const auto padSound = session.sound (*session.tracks()[2]);
        if (auto* pad = soundsOf (session.instrumentOf (*session.tracks()[2])))
            pad->getParameters()[0]->setValueNotifyingHost (0.31f);
        session.applyPreset (*session.tracks()[3], InstrumentPreset::pad);
        session.setTrackName (*session.tracks()[0], juce::String::fromUTF8 ("둥근 베이스"));
        session.setBpm (128.0);
        session.setMetronomeEnabled (true);
        const juce::String savedSynth = edition::gplParts ? "dexed" : "pulse-wave";
        if (session.setBuiltInInstrument (*session.tracks()[1], savedSynth))
            session.setProgram (*session.instrumentOf (*session.tracks()[1]), 7);
        check (session.save(), "save project");
        const auto saved = session.currentFile();

        check (session.saveAs ("Copy test") && session.currentFile().getFileName() == "Copy test.tracktionedit", "save as new name");
        check (! session.saveAs ("Demo"), "save as refuses to overwrite another project");
        check (! session.deleteProject (session.currentFile()), "cannot delete the open project");

        session.newProject (false);
        check (session.tracks().size() == 1 && session.tracks()[0]->getClips().size() == 1, "empty project has one track and clip");
        check (session.listProjects().size() == 3, "three projects listed");

        // 프로젝트 홈: 요약 읽기·복제·이름 바꾸기
        {
            const auto info = Session::readProjectInfo (saved);
            check (info.tracks == 4 && info.colours.size() == 4 && info.bpm > 0.0,
                   "project info reads tracks, colours and tempo (" + juce::String (info.tracks) + ", " + juce::String (info.bpm) + ")");
            const auto dup = session.duplicateProject (saved);
            check (dup.existsAsFile() && dup != saved && session.listProjects().size() == 4, "duplicate project");
            check (session.duplicateProject (saved).getFileNameWithoutExtension().endsWith (" 2"), "second duplicate gets a number");
            check (session.renameProject (dup, "Renamed") && ! dup.exists()
                       && saved.getSiblingFile ("Renamed.tracktionedit").existsAsFile(), "rename a closed project");
            check (! session.renameProject (saved.getSiblingFile ("Renamed.tracktionedit"), "Demo"), "rename refuses an existing name");
            const auto before = session.currentFile();
            check (session.renameProject (before, "Current renamed") && session.projectName() == "Current renamed" && ! before.exists(),
                   "rename the open project");
            for (auto& f : session.listProjects())
                if (f.getFileNameWithoutExtension() == "Renamed" || f.getFileNameWithoutExtension().contains (juce::String::fromUTF8 ("복사본")))
                    session.deleteProject (f);
            check (session.listProjects().size() == 3, "cleanup leaves three projects");
        }

        check (session.open (saved), "open saved project");
        const auto reopened = session.tracks();
        check (reopened.size() == 4, "reopened project has 4 tracks (" + juce::String (reopened.size()) + ")");
        if (reopened.size() == 4)
        {
            check (reopened[0]->getName() == juce::String::fromUTF8 ("둥근 베이스"), "Korean track name survives save/load");
            check (std::abs (session.volumeDb (*reopened[2]) + 9.0f) < 0.1f, "track volume survives save/load");
            check (std::abs (session.pan (*reopened[3]) + 0.5f) < 0.01f, "track pan survives save/load");
            auto* padSounds = soundsOf (session.instrumentOf (*reopened[2]));
            check (padSounds != nullptr && padSound.isNotEmpty() && session.sound (*reopened[2]) == padSound
                       && std::abs (padSounds->getParameters()[0]->getValue() - 0.31f) < 0.005f,
                   "a stock sound and its knobs survive save/load (" + session.sound (*reopened[2]) + ")");
            check (session.presetOf (*reopened[3]) == InstrumentPreset::pad, "instrument preset survives save/load");
            check (session.effectsOf (*reopened[2]).size() == 1
                       && session.effectsOf (*reopened[2])[0]->getPluginType() == "airwindows_tapedelay",
                   "effects survive save/load");
            auto* padSynth = session.synthOf (*reopened[3]);
            check (padSynth != nullptr && std::abs (padSynth->masterLevelValue.get() + 16.0f) < 0.01f
                       && std::abs (padSynth->masterLevel->getCurrentValue() + 16.0f) < 0.01f
                       && padSynth->reverbOnValue.get(),
                   "synth settings survive save/load");
            auto* clip = dynamic_cast<te::MidiClip*> (reopened[1]->getClips().getFirst());
            check (clip != nullptr && clip->getSequence().getNumNotes() == 48, "notes survive save/load");
            auto* keysInst = session.instrumentOf (*reopened[1]);
            check (keysInst != nullptr && builtInIdOf (*keysInst) == savedSynth && session.currentProgram (*keysInst) == 7,
                   savedSynth + " and its program survive save/load");
        }
        check (std::abs (session.bpm() - 128.0) < 0.01, "tempo survives save/load");
        check (session.metronomeEnabled(), "metronome setting survives save/load");
        check (! session.hasUnsavedChanges(), "opened project is clean");

        audio = test::renderToBuffer (session, sr);
        check (audio.getNumSamples() > 0 && audio.getMagnitude (0, audio.getNumSamples()) > 0.05f, "reopened project plays");

        // 자동 저장을 기대하는 상황: 바꾸고 소멸자에서 저장되는지
        session.setBpm (133.0);
        check (session.hasUnsavedChanges(), "change marks project dirty");
        juce::ignoreUnused (edit);
    }

    {
        Session again (folder, true);
        check (std::abs (again.bpm() - 133.0) < 0.01, "changes are saved on exit and the last project reopens");
    }

    //==========================================================================
    // Windows 플러그인 화면이 까맣기만 한지 알아보기 (포인터만 떠 있는 것도 빈 화면, 손잡이가 있으면 그려진 화면)
    {
        constexpr int w = 428, h = 285;
        std::vector<std::uint32_t> px ((size_t) (w * h), 0xff000000u);
        const auto fill = [&] (int x0, int y0, int fw, int fh, std::uint32_t c)
        {
            for (int y = y0; y < y0 + fh; ++y)
                for (int x = x0; x < x0 + fw; ++x)
                    px[(size_t) (y * w + x)] = c;
        };
        check (winscreen::mostlyOneColour (px.data(), w, h), "an all-black plug-in screen counts as blank");
        fill (4, 4, 12, 18, 0xffffffffu);
        check (winscreen::mostlyOneColour (px.data(), w, h), "a screen with only the mouse pointer counts as blank");
        fill (60, 60, 70, 70, 0xff3366ccu);
        check (! winscreen::mostlyOneColour (px.data(), w, h), "a screen with a knob on it does not count as blank");
        check (! winscreen::mostlyOneColour (nullptr, 0, 0), "a screen that cannot be read is not called blank");
    }

    //==========================================================================
    // Windows 플러그인 화면이 실제로 보이는 데 필요한 것: 앱의 OpenGL 이 비켜 있기 · Wine 설정(글꼴 · 창 관리자 없음)
    {
        juce::Component holder, editor, inner;
        holder.addAndMakeVisible (editor);
        editor.addAndMakeVisible (inner);
        check (! usesOwnOpenGL (holder), "a plain plug-in screen leaves the app's own GPU drawing on");
        inner.getProperties().set (winscreen::nativeSurface, true);
        check (usesOwnOpenGL (holder), "a Windows plug-in's screen makes the app's own GPU drawing step aside");

        const auto root = test::freshFolder ("wine-settings");
        bridge::Runtime rt;
        rt.id = "wine-box64";
        rt.root = root;
        rt.windowsPaths = true;
        rt.launcher = { root.getChildFile ("box64/box64").getFullPathName(), root.getChildFile ("wine/bin/wine").getFullPathName() };
        rt.hasScreen = true;
        const auto plain = bridge::windowsSettings (rt);
        check (plain.startsWith ("REGEDIT4\r\n") && plain.contains ("\"Graphics\"=\"x11,null\"") && plain.contains ("[HKEY_CURRENT_USER\\Software\\Wine\\X11 Driver]\r\n\"Managed\"=\"N\""),
               "Wine draws and closes its own windows (the app's X server has no window manager)");
        check (plain.contains ("[HKEY_CURRENT_USER\\Software\\Wine\\Fonts\\Replacements]") && plain.contains ("\"Verdana\"=\"Tahoma\"") && plain.contains ("\"Segoe UI\"=\"Tahoma\""),
               "Windows font names fall back to the one font Wine has");
        const auto fonts = root.getChildFile ("wine/share/wine/fonts");
        fonts.createDirectory();
        for (auto* f : { "LiberationSans-Regular.ttf", "DejaVuSans.ttf", "selawk.ttf" })
            fonts.getChildFile (f).create();
        const auto rich = bridge::windowsSettings (rt);
        check (rich.contains ("\"Arial\"=\"Liberation Sans\"") && rich.contains ("\"Verdana\"=\"DejaVu Sans\"") && rich.contains ("\"Segoe UI Semibold\"=\"Selawik Semibold\"")
                   && rich.contains ("\"Courier New\"=\"Tahoma\""),
               "fonts that came with the runtime are used under their Windows names");
        root.getChildFile ("gl").createDirectory();
        root.getChildFile ("gl/50_mesa.json").replaceWithText ("{}");
        check (! rich.contains ("UseEGL") && bridge::hasOpenGL (rt) && bridge::windowsSettings (rt).contains ("X11 Driver]\r\n\"Managed\"=\"N\"\r\n\"UseEGL\"=\"Y\""),
               "plug-ins that draw with OpenGL get it when the runtime has it");
        {
            // 플러그인이 여는 인터넷 주소: Wine 이 부르는 스크립트 → 앱. 주소는 글자 하나 바뀌지 않고, 다른 것(파일 등)은 열지 않는다
            const auto script = bridge::writeLinkScript (rt);
            const auto address = juce::String ("https://example.com/license?m=a%2Bb+c%3D&n=1#x");
            juce::ChildProcess sh;
            const auto run = [&sh, &script] (const juce::String& what)
            {
                return sh.start (juce::StringArray { "/bin/sh", script.getFullPathName(), what }) && sh.waitForProcessToFinish (5000);
            };
            const auto ran = run (address) && run ("file:///etc/passwd") && run ("javascript:alert(1)");
            const auto links = bridge::takeOpenedLinks();
            check (ran && links == juce::StringArray (address) && bridge::takeOpenedLinks().isEmpty()
                       && rich.contains ("[HKEY_CURRENT_USER\\Software\\Wine\\WineBrowser]") && rich.contains (script.getFullPathName()),
                   "a web page a Windows plug-in opens (a licence button) reaches the app unchanged (" + links.joinIntoString (" | ") + ")");
            run (address);
            root.getChildFile ("open-url.txt").setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::seconds (60));
            check (bridge::takeOpenedLinks().isEmpty() && ! root.getChildFile ("open-url.txt").exists(), "an old address is not opened later out of the blue");
        }

        rt.hasScreen = false;
        check (bridge::windowsSettings (rt).contains ("\"Graphics\"=\"null\"") && ! bridge::windowsSettings (rt).contains ("Managed"), "a runtime without a screen keeps the null driver");
        rt.launcher = { "/usr/bin/wine" };
        check (bridge::windowsSettings (rt).isEmpty(), "a PC's own Wine is left as it is");
        root.deleteRecursively();
    }

    //==========================================================================
    // 자동 저장: 뒤에서 쓴다 · 다 쓴 파일에 고친 것이 들어 있다 · 못 쓰면 '저장 안 됨' 으로 돌아온다
    {
        const auto autoFolder = test::freshFolder ("autosave");
        Session session (autoFolder, false);
        session.newProject (false);
        session.setBpm (111.0);
        const auto file = session.currentFile();
        session.autoSave();
        check (session.isAutoSaving() && ! session.hasUnsavedChanges(), "autosave hands the writing to a background thread");
        session.setBpm (112.0); // 쓰는 동안 고친 것은 이번 저장에 섞이지 않고, 아직 저장 안 된 것으로 남는다
        session.finishAutoSave();
        check (session.hasUnsavedChanges(), "an edit made while autosave is writing is still unsaved");
        const auto info = Session::readProjectInfo (file);
        check (! file.getSiblingFile (file.getFileName() + ".saving").exists() && std::abs (info.bpm - 111.0) < 0.01,
               "the autosaved file has the project as it was when saving began (" + juce::String (info.bpm, 1) + " BPM)");
        session.autoSave();
        check (session.open (file) && std::abs (session.bpm() - 112.0) < 0.01, "opening a project waits for its autosave to finish");

        session.setBpm (113.0);
        autoFolder.deleteRecursively(); // 쓸 곳이 없어졌다 (저장 공간이 빠진 것처럼)
        session.autoSave();
        session.finishAutoSave();
        check (session.hasUnsavedChanges(), "a failed autosave leaves the project marked as unsaved, so it is tried again");
        autoFolder.createDirectory();
        check (session.save() && ! session.hasUnsavedChanges(), "and it can be saved once the folder is back");
    }

    // 트랙 여러 개를 한꺼번에 만드는 일은 '고른 것이 바뀜' 을 한 번만 알린다 (패널마다 여러 번 새로 만들지 않게)
    {
        struct Counter : Session::Listener
        {
            void selectionChanged() override { ++selections; }
            void editReplaced() override { ++replaced; }
            int selections = 0, replaced = 0;
        } counter;
        const auto onceFolder = test::freshFolder ("notifyonce");
        Session session (onceFolder, false);
        session.addListener (&counter);
        session.newProject (Session::ProjectTemplate::band);
        check (counter.replaced == 1 && counter.selections == 1 && session.tracks().size() == 3 && session.selectedClip() != nullptr,
               "making a project with several tracks notifies the screen once (" + juce::String (counter.selections) + ")");
        {
            double shortest = 1.0e9;
            for (auto* t : session.tracks())
                for (auto* c : t->getClips())
                    shortest = juce::jmin (shortest, session.clipStartBeat (*c) + session.clipLengthBeats (*c));
            check (session.chordEvents().size() == 8 && shortest > 31.9 && session.loopEnabled() && std::abs (session.loopEndBeat() - 32.0) < 0.01,
                   "the band starts with eight full bars to hear (" + juce::String (shortest, 1) + " beats)");
        }
        session.removeListener (&counter);
    }

    //==========================================================================
    // 신스 데모 (캐논): 드럼 + Pulse Wave 넷, 프리셋이 맞게 들어가고 소리가 난다
    {
        const auto canonFolder = test::freshFolder ("canon");
        Session session (canonFolder, false);
        session.newProject (Session::ProjectTemplate::canon);
        const auto all = session.tracks();
        int synths = 0;
        juce::StringArray programs;
        for (auto* t : all)
            if (auto* inst = session.instrumentOf (*t); inst != nullptr && session.instrumentLabel (*t) == "Pulse Wave")
            {
                ++synths;
                programs.add (session.programNames (*inst)[session.currentProgram (*inst)]);
            }
        check (all.size() == 5 && synths == 4 && std::abs (session.bpm() - 90.0) < 0.01,
               "the synth demo has drums and four Pulse Wave tracks (" + programs.joinIntoString (", ") + ")");
        check (programs.joinIntoString ("|") == juce::String::fromUTF8 ("베이스 / 퓨처 베이스 저음|패드 / 넓은 소우 패드|플럭 / 퓨처 플럭|리드 / 슈퍼소우 리드"),
               "each of them gets its preset");
        session.setLoopRange (32.0, 36.0); // 뒤 8마디 (모든 트랙이 연주)
        double canonRate = 44100.0;
        const auto heard = test::renderToBuffer (session, canonRate, true);
        check (heard.getNumSamples() > 0 && heard.getMagnitude (0, heard.getNumSamples()) > 0.05f && test::rms (heard) > 0.01f,
               "the synth demo plays (peak " + juce::String (heard.getMagnitude (0, juce::jmax (1, heard.getNumSamples())), 3) + ")");
    }

    //==========================================================================
    // LMMS 프로젝트 가져오기 (PD_LMMS_TEST=<.mmpz> 가 있을 때만: 공개 데모 곡으로 확인)
    if (const juce::File lmms (juce::SystemStats::getEnvironmentVariable ("PD_LMMS_TEST", {})); lmms.existsAsFile())
    {
        Session session (test::freshFolder ("lmms"), false);
        session.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session.tracks())
            session.deleteTrack (*t);
        juce::FileInputStream in (lmms);
        juce::String report;
        const auto n = session.importLmms (in, lmms.getFileName(), report);
        std::cout << report << std::endl;
        check (n >= 5 && session.tracks().size() == n, "an LMMS project comes in as tracks (" + juce::String (n) + ")");
        session.setLoopRange (64.0, 80.0);
        double rate = 44100.0;
        const auto heard = test::renderToBuffer (session, rate, true);
        check (heard.getNumSamples() > 0 && test::rms (heard) > 0.005f, "the imported LMMS song plays (rms " + juce::String (test::rms (heard), 4) + ")");
    }

    //==========================================================================
    // 트랙 스택 (묶음): 따로 연 프로젝트에서 (위 시험들의 되돌리기 횟수와 섞이지 않게)
    {
        const auto stackFolder = test::freshFolder ("stacks");
        Session session (stackFolder, false);
        session.newProject (true);
        auto& um = session.undoManager();
        double sr = 44100.0;
        const auto all = session.tracks();
        if (check (all.size() == 4, "demo project for the stack test"))
        {
            auto* a = all[0];
            auto* b = all[1];
            auto* c = all[2];
            auto* d = all[3];
            const auto order = [&]
            {
                juce::String text;
                for (auto* t : session.tracks())
                    text << (t == a ? "a" : t == b ? "b" : t == c ? "c" : t == d ? "d" : session.isStack (*t) ? "S" : "?")
                         << (session.stackOf (*t) != nullptr ? "'" : "") << " ";
                return text.trim();
            };
            session.setLoopRange (0.0, 4.0);
            const auto level = [&] { return test::rms (test::renderToBuffer (session, sr, true)); };
            // 신스 소리는 렌더할 때마다 10% 가까이 달라지기도 해서 넉넉히 비교한다 (팬 법칙 같은 실수는 3 dB = 30% 라 그래도 걸린다)
            const auto near = [] (float x, float y) { return std::abs (x - y) <= juce::jmax (x, y) * 0.2f + 1.0e-5f; };

            // a 와 d 는 뮤트해 두고 b + c 만으로 잰다
            session.setMute (*a, true);
            session.setMute (*d, true);
            const auto bc = level();
            check (bc > 0.005f, "the two tracks to group are audible (" + juce::String (bc, 4) + ")");

            // 묶기
            auto* stack = session.createStack ({ b, c }, "Group");
            if (check (stack != nullptr && session.isStack (*stack) && order() == "a S b' c' d"
                           && session.stackOf (*b) == stack && session.stackOf (*c) == stack && session.stackOf (*a) == nullptr
                           && session.stackMembers (*stack).size() == 2
                           && b->getOutput().getDestinationTrack() == stack && c->getOutput().getDestinationTrack() == stack
                           && stack->getClips().isEmpty() && session.instrumentLabel (*stack) == "Stack",
                       "create a stack: the stack track sits above its members and they play into it (" + order() + ")"))
            {
                const auto grouped = level();
                check (near (grouped, bc), "grouping alone does not change the level (" + juce::String (grouped, 5) + " vs " + juce::String (bc, 5) + ")");
                um.undo();
                check (order() == "a b c d" && b->getOutput().getDestinationTrack() == nullptr && session.stackOf (*b) == nullptr, "one undo removes the stack (" + order() + ")");
                um.redo();
                stack = nullptr;
                for (auto* t : session.tracks())
                    if (session.isStack (*t))
                        stack = t;
                session.repairStackRouting();
                check (stack != nullptr && order() == "a S b' c' d" && b->getOutput().getDestinationTrack() == stack, "redo brings it back (" + order() + ")");
            }

            if (stack != nullptr)
            {
                // 묶음 트랙의 뮤트 · 볼륨 · 솔로가 구성원 모두에 걸린다
                session.setMute (*stack, true);
                const auto stackMuted = level();
                check (stackMuted < 1.0e-5f, "muting the stack silences its members (" + juce::String (stackMuted, 6) + ")");
                session.setMute (*stack, false);
                session.setVolumeDb (*stack, -40.0f, true);
                const auto turnedDown = level();
                check (turnedDown > bc * 0.003f && turnedDown < bc * 0.03f,
                       "the stack fader turns its members down together (" + juce::String (turnedDown / bc, 4) + " of the level at -40 dB)");
                session.setVolumeDb (*stack, 0.0f, true);
                session.setMute (*a, false);
                session.setMute (*d, false);
                const auto everything = level();
                session.setSolo (*stack, true);
                const auto stackSolo = level();
                check (near (stackSolo, bc) && everything > bc * 1.3f,
                       "soloing the stack plays just its members (" + juce::String (stackSolo, 5) + " vs " + juce::String (bc, 5) + ", all " + juce::String (everything, 5) + ")");
                session.setSolo (*stack, false);
                session.setSolo (*b, true);
                const auto soloMember = level();
                session.setSolo (*b, false);
                check (soloMember > 0.002f && soloMember < everything * 0.9f, "a soloed member still reaches the output through its stack (" + juce::String (soloMember, 5) + ")");
                check (session.createClip (*stack, 0.0, 4.0) == nullptr && stack->getClips().isEmpty(), "a stack track takes no regions");
                session.select (stack, nullptr);
                check (! session.startRecording() && ! session.isRecording() && session.lastRecordError().isNotEmpty(), "and cannot be recorded on");

                // 접기: 구성원 줄이 숨고, 숨은 트랙을 고르고 있었으면 묶음 트랙을 고른다
                session.select (b, nullptr);
                session.setStackFolded (*stack, true);
                check (session.stackFolded (*stack) && session.visibleTracks().size() == 3 && ! session.visibleTracks().contains (b)
                           && session.selectedTrack() == stack && session.tracks().size() == 5,
                       "folding hides the member rows and selects the stack");
                session.setStackFolded (*stack, false);
                check (session.visibleTracks().size() == 5, "unfolding shows them again");

                // 순서 바꾸기: 묶음은 한 덩어리
                session.moveTrack (*a, 1);
                check (order() == "S b' c' a d", "a track moved down jumps over the whole stack (" + order() + ")");
                um.undo();
                session.moveTrack (*stack, 1);
                check (order() == "a d S b' c'" && b->getOutput().getDestinationTrack() == stack, "moving the stack takes its members along (" + order() + ")");
                um.undo();
                session.moveTrack (*b, 1);
                check (order() == "a S c' b' d", "a member moves inside its stack (" + order() + ")");
                session.moveTrack (*b, 1);
                check (order() == "a S c' b' d", "but not out of it");
                um.undo();
                check (order() == "a S b' c' d", "undo restores the order (" + order() + ")");

                // 넣고 빼기
                check (session.addToStack (*d, *stack) && order() == "a S b' c' d'" && d->getOutput().getDestinationTrack() == stack, "add a track to the stack (" + order() + ")");
                session.removeFromStack (*b);
                check (order() == "a S c' d' b" && b->getOutput().getDestinationTrack() == nullptr && session.stackOf (*b) == nullptr,
                       "take a track out: it lands right below the stack and plays to the master again (" + order() + ")");
                um.undo();
                um.undo();
                check (order() == "a S b' c' d" && d->getOutput().getDestinationTrack() == nullptr && b->getOutput().getDestinationTrack() == stack,
                       "undo both (" + order() + ")");

                // 복제: 구성원의 사본은 같은 묶음으로, 묶음을 복제하면 구성원까지 통째로
                auto* copy = session.duplicateTrack (*c);
                check (copy != nullptr && session.stackOf (*copy) == stack && copy->getOutput().getDestinationTrack() == stack
                           && session.tracks().indexOf (copy) == session.tracks().indexOf (c) + 1,
                       "a duplicated member stays in the stack");
                um.undo();
                auto* stackCopy = session.duplicateTrack (*stack);
                bool copiesRouted = stackCopy != nullptr && session.isStack (*stackCopy) && stackCopy != stack;
                if (copiesRouted)
                {
                    const auto copies = session.stackMembers (*stackCopy);
                    copiesRouted = copies.size() == 2 && session.tracks().indexOf (stackCopy) == 4 && session.tracks().size() == 8
                                   && session.stackMembers (*stack).size() == 2;
                    for (auto* m : copies)
                        copiesRouted = copiesRouted && m->getOutput().getDestinationTrack() == stackCopy && m->getClips().size() > 0;
                }
                check (copiesRouted, "duplicating a stack copies its members too, wired to the new stack");
                um.undo();
                check (session.tracks().size() == 5 && order() == "a S b' c' d", "undo the stack copy (" + order() + ")");

                // 출력이 어긋나면 묶음 정보대로 바로잡는다. 이름만 어긋난 것은 (트랙의 자리가 바뀌었을 때) 나가는 곳을 바꾸지 않는다
                auto device = b->state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE);
                device.setProperty (te::IDs::name, "track 1", nullptr);
                check (b->getOutput().getDestinationTrack() == stack, "a stale name does not send a member elsewhere");
                device.setProperty ("pulseDest", a->itemID.toVar(), nullptr);
                check (b->getOutput().getDestinationTrack() == a, "(a wrong output is in place)");
                session.repairStackRouting();
                check (b->getOutput().getDestinationTrack() == stack, "a member's output is repaired from the stack information");

                // 저장하고 다시 열어도 그대로 (트랙 순서를 바꾼 뒤에도)
                // 새 프로젝트에서는 첫 트랙이 프로젝트의 첫 자식이다: 그래도 맨 위로 올라가야 한다
                session.moveTrack (*stack, -1);
                check (order() == "S b' c' a d", "a stack moves to the very top with its members (" + order() + ")");
                session.moveTrack (*d, -1);
                session.moveTrack (*d, -1);
                check (order() == "d S b' c' a", "and a plain track moves to the very top of a new project (" + order() + ")");
                um.undo();
                um.undo();
                check (order() == "S b' c' a d", "undo puts it back (" + order() + ")");
                check (session.save(), "save a project with a stack");
                const auto file = session.currentFile();
                session.newProject (false);
                if (check (session.open (file), "reopen it"))
                {
                    const auto reopened = session.tracks();
                    bool ok = reopened.size() == 5 && session.isStack (*reopened[0]);
                    if (ok)
                    {
                        const auto members = session.stackMembers (*reopened[0]);
                        ok = members.size() == 2 && members[0] == reopened[1] && members[1] == reopened[2]
                             && reopened[1]->getOutput().getDestinationTrack() == reopened[0]
                             && reopened[2]->getOutput().getDestinationTrack() == reopened[0]
                             && reopened[3]->getOutput().getDestinationTrack() == nullptr;
                    }
                    check (ok, "the stack and its routing survive save/load");
                    session.setLoopRange (0.0, 4.0);
                    session.setMute (*reopened[3], true);
                    session.setMute (*reopened[4], true);
                    const auto after = level();
                    check (near (after, bc), "and it sounds the same (" + juce::String (after, 5) + " vs " + juce::String (bc, 5) + ")");

                    // 묶음 트랙을 지우면 묶음만 풀린다
                    if (ok)
                    {
                        auto* first = reopened[1];
                        session.deleteTrack (*reopened[0]);
                        check (session.tracks().size() == 4 && ! session.isStack (*session.tracks()[0]) && session.tracks()[0] == first
                                   && first->getOutput().getDestinationTrack() == nullptr && session.stackOf (*first) == nullptr,
                               "deleting the stack track only dissolves the stack");
                        const auto dissolved = level();
                        check (near (dissolved, bc), "and the tracks still play (" + juce::String (dissolved, 5) + ")");
                        session.undoManager().undo();
                        session.repairStackRouting();
                        check (session.tracks().size() == 5 && session.isStack (*session.tracks()[0])
                                   && session.tracks()[1]->getOutput().getDestinationTrack() == session.tracks()[0],
                               "undo brings the stack back");
                    }
                }
            }
        }
        stackFolder.deleteRecursively();
    }

    //==========================================================================
    selfTestAudioEdit (check);

    //==========================================================================
    // 리전 합치기 · 표현 덧입히기
    selfTestJoin (check);
    selfTestEdits (check);
    selfTestMixEffects (check);
    selfTestMixInSession (check);
    selfTestOwnSounds (check);
    selfTestLoudness (check);
    selfTestVoice (check);
    selfTestVoiceInSession (check);
    selfTestScoreFiles (check);
    selfTestTempo (check);
    selfTestMaster (check);
    selfTestScore (check);
    selfTestExpression (check);

    // Loop Grid (따로 연 프로젝트에서)
    selfTestLiveLoops (check);

    //==========================================================================
    // 코드 트랙 (따로 연 프로젝트에서)
    selfTestChords (check);

    //==========================================================================
    // MIDI 배우기 (따로 연 프로젝트에서)
    selfTestMidiLearn (check);

    //==========================================================================
    // 사이드체인 (따로 연 프로젝트에서, 진짜 소리로)
    selfTestSidechain (check);

    //==========================================================================
    // 자유 버스 (따로 연 프로젝트에서)
    selfTestBuses (check);

    //==========================================================================
    // Flex (따로 연 프로젝트에서, 렌더해서)
    selfTestFlex (check);

    //==========================================================================
    // Pulse Band (따로 연 프로젝트에서)
    selfTestPlayers (check);

    //==========================================================================
    // 저장은 되돌리기 단계를 만들지 않는다 (4OSC 가 저장할 때 상태를 트리에 다시 쓰던 것: 자동 저장 뒤 되돌리기를 두 번 눌러야 했다)
    {
        const auto saveFolder = test::freshFolder ("saveundo");
        Session s2 (saveFolder, false);
        s2.newProject (false);
        auto* synth = s2.addInstrumentTrack (InstrumentPreset::keys);
        if (check (synth != nullptr, "(a 4OSC synth track)"))
        {
            s2.setBpm (97.0);
            const auto before = s2.undoManager().getUndoDescriptions().joinIntoString (" | ");
            check (s2.save(), "(save)");
           #if JUCE_MODAL_LOOPS_PERMITTED
            juce::MessageManager::getInstance()->runDispatchLoopUntil (600); // 엔진의 350ms 새 단계 타이머까지
           #endif
            check (s2.save(), "(save again)");
            const auto after = s2.undoManager().getUndoDescriptions().joinIntoString (" | ");
            s2.undo();
            check (before == after && std::abs (s2.bpm() - 97.0) > 0.01,
                   "saving adds no undo step, so one undo still reverts the last edit (" + before.substring (0, 60) + " -> " + after.substring (0, 60) + ")");
        }
        saveFolder.deleteRecursively();
    }

    //==========================================================================
    // Stem Separator (모델이 있을 때만)
    selfTestStemsLowLevel (check);
    selfTestStemsSession (check);

    //==========================================================================
    // Splice 공식 연결 (흉내 서버)
    test::selfTestSplice (check);
    test::selfTestDrums (check);
    test::selfTestSounds (check);
    test::selfTestDsp (check);
    test::selfTestApkDelta (check);
    test::selfTestStream (check);
    test::selfTestCores (check);
    selfTestStandIns (check);
    selfTestOrchestraRepeat (check);
    selfTestOrchestraChord (check);
    selfTestColdExport (check);
    selfTestResetForgets (check);
    selfTestSameExport (check);
    selfTestStemsAddUp (check);
    selfTestExportAfterAnything (check);
    selfTestParamLifetime (check);
    selfTestWaitingJobs (check);
    selfTestSavedSong (check);
    selfTestFrozenPlayback (check);
    selfTestHearWhatYouExport (check);
    selfTestUndoExact (check);
    selfTestAiText (check);
    selfTestAiTools (check);
    selfTestAiListening (check);
    selfTestAiEndpoint (check);
    selfTestAiLink (check);
    selfTestAiChat (check);
    test::selfTestFiles (check);
    test::selfTestDawProject (check);
    test::selfTestSynthVoices (check);
    test::selfTestLink (check);
    test::selfTestMidiDevices (check);

    //==========================================================================
    // 예전 방식(박 하나 = 박자표 분모의 음표)으로 저장된 6/8 프로젝트를 열면:
    // 박자표가 우리 목록으로 옮겨지고, 듣던 빠르기가 그대로이게 템포 숫자가 두 배가 되고, 메트로놈 설정도 따라온다
    {
        const auto oldFolder = test::freshFolder ("old-signature");
        Session session (oldFolder, false);
        session.newProject (true);
        session.setBpm (100.0);
        auto& edit = session.edit();
        edit.state.removeChild (edit.state.getChildWithName ("PDTIMESIGS"), nullptr);
        edit.state.getChildWithName (te::IDs::CLICKTRACK).removeProperty ("pdOn", nullptr);
        edit.tempoSequence.getTimeSig (0)->numerator = 6;
        edit.tempoSequence.getTimeSig (0)->denominator = 8;
        edit.clickTrackEnabled = true;
        const auto oldBarSeconds = edit.tempoSequence.toTime (te::BeatPosition::fromBeats (3.0)).inSeconds();
        check (std::abs (oldBarSeconds - 0.9) < 1.0e-6, "(old model: three eighth-note beats last 0.9 s at 100)");
        check (session.save(), "save a project in the old time signature format");
        const auto file = session.currentFile();
        session.newProject (false);
        if (check (session.open (file), "open it again"))
        {
            const auto sigs = session.timeSignatures();
            auto* engineSig = session.edit().tempoSequence.getTimeSig (0);
            check (sigs.size() == 1 && sigs[0].numerator == 6 && sigs[0].denominator == 8 && engineSig->numerator.get() == 4 && engineSig->denominator.get() == 4,
                   "the 6/8 signature moves into the project's own list");
            check (std::abs (session.bpm() - 200.0) < 0.01 && std::abs (session.beatsToSeconds (3.0) - oldBarSeconds) < 1.0e-6,
                   "and the tempo number doubles so it plays as fast as before (" + juce::String (session.bpm(), 1) + " BPM, bar " + juce::String (session.beatsToSeconds (3.0), 3) + " s)");
            check (session.metronomeEnabled() && ! session.edit().clickTrackEnabled.get(), "the metronome setting carries over to our own metronome");
            check (! session.hasUnsavedChanges(), "opening an old project does not mark it changed");
        }
        oldFolder.deleteRecursively();
    }

    folder.deleteRecursively();
    return check.finish ("SELFTEST");
}

} // namespace pd
