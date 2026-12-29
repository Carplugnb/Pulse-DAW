#pragma once

#include "TestUtils.h"
#include "../engine/AppAssets.h"
#include "../engine/Sounds.h"
#include "../net/ApkDelta.h"
#include <juce_cryptography/juce_cryptography.h>

namespace pd::test
{

/** 순정 소리 (Pulse Sounds): 목록 · 소리 묶음 읽기 · 연주 엔진 · 되돌리기 · MIDI 가져오기. PD_SELFTEST_ONLY=sounds
    녹음한 악기의 묶음(resources/sounds/packs)은 저장소에 없으므로, 없으면 그 소리들만 건너뛴다. */
inline void selfTestSounds (Checker& check)
{
    using namespace sounds;
    const auto& bank = PatchBank::get();
    const auto db = [] (float x) { return juce::Decibels::gainToDecibels (x, -140.0f); };

    //==============================================================================
    // 1. 목록
    for (const auto& p : bank.problems())
        check.note (p);
    check (bank.patches().size() >= 90 && bank.categories().size() >= 12 && bank.problems().isEmpty(),
           "the sound list is read without problems (" + juce::String (bank.patches().size()) + " sounds, " + juce::String (bank.categories().size()) + " groups)");
    {
        juce::StringArray ids, names, wrong;
        for (const auto& p : bank.patches())
        {
            if (p.id.isEmpty() || p.name.isEmpty() || p.about.isEmpty() || ids.contains (p.id) || names.contains (p.name))
                wrong.add (p.id + ": name");
            ids.add (p.id);
            names.add (p.name);
            if (std::none_of (bank.categories().begin(), bank.categories().end(), [&] (const Category& c) { return c.id == p.category; }))
                wrong.add (p.id + ": group " + p.category);
            if (p.macros.empty() || (int) p.macros.size() > Patch::maxMacros || p.lowest >= p.highest)
                wrong.add (p.id + ": knobs or range");
            if (p.engine == Patch::Engine::sampler && (p.pack.isEmpty() || p.articulations.empty()))
                wrong.add (p.id + ": no recording");
            juce::StringArray knobs;
            for (const auto& m : p.macros)
            {
                if (m.name.isEmpty() || m.targets.empty() || knobs.contains (m.name) || m.text (m.start).isEmpty())
                    wrong.add (p.id + ": knob " + m.name);
                knobs.add (m.name);
            }
        }
        check (wrong.isEmpty(), "every sound has a name, a group, a range and its own knobs: " + wrong.joinIntoString (", "));
    }
    {
        juce::StringArray lost;
        for (int gm = 0; gm < 128; ++gm)
            if (bank.find (soundForProgram (gm)) == nullptr)
                lost.add (juce::String (gm) + " " + soundForProgram (gm));
        const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
        const std::pair<juce::String, const char*> names[] = {
            { "Piano", "grand" }, { "Electric Piano", "tine" }, { u8 ("베이스"), "finger" }, { "808", "bass808" }, { "Synth Bass 2", "analogbass" }, { "Violins", "violin" },
            { "String Ensemble", "strings" }, { u8 ("일렉 기타"), "clean" }, { "Acoustic Guitar", "steel" }, { "Alto Sax", "sax-alto" }, { "Vocal", "softlead" },
            { "Choir Aahs", "choirpad" }, { "French Horn", "horn" }, { "Music Box", "musicbox" }, { u8 ("가야금"), "dantranh" }, { "Harp", "harp" }, { "Supersaw Lead", "supersaw" } };
        for (const auto& [name, id] : names)
            if (soundForName (name, 60) != id || bank.find (id) == nullptr)
                lost.add (name + " -> " + soundForName (name, 60));
        check (lost.isEmpty() && soundForName ("Track 3", 30) == "finger" && soundForName ("Track 3", 60) == "grand",
               "standard MIDI instrument numbers and track names find a sound: " + lost.joinIntoString (", "));
    }

    //==============================================================================
    // 2. 작은 묶음을 만들어 읽는다: 층 둘 · 번갈아 치기 · 고리 · 놓는 소리
    const auto ogg = [] (double hz, int frames, float level)
    {
        juce::AudioBuffer<float> b (1, frames);
        for (int i = 0; i < frames; ++i)
            b.setSample (0, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0));
        juce::MemoryBlock block;
        {
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::MemoryOutputStream> (block, false);
            juce::OggVorbisAudioFormat format;
            if (auto w = format.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (16).withQualityOptionIndex (6)))
                w->writeFromAudioSampleBuffer (b, 0, frames);
        }
        return block;
    };
    const auto makePack = [&]
    {
        // 0: 여린 층 (한 바퀴가 딱 맞는 고리), 1 · 2: 센 층 둘 (번갈아), 3: 놓는 소리
        const juce::MemoryBlock parts[] = { ogg (480.0, 48000, 0.8f), ogg (480.0, 30000, 0.8f), ogg (480.0, 31000, 0.8f), ogg (3000.0, 4000, 0.8f) };
        const int frames[] = { 48000, 30000, 31000, 4000 };
        juce::String list;
        juce::MemoryOutputStream data;
        for (int i = 0; i < 4; ++i)
        {
            list << (i > 0 ? "," : "") << "[" << (juce::int64) data.getPosition() << "," << (juce::int64) parts[i].getSize() << "," << frames[i] << ",1"
                 << (i == 0 ? ",24000,47000,0" : "") << "]";
            data << parts[i];
        }
        const juce::String root ("71.5063"); // 480 Hz
        const auto json = juce::String ("{\"id\":\"test\",\"name\":\"test\",\"licence\":\"CC0\",\"credit\":\"-\",\"url\":\"\",\"rate\":48000,\"groups\":[{\"name\":\"sus\"},{\"name\":\"up\",\"trigger\":\"release\"}],\"samples\":[")
                          + list + "],\"zones\":[[0,0,0,127,0,80," + root + ",0,60,0,1,0],[0,1,0,127,81,127," + root + ",0,110,0,2,0],[0,2,0,127,81,127," + root
                          + ",0,110,1,2,0],[1,3,0,127,0,127," + root + ",0,64,0,1,0]]}";
        juce::MemoryOutputStream out;
        out.write ("PULSESND", 8);
        out.writeInt (1);
        out.writeInt ((int) json.getNumBytesAsUTF8());
        out << json;
        while (out.getPosition() % 16 != 0)
            out.writeByte (0);
        out << data.getMemoryBlock();
        return std::make_shared<juce::MemoryBlock> (out.getMemoryBlock());
    };
    {
        const auto block = makePack();
        juce::String error;
        auto pack = SoundPack::open (block, static_cast<const char*> (block->getData()), block->getSize(), error);
        check (pack != nullptr && error.isEmpty() && pack->waitUntilReady (5000) && pack->numSamples() == 4 && pack->zones.size() == 4 && pack->groupIndex ("up") == 1,
               "a sound pack is opened and its attacks are decoded " + error);
        juce::String cut;
        check (SoundPack::open (block, static_cast<const char*> (block->getData()), block->getSize() / 2, cut) == nullptr && cut.isNotEmpty()
                   && SoundPack::open (block, static_cast<const char*> (block->getData()) + 1, 100, cut) == nullptr,
               "a broken sound pack is refused with a reason: " + cut);

        if (pack != nullptr)
        {
            const auto play = [&] (std::function<void (Sampler&, const std::vector<Layer>&, const Play&)> act, std::function<void (Sampler&, const Play&)> later, Play how = {})
            {
                Sampler s;
                s.prepare (48000.0);
                s.setPack (pack.get());
                s.setOffline (true);
                Layer layer;
                layer.group = 0;
                const std::vector<Layer> layers { layer };
                act (s, layers, how);
                juce::AudioBuffer<float> out (2, 48000 * 3);
                out.clear();
                std::array<Play, 16> plays;
                plays.fill (how);
                for (int at = 0; at < out.getNumSamples(); at += 256)
                {
                    if (at == 48000 / 256 * 256 && later)
                        later (s, how);
                    s.render (out.getWritePointer (0) + at, out.getWritePointer (1) + at, juce::jmin (256, out.getNumSamples() - at), plays.data());
                }
                return out;
            };
            const auto level = [&] (const juce::AudioBuffer<float>& b, double from, double to) { return db (b.getRMSLevel (0, (int) (from * 48000), (int) ((to - from) * 48000))); };
            const auto hold = play ([] (Sampler& s, const std::vector<Layer>& l, const Play& p) { s.noteOn (71, 0.4f, l, 0, p); }, {});
            check (std::abs (level (hold, 0.5, 1.0) - level (hold, 2.2, 2.9)) < 1.0f && level (hold, 0.5, 1.0) > -40.0f,
                   "a looped recording keeps sounding while the key is held (" + juce::String (level (hold, 0.5, 1.0), 1) + " / " + juce::String (level (hold, 2.2, 2.9), 1) + " dB)");
            int crossings = 0;
            for (int i = 24001; i < 72000; ++i)
                crossings += (hold.getSample (0, i) >= 0.0f) != (hold.getSample (0, i - 1) >= 0.0f) ? 1 : 0;
            check (std::abs (crossings - 2 * 466) < 12, "the note is retuned from the recording's real pitch (" + juce::String (crossings / 2) + " Hz, expected 466)");
            Play shortRelease;
            shortRelease.release = 0.05f;
            const auto let = play ([] (Sampler& s, const std::vector<Layer>& l, const Play& p) { s.noteOn (71, 0.4f, l, 0, p); },
                                   [&] (Sampler& s, const Play& p) { std::array<Play, 16> plays; plays.fill (p); s.noteOff (71, plays.data(), -1); }, shortRelease);
            check (level (let, 0.5, 0.95) > -40.0f && level (let, 1.6, 2.9) < -90.0f, "letting go stops the note (" + juce::String (level (let, 1.6, 2.9), 1) + " dB)");
            const auto pedal = play ([] (Sampler& s, const std::vector<Layer>& l, const Play& p) { std::array<Play, 16> plays; plays.fill (p); s.setSustain (true, plays.data(), -1, -1); s.noteOn (71, 0.4f, l, 0, p); },
                                     [&] (Sampler& s, const Play& p) { std::array<Play, 16> plays; plays.fill (p); s.noteOff (71, plays.data(), -1); }, shortRelease);
            check (level (pedal, 2.0, 2.9) > -40.0f, "the sustain pedal holds it");
            const auto soft = play ([] (Sampler& s, const std::vector<Layer>& l, const Play& p) { s.noteOn (71, 0.15f, l, 0, p); }, {});
            const auto loud = play ([] (Sampler& s, const std::vector<Layer>& l, const Play& p) { s.noteOn (71, 1.0f, l, 0, p); }, {});
            check (level (loud, 0.05, 0.4) > level (soft, 0.05, 0.4) + 8.0f, "harder is louder (" + juce::String (level (soft, 0.05, 0.4), 1) + " -> " + juce::String (level (loud, 0.05, 0.4), 1) + " dB)");
        }
    }

    //==============================================================================
    // 3. 모든 소리가 난다: 화음을 치고 놓으면 멎고, 넘치지 않는다
    {
        juce::StringArray silent, hot, stuck, missing;
        double slowest = 0.0;
        juce::String slowestName;
        int played = 0;
        for (const auto& p : bank.patches())
        {
            std::shared_ptr<SoundPack> pack;
            if (p.pack.isNotEmpty())
            {
                juce::String error;
                pack = SoundPack::get (p.pack, error);
                if (pack == nullptr || ! pack->waitUntilReady (30000))
                {
                    missing.addIfNotAlreadyThere (p.pack);
                    continue;
                }
                for (const auto& a : p.articulations)
                    for (const auto& g : a.groups)
                        if (pack->groupIndex (g) < 0)
                            silent.add (p.id + " has no recording '" + g + "'");
            }
            for (int art = 0; art < juce::jmax (1, (int) p.articulations.size()); ++art)
            {
                Rack rack;
                rack.prepare (48000.0, 256);
                rack.load (&p, pack);
                rack.setOffline (true);
                rack.setArticulation (art);
                const auto middle = juce::jlimit (p.lowest, p.highest - 7, 60);
                juce::AudioBuffer<float> out (2, 48000 * 14);
                out.clear();
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                for (const auto n : { 0, 4, 7 })
                    rack.noteOn (middle + n, 0.95f);
                for (int at = 0; at < out.getNumSamples(); at += 256)
                {
                    if (at == 48000 / 256 * 256)
                        for (const auto n : { 0, 4, 7 })
                            rack.noteOff (middle + n);
                    rack.render (out.getWritePointer (0) + at, out.getWritePointer (1) + at, juce::jmin (256, out.getNumSamples() - at), 120.0f);
                }
                const auto cost = (juce::Time::getMillisecondCounterHiRes() - t0) / 14000.0 * 100.0;
                if (cost > slowest)
                    slowest = cost, slowestName = p.id;
                const auto peak = db (out.getMagnitude (0, 48000)), rest = db (out.getMagnitude (48000 * 13, 47000));
                const auto name = p.id + (p.articulations.size() > 1 ? "/" + p.articulations[(size_t) art].id : juce::String());
                if (! (peak > -34.0f))
                    silent.add (name + " " + juce::String (peak, 1));
                if (! (peak <= 0.01f))
                    hot.add (name + " " + juce::String (peak, 1));
                if (! (rest < -60.0f) || rack.sounding() > 0)
                    stuck.add (name + " " + juce::String (rest, 1) + " dB, " + juce::String (rack.sounding()) + " voices");
                ++played;
            }
        }
        if (! missing.isEmpty())
            check.note ("recorded packs that are not here (skipped): " + missing.joinIntoString (", "));
        check (played >= 26 && silent.isEmpty(), "every sound and every way of playing it is heard (" + juce::String (played) + " checked): " + silent.joinIntoString (", "));
        check (hot.isEmpty(), "a hard chord never goes over full scale: " + hot.joinIntoString (", "));
        check (stuck.isEmpty(), "every sound ends after the keys are let go: " + stuck.joinIntoString (", "));
        check (slowest < 25.0, "a chord costs little (heaviest: " + slowestName + " " + juce::String (slowest, 1) + "% of one core)");
    }

    //==============================================================================
    // 4. 플러그인: 손잡이 이름 · 저장 · 모르는 소리
    {
        PulseSoundsProcessor a;
        a.loadPatch ("supersaw");
        a.prepareToPlay (48000.0, 256);
        const auto* p = bank.find ("supersaw");
        check (a.patch() == p && a.macroName (0) == p->macros[0].name && a.getParameters()[0]->getName (64) == p->macros[0].name
                   && std::abs (a.macro (1).get() - p->macros[1].start) < 1.0e-4f && a.macro (0).getCurrentValueAsText().isNotEmpty(),
               "the knobs carry the names and starting places of the sound (" + a.macroName (0) + " " + a.macro (0).getCurrentValueAsText() + ")");
        a.macro (1) = 0.9f;
        juce::MemoryBlock state;
        a.getStateInformation (state);
        PulseSoundsProcessor b;
        b.setStateInformation (state.getData(), (int) state.getSize());
        check (b.patchId() == "supersaw" && std::abs (b.macro (1).get() - 0.9f) < 1.0e-4f, "a saved sound comes back with its knobs");
        // 나중 판에서 손잡이 차례가 바뀌어도 이름으로 찾는다
        auto tree = juce::ValueTree::readFromData (state.getData(), state.getSize());
        tree.moveChild (1, 5, nullptr);
        juce::MemoryBlock mixed;
        {
            juce::MemoryOutputStream out (mixed, false);
            tree.writeToStream (out);
        }
        PulseSoundsProcessor c;
        c.setStateInformation (mixed.getData(), (int) mixed.getSize());
        check (std::abs (c.macro (1).get() - 0.9f) < 1.0e-4f, "knobs are found by name even if their order changes in a later version");
        tree.setProperty ("patch", "from-the-future", nullptr);
        juce::MemoryBlock future, again;
        {
            juce::MemoryOutputStream out (future, false);
            tree.writeToStream (out);
        }
        c.setStateInformation (future.getData(), (int) future.getSize());
        c.getStateInformation (again);
        check (c.lastError().isNotEmpty() && again == future, "a sound this version does not know is kept as it is when saving again");
        c.loadPatch ("sub");
        c.getStateInformation (again);
        check (c.lastError().isEmpty() && again != future, "choosing another sound replaces it");

        juce::StringArray names;
        for (int i = 0; i < a.getNumPrograms(); ++i)
            names.add (a.getProgramName (i));
        a.setCurrentProgram (bank.indexOf ("acid"));
        check (names.size() == (int) bank.patches().size() && names[0].contains (" / ") && a.patchId() == "acid" && a.getCurrentProgram() == bank.indexOf ("acid"),
               "the sounds are listed as programs by group (" + names[0] + ")");

        // 블록 가운데에서 친 음은 그 자리에서 난다
        juce::AudioBuffer<float> block (2, 512);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 45, (juce::uint8) 110), 300);
        a.setNonRealtime (true);
        a.processBlock (block, midi);
        int first = -1;
        for (int i = 0; i < 512 && first < 0; ++i)
            if (std::abs (block.getSample (0, i)) > 1.0e-5f)
                first = i;
        check (first >= 299 && first < 420, "a note in the middle of a block starts there (" + juce::String (first) + ")");
    }
    // 녹음한 소리를 여는 사이에 합성하는 소리를 고르면 나중에 고른 것이 남는다
    {
        PulseSoundsProcessor keeps, p; // keeps: 묶음을 쥐고 있어서 다시 여는 일이 짧다
        for (auto* x : { &keeps, &p })
            x->prepareToPlay (48000.0, 256);
        keeps.loadPatch ("grand");
        keeps.waitUntilLoaded (60000);
        juce::Random dice (11);
        int old = 0;
        const auto tick = juce::Time::getHighResolutionTicksPerSecond() / 1000000;
        for (int i = 0; i < 3000; ++i)
        {
            p.loadPatch ("grand");
            for (const auto until = juce::Time::getHighResolutionTicks() + dice.nextInt (60) * tick; juce::Time::getHighResolutionTicks() < until;) {}
            p.loadPatch ("sub");
            if (i % 4 == 0)
                juce::Thread::sleep (1);
            else
                for (const auto until = juce::Time::getHighResolutionTicks() + 200 * tick; juce::Time::getHighResolutionTicks() < until;) {}
            old += p.playing() == bank.find ("sub") ? 0 : 1;
        }
        check (old == 0, "the sound chosen last is the one that plays, however quickly it was chosen (" + juce::String (old) + " times the one before)");
    }

    //==============================================================================
    // 5. 프로젝트: 트랙 만들기 · 소리 바꾸기 · 되돌리기 · 저장
    {
        Session session (freshFolder ("sounds"), false);
        session.newProject (Session::ProjectTemplate::empty);
        auto* t = session.selectedTrack();
        check (t != nullptr && session.sound (*t) == "grand" && session.instrumentLabel (*t) == bank.find ("grand")->name && t->getName() == bank.find ("grand")->name,
               "a new project starts with a real piano (" + (t != nullptr ? session.instrumentLabel (*t) : juce::String()) + ")");
        auto* bass = session.addSoundTrack ("acid");
        check (bass != nullptr && session.sound (*bass) == "acid" && bass->getName() == bank.find ("acid")->name, "a track is made with a chosen sound and its name");
        if (bass != nullptr)
        {
            auto* proc = soundsOf (session.instrumentOf (*bass));
            proc->macro (0) = 0.12f;
            check (session.setSound (*bass, "sub") && session.sound (*bass) == "sub" && soundsOf (session.instrumentOf (*bass)) == proc, "another sound is set on the same instrument");
            session.undo();
            check (session.sound (*bass) == "acid" && std::abs (proc->macro (0).get() - 0.12f) < 1.0e-4f, "undo brings back the sound with the knob as it was turned ("
                       + session.sound (*bass) + " " + juce::String (proc->macro (0).get(), 2) + ")");
            session.redo();
            check (session.sound (*bass) == "sub", "redo sets the new sound again");
            session.setProgram (*session.instrumentOf (*bass), bank.indexOf ("wobble"));
            check (session.sound (*bass) == "wobble", "the preset arrows change the sound too");
            session.undo();
            check (session.sound (*bass) == "sub", "and that can be undone");

            // 이름을 따로 짓지 않은 트랙은 이름도 소리를 따라가고, 지은 이름은 그대로다
            const auto nameOf = [&bank] (const char* id) { return bank.find (id)->name; };
            auto* region = session.createClip (*bass, 0.0, 4.0);
            check (bass->getName() == nameOf ("sub") && region != nullptr, "a track that was never named takes the new sound's name (" + bass->getName() + ")");
            region->setName (bass->getName());
            session.setSound (*bass, "acid");
            check (bass->getName() == nameOf ("acid") && region->getName() == nameOf ("acid"), "and so does its region");
            session.undo();
            check (bass->getName() == nameOf ("sub") && region->getName() == nameOf ("sub"), "undo brings the names back too");
            session.setTrackName (*bass, "My bass");
            session.setSound (*bass, "acid");
            check (bass->getName() == "My bass" && session.sound (*bass) == "acid", "a name given by hand stays");
            session.setSound (*bass, "sub");
            session.deleteClip (*region);

            juce::StringArray names;
            for (const auto& target : session.automationTargets (*bass))
                names.add (target.name);
            const auto* sub = bank.find ("sub");
            check (names.contains (sub->macros[0].name) && (int) sub->macros.size() < Patch::maxMacros ? ! names.contains (juce::String::fromUTF8 ("손잡이 8")) : names.contains (sub->macros[0].name),
                   "automation lists the sound's own knobs: " + names.joinIntoString (", "));
        }
        auto* old = session.addInstrumentTrack (InstrumentPreset::keys);
        check (old != nullptr && session.sound (*old).isEmpty() && session.setSound (*old, "supersaw") && session.sound (*old) == "supersaw", "a track with another instrument takes the sound");
        session.undo();
        check (session.sound (*old).isEmpty() && session.synthOf (*old) != nullptr, "undo gives the old instrument back");
        session.redo();
        check (session.sound (*old) == "supersaw", "redo brings the chosen sound, not the default one (" + session.sound (*old) + ")");
        session.save();
        const auto file = session.currentFile();
        Session other (freshFolder ("sounds2"), false);
        juce::StringArray after;
        if (other.open (file))
            for (auto* track : other.tracks())
                after.add (other.sound (*track));
        check (after.joinIntoString (",") == "grand,sub,supersaw", "a reopened project has its sounds (" + after.joinIntoString (",") + ")");
    }

    //==============================================================================
    // 6. 표준 MIDI 파일: 악기 번호 · 드럼 채널 · 음량 · 팬
    {
        juce::MidiFile f;
        f.setTicksPerQuarterNote (480);
        const auto track = [&f] (const char* name, int channel, int program, int note, int volume, int pan)
        {
            juce::MidiMessageSequence s;
            s.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0);
            if (program >= 0)
                s.addEvent (juce::MidiMessage::programChange (channel, program), 0);
            if (volume >= 0)
                s.addEvent (juce::MidiMessage::controllerEvent (channel, 7, volume), 0);
            if (pan >= 0)
                s.addEvent (juce::MidiMessage::controllerEvent (channel, 10, pan), 0);
            for (int i = 0; i < 8; ++i)
            {
                s.addEvent (juce::MidiMessage::noteOn (channel, note, (juce::uint8) 100), i * 480);
                s.addEvent (juce::MidiMessage::noteOff (channel, note), i * 480 + 240);
            }
            f.addTrack (s);
        };
        track ("Lead line", 1, 73, 76, 100, 64);
        track ("Low", 2, 33, 36, 50, 0);
        track ("Rhythm", 10, 25, 38, -1, -1);
        track ("Strings", 3, -1, 60, -1, 127);
        juce::MemoryOutputStream bytes;
        f.writeTo (bytes);
        juce::MemoryInputStream in (bytes.getData(), bytes.getDataSize(), false);
        Session session (freshFolder ("sounds-midi"), false);
        session.newProject (Session::ProjectTemplate::empty);
        const auto before = session.tracks().size();
        const auto made = session.importMidi (in, "song.mid");
        juce::StringArray found;
        for (int i = before; i < session.tracks().size(); ++i)
        {
            auto* t = session.tracks()[i];
            found.add (session.drumKit (*t).isNotEmpty() ? "drums:" + session.drumKit (*t) : session.sound (*t));
        }
        check (made == 4 && found.joinIntoString (",") == "flute,finger,drums:tr808,strings", "a MIDI file opens with the right instruments (" + found.joinIntoString (",") + ")");
        if (made == 4)
        {
            auto* low = session.tracks()[before + 1];
            auto* strings = session.tracks()[before + 3];
            check (std::abs (session.volumeDb (*low) + 12.0f) < 0.6f && session.pan (*low) < -0.95f && session.pan (*strings) > 0.95f,
                   "the file's channel volume and pan set the mixer (" + juce::String (session.volumeDb (*low), 1) + " dB)");
        }
    }
}

