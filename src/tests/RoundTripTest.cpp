#include "RoundTripTest.h"
#include "AiCaller.h"
#include "BusySong.h"
#include "../engine/TrackSets.h"
#include "../ui/SoundMenu.h"
#if JUCE_MODAL_LOOPS_PERMITTED
 #include <tracktion_engine/testing/tracktion_EnginePlayer.h>
#endif

namespace pd
{

namespace
{
    te::AudioTrack& track (Session& s, int i) { return *s.tracks()[i]; }
    te::MidiClip& midi (Session& s, int i) { return *dynamic_cast<te::MidiClip*> (track (s, i).getClips().getFirst()); }
    te::Plugin& effect (Session& s, int i) { return *s.effectsOf (track (s, i)).getLast(); }

    /** 플러그인의 상태를 읽을 수 있는 글로 (숫자는 다섯 자리까지: 손잡이를 거치면 끝자리가 흔들린다). 모르는 꼴이면 짧은 꼬리표로 */
    juce::String readable (const juce::String& state)
    {
        juce::MemoryBlock data;
        if (data.fromBase64Encoding (state))
            if (auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), (int) data.getSize()))
            {
                const std::function<void (juce::XmlElement&)> round = [&] (juce::XmlElement& e)
                {
                    for (int i = 0; i < e.getNumAttributes(); ++i)
                        if (const auto text = e.getAttributeValue (i); text.isNotEmpty() && text.containsOnly ("0123456789.-+eE") && text.containsAnyOf ("."))
                            e.setAttribute (e.getAttributeName (i), juce::String::toDecimalStringWithSignificantFigures (text.getDoubleValue(), 5));
                    for (auto* child : e.getChildIterator())
                        round (*child);
                };
                round (*xml);
                return xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()).replaceCharacters ("\r\n", "  ");
            }
        return state.substring (0, 40) + "#" + juce::String::toHexString (state.hashCode());
    }

    /** 곡의 상태를 줄마다: 트리와, 트리에 다 적히지 않는 것(플러그인의 손잡이 값, 트랙이 실제로 나가는 곳) */
    juce::StringArray linesOf (Session& s)
    {
        s.edit().flushState();
        juce::StringArray lines;
        const std::function<void (const juce::ValueTree&, int)> write = [&] (const juce::ValueTree& v, int depth)
        {
            if (v.hasType (te::IDs::MODIFIERASSIGNMENTS) && v.getNumChildren() == 0)
                return; // 빈 칸은 열 때 생긴다
            juce::StringArray properties;
            for (int i = 0; i < v.getNumProperties(); ++i)
            {
                const auto name = v.getPropertyName (i);
                auto value = v[name].toString();
                if (const auto curve = v.getChildWithProperty (te::IDs::paramID, name.toString()); curve.hasType (te::IDs::AUTOMATIONCURVE) && curve.getNumChildren() > 0)
                    continue; // 자동화가 쥐고 있는 값은 재생 위치를 따라 저절로 적힌다
                if (name == te::IDs::state)
                    value = readable (value);
                const auto off = value == "0" && (name == te::IDs::mute || name == te::IDs::solo || name == te::IDs::playSlotClips);
                const auto on = value == "1" && (name == te::IDs::enabled || name == te::IDs::remapOnTempoChange);
                if (off || on || name == te::IDs::lastSignificantChange || name == te::IDs::projectID // 처음 값은 적히기도 하고 안 적히기도 한다
                    || name == te::IDs::parameters   // 자동화가 지금 쥐고 있는 손잡이의 원래 값: 재생 위치에 따라 적히거나 안 적힌다
                    || name.toString() == "pdSound") // 되돌리기에 쓰는 사본 (state 와 같다)
                    continue;
                if (const auto* block = v[name].getBinaryData())
                    properties.add (name.toString() + "=" + juce::String::toHexString ((int) block->toBase64Encoding().hashCode()));
                else
                    properties.add (name.toString() + "=" + value);
            }
            properties.sort (false);
            const auto indent = juce::String::repeatedString (" ", depth);
            if (v.hasType (te::IDs::TRACK))
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForState (s.edit(), v)))
                    lines.add (indent + "track " + t->itemID.toString() + " goes to " + (t->getOutput().getDestinationTrack() != nullptr ? t->getOutput().getDestinationTrack()->itemID.toString() : juce::String ("the master")));
            if (v.hasType (te::IDs::PLUGIN))
                if (auto p = te::findPluginForState (s.edit(), v))
                    if (dynamic_cast<te::ExternalPlugin*> (p.get()) != nullptr)
                        for (auto* param : p->getAutomatableParameters())
                            lines.add (indent + "knob " + p->itemID.toString() + " " + p->getName() + " " + param->getParameterName() + " = " + juce::String (param->getCurrentNormalisedValue(), 4));
            lines.add (indent + v.getType().toString() + " " + properties.joinIntoString (" "));
            for (const auto& c : v)
                write (c, depth + 1);
        };
        write (s.edit().state, 0);
        return lines;
    }

    /** 다른 줄 (앞에서 셋까지, 다른 자리부터) */
    juce::String difference (const juce::StringArray& a, const juce::StringArray& b)
    {
        juce::String text;
        int shown = 0;
        int i = 0, j = 0;
        while ((i < a.size() || j < b.size()) && shown < 3)
        {
            if (i < a.size() && j < b.size() && a[i] == b[j])
            {
                ++i;
                ++j;
                continue;
            }
            const auto later = i < a.size() ? b.indexOf (a[i], false, j) : b.size();  // a 의 줄이 b 의 뒤에 있으면 b 에 늘어난 줄
            const auto sooner = j < b.size() ? a.indexOf (b[j], false, i) : a.size();
            if (j < b.size() && later > j && (sooner < 0 || later - j <= sooner - i))
                text << "\n      + " << b[j++].trim().substring (0, 200);
            else if (i < a.size() && (sooner > i || j >= b.size()))
                text << "\n      - " << a[i++].trim().substring (0, 200);
            else
            {
                const auto x = a[i++].trim(), y = b[j++].trim();
                int at = 0;
                while (at < juce::jmin (x.length(), y.length()) && x[at] == y[at])
                    ++at;
                at = juce::jmax (0, at - 40);
                text << "\n      - " << x.substring (0, 60) << " …" << at << "/" << x.length() << "… " << x.substring (at, at + 120).quoted() << "\n      + " << y.substring (0, 60) << " …" << at << "/" << y.length() << "… " << y.substring (at, at + 120).quoted();
            }
            ++shown;
        }
        return text;
    }

    /** 화면에서 손잡이를 잡고 돌리고 놓는 것처럼 */
    void turn (Session& s, std::vector<te::AutomatableParameter::Ptr> knobs, float to)
    {
        for (auto& k : knobs)
            s.beginParamGesture (k.get());
        for (const auto part : { 0.3f, 0.7f, 1.0f })
            for (auto& k : knobs)
                k->setNormalisedParameter (to * part, juce::sendNotificationSync);
        for (auto& k : knobs)
            s.endParamGesture (k.get());
    }

    /** 일을 마친 뒤에 곡의 트리에 적힌 것 (되돌리기가 어긋났을 때 무엇이 끼어들었는지 보려고) */
    struct Watcher : juce::ValueTree::Listener
    {
        explicit Watcher (Session& s) : session (s), tree (s.edit().state) { tree.addListener (this); }
        ~Watcher() override { tree.removeListener (this); }
        void note (const juce::String& text) { log.add (juce::String (session.undoManager().getUndoDescriptions().size()) + "/" + juce::String (session.undoManager().getNumActionsInCurrentTransaction()) + " " + text); }
        void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& id) override { note (v.getType().toString() + "." + id.toString() + "=" + v[id].toString().substring (0, 40)); }
        void valueTreeChildAdded (juce::ValueTree& p, juce::ValueTree& c) override { note (p.getType().toString() + "+" + c.getType().toString()); }
        void valueTreeChildRemoved (juce::ValueTree& p, juce::ValueTree& c, int) override { note (p.getType().toString() + "-" + c.getType().toString()); }
        void valueTreeChildOrderChanged (juce::ValueTree& p, int from, int to) override { note (p.getType().toString() + ": " + p.getChild (to).getType().toString() + " " + p.getChild (to)["name"].toString() + " " + juce::String (from) + "->" + juce::String (to)); }
        Session& session;
        juce::ValueTree tree;
        juce::StringArray log;
    };

    struct Deed
    {
        const char* name;
        std::function<void (Session&)> act;
    };

    te::AudioClipBase& tape (Session& s, int i) { return *dynamic_cast<te::AudioClipBase*> (track (s, 8).getClips()[i]); }
    void learn (Session& s, te::AutomatableParameter& param, int controller)
    {
        s.setMidiLearn (true);
        param.setNormalisedParameter (param.getCurrentNormalisedValue() > 0.5f ? 0.4f : 0.6f, juce::sendNotificationSync);
        s.handleControllerMessage (juce::MidiMessage::controllerEvent (1, controller, 64));
        s.handleControllerMessage (juce::MidiMessage::controllerEvent (1, controller, 70));
        s.setMidiLearn (false);
    }
    juce::String wayOfSinging (int n)
    {
        for (const auto& v : voiceItems())
            if (v.id.startsWith ("voice:#") && --n < 0)
                return v.id;
        return {};
    }

    /** 곡에 더 얹는다: 녹음 둘(하나는 박자를 휘었다) · 오토메이션 · 마커 · 코드 · 빠르기 변화 · 루프 칸 · 이어 둔 컨트롤러 */
    void dress (Session& s, const juce::File& folder)
    {
        const auto wav = folder.getChildFile ("tone.wav");
        test::writeSineWav (wav, 2.0, 446.0);
        auto* t = s.addAudioTrack ("Tape"); // 8
        for (const auto at : { 0.0, 5.0 })
        {
            juce::FileInputStream in (wav);
            s.importAudio (in, "Tone.wav", at, t);
        }
        s.setClipFlex (tape (s, 1), true);
        s.addFlexMarker (tape (s, 1), 0.7);
        if (auto* clip = s.createClip (track (s, 1), 8.0, 4.0))
            clip->getSequence().addNote (64, te::BeatPosition::fromBeats (1.0), te::BeatDuration::fromBeats (1.0), 90, 0, nullptr);
        s.addEffectPlugin (track (s, 1), describe (*findBuiltIn ("pulse-eq")));
        for (const auto& [beat, value] : { std::pair { 0.0, 0.7f }, { 3.0, 0.5f }, { 6.0, 0.8f } })
            s.addAutomationPoint (track (s, 1), Session::AutoParam::volume, beat, value);
        s.addMarker (0.0, "Intro");
        s.addMarker (6.0, "Verse");
        s.setChord (0.0, { 0, chords::Quality::major, -1 });
        s.setChord (4.0, { 7, chords::Quality::major, -1 });
        s.addTempoPoint (16.0, 100.0);
        s.copyToCell (midi (s, 0), track (s, 0), 2);
        s.copyToCell (midi (s, 1), track (s, 1), 3);
        learn (s, *effect (s, 1).getAutomatableParameter (3), 20);
        juce::FileOutputStream out (folder.getChildFile ("song.mid"));
        s.exportMidi (out);
        test::pumpMessages (300);
    }

    /** AI 가 도구 하나를 부른다. {리전} 자리에는 첫 트랙의 첫 리전, {녹음} 자리에는 첫 녹음의 id 가 들어간다 */
    std::function<void (Session&)> asked (const char* tool, const char* arguments)
    {
        return [tool, arguments] (Session& s)
        {
            test::AiCaller call (s);
            const auto a = call (tool, juce::String::fromUTF8 (arguments).replace ("REGION", "R" + midi (s, 0).itemID.toString()).replace ("TAPE", "R" + tape (s, 0).itemID.toString())
                                           .replace ("EFFECT", "E" + effect (s, 0).itemID.toString()));
            if (a.failed)
                std::cout << "       AI " << tool << ": " << a.text << std::endl;
        };
    }

    std::vector<Deed> deeds (const juce::File& folder)
    {
        using Bus = Session::Bus;
        using P = Session::AutoParam;
        const auto wav = folder.getChildFile ("tone.wav"), mid = folder.getChildFile ("song.mid");
        const auto curve = [] (Session& s) { return s.volumeOrPanParam (track (s, 1), P::volume); };
        // 트랙: 0 건반 · 1 웨이브 · 2 노래 · 3 드럼 · 4 묶음 · 5 베이스(묶음) · 6 패드(묶음) · 7 유령 킥(뮤트) · 8 녹음 (dress)
        return {
            { "volume", [] (Session& s) { s.setVolumeDb (track (s, 0), -3.0f, true); } },
            { "pan", [] (Session& s) { s.setPan (track (s, 0), 0.7f, true); } },
            { "rename a track", [] (Session& s) { s.setTrackName (track (s, 0), "Other"); } },
            { "colour a track", [] (Session& s) { s.setTrackColour (track (s, 0), juce::Colours::orange); } },
            { "delete a track", [] (Session& s) { s.deleteTrack (track (s, 0)); } },
            { "delete the track another one listens to", [] (Session& s) { s.deleteTrack (track (s, 7)); } },
            { "delete a group", [] (Session& s) { s.deleteTrack (track (s, 4)); } },
            { "delete a track in a group", [] (Session& s) { s.deleteTrack (track (s, 5)); } },
            { "duplicate a track", [] (Session& s) { s.duplicateTrack (track (s, 0)); } },
            { "duplicate a group", [] (Session& s) { s.duplicateTrack (track (s, 4)); } },
            { "duplicate a ducked track", [] (Session& s) { s.duplicateTrack (track (s, 5)); } },
            { "move a track", [] (Session& s) { s.moveTrack (track (s, 0), 1); } },
            { "move a group", [] (Session& s) { s.moveTrack (track (s, 4), -1); } },
            { "add a track", [] (Session& s) { s.addBuiltInTrack ("pulse-wave"); } },
            { "add a stock sound", [] (Session& s) { s.addSoundTrack ("finger"); } },
            { "swap the instrument", [] (Session& s) { s.setBuiltInInstrument (track (s, 0), "pulse-wave"); } },
            { "swap the stock sound", [] (Session& s) { s.setSound (track (s, 0), "accordion"); } },
            { "a 4OSC preset", [] (Session& s) { s.applyPreset (track (s, 0), InstrumentPreset::lead); } },
            { "copy the channel strip", [] (Session& s) { s.copyChannelStrip (track (s, 1)); s.pasteChannelStrip (track (s, 0), true); } },
            { "track play settings", [] (Session& s) { auto p = s.trackPlayParams (track (s, 0)); p.transpose = 12; s.setTrackPlayParams (track (s, 0), p); } },

            { "add an effect", [] (Session& s) { s.addEffectPlugin (track (s, 0), describe (*findBuiltIn ("pulse-tune"))); } },
            { "add an engine effect", [] (Session& s) { s.addEffect (track (s, 0), te::ChorusPlugin::xmlTypeName); } },
            { "remove an effect", [] (Session& s) { s.removePlugin (effect (s, 0)); } },
            { "remove an effect that listens to a track", [] (Session& s) { s.removePlugin (effect (s, 5)); } },
            { "switch an effect off", [] (Session& s) { s.setPluginEnabled (effect (s, 0), false); } },
            { "a set of effects", [] (Session& s) { sets::apply (s, track (s, 0), sets::all().front()); } },
            { "turn a knob", [] (Session& s) { turn (s, { effect (s, 0).getAutomatableParameter (3) }, 0.9f); } },
            { "turn two knobs at once", [] (Session& s) { turn (s, { effect (s, 6).getAutomatableParameter (3), effect (s, 6).getAutomatableParameter (4) }, 0.9f); } },
            { "turn a knob of the instrument", [] (Session& s) { turn (s, { s.instrumentOf (track (s, 1))->getAutomatableParameter (6) }, 0.9f); } },
            { "preset of an effect", [] (Session& s) { s.setProgram (effect (s, 0), 3); } },
            { "preset of the instrument", [] (Session& s) { s.setProgram (*s.instrumentOf (track (s, 1)), 5); } },
            { "drum kit", [] (Session& s) { s.setDrumKit (track (s, 3), "house"); } },
            { "stop listening to a track", [] (Session& s) { s.setSidechainSource (effect (s, 5), nullptr); } },
            { "listen to another track", [] (Session& s) { s.setSidechainSource (effect (s, 5), &track (s, 3)); } },
            { "start listening to a track", [] (Session& s) { s.setSidechainSource (effect (s, 7), &track (s, 3)); } },

            { "send", [] (Session& s) { s.setBusSend (track (s, 0), Bus::reverb, 0.2f, true); } },
            { "first send of a track", [] (Session& s) { s.setBusSend (track (s, 1), Bus::reverb, 0.2f, true); } },
            { "send back to zero", [] (Session& s) { s.setBusSend (track (s, 0), Bus::reverb, 0.0f, true); } },
            { "bus return", [] (Session& s) { s.setBusReturnDb (Bus::reverb, -12.0f, true); } },
            { "new bus", [] (Session& s) { s.createBus ("Slap"); } },
            { "delete a bus", [] (Session& s) { s.deleteBus (Bus::reverb); } },
            { "rename a bus", [] (Session& s) { s.setBusName (Bus::reverb, "Hall"); } },

            { "group", [] (Session& s) { s.createStack ({ &track (s, 0), &track (s, 1) }, "Front"); } },
            { "into a group", [] (Session& s) { s.addToStack (track (s, 0), track (s, 4)); } },
            { "out of a group", [] (Session& s) { s.removeFromStack (track (s, 5)); } },
            { "ungroup", [] (Session& s) { s.dissolveStack (track (s, 4)); } },

            { "new region", [] (Session& s) { s.createClip (track (s, 0), 8.0, 4.0); } },
            { "delete a region", [] (Session& s) { s.deleteClip (midi (s, 0)); } },
            { "move a region", [] (Session& s) { s.moveClip (midi (s, 0), 4.0, nullptr); } },
            { "move a region to another track", [] (Session& s) { s.moveClip (midi (s, 0), 4.0, &track (s, 1)); } },
            { "resize a region", [] (Session& s) { s.resizeClip (midi (s, 0), 4.0); } },
            { "trim the start of a region", [] (Session& s) { s.trimClipStart (midi (s, 0), 2.0); } },
            { "split a region", [] (Session& s) { s.splitClip (midi (s, 0), 4.0); } },
            { "duplicate a region", [] (Session& s) { s.duplicateClip (static_cast<te::Clip&> (midi (s, 0))); } },
            { "repeat a region", [] (Session& s) { s.repeatClip (midi (s, 0), 3); } },
            { "copy and paste a region", [] (Session& s) { s.copyClips ({ &midi (s, 0) }); s.pasteClips (track (s, 1), 8.0); } },
            { "mute a region", [] (Session& s) { s.setClipMuted (midi (s, 0), true); } },
            { "rename a region", [] (Session& s) { s.setClipName (midi (s, 0), "Verse"); } },
            { "colour a region", [] (Session& s) { s.setClipColour (midi (s, 0), juce::Colours::orange); } },
            { "region play settings", [] (Session& s) { auto p = s.clipPlayParams (midi (s, 0)); p.transpose = 5; p.quantize = 2; s.setClipPlayParams (midi (s, 0), p); } },
            { "separate by pitch", [] (Session& s) { s.separateByPitch (midi (s, 0)); } },
            { "bounce a region", [] (Session& s) { s.bounceInPlace (midi (s, 0)); } },
            { "bounce a region in a group", [] (Session& s) { s.bounceInPlace (midi (s, 5)); } },
            // 오래 걸리는 일: 그사이 엔진이 되돌리기 단위를 새로 끊으면, 뒤이어 리전을 차례대로 놓는 것이 따로 남는다
            { "a slow bounce", [] (Session& s) { juce::Thread::sleep (450); s.bounceInPlace (midi (s, 5)); } },

            { "first automation point", [] (Session& s) { s.addAutomationPoint (track (s, 0), P::volume, 4.0, 0.2f); } },
            { "automate an effect", [] (Session& s) { s.addAutomationPointFor (effect (s, 0).getAutomatableParameter (2).get(), 4.0, 0.2f); } },
            { "automate a send", [] (Session& s) { s.addAutomationPointFor (s.busSendParam (track (s, 0), Bus::reverb), 4.0, 0.2f); } },

            { "tempo", [] (Session& s) { s.undoManager().beginNewTransaction ("Tempo"); s.setBpm (97.0); } }, // 되돌리기 단계는 화면이 연다
            { "tempo change", [] (Session& s) { s.addTempoPoint (4.0, 90.0); } },
            { "time signature", [] (Session& s) { s.setTimeSignature (3, 4); } },
            { "time signature change", [] (Session& s) { s.addTimeSignature (4.0, 3, 4); } },
            { "key", [] (Session& s) { s.setKey (9, true); } },
            { "marker", [] (Session& s) { s.addMarker (4.0, "Chorus"); } },
            { "chord", [] (Session& s) { s.setChord (0.0, { 9, chords::Quality::minor, -1 }); } },
            { "chords for four bars", [] (Session& s) { s.addChordsPerBar (0.0, { { 9, chords::Quality::minor, -1 }, { 5, chords::Quality::major, -1 } }); } },
            { "band player", [] (Session& s) { s.createSessionPlayer (track (s, 3), {}); } },

            { "region into a loop cell", [] (Session& s) { s.copyToCell (midi (s, 0), track (s, 0), 0); } },
            { "new loop in a cell", [] (Session& s) { s.createCellLoop (track (s, 1), 1, 4.0); } },
            { "new scene", [] (Session& s) { s.insertScene (0); } },
            { "delete a scene", [] (Session& s) { s.deleteScene (2); } },
            { "duplicate a scene", [] (Session& s) { s.duplicateScene (2); } },
            { "move a scene", [] (Session& s) { s.moveScene (2, 3); } },
            { "delete a loop", [] (Session& s) { s.deleteCell (track (s, 0), 2); } },
            { "length of a loop", [] (Session& s) { s.setCellLength (*s.cellClip (track (s, 0), 2), 4.0); } },
            { "copy a loop to another cell", [] (Session& s) { s.copyCellToCell (*s.cellClip (track (s, 0), 2), track (s, 0), 4); } },
            { "copy a loop to the arrangement", [] (Session& s) { s.copyCellToArrangement (track (s, 0), 2, 12.0); } },
            { "what a tap on a loop does", [] (Session& s) { s.setCellTrigger (*s.cellClip (track (s, 0), 2), Session::CellTrigger::oneShot); } },

            // 소리를 고르면 악기가 바뀌고 그 킷 · 부르는 법까지 정해진다: 한 번에
            { "a drum kit instead of another instrument", [] (Session& s) { applySound (s, track (s, 0), "kit:trap"); } },
            { "a singer instead of another instrument", [] (Session& s) { applySound (s, track (s, 0), wayOfSinging (1)); } },
            { "another way of singing", [] (Session& s) { applySound (s, track (s, 2), wayOfSinging (2)); } },
            { "new drums with a kit", [] (Session& s) { addTrackWithSound (s, "kit:jazz", "Jazz"); } },
            { "a new singer with a way of singing", [] (Session& s) { addTrackWithSound (s, wayOfSinging (1), "Singer"); } },
            { "new audio track", [] (Session& s) { s.addAudioTrack(); } },
            { "new sampler track", [wav] (Session& s) { s.addSamplerTrack (wav); } },
            { "move an effect", [] (Session& s) { s.movePlugin (effect (s, 1), -1); } },
            { "mastering", [] (Session& s) { s.masterAssist (-14.0f); } },

            { "reverse a recording", [] (Session& s) { s.setClipReversed (tape (s, 0), true); } },
            { "normalise a recording", [] (Session& s) { s.normaliseClip (tape (s, 0)); } },
            { "pitch of a recording", [] (Session& s) { s.setClipPitch (tape (s, 0), 3.0f); } },
            { "speed of a recording", [] (Session& s) { s.setClipSpeed (tape (s, 0), 2.0); } },
            { "a recording follows the tempo", [] (Session& s) { s.setClipFollowsTempo (tape (s, 0), true); } },
            { "fades", [] (Session& s) { s.setClipFades (tape (s, 0), 0.5, 0.5, true); } },
            { "tune a recording", [] (Session& s) { s.correctPitch (tape (s, 0)); } },
            { "split a recording", [] (Session& s) { s.splitClip (tape (s, 0), 1.0); } },
            { "trim a recording", [] (Session& s) { s.trimClipStart (tape (s, 0), 0.5); } },
            { "delete a recording", [] (Session& s) { s.deleteClip (tape (s, 0)); } },
            { "join two recordings", [] (Session& s) { s.joinClips ({ &tape (s, 0), &tape (s, 1) }); } },
            { "join two regions", [] (Session& s) { s.joinClips ({ track (s, 1).getClips()[0], track (s, 1).getClips()[1] }); } },
            { "remove gaps", [] (Session& s) { s.removeGaps (track (s, 8)); } },
            { "bounce a recording", [] (Session& s) { s.bounceInPlace (tape (s, 0)); } },
            { "a recording into a loop cell", [] (Session& s) { s.copyToCell (tape (s, 0), track (s, 8), 0); } },
            { "bend time", [] (Session& s) { s.setClipFlex (tape (s, 0), true); } },
            { "stop bending time", [] (Session& s) { s.setClipFlex (tape (s, 1), false); } },
            { "new time marker", [] (Session& s) { s.addFlexMarker (tape (s, 1), 1.2); } },
            { "move a time marker", [] (Session& s) { s.moveFlexMarker (tape (s, 1), 1, 1.0); } },
            { "delete a time marker", [] (Session& s) { s.removeFlexMarker (tape (s, 1), 1); } },
            { "delete all time markers", [] (Session& s) { s.resetFlex (tape (s, 1)); } },
            { "add a sample", [wav] (Session& s) { s.addSample (wav, 8.0, 120.0, true); } },
            { "import a recording", [wav] (Session& s) { juce::FileInputStream in (wav); s.importAudio (in, "New.wav", 8.0); } },
            { "import a MIDI file", [mid] (Session& s) { juce::FileInputStream in (mid); s.importMidi (in, "song.mid", 8.0); } },

            { "move an automation point", [] (Session& s) { s.moveAutomationPoint (track (s, 1), P::volume, 1, 4.0, 0.2f, true); } },
            { "delete an automation point", [] (Session& s) { s.removeAutomationPoint (track (s, 1), P::volume, 1); } },
            { "clear automation", [] (Session& s) { s.clearAutomation (track (s, 1), P::volume); } },
            { "bend automation", [curve] (Session& s) { s.setAutomationCurveFor (curve (s), 1, 0.5f, true); } },
            { "draw automation", [curve] (Session& s) { s.writeAutomationRangeFor (curve (s), 2.0, 5.0, { { 2.0, 0.1f }, { 3.5, 0.9f }, { 5.0, 0.1f } }, true); } },
            { "move automation points", [curve] (Session& s) { s.moveAutomationPointsFor (curve (s), { 1, 2 }, 0.5, 0.1f, true); } },
            { "delete automation points", [curve] (Session& s) { s.removeAutomationPointsFor (curve (s), { 0, 2 }); } },
            { "automation in steps", [curve] (Session& s) { s.makeAutomationSteppedFor (curve (s), 0.0, 8.0); } },

            { "move a marker", [] (Session& s) { s.moveMarker (1, 7.0); } },
            { "rename a marker", [] (Session& s) { s.renameMarker (1, "Bridge"); } },
            { "delete a marker", [] (Session& s) { s.removeMarker (0); } },
            { "move a tempo change", [] (Session& s) { s.setTempoPoint (1, 12.0, 90.0); } },
            { "glide between tempos", [] (Session& s) { s.setTempoRamp (0, true); } },
            { "delete a tempo change", [] (Session& s) { s.removeTempoPoint (1); } },
            { "move a chord", [] (Session& s) { s.moveChord (1, 6.0); } },
            { "delete a chord", [] (Session& s) { s.removeChord (0); } },
            { "delete all chords", [] (Session& s) { s.clearChords (0.0, 8.0); } },
            { "find chords", [] (Session& s) { s.detectChords (midi (s, 0)); } },
            { "forget a controller", [] (Session& s) { s.removeMidiMapping (0); } },
            { "forget all controllers", [] (Session& s) { s.clearMidiMappings(); } },

            { "AI: song settings", asked ("set_song", R"({"bpm": 97, "key": "D minor", "sections": ["1 A", "2 B"]})") },
            { "AI: tempo and meter later on", asked ("set_song", R"({"bpm": 80, "meter": "3/4", "at": "3"})") },
            { "AI: gliding tempo", asked ("set_song", R"({"bpm": 150, "at": "2", "gradual": true})") },
            { "AI: chords", asked ("set_chords", R"({"chords": "Dm | G7 C | Am7", "from": "2"})") },
            { "AI: find chords", asked ("set_chords", R"({"detect": "REGION"})") },
            { "AI: add tracks", asked ("add_tracks", R"({"tracks": [{"sound": "warm pad", "volume_db": -9, "pan": 30, "reverb": 40}, {"sound": "kit:house", "delay": 20}, {"sound": "audio"}]})") },
            { "AI: change tracks", asked ("change_tracks", R"({"tracks": [{"track": "1", "volume_db": -20, "pan": 50, "reverb": 5, "mute": true}, {"track": "4", "change_db": 3, "solo": true, "transpose": 2}, {"track": "master", "volume_db": -3}]})") },
            { "AI: change a sound", asked ("change_tracks", R"({"tracks": [{"track": "1", "sound": "warm pad", "name": "Pad"}]})") },
            { "AI: change a sound to another instrument", asked ("change_tracks", R"({"tracks": [{"track": "1", "sound": "wave:통통 베이스"}]})") },
            { "AI: change a drum kit", asked ("change_tracks", R"({"tracks": [{"track": "4", "sound": "kit:jazz"}]})") },
            { "AI: reorder tracks", asked ("change_tracks", R"({"tracks": [{"track": "3", "place": 1}]})") },
            { "AI: write a grid", asked ("write_notes", R"({"track": "4", "grid": "kick: x...x...x...x...\nhat: x.x.x.x.x.x.x.x.", "times": 4, "swing": 40, "humanize": 20})") },
            { "AI: write a phrase past the region", asked ("write_notes", R"({"track": "1", "phrase": "C4/1 D4 E4 F4 | G4/4 |", "from": "2", "times": 2})") },
            { "AI: write into the middle of a held note", asked ("write_notes", R"({"track": "1", "notes": "1:2.5 C5 1 90\n1:3 E5 0.5"})") },
            { "AI: write a song line", asked ("write_notes", R"({"track": "3", "phrase": "A4/1 B4 C5 A4", "lyrics": "안녕하세"})") },
            { "AI: tidy notes", asked ("edit_notes", R"({"track": "1", "transpose": 2, "in_key": true, "quantize": 0.5, "velocity_change": 10, "length_scale": 0.5})") },
            { "AI: move notes away", asked ("edit_notes", R"({"track": "1", "move": 16})") },
            { "AI: legato and new words", asked ("edit_notes", R"({"track": "3", "legato": true, "lyrics": "나는 노래해"})") },
            { "AI: copy a region", asked ("edit_regions", R"({"regions": ["REGION"], "move_to": "5", "copy": true})") },
            { "AI: copy a region to another track", asked ("edit_regions", R"({"regions": ["REGION"], "to_track": "2", "move_to": "5", "copy": true, "name": "Copy"})") },
            { "AI: move and trim a region", asked ("edit_regions", R"({"regions": ["REGION"], "move_to": "3", "end": "4", "mute": true})") },
            { "AI: repeat a region", asked ("edit_regions", R"({"regions": ["REGION"], "repeat": 2})") },
            { "AI: split a region", asked ("edit_regions", R"({"regions": ["REGION"], "split_at": "1:3"})") },
            { "AI: change a recording", asked ("edit_regions", R"({"regions": ["TAPE"], "pitch": 3, "speed": 0.8, "gain_db": -3, "fade_in": 0.5, "fade_out": 0.5, "reverse": true})") },
            { "AI: insert bars", asked ("arrange_bars", R"({"action": "insert", "at": "2", "bars": 2})") },
            { "AI: copy bars", asked ("arrange_bars", R"({"action": "copy", "from": "1", "to": "2", "at": "3", "times": 2})") },
            { "AI: copy bars in between", asked ("arrange_bars", R"({"action": "copy", "from": "1", "to": "2", "at": "2", "push": true})") },
            { "AI: cut bars out", asked ("remove", R"({"bars": true, "from": "2", "to": "3"})") },
            { "AI: cut the first bar out", asked ("remove", R"({"bars": true, "from": "1", "to": "2"})") },
            { "AI: a band part", asked ("add_band_part", R"({"part": "drums", "style": "House", "from": "1", "to": "5"})") },
            { "AI: a band part over notes", asked ("add_band_part", R"({"part": "keys", "track": "1", "from": "2", "to": "4"})") },
            { "AI: add effects", asked ("add_effects", R"({"track": "1", "effects": [{"effect": "pulse-comp", "knobs": {"threshold": -30}}, {"effect": "pulse-delay"}], "place": 1})") },
            { "AI: a ready-made chain", asked ("add_effects", R"({"track": "3", "chain": "리드"})") },
            { "AI: turn knobs", asked ("set_device", R"({"track": "6", "device": "pulse-comp", "knobs": {"threshold": -40, "mix": "50%"}, "sidechain": "4"})") },
            { "AI: switch an effect off", asked ("set_device", R"({"track": "1", "device": "EFFECT", "on": false})") },
            { "AI: draw volume", asked ("automate", R"({"track": "1", "control": "volume", "points": ["1:1 -40", "2:1 0"]})") },
            { "AI: draw a send that isn't there yet", asked ("automate", R"({"track": "3", "control": "delay", "points": ["1:1 0", "2:1 60"]})") },
            { "AI: draw a knob", asked ("automate", R"({"track": "6", "device": "pulse-comp", "control": "threshold", "points": ["1:1 -10", "2:1 -40"], "shape": "step"})") },
            { "AI: clear a movement", asked ("automate", R"({"track": "2", "control": "volume", "clear": true})") },
            { "AI: remove several things", asked ("remove", R"({"tracks": ["2", "5"], "effects": ["EFFECT"], "chords": true, "from": "1", "to": "3"})") },
            { "AI: remove notes", asked ("remove", R"({"notes_of": "4", "pitches": "kick, C#2-D2", "from": "1", "to": "2"})") },
            { "AI: master", asked ("master", R"({"loudness": -10})") },
        };
    }
} // namespace

void selfTestUndoExact (test::Checker& check)
{
    const auto folder = test::freshFolder ("undo-exact");
    juce::StringArray notUndone, notRedone, nothing, inSteps;
    int tried = 0, waited = 0;
    const auto only = juce::SystemStats::getEnvironmentVariable ("PD_DEED", {});
    {
        Session session (folder, false);
        { const test::BusySong song (session); }
        dress (session, folder);
        session.save();
        const auto file = session.currentFile();
        session.open (file); // 막 만든 곡보다 열어 둔 곡에서: 엔진이 그때그때 만들던 것들이 이미 자리를 잡고 있다
        test::pumpMessages (100);
        double rate = 44100.0;
        const auto sound = test::renderToBuffer (session, rate, true);
        auto list = deeds (folder);
        if (only.isNotEmpty())
            for (int i = juce::SystemStats::getEnvironmentVariable ("PD_REPEAT", "1").getIntValue(); --i > 0;)
            {
                const auto more = deeds (folder);
                list.insert (list.end(), more.begin(), more.end());
            }
        for (const auto& deed : list)
        {
            if (only.isNotEmpty() && ! juce::String (deed.name).contains (only))
                continue;
            session.setTrackName (track (session, 2), "Voice " + juce::String (++tried)); // 앞서 한 일: 되돌릴 때 딸려 가면 안 된다
            test::pumpMessages (30);
            session.undoManager().beginNewTransaction(); // 엔진은 바뀐 뒤 350ms 가 지나면 이름 없는 단계를 연다: 사람은 늘 그 뒤에 다음 일을 한다
            const auto stepsBefore = session.undoManager().getUndoDescriptions().size();
            const auto before = linesOf (session);
            // 곡에서 빠진 플러그인을 엔진은 1초 안에 지운다 (PluginCache). 사람은 바뀐 것을 들어 보고 나서 되돌리거나 다시 하므로 지워진 뒤에 한다:
            // 그때는 곡에 적힌 것만으로 다시 살아나야 한다
            const auto pluginsNow = [&session] { return te::getAllPlugins (session.edit(), true).size(); };
            const auto letGo = [&] (int had)
            {
                if (pluginsNow() >= had)
                    return;
                test::pumpMessages (1200);
                ++waited;
            };
            const auto pluginsBefore = pluginsNow();
            {
                std::unique_ptr<Watcher> during; // PD_SHOW=이름: 일을 하는 동안 곡에 적히는 것도 본다
                if (juce::SystemStats::getEnvironmentVariable ("PD_SHOW", {}) == deed.name)
                    during = std::make_unique<Watcher> (session);
                deed.act (session);
                if (during != nullptr)
                    check.note (juce::String (deed.name) + " writes: " + during->log.joinIntoString ("; ").substring (0, 6000));
            }
            Watcher watcher (session);
            const auto steps = session.undoManager().getUndoDescriptions();
            if (steps.size() > stepsBefore + 1) // 막 돌린 손잡이는 조금 뒤에 적히므로 아직 없을 수 있다
                inSteps.add (juce::String (deed.name) + ": " + steps.joinIntoString (" | ", 0, steps.size() - stepsBefore));
            test::pumpMessages (30);
            auto after = linesOf (session);
            for (auto last = juce::StringArray(); last != after;)
            {
                last = after;
                test::pumpMessages (120);
                after = linesOf (session);
            }
            if (juce::SystemStats::getEnvironmentVariable ("PD_SHOW", {}) == deed.name)
                check.note (juce::String (deed.name) + ": " + watcher.log.joinIntoString ("; ").substring (0, 4000));
            if (after == before)
            {
                nothing.add (deed.name);
                session.undo();
                continue;
            }
            letGo (pluginsBefore);
            const auto pluginsAfter = pluginsNow();
            session.undo();
            test::pumpMessages (30);
            const auto settled = [&session] (const juce::StringArray& wanted) // 노래의 악보처럼 조금 뒤에 따라오는 것도 있다
            {
                auto now = linesOf (session);
                for (int i = 0; i < 8 && now != wanted; ++i)
                {
                    test::pumpMessages (100);
                    now = linesOf (session);
                }
                return now;
            };
            const auto fromUndo = watcher.log.size();
            const auto undone = settled (before);
            const auto clean = undone == before;
            if (! clean)
                notUndone.add (juce::String (deed.name) + difference (before, undone) + "\n      steps " + steps.joinIntoString (" | ").substring (0, 200)
                               + "\n      then  " + watcher.log.joinIntoString ("; ").substring (0, 1500)
                               + "\n      now   " + session.undoManager().getUndoDescriptions().joinIntoString (" | ").substring (0, 200) + " / " + session.undoManager().getRedoDescription());
            letGo (pluginsAfter);
            const auto next = session.undoManager().getRedoDescription();
            session.redo();
            test::pumpMessages (30);
            if (const auto redone = settled (after); redone != after)
                notRedone.add (juce::String (deed.name) + difference (after, redone) + "\n      redo of '" + next + "' after " + watcher.log.joinIntoString ("; ", fromUndo).substring (0, 1500));
            session.undo();
            session.undo(); // 앞서 한 일
            test::pumpMessages (30);
            if (juce::SystemStats::getEnvironmentVariable ("PD_HEAR", {}).isNotEmpty()) // 끝의 소리가 다르면: 무엇이 바꾸었는지
                check.note (juce::String (deed.name) + " -> " + juce::String (test::apartDb (sound, test::renderToBuffer (session, rate, true)), 1) + " dB");
            if (! clean)
                session.open (file); // 다음 것은 깨끗한 곡에서
        }
        check (nothing.isEmpty(), "every deed of the undo test does something (" + juce::String (tried) + " deeds" + (nothing.isEmpty() ? juce::String() : ", nothing: " + nothing.joinIntoString (", ")) + ")");
        check (inSteps.isEmpty(), "no deed takes more than one step to undo" + (inSteps.isEmpty() ? juce::String() : ", but:\n    " + inSteps.joinIntoString ("\n    ")));
        check (notUndone.isEmpty(), "one undo brings the song back exactly" + (notUndone.isEmpty() ? juce::String() : ":\n    " + notUndone.joinIntoString ("\n    ")));
        check (notRedone.isEmpty(), "and redo does the same thing again, even after the engine let go of the plug-ins (" + juce::String (waited) + " times)" + (notRedone.isEmpty() ? juce::String() : ":\n    " + notRedone.joinIntoString ("\n    ")));
        const auto apart = test::apartDb (sound, test::renderToBuffer (session, rate, true));
        check (apart < -100.0f, "after all that undoing the song still sounds the same (off by " + juce::String (apart, 1) + " dB)");

        // 막 돌린 손잡이는 이펙트나 트랙을 지웠다 되돌려도 그대로다. 엔진은 지운 플러그인을 1초 뒤에 치우고, 되돌리면 적어 둔 상태로 새로 만든다
        for (const auto whole : { false, true })
        {
            const auto value = [&] { return effect (session, 0).getAutomatableParameter (3)->getCurrentNormalisedValue(); };
            const auto first = value();
            turn (session, { effect (session, 0).getAutomatableParameter (3) }, 0.9f);
            test::pumpMessages (30);
            if (whole)
                session.deleteTrack (track (session, 0));
            else
                session.removePlugin (effect (session, 0));
            test::pumpMessages (2500);
            session.undo();
            test::pumpMessages (100);
            const auto back = value();
            session.undo();
            test::pumpMessages (100);
            const auto before = value();
            check (std::abs (back - 0.9f) < 0.01f && std::abs (before - first) < 0.01f && first < 0.8f,
                   juce::String ("a knob turned just before its ") + (whole ? "track" : "effect") + " was deleted comes back as it was left, and one more undo turns it back ("
                       + juce::String (first, 2) + ", " + juce::String (back, 2) + ", " + juce::String (before, 2) + ")");
        }
    }
    folder.deleteRecursively();
}

void selfTestSavedSong (test::Checker& check)
{
    const auto folder = test::freshFolder ("saved-song");
    double rate = 44100.0;
    juce::AudioBuffer<float> before;
    juce::StringArray lines;
    juce::File file;
    int turned = 0;
    {
        Session session (folder, false);
        const test::BusySong song (session);
        dress (session, folder);
        session.setClipPitch (tape (session, 0), 3.0f); // 늘이고 옮긴 녹음: 열자마자 내보내도 사본을 새로 만들어 쓴다
        session.moveFlexMarker (tape (session, 1), 1, 1.0);
        // 모든 손잡이를 조금씩 돌려 둔다 (처음 값과 같아서 들키지 않는 일이 없게)
        juce::Random dice (7);
        for (auto* t : te::getAudioTracks (session.edit()))
            for (auto* p : t->pluginList.getPlugins())
                if (dynamic_cast<te::ExternalPlugin*> (p) != nullptr)
                    for (auto* param : p->getAutomatableParameters())
                    {
                        const auto was = param->getCurrentNormalisedValue();
                        param->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, was + (dice.nextFloat() - 0.5f) * 0.2f), juce::sendNotificationSync);
                        ++turned;
                    }
        session.addAutomationPoint (*song.wave, Session::AutoParam::volume, 2.0, 0.8f);
        session.addAutomationPoint (*song.wave, Session::AutoParam::volume, 6.0, 0.4f);
        session.addAutomationPointFor (session.effectsOf (*song.keys).getLast()->getAutomatableParameter (3).get(), 4.0, 0.7f);
        session.addTempoPoint (4.0, 100.0);
        test::pumpMessages (300);
        before = test::renderToBuffer (session, rate, true);
        lines = linesOf (session);
        check (session.save(), "a busy song with " + juce::String (turned) + " knobs turned is saved");
        file = session.currentFile();
    }
    {
        Session session (folder, false);
        check (session.open (file), "and opened again");
        session.setLoopRange (0.0, test::BusySong::beats);
        const auto atOnce = test::apartDb (before, test::renderToBuffer (session, rate, true));
        check (atOnce < -90.0f, "exported right after it is opened, it sounds as it did (off by " + juce::String (atOnce, 1) + " dB)");
        test::pumpMessages (300);
        // 손잡이 값은 적힐 때 끝자리가 정리되므로 소리로 견주고, 나갈 곳은 자리가 바뀌므로 "track … goes to" 줄로 견주고, 나머지는 글자 그대로
        const auto song = [] (juce::StringArray all)
        {
            for (int i = all.size(); --i >= 0;)
                if (const auto line = all[i].trimStart(); line.startsWith ("knob ") || line.startsWith ("OUTPUTDEVICES") || line.startsWith ("DEVICE "))
                    all.remove (i);
                else if (const auto at = all[i].indexOf (" state="); at >= 0)
                    all.set (i, all[i].substring (0, at));
            return all;
        };
        const auto was = song (lines), now = song (linesOf (session));
        check (was == now, "it is the same song" + (was == now ? juce::String() : difference (was, now)));
        const auto apart = test::apartDb (before, test::renderToBuffer (session, rate, true));
        check (apart < -90.0f, "and sounds the same as before it was saved (off by " + juce::String (apart, 1) + " dB)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_KEEP", {}).isEmpty())
        folder.deleteRecursively();
}

