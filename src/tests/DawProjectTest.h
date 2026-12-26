#pragma once

#include "../Edition.h"
#include "BusySong.h"
#include "TestUtils.h"
#include "../engine/DawProject.h"
#include "../engine/Presets.h"

namespace pd::test
{

/** 다른 DAW 의 곡(DAWproject) 읽기: 겹친 리전 · 되풀이 · 박자 맞춤 · 폴더 · 오토메이션 · 신스의 소리까지, 그리고 우리 것 왕복.
    PD_SELFTEST_ONLY=daw */
inline void selfTestDawProject (Checker& check)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    const auto near = [] (double a, double b, double by = 1.0e-6) { return std::abs (a - b) <= by; };

    //==============================================================================
    // 1. 빠르기의 흐름
    {
        const dawproject::TempoMap map ({ { 0.0, 120.0, true }, { 8.0, 60.0, false }, { 12.0, 120.0, true } });
        check (near (map.secondsAt (8.0), 4.0) && near (map.bpmAt (4.0), 120.0) && near (map.bpmAt (10.0), 90.0), "a tempo that holds, then glides");
        // 60 → 120 으로 4박 동안 곧게: 60/15 · ln 2 초
        check (near (map.secondsAt (12.0), 4.0 + 4.0 * std::log (2.0)), "a glide takes as long as it should (" + juce::String (map.secondsAt (12.0) - 4.0, 4) + " s)");
        auto round = true;
        for (double b = 0.0; b < 20.0; b += 0.37)
            round = round && near (map.beatAt (map.secondsAt (b)), b, 1.0e-6);
        check (round, "beats to seconds and back");
    }

