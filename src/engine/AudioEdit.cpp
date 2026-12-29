#include "Session.h"
#include "PerfLog.h"
#include "StretchNow.h"

namespace pd
{

// 오디오 리전 편집: 노멀라이즈 · 뒤집기 · 음높이 · 속도 · 템포 따라가기 · 그 자리에서 오디오로(바운스).
// 원본 파일은 건드리지 않는다 (리전 게인·속도·피치 같은 리전의 값만 바꾼다). 모두 되돌리기 한 번.

static te::TimeStretcher::Mode stretchMode()
{
    return te::TimeStretcher::checkModeIsAvailable (te::TimeStretcher::defaultMode);
}

/** 늘이고 줄이거나 음높이를 바꾸려면 타임 스트레치가 켜져 있어야 한다 (꺼져 있으면 속도를 바꿀 때 음높이도 따라 바뀐다). */
static void ensureStretch (te::AudioClipBase& clip)
{
    if (clip.getTimeStretchMode() == te::TimeStretcher::disabled)
        clip.setTimeStretchMode (stretchMode());
}

std::optional<float> Session::normaliseClip (te::AudioClipBase& clip)
{
    const auto file = clip.getAudioFile().getFile();
    std::unique_ptr<juce::AudioFormatReader> reader (engine_.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return std::nullopt;

    // 리전이 실제로 들려주는 파일 구간 (템포를 따라가거나 반복하는 리전은 파일 전체로 본다: 조금 덜 키울 뿐 넘치지는 않는다)
    juce::int64 from = 0, to = reader->lengthInSamples;
    if (! clip.getAutoTempo() && ! clip.isLooping())
    {
        const auto speed = clip.getSpeedRatio();
        const auto pos = clip.getPosition();
        from = juce::jlimit ((juce::int64) 0, to, (juce::int64) (pos.getOffset().inSeconds() * speed * reader->sampleRate));
        to = juce::jlimit (from, to, (juce::int64) ((pos.getOffset().inSeconds() + pos.getLength().inSeconds()) * speed * reader->sampleRate) + 1);
    }

    float peak = 0.0f;
    const auto channels = (int) juce::jmin (8u, reader->numChannels);
    std::vector<juce::Range<float>> levels ((size_t) channels);
    for (auto start = from; start < to; start += 1 << 20) // 큰 파일도 조금씩
    {
        const auto n = juce::jmin ((juce::int64) (1 << 20), to - start);
        reader->readMaxLevels (start, n, levels.data(), channels);
        for (const auto& range : levels)
            peak = juce::jmax (peak, std::abs (range.getStart()), std::abs (range.getEnd()));
    }
    if (peak < 1.0e-5f)
        return std::nullopt; // 소리가 없다

    const auto gain = juce::jlimit (-60.0f, 24.0f, -0.3f - juce::Decibels::gainToDecibels (peak));
    newTransaction ("Normalise region");
    clip.setGainDB (gain);
    return gain;
}

void Session::setClipReversed (te::AudioClipBase& clip, bool reversed)
{
    if (clip.getIsReversed() == reversed)
        return;
    newTransaction ("Reverse region");
    clip.setIsReversed (reversed);
}

void Session::setClipPitch (te::AudioClipBase& clip, float semitones)
{
    semitones = juce::jlimit (-24.0f, 24.0f, semitones);
    if (juce::approximatelyEqual (clip.getPitchChange(), semitones))
        return;
    newTransaction ("Region pitch");
    ensureStretch (clip);
    clip.setPitchChange (semitones);
}

double Session::clipSpeed (const te::AudioClipBase& clip) const { return clip.getSpeedRatio(); }

void Session::setClipSpeed (te::AudioClipBase& clip, double ratio)
{
    ratio = juce::jlimit (0.25, 4.0, ratio);
    const auto now = clip.getSpeedRatio();
    if (std::abs (now - ratio) < 1.0e-6)
        return;

    batch ("Region speed", [&]
    {
        // 템포를 따라가는 리전은 속도가 템포로 정해진다: 먼저 따라가기를 끈다
        if (clip.getAutoTempo())
            setClipFollowsTempo (clip, false);
        ensureStretch (clip);
        // 반 속도면 같은 소리가 두 배 길게: 리전 처음을 축으로 길이와 오프셋을 늘이고 속도를 낮춘다 (음높이는 그대로)
        clip.rescale (clip.getPosition().getStart(), clip.getSpeedRatio() / ratio);
    });
}

bool Session::clipFollowsTempo (const te::AudioClipBase& clip) const { return clip.getAutoTempo(); }

void Session::setClipFollowsTempo (te::AudioClipBase& clip, bool follow)
{
    if (clip.getAutoTempo() == follow)
        return;

    batch (follow ? "Follow tempo" : "Stop following tempo", [&]
    {
        const auto startBeat = clipStartBeat (clip);
        const auto lengthBeats = clipLengthBeats (clip);
        if (follow)
        {
            // 파일이 몇 BPM 으로 녹음됐는지 모르면, 지금 들리는 빠르기가 그대로이게 정한다 (지금 템포 ÷ 리전 속도)
            const auto info = clip.getAudioFile().getInfo();
            if (clip.getLoopInfo().getBpm (info) <= 0.0)
                clip.getLoopInfo().setBpm (bpmAt (startBeat) / juce::jmax (0.01, clip.getSpeedRatio()), info);
            ensureStretch (clip);
            clip.setAutoTempo (true);
        }
        else
        {
            clip.setAutoTempo (false);
        }
        // 어느 쪽이든 리전은 박 자리와 박 길이를 지킨다
        const auto start = te::TimePosition::fromSeconds (beatsToSeconds (startBeat));
        const auto end = te::TimePosition::fromSeconds (beatsToSeconds (startBeat + lengthBeats));
        auto pos = clip.getPosition();
        clip.setPosition ({ { start, end }, pos.getOffset() });
    });
}

//==============================================================================
juce::File Session::renderClipToTempFile (te::Clip& clip, bool usePlugins, double tailSeconds)
{
    return renderClipsToTempFile ({ &clip }, clipStartBeat (clip), clipStartBeat (clip) + clipLengthBeats (clip), usePlugins, tailSeconds);
}

juce::File Session::renderClipsToTempFile (const std::vector<te::Clip*>& clips, double startBeat, double endBeat, bool usePlugins, double tailSeconds)
{
    auto* track = clips.empty() ? nullptr : dynamic_cast<te::AudioTrack*> (clips.front()->getTrack());
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pulse-render-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + ".wav");
    if (track == nullptr)
        return temp;
    for (auto* c : clips)
        if (c->getClipSlot() != nullptr || c->getTrack() != track)
            return temp;
    const auto lengthBeats = endBeat - startBeat;
    const auto stack = stackOf (*track);

    // 렌더하는 동안만 (되돌리기 기록 없이): 이 트랙을 마스터로 바로 내보내고(묶음 효과는 따로), 뮤트·솔로를 푼다
    auto device = track->state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE);
    const auto oldOutput = device.isValid() ? device[te::IDs::name].toString() : juce::String();
    if (stack != nullptr && device.isValid())
        device.setProperty (te::IDs::name, te::DeviceManager::getDefaultAudioOutDeviceName (false), nullptr);
    const auto wasMuted = (bool) track->state.getProperty (te::IDs::mute, false);
    track->state.setProperty (te::IDs::mute, false, nullptr);
    std::vector<std::pair<te::Track*, bool>> soloed;
    for (auto* t : te::getAllTracks (*edit_))
        if (t->state.getProperty (te::IDs::solo, false))
        {
            soloed.push_back ({ t, true });
            t->state.setProperty (te::IDs::solo, false, nullptr);
        }

