#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "Icons.h"
#include <optional>

namespace pd
{

/** 편집 모드 버튼 (Logic의 function button). 켜지면 밝은 회색. */
/** 꾹 누르면 단추 이름과 설명을 말풍선으로 보여 준다 (기호만 있는 단추용). 단추의 동작은 그대로. */
class HoldHint : private juce::MouseListener, private juce::Timer
{
public:
    explicit HoldHint (juce::Component& c) : owner_ (c) { owner_.addMouseListener (this, false); }
    ~HoldHint() override { owner_.removeMouseListener (this); }

    /** 시험용: 꾹 누른 것처럼 말풍선을 띄운다. 띄운 글을 돌려준다. */
    juce::String showNow() { timerCallback(); return shown_; }

private:
    void mouseDown (const juce::MouseEvent&) override { startTimer (450); }
    void mouseDrag (const juce::MouseEvent& e) override { if (e.getDistanceFromDragStart() > 8) stopTimer(); }
    void mouseUp (const juce::MouseEvent&) override { stopTimer(); }

    void timerCallback() override
    {
        stopTimer();
        auto* tip = dynamic_cast<juce::TooltipClient*> (&owner_);
        shown_ = tip != nullptr ? tip->getTooltip() : juce::String();
        auto* top = owner_.getTopLevelComponent();
        if (shown_.isEmpty() || top == nullptr || ! owner_.isShowing())
            return;
        auto* bubble = new juce::BubbleMessageComponent (300);
        top->addChildComponent (bubble);
        juce::AttributedString text;
        text.append (shown_, theme::font (theme::type::label), theme::text);
        bubble->setAlwaysOnTop (true);
        bubble->showAt (&owner_, text, 2500, true, true);
    }

    juce::Component& owner_;
    juce::String shown_;
};

/** 기호(아이콘) 또는 글자를 그리는 도구 단추의 그리기. 아이콘이 있으면 글자 대신 아이콘. */
inline void paintToolButton (juce::TextButton& b, std::optional<icons::Kind> icon, juce::Graphics& g, bool highlighted, bool down)
{
    auto& lf = b.getLookAndFeel();
    const auto on = b.getToggleState();
    const auto base = b.findColour (on ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
    lf.drawButtonBackground (g, b, base, highlighted, down);
    if (! icon.has_value())
    {
        lf.drawButtonText (g, b, highlighted, down);
        return;
    }
    const auto colour = b.findColour (on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    const auto size = (float) juce::jmin (b.getHeight(), b.getWidth()) * 0.62f;
    icons::draw (g, *icon, b.getLocalBounds().toFloat().withSizeKeepingCentre (size, size), colour);
}

/** 도구 고르기 단추 (Trim·Pencil 등): 한 무리에서 하나만 켜진다. 기호로 보이고, 꾹 누르면 이름·설명. */
class ModeButton : public juce::TextButton
{
public:
    ModeButton (const juce::String& text, const juce::String& tip, int group, std::optional<icons::Kind> icon = {})
        : juce::TextButton (text), icon_ (icon)
    {
        setTooltip (tip);
        setRadioGroupId (group);
        setClickingTogglesState (true);
        setWantsKeyboardFocus (false);
    }

    void setIconShown (bool show) { if (showIcon_ != show) { showIcon_ = show; repaint(); } }
    bool iconShown() const { return showIcon_ && icon_.has_value(); }
    HoldHint& holdHint() { return hint_; }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        paintToolButton (*this, iconShown() ? icon_ : std::nullopt, g, highlighted, down);
    }

private:
    std::optional<icons::Kind> icon_;
    bool showIcon_ = true;
    HoldHint hint_ { *this };
};

/** Select · Copy 같은 보조 버튼 (Logic의 modifier button).
    - 톡 누르면 켜고 끈다.
    - 누른 채로 다른 손가락으로 편집하면 그동안만 켜지고, 손을 떼면 원래대로 돌아간다.
    - 누른 채로 아무것도 안 하고 떼면 켜진 상태로 남는다. */
class ModifierButton : public juce::TextButton
{
public:
    ModifierButton (const juce::String& text, const juce::String& tip, std::optional<icons::Kind> icon = {})
        : juce::TextButton (text), icon_ (icon)
    {
        setTooltip (tip);
        setWantsKeyboardFocus (false);
        // Logic처럼 보조 버튼은 켜지면 파란색
        setColour (juce::TextButton::buttonOnColourId, theme::blue);
        setColour (juce::TextButton::textColourOnId, theme::onBlue);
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

    void setIconShown (bool show) { if (showIcon_ != show) { showIcon_ = show; repaint(); } }
    bool iconShown() const { return showIcon_ && icon_.has_value(); }
    HoldHint& holdHint() { return hint_; }
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        paintToolButton (*this, iconShown() ? icon_ : std::nullopt, g, highlighted, down);
    }

private:
    std::optional<icons::Kind> icon_;
    bool showIcon_ = true;
    HoldHint hint_ { *this };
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
        setTooltip (juce::String::fromUTF8 ("스냅: 옮기거나 늘일 때 맞출 격자 (Auto는 확대에 따라)"));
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
    // 자석 기호 + 값 ("1/16"). 꾹 누르면 설명
    void updateText() { setButtonText (choices_[(size_t) index_].label); }

public:
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto& lf = getLookAndFeel();
        lf.drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), highlighted, down);
        auto r = getLocalBounds().reduced (8, 0);
        const auto s = (float) getHeight() * 0.5f;
        const auto colour = findColour (juce::TextButton::textColourOffId);
        icons::draw (g, icons::Kind::magnet, r.removeFromLeft ((int) s + 2).toFloat().withSizeKeepingCentre (s, s), colour);
        g.setColour (colour);
        g.setFont (theme::font (theme::type::label, true));
        g.drawFittedText (getButtonText(), r, juce::Justification::centred, 1, 0.8f);
    }

private:
    HoldHint hint_ { *this };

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
