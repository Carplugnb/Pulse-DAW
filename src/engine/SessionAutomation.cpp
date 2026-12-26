// 오토메이션: 점 고치기와 재생 중 실시간 쓰기
#include "PerfLog.h"
#include "Session.h"
#include "Sounds.h"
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
te::AutomatableParameter* Session::autoParam (te::AudioTrack& t, AutoParam which) const
{
    if (auto* vp = t.getVolumePlugin())
        return which == AutoParam::volume ? vp->volParam.get() : vp->panParam.get();
    return nullptr;
}

std::vector<Session::AutoPoint> Session::automationFor (te::AutomatableParameter* p) const
{
    std::vector<AutoPoint> out;
    if (p != nullptr)
    {
        auto& curve = p->getCurve();
        for (int i = 0; i < curve.getNumPoints(); ++i)
            out.push_back ({ te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats(),
                             p->valueRange.convertTo0to1 (curve.getPointValue (i)), curve.getPointCurve (i) });
    }
    return out;
}

int Session::addAutomationPointFor (te::AutomatableParameter* p, double beat, float value01, bool startTransaction)
{
    if (p == nullptr)
        return -1;

    if (startTransaction)
        newTransaction ("Automation point");

    auto& curve = p->getCurve();
    auto* um = &undoManager();
    const auto value = p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, value01));
    const auto pos = te::EditPosition (te::BeatPosition::fromBeats (juce::jmax (0.0, beat)));

    // 첫 점: 곡 처음에 지금 값으로 닻을 하나 놓는다. 안 그러면 점 하나만으로 곡 전체가 그 값이 된다.
    if (curve.getNumPoints() == 0 && beat > 1.0e-6)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (0.0)), p->getCurrentValue(), 0.0f, um);

    const auto index = curve.addPoint (pos, value, 0.0f, um);
    p->updateStream();
    edit_->markAsChanged();
    return index;
}

int Session::moveAutomationPointFor (te::AutomatableParameter* p, int index, double beat, float value01, bool startTransaction)
{
    if (p == nullptr || ! juce::isPositiveAndBelow (index, p->getCurve().getNumPoints()))
        return -1;

    if (startTransaction)
        newTransaction ("Move automation point");

    auto& curve = p->getCurve();
    // 이웃 점 사이에서만 움직인다 (순서가 바뀌지 않게)
    const auto beatOf = [&] (int i) { return te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats(); };
    const auto lo = index > 0 ? beatOf (index - 1) : 0.0;
    const auto hi = index + 1 < curve.getNumPoints() ? beatOf (index + 1) : 1.0e9;
    const auto b = juce::jlimit (lo, juce::jmax (lo, hi), beat);
    const auto value = p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, value01));
    const auto moved = curve.movePoint (index, te::EditPosition (te::BeatPosition::fromBeats (b)), value, p->getValueRange(), false, &undoManager());
    p->updateStream();
    edit_->markAsChanged();
    return moved;
}

void Session::removeAutomationPointFor (te::AutomatableParameter* p, int index)
{
    if (p == nullptr || ! juce::isPositiveAndBelow (index, p->getCurve().getNumPoints()))
        return;

    newTransaction ("Remove automation point");
    p->getCurve().removePoint (index, &undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

void Session::clearAutomationFor (te::AutomatableParameter* p)
{
    if (p == nullptr || p->getCurve().getNumPoints() == 0)
        return;

    newTransaction ("Clear automation");
    p->getCurve().clear (&undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

void Session::writeAutomationRangeFor (te::AutomatableParameter* p, double from, double to, const std::vector<AutoPoint>& points, bool startTransaction)
{
    if (p == nullptr)
        return;
    if (startTransaction)
        newTransaction ("Draw automation");
    auto& curve = p->getCurve();
    auto* um = &undoManager();
    if (from > to)
        std::swap (from, to);
    if (curve.getNumPoints() == 0 && from > 1.0e-6)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (0.0)), p->getCurrentValue(), 0.0f, um);
    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        const auto b = te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats();
        if (b >= from - 1.0e-6 && b <= to + 1.0e-6)
            curve.removePoint (i, um);
    }
    for (const auto& pt : points)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (juce::jmax (0.0, pt.beat))),
                        p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, pt.value)), pt.curve, um);
    p->updateStream();
    edit_->markAsChanged();
}

