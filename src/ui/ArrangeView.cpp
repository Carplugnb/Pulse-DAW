// 트랙 화면의 뼈대: 배치 · 스크롤 · 고르기 · 단축 동작 · 타이머. 그리기 · 손가락 · 메뉴 · 오토메이션은 Arrange*.cpp, 트랙 머리는 TrackHeader.cpp.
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


//==============================================================================
ArrangeView::ArrangeView (Session& s) : session_ (s)
{
    setOpaque (true);
    // 오토메이션 보기의 그리기 도구 (오른쪽 위): 점 · 붓 · 곡선, 붓을 계단으로
    addChildComponent (autoTools_);
    autoTools_.onChange = [this] (int i) { haptics::tick(); autoTool_ = (AutoTool) i; autoSelection_.clear(); repaint(); };
    addChildComponent (autoStepped_);
    autoStepped_.setClickingTogglesState (true);
    autoStepped_.setTooltip (u8 ("붓으로 그린 곡선을 격자마다 계단으로 (고른 점이 있으면 그 점들 사이를 계단으로)"));
    autoStepped_.onClick = [this]
    {
        haptics::tick();
        // 고른 점이 있으면 그 구간을 바로 계단으로 바꾼다
        if (autoStepped_.getToggleState() && autoSelection_.size() >= 2)
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), autoTrackId_)))
            {
                auto* param = autoParamFor (*t);
                const auto points = session_.automationFor (param);
                double lo = 1.0e12, hi = -1.0;
                for (auto i : autoSelection_)
                    if (juce::isPositiveAndBelow (i, (int) points.size()))
                        lo = std::min (lo, points[(size_t) i].beat), hi = std::max (hi, points[(size_t) i].beat);
                session_.makeAutomationSteppedFor (param, lo, hi);
                autoSelection_.clear();
                ++editCount_;
                repaint();
            }
    };
    headersFolded_ = settings::folded ("trackHeaders");

    session_.addListener (this);
    rebuildHeaders();
    motion_.tick = [this] { motionTick(); };
    startTimerHz (30);
}

ArrangeView::~ArrangeView()
{
    session_.removeListener (this);
}

void ArrangeView::editReplaced()
{
    scrollBeats_ = 0.0;
    scrollY_ = 0.0;
    drag_ = Drag::none;
    // 다른 프로젝트: 옛 프로젝트의 리전·트랙이 사라지는 움직임은 보이지 않는다
    drawnClips_.clear();
    clipGhosts_.clear();
    headerGhosts_.clear();
    selectFlash_.clear();
    lastSelectedIds_.clear();
    autoTargets_.clear();
    lastClipCount_ = -1;
    rowRemain_ = 0.0f;
    rebuildHeaders();
    repaint();
}

