#include "Session.h"
#include "PerfLog.h"

namespace pd
{

// 표현 덧입히기: 이미 녹음한 MIDI 위에 재생하면서 손가락 슬라이더로 CC(익스프레션 · 모듈레이션 …)를 다시 쓴다.
// 누르고 있는 동안 듣고 (악기에 바로 보낸다), 떼면 지나간 구간의 그 CC 를 새 값으로 바꾼다 (되돌리기 한 번).

static int storedValue (int type, float v01)
{
    v01 = juce::jlimit (0.0f, 1.0f, v01);
    if (type == te::MidiControllerEvent::pitchWheelType)
        return juce::jlimit (0, 16383, juce::roundToInt (v01 * 16383.0f));
    return juce::jlimit (0, 127, juce::roundToInt (v01 * 127.0f)) << 7;
}

bool Session::beginExpressionWrite (int controllerType, float startValue)
{
    if (expression_.active)
        return true;
    auto* track = selectedTrack();
    if (track == nullptr || isAudioTrack (*track) || isStack (*track))
        return false;
    expression_ = {};
    expression_.active = true;
    expression_.type = controllerType;
    expression_.trackId = track->itemID;
    expression_.value = juce::jlimit (0.0f, 1.0f, startValue);
    expression_.startedPlayback = ! isPlaying();
    if (expression_.startedPlayback)
        togglePlay();
    expression_.startBeat = expression_.lastBeat = positionBeats();
    expression_.points.push_back ({ expression_.startBeat, expression_.value });
    sendExpressionLive (expression_.value);
    return true;
}

void Session::sendExpressionLive (float v01)
{
    auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, expression_.trackId));
    if (track == nullptr)
        return;
    juce::MidiMessage m;
    if (expression_.type == te::MidiControllerEvent::pitchWheelType)
        m = juce::MidiMessage::pitchWheel (1, storedValue (expression_.type, v01));
    else
        m = juce::MidiMessage::controllerEvent (1, expression_.type, storedValue (expression_.type, v01) >> 7);
    track->injectLiveMidiMessage (m, previewSource_);
}

void Session::expressionValue (float v01)
{
    if (expression_.active)
        expressionValueAt (positionBeats(), v01);
}

void Session::expressionValueAt (double beat, float v01)
{
    if (! expression_.active)
        return;
    v01 = juce::jlimit (0.0f, 1.0f, v01);
    // 재생이 처음으로 돌아갔으면 (사이클) 거기서 끊는다: 지나간 구간만 바꾼다
    if (beat < expression_.lastBeat - 1.0e-3)
    {
        expression_.wrapped = true;
        return;
    }
    if (std::abs (v01 - expression_.value) < 0.5f / 127.0f && beat - expression_.points.back().beat < 0.25)
    {
        expression_.lastBeat = beat;
        return;
    }
    expression_.value = v01;
    expression_.lastBeat = beat;
    expression_.points.push_back ({ beat, v01 });
    sendExpressionLive (v01);
}

bool Session::isWritingExpression() const { return expression_.active; }

int Session::endExpressionWrite (double endBeat)
{
    if (! expression_.active)
        return 0;
    PD_PERF ("session.endExpressionWrite");
    auto state = expression_;
    expression_ = {};
    if (! state.wrapped)
        state.lastBeat = juce::jmax (state.lastBeat, endBeat >= 0.0 ? endBeat : positionBeats());
    if (state.startedPlayback && isPlaying())
        togglePlay();

    auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, state.trackId));
    if (track == nullptr || state.lastBeat - state.startBeat < 1.0e-3)
        return 0;

    // 너무 촘촘한 점은 솎는다 (1/64 박보다 가깝고 값이 같으면 하나로)
    std::vector<ExpressionPoint> points;
    for (const auto& p : state.points)
    {
        const auto stored = storedValue (state.type, p.value);
        if (! points.empty() && storedValue (state.type, points.back().value) == stored)
            continue;
        if (! points.empty() && p.beat - points.back().beat < 1.0 / 64.0)
            points.back() = p;
        else
            points.push_back (p);
    }

    int written = 0;
    batch ("Expression overdub", [&]
    {
        for (auto* c : track->getClips())
        {
            auto* midi = dynamic_cast<te::MidiClip*> (c);
            if (midi == nullptr)
                continue;
            const auto clipStart = clipStartBeat (*midi), clipEnd = clipStart + clipLengthBeats (*midi);
            const auto from = juce::jmax (clipStart, state.startBeat), to = juce::jmin (clipEnd, state.lastBeat);
            if (to <= from)
                continue;
            const auto content = clipContentStart (*midi); // 컨트롤러의 자리는 여기서부터 센다
            auto& list = midi->getSequence();
            // 구간이 끝나는 자리의 원래 값 (끝난 뒤에는 원래 곡선으로 돌아간다)
            int oldAtEnd = -1;
            for (auto* e : list.getControllerEvents())
                if (e->getType() == state.type && e->getBeatPosition().inBeats() + content <= to + 1.0e-6)
                    oldAtEnd = e->getControllerValue();
            // 지나간 구간의 같은 종류 이벤트를 지운다
            juce::Array<te::MidiControllerEvent*> doomed;
            for (auto* e : list.getControllerEvents())
            {
                const auto b = e->getBeatPosition().inBeats() + content;
                if (e->getType() == state.type && b >= from - 1.0e-6 && b <= to + 1.0e-6)
                    doomed.add (e);
            }
            for (auto* e : doomed)
                list.removeControllerEvent (*e, &undoManager());
            // 구간 첫머리의 값 (그 앞의 점이 구간 밖이어도 이어지게)
            float current = state.points.front().value;
            for (const auto& p : points)
                if (p.beat <= from)
                    current = p.value;
            list.addControllerEvent (te::BeatPosition::fromBeats (from - content), state.type, storedValue (state.type, current), &undoManager());
            ++written;
            for (const auto& p : points)
                if (p.beat > from + 1.0e-6 && p.beat <= to)
                {
                    list.addControllerEvent (te::BeatPosition::fromBeats (p.beat - content), state.type, storedValue (state.type, p.value), &undoManager());
                    ++written;
                }
            const auto restoreAt = to + 1.0 / 128.0;
            if (oldAtEnd >= 0 && restoreAt < clipEnd - 1.0e-6)
                list.addControllerEvent (te::BeatPosition::fromBeats (restoreAt - content), state.type, oldAtEnd, &undoManager());
        }
    });
    return written;
}

} // namespace pd
