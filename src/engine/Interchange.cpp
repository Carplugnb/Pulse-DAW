// 파일 주고받기: MIDI 파일 가져오기·내보내기, 오디오 파일 가져오기 (오디오 트랙)
#include "Session.h"
#include "ScoreFiles.h"
#include "VoiceScore.h"
#include "SessionInternal.h"
#include "AudioDecode.h"
#include "PerfLog.h"
#include "Sounds.h"
#include "SampleLibrary.h"

namespace pd
{

namespace
{
    constexpr int ticksPerQuarter = 960;

    /** 트랙 이름 메타 이벤트(0x03)를 찾는다. */
    juce::String trackNameOf (const juce::MidiMessageSequence& seq)
    {
        for (auto* e : seq)
            if (e->message.isTrackNameEvent())
                return e->message.getTextFromTextMetaEvent().trim();
        return {};
    }

}

//==============================================================================
int Session::importMidiFile (const juce::File& f, double atBeat)
{
    juce::FileInputStream in (f);
    if (! in.openedOk())
        return 0;
    return importMidi (in, f.getFileName(), juce::jmax (0.0, atBeat));
}

bool Session::isBlank() const
{
    for (auto* t : tracks())
        for (auto* c : t->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (c); midi == nullptr || midi->getSequence().getNumNotes() > 0)
                return false;
    return true;
}

int Session::importMidi (juce::InputStream& in, const juce::String& fileName, double atBeat)
{
    const ScopedNotifyOnce once (*this); // 트랙이 여럿이어도 화면은 끝에 한 번만 고친다
    juce::MidiFile file;
    int fileType = 1;
    if (! file.readFrom (in, true, &fileType))
        return 0;

    const auto tpq = (double) file.getTimeFormat();
    if (tpq <= 0) // SMPTE 시간 형식은 쓰는 곳이 거의 없어 받지 않는다
        return 0;

    // 비어 있는 프로젝트면 파일의 첫 템포를 따른다
    const auto emptyProject = isBlank();

    juce::MidiMessageSequence tempos;
    file.findAllTempoEvents (tempos);
    double fileBpm = 0;
    for (auto* e : tempos)
        if (e->message.isTempoMetaEvent())
        {
            fileBpm = 60.0 / e->message.getTempoSecondsPerQuarterNote();
            break;
        }

    // 박자표 (FF 58): 곡 처음 것과 그 뒤의 박자 변화들
    struct FileSig { double beat; int n, d; };
    std::vector<FileSig> fileSigs;
    for (int t = 0; t < file.getNumTracks() && fileSigs.empty(); ++t)
        for (auto* e : *file.getTrack (t))
            if (e->message.isTimeSignatureMetaEvent())
            {
                int n = 4, d = 4;
                e->message.getTimeSignatureInfo (n, d);
                if (n >= 1 && n <= 32 && (d == 2 || d == 4 || d == 8 || d == 16))
                    fileSigs.push_back ({ e->message.getTimeStamp() / tpq, n, d });
            }

    int created = 0;
    batch ("Import MIDI", [&]
    {
        if (emptyProject && fileBpm >= 20.0 && fileBpm <= 400.0)
        {
            setBpm (std::round (fileBpm * 100.0) / 100.0);
            // 곡 중간의 템포 변화도 그 박 자리 그대로 (빈 프로젝트일 때만: 있던 곡의 템포는 건드리지 않는다)
            auto& ts = edit_->tempoSequence;
            for (auto* e : tempos)
            {
                if (! e->message.isTempoMetaEvent())
                    continue;
                const auto beat = e->message.getTimeStamp() / tpq + atBeat;
                const auto bpm = 60.0 / e->message.getTempoSecondsPerQuarterNote();
                if (beat < 0.001 || bpm < 20.0 || bpm > 400.0)
                    continue;
                bool taken = false;
                for (int i = 0; i < ts.getNumTempos(); ++i)
                    taken = taken || std::abs (ts.getTempo (i)->getStartBeat().inBeats() - beat) < 1.0e-6;
                if (! taken)
                    ts.insertTempo (te::BeatPosition::fromBeats (beat), std::round (bpm * 100.0) / 100.0, 1.0f);
            }
        }
        if (emptyProject && ! fileSigs.empty())
        {
            // 파일의 박자표를 그대로 옮긴다 (있던 박자 변화는 지우고)
            for (int i = (int) timeSignatures().size(); --i >= 1;)
                removeTimeSignature (i);
            if (fileSigs.front().beat > 0.01)
                setTimeSignatureAt (0, 4, 4);
            for (const auto& sig : fileSigs)
            {
                if (sig.beat <= 0.01)
                    setTimeSignatureAt (0, sig.n, sig.d);
                else
                    addTimeSignature (sig.beat + 0.01, sig.n, sig.d); // 그 박이 든 마디부터
            }
        }

        // 타입 0 파일은 채널별로 나눠 트랙을 만든다
        struct Part
        {
            juce::String label;
            juce::MidiMessageSequence notes, controllers;
            int channel = 1, program = -1; // program: 파일이 정한 악기 (표준 MIDI 악기 번호, 없으면 -1)
            std::map<int, juce::String> lyrics; // 가사 (FF 05): 그 음이 시작하는 틱 → 글자
        };
        std::vector<Part> parts;
        for (int t = 0; t < file.getNumTracks(); ++t)
        {
            const auto& seq = *file.getTrack (t);
            const auto name = trackNameOf (seq);
            std::map<int, juce::MidiMessageSequence> byChannel, controllersByChannel;
            std::map<int, int> programs;
            std::map<int, juce::String> lyrics;
            for (auto* e : seq)
            {
                if (e->message.isNoteOnOrOff())
                    byChannel[e->message.getChannel()].addEvent (e->message);
                // 컨트롤러·피치 벤드·채널 압력도 같이 가져온다 (같은 채널의 노트 클립에 붙는다)
                else if (e->message.isController() || e->message.isPitchWheel() || e->message.isChannelPressure())
                    controllersByChannel[e->message.getChannel()].addEvent (e->message);
                else if (e->message.isMetaEvent() && e->message.getMetaEventType() == 5)
                    lyrics[(int) e->message.getTimeStamp()] = scorefile::lyricFrom (voice::readText (e->message.getMetaEventData(), (size_t) e->message.getMetaEventLength()));
                else if (e->message.isProgramChange())
                    programs.try_emplace (e->message.getChannel(), e->message.getProgramChangeNumber()); // 처음 것
            }

            for (auto& [channel, notes] : byChannel)
            {
                juce::String label = name;
                if (label.isEmpty() || byChannel.size() > 1)
                    label = (channel == 10 ? juce::String ("Drums")
                                           : (name.isNotEmpty() ? name : fileName.upToLastOccurrenceOf (".", false, false)))
                            + (byChannel.size() > 1 && channel != 10 ? " " + juce::String (channel) : juce::String());
                const auto program = programs.find (channel);
                parts.push_back ({ label, notes, controllersByChannel[channel], channel, program != programs.end() ? program->second : -1, channel != 10 ? lyrics : std::map<int, juce::String>() });
            }
        }

        juce::StringArray taken;
        for (auto* t : tracks())
            taken.add (t->getName());

        for (auto& part : parts)
        {
            auto& label = part.label;
            auto& notes = part.notes;
            notes.sort();
            notes.updateMatchedPairs();

            int lowest = 127;
            double firstBeat = 1.0e9, lastBeat = 0;
            for (auto* e : notes)
                if (e->message.isNoteOn())
                {
                    lowest = juce::jmin (lowest, e->message.getNoteNumber());
                    const auto on = e->message.getTimeStamp() / tpq;
                    const auto off = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() / tpq : on + 0.25;
                    firstBeat = juce::jmin (firstBeat, on);
                    lastBeat = juce::jmax (lastBeat, off);
                }
            if (firstBeat > lastBeat)
                continue;

            const auto name = uniqueName (label.isNotEmpty() ? label : juce::String ("MIDI"), taken);
            taken.add (name);
            // 드럼 채널(10)은 드럼 킷, 나머지는 파일이 정한 악기, 그것도 없으면 이름과 음역으로 고른다
            te::AudioTrack* track = nullptr;
            if (part.channel == 10)
            {
                track = addBuiltInTrack ("drums", name);
                if (track != nullptr)
                    setDrumKit (*track, drumKitForProgram (juce::jmax (0, part.program)));
            }
            else if (! part.lyrics.empty()) // 가사가 적힌 트랙은 노래하는 목소리로
                track = addBuiltInTrack ("pulse-voice", name);
            else
                track = addSoundTrack (part.program >= 0 ? soundForProgram (part.program) : soundForName (label, lowest), name);
            if (track == nullptr)
                continue;
            // 채널 음량(CC 7) · 팬(CC 10)의 처음 값은 트랙의 음량 · 팬으로
            for (const auto cc : { 7, 10 })
                for (int i = 0; i < part.controllers.getNumEvents(); ++i)
                    if (const auto& m = part.controllers.getEventPointer (i)->message; m.isController() && m.getControllerNumber() == cc)
                    {
                        if (cc == 7)
                            setVolumeDb (*track, juce::jlimit (-60.0f, 6.0f, 40.0f * std::log10 (juce::jmax (1.0f, (float) m.getControllerValue()) / 100.0f)), false);
                        else
                            setPan (*track, juce::jlimit (-1.0f, 1.0f, (float) (m.getControllerValue() - 64) / 63.0f), false);
                        break;
                    }

            const auto from = atBeat + floorToBar (firstBeat);
            const auto to = atBeat + ceilToBar (juce::jmax (lastBeat, firstBeat + 0.25));
            const te::TimeRange range (te::TimePosition::fromSeconds (beatsToSeconds (from)), te::TimePosition::fromSeconds (beatsToSeconds (to)));
            auto clip = track->insertMIDIClip (name, range, nullptr);
            if (clip == nullptr)
                continue;

            auto& seq = clip->getSequence();
            for (auto* e : notes)
                if (e->message.isNoteOn())
                {
                    const auto on = e->message.getTimeStamp() / tpq;
                    const auto off = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() / tpq : on + 0.25;
                    auto* added = seq.addNote (e->message.getNoteNumber(), beatPos (atBeat + on - from), beatLen (juce::jmax (1.0 / 64.0, off - on)),
                                               e->message.getVelocity(), 0, &undoManager());
                    if (const auto word = part.lyrics.lower_bound ((int) e->message.getTimeStamp() - 2); added != nullptr && word != part.lyrics.end() && word->first <= (int) e->message.getTimeStamp() + 2)
                        voicescore::set (*added, word->second, &undoManager());
                }

            // 컨트롤러: 클립 범위 안의 것만. 클립이 시작하기 전의 값은 클립 처음으로 당겨 둔다 (재생하면 그 값에서 시작하게)
            for (auto* e : part.controllers)
            {
                const auto& m = e->message;
                const auto local = juce::jmax (0.0, atBeat + m.getTimeStamp() / tpq - from);
                if (local >= to - from)
                    continue;
                if (m.isController())
                    seq.addControllerEvent (beatPos (local), m.getControllerNumber(), m.getControllerValue() << 7, &undoManager());
                else if (m.isPitchWheel())
                    seq.addControllerEvent (beatPos (local), te::MidiControllerEvent::pitchWheelType, m.getPitchWheelValue(), &undoManager());
                else if (m.isChannelPressure())
                    seq.addControllerEvent (beatPos (local), te::MidiControllerEvent::channelPressureType, m.getChannelPressureValue() << 7, &undoManager());
            }
            ++created;
        }
    });

    return created;
}

bool Session::exportMidi (juce::OutputStream& out, te::MidiClip* onlyClip)
{
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticksPerQuarter);

