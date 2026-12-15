#include "Session.h"

namespace pd
{

// Loop Grid: 트랙마다 줄, 장면마다 칸. 칸의 루프를 누르면 다음 마디(정한 단위)에 맞춰 돌기 시작하고,
// 같은 트랙의 다른 칸은 멈춘다. 칸이 도는 트랙은 편곡(트랙 화면)의 리전을 쉬고, "편곡으로 돌아가기"를 누르면 다시 리전을 튼다.
// 엔진(Tracktion)의 클립 슬롯·장면·LaunchHandle 을 쓴다. 칸을 만들고 지우는 것은 되돌릴 수 있고, 틀고 멈추는 것은 되돌리지 않는다.

static constexpr int minimumColumns = 8;

int Session::sceneCount() const { return edit_->getSceneList().getNumScenes(); }
int Session::liveLoopColumns() const { return juce::jmax (minimumColumns, sceneCount() + 1); }

juce::Array<te::AudioTrack*> Session::liveLoopTracks() const
{
    auto all = tracks();
    for (int i = all.size(); --i >= 0;)
        if (isStack (*all[i]))
            all.remove (i); // 묶음 트랙은 소리를 모으기만 한다
    return all;
}

te::ClipSlot* Session::cellSlot (te::AudioTrack& track, int scene, bool create)
{
    if (scene < 0)
        return nullptr;
    if (create)
    {
        edit_->getSceneList().ensureNumberOfScenes (scene + 1); // 모든 트랙에 칸이 생긴다
        track.getClipSlotList().ensureNumberOfSlots (scene + 1);
    }
    const auto slots = track.getClipSlotList().getClipSlots();
    return juce::isPositiveAndBelow (scene, slots.size()) ? slots[scene] : nullptr;
}

te::Clip* Session::cellClip (te::AudioTrack& track, int scene) const
{
    const auto slots = track.getClipSlotList().getClipSlots();
    return juce::isPositiveAndBelow (scene, slots.size()) && slots[scene] != nullptr ? slots[scene]->getClip() : nullptr;
}

Session::CellState Session::cellState (te::AudioTrack& track, int scene) const
{
    auto* clip = cellClip (track, scene);
    if (clip == nullptr)
        return CellState::empty;
    auto handle = clip->getLaunchHandle();
    if (handle == nullptr)
        return CellState::stopped;
    const auto playing = handle->getPlayingStatus() == te::LaunchHandle::PlayState::playing;
    const auto queued = handle->getQueuedStatus();
    if (playing)
        return queued && *queued == te::LaunchHandle::QueueState::stopQueued ? CellState::stopping : CellState::playing;
    if (queued && *queued == te::LaunchHandle::QueueState::playQueued)
        return CellState::queued;
    return CellState::stopped;
}

float Session::cellProgress (te::AudioTrack& track, int scene) const
{
    auto* clip = cellClip (track, scene);
    if (clip == nullptr)
        return 0.0f;
    const auto at = cellPlayheadBeats (*clip);
    const auto length = cellLengthBeats (*clip);
    if (at < 0.0 || length <= 0.0)
        return 0.0f;
    return (float) juce::jlimit (0.0, 1.0, (at - clip->getLoopStartBeats().inBeats()) / length);
}

double Session::cellPlayheadBeats (te::Clip& clip) const
{
    auto handle = clip.getLaunchHandle();
    if (handle == nullptr || handle->getPlayingStatus() != te::LaunchHandle::PlayState::playing)
        return -1.0;
    const auto played = handle->getPlayedRange();
    const auto length = cellLengthBeats (clip);
    if (! played || length <= 0.0)
        return -1.0;
    return clip.getLoopStartBeats().inBeats() + std::fmod (juce::jmax (0.0, played->getLength().inBeats()), length);
}

double Session::cellLengthBeats (te::Clip& clip) const
{
    const auto loop = clip.getLoopRangeBeats();
    return loop.getLength().inBeats() > 0.0 ? loop.getLength().inBeats() : clipLengthBeats (clip);
}

/** 오디오 루프가 템포를 따라가려면 파일이 몇 BPM 인지 알아야 한다. 모르면 지금 빠르기 그대로이게 (지금 템포 ÷ 속도). */
static void prepareAudioLoop (Session& s, te::AudioClipBase& audio, double atBeat, double lengthBeats)
{
    const auto info = audio.getAudioFile().getInfo();
    if (audio.getLoopInfo().getBpm (info) <= 0.0)
        audio.getLoopInfo().setBpm (s.bpmAt (atBeat) / juce::jmax (0.01, audio.getSpeedRatio()), info);
    audio.setAutoTempo (true);
    const auto offset = audio.getPosition().getOffset().inSeconds() * s.bpmAt (atBeat) / 60.0;
    audio.setLoopRangeBeats ({ te::BeatPosition::fromBeats (offset), te::BeatPosition::fromBeats (offset + lengthBeats) });
}

te::Clip* Session::copyToCell (te::Clip& region, te::AudioTrack& track, int scene)
{
    if (isStack (track) || region.getClipSlot() != nullptr)
        return nullptr;

    te::Clip* result = nullptr;
    const auto startBeat = clipStartBeat (region), lengthBeats = clipLengthBeats (region);
    batch ("Copy to Loop Grid", [&]
    {
        auto* slot = cellSlot (track, scene, true);
        if (slot == nullptr)
            return;
        if (auto* old = slot->getClip())
            old->removeFromParent();

        auto state = region.state.createCopy();
        te::EditItemID::remapIDs (state, nullptr, *edit_);
        result = te::insertClipWithState (*slot, state); // 엔진이 칸에 맞게 처음을 0 으로, 길이만큼 돌게 한다
        if (result == nullptr)
            return;
        result->setMuted (false);
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (result))
            prepareAudioLoop (*this, *audio, startBeat, lengthBeats);
        else if (auto* midi = dynamic_cast<te::MidiClip*> (result))
        {
            const auto offset = dynamic_cast<te::MidiClip&> (region).getOffsetInBeats().inBeats();
            midi->setLoopRangeBeats ({ te::BeatPosition::fromBeats (offset), te::BeatPosition::fromBeats (offset + lengthBeats) });
        }
    });
    return result;
}

