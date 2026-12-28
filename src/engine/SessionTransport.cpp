// 재생 · 위치 · 템포 · 조 · 박자표 · 사이클 · 메트로놈 · 마커
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "AudioBoost.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "LinkSync.h"
#include "Metronome.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

//==============================================================================
static const juce::Identifier markersId { "PDMARKERS" }, markerId { "PDMARKER" }, markerBeatId { "beat" }, markerNameId { "name" };

/** 박 순서로 늘어놓은 마커 노드들 (저장은 넣은 순서 그대로) */
static std::vector<juce::ValueTree> sortedMarkers (const juce::ValueTree& editState)
{
    std::vector<juce::ValueTree> out;
    const auto list = editState.getChildWithName (markersId);
    for (int i = 0; i < list.getNumChildren(); ++i)
        out.push_back (list.getChild (i));
    std::stable_sort (out.begin(), out.end(), [] (const juce::ValueTree& a, const juce::ValueTree& b)
                      { return (double) a[markerBeatId] < (double) b[markerBeatId]; });
    return out;
}

std::vector<Session::Marker> Session::markers() const
{
    std::vector<Marker> out;
    for (auto& v : sortedMarkers (edit_->state))
        out.push_back ({ (double) v[markerBeatId], v[markerNameId].toString() });
    return out;
}

int Session::addMarker (double beat, const juce::String& name)
{
    newTransaction ("Add marker");
    auto* um = &undoManager();
    auto list = edit_->state.getOrCreateChildWithName (markersId, um);
    juce::ValueTree v (markerId);
    const auto at = juce::jmax (0.0, beat);
    v.setProperty (markerBeatId, at, nullptr);
    v.setProperty (markerNameId, name.isNotEmpty() ? name : juce::String::fromUTF8 ("마커 ") + juce::String (list.getNumChildren() + 1), nullptr);
    list.addChild (v, -1, um);
    edit_->markAsChanged();
    const auto sorted = sortedMarkers (edit_->state);
    for (int i = 0; i < (int) sorted.size(); ++i)
        if (sorted[(size_t) i] == v)
            return i;
    return -1;
}

void Session::renameMarker (int index, const juce::String& name)
{
    auto sorted = sortedMarkers (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) sorted.size()) || name.trim().isEmpty())
        return;
    newTransaction ("Rename marker");
    sorted[(size_t) index].setProperty (markerNameId, name.trim(), &undoManager());
    edit_->markAsChanged();
}

void Session::moveMarker (int index, double beat)
{
    auto sorted = sortedMarkers (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) sorted.size()))
        return;
    newTransaction ("Move marker");
    sorted[(size_t) index].setProperty (markerBeatId, juce::jmax (0.0, beat), &undoManager());
    edit_->markAsChanged();
}

void Session::removeMarker (int index)
{
    auto sorted = sortedMarkers (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) sorted.size()))
        return;
    newTransaction ("Remove marker");
    edit_->state.getChildWithName (markersId).removeChild (sorted[(size_t) index], &undoManager());
    edit_->markAsChanged();
}

bool Session::seekToMarker (int direction)
{
    const auto now = positionBeats();
    const auto all = markers();
    if (direction > 0)
    {
        for (auto& m : all)
            if (m.beat > now + 0.01)
            {
                seek (m.beat);
                return true;
            }
        return false;
    }
    for (auto it = all.rbegin(); it != all.rend(); ++it)
        if (it->beat < now - 0.01)
        {
            seek (it->beat);
            return true;
        }
    return false;
}

double Session::songLengthBeats() const
{
    double end = 0.0;
    for (auto* t : tracks())
        for (auto* c : t->getClips())
            end = juce::jmax (end, c->getEndBeat().inBeats());

    const auto bars = barMap();
    return juce::jmax (bars.barStart (4), bars.ceilToBar (end)); // 적어도 네 마디
}

//==============================================================================
void Session::togglePlay()
{
    auto& transport = edit_->getTransport();

    if (transport.isPlaying())
    {
        if (recording_)
            stopRecording();
        if (perfRecording_)
            finishPerformanceRecording (positionBeats());
        transport.stop (false, false);
        finishAutomationWrites();
        returnToArrangement (true); // 멈추면 Loop Grid 칸도 멈추고 트랙은 편곡으로 돌아간다
    }
    else
    {
        prepareDrumKits();
        audioboost::expectLoad();
        transport.play (false);
    }
}