    // 0번 트랙: 템포·박자
    {
        juce::MidiMessageSequence conductor;
        // 템포 트랙의 변화를 모두 (리전 하나만 내보낼 때는 곡 처음 템포만)
        for (const auto& point : tempoPoints())
        {
            if (onlyClip != nullptr && point.beat > 1.0e-6)
                break;
            auto tempo = juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / point.bpm));
            tempo.setTimeStamp (std::round (point.beat * ticksPerQuarter));
            conductor.addEvent (tempo);
        }
        // 박자표와 박자 변화 (리전 하나만 내보낼 때는 그 리전 자리의 박자표 하나)
        if (onlyClip != nullptr)
        {
            const auto here = barMap().segmentAt (clipStartBeat (*onlyClip)); // 값으로: 마디 지도는 이 줄에서 사라진다
            auto sig = juce::MidiMessage::timeSignatureMetaEvent (here.numerator, here.denominator);
            sig.setTimeStamp (0);
            conductor.addEvent (sig);
        }
        else
        {
            for (const auto& segment : barMap().segments)
            {
                auto sig = juce::MidiMessage::timeSignatureMetaEvent (segment.numerator, segment.denominator);
                sig.setTimeStamp (std::round (segment.beat * ticksPerQuarter));
                conductor.addEvent (sig);
            }
        }
        file.addTrack (conductor);
    }

    const auto addClip = [&] (juce::MidiMessageSequence& seq, te::MidiClip& clip, double offsetBeats, int channel)
    {
        const auto clipStart = clipStartBeat (clip);
        const auto clipEnd = clipStart + clipLengthBeats (clip);
        const auto contentStart = clipContentStart (clip);
        for (auto* n : clip.getSequence().getNotes())
        {
            const auto start = juce::jmax (clipStart, contentStart + n->getStartBeat().inBeats());
            const auto end = juce::jmin (clipEnd, contentStart + n->getEndBeat().inBeats());
            if (end - start < 1.0e-6)
                continue; // 클립 밖으로 잘린 노트
            auto on = juce::MidiMessage::noteOn (channel, n->getNoteNumber(), (juce::uint8) juce::jlimit (1, 127, n->getVelocity()));
            auto off = juce::MidiMessage::noteOff (channel, n->getNoteNumber());
            on.setTimeStamp (std::round ((start - offsetBeats) * ticksPerQuarter));
            if (const auto word = voicescore::get (*n); word.isNotEmpty()) // 가사도 (FF 05): 다른 노래 프로그램이 읽는다
            {
                auto lyric = juce::MidiMessage::textMetaEvent (5, word);
                lyric.setTimeStamp (on.getTimeStamp());
                seq.addEvent (lyric);
            }
            off.setTimeStamp (std::round ((end - offsetBeats) * ticksPerQuarter));
            seq.addEvent (on);
            seq.addEvent (off);
        }

        // 컨트롤러·피치 벤드·채널 압력 (노트별 애프터터치는 주법을 담는 데 쓰므로 내보내지 않는다)
        for (auto* e : clip.getSequence().getControllerEvents())
        {
            const auto beat = contentStart + e->getBeatPosition().inBeats();
            if (beat < clipStart - 1.0e-9 || beat >= clipEnd - 1.0e-9)
                continue;
            const auto type = e->getType();
            const auto value = e->getControllerValue();
            juce::MidiMessage m;
            if (juce::isPositiveAndBelow (type, 128))
                m = juce::MidiMessage::controllerEvent (channel, type, juce::jlimit (0, 127, value >> 7));
            else if (type == te::MidiControllerEvent::pitchWheelType)
                m = juce::MidiMessage::pitchWheel (channel, juce::jlimit (0, 16383, value));
            else if (type == te::MidiControllerEvent::channelPressureType)
                m = juce::MidiMessage::channelPressureChange (channel, juce::jlimit (0, 127, value >> 7));
            else
                continue;
            m.setTimeStamp (std::round ((beat - offsetBeats) * ticksPerQuarter));
            seq.addEvent (m);
        }
    };

    int written = 0;
    if (onlyClip != nullptr)
    {
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, onlyClip->getName()));
        addClip (seq, *onlyClip, clipStartBeat (*onlyClip), 1);
        seq.sort();
        file.addTrack (seq);
        written = 1;
    }
    else
    {
        // 트랙마다 채널을 하나씩 (10번은 드럼 채널이라 건너뛴다)
        static const int channels[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16 };
        int index = 0;
        for (auto* t : tracks())
        {
            juce::MidiMessageSequence seq;
            seq.addEvent (juce::MidiMessage::textMetaEvent (3, t->getName()));
            bool any = false;
            const auto ch = channels[index % 15];
            for (auto* c : t->getClips())
                if (auto* midi = dynamic_cast<te::MidiClip*> (c))
                {
                    addClip (seq, *midi, 0.0, ch);
                    any = true;
                }
            if (any)
                ++index;
            if (! any)
                continue;
            seq.sort();
            file.addTrack (seq);
            ++written;
        }
    }

    return written > 0 && file.writeTo (out, 1);
}

