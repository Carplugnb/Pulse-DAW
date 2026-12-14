#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace pd::ui
{

/** 손가락으로 길게 눌러 연 메뉴를 어디에 띄울지.

    JUCE 팝업 메뉴는 손가락 아래에 뜨면 손끝의 작은 떨림을 끌기로 보고, 뗄 때 손끝 아래 항목을 눌러 버리거나 닫힌다
    (Y700 실기기에서 리전 · 트랙을 길게 눌러도 메뉴가 안 뜨는 것처럼 보였다). 그래서 터치 길게 누르기 메뉴는
    앱이 정해 둔 큰 세부 창(시트)으로 띄운다. 마우스 오른쪽 단추는 그대로 팝업 메뉴. */
struct MenuRoute
{
    /** 손가락으로 길게 눌러 연 메뉴를 만드는 동안 0 보다 크다 (PointerInput 이 올린다). */
    static inline int touchDepth = 0;
    /** 앱이 정한다: 메뉴를 세부 창으로 띄우고 true. */
    static inline std::function<bool (const juce::PopupMenu&)> sheet;
    /** 떠 있는 세부 창 메뉴를 닫는다. */
    static inline std::function<void()> closeSheet;

    struct ScopedTouch
    {
        ScopedTouch() { ++touchDepth; }
        ~ScopedTouch() { --touchDepth; }
    };

    /** 지금 메뉴를 열면 세부 창으로 갈지. */
    static bool routesToSheet() { return touchDepth > 0 && sheet != nullptr; }
};

/** 팝업 메뉴와 세부 창 메뉴를 모두 닫는다. */
inline void dismissAllMenus()
{
    juce::PopupMenu::dismissAllActiveMenus();
    if (MenuRoute::closeSheet)
        MenuRoute::closeSheet();
}

} // namespace pd::ui