#if JUCE_MODAL_LOOPS_PERMITTED
namespace
{
    constexpr double cellSeconds = 0.2; // 소리의 크기를 이만큼씩 잰다
    using Curve = std::vector<float>;   // 칸마다의 크기, dB

    /** 처음부터 틀어서 듣는다 (소리 장치를 흉내 내어) */
    Curve listen (Session& session, double seconds)
    {
        constexpr double rate = 44100.0;
        te::test_utilities::EnginePlayer player (session.engine(), { .sampleRate = rate, .blockSize = 512, .inputChannels = 0, .outputChannels = 2, .inputNames = {}, .outputNames = {} });
        const auto run = [&] (double length)
        {
            for (double done = 0.0; done < length - 1.0e-9; done += 0.05)
            {
                player.process ((int) std::round (rate * 0.05));
                juce::MessageManager::getInstance()->runDispatchLoopUntil (2);
            }
        };
        run (1.0);
        session.seek (0.0);
        session.togglePlay();
        run (seconds);
        session.togglePlay();
        const auto out = player.getOutput();
        Curve curve;
        for (int cell = 0; cell < (int) (seconds / cellSeconds); ++cell)
        {
            double sum = 0.0;
            const auto from = (choc::buffer::FrameCount) (rate * (1.0 + cell * cellSeconds)), length = (choc::buffer::FrameCount) (rate * cellSeconds);
            for (choc::buffer::FrameCount i = from; i < from + length && i < out.getNumFrames(); ++i)
                for (int c = 0; c < 2; ++c)
                    sum += out.getSample ((choc::buffer::ChannelCount) c, i) * out.getSample ((choc::buffer::ChannelCount) c, i);
            curve.push_back (juce::Decibels::gainToDecibels ((float) std::sqrt (sum / (2.0 * length)), -100.0f));
        }
        return curve;
    }