//==============================================================================
void Session::copyClips (const std::vector<te::Clip*>& clips)
{
    if (clips.empty())
        return;

    const auto all = tracks();
    double first = 1.0e12;
    int firstTrack = 1 << 20;
    for (auto* c : clips)
    {
        first = juce::jmin (first, clipStartBeat (*c));
        firstTrack = juce::jmin (firstTrack, all.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())));
    }

    clipboard_.clear();
    for (auto* c : clips)
        clipboard_.push_back ({ c->state.createCopy(), clipStartBeat (*c) - first,
                                all.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())) - firstTrack });
}

std::vector<te::Clip*> Session::pasteClips (te::AudioTrack& target, double atBeat)
{
    std::vector<te::Clip*> pasted;
    if (clipboard_.empty())
        return pasted;

    batch ("Paste", [&]
    {
        const auto all = tracks();
        const auto base = all.indexOf (&target);
        for (const auto& item : clipboard_)
        {
            auto* track = all[juce::jlimit (0, all.size() - 1, base + item.trackOffset)];
            if (track == nullptr || isStack (*track)) // 묶음 트랙에는 리전을 두지 않는다
                continue;

            auto n = item.state.createCopy();
            te::EditItemID::remapIDs (n, nullptr, *edit_);
            if (auto* c = track->insertClipWithState (n))
            {
                c->setStart (te::TimePosition::fromSeconds (beatsToSeconds (juce::jmax (0.0, atBeat + item.relStart))), false, true);
                pasted.push_back (c);
            }
        }
        if (! pasted.empty())
            select (dynamic_cast<te::AudioTrack*> (pasted.front()->getTrack()), pasted.front());
    });
    return pasted;
}

void Session::moveTrackAfter (te::Track& track, te::Track* preceding)
{
    if (preceding != nullptr)
    {
        edit_->moveTrack (&track, te::TrackInsertPoint (nullptr, preceding));
        return;
    }

    // 맨 위로: 첫 트랙의 자리로 옮긴다. 엔진의 moveTrack 은 "앞 트랙 없음"을 "프로젝트의 첫 자식 다음"으로 여기는데,
    // 새로 만든 프로젝트는 첫 자식이 곧 첫 트랙이라서 그대로 맡기면 둘째 자리에서 더 올라가지 못한다.
    const auto all = tracks();
    if (all.isEmpty() || all.getFirst() == &track)
        return;
    auto parent = track.state.getParent();
    const auto from = parent.indexOf (track.state);
    const auto to = parent.indexOf (all.getFirst()->state);
    if (from >= 0 && to >= 0 && from != to && all.getFirst()->state.getParent() == parent)
        parent.moveChild (from, to, &undoManager());
}

