#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include "../ui/Haptics.h"
#include "../ui/MenuRoute.h"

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
        /** 길게 누르기 (0.45초, 손은 아직 화면에) 또는 마우스 오른쪽 단추: 메뉴·삭제 등. 이 뒤의 끌기·떼기는 오지 않는다. */
        virtual void contextRequested (const PointerEvent&) {}
        /** 길게 누르기가 걸렸을 때 먼저 묻는다. true를 돌려주면 메뉴를 띄우지 않고 그 손가락으로 계속 끌 수 있다
            (빈 곳을 길게 눌러 범위 선택 등). 그 뒤 움직이지 않고 떼면 contextRequested가 온다. */
        virtual bool longPressBegan (const PointerEvent&) { return false; }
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
    void mouseDown (const juce::MouseEvent& e)
    {
        // 떼는 신호를 못 받은 손가락(시스템 제스처·다른 창이 가져감 등)이 남아 있으면, 다음 한 손가락이
        // 두 번째 손가락(핀치)으로 잘못 세어져 그 터치가 통째로 씹힌다. 실제로 눌려 있지 않은 것은 지운다.
        if (kindOf (e) == PointerKind::touch)
            pruneStaleTouches (e.source.getIndex());
        else
            pressedBy_ = e.source.getIndex();
        down (e.source.getIndex(), toEvent (e));
    }
    void mouseDrag (const juce::MouseEvent& e)  { drag (e.source.getIndex(), toEvent (e)); }
    void mouseUp (const juce::MouseEvent& e)
    {
        if (kindOf (e) != PointerKind::touch)
            pressedBy_ = -1;
        up (e.source.getIndex(), toEvent (e));
    }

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
            longArmed_ = false;
            menuOnUp_ = false;
            primaryIndex_ = index;
            pressStart_ = ev;
            startTimer (longPressMs);
            listener_.pointerDown (ev);
        }
        else if (touches_.size() == 2)
        {
            stopTimer();
            longArmed_ = false;
            menuOnUp_ = false; // 두 손가락이면 메뉴 대신 핀치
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

            const auto moved = ev.pos.getDistanceFrom (pressStart_.pos);
            if (moved > touchSlop)
                stopTimer(); // 길게 누르기 전에 움직이면 그냥 끌기
            // 길게 누른 뒤 메뉴를 기다리며 손끝이 조금 미끄러지는 건 봐 준다 (실기기에서 0.5초 넘게 누르면 1~2mm 는 흔하다)
            if (longArmed_ && moved > armedSlop)
                longArmed_ = false;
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

        if (menuOnUp_)
        {
            // 터치로 길게 눌러 메뉴: 손가락을 뗀 뒤에 띄운다. 누르는 동안 손끝 아래에 뜨면 JUCE 메뉴는 손끝의 작은 떨림을
            // 끌기로 보고 뗄 때 손끝 아래 항목(복제 등)을 눌러 버리거나 그냥 닫혀 버린다 (Y700 실기기에서 메뉴가 안 뜨는 것처럼 보였다)
            menuOnUp_ = false;
            swallowed_ = false;
            longArmed_ = false;
            requestContext (pressStart_);
            listener_.pointerFinished();
            return;
        }

        if (longArmed_ && ! swallowed_)
        {
            // 길게 누르고 그대로 뗐다 = 메뉴 (누르는 동안 메뉴가 떠서 끌기를 먹어 버리지 않게, 뗄 때 연다)
            longArmed_ = false;
            listener_.pointerCancel();
            requestContext (pressStart_);
        }
        else if (! swallowed_)
            listener_.pointerUp (ev);

        swallowed_ = false;
        longArmed_ = false;
        listener_.pointerFinished();
    }

    /** 길게 누르기 · 오른쪽 단추 메뉴. 손가락이면 그동안 연 메뉴가 세부 창으로 간다. */
    void requestContext (const PointerEvent& ev)
    {
        if (ev.kind == PointerKind::touch)
        {
            const ui::MenuRoute::ScopedTouch touch;
            listener_.contextRequested (ev);
        }
        else
            listener_.contextRequested (ev);
    }

    /** 지금 몸짓을 없던 일로: 이 손가락의 남은 끌기·떼기는 무시된다 (길게 누르기·메뉴도). */
    void cancelGesture()
    {
        stopTimer();
        longArmed_ = false;
        menuOnUp_ = false;
        if (! swallowed_)
            listener_.pointerCancel();
        swallowed_ = true;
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
    static constexpr float armedSlop = 24.0f;
    bool longArmed_ = false;
    bool menuOnUp_ = false;
    int pressedBy_ = -1; // 손가락이 아닌 것(마우스 · 펜)이 이 화면을 누르고 있으면 그 번호

    void pruneStaleTouches (int except)
    {
        for (auto it = touches_.begin(); it != touches_.end();)
        {
            auto* src = juce::Desktop::getInstance().getMouseSource (it->first);
            if (it->first != except && (src == nullptr || ! src->isDragging()))
                it = touches_.erase (it);
            else
                ++it;
        }
        if (touches_.empty())
            swallowed_ = false;
    }

public:
    /** 손가락(또는 마우스 단추 · 펜)으로 지금 누르고 있는지. 재생 위치를 따라 쪽을 넘기면 누르고 있던 것이 손가락 밑에서 바뀐다.
        (떼는 신호를 못 받고 남은 것은 세지 않는다) */
    bool held() const
    {
        const auto isDown = [] (int index) { auto* src = juce::Desktop::getInstance().getMouseSource (index); return src != nullptr && src->isDragging(); };
        for (const auto& t : touches_)
            if (isDown (t.first))
                return true;
        return pressedBy_ >= 0 && isDown (pressedBy_);
    }
    /** 시험용: 길게 누르기가 걸려 있는지 (뗄 때 메뉴). */
    bool longPressArmed() const { return longArmed_; }
    /** 시험용: 기억하고 있는 손가락 수. */
    int touchCount() const { return (int) touches_.size(); }
    /** 시험용: 떼는 신호 없이 사라진 손가락을 흉내 낸다. */
    void forgetToReleaseForTesting (int index, juce::Point<float> at) { touches_[index] = at; }
    void pruneStaleTouchesForTesting (int except) { pruneStaleTouches (except); }
private:
    static constexpr float wheelPixels = 240.0f;

    void timerCallback() override
    {
        stopTimer();

        if (touches_.size() == 1 && ! swallowed_)
        {
            haptics::heavy(); // 길게 누르기가 걸렸다는 손끝 신호
            if (listener_.longPressBegan (pressStart_))
            {
                longArmed_ = true; // 듣는 쪽이 이어서 끈다 (움직이지 않고 떼면 메뉴)
                return;
            }
            swallowed_ = true;
            listener_.pointerCancel();
            if (pressStart_.kind == PointerKind::touch && ui::MenuRoute::sheet == nullptr)
                menuOnUp_ = true; // JUCE 팝업 메뉴뿐이면 뗄 때 띄운다 (위 up 참고)
            else
                requestContext (pressStart_); // 세부 창은 누르는 동안 바로 뜬다 (뗀 손가락은 이 부품이 받아 버린다)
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