void Session::stopAndRewind()
{
    if (recording_)
        stopRecording();
    if (perfRecording_)
        finishPerformanceRecording (positionBeats());

    auto& transport = edit_->getTransport();
    transport.stop (false, false);
    finishAutomationWrites();
    returnToArrangement (true);
    transport.setPosition (te::TimePosition::fromSeconds (beatsToSeconds (loopEnabled() ? loopStartBeat() : 0.0)));
}

bool Session::isPlaying() const
{
    return edit_->getTransport().isPlaying();
}

void Session::seek (double beat)
{
    if (isPlaying())
        beat = link_->aligned (beat); // 다른 기기와 함께 가는 중이면 마디가 어긋나지 않는 자리로
    edit_->getTransport().setPosition (te::TimePosition::fromSeconds (beatsToSeconds (juce::jmax (0.0, beat))));
}

double Session::positionBeats() const
{
    return edit_->tempoSequence.toBeats (edit_->getTransport().getPosition()).inBeats();
}

void Session::setBpm (double newBpm)
{
    // 루프 구간은 시간으로 저장되므로 템포를 바꾸기 전에 박 단위로 기억해 두었다가 다시 맞춘다.
    const auto loopStart = loopStartBeat();
    const auto loopEnd = loopEndBeat();
    const auto pos = positionBeats();

    edit_->tempoSequence.getTempo (0)->setBpm (juce::jlimit (20.0, 400.0, newBpm));

    edit_->getTransport().setLoopRange ({ te::TimePosition::fromSeconds (beatsToSeconds (loopStart)),
                                          te::TimePosition::fromSeconds (beatsToSeconds (loopEnd)) });
    if (! isPlaying())
        seek (pos);
}

void Session::followTempo (double bpm, bool newStep)
{
    auto& um = undoManager();
    const auto name = juce::String::fromUTF8 ("Link 빠르기");
    if (newStep || um.getCurrentTransactionName() != name)
        um.beginNewTransaction (name);
    setBpm (bpm);
}

double Session::bpm() const
{
    return edit_->tempoSequence.getTempo (0)->getBpm();
}

std::vector<Session::TempoPoint> Session::tempoPoints() const
{
    std::vector<TempoPoint> out;
    auto& ts = edit_->tempoSequence;
    for (int i = 0; i < ts.getNumTempos(); ++i)
        out.push_back ({ ts.getTempo (i)->getStartBeat().inBeats(), ts.getTempo (i)->getBpm(), ts.getTempo (i)->getCurve() });
    return out;
}

double Session::bpmAt (double beat) const
{
    // 서서히 바뀌는 구간에서도 그 자리의 실제 빠르기
    auto& ts = edit_->tempoSequence;
    return ts.getBpmAt (ts.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, beat))));
}

/** 템포 구조를 바꾸는 동안 리전·루프·재생 위치가 박 자리를 지키게 한다. */
template <typename Fn>
static void changeTempoMap (Session& s, te::Edit& edit, Fn&& fn)
{
    const auto loopStart = s.loopStartBeat(), loopEnd = s.loopEndBeat(), pos = s.positionBeats();
    te::EditTimecodeRemapperSnapshot snapshot;
    snapshot.savePreChangeState (edit);
    fn();
    snapshot.remapEdit (edit);
    edit.getTransport().setLoopRange ({ te::TimePosition::fromSeconds (s.beatsToSeconds (loopStart)),
                                        te::TimePosition::fromSeconds (s.beatsToSeconds (loopEnd)) });
    if (! s.isPlaying())
        s.seek (pos);
}

void Session::setBpmHere (double newBpm)
{
    auto& ts = edit_->tempoSequence;
    const auto here = positionBeats() + 1.0e-6;
    int index = 0;
    for (int i = 1; i < ts.getNumTempos(); ++i)
        if (ts.getTempo (i)->getStartBeat().inBeats() <= here)
            index = i;
    if (index == 0)
        return setBpm (newBpm);
    changeTempoMap (*this, *edit_, [&]
    {
        auto* t = ts.getTempo (index);
        t->set (t->getStartBeat(), juce::jlimit (20.0, 400.0, newBpm), t->getCurve(), false);
    });
}