te::Clip* Session::copyCellToCell (te::Clip& cell, te::AudioTrack& track, int scene)
{
    if (cell.getClipSlot() == nullptr || isStack (track))
        return nullptr;
    te::Clip* result = nullptr;
    batch ("Copy loop", [&]
    {
        auto* slot = cellSlot (track, scene, true);
        if (slot == nullptr || slot->getClip() == &cell)
            return;
        if (auto* old = slot->getClip())
            old->removeFromParent();
        auto state = cell.state.createCopy();
        te::EditItemID::remapIDs (state, nullptr, *edit_);
        result = te::insertClipWithState (*slot, state);
    });
    return result;
}

te::MidiClip* Session::createCellLoop (te::AudioTrack& track, int scene, double lengthBeats)
{
    if (isStack (track) || isAudioTrack (track))
        return nullptr;
    te::MidiClip* result = nullptr;
    lengthBeats = juce::jmax (1.0, lengthBeats);
    batch ("New loop", [&]
    {
        auto* slot = cellSlot (track, scene, true);
        if (slot == nullptr)
            return;
        if (auto* old = slot->getClip())
            old->removeFromParent();
        const te::TimeRange range (te::TimePosition(), te::TimePosition::fromSeconds (beatsToSeconds (lengthBeats) - beatsToSeconds (0.0)));
        auto clip = te::insertMIDIClip (*slot, track.getName(), range);
        result = clip.get();
        if (result != nullptr)
            result->setLoopRangeBeats ({ te::BeatPosition(), te::BeatPosition::fromBeats (lengthBeats) });
    });
    return result;
}

