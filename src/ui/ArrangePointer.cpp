// 트랙 화면의 손가락 · 마우스: 고르기 · 옮기기 · 길이 · 화면 이동 · 끌어 놓기
#include "Motion.h"
#include "../engine/PerfLog.h"
#include "ArrangeView.h"
#include "Haptics.h"
#include "AppSettings.h"
#include "../plugins/BuiltIns.h"
#include "SampleDrag.h"
#include "../engine/SampleLibrary.h"
#include "ArrangeInternal.h"

namespace pd
{

void ArrangeView::reorderDrag (TrackHeader& header, float dy, int phase)
{
    const auto from = headers_.indexOf (&header);
    if (from < 0)
        return;

    // 놓일 자리: 집은 헤더의 가운데가 지나간 줄 수만큼
    const auto steps = juce::roundToInt (dy / (float) trackHeight_);
    auto to = juce::jlimit (0, headers_.size() - 1, from + steps);

    // 묶음(트랙 스택)은 한 덩어리다: 묶음에 든 트랙은 제 묶음 안에서만 움직이고,
    // 그 밖의 트랙은 남의 묶음 한가운데에 놓이지 않고 그 묶음의 위나 아래 끝으로 간다
    int unitDelta = 0;
    const auto list = rows();
    if (list.size() == headers_.size() && juce::isPositiveAndBelow (from, list.size()))
    {
        const auto unitOf = [&] (int row)
        {
            auto* owner = session_.stackOf (*list[row]);
            return owner != nullptr ? owner : list[row];
        };
        auto* dragged = list[from];
        if (auto* owner = session_.stackOf (*dragged))
        {
            int first = from, last = from;
            while (first > 0 && session_.stackOf (*list[first - 1]) == owner)
                --first;
            while (last < list.size() - 1 && session_.stackOf (*list[last + 1]) == owner)
                ++last;
            to = juce::jlimit (first, last, to);
            unitDelta = to - from;
        }
        else
        {
            if (unitOf (to) == dragged)
                to = from; // 제 묶음 안에서는 움직인 것이 아니다
            else if (to > from)
                while (to < list.size() - 1 && unitOf (to + 1) == unitOf (to))
                    ++to;
            else
                while (to > 0 && unitOf (to - 1) == unitOf (to))
                    --to;

            te::AudioTrack* previous = nullptr;
            for (int row = juce::jmin (from, to); row <= juce::jmax (from, to); ++row)
                if (auto* unit = unitOf (row); unit != dragged && unit != previous)
                {
                    ++unitDelta;
                    previous = unit;
                }
            if (to < from)
                unitDelta = -unitDelta;
        }
    }

    if (phase == 2)
    {
        reorderFrom_ = reorderTo_ = -1;
        header.setTransform ({});
        header.setAlpha (1.0f);
        const auto id = headerIds_[from];
        if (unitDelta != 0)
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
            {
                session_.moveTrack (*t, unitDelta);
                haptics::tick();
                ++editCount_;
            }
        layoutHeaders();
        repaint();
        return;
    }

    if (to != reorderTo_ && phase == 1)
        haptics::tick(); // 한 줄 넘어갈 때마다 톡
    reorderFrom_ = from;
    reorderTo_ = to;
    header.toFront (false);
    header.setAlpha (0.86f);
    // 집어 든 헤더는 손가락을 따라가고 살짝 커진다
    const auto c = header.getBounds().toFloat().getCentre();
    header.setTransform (juce::AffineTransform::scale (1.03f, 1.03f, c.x, c.y).translated (0.0f, dy));
    repaint();
}

ArrangeView::Hit ArrangeView::hitTest (juce::Point<float> p, PointerKind kind) const
{
    Hit hit;
    if (p.x < lanesLeft() || p.y < rulerHeight)
        return hit;

    const auto allTracks = rows();
    const auto index = trackIndexAt (p.y);
    if (! juce::isPositiveAndBelow (index, allTracks.size()))
        return hit;

    hit.trackIndex = index;
    hit.track = allTracks[index];

    const auto& clips = hit.track->getClips();
    for (int i = clips.size(); --i >= 0;)
    {
        const auto b = clipBounds (*clips[i], index);
        if (b.contains (p))
        {
            hit.clip = clips[i];
            const auto edge = juce::jmin (PointerInput::grabMargin (kind) + 4.0f, b.getWidth() * 0.3f);
            hit.onRightEdge = p.x > b.getRight() - edge;
            break;
        }
    }

    return hit;
}

//==============================================================================
void ArrangeView::pointerDown (const PointerEvent& ev)
{
    downEvent_ = lastEvent_ = ev;
    moved_ = false;
    drag_ = Drag::none;
    dragClipId_ = {};
    originals_.clear();

    if (ev.pos.x < lanesLeft())
    {
        // 왼쪽 위 칸을 톡 = 트랙 헤더 접기 ↔ 펴기, 코드 트랙 머리 칸 = 코드 트랙 메뉴
        if (cornerArea().contains (ev.pos))
            setHeadersFolded (! headersFolded_);
        else if (chordLaneVisible() && chordHeaderArea().contains (ev.pos))
        {
            drag_ = Drag::done;
            showChordLaneMenu (-1, session_.floorToBar (juce::jmax (0.0, session_.positionBeats())), ev.pos);
        }
        return;
    }

    // 코드 트랙 줄: 코드를 끌면 옮기고, 톡 = 고치기 (빈 곳 = 새 코드)
    if (chordLaneVisible() && ev.pos.y >= rulerBand_ && ev.pos.y < rulerHeight)
    {
        chordLaneDown (ev);
        return;
    }

    // 눈금자 (Logic iPad처럼): 아래쪽 줄·재생헤드 근처 = 재생헤드 잡고 끌기, 위쪽 노란 띠 줄 = 사이클 구간 끌기,
    //   톡 = 거기로 이동(뗄 때), 두 번 톡 = 거기서 재생 / 정지
    if (ev.pos.y < rulerBand_)
    {
        // 마커 깃발을 톡 = 그 자리로
        if (const auto marker = markerAt (ev.pos, ev.kind); marker >= 0 && ev.clicks < 2)
        {
            session_.seek (session_.markers()[(size_t) marker].beat);
            haptics::tick();
            drag_ = Drag::done;
            repaint();
            return;
        }
        const auto headX = beatToX (session_.positionBeats());
        const auto nearHead = std::abs (ev.pos.x - headX) <= playheadGrab (ev.kind);
        if (ev.clicks >= 2)
        {
            if (session_.isPlaying())
                session_.togglePlay();
            else
            {
                session_.seek (juce::jmax (0.0, std::floor (xToBeat (ev.pos.x))));
                session_.togglePlay();
            }
            drag_ = Drag::done;
            return;
        }

        const auto loopRow = ev.pos.y < rulerBand_ * 0.42f;
        if (nearHead || ! loopRow)
        {
            drag_ = Drag::playhead;
            scrubGrabbedHead_ = nearHead;
            scrubOffset_ = nearHead ? headX - ev.pos.x : 0.0f;
            scrubLastBar_ = session_.barIndexAt (session_.positionBeats());
            if (nearHead)
                haptics::tick(); // 잡혔다는 느낌
            repaint();
            return;
        }

        drag_ = Drag::ruler;
        return;
    }

    if (mode_ == Mode::automation && autoPointerDown (ev))
        return;

    auto hit = hitTest (ev.pos, ev.kind);
    const auto selectMode = selectMod_ || ev.mods.isShiftDown();
    // 고른 리전의 손잡이가 먼저다 (리전 밖으로 나온 부분까지). 그 자리를 두 번 톡 하면 손잡이가 아니라 그 자리를 톡 한 것이다
    holdingHandle_ = ! selectMode && ev.clicks < 2 && trimHandleAt (ev.pos, ev.kind, hit);

    if (hit.clip != nullptr)
    {
        // Select: 여러 클립 골랐다 풀기
        if (selectMode)
        {
            if (isSelected (hit.clip) && session_.selectedAnyClip() != hit.clip)
                extraSelection_.erase (hit.clip->itemID);
            else if (! isSelected (hit.clip))
            {
                if (auto* primary = session_.selectedAnyClip())
                    extraSelection_.insert (primary->itemID);
                session_.select (hit.track, hit.clip);
            }
            drag_ = Drag::done;
            repaint();
            return;
        }

        // Split: 누른 자리(스냅)에서 자르기
        if (mode_ == Mode::split)
        {
            const auto beat = std::round (xToBeat (ev.pos.x) / snapGrid()) * snapGrid();
            if (session_.splitClip (*hit.clip, beat) != nullptr)
                ++editCount_;
            drag_ = Drag::done;
            repaint();
            return;
        }

        if (! isSelected (hit.clip))
            extraSelection_.clear();
        session_.select (hit.track, hit.clip);

        if (ev.clicks >= 2 && dynamic_cast<te::MidiClip*> (hit.clip) != nullptr)
        {
            drag_ = Drag::done; // 떼는 순간 선택이 풀리지 않게
            if (onOpenEditor != nullptr)
                onOpenEditor();
            return;
        }

        // 고른 오디오 리전의 위쪽 모서리 손잡이 = 페이드 (Logic 의 페이드 도구처럼 안쪽으로 끈다)
        if (const auto handle = fadeHandleAt (*hit.clip, hit.trackIndex, ev.pos, ev.kind); handle != 0 && mode_ == Mode::trim)
        {
            drag_ = handle == 1 ? Drag::fadeIn : Drag::fadeOut;
            dragClipId_ = hit.clip->itemID;
            fadeMovedOnce_ = false;
            fadeStartBeats_ = handle == 1 ? session_.clipFadeInBeats (*hit.clip) : session_.clipFadeOutBeats (*hit.clip);
            haptics::tick();
            return;
        }

        drag_ = hit.onRightEdge ? Drag::resize : hit.onLeftEdge ? Drag::trimStart : Drag::move;
        dragClipId_ = hit.clip->itemID;
        if (drag_ != Drag::move && ev.kind == PointerKind::touch)
            haptics::tick(); // 잡혔다는 느낌

        const auto allTracks = rows();
        for (auto* c : selectedClips())
            originals_.push_back ({ c->itemID, session_.clipStartBeat (*c), session_.clipLengthBeats (*c),
                                    allTracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())) });

