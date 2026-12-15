#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

namespace pd::ui
{

/** 스스로 누르기·길게 누르기·끌기를 받는 바탕 (트랙 헤더 등). 그 위 작은 부품의 터치 자리가 바탕을 덮어도
    짧게 톡 친 것만 부품에 가고, 길게 누르기·끌기는 바탕이 받는다. */
struct GestureSurface
{
    virtual ~GestureSurface() = default;
    /** 바탕이 시작한 몸짓을 없던 일로 (톡이 부품 것이었을 때). */
    virtual void cancelPointerGesture() = 0;
};

/** 작은 단추 · 슬라이더 둘레의 보이지 않는 터치 자리.

    실기기(Lenovo Tab P12) 실측에서 M · S 5.4mm, 트랙 볼륨 높이 3.2mm, 도구 막대 5.4~6.3mm 로
    손가락 최소(약 7mm = 44~48dp)보다 작았다. 모양은 그대로 두고, 그 부품 바로 뒤에 48dp 가 되게 넓힌
    투명 부품을 깔아 거기 닿은 터치를 그 부품에 넘긴다 (위치는 부품 안으로 당긴다: 가로 슬라이더는 x 그대로).
    부품끼리 겹치면 앞에 있는 쪽이 이긴다. 부모 밖으로는 넓히지 않는다.
    안드로이드 JUCE 의 논리 픽셀 1 = 1dp. */
class TouchMargin : public juce::Component, private juce::ComponentListener
{
public:
    static constexpr int targetSize = 48;

    explicit TouchMargin (juce::Component& target) : target_ (&target)
    {
        setName ("TouchMargin");
        setAccessible (false);
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
        target.addComponentListener (this);
    }

    ~TouchMargin() override
    {
        if (target_ != nullptr)
            target_->removeComponentListener (this);
    }

    juce::Component* target() const { return target_.getComponent(); }

    /** 넓힐 만한 부품인지: 보이고 누를 수 있는 단추 · 슬라이더 · 콤보, 48dp 보다 작은 것 */
    static bool wants (juce::Component& c)
    {
        if (c.getProperties().contains ("pdTouchMargin") || c.getProperties().contains ("pdNoTouchMargin"))
            return false;
        if (dynamic_cast<juce::Button*> (&c) == nullptr && dynamic_cast<juce::Slider*> (&c) == nullptr && dynamic_cast<juce::ComboBox*> (&c) == nullptr)
            return false;
        if (c.getParentComponent() == nullptr || dynamic_cast<juce::AlertWindow*> (c.getParentComponent()) != nullptr)
            return false;
        // 플러그인 화면(VitaRM · OB-Xf · Dexed …)은 그 플러그인의 배치 그대로: 촘촘한 노브 사이를 건드리지 않는다
        if (dynamic_cast<juce::AudioProcessorEditor*> (&c) != nullptr || c.findParentComponentOfClass<juce::AudioProcessorEditor>() != nullptr)
            return false;
        return c.getWidth() < targetSize || c.getHeight() < targetSize;
    }

    /** root 아래 모든 작은 부품에 붙인다 (이미 붙은 것은 건너뛴다). 새로 생긴 부품을 위해 가끔 다시 부른다. */
    static int installAll (juce::Component& root)
    {
        int added = 0;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (dynamic_cast<TouchMargin*> (&c) != nullptr)
                return;
            if (! c.isVisible())
                return; // 숨은 부품과 그 안은 건너뛴다 (보이게 되면 다음 훑기에서 붙는다)
            if (wants (c))
            {
                c.getProperties().set ("pdTouchMargin", true);
                auto* margin = new TouchMargin (c); // 부품이 지워질 때 스스로 지운다
                margin->attach();
                ++added;
            }
            // 자식 목록이 바뀌어도 되게 복사해서
            const auto children = c.getChildren();
            for (auto* child : children)
                walk (*child);
        };
        walk (root);
        return added;
    }

