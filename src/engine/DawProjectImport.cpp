// 다른 DAW 의 곡(DAWproject)을 새 프로젝트로 연다. 파일을 읽고 푸는 일은 DawProject.cpp 가 한다.
#include "DawProject.h"
#include "PerfLog.h"
#include "Presets.h"
#include "Session.h"
#include "SessionInternal.h"
#include "Sounds.h"
#include "../plugins/BuiltIns.h"

namespace pd
{

namespace
{
    juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    /** 우리 안에도 있는 신스: 상태를 그대로 넣으면 같은 소리가 난다 (이 판에 들어 있을 때만) */
    juce::String ownSynth (const juce::String& device)
    {
        const auto name = device.toLowerCase().trim();
        const juce::String id = name == "vital" || name == "vitalium" || name == "vial" ? "vial" : name == "dexed" ? "dexed" : name == "ob-xf" ? "obxf" : "";
        return findBuiltIn (id) != nullptr ? id : juce::String();
    }

    bool looksLikeDrums (const juce::String& name)
    {
        for (const auto* word : { "drum", "beat", "kit", "perc", "battery" })
            if (name.containsIgnoreCase (word))
                return true;
        for (const auto* word : { "드럼", "비트", "타악" })
            if (name.contains (u8 (word)))
                return true;
        return false;
    }

    std::vector<Session::AutoPoint> curveOf (const std::vector<dawproject::Point>& points, bool volume)
    {
        const auto value = [volume] (double v) { return volume ? te::decibelsToVolumeFaderPosition ((float) v) : (float) (0.5 + 0.5 * v); };
        std::vector<Session::AutoPoint> out;
        for (size_t i = 0; i < points.size(); ++i)
        {
            out.push_back ({ points[i].beat, value (points[i].value), 0.0f });
            // 그대로 있다가 바뀌는 값: 다음 점 바로 앞에 같은 값을 하나 더
            if (points[i].hold && i + 1 < points.size() && points[i + 1].beat - points[i].beat > 0.01 && std::abs (points[i + 1].value - points[i].value) > 1.0e-6)
                out.push_back ({ points[i + 1].beat - 1.0 / 480.0, value (points[i].value), 0.0f });
        }
        return out;
    }
}

int Session::importDawProject (const juce::File& archive, juce::String& report)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pulse-daw", {}, false);
    const auto bundle = dawproject::unpack (archive, folder, report);
    const auto tracks = bundle.has_value() ? importDawProject (*bundle, archive.getFileNameWithoutExtension(), report) : 0;
    folder.deleteRecursively();
    return tracks;
}