void ArrangeView::rebuildHeaders (bool animate)
{
    PD_PERF ("arrange.rebuildHeaders");
    const auto before = headerIds_;

    // 움직임: 줄마다 지금 보이는 자리를 기억해 두었다가 새 자리로 미끄러지게 하고, 없어지는 헤더는 그 자리에서 사라지게 한다
    std::map<te::EditItemID, float> oldTops;
    if (animate && ui::animationsEnabled())
    {
        for (int i = 0; i < headers_.size(); ++i)
            oldTops[headerIds_[i]] = trackTop (i);
        const auto now = juce::Time::getMillisecondCounterHiRes();
        juce::Array<te::EditItemID> remaining;
        for (auto* t : rows())
            remaining.add (t->itemID);
        for (int i = 0; i < headers_.size(); ++i)
            if (! remaining.contains (headerIds_[i]) && headers_[i]->isVisible())
                headerGhosts_.push_back ({ headers_[i]->getBounds().toFloat(), headers_[i]->lastName(), headers_[i]->lastColour(), now });
    }

    headers_.clear();
    headerIds_.clear();

    for (auto* t : rows())
    {
        auto* h = headers_.add (new TrackHeader (session_, *t));
        h->onScroll = [this] (float dy) { panZoom ({}, { 0.0f, dy }, 1.0f, 1.0f); };
        h->onReorder = [this] (TrackHeader& header, float dy, int phase) { reorderDrag (header, dy, phase); };
        addAndMakeVisible (h);
        headerIds_.add (t->itemID);
    }

    // 트랙이 한꺼번에 줄면 (되돌리기 · 지우기) 빈 곳을 보고 있지 않게
    if (headerIds_.size() < before.size() && getHeight() > rulerHeight)
        scrollY_ = juce::jlimit (0.0, juce::jmax (0.0, headers_.size() * trackHeight_ + 70.0 - (getHeight() - rulerHeight)), scrollY_);

    // 남은 줄들은 옛 자리에서 새 자리로 미끄러진다
    rowFrom_.assign ((size_t) headerIds_.size(), 0.0f);
    rowRemain_ = 0.0f;
    bool anyMoved = false;
    for (int i = 0; i < headerIds_.size(); ++i)
        if (const auto old = oldTops.find (headerIds_[i]); old != oldTops.end())
        {
            rowFrom_[(size_t) i] = old->second - (rulerHeight + (float) (i * trackHeight_ - scrollY_));
            anyMoved = anyMoved || std::abs (rowFrom_[(size_t) i]) > 0.5f;
        }
    if (anyMoved)
    {
        rowRemain_ = 1.0f;
        rowStartMs_ = juce::Time::getMillisecondCounterHiRes();
    }
    if (anyMoved || ! headerGhosts_.empty())
        startMotion();

    layoutHeaders();
    // 새로 생긴 트랙의 헤더는 살짝 커지며 나타난다 (처음 화면을 만들 때는 빼고)
    if (! before.isEmpty() && animate)
        for (int i = 0; i < headers_.size(); ++i)
            if (! before.contains (headerIds_[i]))
                ui::popIn (*headers_[i], 240);
}

//==============================================================================
// 움직임
void ArrangeView::startMotion()
{
    if (ui::animationsEnabled() && ! motion_.isTimerRunning())
        motion_.startTimer (7);
}

void ArrangeView::motionTick()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    bool busy = false;

    if (rowRemain_ > 0.0f)
    {
        const auto t = (float) ((now - rowStartMs_) / 240.0);
        rowRemain_ = 1.0f - theme::motion::ease (t);
        if (t >= 1.0f)
            rowRemain_ = 0.0f;
        layoutHeaders();
        busy = busy || rowRemain_ > 0.0f;
    }

    const auto expired = [now] (double start, double ms) { return now - start > ms; };
    headerGhosts_.erase (std::remove_if (headerGhosts_.begin(), headerGhosts_.end(), [&] (const HeaderGhost& g) { return expired (g.startMs, 200.0); }), headerGhosts_.end());
    clipGhosts_.erase (std::remove_if (clipGhosts_.begin(), clipGhosts_.end(), [&] (const ClipGhost& g) { return expired (g.startMs, 180.0); }), clipGhosts_.end());
    selectFlash_.erase (std::remove_if (selectFlash_.begin(), selectFlash_.end(), [&] (const auto& f) { return expired (f.second, 260.0); }), selectFlash_.end());
    busy = busy || ! headerGhosts_.empty() || ! clipGhosts_.empty() || ! selectFlash_.empty();

    repaint();
    if (! busy)
        motion_.stopTimer();
}

void ArrangeView::detectRemovedClips()
{
    // 리전 수가 줄었을 때만 따져 본다 (지운 리전은 그 자리에서 살짝 줄며 사라진다)
    int count = 0;
    for (auto* t : session_.tracks())
        count += t->getClips().size();
    const auto shrank = lastClipCount_ >= 0 && count < lastClipCount_;
    lastClipCount_ = count;
    if (! shrank || ! ui::animationsEnabled())
        return;

    std::set<juce::uint64> existing;
    for (auto* t : session_.tracks())
        for (auto* c : t->getClips())
            existing.insert (c->itemID.getRawID());
    const auto now = juce::Time::getMillisecondCounterHiRes();
    for (const auto& d : drawnClips_)
        if (existing.count (d.id.getRawID()) == 0)
            clipGhosts_.push_back ({ d.bounds, d.colour, now });
    if (! clipGhosts_.empty())
        startMotion();
}

