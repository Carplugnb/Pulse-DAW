#include "Session.h"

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
    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pulse-render-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + ".wav");
    if (track == nullptr || clip.getClipSlot() != nullptr)
        return temp;
    const auto startBeat = clipStartBeat (clip), lengthBeats = clipLengthBeats (clip);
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
        r.allowedClips.add (&clip);
        r.usePlugins = usePlugins;
        r.useMasterPlugins = false;
        r.checkNodesForAudio = false;
        temp.deleteFile();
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

} // namespace pd
