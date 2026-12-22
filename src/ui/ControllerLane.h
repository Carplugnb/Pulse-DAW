#pragma once

#include "PianoRoll.h"
#include "Theme.h"
#include "Haptics.h"

namespace pd
{

/** 컨트롤러 레인 (Logic의 MIDI Draw / 오토메이션 영역에 해당): 피아노 롤 아래에 붙어 같은 가로 보기를 쓴다.

    무엇을 보일지는 왼쪽 칩으로 고른다
      세기        노트마다 막대. 막대 위를 쓸면 그 노트들의 세기가 손가락 높이를 따라간다 (고른 노트가 있으면 그것만).
      컨트롤러    모듈레이션(CC1)·익스프레션(CC11)·볼륨(CC7)·팬(CC10)·서스테인(CC64)·컷오프(CC74)·피치 벤드·압력.
                  값은 다음 이벤트까지 이어지는 계단으로 그린다.
    손가락
      한 손가락으로 쓸기 = 그 높이로 값 그리기 (칸마다 한 값)
      두 번 톡 = 그 칸 지우기 · 길게 누르기(우클릭) = 메뉴 (지우기, 컨트롤러 고르기)
      두 손가락 = 가로 이동·확대 (피아노 롤과 같이 움직인다) */
class ControllerLane : public juce::Component,
                       private PointerInput::Listener,
                       private Session::Listener,
                       private juce::Timer
{
public:
    static constexpr int velocityType = te::MidiControllerEvent::noteVelocities;
    static constexpr int pitchBendType = te::MidiControllerEvent::pitchWheelType;
    static constexpr int pressureType = te::MidiControllerEvent::channelPressureType;

    ControllerLane (Session& s, PianoRoll& roll) : session_ (s), roll_ (roll)
    {
        setOpaque (true);
        setWantsKeyboardFocus (false);
        addAndMakeVisible (chip_);
        chip_.setWantsKeyboardFocus (false);
        chip_.setTooltip (juce::String::fromUTF8 ("이 줄에 보일 것: 세기·모듈레이션·피치 벤드…"));
        chip_.onClick = [this] { showTypeMenu (chip_.getScreenBounds().getCentre()); };
        refreshChip();
        session_.addListener (this);
        startTimerHz (20);
    }

    ~ControllerLane() override { session_.removeListener (this); }

    /** 보일 것: velocityType, 0..127 (CC 번호), pitchBendType, pressureType. */
    void setType (int type)
    {
        type_ = type;
        refreshChip();
        repaint();
    }
    int type() const { return type_; }

    static juce::String nameOf (int type, bool shortName)
    {
        const auto u = [] (const char* t) { return juce::String::fromUTF8 (t); };
        switch (type)
        {
            case velocityType:  return u ("세기");
            case pitchBendType: return shortName ? u ("벤드") : u ("피치 벤드");
            case pressureType:  return shortName ? u ("압력") : u ("압력 (애프터터치)");
            case 1:   return shortName ? u ("모듈") : u ("모듈레이션 (CC1)");
            case 7:   return shortName ? u ("볼륨") : u ("볼륨 (CC7)");
            case 10:  return shortName ? u ("팬") : u ("팬 (CC10)");
            case 11:  return shortName ? u ("표현") : u ("익스프레션 (CC11)");
            case 64:  return shortName ? u ("서스") : u ("서스테인 페달 (CC64)");
            case 74:  return shortName ? u ("컷오프") : u ("필터 컷오프 (CC74)");
            default:  return "CC" + juce::String (type);
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto w = (float) getWidth(), h = (float) getHeight();
        const auto left = PianoRoll::keyWidth;
        g.fillAll (theme::background.darker (0.12f));

        // 왼쪽 칸 (피아노 롤의 건반 자리)
        g.setColour (theme::surface);
        g.fillRect (0.0f, 0.0f, left - 1.0f, h);

        auto* l = list();
        const auto area = laneArea();
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (juce::Rectangle<float> (left, 0.0f, w - left, h).toNearestInt());

            // 격자: 마디는 진하게, 박은 옅게
            const auto ppb = roll_.pixelsPerBeat();
            const auto clipStart = contentStartBeat();
            const auto firstBeat = roll_.scrollBeats();
            const auto lastBeat = firstBeat + (w - left) / juce::jmax (1.0, ppb);
            session_.barMap().forEachLine (clipStart + firstBeat, clipStart + lastBeat, ppb >= 14.0, [&] (double absolute, bool onBar, int)
            {
                g.setColour (onBar ? theme::lineStrong : theme::lineMid);
                g.fillRect (beatToX (absolute - clipStart), 0.0f, 1.0f, h);
            });

            // 가운데 선 (피치 벤드·팬은 가운데가 0)
            if (isCentred())
            {
                g.setColour (theme::lineStrong);
                g.fillRect (left, yFor (0.5f), w - left, 1.0f);
            }

            // 리전 바깥은 어둡게
            if (const auto startX = beatToX (roll_.clipFromBeats()); startX > left)
            {
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRect (left, 0.0f, startX - left, h);
            }
            const auto endX = beatToX (roll_.clipEndBeats());
            if (endX < w)
            {
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRect (juce::jmax (left, endX), 0.0f, w - endX, h);
            }

            if (l != nullptr)
            {
                if (type_ == velocityType)
                    paintVelocities (g, *l);
                else
                    paintController (g, *l, area);
            }

            g.setColour (theme::playhead);
            g.fillRect (beatToX (roll_.playheadInClip()) - 0.5f, 0.0f, 1.0f, h);

            // 끄는 동안 값 표시
            if (dragging_ && readout_.isNotEmpty())
            {
                const auto label = juce::Rectangle<float> (juce::jlimit (left + 2.0f, w - 50.0f, lastPos_.x + 12.0f),
                                                           juce::jlimit (2.0f, h - 20.0f, lastPos_.y - 24.0f), 46.0f, 18.0f);
                theme::drawCard (g, label, theme::raised, 5.0f);
                g.setColour (theme::text);
                g.setFont (theme::small (11.0f, true));
                g.drawText (readout_, label, juce::Justification::centred);
            }
        }

        g.setColour (theme::separator);
        g.fillRect (0.0f, 0.0f, w, 1.0f);
        g.fillRect (left - 1.0f, 0.0f, 1.0f, h);
    }

    void resized() override
    {
        chip_.setBounds (juce::Rectangle<int> (0, 0, (int) PianoRoll::keyWidth - 1, getHeight()).reduced (4, juce::jmax (4, (getHeight() - 34) / 2)));
    }

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { pointer_.mouseWheelMove (e, w); }
    void mouseMagnify (const juce::MouseEvent& e, float s) override { pointer_.mouseMagnify (e, s); }

    // ---- 테스트용 ----
    PointerInput& pointer() { return pointer_; }
    juce::TextButton& typeChip() { return chip_; }
    /** 그 박·값(0..1)의 화면 자리. */
    juce::Point<float> pointFor (double beat, float value01) const { return { beatToX (beat), yFor (value01) }; }
    /** 지금 종류의 이벤트 수 (세기면 노트 수). */
    int eventCount() const
    {
        auto* l = list();
        if (l == nullptr)
            return 0;
        if (type_ == velocityType)
            return l->getNotes().size();
        int n = 0;
        for (auto* e : l->getControllerEvents())
            n += e->getType() == type_ ? 1 : 0;
        return n;
    }
    /** 그 박에서의 값 0..1 (그 앞의 마지막 이벤트 값, 없으면 -1). */
    float valueAt (double beat) const
    {
        auto* l = list();
        float v = -1.0f;
        if (l != nullptr)
            for (auto* e : l->getControllerEvents())
                if (e->getType() == type_ && e->getBeatPosition().inBeats() <= beat + 1.0e-6)
                    v = toNormal (e->getControllerValue());
        return v;
    }
    /** 한 칸의 길이 (박): 확대할수록 촘촘해진다. */
    double cellBeats() const
    {
        for (const auto step : { 1.0 / 32.0, 1.0 / 16.0, 0.125, 0.25, 0.5, 1.0 })
            if (step * roll_.pixelsPerBeat() >= 10.0)
                return step;
        return 1.0;
    }

private:
    te::MidiList* list() const
    {
        auto* clip = session_.selectedClip();
        return clip != nullptr ? &clip->getSequence() : nullptr;
    }
    double contentStartBeat() const
    {
        auto* clip = session_.selectedClip();
        return clip == nullptr ? 0.0 : clip->getClipSlot() != nullptr ? session_.clipStartBeat (*clip) : session_.clipContentStart (*clip);
    }

    float beatToX (double beat) const { return PianoRoll::keyWidth + (float) ((beat - roll_.scrollBeats()) * roll_.pixelsPerBeat()); }
    double xToBeat (float x) const { return roll_.scrollBeats() + (x - PianoRoll::keyWidth) / roll_.pixelsPerBeat(); }
    juce::Rectangle<float> laneArea() const
    {
        return juce::Rectangle<float> (PianoRoll::keyWidth, 0.0f, (float) getWidth() - PianoRoll::keyWidth, (float) getHeight()).reduced (0.0f, 7.0f);
    }
    float yFor (float value01) const
    {
        const auto a = laneArea();
        return a.getBottom() - a.getHeight() * juce::jlimit (0.0f, 1.0f, value01);
    }
    float valueForY (float y) const
    {
        const auto a = laneArea();
        return juce::jlimit (0.0f, 1.0f, (a.getBottom() - y) / juce::jmax (1.0f, a.getHeight()));
    }

    bool isCentred() const { return type_ == pitchBendType || type_ == 10; }
    bool isSwitch() const { return type_ == 64; }

    /** 저장 값 ↔ 0..1. CC·압력은 7비트 값을 왼쪽으로 7칸 밀어 저장한다 (Tracktion 방식), 피치 벤드는 0..16383. */
    float toNormal (int stored) const
    {
        return type_ == pitchBendType ? (float) stored / 16383.0f : (float) (stored >> 7) / 127.0f;
    }
    int toStored (float value01) const
    {
        value01 = juce::jlimit (0.0f, 1.0f, value01);
        if (isSwitch())
            return (value01 >= 0.5f ? 127 : 0) << 7;
        // 가운데가 0인 것은 가운데 근처에서 딱 가운데로 붙는다 (원위치로 돌리기 쉽게)
        if (isCentred() && std::abs (value01 - 0.5f) < 0.035f)
            return type_ == pitchBendType ? 8192 : (64 << 7);
        if (type_ == pitchBendType)
            return juce::jlimit (0, 16383, juce::roundToInt (value01 * 16383.0f));
        return juce::jlimit (0, 127, juce::roundToInt (value01 * 127.0f)) << 7;
    }
    juce::String textFor (int stored) const
    {
        if (type_ == pitchBendType)
            return juce::String (stored - 8192);
        if (isSwitch())
            return juce::String::fromUTF8 ((stored >> 7) >= 64 ? "켬" : "끔");
        if (type_ == 10)
            return juce::String ((stored >> 7) - 64);
        return juce::String (stored >> 7);
    }

    //==============================================================================
    void paintVelocities (juce::Graphics& g, te::MidiList& l) const
    {
        const auto& chosen = roll_.selectedNotes();
        const auto base = yFor (0.0f);
        for (auto* n : l.getNotes())
        {
            const auto x = beatToX (n->getStartBeat().inBeats());
            if (x < PianoRoll::keyWidth - 8.0f || x > (float) getWidth() + 8.0f)
                continue;
            const auto top = yFor ((float) n->getVelocity() / 127.0f);
            const auto selected = chosen.count (n) > 0;
            const auto faded = ! chosen.empty() && ! selected; // 고른 노트가 있으면 나머지는 옅게 (그 노트들만 바뀐다)
            auto colour = n->isMute() ? theme::textDim : velocityColour (n->getVelocity());
            g.setColour (colour.withAlpha (faded ? 0.35f : 1.0f));
            g.fillRect (x, top, 3.0f, base - top);
            g.fillEllipse (x - 2.5f, top - 4.0f, 8.0f, 8.0f);
            if (selected)
            {
                g.setColour (juce::Colours::white);
                g.drawEllipse (x - 2.5f, top - 4.0f, 8.0f, 8.0f, 1.2f);
            }
        }
    }

    void paintController (juce::Graphics& g, te::MidiList& l, juce::Rectangle<float> area) const
    {
        // 계단: 이벤트 값이 다음 이벤트까지 이어진다
        const auto zero = isCentred() ? yFor (0.5f) : area.getBottom();
        const auto colour = theme::accent;
        const te::MidiControllerEvent* previous = nullptr;
        const auto right = (float) getWidth();
        const auto drawSpan = [&] (const te::MidiControllerEvent& e, float untilX)
        {
            const auto x = beatToX (e.getBeatPosition().inBeats());
            if (untilX < PianoRoll::keyWidth || x > right)
                return;
            const auto y = yFor (toNormal (e.getControllerValue()));
            const auto span = juce::Rectangle<float>::leftTopRightBottom (x, juce::jmin (y, zero), juce::jmax (x + 2.0f, untilX), juce::jmax (y, zero));
            g.setColour (colour.withAlpha (0.32f));
            g.fillRect (span);
            g.setColour (colour);
            g.fillRect (x, y - 1.0f, juce::jmax (2.0f, untilX - x), 2.0f);
            g.fillRect (x, juce::jmin (y, zero), 1.5f, std::abs (zero - y));
        };
        for (auto* e : l.getControllerEvents())
        {
            if (e->getType() != type_)
                continue;
            if (previous != nullptr)
                drawSpan (*previous, beatToX (e->getBeatPosition().inBeats()));
            previous = e;
        }
        if (previous != nullptr)
            drawSpan (*previous, juce::jmin (right, beatToX (roll_.clipEndBeats())));
        else
        {
            g.setColour (theme::textDim);
            g.setFont (theme::small (12.0f));
            g.drawText (juce::String::fromUTF8 ("손가락으로 쓸어서 그려요"), area.reduced (12.0f, 0.0f), juce::Justification::centredLeft, true);
        }
    }

    //==============================================================================
    void beginEdit (const char* name)
    {
        if (! transactionOpen_)
        {
            session_.undoManager().beginNewTransaction (name);
            transactionOpen_ = true;
        }
    }

    /** 그 칸(start..start+cell)의 이 종류 이벤트를 지운다. 지운 수. */
    int clearCell (te::MidiList& l, double cellStart, double cell)
    {
        juce::Array<te::MidiControllerEvent*> doomed;
        for (auto* e : l.getControllerEvents())
        {
            const auto b = e->getBeatPosition().inBeats();
            if (e->getType() == type_ && b >= cellStart - 1.0e-6 && b < cellStart + cell - 1.0e-6)
                doomed.add (e);
        }
        if (! doomed.isEmpty())
            beginEdit ("Erase controller");
        for (auto* e : doomed)
            l.removeControllerEvent (*e, &session_.undoManager());
        return doomed.size();
    }

    void setCell (te::MidiList& l, double cellStart, double cell, float value01)
    {
        if (cellStart < roll_.clipFromBeats() - 1.0e-6 || cellStart >= roll_.clipEndBeats() - 1.0e-6)
            return;
        beginEdit ("Draw controller");
        clearCell (l, cellStart, cell);
        const auto stored = toStored (value01);
        l.addControllerEvent (te::BeatPosition::fromBeats (juce::jmax (0.0, cellStart)), type_, stored, &session_.undoManager());
        readout_ = textFor (stored);
    }

    /** from → to 로 쓸고 지나간 칸마다 값을 넣는다 (사이 값은 직선으로). */
    void drawStroke (juce::Point<float> from, juce::Point<float> to)
    {
        auto* l = list();
        if (l == nullptr)
            return;

        if (type_ == velocityType)
        {
            strokeVelocities (*l, from, to);
            return;
        }

        const auto cell = cellBeats();
        const auto cellOf = [&] (float x) { return std::floor (xToBeat (x) / cell + 1.0e-9); };
        const auto a = cellOf (from.x), b = cellOf (to.x);
        const auto step = b >= a ? 1.0 : -1.0;
        for (auto c = a;; c += step)
        {
            const auto centreX = beatToX ((c + 0.5) * cell);
            const auto t = std::abs (to.x - from.x) > 0.5f ? juce::jlimit (0.0f, 1.0f, (centreX - from.x) / (to.x - from.x)) : 1.0f;
            setCell (*l, c * cell, cell, valueForY (from.y + (to.y - from.y) * t));
            if (juce::approximatelyEqual (c, b))
                break;
        }
    }

    void strokeVelocities (te::MidiList& l, juce::Point<float> from, juce::Point<float> to)
    {
        const auto& chosen = roll_.selectedNotes();
        const auto lo = juce::jmin (from.x, to.x) - 7.0f, hi = juce::jmax (from.x, to.x) + 7.0f;
        for (auto* n : l.getNotes())
        {
            if (! chosen.empty() && chosen.count (n) == 0)
                continue;
            const auto x = beatToX (n->getStartBeat().inBeats());
            if (x < lo || x > hi)
                continue;
            const auto t = std::abs (to.x - from.x) > 0.5f ? juce::jlimit (0.0f, 1.0f, (x - from.x) / (to.x - from.x)) : 1.0f;
            const auto velocity = juce::jlimit (1, 127, juce::roundToInt (valueForY (from.y + (to.y - from.y) * t) * 127.0f));
            if (velocity != n->getVelocity())
            {
                beginEdit ("Velocity");
                n->setVelocity (velocity, &session_.undoManager());
                readout_ = juce::String (velocity);
            }
        }
        roll_.repaint(); // 노트 색이 세기를 따라간다
    }

    //==============================================================================
    void pointerDown (const PointerEvent& ev) override
    {
        if (ev.pos.x < PianoRoll::keyWidth || list() == nullptr)
            return;

        transactionOpen_ = false;
        readout_.clear();
        lastPos_ = ev.pos;
        dragging_ = true;

        // 두 번 톡: 그 칸을 지운다 (세기에는 지울 것이 없다)
        if (ev.clicks >= 2 && type_ != velocityType)
        {
            const auto cell = cellBeats();
            if (clearCell (*list(), std::floor (xToBeat (ev.pos.x) / cell + 1.0e-9) * cell, cell) > 0)
                haptics::tick();
            dragging_ = false;
            repaint();
            return;
        }
        drawStroke (ev.pos, ev.pos);
        repaint();
    }

    void pointerDrag (const PointerEvent& ev) override
    {
        if (! dragging_)
            return;
        drawStroke (lastPos_, ev.pos);
        lastPos_ = ev.pos;
        repaint();
    }

    void pointerUp (const PointerEvent&) override
    {
        dragging_ = false;
        transactionOpen_ = false;
        repaint();
    }

    void pointerCancel() override
    {
        // 두 번째 손가락이 닿았거나 길게 눌렀다: 그리던 것은 되돌린다
        if (dragging_ && transactionOpen_)
            session_.undoManager().undoCurrentTransactionOnly();
        dragging_ = false;
        transactionOpen_ = false;
        roll_.repaint();
        repaint();
    }

    void contextRequested (const PointerEvent& ev) override
    {
        showTypeMenu (localPointToGlobal (ev.pos.toInt()), ev.pos.x >= PianoRoll::keyWidth ? xToBeat (ev.pos.x) : -1.0);
    }

    void panZoom (juce::Point<float> centre, juce::Point<float> delta, float scaleX, float) override
    {
        // 세로로는 움직일 것이 없다. 가로는 피아노 롤과 한 몸
        roll_.panZoomFromLane (centre, delta.x, scaleX);
        repaint();
    }

    //==============================================================================
    void refreshChip() { chip_.setButtonText (nameOf (type_, true)); }

    void showTypeMenu (juce::Point<int> screenPos, double atBeat = -1.0)
    {
        juce::PopupMenu m;
        auto* l = list();
        if (l != nullptr && type_ != velocityType)
        {
            if (atBeat >= 0.0)
                m.addItem (juce::String::fromUTF8 ("이 칸 지우기"), [this, atBeat]
                {
                    if (auto* seq = list())
                    {
                        transactionOpen_ = false;
                        const auto cell = cellBeats();
                        clearCell (*seq, std::floor (atBeat / cell + 1.0e-9) * cell, cell);
                        transactionOpen_ = false;
                        repaint();
                    }
                });
            m.addItem (nameOf (type_, false) + juce::String::fromUTF8 (" 모두 지우기"), eventCount() > 0, false, [this]
            {
                if (auto* seq = list())
                {
                    transactionOpen_ = false;
                    clearCell (*seq, -1.0, 1.0e9);
                    transactionOpen_ = false;
                    repaint();
                }
            });
            m.addSeparator();
        }

        m.addSectionHeader (juce::String::fromUTF8 ("이 줄에 보일 것"));
        juce::Array<int> types { velocityType, 1, 11, 7, 10, 64, 74, pitchBendType, pressureType };
        // 이 리전에 들어 있는 다른 컨트롤러 (가져온 MIDI 등)
        if (l != nullptr)
            for (auto* e : l->getControllerEvents())
                if (juce::isPositiveAndBelow (e->getType(), 128))
                    types.addIfNotAlreadyThere (e->getType());
        for (const auto t : types)
        {
            auto name = nameOf (t, false);
            if (l != nullptr && t != velocityType && l->containsController (t))
                name << juce::String::fromUTF8 ("  •"); // 이미 그려 둔 것이 있다
            m.addItem (name, true, t == type_, [this, t] { setType (t); });
        }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                             .withTargetScreenArea (juce::Rectangle<int> (1, 1).withPosition (screenPos)));
    }

