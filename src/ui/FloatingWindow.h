#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "Icons.h"
#include "Haptics.h"

namespace pd::ui
{

/** 화면 위에 떠 있는 작은 창 (Splice 작게 띄우기 등).
    - 제목 막대를 잡고 옮기고, 오른쪽 아래 모서리로 크기를 바꾼다 (손가락·마우스 둘 다).
    - 접으면 제목 막대만 남는다. 붙이기 단추는 원래 자리로 날아가 돌아간다.
    - 열기·접기·붙이기는 감속 곡선으로 움직인다 (motion::ease). 창이 부모 밖으로 나가지 않게 붙잡는다. */
class FloatingWindow : public juce::Component, private juce::Timer
{
public:
    explicit FloatingWindow (const juce::String& title) : title_ (title)
    {
        setInterceptsMouseClicks (true, true);
        for (auto* b : { &collapse_, &dock_ })
            addAndMakeVisible (*b);
        collapse_.onClick = [this] { haptics::tick(); setCollapsed (! collapsed_); };
        dock_.onClick = [this] { haptics::click(); if (onDock) onDock(); };

        constrainer_.setMinimumSize (240, 200);
        corner_.setAlwaysOnTop (true);
        addAndMakeVisible (corner_);
        shadow_.setOwner (this);
    }

    ~FloatingWindow() override { setContent (nullptr); }

    /** 붙이기 단추를 눌렀을 때 (부른 쪽이 close()로 날려 보낸다). */
    std::function<void()> onDock;
    /** 돌아갈 자리가 없는 창 (영상): 붙이기 대신 닫기 */
    void setCloses()
    {
        dock_.setIcon (icons::Kind::close);
        dock_.setTooltip (juce::String::fromUTF8 ("닫기"));
    }

    /** 안에 넣을 화면 (빌려 쓴다: 붙일 때 원래 부모로 돌려준다). */
    void setContent (juce::Component* c)
    {
        if (content_ != nullptr && content_->getParentComponent() == this)
            removeChildComponent (content_);
        content_ = c;
        if (content_ != nullptr)
        {
            addAndMakeVisible (content_);
            corner_.toFront (false);
        }
        resized();
    }

    juce::Component* content() const { return content_; }
    bool collapsed() const { return collapsed_; }
    bool animating() const { return isTimerRunning(); }
    juce::Button& collapseButton() { return collapse_; }
    juce::Button& dockButton() { return dock_; }
    static int titleHeight() { return theme::density::pick (44, 36); }

    /** from(붙어 있던 자리)에서 to로 펼쳐지며 나타난다. */
    void open (juce::Rectangle<int> from, juce::Rectangle<int> to)
    {
        collapsed_ = false;
        expanded_ = clamp (to);
        setBounds (from);
        setAlpha (0.0f);
        setVisible (true);
        animateTo (expanded_, 1.0f, theme::motion::normal + 40, nullptr);
    }

    /** toward(돌아갈 자리)로 줄어들며 사라진 뒤 done. */
    void close (juce::Rectangle<int> toward, std::function<void()> done)
    {
        animateTo (toward, 0.0f, theme::motion::normal, std::move (done));
    }

    /** 접기: 제목 막대만 남는다 (창을 치우지 않고 아래 화면을 보기). */
    void setCollapsed (bool c)
    {
        if (c == collapsed_)
            return;
        if (c)
            expanded_ = getBounds();
        collapsed_ = c;
        collapse_.setIcon (c ? icons::Kind::chevronUp : icons::Kind::chevronDown);
        collapse_.setTooltip (c ? juce::String::fromUTF8 ("펼치기") : juce::String::fromUTF8 ("접기"));
        corner_.setVisible (! c);
        const auto target = c ? getBounds().withHeight (titleHeight()) : clamp (expanded_.withPosition (getPosition()));
        animateTo (target, 1.0f, theme::motion::normal, nullptr);
    }

    /** 부모 크기가 바뀌었을 때 (회전·접이식 펼침): 창을 안으로 끌어온다. */
    void keepInside()
    {
        if (animating() || getParentComponent() == nullptr)
            return;
        setBounds (clamp (getBounds()));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::surfaceHigh);
        g.fillRoundedRectangle (r, theme::corner::card);
        g.setColour (theme::outlineVariant);
        g.drawRoundedRectangle (r.reduced (0.5f), theme::corner::card, 1.0f);

