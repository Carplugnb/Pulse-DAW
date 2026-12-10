#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

namespace pd
{

/** 편집 모드 버튼 (Logic의 function button). 켜지면 밝은 회색. */
class ModeButton : public juce::TextButton
{
public:
    ModeButton (const juce::String& text, const juce::String& tip, int group)
        : juce::TextButton (text)
    {
        setTooltip (tip);
        setRadioGroupId (group);
        setClickingTogglesState (true);
        setWantsKeyboardFocus (false);
    }
};

/** Select · Copy 같은 보조 버튼 (Logic의 modifier button).
    - 톡 누르면 켜고 끈다.
    - 누른 채로 다른 손가락으로 편집하면 그동안만 켜지고, 손을 떼면 원래대로 돌아간다.
    - 누른 채로 아무것도 안 하고 떼면 켜진 상태로 남는다. */
class ModifierButton : public juce::TextButton
{
public:
    ModifierButton (const juce::String& text, const juce::String& tip)
        : juce::TextButton (text)
    {
        setTooltip (tip);
        setWantsKeyboardFocus (false);
        // Logic처럼 보조 버튼은 켜지면 파란색
        setColour (juce::TextButton::buttonOnColourId, theme::blue);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    /** 지금까지의 편집 횟수를 돌려주는 함수. 누르고 있는 동안 편집이 있었는지 알아내는 데 쓴다. */
    std::function<int()> editCounter;
    std::function<void (bool)> onStateChange;

    void mouseDown (const juce::MouseEvent&) override
    {
        wasOn_ = getToggleState();
        editsAtPress_ = editCounter != nullptr ? editCounter() : 0;
        set (true);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        const auto edited = editCounter != nullptr && editCounter() != editsAtPress_;
        if (edited)
            set (wasOn_);       // 잠깐 쓴 것 → 원래대로
        else
            set (! wasOn_);     // 톡 누른 것 → 켜고 끄기
    }

    void set (bool on)
    {
        if (getToggleState() != on)
        {
            setToggleState (on, juce::dontSendNotification);
            if (onStateChange != nullptr)
                onStateChange (on);
        }
        repaint();
    }

private:
    bool wasOn_ = false;
    int editsAtPress_ = 0;
};

/** 스냅(격자) 값을 고르는 버튼. */
class SnapButton : public juce::TextButton
{
public:
    struct Choice
    {
        const char* label;
        double beats; // 0 = 스냅 없음
    };

    SnapButton (std::vector<Choice> choices, int defaultIndex)
        : choices_ (std::move (choices)), index_ (defaultIndex)
    {
        setWantsKeyboardFocus (false);
        setTooltip (juce::String::fromUTF8 ("스냅 (격자)"));
        updateText();
        onClick = [this] { showMenu(); };
    }

    double beats() const { return choices_[(size_t) index_].beats; }
    std::function<void (double)> onChange;

    void setIndex (int i)
    {
        index_ = juce::jlimit (0, (int) choices_.size() - 1, i);
        updateText();
        if (onChange != nullptr)
            onChange (beats());
    }

private:
    void updateText() { setButtonText (juce::String ("Snap ") + choices_[(size_t) index_].label); }

    void showMenu()
    {
        juce::PopupMenu m;
        for (int i = 0; i < (int) choices_.size(); ++i)
            m.addItem (choices_[(size_t) i].label, true, i == index_, [this, i] { setIndex (i); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    std::vector<Choice> choices_;
    int index_;
};

/** 메뉴 막대 바탕: 패널 색 + 아래 경계선. */
inline void paintMenuBar (juce::Graphics& g, juce::Rectangle<int> r, juce::Colour fill = theme::surface)
{
    g.setColour (fill);
    g.fillRect (r);
    g.setColour (theme::separator);
    g.fillRect (r.removeFromBottom (1));
}

} // namespace pd
