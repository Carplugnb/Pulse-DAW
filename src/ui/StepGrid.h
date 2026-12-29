#pragma once

#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/drums/DrumNames.h"
#include "Theme.h"
#include "Haptics.h"
#include "Components.h"

namespace pd
{

/** 스텝 시퀀서: 고른 MIDI 리전을 16분음표 칸으로 보여 주고, 칸을 톡해서 켜고 끈다.
    줄은 음 16개 (드럼 킷이면 킥·스네어… 이름), 한 쪽에 한 마디(16칸) 또는 두 마디(32칸).
    따로 패턴 형식을 두지 않고 리전의 MIDI 노트를 그대로 고치므로, 피아노 롤과 오가며 쓸 수 있다.
      - 칸 톡: 켜기/끄기 (켤 때 그 소리가 난다)
      - 끌기: 처음 건드린 칸과 같은 상태로 죽 칠하기/지우기
      - 켜진 칸을 길게: 세기 바꾸기 (보통 → 세게 → 약하게) */
class StepGrid : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    static constexpr int rows = 16;
    static constexpr double stepBeats = 0.25;

    explicit StepGrid (Session& s) : session_ (s)
    {
        setOpaque (true);
        setWantsKeyboardFocus (false);
        for (auto* b : { &prev_, &next_, &down_, &up_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }
        prev_.onClick = [this] { setPage (page_ - 1); };
        next_.onClick = [this] { setPage (page_ + 1); };
        // 드럼은 보이는 줄 수만큼, 다른 악기는 옥타브씩 넘긴다
        down_.onClick = [this] { setBasePitch (base_ - (isDrums() ? visibleRows() : 12)); };
        up_.onClick = [this] { setBasePitch (base_ + (isDrums() ? visibleRows() : 12)); };
        // 편집 모드: 켜기 · 세기 · 길이 · 확률 · 반복 · 타이 (값 모드에서는 켜진 칸을 위아래로 끌어 값을 바꾼다)
        addAndMakeVisible (modes_);
        modes_.onChange = [this] (int i) { haptics::tick(); mode_ = (EditMode) i; reroll_.setVisible (mode_ == EditMode::chance); resized(); repaint(); };
        addAndMakeVisible (random_);
        random_.setWantsKeyboardFocus (false);
        random_.setTooltip (juce::String::fromUTF8 ("보이는 줄 · 쪽에 무작위 패턴 (드럼은 박에 맞게)"));
        random_.onClick = [this] { haptics::click(); randomize(); };
        addChildComponent (reroll_);
        reroll_.setWantsKeyboardFocus (false);
        reroll_.setTooltip (juce::String::fromUTF8 ("확률을 다시 굴려 다른 연주로"));
        reroll_.onClick = [this] { haptics::click(); reroll(); };
        session_.addListener (this);
        startTimerHz (20);
        selectionChanged();
    }

    enum class EditMode { onOff, velocity, gate, chance, repeat, tie };
    void setMode (EditMode m) { modes_.setSelected ((int) m, juce::sendNotificationSync); }
    EditMode mode() const { return mode_; }

    /** 그 칸 노트의 값 (모드마다): 세기 1..127, 길이 0..1(한 칸 대비), 확률 0..100, 반복 1..8. 노트가 없으면 -1. */
    float valueAt (int row, int step, EditMode m) const
    {
        auto* n = noteAt (row, step);
        if (n == nullptr)
            return -1.0f;
        switch (m)
        {
            case EditMode::velocity: return (float) n->getVelocity();
            case EditMode::gate:     return (float) (n->getLengthBeats().inBeats() / stepBeats);
            case EditMode::chance:   return (float) (int) n->state.getProperty (Session::idStepChance, 100);
            case EditMode::repeat:   return (float) (int) n->state.getProperty (Session::idStepRepeat, 1);
            case EditMode::tie:      return (float) (n->getLengthBeats().inBeats() / stepBeats);
            case EditMode::onOff:    break;
        }
        return 1.0f;
    }

    /** 값을 정한다 (0..1 로 준다: 세기 1..127, 길이 0.1..1, 확률 0..100, 반복 1..8). */
    void setValue (int row, int step, EditMode m, float v01)
    {
        auto* n = noteAt (row, step);
        if (n == nullptr)
            return;
        v01 = juce::jlimit (0.0f, 1.0f, v01);
        beginEdit();
        auto* um = &session_.undoManager();
        switch (m)
        {
            case EditMode::velocity: n->setVelocity (juce::jlimit (1, 127, juce::roundToInt (1.0f + v01 * 126.0f)), um); break;
            case EditMode::gate:     n->setStartAndLength (n->getStartBeat(), te::BeatDuration::fromBeats (stepBeats * (0.1 + 0.9 * v01)), um); break;
            case EditMode::chance:   n->state.setProperty (Session::idStepChance, juce::roundToInt (v01 * 100.0f), um); session_.edit().restartPlayback(); break;
            case EditMode::repeat:   n->state.setProperty (Session::idStepRepeat, juce::jlimit (1, 8, 1 + juce::roundToInt (v01 * 7.0f)), um); session_.edit().restartPlayback(); break;
            case EditMode::tie:
            case EditMode::onOff:    break;
        }
        repaint (cellBounds (row, step).getSmallestIntegerContainer());
    }

    /** 타이: 짧으면 다음 칸까지 잇고 (다음 칸의 같은 음은 지운다), 이어져 있으면 한 칸으로 */
    void toggleTie (int row, int step)
    {
        auto* n = noteAt (row, step);
        if (n == nullptr)
            return;
        beginEdit();
        auto* um = &session_.undoManager();
        if (n->getLengthBeats().inBeats() < stepBeats * 1.5)
        {
            if (auto* next = noteAt (row, step + 1))
                clip()->getSequence().removeNote (*next, um);
            n->setStartAndLength (n->getStartBeat(), te::BeatDuration::fromBeats (stepBeats * 2.0), um);
        }
        else
            n->setStartAndLength (n->getStartBeat(), te::BeatDuration::fromBeats (stepBeats), um);
        haptics::tick();
        repaint();
    }

    /** 보이는 줄 · 쪽을 무작위로 (드럼이면 킥은 박, 스네어는 2 · 4 박 근처, 하이햇은 8분) */
    void randomize()
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        juce::Random r;
        beginEdit();
        const auto per = stepsPerPage();
        for (int row = 0; row < visibleRows(); ++row)
            for (int local = 0; local < per; ++local)
            {
                const auto step = page_ * per + local;
                if (step >= totalSteps())
                    continue;
                float p = 0.2f;
                if (isDrums())
                {
                    const auto pitch = base_ + row;
                    if (pitch == 36) p = local % 4 == 0 ? 0.85f : 0.12f;
                    else if (pitch == 38 || pitch == 39) p = local % 8 == 4 ? 0.9f : 0.06f;
                    else if (pitch == 42) p = local % 2 == 0 ? 0.8f : 0.25f;
                    else p = 0.05f;
                }
                const auto on = r.nextFloat() < p;
                setStep (row, step, false);
                if (on)
                    setStep (row, step, true, 70 + r.nextInt (55));
            }
        repaint();
    }

