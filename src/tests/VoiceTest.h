#pragma once

#include "OwnSoundsTest.h"
#include "../engine/VoiceScore.h"
#include "../plugins/voice/PulseVoice.h"

namespace pd
{

/** 노래하는 악기: 가사 나누기 · 음높이 · 박 · 어디서 틀어도 · 건반 · 받은 목소리(UTAU 형식) · 곡 안에서. PD_SELFTEST_ONLY=voice */
namespace voicetest
{
    inline juce::String spell (const char* text)
    {
        juce::StringArray out;
        for (const auto& s : voice::lyrics::split (text))
            out.add (juce::String (s.onset) + (s.glide ? "y" : "") + (s.round ? "w" : "") + (s.hold ? "-" : s.silent() ? "." : juce::String (s.vowel)) + (s.coda.empty() ? juce::String() : "+" + juce::String (s.coda)));
        return out.joinIntoString (" ");
    }
    /** 이어 부를 때 나는 소리를 글자로 */
    inline juce::String said (const char* text)
    {
        auto all = voice::lyrics::split (text);
        std::vector<voice::Syllable*> row;
        for (auto& s : all)
            row.push_back (&s);
        voice::lyrics::pronounce (row);
        std::u32string out;
        for (const auto& s : all)
            out += s.text;
        return juce::String::fromUTF8 (voice::lyrics::encode (out).c_str());
    }
    inline std::vector<voice::Note> melody (std::initializer_list<std::pair<const char*, int>> notes, double from = 0.5, double each = 0.5)
    {
        std::vector<voice::Note> out;
        for (const auto& [lyric, pitch] : notes)
        {
            out.push_back ({ from, from + each, (float) pitch, 0.8f, lyric });
            from += each;
        }
        return out;
    }
    /** 곡의 이 자리에서부터 부르게 하고 받아 적는다 */
    inline juce::AudioBuffer<float> sing (voice::PulseVoiceProcessor& p, double from, double seconds)
    {
        ownsounds::Song song;
        song.playing = true;
        song.beat = from * 2.0;
        song.bpm = 120.0;
        return ownsounds::run (p, seconds, {}, &song);
    }
    inline double cents (double hz, float note) { return hz <= 0.0 ? 9999.0 : 1200.0 * std::log2 (hz / (440.0 * std::pow (2.0, (note - 69.0) / 12.0))); }
    /** 자기상관으로 잰 음높이 (목소리는 배음이 세서 영점으로 재면 틀린다) */
    inline double pitchNear (const juce::AudioBuffer<float>& b, double at, float note)
    {
        const auto want = 440.0 * std::pow (2.0, (note - 69.0) / 12.0);
        const auto* s = b.getReadPointer (0);
        const auto middle = (int) (at * ownsounds::rate);
        constexpr int w = 2400;
        auto best = -1.0, lagAt = 0.0;
        for (int lag = (int) (ownsounds::rate / (want * 1.3)); lag <= (int) (ownsounds::rate / (want * 0.75)); ++lag)
        {
            double x = 0, y = 1.0e-9, z = 1.0e-9;
            for (int i = middle - w / 2; i < middle + w / 2; ++i)
            {
                if (i < 0 || i + lag >= b.getNumSamples())
                    continue;
                x += s[i] * s[i + lag];
                y += s[i] * s[i];
                z += s[i + lag] * s[i + lag];
            }
            if (const auto r = x / std::sqrt (y * z); r > best)
            {
                best = r;
                lagAt = lag;
            }
        }
        return best > 0.5 ? ownsounds::rate / lagAt : 0.0;
    }
}

inline void selfTestVoice (test::Checker& check)
{
    using namespace ownsounds;
    using namespace voicetest;
    using P = voice::PulseVoiceProcessor;

    // 1. 가사
    juce::StringArray wrong;
    for (const auto& [text, want] : std::initializer_list<std::pair<const char*, const char*>> {
             { "さくら", "sa ku ra" }, { "きゃー", "kya -" }, { "カッター", "ka . ta -" }, { "sakura", "sa ku ra" }, { "shinkansen", "shi N ka N se N" }, { "konnichiwa", "ko N ni chi wa" },
             { "こんにちは、せかい!", "ko N ni chi ha se ka i" }, { "사랑해", "s0a ra+ng he" }, { "꽃 과 별", "kkO+t k0wa p0yA+l" }, { "っ", "." }, { "", "" } })
        if (const auto got = spell (text); got != want)
            wrong.add (juce::String::fromUTF8 (text) + " -> " + got + " (want " + want + ")");
    check (wrong.isEmpty(), "lyrics in kana, romaji and Hangul are split into syllables " + wrong.joinIntoString ("; "));

    wrong.clear();
    for (const auto& [text, want] : std::initializer_list<std::pair<const char*, const char*>> {
             { "음악을", "으마글" }, { "합니다", "함니다" }, { "학교에", "학꾜에" }, { "좋아해요", "조아해요" }, { "같이", "가치" }, { "없어요", "업써요" }, { "않는", "안는" }, { "싫어", "시러" }, { "읽고", "일꼬" },
             { "신라", "실라" }, { "독립", "동닙" }, { "축하", "추카" }, { "못하다", "모타다" }, { "좋네요", "존네요" }, { "앉아", "안자" }, { "밖에", "바께" }, { "싶어요", "시퍼요" }, { "사랑", "사랑" }, { "さくら", "さくら" } })
        if (const auto got = said (text); got != juce::String::fromUTF8 (want))
            wrong.add (juce::String::fromUTF8 (text) + " -> " + got);
    {
        auto pair = voice::lyrics::split ("아기");
        voice::lyrics::pronounce ({ &pair[0], &pair[1] });
        if (pair[1].onset != "g" || pair[1].kana != "ぎ")
            wrong.add ("a plain stop between vowels isn't voiced: " + juce::String (pair[1].onset));
    }
    check (wrong.isEmpty(), "Korean words written as in a dictionary are sung as they are said " + wrong.joinIntoString ("; "));

    const auto ready = [] (P& p)
    {
        for (const auto* id : { "sway", "vibrato" })
            p.set (id, 0.0f);
        p.setPlayConfigDetails (0, 2, rate, block);
        p.prepareToPlay (rate, block);
        p.waitUntilReady (20000);
    };
    // 2. 음높이 · 박 · 3. 중간부터 틀기
    {
        P p;
        const auto notes = melody ({ { "さ", 69 }, { "く", 69 }, { "ら", 71 }, { "사", 64 }, { "랑", 67 }, { "ー", 60 } });
        p.setScore (notes);
        ready (p);
        check (p.missing() == 0 && p.plan() != nullptr && p.plan()->steps.size() == 6, "every syllable has a sound (" + juce::String (p.missing()) + " missing)");
        const auto out = sing (p, 0.0, 4.0);
        juce::StringArray off;
        for (const auto& n : notes)
            if (const auto c = cents (pitchNear (out, n.start + 0.32, n.pitch), n.pitch); std::abs (c) > 20.0)
                off.add (juce::String::fromUTF8 (n.lyric.c_str()) + " " + juce::String (c, 0));
        const auto peak = out.getMagnitude (0, out.getNumSamples());
        check (sane (out) && off.isEmpty() && peak > 0.05f && peak < 0.95f, "the notes are sung at their pitches (peak " + juce::String (peak, 2) + ") " + off.joinIntoString (", "));
        // く: 박 앞은 막혀 있고 (k), 박에서 모음이 난다
        check (db (out, 0.9, 0.92) < db (out, 1.03, 1.1) - 20.0f, "a consonant comes before the beat and the vowel lands on it (" + juce::String (db (out, 0.9, 0.92), 0) + " / " + juce::String (db (out, 1.03, 1.1), 0) + " dB)");
        check (db (out, 0.0, 0.3) < -80.0f && db (out, 3.75, 4.0) < -70.0f, "and it is quiet before and after the song");
        const auto middle = sing (p, 1.6, 0.4);
        check (std::abs (cents (pitchNear (middle, 0.2, 71), 71)) < 20.0 && std::abs (db (middle, 0.05, 0.35) - db (out, 1.65, 1.95)) < 2.0f, "playing from the middle of a note sings the same thing");
        // 내보내기의 사본: 상태에 악보가 들어 있다
        juce::MemoryBlock state;
        p.getStateInformation (state);
        P q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        ready (q);
        check (q.score().size() == notes.size() && q.score()[4].lyric == notes[4].lyric && std::abs (cents (pitchNear (sing (q, 0.0, 1.2), 0.8, 69), 69)) < 20.0, "a copy made from its saved state sings the same song");
    }
    // 4. 건반
    {
        P p;
        p.setLiveLyric (juce::String::fromUTF8 ("라 나"));
        ready (p);
        const auto out = run (p, 1.6, [] (int b, juce::AudioBuffer<float>&, juce::MidiBuffer& m)
        {
            if (b == 0) notes (m, { 64 }, true);
            if (b == 110) notes (m, { 64 }, false);
            if (b == 112) notes (m, { 57 }, true);
            if (b == 200) notes (m, { 57 }, false);
        });
        check (db (out, 0.0, 0.05) > -40.0f && std::abs (cents (pitchNear (out, 0.4, 64), 64)) < 20.0 && std::abs (cents (pitchNear (out, 0.9, 57), 57)) < 20.0 && db (out, 1.35, 1.6) < -60.0f,
               "keys sing too, without waiting (" + juce::String (db (out, 0.0, 0.05), 0) + " dB in the first 50 ms), and stop when let go");
    }
    // 5. 손잡이: 숨 · 굵기 · 꺾기가 소리를 바꾼다
    {
        P p;
        p.setScore (melody ({ { "あ", 57 }, { "あ", 62 } }, 0.2, 0.8));
        ready (p);
        const auto brightness = [] (const juce::AudioBuffer<float>& b)
        {
            auto high = 0.0, all = 1.0e-12;
            auto last = 0.0f;
            for (int i = 12000; i < 36000; ++i)
            {
                const auto x = b.getSample (0, i);
                high += juce::square (x - last);
                all += x * x;
                last = x;
            }
            return std::sqrt (high / all);
        };
        // 한 떨림 뒤의 소리와 얼마나 닮았나 (1 = 맑은 목소리, 숨이 섞이면 내려간다)
        const auto clear = [] (const juce::AudioBuffer<float>& b)
        {
            const auto* s = b.getReadPointer (0);
            const auto lag = (int) std::round (ownsounds::rate / 220.0);
            double x = 0, y = 1.0e-9, z = 1.0e-9;
            for (int i = 24000; i < 40000; ++i)
            {
                x += s[i] * s[i + lag];
                y += s[i] * s[i];
                z += s[i + lag] * s[i + lag];
            }
            return x / std::sqrt (y * z);
        };
        const auto plainVoice = sing (p, 0.0, 1.9);
        p.set ("size", 6.0f);
        const auto small = sing (p, 0.0, 1.9);
        p.set ("size", 0.0f);
        p.set ("breath", 1.0f);
        const auto airy = sing (p, 0.0, 1.9);
        p.set ("breath", 0.0f);
        p.set ("turn", 2.0f);
        voice::Reader r;
        auto top = 0.0f;
        for (int i = 0; i < 100; ++i)
            top = juce::jmax (top, r.pitch (*p.plan(), 0.9 + i * 0.003, p.style()));
        check (brightness (small) > brightness (plainVoice) * 1.15 && clear (plainVoice) > 0.95 && clear (airy) < 0.3 && top > 63.2f,
               "size, breath and turn do what they say (brightness " + juce::String (brightness (plainVoice), 3) + " → " + juce::String (brightness (small), 3) + ", clearness " + juce::String (clear (plainVoice), 3) + " → " + juce::String (clear (airy), 3) + ", top " + juce::String (top, 1) + ")");
    }
    // 6. 받은 목소리: 일본어 윈도의 글로 된 묶음 (이름 · oto.ini 가 Shift_JIS) 을 풀어 부른다
    {
        const auto folder = test::freshFolder ("voice-bank");
        const auto made = folder.getChildFile ("made");
        made.createDirectory();
        juce::ZipFile::Builder zip;
        struct Piece { const char* kana; const char* place; const char* sjis; };
        const Piece pieces[] = { { "さ", "Q1.wav", "\x82\xb3.wav" }, { "く", "Q2.wav", "\x82\xad.wav" }, { "ら", "Q3.wav", "\x82\xe7.wav" } };
        juce::MemoryBlock oto;
        voice::RobotVoice robot;
        for (const auto& piece : pieces)
        {
            // 녹음인 척: 로봇이 220 Hz 로 부른 것
            P singer;
            singer.setScore ({ { 0.4, 1.3, 57.0f, 0.8f, piece.kana } });
            ready (singer);
            const auto audio = sing (singer, 0.0, 1.6);
            const auto wav = made.getChildFile (piece.place);
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (wav);
            if (auto w = format.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (1).withBitsPerSample (16)))
                w->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
            const auto source = robot.find (voice::lyrics::split (piece.kana).front(), {}, 57);
            const auto line = juce::String ("=,") + juce::String (400.0 - source->before * 1000.0, 1) + "," + juce::String (source->fixed * 1000.0, 1) + ",-" + juce::String (750.0 + source->before * 1000.0, 1) + ","
                              + juce::String (source->before * 1000.0, 1) + "," + juce::String (source->overlap * 1000.0, 1) + "\r\n";
            oto.append (piece.sjis, std::strlen (piece.sjis));
            oto.append (line.toRawUTF8(), line.getNumBytesAsUTF8());
        }
        for (const auto& piece : pieces)
            zip.addFile (made.getChildFile (piece.place), 6, juce::String ("Voice/") + piece.place);
        zip.addEntry (new juce::MemoryInputStream (oto, true), 6, "Voice/oto.ini", juce::Time::getCurrentTime());
        const juce::String character ("name=Test Singer\r\nauthor=Pulse\r\n");
        zip.addEntry (new juce::MemoryInputStream (character.toRawUTF8(), character.getNumBytesAsUTF8(), true), 6, "Voice/character.txt", juce::Time::getCurrentTime());
        juce::MemoryOutputStream packed;
        zip.writeToStream (packed, nullptr);
        juce::MemoryBlock data (packed.getData(), packed.getDataSize());
        for (const auto& piece : pieces) // 이름을 같은 길이의 Shift_JIS 로 바꿔 넣는다
            for (size_t i = 0; i + 6 <= data.getSize(); ++i)
                if (std::memcmp (static_cast<const char*> (data.getData()) + i, piece.place, 6) == 0)
                    data.copyFrom (piece.sjis, (int) i, 6);
        const auto archive = folder.getChildFile ("bank.zip");
        archive.replaceWithData (data.getData(), data.getSize());

        juce::String error;
        const auto voices = folder.getChildFile ("Voices");
        voices.createDirectory();
        const auto unpacked = voice::unpackVoice (archive, voices, error);
        const auto found = voice::findVoices (voices);
        check (unpacked.isDirectory() && found.size() == 1 && found[0].getChildFile (juce::String::fromUTF8 ("さ.wav")).existsAsFile(), "a voice library packed on Japanese Windows unpacks with its names intact (" + error + ")");
        if (found.size() == 1)
        {
            found[0].getChildFile (juce::String::fromUTF8 ("利用規約.txt")).replaceWithText ("Credit the singer.");
            P p;
            const auto notes = melody ({ { "さ", 69 }, { "く", 62 }, { "ら", 74 }, { "ら", 57 } });
            p.setScore (notes);
            p.setVoice (found[0]);
            ready (p);
            const auto bank = p.bank();
            check (bank != nullptr && bank->name() == "Test Singer" && bank->size() == 3 && p.missing() == 0 && p.problem().isEmpty(), "its syllables are found through oto.ini (" + juce::String (p.missing()) + " missing " + p.problem() + ")");
            check (bank != nullptr && bank->note() == "Credit the singer.", "its terms are found in a file with a Japanese name");
            const auto out = sing (p, 0.0, 3.0);
            juce::StringArray off;
            for (const auto& n : notes)
                if (const auto c = cents (pitchNear (out, n.start + 0.32, n.pitch), n.pitch); std::abs (c) > 20.0)
                    off.add (juce::String::fromUTF8 (n.lyric.c_str()) + " " + juce::String (c, 0));
            check (sane (out) && off.isEmpty() && out.getMagnitude (0, out.getNumSamples()) > 0.05f, "and it sings a tune of its own, far from the note it was recorded at " + off.joinIntoString (", "));
            check (bank != nullptr && bank->analysed.load() == 3, "each recording was taken apart once");
            P again;
            again.setScore (notes);
            again.setVoice (found[0]);
            ready (again);
            check (again.bank() != nullptr && again.bank()->analysed.load() == 0 && std::abs (db (sing (again, 0.0, 2.4), 0.5, 2.4) - db (out, 0.5, 2.4)) < 1.5f, "and never again: the next time it comes from the disk");
            again.setScore (melody ({ { "ぬ", 60 } }));
            again.waitUntilReady (20000);
            check (again.missing() == 1, "a syllable the voice doesn't have is counted, not sung wrong");
        }
        // 없는 목소리: 로봇이 대신 부르고 까닭을 알려 준다
        P lost;
        lost.setScore (melody ({ { "ら", 60 } }));
        lost.setVoice (folder.getChildFile ("nowhere"));
        ready (lost);
        check (lost.problem().isNotEmpty() && db (sing (lost, 0.0, 1.0), 0.55, 0.95) > -45.0f, "a missing voice is reported and the robot sings instead (" + lost.problem() + ")");
        folder.deleteRecursively();
    }
    // '다 됐다' 는 마지막 부탁까지 되었을 때만: 내보내기가 이 말을 믿고 첫 블록을 쓴다. 일하는 스레드가 막 쉬려던 참에 새 악보가 와도
    {
        const auto has = [] (const P& p, int pitch)
        {
            const auto plan = p.plan();
            return plan != nullptr && ! plan->steps.empty() && std::abs (plan->steps.front().pitch - (float) pitch) < 0.01f;
        };
        int early = 0;
        P p;
        p.waitUntilReady (20000);
        const auto began = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < 50; ++i)
        {
            p.setScore (melody ({ { "ら", 40 + i } }));
            p.waitUntilReady (20000);
        }
        const auto each = (int) juce::jlimit ((juce::int64) 1000, (juce::int64) 5000000, (juce::Time::getHighResolutionTicks() - began) / 50);
        juce::Random dice (7);
        for (int i = 0; i < 12000; ++i)
        {
            const auto pitch = 48 + i % 24;
            p.setScore (melody ({ { "ら", pitch - 12 } }));
            for (const auto until = juce::Time::getHighResolutionTicks() + dice.nextInt (each * 3 / 2); juce::Time::getHighResolutionTicks() < until;) {}
            p.setScore (melody ({ { "ら", pitch } }));
            p.waitUntilReady (20000);
            early += has (p, pitch) ? 0 : 1;
        }
        for (int i = 0; i < 300; ++i)
        {
            P fresh;
            fresh.setScore (melody ({ { "ら", 60 } }));
            fresh.waitUntilReady (20000);
            early += has (fresh, 60) ? 0 : 1;
        }
        check (early == 0, "it says it is ready only when the last thing asked for is there (" + juce::String (early) + " times too early)");
    }
}