int Session::addTempoPoint (double beat, double newBpm)
{
    beat = juce::jmax (0.0, barMap().roundToBar (beat));
    newBpm = juce::jlimit (20.0, 400.0, newBpm);
    auto& ts = edit_->tempoSequence;
    for (int i = 0; i < ts.getNumTempos(); ++i)
        if (std::abs (ts.getTempo (i)->getStartBeat().inBeats() - beat) < 1.0e-6)
        {
            setTempoPoint (i, beat, newBpm);
            return i;
        }

    newTransaction ("Add tempo change");
    changeTempoMap (*this, *edit_, [&] { ts.insertTempo (te::BeatPosition::fromBeats (beat), newBpm, 1.0f); });
    for (int i = 0; i < ts.getNumTempos(); ++i)
        if (std::abs (ts.getTempo (i)->getStartBeat().inBeats() - beat) < 1.0e-6)
            return i;
    return -1;
}

void Session::setTempoRamp (int index, bool ramp)
{
    auto& ts = edit_->tempoSequence;
    if (! juce::isPositiveAndBelow (index, ts.getNumTempos()))
        return;
    newTransaction ("Tempo curve");
    changeTempoMap (*this, *edit_, [&] { ts.getTempo (index)->setCurve (ramp ? 0.0f : 1.0f); });
}

void Session::setTempoPoint (int index, double beat, double newBpm)
{
    auto& ts = edit_->tempoSequence;
    if (! juce::isPositiveAndBelow (index, ts.getNumTempos()))
        return;
    newBpm = juce::jlimit (20.0, 400.0, newBpm);
    if (index == 0)
    {
        newTransaction ("Tempo");
        setBpm (newBpm);
        return;
    }
    // 앞뒤 템포 변화를 넘어가지 않게, 마디 선에 맞춰
    // 앞뒤 템포 변화와 적어도 한 마디는 떨어지게, 마디 선에 맞춘다
    const auto bars = barMap();
    const auto lo = bars.barStart (bars.barAt (ts.getTempo (index - 1)->getStartBeat().inBeats()) + 1);
    const auto hi = index + 1 < ts.getNumTempos() ? bars.barStart (bars.barAt (ts.getTempo (index + 1)->getStartBeat().inBeats() - 1.0e-6)) - 1.0e-6 : 1.0e9;
    beat = juce::jlimit (lo, juce::jmax (lo, hi), bars.roundToBar (beat));
    beat = bars.floorToBar (beat + 1.0e-6);
    newTransaction ("Tempo change");
    changeTempoMap (*this, *edit_, [&] { ts.getTempo (index)->set (te::BeatPosition::fromBeats (beat), newBpm, ts.getTempo (index)->getCurve(), false); });
}

void Session::removeTempoPoint (int index)
{
    auto& ts = edit_->tempoSequence;
    if (index <= 0 || index >= ts.getNumTempos())
        return;
    newTransaction ("Remove tempo change");
    changeTempoMap (*this, *edit_, [&] { ts.removeTempo (index, false); });
}

static const juce::Identifier keyRootId { "pdKeyRoot" }, keyMinorId { "pdKeyMinor" };

void Session::setKey (int root, bool minor)
{
    newTransaction ("Key");
    edit_->state.setProperty (keyRootId, juce::jlimit (0, 11, root), &undoManager());
    edit_->state.setProperty (keyMinorId, minor, &undoManager());
}

int Session::keyRoot() const { return juce::jlimit (0, 11, (int) edit_->state.getProperty (keyRootId, 0)); }
bool Session::keyIsMinor() const { return (bool) edit_->state.getProperty (keyMinorId, false); }

juce::String Session::keyName() const
{
    static const char* const names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return juce::String (names[keyRoot()]) + (keyIsMinor() ? "m" : "");
}

bool Session::loopEnabled() const
{
    return edit_->getTransport().looping.get() || loopSuspended_;
}

void Session::setLoopEnabled (bool shouldLoop)
{
    if (loopSuspended_)
    {
        // 프리롤 동안 잠깐 꺼 둔 상태: 끄라고 하면 다시 켜지 않고, 켜라고 하면 프리롤이 끝날 때 켜진다
        loopSuspended_ = shouldLoop;
        return;
    }
    edit_->getTransport().looping = shouldLoop;
}