int Session::importDawProject (const dawproject::Bundle& bundle, const juce::String& name, juce::String& report)
{
    PD_PERF ("session.importDawProject");
    const auto& song = bundle.song;
    const ScopedNotifyOnce once (*this);

    newProject (ProjectTemplate::empty);
    for (auto* t : tracks()) // 새 프로젝트의 건반 트랙은 지운다
        deleteTrack (*t);
    for (int i = 1; i < 100; ++i)
        if (renameProject (currentFile(), i == 1 ? name : name + " " + juce::String (i)))
            break;

    // 빠르기 · 박자표 · 마커
    auto& tempo = edit_->tempoSequence;
    const auto& points = song.tempo.points();
    setBpm (juce::jlimit (20.0, 400.0, points.front().value));
    for (size_t i = 1; i < points.size(); ++i)
        tempo.insertTempo (beatPos (points[i].beat), juce::jlimit (20.0, 400.0, points[i].value), 1.0f);
    for (int i = 0; i < tempo.getNumTempos() && i < (int) points.size(); ++i)
        tempo.getTempo (i)->setCurve (points[(size_t) i].hold ? 1.0f : 0.0f);
    for (const auto& s : song.signatures)
        if (s.beat < 0.01)
            setTimeSignatureAt (0, s.numerator, s.denominator);
        else
            addTimeSignature (s.beat + 0.01, s.numerator, s.denominator); // 그 박이 든 마디부터
    for (const auto& m : song.markers)
        addMarker (m.beat, m.name);

    const auto media = audioFolder();
    std::map<juce::String, juce::File> placed; // 푼 파일 → 프로젝트의 파일 (여러 리전이 한 파일을 쓴다)
    const auto fileFor = [&] (const juce::String& path) -> juce::File
    {
        if (path.isEmpty())
            return {};
        auto& target = placed[path];
        if (target == juce::File())
        {
            const juce::File ready (path);
            media.createDirectory();
            target = media.getNonexistentChildFile (ready.getFileNameWithoutExtension(), ready.getFileExtension().toLowerCase(), false);
            if (! ready.moveFileTo (target) && ! ready.copyFileTo (target))
                target = juce::File();
        }
        return target;
    };

    juce::StringArray replaced, dropped = song.dropped, taken;
    std::vector<juce::Array<te::AudioTrack*>> members (song.groups.size());
    int index = 0;
    auto shared = false;
    const auto applyStrip = [&] (te::AudioTrack& track, const dawproject::Strip& s)
    {
        setVolumeDb (track, s.volumeDb, false);
        setPan (track, s.pan, false);
        track.setMute (s.mute);
        track.setSolo (s.solo);
        setBusSend (track, Bus::reverb, s.room, false);
        setBusSend (track, Bus::delay, s.echo, false);
        shared = shared || s.room > 0.0f || s.echo > 0.0f;
        if (auto* fader = track.getVolumePlugin())
            for (const auto& [curve, volume] : { std::pair { &s.volume, true }, std::pair { &s.panning, false } })
                if (curve->size() > 1)
                    writeAutomationRangeFor ((volume ? fader->volParam : fader->panParam).get(), 0.0, curve->back().beat, curveOf (*curve, volume), false);
    };
    batch ("Import song", [&]
    {
        const auto finish = [&] (te::AudioTrack& track, const dawproject::Track& t)
        {
            track.setColour (t.colour.isTransparent() ? trackPaletteColour (index) : t.colour);
            ++index;
            applyStrip (track, t);
            if (juce::isPositiveAndBelow (t.groupIndex, (int) members.size()))
                members[(size_t) t.groupIndex].add (&track);
        };
        const auto look = [&] (te::Clip& clip, juce::Colour colour, bool muted)
        {
            if (! colour.isTransparent())
                setClipColour (clip, colour);
            if (muted)
                setClipMuted (clip, true);
        };

        for (const auto& t : song.tracks)
        {
            juce::String instrument;
            const dawproject::Device* own = nullptr;
            for (const auto& d : t.devices)
            {
                if (d.instrument && instrument.isEmpty())
                {
                    instrument = d.name;
                    own = ownSynth (d.name).isNotEmpty() ? &d : nullptr;
                    if (own == nullptr)
                        replaced.addIfNotAlreadyThere (d.name);
                }
                else
                    dropped.addIfNotAlreadyThere (d.name);
            }

            // 노트가 있거나, 악기는 있는데 비어 있는 트랙: 악기 트랙
            if (! t.midi.empty() || (t.audio.empty() && instrument.isNotEmpty()))
            {
                int lowest = 127;
                for (const auto& part : t.midi)
                    for (const auto& n : part.notes)
                        lowest = juce::jmin (lowest, n.key);
                const auto trackName = uniqueName (t.name, taken);
                const auto hint = t.name + " " + instrument;
                auto* track = own != nullptr ? addBuiltInTrack (ownSynth (own->name), trackName)
                            : looksLikeDrums (hint) ? addBuiltInTrack ("drums", trackName)
                                                    : addSoundTrack (soundForName (hint, lowest), trackName);
                if (track == nullptr)
                    continue;
                taken.add (trackName);
                if (own != nullptr && own->state.isNotEmpty())
                    restoreSynth (*track, juce::File (own->state));
                for (const auto& part : t.midi)
                {
                    const te::TimeRange range (te::TimePosition::fromSeconds (beatsToSeconds (part.start)), te::TimePosition::fromSeconds (beatsToSeconds (part.start + part.length)));
                    auto clip = track->insertMIDIClip (part.name.isNotEmpty() ? part.name : trackName, range, nullptr);
                    if (clip == nullptr)
                        continue;
                    for (const auto& n : part.notes)
                        clip->getSequence().addNote (n.key, beatPos (n.start), beatLen (n.length), juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f)), 0, nullptr);
                    look (*clip, part.colour, part.muted);
                }
                finish (*track, t);
            }

            // 소리가 있거나 아무것도 없는 트랙: 오디오 트랙 (한 줄에 둘 다 있으면 오디오는 그 아래 줄로)
            if (! t.audio.empty() || (t.midi.empty() && instrument.isEmpty()))
            {
                auto* track = addAudioTrack();
                if (track == nullptr)
                    continue;
                const auto trackName = uniqueName (t.midi.empty() ? t.name : t.name + u8 (" 오디오"), taken);
                taken.add (trackName);
                track->setName (trackName);
                for (const auto& part : t.audio)
                    if (const auto file = fileFor (part.path); file.existsAsFile())
                        if (auto* clip = placeWarped (*track, part, file))
                            look (*clip, part.colour, part.muted);
                finish (*track, t);
            }
        }
    });

    // 폴더 트랙은 묶음으로
    for (size_t i = 0; i < members.size(); ++i)
        if (! members[i].isEmpty())
            if (auto* stack = createStack (members[i], song.groups[i].name))
            {
                if (! song.groups[i].colour.isTransparent())
                    stack->setColour (song.groups[i].colour);
                applyStrip (*stack, song.groups[i]);
            }

    select (tracks().getFirst(), nullptr);
    undoManager().clearUndoHistory();
    save();

    report = u8 ("트랙 ") + juce::String (index) + u8 ("개를 가져왔어요.");
    if (! replaced.isEmpty())
        report << u8 (" 이 기기에 없는 악기(") << replaced.joinIntoString (", ") << u8 (")는 비슷한 순정 소리로 바꿨어요.");
    if (! dropped.isEmpty())
        report << u8 (" 이펙트(") << dropped.joinIntoString (", ") << u8 (")는 가져오지 못했어요.");
    if (shared)
        report << u8 (" 함께 쓰던 울림은 Pulse 의 리버브 · 딜레이로 이었어요.");
    if (bundle.missingSounds > 0)
        report << u8 (" 소리 파일 ") << bundle.missingSounds << u8 ("개는 묶음 안에 없어서 빠졌어요.");
    if (song.averagedWarps > 0)
        report << u8 (" 박자를 잘게 맞춘 오디오 ") << song.averagedWarps << u8 ("개는 평균 빠르기로 놓았어요.");
    return index;
}

