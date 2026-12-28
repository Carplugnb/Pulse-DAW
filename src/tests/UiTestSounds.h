#pragma once

#include <set>
#include "TestUtils.h"
#include "../ui/MainComponent.h"
#include "../ui/SoundsView.h"

namespace pd
{

/** 순정 소리 고르기: 브라우저의 '악기' (갈래 · 찾기 · 별 · 바로 듣기) 와 악기 화면 (갈래 칩 · 소리 목록 · 손잡이 · 주법 · 건반).
    PD_UITEST_ONLY=sounds */
template <typename Snapshot, typename Pump>
void uiTestSounds (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    const auto& bank = sounds::PatchBank::get();
    main.setSize (1280, 800);
    session.newProject (Session::ProjectTemplate::empty);
    if (main.homeShown())
        main.closeHome();
    pump (120);
    auto& browser = main.browser();
    main.showSide (MainComponent::Side::browser);
    browser.showInstruments();
    pump (120);

    //==============================================================================
    // 브라우저
    juce::StringArray titles;
    for (int i = 0; i < browser.numRows(); ++i)
        titles.add (browser.row (i).title);
    int sounds = 0, groups = 0;
    for (const auto& p : bank.patches())
        sounds += titles.contains (p.name) ? 1 : 0;
    for (const auto& c : bank.categories())
        groups += titles.contains (c.name) ? 1 : 0;
    check (sounds == (int) bank.patches().size() && groups == (int) bank.categories().size() && titles[0] == bank.categories()[0].name,
           "the browser's instruments start with the built-in sounds by group (" + juce::String (sounds) + " sounds, " + juce::String (groups) + " groups)");
    check (titles.contains (u8 ("스튜디오 킷")) && ! titles.joinIntoString ("|").contains (u8 ("합성 808")), "the drum kits are there too");
    const auto rowOf = [&] (const juce::String& title)
    {
        for (int i = 0; i < browser.numRows(); ++i)
            if (! browser.row (i).header && browser.row (i).title == title)
                return i;
        return -1;
    };
    auto* track = session.selectedTrack();
    const auto previews = browser.previewsPlayed();
    browser.tapRowForTesting (rowOf (bank.find ("acid")->name));
    pump (120);
    check (track != nullptr && session.sound (*track) == "acid" && browser.row (rowOf (bank.find ("acid")->name)).ticked && browser.previewsPlayed() == previews + 1,
           "one tap on a sound sets it on the selected track, marks it and plays it");
    snapshot ("90-sounds-browser");
    test::pumpUntil ([&] { return false; }, 1900); // 들려주기가 끝날 때까지
    browser.tapRowForTesting (rowOf (u8 ("트랩 킷")));
    pump (120);
    check (session.drumKit (*track) == "trap" && browser.row (rowOf (u8 ("트랩 킷"))).ticked, "one tap on a drum kit turns the track into drums");
    session.undo();
    pump (60);
    check (session.sound (*track) == "acid", "and undo goes back to the sound before (" + session.sound (*track) + ")");

    browser.toggleTag (u8 ("금관"));
    pump (40);
    juce::StringArray shown;
    for (int i = 0; i < browser.numRows(); ++i)
        if (! browser.row (i).header)
            shown.add (browser.row (i).title);
    check (shown.contains (bank.find ("trumpet")->name) && shown.contains (bank.find ("tuba")->name) && ! shown.contains (bank.find ("grand")->name), "a chip shows one kind of sound: " + shown.joinIntoString (", "));
    browser.toggleTag (u8 ("금관"));
    for (const auto& [query, id] : { std::pair<const char*, const char*> { "오르골", "musicbox" }, { "violin", "violin" }, { "시티팝", "stagegrand" }, { "가야금", "dantranh" } })
    {
        browser.searchBox().setText (u8 (query), juce::sendNotificationSync);
        pump (40);
        check (rowOf (bank.find (id)->name) >= 0, "searching '" + u8 (query) + "' finds " + bank.find (id)->name);
    }
    browser.searchBox().setText ({}, juce::sendNotificationSync);
    pump (40);

    //==============================================================================
    // 악기 화면
    auto& plugins = main.pluginsArea();
    main.showSide (MainComponent::Side::none);
    main.showPanel (MainComponent::Panel::plugins);
    pump (150);
    if (! check (plugins.tile (0) != nullptr, "the instrument has its tile"))
        return;
    const auto open = [&]
    {
        plugins.openDefaultForTest (track->itemID, session.instrumentOf (*track)->itemID);
        pump (150);
        return plugins.detail() != nullptr ? plugins.detail()->soundsView() : nullptr;
    };
    auto* view = open();
    if (! check (view != nullptr, "opening the instrument shows the sound screen"))
        return;
    const auto knobsMatch = [&]
    {
        const auto* p = bank.find (session.sound (*track));
        return p != nullptr && view->numKnobs() + view->numSwitches() == (int) p->macros.size() && view->numKnobs() > 0 && view->knob (0)->label() == p->macros[(size_t) (p->macros[0].unit == "onoff" ? 1 : 0)].name;
    };
    check (view->numChips() == (int) bank.categories().size() && view->category() == "synbass" && knobsMatch(), "it opens at the sound's group with only that sound's knobs");
    view->showCategory ("lead");
    view->chooseRow (0);
    pump (80);
    check (session.sound (*track) == bank.patches()[(size_t) bank.indexOf ("supersaw")].id && knobsMatch(), "choosing a sound changes it and its knobs");
    const auto before = view->knob (0)->slider().getValue();
    view->knob (0)->slider().setValue (before > 0.5 ? 0.2 : 0.9, juce::sendNotificationSync);
    pump (80);
    check (std::abs (soundsOf (session.instrumentOf (*track))->macro (0).get() - (before > 0.5 ? 0.2f : 0.9f)) < 0.01f, "a knob moves the sound");
    session.setSound (*track, "organ-jazz");
    pump (120);
    check (view->category() == "organ" && view->numSwitches() == 1 && knobsMatch(), "the screen follows a sound chosen elsewhere, and an on/off knob is a switch");
    snapshot ("91-sounds-organ");
    session.setSound (*track, "strings");
    pump (120);
    check (view->articulations() != nullptr && soundsOf (session.instrumentOf (*track))->articulationNames().size() == 4, "a sound with several ways of playing shows them");
    snapshot ("92-sounds-strings");

    // 화면 크기마다: 겹치지 않고, 손가락에 잡히는 크기로, 다 보인다
    const auto was = main.getBounds();
    const std::tuple<int, int, const char*> sizes[] = { { 1280, 800, "tablet" }, { 800, 1280, "tablet-portrait" }, { 780, 360, "phone-landscape" }, { 640, 360, "small-landscape" }, { 360, 780, "phone" }, { 360, 640, "small-phone" } };
    for (const auto& [w, h, name] : sizes)
    {
        main.setBounds (0, 0, w, h);
        pump (150);
        view = open();
        if (! check (view != nullptr, juce::String ("the sound screen opens on ") + name))
            continue;
        for (const auto* id : { "strings", "organ-jazz", "supersaw" })
        {
            session.setSound (*track, id);
            pump (60);
            juce::StringArray wrong;
            std::set<int> seen;
            // 다 들어가지 않으면 ▸ 로 넘기는데, 쪽마다 겹치지 않고 모든 손잡이가 나와야 한다
            for (int page = 0; page < 4; ++page)
            {
                juce::Array<juce::Component*> parts;
                for (int i = 0; i < view->numKnobs(); ++i)
                    if (view->knob (i)->isVisible())
                    {
                        parts.add (view->knob (i));
                        seen.insert (i);
                    }
                if (view->articulations() != nullptr)
                    parts.add (view->articulations());
                parts.add (&view->soundList());
                if (view->keyboard().isVisible())
                    parts.add (&view->keyboard());
                if (view->moreKnobs().isVisible())
                    parts.add (&view->moreKnobs());
                for (int i = 0; i < parts.size(); ++i)
                {
                    const auto b = parts[i]->getBounds();
                    const auto isKnob = dynamic_cast<QuickKnob*> (parts[i]) != nullptr;
                    if (b.getWidth() < (isKnob ? 68 : 28) || b.getHeight() < (isKnob ? 80 : 28) || ! view->getLocalBounds().contains (b))
                        wrong.add (juce::String (i) + " " + b.toString());
                    for (int k = i + 1; k < parts.size(); ++k)
                        if (b.intersects (parts[k]->getBounds()))
                            wrong.add (juce::String (i) + " over " + juce::String (k));
                }
                if (! view->moreKnobs().isVisible())
                    break;
                view->moreKnobs().triggerClick();
                pump (30);
            }
            check (wrong.isEmpty() && (int) seen.size() == view->numKnobs() && view->soundList().getHeight() >= view->soundList().getRowHeight() * 3 / 2,
                   juce::String (name) + ": " + id + " fits (view " + juce::String (view->getWidth()) + " x " + juce::String (view->getHeight()) + ", " + juce::String ((int) seen.size())
                       + " knobs" + (view->moreKnobs().isVisible() ? " in pages" : "") + (view->keyboard().isVisible() ? ", keyboard" : "") + ") " + wrong.joinIntoString (", "));
            if (juce::String (id) == "strings")
                snapshot (juce::String ("93-sounds-") + name);
        }
    }
    main.setBounds (was);
    pump (150);
    plugins.closeDetail();

    //==============================================================================
    // 새 트랙 메뉴의 갈래
    juce::PopupMenu m;
    juce::String chosen;
    addSoundItems (m, "violin", [&chosen] (const juce::String& id, const juce::String&) { chosen = id; });
    int subs = 0, items = 0;
    for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
        if (it.getItem().subMenu != nullptr)
        {
            ++subs;
            for (juce::PopupMenu::MenuItemIterator k (*it.getItem().subMenu); k.next();)
            {
                ++items;
                if (k.getItem().text.startsWith (u8 ("재즈 킷")) && k.getItem().action)
                    k.getItem().action();
            }
        }
    check (subs == (int) bank.categories().size() + 2 && items == (int) bank.patches().size() + 7 + (int) voiceItems().size() && chosen == "kit:jazz", "the new-track menu has every sound by group (" + juce::String (items) + ")");
    if (auto* t = addTrackWithSound (session, "kit:jazz", u8 ("재즈 킷")))
        check (session.drumKit (*t) == "jazz" && t->getName() == u8 ("재즈 킷"), "a kit makes a drum track");
}

} // namespace pd