void Session::setCellLength (te::Clip& clip, double lengthBeats)
{
    lengthBeats = juce::jmax (0.25, lengthBeats);
    newTransaction ("Loop length");
    const auto loop = clip.getLoopRangeBeats();
    clip.setLoopRangeBeats ({ loop.getStart(), loop.getStart() + te::BeatDuration::fromBeats (lengthBeats) });
    if (dynamic_cast<te::MidiClip*> (&clip) != nullptr)
        clip.setLength (te::TimeDuration::fromSeconds (beatsToSeconds (lengthBeats) - beatsToSeconds (0.0)), true);
}

void Session::deleteCell (te::AudioTrack& track, int scene)
{
    if (auto* clip = cellClip (track, scene))
    {
        if (auto handle = clip->getLaunchHandle())
            handle->stop ({});
        deleteClip (*clip);
    }
}

te::Clip* Session::copyCellToArrangement (te::AudioTrack& track, int scene, double atBeat)
{
    auto* cell = cellClip (track, scene);
    if (cell == nullptr)
        return nullptr;
    te::Clip* result = nullptr;
    const auto lengthBeats = cellLengthBeats (*cell);
    atBeat = juce::jmax (0.0, atBeat);
    batch ("Copy loop to arrangement", [&]
    {
        auto state = cell->state.createCopy();
        te::EditItemID::remapIDs (state, nullptr, *edit_);
        result = track.insertClipWithState (state);
        if (result == nullptr)
            return;
        // 편곡에서는 한 바퀴 길이의 리전으로 (반복은 리전 메뉴의 "반복"으로)
        const auto start = te::TimePosition::fromSeconds (beatsToSeconds (atBeat));
        const auto end = te::TimePosition::fromSeconds (beatsToSeconds (atBeat + lengthBeats));
        result->setPosition ({ { start, end }, result->getPosition().getOffset() });
        select (&track, result);
    });
    return result;
}

//==============================================================================
// 틀기 · 멈추기
void Session::setLaunchQuantisationBars (double bars)
{
    // 0 = 바로, 0.25 = 한 박(4/4 기준 4분의 1 마디), 1 · 2 · 4 마디
    launchBars_ = bars;
}

std::optional<te::MonotonicBeat> Session::nextLaunchBeat() const
{
    auto* context = edit_->getTransport().getCurrentPlaybackContext();
    if (context == nullptr)
        return std::nullopt;
    const auto sync = context->getSyncPoint();
    if (! sync)
        return std::nullopt;
    if (launchBars_ <= 0.0)
        return sync->monotonicBeat;

    // 다음 경계 (바로 지나친 경계에 아주 가까우면 그 경계로 친다: 박자 맞춰 누른 손가락은 조금 늦는다)
    const auto map = barMap();
    const auto now = sync->beat.inBeats();
    const auto grace = 0.06;
    const auto nextBoundary = [&] (double beat)
    {
        if (launchBars_ < 1.0)
        {
            const auto unit = map.unitAt (beat);
            return std::ceil ((beat - grace) / unit - 1.0e-9) * unit;
        }
        const auto step = juce::jmax (1, juce::roundToInt (launchBars_));
        auto bar = map.barAt (beat - grace);
        if (map.barStart (bar) < beat - grace - 1.0e-9)
            ++bar;
        while (bar % step != 0)
            ++bar;
        return map.barStart (bar);
    };

    auto target = nextBoundary (now);
    auto distance = target - now;

    // 사이클 재생 중이면 사이클 끝을 넘는 자리는 사이클 처음에서 다시 센다
    auto& transport = edit_->getTransport();
    if (transport.looping.get())
    {
        const auto loopStart = loopStartBeat(), loopEnd = loopEndBeat();
        if (now < loopEnd && target >= loopEnd - 1.0e-9)
        {
            auto fromStart = nextBoundary (loopStart + grace);
            if (fromStart < loopStart || fromStart >= loopEnd)
                fromStart = loopStart;
            distance = (loopEnd - now) + (fromStart - loopStart);
        }
    }
    return te::MonotonicBeat { sync->monotonicBeat.v + te::BeatDuration::fromBeats (juce::jmax (0.0, distance)) };
}

