// 트랙 화면의 오토메이션 보기: 점 · 붓 · 곡선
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

void ArrangeView::updateAutoTools()
{
    const auto on = mode_ == Mode::automation;
    autoTools_.setVisible (on);
    autoStepped_.setVisible (on);
    if (! on)
        autoSelection_.clear();
    const auto w = 186, h = 36;
    autoTools_.setBounds (getWidth() - w - 72, (int) rulerHeight + 6, w, h);
    autoStepped_.setBounds (getWidth() - 64, (int) rulerHeight + 6, 56, h);
}

//==============================================================================
te::AutomatableParameter* ArrangeView::autoParamFor (te::AudioTrack& t) const
{
    // 이 트랙에 따로 고른 대상(악기·이펙트 파라미터)이 아직 살아 있으면 그것, 아니면 칩의 음량/팬
    if (const auto it = autoTargets_.find (t.itemID); it != autoTargets_.end() && it->second != nullptr)
        for (auto& target : session_.automationTargets (t))
            if (target.param == it->second.get())
                return target.param;
    return session_.volumeOrPanParam (t, autoParam_);
}

void ArrangeView::dropGoneAutoTargets()
{
    for (auto it = autoTargets_.begin(); it != autoTargets_.end();)
    {
        auto* plugin = it->second != nullptr ? it->second->getPlugin() : nullptr;
        it = plugin != nullptr && plugin->getOwnerTrack() == nullptr ? autoTargets_.erase (it) : std::next (it);
    }
}

void ArrangeView::setAutomationTarget (te::AudioTrack& t, te::AutomatableParameter* param)
{
    if (param == nullptr)
        autoTargets_.erase (t.itemID);
    else
        autoTargets_[t.itemID] = param;
    repaint();
}

juce::String ArrangeView::automationTargetName (te::AudioTrack& t) const
{
    auto* p = autoParamFor (t);
    for (auto& target : session_.automationTargets (t))
        if (target.param == p)
            return target.plugin.isNotEmpty() ? target.plugin + juce::String::fromUTF8 (" · ") + target.name : target.name;
    return {};
}

//==============================================================================
juce::Rectangle<float> ArrangeView::autoLane (int trackIndex) const
{
    // 곡선이 움직이는 범위: 레인 위아래를 조금 남긴다 (맨 위·맨 아래 점도 잡을 수 있게)
    return juce::Rectangle<float> (lanesLeft(), trackTop (trackIndex), (float) getWidth() - lanesLeft(), (float) trackHeight_).reduced (0.0f, 7.0f);
}

float ArrangeView::autoValueToY (int trackIndex, float value01) const
{
    const auto lane = autoLane (trackIndex);
    return lane.getBottom() - juce::jlimit (0.0f, 1.0f, value01) * lane.getHeight();
}

float ArrangeView::autoYToValue (int trackIndex, float y) const
{
    const auto lane = autoLane (trackIndex);
    return juce::jlimit (0.0f, 1.0f, (lane.getBottom() - y) / juce::jmax (1.0f, lane.getHeight()));
}

juce::Point<float> ArrangeView::automationPointPosition (int trackIndex, int pointIndex) const
{
    const auto tracks = rows();
    if (! juce::isPositiveAndBelow (trackIndex, tracks.size()))
        return {};
    const auto points = session_.automationFor (autoParamFor (*tracks[trackIndex]));
    if (! juce::isPositiveAndBelow (pointIndex, (int) points.size()))
        return {};
    return { beatToX (points[(size_t) pointIndex].beat), autoValueToY (trackIndex, points[(size_t) pointIndex].value) };
}