void ArrangeView::noteSelection()
{
    std::vector<te::EditItemID> now;
    for (auto* c : selectedClips())
        now.push_back (c->itemID);
    if (now == lastSelectedIds_)
        return;
    if (ui::animationsEnabled())
    {
        const auto ms = juce::Time::getMillisecondCounterHiRes();
        for (const auto& id : now)
            if (std::find (lastSelectedIds_.begin(), lastSelectedIds_.end(), id) == lastSelectedIds_.end())
                selectFlash_.push_back ({ id, ms });
        if (! selectFlash_.empty())
            startMotion();
    }
    lastSelectedIds_ = std::move (now);
}

void ArrangeView::layoutHeaders()
{
    const auto compact = getWidth() < 640;
    // 촘촘한 화면이라도 가로가 넉넉하면(11인치 태블릿부터) 이름이 잘리지 않게 조금 더 준다
    headerWidth_ = headersFolded_ ? 64 : (compact ? 132 : theme::density::pick (190, getWidth() >= 1000 ? 184 : 168));

    for (int i = 0; i < headers_.size(); ++i)
    {
        auto* h = headers_[i];
        h->setCompact (compact);
        h->setFolded (headersFolded_);
        const auto top = (int) std::round (trackTop (i));
        h->setBounds (0, top, headerWidth_, (int) trackHeight_);
        h->setVisible (top + (int) trackHeight_ > (int) rulerHeight && top < getHeight());
    }

    // 헤더가 눈금자 위로 올라가지 않게 잘라 낸다.
    for (auto* h : headers_)
        if (h->getY() < (int) rulerHeight)
            h->setBounds (h->getBounds().withTrimmedTop ((int) rulerHeight - h->getY()));

}

void ArrangeView::setHeadersFolded (bool f)
{
    if (f == headersFolded_)
        return;
    haptics::tick();
    headersFolded_ = f;
    settings::setFolded ("trackHeaders", f);
    layoutHeaders();
    repaint();
}