    {
        te::Renderer::Parameters r (*edit_);
        r.destFile = temp;
        r.audioFormat = engine_.getAudioFileFormatManager().getWavFormat();
        r.bitDepth = 24;
        const auto deviceRate = engine_.getDeviceManager().getSampleRate();
        r.sampleRateForAudio = deviceRate > 7000.0 ? deviceRate : 44100.0;
        r.blockSizeForAudio = 512;
        r.time = { te::TimePosition::fromSeconds (beatsToSeconds (startBeat)), te::TimePosition::fromSeconds (beatsToSeconds (startBeat + lengthBeats) + tailSeconds) };
        r.tracksToDo.setBit (te::getAllTracks (*edit_).indexOf (track));
        for (auto* c : clips)
            r.allowedClips.add (c);
        r.usePlugins = usePlugins;
        r.useMasterPlugins = false;
        r.checkNodesForAudio = false;
        if (usePlugins)
            addUnheardSources (r); // 다른 트랙을 듣고 눌리는 소리는 눌린 채로
        temp.deleteFile();
        for (auto* c : clips)
            makeStretchedCopy (*c);
        ScopedArrangementOnly arrangementOnly (*edit_);
        te::Renderer::renderToFile ("Render", r);
    }

    for (auto& [t, on] : soloed)
        t->state.setProperty (te::IDs::solo, on, nullptr);
    track->state.setProperty (te::IDs::mute, wasMuted, nullptr);
    if (stack != nullptr && device.isValid())
        device.setProperty (te::IDs::name, oldOutput, nullptr);
    edit_->restartPlayback();
    return temp;
}

