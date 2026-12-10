#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"
#include "../input/Actions.h"
#include "Icons.h"

namespace pd
{

/** 가운데 LCD: 마디.박.16분 위치와 템포. 템포는 좌우로 끌거나 두 번 눌러 입력한다. */
class Lcd : public juce::Component
{
public:
    explicit Lcd (Session& s) : session_ (s)
    {
        addAndMakeVisible (bpm_);
        bpm_.setSliderStyle (juce::Slider::LinearBar);
        bpm_.setRange (40.0, 300.0, 1.0);
        bpm_.setTextValueSuffix (" BPM");
        bpm_.setWantsKeyboardFocus (false);
        bpm_.setColour (juce::Slider::textBoxTextColourId, theme::text);
        bpm_.setVelocityBasedMode (false);
        bpm_.setMouseDragSensitivity (400);
        bpm_.onDragStart = [this] { session_.undoManager().beginNewTransaction ("Tempo"); };
        bpm_.onValueChange = [this] { session_.setBpm (bpm_.getValue()); };
    }

    void refresh()
    {
        if (! bpm_.isMouseButtonDown())
            bpm_.setValue (session_.bpm(), juce::dontSendNotification);

        const auto beats = juce::jmax (0.0, session_.positionBeats());
        const auto bar = (int) (beats / 4.0) + 1;
        const auto beat = (int) std::fmod (beats, 4.0) + 1;
        const auto sixteenth = (int) std::fmod (beats * 4.0, 4.0) + 1;
        auto text = juce::String (bar) + " . " + juce::String (beat) + " . " + juce::String (sixteenth);

        if (text != position_)
        {
            position_ = text;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::background);
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (theme::line);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

        auto text = getLocalBounds().withTrimmedRight (bpm_.getWidth() + 8);
        g.setColour (theme::text);
        g.setFont (theme::font (juce::jmin (24.0f, getHeight() * 0.55f), true));
        g.drawText (position_, text, juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        bpm_.setBounds (r.removeFromRight (juce::jmin (110, getWidth() / 2)));
    }

    juce::Slider& bpmSlider() { return bpm_; }

private:
    Session& session_;
    juce::Slider bpm_;
    juce::String position_;
};

/** 상단 바: 프로젝트 메뉴 · 되돌리기 | 트랜스포트 · LCD · 루프 · 메트로놈 | 에디터 · 믹서 · 건반 */
class ControlBar : public juce::Component, private juce::Timer
{
public:
    ControlBar (Session& s, ActionTarget& target) : session_ (s), target_ (target), lcd_ (s)
    {
        for (auto* b : allButtons())
            addAndMakeVisible (b);
        addAndMakeVisible (lcd_);

        connect (menu_, Action::showProjects);
        connect (undo_, Action::undo);
        connect (redo_, Action::redo);
        connect (stop_, Action::stopAndRewind);
        connect (play_, Action::togglePlay);
        connect (cycle_, Action::toggleLoop);
        connect (click_, Action::toggleMetronome);
        connect (editor_, Action::toggleEditor);
        connect (mixer_, Action::toggleMixer);
        connect (keys_, Action::toggleKeyboard);

        play_.setTintOnly (true);
        menu_.setTooltip (juce::String::fromUTF8 ("프로젝트 (Ctrl+O)"));
        undo_.setTooltip (juce::String::fromUTF8 ("되돌리기 (Ctrl+Z)"));
        redo_.setTooltip (juce::String::fromUTF8 ("다시 실행 (Ctrl+Shift+Z)"));
        stop_.setTooltip (juce::String::fromUTF8 ("정지·처음으로 (Enter)"));
        play_.setTooltip (juce::String::fromUTF8 ("재생 (Space)"));
        cycle_.setTooltip (juce::String::fromUTF8 ("루프 (C)"));
        click_.setTooltip (juce::String::fromUTF8 ("메트로놈 (K)"));
        editor_.setTooltip (juce::String::fromUTF8 ("에디터 (E)"));
        mixer_.setTooltip (juce::String::fromUTF8 ("믹서 (X)"));
        keys_.setTooltip (juce::String::fromUTF8 ("건반 (P)"));

        startTimerHz (20);
    }