        ghostDeltaBeats_ = 0.0;
        ghostDeltaTracks_ = 0;
        ghostLength_ = session_.clipLengthBeats (*hit.clip);
        ghostStart_ = session_.clipStartBeat (*hit.clip);
        return;
    }

    if (hit.track != nullptr && ev.clicks >= 2)
    {
        const auto start = session_.floorToBar (xToBeat (ev.pos.x));
        if (session_.createClip (*hit.track, start, session_.beatsPerBarAt (start)) == nullptr)
            session_.select (hit.track, nullptr); // 묶음 트랙에는 리전이 생기지 않는다: 트랙만 고른다
        extraSelection_.clear();
        ++editCount_;
        drag_ = Drag::done;
        return;
    }

    // 빈 레인에서 재생헤드 선을 잡으면 끌기 (손가락으로 헤드까지 올라가지 않아도 되게)
    if (hit.clip == nullptr && ev.pos.x >= lanesLeft())
    {
        const auto headX = beatToX (session_.positionBeats());
        if (std::abs (ev.pos.x - headX) <= playheadGrab (ev.kind) * 0.6f)
        {
            drag_ = Drag::playhead;
            scrubGrabbedHead_ = true;
            scrubOffset_ = headX - ev.pos.x;
            scrubLastBar_ = session_.barIndexAt (session_.positionBeats());
            haptics::tick();
            repaint();
            return;
        }
    }

    if (ev.kind == PointerKind::touch)
        drag_ = Drag::touchPending;
}