        auto bar = getLocalBounds().removeFromTop (titleHeight());
        // 잡는 손잡이 (M3 drag handle)
        g.setColour (theme::outline.withAlpha (0.6f));
        g.fillRoundedRectangle (juce::Rectangle<float> (32.0f, 4.0f).withCentre ({ (float) bar.getCentreX(), (float) bar.getY() + 6.0f }), 2.0f);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label, true));
        g.drawText (title_, bar.withTrimmedLeft (theme::space::l).withTrimmedRight (titleHeight() * 2), juce::Justification::centredLeft);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (collapsed_)
            return;
        // 크기 바꾸는 모서리 표시 (빗금 세 줄)
        auto c = getLocalBounds().removeFromBottom (22).removeFromRight (22).toFloat().reduced (5.0f);
        g.setColour (theme::textDim.withAlpha (0.8f));
        for (int i = 0; i < 3; ++i)
        {
            const auto d = (float) i * 4.0f;
            g.drawLine (c.getRight() - d, c.getBottom(), c.getRight(), c.getBottom() - d, 1.4f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (titleHeight());
        const auto b = titleHeight();
        dock_.setBounds (bar.removeFromRight (b).reduced (4));
        collapse_.setBounds (bar.removeFromRight (b).reduced (4));
        if (content_ != nullptr)
        {
            content_->setVisible (! collapsed_ && r.getHeight() > 40);
            content_->setBounds (r.reduced (2, 0).withTrimmedBottom (corner::radiusInset));
        }
        // 모서리는 손가락에 맞게 넓게 잡힌다 (그림은 작게)
        corner_.setBounds (getLocalBounds().removeFromBottom (32).removeFromRight (32));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.y <= titleHeight() && ! animating())
        {
            dragging_ = true;
            dragger_.startDraggingComponent (this, e);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging_)
            dragger_.dragComponent (this, e, &constrainer_);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        dragging_ = false;
        if (! collapsed_)
            expanded_ = getBounds();
    }

    /** 제목 막대를 두 번 누르면 접기·펼치기. */
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (e.y <= titleHeight())
            setCollapsed (! collapsed_);
    }

    void parentHierarchyChanged() override { updateConstrainer(); }
    void parentSizeChanged() override { updateConstrainer(); keepInside(); }

private:
    struct corner { static constexpr int radiusInset = 10; };

    juce::Rectangle<int> clamp (juce::Rectangle<int> r) const
    {
        auto* p = getParentComponent();
        if (p == nullptr)
            return r;
        const auto area = p->getLocalBounds().reduced (theme::space::s);
        r.setSize (juce::jmin (r.getWidth(), area.getWidth()), juce::jmin (r.getHeight(), area.getHeight()));
        return r.constrainedWithin (area);
    }

    void updateConstrainer()
    {
        // 제목 막대가 늘 화면 안에 남도록 (밖으로 밀어도 잡을 데가 있게)
        constrainer_.setMinimumOnscreenAmounts (titleHeight(), 96, 96, 96);
        if (auto* p = getParentComponent())
            constrainer_.setMaximumSize (p->getWidth(), p->getHeight());
    }

    void animateTo (juce::Rectangle<int> target, float alpha, int ms, std::function<void()> done)
    {
        from_ = getBounds();
        to_ = target;
        fromAlpha_ = getAlpha();
        toAlpha_ = alpha;
        duration_ = juce::jmax (1, ms);
        start_ = juce::Time::getMillisecondCounterHiRes();
        done_ = std::move (done);
        startTimerHz (60);
        timerCallback();
    }

    void timerCallback() override
    {
        const auto t = (float) ((juce::Time::getMillisecondCounterHiRes() - start_) / duration_);
        const auto k = theme::motion::ease (t);
        const auto lerp = [k] (int a, int b) { return juce::roundToInt ((float) a + (float) (b - a) * k); };
        setBounds (lerp (from_.getX(), to_.getX()), lerp (from_.getY(), to_.getY()),
                   lerp (from_.getWidth(), to_.getWidth()), lerp (from_.getHeight(), to_.getHeight()));
        setAlpha (fromAlpha_ + (toAlpha_ - fromAlpha_) * k);
        if (t >= 1.0f)
        {
            stopTimer();
            setBounds (to_);
            setAlpha (toAlpha_);
            if (auto d = std::exchange (done_, nullptr))
                d();
        }
    }

    juce::String title_;
    juce::Component* content_ = nullptr;
    IconButton collapse_ { juce::String::fromUTF8 ("접기"), icons::Kind::chevronDown };
    IconButton dock_ { juce::String::fromUTF8 ("브라우저에 다시 붙이기"), icons::Kind::dock };
    juce::ComponentDragger dragger_;
    juce::ComponentBoundsConstrainer constrainer_;
    struct Corner : juce::ResizableCornerComponent
    {
        using juce::ResizableCornerComponent::ResizableCornerComponent;
        void paint (juce::Graphics&) override {} // 그림은 창이 그린다 (작게), 잡는 범위만 넓게
    };
    Corner corner_ { this, &constrainer_ };
    juce::DropShadower shadow_ { juce::DropShadow (juce::Colours::black.withAlpha (0.45f), 18, { 0, 6 }) };
    juce::Rectangle<int> expanded_, from_, to_;
    float fromAlpha_ = 1.0f, toAlpha_ = 1.0f;
    double start_ = 0.0;
    int duration_ = 1;
    bool collapsed_ = false, dragging_ = false;
    std::function<void()> done_;
};

} // namespace pd::ui
