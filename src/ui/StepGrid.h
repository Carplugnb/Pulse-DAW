#pragma once

#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "Theme.h"
#include "Haptics.h"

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
        session_.addListener (this);
        startTimerHz (20);
        selectionChanged();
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

    int totalSteps() const
    {
        auto* c = clip();
        return c != nullptr ? juce::jmax (1, (int) std::ceil (session_.clipLengthBeats (*c) / stepBeats - 1.0e-6)) : 16;
    }
    /** 한 번에 보이는 줄 수: 손가락이 들어갈 높이(28)를 지키고, 나머지 음은 왼쪽 위 -/+ 로 넘긴다. */
    int visibleRows() const { return juce::jlimit (4, rows, gridArea().getHeight() / 28); }
    int stepsPerPage() const { return gridArea().getWidth() >= 32 * 26 ? 32 : 16; }
    int numPages() const { return juce::jmax (1, (totalSteps() + stepsPerPage() - 1) / stepsPerPage()); }
    void setPage (int p)
    {
        page_ = juce::jlimit (0, numPages() - 1, p);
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
        const auto from = step * stepBeats - 1.0e-4, to = (step + 1) * stepBeats - 1.0e-4;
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
            seq.addNote (base_ + row, te::BeatPosition::fromBeats (step * stepBeats), te::BeatDuration::fromBeats (stepBeats),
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
        static const char* gm[] = { "Kick", "Rim", "Snare", "Clap", "Snare 2", "Tom L", "HH", "Tom L2",
                                    "HH Pedal", "Tom M", "HH Open", "Tom M2", "Tom H", "Crash", "Tom H2", "Ride" };
        if (const auto pitch = base_ + row; isDrums() && pitch >= 36 && pitch < 52)
            return gm[pitch - 36];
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
                    g.setColour (colour.withMultipliedBrightness (0.55f + 0.6f * v));
                    g.fillRoundedRectangle (cell, 4.0f);
                    if (n->getVelocity() >= 120)
                    {
                        g.setColour (juce::Colours::white.withAlpha (0.85f));
                        g.fillRoundedRectangle (cell.withHeight (3.0f).reduced (4.0f, 0.0f).translated (0.0f, 3.0f), 1.5f);
                    }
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
            g.drawText (label, juce::Rectangle<float> (grid.getX() + (float) local * grid.getWidth() / (float) per + 3.0f, 0.0f, 60.0f, grid.getY()),
                        juce::Justification::centredLeft);
        }
        if (numPages() > 1)
            g.drawText (juce::String (page_ + 1) + " / " + juce::String (numPages()), pageLabel_, juce::Justification::centred);
    }

    void resized() override
    {
        auto corner = getLocalBounds().removeFromTop (headerHeight).removeFromLeft (labelWidth());
        // 왼쪽 위: 음역 올리고 내리기
        down_.setBounds (corner.removeFromLeft (corner.getWidth() / 2).reduced (2));
        up_.setBounds (corner.reduced (2));

        // 쪽 넘기기: 오른쪽 위 (여러 쪽일 때만)
        const auto many = numPages() > 1;
        prev_.setVisible (many);
        next_.setVisible (many);
        auto top = getLocalBounds().removeFromTop (headerHeight);
        next_.setBounds (top.removeFromRight (40).reduced (2));
        pageLabel_ = top.removeFromRight (52);
        prev_.setBounds (top.removeFromRight (40).reduced (2));
        page_ = juce::jlimit (0, numPages() - 1, page_);
    }

    void mouseDown (const juce::MouseEvent& e) override { pressAt (e.position); }
    void mouseDrag (const juce::MouseEvent& e) override { dragTo (e.position); }
    void mouseUp (const juce::MouseEvent&) override { release(); }

    /** 누르기·끌기·떼기 (시험에서도 직접 부른다) */
    void pressAt (juce::Point<float> pos)
    {
        const auto cell = cellAt (pos);
        painting_ = false;
        pendingOff_ = false;
        longPressed_ = false;
        heldCell_ = cell;
        if (cell.first < 0)
            return;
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
    static constexpr int headerHeight = 24;
    int labelWidth() const { return getWidth() < 700 ? 62 : 84; }
    juce::Rectangle<int> gridArea() const { return getLocalBounds().withTrimmedTop (headerHeight).withTrimmedLeft (labelWidth()).reduced (2, 2); }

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
            page_ = 0;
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

        const auto step = playheadStep();
        if (step != lastPlayStep_)
        {
            lastPlayStep_ = step;
            // 재생 중에는 재생 위치가 있는 쪽을 따라간다
            if (followPlayhead_ && session_.isPlaying() && step >= 0 && step / stepsPerPage() != page_)
            {
                page_ = juce::jlimit (0, numPages() - 1, step / stepsPerPage());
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
    int base_ = 36, page_ = 0, editCount_ = 0, previewing_ = -1, lastPlayStep_ = -2, lastNoteCount_ = -1;
    bool painting_ = false, paintOn_ = true, transactionOpen_ = false, followPlayhead_ = true, longPressed_ = false, pendingOff_ = false;
    std::pair<int, int> lastPainted_ { -1, -1 }, heldCell_ { -1, -1 };
    double downMs_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepGrid)
};

} // namespace pd