void ArrangeView::scrubTo (float x)
{
    // 가장자리로 끌면 화면이 따라간다
    const auto edge = 32.0f;
    if (x > (float) getWidth() - edge)
        scrollBeats_ += (x - ((float) getWidth() - edge)) / pixelsPerBeat_ * 0.5;
    else if (x < lanesLeft() + edge && scrollBeats_ > 0.0)
        scrollBeats_ = juce::jmax (0.0, scrollBeats_ - (lanesLeft() + edge - x) / pixelsPerBeat_ * 0.5);
    clampView();

    const auto beat = juce::jmax (0.0, xToBeat (x + scrubOffset_));
    session_.seek (beat);
    const auto bar = session_.barIndexAt (beat);
    if (bar != scrubLastBar_)
    {
        scrubLastBar_ = bar;
        haptics::tick(); // 마디를 지날 때마다 톡
    }
    repaint();
}

void ArrangeView::pointerDrag (const PointerEvent& ev)
{
    if (ev.pos.getDistanceFrom (downEvent_.pos) > 6.0f)
        moved_ = true;

    const auto dxBeats = (ev.pos.x - downEvent_.pos.x) / pixelsPerBeat_;
    const auto grid = snapGrid();

    switch (drag_)
    {
        case Drag::ruler:
            repaint();
            break;

        case Drag::chord:
            if (moved_)
            {
                // 격자에 맞춰 옮긴다 (잡은 자리와 코드 처음 사이를 지킨다)
                const auto wanted = juce::jmax (0.0, xToBeat (ev.pos.x) - chordGrabOffset_);
                const auto snapped = juce::jmax (0.0, std::round (wanted / grid) * grid);
                if (std::abs (snapped - chordDragBeat_) > 1.0e-9)
                {
                    chordDragBeat_ = snapped;
                    haptics::tick();
                }
                repaint();
            }
            break;

        case Drag::marquee:
            marquee_ = juce::Rectangle<float> (downEvent_.pos, ev.pos);
            selectInMarquee();
            repaint();
            break;

        case Drag::playhead:
            // 헤드를 잡았으면 바로 따라오고, 다른 곳에서 시작했으면 조금 움직인 뒤부터 (톡과 구분)
            if (scrubGrabbedHead_ || moved_)
                scrubTo (ev.pos.x);
            break;

        case Drag::fadeIn:
        case Drag::fadeOut:
            if (auto* clip = te::findClipForID (session_.edit(), dragClipId_); clip != nullptr && moved_)
            {
                // 잡은 자리에서 움직인 만큼만 바꾼다 (손잡이를 잡는 순간 값이 튀지 않게), 격자의 절반 단위로
                const auto step = grid * 0.5;
                const auto length = session_.clipLengthBeats (*clip);
                const auto wanted = fadeStartBeats_ + (drag_ == Drag::fadeIn ? dxBeats : -dxBeats);
                const auto fade = juce::jlimit (0.0, length, std::round (wanted / step) * step);
                if (drag_ == Drag::fadeIn)
                    session_.setClipFades (*clip, fade, -1.0, ! fadeMovedOnce_);
                else
                    session_.setClipFades (*clip, -1.0, fade, ! fadeMovedOnce_);
                fadeMovedOnce_ = true;
                repaint();
            }
            break;

        case Drag::autoBrush:
        {
            const auto tracks = rows();
            for (int i = 0; i < tracks.size(); ++i)
                if (tracks[i]->itemID == autoTrackId_)
                {
                    brushPoints_.push_back ({ xToBeat (ev.pos.x), autoYToValue (i, ev.pos.y) });
                    autoReadout_ = session_.automationTextFor (autoParamFor (*tracks[i]), brushPoints_.back().value);
                    autoReadoutAt_ = ev.pos;
                }
            repaint();
            break;
        }

        case Drag::autoCurve:
        {
            const auto tracks = rows();
            for (int i = 0; i < tracks.size(); ++i)
                if (tracks[i]->itemID == autoTrackId_ && moved_)
                {
                    const auto c = juce::jlimit (-1.0f, 1.0f, curveStart_ + (autoDownPos_.y - ev.pos.y) / juce::jmax (30.0f, (float) trackHeight_ * 0.8f));
                    session_.setAutomationCurveFor (autoParamFor (*tracks[i]), autoIndex_, c, ! autoMovedOnce_);
                    autoMovedOnce_ = true;
                    repaint();
                }
            break;
        }

        case Drag::autoPoint:
        {
            const auto tracks = rows();
            // 고른 점이 여럿이고 잡은 점이 그중 하나면 함께 움직인다
            if (autoSelection_.size() >= 2 && autoSelection_.count (autoIndex_) != 0 && moved_)
            {
                for (int i = 0; i < tracks.size(); ++i)
                    if (tracks[i]->itemID == autoTrackId_)
                    {
                        auto* param = autoParamFor (*tracks[i]);
                        const auto points = session_.automationFor (param);
                        if (! juce::isPositiveAndBelow (autoIndex_, (int) points.size()))
                            break;
                        const auto& held = points[(size_t) autoIndex_];
                        const auto beat = juce::jmax (0.0, std::round (xToBeat (ev.pos.x) / grid) * grid);
                        const auto value = autoYToValue (i, ev.pos.y);
                        const std::vector<int> chosen (autoSelection_.begin(), autoSelection_.end());
                        const auto heldValue = held.value;
                        const auto now = session_.moveAutomationPointsFor (param, chosen, beat - held.beat, value - heldValue, ! autoMovedOnce_);
                        autoMovedOnce_ = true;
                        autoSelection_ = std::set<int> (now.begin(), now.end());
                        // 잡은 점의 새 번호
                        const auto after = session_.automationFor (param);
                        for (auto n : now)
                            if (std::abs (after[(size_t) n].beat - beat) < 1.0e-6)
                                autoIndex_ = n;
                        autoReadout_ = session_.automationTextFor (param, value);
                        autoReadoutAt_ = { beatToX (beat), autoValueToY (i, value) };
                        repaint();
                    }
                break;
            }
            for (int i = 0; i < tracks.size(); ++i)
            {
                if (tracks[i]->itemID != autoTrackId_ || ! moved_)
                    continue;
                // 박은 격자에 붙이고, 값은 손가락 높이 그대로
                const auto beat = juce::jmax (0.0, std::round (xToBeat (ev.pos.x) / grid) * grid);
                const auto value = autoYToValue (i, ev.pos.y);
                autoIndex_ = session_.moveAutomationPointFor (autoParamFor (*tracks[i]), autoIndex_, beat, value, ! autoMovedOnce_);
                autoMovedOnce_ = true;
                autoReadout_ = session_.automationTextFor (autoParamFor (*tracks[i]), value);
                autoReadoutAt_ = { beatToX (beat), autoValueToY (i, value) };
                repaint();
            }
            break;
        }

        case Drag::autoPending:
            // 빈 곳을 끌면: 손가락은 화면 이동, 마우스는 아무 일도 안 한다 (톡해야 점이 찍힌다)
            if (! moved_ || ev.kind != PointerKind::touch)
                break;
            drag_ = Drag::touchPan;
            panZoom (ev.pos, ev.pos - lastEvent_.pos, 1.0f, 1.0f);
            break;

        case Drag::touchPending:
            if (! moved_)
                break;
            drag_ = Drag::touchPan;
            [[fallthrough]];

        case Drag::touchPan:
            panZoom (ev.pos, ev.pos - lastEvent_.pos, 1.0f, 1.0f);
            break;

        case Drag::move:
            if (moved_ && ! originals_.empty())
            {
                auto delta = std::round (dxBeats / grid) * grid;
                auto dTracks = trackIndexAt (ev.pos.y) - trackIndexAt (downEvent_.pos.y);
                const auto numTracks = rows().size();
                for (const auto& o : originals_)
                {
                    delta = juce::jmax (delta, -o.start);
                    dTracks = juce::jlimit (-o.track, numTracks - 1 - o.track, dTracks);
                }
                if (snapOn_ && (delta != ghostDeltaBeats_ || dTracks != ghostDeltaTracks_))
                    haptics::tick(); // 칸에 걸릴 때마다 톡
                ghostDeltaBeats_ = delta;
                ghostDeltaTracks_ = dTracks;
                repaint();
            }
            break;

        case Drag::resize:
            if (moved_)
            {
                if (auto* c = te::findClipForID (session_.edit(), dragClipId_))
                {
                    const auto length = juce::jmax (1.0, std::round ((session_.clipLengthBeats (*c) + dxBeats) / grid) * grid);
                    if (snapOn_ && length != ghostLength_)
                        haptics::tick();
                    ghostLength_ = length;
                }
                repaint();
            }
            break;

        case Drag::trimStart:
            if (moved_)
            {
                if (auto* c = te::findClipForID (session_.edit(), dragClipId_))
                {
                    const auto start = session_.limitClipStart (*c, std::round ((session_.clipStartBeat (*c) + dxBeats) / grid) * grid);
                    if (snapOn_ && start != ghostStart_)
                        haptics::tick();
                    ghostStart_ = start;
                    ghostLength_ = session_.clipStartBeat (*c) + session_.clipLengthBeats (*c) - start;
                }
                repaint();
            }
            break;

        case Drag::none:
        case Drag::done:
            break;
    }

    lastEvent_ = ev;
}