void Session::suspendLoopForPreroll (double prerollMs)
{
    // 엔진은 사이클이 켜진 채로 구간 앞에서 재생을 시작하면 곧바로 구간 처음으로 뛴다 (세는 마디가 사라진다).
    // 그래서 세는 동안만 사이클을 꺼 두었다가, 재생 위치가 구간 안에 들어온 뒤에 다시 켠다.
    auto& transport = edit_->getTransport();
    if (! transport.looping.get() || prerollMs <= 0.0)
        return;
    transport.looping = false;
    loopSuspended_ = true;
    const auto generation = ++loopResumeGeneration_;
    callLater ((int) prerollMs + 60, [this, generation]
    {
        if (generation == loopResumeGeneration_)
            resumeSuspendedLoop();
    });
}

void Session::resumeSuspendedLoop()
{
    ++loopResumeGeneration_;
    if (std::exchange (loopSuspended_, false) && edit_ != nullptr)
        edit_->getTransport().looping = true;
}

void Session::setLoopRange (double startBeat, double endBeat)
{
    startBeat = juce::jmax (0.0, startBeat);
    endBeat = juce::jmax (startBeat + 1.0, endBeat);
    edit_->getTransport().setLoopRange ({ te::TimePosition::fromSeconds (beatsToSeconds (startBeat)),
                                          te::TimePosition::fromSeconds (beatsToSeconds (endBeat)) });
}

double Session::loopStartBeat() const
{
    return edit_->tempoSequence.toBeats (edit_->getTransport().getLoopRange().getStart()).inBeats();
}

double Session::loopEndBeat() const
{
    return edit_->tempoSequence.toBeats (edit_->getTransport().getLoopRange().getEnd()).inBeats();
}

// 메트로놈을 켰는지는 프로젝트의 click 설정 옆에 우리 이름으로 적는다.
// (엔진의 "active" 값을 켜면 엔진에 딸린 메트로놈이 같이 울리므로 그 값은 늘 꺼 둔다. ensureClickTrack 참고)
static const juce::Identifier metronomeOnId { "pdOn" };

bool Session::metronomeEnabled() const
{
    return (bool) edit_->state.getChildWithName (te::IDs::CLICKTRACK).getProperty (metronomeOnId, false);
}

void Session::setMetronomeEnabled (bool on)
{
    edit_->state.getOrCreateChildWithName (te::IDs::CLICKTRACK, nullptr).setProperty (metronomeOnId, on, nullptr);
    MetronomeBus::shared().enabled = on;
}

bool Session::metronomeSounding() const
{
    return MetronomeBus::shared().enabled.load() || MetronomeBus::shared().forced.load();
}

float Session::metronomeVolume() const { return edit_->clickTrackGain.get(); }
void Session::setMetronomeVolume (float g) { edit_->clickTrackGain = juce::jlimit (0.2f, 1.0f, g); }
bool Session::metronomeAccent() const { return edit_->clickTrackEmphasiseBars.get(); }
void Session::setMetronomeAccent (bool on) { edit_->clickTrackEmphasiseBars = on; }
bool Session::metronomeRecordingOnly() const { return edit_->clickTrackRecordingOnly.get(); }
void Session::setMetronomeRecordingOnly (bool on) { edit_->clickTrackRecordingOnly = on; }

//==============================================================================
// 박자표.
// 엔진(Tracktion)의 박자표는 늘 4/4 로 둔다: 엔진은 박자표의 분모에 따라 박 하나의 길이를 바꾸고(6/8 이면 박 = 8분음표)
// 메트로놈도 박자표 하나만 알아서, 우리 화면의 약속(박 = 언제나 4분음표)과 어긋난다.
// 진짜 박자표와 곡 중간의 박자 변화는 프로젝트 안의 우리 목록(PDTIMESIGS)에 마디 번호로 적어 둔다.
static const juce::Identifier sigsId { "PDTIMESIGS" }, sigId { "SIG" }, sigBarId { "bar" }, sigNumId { "num" }, sigDenId { "den" };

static int validDenominator (int d) { return d == 2 || d == 8 || d == 16 ? d : 4; }