    /** 파일로 뽑아서 같은 자리들을 잰다 */
    Curve exported (Session& session, double seconds, bool loopOnly)
    {
        double rate = 44100.0;
        const auto file = test::renderToBuffer (session, rate, loopOnly);
        Curve curve;
        for (int cell = 0; cell < (int) (seconds / cellSeconds); ++cell)
        {
            const auto from = juce::jmin (file.getNumSamples(), (int) (rate * cell * cellSeconds)), length = juce::jmin ((int) (rate * cellSeconds), file.getNumSamples() - from);
            const auto l = length > 0 ? file.getRMSLevel (0, from, length) : 0.0f, r = length > 0 ? file.getRMSLevel (1, from, length) : 0.0f;
            curve.push_back (juce::Decibels::gainToDecibels (std::sqrt ((l * l + r * r) * 0.5f), -100.0f));
        }
        return curve;
    }

    /** 신스와 물결치는 이펙트는 틀 때마다 다른 자리에서 시작해서 칸마다의 크기는 조금씩 다르다: 한 칸이 크게 어긋나거나(음이 빠졌다),
        전체의 크기가 다르면 다른 소리다 */
    struct Apart
    {
        Apart (const Curve& a, const Curve& b)
        {
            int cells = 0;
            for (size_t i = 0; i < juce::jmin (a.size(), b.size()); ++i)
                if (juce::jmax (a[i], b[i]) > -50.0f)
                {
                    most = juce::jmax (most, std::abs (a[i] - b[i]));
                    mean += b[i] - a[i];
                    ++cells;
                }
            mean /= (float) juce::jmax (1, cells);
            if (cells < (int) a.size() / 5)
                most = 100.0f; // 소리가 거의 없다
        }
        bool same() const { return most < 7.0f && std::abs (mean) < 1.0f; }
        juce::String text() const { return juce::String (mean, 1) + "/" + juce::String (most, 1); }
        float most = 0.0f, mean = 0.0f;
    };