/** 누른 자리에 있는 것을 고른다: 리전, 빈 줄이면 트랙만, 트랙 아래 빈 곳이면 리전만 놓는다. */
void ArrangeView::selectAt (const PointerEvent& ev)
{
    if (ev.pos.x < lanesLeft() || ev.pos.y < rulerHeight)
        return;
    const auto hit = hitTest (ev.pos, ev.kind);
    extraSelection_.clear();
    session_.select (hit.track != nullptr ? hit.track : session_.selectedTrack(), hit.clip);
}

void ArrangeView::pointerUp (const PointerEvent& ev)
{
    const auto allTracks = rows();
    auto* clip = te::findClipForID (session_.edit(), dragClipId_);

    // 손잡이를 당기지 않고 톡: 그 아래 있던 것을 톡 한 것으로 (리전 밖으로 나온 부분이면 빈 곳이나 옆 리전)
    if (holdingHandle_ && ! moved_ && (drag_ == Drag::resize || drag_ == Drag::trimStart))
        selectAt (ev);

    switch (drag_)
    {
        case Drag::chord:
        {
            const auto index = chordDragIndex_;
            chordDragIndex_ = -1;
            if (moved_ && index >= 0)
                session_.moveChord (index, chordDragBeat_);
            else if (! moved_ && onEditChord)
            {
                const auto events = session_.chordEvents();
                const auto beat = index >= 0 && index < (int) events.size() ? events[(size_t) index].beat
                                                                             : juce::jmax (0.0, std::floor (xToBeat (ev.pos.x) / snapGrid()) * snapGrid());
                onEditChord (beat, index);
            }
            break;
        }

        case Drag::ruler:
        {
            const auto a = xToBeat (downEvent_.pos.x);
            const auto b = xToBeat (ev.pos.x);
            if (moved_)
            {
                const auto start = session_.floorToBar (juce::jmin (a, b));
                const auto end = juce::jmax (start + session_.beatsPerBarAt (start), session_.ceilToBar (juce::jmax (a, b)));
                session_.setLoopRange (start, end);
                session_.setLoopEnabled (true);
            }
            else
            {
                session_.seek (juce::jmax (0.0, std::round (b)));
            }
            break;
        }

        case Drag::playhead:
            if (! moved_ && ! scrubGrabbedHead_)
                session_.seek (juce::jmax (0.0, std::round (xToBeat (ev.pos.x)))); // 톡 = 가까운 박으로
            else if (! moved_)
                selectAt (ev); // 빈 줄에서 재생헤드 근처를 톡: 끌지 않았으면 빈 곳을 톡 한 것이다
            break;

        case Drag::move:
            if (moved_ && (ghostDeltaBeats_ != 0.0 || ghostDeltaTracks_ != 0))
            {
                const auto copy = copyMod_ || ev.mods.isAltDown();
                session_.batch (copy ? "Copy clips" : "Move clips", [&]
                {
                    for (const auto& o : originals_)
                    {
                        auto* c = te::findClipForID (session_.edit(), o.id);
                        if (c == nullptr)
                            continue;

                        if (copy)
                            c = session_.duplicateClip (*c);

                        if (c != nullptr)
                            session_.moveClip (*c, o.start + ghostDeltaBeats_, allTracks[o.track + ghostDeltaTracks_]);
                    }
                });
                ++editCount_;
            }
            break;

        case Drag::resize:
            if (clip != nullptr && moved_ && ghostLength_ != session_.clipLengthBeats (*clip))
            {
                session_.resizeClip (*clip, ghostLength_);
                ++editCount_;
            }
            break;

        case Drag::trimStart:
            if (clip != nullptr && moved_ && std::abs (ghostStart_ - session_.clipStartBeat (*clip)) > 1.0e-6)
            {
                session_.trimClipStart (*clip, ghostStart_);
                ++editCount_;
            }
            break;

        case Drag::touchPending:
        case Drag::none:
            if (! moved_)
                selectAt (ev);
            break;

        case Drag::autoPending:
        {
            // 톡 = 그 자리에 점 찍기
            const auto index = trackIndexAt (ev.pos.y);
            if (! moved_ && juce::isPositiveAndBelow (index, allTracks.size()))
            {
                const auto g = snapGrid();
                const auto beat = juce::jmax (0.0, std::round (xToBeat (ev.pos.x) / g) * g);
                session_.addAutomationPointFor (autoParamFor (*allTracks[index]), beat, autoYToValue (index, ev.pos.y));
                session_.select (allTracks[index], nullptr);
                haptics::tick();
                ++editCount_;
            }
            break;
        }

        case Drag::autoPoint:
            if (autoMovedOnce_)
                ++editCount_;
            break;

        case Drag::autoBrush:
            finishBrush();
            break;

        case Drag::autoCurve:
            if (autoMovedOnce_)
                ++editCount_;
            break;

        case Drag::fadeIn:
        case Drag::fadeOut:
            if (fadeMovedOnce_)
                ++editCount_;
            break;

        case Drag::marquee:
        case Drag::touchPan:
        case Drag::done:
            break;
    }
    marquee_ = {};
    autoReadout_.clear();
    autoIndex_ = -1;

    drag_ = Drag::none;
    dragClipId_ = {};
    originals_.clear();
    repaint();
}

