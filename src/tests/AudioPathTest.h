#pragma once

#include "TestUtils.h"
#include "../engine/AudioBoost.h"
#include "../engine/AudioDecode.h"
#include "../engine/AudioStream.h"
#include "../engine/Sounds.h"
#include "../ui/FileTransfer.h"

namespace pd::test
{

/** 소리가 나가는 길: 버퍼 규칙 · 오디오 스레드 갈고리와 부하. PD_SELFTEST_ONLY=stream */
inline void selfTestStream (Checker& check)
{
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
        check (r.quick() == 480 && r.memory().tooSmall == 288, "a second one within a minute is remembered (" + r.memory().toString() + ")");

        // 3분 동안 치면서 멀쩡하면 한 묶음 낮춘다. 끊겼던 크기까지는 내려가지 않는다
        n.seconds = 1.0;
        for (int i = 0; i < 21 + 181; ++i)
            r.step (n);
        check (r.quick() == 384, "three clean minutes of playing try one step smaller (" + juce::String (r.quick()) + ")");
        for (int i = 0; i < 400; ++i)
            r.step (n);
        check (r.quick() == 384, "but not down to the size that dropped out");
        n.wallMs += (juce::int64) 8 * 24 * 3600 * 1000;
        for (int i = 0; i < 100; ++i)
            r.step (n);
        check (r.quick() == 288, "a week later it may try again (" + juce::String (r.quick()) + ")");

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