te::WaveAudioClip* Session::bounceInPlace (te::Clip& clip)
{
    lastImportError_.clear();
    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    if (track == nullptr || isStack (*track))
        return nullptr;
    if (isPlaying())
        togglePlay();

    const auto startBeat = clipStartBeat (clip), lengthBeats = clipLengthBeats (clip);
    const auto clipId = clip.itemID;
    const auto trackId = track->itemID;
    const auto stack = stackOf (*track);

    // 리전 하나만, 이 트랙의 악기·이펙트·볼륨을 거쳐서. 악기 소리가 끝까지 울리게 2초를 더 받아 둔다 (리전 길이는 그대로)
    const auto temp = renderClipToTempFile (clip, true, 2.0);

    if (! temp.existsAsFile() || temp.getSize() < 100)
    {
        temp.deleteFile();
        lastImportError_ = juce::String::fromUTF8 ("오디오로 만들지 못했어요.");
        return nullptr;
    }

    te::WaveAudioClip* result = nullptr;
    batch ("Bounce in place", [&]
    {
        auto* source = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, trackId));
        auto* original = te::findClipForID (*edit_, clipId);
        if (source == nullptr || original == nullptr)
            return;

        // 바로 아래 새 오디오 트랙 (묶음 안이면 같은 묶음에)
        auto inserted = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, source), nullptr);
        if (inserted == nullptr)
            return;
        auto* bounced = inserted.get();
        juce::StringArray taken;
        for (auto* t : tracks())
            taken.add (t->getName());
        auto name = source->getName() + " Bounce";
        for (int i = 2; taken.contains (name); ++i)
            name = source->getName() + " Bounce " + juce::String (i);
        bounced->setName (name);
        bounced->setColour (source->getColour());
        bounced->state.setProperty ("pocketdawAudio", true, &undoManager());
        if (stack != nullptr)
        {
            bounced->state.setProperty ("pdStackParent", stack->itemID.toVar(), &undoManager());
            bounced->getOutput().setOutputToTrack (stack);
        }

        juce::FileInputStream in (temp);
        if (in.openedOk())
            result = importAudio (in, original->getName() + " bounce.wav", startBeat, bounced);
        if (result != nullptr)
        {
            // 리전 길이는 원래대로 (뒤에 받아 둔 울림은 리전 끝을 늘이면 들린다)
            result->setEnd (te::TimePosition::fromSeconds (beatsToSeconds (startBeat + lengthBeats)), true);
            result->setName (original->getName());
            // 함께 쓰는 울림으로 보내던 만큼 그대로 보낸다 (볼륨 뒤에서 갈라지는 소리라 만든 오디오에는 담기지 않는다)
            for (const auto which : buses())
                if (const auto amount = busSend (*source, which); amount > 0.0f)
                    setBusSend (*bounced, which, amount, false);
            original->setMuted (true);
            select (bounced, result);
        }
    });
    temp.deleteFile();
    if (result == nullptr && lastImportError_.isEmpty())
        lastImportError_ = juce::String::fromUTF8 ("오디오로 만들지 못했어요.");
    edit_->getTransport().ensureContextAllocated();
    return result;
}