void ArrangeView::pointerCancel()
{
    chordDragIndex_ = -1;
    drag_ = Drag::none;
    dragClipId_ = {};
    originals_.clear();
    repaint();
}

void ArrangeView::pointerHover (const PointerEvent& ev)
{
    auto hit = hitTest (ev.pos, ev.kind);
    trimHandleAt (ev.pos, ev.kind, hit);
    if (mode_ == Mode::split)
    {
        setMouseCursor (hit.clip != nullptr ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::NormalCursor);
        return;
    }

    setMouseCursor (hit.clip == nullptr ? juce::MouseCursor::NormalCursor
                    : hit.onRightEdge || hit.onLeftEdge ? juce::MouseCursor::LeftRightResizeCursor
                                        : juce::MouseCursor::DraggingHandCursor);
}

bool ArrangeView::longPressBegan (const PointerEvent& ev)
{
    // 오토메이션: 점을 길게 누르면 지운다. 빈 곳을 길게 누르면 메뉴 (범위 선택은 리전용이라 여기서는 안 쓴다)
    if (mode_ == Mode::automation && ev.pos.x >= lanesLeft() && ev.pos.y >= rulerHeight)
    {
        const auto tracks = rows();
        const auto index = trackIndexAt (ev.pos.y);
        // 붓 · 곡선은 천천히 그려도 끊지 않는다
        if (drag_ == Drag::autoBrush || drag_ == Drag::autoCurve)
            return true;
        // 고른 점을 길게 = 고른 점들의 메뉴
        if (! autoSelection_.empty() && autoSelection_.count (autoIndex_) != 0)
            return false;
        if (drag_ == Drag::autoPoint && ! moved_ && juce::isPositiveAndBelow (index, tracks.size()) && autoIndex_ >= 0)
        {
            session_.removeAutomationPointFor (autoParamFor (*tracks[index]), autoIndex_);
            haptics::tick();
            ++editCount_;
            drag_ = Drag::done;
            autoIndex_ = -1;
            repaint();
            return true;
        }
        return false;
    }

    // 손잡이를 잡은 채 잠시 있다 당긴다: 메뉴나 범위 선택으로 바뀌지 않는다
    if (holdingHandle_ && (drag_ == Drag::resize || drag_ == Drag::trimStart))
        return true;

    // 빈 레인을 길게 누르면 범위 선택: 그대로 끌어 네모 안의 리전을 고른다 (움직이지 않고 떼면 메뉴)
    if (ev.pos.x < lanesLeft() || ev.pos.y < rulerHeight || hitTest (ev.pos, ev.kind).clip != nullptr)
        return false;
    drag_ = Drag::marquee;
    marquee_ = { ev.pos.x, ev.pos.y, 0.0f, 0.0f };
    repaint();
    return true;
}

