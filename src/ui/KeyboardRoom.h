#pragma once
#include "Components.h"

namespace pd::ui
{

/** 화면 자판이 올라왔을 때, 글자를 적는 칸이 그 위에 보이게 화면을 밀어 올릴 만큼 (0 = 그대로 둬도 보인다).

    앱의 화면은 안드로이드가 보기에 통짜 하나라서 시스템이 알아서 비켜 주지 못한다. 휴대폰은 시트가 아래에서 올라오므로
    가사 · 이름 · 찾기를 적는 칸이 자판 밑에 깔렸다.
    visible = content 의 위에서부터 자판에 안 덮이는 높이. */
inline int liftForKeyboard (juce::Component& content, juce::Component* field, int visible)
{
    if (field == nullptr || dynamic_cast<juce::TextInputTarget*> (field) == nullptr || ! content.isParentOf (field) || visible >= content.getHeight())
        return 0;

    // 꼭 보여야 하는 것: 적는 칸. 칸이 크면 (가사) 글자가 들어갈 줄
    auto need = content.getLocalArea (field, field->getLocalBounds());
    if (auto* editor = dynamic_cast<juce::TextEditor*> (field); editor != nullptr && need.getHeight() > visible / 2)
        need = content.getLocalArea (field, editor->getCaretRectangleForCharIndex (editor->getCaretPosition()).expanded (0, theme::space::l)).getIntersection (need);
    auto lift = need.getBottom() + theme::space::m - visible;

    // 시트 안이면 되도록 시트를 통째로 (제목은 화면 안에 남긴다)
    if (auto* sheet = field->findParentComponentOfClass<Sheet>())
    {
        const auto panel = content.getLocalArea (sheet, sheet->panelBounds());
        lift = juce::jmax (lift, juce::jmin (panel.getBottom() - visible, panel.getY() - theme::space::s));
    }
    return juce::jlimit (0, content.getHeight() - visible, lift);
}

} // namespace pd::ui