//==============================================================================
juce::String Session::canJoinClips (const std::vector<te::Clip*>& clips) const
{
    if (clips.size() < 2)
        return juce::String::fromUTF8 ("합칠 리전을 둘 이상 골라 주세요.");
    auto* track = clips.front()->getTrack();
    const auto midi = dynamic_cast<te::MidiClip*> (clips.front()) != nullptr;
    for (auto* c : clips)
    {
        if (c->getTrack() != track)
            return juce::String::fromUTF8 ("같은 트랙의 리전만 합칠 수 있어요.");
        if (c->getClipSlot() != nullptr)
            return juce::String::fromUTF8 ("Loop Grid 칸의 리전은 합칠 수 없어요.");
        if ((dynamic_cast<te::MidiClip*> (c) != nullptr) != midi || (! midi && dynamic_cast<te::WaveAudioClip*> (c) == nullptr))
            return juce::String::fromUTF8 ("MIDI 리전끼리, 오디오 리전끼리만 합칠 수 있어요.");
        if (midi && isSessionPlayer (*c))
            return juce::String::fromUTF8 ("Pulse Band 리전은 합칠 수 없어요.");
    }
    if (auto* t = dynamic_cast<te::AudioTrack*> (track); t == nullptr || isStack (*t))
        return juce::String::fromUTF8 ("이 트랙에서는 합칠 수 없어요.");
    return {};
}

te::Clip* Session::joinClips (std::vector<te::Clip*> clips)
{
    lastImportError_ = canJoinClips (clips);
    if (lastImportError_.isNotEmpty())
        return nullptr;
    PD_PERF ("session.joinClips");
    std::sort (clips.begin(), clips.end(), [this] (te::Clip* a, te::Clip* b) { return clipStartBeat (*a) < clipStartBeat (*b); });

    auto* track = dynamic_cast<te::AudioTrack*> (clips.front()->getTrack());
    const auto trackId = track->itemID;
    const auto name = clips.front()->getName();
    const auto colour = clipColour (*clips.front());
    double startBeat = 1.0e12, endBeat = 0.0;
    for (auto* c : clips)
    {
        startBeat = std::min (startBeat, clipStartBeat (*c));
        endBeat = std::max (endBeat, clipStartBeat (*c) + clipLengthBeats (*c));
    }

    // MIDI: 음표를 한 리전으로 (빈 틈은 그대로 빈 채로)
    if (dynamic_cast<te::MidiClip*> (clips.front()) != nullptr)
    {
        te::Clip* result = nullptr;
        batch ("Join regions", [&]
        {
            juce::Array<te::MidiClip*> midi;
            for (auto* c : clips)
                midi.add (static_cast<te::MidiClip*> (c));
            if (! te::mergeMidiClips (midi).wasOk())
                return;
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, trackId)))
                for (auto* c : t->getClips())
                    if (dynamic_cast<te::MidiClip*> (c) != nullptr && std::abs (clipStartBeat (*c) - startBeat) < 1.0e-6
                        && std::abs (clipStartBeat (*c) + clipLengthBeats (*c) - endBeat) < 1.0e-6)
                        result = c;
            if (result != nullptr)
            {
                result->setName (name);
                setClipColour (*result, colour);
                select (track, result);
            }
        });
        if (result == nullptr)
            lastImportError_ = juce::String::fromUTF8 ("리전을 합치지 못했어요.");
        return result;
    }

    // 오디오: 고른 리전만 (이펙트 없이, 리전 게인·페이드·음높이는 들리는 그대로) 한 파일로 렌더해 그 자리에 놓는다
    if (isPlaying())
        togglePlay();
    const auto temp = renderClipsToTempFile (clips, startBeat, endBeat, false, 0.0);
    if (! temp.existsAsFile() || temp.getSize() < 100)
    {
        temp.deleteFile();
        lastImportError_ = juce::String::fromUTF8 ("리전을 합치지 못했어요.");
        return nullptr;
    }

    std::vector<te::EditItemID> ids;
    for (auto* c : clips)
        ids.push_back (c->itemID);
    te::WaveAudioClip* result = nullptr;
    batch ("Join regions", [&]
    {
        for (const auto& id : ids)
            if (auto* c = te::findClipForID (*edit_, id))
            {
                if (c->itemID == selectedClipId_)
                    selectedClipId_ = {};
                c->removeFromParent();
            }
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, trackId));
        juce::FileInputStream in (temp);
        if (t != nullptr && in.openedOk())
            result = importAudio (in, name + " join.wav", startBeat, t);
        if (result != nullptr)
        {
            result->setEnd (te::TimePosition::fromSeconds (beatsToSeconds (endBeat)), true);
            result->setName (name);
            setClipColour (*result, colour);
        }
    });
    temp.deleteFile();
    notifySelection();
    if (result == nullptr && lastImportError_.isEmpty())
        lastImportError_ = juce::String::fromUTF8 ("리전을 합치지 못했어요.");
    return result;
}