void ArrangeView::selectInMarquee()
{
    extraSelection_.clear();
    te::Clip* first = nullptr;
    te::AudioTrack* firstTrack = nullptr;
    const auto tracks = rows();
    for (int i = 0; i < tracks.size(); ++i)
        for (auto* c : tracks[i]->getClips())
            if (clipBounds (*c, i).intersects (marquee_))
            {
                if (first == nullptr)
                {
                    first = c;
                    firstTrack = tracks[i];
                }
                else
                    extraSelection_.insert (c->itemID);
            }
    if (first != nullptr ? session_.selectedAnyClip() != first : session_.selectedAnyClip() != nullptr)
        session_.select (first != nullptr ? firstTrack : session_.selectedTrack(), first);
}

int ArrangeView::markerAt (juce::Point<float> p, PointerKind kind) const
{
    const auto grow = kind == PointerKind::touch ? 8.0f : 2.0f;
    const auto all = session_.markers();
    for (int i = (int) all.size(); --i >= 0;)
        if (markerBounds (all, i).expanded (grow, grow).contains (p))
            return i;
    return -1;
}

int ArrangeView::chordAt (juce::Point<float> p) const
{
    const auto events = session_.chordEvents();
    for (int i = (int) events.size(); --i >= 0;)
        if (chordBounds (events, i).withY (rulerBand_).withHeight (rulerHeight - rulerBand_).contains (p))
            return i;
    return -1;
}

