#pragma once

#include "TestUtils.h"
#include "../engine/AudioBoost.h"
#include "../engine/AudioDecode.h"
#include "../engine/AudioStream.h"
#include "../engine/Sounds.h"
#include "../ui/FileTransfer.h"
#include <tracktion_graph/tracktion_graph.h>
#include <thread>

namespace pd::test
{

/** 소리가 나가는 길: 버퍼 규칙 · 오디오 스레드 갈고리와 부하. PD_SELFTEST_ONLY=stream */
/** 소리를 나눠 만드는 스레드들 (tools/patch_tracktion.sh 13번): 부른 쪽은 일꾼을 기다리는 동안 자고, 가벼우면 일꾼을 깨우지 않는다 */
namespace threadtest
{
namespace tg = tracktion::graph;

struct Work final : public tg::Node
{
    explicit Work (std::function<void()> f) : work (std::move (f)) {}
    tg::NodeProperties getNodeProperties() override
    {
        tg::NodeProperties p;
        p.hasAudio = true;
        p.numberOfChannels = 1;
        p.nodeID = (size_t) this;
        return p;
    }
    std::vector<tg::Node*> getDirectInputNodes() override { return {}; }
    bool isReadyToProcess() override { return true; }
    void process (ProcessContext& pc) override
    {
        work();
        choc::buffer::setAllSamples (pc.buffers.audio, [] { return 1.0f; });
    }
    std::function<void()> work;
};

inline double cpuMs() // 이 스레드가 쓴 CPU 시간
{
   #if JUCE_LINUX || JUCE_ANDROID
    timespec t {};
    clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return (double) t.tv_sec * 1000.0 + (double) t.tv_nsec / 1.0e6;
   #else
    return 0.0;
   #endif
}

struct Rig
{
    Rig (int nodes, int workers, bool live, std::function<void()> work) : player (tg::getPoolCreatorFunction (tg::ThreadPoolStrategy::lightweightSemHybrid))
    {
        player.pulseSetLive (live);
        player.setNumThreads ((size_t) workers);
        std::vector<std::unique_ptr<tg::Node>> all;
        for (int i = 0; i < nodes; ++i)
            all.push_back (std::make_unique<Work> (work));
        player.setNode (std::make_unique<tg::SummingNode> (std::move (all)), 48000.0, 96);
    }
    /** 블록 하나. 돌려주는 값: 모두 더해졌는지 */
    float block()
    {
        out.clear();
        tg::Node::ProcessContext pc { 96u, juce::Range<int64_t>::withStartAndLength (at, 96), { out, midi } };
        player.process (pc);
        at += 96;
        return out.getSample (0, 50);
    }
    tg::LockFreeMultiThreadedNodePlayer player;
    choc::buffer::ChannelArrayBuffer<float> out { 1, 96 };
    tracktion::engine::MidiMessageArray midi;
    int64_t at = 0;
};
} // namespace threadtest

inline void selfTestAudioThreads (Checker& check)
{
    using namespace threadtest;
    const auto me = std::this_thread::get_id();
    std::atomic<int> byWorkers { 0 };
    {
        // 일꾼이 30 ms 걸리는 노드를 잡고 있다: 부른 쪽은 그동안 CPU 를 쓰지 않는다 (실시간 스레드가 돌며 기다리면 일꾼이 굶는다)
        Rig rig (2, 1, false, [&]
        {
            if (std::this_thread::get_id() == me)
            {
                for (const auto until = juce::Time::getMillisecondCounterHiRes() + 200.0; byWorkers == 0 && juce::Time::getMillisecondCounterHiRes() < until;)
                    std::this_thread::yield(); // 다른 하나는 일꾼이 맡게
                return;
            }
            ++byWorkers;
            juce::Thread::sleep (30);
        });
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto cpu0 = cpuMs();
        const auto sum = rig.block();
        const auto spent = cpuMs() - cpu0;
        const auto took = juce::Time::getMillisecondCounterHiRes() - t0;
        check (byWorkers == 1 && std::abs (sum - 2.0f) < 0.001f && took >= 29.0 && took < 200.0, "a block waits for the part a worker has (" + juce::String (took, 1) + " ms, sum " + juce::String (sum, 1) + ")");
       #if JUCE_LINUX || JUCE_ANDROID
        check (spent < 12.0, "and sleeps while it waits instead of spinning (" + juce::String (spent, 1) + " ms of CPU)");
       #endif
    }
    const auto share = [&] (double usEach, bool live)
    {
        Rig rig (8, 1, live, [&, usEach]
        {
            if (std::this_thread::get_id() != me)
                ++byWorkers;
            for (const auto until = juce::Time::getMillisecondCounterHiRes() + usEach / 1000.0; juce::Time::getMillisecondCounterHiRes() < until;) {}
        });
        auto right = true;
        for (int i = 0; i < 260; ++i)
        {
            if (i == 60)
                byWorkers = 0; // 앞의 것은 양을 재는 동안
            right = std::abs (rig.block() - 8.0f) < 0.001f && right;
            juce::Thread::sleep (1);
        }
        return right ? (double) byWorkers.load() / (200.0 * 8.0) : -1.0;
    };
    // 블록은 2 ms: 여덟에 5 µs 씩이면 2%, 200 µs 씩이면 80%
    const auto light = share (5.0, true), heavy = share (200.0, true), offline = share (5.0, false);
    check (light >= 0.0 && light < 0.15, "a light song is made on the audio thread alone, without waking the workers (" + juce::String (light * 100.0, 1) + "% on them)");
    check (heavy > 0.15, "a heavy one is shared out (" + juce::String (heavy * 100.0, 0) + "%)");
    check (offline > light, "a render uses the workers from the start (" + juce::String (offline * 100.0, 0) + "%)");
}

inline void selfTestStream (Checker& check)
{
    selfTestAudioThreads (check);
    using Rule = audiostream::BufferRule;
    using C = tuning::DeviceClass;
    {
        Rule r;
        r.open (96, 3072, 48000.0, C::recommended, {});
        check (r.quick() == 288 && r.relaxed() == 960 && r.ceiling() == 3072 && r.quick() % 96 == 0,
               "a fast phone starts at 6 ms to play and 20 ms to listen (" + juce::String (r.quick()) + ", " + juce::String (r.relaxed()) + ")");
        Rule low;
        low.open (240, 1920, 48000.0, C::low, {});
        check (low.quick() == 960 && low.relaxed() == 1680 && low.ceiling() == 1920, "a slow phone starts bigger, in whole bursts and within what the stream has ("
                   + juce::String (low.quick()) + ", " + juce::String (low.relaxed()) + ", " + juce::String (low.ceiling()) + ")");

        // 멈춰 있을 때는 빠르게(첫 음이 바로 나게), 틀면 넉넉하게, 치면 다시 빠르게
        Rule::Now n;
        n.seconds = 0.1;
        n.buffer = 288;
        check (r.step (n) == 288, "while stopped the buffer stays small, ready for the first note");
        n.playing = true;
        check (r.step (n) == 960, "playback alone uses the roomy buffer");
        n.live = true;
        check (r.step (n) == 288, "playing the keys along brings the small one back");

        // 콜백이 끊김을 보고 늘렸다: 한 번은 잠깐만, 1분 안에 또 그러면 이 장치의 값으로
        n.grown = 1;
        n.buffer = 480;
        n.wallMs = 1000000;
        check (r.step (n) == 480 && r.quick() == 288, "one dropout grows the buffer for a moment, not for good");
        n.seconds = 25.0;
        check (r.step (n) == 288, "and it comes back down");
        n.seconds = 0.1;
        n.grown = 2;
        n.buffer = 480;
        r.step (n);
        check (r.quick() == 384 && r.memory().tooSmall == 288, "a second one within a minute is remembered, one step up (" + r.memory().toString() + ")");

        // 치면서 멀쩡하면 낮춘다. 끊겼던 크기까지는 하루 동안 내려가지 않는다
        n.seconds = 1.0;
        for (int i = 0; i < 400; ++i)
            r.step (n);
        check (r.quick() == 384, "it does not go back to the size that dropped out");
        n.wallMs += (juce::int64) 25 * 3600 * 1000;
        for (int i = 0; i < 125; ++i)
            r.step (n);
        check (r.quick() == 288, "a day later it may try again (" + juce::String (r.quick()) + ")");

        // 기기가 한 번 크게 멈췄다: 콜백이 끝까지 늘려도 그것을 이 장치의 크기로 기억하지 않는다
        n.seconds = 0.1;
        for (int i = 0; i < 3; ++i)
        {
            n.grown += 40;
            n.buffer = 1920;
            r.step (n);
        }
        check (r.quick() == 288, "a jam that grows it forty times is not the buffer's fault (" + juce::String (r.quick()) + ")");
        n.seconds = 3.5;
        check (r.step (n) == 288, "and the small buffer is back in a few seconds");

        // 예전에 크게 기억해 둔 것: 처음 크기의 두 배에서 시작해 30초마다 줄어든다
        Rule big;
        big.open (96, 3072, 48000.0, C::recommended, { 1920, 0, 0 });
        Rule::Now b;
        b.seconds = 1.0;
        b.live = true;
        const auto start = big.quick();
        for (int i = 0; i < 31; ++i)
            big.step (b);
        check (start == 576 && big.quick() == 480, "a big remembered size starts at twice the first one and shrinks as you play (" + juce::String (start) + " -> " + juce::String (big.quick()) + ")");
        n = {};
        n.seconds = 1.0;
        n.live = true;
        n.wallMs = b.wallMs = 0;

        const auto saved = Rule::Memory::fromString (r.memory().toString());
        Rule again;
        again.open (96, 3072, 48000.0, C::recommended, saved);
        check (saved == r.memory() && again.quick() == r.quick(), "the value is remembered for the device");
        again.open (192, 3072, 48000.0, C::recommended, { 288, 0, 0 });
        check (again.quick() == 384, "a remembered size is rounded up to the new burst (" + juce::String (again.quick()) + ")");
        // 틀기만 할 때 끊긴 것은 빠른 버퍼와 상관없다
        Rule p;
        p.open (96, 3072, 48000.0, C::recommended, {});
        Rule::Now m;
        m.seconds = 0.1;
        m.playing = true;
        m.buffer = 960;
        p.step (m);
        m.grown = 1;
        m.buffer = 1440;
        const auto grownTo = p.step (m);
        m.grown = 2;
        m.buffer = 2160;
        p.step (m);
        check (grownTo == 1440 && p.quick() == 288, "dropouts while only listening grow the roomy buffer and leave the quick one alone");
    }
    {
        // 엔진 갈고리: 블록마다 걸린 시간이 모이고, 일꾼 스레드가 시작할 때 불린다
        Session session (freshFolder ("stream"), false);
        session.newProject (Session::ProjectTemplate::demo);
        audioboost::takeLoad();
        session.togglePlay();
        pumpMessages (700);
        session.togglePlay();
        const auto load = audioboost::takeLoad();
        if (load.blocks > 0)
            check (load.average > 0.0 && load.average < 1.0 && load.worst >= load.average, "every audio block is timed (" + juce::String (load.blocks) + " blocks, load "
                       + juce::String (load.average * 100.0, 1) + "%, worst " + juce::String (load.worst * 100.0, 0) + "%; " + audioboost::describe() + ")");
        else
            check.note ("no audio device here: block timing skipped");
        check (audioboost::takeLoad().blocks <= load.blocks, "reading the load starts it over");
    }
}

/** 파일 들이고 내기: 압축 풀기 · 여러 개 한 번에 · 뒤에서 내보내기 · DAWproject 왕복. PD_SELFTEST_ONLY=files */
inline void selfTestFiles (Checker& check)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    const auto folder = freshFolder ("files-in");
    const auto wait = [] (const std::function<bool()>& done, int ms)
    {
        for (const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms; ! done() && juce::Time::getMillisecondCounter() < until;)
            pumpMessages (10);
        return done();
    };

