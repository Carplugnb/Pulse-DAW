#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

namespace pd::a11y
{

/** TalkBack 이 읽는 이름. 아이콘 단추는 영어 이름(툴팁)으로 만들어져 있어 한국어로 바꿔 읽게 한다. */
inline juce::String titleFor (const juce::String& name)
{
    static const std::map<juce::String, const char*> names {
        { "Add track", "트랙 추가" }, { "Back", "뒤로" }, { "Browser", "브라우저" }, { "Bypass", "켜기 끄기" },
        { "Close", "닫기" }, { "Copy", "복사 (누른 채로 끌면 복사)" }, { "AI", "AI 와 대화" }, { "New chat", "새 대화" }, { "Cycle", "구간 반복" }, { "Editor", "편집기" }, { "Expression", "표현 덧입히기" },
        { "Fold audition", "미리 듣기 접기" }, { "Fold stack", "묶음 접기" }, { "Fold thumb bar", "엄지 레일 접기" }, { "Fold tools", "도구 접기" },
        { "Forward", "앞으로" }, { "Go to start", "처음으로" }, { "Inspector", "인스펙터" }, { "Loop Grid", "Loop Grid" },
        { "Loop play", "반복 재생" }, { "Maximize", "크게 보기" }, { "Metronome", "메트로놈" }, { "Mixer", "믹서" },
        { "More", "더 보기" }, { "More knobs", "다음 손잡이" }, { "More tools", "다른 도구" }, { "Move left", "왼쪽으로 옮기기" }, { "Move right", "오른쪽으로 옮기기" }, { "Narrow channels", "채널 좁게" },
        { "Next preset", "다음 프리셋" }, { "Play Panel", "Play Panel" }, { "Play", "재생" }, { "Plug-ins", "플러그인" },
        { "Previous preset", "이전 프리셋" }, { "Projects", "프로젝트" }, { "Record", "녹음" }, { "Redo", "다시 실행" },
        { "Remove", "빼기" }, { "Select", "여러 개 고르기 (누른 채로)" }, { "Settings", "설정" }, { "Snap", "박에 맞추기" },
        { "Stop", "정지" }, { "Undo", "되돌리기" }, { "On", "켜기" }
    };
    if (auto it = names.find (name); it != names.end())
        return juce::String::fromUTF8 (it->second);
    return name;
}

/** 화면에 그리기만 하는 것(리전 · 칸 하나)을 TalkBack 이 하나씩 짚을 수 있게 하는 보이지 않는 자리.
    손가락 입력은 그대로 밑으로 지나간다. 두 번 톡 = press, 메뉴 동작 = showMenu. */
class Proxy : public juce::Component
{
public:
    explicit Proxy (juce::AccessibilityRole r = juce::AccessibilityRole::button) : role_ (r)
    {
        setInterceptsMouseClicks (false, false);
        setWantsKeyboardFocus (false);
    }

    std::function<void()> onPress, onMenu;
    /** 켜짐 · 고름을 읽을 때 (없으면 고를 수 없는 것). */
    std::function<bool()> isChecked;
    juce::AccessibilityRole role() const { return role_; }

    /** 시험 · 화면 읽기 프로그램이 부르는 것과 같은 동작. */
    bool perform (juce::AccessibilityActionType type)
    {
        if (auto* h = getAccessibilityHandler())
            return h->getActions().invoke (type);
        // 창에 붙지 않은 화면 (시험)은 핸들러가 없다: 같은 동작을 바로 만든다
        return createAccessibilityHandler()->getActions().invoke (type);
    }

private:
    class Handler : public juce::AccessibilityHandler
    {
    public:
        Handler (Proxy& p, juce::AccessibilityActions a) : juce::AccessibilityHandler (p, p.role_, std::move (a)), proxy_ (p) {}
        juce::AccessibleState getCurrentState() const override
        {
            auto s = juce::AccessibilityHandler::getCurrentState();
            if (proxy_.isChecked)
            {
                s = s.withCheckable();
                if (proxy_.isChecked())
                    s = s.withChecked();
            }
            return s;
        }

    private:
        Proxy& proxy_;
    };

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        // 콜백은 나중에 붙여도 되게 늘 둘 다 둔다
        juce::AccessibilityActions actions;
        actions.addAction (juce::AccessibilityActionType::press, [this] { if (onPress) onPress(); });
        actions.addAction (juce::AccessibilityActionType::showMenu, [this] { if (onMenu) onMenu(); });
        if (isChecked)
            actions.addAction (juce::AccessibilityActionType::toggle, [this] { if (onPress) onPress(); });
        return std::make_unique<Handler> (*this, std::move (actions));
    }

    juce::AccessibilityRole role_;
};

/** 화면 읽기 프로그램에 한 마디 알린다 (스낵바 등). */
inline void announce (const juce::String& text)
{
    if (text.isNotEmpty())
        juce::AccessibilityHandler::postAnnouncement (text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

} // namespace pd::a11y