    /** 이 부품에 닿는 터치 자리 (넓힌 자리, 부모 좌표). 없으면 부품 그대로. */
    static juce::Rectangle<int> touchBoundsOf (juce::Component& c)
    {
        if (auto* parent = c.getParentComponent())
            for (auto* child : parent->getChildren())
                if (auto* m = dynamic_cast<TouchMargin*> (child); m != nullptr && m->target() == &c && m->isVisible())
                    return m->getBounds().getUnion (c.getBounds());
        return c.getBounds();
    }

    /** 손가락 아래에 진짜 단추 · 슬라이더가 있으면 그쪽이 이긴다 (겹친 순서와 상관없이: 옆 부품을 가로채지 않게). */
    bool hitTest (int x, int y) override
    {
        auto* parent = getParentComponent();
        if (parent == nullptr)
            return false;
        const auto p = getPosition() + juce::Point<int> (x, y);
        for (auto* sibling : parent->getChildren())
        {
            if (sibling == this || sibling == target_.getComponent() || dynamic_cast<TouchMargin*> (sibling) != nullptr
                || ! sibling->isVisible() || ! sibling->getBounds().contains (p))
                continue;
            auto* under = sibling->getComponentAt (p - sibling->getPosition());
            if (under != nullptr && (dynamic_cast<juce::Button*> (under) != nullptr || dynamic_cast<juce::Slider*> (under) != nullptr
                                     || dynamic_cast<juce::ComboBox*> (under) != nullptr || dynamic_cast<juce::TextEditor*> (under) != nullptr))
                return false;
        }
        return true;
    }

    // 터치를 부품에 넘긴다. 바탕이 GestureSurface 면: 바탕이 먼저 받고, 짧은 톡만 부품 것 (단추),
    // 슬라이더는 그 방향으로 끌 때만 슬라이더 것. 나머지(길게 누르기 · 스크롤 · 순서 바꾸기)는 바탕 것.
    void mouseDown (const juce::MouseEvent& e) override
    {
        surface_ = dynamic_cast<GestureSurface*> (getParentComponent());
        if (surface_ == nullptr)
        {
            mode_ = Mode::target;
            forward (e, &juce::Component::mouseDown);
            return;
        }
        mode_ = Mode::pending;
        down_.reset();
        down_.emplace (e);
        downTime_ = juce::Time::getMillisecondCounter();
        toParent (e, &juce::Component::mouseDown);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode_ == Mode::pending)
        {
            const auto d = e.position - down_->position;
            const auto held = juce::Time::getMillisecondCounter() - downTime_ >= (juce::uint32) holdMs;
            if (! held && d.getDistanceFromOrigin() > slop)
            {
                auto* slider = dynamic_cast<juce::Slider*> (target_.getComponent());
                const auto alongSlider = slider != nullptr
                    && (slider->isHorizontal() ? std::abs (d.x) > std::abs (d.y) * 1.2f
                                               : slider->isVertical() ? std::abs (d.y) > std::abs (d.x) * 1.2f : true);
                if (alongSlider)
                {
                    cancelParent (e);
                    mode_ = Mode::target;
                    forward (*down_, &juce::Component::mouseDown);
                }
                else
                    mode_ = Mode::parent;
            }
            else if (held)
                mode_ = Mode::parent;
        }
        if (mode_ == Mode::target)
            forward (e, &juce::Component::mouseDrag);
        else
            toParent (e, &juce::Component::mouseDrag);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (mode_ == Mode::pending)
        {
            const auto quick = juce::Time::getMillisecondCounter() - downTime_ < (juce::uint32) holdMs;
            const auto isTap = quick && (e.position - down_->position).getDistanceFromOrigin() <= slop;
            // 단추 · 콤보는 톡이면 그 부품 것. 슬라이더는 톡으로 값이 튀지 않게 바탕 것 (트랙 고르기)
            if (isTap && dynamic_cast<juce::Slider*> (target_.getComponent()) == nullptr)
            {
                cancelParent (e);
                forward (*down_, &juce::Component::mouseDown);
                forward (e, &juce::Component::mouseUp);
                mode_ = Mode::target;
                return;
            }
            mode_ = Mode::parent;
        }
        if (mode_ == Mode::target)
            forward (e, &juce::Component::mouseUp);
        else
            toParent (e, &juce::Component::mouseUp);
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (mode_ == Mode::target)
            forward (e, &juce::Component::mouseDoubleClick);
        else
            toParent (e, &juce::Component::mouseDoubleClick);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (auto* t = target_.getComponent())
            t->mouseWheelMove (e.getEventRelativeTo (t), w);
    }

