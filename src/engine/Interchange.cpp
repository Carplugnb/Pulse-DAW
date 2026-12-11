// 파일 주고받기: MIDI 파일 가져오기·내보내기, 오디오 파일 가져오기 (오디오 트랙)
#include "Session.h"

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

    /** 가져오기 전에 이름에 따라 고를 4OSC 프리셋. */
    InstrumentPreset presetForName (const juce::String& name, int lowestNote)
    {
        const auto n = name.toLowerCase();
        if (n.contains ("bass") || n.contains (juce::String::fromUTF8 ("베이스")) || lowestNote < 40)
            return InstrumentPreset::bass;
        if (n.contains ("pad") || n.contains ("string") || n.contains ("choir"))
            return InstrumentPreset::pad;
        if (n.contains ("lead") || n.contains ("melody") || n.contains ("vocal") || n.contains ("synth"))
            return InstrumentPreset::lead;
        if (n.contains ("pluck") || n.contains ("guitar") || n.contains ("arp"))
            return InstrumentPreset::pluck;
        return InstrumentPreset::keys;
    }

    juce::String uniqueName (const juce::String& base, const juce::StringArray& taken)
    {
        if (! taken.contains (base))
            return base;
        for (int i = 2;; ++i)
            if (! taken.contains (base + " " + juce::String (i)))
                return base + " " + juce::String (i);
    }
}