void ArrangeView::resized()
{
    // 고른 트랙이 보이고 있었으면, 아래 칸이 올라오거나 기기를 돌려 좁아져도 보이게 밀어 둔다. 다시 넓어지면 밀기 전 자리로
    auto* track = session_.selectedTrack();
    const auto chosen = rows().indexOf (track);
    const auto pushed = pushedFrom_ >= 0.0 && juce::approximatelyEqual (scrollY_, pushedTo_); // 그 뒤로 사람이 밀지 않았다
    const auto middle = (chosen + 0.5) * trackHeight_;
    // 눕힌 휴대폰에서 피아노 롤이 다 덮은 동안에는 덮이기 전에 보이던 것을 기억한다. 그동안 다른 트랙을 골랐으면 그 트랙을 보여 준다
    const auto covered = lastViewHeight_ < trackHeight_ * 0.5;
    if (! covered)
        chosenSeen_ = pushed || (middle > scrollY_ && middle < scrollY_ + lastViewHeight_);
    else if (track != nullptr && track->itemID != lastChosen_)
        chosenSeen_ = true;
    lastChosen_ = track != nullptr ? track->itemID : te::EditItemID();
    const auto keep = chosen >= 0 && chosenSeen_;
    if (pushed)
        scrollY_ = pushedFrom_;
    pushedFrom_ = -1.0;

    // 사용자가 핀치로 바꾸기 전에는 화면 밀도에 맞춘 기본 높이 (큰 화면은 트랙이 더 많이 보이게)
    if (! trackHeightChosen_)
    {
        // 8인치 태블릿 가로처럼 낮은 화면은 트랙이 한 줄이라도 더 보이게 (M·S 단추는 그대로 손가락 크기)
        auto* top = getTopLevelComponent();
        const auto screenH = top != nullptr && top != this ? top->getHeight() : 800;
        const auto wanted = screenH < 700 ? 60.0 : theme::density::pick (76.0, 64.0);
        scrollY_ *= wanted / trackHeight_; // 기기를 돌려 줄 높이가 바뀌어도 맨 위에 보던 트랙은 그대로
        trackHeight_ = wanted;
    }
    rulerBand_ = theme::density::pick (44.0f, 36.0f);
    rulerHeight = rulerBand_ + chordLaneHeightNow();
    // 트랙이 다 들어갈 만큼 커지면 맨 위부터 (첫 트랙이 반쯤 가려진 채로 남지 않게)
    if (headers_.size() * trackHeight_ <= getHeight() - rulerHeight)
        scrollY_ = 0.0;
    clampView();
    lastViewHeight_ = getHeight() - (double) rulerHeight;
    if (keep && lastViewHeight_ >= trackHeight_ * 0.25)
    {
        // 한 줄도 다 안 들어가면 (눕힌 휴대폰에서 플러그인 칸이 올라왔을 때) 그 줄의 이름이 보이게 위를 맞춘다
        const auto rowTop = chosen * trackHeight_;
        const auto to = lastViewHeight_ >= trackHeight_ ? juce::jlimit (juce::jmax (0.0, rowTop + trackHeight_ - lastViewHeight_), rowTop, scrollY_) : rowTop;
        if (std::abs (to - scrollY_) > 0.5)
        {
            pushedFrom_ = scrollY_;
            scrollY_ = to;
            clampView();
            pushedTo_ = scrollY_;
        }
    }
    layoutHeaders();
    updateAutoTools();
}

void ArrangeView::syncChordLane()
{
    const auto wanted = rulerBand_ + chordLaneHeightNow();
    if (std::abs (wanted - rulerHeight) < 0.5f)
        return;
    rulerHeight = wanted;
    clampView();
    layoutHeaders();
    repaint();
}

void ArrangeView::clampView()
{
    pixelsPerBeat_ = juce::jlimit (3.0, 200.0, pixelsPerBeat_);
    trackHeight_ = juce::jlimit (40.0, 160.0, trackHeight_);

    const auto visibleBeats = (getWidth() - headerWidth_) / pixelsPerBeat_;
    scrollBeats_ = juce::jlimit (0.0, juce::jmax (0.0, session_.songLengthBeats() + 32.0 - visibleBeats), scrollBeats_);

    const auto contentHeight = headers_.size() * trackHeight_ + 70.0;
    scrollY_ = juce::jlimit (0.0, juce::jmax (0.0, contentHeight - (getHeight() - rulerHeight)), scrollY_);
}

void ArrangeView::revealRows (int first, int last)
{
    if (first < 0 || last < first)
        return;
    const auto view = (double) (getHeight() - rulerHeight);
    const auto top = first * trackHeight_, bottom = (last + 1) * trackHeight_;
    if (top >= scrollY_ && bottom <= scrollY_ + view)
        return;
    // 다 들어가면 아래 끝을 맞추고(위 줄도 같이 보이게), 안 들어가면 첫 줄을 맨 위에
    scrollY_ = bottom - top <= view ? juce::jmin (top, juce::jmax (0.0, bottom - view)) : top;
    if (bottom - top <= view && top < scrollY_)
        scrollY_ = top;
    clampView();
    layoutHeaders();
    repaint();
}

void ArrangeView::revealBeat (double beat)
{
    const auto x = beatToX (beat), width = (float) getWidth() - lanesLeft();
    if (x >= lanesLeft() && x <= lanesLeft() + width * 0.85f)
        return;
    scrollBeats_ = juce::jmax (0.0, beat - juce::jmin (session_.beatsPerBarAt (beat), width / pixelsPerBeat_ * 0.15)); // 앞의 한 마디쯤을 남긴다
    clampView();
    layoutHeaders();
    repaint();
}