//==============================================================================
// 리전 파라미터 (원래 노트 · 파일은 그대로): MIDI 세기 더하기 · 조옮김 · 딜레이 · 비파괴 퀀타이즈(강도), 오디오 미세 조정
static const char* const quantizeTypeFor[] = { "(none)", "1 beat", "1/2 beat", "1/4 beat", "1/8 beat", "1/3 beat", "1/6 beat" };

juce::StringArray Session::regionQuantizeNames()
{
    return { juce::String::fromUTF8 ("끄기"), "1/4", "1/8", "1/16", "1/32", juce::String::fromUTF8 ("1/8 셋잇단"), juce::String::fromUTF8 ("1/16 셋잇단") };
}

Session::ClipPlayParams Session::clipPlayParams (const te::Clip& clip) const
{
    ClipPlayParams p;
    p.velocity = clip.state.getProperty (idVelocityOffset, 0);
    p.transpose = clip.state.getProperty (idPlayTranspose, 0);
    p.delayMs = clip.state.getProperty (idDelayMs, 0.0);
    if (auto* midi = dynamic_cast<const te::MidiClip*> (&clip))
    {
        const auto& q = midi->getQuantisation();
        const auto type = q.getType (false);
        for (int i = 0; i < (int) std::size (quantizeTypeFor); ++i)
            if (type == quantizeTypeFor[i])
                p.quantize = i;
        if (! q.isEnabled())
            p.quantize = 0;
        p.strength = q.getProportion();
    }
    if (auto* audio = dynamic_cast<const te::AudioClipBase*> (&clip))
    {
        const auto pitch = audio->getPitchChange();
        p.fineCents = juce::roundToInt ((pitch - std::round (pitch)) * 100.0f);
    }
    return p;
}

Session::TrackPlayParams Session::trackPlayParams (const te::Track& t) const
{
    TrackPlayParams p;
    p.transpose = t.state.getProperty (idTrackTranspose, 0);
    p.velocity = t.state.getProperty (idTrackVelocity, 0);
    p.keyLow = t.state.getProperty (idKeyLow, 0);
    p.keyHigh = t.state.getProperty (idKeyHigh, 127);
    return p;
}

void Session::setTrackPlayParams (te::AudioTrack& track, const TrackPlayParams& wanted)
{
    auto p = wanted;
    p.transpose = juce::jlimit (-36, 36, p.transpose);
    p.velocity = juce::jlimit (-99, 99, p.velocity);
    p.keyLow = juce::jlimit (0, 127, p.keyLow);
    p.keyHigh = juce::jlimit (p.keyLow, 127, p.keyHigh);
    const auto now = trackPlayParams (track);
    if (p.transpose == now.transpose && p.velocity == now.velocity && p.keyLow == now.keyLow && p.keyHigh == now.keyHigh)
        return;
    // 슬라이더를 끄는 동안은 한 단계로
    if (undoManager().getUndoDescription() != trackParamsTransaction || lastTrackParamsTrack_ != track.itemID
        || juce::Time::getMillisecondCounterHiRes() - lastTrackParamsMs_ > 1500.0)
        newTransaction (trackParamsTransaction.toRawUTF8()); // 묶음(batch) 안에서는 묶음의 한 단계로
    lastTrackParamsTrack_ = track.itemID;
    lastTrackParamsMs_ = juce::Time::getMillisecondCounterHiRes();
    auto* um = &undoManager();
    auto setOrRemove = [&] (const juce::Identifier& id, int value, int byDefault)
    {
        if (value == byDefault)
            track.state.removeProperty (id, um);
        else
            track.state.setProperty (id, value, um);
    };
    setOrRemove (idTrackTranspose, p.transpose, 0);
    setOrRemove (idTrackVelocity, p.velocity, 0);
    setOrRemove (idKeyLow, p.keyLow, 0);
    setOrRemove (idKeyHigh, p.keyHigh, 127);
    if (edit_ != nullptr)
        edit_->restartPlayback();
}