/** 조각 업데이트: 새 APK 를 설치된 APK + 바뀐 부분으로 똑같이 만드는지. PD_SELFTEST_ONLY=delta
    PD_DELTA_NEW · PD_DELTA_OLD · PD_DELTA_JSON · PD_DELTA_FILE 을 주면 tools/apk_delta.py 가 만든 진짜 파일로도 본다. */
inline void selfTestApkDelta (Checker& check)
{
    using namespace updater;
    const auto folder = freshFolder ("delta");
    juce::Random dice (7);
    const auto noise = [&dice] (int n)
    {
        juce::MemoryBlock b ((size_t) n);
        for (int i = 0; i < n; ++i)
            b[(size_t) i] = (char) dice.nextInt (256);
        return b;
    };
    const auto sound = noise (300000), model = noise (200000), codeOld = noise (90000), codeNew = noise (95000);
    const auto zip = [&folder] (const juce::String& name, std::vector<std::pair<juce::String, const juce::MemoryBlock*>> files)
    {
        juce::ZipFile::Builder z;
        for (const auto& [path, data] : files)
            z.addEntry (new juce::MemoryInputStream (*data, false), 0, path, juce::Time (2026, 0, 1, 0, 0));
        const auto f = folder.getChildFile (name);
        juce::FileOutputStream out (f);
        z.writeToStream (out, nullptr);
        return f;
    };
    const auto before = zip ("old.apk", { { "lib/a.so", &codeOld }, { "assets/sounds/x.psnd", &sound }, { "assets/model.bin", &model } });
    const auto after = zip ("new.apk", { { "assets/model.bin", &model }, { "assets/new.txt", &codeOld }, { "assets/sounds/x.psnd", &sound }, { "lib/a.so", &codeNew } });
    juce::MemoryBlock whole;
    after.loadFileAsData (whole);

    // CI 의 apk_delta.py 가 하는 일을 그대로
    Delta d;
    d.url = "https://example.com/x.delta";
    const auto find = [&whole] (const juce::MemoryBlock& part) -> juce::int64
    {
        for (size_t i = 0; i + part.getSize() <= whole.getSize(); ++i)
            if (std::memcmp (static_cast<const char*> (whole.getData()) + i, part.getData(), part.getSize()) == 0)
                return (juce::int64) i;
        return -1;
    };
    const auto crc = [] (const juce::MemoryBlock& b)
    {
        juce::uint32 c = 0xffffffffu;
        for (size_t i = 0; i < b.getSize(); ++i)
        {
            c ^= (juce::uint8) b[i];
            for (int k = 0; k < 8; ++k)
                c = (c >> 1) ^ ((c & 1) != 0 ? 0xedb88320u : 0u);
        }
        return ~c;
    };
    d.parts.push_back ({ find (model), (juce::int64) model.getSize(), crc (model) });
    d.parts.push_back ({ find (sound), (juce::int64) sound.getSize(), crc (sound) });
    juce::MemoryOutputStream packed;
    {
        juce::GZIPCompressorOutputStream g (packed, 9, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        juce::int64 at = 0;
        for (const auto& p : d.parts)
        {
            g.write (static_cast<const char*> (whole.getData()) + at, (size_t) (p.at - at));
            at = p.at + p.size;
        }
        g.write (static_cast<const char*> (whole.getData()) + at, whole.getSize() - (size_t) at);
    }
    d.size = (juce::int64) packed.getDataSize();

    const auto where = locateParts (d, before);
    check (d.isValid ((juce::int64) whole.getSize()) && where.size() == 2, "the unchanged files are found in the installed app");
    const auto made = folder.getChildFile ("made.apk");
    juce::String error;
    float last = 0.0f;
    {
        juce::MemoryInputStream in (packed.getData(), packed.getDataSize(), false);
        const auto ok = assemble (d, where, before, in, made, (juce::int64) whole.getSize(), [&last] (float p) { last = p; }, {}, error);
        juce::MemoryBlock result;
        made.loadFileAsData (result);
        check (ok && result == whole && sha256Of (made) == juce::SHA256 (whole).toHexString() && last > 0.99f,
               "the new version is put together from the installed app and the changed parts only (" + juce::String (packed.getDataSize() / 1000) + " of " + juce::String (whole.getSize() / 1000) + " kB) " + error);
    }
    check (locateParts (d, zip ("other.apk", { { "assets/model.bin", &model } })).empty() && locateParts (d, folder.getChildFile ("none.apk")).empty(),
           "without one of the parts the whole file is downloaded instead");
    {
        juce::MemoryInputStream in (packed.getData(), packed.getDataSize() / 2, false);
        check (! assemble (d, where, before, in, made, (juce::int64) whole.getSize(), {}, {}, error) && error.isNotEmpty(), "a cut download is noticed: " + error);
    }
    auto bad = d;
    std::swap (bad.parts[0], bad.parts[1]);
    check (! bad.isValid ((juce::int64) whole.getSize()) && ! d.isValid (1000), "a wrong description is refused");

    const auto env = [] (const char* n) { return juce::SystemStats::getEnvironmentVariable (n, {}); };
    if (env ("PD_DELTA_NEW").isNotEmpty())
    {
        const juce::File fresh (env ("PD_DELTA_NEW")), old (env ("PD_DELTA_OLD"));
        const auto v = juce::JSON::parse (juce::File (env ("PD_DELTA_JSON")));
        Delta real;
        real.url = "https://example.com";
        real.size = (juce::int64) v["delta"]["size"];
        if (const auto* parts = v["delta"]["parts"].getArray())
            for (const auto& p : *parts)
                real.parts.push_back ({ (juce::int64) p[0], (juce::int64) p[1], (juce::uint32) (juce::int64) p[2] });
        juce::FileInputStream in ((juce::File (env ("PD_DELTA_FILE"))));
        const auto t0 = juce::Time::getMillisecondCounter();
        const auto ok = assemble (real, locateParts (real, old), old, in, made, fresh.getSize(), {}, {}, error);
        check (ok && sha256Of (made) == v["sha256"].toString() && made.hasIdenticalContentTo (fresh),
               "a real APK is rebuilt exactly in " + juce::String (juce::Time::getMillisecondCounter() - t0) + " ms " + error);
    }
    folder.deleteRecursively();
}

} // namespace pd::test