void Session::setAutomationCurveFor (te::AutomatableParameter* p, int index, float c, bool startTransaction)
{
    if (p == nullptr || ! juce::isPositiveAndBelow (index, p->getCurve().getNumPoints()))
        return;
    if (startTransaction)
        newTransaction ("Bend automation");
    p->getCurve().setCurveValue (index, juce::jlimit (-1.0f, 1.0f, c), &undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

std::vector<int> Session::moveAutomationPointsFor (te::AutomatableParameter* p, const std::vector<int>& indices, double dBeats, float dValue, bool startTransaction)
{
    if (p == nullptr || indices.empty())
        return indices;
    if (startTransaction)
        newTransaction ("Move automation points");
    auto points = automationFor (p);
    std::vector<AutoPoint> moved;
    std::vector<bool> chosen (points.size(), false);
    for (auto i : indices)
        if (juce::isPositiveAndBelow (i, (int) points.size()))
            chosen[(size_t) i] = true;
    double lo = 1.0e12, hi = -1.0;
    for (size_t i = 0; i < points.size(); ++i)
        if (chosen[i])
        {
            lo = std::min (lo, points[i].beat);
            hi = std::max (hi, points[i].beat);
            auto q = points[i];
            q.beat = juce::jmax (0.0, q.beat + dBeats);
            q.value = juce::jlimit (0.0f, 1.0f, q.value + dValue);
            moved.push_back (q);
        }
    // 옮긴 점들이 지나가는 자리의 다른 점은 비킨다 (겹쳐 순서가 꼬이지 않게)
    const auto newLo = juce::jmax (0.0, lo + dBeats), newHi = juce::jmax (0.0, hi + dBeats);
    auto& curve = p->getCurve();
    auto* um = &undoManager();
    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        const auto b = te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats();
        if (chosen[(size_t) i] || (b >= newLo - 1.0e-6 && b <= newHi + 1.0e-6 && ! (b >= lo - 1.0e-6 && b <= hi + 1.0e-6)))
            curve.removePoint (i, um);
    }
    std::vector<int> result;
    for (const auto& q : moved)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (q.beat)), p->valueRange.convertFrom0to1 (q.value), q.curve, um);
    // 새 번호 찾기
    const auto now = automationFor (p);
    for (const auto& q : moved)
        for (int i = 0; i < (int) now.size(); ++i)
            if (std::abs (now[(size_t) i].beat - q.beat) < 1.0e-6 && std::abs (now[(size_t) i].value - q.value) < 1.0e-4f)
            {
                result.push_back (i);
                break;
            }
    p->updateStream();
    edit_->markAsChanged();
    return result;
}

void Session::removeAutomationPointsFor (te::AutomatableParameter* p, std::vector<int> indices)
{
    if (p == nullptr || indices.empty())
        return;
    newTransaction ("Remove automation points");
    std::sort (indices.rbegin(), indices.rend());
    for (auto i : indices)
        if (juce::isPositiveAndBelow (i, p->getCurve().getNumPoints()))
            p->getCurve().removePoint (i, &undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

void Session::makeAutomationSteppedFor (te::AutomatableParameter* p, double from, double to)
{
    if (p == nullptr)
        return;
    const auto points = automationFor (p);
    std::vector<AutoPoint> out;
    for (size_t i = 0; i < points.size(); ++i)
    {
        if (points[i].beat < from - 1.0e-6 || points[i].beat > to + 1.0e-6)
            continue;
        if (i > 0 && points[i].beat - points[i - 1].beat > 2.0e-3 && std::abs (points[i].value - points[i - 1].value) > 1.0e-4f)
            out.push_back ({ points[i].beat - 1.0e-3, points[i - 1].value, 0.0f });
        out.push_back ({ points[i].beat, points[i].value, 0.0f });
    }
    writeAutomationRangeFor (p, from, to, out, true);
}

float Session::automationValueAtFor (te::AutomatableParameter* p, double beat) const
{
    if (p == nullptr)
        return 0.0f;

    // 점 사이는 직선으로 잇는다. (Tracktion 의 getValueAt 은 곡선의 시간 단위로 바꾸지 않고 숫자를 그대로 써서,
    // 박으로 물으면 틀린 값을 준다. 여기서 박 기준으로 직접 계산한다.)
    const auto points = automationFor (p);
    if (points.empty())
        return p->valueRange.convertTo0to1 (p->getCurrentValue());
    if (beat <= points.front().beat)
        return points.front().value;
    for (size_t i = 1; i < points.size(); ++i)
        if (beat <= points[i].beat)
        {
            const auto span = points[i].beat - points[i - 1].beat;
            const auto alpha = span > 1.0e-9 ? (float) ((beat - points[i - 1].beat) / span) : 1.0f;
            return points[i - 1].value + alpha * (points[i].value - points[i - 1].value);
        }
    return points.back().value;
}

juce::String Session::automationTextFor (te::AutomatableParameter* p, float value01) const
{
    if (p == nullptr)
        return {};
    const auto v = p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, value01));
    auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (p->getPlugin());
    if (vp == nullptr)
        return p->valueToString (v) + (p->getLabel().isNotEmpty() ? " " + p->getLabel() : juce::String()); // 플러그인 파라미터는 그 플러그인이 읽어 준다
    if (p == vp->volParam.get())
    {
        const auto db = te::volumeFaderPositionToDB (v);
        return db <= -99.0f ? juce::String ("-inf dB") : juce::String (db, 1) + " dB";
    }
    const auto pct = juce::roundToInt (v * 100.0f);
    return pct == 0 ? juce::String ("C") : (pct < 0 ? "L" + juce::String (-pct) : "R" + juce::String (pct));
}