juce::Point<float> ArrangeView::pointFor (double beat, int trackIndex) const
{
    return { beatToX (beat), trackTop (trackIndex) + (float) trackHeight_ * 0.5f };
}

juce::Rectangle<float> ArrangeView::clipBounds (const te::Clip& c, int trackIndex) const
{
    const auto start = session_.clipStartBeat (c);
    const auto len = session_.clipLengthBeats (c);
    return { beatToX (start), trackTop (trackIndex) + 5.0f, (float) (len * pixelsPerBeat_), (float) trackHeight_ - 13.0f };
}

//==============================================================================
std::vector<te::Clip*> ArrangeView::selectedClips() const
{
    std::vector<te::Clip*> result;
    if (auto* primary = session_.selectedAnyClip(); primary != nullptr && primary->getClipSlot() == nullptr) // Loop Grid 칸의 루프는 트랙 화면에 없다
        result.push_back (primary);

    for (const auto& id : extraSelection_)
        if (auto* c = te::findClipForID (session_.edit(), id))
            if (std::find (result.begin(), result.end(), c) == result.end())
                result.push_back (c);

    return result;
}

bool ArrangeView::isSelected (const te::Clip* c) const
{
    return c != nullptr && (c == session_.selectedAnyClip() || extraSelection_.count (c->itemID) > 0);
}

bool ArrangeView::perform (Action action)
{
    const auto clips = selectedClips();
    auto* clip = session_.selectedAnyClip();
    const auto allTracks = rows();

    switch (action)
    {
        case Action::deleteSelection:
            if (clips.empty())
                return false;
            session_.batch ("Delete clips", [&]
            {
                std::vector<te::EditItemID> ids;
                for (auto* c : clips)
                    ids.push_back (c->itemID);
                for (const auto& id : ids)
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        session_.deleteClip (*c);
            });
            extraSelection_.clear();
            ++editCount_;
            return true;

        case Action::duplicateSelection:
            if (clip != nullptr)
                session_.duplicateClip (*clip);
            extraSelection_.clear();
            ++editCount_;
            return clip != nullptr;

        case Action::copy:
        case Action::cut:
            if (clips.empty())
                return false;
            session_.copyClips (clips);
            if (action == Action::cut)
                perform (Action::deleteSelection);
            return true;

        case Action::paste:
        {
            auto* target = session_.selectedTrack();
            if (! session_.hasClipboard() || target == nullptr)
                return false;
            // 재생 위치(스냅)에 붙인다
            const auto at = std::round (session_.positionBeats() / snapGrid()) * snapGrid();
            const auto pasted = session_.pasteClips (*target, at);
            extraSelection_.clear();
            for (auto* c : pasted)
                extraSelection_.insert (c->itemID);
            ++editCount_;
            repaint();
            return ! pasted.empty();
        }

        case Action::selectAll:
            extraSelection_.clear();
            for (auto* t : allTracks)
                for (auto* c : t->getClips())
                    extraSelection_.insert (c->itemID);
            repaint();
            return true;

        case Action::nudgeLeft:
        case Action::nudgeRight:
            if (clip != nullptr)
                session_.moveClip (*clip, session_.clipStartBeat (*clip) + (action == Action::nudgeLeft ? -1.0 : 1.0), nullptr);
            return clip != nullptr;

        case Action::nudgeUp:
        case Action::nudgeDown:
        {
            if (clip == nullptr)
                return false;

            const auto index = allTracks.indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            const auto target = index + (action == Action::nudgeUp ? -1 : 1);
            if (juce::isPositiveAndBelow (target, allTracks.size()))
                session_.moveClip (*clip, session_.clipStartBeat (*clip), allTracks[target]);
            return true;
        }

        case Action::zoomIn:
        case Action::zoomOut:
            panZoom ({ lanesLeft() + 40.0f, rulerHeight }, {}, action == Action::zoomIn ? 1.25f : 0.8f, 1.0f);
            return true;

        default:
            return false;
    }
}

