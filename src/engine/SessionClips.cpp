// 리전: 만들기 · 옮기기 · 나누기 · 페이드 · 색 · 테이크
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "Metronome.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

//==============================================================================
double Session::clipFadeInBeats (te::Clip& c) const
{
    if (auto* audio = dynamic_cast<te::AudioClipBase*> (&c))
    {
        const auto start = c.getPosition().getStart();
        return (edit_->tempoSequence.toBeats (start + audio->getFadeIn()) - edit_->tempoSequence.toBeats (start)).inBeats();
    }
    return 0.0;
}

double Session::clipFadeOutBeats (te::Clip& c) const
{
    if (auto* audio = dynamic_cast<te::AudioClipBase*> (&c))
    {
        const auto end = c.getPosition().getEnd();
        return (edit_->tempoSequence.toBeats (end) - edit_->tempoSequence.toBeats (end - audio->getFadeOut())).inBeats();
    }
    return 0.0;
}

void Session::setClipFades (te::Clip& c, double fadeInBeats, double fadeOutBeats, bool startTransaction)
{
    auto* audio = dynamic_cast<te::AudioClipBase*> (&c);
    if (audio == nullptr)
        return;

    if (startTransaction)
        newTransaction ("Fade");

    const auto length = clipLengthBeats (c);
    auto in = fadeInBeats < 0.0 ? clipFadeInBeats (c) : juce::jlimit (0.0, length, fadeInBeats);
    auto out = fadeOutBeats < 0.0 ? clipFadeOutBeats (c) : juce::jlimit (0.0, length, fadeOutBeats);
    // 둘이 겹치면 지금 고치는 쪽을 살리고 반대쪽을 줄인다
    if (in + out > length)
    {
        if (fadeInBeats >= 0.0 && fadeOutBeats < 0.0)
            out = length - in;
        else
            in = length - out;
    }

    const auto pos = c.getPosition();
    auto& ts = edit_->tempoSequence;
    const auto startBeat = ts.toBeats (pos.getStart()), endBeat = ts.toBeats (pos.getEnd());
    // 줄어드는 쪽을 먼저 넣는다 (Tracktion 이 둘의 합이 길이를 넘지 않게 스스로 자르므로)
    const auto fadeIn = ts.toTime (startBeat + te::BeatDuration::fromBeats (in)) - pos.getStart();
    const auto fadeOut = pos.getEnd() - ts.toTime (endBeat - te::BeatDuration::fromBeats (out));
    if (fadeOut < audio->getFadeOut())
    {
        audio->setFadeOut (fadeOut);
        audio->setFadeIn (fadeIn);
    }
    else
    {
        audio->setFadeIn (fadeIn);
        audio->setFadeOut (fadeOut);
    }
    edit_->markAsChanged();
}

te::Clip* Session::splitClip (te::Clip& clip, double beat)
{
    const auto start = clipStartBeat (clip);
    const auto end = start + clipLengthBeats (clip);
    if (beat <= start + 1.0e-6 || beat >= end - 1.0e-6)
        return nullptr;

    auto* track = dynamic_cast<te::ClipTrack*> (clip.getTrack());
    if (track == nullptr)
        return nullptr;

    newTransaction ("Split clip");
    return track->splitClip (clip, te::TimePosition::fromSeconds (beatsToSeconds (beat)));
}

//==============================================================================
te::MidiClip* Session::createClip (te::AudioTrack& track, double startBeat, double lengthBeats)
{
    if (isStack (track))
        return nullptr; // 묶음 트랙은 소리를 모으기만 한다 (리전을 두지 않는다)
    newTransaction ("Create clip");

    startBeat = juce::jmax (0.0, startBeat);
    lengthBeats = juce::jmax (1.0, lengthBeats);
    const te::TimeRange range (te::TimePosition::fromSeconds (beatsToSeconds (startBeat)),
                               te::TimePosition::fromSeconds (beatsToSeconds (startBeat + lengthBeats)));

    auto clip = track.insertMIDIClip (track.getName(), range, nullptr);
    if (clip == nullptr)
        return nullptr;

    select (&track, clip.get());
    return clip.get();
}

