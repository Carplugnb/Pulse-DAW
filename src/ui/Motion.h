#pragma once
#include "Components.h"
#include "Theme.h"

/** 움직임 공통 부품.
    - Tween: 값 하나를 정해진 시간 동안 감속 곡선으로 옮긴다 (패널 열기·닫기, 나타나기).
    - RippleLayer: 눌린 버튼 위에 퍼지는 물결 (Material 3 상태 레이어). 버튼마다 그리는 코드를 고치지 않고 화면 맨 위 한 장에서 그린다.
    - popIn: 메뉴처럼 새로 뜨는 부품을 살짝 커지며 나타나게 한다.
    자동 검사(ui::animationsEnabled() == false)에서는 모두 바로 끝난다. */
namespace pd::ui
{
/** Material 3 "emphasized decelerate"에 가까운 곡선: 빠르게 나와서 길게 멈춘다. */
inline float easeOutQuart (float t)
{
    t = juce::jlimit (0.0f, 1.0f, t);
    const auto u = 1.0f - t;
    return 1.0f - u * u * u * u;
}

/** 들어갈 때(닫힐 때)는 가속: 빨리 사라진다. */
inline float easeInCubic (float t)
{
    t = juce::jlimit (0.0f, 1.0f, t);
    return t * t * t;
}

class Tween : private juce::Timer
{
public:
    /** 값이 바뀔 때마다 (끝났을 때 포함). */
    std::function<void()> onUpdate;
    /** 목표에 다다랐을 때 한 번. */
    std::function<void()> onFinish;

    explicit Tween (float initial = 0.0f) : value_ (initial), from_ (initial), to_ (initial) {}
    ~Tween() override { stopTimer(); }

    float get() const { return value_; }
    float target() const { return to_; }
    bool running() const { return isTimerRunning(); }

    /** 바로 그 값으로 (콜백 없이). */
    void snap (float v)
    {
        stopTimer();
        value_ = from_ = to_ = v;
    }

    /** 목표를 바꾼다. 움직임이 꺼져 있으면 바로 그 값이 되고 콜백은 부르지 않는다 (부른 쪽이 이어서 배치한다). */
    void set (float target, int durationMs = theme::motion::normal)
    {
        if (! animationsEnabled() || durationMs <= 0)
        {
            snap (target);
            return;
        }
        if (juce::approximatelyEqual (target, to_) && (isTimerRunning() || juce::approximatelyEqual (value_, target)))
            return;

        from_ = value_;
        to_ = target;
        durationMs_ = durationMs;
        startMs_ = juce::Time::getMillisecondCounterHiRes();
        startTimer (7); // 120~144Hz 화면까지: 그리기는 화면 주사율에 맞춰 묶인다
    }

private:
    void timerCallback() override
    {
        const auto t = (float) ((juce::Time::getMillisecondCounterHiRes() - startMs_) / (double) durationMs_);
        const auto opening = to_ > from_;
        const auto k = opening ? easeOutQuart (t) : theme::motion::ease (t);
        value_ = from_ + (to_ - from_) * k;
        const auto done = t >= 1.0f;
        if (done)
        {
            value_ = to_;
            stopTimer();
        }
        if (onUpdate)
            onUpdate();
        if (done && onFinish)
            onFinish();
    }

    float value_, from_, to_;
    int durationMs_ = theme::motion::normal;
    double startMs_ = 0.0;
};

//==============================================================================
/** 눌린 버튼 위의 물결. MainComponent 맨 위에 한 장 올려 두면 그 안의 모든 juce::Button 에 적용된다. */
class RippleLayer : public juce::Component, private juce::Timer
{
public:
    RippleLayer()
    {
        setInterceptsMouseClicks (false, false);
        setAlwaysOnTop (true);
        juce::Desktop::getInstance().addGlobalMouseListener (&listener_);
        listener_.owner = this;
    }

    ~RippleLayer() override { juce::Desktop::getInstance().removeGlobalMouseListener (&listener_); }