void ArrangeView::chordLaneDown (const PointerEvent& ev)
{
    drag_ = Drag::chord;
    chordDragIndex_ = chordAt (ev.pos);
    if (chordDragIndex_ >= 0)
    {
        const auto beat = session_.chordEvents()[(size_t) chordDragIndex_].beat;
        chordGrabOffset_ = xToBeat (ev.pos.x) - beat;
        chordDragBeat_ = beat;
    }
}

//==============================================================================
juce::Rectangle<float> ArrangeView::trimHandleIn (juce::Rectangle<float> clip, bool isAudio, trimhandle::End end) const
{
    // 오디오 리전의 위쪽 모서리에는 페이드 손잡이가 있다: 그 아래에 둔다
    if (isAudio)
        clip = clip.withTop (juce::jmin (clip.getBottom() - 14.0f, clip.getY() + juce::jmin (22.0f, clip.getHeight() * 0.35f) + 8.0f));
    const auto size = trimhandle::sizeFor (clip, theme::density::pick (26.0f, 20.0f), theme::density::pick (56.0f, 44.0f));
    auto r = trimhandle::boundsFor (clip, end, size.x, size.y, 44.0f);
    if (end == trimhandle::End::start && clip.getX() >= lanesLeft() - 1.0f)
        r.setX (juce::jmax (r.getX(), lanesLeft() + 1.0f)); // 맨 앞에 붙은 리전: 헤더 뒤로 숨지 않게
    return r;
}

juce::Rectangle<float> ArrangeView::trimHandleBounds (te::Clip& c, int trackIndex, trimhandle::End end) const
{
    if (! trimHandlesShown() || session_.selectedAnyClip() != &c)
        return {};
    const auto b = clipBounds (c, trackIndex);
    const auto edge = end == trimhandle::End::start ? b.getX() : b.getRight();
    if (edge < lanesLeft() - 1.0f || edge > (float) getWidth())
        return {}; // 그쪽 끝이 화면 밖이다
    return trimHandleIn (b, dynamic_cast<te::AudioClipBase*> (&c) != nullptr, end);
}

bool ArrangeView::trimHandleAt (juce::Point<float> pos, PointerKind kind, Hit& hit) const
{
    auto* clip = session_.selectedAnyClip();
    if (! trimHandlesShown() || clip == nullptr || pos.x < lanesLeft() || pos.y < rulerHeight)
        return false;
    const auto tracks = rows();
    const auto index = tracks.indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
    if (index < 0)
        return false;
    // 페이드 손잡이(위쪽 모서리)를 잡으려던 것이면 그쪽이 먼저
    if (fadeHandleAt (*clip, index, pos, kind) != 0)
        return false;
    const auto reach = kind == PointerKind::touch ? 8.0f : 3.0f;
    const auto row = clipBounds (*clip, index);
    for (const auto end : { trimhandle::End::end, trimhandle::End::start })
    {
        const auto r = trimHandleBounds (*clip, index, end);
        // 위아래로는 리전 높이만큼 어디를 잡아도 된다
        if (r.isEmpty() || ! trimhandle::grip (r, theme::density::pick (20.0f, 14.0f), 0.0f).withY (row.getY()).withHeight (row.getHeight()).expanded (reach, 0.0f).contains (pos))
            continue;
        hit.clip = clip;
        hit.track = tracks[index];
        hit.trackIndex = index;
        hit.onRightEdge = end == trimhandle::End::end;
        hit.onLeftEdge = end == trimhandle::End::start;
        return true;
    }
    return false;
}

juce::Point<float> ArrangeView::fadeHandlePosition (te::Clip& c, int trackIndex, int which) const
{
    const auto b = clipBounds (c, trackIndex);
    const auto y = b.getY() + juce::jmin (22.0f, b.getHeight() * 0.35f);
    if (which == 1)
        return { juce::jmin (b.getRight() - 4.0f, b.getX() + juce::jmax (9.0f, (float) (session_.clipFadeInBeats (c) * pixelsPerBeat_))), y };
    return { juce::jmax (b.getX() + 4.0f, b.getRight() - juce::jmax (9.0f, (float) (session_.clipFadeOutBeats (c) * pixelsPerBeat_))), y };
}

int ArrangeView::fadeHandleAt (te::Clip& c, int trackIndex, juce::Point<float> pos, PointerKind kind) const
{
    // 고른 오디오 리전에만, 그리고 손잡이 둘이 겹치지 않을 만큼 넓을 때만
    if (dynamic_cast<te::AudioClipBase*> (&c) == nullptr || session_.selectedAnyClip() != &c || clipBounds (c, trackIndex).getWidth() < 56.0f)
        return 0;
    const auto reach = kind == PointerKind::touch ? 22.0f : 10.0f;
    const auto dIn = pos.getDistanceFrom (fadeHandlePosition (c, trackIndex, 1));
    const auto dOut = pos.getDistanceFrom (fadeHandlePosition (c, trackIndex, 2));
    if (juce::jmin (dIn, dOut) > reach)
        return 0;
    return dIn <= dOut ? 1 : 2;
}