double Session::clipStartBeat (const te::Clip& c) const
{
    return c.getStartBeat().inBeats();
}

double Session::clipLengthBeats (const te::Clip& c) const
{
    return c.getEndBeat().inBeats() - c.getStartBeat().inBeats();
}

void Session::moveClip (te::Clip& clip, double startBeat, te::AudioTrack* target)
{
    newTransaction ("Move clip");

    if (target != nullptr && target != clip.getTrack() && ! isStack (*target)) // 묶음 트랙 위에 놓으면 제 트랙에 남는다
        clip.moveTo (*target);

    clip.setStart (te::TimePosition::fromSeconds (beatsToSeconds (juce::jmax (0.0, startBeat))), false, true);

    if (clip.itemID == selectedClipId_)
        select (dynamic_cast<te::AudioTrack*> (clip.getTrack()), &clip);
}

void Session::resizeClip (te::Clip& clip, double lengthBeats)
{
    newTransaction ("Resize clip");

    const auto start = clipStartBeat (clip);
    const auto end = start + juce::jmax (1.0, lengthBeats);
    clip.setLength (te::TimeDuration::fromSeconds (beatsToSeconds (end) - beatsToSeconds (start)), true);
    // Pulse Band 리전은 늘린 만큼 이어서 연주한다
    if (auto* midi = dynamic_cast<te::MidiClip*> (&clip); midi != nullptr && isSessionPlayer (clip))
        regeneratePlayer (*midi);
}

double Session::clipContentStart (const te::Clip& c) const
{
    return c.getContentStartBeat().inBeats();
}

double Session::limitClipStart (const te::Clip& clip, double wantedBeat) const
{
    const auto start = clipStartBeat (clip), last = start + clipLengthBeats (clip) - 1.0;
    auto first = 0.0;
    if (dynamic_cast<const te::AudioClipBase*> (&clip) != nullptr && ! clip.isLooping())
        first = juce::jmax (0.0, secondsToBeats (beatsToSeconds (start) - clip.getPosition().getOffset().inSeconds()));
    return juce::jlimit (juce::jmin (first, start), juce::jmax (start, last), wantedBeat);
}

void Session::trimClipStart (te::Clip& clip, double newStartBeat)
{
    const auto start = clipStartBeat (clip), end = start + clipLengthBeats (clip);
    newStartBeat = limitClipStart (clip, newStartBeat);
    if (std::abs (newStartBeat - start) < 1.0e-6)
        return;
    newTransaction ("Trim clip start");
    auto& um = undoManager();

    auto* midi = dynamic_cast<te::MidiClip*> (&clip);
    if (midi == nullptr)
    {
        clip.setStart (te::TimePosition::fromSeconds (beatsToSeconds (newStartBeat)), true, false);
        return;
    }

    // 가려 둔 것보다 더 앞으로 당기면, 안에 든 것을 그만큼 뒤로 밀어 제자리에 둔다
    const auto player = isSessionPlayer (clip);
    auto content = player ? newStartBeat : clipContentStart (clip);
    if (newStartBeat < content)
    {
        midi->getSequence().moveAllBeatPositions (te::BeatDuration::fromBeats (content - newStartBeat), &um);
        content = newStartBeat;
    }
    const auto startSeconds = beatsToSeconds (newStartBeat);
    clip.setPosition ({ { te::TimePosition::fromSeconds (startSeconds), te::TimePosition::fromSeconds (beatsToSeconds (end)) },
                        te::TimeDuration::fromSeconds (juce::jmax (0.0, startSeconds - beatsToSeconds (content))) });
    if (player)
        regeneratePlayer (*midi); // Pulse Band 리전은 새 길이에 맞춰 다시 연주한다
}