/** 오디오 리전 하나: 원래 빠르기거나, 파일의 빠르기를 알려 주고 곡의 빠르기를 따라가게 */
te::WaveAudioClip* Session::placeWarped (te::AudioTrack& track, const dawproject::AudioPart& part, const juce::File& file)
{
    const te::TimeRange range (te::TimePosition::fromSeconds (beatsToSeconds (part.start)), te::TimePosition::fromSeconds (beatsToSeconds (part.start + part.length)));
    auto clip = track.insertWaveClip (part.name, file, { range, te::TimeDuration::fromSeconds (part.offset) }, false);
    if (clip == nullptr)
        return nullptr;
    const auto mode = te::TimeStretcher::checkModeIsAvailable (te::TimeStretcher::defaultMode);
    if (part.secondsPerBeat > 0.0 && mode != te::TimeStretcher::disabled)
    {
        clip->setTimeStretchMode (mode);
        clip->getLoopInfo().setBpm (60.0 / part.secondsPerBeat, clip->getAudioFile().getInfo());
        clip->setAutoTempo (true);
        // 따라가는 리전의 오프셋은 늘인 뒤의 시간이다
        const auto offsetBeats = part.offset / part.secondsPerBeat;
        clip->setPosition ({ range, te::TimeDuration::fromSeconds (offsetBeats * 60.0 / bpmAt (part.start)) });
    }
    else
    {
        // 엔진이 파일의 루프 정보를 보고 따라가기를 켜 둘 수 있다
        clip->setAutoTempo (false);
        clip->setPosition ({ range, te::TimeDuration::fromSeconds (part.offset) });
    }
    if (part.fadeIn > 0.0 || part.fadeOut > 0.0)
        setClipFades (*clip, part.fadeIn, part.fadeOut, false);
    return clip.get();
}

/** 다른 DAW 가 저장한 신스의 상태를 우리 안의 같은 신스에 넣는다. 못 넣으면 기본 소리 그대로. */
void Session::restoreSynth (te::AudioTrack& track, const juce::File& preset)
{
    juce::MemoryBlock data;
    auto* plugin = instrumentOf (track);
    if (plugin == nullptr || ! preset.loadFileAsData (data))
        return;
    const auto state = dawproject::juceStateOf (data);
    auto* wrapped = dynamic_cast<WrappedProcessor*> (presets::instanceOf (*plugin));
    if (state.isEmpty() || wrapped == nullptr)
        return;
    wrapped->inner().setStateInformation (state.getData(), (int) state.getSize());
    plugin->flushPluginStateToValueTree();
}

} // namespace pd
