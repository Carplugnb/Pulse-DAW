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
    /** 앱이 정한다: 메뉴를 세부 창으로 띄우고 true. title = 메뉴를 연 부품의 이름 (없으면 빈칸). */
    static inline std::function<bool (const juce::PopupMenu&, const juce::String& title)> sheet;
    /** 메뉴를 연 부품에서 창 제목감을 찾는다: 부품 제목 → 단추 글자 → 풍선 도움말의 첫 마디. */
    static juce::String titleFor (juce::Component* target)
    {
        if (target == nullptr)
            return {};
        if (target->getTitle().isNotEmpty())
            return target->getTitle();
        if (auto* b = dynamic_cast<juce::Button*> (target))
        {
            if (dynamic_cast<juce::TextButton*> (b) != nullptr && b->getButtonText().trim().length() > 1)
                return b->getButtonText();
            if (b->getTooltip().isNotEmpty())
                return b->getTooltip().upToFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf (" (", false, false).trim();
        }
        return {};
    }
    /** 떠 있는 세부 창 메뉴를 닫는다. */
    static inline std::function<void()> closeSheet;

    struct ScopedTouch
    {
        ScopedTouch() { ++touchDepth; }
        ~ScopedTouch() { --touchDepth; }
    };

    /** 손가락으로 톡 눌러 연 메뉴도 세부 창으로 (기기에서 메뉴를 한 모양으로: 큰 줄 · 닫기 단추 · 한 손으로 닿는 아래쪽). 시험에서 끌 수 있다. */
    static inline bool touchTapsToSheet = true;

    /** 마지막으로 누른 입력이 손가락인지 (가장 최근에 눌린 입력 장치로 본다). */
    static bool lastPressWasTouch()
    {
        const juce::MouseInputSource* latest = nullptr;
        for (auto& source : juce::Desktop::getInstance().getMouseSources())
            if (latest == nullptr || source.getLastMouseDownTime() > latest->getLastMouseDownTime())
                latest = &source;
        return latest != nullptr && latest->isTouch();
    }

    /** 지금 메뉴를 열면 세부 창으로 갈지. */
    static bool routesToSheet()
    {
        return sheet != nullptr && (touchDepth > 0 || (touchTapsToSheet && lastPressWasTouch()));
    }
};

/** 팝업 메뉴와 세부 창 메뉴를 모두 닫는다. */
inline void dismissAllMenus()
{
    juce::PopupMenu::dismissAllActiveMenus();
    if (MenuRoute::closeSheet)
        MenuRoute::closeSheet();
}

} // namespace pd::ui