    /** 확률을 다시 굴린다 (같은 칸, 다른 연주) */
    void reroll()
    {
        if (auto* c = clip())
        {
            session_.undoManager().beginNewTransaction ("Step reroll");
            c->state.setProperty (Session::idStepSeed, (int) c->state.getProperty (Session::idStepSeed, 0) + 1, &session_.undoManager());
            session_.edit().restartPlayback();
        }
    }

    ~StepGrid() override { session_.removeListener (this); }

    //==========================================================================
    te::MidiClip* clip() const { return session_.selectedClip(); }
    int basePitch() const { return base_; }
    int page() const { return page_; }
    int editCount() const { return editCount_; }

    void setBasePitch (int p)
    {
        base_ = juce::jlimit (0, 127 - rows + 1, p);
        repaint();
    }

    /** 첫 칸의 자리 (리전 안의 박). 보통 0, 앞을 잘라 낸 리전은 그만큼 뒤. */
    double firstBeat() const
    {
        auto* c = clip();
        return c != nullptr && c->getClipSlot() == nullptr ? juce::jmax (0.0, session_.clipStartBeat (*c) - session_.clipContentStart (*c)) : 0.0;
    }

    int totalSteps() const
    {
        auto* c = clip();
        return c != nullptr ? juce::jmax (1, (int) std::ceil (session_.clipLengthBeats (*c) / stepBeats - 1.0e-6)) : 16;
    }
    /** 한 번에 보이는 줄 수: 손가락이 들어갈 높이(28)를 지키고, 나머지 음은 왼쪽 위 -/+ 로 넘긴다. */
    int visibleRows() const { return juce::jlimit (4, rows, gridArea().getHeight() / 28); }
    /** 한 쪽의 칸 수: 한 칸이 손가락으로 고르기 좋은 폭(26) 밑으로 내려가지 않게. 세워 든 휴대폰은 두 박씩 */
    int stepsPerPage() const
    {
        const auto w = gridArea().getWidth();
        return w >= 32 * 26 ? 32 : w >= 16 * 26 ? 16 : 8;
    }
    int numPages() const { return juce::jmax (1, (totalSteps() + stepsPerPage() - 1) / stepsPerPage()); }
    void setPage (int p)
    {
        page_ = juce::jlimit (0, numPages() - 1, p);
        firstShown_ = page_ * stepsPerPage();
        followPlayhead_ = false; // 직접 넘겼으면 재생을 따라가지 않는다
        resized();
        repaint();
    }