void Session::stopOtherCells (te::AudioTrack& track, te::Clip* keep, std::optional<te::MonotonicBeat> at)
{
    for (auto* slot : track.getClipSlotList().getClipSlots())
        if (auto* clip = slot != nullptr ? slot->getClip() : nullptr; clip != nullptr && clip != keep)
            if (auto handle = clip->getLaunchHandle())
                if (handle->getPlayingStatus() == te::LaunchHandle::PlayState::playing || handle->getQueuedStatus())
                    handle->stop (at);
}

bool Session::launchCell (te::AudioTrack& track, int scene)
{
    auto* clip = cellClip (track, scene);
    auto handle = clip != nullptr ? clip->getLaunchHandle() : nullptr;
    if (handle == nullptr)
        return false;

    pendingReturn_.removeFirstMatchingValue (track.itemID);
    auto& transport = edit_->getTransport();
    if (! transport.isPlaying())
    {
        // 멈춰 있으면: 지금 마디의 처음부터 재생을 시작하고 그 자리에서 바로 돈다
        transport.setPosition (te::TimePosition::fromSeconds (beatsToSeconds (floorToBar (juce::jmax (0.0, positionBeats())))));
        transport.ensureContextAllocated();
        if (auto* context = transport.getCurrentPlaybackContext())
            context->blockUntilSyncPointChange();
        stopOtherCells (track, clip, std::nullopt);
        handle->play (std::nullopt);
        notePerformance (track, clip, std::nullopt);
        transport.play (false);
    }
    else
    {
        const auto at = nextLaunchBeat();
        stopOtherCells (track, clip, at);
        handle->play (at);
        notePerformance (track, clip, at);
    }
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
    return true;
}

void Session::stopCell (te::AudioTrack& track, int scene)
{
    if (auto* clip = cellClip (track, scene))
        if (auto handle = clip->getLaunchHandle())
        {
            const auto at = isPlaying() ? nextLaunchBeat() : std::nullopt;
            handle->stop (at);
            notePerformance (track, nullptr, at);
        }
}

void Session::stopTrackCells (te::AudioTrack& track)
{
    const auto at = isPlaying() ? nextLaunchBeat() : std::nullopt;
    stopOtherCells (track, nullptr, at);
    notePerformance (track, nullptr, at);
}

void Session::launchScene (int scene)
{
    const auto list = liveLoopTracks();
    bool any = false;
    for (auto* t : list)
        any = any || cellClip (*t, scene) != nullptr;
    if (! any)
        return;

    auto& transport = edit_->getTransport();
    const auto wasPlaying = transport.isPlaying();
    std::optional<te::MonotonicBeat> at;
    if (! wasPlaying)
    {
        transport.setPosition (te::TimePosition::fromSeconds (beatsToSeconds (floorToBar (juce::jmax (0.0, positionBeats())))));
        transport.ensureContextAllocated();
        if (auto* context = transport.getCurrentPlaybackContext())
            context->blockUntilSyncPointChange();
    }
    else
        at = nextLaunchBeat();

    // 장면의 칸을 모두 같은 박에서 튼다. 그 장면에서 빈 칸인 트랙은 멈춘다 (Logic 처럼)
    for (auto* t : list)
    {
        auto* clip = cellClip (*t, scene);
        stopOtherCells (*t, clip, at);
        notePerformance (*t, clip, at);
        if (clip != nullptr)
            if (auto handle = clip->getLaunchHandle())
            {
                pendingReturn_.removeFirstMatchingValue (t->itemID);
                handle->play (at);
            }
    }
    if (! wasPlaying)
        transport.play (false);
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
}

void Session::stopAllCells (bool immediately)
{
    const auto at = immediately || ! isPlaying() ? std::nullopt : nextLaunchBeat();
    for (auto* t : te::getAudioTracks (*edit_))
    {
        stopOtherCells (*t, nullptr, at);
        notePerformance (*t, nullptr, at);
    }
}

//==============================================================================
void Session::insertScene (int at)
{
    batch ("Insert scene", [&]
    {
        auto& scenes = edit_->getSceneList();
        scenes.ensureNumberOfScenes (at);
        scenes.insertScene (juce::jlimit (0, scenes.getNumScenes(), at));
    });
}