//==============================================================================
int Session::importMidi (juce::InputStream& in, const juce::String& fileName, double atBeat)
{
    juce::MidiFile file;
    int fileType = 1;
    if (! file.readFrom (in, true, &fileType))
        return 0;

    const auto tpq = (double) file.getTimeFormat();
    if (tpq <= 0) // SMPTE 시간 형식은 쓰는 곳이 거의 없어 받지 않는다
        return 0;

    // 비어 있는 프로젝트면 파일의 첫 템포를 따른다
    bool emptyProject = true;
    for (auto* t : tracks())
        emptyProject = emptyProject && t->getClips().isEmpty();

    juce::MidiMessageSequence tempos;
    file.findAllTempoEvents (tempos);
    double fileBpm = 0;
    for (auto* e : tempos)
        if (e->message.isTempoMetaEvent())
        {
            fileBpm = 60.0 / e->message.getTempoSecondsPerQuarterNote();
            break;
        }

    // 첫 박자표 (FF 58)
    int fileSigNum = 0, fileSigDen = 4;
    for (int t = 0; t < file.getNumTracks() && fileSigNum == 0; ++t)
        for (auto* e : *file.getTrack (t))
            if (e->message.isTimeSignatureMetaEvent())
            {
                int n = 4, d = 4;
                e->message.getTimeSignatureInfo (n, d);
                if (n >= 1 && n <= 32 && (d == 2 || d == 4 || d == 8 || d == 16))
                {
                    fileSigNum = n;
                    fileSigDen = d;
                }
                break;
            }

    int created = 0;
    batch ("Import MIDI", [&]
    {
        if (emptyProject && fileBpm >= 20.0 && fileBpm <= 400.0)
            setBpm (std::round (fileBpm * 100.0) / 100.0);
        if (emptyProject && fileSigNum > 0)
        {
            auto* sig = edit_->tempoSequence.getTimeSig (0);
            sig->numerator = fileSigNum;
            sig->denominator = fileSigDen;
        }

        // 타입 0 파일은 채널별로 나눠 트랙을 만든다
        std::vector<std::pair<juce::String, juce::MidiMessageSequence>> parts;
        for (int t = 0; t < file.getNumTracks(); ++t)
        {
            const auto& seq = *file.getTrack (t);
            const auto name = trackNameOf (seq);
            std::map<int, juce::MidiMessageSequence> byChannel;
            for (auto* e : seq)
                if (e->message.isNoteOnOrOff())
                    byChannel[e->message.getChannel()].addEvent (e->message);

            for (auto& [channel, notes] : byChannel)
            {
                juce::String label = name;
                if (label.isEmpty() || byChannel.size() > 1)
                    label = (channel == 10 ? juce::String ("Drums")
                                           : (name.isNotEmpty() ? name : fileName.upToLastOccurrenceOf (".", false, false)))
                            + (byChannel.size() > 1 && channel != 10 ? " " + juce::String (channel) : juce::String());
                parts.push_back ({ label, notes });
            }
        }

        juce::StringArray taken;
        for (auto* t : tracks())
            taken.add (t->getName());

        for (auto& [label, notes] : parts)
        {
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
            auto* track = addInstrumentTrack (presetForName (label, lowest), name);
            if (track == nullptr)
                continue;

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
                    seq.addNote (e->message.getNoteNumber(), beatPos (atBeat + on - from), beatLen (juce::jmax (1.0 / 64.0, off - on)),
                                 e->message.getVelocity(), 0, &undoManager());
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
        auto tempo = juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / bpm()));
        tempo.setTimeStamp (0);
        conductor.addEvent (tempo);
        auto sig = juce::MidiMessage::timeSignatureMetaEvent (timeSigNumerator(), timeSigDenominator());
        sig.setTimeStamp (0);
        conductor.addEvent (sig);
        file.addTrack (conductor);
    }

    const auto addClip = [&] (juce::MidiMessageSequence& seq, te::MidiClip& clip, double offsetBeats, int channel)
    {
        const auto clipStart = clipStartBeat (clip);
        const auto clipEnd = clipStart + clipLengthBeats (clip);
        for (auto* n : clip.getSequence().getNotes())
        {
            const auto start = clipStart + n->getStartBeat().inBeats();
            if (start >= clipEnd - 1.0e-9)
                continue; // 클립 밖으로 잘린 노트
            const auto end = juce::jmin (clipEnd, start + n->getLengthBeats().inBeats());
            auto on = juce::MidiMessage::noteOn (channel, n->getNoteNumber(), (juce::uint8) juce::jlimit (1, 127, n->getVelocity()));
            auto off = juce::MidiMessage::noteOff (channel, n->getNoteNumber());
            on.setTimeStamp (std::round ((start - offsetBeats) * ticksPerQuarter));
            off.setTimeStamp (std::round ((end - offsetBeats) * ticksPerQuarter));
            seq.addEvent (on);
            seq.addEvent (off);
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
            if (track == nullptr)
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

void Session::moveTrack (te::AudioTrack& track, int delta)
{
    const auto all = tracks();
    const auto index = all.indexOf (&track);
    const auto target = index + delta;
    if (index < 0 || delta == 0 || ! juce::isPositiveAndBelow (target, all.size()))
        return;

    newTransaction ("Move track");
    // 앞에 올 트랙: 위로 가면 target-1, 아래로 가면 target 자리의 트랙
    te::Track* preceding = delta < 0 ? (target > 0 ? all[target - 1] : nullptr) : all[target];
    edit_->moveTrack (&track, te::TrackInsertPoint (nullptr, preceding));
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

te::WaveAudioClip* Session::importAudio (juce::InputStream& in, const juce::String& fileName, double atBeat, te::AudioTrack* into)
{
    lastImportError_.clear();
    auto folder = audioFolder();
    folder.createDirectory();

    const auto base = juce::File::createLegalFileName (fileName.isNotEmpty() ? fileName : juce::String ("audio.wav"));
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

    // WAV·AIFF가 아니면(MP3·OGG·FLAC, 확장자 없는 것) WAV로 풀어 둔다.
    // 압축 파일은 엔진이 따로 풀어 두는 과정(프록시)을 거쳐야 해서 재생·내보내기가 늦거나 멈출 수 있고,
    // 폰에서는 매번 푸는 것보다 메모리 매핑되는 WAV가 가볍다.
    const auto ext = target.getFileExtension().toLowerCase();
    te::AudioFile af (engine_, target);
    if (! af.isValid() || ! (ext == ".wav" || ext == ".aif" || ext == ".aiff"))
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        // 이름에 확장자가 없을 수도 있어서(안드로이드 content://) 내용을 보고 형식을 찾는다
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (std::make_unique<juce::FileInputStream> (target)));
        if (reader == nullptr || reader->lengthInSamples <= 0)
        {
            target.deleteFile();
            lastImportError_ = juce::String::fromUTF8 ("읽을 수 없는 오디오 형식이에요 (WAV·AIFF·FLAC·OGG·MP3를 쓸 수 있어요).");
            return nullptr;
        }

        auto wavOut = folder.getNonexistentChildFile (target.getFileNameWithoutExtension(), ".wav", false);
        {
            juce::WavAudioFormat fmt;
            auto stream = std::make_unique<juce::FileOutputStream> (wavOut);
            const auto channels = (int) juce::jmin (2u, reader->numChannels);
            const auto bits = 24;
            std::unique_ptr<juce::AudioFormatWriter> writer (stream->openedOk()
                ? fmt.createWriterFor (stream.get(), reader->sampleRate, (unsigned int) channels, bits, {}, 0) : nullptr);
            if (writer == nullptr)
            {
                wavOut.deleteFile();
                target.deleteFile();
                lastImportError_ = juce::String::fromUTF8 ("오디오를 변환하지 못했어요.");
                return nullptr;
            }
            stream.release(); // 이제 writer가 스트림을 가진다
            writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples);
        }
        reader.reset();
        target.deleteFile();
        target = wavOut;
    }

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
        auto* track = into;
        if (track == nullptr)
        {
            const auto existing = tracks();
            auto t = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
            if (t == nullptr)
                return;
            track = t.get();
            track->setName (juce::File (base).getFileNameWithoutExtension());
            track->setColour (juce::Colour (0xff3f9de0)); // Logic의 오디오 리전처럼 파란색
            track->state.setProperty ("pocketdawAudio", true, nullptr);
        }

        const auto start = te::TimePosition::fromSeconds (beatsToSeconds (juce::jmax (0.0, atBeat)));
        const auto length = te::TimeDuration::fromSeconds (file.getLength());
        auto clip = track->insertWaveClip (juce::File (base).getFileNameWithoutExtension(), target,
                                           te::ClipPosition { te::TimeRange (start, length), te::TimeDuration() }, false);
        result = clip.get();
        if (result != nullptr)
            select (track, result);
    });

    return result;
}

} // namespace pd
