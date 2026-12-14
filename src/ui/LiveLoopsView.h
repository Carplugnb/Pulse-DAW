#pragma once
#include "../engine/Session.h"
#include "../input/PointerInput.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** Loop Grid 격자: 트랙마다 줄, 장면마다 칸.
    - 칸을 톡 = 다음 마디(정한 단위)에 맞춰 틀기 · 도는 칸을 톡 = 멈추기. 같은 트랙의 다른 칸은 저절로 멈춘다.
    - 위쪽 장면 단추를 톡 = 그 장면의 칸을 한꺼번에. 왼쪽 트랙 이름 옆 ■ = 그 트랙의 칸 멈추기.
    - 빈 칸을 두 번 톡 = (악기 트랙) 빈 1마디 루프. 칸을 길게 누르면 메뉴 (에디터 · 길이 · 편곡으로 복사 · 지우기 · 고른 리전 넣기).
    - 끌면 격자가 움직인다 (트랙·장면이 많을 때). */
class LiveLoopsView : public juce::Component, private PointerInput::Listener, private juce::Timer, private Session::Listener
{
public:
    explicit LiveLoopsView (Session& s) : session_ (s)
    {
        setOpaque (true);
        session_.addListener (this);
        // 공연 녹음: 켜 둔 동안 칸을 틀고 멈춘 것을 편곡에 리전으로 남긴다
        addAndMakeVisible (perf_);
        ui::style (perf_, ui::Variant::secondary);
        perf_.setClickingTogglesState (true);
        perf_.setColour (juce::TextButton::buttonOnColourId, theme::red);
        perf_.setColour (juce::TextButton::textColourOnId, theme::onRed);
        perf_.setTooltip (juce::String::fromUTF8 ("공연 녹음: 켜 둔 동안 칸을 틀고 멈춘 것을 편곡에 리전으로 남겨요 (끄거나 재생을 멈추면 적어요)"));
        perf_.onClick = [this]
        {
            haptics::click();
            session_.setPerformanceRecording (perf_.getToggleState());
            if (perf_.getToggleState() && ! session_.isPlaying())
                session_.togglePlay();
            repaint();
        };
        startTimerHz (30);
    }

    void resized() override
    {
        perf_.setBounds (juce::Rectangle<int> (0, 0, (int) headerWidth() - 1, (int) sceneRowHeight() - 1).reduced (6, 7));
    }
    juce::TextButton& performanceButton() { return perf_; }

    ~LiveLoopsView() override { session_.removeListener (this); }

    /** 칸의 루프를 에디터(피아노 롤)에서 열 때. */
    std::function<void()> onOpenEditor;
    /** 칸으로 넣을 수 있는 리전 (트랙 화면에서 고른 리전). */
    std::function<te::Clip*()> selectedRegion;

    // ---- 배치 (시험에서도 쓴다) ----
    float headerWidth() const { return getWidth() < 560 ? 104.0f : 150.0f; }
    float sceneRowHeight() const { return 46.0f; }
    float cellWidth() const { return getWidth() < 560 ? 96.0f : 118.0f; }
    float rowHeight() const { return theme::density::pick (72.0f, 62.0f); }