    /** 아래 패널이 지금 무엇을 보여 주는지 버튼에 반영한다. */
    void setPanelState (bool editor, bool mixer, bool keys)
    {
        editor_.setToggleState (editor, juce::dontSendNotification);
        mixer_.setToggleState (mixer, juce::dontSendNotification);
        keys_.setToggleState (keys, juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::panel);
        g.setColour (theme::line);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    /** 폰 세로 화면처럼 좁으면 두 줄, 폰 가로처럼 낮으면 얇게. */
    static int heightFor (int width, int height)
    {
        if (width < 560)
            return 104;
        return height < 520 ? 50 : 60;
    }

    void resized() override
    {
        const auto gap = 6;
        const auto place = [&] (juce::Component& c, juce::Rectangle<int>& area, bool fromLeft, int width)
        {
            c.setBounds (fromLeft ? area.removeFromLeft (width) : area.removeFromRight (width));
            fromLeft ? area.removeFromLeft (gap) : area.removeFromRight (gap);
        };

        if (getWidth() < 560)
        {
            // 1줄: 메뉴 · 되돌리기 · 다시 실행 · LCD
            // 2줄: 정지 · 재생 · 루프 · 메트로놈 ...... 에디터 · 믹서 · 건반
            auto r = getLocalBounds().reduced (8, 6);
            auto row1 = r.removeFromTop (r.getHeight() / 2 - 3);
            r.removeFromTop (6);
            auto row2 = r;
            const auto s = row1.getHeight();

            undo_.setVisible (true);
            redo_.setVisible (true);
            place (menu_, row1, true, s);
            place (undo_, row1, true, s);
            place (redo_, row1, true, s);
            lcd_.setBounds (row1);

            const auto s2 = row2.getHeight();
            place (stop_, row2, true, s2);
            place (play_, row2, true, s2);
            place (cycle_, row2, true, s2);
            place (click_, row2, true, s2);
            place (keys_, row2, false, s2);
            place (mixer_, row2, false, s2);
            place (editor_, row2, false, s2);
            return;
        }

        auto r = getLocalBounds().reduced (8, getHeight() < 56 ? 5 : 8);
        const auto s = r.getHeight();
        const auto narrow = getWidth() < 760;

        place (menu_, r, true, s);
        undo_.setVisible (! narrow);
        redo_.setVisible (! narrow);
        if (! narrow)
        {
            place (undo_, r, true, s);
            place (redo_, r, true, s);
        }

        place (keys_, r, false, s);
        place (mixer_, r, false, s);
        place (editor_, r, false, s);

        // 가운데 묶음
        const auto lcdWidth = juce::jlimit (140, 300, r.getWidth() - 4 * (s + gap));
        const auto groupWidth = 4 * (s + gap) + lcdWidth;
        auto centre = r.withSizeKeepingCentre (juce::jmin (groupWidth, r.getWidth()), s);
        place (stop_, centre, true, s);
        place (play_, centre, true, s);
        place (click_, centre, false, s);
        place (cycle_, centre, false, s);
        lcd_.setBounds (centre);
    }

    Lcd& lcd() { return lcd_; }

private:
    std::vector<juce::Component*> allButtons()
    {
        return { &menu_, &undo_, &redo_, &stop_, &play_, &cycle_, &click_, &editor_, &mixer_, &keys_ };
    }

    void connect (IconButton& b, Action a)
    {
        b.onClick = [this, a] { target_.perform (a); };
    }

    void timerCallback() override
    {
        play_.setIcon (session_.isPlaying() ? icons::Kind::pause : icons::Kind::play);
        play_.setToggleState (session_.isPlaying(), juce::dontSendNotification);
        cycle_.setToggleState (session_.loopEnabled(), juce::dontSendNotification);
        click_.setToggleState (session_.metronomeEnabled(), juce::dontSendNotification);
        undo_.setEnabled (session_.undoManager().canUndo());
        redo_.setEnabled (session_.undoManager().canRedo());
        lcd_.refresh();
    }

    Session& session_;
    ActionTarget& target_;
    IconButton menu_ { "Projects", icons::Kind::menu },
               undo_ { "Undo", icons::Kind::undo },
               redo_ { "Redo", icons::Kind::redo },
               stop_ { "Stop", icons::Kind::stop },
               play_ { "Play", icons::Kind::play },
               cycle_ { "Cycle", icons::Kind::cycle },
               click_ { "Metronome", icons::Kind::metronome },
               editor_ { "Editor", icons::Kind::piano },
               mixer_ { "Mixer", icons::Kind::mixer },
               keys_ { "Keyboard", icons::Kind::keyboard };
    Lcd lcd_;
};

} // namespace pd
