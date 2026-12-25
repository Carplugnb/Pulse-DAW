#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "TouchMargin.h"

namespace pd::ui
{

/** 목록을 손가락으로 밀 때 그 자리의 단추가 눌리지 않게 한다.

    JUCE 의 스크롤하는 칸(Viewport)은 내용이 손가락을 따라 움직이므로, 단추 위에서 밀기 시작하면 손을 뗄 때도 단추가 손가락 밑에 있다.
    그래서 밀었을 뿐인데 스위치가 바뀌거나 단추가 눌렸다. 밀리는 방향으로 8 픽셀 넘게 움직였으면 누르던 것을 없던 일로 한다
    (안드로이드의 기준과 같다). 손을 뗄 때까지 scrolling (e) 가 참이라, 스스로 mouseUp 을 받는 부품은 이것을 보고 그만둔다. */
class ScrollGuard : private juce::MouseListener
{
public:
    ScrollGuard() { juce::Desktop::getInstance().addGlobalMouseListener (this); }
    ~ScrollGuard() override
    {
        if (auto* desktop = juce::Desktop::getInstanceWithoutCreating())
            desktop->removeGlobalMouseListener (this);
    }

    /** 이 손가락이 무엇인가를 밀고 있었는지 */
    static bool scrolling (const juce::MouseEvent& e) { return (fingers() & bit (e)) != 0; }
    /** 지금 어느 손가락이든 밀고 있는지. 누르고 있으면 되풀이되는 단추(− · +)는 미는 동안에도 저절로 불린다 */
    static bool scrollingNow() { return fingers() != 0; }

private:
    static constexpr int slop = 8;
    static juce::uint32& fingers() { static juce::uint32 f = 0; return f; }
    static juce::uint32 bit (const juce::MouseEvent& e) { return 1u << (e.source.getIndex() & 31); }

    void mouseDown (const juce::MouseEvent& e) override { fingers() &= ~bit (e); }
    void mouseUp (const juce::MouseEvent& e) override { fingers() &= ~bit (e); } // 부품의 mouseUp 이 먼저 불린 다음이다
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! scrolling (e) && ! scrolls (e))
            return;
        fingers() |= bit (e);
        auto* pressed = e.eventComponent;
        if (auto* margin = dynamic_cast<TouchMargin*> (pressed))
            pressed = margin->target();
        if (auto* button = dynamic_cast<juce::Button*> (pressed); button != nullptr && button->isDown())
            button->setState (juce::Button::buttonNormal);
    }

    /** 이 손가락이 지금 어느 칸이든 밀고 있는지 */
    static bool scrolls (const juce::MouseEvent& e)
    {
        const auto moved = e.getOffsetFromDragStart();
        if (std::abs (moved.x) <= slop && std::abs (moved.y) <= slop)
            return false;
        for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
        {
            using Mode = juce::Viewport::ScrollOnDragMode;
            if (auto* view = dynamic_cast<juce::Viewport*> (c); view != nullptr
                && (view->getScrollOnDragMode() == Mode::all || (view->getScrollOnDragMode() == Mode::nonHover && ! e.source.canHover())))
                return (std::abs (moved.y) > slop && view->canScrollVertically()) || (std::abs (moved.x) > slop && view->canScrollHorizontally());
            if (c->getViewportIgnoreDragFlag())
                return false; // 노브처럼 끄는 것이 제 일인 부품
        }
        return false;
    }

    JUCE_DECLARE_NON_COPYABLE (ScrollGuard)
};

} // namespace pd::ui