void Session::deleteScene (int scene)
{
    auto& scenes = edit_->getSceneList();
    if (! juce::isPositiveAndBelow (scene, scenes.getNumScenes()))
        return;
    for (auto* t : liveLoopTracks())
        if (auto* clip = cellClip (*t, scene))
            if (auto handle = clip->getLaunchHandle())
                handle->stop ({});
    batch ("Delete scene", [&] { scenes.deleteScene (*scenes.getScenes()[scene]); });
}

void Session::duplicateScene (int scene)
{
    if (! juce::isPositiveAndBelow (scene, sceneCount()))
        return;
    batch ("Duplicate scene", [&]
    {
        edit_->getSceneList().insertScene (scene + 1);
        for (auto* t : liveLoopTracks())
            if (auto* clip = cellClip (*t, scene))
                copyCellToCell (*clip, *t, scene + 1);
    });
}

void Session::moveScene (int from, int to)
{
    if (from == to || ! juce::isPositiveAndBelow (from, sceneCount()) || ! juce::isPositiveAndBelow (to, sceneCount()))
        return;
    batch ("Move scene", [&] { edit_->getSceneList().moveScene (from, to); });
}

//==============================================================================
Session::CellTrigger Session::cellTrigger (const te::Clip& clip) const
{
    return (CellTrigger) juce::jlimit (0, 3, (int) clip.state.getProperty ("pdTrigger", 0));
}

void Session::setCellTrigger (te::Clip& clip, CellTrigger mode)
{
    batch ("Cell trigger", [&]
    {
        auto* um = &undoManager();
        if (mode == CellTrigger::toggle)
            clip.state.removeProperty ("pdTrigger", um);
        else
            clip.state.setProperty ("pdTrigger", (int) mode, um);
        // 한 번만: 엔진의 '한 바퀴 뒤 멈춤' 을 쓴다
        if (mode == CellTrigger::oneShot)
        {
            clip.followActionDurationType = te::Clip::FollowActionDurationType::loops;
            clip.followActionNumLoops = 1.0;
        }
        else
            clip.followActionNumLoops = 0.0;
    });
    edit_->restartPlayback();
}

//==============================================================================
double Session::songBeatFor (std::optional<te::MonotonicBeat> at) const
{
    if (at)
        if (auto* context = edit_->getTransport().getCurrentPlaybackContext())
            if (const auto sync = context->getSyncPoint())
                return sync->beat.inBeats() + (at->v - sync->monotonicBeat.v).inBeats();
    return positionBeats();
}

void Session::notePerformance (te::AudioTrack& track, te::Clip* cell, std::optional<te::MonotonicBeat> at)
{
    if (! perfRecording_)
        return;
    perfEvents_.push_back ({ track.itemID, songBeatFor (at), cell != nullptr ? cell->state.createCopy() : juce::ValueTree() });
}

void Session::setPerformanceRecording (bool on)
{
    if (on == perfRecording_)
        return;
    if (on)
    {
        perfEvents_.clear();
        perfRecording_ = true;
        // 이미 도는 칸도 지금 자리부터 적는다
        for (auto* t : liveLoopTracks())
            for (auto* slot : t->getClipSlotList().getClipSlots())
                if (auto* clip = slot != nullptr ? slot->getClip() : nullptr)
                    if (auto handle = clip->getLaunchHandle(); handle != nullptr && handle->getPlayingStatus() == te::LaunchHandle::PlayState::playing)
                        perfEvents_.push_back ({ t->itemID, positionBeats(), clip->state.createCopy() });
        for (auto* l : listeners_.getListeners()) l->selectionChanged();
        return;
    }
    finishPerformanceRecording (positionBeats());
}