static std::vector<TimeSig> readTimeSigs (const juce::ValueTree& editState)
{
    std::vector<TimeSig> sigs;
    for (const auto& c : editState.getChildWithName (sigsId))
        if (c.hasType (sigId))
            sigs.push_back ({ juce::jmax (0, (int) c[sigBarId]), juce::jlimit (1, 32, (int) c[sigNumId]), validDenominator ((int) c[sigDenId]) });
    std::stable_sort (sigs.begin(), sigs.end(), [] (const TimeSig& x, const TimeSig& y) { return x.bar < y.bar; });
    if (sigs.empty() || sigs.front().bar != 0)
        sigs.insert (sigs.begin(), TimeSig {});
    return sigs;
}

/** 저장된 목록에서 마디 순서로 index 번째인 항목 (0마디 항목이 저장돼 있지 않으면 index 0 은 없는 것으로 본다). */
static juce::ValueTree storedTimeSig (const juce::ValueTree& editState, int index)
{
    std::vector<juce::ValueTree> items;
    for (const auto& c : editState.getChildWithName (sigsId))
        if (c.hasType (sigId))
            items.push_back (c);
    std::stable_sort (items.begin(), items.end(), [] (const juce::ValueTree& x, const juce::ValueTree& y) { return (int) x[sigBarId] < (int) y[sigBarId]; });
    if (items.empty() || (int) items.front()[sigBarId] != 0)
        --index; // 목록 맨 앞의 4/4 는 저장된 것이 아니다
    return juce::isPositiveAndBelow (index, (int) items.size()) ? items[(size_t) index] : juce::ValueTree();
}

BarMap Session::barMap() const { return BarMap (readTimeSigs (edit_->state)); }

std::vector<Session::TimeSigChange> Session::timeSignatures() const
{
    const auto sigs = readTimeSigs (edit_->state);
    const BarMap map (sigs);
    std::vector<TimeSigChange> out;
    for (const auto& sig : sigs)
        out.push_back ({ sig.bar, map.barStart (sig.bar), sig.numerator, sig.denominator });
    return out;
}

void Session::syncMetronome()
{
    if (edit_ != nullptr)
        MetronomeBus::shared().setMap (barMap());
}

int Session::addTimeSignature (double atBeat, int numerator, int denominator)
{
    numerator = juce::jlimit (1, 32, numerator);
    denominator = validDenominator (denominator);
    const auto bar = juce::jmax (0, barMap().barAt (juce::jmax (0.0, atBeat)));

    newTransaction ("Time Signature");
    auto list = edit_->state.getOrCreateChildWithName (sigsId, &undoManager());
    juce::ValueTree item;
    for (const auto& c : list)
        if (c.hasType (sigId) && (int) c[sigBarId] == bar)
            item = c;
    if (! item.isValid())
    {
        item = juce::ValueTree (sigId);
        item.setProperty (sigBarId, bar, nullptr);
        list.addChild (item, -1, &undoManager());
    }
    item.setProperty (sigNumId, numerator, &undoManager());
    item.setProperty (sigDenId, denominator, &undoManager());

    syncMetronome();
    notifySelection(); // 화면이 눈금을 다시 그리도록
    const auto all = timeSignatures();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].bar == bar)
            return (int) i;
    return 0;
}

void Session::setTimeSignatureAt (int index, int numerator, int denominator)
{
    const auto all = timeSignatures();
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return;
    numerator = juce::jlimit (1, 32, numerator);
    denominator = validDenominator (denominator);
    if (all[(size_t) index].numerator == numerator && all[(size_t) index].denominator == denominator)
        return;
    addTimeSignature (all[(size_t) index].beat, numerator, denominator); // 그 마디의 항목을 고친다 (0마디 항목이 없었으면 만든다)
}

int Session::moveTimeSignature (int index, int bar)
{
    bar = juce::jmax (1, bar);
    auto item = index > 0 ? storedTimeSig (edit_->state, index) : juce::ValueTree();
    if (! item.isValid() || (int) item[sigBarId] == bar)
        return index;
    for (const auto& other : timeSignatures())
        if (other.bar == bar)
            return index; // 그 마디에는 이미 다른 박자 변화가 있다

    newTransaction ("Time Signature");
    item.setProperty (sigBarId, bar, &undoManager());
    syncMetronome();
    notifySelection();
    const auto all = timeSignatures();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].bar == bar)
            return (int) i;
    return index;
}