    //==============================================================================
    // 2. Bitwig 이 적는 꼴: 리전 속의 리전, 되풀이, 맞춤점 셋, 폴더, 리턴 트랙, 마스터
    const juce::String text = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<Project version="1.0">
  <Application name="Bitwig Studio" version="5.0"/>
  <Transport><Tempo max="666" min="20" unit="bpm" value="120" id="t"/><TimeSignature denominator="8" numerator="6" id="ts"/></Transport>
  <Structure>
    <Track contentType="tracks" loaded="true" id="g" name="Drums" color="#102030">
      <Channel audioChannels="2" destination="m" role="regular" solo="false" id="gc"><Mute value="false" id="gm" name="Mute"/><Volume max="2" min="0" unit="linear" value="0.5" id="gv"/></Channel>
      <Track contentType="audio" loaded="true" id="loop" name="Loop" color="#ff0000">
        <Channel role="regular" id="lc" solo="true"><Pan unit="normalized" value="0.25" id="lp"/><Volume unit="linear" value="1" id="lv"/></Channel>
      </Track>
      <Track contentType="tracks" id="inner" name="Inner">
        <Track contentType="notes" id="beat" name="Beat"><Channel role="regular" id="bc"><Mute value="true"/></Channel></Track>
      </Track>
    </Track>
    <Track contentType="notes" loaded="true" id="bass" name="Bass" color="#a2eabf">
      <Channel role="regular" id="basc"><Devices><Vst3Plugin deviceName="Some Synth" deviceRole="instrument" name="Some Synth"/><Vst3Plugin deviceName="Big Verb" deviceRole="audioFX" name="x"/></Devices>
        <Sends><Send destination="fxc" type="post" id="s1"><Volume unit="linear" value="0.4" id="s1v"/></Send><Send destination="gone" id="s2"><Volume unit="linear" value="0.9" id="s2v"/></Send></Sends>
        <Volume unit="decibel" value="-6" id="bv"/></Channel>
    </Track>
    <Track contentType="audio" id="fx" name="Reverb"><Channel role="effect" id="fxc"><Devices><BuiltinDevice deviceName="Room" deviceRole="audioFX"/></Devices></Channel></Track>
    <Track contentType="audio notes" id="mt" name="Master"><Channel role="master" id="m"><Volume unit="linear" value="0.9" id="mv"/></Channel></Track>
  </Structure>
  <Arrangement id="a">
    <Lanes timeUnit="beats" id="ls">
      <Lanes track="bass" id="l1">
        <Clips id="c1">
          <Clip time="4.0" duration="8.0" playStart="1.0" loopStart="0.0" loopEnd="2.0" name="Riff" color="#00ff00">
            <Notes id="n1">
              <Note time="0.0" duration="0.5" channel="0" key="40" vel="1.0" rel="0.5"/>
              <Note time="1.0" duration="3.0" channel="0" key="43" vel="0.5" rel="0.5"/>
            </Notes>
          </Clip>
          <Clip time="12.0" duration="2.0" reference="n1" enable="false"/>
        </Clips>
        <Points unit="decibel" id="p1"><Target parameter="bv"/>
          <RealPoint time="0" value="-6" interpolation="hold"/><RealPoint time="4" value="0" interpolation="linear"/><RealPoint time="8" value="-12"/></Points>
      </Lanes>
      <Lanes track="loop" id="l2">
        <Clips id="c2">
          <Clip time="2.0" duration="6.0" playStart="0.0">
            <Clips id="c3">
              <Clip time="0.0" duration="8.0" contentTimeUnit="beats" playStart="0.0" fadeTimeUnit="beats" fadeInTime="0.5" fadeOutTime="0.25" name="Break">
                <Warps contentTimeUnit="seconds" timeUnit="beats" id="w1">
                  <Audio algorithm="stretch" channels="2" duration="4.0" sampleRate="44100" id="au"><File path="audio/break.wav"/></Audio>
                  <Warp time="0.0" contentTime="0.0"/><Warp time="2.0" contentTime="1.0001"/><Warp time="4.0" contentTime="2.0"/><Warp time="8.0" contentTime="4.0"/>
                </Warps>
              </Clip>
            </Clips>
          </Clip>
          <Clip time="8.0" duration="4.0" contentTimeUnit="beats" playStart="0.0">
            <Warps contentTimeUnit="seconds" timeUnit="beats" id="w2">
              <Audio channels="2" duration="4.0" sampleRate="44100"><File path="audio/break.wav"/></Audio>
              <Warp time="0.0" contentTime="0.0"/><Warp time="2.0" contentTime="1.0"/><Warp time="4.0" contentTime="3.0"/>
            </Warps>
          </Clip>
          <Clip time="12.0" duration="2.0" contentTimeUnit="seconds" playStart="0.5"><Audio channels="2" duration="4.0" sampleRate="44100"><File path="audio/missing.wav"/></Audio></Clip>
        </Clips>
      </Lanes>
      <Lanes track="beat" id="l3"><Clips id="c5"><Clip time="0" duration="4"><Lanes id="x"><Notes id="n9"><Note time="0" duration="0.25" key="36" vel="0.9"/></Notes></Lanes></Clip></Clips></Lanes>
    </Lanes>
    <Markers id="mk"><Marker time="8" name="Drop"/></Markers>
    <TempoAutomation unit="bpm" id="ta"><Target parameter="t"/><RealPoint time="0" value="120"/><RealPoint time="16" value="90" interpolation="linear"/><RealPoint time="24" value="140"/></TempoAutomation>
    <TimeSignatureAutomation id="sa"><TimeSignaturePoint time="0" numerator="4" denominator="4"/><TimeSignaturePoint time="16" numerator="3" denominator="4"/></TimeSignatureAutomation>
  </Arrangement>
  <Scenes/>
</Project>)xml";
    const auto xml = juce::parseXML (text);
    const auto song = xml != nullptr ? dawproject::read (*xml) : std::nullopt;
    check (song.has_value() && song->application == "Bitwig Studio" && song->tracks.size() == 3 && song->tracks[0].name == "Loop" && song->tracks[1].name == "Beat" && song->tracks[2].name == "Bass",
           "tracks come in their own order, without the master and the empty return");
    if (! song.has_value() || song->tracks.size() != 3)
        return;
    const auto &loop = song->tracks[0], &beat = song->tracks[1], &bass = song->tracks[2];
    check (song->groups.size() == 1 && loop.groupIndex == 0 && beat.groupIndex == 0 && bass.groupIndex == -1 && near (song->groups[0].volumeDb, -6.02, 0.01), "a folder, and the folder inside it, become one group");
    check (loop.solo && near (loop.pan, -0.5) && beat.mute && near (bass.volumeDb, -6.0, 0.01) && loop.colour == juce::Colour (0xffff0000), "pan, volume, mute, solo and colour");
    check (song->dropped.contains ("Room") && ! song->dropped.contains ("Big Verb") && bass.devices.size() == 2 && bass.devices[0].instrument && ! bass.devices[1].instrument, "devices are told apart");
    check (near (bass.room, 0.4) && near (bass.echo, 0.0) && near (loop.room, 0.0) && near (beat.room, 0.0), "what a track sends to a shared reverb, and not what it sends to nowhere (" + juce::String (bass.room, 2) + ")");
    check (song->signatures.size() == 2 && song->signatures[0].numerator == 4 && near (song->signatures[1].beat, 16.0) && song->markers.size() == 1 && song->markers[0].name == "Drop"
               && song->tempo.points().size() == 3 && near (song->tempo.bpmAt (20.0), 115.0), "tempo, metre and markers");

    juce::StringArray played;
    for (const auto& n : bass.midi[0].notes)
        played.add (juce::String (n.key) + "@" + juce::String (n.start, 2) + "+" + juce::String (n.length, 2));
    // 1박부터 틀고 0~2 를 되풀이: 43 은 한 박(되풀이 끝)에서 잘린다
    check (bass.midi.size() == 2 && near (bass.midi[0].start, 4.0) && near (bass.midi[0].length, 8.0)
               && played.joinIntoString (" ") == "43@0.00+1.00 40@1.00+0.50 43@2.00+1.00 40@3.00+0.50 43@4.00+1.00 40@5.00+0.50 43@6.00+1.00 40@7.00+0.50",
           "a loop that starts in the middle is written out: " + played.joinIntoString (" "));
    check (bass.midi[1].muted && bass.midi[1].notes.size() == 2 && near (bass.midi[1].notes[1].length, 1.0) && near (bass.midi[0].notes[1].velocity, 1.0), "an alias of the same notes, muted");
    check (bass.volume.size() == 3 && bass.volume[0].hold && ! bass.volume[1].hold && near (bass.volume[2].value, -12.0), "volume automation");
    check (beat.midi.size() == 1 && beat.midi[0].notes.size() == 1 && beat.midi[0].notes[0].key == 36, "notes inside lanes inside a clip");

    check (loop.audio.size() == 4, "four pieces of audio (" + juce::String ((int) loop.audio.size()) + ")");
    if (loop.audio.size() != 4)
        return;
    const auto &a0 = loop.audio[0], &a1 = loop.audio[1], &a2 = loop.audio[2], &a3 = loop.audio[3];
    check (near (a0.start, 2.0) && near (a0.length, 6.0) && near (a0.offset, 0.0) && near (a0.secondsPerBeat, 0.0) && a0.name == "Break" && near (a0.fadeIn, 0.5) && near (a0.fadeOut, 0.0),
           "a clip in a clip is cut where the outer one ends, and one at the song's own tempo is left alone");
    check (near (a1.start, 8.0) && near (a1.length, 2.0) && near (a1.secondsPerBeat, 0.0) && near (a2.start, 10.0) && near (a2.length, 2.0) && near (a2.offset, 1.0) && near (a2.secondsPerBeat, 1.0),
           "where the warping changes, the audio is split (" + juce::String (a2.secondsPerBeat, 3) + " s a beat)");
    check (near (a3.start, 12.0) && near (a3.offset, 0.5) && near (a3.secondsPerBeat, 0.0), "audio without warping plays from its place in the file");

    //==============================================================================
    // 3. 파일로: 소리를 풀고, 없는 소리는 세고, Vital 의 소리를 VitaRM 으로
    const auto folder = freshFolder ("daw-in");
    const auto wav = folder.getChildFile ("break.wav"), archive = folder.getChildFile ("From Bitwig.dawproject");
    // 1초마다 음높이가 다르다 (200 · 300 · 450 · 675 Hz): 늘인 조각이 파일의 어디를 트는지 귀 대신 센다
    {
        juce::AudioBuffer<float> steps (1, 4 * 44100);
        double phase = 0.0;
        for (int i = 0; i < steps.getNumSamples(); ++i)
        {
            phase += juce::MathConstants<double>::twoPi * 200.0 * std::pow (1.5, i / 44100) / 44100.0;
            steps.setSample (0, i, 0.5f * (float) std::sin (phase));
        }
        juce::WavAudioFormat format;
        auto stream = std::make_unique<juce::FileOutputStream> (wav);
        if (std::unique_ptr<juce::AudioFormatWriter> writer { format.createWriterFor (stream.get(), 44100.0, 1, 16, {}, 0) })
        {
            stream.release();
            writer->writeFromAudioSampleBuffer (steps, 0, steps.getNumSamples());
        }
    }
    const auto pitchOf = [] (const juce::File& file, double from, double to)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        const auto n = reader != nullptr ? (int) ((to - from) * reader->sampleRate) : 0;
        if (n <= 0)
            return 0.0;
        juce::AudioBuffer<float> b (1, n);
        reader->read (&b, 0, n, (juce::int64) (from * reader->sampleRate), true, false);
        int ups = 0;
        for (int i = 1; i < n; ++i)
            ups += b.getSample (0, i - 1) < 0.0f && b.getSample (0, i) >= 0.0f ? 1 : 0;
        return ups / (to - from);
    };
    Session session (freshFolder ("daw"), false);
    session.newProject (Session::ProjectTemplate::empty);
    juce::MemoryBlock state;
    float cutoff = 0.0f;
    const auto cutoffOf = [] (te::Plugin* p) -> juce::AudioProcessorParameter*
    {
        if (auto* wrapped = p != nullptr ? dynamic_cast<WrappedProcessor*> (presets::instanceOf (*p)) : nullptr)
            for (auto* q : wrapped->inner().getParameters())
                if (q->getName (64).equalsIgnoreCase ("Filter 1 Cutoff"))
                    return q;
        return nullptr;
    };
    {
        // Vital 로 만든 곡인 척: 같은 신스의 상태를 VST3 프리셋 꼴로 싼다 (JUCE 의 꼬리표도 붙인다). 그 신스는 공개판에만 있다
        auto* t = session.addBuiltInTrack ("vial");
        auto* plugin = t != nullptr ? session.instrumentOf (*t) : nullptr;
        if (auto* q = cutoffOf (plugin))
        {
            q->setValueNotifyingHost (0.33f);
            cutoff = q->getValue();
            juce::MemoryBlock raw;
            dynamic_cast<WrappedProcessor*> (presets::instanceOf (*plugin))->inner().getStateInformation (raw);
            juce::MemoryOutputStream comp;
            comp.write (raw.getData(), raw.getSize());
            comp.write ("private!", 8);
            comp.writeInt64 (8);
            comp.write ("JUCEPrivateData", 15);
            juce::MemoryOutputStream out (state, false);
            out.write ("VST3", 4);
            out.writeInt (1);
            out.write ("0123456789ABCDEF0123456789ABCDEF", 32);
            out.writeInt64 (48 + (juce::int64) comp.getDataSize());
            out.write (comp.getData(), comp.getDataSize());
            out.write ("List", 4);
            out.writeInt (1);
            out.write ("Comp", 4);
            out.writeInt64 (48);
            out.writeInt64 ((juce::int64) comp.getDataSize());
        }
        check (state.getSize() > 1000 || ! edition::gplParts, "a Vital state to put in the file (" + juce::String ((int) state.getSize()) + " bytes)");
    }
    {
        juce::ZipFile::Builder zip;
        const auto full = text.replace (R"(<Vst3Plugin deviceName="Some Synth" deviceRole="instrument" name="Some Synth"/>)",
                                        R"(<Vst3Plugin deviceName="Vital" deviceRole="instrument" name="Vital"><State path="plugins/a.vstpreset"/></Vst3Plugin>)");
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (full.toRawUTF8(), full.getNumBytesAsUTF8(), true), 9, "project.xml", juce::Time::getCurrentTime());
        zip.addEntry (std::make_unique<juce::MemoryInputStream> (state, true), 9, "plugins/a.vstpreset", juce::Time::getCurrentTime());
        zip.addFile (wav, 0, "audio/break.wav");
        juce::FileOutputStream out (archive);
        zip.writeToStream (out, nullptr);
    }
    const auto from = session.currentFile();
    juce::String report;
    const auto count = session.importDawProject (archive, report);
    juce::StringArray names;
    for (auto* t : session.tracks())
        names.add (t->getName());
    check (count == 3 && names == juce::StringArray { "Drums", "Loop", "Beat", "Bass" } && session.projectName() == "From Bitwig" && from.existsAsFile(), "the song opens as a project of its own (" + names.joinIntoString (", ") + "): " + report);
    if (session.tracks().size() == 4)
    {
        auto &stack = *session.tracks()[0], &loopTrack = *session.tracks()[1], &beatTrack = *session.tracks()[2], &bassTrack = *session.tracks()[3];
        check (session.isStack (stack) && session.stackOf (loopTrack) == &stack && session.stackOf (beatTrack) == &stack && near (session.volumeDb (stack), -6.0, 0.1), "with the folder as a stack");
        check (loopTrack.getClips().size() == 3 && report.contains (u8 ("소리 파일 1개")), "the audio is there, and the missing file is named in the report");
        const auto* stretched = loopTrack.getClips().size() == 3 ? dynamic_cast<te::WaveAudioClip*> (loopTrack.getClips()[2]) : nullptr;
        check (stretched != nullptr && stretched->getAutoTempo() && near (session.clipStartBeat (*stretched), 10.0, 0.01) && near (session.clipLengthBeats (*stretched), 2.0, 0.01), "a warped piece follows the tempo");
        check (session.drumKit (beatTrack).isNotEmpty(), "a beat gets a drum kit");
        auto* q = cutoffOf (session.instrumentOf (bassTrack));
        if (! edition::gplParts)
            check (session.instrumentOf (bassTrack) != nullptr, "a track for a synth that isn't here gets one of ours (" + session.instrumentLabel (bassTrack) + ")");
        else
            check (q != nullptr && near (q->getValue(), cutoff, 0.005), "a Vital track opens in VitaRM with the same sound (cutoff " + juce::String (q != nullptr ? q->getValue() : -1.0f, 3) + ", was " + juce::String (cutoff, 3) + ")");
        check (near (session.busSend (bassTrack, Session::Bus::reverb), 0.4, 0.01) && near (session.busSend (bassTrack, Session::Bus::delay), 0.0) && session.bus (Session::Bus::delay) == nullptr
                   && report.contains (u8 ("함께 쓰던 울림")), "the shared reverb is ours now, with the same amount (" + juce::String (session.busSend (bassTrack, Session::Bus::reverb), 2) + ")");
        check (session.automation (bassTrack, Session::AutoParam::volume).size() == 4 && session.markers().size() == 1 && session.timeSignatures().size() == 2, "automation, markers and metre");
        check (near (session.bpmAt (2.0), 120.0, 0.1) && near (session.bpmAt (30.0), 140.0, 0.1) && near (session.bpmAt (20.0), 115.0, 0.5), "and the tempo glides the same way (" + juce::String (session.bpmAt (20.0), 1) + ")");
        // 막 들여온 곡을 바로 내보낸다: 늘인 오디오의 사본이 아직 없어서 렌더가 영영 끝나지 않던 자리
        const auto out = folder.getChildFile ("mix.wav");
        Session::ExportOptions o;
        o.tailSeconds = 0.0;
        const auto exported = session.exportAudio (out, o);
        check (exported && out.getSize() > 100000, "and it can be exported at once (" + juce::String ((int) (out.getSize() / 1024)) + " KB)");
        // 10~12박(120 BPM 의 1초)은 파일의 1~3초를 두 배 빠르게: 300 Hz 다음 450 Hz
        if (auto* again = loopTrack.getClips().size() == 3 ? loopTrack.getClips()[2] : nullptr)
        {
            auto* bounced = session.bounceInPlace (*again);
            const auto file = bounced != nullptr ? bounced->getAudioFile().getFile() : juce::File();
            const auto a = pitchOf (file, 0.1, 0.4), b = pitchOf (file, 0.6, 0.9);
            check (near (a, 300.0, 12.0) && near (b, 450.0, 16.0), "a warped piece plays its own part of the file, at its own pitch (" + juce::String (a, 0) + ", " + juce::String (b, 0) + " Hz)");
        }
    }
    juce::String bad;
    const auto noise = folder.getChildFile ("notes.txt");
    noise.replaceWithText ("not a song");
    const auto none = session.importDawProject (noise, bad);
    check (none == 0 && bad.isNotEmpty() && session.projectName() == "From Bitwig", "a file that is no song leaves everything as it is: " + bad);

    //==============================================================================
    // 4. 우리 것 왕복: 내보내서 다시 들인다
    {
        session.newProject (Session::ProjectTemplate::demo);
        session.setBpm (97.0);
        session.setVolumeDb (*session.tracks()[1], -7.0f, false);
        juce::FileInputStream tone (wav);
        auto* audio = session.importAudio (tone, "Tone.wav", 8.0);
        const auto notesIn = [&session]
        {
            int n = 0;
            for (auto* t : session.tracks())
                for (auto* c : t->getClips())
                    if (auto* m = dynamic_cast<te::MidiClip*> (c))
                        n += m->getSequence().getNumNotes();
            return n;
        };
        const auto namesNow = [&session] { juce::StringArray a; for (auto* t : session.tracks()) a.add (t->getName()); return a; };
        session.addTempoPoint (16.0, 120.0);
        session.addMarker (4.0, "Verse");
        session.addAutomationPoint (*session.tracks()[0], Session::AutoParam::volume, 0.0, 0.5f, false);
        session.addAutomationPoint (*session.tracks()[0], Session::AutoParam::volume, 8.0, 0.8f, false);
        const auto wanted = namesNow();
        const auto notes = notesIn();
        const auto curve = session.automation (*session.tracks()[0], Session::AutoParam::volume);
        const auto shared = folder.getChildFile ("Shared song.dawproject");
        {
            juce::FileOutputStream out (shared);
            check (audio != nullptr && session.exportDawProject (out), "a song of ours is written as DAWproject");
        }
        const auto n = session.importDawProject (shared, report);
        check (n == wanted.size() && namesNow() == wanted, "and opens with the same tracks (" + namesNow().joinIntoString (", ") + "): " + report);
        check (notesIn() == notes && notes > 50 && near (session.bpm(), 97.0, 0.01) && session.tempoPoints().size() == 2 && near (session.bpmAt (17.0), 120.0, 0.01), "every note and the tempo changes (" + juce::String (notesIn()) + ")");
        const auto back = session.tracks().isEmpty() ? std::vector<Session::AutoPoint>() : session.automation (*session.tracks()[0], Session::AutoParam::volume);
        check (session.markers().size() == 1 && back.size() == curve.size() && ! back.empty() && near (back.back().value, curve.back().value, 0.01), "markers and automation (" + juce::String ((int) back.size()) + " points)");
        auto* last = session.tracks().getLast();
        auto* clip = last != nullptr && last->getClips().size() == 1 ? dynamic_cast<te::WaveAudioClip*> (last->getClips()[0]) : nullptr;
        check (clip != nullptr && near (session.clipStartBeat (*clip), 8.0, 0.01) && ! clip->getAutoTempo() && session.tracks().size() > 1 && near (session.volumeDb (*session.tracks()[1]), -7.0, 0.2), "the recording at its place, and the volume");
    }
    // 묶음과 그 구성원, 함께 쓰는 울림과 메아리
    {
        const BusySong song (session);
        session.setPan (*song.group, 0.3f, false);
        session.addAutomationPoint (*song.group, Session::AutoParam::volume, 0.0, 0.6f, false);
        session.addAutomationPoint (*song.group, Session::AutoParam::volume, 4.0, 0.8f, false);
        const auto shape = [&session]
        {
            juce::StringArray a;
            for (auto* t : session.tracks())
            {
                const auto* group = session.stackOf (*t);
                // 이름이 같은 트랙은 들일 때 번호가 붙는다
                a.add (t->getName().trimCharactersAtEnd (" 23") + (group != nullptr ? " in " + group->getName() : juce::String()) + (session.isStack (*t) ? " (group)" : "") + (t->isMuted (false) ? " muted" : "") + " " + juce::String (session.volumeDb (*t), 1) + "/"
                       + juce::String (session.pan (*t), 1) + ", " + juce::String (session.automation (*t, Session::AutoParam::volume).size()) + " points, room " + juce::String (session.busSend (*t, Session::Bus::reverb), 2) + " echo " + juce::String (session.busSend (*t, Session::Bus::delay), 2));
            }
            return a;
        };
        const auto wanted = shape();
        const auto file = folder.getChildFile ("Busy song.dawproject");
        {
            juce::FileOutputStream out (file);
            check (session.exportDawProject (out), "a song with a group and shared effects is written as DAWproject");
        }
        const auto n = session.importDawProject (file, report);
        const auto now = shape();
        check (n > 0 && now == wanted && wanted.size() == 8, "and opens with the same group and the same sends (" + juce::String (now.size()) + " tracks)" + (now == wanted ? juce::String() : "\n      - " + wanted.joinIntoString ("\n      - ") + "\n      + " + now.joinIntoString ("\n      + ")));
    }
}

} // namespace pd::test
