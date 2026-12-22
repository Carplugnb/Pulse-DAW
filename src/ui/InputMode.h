#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

namespace pd
{

/** 터치·마우스·키보드 중 무엇으로 쓰는지 보고 화면을 맞춘다.

    - 마우스: 마우스만 1분 넘게 쓰면 (그동안 화면을 손가락으로 안 만지면) 촘촘한 크기로 바뀐다.
      마우스가 있어도 손가락이 편할 때가 있으니, 손가락으로 만지면 다시 손가락 크기로 (손을 뗀 뒤에, 손 밑에서
      화면이 움직이지 않게). 큰 화면은 원래 촘촘하다.
    - 키보드: 단축키를 쓰면 엄지 막대·아래 재생 줄 같은 퀵바를 접는다. 화면을 손가락으로 만지면 다시 펼친다.
    - 바뀌는 것은 모두 짧게 감속하며 움직인다 (motion::normal). */
class InputModeTracker : private juce::MouseListener, private juce::Timer
{
public:
    InputModeTracker() { juce::Desktop::getInstance().addGlobalMouseListener (this); }
    ~InputModeTracker() override { juce::Desktop::getInstance().removeGlobalMouseListener (this); }

    /** 화면 크기·퀵바가 움직이는 동안 매 프레임 불린다 (다시 배치하라고). */
    std::function<void()> onLayoutChange;

    /** 설정 "입력 방식에 맞추기" */
    void setEnabled (bool on)
    {
        // 화면이 1초마다 설정값으로 부른다. 바뀐 때만 움직인다
        // (전에는 꺼 둔 동안 매초 전환을 새로 시작해서, 가만히 있어도 화면 전체를 1초에 12번 다시 배치하고 그렸다)
        if (std::exchange (enabled_, on) == on)
            return;
        if (! on)
        {
            pointerTarget_ = 0.0f;
            quickBarHideTarget_ = 0.0f;
            startAnimating();
        }
    }

    /** 퀵바(엄지 막대·폰 아래 재생 줄)를 접은 정도 (0 = 다 보임, 1 = 접힘). */
    float quickBarHide() const { return quickBarHide_; }

    /** 키보드 단축키를 썼다 (MainComponent::keyPressed가 처리했을 때). */
    void noteKeyboardShortcut()
    {
        if (! enabled_ || quickBarHideTarget_ >= 1.0f)
            return;
        quickBarHideTarget_ = 1.0f;
        startAnimating();
    }

    /** 1초마다 (MainComponent 타이머): 마우스만 오래 썼으면 촘촘하게. */
    void tick()
    {
        if (! enabled_)
            return;
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto usingMouse = lastMouseMs_ > 0.0 && now - lastMouseMs_ < 5000.0;
        const auto noTouch = lastTouchMs_ <= 0.0 || now - lastTouchMs_ > touchQuietMs;
        if (usingMouse && noTouch && pointerTarget_ < 1.0f && ! touchDown_)
        {
            pointerTarget_ = 1.0f;
            startAnimating();
        }
    }

    // ---- 시험용 ----
    void simulateMouse() { lastMouseMs_ = juce::Time::getMillisecondCounterHiRes(); }
    void simulateTouch() { noteTouch (true); noteTouch (false); }
    void forgetTouchForTesting() { lastTouchMs_ = 0.0; }
    void finishAnimationForTesting()
    {
        theme::density::pointerWeight() = pointerTarget_;
        quickBarHide_ = quickBarHideTarget_;
        stopTimer();
        if (onLayoutChange)
            onLayoutChange();
    }

    static constexpr double touchQuietMs = 60000.0;

private:
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.source.isTouch() || e.source.isPen())
            noteTouch (true);
        else
            lastMouseMs_ = juce::Time::getMillisecondCounterHiRes();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.source.isTouch() || e.source.isPen())
            noteTouch (false);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (e.source.isMouse())
            lastMouseMs_ = juce::Time::getMillisecondCounterHiRes();
    }

    void noteTouch (bool down)
    {
        touchDown_ = down;
        lastTouchMs_ = juce::Time::getMillisecondCounterHiRes();
        if (! enabled_)
            return;
        // 손을 뗀 뒤에 바꾼다 (손가락 밑에서 화면이 움직이지 않게)
        if (! down && (pointerTarget_ > 0.0f || quickBarHideTarget_ > 0.0f))
        {
            pointerTarget_ = 0.0f;
            quickBarHideTarget_ = 0.0f;
            startAnimating();
        }
    }

    void startAnimating()
    {
        if (! isTimerRunning() && juce::approximatelyEqual (theme::density::pointerWeight(), pointerTarget_)
            && juce::approximatelyEqual (quickBarHide_, quickBarHideTarget_))
            return; // 이미 그 모양이다
        animStart_ = juce::Time::getMillisecondCounterHiRes();
        fromPointer_ = theme::density::pointerWeight();
        fromQuick_ = quickBarHide_;
        startTimerHz (60);
    }

    void timerCallback() override
    {
        const auto t = (float) ((juce::Time::getMillisecondCounterHiRes() - animStart_) / theme::motion::normal);
        const auto e = theme::motion::ease (t);
        theme::density::pointerWeight() = fromPointer_ + (pointerTarget_ - fromPointer_) * e;
        quickBarHide_ = fromQuick_ + (quickBarHideTarget_ - fromQuick_) * e;
        if (t >= 1.0f)
            stopTimer();
        if (onLayoutChange)
            onLayoutChange();
    }

    bool enabled_ = true, touchDown_ = false;
    double lastMouseMs_ = 0.0, lastTouchMs_ = 0.0, animStart_ = 0.0;
    float pointerTarget_ = 0.0f, fromPointer_ = 0.0f;
    float quickBarHide_ = 0.0f, quickBarHideTarget_ = 0.0f, fromQuick_ = 0.0f;
};

} // namespace pd