void Session::moveTrack (te::AudioTrack& track, int delta)
{
    if (delta == 0)
        return;

    // 묶음의 구성원은 그 묶음 안에서만 자리를 바꾼다 (묶음 밖으로 빼는 것은 "묶음에서 빼기")
    if (auto* stack = stackOf (track))
    {
        const auto members = stackMembers (*stack);
        const auto index = members.indexOf (&track);
        const auto target = juce::jlimit (0, members.size() - 1, index + delta);
        if (index < 0 || target == index)
            return;
        newTransaction ("Move track");
        te::Track* preceding = target < index ? (target > 0 ? (te::Track*) members[target - 1] : (te::Track*) stack) : (te::Track*) members[target];
        moveTrackAfter (track, preceding);
        notifySelection();
        return;
    }

    // 그 밖의 트랙은 "덩어리" 단위로 움직인다: 묶음은 구성원까지 한 덩어리라서, 묶음 한가운데에 끼어들지 않고 통째로 넘어간다
    struct Unit { te::AudioTrack* head = nullptr; te::Track* last = nullptr; };
    std::vector<Unit> units;
    for (auto* t : tracks())
    {
        if (stackOf (*t) != nullptr && ! units.empty())
            units.back().last = t;
        else
            units.push_back ({ t, t });
    }
    int index = -1;
    for (size_t i = 0; i < units.size(); ++i)
        if (units[i].head == &track)
            index = (int) i;
    const auto target = juce::jlimit (0, (int) units.size() - 1, index + delta);
    if (index < 0 || target == index)
        return;

    newTransaction ("Move track");
    // 앞에 올 트랙: 위로 가면 target-1 덩어리의 끝, 아래로 가면 target 덩어리의 끝
    te::Track* preceding = target < index ? (target > 0 ? units[(size_t) target - 1].last : nullptr) : units[(size_t) target].last;
    const auto members = isStack (track) ? stackMembers (track) : juce::Array<te::AudioTrack*>();
    moveTrackAfter (track, preceding);
    te::Track* previous = &track;
    for (auto* m : members)
    {
        moveTrackAfter (*m, previous);
        previous = m;
    }
    notifySelection();
}

void Session::setClipName (te::Clip& clip, const juce::String& name)
{
    if (name.trim().isEmpty() || name.trim() == clip.getName())
        return;
    newTransaction ("Rename clip");
    clip.setName (name.trim());
}

te::AudioTrack* Session::duplicateTrack (te::AudioTrack& source)
{
    if (isStack (source))
        return duplicateStack (source); // 묶음은 구성원까지 통째로

    te::AudioTrack* result = nullptr;
    batch ("Duplicate track", [&]
    {
        auto n = source.state.createCopy();
        te::EditItemID::remapIDs (n, nullptr, *edit_);
        auto inserted = edit_->insertTrack (n, source.state.getParent(), source.state, nullptr);
        result = dynamic_cast<te::AudioTrack*> (inserted.get());
        if (result != nullptr)
        {
            juce::StringArray taken;
            for (auto* t : tracks())
                if (t != result)
                    taken.add (t->getName());
            result->setName (uniqueName (source.getName(), taken));
            adoptCopiedTrack (*result, stackOf (source)); // 묶음 안의 트랙을 복제하면 사본도 같은 묶음으로 나간다
            select (result, nullptr);
        }
    });
    return result;
}

//==============================================================================
juce::File Session::audioFolder() const
{
    // 프로젝트 파일 옆 "<프로젝트>_Audio" 폴더에 둔다 (프로젝트 목록에는 .tracktionedit만 보인다)
    return folder_.getChildFile (projectName() + "_Audio");
}

bool Session::isAudioTrack (te::AudioTrack& track) const
{
    if (instrumentOf (track) != nullptr)
        return false;
    for (auto* c : track.getClips())
        if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr)
            return true;
    return track.state.getProperty ("pocketdawAudio", false);
}

te::WaveAudioClip* Session::addSample (const juce::File& sample, double atBeat, double sampleBpm, bool matchTempo, te::AudioTrack* into, int semitones)
{
    if (into == nullptr)
        if (auto* t = selectedTrack(); t != nullptr && isAudioTrack (*t))
            into = t;
    juce::FileInputStream in (sample);
    if (! in.openedOk())
    {
        lastImportError_ = juce::String::fromUTF8 ("샘플 파일을 열지 못했어요.");
        return nullptr;
    }

    // 넣기와 템포 맞춤을 되돌리기 한 번으로 묶는다 (되돌리면 샘플이 통째로 빠진다)
    te::WaveAudioClip* clip = nullptr;
    batch ("Add sample", [&]
    {
        clip = importAudio (in, sample.getFileName(), atBeat, into);
        if (clip == nullptr)
            return;
        if (semitones != 0)
            setClipPitch (*clip, (float) semitones);

        const auto info = clip->getAudioFile().getInfo();
        if (info.sampleRate <= 0 || info.lengthInSamples <= 0)
            return;
        const auto fileSeconds = (double) info.lengthInSamples / info.sampleRate;
        const auto start = te::TimePosition::fromSeconds (beatsToSeconds (atBeat));
        const auto mode = te::TimeStretcher::checkModeIsAvailable (te::TimeStretcher::defaultMode);

        if (matchTempo && sampleBpm > 0.0 && mode != te::TimeStretcher::disabled)
        {
            // 루프 템포 맞추기: 파일의 박 수를 알려 주고 자동 템포를 켜면 엔진이 늘이고 줄인다
            const auto beats = fileSeconds * sampleBpm / 60.0;
            clip->setTimeStretchMode (mode);
            clip->getLoopInfo().setBpm (sampleBpm, info);
            clip->setAutoTempo (true);
            clip->setPosition ({ { start, te::TimePosition::fromSeconds (beatsToSeconds (atBeat + beats)) }, te::TimeDuration() });
        }
        else if (clip->getAutoTempo())
        {
            // 맞추지 않을 때는 파일 길이(초) 그대로. 엔진이 루프 정보를 보고 자동 템포를 켜 둘 수 있어 끈다.
            clip->setAutoTempo (false);
            clip->setPosition ({ { start, start + te::TimeDuration::fromSeconds (fileSeconds) }, te::TimeDuration() });
        }
    });
    return clip;
}

