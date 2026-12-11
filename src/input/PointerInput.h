#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include "../ui/Haptics.h"

namespace pd
{

enum class PointerKind { mouse, touch, pen };

struct PointerEvent
{
    juce::Point<float> pos;
    PointerKind kind = PointerKind::mouse;
    juce::ModifierKeys mods;
    int clicks = 1; // 더블클릭 / 더블탭이면 2
};

/** 마우스/터치/펜 원시 입력을 편집기가 쓰기 좋은 형태로 정리해 준다.

      우클릭            = 길게 누르기      -> contextRequested
      휠 / Shift+휠     = 두 손가락 드래그 -> panZoom (이동)
      Ctrl+휠 / Alt+휠  = 핀치             -> panZoom (확대)
      호버              (마우스·펜만)      -> pointerHover

    컴포넌트는 자기 mouse* 콜백을 그대로 이 클래스에 넘기기만 하면 된다.
    테스트에서는 down / drag / up 을 직접 불러 터치를 흉내 낼 수 있다. */
class PointerInput : private juce::Timer
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void pointerDown (const PointerEvent&) {}
        virtual void pointerDrag (const PointerEvent&) {}
        virtual void pointerUp (const PointerEvent&) {}
        /** 진행 중이던 드래그를 없던 일로 돌려야 할 때 (두 번째 손가락, 길게 누르기). */
        virtual void pointerCancel() {}
        virtual void pointerHover (const PointerEvent&) {}
        /** 손가락·버튼이 모두 떨어졌을 때 항상 한 번 (길게 누르기 뒤에도). 미리듣기 끄기 등에 쓴다. */
        virtual void pointerFinished() {}
        virtual void contextRequested (const PointerEvent&) {}
        /** deltaPx: 내용이 움직여야 하는 픽셀 양. scale: 1보다 크면 확대. */
        virtual void panZoom (juce::Point<float> /*centre*/, juce::Point<float> /*deltaPx*/, float /*scaleX*/, float /*scaleY*/) {}
    };

    explicit PointerInput (Listener& l) : listener_ (l) {}

    static constexpr int longPressMs = 450;

    static PointerKind kindOf (const juce::MouseEvent& e)
    {
        if (e.source.isTouch()) return PointerKind::touch;
        if (e.source.isPen())   return PointerKind::pen;
        return PointerKind::mouse;
    }

    static PointerEvent toEvent (const juce::MouseEvent& e)
    {
        return { e.position, kindOf (e), e.mods, e.getNumberOfClicks() };
    }

    // ---- 컴포넌트의 mouse* 콜백에서 그대로 넘긴다 ----
    void mouseDown (const juce::MouseEvent& e)  { down (e.source.getIndex(), toEvent (e)); }
    void mouseDrag (const juce::MouseEvent& e)  { drag (e.source.getIndex(), toEvent (e)); }
    void mouseUp (const juce::MouseEvent& e)    { up (e.source.getIndex(), toEvent (e)); }

    void mouseMove (const juce::MouseEvent& e)
    {
        if (kindOf (e) != PointerKind::touch)
            listener_.pointerHover (toEvent (e));
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        wheel (e.position, e.mods, w.deltaX, w.deltaY);
    }

    /** 트랙패드 핀치 (지원하는 플랫폼에서만 들어온다). */
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
    {
        listener_.panZoom (e.position, {}, scaleFactor, 1.0f);
    }

    // ---- 장치와 무관한 핵심 처리 ----
    void down (int index, const PointerEvent& ev)
    {
        if (ev.kind != PointerKind::touch)
        {
            if (ev.mods.isPopupMenu())
            {
                swallowed_ = true;
                listener_.contextRequested (ev);
                return;
            }

            swallowed_ = false;
            listener_.pointerDown (ev);
            return;
        }

        touches_[index] = ev.pos;

        if (touches_.size() == 1)
        {
            swallowed_ = false;
            primaryIndex_ = index;
            pressStart_ = ev;
            startTimer (longPressMs);
            listener_.pointerDown (ev);
        }
        else if (touches_.size() == 2)
        {
            stopTimer();
            if (! swallowed_)
                listener_.pointerCancel();

            swallowed_ = true;
            rememberPinch();
        }
    }

    void drag (int index, const PointerEvent& ev)
    {
        if (ev.kind == PointerKind::touch)
        {
            if (auto it = touches_.find (index); it != touches_.end())
                it->second = ev.pos;

            if (touches_.size() >= 2)
            {
                updatePinch();
                return;
            }

            if (index != primaryIndex_)
                return;

            if (ev.pos.getDistanceFrom (pressStart_.pos) > touchSlop)
                stopTimer();
        }

        if (! swallowed_)
            listener_.pointerDrag (ev);
    }

    void up (int index, const PointerEvent& ev)
    {
        if (ev.kind == PointerKind::touch)
        {
            stopTimer();
            touches_.erase (index);

            if (touches_.size() == 1)
                return; // 핀치가 끝난 뒤 남은 손가락은 무시 (그 손가락이 떨어질 때 끝난다)

            if (! touches_.empty())
            {
                rememberPinch();
                return;
            }
        }

        if (! swallowed_)
            listener_.pointerUp (ev);

        swallowed_ = false;
        listener_.pointerFinished();
    }

    void wheel (juce::Point<float> pos, juce::ModifierKeys mods, float deltaX, float deltaY)
    {
        const auto zoomStep = std::pow (1.0025f, deltaY * 256.0f);

        if (mods.isCommandDown() || mods.isCtrlDown())
            listener_.panZoom (pos, {}, zoomStep, 1.0f);
        else if (mods.isAltDown())
            listener_.panZoom (pos, {}, 1.0f, zoomStep);
        else if (mods.isShiftDown() && juce::approximatelyEqual (deltaX, 0.0f))
            listener_.panZoom (pos, { deltaY * wheelPixels, 0.0f }, 1.0f, 1.0f);
        else
            listener_.panZoom (pos, { deltaX * wheelPixels, deltaY * wheelPixels }, 1.0f, 1.0f);
    }

    /** 터치는 손가락이 굵으니 잡는 범위를 넓게 준다. */
    static float grabMargin (PointerKind kind) { return kind == PointerKind::touch ? 18.0f : 7.0f; }