void Session::setClipPlayParams (te::Clip& clip, const ClipPlayParams& wanted)
{
    const auto now = clipPlayParams (clip);
    auto p = wanted;
    p.velocity = juce::jlimit (-99, 99, p.velocity);
    p.transpose = juce::jlimit (-36, 36, p.transpose);
    p.delayMs = juce::jlimit (-200.0, 200.0, p.delayMs);
    p.quantize = juce::jlimit (0, (int) std::size (quantizeTypeFor) - 1, p.quantize);
    p.strength = juce::jlimit (0.0f, 1.0f, p.strength);
    p.fineCents = juce::jlimit (-50, 50, p.fineCents);
    if (p.velocity == now.velocity && p.transpose == now.transpose && std::abs (p.delayMs - now.delayMs) < 0.01 && p.quantize == now.quantize
        && std::abs (p.strength - now.strength) < 1.0e-4f && p.fineCents == now.fineCents)
        return;

    // 슬라이더를 끄는 동안은 한 단계로 (같은 리전 · 같은 이름이면 이어 붙인다)
    if (undoManager().getUndoDescription() != regionParamsTransaction || lastRegionParamsClip_ != clip.itemID
        || juce::Time::getMillisecondCounterHiRes() - lastRegionParamsMs_ > 1500.0)
        newTransaction (regionParamsTransaction.toRawUTF8());
    lastRegionParamsClip_ = clip.itemID;
    lastRegionParamsMs_ = juce::Time::getMillisecondCounterHiRes();
    auto* um = &undoManager();

    auto setOrRemove = [&] (const juce::Identifier& id, const juce::var& value, bool isDefault)
    {
        if (isDefault)
            clip.state.removeProperty (id, um);
        else
            clip.state.setProperty (id, value, um);
    };
    if (auto* midi = dynamic_cast<te::MidiClip*> (&clip))
    {
        setOrRemove (idVelocityOffset, p.velocity, p.velocity == 0);
        setOrRemove (idPlayTranspose, p.transpose, p.transpose == 0);
        setOrRemove (idDelayMs, p.delayMs, std::abs (p.delayMs) < 0.01);
        if (p.quantize != now.quantize || std::abs (p.strength - now.strength) > 1.0e-4f)
        {
            // setQuantisation 은 종류가 같으면 강도를 무시하므로 리전의 것을 바로 바꾼다 (리전 상태 · 되돌리기에 남는다)
            auto& q = midi->getQuantisation();
            q.setType (quantizeTypeFor[p.quantize]);
            q.setProportion (p.strength);
        }
    }
    if (auto* audio = dynamic_cast<te::AudioClipBase*> (&clip); audio != nullptr && p.fineCents != now.fineCents)
    {
        ensureStretch (*audio);
        audio->setPitchChange (std::round (audio->getPitchChange()) + (float) p.fineCents / 100.0f);
    }
    edit_->restartPlayback();
}

juce::int64 Session::playParamsMark() const
{
    juce::int64 mark = 17;
    const auto mix = [&mark] (const juce::var& v) { mark = mark * 31 + (v.isVoid() ? 7 : v.toString().hashCode64()); };
    for (auto* t : tracks())
    {
        for (const auto& id : { idTrackTranspose, idTrackVelocity, idKeyLow, idKeyHigh })
            mix (t->state[id]);
        for (auto* c : t->getClips())
        {
            for (const auto& id : { idVelocityOffset, idPlayTranspose, idDelayMs })
                mix (c->state[id]);
            if (auto* midi = dynamic_cast<te::MidiClip*> (c))
            {
                mix (midi->getQuantisation().getType (false));
                mix (midi->getQuantisation().getProportion());
            }
            else if (auto* audio = dynamic_cast<te::AudioClipBase*> (c))
                mix (audio->getPitchChange());
        }
    }
    return mark;
}