void ArrangeView::panZoom (juce::Point<float> centre, juce::Point<float> deltaPx, float scaleX, float scaleY)
{
    if (! juce::approximatelyEqual (scaleX, 1.0f))
    {
        const auto anchor = xToBeat (centre.x);
        pixelsPerBeat_ = juce::jlimit (3.0, 200.0, pixelsPerBeat_ * scaleX);
        scrollBeats_ = anchor - (centre.x - lanesLeft()) / pixelsPerBeat_;
    }

    if (! juce::approximatelyEqual (scaleY, 1.0f))
    {
        const auto anchor = (centre.y - rulerHeight + scrollY_) / trackHeight_;
        trackHeight_ = juce::jlimit (40.0, 160.0, trackHeight_ * scaleY);
        trackHeightChosen_ = true;
        scrollY_ = anchor * trackHeight_ - (centre.y - rulerHeight);
    }

    scrollBeats_ -= deltaPx.x / pixelsPerBeat_;
    scrollY_ -= deltaPx.y;
    clampView();
    layoutHeaders();
    repaint();
}


//==============================================================================
// 샘플 끌어 놓기

bool ArrangeView::isInterestedInDragSource (const SourceDetails& d)
{
    return sampledrag::isSample (d.description) || sampledrag::isRow (d.description);
}

ArrangeView::DropTarget ArrangeView::dropFor (const SourceDetails& d) const
{
    if (sampledrag::isRow (d.description))
    {
        // 악기·이펙트: 트랙 머리든 레인이든 그 트랙에 (빈 곳이면 새 트랙). 박자는 상관없다.
        DropTarget t;
        const auto p = d.localPosition.toFloat();
        if (p.y < rulerHeight)
            return t;
        const auto index = trackIndexAt (p.y);
        t.track = juce::isPositiveAndBelow (index, rows().size()) ? index : -1;
        t.beat = scrollBeats_;
        t.name = sampledrag::rowTitleOf (d.description);
        return t;
    }
    return dropTargetAt (d.localPosition.toFloat(), sampledrag::fileFrom (d.description).getFileNameWithoutExtension());
}

ArrangeView::DropTarget ArrangeView::dropTargetAt (juce::Point<float> p, const juce::String& name) const
{
    DropTarget t;
    if (p.x < lanesLeft() || p.y < rulerHeight || ! getLocalBounds().toFloat().contains (p))
        return t; // 헤더·눈금자 위·화면 밖은 놓을 곳이 아니다
    t.name = name;
    const auto grid = snapGrid();
    t.beat = juce::jmax (0.0, std::round (xToBeat (p.x) / grid) * grid);
    const auto tracks = rows();
    const auto index = trackIndexAt (p.y);
    // 오디오 트랙 위면 그 트랙, 악기 트랙이나 빈 곳이면 새 오디오 트랙
    t.track = juce::isPositiveAndBelow (index, tracks.size()) && session_.isAudioTrack (*tracks[index]) ? index : -1;
    return t;
}

void ArrangeView::itemDragMove (const SourceDetails& d)
{
    const auto t = dropFor (d);
    if (t.track != drop_.track || t.beat != drop_.beat)
    {
        if (t.track != drop_.track && t.track > -2)
            haptics::tick();
        drop_ = t;
        repaint();
    }
}

void ArrangeView::itemDragExit (const SourceDetails&)
{
    drop_ = {};
    repaint();
}

void ArrangeView::itemDropped (const SourceDetails& d)
{
    const auto t = dropFor (d);
    drop_ = {};
    repaint();
    if (t.track < -1)
        return;
    if (sampledrag::isRow (d.description))
    {
        if (onRowDropped)
            onRowDropped (d.description, t.track);
        haptics::click();
        return;
    }
    const auto file = sampledrag::fileFrom (d.description);
    if (samples::isMidiFile (file))
    {
        // MIDI 파일은 놓은 박 자리에 새 MIDI 트랙으로 (악기는 기본 건반, 브라우저에서 바꾸기)
        if (session_.importMidiFile (file, t.beat) > 0)
        {
            haptics::click();
            trackAdded();
        }
        return;
    }
    const auto info = samples::describe (file, file.getParentDirectory());
    const auto tracks = rows();
    auto* into = t.track >= 0 ? tracks[t.track] : nullptr;
    // 새 트랙으로 갈 때는 고른 트랙에 들어가지 않게 고른 것을 비운다
    if (into == nullptr)
        session_.select (nullptr, nullptr);
    if (session_.addSample (file, t.beat, info.bpm, true, into) != nullptr)
    {
        haptics::click();
        if (into == nullptr)
            trackAdded(); // 새 트랙이 보이게
    }
}

} // namespace pd