private:
    static constexpr float touchSlop = 10.0f;
    static constexpr float wheelPixels = 240.0f;

    void timerCallback() override
    {
        stopTimer();

        if (touches_.size() == 1 && ! swallowed_)
        {
            swallowed_ = true;
            haptics::heavy(); // 길게 누르기가 걸렸다는 손끝 신호
            listener_.pointerCancel();
            listener_.contextRequested (pressStart_);
        }
    }

    juce::Point<float> centroid() const
    {
        juce::Point<float> sum;
        for (const auto& t : touches_)
            sum += t.second;
        return sum / (float) touches_.size();
    }

    juce::Point<float> spread() const
    {
        // 두 손가락의 가로·세로 간격. 축별로 따로 확대할 수 있게 나눠서 본다.
        const auto a = touches_.begin()->second;
        const auto b = std::next (touches_.begin())->second;
        return { std::abs (a.x - b.x), std::abs (a.y - b.y) };
    }

    void rememberPinch()
    {
        if (touches_.size() < 2)
            return;

        lastCentroid_ = centroid();
        lastSpread_ = spread();
    }

    void updatePinch()
    {
        const auto c = centroid();
        const auto s = spread();
        const auto ratio = [] (float now, float before)
        {
            // 간격이 너무 좁은 축은 값이 튀므로 확대하지 않는다.
            return (now > 40.0f && before > 40.0f) ? now / before : 1.0f;
        };

        listener_.panZoom (c, c - lastCentroid_, ratio (s.x, lastSpread_.x), ratio (s.y, lastSpread_.y));
        lastCentroid_ = c;
        lastSpread_ = s;
    }

    Listener& listener_;
    std::map<int, juce::Point<float>> touches_;
    int primaryIndex_ = 0;
    bool swallowed_ = false;
    PointerEvent pressStart_;
    juce::Point<float> lastCentroid_, lastSpread_;
};

} // namespace pd
