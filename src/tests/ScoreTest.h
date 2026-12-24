#pragma once

#include "TestUtils.h"
#include "../engine/ScoreFiles.h"
#include "../engine/ScoreWrite.h"
#include "../engine/VoiceScore.h"

namespace pd
{

/** 다른 노래 프로그램 · 악보의 파일 가져오기. 형식마다 같은 짧은 노래(さ 60 · 쉼 · く 62 · ー 64)를 적어 두고 똑같이 읽는지 본다. PD_SELFTEST_ONLY=score_files
    PD_SCORE_DIR=<폴더> 면 그 안의 파일을 모두 읽어 무엇이 들었는지 적는다. */
inline void selfTestScoreFiles (test::Checker& check)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    if (const juce::File dir (juce::SystemStats::getEnvironmentVariable ("PD_SCORE_DIR", {})); dir.isDirectory())
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, true))
            if (scorefile::canRead (f.getFileExtension()))
            {
                juce::String error;
                const auto song = scorefile::read (f, error);
                std::cout << f.getFileName() << ": " << (song.has_value() ? song->kind + " " : error);
                if (song.has_value())
                    for (const auto& t : song->tracks)
                    {
                        std::cout << "\n   " << t.name << (t.sings ? " (노래)" : "") << " 음 " << t.notes.size() << ":";
                        for (size_t i = 0; i < juce::jmin ((size_t) 12, t.notes.size()); ++i)
                            std::cout << " " << t.notes[i].beat << "+" << t.notes[i].length << "@" << t.notes[i].pitch << t.notes[i].lyric;
                    }
                std::cout << std::endl;
            }

    const auto folder = test::freshFolder ("score-files");
    std::map<juce::String, juce::File> files;
    const auto text = [&] (const char* name, const juce::String& body)
    {
        const auto f = folder.getChildFile (name);
        f.replaceWithText (body);
        files[name] = f;
    };
    const auto packed = [&] (const char* name, std::initializer_list<std::pair<const char*, juce::String>> entries)
    {
        juce::ZipFile::Builder zip;
        for (const auto& [path, body] : entries)
            zip.addEntry (new juce::MemoryInputStream (body.toRawUTF8(), body.getNumBytesAsUTF8(), true), 6, path, juce::Time::getCurrentTime());
        const auto f = folder.getChildFile (name);
        juce::FileOutputStream out (f);
        zip.writeToStream (out, nullptr);
        files[name] = f;
    };

    // UTAU: Shift_JIS, 쉼표는 R, 연속음 별칭
    {
        juce::MemoryOutputStream ust;
        ust << "[#VERSION]\r\nUST Version1.2\r\n[#SETTING]\r\nTempo=150.00\r\nProjectName=Sakura\r\n[#0000]\r\nLength=480\r\nLyric=- ";
        ust.write ("\x82\xb3", 2);
        ust << "\r\nNoteNum=60\r\n[#0001]\r\nLength=240\r\nLyric=R\r\nNoteNum=60\r\n[#0002]\r\nLength=240\r\nLyric=a ";
        ust.write ("\x82\xad", 2);
        ust << "\r\nNoteNum=62\r\nTempo=120\r\n[#0003]\r\nLength=960\r\nLyric=";
        ust.write ("\x81\x5b", 2);
        ust << "\r\nNoteNum=64\r\n[#TRACKEND]\r\n";
        const auto f = folder.getChildFile ("song.ust");
        f.replaceWithData (ust.getData(), ust.getDataSize());
        files["song.ust"] = f;
    }
    text ("song.ustx", u8 ("name: Sakura\ncomment: ''\nustx_version: \"0.6\"\nresolution: 480\nbpm: 120\nbeat_per_bar: 4\nbeat_unit: 4\ntime_signatures:\n- bar_position: 0\n  beat_per_bar: 4\n  beat_unit: 4\n"
                           "tempos:\n- position: 0\n  bpm: 150\n- position: 720\n  bpm: 120\ntracks:\n- singer: Test\n  phonemizer: OpenUtau.Core.DefaultPhonemizer\n  track_name: Sakura\n  mute: false\n"
                           "voice_parts:\n- duration: 1920\n  name: Part\n  comment: 'a: b'\n  track_no: 0\n  position: 0\n  notes:\n"
                           "  - position: 0\n    duration: 480\n    tone: 60\n    lyric: さ\n    pitch:\n      data:\n      - {x: -40, y: 0, shape: io}\n      - {x: 40, y: 0, shape: io}\n      snap_first: true\n    vibrato: {length: 0, period: 175}\n    phoneme_overrides: []\n"
                           "  - position: 720\n    duration: 240\n    tone: 62\n    lyric: 'a く'\n  - position: 960\n    duration: 960\n    tone: 64\n    lyric: +\n  curves: []\nwave_parts: []\n"));
    const auto vsqx = [&] (bool old)
    {
        const auto note = [old] (int at, int length, int pitch, const char* word)
        {
            const auto w = juce::String::fromUTF8 (word);
            return old ? "<note><posTick>" + juce::String (at) + "</posTick><durTick>" + juce::String (length) + "</durTick><noteNum>" + juce::String (pitch) + "</noteNum><velocity>64</velocity><lyric><![CDATA[" + w + "]]></lyric></note>"
                       : "<note><t>" + juce::String (at) + "</t><dur>" + juce::String (length) + "</dur><n>" + juce::String (pitch) + "</n><v>64</v><y><![CDATA[" + w + "]]></y></note>";
        };
        const auto notes = note (0, 480, 60, "さ") + note (720, 240, 62, "く") + note (960, 960, 64, "-");
        return old ? "<?xml version=\"1.0\" encoding=\"UTF-8\"?><vsq3 xmlns=\"http://www.yamaha.co.jp/vocaloid/schema/vsq3/\"><masterTrack><resolution>480</resolution><preMeasure>4</preMeasure><timeSig><posMes>0</posMes><nume>4</nume><denomi>4</denomi></timeSig>"
                     "<tempo><posTick>0</posTick><bpm>15000</bpm></tempo><tempo><posTick>8400</posTick><bpm>12000</bpm></tempo></masterTrack><vsTrack><trackName>Sakura</trackName><musicalPart><posTick>7680</posTick>" + notes + "</musicalPart></vsTrack></vsq3>"
                   : "<?xml version=\"1.0\" encoding=\"UTF-8\"?><vsq4 xmlns=\"http://www.yamaha.co.jp/vocaloid/schema/vsq4/\"><masterTrack><resolution>480</resolution><preMeasure>4</preMeasure><timeSig><m>0</m><nu>4</nu><de>4</de></timeSig>"
                     "<tempo><t>0</t><v>15000</v></tempo><tempo><t>8400</t><v>12000</v></tempo></masterTrack><vsTrack><tNo>0</tNo><name>Sakura</name><vsPart><t>7680</t>" + notes + "</vsPart></vsTrack></vsq4>";
    };
    text ("song3.vsqx", vsqx (true));
    text ("song4.vsqx", vsqx (false));
    packed ("song.vpr", { { "Project\\sequence.json", u8 (R"({"version":{"major":5},"masterTrack":{"tempo":{"global":{"isEnabled":false,"value":12000},"events":[{"pos":0,"value":15000},{"pos":720,"value":12000}]},"timeSig":{"events":[{"bar":0,"numer":4,"denom":4}]}},
        "tracks":[{"type":0,"name":"Sakura","parts":[{"pos":0,"duration":1920,"notes":[{"lyric":"さ","phoneme":"s a","pos":0,"duration":480,"number":60,"velocity":64},{"lyric":"く","pos":720,"duration":240,"number":62,"velocity":64},{"lyric":"-","pos":960,"duration":960,"number":64,"velocity":64}]}]}]})") } });
    {
        const auto svp = u8 (R"({"version":113,"time":{"meter":[{"index":0,"numerator":4,"denominator":4}],"tempo":[{"position":0,"bpm":150.0},{"position":1058400000,"bpm":120.0}]},
            "library":[{"name":"Part","uuid":"g1","notes":[{"onset":0,"duration":705600000,"lyrics":"-","pitch":52}]}],
            "tracks":[{"name":"Sakura","mixer":{"mute":false},"mainGroup":{"name":"main","uuid":"m","notes":[{"onset":0,"duration":705600000,"lyrics":"さ","pitch":60},{"onset":1058400000,"duration":352800000,"lyrics":"く","pitch":62}]},
            "mainRef":{"groupID":"m","blickOffset":0,"pitchOffset":0,"isInstrumental":false},"groups":[{"groupID":"g1","blickOffset":1411200000,"pitchOffset":12}]}]})").replace ("\"duration\":705600000,\"lyrics\":\"-\"", "\"duration\":1411200000,\"lyrics\":\"-\"");
        juce::MemoryBlock data (svp.toRawUTF8(), svp.getNumBytesAsUTF8() + 1); // 끝의 0 까지
        folder.getChildFile ("song.svp").replaceWithData (data.getData(), data.getSize());
        files["song.svp"] = folder.getChildFile ("song.svp");
    }
    const auto score = u8 (R"(<?xml version="1.0" encoding="UTF-8"?><score-partwise version="4.0"><part-list><score-part id="P1"><part-name>Sakura</part-name></score-part></part-list><part id="P1">
        <measure number="1"><attributes><divisions>4</divisions><time><beats>4</beats><beat-type>4</beat-type></time></attributes><direction><sound tempo="150"/></direction>
        <note><pitch><step>C</step><octave>4</octave></pitch><duration>4</duration><voice>1</voice><lyric><text>さ</text></lyric></note>
        <note><rest/><duration>2</duration><voice>1</voice></note><direction><sound tempo="120"/></direction>
        <note><pitch><step>D</step><octave>4</octave></pitch><duration>2</duration><voice>1</voice><lyric number="1"><text>く</text></lyric></note>
        <note><pitch><step>E</step><octave>4</octave></pitch><duration>8</duration><voice>1</voice></note></measure></part></score-partwise>)");
    text ("song.musicxml", score);
    packed ("song.mxl", { { "META-INF/container.xml", "<?xml version=\"1.0\"?><container><rootfiles><rootfile full-path=\"music/score.xml\"/></rootfiles></container>" }, { "music/score.xml", score } });

    // VoiSona: 나무 안의 나무. 플러그인으로 쓴 것처럼 앞에 머리말도 붙여 본다
    {
        const auto note = [] (int at, int length, int octave, int step, const char* word)
        {
            return juce::ValueTree ("Note", { { "PitchStep", step }, { "PitchOctave", octave }, { "Lyric", juce::String::fromUTF8 (word) }, { "Phoneme", "" }, { "Clock", at }, { "Duration", length } });
        };
        const juce::ValueTree plugin ("StateInformation", { { "VersionOfAppFileSaved", "1.10.1.0" } }, { juce::ValueTree ("SongEditor"),
            juce::ValueTree ("Song", {}, { juce::ValueTree ("Tempo", {}, { juce::ValueTree ("Sound", { { "Clock", 0 }, { "Tempo", 150.0 } }), juce::ValueTree ("Sound", { { "Clock", 1440 }, { "Tempo", 120.0 } }) }),
                                           juce::ValueTree ("Beat", {}, { juce::ValueTree ("Time", { { "Clock", 0 }, { "Beats", 4 }, { "BeatType", 4 } }) }),
                                           juce::ValueTree ("Score", {}, { juce::ValueTree ("Key", { { "Clock", 0 } }), note (0, 960, 4, 0, "さ"), note (1440, 480, 4, 2, "く’"), note (1920, 1920, 4, 4, "ー") }) }) });
        juce::MemoryOutputStream inner;
        inner.write ("VST3 plugin state, forty-eight bytes of something", 48);
        plugin.writeToStream (inner);
        const juce::ValueTree top ("TSSolution", {}, { juce::ValueTree ("Tracks", {}, { juce::ValueTree ("Track", { { "Type", 0 }, { "Name", "Sakura" }, { "PluginData", juce::var (inner.getData(), inner.getDataSize()) } }),
                                                                                    juce::ValueTree ("Track", { { "Type", 1 }, { "Name", "Audio" } }) }) });
        juce::MemoryOutputStream out;
        top.writeToStream (out);
        files["song.tssln"] = folder.getChildFile ("song.tssln");
        files["song.tssln"].replaceWithData (out.getData(), out.getDataSize());
    }
    text ("song.ccs", u8 (R"(<?xml version="1.0" encoding="utf-8"?><Scenario Code="x"><Sequence Id=""><Scene Id=""><Units><Unit Category="TextVocal" Group="t"/>
        <Unit Version="1.0" Category="SingerSong" Group="g1" Language="Japanese"><Song Version="1.02"><Tempo><Sound Clock="0" Tempo="150"/><Sound Clock="5280" Tempo="120"/></Tempo>
        <Beat><Time Clock="0" Beats="4" BeatType="4"/></Beat><Score><Key Clock="0" Fifths="0" Mode="0"/><Note Clock="3840" PitchStep="0" PitchOctave="4" Duration="960" Lyric="※さ"/>
        <Note Clock="5280" PitchStep="2" PitchOctave="4" Duration="480" Lyric="く"/><Note Clock="5760" PitchStep="4" PitchOctave="4" Duration="1920" Lyric="ー"/></Score></Song></Unit></Units>
        <Groups><Group Id="g1" Category="SingerSong" Name="Sakura" IsMuted="false"/></Groups></Scene></Sequence></Scenario>)"));

    const auto names = std::initializer_list<const char*> { "song.tssln", "song.ccs", "song.ust", "song.ustx", "song3.vsqx", "song4.vsqx", "song.vpr", "song.svp", "song.musicxml", "song.mxl" };
    for (const auto* name : names)
    {
        juce::String error;
        const auto song = scorefile::read (files[name], error);
        juce::String got;
        if (song.has_value() && song->tracks.size() == 1)
        {
            got << song->tracks[0].name;
            for (const auto& n : song->tracks[0].notes)
                got << " " << juce::String (n.beat, 2) << "+" << juce::String (n.length, 2) << "@" << n.pitch << n.lyric;
            for (const auto& t : song->tempos)
                got << " | " << juce::String (t.beat, 2) << "=" << juce::String (t.bpm, 0);
        }
        check (got == u8 ("Sakura 0.00+1.00@60さ 1.50+0.50@62く 2.00+2.00@64ー | 0.00=150 | 1.50=120"), juce::String (name) + " is read: notes, words and tempo (" + (got.isNotEmpty() ? got : error) + ")");
    }
    // 쓰기: 우리가 읽는 쪽은 진짜 파일들로 맞춰 두었으니, 쓴 것을 다시 읽어 같은지 본다
    {
        juce::String error;
        auto song = *scorefile::read (files["song.svp"], error);
        song.tracks[0].notes.push_back ({ 5.5, 3.25, 67, 100, u8 ("ん") }); // 마디를 넘는 음
        song.tracks[0].notes.push_back ({ 8.75, 0.25, 72, 100, u8 ("っ") });
        auto second = song.tracks[0];
        second.name = "Low & <deep>";
        for (auto& n : second.notes)
            n.pitch -= 12;
        song.tracks.push_back (second);
        song.meters.push_back ({ 4.0, 3, 4 });
        const auto spell = [] (const scorefile::Song& x, bool one)
        {
            juce::String got;
            for (const auto& t : x.tracks)
            {
                got << t.name;
                for (const auto& n : t.notes)
                    got << " " << juce::String (n.beat, 2) << "+" << juce::String (n.length, 2) << "@" << n.pitch << n.lyric;
                if (one)
                    break;
                got << " / ";
            }
            for (const auto& t : x.tempos)
                got << " | " << juce::String (t.beat, 2) << "=" << juce::String (t.bpm, 0);
            if (! one) // UTAU 에는 박자표가 없다
                for (const auto& m : x.meters)
                    got << " | " << juce::String (m.beat, 1) << ":" << m.top << "/" << m.bottom;
            return got;
        };
        for (const auto& f : scorefile::writable())
        {
            const auto file = folder.getChildFile (juce::String ("written") + f.extension);
            juce::MemoryOutputStream out;
            const auto ok = scorefile::write (song, f.extension, "Sakura", out);
            file.replaceWithData (out.getData(), out.getDataSize());
            auto want = song;
            if (f.oneTrack) // 이어 가는 음은 앞 모음으로 적는다
                want.tracks[0].notes[2].lyric = u8 ("う");
            const auto back = scorefile::read (file, error);
            const auto a = spell (want, f.oneTrack), b = back.has_value() ? spell (*back, f.oneTrack) : error;
            check (ok && a == b, juce::String (f.extension) + " comes back as it was written (" + b + (a == b ? juce::String() : " / wanted " + a) + ")");
        }
        // 일본어 윈도의 UTAU 가 읽는 글자인지, 한글이면 UTF-8 인지
        juce::MemoryBlock ust;
        folder.getChildFile ("written.ust").loadFileAsData (ust);
        auto korean = song;
        korean.tracks[0].notes[0].lyric = u8 ("사");
        juce::MemoryOutputStream out;
        scorefile::write (korean, ".ust", "Song", out);
        const auto text = juce::String::fromUTF8 (static_cast<const char*> (out.getData()), (int) out.getDataSize());
        const std::string bytes (static_cast<const char*> (ust.getData()), ust.getSize());
        check (bytes.find ("Lyric=\x82\xb3") != std::string::npos && text.contains ("Charset=UTF-8") && text.contains (u8 ("Lyric=사")),
               "UTAU gets Japanese in its own encoding, and Korean in UTF-8");
        const auto vsqx = folder.getChildFile ("written.vsqx").loadFileAsString();
        check (vsqx.contains ("<p><![CDATA[s a]]></p>") && vsqx.contains ("<p><![CDATA[k M]]></p>") && vsqx.contains ("<p><![CDATA[N\\]]></p>"), "Vocaloid gets the sounds of each syllable, not only its letters");
    }
    // 못 읽는 것은 까닭을 말하고 아무것도 넣지 않는다
    {
        text ("broken.svp", "{\"tracks\": 3");
        text ("empty.ustx", "name: x\nvoice_parts: []\n");
        juce::String a, b;
        check (! scorefile::read (files["broken.svp"], a).has_value() && a.isNotEmpty() && ! scorefile::read (files["empty.ustx"], b).has_value() && b.isNotEmpty(), "a broken or empty file says so (" + a + " / " + b + ")");
    }
    // 붙임줄 · 화음 · 이조 · 두 성부
    {
        text ("parts.musicxml", R"(<score-partwise><part-list><score-part id="P1"><part-name>Clarinet</part-name></score-part></part-list><part id="P1">
            <measure><attributes><divisions>2</divisions><transpose><diatonic>-1</diatonic><chromatic>-2</chromatic></transpose></attributes>
            <note><pitch><step>D</step><octave>5</octave></pitch><duration>8</duration><tie type="start"/><voice>1</voice></note>
            <backup><duration>8</duration></backup><note><pitch><step>F</step><alter>1</alter><octave>4</octave></pitch><duration>4</duration><voice>2</voice></note>
            <note><chord/><pitch><step>A</step><octave>4</octave></pitch><duration>4</duration><voice>2</voice></note></measure>
            <measure><note><pitch><step>D</step><octave>5</octave></pitch><duration>2</duration><tie type="stop"/><voice>1</voice></note></measure></part></score-partwise>)");
        juce::String error, got;
        if (const auto song = scorefile::read (files["parts.musicxml"], error))
            for (const auto& n : song->tracks[0].notes)
                got << (got.isEmpty() ? "" : " ") << juce::String (n.beat, 1) << "+" << juce::String (n.length, 1) << "@" << n.pitch;
        check (got == "0.0+5.0@72 0.0+2.0@64 0.0+2.0@67", "ties, chords, two voices and transposing instruments come out as they sound (" + got + error + ")");
    }
    // 곡에 넣기, 그리고 MIDI 로 내보냈다 다시 들이기
    {
        Session session (folder.getChildFile ("projects"), false);
        session.newProject (Session::ProjectTemplate::empty);
        juce::String error, report;
        const auto song = scorefile::read (files["song.svp"], error);
        const auto made = song.has_value() ? session.importScore (*song, 0.0, report) : 0;
        te::AudioTrack* track = nullptr;
        for (auto* t : session.tracks())
            if (voicescore::voiceOf (session, *t) != nullptr)
                track = t;
        const auto points = session.tempoPoints();
        for (const auto& t : points)
            report << " " << juce::String (t.beat, 2) << "=" << juce::String (t.bpm, 1);
        const auto again1 = scorefile::scoreOf (session);
        check (again1.tracks.size() == 1 && again1.tracks[0].notes.size() == 3 && again1.tracks[0].notes[1].lyric == u8 ("く") && std::abs (again1.tracks[0].notes[1].beat - 1.5) < 0.001 && again1.tempos.size() == 2,
               "the song's singing tracks are read back out of it for another program");
        check (made == 1 && track != nullptr && track->getName() == "Sakura" && points.size() == 2 && std::abs (points[0].bpm - 150.0) < 0.01 && std::abs (points[1].beat - 1.5) < 0.01,
               "it becomes a singing track, and an empty song takes its tempo (" + report + ")");
        juce::MemoryOutputStream midi;
        check (track != nullptr && session.exportMidi (midi), "a song with words goes out as MIDI");
        session.newProject (Session::ProjectTemplate::empty);
        juce::MemoryInputStream in (midi.getData(), midi.getDataSize(), false);
        const auto back = session.importMidi (in, "Sakura.mid");
        juce::String words;
        for (auto* t : session.tracks())
            if (voicescore::voiceOf (session, *t) != nullptr)
                for (auto* c : t->getClips())
                    if (auto* m = dynamic_cast<te::MidiClip*> (c))
                        for (auto* n : m->getSequence().getNotes())
                            words << voicescore::get (*n);
        check (back == 1 && words == u8 ("さくー"), "and comes back in with them (" + words + ")");
        const auto again = session.tempoPoints();
        check (again.size() == 2 && std::abs (again[0].bpm - 150.0) < 0.1 && std::abs (again[1].bpm - 120.0) < 0.1, "a new song takes a MIDI file's tempo too");
    }
    folder.deleteRecursively();
}

} // namespace pd