int ArrangeView::autoPointAt (int trackIndex, juce::Point<float> pos, PointerKind kind) const
{
    const auto tracks = rows();
    if (! juce::isPositiveAndBelow (trackIndex, tracks.size()))
        return -1;
    const auto reach = kind == PointerKind::touch ? 24.0f : 10.0f;
    const auto points = session_.automationFor (autoParamFor (*tracks[trackIndex]));
    int best = -1;
    auto bestDistance = reach;
    for (int i = 0; i < (int) points.size(); ++i)
    {
        const auto d = pos.getDistanceFrom ({ beatToX (points[(size_t) i].beat), autoValueToY (trackIndex, points[(size_t) i].value) });
        if (d <= bestDistance)
        {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

bool ArrangeView::autoPointerDown (const PointerEvent& ev)
{
    const auto tracks = rows();
    const auto index = trackIndexAt (ev.pos.y);
    if (! juce::isPositiveAndBelow (index, tracks.size()))
        return false;

    // 재생헤드 선은 오토메이션 중에도 잡힌다 (아래 일반 처리로 넘긴다)
    if (std::abs (ev.pos.x - beatToX (session_.positionBeats())) <= playheadGrab (ev.kind) * 0.6f
        && autoPointAt (index, ev.pos, ev.kind) < 0)
        return false;

    if (tracks[index]->itemID != autoTrackId_)
        autoSelection_.clear();
    autoTrackId_ = tracks[index]->itemID;
    autoMovedOnce_ = false;
    autoDownPos_ = ev.pos;
    autoIndex_ = autoPointAt (index, ev.pos, ev.kind);

    // 붓: 손가락이 지나간 자리에 곡선을 그린다 (점 위에서 시작해도)
    if (autoTool_ == AutoTool::brush)
    {
        brushPoints_.clear();
        brushPoints_.push_back ({ xToBeat (ev.pos.x), autoYToValue (index, ev.pos.y) });
        drag_ = Drag::autoBrush;
        haptics::tick();
        return true;
    }
    // 곡선: 점 사이 선을 위아래로 끌어 휜다
    if (autoTool_ == AutoTool::curve && autoIndex_ < 0)
    {
        const auto points = session_.automationFor (autoParamFor (*tracks[index]));
        const auto beat = xToBeat (ev.pos.x);
        for (int i = 0; i + 1 < (int) points.size(); ++i)
            if (beat >= points[(size_t) i].beat && beat < points[(size_t) (i + 1)].beat)
            {
                autoIndex_ = i;
                curveStart_ = points[(size_t) i].curve;
                drag_ = Drag::autoCurve;
                haptics::tick();
                return true;
            }
        drag_ = Drag::autoPending;
        return true;
    }
    // Select 보조 단추: 점을 톡 = 고르기에 넣고 빼기 (고른 점을 끌면 함께 움직인다)
    if (selectMod_ && autoIndex_ >= 0 && ev.clicks < 2)
    {
        if (autoSelection_.count (autoIndex_) != 0)
            autoSelection_.erase (autoIndex_);
        else
            autoSelection_.insert (autoIndex_);
        haptics::tick();
    }
    if (autoIndex_ >= 0)
    {
        if (ev.clicks >= 2)
        {
            // 두 번 톡 = 점 지우기
            session_.removeAutomationPointFor (autoParamFor (*tracks[index]), autoIndex_);
            ++editCount_;
            drag_ = Drag::done;
            repaint();
            return true;
        }
        drag_ = Drag::autoPoint;
        const auto p = session_.automationFor (autoParamFor (*tracks[index]))[(size_t) autoIndex_];
        autoReadout_ = session_.automationTextFor (autoParamFor (*tracks[index]), p.value);
        autoReadoutAt_ = { beatToX (p.beat), autoValueToY (index, p.value) };
        haptics::tick();
        repaint();
        return true;
    }

    drag_ = Drag::autoPending;
    return true;
}

void ArrangeView::finishBrush()
{
    const auto points = brushPoints_;
    brushPoints_.clear();
    auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), autoTrackId_));
    if (t == nullptr || points.empty())
        return;
    // 칸(격자의 1/4, 최소 1/32박)마다 마지막으로 지나간 값 하나
    const auto cell = juce::jmax (1.0 / 32.0, snapGrid() / 4.0);
    std::map<long, float> byCell;
    double lo = 1.0e12, hi = -1.0;
    for (const auto& p : points)
    {
        const auto b = juce::jmax (0.0, p.beat);
        byCell[(long) std::floor (b / cell)] = p.value;
        lo = std::min (lo, b);
        hi = std::max (hi, b);
    }
    std::vector<Session::AutoPoint> out;
    const auto stepped = autoStepped_.getToggleState();
    float previous = -1.0f;
    for (const auto& [index, value] : byCell)
    {
        const auto b = (double) index * cell;
        if (stepped && previous >= 0.0f && std::abs (previous - value) > 1.0e-4f)
            out.push_back ({ b - 1.0e-3, previous, 0.0f });
        out.push_back ({ b, value, 0.0f });
        previous = value;
    }
    if (out.size() == 1)
        out.push_back ({ out.front().beat + cell, out.front().value, 0.0f }); // 톡 한 번 = 한 칸
    session_.writeAutomationRangeFor (autoParamFor (*t), std::floor (lo / cell) * cell - 1.0e-3, std::floor (hi / cell) * cell + cell, out, true);
    ++editCount_;
    repaint();
}