te::WaveAudioClip* Session::importAudio (juce::InputStream& in, const juce::String& fileName, double atBeat, te::AudioTrack* into)
{
    PD_PERF ("session.importAudio");
    lastImportError_.clear();
    newTransaction ("Import audio"); // 앞 작업과 섞이지 않게 (묶음 안이면 묶음을 따른다)
    auto folder = audioFolder();
    folder.createDirectory();

    const auto base = samples::legalFileName (fileName.isNotEmpty() ? fileName : juce::String ("audio.wav"));
    auto target = folder.getNonexistentChildFile (juce::File (base).getFileNameWithoutExtension(), juce::File (base).getFileExtension().toLowerCase(), false);

    // 일단 그대로 복사
    {
        juce::FileOutputStream out (target);
        if (! out.openedOk() || out.writeFromInputStream (in, -1) <= 0)
        {
            target.deleteFile();
            lastImportError_ = juce::String::fromUTF8 ("파일을 복사하지 못했어요.");
            return nullptr;
        }
    }

    // WAV·AIFF가 아니면 WAV로 풀어 둔다 (까닭은 AudioDecode.h)
    const auto ready = audiofiles::playable (target, folder, lastImportError_);
    if (ready != target)
        target.deleteFile();
    if (ready == juce::File())
        return nullptr;
    return placeAudioFile (ready, juce::File (base).getFileNameWithoutExtension(), atBeat, into);
}

te::WaveAudioClip* Session::importAudioFile (const juce::File& ready, const juce::String& name, double atBeat, te::AudioTrack* into)
{
    lastImportError_.clear();
    newTransaction ("Import audio");
    const auto folder = audioFolder();
    folder.createDirectory();
    const auto target = folder.getNonexistentChildFile (juce::File (samples::legalFileName (name)).getFileNameWithoutExtension(), ready.getFileExtension().toLowerCase(), false);
    if (! ready.moveFileTo (target))
    {
        lastImportError_ = juce::String::fromUTF8 ("파일을 옮기지 못했어요.");
        return nullptr;
    }
    return placeAudioFile (target, juce::File (name).getFileNameWithoutExtension(), atBeat, into);
}

/** 오디오 폴더에 있는 WAV · AIFF 를 트랙(없으면 새 오디오 트랙)에 놓는다 */
te::WaveAudioClip* Session::placeAudioFile (const juce::File& target, const juce::String& name, double atBeat, te::AudioTrack* into)
{
    te::AudioFile file (engine_, target);
    if (! file.isValid())
    {
        target.deleteFile();
        lastImportError_ = juce::String::fromUTF8 ("오디오를 읽지 못했어요.");
        return nullptr;
    }

    te::WaveAudioClip* result = nullptr;
    batch ("Import audio", [&]
    {
        auto* track = into != nullptr && isStack (*into) ? nullptr : into; // 묶음 트랙 위에 놓으면 새 트랙을 만든다
        if (track == nullptr)
        {
            const auto existing = tracks();
            auto t = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
            if (t == nullptr)
                return;
            track = t.get();
            track->setName (name);
            track->setColour (juce::Colour (0xff3f9de0)); // 오디오는 파란색
            track->state.setProperty ("pocketdawAudio", true, nullptr);
        }

        const auto start = te::TimePosition::fromSeconds (beatsToSeconds (juce::jmax (0.0, atBeat)));
        const auto length = te::TimeDuration::fromSeconds (file.getLength());
        auto clip = track->insertWaveClip (name, target,
                                           te::ClipPosition { te::TimeRange (start, length), te::TimeDuration() }, false);
        result = clip.get();
        if (result != nullptr)
            select (track, result);
    });

    if (result != nullptr && onAudioImported)
        onAudioImported (*result);
    return result;
}

} // namespace pd

//==============================================================================
// 다른 DAW로 공유: DAWproject (https://github.com/bitwig/dawproject, MIT) · Reaper .rpp
namespace pd
{

namespace
{
    juce::String num (double v) { return juce::String (v, 6).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); }
    juce::String hexColour (juce::Colour c) { return "#" + c.toDisplayString (false).toLowerCase(); }

    /** 오디오 클립의 원본 파일과 zip 안 이름 (겹치면 번호). */
    struct MediaEntry
    {
        juce::File file;
        juce::String path;
    };

    juce::String mediaPath (std::vector<MediaEntry>& media, const juce::File& f)
    {
        for (auto& m : media)
            if (m.file == f)
                return m.path;
        auto name = "audio/" + juce::File::createLegalFileName (f.getFileName());
        for (int i = 2; std::any_of (media.begin(), media.end(), [&] (const MediaEntry& m) { return m.path == name; }); ++i)
            name = "audio/" + f.getFileNameWithoutExtension() + "_" + juce::String (i) + f.getFileExtension();
        media.push_back ({ f, name });
        return name;
    }