/** 점들 사이를 직선으로 이은 값 (0..1). 점이 없으면 fallback. */
static float valueOnPoints (const std::vector<Session::AutoPoint>& points, double beat, float fallback)
{
    if (points.empty())
        return fallback;
    if (beat <= points.front().beat)
        return points.front().value;
    for (size_t i = 1; i < points.size(); ++i)
        if (beat <= points[i].beat)
        {
            const auto span = points[i].beat - points[i - 1].beat;
            const auto alpha = span > 1.0e-9 ? (float) ((beat - points[i - 1].beat) / span) : 1.0f;
            return points[i - 1].value + alpha * (points[i].value - points[i - 1].value);
        }
    return points.back().value;
}

/** (from, to] 안의 점을 지운다 (박 기준). */
static void removeCurvePointsBetween (te::AutomationCurve& curve, te::TempoSequence& ts, double fromExclusive, double toInclusive, juce::UndoManager* um)
{
    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        const auto beat = te::toBeats (curve.getPointPosition (i), ts).inBeats();
        if (beat <= fromExclusive + 1.0e-6)
            break; // 점은 시간 순서다
        if (beat <= toInclusive + 1.0e-6)
            curve.removePoint (i, um);
    }
}

static te::EditPosition beatPosition (double beat) { return te::EditPosition (te::BeatPosition::fromBeats (juce::jmax (0.0, beat))); }

void Session::setAutomationWriteMode (AutoWriteMode mode)
{
    if (mode == autoWriteMode_)
        return;
    if (mode == AutoWriteMode::read)
        finishAutomationWrites();
    autoWriteMode_ = mode;
}

bool Session::isWritingAutomation (const te::AutomatableParameter* p) const
{
    if (p != nullptr)
        for (const auto& w : autoWriters_)
            if (w.param.get() == p)
                return true;
    return false;
}

void Session::startAutoSegment (AutoWriter& w, double beat)
{
    auto& curve = w.param->getCurve();
    auto& ts = edit_->tempoSequence;
    auto* um = &undoManager();
    w.original = automationFor (w.param.get());
    // 이 자리의 지금까지 값으로 닻을 놓는다: 쓰기 시작한 자리 앞쪽 곡선이 달라지지 않게
    const auto before = valueOnPoints (w.original, beat, w.originalValue);
    removeCurvePointsBetween (curve, ts, beat - 2.0e-6, beat, um);
    curve.addPoint (beatPosition (beat), w.param->valueRange.convertFrom0to1 (before), 0.0f, um);
    w.lastBeat = beat;
    w.lastValue = before;
    w.holdPending = false;
}

void Session::closeAutoSegment (AutoWriter& w, double endBeat, bool returnToOriginal)
{
    auto& curve = w.param->getCurve();
    auto& ts = edit_->tempoSequence;
    auto* um = &undoManager();
    endBeat = juce::jmax (endBeat, w.lastBeat);

    // 마지막 값이 끝까지 이어진다
    removeCurvePointsBetween (curve, ts, w.lastBeat, endBeat, um);
    if (endBeat > w.lastBeat + 1.0e-6 || w.holdPending)
        curve.addPoint (beatPosition (endBeat), w.param->valueRange.convertFrom0to1 (w.lastValue), 0.0f, um);

    if (returnToOriginal)
    {
        // 짧은 경사(0.15초)를 두고 원래 곡선으로 돌아간다
        const auto back = endBeat + 0.15 * bpmAt (endBeat) / 60.0;
        const auto target = valueOnPoints (w.original, back, w.originalValue);
        removeCurvePointsBetween (curve, ts, endBeat, back, um);
        curve.addPoint (beatPosition (back), w.param->valueRange.convertFrom0to1 (target), 0.0f, um);
    }
    w.lastBeat = endBeat;
    w.holdPending = false;
}

