#pragma once
#include "../engine/PerfLog.h"

#include "../input/Actions.h"
#include "Icons.h"

namespace pd
{

/** 화면 아래 보기 막대.
    왼쪽: 브라우저 · 인스펙터 · AI (이어 두었을 때만) / 가운데: 에디터 · 플러그인 · 믹서 · 건반(Play Panel)
    막대 빈 곳을 두 번 누르면 트랙 화면만 남기고 모두 닫고, 위로 끌면 건반이 열린다. */
class ViewBar : public juce::Component
{
public:
    explicit ViewBar (ActionTarget& target) : target_ (target)
    {
        const std::pair<IconButton*, Action> buttons[] = { { &browser_, Action::toggleBrowser }, { &inspector_, Action::toggleInspector }, { &chat_, Action::toggleChat },
                                                           { &editor_, Action::toggleEditor }, { &plugins_, Action::togglePlugins },
                                                           { &mixer_, Action::toggleMixer }, { &keys_, Action::toggleKeyboard } };
        for (auto [b, a] : buttons)
        {
            addAndMakeVisible (*b);
            b->onClick = [this, a = a] { target_.perform (a); };
        }

        browser_.setTooltip (juce::String::fromUTF8 ("브라우저 (Y)"));
        inspector_.setTooltip (juce::String::fromUTF8 ("인스펙터 (I)"));
        chat_.setTooltip (juce::String::fromUTF8 ("AI 와 대화 (T)"));
        chat_.setVisible (false);
        editor_.setTooltip (juce::String::fromUTF8 ("에디터 (E)"));
        plugins_.setTooltip (juce::String::fromUTF8 ("플러그인 (B)"));
        mixer_.setTooltip (juce::String::fromUTF8 ("믹서 (X)"));
        keys_.setTooltip (juce::String::fromUTF8 ("건반 (P)"));
    }

    /** AI 단추는 쓰겠다고 이어 둔 사람에게만 보인다 */
    void showChat (bool on)
    {
        if (chat_.isVisible() == on)
            return;
        chat_.setVisible (on);
        resized();
    }
    juce::Button& chatButton() { return chat_; }

    void setState (bool browser, bool inspector, bool chat, bool editor, bool plugins, bool mixer, bool keys)
    {
        chat_.setToggleState (chat, juce::dontSendNotification);
        browser_.setToggleState (browser, juce::dontSendNotification);
        inspector_.setToggleState (inspector, juce::dontSendNotification);
        editor_.setToggleState (editor, juce::dontSendNotification);
        plugins_.setToggleState (plugins, juce::dontSendNotification);
        mixer_.setToggleState (mixer, juce::dontSendNotification);
        keys_.setToggleState (keys, juce::dontSendNotification);
    }

    /** 폰 가로처럼 낮고 넓은 화면에서는 아래 막대 대신 왼쪽 세로 막대(레일)로 둔다. 높이를 아끼려고. */
    void setVertical (bool v)
    {
        if (vertical_ != v)
        {
            vertical_ = v;
            resized();
            repaint();
        }
    }
    bool isVertical() const { return vertical_; }
    static constexpr int railWidth = 54;

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("viewbar.paint");
        g.fillAll (theme::surface); // M3 막대는 선 없이 색 차이로 나눈다
    }

    void resized() override
    {
        if (vertical_)
        {
            auto r = getLocalBounds().withTrimmedRight (1).reduced (6, 6);
            const auto count = chat_.isVisible() ? 7 : 6;
            const auto s = juce::jmin (r.getWidth(), 42, (r.getHeight() - 2 * count) / count);
            const auto gap = juce::jlimit (2, 8, (r.getHeight() - count * s - 12) / (count - 1));
            for (auto* b : { &browser_, &inspector_, &chat_ })
            {
                if (! b->isVisible())
                    continue;
                b->setBounds (r.removeFromTop (s).withSizeKeepingCentre (s, s));
                r.removeFromTop (gap);
            }
            r.removeFromTop (juce::jmin (12, gap * 2, juce::jmax (0, r.getHeight() - 4 * (s + gap))));
            for (auto* b : { &editor_, &plugins_, &mixer_, &keys_ })
            {
                b->setBounds (r.removeFromTop (s).withSizeKeepingCentre (s, s));
                r.removeFromTop (gap);
            }
            return;
        }

        auto r = getLocalBounds().withTrimmedTop (1).reduced (8, getHeight() < 50 ? 2 : 4);
        const auto s = r.getHeight();
        const auto gap = 6;

        browser_.setBounds (r.removeFromLeft (s));
        r.removeFromLeft (gap);
        inspector_.setBounds (r.removeFromLeft (s));
        auto last = inspector_.getRight();
        if (chat_.isVisible())
        {
            r.removeFromLeft (gap);
            chat_.setBounds (r.removeFromLeft (s));
            last = chat_.getRight();
        }

        // Material 내비게이션 막대: 켜진 보기는 넓은 알약 표시 (M3 active indicator 64×32)
        const auto bw = r.getWidth() > 8 * s ? s * 8 / 5 : s;
        const auto groupW = 4 * bw + 3 * gap;
        auto centre = r.withSizeKeepingCentre (juce::jmin (groupW, r.getWidth()), s);
        if (centre.getX() < last + gap * 2)
            centre = r.removeFromRight (juce::jmin (groupW, r.getWidth()));

        for (auto* b : { &editor_, &plugins_, &mixer_, &keys_ })
        {
            b->setBounds (centre.removeFromLeft (bw));
            centre.removeFromLeft (gap);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.getNumberOfClicks() >= 2)
            target_.perform (Action::closeAllPanels);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! vertical_ && ! dragged_ && e.getDistanceFromDragStartY() < -24)
        {
            dragged_ = true;
            target_.perform (Action::toggleKeyboard);
        }
    }

    void mouseUp (const juce::MouseEvent&) override { dragged_ = false; }

    /** 폰 가로처럼 낮은 화면에서는 얇게. */
    static int heightFor (int screenHeight) { return screenHeight < 520 ? 40 : theme::density::pick (52, 40); }

private:
    ActionTarget& target_;
    bool dragged_ = false, vertical_ = false;
    IconButton browser_ { "Browser", icons::Kind::browser, true }, inspector_ { "Inspector", icons::Kind::inspector, true }, chat_ { "AI", icons::Kind::chat, true },
               editor_ { "Editor", icons::Kind::piano, true }, plugins_ { "Plug-ins", icons::Kind::plugins, true },
               mixer_ { "Mixer", icons::Kind::mixer, true }, keys_ { "Play Panel", icons::Kind::keyboard, true };
};

} // namespace pd
