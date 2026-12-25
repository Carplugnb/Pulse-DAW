#pragma once

#include "TestUtils.h"
#include "../ui/KeyboardRoom.h"
#include "../ui/LyricsPage.h"

namespace pd
{

/** 화면 자판이 올라오면: 아래에서 올라온 시트의 글자 칸이 자판 위로 비키고, 이미 위에 있는 찾기 칸은 가만히 있거나 꼭 필요한 만큼만 움직인다. PD_UITEST_ONLY=typing */
template <typename Pump>
void uiTestTyping (Session& session, MainComponent& main, test::Checker& check, const Pump& pump)
{
    struct Phone { const char* name; int w, h, keys; };
    const auto oldBounds = main.getBounds();
    main.closeHome();
    auto* voice = session.addBuiltInTrack ("pulse-voice", "Typing");
    auto* clip = voice != nullptr ? session.createClip (*voice, 0.0, 4.0) : nullptr;
    if (! check (clip != nullptr, "(a voice to type for)"))
        return;
    for (const auto& p : { Phone { "412", 412, 880, 320 }, Phone { "360", 360, 748, 300 }, Phone { "832", 832, 384, 190 }, Phone { "640", 640, 360, 190 }, Phone { "1280", 1280, 800, 360 } })
    {
        main.setSize (p.w, p.h);
        main.showPanel (MainComponent::Panel::none);
        auto page = std::make_unique<LyricsPage> (session, *clip, std::vector<te::MidiNote*>());
        auto& box = page->textBox();
        auto owner = std::make_unique<ui::Sheet> (ui::u8 ("가사"), std::move (page));
        auto* sheet = owner.get();
        main.showOverlay (std::move (owner));
        pump (300);
        const auto visible = p.h - p.keys;
        const auto lift = ui::liftForKeyboard (main, &box, visible);
        const auto line = main.getLocalArea (&box, box.getCaretRectangleForCharIndex (box.getCaretPosition()));
        check (line.getBottom() - lift <= visible && sheet->panelBounds().getY() - lift >= 0 && (lift > 0 || sheet->panelBounds().getBottom() <= visible),
               juce::String ("with the on-screen keyboard up at ") + p.name + " wide, the line being typed is above it and the sheet's title is still there (up by " + juce::String (lift)
                   + ", line to " + juce::String (line.getBottom() - lift) + " of " + juce::String (visible) + ")");
        main.showOverlay (nullptr);
        pump (60);
        main.showSide (MainComponent::Side::browser);
        main.browser().showInstruments (true); // 찾기 칸이 있는 쪽 (앞의 시험이 샘플 쪽에 두고 갔을 수 있다)
        pump (300);
        auto& find = main.browser().searchBox();
        const auto bottom = main.getLocalArea (&find, find.getLocalBounds()).getBottom();
        const auto findLift = ui::liftForKeyboard (main, &find, visible);
        const auto clear = bottom + theme::space::m <= visible; // 이미 자판보다 위에 있다
        check (find.isVisible() && bottom - findLift <= visible && (findLift == 0) == clear,
               juce::String ("and the browser's search box moves only as far as it must at ") + p.name + " wide (ends at " + juce::String (bottom) + " of " + juce::String (visible)
                   + ", up by " + juce::String (findLift) + ")");
        check (ui::liftForKeyboard (main, nullptr, visible) == 0 && ui::liftForKeyboard (main, &main.arrange(), visible) == 0, "(nothing moves when nothing is being typed)");
        main.showSide (MainComponent::Side::none);
    }
    session.deleteTrack (*voice);
    main.setBounds (oldBounds);
    pump (100);
}

} // namespace pd
