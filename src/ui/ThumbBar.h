#pragma once

#include "../engine/Session.h"
#include "../input/Actions.h"
#include "Icons.h"
#include "Theme.h"

namespace pd
{

/** 엄지 막대: 태블릿을 양손으로 쥔 채 엄지로 재생·녹음하는 큰 버튼 줄.
    키보드의 스페이스바 대신. 화면 가장자리(설정에서 왼쪽·오른쪽·끄기)에 세로로 붙고,
    버튼 무리는 쥐었을 때 엄지가 쉬는 높이(아래쪽 2/3 지점)에 모은다. */
class ThumbBar : public juce::Component, private juce::Timer
{
public:
    ThumbBar (Session& s, ActionTarget& target) : session_ (s), target_ (target)
    {
        const std::pair<IconButton*, Action> buttons[] = { { &play_, Action::togglePlay }, { &record_, Action::toggleRecord },
                                                           { &stop_, Action::stopAndRewind }, { &cycle_, Action::toggleLoop },
                                                           { &undo_, Action::undo } };
        for (auto [b, a] : buttons)
        {
            addAndMakeVisible (*b);
            b->setTriggeredOnMouseDown (b == &play_ || b == &record_); // 재생·녹음은 누르는 순간
            b->onClick = [this, a = a] { target_.perform (a); refresh(); };
        }
        record_.setIconColour (theme::red);
        record_.setOnColours (theme::red, juce::Colours::white);
        cycle_.setOnColours (theme::yellow, theme::onSelected);
        play_.setTooltip (juce::String::fromUTF8 ("재생 / 정지 (스페이스)"));
        record_.setTooltip (juce::String::fromUTF8 ("녹음 (R)"));
        stop_.setTooltip (juce::String::fromUTF8 ("처음으로"));
        cycle_.setTooltip (juce::String::fromUTF8 ("사이클 (C)"));
        undo_.setTooltip (juce::String::fromUTF8 ("실행 취소"));
        startTimerHz (10);
        refresh();
    }

    /** 오른쪽에 붙으면 안쪽 경계선이 왼쪽. */
    void setOnRight (bool r) { onRight_ = r; repaint(); }

    /** 화면 높이에 따른 막대 너비. */
    static int widthFor (int screenHeight) { return screenHeight < 520 ? 64 : 80; }

    IconButton& playButton() { return play_; }
    IconButton& recordButton() { return record_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (onRight_ ? 0 : getWidth() - 1, 0, 1, getHeight());
    }

    void resized() override
    {
        const auto w = getWidth();
        auto big = w - theme::space::m;                 // 재생
        auto mid = w - theme::space::xl;                // 녹음
        auto small = juce::jmin (theme::size::touch + theme::space::xs, w - theme::space::l);
        const auto gap = theme::space::s;
        const auto available = getHeight() - theme::space::s * 2;

        // 낮은 화면에서는 덜 쓰는 버튼부터 뺀다 (실행 취소 → 사이클 → 처음으로), 그래도 넘치면 줄인다
        juce::Array<juce::Component*> extras { &stop_, &cycle_, &undo_ };
        const auto totalFor = [&] (int n) { return big + mid + n * (small + gap) + gap * 2; };
        while (! extras.isEmpty() && totalFor (extras.size()) > available)
            extras.removeLast();
        for (auto* c : { (juce::Component*) &stop_, (juce::Component*) &cycle_, (juce::Component*) &undo_ })
            c->setVisible (extras.contains (c));
        if (totalFor (0) > available)
        {
            const auto k = (float) juce::jmax (0, available - gap * 2) / (float) (big + mid);
            big = (int) (big * k);
            mid = (int) (mid * k);
        }

        const auto total = totalFor (extras.size());
        // 엄지가 쉬는 높이: 무리의 가운데를 아래쪽 2/3 지점에, 화면 안에서
        auto y = juce::jlimit (theme::space::s, juce::jmax (theme::space::s, getHeight() - total - theme::space::s),
                               (int) (getHeight() * 0.64f) - total / 2);
        const auto place = [&] (juce::Component& c, int size)
        {
            c.setBounds ((w - size) / 2, y, size, size);
            y += size + gap;
        };
        for (int i = extras.size(); --i >= 0;)  // 위에서부터: 실행 취소, 사이클, 처음으로
            place (*extras[i], small);
        y += gap;
        place (record_, mid);
        place (play_, big);
    }

private:
    void timerCallback() override { refresh(); }

    void refresh()
    {
        const auto playing = session_.isPlaying();
        play_.setIcon (playing ? icons::Kind::pause : icons::Kind::play);
        play_.setToggleState (playing, juce::dontSendNotification);
        record_.setToggleState (session_.isRecording(), juce::dontSendNotification);
        cycle_.setToggleState (session_.loopEnabled(), juce::dontSendNotification);
    }

    /** 큰 버튼은 평소에도 판을 보여 손가락 목표가 분명하게. */
    struct BigButton : public IconButton
    {
        using IconButton::IconButton;
        void paintButton (juce::Graphics& g, bool, bool down) override
        {
            const auto on = getToggleState();
            auto circle = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (on ? onFill() : (down ? theme::raisedHi : theme::raised));
            g.fillEllipse (down ? circle.reduced (1.5f) : circle);

            const auto size = circle.getWidth() * 0.42f;
            const auto area = circle.withSizeKeepingCentre (size, size);
            auto path = icons::make (kind());
            path.applyTransform (juce::AffineTransform::scale (size, size).translated (area.getX(), area.getY()));
            g.setColour (on ? onIcon() : offIcon());
            g.fillPath (path);
        }
    };

    Session& session_;
    ActionTarget& target_;
    BigButton play_ { "Play", icons::Kind::play }, record_ { "Record", icons::Kind::record };
    IconButton stop_ { "To start", icons::Kind::rewind }, cycle_ { "Cycle", icons::Kind::cycle }, undo_ { "Undo", icons::Kind::undo };
    bool onRight_ = false;
};

} // namespace pd