    void selectionChanged() override { repaint(); }
    void editReplaced() override { repaint(); }

    void timerCallback() override
    {
        // 피아노 롤의 보기(이동·확대)가 바뀌면 전체를, 재생 위치만 움직였으면 그 줄만 다시 그린다
        const auto view = roll_.scrollBeats() * 131.0 + roll_.pixelsPerBeat() * 17.0;
        const auto head = roll_.playheadInClip();
        if (! juce::approximatelyEqual (view, lastView_))
        {
            lastView_ = view;
            lastHead_ = head;
            repaint();
        }
        else if (! juce::approximatelyEqual (head, lastHead_))
        {
            const auto strip = [this] (double beat)
            {
                return juce::Rectangle<float> (beatToX (beat) - 4.0f, 0.0f, 8.0f, (float) getHeight()).getSmallestIntegerContainer();
            };
            repaint (strip (lastHead_));
            repaint (strip (head));
            lastHead_ = head;
        }
    }

    Session& session_;
    PianoRoll& roll_;
    PointerInput pointer_ { *this };
    juce::TextButton chip_;
    int type_ = velocityType;
    bool dragging_ = false, transactionOpen_ = false;
    juce::Point<float> lastPos_;
    juce::String readout_;
    double lastView_ = -1.0, lastHead_ = -1.0;
};

} // namespace pd