void ArrangeView::syncRegionProxies()
{
    // 화면 읽기가 켜졌는지는 JUCE 가 알려 주지 않는다: 늘 둔다 (보이는 리전만, 바뀔 때만 다시 만든다. 그리지 않고 손가락도 받지 않는다)
    // 보이는 리전들 (자리 · 이름 · 고름이 바뀌었을 때만 다시 만든다)
    struct Item { te::Clip* clip; te::AudioTrack* track; juce::Rectangle<int> bounds; juce::String title; };
    std::vector<Item> items;
    const auto lanes = juce::Rectangle<float> ((float) lanesLeft(), (float) rulerHeight, (float) getWidth() - (float) lanesLeft(), (float) getHeight() - (float) rulerHeight);
    const auto tracks = rows();
    // 0.5초마다 불리지만 대개 그대로다: 글자를 만들지 않고 숫자 열쇠로 먼저 견준다
    juce::uint64 key = 1469598103934665603ull;
    const auto mix = [&key] (juce::uint64 v) { key = (key ^ v) * 1099511628211ull; };
    const auto bars = session_.barMap(); // 이름에 마디 번호가 들어간다
    for (const auto& seg : bars.segments)
        mix (((juce::uint64) seg.bar << 16) ^ (juce::uint64) (seg.numerator * 32 + seg.denominator));
    std::set<const te::Clip*> chosen;
    for (auto* c : selectedClips())
        chosen.insert (c);
    for (int i = 0; i < tracks.size(); ++i)
    {
        const auto top = trackTop (i);
        if (top > (float) getHeight() || top + (float) trackHeight_ < (float) rulerHeight)
            continue;
        mix ((juce::uint64) tracks[i]->getName().hashCode64());
        for (auto* c : tracks[i]->getClips())
        {
            const auto visible = clipBounds (*c, i).getIntersection (lanes);
            if (visible.getWidth() < 2.0f || visible.getHeight() < 2.0f)
                continue;
            const auto b = visible.toNearestInt();
            mix (c->itemID.getRawID());
            mix (((juce::uint64) (juce::uint32) b.getX() << 32) ^ (juce::uint64) (juce::uint32) b.getY());
            mix (((juce::uint64) (juce::uint32) b.getWidth() << 32) ^ (juce::uint64) (juce::uint32) b.getHeight());
            mix ((juce::uint64) juce::roundToInt (session_.clipStartBeat (*c) * 960.0));
            mix ((juce::uint64) juce::roundToInt (session_.clipLengthBeats (*c) * 960.0));
            mix ((juce::uint64) c->getName().hashCode64() + (chosen.count (c) > 0 ? 1u : 0u));
        }
    }
    if (key == regionProxyKey_)
        return;
    regionProxyKey_ = key;

    for (int i = 0; i < tracks.size(); ++i)
        for (auto* c : tracks[i]->getClips())
        {
            const auto b = clipBounds (*c, i).getIntersection (lanes);
            if (b.getWidth() < 2.0f || b.getHeight() < 2.0f)
                continue;
            const auto start = session_.clipStartBeat (*c);
            const auto len = session_.clipLengthBeats (*c);
            const auto firstBar = bars.barAt (start) + 1;
            const auto barsLong = juce::jmax (1, bars.barAt (start + len - 1.0e-6) + 1 - firstBar + 1);
            auto title = tracks[i]->getName() + juce::String::fromUTF8 (" 트랙 ")
                       + (dynamic_cast<te::MidiClip*> (c) != nullptr ? juce::String::fromUTF8 ("MIDI 리전 ") : juce::String::fromUTF8 ("오디오 리전 "))
                       + c->getName() + ", " + juce::String (firstBar) + juce::String::fromUTF8 ("마디부터 ") + juce::String (barsLong) + juce::String::fromUTF8 ("마디");
            if (chosen.count (c) > 0)
                title << juce::String::fromUTF8 (", 선택됨");
            items.push_back ({ c, tracks[i], b.toNearestInt(), title });
        }
    regionProxies_.clear();
    for (auto& it : items)
    {
        auto* p = regionProxies_.add (new a11y::Proxy());
        p->setTitle (it.title);
        p->setDescription (juce::String::fromUTF8 ("두 번 톡하면 고르기, 메뉴 동작으로 리전 메뉴"));
        const auto clipId = it.clip->itemID;
        const auto trackId = it.track->itemID;
        p->onPress = [this, clipId, trackId]
        {
            auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId));
            auto* c = te::findClipForID (session_.edit(), clipId);
            if (t != nullptr && c != nullptr)
            {
                session_.select (t, c);
                repaint();
            }
        };
        p->onMenu = [this, clipId, trackId]
        {
            const auto tracks2 = rows();
            for (int i = 0; i < tracks2.size(); ++i)
                if (tracks2[i]->itemID == trackId)
                    if (auto* c = te::findClipForID (session_.edit(), clipId))
                    {
                        PointerEvent ev;
                        ev.pos = clipBounds (*c, i).getIntersection ({ (float) lanesLeft(), (float) rulerHeight, (float) getWidth(), (float) getHeight() }).getCentre();
                        ev.kind = PointerKind::touch;
                        contextRequested (ev);
                        return;
                    }
        };
        p->setBounds (it.bounds);
        addChildComponent (p, 0); // 맨 뒤 (헤더 · 단추들 밑)
        p->setVisible (true);
    }
}