//==============================================================================
int Session::removeGaps (te::AudioTrack& track, double fromBeat)
{
    std::vector<te::Clip*> clips;
    for (auto* c : track.getClips())
        if (c->getClipSlot() == nullptr && clipStartBeat (*c) + clipLengthBeats (*c) > fromBeat + 1.0e-6)
            clips.push_back (c);
    std::sort (clips.begin(), clips.end(), [this] (te::Clip* a, te::Clip* b) { return clipStartBeat (*a) < clipStartBeat (*b); });
    if (clips.size() < 2)
        return 0;
    int moved = 0;
    batch ("Remove gaps", [&]
    {
        auto end = clipStartBeat (*clips.front()) + clipLengthBeats (*clips.front());
        for (size_t i = 1; i < clips.size(); ++i)
        {
            auto* c = clips[i];
            const auto start = clipStartBeat (*c);
            if (start > end + 1.0e-6)
            {
                c->setStart (te::TimePosition::fromSeconds (beatsToSeconds (end)), false, true);
                ++moved;
            }
            end = clipStartBeat (*c) + clipLengthBeats (*c);
        }
    });
    return moved;
}

std::vector<te::MidiClip*> Session::separateByPitch (te::MidiClip& clip)
{
    std::vector<te::MidiClip*> made;
    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    if (track == nullptr || clip.getClipSlot() != nullptr)
        return made;
    std::map<int, std::vector<te::MidiNote*>> byPitch;
    for (auto* n : clip.getSequence().getNotes())
        byPitch[n->getNoteNumber()].push_back (n);
    if (byPitch.size() < 2)
        return made;
    const auto id = clip.itemID;
    batch ("Separate by pitch", [&]
    {
        auto* source = dynamic_cast<te::MidiClip*> (te::findClipForID (*edit_, id));
        if (source == nullptr)
            return;
        const auto pos = source->getPosition();
        for (const auto& [pitch, notes] : byPitch)
        {
            auto c = track->insertMIDIClip (juce::MidiMessage::getMidiNoteName (pitch, true, true, 3), pos.time, nullptr);
            if (c == nullptr)
                continue;
            c->setOffset (pos.getOffset());
            auto& seq = c->getSequence();
            for (auto* n : notes)
                seq.addNote (n->getNoteNumber(), n->getStartBeat(), n->getLengthBeats(), n->getVelocity(), n->getColour(), &undoManager());
            setClipColour (*c, clipColour (*source));
            made.push_back (c.get());
        }
        source->removeFromParent();
    });
    return made;
}

} // namespace pd

namespace pd
{
tempo::Guess Session::detectClipTempo (te::AudioClipBase& clip)
{
    const auto file = clip.getAudioFile().getFile();
    std::unique_ptr<juce::AudioFormatReader> reader (engine_.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return {};
    return tempo::detect (*reader, 90.0);
}

void Session::applyClipTempo (te::AudioClipBase& clip, double detected, bool setProject)
{
    if (detected <= 0.0)
        return;
    const auto info = clip.getAudioFile().getInfo();
    batch (setProject ? "Use region tempo" : "Region follows tempo", [&]
    {
        const auto startBeat = clipStartBeat (clip);
        // 리전이 지금 들려주는 원본 소리의 길이 (초, 원래 빠르기로): 이미 템포를 따라가고 있으면 박 길이와 원본 BPM 으로
        auto sourceSeconds = clip.getPosition().getLength().inSeconds() * juce::jmax (0.01, clip.getSpeedRatio());
        if (clip.getAutoTempo())
            if (const auto was = clip.getLoopInfo().getBpm (info); was > 0.0)
                sourceSeconds = clipLengthBeats (clip) * 60.0 / was;

        clip.setAutoTempo (false);
        clip.getLoopInfo().setBpm (detected, info);
        if (setProject)
            setBpm (detected); // 프로젝트를 소리에 맞춘다: 리전은 원래 빠르기 그대로 들린다
        // 리전은 프로젝트 빠르기를 따른다 (setProject 면 빠르기가 같아 원래 소리 그대로). 박 길이 = 원본 길이 × 원래 BPM / 60
        ensureStretch (clip);
        clip.setAutoTempo (true);
        const auto lengthBeats = sourceSeconds * detected / 60.0;
        const auto start = te::TimePosition::fromSeconds (beatsToSeconds (startBeat));
        const auto end = te::TimePosition::fromSeconds (beatsToSeconds (startBeat + lengthBeats));
        clip.setPosition ({ { start, end }, clip.getPosition().getOffset() });
    });
}
} // namespace pd