/** 곡 안에서: 가사를 음에 적고, 리전 설정을 따르고, 저장되고, 내보낸다 */
inline void selfTestVoiceInSession (test::Checker& check)
{
    const auto folder = test::freshFolder ("voice-song");
    Session session (folder, false);
    session.newProject (Session::ProjectTemplate::empty);
    session.setBpm (120.0);
    auto* t = session.addBuiltInTrack ("pulse-voice", "Song");
    auto* singer = t != nullptr ? voicescore::voiceOf (session, *t) : nullptr;
    if (! check (singer != nullptr, "a singing track is made"))
        return;
    auto* clip = session.createClip (*t, 0.0, 8.0);
    std::vector<te::MidiNote*> notes;
    for (int i = 0; i < 4; ++i)
        notes.push_back (clip->getSequence().addNote (60 + i * 2, te::BeatPosition::fromBeats (1.0 + i), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr));
    auto& um = session.undoManager();
    um.beginNewTransaction ("Lyrics");
    const auto used = voicescore::spread (notes, juce::String::fromUTF8 ("さくら"), &um);
    check (used == 3 && voicescore::get (*notes[0]) == juce::String::fromUTF8 ("さ") && voicescore::get (*notes[3]) == juce::String::fromUTF8 ("ー") && voicescore::join (notes) == juce::String::fromUTF8 ("さ く ら ー"),
           "words go to the notes one by one, and what is left holds the last vowel (" + voicescore::join (notes) + ")");
    session.voiceFeeder().flush();
    singer->waitUntilReady (20000);
    check (singer->score().size() == 4 && std::abs (singer->score()[1].start - 1.0) < 0.001 && singer->score()[1].lyric == "く", "the singer has the written notes, in seconds");
    um.undo();
    session.voiceFeeder().flush();
    check (singer->score().size() == 4 && singer->score()[0].lyric.empty(), "undo takes the words away again");
    um.redo();
    auto params = session.clipPlayParams (*clip);
    params.transpose = 5;
    session.setClipPlayParams (*clip, params);
    session.voiceFeeder().flush();
    singer->waitUntilReady (20000);
    check (singer->score().size() == 4 && singer->score()[0].pitch == 65.0f, "a region's transposition is sung too");
    session.setLoopRange (0.0, 6.0);
    double sr = 48000.0;
    const auto out = test::renderToBuffer (session, sr, true);
    check (test::rms (out) > 0.004f && out.getMagnitude (0, out.getNumSamples()) < 1.0f, "and it comes out when the song is exported (rms " + juce::String (test::rms (out), 3) + ")");
    check (session.save(), "a song with words is saved");
    const auto file = session.currentFile();
    session.newProject (Session::ProjectTemplate::empty);
    check (session.open (file), "and opened");
    voice::PulseVoiceProcessor* again = nullptr;
    for (auto* track : session.tracks())
        if (auto* v = voicescore::voiceOf (session, *track))
            again = v;
    if (check (again != nullptr, "the singing track is still there"))
    {
        session.voiceFeeder().flush();
        check (again->score().size() == 4 && again->score()[2].lyric == "ら", "with its words");
    }
    folder.deleteRecursively();
}

} // namespace pd