private:
    void attach()
    {
        auto* t = target_.getComponent();
        auto* parent = t != nullptr ? t->getParentComponent() : nullptr;
        if (parent == nullptr)
            return;
        // 부품 바로 뒤에: 부품 자체와 그 앞의 것들이 먼저 터치를 받는다
        parent->addChildComponent (this, parent->getIndexOfChildComponent (t));
        sync();
    }

    void sync()
    {
        auto* t = target_.getComponent();
        auto* parent = getParentComponent();
        if (t == nullptr || parent == nullptr || t->getParentComponent() != parent)
        {
            setVisible (false);
            return;
        }
        const auto b = t->getBounds();
        const auto growX = juce::jmax (0, (targetSize - b.getWidth() + 1) / 2), growY = juce::jmax (0, (targetSize - b.getHeight() + 1) / 2);
        setBounds (b.expanded (growX, growY).getIntersection (parent->getLocalBounds()));
        setVisible (t->isVisible() && (growX > 0 || growY > 0));
        setInterceptsMouseClicks (t->isEnabled(), false);
    }

    void forward (const juce::MouseEvent& e, void (juce::Component::*fn) (const juce::MouseEvent&))
    {
        auto* t = target_.getComponent();
        if (t == nullptr || ! t->isEnabled() || ! t->isVisible())
            return;
        auto rel = e.getEventRelativeTo (t);
        const auto inside = t->getLocalBounds().toFloat().reduced (1.0f);
        const auto p = rel.position;
        const juce::Point<float> clamped { juce::jlimit (inside.getX(), juce::jmax (inside.getX(), inside.getRight()), p.x),
                                           juce::jlimit (inside.getY(), juce::jmax (inside.getY(), inside.getBottom()), p.y) };
        (t->*fn) (rel.withNewPosition (clamped));
    }

    void componentMovedOrResized (juce::Component&, bool, bool) override { sync(); }
    void componentVisibilityChanged (juce::Component&) override { sync(); }
    void componentEnablementChanged (juce::Component&) override { sync(); }
    void componentParentHierarchyChanged (juce::Component&) override { sync(); }
    void componentBeingDeleted (juce::Component& c) override
    {
        c.removeComponentListener (this);
        target_ = nullptr;
        setVisible (false);
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<TouchMargin> (this)] { delete self.getComponent(); });
    }

    void toParent (const juce::MouseEvent& e, void (juce::Component::*fn) (const juce::MouseEvent&))
    {
        if (auto* parent = getParentComponent())
            (parent->*fn) (e.getEventRelativeTo (parent));
    }

    void cancelParent (const juce::MouseEvent& e)
    {
        // 바탕의 몸짓을 지우고 그 손가락은 끝난 것으로 (떼기를 보내도 아무 일 없게)
        if (surface_ != nullptr)
        {
            surface_->cancelPointerGesture();
            toParent (e, &juce::Component::mouseUp);
        }
    }

    enum class Mode { target, parent, pending };
    static constexpr int holdMs = 350;    // 이보다 오래 누르면 톡이 아니다 (바탕의 길게 누르기는 450ms)
    static constexpr float slop = 10.0f;
    Mode mode_ = Mode::target;
    GestureSurface* surface_ = nullptr;
    std::optional<juce::MouseEvent> down_;
    juce::uint32 downTime_ = 0;

    juce::Component::SafePointer<juce::Component> target_;
};

} // namespace pd::ui
