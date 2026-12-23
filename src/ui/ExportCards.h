#pragma once

#include "Components.h"
#include "Haptics.h"

namespace pd
{

/** 오래 걸리는 일을 하는 동안 화면을 덮는 카드: 무엇을 하는지 · 얼마나 됐는지 · 취소. 뒤로 가기도 취소다. */
class ProgressCard : public OverlayBase, private juce::Timer
{
public:
    ProgressCard (const juce::String& title, std::function<float()> progress, std::function<void()> cancel)
        : title_ (title), progress_ (std::move (progress)), cancel_ (std::move (cancel))
    {
        ui::style (button_, ui::Variant::ghost);
        button_.onClick = [this] { this->cancel(); };
        addChildComponent (button_);
        button_.setVisible (cancel_ != nullptr);
        setWantsKeyboardFocus (true);
        setTitle (title);
        startTimerHz (12);
    }

    void cancel()
    {
        if (cancel_ == nullptr || cancelled_)
            return;
        cancelled_ = true;
        button_.setEnabled (false);
        cancel_();
        repaint();
    }

    /** 마지막 다듬기처럼 얼마나 걸릴지 모르는 일로 넘어갔다 */
    void setTitleText (const juce::String& t)
    {
        title_ = t;
        repaint();
    }

    float shown() const { return shown_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.5f));
        const auto card = cardBounds();
        g.setColour (theme::surface);
        g.fillRoundedRectangle (card.toFloat(), 24.0f);
        auto r = card.reduced (theme::space::xl, theme::space::l);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::title, true));
        g.drawFittedText (cancelled_ ? ui::u8 ("취소하는 중…") : title_, r.removeFromTop (28), juce::Justification::centredLeft, 1, 0.8f);
        r.removeFromTop (theme::space::m);
        const auto bar = r.removeFromTop (8).toFloat();
        g.setColour (theme::raised);
        g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (theme::primary);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (8.0f, bar.getWidth() * shown_)), 4.0f);
        r.removeFromTop (theme::space::s);
        g.setColour (theme::textDim);
        g.setFont (theme::font (theme::type::label));
        g.drawText (juce::String (juce::roundToInt (shown_ * 100.0f)) + "%", r.removeFromTop (20), juce::Justification::centredLeft);
    }

    void resized() override
    {
        button_.setBounds (cardBounds().reduced (theme::space::l).removeFromBottom (theme::size::control).removeFromRight (96));
    }

private:
    juce::Rectangle<int> cardBounds() const
    {
        return getLocalBounds().withSizeKeepingCentre (juce::jmin (420, getWidth() - 32), juce::jmin (172, getHeight() - 16));
    }

    void timerCallback() override
    {
        const auto now = progress_ != nullptr ? juce::jlimit (0.0f, 1.0f, progress_()) : 0.0f;
        const auto next = juce::jmax (shown_, now); // 뒤로 가 보이지 않게
        if (juce::roundToInt (next * 200.0f) != juce::roundToInt (shown_ * 200.0f))
        {
            shown_ = next;
            repaint();
        }
    }

    juce::String title_;
    std::function<float()> progress_;
    std::function<void()> cancel_;
    juce::TextButton button_ { ui::u8 ("취소") };
    float shown_ = 0.0f;
    bool cancelled_ = false;
};

/** 다 만든 뒤: 어디에 저장했는지와, 바로 보내기. */
class ExportDonePage : public ui::FormList, public ui::SheetContent
{
public:
    using ui::FormList::preferredHeight;
    int preferredHeight (int) override { return ui::FormList::preferredHeight(); }
    int preferredWidth() override { return 440; }

    ExportDonePage (const juce::String& fileName, const juce::String& where, std::function<void()> share, std::function<void()> saveElsewhere)
    {
        for (auto* l : { &name_, &where_ })
        {
            l->setInterceptsMouseClicks (false, false);
            l->setBorderSize ({}); // 단추와 왼쪽을 맞춘다
        }
        name_.setText (fileName, juce::dontSendNotification);
        name_.setFont (theme::font (theme::type::body, true));
        name_.setColour (juce::Label::textColourId, theme::text);
        where_.setText (where, juce::dontSendNotification);
        where_.setFont (theme::font (theme::type::label));
        where_.setColour (juce::Label::textColourId, theme::textDim);
        addTall (name_, 28);
        addTall (where_, 28);
        ui::style (share_, ui::Variant::primary);
        share_.onClick = [share = std::move (share)] { haptics::tick(); share(); };
        addWide (share_);
        ui::style (elsewhere_, ui::Variant::secondary);
        elsewhere_.onClick = [saveElsewhere = std::move (saveElsewhere)] { haptics::tick(); saveElsewhere(); };
        addWide (elsewhere_);
    }

    juce::Button& shareButton() { return share_; }

private:
    juce::Label name_, where_;
    juce::TextButton share_ { ui::u8 ("공유하기") }, elsewhere_ { ui::u8 ("다른 곳에 저장…") };
};

} // namespace pd
