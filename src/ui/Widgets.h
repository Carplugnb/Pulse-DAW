#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "Icons.h"
#include <optional>

namespace pd
{

/** 편집 모드 버튼. 켜지면 밝은 회색. */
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
        if (pillByParent_)
        {
            // 켜진 바탕은 부모의 ToolPill 이 그린다 (고른 도구를 따라 미끄러지게). 여기서는 상태 레이어와 기호만
            if ((down || highlighted) && isEnabled())
            {
                g.setColour (theme::text.withAlpha (down ? 0.10f : 0.06f));
                const auto r = getLocalBounds().toFloat().reduced (1.0f);
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            }
            const auto colour = findColour (getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
            if (iconShown())
            {
                const auto size = (float) juce::jmin (getHeight(), getWidth()) * 0.62f;
                icons::draw (g, *icon_, getLocalBounds().toFloat().withSizeKeepingCentre (size, size), colour);
            }
            else
                getLookAndFeel().drawButtonText (g, *this, highlighted, down);
            return;
        }
        paintToolButton (*this, iconShown() ? icon_ : std::nullopt, g, highlighted, down);
    }

    /** 켜진 바탕을 부모가 그릴지 (ToolPill). */
    void setPillDrawnByParent (bool b) { pillByParent_ = b; repaint(); }
    /** 켜짐·꺼짐이 바뀔 때 (무리의 다른 단추가 켜져 꺼질 때도). */
    std::function<void()> onToggleChanged;

    void buttonStateChanged() override
    {
        if (getToggleState() != lastOn_)
        {
            lastOn_ = getToggleState();
            if (onToggleChanged)
                onToggleChanged();
        }
    }

private:
    std::optional<icons::Kind> icon_;
    bool showIcon_ = true, pillByParent_ = false, lastOn_ = false;
    HoldHint hint_ { *this };
};

/** 한 무리의 도구 단추(ModeButton) 뒤에서 고른 단추를 따라 미끄러지는 바탕.
    부모는 paint 에서 draw 를 부르고, 단추 자리가 바뀌면(resized) update (false) 를 부른다. */
class ToolPill : private juce::Timer
{
public:
    ToolPill (juce::Component& owner, std::vector<ModeButton*> buttons) : owner_ (owner), buttons_ (std::move (buttons))
    {
        for (auto* b : buttons_)
        {
            b->setPillDrawnByParent (true);
            b->onToggleChanged = [this] { update (true); };
        }
    }

    ~ToolPill() override
    {
        stopTimer();
        for (auto* b : buttons_)
            b->onToggleChanged = nullptr;
    }

    /** 고른 단추 자리로. 고른 단추가 바뀌었으면 미끄러지고, 같은 단추가 자리만 옮겼으면(화면 크기가 바뀌어) 바로 간다. */
    void update (bool /*animateHint*/ = true)
    {
        ModeButton* on = nullptr;
        bool hiddenOn = false;
        for (auto* b : buttons_)
        {
            if (! b->getToggleState())
                continue;
            if (b->isVisible())
                on = b;
            else
                hiddenOn = true;
        }
        // 켜진 단추가 숨었으면 (스텝 · 악보 보기에서 도구를 숨길 때) 바탕도 지운다
        if (on == nullptr && hiddenOn)
        {
            stopTimer();
            from_ = to_ = {};
            onButton_ = nullptr;
            owner_.repaint();
            return;
        }
        // 무리 안에서 단추를 바꾸는 동안 잠깐 아무것도 켜져 있지 않다 (앞의 것이 먼저 꺼진다): 그 사이에는 그대로 둔다
        if (on == nullptr)
            return;
        const auto target = owner_.getLocalArea (on, on->getLocalBounds()).toFloat();
        colour_ = on->findColour (juce::TextButton::buttonOnColourId);
        const auto animate = on != onButton_;
        onButton_ = on;
        if (target == to_)
            return;
        const auto wasEmpty = current().isEmpty();
        from_ = current();
        to_ = target;
        if (! animate || wasEmpty || target.isEmpty() || ! ui::animationsEnabled())
        {
            from_ = to_;
            stopTimer();
            owner_.repaint();
            return;
        }
        startMs_ = juce::Time::getMillisecondCounterHiRes();
        startTimer (7);
    }

    juce::Rectangle<float> current() const
    {
        if (! isTimerRunning())
            return to_;
        const auto t = (float) ((juce::Time::getMillisecondCounterHiRes() - startMs_) / 200.0);
        const auto k = theme::motion::ease (t);
        // 가는 쪽 끝이 먼저 나가고 뒤쪽 끝이 따라온다: 잠깐 늘어났다가 줄어드는 M3 느낌
        const auto lead = theme::motion::ease (juce::jmin (1.0f, t * 1.35f));
        const auto right = to_.getRight() > from_.getRight();
        const auto x1 = from_.getX() + (to_.getX() - from_.getX()) * (right ? k : lead);
        const auto x2 = from_.getRight() + (to_.getRight() - from_.getRight()) * (right ? lead : k);
        const auto y1 = from_.getY() + (to_.getY() - from_.getY()) * k;
        const auto y2 = from_.getBottom() + (to_.getBottom() - from_.getBottom()) * k;
        return juce::Rectangle<float>::leftTopRightBottom (x1, y1, x2, y2);
    }

    bool moving() const { return isTimerRunning(); }

    void draw (juce::Graphics& g) const
    {
        const auto r = current();
        if (r.isEmpty())
            return;
        theme::drawButtonShape (g, r, colour_, false, true);
    }

private:
    void timerCallback() override
    {
        const auto t = (juce::Time::getMillisecondCounterHiRes() - startMs_) / 200.0;
        owner_.repaint (from_.getUnion (to_).expanded (2.0f).toNearestInt());
        if (t >= 1.0)
        {
            stopTimer();
            from_ = to_;
            owner_.repaint (to_.expanded (2.0f).toNearestInt());
        }
    }

    juce::Component& owner_;
    std::vector<ModeButton*> buttons_;
    ModeButton* onButton_ = nullptr;
    juce::Rectangle<float> from_, to_;
    juce::Colour colour_;
    double startMs_ = 0.0;
};

/** Select · Copy 같은 보조 버튼.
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
        // 보조 버튼은 켜지면 파란색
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

    juce::PopupMenu choicesMenu()
    {
        juce::PopupMenu m;
        for (int i = 0; i < (int) choices_.size(); ++i)
            m.addItem (choices_[(size_t) i].label, true, i == index_, [safe = juce::Component::SafePointer<SnapButton> (this), i]
            {
                if (safe != nullptr)
                    safe->setIndex (i);
            });
        return m;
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

    void showMenu() { ui::showMenu (choicesMenu(), juce::PopupMenu::Options().withTargetComponent (this)); }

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