void Session::writeAutoValue (AutoWriter& w, double now)
{
    auto& curve = w.param->getCurve();
    auto& ts = edit_->tempoSequence;
    auto* um = &undoManager();
    const auto value = w.param->valueRange.convertTo0to1 (w.param->getCurrentValue());

    // 재생 위치가 건너뛰었다 (루프가 돌았거나 다른 곳으로 옮겼다): 지금까지 쓴 구간을 마무리하고 새 자리에서 이어 쓴다
    if (now < w.lastBeat - 1.0e-3 || now > w.lastBeat + 8.0)
    {
        const auto wrapped = loopEnabled() && now < w.lastBeat && w.lastBeat <= loopEndBeat() + 1.0e-3 && now >= loopStartBeat() - 1.0e-3;
        closeAutoSegment (w, wrapped ? loopEndBeat() : w.lastBeat, true);
        startAutoSegment (w, wrapped ? loopStartBeat() : now);
    }

    removeCurvePointsBetween (curve, ts, w.lastBeat, now, um);
    if (std::abs (value - w.lastValue) > 1.0e-4f)
    {
        // 값이 바뀌었다: 직전까지는 옛 값이었다는 점 하나, 그리고 지금 값
        if (w.holdPending)
            curve.addPoint (beatPosition (w.lastBeat), w.param->valueRange.convertFrom0to1 (w.lastValue), 0.0f, um);
        curve.addPoint (beatPosition (now), w.param->valueRange.convertFrom0to1 (value), 0.0f, um);
        w.holdPending = false;
    }
    else if (now > w.lastBeat + 1.0e-9)
    {
        w.holdPending = true; // 같은 값이 이어지는 동안은 점을 찍지 않는다
    }
    w.lastBeat = now;
    w.lastValue = value;
}

void Session::beginParamGesture (te::AutomatableParameter* p)
{
    if (p != nullptr)
        holdKnob (*p);
    if (p == nullptr || autoWriteMode_ == AutoWriteMode::read || ! isPlaying())
        return;

    for (auto& w : autoWriters_)
        if (w.param.get() == p)
        {
            w.touching = true; // 래치로 이어 쓰던 것을 다시 잡았다
            return;
        }

    newTransaction ("Write automation");
    AutoWriter w;
    w.param = p;
    w.originalValue = p->valueRange.convertTo0to1 (p->getCurrentValue());
    autoWriters_.push_back (std::move (w));
    startAutoSegment (autoWriters_.back(), positionBeats());
    p->startRecordingStatus(); // 쓰는 동안에는 곡선이 손잡이를 끌고 가지 않는다
    edit_->markAsChanged();

    if (autoWriteTimer_.fn == nullptr)
        autoWriteTimer_.fn = [this] { automationWriteTick(); };
    autoWriteTimer_.startTimerHz (30);
}

void Session::endParamGesture (te::AutomatableParameter* p)
{
    if (p != nullptr)
        releaseKnob (*p, isWritingAutomation (p)); // 오토메이션으로 쓴 것은 그 되돌리기에 든다
    for (size_t i = 0; i < autoWriters_.size(); ++i)
    {
        auto& w = autoWriters_[i];
        if (w.param.get() != p)
            continue;

        if (autoWriteMode_ != AutoWriteMode::touch)
        {
            w.touching = false; // 래치: 놓아도 그 값으로 계속 쓴다
            return;
        }
        // 터치: 놓는 순간까지 적고 원래 곡선으로 돌아간다
        if (isPlaying())
            writeAutoValue (w, positionBeats());
        closeAutoSegment (w, w.lastBeat, true);
        w.param->resetRecordingStatus();
        w.param->updateStream();
        autoWriters_.erase (autoWriters_.begin() + (std::ptrdiff_t) i);
        edit_->markAsChanged();
        break;
    }
    if (autoWriters_.empty())
        autoWriteTimer_.stopTimer();
}

void Session::automationWriteTick()
{
    if (autoWriters_.empty())
    {
        autoWriteTimer_.stopTimer();
        return;
    }
    if (! isPlaying())
    {
        finishAutomationWrites();
        return;
    }
    const auto now = positionBeats();
    for (auto& w : autoWriters_)
        writeAutoValue (w, now);
    edit_->markAsChanged();
}