te::Clip* Session::duplicateClip (te::Clip& clip)
{
    newTransaction ("Duplicate clip");

    const auto end = clipStartBeat (clip) + clipLengthBeats (clip);
    auto copy = te::duplicateClip (clip);
    if (copy == nullptr)
        return nullptr;

    copy->setStart (te::TimePosition::fromSeconds (beatsToSeconds (end)), false, true);
    select (dynamic_cast<te::AudioTrack*> (copy->getTrack()), copy.get());
    return copy.get();
}

void Session::setClipMuted (te::Clip& clip, bool muted)
{
    if (clip.isMuted() == muted)
        return;
    newTransaction (muted ? "Mute region" : "Unmute region");
    clip.setMuted (muted);
}

bool Session::isClipMuted (const te::Clip& clip) const { return clip.isMuted(); }

void Session::setClipColour (te::Clip& clip, juce::Colour colour)
{
    newTransaction ("Region colour");
    if (colour.isTransparent())
        clip.state.removeProperty ("pdColour", &edit_->getUndoManager());
    else
        clip.state.setProperty ("pdColour", colour.toString(), &edit_->getUndoManager());
}

juce::Colour Session::clipColour (const te::Clip& clip) const
{
    const auto v = clip.state["pdColour"].toString();
    return v.isEmpty() ? juce::Colour() : juce::Colour::fromString (v);
}

te::Clip* Session::repeatClip (te::Clip& clip, int times)
{
    te::Clip* last = nullptr;
    const auto id = clip.itemID;
    batch ("Repeat region", [&]
    {
        auto end = clipStartBeat (clip) + clipLengthBeats (clip);
        const auto length = clipLengthBeats (clip);
        for (int i = 0; i < juce::jlimit (1, 64, times); ++i)
        {
            auto* source = te::findClipForID (*edit_, id);
            if (source == nullptr)
                break;
            auto copy = te::duplicateClip (*source);
            if (copy == nullptr)
                break;
            copy->setStart (te::TimePosition::fromSeconds (beatsToSeconds (end)), false, true);
            end += length;
            last = copy.get();
        }
    });
    return last;
}

void Session::deleteClip (te::Clip& clip)
{
    newTransaction ("Delete clip");

    if (clip.itemID == selectedClipId_)
    {
        allPreviewNotesOff();
        selectedClipId_ = {};
        notifySelection();
    }

    clip.removeFromParent();
}

int Session::clipTakeCount (const te::Clip& clip) const { return juce::jmax (0, (int) clip.state.getProperty ("pdTakeCount", 0)); }
int Session::clipTake (const te::Clip& clip) const { return (int) clip.state.getProperty ("pdTake", 0); }

void Session::setClipTake (te::Clip& clip, int take)
{
    const auto count = clipTakeCount (clip);
    if (count < 2)
        return;
    take = juce::jlimit (0, count - 1, take);
    const auto current = clipTake (clip);
    if (take == current)
        return;
    newTransaction ("Choose take");
    // 잘라 낸 조각도 제 자리의 소리를 유지하도록, 지금 오프셋에서 테이크 길이의 배수만큼만 옮긴다
    const auto len = (double) clip.state.getProperty ("pdTakeLen", 0.0);
    auto pos = clip.getPosition();
    pos.offset = te::TimeDuration::fromSeconds (juce::jmax (0.0, pos.getOffset().inSeconds() + (take - current) * len));
    clip.setPosition (pos);
    clip.state.setProperty ("pdTake", take, &undoManager());
}