    void paint (juce::Graphics& g) override
    {
        if (target_ == nullptr || ! target_->isShowing())
            return;

        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto grow = easeOutQuart ((float) ((now - downMs_) / 320.0));
        const auto fade = released_ ? 1.0f - juce::jlimit (0.0f, 1.0f, (float) ((now - upMs_) / 220.0)) : 1.0f;
        if (fade <= 0.0f)
            return;

        const auto b = getLocalArea (target_.getComponent(), target_->getLocalBounds()).toFloat();
        const auto radius = juce::jmin (b.getHeight() * 0.5f, b.getWidth() * 0.5f, cornerFor (*target_));
        juce::Path shape;
        shape.addRoundedRectangle (b.reduced (1.0f), radius);
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (shape);

        const auto centre = b.getPosition() + origin_;
        const auto reach = juce::jmax (centre.getDistanceFrom (b.getTopLeft()), centre.getDistanceFrom (b.getTopRight()),
                                       centre.getDistanceFrom (b.getBottomLeft()), centre.getDistanceFrom (b.getBottomRight()));
        const auto r = juce::jmap (grow, juce::jmin (b.getHeight(), b.getWidth()) * 0.35f, reach + 2.0f);
        g.setColour (theme::text.withAlpha (0.14f * fade));
        g.fillEllipse (centre.x - r, centre.y - r, r * 2.0f, r * 2.0f);
    }

    /** 검사용. */
    bool activeForTest() const { return target_ != nullptr; }

private:
    struct Listener : juce::MouseListener
    {
        RippleLayer* owner = nullptr;
        void mouseDown (const juce::MouseEvent& e) override { owner->pressed (e); }
        void mouseUp (const juce::MouseEvent&) override { owner->lifted(); }
    };

    static float cornerFor (const juce::Component& c)
    {
        // 알약 모양 버튼이 대부분이고, 큰 카드형 버튼은 모서리 16
        return c.getHeight() <= 64 ? 100.0f : theme::corner::card;
    }

    void pressed (const juce::MouseEvent& e)
    {
        if (! animationsEnabled() || getParentComponent() == nullptr)
            return;

        // 눌린 곳에서 위로 올라가며 버튼을 찾는다 (버튼 안의 글자·아이콘을 눌러도)
        juce::Component* c = e.eventComponent;
        while (c != nullptr && dynamic_cast<juce::Button*> (c) == nullptr)
            c = c->getParentComponent();
        if (c == nullptr || ! c->isEnabled() || ! getParentComponent()->isParentOf (c))
            return;

        repaintTarget();
        target_ = c;
        origin_ = e.getEventRelativeTo (c).position;
        downMs_ = juce::Time::getMillisecondCounterHiRes();
        released_ = false;
        startTimer (7);
    }

    void lifted()
    {
        if (target_ == nullptr || released_)
            return;
        released_ = true;
        // 아주 짧게 눌러도 물결이 보이도록: 퍼지는 시간을 조금은 채운 뒤에 사라지기 시작한다
        upMs_ = juce::jmax (juce::Time::getMillisecondCounterHiRes(), downMs_ + 110.0);
    }

    void repaintTarget()
    {
        if (target_ != nullptr)
            repaint (getLocalArea (target_.getComponent(), target_->getLocalBounds()).expanded (2));
    }

    void timerCallback() override
    {
        if (target_ == nullptr)
        {
            stopTimer();
            return;
        }
        repaintTarget();
        if (released_ && juce::Time::getMillisecondCounterHiRes() - upMs_ > 230.0)
        {
            target_ = nullptr;
            stopTimer();
        }
    }

    Listener listener_;
    juce::Component::SafePointer<juce::Component> target_;
    juce::Point<float> origin_;
    double downMs_ = 0.0, upMs_ = 0.0;
    bool released_ = false;
};

//==============================================================================
/** 새로 뜨는 부품(메뉴 등)을 위쪽을 축으로 살짝 커지며 또렷해지게 한다. 끝나면 스스로 없어진다. */
inline void popIn (juce::Component& c, int durationMs = 140)
{
    if (! animationsEnabled())
        return;

    struct Run : juce::Timer
    {
        juce::Component::SafePointer<juce::Component> comp;
        double start = juce::Time::getMillisecondCounterHiRes();
        int ms = 140;

        void timerCallback() override
        {
            if (comp == nullptr)
            {
                stopTimer();
                delete this;
                return;
            }
            const auto t = (float) ((juce::Time::getMillisecondCounterHiRes() - start) / (double) ms);
            const auto k = easeOutQuart (t);
            comp->setAlpha (juce::jlimit (0.0f, 1.0f, t * 2.5f));
            const auto scale = 0.94f + 0.06f * k;
            const auto pivot = comp->getBounds().toFloat().getCentre().withY ((float) comp->getY());
            comp->setTransform (t >= 1.0f ? juce::AffineTransform() : juce::AffineTransform::scale (scale, scale, pivot.x, pivot.y));
            if (t >= 1.0f)
            {
                comp->setAlpha (1.0f);
                stopTimer();
                delete this;
            }
        }
    };

    auto* run = new Run();
    run->comp = &c;
    run->ms = durationMs;
    c.setAlpha (0.0f);
    run->startTimer (7);
}
} // namespace pd::ui