    /** 칸의 자리. row 0 이 맨 아래(가장 낮은 음), step 은 리전 처음부터 센 번호. 이 쪽에 없으면 빈 네모. */
    juce::Rectangle<float> cellBounds (int row, int step) const
    {
        const auto per = stepsPerPage();
        const auto local = step - page_ * per;
        if (! juce::isPositiveAndBelow (local, per) || ! juce::isPositiveAndBelow (row, visibleRows()))
            return {};
        const auto grid = gridArea().toFloat();
        const auto cw = grid.getWidth() / (float) per, ch = grid.getHeight() / (float) visibleRows();
        return { grid.getX() + (float) local * cw, grid.getBottom() - (float) (row + 1) * ch, cw, ch };
    }

    /** 그 칸에서 시작하는 노트 (없으면 nullptr). */
    te::MidiNote* noteAt (int row, int step) const
    {
        auto* c = clip();
        if (c == nullptr)
            return nullptr;
        const auto pitch = base_ + row;
        const auto first = firstBeat();
        const auto from = first + step * stepBeats - 1.0e-4, to = first + (step + 1) * stepBeats - 1.0e-4;
        for (auto* n : c->getSequence().getNotes())
            if (n->getNoteNumber() == pitch && n->getStartBeat().inBeats() >= from && n->getStartBeat().inBeats() < to)
                return n;
        return nullptr;
    }

    bool isOn (int row, int step) const { return noteAt (row, step) != nullptr; }

    /** 칸을 켜거나 끈다. */
    void setStep (int row, int step, bool on, int velocity = 100)
    {
        auto* c = clip();
        if (c == nullptr || ! juce::isPositiveAndBelow (row, rows) || ! juce::isPositiveAndBelow (step, totalSteps()))
            return;
        auto* existing = noteAt (row, step);
        if (on == (existing != nullptr))
            return;

        beginEdit();
        auto& seq = c->getSequence();
        if (on)
            seq.addNote (base_ + row, te::BeatPosition::fromBeats (firstBeat() + step * stepBeats), te::BeatDuration::fromBeats (stepBeats),
                         juce::jlimit (1, 127, velocity), 0, &session_.undoManager());
        else
            seq.removeNote (*existing, &session_.undoManager());
        repaint (cellBounds (row, step).getSmallestIntegerContainer());
    }