void ArrangeView::trackAdded()
{
    rebuildHeaders();
    scrollToEnd (headers_.size() - 1); // 새 트랙이 보이게
}

void ArrangeView::scrollToEnd (int lastRow)
{
    scrollY_ = 1.0e9;
    clampView();
    // 낮은 화면(휴대폰)에서는 맨 아래 + 자리가 새 줄을 밀어냈다 (트랙을 넣어도 안 보였다): 새 줄이 먼저다
    scrollY_ = juce::jmin (scrollY_, juce::jmax (0.0, lastRow * trackHeight_));
    layoutHeaders();
    repaint();
}

//==============================================================================
juce::Rectangle<float> ArrangeView::markerBounds (const std::vector<Session::Marker>& all, int index) const
{
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return {};
    const auto& m = all[(size_t) index];
    const auto w = juce::jlimit (34.0f, 120.0f, juce::GlyphArrangement::getStringWidth (theme::small (10.5f, true), m.name) + 14.0f);
    // 눈금자의 위쪽 줄 (사이클 띠 자리) 에 깃발처럼 붙는다
    return { beatToX (m.beat), 1.0f, w, juce::jmax (12.0f, rulerBand_ * 0.42f - 2.0f) };
}

//==============================================================================
// 코드 트랙 줄

juce::Rectangle<float> ArrangeView::chordBounds (const std::vector<Session::ChordEvent>& events, int index) const
{
    if (! chordLaneVisible() || ! juce::isPositiveAndBelow (index, (int) events.size()))
        return {};
    const auto x0 = beatToX (events[(size_t) index].beat), x1 = beatToX (session_.chordEndBeat (events, index));
    return { x0, rulerBand_ + 3.0f, juce::jmax (22.0f, x1 - x0), rulerHeight - rulerBand_ - 7.0f };
}

void ArrangeView::addTrackSoon (const juce::String& name, std::function<void()> add)
{
    if (pendingAdd_.isNotEmpty())
        return; // 이미 하나 추가하는 중 (연타 방지)

    pendingAdd_ = name.isNotEmpty() ? name : u8 ("트랙");
    scrollToEnd (headers_.size()); // 새 줄이 생길 자리가 보이게

    juce::Timer::callAfterDelay (40, [safe = juce::Component::SafePointer<ArrangeView> (this), add = std::move (add)]
    {
        if (safe == nullptr)
            return;
        add();
        safe->pendingAdd_.clear();
        safe->trackAdded();
    });
}