    juce::String text (const char* name, const Curve& curve)
    {
        juce::String s ("\n      ");
        s << name;
        for (const auto v : curve)
            s << " " << juce::roundToInt (v);
        return s;
    }
} // namespace
#endif

void selfTestFrozenPlayback (test::Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    const auto folder = test::freshFolder ("frozen-playback");
    {
        Session session (folder, false);
        const test::BusySong song (session);
        session.setLoopEnabled (false);
        session.setMetronomeEnabled (false);
        const auto seconds = 4.0;
        {
            const auto live = listen (session, seconds), file = exported (session, seconds, true);
            const Apart off (live, file);
            check (off.same(), "playing the song sounds like the file made from it (" + off.text() + " dB apart)" + (off.same() ? juce::String() : text ("live", live) + text ("file", file)));
        }

        juce::StringArray wrong, apart;
        int tried = 0;
        for (auto* t : { song.keys, song.wave, song.voice, song.drums })
        {
            t->setSolo (true);
            const auto live = listen (session, seconds);
            const auto r = session.startFreeze (*t);
            for (int i = 0; i < 600 && session.isFreezing (*t); ++i)
            {
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
                session.pollFreezeJobs();
            }
            const auto frozen = session.isTrackFrozen (*t);
            const auto now = listen (session, seconds);
            const Apart off (live, now);
            ++tried;
            apart.add (off.text());
            if (r.failed() || ! frozen || ! off.same())
                wrong.add (t->getName() + (frozen ? juce::String() : " not frozen " + r.getErrorMessage()) + text ("live  ", live) + text ("frozen", now));
            session.setTrackFrozen (*t, false);
            t->setSolo (false);
        }
        check (wrong.isEmpty(), "a frozen track plays as it did before it was frozen, " + juce::String (tried) + " tracks (" + apart.joinIntoString (", ") + " dB)" + (wrong.isEmpty() ? juce::String() : ": " + wrong.joinIntoString (", ")));
    }
    folder.deleteRecursively();
   #else
    juce::ignoreUnused (check);
   #endif
}