    juce::Rectangle<float> cellBounds (int row, int scene) const
    {
        return { headerWidth() + (float) scene * cellWidth() - scrollX_, sceneRowHeight() + (float) row * rowHeight() - scrollY_, cellWidth(), rowHeight() };
    }
    juce::Point<float> cellCentre (int row, int scene) const { return cellBounds (row, scene).getCentre(); }
    juce::Rectangle<float> sceneButton (int scene) const
    {
        return { headerWidth() + (float) scene * cellWidth() - scrollX_, 0.0f, cellWidth(), sceneRowHeight() };
    }
    juce::Rectangle<float> trackStopButton (int row) const
    {
        auto r = juce::Rectangle<float> (0.0f, sceneRowHeight() + (float) row * rowHeight() - scrollY_, headerWidth(), rowHeight());
        return r.removeFromRight (44.0f).withSizeKeepingCentre (36.0f, 36.0f);
    }
    PointerInput& pointer() { return pointer_; }

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { pointer_.mouseWheelMove (e, w); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        const auto rows = session_.liveLoopTracks();
        const auto columns = session_.liveLoopColumns();
        const auto w = (float) getWidth(), h = (float) getHeight();
        const auto left = headerWidth(), top = sceneRowHeight();
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto pulse = 0.5f + 0.5f * std::sin ((float) (now / 1000.0) * juce::MathConstants<float>::twoPi * 2.0f); // 초당 두 번

        // 칸
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (juce::Rectangle<float> (left, top, w - left, h - top).toNearestInt());
            for (int r = 0; r < rows.size(); ++r)
            {
                const auto rowTop = top + (float) r * rowHeight() - scrollY_;
                if (rowTop > h || rowTop + rowHeight() < top)
                    continue;
                g.setColour (theme::separator);
                g.fillRect (left, rowTop + rowHeight() - 1.0f, w - left, 1.0f);
                for (int c = 0; c < columns; ++c)
                {
                    const auto b = cellBounds (r, c);
                    if (b.getRight() < left || b.getX() > w)
                        continue;
                    paintCell (g, *rows[r], r, c, b.reduced (4.0f), pulse);
                }
            }
        }

        // 장면 단추 줄
        g.setColour (theme::surface);
        g.fillRect (0.0f, 0.0f, w, top);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (juce::Rectangle<float> (left, 0.0f, w - left, top).toNearestInt());
            for (int c = 0; c < columns; ++c)
            {
                const auto b = sceneButton (c).reduced (6.0f, 7.0f);
                if (b.getRight() < left || b.getX() > w)
                    continue;
                const auto used = c < session_.sceneCount() && sceneHasCells (c);
                g.setColour (used ? theme::raised : theme::raised.withAlpha (0.35f));
                g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
                const auto tri = b.withWidth (b.getHeight()).reduced (b.getHeight() * 0.3f);
                juce::Path p;
                p.addTriangle (tri.getX(), tri.getY(), tri.getX(), tri.getBottom(), tri.getRight(), tri.getCentreY());
                g.setColour (used ? theme::text : theme::textDim.withAlpha (0.6f));
                g.fillPath (p);
                g.setFont (theme::small (12.0f, true));
                g.drawText (juce::String (c + 1), b.withTrimmedLeft (b.getHeight()), juce::Justification::centredLeft, false);
            }
        }
        g.setColour (theme::separator);
        g.fillRect (0.0f, top - 1.0f, w, 1.0f);

        // 왼쪽 트랙 이름 칸
        g.setColour (theme::surface);
        g.fillRect (0.0f, top, left, h - top);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (juce::Rectangle<float> (0.0f, top, left, h - top).toNearestInt());
            for (int r = 0; r < rows.size(); ++r)
            {
                auto row = juce::Rectangle<float> (0.0f, top + (float) r * rowHeight() - scrollY_, left, rowHeight());
                if (row.getY() > h || row.getBottom() < top)
                    continue;
                auto* t = rows[r];
                g.setColour (t->getColour());
                g.fillRect (row.withWidth (4.0f));
                g.setColour (theme::separator);
                g.fillRect (row.getX(), row.getBottom() - 1.0f, left, 1.0f);
                const auto plays = session_.trackPlaysCells (*t);
                const auto stop = trackStopButton (r);
                g.setColour (plays ? theme::raisedHi : theme::raised.withAlpha (0.5f));
                g.fillEllipse (stop);
                g.setColour (plays ? theme::text : theme::textDim.withAlpha (0.5f));
                g.fillRoundedRectangle (stop.withSizeKeepingCentre (11.0f, 11.0f), 2.0f);
                g.setColour (session_.trackFollowsCells (*t) ? theme::orange : theme::text);
                g.setFont (theme::font (14.0f, true));
                g.drawFittedText (t->getName(), row.withTrimmedLeft (12.0f).withTrimmedRight (48.0f).toNearestInt(), juce::Justification::centredLeft, 2, 0.7f);
            }
        }
        g.setColour (theme::separator);
        g.fillRect (left - 1.0f, 0.0f, 1.0f, h);

        // 왼쪽 위 칸
        g.setColour (theme::surface);
        g.fillRect (0.0f, 0.0f, left - 1.0f, top - 1.0f);

        if (rows.isEmpty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::body));
            g.drawText (juce::String::fromUTF8 ("트랙을 먼저 만들어 주세요"), getLocalBounds().toFloat().withTrimmedTop (top), juce::Justification::centred, false);
        }
    }

    /** 시험용. */
    int lastTappedRowForTest() const { return lastRow_; }