void ArrangeView::refreshHeaders()
{
    const auto tracks = rows();
    auto* selected = session_.selectedTrack();
    for (int i = 0; i < headers_.size(); ++i)
        headers_[i]->refresh (tracks[i], selected);
}

void ArrangeView::timerCallback()
{
    juce::Array<te::EditItemID> ids;
    for (auto* t : rows())
        ids.add (t->itemID);

    if (ids != headerIds_)
    {
        rebuildHeaders (true);
        clampView();
        repaint();
    }
    detectRemovedClips();

    static int tick = 0;
    if (++tick % 4 == 0)
    {
        refreshHeaders();
        dropGoneAutoTargets();
    }
    if (tick % 15 == 0)
        syncRegionProxies();

    const auto pos = session_.positionBeats();
    if (! juce::approximatelyEqual (pos, lastPlayhead_))
    {
        const auto oldX = beatToX (lastPlayhead_);
        lastPlayhead_ = pos;
        bool scrolled = false;

        // 재생 중에 재생 위치가 화면 밖으로 나가면 한 페이지 넘긴다.
        if (session_.isPlaying() && drag_ == Drag::none && ! pointer_.held() && settings::catchPlayhead())
        {
            const auto x = beatToX (pos);
            if (x > getWidth() - 24.0f || x < lanesLeft())
            {
                // 지나온 두 박을 남긴다. 많이 벌렸거나 폭이 좁으면 두 박이 화면의 거의 다라, 넘기자마자 또 넘어갔다
                scrollBeats_ = juce::jmax (0.0, pos - juce::jmin (2.0, (getWidth() - headerWidth_) / pixelsPerBeat_ * 0.1));
                clampView();
                scrolled = true;
            }
        }

        // 안드로이드는 화면을 소프트웨어로 그리므로, 재생 위치만 움직일 땐 그 줄만 다시 그린다.
        if (scrolled)
            repaint();
        else
            repaintPlayheadStrip (oldX, beatToX (pos));

        // 코드 트랙: 지금 울리는 코드가 바뀌면 그 줄만 다시 (울리는 코드를 칠한다)
        if (chordLaneVisible())
        {
            const auto current = session_.chordIndexAt (pos);
            if (current != lastChordIndex_)
            {
                lastChordIndex_ = current;
                repaint (juce::Rectangle<float> (0.0f, rulerBand_, (float) getWidth(), rulerHeight - rulerBand_).toNearestInt());
            }
        }
    }

    // 오토메이션을 쓰는 중이면 곡선이 자라는 것이 보이게 다시 그린다 (오토메이션 보기일 때만)
    if (session_.isWritingAnyAutomation())
    {
        if (mode_ == Mode::automation && tick % 2 == 0)
            repaint();
        wasWritingAutomation_ = true;
    }
    else if (wasWritingAutomation_)
    {
        wasWritingAutomation_ = false;
        repaint();
    }

    // 녹음 중이면 녹음하는 트랙 줄만 다시 그린다 (빨간 리전이 자란다)
    if (session_.isRecording())
    {
        if (auto* rt = session_.recordingTrack())
        {
            const auto index = rows().indexOf (rt);
            // 녹음이 막 시작됐는데 그 트랙이 화면 밖이면 보이게 (어디에 녹음되는지 바로 보이게)
            if (! wasRecording_ && index >= 0)
                revealRows (index, index);
            if (index >= 0)
                repaint (juce::Rectangle<float> (lanesLeft(), trackTop (index), (float) getWidth() - lanesLeft(), (float) trackHeight_).toNearestInt());
        }
        wasRecording_ = true;
    }
    else if (wasRecording_)
    {
        wasRecording_ = false;
        repaint();
    }
}

} // namespace pd