    /** 켜진 칸의 세기를 다음 단계로: 보통(100) → 세게(127) → 약하게(60) → 보통 */
    void cycleVelocity (int row, int step)
    {
        if (auto* n = noteAt (row, step))
        {
            beginEdit();
            const auto v = n->getVelocity();
            n->setVelocity (v >= 120 ? 60 : v >= 90 ? 127 : 100, &session_.undoManager());
            haptics::tick();
            repaint (cellBounds (row, step).getSmallestIntegerContainer());
        }
    }

    juce::String rowName (int row) const
    {
        if (isDrums())
            if (const auto name = drums::noteName (base_ + row); name.isNotEmpty())
                return name;
        return juce::MidiMessage::getMidiNoteName (base_ + row, true, true, 3);
    }

    bool isDrums() const
    {
        auto* c = clip();
        auto* track = c != nullptr ? dynamic_cast<te::AudioTrack*> (c->getTrack()) : session_.selectedTrack();
        auto* inst = track != nullptr ? session_.instrumentOf (*track) : nullptr;
        return inst != nullptr && builtInIdOf (*inst) == "drums";
    }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        auto* c = clip();
        if (c == nullptr)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (14.0f));
            g.drawFittedText (juce::String::fromUTF8 ("MIDI 리전을 고르면 여기서 칸을 눌러 비트를 찍을 수 있어요.\n트랙의 빈 곳을 두 번 누르면 새 리전이 생겨요."),
                              getLocalBounds().reduced (20), juce::Justification::centred, 3);
            return;
        }

        const auto per = stepsPerPage();
        const auto total = totalSteps();
        const auto grid = gridArea().toFloat();
        const auto shown = visibleRows();
        const auto ch = grid.getHeight() / (float) shown;
        auto* track = dynamic_cast<te::AudioTrack*> (c->getTrack());
        const auto colour = track != nullptr && ! track->getColour().isTransparent() ? track->getColour() : theme::accent;

        // 줄 이름
        g.setFont (theme::small (juce::jlimit (10.0f, 13.0f, ch * 0.55f), true));
        for (int r = 0; r < shown; ++r)
        {
            const auto y = grid.getBottom() - (float) (r + 1) * ch;
            g.setColour (r % 2 == 0 ? theme::surface : theme::surface.brighter (0.03f));
            g.fillRect (0.0f, y, grid.getX() - 2.0f, ch - 1.0f);
            g.setColour (theme::text);
            g.drawText (rowName (r), juce::Rectangle<float> (8.0f, y, grid.getX() - 14.0f, ch - 1.0f), juce::Justification::centredLeft, true);
        }

        // 칸
        const auto playStep = playheadStep();
        for (int local = 0; local < per; ++local)
        {
            const auto step = page_ * per + local;
            const auto beyond = step >= total;
            const auto beatStart = local % 4 == 0;
            for (int r = 0; r < shown; ++r)
            {
                const auto cell = cellBounds (r, step).reduced (1.5f);
                if (beyond)
                {
                    g.setColour (theme::surface.withAlpha (0.35f));
                    g.fillRoundedRectangle (cell, 4.0f);
                    continue;
                }
                if (auto* n = noteAt (r, step))
                {
                    // 세기를 밝기로 (세게 = 밝게)
                    const auto v = (float) n->getVelocity() / 127.0f;
                    const auto tied = n->getLengthBeats().inBeats() > stepBeats * 1.5;
                    const auto drawCell = cell;
                    juce::ignoreUnused (tied);
                    if (mode_ != EditMode::onOff && mode_ != EditMode::tie)
                    {
                        // 값 모드: 칸 아래부터 값만큼 채운 막대
                        const auto value = valueAt (r, step, mode_);
                        const auto frac = mode_ == EditMode::velocity ? value / 127.0f
                                        : mode_ == EditMode::gate ? juce::jmin (1.0f, value)
                                        : mode_ == EditMode::chance ? value / 100.0f : (value - 1.0f) / 7.0f;
                        g.setColour (colour.withAlpha (0.25f));
                        g.fillRoundedRectangle (cell, 4.0f);
                        g.setColour (colour);
                        g.fillRoundedRectangle (cell.withTop (cell.getBottom() - juce::jmax (3.0f, cell.getHeight() * frac)), 4.0f);
                        if (cell.getHeight() >= 20.0f && (mode_ == EditMode::repeat || mode_ == EditMode::chance))
                        {
                            g.setColour (theme::text);
                            g.setFont (theme::small (10.0f, true));
                            g.drawText (mode_ == EditMode::repeat ? "x" + juce::String ((int) value) : juce::String ((int) value), cell, juce::Justification::centred);
                        }
                        continue;
                    }
                    g.setColour (colour.withMultipliedBrightness (0.55f + 0.6f * v));
                    g.fillRoundedRectangle (drawCell, 4.0f);
                    // 확률 · 반복이 붙은 칸은 작은 표시
                    if ((int) n->state.getProperty (Session::idStepChance, 100) < 100 || (int) n->state.getProperty (Session::idStepRepeat, 1) > 1)
                    {
                        g.setColour (juce::Colours::white.withAlpha (0.8f));
                        g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ cell.getRight() - 6.0f, cell.getBottom() - 6.0f }));
                    }
                    if (n->getVelocity() >= 120)
                    {
                        g.setColour (juce::Colours::white.withAlpha (0.85f));
                        g.fillRoundedRectangle (cell.withHeight (3.0f).reduced (4.0f, 0.0f).translated (0.0f, 3.0f), 1.5f);
                    }
                }
                else if (auto* prev = step > 0 ? noteAt (r, step - 1) : nullptr; prev != nullptr && prev->getLengthBeats().inBeats() > stepBeats * 1.5)
                {
                    // 앞 칸에서 이어진 타이
                    g.setColour (colour.withMultipliedBrightness (0.45f));
                    g.fillRoundedRectangle (cell.withTrimmedLeft (-4.0f), 4.0f);
                }
                else
                {
                    // 박의 첫 칸(4칸마다)은 조금 밝게 해서 박을 세기 쉽게
                    g.setColour (beatStart ? theme::surfaceHigh : theme::surface);
                    g.fillRoundedRectangle (cell, 4.0f);
                }
            }
            if (step == playStep && ! beyond)
            {
                g.setColour (theme::playhead.withAlpha (0.22f));
                g.fillRect (grid.getX() + (float) local * grid.getWidth() / (float) per, grid.getY(), grid.getWidth() / (float) per, grid.getHeight());
            }
        }

        // 위 줄: 마디.박
        g.setColour (theme::textDim);
        g.setFont (theme::small (11.0f));
        // 리전 안에서 세는 마디.박 (리전이 놓인 자리의 박자로)
        auto* region = clip();
        const auto perBar = juce::jmax (1, juce::roundToInt (session_.beatsPerBarAt (region != nullptr ? session_.clipStartBeat (*region) : 0.0) / stepBeats));
        for (int local = 0; local < per; local += 4)
        {
            const auto step = page_ * per + local;
            if (step >= total)
                break;
            const auto label = juce::String (step / perBar + 1) + "." + juce::String ((step % perBar) / 4 + 1);
            const auto x = grid.getX() + (float) local * grid.getWidth() / (float) per + 3.0f;
            if (numPages() > 1 && x + 22.0f > (float) prev_.getX())
                break; // 쪽 넘기기 단추 밑이다
            g.drawText (label, juce::Rectangle<float> (x, (float) toolsH(), 60.0f, grid.getY() - (float) toolsH()), juce::Justification::centredLeft);
        }
        if (numPages() > 1)
            g.drawText (juce::String (page_ + 1) + " / " + juce::String (numPages()), pageLabel_, juce::Justification::centred);
    }

    void resized() override
    {
        const auto showTools = toolsH() > 0;
        modes_.setVisible (showTools);
        random_.setVisible (showTools);
        if (! showTools && mode_ != EditMode::onOff)
            modes_.setSelected (0, juce::sendNotificationSync);
        reroll_.setVisible (showTools && mode_ == EditMode::chance);
        auto tools = getLocalBounds().removeFromTop (toolsH()).reduced (4, 3);
        random_.setBounds (tools.removeFromRight (64));
        tools.removeFromRight (6);
        if (reroll_.isVisible())
        {
            reroll_.setBounds (tools.removeFromRight (92));
            tools.removeFromRight (6);
        }
        modes_.setBounds (tools.removeFromLeft (juce::jmin (tools.getWidth(), 420)));
        auto corner = getLocalBounds().withTrimmedTop (toolsH()).removeFromTop (headerHeight()).removeFromLeft (labelWidth());
        // 왼쪽 위: 음역 올리고 내리기
        down_.setBounds (corner.removeFromLeft (corner.getWidth() / 2).reduced (2));
        up_.setBounds (corner.reduced (2));

        // 쪽 넘기기: 오른쪽 위 (여러 쪽일 때만)
        const auto many = numPages() > 1;
        prev_.setVisible (many);
        next_.setVisible (many);
        auto top = getLocalBounds().withTrimmedTop (toolsH()).removeFromTop (headerHeight());
        next_.setBounds (top.removeFromRight (40).reduced (2));
        pageLabel_ = top.removeFromRight (getWidth() < 420 ? 40 : 52);
        prev_.setBounds (top.removeFromRight (40).reduced (2));
        page_ = juce::jlimit (0, numPages() - 1, firstShown_ / stepsPerPage()); // 돌려서 한 쪽의 칸 수가 바뀌어도 보던 박이 그대로 보이게
    }

    void mouseDown (const juce::MouseEvent& e) override { pressAt (e.position); }
    void mouseDrag (const juce::MouseEvent& e) override { dragTo (e.position); }
    void mouseUp (const juce::MouseEvent&) override { release(); }

    /** 누르기·끌기·떼기 (시험에서도 직접 부른다) */
    void pressAt (juce::Point<float> pos)
    {
        const auto cell = cellAt (pos);
        touchedWhilePlaying_ = session_.isPlaying(); // 치는 동안 쪽이 넘어가면 엉뚱한 칸을 찍는다
        painting_ = false;
        pendingOff_ = false;
        longPressed_ = false;
        valueDrag_ = false;
        heldCell_ = cell;
        if (cell.first < 0)
            return;
        if (mode_ == EditMode::tie)
        {
            if (isOn (cell.first, cell.second))
                toggleTie (cell.first, cell.second);
            else
                setStep (cell.first, cell.second, true);
            return;
        }
        if (mode_ != EditMode::onOff)
        {
            // 값 모드: 꺼진 칸은 켜고, 켜진 칸은 위아래로 끌어 값을 바꾼다
            if (! isOn (cell.first, cell.second))
                setStep (cell.first, cell.second, true);
            valueDrag_ = true;
            dragStartY_ = pos.y;
            const auto v = valueAt (cell.first, cell.second, mode_);
            dragStartValue_ = mode_ == EditMode::velocity ? (v - 1.0f) / 126.0f
                            : mode_ == EditMode::gate ? (juce::jmin (1.0f, v) - 0.1f) / 0.9f
                            : mode_ == EditMode::chance ? v / 100.0f : (v - 1.0f) / 7.0f;
            return;
        }
        painting_ = true;
        downMs_ = juce::Time::getMillisecondCounterHiRes();
        lastPainted_ = cell;
        paintOn_ = ! isOn (cell.first, cell.second);
        if (paintOn_)
        {
            setStep (cell.first, cell.second, true);
            session_.previewNoteOn (base_ + cell.first, 100);
            previewing_ = base_ + cell.first;
            haptics::tick();
        }
        else
            pendingOff_ = true; // 켜진 칸: 떼면 끄고, 길게 누르면 세기를 바꾸고, 끌면 지우며 간다
    }

    void dragTo (juce::Point<float> pos)
    {
        if (valueDrag_)
        {
            const auto ch = gridArea().toFloat().getHeight() / (float) visibleRows();
            setValue (heldCell_.first, heldCell_.second, mode_, dragStartValue_ + (dragStartY_ - pos.y) / juce::jmax (60.0f, ch * 3.0f));
            return;
        }
        const auto cell = cellAt (pos);
        if (! painting_ || longPressed_ || cell.first < 0 || cell == lastPainted_)
            return;
        if (pendingOff_)
        {
            setStep (heldCell_.first, heldCell_.second, false);
            pendingOff_ = false;
        }
        setStep (cell.first, cell.second, paintOn_);
        lastPainted_ = cell;
    }

    void release()
    {
        valueDrag_ = false;
        if (pendingOff_ && ! longPressed_ && heldCell_.first >= 0)
            setStep (heldCell_.first, heldCell_.second, false);
        painting_ = false;
        pendingOff_ = false;
        heldCell_ = { -1, -1 };
        stopPreview();
        transactionOpen_ = false;
    }

    /** 시험용: 켜진 칸을 길게 누른 것처럼 */
    void longPress (int row, int step) { cycleVelocity (row, step); }