void selfTestHearWhatYouExport (test::Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    const auto folder = test::freshFolder ("hear-export");
    {
        Session session (folder, false);
        { const test::BusySong song (session); }
        dress (session, folder);
        // 들려줄 때만 바뀌는 것들: 서서히 느려지는 빠르기, 리전과 트랙의 조옮김 · 세기 · 늦추기, 늘이고 줄이고 거꾸로 한 녹음, 오토메이션
        session.addTempoPoint (6.0, 90.0);
        session.setTempoRamp (0, true);
        {
            auto p = session.clipPlayParams (midi (session, 0));
            p.transpose = 5;
            p.velocity = 15;
            p.delayMs = 40.0;
            session.setClipPlayParams (midi (session, 0), p);
            auto t = session.trackPlayParams (track (session, 1));
            t.transpose = -12;
            session.setTrackPlayParams (track (session, 1), t);
        }
        session.setClipPitch (tape (session, 0), 3.0f);
        session.setClipFades (tape (session, 0), 1.0, 1.0, false);
        session.moveFlexMarker (tape (session, 1), 1, 1.0);
        {
            juce::FileInputStream in (folder.getChildFile ("tone.wav"));
            if (auto* third = session.importAudio (in, "Third.wav", 10.0, &track (session, 8)))
            {
                session.setClipSpeed (*third, 1.5);
                session.setClipReversed (*third, true);
                session.setClipFades (*third, 0.0, 0.8, false);
            }
        }
        for (const auto& [beat, value] : { std::pair { 0.0, 0.1f }, { 4.0, 0.9f }, { 8.0, 0.3f } })
        {
            session.addAutomationPoint (track (session, 3), Session::AutoParam::pan, beat, value);
            session.addAutomationPointFor (effect (session, 3).getAutomatableParameter (3).get(), beat, value);
            session.addAutomationPointFor (session.busSendParam (track (session, 0), Session::Bus::reverb), beat, value);
            session.addAutomationPoint (track (session, 4), Session::AutoParam::volume, beat, 0.4f + 0.4f * value);
        }
        session.setLoopEnabled (false);
        session.setMetronomeEnabled (false);
        test::pumpMessages (3000); // 늘인 녹음의 사본이 만들어질 때까지
        const auto seconds = 8.0;
        juce::StringArray wrong, apart;
        for (int i = 0; i < session.tracks().size(); ++i)
        {
            auto& t = track (session, i);
            if (t.isMuted (true) || session.stackOf (t) != nullptr)
                continue; // 묶음은 통째로
            t.setSolo (true);
            test::pumpMessages (50);
            const auto live = listen (session, seconds), file = exported (session, seconds, false);
            t.setSolo (false);
            const Apart off (live, file);
            apart.add (t.getName() + " " + off.text());
            if (! off.same())
                wrong.add (t.getName() + text ("live", live) + text ("file", file));
        }
        check (wrong.isEmpty() && apart.size() == 6, "every track plays as it is exported, with tempo changes, automation and stretched recordings (" + apart.joinIntoString (", ") + " dB)" + (wrong.isEmpty() ? juce::String() : "\n    " + wrong.joinIntoString ("\n    ")));
    }
    folder.deleteRecursively();
   #else
    juce::ignoreUnused (check);
   #endif
}

} // namespace pd