private:
    void paintCell (juce::Graphics& g, te::AudioTrack& track, int row, int scene, juce::Rectangle<float> b, float pulse)
    {
        juce::ignoreUnused (row);
        const auto state = session_.cellState (track, scene);
        const auto selected = selRow_ == row && selScene_ == scene;
        if (session_.isRecordingCell (track, scene))
        {
            // 녹음 중인 칸: 빨간 바탕이 숨 쉬고, 녹음이 들어갈 마디까지 남은 만큼 채워진다
            g.setColour (theme::red.withAlpha (0.25f + 0.35f * pulse));
            g.fillRoundedRectangle (b, 8.0f);
            g.setColour (theme::red);
            g.drawRoundedRectangle (b.reduced (1.0f), 8.0f, 2.5f);
            g.setColour (theme::text);
            g.setFont (theme::small (11.0f, true));
            g.drawText (juce::String::fromUTF8 ("● 녹음"), b.reduced (8.0f, 4.0f), juce::Justification::topLeft, false);
            return;
        }
        if (state == Session::CellState::empty)
        {
            // 빈 칸: 점선 테두리
            juce::Path outline;
            outline.addRoundedRectangle (b.reduced (2.0f), 8.0f);
            juce::Path dashed;
            const float dashes[] = { 4.0f, 4.0f };
            juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (selected ? theme::text.withAlpha (0.7f) : theme::lineStrong);
            g.fillPath (dashed);
            return;
        }

        auto* clip = session_.cellClip (track, scene);
        auto colour = clip != nullptr ? session_.clipColour (*clip) : juce::Colour();
        if (colour.isTransparent())
            colour = track.getColour();
        const auto playing = state == Session::CellState::playing || state == Session::CellState::stopping;
        g.setColour (playing ? colour : colour.withMultipliedSaturation (0.55f).withMultipliedBrightness (0.55f));
        g.fillRoundedRectangle (b, 8.0f);

        // 안의 소리 모양: MIDI 는 노트, 오디오는 막대
        if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
        {
            const auto& notes = midi->getSequence().getNotes();
            const auto length = juce::jmax (0.25, session_.cellLengthBeats (*midi));
            if (! notes.isEmpty())
            {
                int lo = 127, hi = 0;
                for (auto* n : notes) { lo = juce::jmin (lo, n->getNoteNumber()); hi = juce::jmax (hi, n->getNoteNumber()); }
                const auto body = b.reduced (8.0f, 18.0f).withTrimmedTop (6.0f);
                const auto range = (float) juce::jmax (8, hi - lo + 1);
                g.setColour (juce::Colours::black.withAlpha (0.45f));
                for (auto* n : notes)
                {
                    const auto x = body.getX() + body.getWidth() * (float) (n->getStartBeat().inBeats() / length);
                    const auto y = body.getBottom() - ((float) (n->getNoteNumber() - lo) + 0.5f) / range * body.getHeight();
                    g.fillRect (x, y - 1.0f, juce::jmax (2.0f, body.getWidth() * (float) (n->getLengthBeats().inBeats() / length)), 2.0f);
                }
            }
        }
        else if (clip != nullptr)
        {
            const auto body = b.reduced (10.0f, 22.0f).withTrimmedTop (6.0f);
            g.setColour (juce::Colours::black.withAlpha (0.4f));
            for (int i = 0; i < 12; ++i)
            {
                const auto hgt = body.getHeight() * (0.3f + 0.7f * std::abs (std::sin ((float) i * 1.7f + (float) scene)));
                g.fillRect (body.getX() + body.getWidth() * (float) i / 12.0f, body.getCentreY() - hgt * 0.5f, body.getWidth() / 12.0f - 2.0f, hgt);
            }
        }

        // 이름
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.setFont (theme::small (11.0f, true));
        g.drawFittedText (clip != nullptr ? clip->getName() : juce::String(), b.reduced (8.0f, 4.0f).removeFromTop (16.0f).withTrimmedLeft (20.0f).toNearestInt(),
                          juce::Justification::centredLeft, 1, 0.7f);

        // 상태 표시 (왼쪽 위): 도는 중 = 한 바퀴 진행 원, 차례 기다림 = 깜박이는 테두리
        const auto badge = juce::Rectangle<float> (b.getX() + 5.0f, b.getY() + 4.0f, 15.0f, 15.0f);
        if (playing)
        {
            const auto progress = session_.cellProgress (track, scene);
            juce::Path pie;
            pie.addPieSegment (badge, 0.0f, juce::MathConstants<float>::twoPi * juce::jmax (0.02f, progress), 0.0f);
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.fillEllipse (badge);
            g.setColour (juce::Colours::white);
            g.fillPath (pie);
        }
        else
        {
            juce::Path tri;
            tri.addTriangle (badge.getX() + 3.0f, badge.getY() + 2.0f, badge.getX() + 3.0f, badge.getBottom() - 2.0f, badge.getRight() - 1.0f, badge.getCentreY());
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.fillPath (tri);
        }
        if (state == Session::CellState::queued || state == Session::CellState::stopping)
        {
            g.setColour ((state == Session::CellState::queued ? juce::Colours::white : theme::red).withAlpha (0.35f + 0.6f * pulse));
            g.drawRoundedRectangle (b.reduced (1.0f), 8.0f, 2.5f);
        }
        if (selected)
        {
            g.setColour (theme::text);
            g.drawRoundedRectangle (b.expanded (1.5f), 9.5f, 1.5f);
        }
    }

    bool sceneHasCells (int scene) const
    {
        for (auto* t : session_.liveLoopTracks())
            if (session_.cellClip (*t, scene) != nullptr)
                return true;
        return false;
    }

    struct Hit { int row = -1, scene = -1; bool sceneButton = false, stopButton = false; };

    Hit hitAt (juce::Point<float> p) const
    {
        Hit hit;
        const auto rows = session_.liveLoopTracks().size();
        if (p.y < sceneRowHeight())
        {
            if (p.x >= headerWidth())
            {
                hit.scene = (int) std::floor ((p.x - headerWidth() + scrollX_) / cellWidth());
                hit.sceneButton = juce::isPositiveAndBelow (hit.scene, session_.liveLoopColumns());
            }
            return hit;
        }
        const auto row = (int) std::floor ((p.y - sceneRowHeight() + scrollY_) / rowHeight());
        if (! juce::isPositiveAndBelow (row, rows))
            return hit;
        hit.row = row;
        if (p.x < headerWidth())
        {
            hit.stopButton = trackStopButton (row).expanded (6.0f).contains (p);
            return hit;
        }
        hit.scene = (int) std::floor ((p.x - headerWidth() + scrollX_) / cellWidth());
        if (! juce::isPositiveAndBelow (hit.scene, session_.liveLoopColumns()))
            hit.scene = -1;
        return hit;
    }

    // ---- 입력 ----
    void pointerDown (const PointerEvent& ev) override
    {
        downPos_ = lastPos_ = ev.pos;
        scrolled_ = false;
        gateHeld_ = { -1, -1 };
        // 누르는 동안만 칸: 손가락이 닿자마자 튼다
        const auto hit = hitAt (ev.pos);
        auto rows = session_.liveLoopTracks();
        if (hit.row >= 0 && hit.scene >= 0 && ! hit.sceneButton && ! hit.stopButton)
            if (auto* clip = session_.cellClip (*rows[hit.row], hit.scene); clip != nullptr && session_.cellTrigger (*clip) == Session::CellTrigger::gate)
            {
                haptics::click();
                session_.launchCell (*rows[hit.row], hit.scene);
                gateHeld_ = { hit.row, hit.scene };
                repaint();
            }
    }

    void pointerDrag (const PointerEvent& ev) override
    {
        if (! scrolled_ && ev.pos.getDistanceFrom (downPos_) > 10.0f)
            scrolled_ = true;
        if (scrolled_)
            scrollBy (ev.pos - lastPos_);
        lastPos_ = ev.pos;
    }

    void pointerUp (const PointerEvent& ev) override
    {
        if (gateHeld_.first >= 0)
        {
            // 누르는 동안만: 떼면 멈춘다 (끌어서 움직였어도)
            auto rows = session_.liveLoopTracks();
            if (juce::isPositiveAndBelow (gateHeld_.first, rows.size()))
                session_.stopCell (*rows[gateHeld_.first], gateHeld_.second);
            gateHeld_ = { -1, -1 };
            repaint();
            return;
        }
        if (scrolled_)
            return;
        const auto hit = hitAt (ev.pos);
        auto rows = session_.liveLoopTracks();
        if (hit.sceneButton)
        {
            haptics::click();
            session_.launchScene (hit.scene);
            repaint();
            return;
        }
        if (hit.row < 0)
            return;
        lastRow_ = hit.row;
        auto* track = rows[hit.row];
        if (hit.stopButton)
        {
            haptics::tick();
            session_.stopTrackCells (*track);
            repaint();
            return;
        }
        if (hit.scene < 0)
            return;

        selRow_ = hit.row;
        selScene_ = hit.scene;
        const auto state = session_.cellState (*track, hit.scene);
        if (state == Session::CellState::empty)
        {
            // 빈 칸을 두 번 톡: 악기 트랙이면 빈 1마디 루프
            if (ev.clicks >= 2 && ! session_.isAudioTrack (*track))
            {
                if (auto* loop = session_.createCellLoop (*track, hit.scene, session_.barMap().perBarAt (0.0)))
                {
                    haptics::click();
                    session_.select (track, loop); // 에디터가 새 루프를 바로 보여 준다
                }
            }
            repaint();
            return;
        }
        haptics::click();
        auto* tapped = session_.cellClip (*track, hit.scene);
        const auto retrigger = tapped != nullptr && session_.cellTrigger (*tapped) == Session::CellTrigger::retrigger;
        if ((state == Session::CellState::playing || state == Session::CellState::queued) && ! retrigger)
            session_.stopCell (*track, hit.scene);
        else
            session_.launchCell (*track, hit.scene); // 처음부터 다시 칸은 도는 중에도 다시 튼다
        if (auto* clip = session_.cellClip (*track, hit.scene))
            session_.select (track, clip); // 에디터·인스펙터가 이 루프를 보여 준다
        repaint();
    }

    void contextRequested (const PointerEvent& ev) override
    {
        const auto hit = hitAt (ev.pos);
        auto rows = session_.liveLoopTracks();
        juce::PopupMenu m;
        if (hit.sceneButton)
        {
            const auto scene = hit.scene;
            m.addSectionHeader (juce::String::fromUTF8 ("장면 ") + juce::String (scene + 1));
            m.addItem (juce::String::fromUTF8 ("이 장면 틀기"), [this, scene] { session_.launchScene (scene); });
            m.addItem (juce::String::fromUTF8 ("이 장면의 칸 모두 지우기"), sceneHasCells (scene), false, [this, scene]
            {
                session_.batch ("Clear scene", [&]
                {
                    for (auto* t : session_.liveLoopTracks())
                        session_.deleteCell (*t, scene);
                });
                repaint();
            });
            const auto exists = scene < session_.sceneCount();
            m.addSeparator();
            m.addItem (juce::String::fromUTF8 ("앞에 빈 장면 끼워 넣기"), [this, scene] { session_.insertScene (scene); repaint(); });
            m.addItem (juce::String::fromUTF8 ("장면 복제 (바로 뒤에)"), exists && sceneHasCells (scene), false, [this, scene] { session_.duplicateScene (scene); repaint(); });
            m.addItem (juce::String::fromUTF8 ("왼쪽으로 옮기기"), exists && scene > 0, false, [this, scene] { session_.moveScene (scene, scene - 1); repaint(); });
            m.addItem (juce::String::fromUTF8 ("오른쪽으로 옮기기"), exists && scene + 1 < session_.sceneCount(), false, [this, scene] { session_.moveScene (scene, scene + 1); repaint(); });
            m.addItem (juce::String::fromUTF8 ("장면 지우기 (뒤 장면이 당겨진다)"), exists, false, [this, scene] { session_.deleteScene (scene); repaint(); });
        }
        else if (hit.row >= 0 && hit.scene >= 0)
        {
            auto* track = rows[hit.row];
            const auto trackId = track->itemID;
            const auto scene = hit.scene;
            selRow_ = hit.row;
            selScene_ = scene;
            const auto withTrack = [this, trackId] (std::function<void (te::AudioTrack&)> fn)
            {
                return [this, trackId, fn = std::move (fn)]
                {
                    if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId)))
                        fn (*t);
                    repaint();
                };
            };
            auto* clip = session_.cellClip (*track, scene);
            if (clip != nullptr)
            {
                m.addSectionHeader (clip->getName());
                if (dynamic_cast<te::MidiClip*> (clip) != nullptr)
                    m.addItem (juce::String::fromUTF8 ("에디터에서 열기"), withTrack ([this, scene] (te::AudioTrack& t)
                    {
                        if (auto* c = session_.cellClip (t, scene))
                            session_.select (&t, c);
                        if (onOpenEditor)
                            onOpenEditor();
                    }));
                juce::PopupMenu length;
                const auto perBar = session_.barMap().perBarAt (0.0);
                const auto now = session_.cellLengthBeats (*clip);
                for (const auto bars : { 1, 2, 4, 8 })
                    length.addItem (juce::String (bars) + juce::String::fromUTF8 (" 마디"), true, std::abs (now - bars * perBar) < 1.0e-3,
                                    withTrack ([this, scene, beats = bars * perBar] (te::AudioTrack& t)
                                    {
                                        if (auto* c = session_.cellClip (t, scene))
                                            session_.setCellLength (*c, beats);
                                    }));
                m.addSubMenu (juce::String::fromUTF8 ("루프 길이"), length);
                m.addItem (juce::String::fromUTF8 ("편곡에 놓기 (재생 위치의 마디)"), withTrack ([this, scene] (te::AudioTrack& t)
                {
                    session_.copyCellToArrangement (t, scene, session_.floorToBar (juce::jmax (0.0, session_.positionBeats())));
                }));
                m.addItem (juce::String::fromUTF8 ("다음 장면에 복제"), withTrack ([this, scene] (te::AudioTrack& t)
                {
                    if (auto* c = session_.cellClip (t, scene))
                        session_.copyCellToCell (*c, t, scene + 1);
                }));
                m.addSeparator();
                {
                    // 누를 때의 동작
                    juce::PopupMenu trigger;
                    const auto now = session_.cellTrigger (*clip);
                    const std::pair<Session::CellTrigger, const char*> modes[] {
                        { Session::CellTrigger::toggle, "톡 틀기 · 톡 멈추기" }, { Session::CellTrigger::retrigger, "다시 누르면 처음부터" },
                        { Session::CellTrigger::gate, "누르고 있는 동안만" }, { Session::CellTrigger::oneShot, "한 바퀴만" } };
                    for (const auto& [mode, name] : modes)
                        trigger.addItem (juce::String::fromUTF8 (name), true, now == mode, withTrack ([this, scene, mode = mode] (te::AudioTrack& t)
                        {
                            if (auto* c = session_.cellClip (t, scene))
                                session_.setCellTrigger (*c, mode);
                        }));
                    m.addSubMenu (juce::String::fromUTF8 ("누를 때"), trigger);
                }
                m.addItem (juce::String::fromUTF8 ("지우기"), withTrack ([this, scene] (te::AudioTrack& t) { session_.deleteCell (t, scene); }));
            }
            else
            {
                m.addSectionHeader (track->getName() + juce::String::fromUTF8 (" · 장면 ") + juce::String (scene + 1));
                auto* region = selectedRegion ? selectedRegion() : nullptr;
                const auto regionFits = region != nullptr && region->getClipSlot() == nullptr && region->getTrack() == track;
                m.addItem (juce::String::fromUTF8 ("고른 리전 넣기"), regionFits, false, withTrack ([this, scene] (te::AudioTrack& t)
                {
                    if (auto* r = selectedRegion ? selectedRegion() : nullptr)
                        session_.copyToCell (*r, t, scene);
                }));
                {
                    juce::PopupMenu record;
                    for (const auto bars : { 1, 2, 4, 8 })
                        record.addItem (juce::String (bars) + juce::String::fromUTF8 (" 마디"), withTrack ([this, scene, bars] (te::AudioTrack& t)
                        {
                            if (session_.recordIntoCell (t, scene, bars))
                                haptics::click();
                        }));
                    m.addSubMenu (session_.isAudioTrack (*track) ? juce::String::fromUTF8 ("여기에 소리 녹음 (다음 마디부터)")
                                                                 : juce::String::fromUTF8 ("여기에 녹음 (다음 마디부터)"),
                                  record, ! session_.isRecording());
                    if (! session_.isAudioTrack (*track))
                    for (const auto bars : { 1, 2, 4 })
                        m.addItem (juce::String::fromUTF8 ("빈 ") + juce::String (bars) + juce::String::fromUTF8 ("마디 루프 만들기"),
                                   withTrack ([this, scene, bars] (te::AudioTrack& t) { session_.createCellLoop (t, scene, bars * session_.barMap().perBarAt (0.0)); }));
                }
            }
        }
        else
            return;
        haptics::tick();
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (44)
                             .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (ev.pos.toInt()))));
    }

    void panZoom (juce::Point<float>, juce::Point<float> delta, float, float) override { scrollBy (delta); }

    void scrollBy (juce::Point<float> delta)
    {
        const auto rows = session_.liveLoopTracks().size();
        const auto maxX = juce::jmax (0.0f, headerWidth() + (float) session_.liveLoopColumns() * cellWidth() - (float) getWidth());
        const auto maxY = juce::jmax (0.0f, sceneRowHeight() + (float) rows * rowHeight() + 40.0f - (float) getHeight());
        scrollX_ = juce::jlimit (0.0f, maxX, scrollX_ - delta.x);
        scrollY_ = juce::jlimit (0.0f, maxY, scrollY_ - delta.y);
        repaint();
    }

    void timerCallback() override
    {
        // 도는 칸이 있으면 진행 원을 매번, 아니면 가끔 (모델이 바뀐 것을 반영)
        if (! isShowing())
            return;
        if (perf_.getToggleState() != session_.performanceRecording())
            perf_.setToggleState (session_.performanceRecording(), juce::dontSendNotification);
        perf_.setButtonText (juce::String::fromUTF8 (session_.performanceRecording() ? "● 공연 녹음 중" : "● 공연 녹음"));
        if (session_.isPlaying() || session_.anyCellPlaying() || ++idleTicks_ % 8 == 0)
            repaint();
    }

    void selectionChanged() override { repaint(); }
    void editReplaced() override
    {
        scrollX_ = scrollY_ = 0.0f;
        selRow_ = selScene_ = -1;
        repaint();
    }

    juce::TextButton perf_ { juce::String::fromUTF8 ("● 공연 녹음") };
    std::pair<int, int> gateHeld_ { -1, -1 };
    Session& session_;
    PointerInput pointer_ { *this };
    juce::Point<float> downPos_, lastPos_;
    bool scrolled_ = false;
    float scrollX_ = 0.0f, scrollY_ = 0.0f;
    int selRow_ = -1, selScene_ = -1, lastRow_ = -1, idleTicks_ = 0;
};

} // namespace pd
