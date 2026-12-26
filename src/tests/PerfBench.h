#pragma once

#include "TestUtils.h"
#include "ClockedAudioDevice.h"
#include "../ui/MainComponent.h"
#if JUCE_LINUX
 #include <malloc.h>
#endif
#if ! JUCE_WINDOWS
 #include <csignal>
 #include <time.h>
#endif

namespace pd
{

#if JUCE_MODAL_LOOPS_PERMITTED

/** `PocketDAW --perfbench`: 큰 곡(트랙 32 · 리전 500 남짓 · 코드 64)에서 자주 하는 일의 시간을 잰다.
    고치기 전후를 같은 기계에서 견주는 데 쓴다 (숫자 하나하나보다 비율을 본다). 한 줄에 하나: "이름  ms". */
inline int runPerfBench()
{
    ui::animationsEnabled() = false;
    settings::setFlag ("controllerLane", false);
    settings::setFlag ("liveLoops", false);
    settings::setAdaptToInput (true); // 기본값으로 (다른 시험이 꺼 두었을 수 있다)

    const auto cpuMs = []
    {
       #if JUCE_WINDOWS
        return juce::Time::getMillisecondCounterHiRes();
       #else
        timespec ts {};
        clock_gettime (CLOCK_THREAD_CPUTIME_ID, &ts);
        return (double) ts.tv_sec * 1000.0 + (double) ts.tv_nsec / 1.0e6;
       #endif
    };
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    // PD_BENCH_PROFILE=이름 이면 그 구간을 SIGUSR1 로 감싼다 (밖에서 붙인 표본 도구가 그 구간만 보게)
    const auto profiled = juce::SystemStats::getEnvironmentVariable ("PD_BENCH_PROFILE", {});
    const auto mark = [&profiled] (const juce::String& name)
    {
        juce::ignoreUnused (name);
       #if ! JUCE_WINDOWS
        if (profiled.isNotEmpty() && name.contains (profiled))
            std::raise (SIGUSR1);
       #endif
    };
    const auto print = [] (const juce::String& name, double ms, const juce::String& note = {})
    {
        std::cout << name.paddedRight (' ', 44) << juce::String (ms, 3).paddedLeft (' ', 10) << " ms  " << note << std::endl;
    };
    /** 여러 번 해서 가운데 값 (이 스레드의 CPU 시간). */
    const auto median = [&] (int runs, const std::function<void()>& fn, const juce::String& name = {})
    {
        mark (name);
        const juce::ScopeGuard done { [&] { mark (name); } };
        std::vector<double> t;
        for (int i = 0; i < runs; ++i)
        {
            const auto a = cpuMs();
            fn();
            t.push_back (cpuMs() - a);
        }
        std::sort (t.begin(), t.end());
        return t[t.size() / 2];
    };

    const auto folder = test::freshFolder ("perfbench");
    Session session (folder, true);
    const auto clocked = test::useClockedAudio (session); // PD_CLOCKED_AUDIO=512 이면 재생 그래프까지 실기기처럼
    auto main = std::make_unique<MainComponent> (session);
    main->setSize (1105, 692); // 태블릿 (Lenovo TB322FC) 의 논리 크기
    main->addToDesktop (0);
    main->setVisible (true);
    pump (200);

    // ---- 큰 곡 ----
    const auto wav = folder.getChildFile ("sine.wav");
    test::writeSineWav (wav, 8.0);
    {
        const auto t0 = cpuMs();
        for (int i = 0; i < 24; ++i)
        {
            auto* t = session.addInstrumentTrack ((InstrumentPreset) (i % 3), "Track " + juce::String (i + 1));
            if (t == nullptr)
                continue;
            for (int c = 0; c < 20; ++c)
                if (auto* clip = session.createClip (*t, c * 8.0, 8.0))
                    for (int n = 0; n < 64; ++n)
                        clip->getSequence().addNote (40 + (n * 7 + i * 3 + c) % 36, te::BeatPosition::fromBeats (n * 0.125),
                                                     te::BeatDuration::fromBeats (0.12), 60 + n, 0, nullptr);
        }
        for (int i = 0; i < 8; ++i)
            if (auto* t = session.addAudioTrack ("Audio " + juce::String (i + 1)))
                for (int c = 0; c < 4; ++c)
                {
                    juce::FileInputStream in (wav);
                    session.importAudio (in, "sine.wav", c * 32.0, t);
                }
        for (int c = 0; c < 64; ++c)
            session.setChord (c * 4.0, chords::Chord { (c * 5) % 12, chords::Quality::major });
        print ("build song", cpuMs() - t0, juce::String (session.tracks().size()) + " tracks");
    }
    pump (1500); // 파형을 읽을 시간
    auto* first = session.tracks().getFirst();
    auto* firstClip = dynamic_cast<te::MidiClip*> (first->getClips().getFirst());
    session.select (first, firstClip);
    pump (200);

    // ---- 그리기 (소프트웨어, 배율 2.75) ----
    const float scale = 2.7511f;
    const auto paint = [&] (const juce::String& name, juce::Component& c, juce::Rectangle<int> area = {})
    {
        if (area.isEmpty())
            area = c.getLocalBounds();
        juce::Image image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) area.getWidth() * scale)),
                           juce::jmax (1, juce::roundToInt ((float) area.getHeight() * scale)), true, juce::SoftwareImageType());
        const auto once = [&]
        {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::translation ((float) -area.getX(), (float) -area.getY()).scaled (scale));
            g.reduceClipRegion (area);
            c.paintEntireComponent (g, true);
        };
        once();
        print ("paint " + name, median (15, once), juce::String (area.getWidth()) + "x" + juce::String (area.getHeight()));
    };
    main->showPanel (MainComponent::Panel::none);
    pump (100);
    auto& arr = main->arrange();
    paint ("window (tracks only)", *main);
    paint ("tracks", arr);
    paint ("tracks: playhead strip", arr, arr.getLocalBounds().withWidth (20).withX (arr.getWidth() / 2));
    main->showPanel (MainComponent::Panel::editor);
    pump (100);
    auto& roll = main->pianoRoll();
    paint ("piano roll", roll);
    paint ("piano roll: playhead strip", roll, roll.getLocalBounds().withWidth (20).withX (roll.getWidth() / 2));
    main->showPanel (MainComponent::Panel::mixer);
    pump (100);
    paint ("mixer", main->mixer());

    /** 그 구간에 무엇이 몇 번 불렸는지 (PD_PERF 기록의 차이). PD_BENCH_VERBOSE=1 일 때만. */
    const auto verbose = juce::SystemStats::getEnvironmentVariable ("PD_BENCH_VERBOSE", {}) == "1";
    std::map<juce::String, perf::Stat> before;
    const auto countFrom = [&before] { before = perf::Log::get().stats; };
    const auto printCounts = [&] (double seconds)
    {
        if (! verbose)
            return;
        std::vector<std::pair<juce::String, perf::Stat>> d;
        for (const auto& [name, st] : perf::Log::get().stats)
            if (const auto n = st.count - before[name].count; n > 0)
                d.push_back ({ name, { n, 0, st.totalMs - before[name].totalMs, 0.0 } });
        std::sort (d.begin(), d.end(), [] (const auto& a, const auto& b) { return a.second.totalMs > b.second.totalMs; });
        for (const auto& [name, st] : d)
            std::cout << "      " << name.paddedRight (' ', 30) << juce::String (st.count / seconds, 1) << "/s  "
                      << juce::String (st.totalMs / seconds, 2) << " ms/s" << std::endl;
    };

    // ---- 재생하는 동안 화면 스레드가 쓰는 CPU (창에 실제로 그리며, 재생 위치를 30분의 1초마다 옮긴다) ----
    const auto playing = [&] (const juce::String& name)
    {
        session.seek (0.0);
        pump (300);
        const double seconds = 4.0;
        mark (name);
        countFrom();
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto t0 = cpuMs();
        while (juce::Time::getMillisecondCounterHiRes() - start < seconds * 1000.0)
        {
            session.seek ((juce::Time::getMillisecondCounterHiRes() - start) / 1000.0 * 2.0);
            pump (16);
        }
        mark (name);
        print ("playing 1 s: " + name, (cpuMs() - t0) / seconds, "message thread CPU");
        printCounts (seconds);
    };
    main->showPanel (MainComponent::Panel::none);
    playing ("tracks");
    main->showPanel (MainComponent::Panel::editor);
    playing ("tracks + piano roll");
    main->showPanel (MainComponent::Panel::mixer);
    playing ("tracks + mixer");
    main->showPanel (MainComponent::Panel::editor);
    main->showSide (MainComponent::Side::inspector);
    playing ("tracks + roll + inspector");
    {
        session.seek (0.0);
        pump (300);
        pump (2000); // 막 고른 것의 반짝임 · 자동 저장 같은 뒷정리가 끝난 뒤
        mark ("idle");
        countFrom();
        const auto t0 = cpuMs();
        const auto seconds = juce::jmax (5, juce::SystemStats::getEnvironmentVariable ("PD_BENCH_IDLE", {}).getIntValue());
        pump (seconds * 1000);
        mark ("idle");
        print ("idle 1 s", (cpuMs() - t0) / seconds, "message thread CPU");
        printCounts (seconds);
    }
    main->showSide (MainComponent::Side::none);
    main->showPanel (MainComponent::Panel::none);

    // ---- 자주 묻는 것 ----
    const auto calls = [&] (const juce::String& name, const std::function<void()>& fn)
    {
        print ("1000x " + name, median (5, [&] { for (int i = 0; i < 1000; ++i) fn(); }));
    };
    calls ("tracks()", [&] { juce::ignoreUnused (session.tracks()); });
    calls ("visibleTracks()", [&] { juce::ignoreUnused (session.visibleTracks()); });
    calls ("selectedTrack()", [&] { juce::ignoreUnused (session.selectedTrack()); });
    calls ("selectedAnyClip()", [&] { juce::ignoreUnused (session.selectedAnyClip()); });
    calls ("barMap()", [&] { juce::ignoreUnused (session.barMap()); });
    calls ("positionBeats()", [&] { juce::ignoreUnused (session.positionBeats()); });
    calls ("chordIndexAt()", [&] { juce::ignoreUnused (session.chordIndexAt (120.0)); });
    calls ("instrumentOf()", [&] { juce::ignoreUnused (session.instrumentOf (*first)); });
    calls ("markers()", [&] { juce::ignoreUnused (session.markers()); });
    calls ("hasUnsavedChanges()", [&] { juce::ignoreUnused (session.hasUnsavedChanges()); });

    // ---- 가끔 하는 일 (한 번이 길면 화면이 멈춘다) ----
    int which = 0;
    print ("select another track", median (15, [&]
    {
        auto all = session.tracks();
        auto* t = all[++which % 24];
        session.select (t, t->getClips().getFirst());
    }));
    print ("autosave (message thread part)", median (5, [&]
    {
        session.finishAutoSave();
        session.edit().markAsChanged();
        session.autoSave();
    }));
    session.finishAutoSave();
    print ("save", median (7, [&] { session.save(); }, "save"), juce::String (session.currentFile().getSize() / 1024) + " KB");
    print ("add clip + undo", median (9, [&]
    {
        session.createClip (*first, 400.0, 4.0);
        session.undoManager().undo();
    }));
    print ("add track (4osc)", median (5, [&] { session.addInstrumentTrack (InstrumentPreset::keys); pump (1); }));
    print ("add track (VitaRM)", median (3, [&] { session.addBuiltInTrack ("vial"); pump (1); }, "vitarm"));
    print ("delete track", median (5, [&] { session.deleteTrack (*session.tracks().getLast()); pump (1); }));
    session.save();
    const auto file = session.currentFile();
    print ("open project", median (3, [&] { session.open (file); pump (1); }, "open"));
    print ("new project (canon)", median (3, [&] { session.newProject (Session::ProjectTemplate::canon); pump (1); }, "canon"));
    if (clocked)
    {
        // 트랙을 하나 넣을 때 화면이 굳는 까닭: 재생 그래프를 새로 만든다 (트랙 수에 따라)
        session.newProject (Session::ProjectTemplate::empty);
        pump (300);
        const char* const band[] = { "grand", "finger", "strings", "clean", "supersaw", "tine", "brass", "warmpad" };
        for (const auto upTo : { 1, 8, 24, 48 })
        {
            while (session.tracks().size() < upTo)
                session.addSoundTrack (band[(size_t) session.tracks().size() % std::size (band)]);
            pump (1500); // 소리를 읽을 시간
            const auto n = juce::String (session.tracks().size()) + " tracks";
            // 이 스레드가 일한 시간과, 화면이 멈춰 있던 시간 (오디오 스레드를 기다리면 뒤의 것만 길다)
            const auto timed = [&] (const juce::String& name, int runs, const std::function<void()>& fn, const juce::String& tag)
            {
                std::vector<double> waited;
                const auto cpu = median (runs, [&]
                {
                    const auto t = juce::Time::getMillisecondCounterHiRes();
                    fn();
                    waited.push_back (juce::Time::getMillisecondCounterHiRes() - t);
                }, tag);
                std::sort (waited.begin(), waited.end());
                print (name, cpu, n + ", screen held for " + juce::String (waited[waited.size() / 2], 1) + " ms (worst " + juce::String (waited.back(), 1) + ")");
            };
            timed ("build the playback graph", 9, [&] { session.edit().getTransport().ensureContextAllocated (true); pump (1); }, "graph" + juce::String (session.tracks().size()));
            timed ("add a stock sound track", 5, [&] { session.addSoundTrack ("grand"); pump (1); }, "addsound" + juce::String (upTo));
        }
    }
    if (clocked)
    {
        // 악기 하나의 값: 넣을 때 화면이 멈춰 있던 시간 (재생 그래프까지) 과 메모리
        const auto allocatedMb = [] // 비워 둔 자리를 다시 쓰면 상주 메모리는 그대로라, 할당한 양을 본다
        {
           #if JUCE_LINUX && defined (__GLIBC__)
            const auto m = mallinfo2();
            return ((double) m.uordblks + (double) m.hblkhd) / 1048576.0;
           #else
            return 0.0;
           #endif
        };
        const auto residentMb = [] // 실제로 쓰는 메모리 (잡아 두기만 하고 건드리지 않은 것은 빼고)
        {
            for (const auto& line : juce::StringArray::fromLines (juce::File ("/proc/self/status").loadFileAsString()))
                if (line.startsWith ("RssAnon:"))
                    return line.fromFirstOccurrenceOf (":", false, false).trim().getDoubleValue() / 1024.0;
            return 0.0;
        };
        // 내장 플러그인 하나하나: 만들고 준비하는 시간과 메모리 (큰 것만)
        session.newProject (Session::ProjectTemplate::empty);
        pump (400);
        for (const auto& info : builtInPlugins())
        {
            std::vector<std::unique_ptr<WrappedProcessor>> made;
           #if JUCE_LINUX && defined (__GLIBC__)
            malloc_trim (0);
           #endif
            const auto before = residentMb();
            const auto t = juce::Time::getMillisecondCounterHiRes();
            constexpr int copies = 4;
            for (int i = 0; i < copies; ++i)
            {
                made.push_back (std::make_unique<WrappedProcessor> (info.create(), describe (info), &info));
                made.back()->setPlayConfigDetails (info.isInstrument ? 0 : 2, 2, 48000.0, 512);
                made.back()->prepareToPlay (48000.0, 512);
            }
            const auto ms = (juce::Time::getMillisecondCounterHiRes() - t) / copies;
            juce::AudioBuffer<float> buffer (2, 512);
            for (auto& m : made)
                for (int b = 0; b < 20; ++b)
                {
                    juce::MidiBuffer midi;
                    if (b == 0 && info.isInstrument)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
                    buffer.clear();
                    buffer.setSample (0, 0, 0.5f);
                    m->processBlock (buffer, midi);
                }
            const auto mb = (residentMb() - before) / copies;
            if (ms > 8.0 || mb > 3.0)
                print ("make " + info.id, ms, juce::String (mb, 1) + " MB in use each");
        }
        // 아무 소리도 없을 때 드는 셈 (배터리): 폰처럼 96 표본 블록, 소리 한 번 내고 여운이 끝난 뒤
        for (const auto& info : builtInPlugins())
        {
            WrappedProcessor p (info.create(), describe (info), &info);
            p.setPlayConfigDetails (p.getTotalNumInputChannels(), 2, 48000.0, 96);
            p.prepareToPlay (48000.0, 96);
            juce::AudioBuffer<float> buffer (juce::jmax (2, p.getTotalNumInputChannels()), 96);
            const auto run = [&] (double seconds, bool sound)
            {
                for (int b = 0; b < (int) (seconds * 500.0); ++b)
                {
                    juce::MidiBuffer midi;
                    buffer.clear();
                    if (sound && b == 0 && info.isInstrument)
                        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
                    else if (sound && b == 50 && info.isInstrument)
                        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
                    else if (sound && b == 0)
                        buffer.setSample (0, 0, 0.5f);
                    p.processBlock (buffer, midi);
                }
            };
            run (12.0, true);
            const auto t = cpuMs();
            run (2.0, false);
            if (const auto share = (cpuMs() - t) / 2000.0 * 100.0; share > 0.02)
                print ("silent " + info.id, share, "% of a core");
        }
        for (const auto* id : { "vial", "obxf", "dexed" })
        {
            session.newProject (Session::ProjectTemplate::empty);
            pump (400);
           #if JUCE_LINUX && defined (__GLIBC__)
            malloc_trim (0);
           #endif
            const auto before = allocatedMb();
            const auto residentBefore = residentMb();
            std::vector<double> held;
            constexpr int count = 6;
            for (int i = 0; i < count; ++i)
            {
                const auto t = juce::Time::getMillisecondCounterHiRes();
                session.addBuiltInTrack (id);
                session.edit().getTransport().ensureContextAllocated (true);
                held.push_back (juce::Time::getMillisecondCounterHiRes() - t);
                pump (60);
            }
            std::sort (held.begin(), held.end());
            print (juce::String ("add ") + id + " and its playback graph", held[held.size() / 2],
                   "screen held (worst " + juce::String (held.back(), 1) + "), " + juce::String ((allocatedMb() - before) / count, 1) + " MB each, "
                       + juce::String ((residentMb() - residentBefore) / count, 1) + " MB in use");
        }
    }
    print ("resize (rotate/fold)", median (5, [&]
    {
        main->setSize (840, 692);
        main->setSize (1105, 692);
    }));

    main->removeFromDesktop();
    main.reset();
    return 0;
}

#endif // JUCE_MODAL_LOOPS_PERMITTED

} // namespace pd