int Session::finishPerformanceRecording (double endBeat)
{
    perfRecording_ = false;
    auto events = std::move (perfEvents_);
    perfEvents_.clear();
    std::stable_sort (events.begin(), events.end(), [] (const PerfEvent& a, const PerfEvent& b) { return a.beat < b.beat; });
    int made = 0;
    batch ("Performance recording", [&]
    {
        for (auto* track : liveLoopTracks())
        {
            std::vector<PerfEvent*> mine;
            for (auto& e : events)
                if (e.track == track->itemID)
                    mine.push_back (&e);
            for (size_t i = 0; i < mine.size(); ++i)
            {
                if (! mine[i]->cell.isValid())
                    continue;
                const auto from = juce::jmax (0.0, mine[i]->beat);
                const auto to = i + 1 < mine.size() ? mine[i + 1]->beat : endBeat;
                // 한 바퀴씩 이어 붙이고 마지막은 잘라낸다 (편곡에서 '칸을 편곡에 놓기' 와 같은 리전)
                const auto oneShot = (int) mine[i]->cell.getProperty ("pdTrigger", 0) == (int) CellTrigger::oneShot;
                double length = 0.0;
                for (auto at = from; at < to - 1.0e-3; at += length)
                {
                    auto state = mine[i]->cell.createCopy();
                    te::EditItemID::remapIDs (state, nullptr, *edit_);
                    state.removeProperty ("pdTrigger", nullptr);
                    auto* clip = track->insertClipWithState (state);
                    if (clip == nullptr)
                        break;
                    clip->followActionNumLoops = 0.0;
                    length = juce::jmax (0.25, cellLengthBeats (*clip));
                    clip->setPosition ({ { te::TimePosition::fromSeconds (beatsToSeconds (at)), te::TimePosition::fromSeconds (beatsToSeconds (juce::jmin (to, at + length))) },
                                         clip->getPosition().getOffset() });
                    ++made;
                    if (oneShot)
                        break; // 한 번만 칸은 한 바퀴로 끝
                }
            }
        }
    });
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
    return made;
}

bool Session::anyCellPlaying() const
{
    for (auto* t : te::getAudioTracks (*edit_))
        if (trackPlaysCells (*t))
            return true;
    return false;
}

bool Session::trackPlaysCells (te::AudioTrack& track) const
{
    for (auto* slot : track.getClipSlotList().getClipSlots())
        if (auto* clip = slot != nullptr ? slot->getClip() : nullptr)
            if (auto handle = clip->getLaunchHandle())
                if (handle->getPlayingStatus() == te::LaunchHandle::PlayState::playing
                    || (handle->getQueuedStatus() && *handle->getQueuedStatus() == te::LaunchHandle::QueueState::playQueued))
                    return true;
    return false;
}

bool Session::trackFollowsCells (te::AudioTrack& track) const { return track.playSlotClips.get(); }

void Session::returnToArrangement (bool immediately)
{
    // 칸을 멈추고 (다음 경계에서), 멈춘 트랙부터 편곡의 리전을 다시 튼다
    stopAllCells (immediately);
    for (auto* t : te::getAudioTracks (*edit_))
    {
        if (immediately || ! trackPlaysCells (*t))
            t->playSlotClips = false;
        else
            pendingReturn_.addIfNotAlreadyThere (t->itemID);
    }
    if (! pendingReturn_.isEmpty())
        liveLoopTimer_.startTimer (25);
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
}

bool Session::recordIntoCell (te::AudioTrack& track, int scene, int bars)
{
    if (isStack (track) || recording_ || scene < 0 || bars < 1)
        return false;
    select (&track, nullptr); // 녹음은 고른 트랙으로 간다
    const auto map = barMap();
    double start;
    if (isPlaying())
    {
        const auto now = positionBeats();
        start = map.barStart (map.barAt (now - 0.06) + 1); // 다음 마디 (방금 지난 마디선에 아주 가까우면 그 마디)
        if (now - map.floorToBar (now) < 0.06)
            start = map.floorToBar (now);
    }
    else
    {
        start = map.floorToBar (juce::jmax (0.0, positionBeats()));
        seek (start);
    }
    const auto end = map.barStart (map.barAt (start + 1.0e-6) + bars);
    if (! startRecording())
        return false;
    cellRecord_ = { track.itemID, scene, start, end, true };
    liveLoopTimer_.startTimer (25);
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
    return true;
}

