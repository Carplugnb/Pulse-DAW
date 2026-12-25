#pragma once
#include "Widgets.h"
#include <algorithm>
#include <numeric>

namespace pd
{

/** 도구 줄의 끝에 붙는 '다른 도구' (⋯). 줄이 좁으면 덜 급한 도구부터 이 안의 메뉴로 들어간다.

    전에는 왼쪽부터 놓고 남는 자리만 주었다. 그래서 세워 든 휴대폰에서는 단추가 몇 픽셀로 눌리거나 (세기 · 고르기),
    아무 데서도 찾을 수 없었다 (스냅 · 복사 · 퀀타이즈 · 옥타브). */
class MoreTools : public IconButton
{
public:
    struct Tool
    {
        juce::Component* button;
        int width, narrow, gap;                      // 너비, 다 안 들어갈 때의 너비, 다음 것과의 틈
        int rank;                                    // 작을수록 먼저 자리를 받는다. 켜 둔 것은 0 으로 준다 (숨으면 끌 수가 없다)
        std::function<void (juce::PopupMenu&)> item; // 메뉴에는 이렇게 적는다 (이름 · 켜짐 · 하는 일)
        bool right = false;                          // 오른쪽부터 놓는다
    };

    MoreTools() : IconButton ("More tools", icons::Kind::more)
    {
        setTooltip (juce::String::fromUTF8 ("다른 도구: 화면이 좁아서 여기 넣어 둔 것들이에요"));
        onClick = [this] { showMenu(); };
    }

    /** 도구를 줄에 놓는다 (tools 는 보이는 차례대로). 다 들어가지 않으면 이 단추가 나타난다. 돌려주는 것은 남은 자리. */
    juce::Rectangle<int> place (juce::Rectangle<int> bar, std::vector<Tool> tools)
    {
        const auto total = [&tools] { return std::accumulate (tools.begin(), tools.end(), 0, [] (int sum, const Tool& t) { return sum + t.width + t.gap; }); };
        if (total() > bar.getWidth())
            for (auto& t : tools)
                t.width = t.narrow;
        const auto crowded = total() > bar.getWidth();
        std::vector<bool> fits (tools.size(), true);
        if (crowded)
        {
            setBounds (bar.removeFromRight (juce::jmax (theme::size::control, bar.getHeight())));
            bar.removeFromRight (4);
            std::vector<size_t> order (tools.size());
            std::iota (order.begin(), order.end(), size_t (0));
            std::stable_sort (order.begin(), order.end(), [&tools] (size_t a, size_t b) { return tools[a].rank < tools[b].rank; });
            auto room = bar.getWidth();
            for (const auto i : order)
                if (fits[i] = tools[i].width <= room; fits[i])
                    room -= tools[i].width + tools[i].gap;
        }
        setVisible (crowded);
        hidden_.clear();
        for (size_t i = 0; i < tools.size(); ++i)
        {
            auto& t = tools[i];
            t.button->setVisible (fits[i]);
            if (! fits[i])
            {
                hidden_.push_back (std::move (t.item));
                continue;
            }
            t.button->setBounds (t.right ? bar.removeFromRight (t.width) : bar.removeFromLeft (t.width));
            t.right ? bar.removeFromRight (t.gap) : bar.removeFromLeft (t.gap);
        }
        return bar;
    }

    /** 줄을 접거나 다른 보기로 바꿀 때 */
    void clear()
    {
        setVisible (false);
        hidden_.clear();
    }

    juce::PopupMenu menu() const
    {
        juce::PopupMenu m;
        for (auto& put : hidden_)
            if (put)
                put (m);
        return m;
    }

    /** 도구 고르기 단추를 메뉴에 (고르면 단추를 누른 것과 같다) */
    static std::function<void (juce::PopupMenu&)> mode (ModeButton& b, const char* name)
    {
        return [&b, name] (juce::PopupMenu& m)
        {
            m.addItem (juce::String::fromUTF8 (name), true, b.getToggleState(), [safe = juce::Component::SafePointer<ModeButton> (&b)]
            {
                if (safe != nullptr)
                    safe->setToggleState (true, juce::sendNotificationSync);
            });
        };
    }

    /** 고르기 · 복사처럼 켜 두는 단추를 메뉴에 */
    static std::function<void (juce::PopupMenu&)> modifier (ModifierButton& b, const char* name)
    {
        return [&b, name] (juce::PopupMenu& m)
        {
            m.addItem (juce::String::fromUTF8 (name), true, b.getToggleState(), [safe = juce::Component::SafePointer<ModifierButton> (&b)]
            {
                if (safe != nullptr)
                    safe->set (! safe->getToggleState());
            });
        };
    }

    /** 누르면 되는 단추를 메뉴에 */
    static std::function<void (juce::PopupMenu&)> press (const juce::String& name, std::function<void()> action, bool ticked = false)
    {
        return [name, action = std::move (action), ticked] (juce::PopupMenu& m) { m.addItem (name, true, ticked, action); };
    }

    static std::function<void (juce::PopupMenu&)> snap (SnapButton& b)
    {
        return [&b] (juce::PopupMenu& m) { m.addSubMenu (juce::String::fromUTF8 ("스냅 · ") + b.getButtonText(), b.choicesMenu()); };
    }

private:
    void showMenu() { ui::showMenu (menu(), juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (44)); }

    std::vector<std::function<void (juce::PopupMenu&)>> hidden_;
};

} // namespace pd