void Session::removeTimeSignature (int index)
{
    if (index <= 0)
        return; // 곡 처음의 박자표는 지울 수 없다
    auto item = storedTimeSig (edit_->state, index);
    if (! item.isValid())
        return;
    newTransaction ("Time Signature");
    item.getParent().removeChild (item, &undoManager());
    syncMetronome();
    notifySelection();
}

int Session::timeSigNumerator() const { return barMap().segmentAt (positionBeats()).numerator; }
int Session::timeSigDenominator() const { return barMap().segmentAt (positionBeats()).denominator; }

void Session::setTimeSignature (int numerator, int denominator)
{
    // 재생 위치에 걸려 있는 박자표 (그 마디나 그 앞에서 시작한 마지막 변화)
    const auto all = timeSignatures();
    const auto bar = barMap().barAt (juce::jmax (0.0, positionBeats()));
    int index = 0;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].bar <= bar)
            index = (int) i;
    setTimeSignatureAt (index, numerator, denominator);
}

void Session::migrateTimeSignature()
{
    auto* sig = edit_->tempoSequence.getTimeSig (0);
    const auto n = sig->numerator.get(), d = validDenominator (sig->denominator.get());

    if (! edit_->state.getChildWithName (sigsId).isValid())
    {
        // 이 목록이 없던 때의 프로젝트: 엔진의 박자표를 우리 목록의 첫 항목으로 옮긴다
        juce::ValueTree list (sigsId), first (sigId);
        first.setProperty (sigBarId, 0, nullptr);
        first.setProperty (sigNumId, juce::jlimit (1, 32, n), nullptr);
        first.setProperty (sigDenId, d, nullptr);
        list.addChild (first, -1, nullptr);
        edit_->state.addChild (list, -1, nullptr);

        // 그때는 분모가 4 가 아니면 박 하나가 그 음표 길이였다 (6/8 → 박 = 8분음표, 그래서 두 배로 빨리 들렸다).
        // 박을 4분음표로 통일하면서도 듣던 빠르기는 그대로이게 템포 숫자를 맞춘다 (120 이던 6/8 은 240 이 된다).
        if (d != 4)
            for (auto* tempo : edit_->tempoSequence.getTempos())
                tempo->setBpm (juce::jlimit (20.0, 300.0, tempo->getBpm() * d / 4.0));
    }

    if (sig->numerator.get() != 4 || sig->denominator.get() != 4)
    {
        sig->numerator = 4;
        sig->denominator = 4;
    }
}

/** 숨은 메트로놈 트랙 (엔진 메트로놈 대신 우리 것). 다른 트랙을 솔로해도 같이 들리고, 내보내기에는 섞이지 않는다. */
void Session::ensureClickTrack()
{
    te::AudioTrack* click = nullptr;
    for (auto* t : te::getAudioTracks (*edit_))
        if (t->state[busId].toString() == "click")
            click = t;

    if (click == nullptr)
    {
        auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, te::getAudioTracks (*edit_).getLast()), nullptr);
        if (track == nullptr)
            return;
        click = track.get();
        click->state.setProperty (busId, "click", nullptr);
        click->setName ("Click");
        click->setSoloIsolate (true);
    }

    if (click->pluginList.findFirstPluginOfType<MetronomePlugin>() == nullptr)
        if (auto plugin = edit_->getPluginCache().createNewPlugin (MetronomePlugin::xmlTypeName, {}))
            click->pluginList.insertPlugin (plugin, 0, nullptr);

    // 엔진에 딸린 메트로놈은 늘 꺼 둔다. 예전 프로젝트에서 켜져 있었으면 우리 설정으로 옮긴다
    if (edit_->clickTrackEnabled.get())
    {
        edit_->state.getOrCreateChildWithName (te::IDs::CLICKTRACK, nullptr).setProperty (metronomeOnId, true, nullptr);
        edit_->clickTrackEnabled = false;
    }
    MetronomeBus::shared().enabled = metronomeEnabled();
    MetronomeBus::shared().forced = false;
    countInForcedClick_ = false;
}

} // namespace pd