bool Session::isRecordingCell (te::AudioTrack& track, int scene) const
{
    return cellRecord_.active && recording_ && cellRecord_.track == track.itemID && cellRecord_.scene == scene;
}

void Session::finishCellRecording()
{
    const auto rec = cellRecord_;
    cellRecord_.active = false;
    auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, rec.track));
    if (recAudio_)
    {
        // 오디오: 받은 테이크에서 녹음할 마디만 잘라 칸에 넣는다 (앞뒤는 버린다)
        auto* take = stopAudioRecording();
        if (track == nullptr || take == nullptr)
            return;
        const auto takeId = take->itemID;
        {
            ScopedSameTransaction same (*this);
            batch ("Record loop", [&]
            {
                std::vector<te::EditItemID> pieces { takeId };
                te::Clip* middle = te::findClipForID (*edit_, takeId);
                if (middle != nullptr && clipStartBeat (*middle) < rec.start - 1.0e-6)
                    if (auto* right = splitClip (*middle, rec.start))
                    {
                        pieces.push_back (right->itemID);
                        middle = right;
                    }
                if (middle != nullptr && clipStartBeat (*middle) + clipLengthBeats (*middle) > rec.end + 1.0e-6)
                    if (auto* right = splitClip (*middle, rec.end))
                        pieces.push_back (right->itemID);
                if (middle != nullptr)
                    copyToCell (*middle, *track, rec.scene);
                for (auto id : pieces)
                    if (auto* c = te::findClipForID (*edit_, id); c != nullptr && c->getClipSlot() == nullptr)
                        c->removeFromParent();
            });
        }
        launchCell (*track, rec.scene);
        for (auto* l : listeners_.getListeners()) l->selectionChanged();
        return;
    }
    auto* recorded = stopRecording();
    if (track == nullptr)
        return;
    {
        ScopedSameTransaction same (*this); // 녹음과 칸으로 옮기는 것을 되돌리기 한 번으로
        batch ("Record loop", [&]
        {
            auto* loop = createCellLoop (*track, rec.scene, rec.end - rec.start);
            if (loop == nullptr)
                return;
            if (recorded != nullptr)
            {
                const auto clipStart = clipStartBeat (*recorded);
                const auto offset = recorded->getOffsetInBeats().inBeats();
                for (auto* n : recorded->getSequence().getNotes())
                {
                    const auto beat = clipStart + n->getStartBeat().inBeats() - offset;
                    if (beat >= rec.start - 0.05 && beat < rec.end - 1.0e-6)
                        loop->getSequence().addNote (n->getNoteNumber(), te::BeatPosition::fromBeats (juce::jmax (0.0, beat - rec.start)),
                                                     te::BeatDuration::fromBeats (juce::jmin (n->getLengthBeats().inBeats(), rec.end - juce::jmax (beat, rec.start))),
                                                     n->getVelocity(), 0, &undoManager());
                }
                recorded->removeFromParent();
            }
        });
    }
    launchCell (*track, rec.scene); // 녹음이 끝난 마디선에서 바로 이어 돈다
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
}

void Session::pollLiveLoops()
{
    if (cellRecord_.active)
    {
        if (! recording_)
            cellRecord_.active = false; // 사람이 먼저 멈췄다: 보통 녹음처럼 편곡에 남는다
        else if (positionBeats() >= cellRecord_.end - 0.02)
            finishCellRecording();
    }
    for (int i = pendingReturn_.size(); --i >= 0;)
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, pendingReturn_[i]));
        if (t == nullptr)
        {
            pendingReturn_.remove (i);
            continue;
        }
        if (! trackPlaysCells (*t))
        {
            t->playSlotClips = false;
            pendingReturn_.remove (i);
        }
    }
    if (pendingReturn_.isEmpty() && ! cellRecord_.active)
        liveLoopTimer_.stopTimer();
}

} // namespace pd