void ArrangeView::paintAutomation (juce::Graphics& g)
{
    const auto tracks = rows();
    const auto w = (float) getWidth();
    const auto left = lanesLeft();
    g.saveState();
    g.reduceClipRegion (juce::Rectangle<float> (left, rulerHeight, w - left, (float) getHeight() - rulerHeight).toNearestInt());

    for (int i = 0; i < tracks.size(); ++i)
    {
        const auto top = trackTop (i);
        if (top > (float) getHeight() || top + (float) trackHeight_ < rulerHeight)
            continue;

        // 리전은 흐리게 (곡선이 주인공)
        g.setColour (theme::background.withAlpha (0.55f));
        g.fillRect (left, top, w - left, (float) trackHeight_ - 1.0f);

        const auto colour = tracks[i]->getColour().isTransparent() ? theme::accent : tracks[i]->getColour();
        const auto points = session_.automationFor (autoParamFor (*tracks[i]));
        // 음량·팬이 아닌 것을 그리는 트랙은 무엇인지 적어 둔다
        if (autoTargets_.count (tracks[i]->itemID) != 0)
        {
            g.setColour (theme::text.withAlpha (0.75f));
            g.setFont (theme::small (11.0f, true));
            g.drawText (automationTargetName (*tracks[i]), juce::Rectangle<float> (left + 8.0f, top + 2.0f, 260.0f, 14.0f), juce::Justification::centredLeft, true);
        }
        juce::Path line;
        if (points.empty())
        {
            // 점이 없으면 지금 값의 가로줄 (점선 느낌으로 흐리게)
            const auto y = autoValueToY (i, session_.automationValueAtFor (autoParamFor (*tracks[i]), 0.0));
            g.setColour (colour.withAlpha (0.55f));
            g.fillRect (left, y - 0.75f, w - left, 1.5f);
            continue;
        }

        line.startNewSubPath (left, autoValueToY (i, points.front().value));
        for (size_t n = 0; n < points.size(); ++n)
        {
            const juce::Point<float> to (beatToX (points[n].beat), autoValueToY (i, points[n].value));
            if (n > 0 && std::abs (points[n - 1].curve) > 1.0e-3f)
            {
                // 휜 선: 앞 점의 curve 만큼 아래·위로 부푼 곡선
                const juce::Point<float> from (beatToX (points[n - 1].beat), autoValueToY (i, points[n - 1].value));
                const auto c = points[n - 1].curve;
                const juce::Point<float> control (c > 0 ? from.x : to.x, c > 0 ? to.y : from.y);
                const auto mid = from + (to - from) * 0.5f;
                line.quadraticTo (mid + (control - mid) * std::abs (c), to);
            }
            else
                line.lineTo (to);
        }
        line.lineTo (w, autoValueToY (i, points.back().value));

        // 곡선 아래를 옅게 채운다
        auto fill = line;
        const auto bottom = autoLane (i).getBottom();
        fill.lineTo (w, bottom);
        fill.lineTo (left, bottom);
        fill.closeSubPath();
        g.setColour (colour.withAlpha (0.14f));
        g.fillPath (fill);
        g.setColour (colour.brighter (0.25f));
        g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        for (int n = 0; n < (int) points.size(); ++n)
        {
            const juce::Point<float> c (beatToX (points[(size_t) n].beat), autoValueToY (i, points[(size_t) n].value));
            if (c.x < left - 8.0f || c.x > w + 8.0f)
                continue;
            const auto chosen = tracks[i]->itemID == autoTrackId_ && autoSelection_.count (n) != 0;
            const auto held = (drag_ == Drag::autoPoint && tracks[i]->itemID == autoTrackId_ && n == autoIndex_) || chosen;
            const auto r = held ? 8.0f : 5.5f;
            g.setColour (theme::background);
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 3.0f, r * 2.0f + 3.0f).withCentre (c));
            g.setColour (held ? theme::text : colour.brighter (0.4f));
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        }
    }

    // 붓으로 그리는 중인 자취
    if (drag_ == Drag::autoBrush && brushPoints_.size() >= 2)
    {
        juce::Path trail;
        trail.startNewSubPath (beatToX (brushPoints_.front().beat), 0.0f);
        for (int i = 0; i < tracks.size(); ++i)
            if (tracks[i]->itemID == autoTrackId_)
            {
                trail.clear();
                trail.startNewSubPath (beatToX (brushPoints_.front().beat), autoValueToY (i, brushPoints_.front().value));
                for (const auto& p : brushPoints_)
                    trail.lineTo (beatToX (p.beat), autoValueToY (i, p.value));
            }
        g.setColour (theme::text);
        g.strokePath (trail, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 잡은 점의 값 (손가락에 가리지 않게 위쪽에)
    if (autoReadout_.isNotEmpty())
    {
        g.setFont (theme::font (13.0f, true));
        const auto tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), autoReadout_) + 20.0f;
        auto box = juce::Rectangle<float> (tw, 26.0f).withCentre ({ autoReadoutAt_.x, autoReadoutAt_.y - 34.0f });
        box.setX (juce::jlimit (left + 4.0f, juce::jmax (left + 4.0f, w - tw - 4.0f), box.getX()));
        box.setY (juce::jmax (rulerHeight + 2.0f, box.getY()));
        g.setColour (theme::surfaceHigh);
        g.fillRoundedRectangle (box, 13.0f);
        g.setColour (theme::text);
        g.drawText (autoReadout_, box, juce::Justification::centred, false);
    }
    g.restoreState();
}

} // namespace pd