std::vector<te::AudioClipBase*> Session::takeGroup (te::Clip& clip)
{
    std::vector<te::AudioClipBase*> group;
    auto* audio = dynamic_cast<te::AudioClipBase*> (&clip);
    auto* track = dynamic_cast<te::ClipTrack*> (clip.getTrack());
    if (audio == nullptr || track == nullptr || clipTakeCount (clip) < 2)
        return group;
    const auto file = audio->getAudioFile().getFile();
    const auto len = (double) clip.state.getProperty ("pdTakeLen", 0.0);
    for (auto* c : track->getClips())
        if (auto* a = dynamic_cast<te::AudioClipBase*> (c))
            if (clipTakeCount (*a) >= 2 && a->getAudioFile().getFile() == file && std::abs ((double) a->state.getProperty ("pdTakeLen", 0.0) - len) < 1.0e-6)
                group.push_back (a);
    std::sort (group.begin(), group.end(), [this] (auto* a, auto* b) { return clipStartBeat (*a) < clipStartBeat (*b); });
    return group;
}

double Session::takeSourceSeconds (const te::Clip& piece, int take, double beat) const
{
    const auto len = (double) piece.state.getProperty ("pdTakeLen", 0.0);
    const auto base = (double) piece.state.getProperty ("pdTakeBase", 0.0);
    // 이 조각의 처음이 루프 안의 몇 초인지 (오프셋 = 바탕 + 테이크 × 길이 + 루프 안 시각)
    const auto loopTimeAtStart = piece.getPosition().getOffset().inSeconds() - base - clipTake (piece) * len;
    const auto since = beatsToSeconds (beat) - beatsToSeconds (clipStartBeat (piece));
    return base + take * len + loopTimeAtStart + since;
}

void Session::compTake (te::Clip& anyPiece, double fromBeat, double toBeat, int take)
{
    if (toBeat < fromBeat)
        std::swap (fromBeat, toBeat);
    auto* track = dynamic_cast<te::ClipTrack*> (anyPiece.getTrack());
    if (track == nullptr || clipTakeCount (anyPiece) < 2 || toBeat - fromBeat < 1.0e-3)
        return;
    take = juce::jlimit (0, clipTakeCount (anyPiece) - 1, take);
    batch ("Comp takes", [&]
    {
        // 1) 구간 끝에서 자른다 (구간 안의 조각만 고르게)
        for (auto edge : { fromBeat, toBeat })
            for (auto* piece : takeGroup (anyPiece))
                if (edge > clipStartBeat (*piece) + 1.0e-4 && edge < clipStartBeat (*piece) + clipLengthBeats (*piece) - 1.0e-4)
                {
                    splitClip (*piece, edge);
                    break;
                }
        // 2) 구간 안 조각을 그 테이크로
        auto group = takeGroup (anyPiece);
        for (auto* piece : group)
        {
            const auto mid = clipStartBeat (*piece) + clipLengthBeats (*piece) * 0.5;
            if (mid > fromBeat && mid < toBeat)
                setClipTake (*piece, take);
        }
        // 3) 같은 테이크로 바로 이어지는 조각은 하나로 (잘게 쪼개지지 않게)
        group = takeGroup (anyPiece);
        for (size_t i = 0; i + 1 < group.size();)
        {
            auto* a = group[i];
            auto* b = group[i + 1];
            const auto aEnd = clipStartBeat (*a) + clipLengthBeats (*a);
            if (clipTake (*a) == clipTake (*b) && std::abs (aEnd - clipStartBeat (*b)) < 1.0e-4)
            {
                const auto end = b->getPosition().getEnd();
                deleteClip (*b);
                a->setEnd (end, false);
                group.erase (group.begin() + (long) i + 1);
                continue;
            }
            ++i;
        }
        // 4) 이음매에 짧은 페이드 (딸깍 없게)
        group = takeGroup (anyPiece);
        const auto fade = te::TimeDuration::fromSeconds (0.006);
        for (size_t i = 0; i < group.size(); ++i)
        {
            group[i]->setFadeIn (i > 0 ? fade : te::TimeDuration());
            group[i]->setFadeOut (i + 1 < group.size() ? fade : te::TimeDuration());
        }
    });
}

} // namespace pd