    bool writeZip (juce::OutputStream& out, const std::vector<std::pair<juce::String, juce::String>>& texts, const std::vector<MediaEntry>& media)
    {
        juce::ZipFile::Builder zip;
        for (auto& [path, text] : texts)
            zip.addEntry (std::make_unique<juce::MemoryInputStream> (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 9, path, juce::Time::getCurrentTime());
        for (auto& m : media)
            if (m.file.existsAsFile())
                zip.addFile (m.file, 0, m.path);
        return zip.writeToStream (out, nullptr);
    }
}

bool Session::exportDawProject (juce::OutputStream& out)
{
    int nextId = 0;
    const auto id = [&] { return "id" + juce::String (nextId++); };
    std::vector<MediaEntry> media;

    juce::XmlElement project ("Project");
    project.setAttribute ("version", "1.0");
    auto* app = project.createNewChildElement ("Application");
    app->setAttribute ("name", "PocketDAW");
   #ifdef JUCE_APPLICATION_VERSION_STRING
    app->setAttribute ("version", JUCE_APPLICATION_VERSION_STRING);
   #else
    app->setAttribute ("version", "1.0");
   #endif

    auto* transport = project.createNewChildElement ("Transport");
    auto* tempo = transport->createNewChildElement ("Tempo");
    tempo->setAttribute ("id", id());
    tempo->setAttribute ("name", "Tempo");
    tempo->setAttribute ("unit", "bpm");
    tempo->setAttribute ("value", num (bpm()));
    tempo->setAttribute ("min", "20");
    tempo->setAttribute ("max", "400");
    auto* sig = transport->createNewChildElement ("TimeSignature");
    sig->setAttribute ("id", id());
    sig->setAttribute ("numerator", barMap().segments.front().numerator); // 곡 처음의 박자표
    sig->setAttribute ("denominator", barMap().segments.front().denominator);

    auto* structure = project.createNewChildElement ("Structure");
    const auto masterChannelId = "master";

    // 마스터 먼저 (다른 채널의 destination이 가리킨다)
    struct Written { te::AudioTrack* track; juce::String id, volume, pan; }; // volume · pan: 손잡이의 id (오토메이션이 가리킨다)
    std::vector<Written> written;
    const auto addParam = [&] (juce::XmlElement& parent, const char* tag, const char* unit, double value, double lo, double hi)
    {
        auto* p = parent.createNewChildElement (tag);
        const auto own = id();
        p->setAttribute ("id", own);
        p->setAttribute ("name", tag);
        p->setAttribute ("unit", unit);
        p->setAttribute ("value", num (value));
        p->setAttribute ("min", num (lo));
        p->setAttribute ("max", num (hi));
        return own;
    };

    // 함께 쓰는 울림 · 메아리 (버스) 는 이펙트 채널로, 보내는 양은 트랙마다의 Sends 로 (울림 자체는 여는 쪽의 것을 넣어야 한다)
    const auto returns = usedBuses();
    std::map<const te::AudioTrack*, juce::String> channels; // 다른 채널이 가리키는 채널 (묶음 · 버스)
    for (const auto& [which, bus] : returns)
        channels[bus] = id();
    const auto addChannel = [&] (juce::XmlElement& track, te::AudioTrack& t, const char* role)
    {
        auto& own = channels[&t];
        if (own.isEmpty())
            own = id();
        const auto* group = stackOf (t);
        auto* ch = track.createNewChildElement ("Channel");
        ch->setAttribute ("id", own);
        ch->setAttribute ("role", role);
        ch->setAttribute ("audioChannels", 2);
        ch->setAttribute ("destination", group != nullptr && channels.count (group) > 0 ? channels[group] : juce::String (masterChannelId));
        ch->setAttribute ("solo", t.isSolo (false) ? "true" : "false");
        auto* mute = ch->createNewChildElement ("Mute");
        mute->setAttribute ("id", id());
        mute->setAttribute ("name", "Mute");
        mute->setAttribute ("value", t.isMuted (false) ? "true" : "false");
        const auto panId = addParam (*ch, "Pan", "normalized", 0.5 + 0.5 * pan (t), 0.0, 1.0);
        juce::XmlElement* sends = nullptr; // 차례는 규격대로: Mute · Pan · Sends · Volume
        for (const auto& [which, bus] : returns)
            if (sendsTo (t, which))
            {
                if (sends == nullptr)
                    sends = ch->createNewChildElement ("Sends");
                auto* send = sends->createNewChildElement ("Send");
                send->setAttribute ("id", id());
                send->setAttribute ("destination", channels[bus]);
                send->setAttribute ("type", "post");
                addParam (*send, "Volume", "linear", busSend (t, which), 0.0, 1.0);
            }
        return std::pair { addParam (*ch, "Volume", "linear", juce::Decibels::decibelsToGain (volumeDb (t)), 0.0, 2.0), panId };
    };

    std::map<te::AudioTrack*, juce::XmlElement*> folders; // 묶음은 폴더 트랙으로, 구성원은 그 안에
    for (auto* t : tracks())
    {
        auto* owner = stackOf (*t);
        const auto folder = folders.find (owner);
        auto* track = (owner != nullptr && folder != folders.end() ? folder->second : structure)->createNewChildElement ("Track");
        const auto tid = id();
        track->setAttribute ("id", tid);
        track->setAttribute ("name", t->getName());
        track->setAttribute ("color", hexColour (t->getColour()));
        track->setAttribute ("contentType", isStack (*t) ? "tracks" : isAudioTrack (*t) ? "audio" : "notes");
        track->setAttribute ("loaded", "true");
        if (isStack (*t))
            folders[t] = track;
        else
            track->setAttribute ("comment", isAudioTrack (*t) ? juce::String ("Audio") : "PocketDAW instrument: " + instrumentLabel (*t));
        const auto [volumeId, panId] = addChannel (*track, *t, "regular");
        written.push_back ({ t, tid, volumeId, panId });
    }
    for (const auto& [which, bus] : returns)
    {
        auto* track = structure->createNewChildElement ("Track");
        track->setAttribute ("id", id());
        track->setAttribute ("name", bus->getName());
        track->setAttribute ("color", hexColour (bus->getColour()));
        track->setAttribute ("contentType", "audio");
        track->setAttribute ("loaded", "true");
        addChannel (*track, *bus, "effect");
    }

    {
        auto* master = structure->createNewChildElement ("Track");
        master->setAttribute ("id", id());
        master->setAttribute ("name", "Master");
        master->setAttribute ("contentType", "audio notes");
        master->setAttribute ("loaded", "true");
        auto* ch = master->createNewChildElement ("Channel");
        ch->setAttribute ("id", masterChannelId);
        ch->setAttribute ("role", "master");
        ch->setAttribute ("audioChannels", 2);
        ch->setAttribute ("solo", "false");
        addParam (*ch, "Volume", "linear", 1.0, 0.0, 2.0);
    }

    auto* arrangement = project.createNewChildElement ("Arrangement");
    arrangement->setAttribute ("id", id());
    auto* lanes = arrangement->createNewChildElement ("Lanes");
    lanes->setAttribute ("id", id());
    lanes->setAttribute ("timeUnit", "beats");

    for (const auto& [t, tid, volumeId, panId] : written)
    {
        auto* lane = lanes->createNewChildElement ("Lanes");
        lane->setAttribute ("id", id());
        lane->setAttribute ("track", tid);
        auto* clips = lane->createNewChildElement ("Clips");
        clips->setAttribute ("id", id());

        for (auto* c : t->getClips())
        {
            const auto start = clipStartBeat (*c), length = clipLengthBeats (*c);
            auto* clip = clips->createNewChildElement ("Clip");
            clip->setAttribute ("name", c->getName());
            clip->setAttribute ("time", num (start));
            clip->setAttribute ("duration", num (length));
            clip->setAttribute ("playStart", "0");
            if (isClipMuted (*c))
                clip->setAttribute ("enable", "false");
            if (const auto own = clipColour (*c); ! own.isTransparent())
                clip->setAttribute ("color", hexColour (own));

            if (auto* midi = dynamic_cast<te::MidiClip*> (c))
            {
                auto* notes = clip->createNewChildElement ("Notes");
                notes->setAttribute ("id", id());
                const auto offset = start - clipContentStart (*midi);
                for (auto* n : midi->getSequence().getNotes())
                {
                    const auto from = juce::jmax (0.0, n->getStartBeat().inBeats() - offset);
                    const auto to = juce::jmin (length, n->getEndBeat().inBeats() - offset);
                    if (to - from < 1.0e-6)
                        continue; // 리전 밖으로 가려진 노트
                    auto* note = notes->createNewChildElement ("Note");
                    note->setAttribute ("time", num (from));
                    note->setAttribute ("duration", num (to - from));
                    note->setAttribute ("channel", 0);
                    note->setAttribute ("key", n->getNoteNumber());
                    note->setAttribute ("vel", num (juce::jlimit (1, 127, n->getVelocity()) / 127.0));
                    note->setAttribute ("rel", num (0.5));
                }
            }
            else if (auto* audio = dynamic_cast<te::AudioClipBase*> (c))
            {
                const auto f = audio->getOriginalFile();
                const te::AudioFile af (engine_, f);
                const auto info = af.getInfo();
                const auto rate = info.sampleRate > 0 ? info.sampleRate : 44100.0;
                const auto fileSeconds = info.lengthInSamples > 0 ? (double) info.lengthInSamples / rate : 0.0;
                // 리전의 한 박이 파일의 몇 초인지: 템포를 따라가면 파일의 빠르기로, 아니면 리전의 속도로
                const auto lengthSeconds = beatsToSeconds (start + length) - beatsToSeconds (start);
                const auto fileBpm = audio->getAutoTempo() ? audio->getLoopInfo().getBpm (info) : 0.0;
                const auto filePerBeat = fileBpm > 0.0 ? 60.0 / fileBpm : lengthSeconds * audio->getSpeedRatio() / juce::jmax (1.0e-6, length);
                const auto offsetSeconds = audio->getPosition().getOffset().inSeconds() * (fileBpm > 0.0 ? bpmAt (start) / fileBpm : audio->getSpeedRatio());
                clip->setAttribute ("contentTimeUnit", "beats");
                if (const auto in = clipFadeInBeats (*audio), out = clipFadeOutBeats (*audio); in > 0.0 || out > 0.0)
                {
                    clip->setAttribute ("fadeTimeUnit", "beats");
                    clip->setAttribute ("fadeInTime", num (in));
                    clip->setAttribute ("fadeOutTime", num (out));
                }

                // 박(리전) ↔ 초(파일) 두 점으로 잇는다
                auto* warps = clip->createNewChildElement ("Warps");
                warps->setAttribute ("id", id());
                warps->setAttribute ("timeUnit", "beats");
                warps->setAttribute ("contentTimeUnit", "seconds");
                auto* a = warps->createNewChildElement ("Audio");
                a->setAttribute ("id", id());
                a->setAttribute ("timeUnit", "seconds");
                a->setAttribute ("duration", num (fileSeconds));
                a->setAttribute ("channels", juce::jmax (1, info.numChannels));
                a->setAttribute ("sampleRate", (int) rate);
                a->setAttribute ("algorithm", std::abs (filePerBeat * length - lengthSeconds) < 0.001 ? "raw" : "stretch");
                a->createNewChildElement ("File")->setAttribute ("path", mediaPath (media, f));
                auto* w0 = warps->createNewChildElement ("Warp");
                w0->setAttribute ("time", "0");
                w0->setAttribute ("contentTime", num (offsetSeconds));
                auto* w1 = warps->createNewChildElement ("Warp");
                w1->setAttribute ("time", num (length));
                w1->setAttribute ("contentTime", num (offsetSeconds + length * filePerBeat));
                if (std::abs (audio->getGainDB()) > 0.01f)
                    clip->setAttribute ("comment", "gain " + juce::String (audio->getGainDB(), 1) + " dB");
            }
        }

        // 음량 · 팬 오토메이션
        for (const auto which : { AutoParam::volume, AutoParam::pan })
        {
            const auto points = automation (*t, which);
            if (points.empty())
                continue;
            const auto volume = which == AutoParam::volume;
            auto* line = lane->createNewChildElement ("Points");
            line->setAttribute ("id", id());
            line->setAttribute ("timeUnit", "beats");
            line->setAttribute ("unit", volume ? "linear" : "normalized");
            line->createNewChildElement ("Target")->setAttribute ("parameter", volume ? volumeId : panId);
            for (const auto& point : points)
            {
                auto* p = line->createNewChildElement ("RealPoint");
                p->setAttribute ("time", num (point.beat));
                p->setAttribute ("value", num (volume ? juce::Decibels::decibelsToGain (te::volumeFaderPositionToDB (point.value)) : point.value));
                p->setAttribute ("interpolation", "linear");
            }
        }
    }

    // 마커와 템포 · 박자의 변화
    if (const auto all = markers(); ! all.empty())
    {
        auto* list = arrangement->createNewChildElement ("Markers");
        list->setAttribute ("id", id());
        for (const auto& m : all)
        {
            auto* marker = list->createNewChildElement ("Marker");
            marker->setAttribute ("time", num (m.beat));
            marker->setAttribute ("name", m.name);
        }
    }
    if (const auto points = tempoPoints(); points.size() > 1)
    {
        auto* line = arrangement->createNewChildElement ("TempoAutomation");
        line->setAttribute ("id", id());
        line->setAttribute ("timeUnit", "beats");
        line->setAttribute ("unit", "bpm");
        line->createNewChildElement ("Target")->setAttribute ("parameter", tempo->getStringAttribute ("id"));
        for (const auto& point : points)
        {
            auto* p = line->createNewChildElement ("RealPoint");
            p->setAttribute ("time", num (point.beat));
            p->setAttribute ("value", num (point.bpm));
            p->setAttribute ("interpolation", point.curve >= 0.999f ? "hold" : "linear");
        }
    }
    if (const auto changes = timeSignatures(); changes.size() > 1)
    {
        auto* line = arrangement->createNewChildElement ("TimeSignatureAutomation");
        line->setAttribute ("id", id());
        line->setAttribute ("timeUnit", "beats");
        line->createNewChildElement ("Target")->setAttribute ("parameter", sig->getStringAttribute ("id"));
        for (const auto& change : changes)
        {
            auto* p = line->createNewChildElement ("TimeSignaturePoint");
            p->setAttribute ("time", num (change.beat));
            p->setAttribute ("numerator", change.numerator);
            p->setAttribute ("denominator", change.denominator);
        }
    }

    project.createNewChildElement ("Scenes");

    juce::XmlElement meta ("MetaData");
    meta.createNewChildElement ("Title")->addTextElement (projectName());
    meta.createNewChildElement ("Comment")->addTextElement ("Exported from PocketDAW");

    juce::XmlElement::TextFormat format;
    format.customEncoding = "UTF-8";
    std::vector<std::pair<juce::String, juce::String>> texts { { juce::String ("project.xml"), project.toString (format) },
                                                               { juce::String ("metadata.xml"), meta.toString (format) } };
    return writeZip (out, texts, media);
}

bool Session::exportReaperProject (juce::OutputStream& out)
{
    std::vector<MediaEntry> media;
    juce::String rpp;
    const auto nl = juce::String ("\n");
    const auto q = [] (const juce::String& s) { return "\"" + s.replace ("\"", "'") + "\""; };

    rpp << "<REAPER_PROJECT 0.1 \"6.0/PocketDAW\" 0" << nl;
    rpp << "  TEMPO " << num (bpm()) << " " << barMap().segments.front().numerator << " " << barMap().segments.front().denominator << nl;
    rpp << "  SAMPLERATE 48000 0 0" << nl;

    const auto all = tracks();
    const auto header = [&] (te::AudioTrack& t)
    {
        const auto c = t.getColour();
        // Reaper 색: 0x01000000 | (B<<16) | (G<<8) | R
        const auto peak = 0x01000000 | ((int) c.getBlue() << 16) | ((int) c.getGreen() << 8) | (int) c.getRed();
        rpp << "  <TRACK" << nl;
        rpp << "    NAME " << q (t.getName()) << nl;
        rpp << "    PEAKCOL " << peak << nl;
        rpp << "    VOLPAN " << num (juce::Decibels::decibelsToGain (volumeDb (t))) << " " << num (pan (t)) << " -1 -1 1" << nl;
        rpp << "    MUTESOLO " << (t.isMuted (false) ? 1 : 0) << " " << (t.isSolo (false) ? 2 : 0) << " 0" << nl;
    };
    for (auto* t : all)
    {
        header (*t);
        // 묶음은 폴더로: 1 = 여기서 연다, 2 -1 = 여기서 닫는다 (구성원은 묶음 바로 아래에 줄지어 있다)
        if (isStack (*t) && ! stackMembers (*t).isEmpty())
            rpp << "    ISBUS 1 1" << nl;
        else if (auto* group = stackOf (*t); group != nullptr && stackMembers (*group).getLast() == t)
            rpp << "    ISBUS 2 -1" << nl;

        for (auto* clip : t->getClips())
        {
            const auto start = clipStartBeat (*clip), length = clipLengthBeats (*clip);
            const auto pos = beatsToSeconds (start), len = beatsToSeconds (start + length) - pos;
            rpp << "    <ITEM" << nl;
            rpp << "      POSITION " << num (pos) << nl;
            rpp << "      LENGTH " << num (len) << nl;
            rpp << "      NAME " << q (clip->getName()) << nl;

            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
            {
                // MIDI 이벤트: "E 간격틱 상태 데이터1 데이터2" (16진수), 960틱/4분음표
                constexpr int ppq = 960;
                std::vector<std::tuple<int, int, int, int>> events; // tick, status, d1, d2
                const auto offset = start - clipContentStart (*midi);
                for (auto* n : midi->getSequence().getNotes())
                {
                    const auto s = juce::jmax (0.0, n->getStartBeat().inBeats() - offset);
                    const auto e = juce::jmin (length, n->getEndBeat().inBeats() - offset);
                    if (e - s < 1.0e-6)
                        continue; // 리전 밖으로 가려진 노트
                    events.push_back ({ juce::roundToInt (s * ppq), 0x90, n->getNoteNumber(), juce::jlimit (1, 127, n->getVelocity()) });
                    events.push_back ({ juce::roundToInt (e * ppq), 0x80, n->getNoteNumber(), 0 });
                }
                std::stable_sort (events.begin(), events.end(), [] (auto& a, auto& b)
                {
                    // 같은 시각이면 끔을 먼저
                    return std::get<0> (a) != std::get<0> (b) ? std::get<0> (a) < std::get<0> (b) : std::get<1> (a) < std::get<1> (b);
                });
                rpp << "      <SOURCE MIDI" << nl << "        HASDATA 1 " << ppq << " QN" << nl;
                int last = 0;
                const auto hex = [] (int v) { return juce::String::toHexString (v).paddedLeft ('0', 2); };
                for (auto& [tick, status, d1, d2] : events)
                {
                    rpp << "        E " << (tick - last) << " " << hex (status) << " " << hex (d1) << " " << hex (d2) << nl;
                    last = tick;
                }
                rpp << "        E " << juce::jmax (0, juce::roundToInt (length * ppq) - last) << " b0 7b 00" << nl;
                rpp << "      >" << nl;
            }
            else if (auto* audio = dynamic_cast<te::AudioClipBase*> (clip))
            {
                const auto f = audio->getOriginalFile();
                rpp << "      SOFFS " << num (audio->getPosition().getOffset().inSeconds()) << nl;
                rpp << "      VOLPAN " << num (juce::Decibels::decibelsToGain (audio->getGainDB())) << " 0 1 -1" << nl;
                rpp << "      <SOURCE " << (f.hasFileExtension ("wav") ? "WAVE" : f.hasFileExtension ("flac") ? "FLAC" : f.hasFileExtension ("ogg") ? "VORBIS" : "WAVE") << nl;
                rpp << "        FILE " << q (mediaPath (media, f)) << nl;
                rpp << "      >" << nl;
            }
            rpp << "    >" << nl;
        }
        rpp << "  >" << nl;
    }
    for (const auto& [which, bus] : usedBuses()) // 함께 쓰는 울림: 트랙들이 보낸 것을 받는 트랙
    {
        header (*bus);
        for (int i = 0; i < all.size(); ++i)
            if (sendsTo (*all[i], which)) // 몇 번째 트랙에서, 0 = 페이더 뒤, 크기, 가운데 …
                rpp << "    AUXRECV " << i << " 0 " << num (busSend (*all[i], which)) << " 0 0 0 0 0 0 -1:U 0 -1 ''" << nl;
        rpp << "  >" << nl;
    }
    rpp << ">" << nl;

    const auto name = juce::File::createLegalFileName (projectName().isNotEmpty() ? projectName() : juce::String ("PocketDAW")) + ".rpp";
    std::vector<std::pair<juce::String, juce::String>> texts { { name, rpp } };
    return writeZip (out, texts, media);
}

} // namespace pd