private:
    /** 음역 · 쪽 단추가 있는 줄: 자리가 있으면 손가락 크기로, 낮은 화면에서는 칸에 양보한다 */
    int headerHeight() const { return getHeight() >= 380 ? 40 : getHeight() >= 300 ? 32 : 28; }
    /** 모드 줄: 낮은 화면(폰 가로 · 커버 화면)에서는 칸 높이를 지키려고 접는다 (켜기 모드만) */
    int toolsH() const { return getHeight() < 300 ? 0 : 40; }
    int labelWidth() const { return getWidth() < 700 ? 72 : 84; }
    juce::Rectangle<int> gridArea() const { return getLocalBounds().withTrimmedTop (toolsH() + headerHeight()).withTrimmedLeft (labelWidth()).reduced (2, 2); }

    std::pair<int, int> cellAt (juce::Point<float> p) const
    {
        const auto grid = gridArea().toFloat();
        if (! grid.contains (p))
            return { -1, -1 };
        const auto per = stepsPerPage();
        const auto local = juce::jlimit (0, per - 1, (int) ((p.x - grid.getX()) / (grid.getWidth() / (float) per)));
        const auto row = juce::jlimit (0, visibleRows() - 1, (int) ((grid.getBottom() - p.y) / (grid.getHeight() / (float) visibleRows())));
        const auto step = page_ * per + local;
        if (step >= totalSteps())
            return { -1, -1 };
        return { row, step };
    }

    int playheadStep() const
    {
        auto* c = clip();
        if (c == nullptr)
            return -1;
        const auto local = session_.positionBeats() - session_.clipStartBeat (*c);
        return local < 0.0 || local >= session_.clipLengthBeats (*c) ? -1 : (int) std::floor (local / stepBeats);
    }

    void beginEdit()
    {
        if (! transactionOpen_)
        {
            session_.undoManager().beginNewTransaction ("Step edit");
            transactionOpen_ = true;
            ++editCount_;
        }
    }

    void stopPreview()
    {
        if (previewing_ >= 0)
            session_.previewNoteOff (previewing_);
        previewing_ = -1;
    }

    void selectionChanged() override
    {
        auto* c = clip();
        const auto id = c != nullptr ? c->itemID : te::EditItemID();
        if (id != shownClip_)
        {
            shownClip_ = id;
            page_ = firstShown_ = 0;
            followPlayhead_ = true;
            // 드럼 킷은 C1(킥)부터, 다른 악기는 리전의 가장 낮은 음이 있는 옥타브부터
            if (isDrums())
                base_ = 36;
            else if (c != nullptr && ! c->getSequence().getNotes().isEmpty())
            {
                int lo = 127;
                for (auto* n : c->getSequence().getNotes())
                    lo = juce::jmin (lo, n->getNoteNumber());
                base_ = juce::jlimit (0, 112, lo - lo % 12);
            }
            else
                base_ = 48;
            resized();
        }
        repaint();
    }

    void editReplaced() override { shownClip_ = {}; selectionChanged(); }

    void timerCallback() override
    {
        if (! isShowing())
            return;

        // 켜진 칸을 길게 누르고 있으면 세기를 바꾼다 (움직이지 않았을 때만)
        if (painting_ && pendingOff_ && ! longPressed_ && heldCell_.first >= 0
            && juce::Time::getMillisecondCounterHiRes() - downMs_ > 450.0)
        {
            longPressed_ = true;
            cycleVelocity (heldCell_.first, heldCell_.second);
        }

        if (! session_.isPlaying())
            touchedWhilePlaying_ = false;
        const auto step = playheadStep();
        if (step != lastPlayStep_)
        {
            lastPlayStep_ = step;
            // 재생 중에는 재생 위치가 있는 쪽을 따라간다 (칸을 만지기 전까지. 세워 든 휴대폰은 쪽마다 1초쯤이라 더 그렇다)
            if (followPlayhead_ && ! touchedWhilePlaying_ && session_.isPlaying() && step >= 0 && step / stepsPerPage() != page_)
            {
                page_ = juce::jlimit (0, numPages() - 1, step / stepsPerPage());
                firstShown_ = page_ * stepsPerPage();
                resized();
            }
            repaint();
        }
        // 다른 곳(피아노 롤·되돌리기)에서 노트가 바뀌었으면 다시 그린다
        if (auto* c = clip())
        {
            const auto count = c->getSequence().getNumNotes();
            if (count != lastNoteCount_)
            {
                lastNoteCount_ = count;
                repaint();
            }
        }
    }

    Session& session_;
    juce::TextButton prev_ { "<" }, next_ { ">" }, down_ { "-" }, up_ { "+" };
    juce::Rectangle<int> pageLabel_;
    te::EditItemID shownClip_;
    int firstShown_ = 0; // 이 쪽의 첫 칸
    bool touchedWhilePlaying_ = false;
    int base_ = 36, page_ = 0, editCount_ = 0, previewing_ = -1, lastPlayStep_ = -2, lastNoteCount_ = -1;
    bool painting_ = false, paintOn_ = true, transactionOpen_ = false, followPlayhead_ = true, longPressed_ = false, pendingOff_ = false;
    std::pair<int, int> lastPainted_ { -1, -1 }, heldCell_ { -1, -1 };
    double downMs_ = 0.0;
    EditMode mode_ = EditMode::onOff;
    ui::Segmented modes_ { juce::StringArray { juce::String::fromUTF8 ("켜기"), juce::String::fromUTF8 ("세기"), juce::String::fromUTF8 ("길이"),
                                               juce::String::fromUTF8 ("확률"), juce::String::fromUTF8 ("반복"), juce::String::fromUTF8 ("타이") } };
    juce::TextButton random_ { juce::String::fromUTF8 ("랜덤") }, reroll_ { juce::String::fromUTF8 ("다시 굴리기") };
    bool valueDrag_ = false;
    float dragStartY_ = 0.0f, dragStartValue_ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepGrid)
};

} // namespace pd