    //==============================================================================
    // 1. 아무 소리 파일이나 WAV 로
    const auto wav = folder.getChildFile ("tone.wav"), flac = folder.getChildFile ("tone.flac"), noise = folder.getChildFile ("notes.txt");
    writeSineWav (wav, 1.0, 440.0);
    {
        juce::WavAudioFormat in;
        const std::unique_ptr<juce::AudioFormatReader> reader (in.createReaderFor (wav.createInputStream().release(), true));
        std::unique_ptr<juce::OutputStream> out = flac.createOutputStream();
        const auto writer = juce::FlacAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (16));
        if (reader != nullptr && writer != nullptr)
            writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples);
    }
    noise.replaceWithText ("not a sound");
    {
        juce::String error;
        check (audiofiles::playable (wav, folder, error) == wav && error.isEmpty(), "a WAV is used as it is");
        const auto unpacked = audiofiles::playable (flac, folder, error);
        juce::WavAudioFormat fmt;
        const std::unique_ptr<juce::AudioFormatReader> r (unpacked.existsAsFile() ? fmt.createReaderFor (unpacked.createInputStream().release(), true) : nullptr);
        check (r != nullptr && unpacked.hasFileExtension ("wav") && r->lengthInSamples == 44100 && r->numChannels == 2, "a FLAC is unpacked to WAV with every sample");
        const auto none = audiofiles::playable (noise, folder, error);
        check (none == juce::File() && error.contains ("WAV"), "something that is no sound says what can be used: " + error);
        check (audiofiles::looksLikeAudio ("Song.MP3") && ! audiofiles::looksLikeAudio ("Song.mid"), "sound files are recognised by name");
    }

    //==============================================================================
    // 2. 고른 파일 여럿을 한 번에 (뒤에서 풀고, 저마다 새 트랙에 같은 자리로)
    Session session (freshFolder ("files"), false);
    session.newProject (Session::ProjectTemplate::empty);
    FileTransfer transfer (session);
    const auto before = session.tracks().size();
    {
        const auto mid = folder.getChildFile ("tune.mid");
        {
            Session other (freshFolder ("files-midi"), false);
            other.newProject (Session::ProjectTemplate::demo);
            juce::FileOutputStream out (mid);
            other.exportMidi (out);
        }
        juce::String message;
        bool finished = false, ok = false;
        juce::StringArray working;
        transfer.onWorking = [&working] (const juce::String& t) { working.add (t); };
        transfer.importPicked ({ { juce::URL (wav), "Vocal.wav" }, { juce::URL (flac), "Guitar.flac" }, { juce::URL (mid), "tune.mid" }, { juce::URL (noise), "notes.txt" } }, 4.0,
                               [&] (bool good, const juce::String& m) { finished = true; ok = good; message = m; });
        check (session.tracks().size() == before, "the screen does not wait while files are read");
        const auto done = wait ([&] { return finished; }, 15000);
        check (done && ok, "several files come in at once: " + message);
        juce::StringArray names;
        int atFour = 0;
        for (auto* t : session.tracks())
        {
            names.add (t->getName());
            for (auto* c : t->getClips())
                if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr && std::abs (session.clipStartBeat (*c) - 4.0) < 0.01)
                    ++atFour;
        }
        check (names.contains ("Vocal") && names.contains ("Guitar") && atFour == 2 && session.tracks().size() == before + 2 + 4,
               "each sound gets its own track at the same place, and the MIDI file its tracks (" + names.joinIntoString (", ") + ")");
        check (message.contains ("notes.txt") && working.size() == 2 && working[0].isNotEmpty() && working[1].isEmpty(), "the one that could not be read is named, and the working note goes away");
        check (wav.existsAsFile() && flac.existsAsFile(), "the originals stay where they were");
        check (FileTransfer::kindOf ("noextension", mid) == FileTransfer::Kind::midi && FileTransfer::kindOf ("x.dawproject", wav) == FileTransfer::Kind::dawproject
                   && FileTransfer::kindOf ("clip.mp4", wav) == FileTransfer::Kind::audio, "files are told apart by name, or by content when the name says nothing");
    }

    //==============================================================================
    // 3. 뒤에서 내보내기: 그 자리에서 한 것과 같은 소리, 진행, 취소
    {
        session.newProject (Session::ProjectTemplate::demo);
        const auto out = freshFolder ("files-out");
        Session::ExportOptions o;
        o.tailSeconds = 0.5;
        o.sampleRate = 44100.0;
        const auto direct = out.getChildFile ("direct.wav"), behind = out.getChildFile ("behind.wav");
        check (session.exportAudio (direct, o), "the song is rendered on the spot");
        juce::Array<juce::File> files;
        juce::String error;
        bool finished = false;
        float highest = 0.0f;
        int polls = 0;
        session.startExport (behind, o, false, [&] (juce::Array<juce::File> f, juce::String e) { finished = true; files = f; error = e; });
        check (session.isExporting() && ! finished, "the background render starts and returns at once");
        wait ([&]
        {
            highest = juce::jmax (highest, session.exportProgress());
            ++polls;
            return finished;
        }, 60000);
        check (finished && files.size() == 1 && files[0] == behind && error.isEmpty() && ! session.isExporting(), "and hands over the file (" + error + ")");
        const auto length = [] (const juce::File& f)
        {
            juce::WavAudioFormat fmt;
            const std::unique_ptr<juce::AudioFormatReader> r (fmt.createReaderFor (f.createInputStream().release(), true));
            return r != nullptr ? r->lengthInSamples : (juce::int64) 0;
        };
        check (length (direct) > 44100 && length (behind) == length (direct), "both renders have the same length (" + juce::String (length (behind)) + ")");
        check (polls > 1 && highest > 0.3f, "the progress moves while the screen stays alive (" + juce::String (polls) + " polls, up to " + juce::String (highest, 2) + ")");

        finished = false;
        const auto stems = out.getChildFile ("stems");
        session.startExport (stems, o, true, [&] (juce::Array<juce::File> f, juce::String) { finished = true; files = f; });
        wait ([&] { return finished; }, 120000);
        check (files.size() == session.tracks().size() && files[0].existsAsFile(), "stems: one file for every track (" + juce::String (files.size()) + ")");

        finished = false;
        const auto dropped = out.getChildFile ("cancelled.wav");
        session.startExport (dropped, o, false, [&] (juce::Array<juce::File> f, juce::String) { finished = true; files = f; });
        pumpMessages (30);
        session.cancelExport();
        check (wait ([&] { return finished; }, 15000) && files.isEmpty() && ! dropped.existsAsFile(), "a cancelled render leaves nothing behind");
        session.togglePlay();
        pumpMessages (100);
        check (session.isPlaying(), "and the song plays again afterwards");
        session.togglePlay();
    }
}

} // namespace pd::test