void Session::finishAutomationWrites()
{
    autoWriteTimer_.stopTimer();
    if (autoWriters_.empty())
        return;

    const auto now = positionBeats();
    for (auto& w : autoWriters_)
    {
        // 멈춘 자리까지 (멈추면서 재생 위치가 뒤로 돌아갔으면 마지막으로 본 자리까지)
        const auto end = now >= w.lastBeat && now <= w.lastBeat + 8.0 ? now : w.lastBeat;
        // 터치는 언제나 원래로 돌아가고, 래치는 원래 곡선이 있었을 때만 (없었으면 그 값에 머문다)
        closeAutoSegment (w, end, autoWriteMode_ == AutoWriteMode::touch || ! w.original.empty());
        w.param->resetRecordingStatus();
        w.param->updateStream();
    }
    autoWriters_.clear();
    edit_->markAsChanged();
}

void Session::watchPluginGestures (te::Plugin& plugin)
{
    for (auto& w : gestureWatches_)
        if (w->plugin.get() == &plugin)
        {
            ++w->users;
            return;
        }
    gestureWatches_.push_back (std::make_unique<GestureWatch> (*this, plugin));
}

void Session::unwatchPluginGestures (te::Plugin& plugin)
{
    for (size_t i = 0; i < gestureWatches_.size(); ++i)
        if (gestureWatches_[i]->plugin.get() == &plugin)
        {
            if (--gestureWatches_[i]->users <= 0)
                gestureWatches_.erase (gestureWatches_.begin() + (std::ptrdiff_t) i);
            return;
        }
}

// 음량·팬은 이름으로도 부를 수 있게 (트랙에서 파라미터를 찾아 위 함수로 넘긴다)
std::vector<Session::AutoPoint> Session::automation (te::AudioTrack& t, AutoParam which) const { return automationFor (autoParam (t, which)); }
int Session::addAutomationPoint (te::AudioTrack& t, AutoParam which, double beat, float value01, bool startTransaction) { return addAutomationPointFor (autoParam (t, which), beat, value01, startTransaction); }
int Session::moveAutomationPoint (te::AudioTrack& t, AutoParam which, int index, double beat, float value01, bool startTransaction) { return moveAutomationPointFor (autoParam (t, which), index, beat, value01, startTransaction); }
void Session::removeAutomationPoint (te::AudioTrack& t, AutoParam which, int index) { removeAutomationPointFor (autoParam (t, which), index); }
void Session::clearAutomation (te::AudioTrack& t, AutoParam which) { clearAutomationFor (autoParam (t, which)); }
float Session::automationValueAt (te::AudioTrack& t, AutoParam which, double beat) const { return automationValueAtFor (autoParam (t, which), beat); }
juce::String Session::automationText (te::AudioTrack& t, AutoParam which, float value01) const { return automationTextFor (autoParam (t, which), value01); }

/** 이 트랙에서 오토메이션할 수 있는 것들: 음량·팬, 그다음 악기와 이펙트의 파라미터. */
std::vector<Session::AutoTarget> Session::automationTargets (te::AudioTrack& t) const
{
    std::vector<AutoTarget> out;
    if (auto* vp = t.getVolumePlugin())
    {
        out.push_back ({ juce::String::fromUTF8 ("음량"), {}, vp->volParam.get() });
        out.push_back ({ juce::String::fromUTF8 ("팬"), {}, vp->panParam.get() });
    }
    // 센드 (한 번이라도 보낸 적이 있는 버스만: 센드 플러그인이 그때 생긴다)
    if (auto* param = busSendParam (t, Bus::reverb))
        out.push_back ({ juce::String::fromUTF8 ("리버브 센드"), juce::String::fromUTF8 ("센드"), param });
    if (auto* param = busSendParam (t, Bus::delay))
        out.push_back ({ juce::String::fromUTF8 ("딜레이 센드"), juce::String::fromUTF8 ("센드"), param });
    for (auto* plugin : t.pluginList.getPlugins())
    {
        if (isChannelPlugin (plugin))
            continue;
        int count = 0;
        for (auto* param : plugin->getAutomatableParameters())
        {
            if (param == nullptr || param->getParameterName().isEmpty() || isUnusedParameter (*param))
                continue;
            out.push_back ({ parameterName (*param), plugin->getName(), param });
            if (++count >= 64) // 파라미터가 수백 개인 신스도 있다: 메뉴가 감당할 만큼만
                break;
        }
    }
    return out;
}

} // namespace pd
