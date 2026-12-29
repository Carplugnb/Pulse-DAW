#pragma once

#include "TestUtils.h"
#include "LayoutCheck.h"
#include "../plugins/BuiltIns.h"

namespace pd
{

/** 앱에 든 모든 악기 · 이펙트의 화면(간단히 · 화면 · 손잡이)을 세운 휴대폰과 눕힌 휴대폰에서 하나씩 연다:
    삐져나가거나 눌린 것이 없고, 연 채로 돌려도 그대로 열려 있다. PD_UITEST_ONLY=screens */
template <typename Snapshot, typename Pump>
void uiTestScreens (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    using juce::String;
    using View = PluginDetailView::View;
    const auto oldBounds = main.getBounds();
    const auto started = juce::Time::getMillisecondCounter();
    main.showOverlay (nullptr);
    main.showSide (MainComponent::Side::none);
    main.showPanel (MainComponent::Panel::none);
    session.newProject (true);
    main.closeHome();
    main.setSize (412, 880);
    pump (200);
    auto* host = session.addBuiltInTrack ("pulse-wave", "Host");
    if (! check (host != nullptr, "(a track for the effects)"))
        return;

    const auto tidy = [&check] (const char* from, const char* to)
    {
        const auto got = tidyNumbers (String::fromUTF8 (from));
        check (got == String::fromUTF8 (to), String::fromUTF8 (from) + " reads " + got);
    };
    tidy ("0.000499534 secs", "0.0005 secs");
    tidy ("80.0000000", "80");
    tidy ("-1.95312ms", "-1.95ms");
    tidy ("-0.0000 dB", "0 dB");
    tidy ("12345.678 Hz \xc2\xb7 0.35 \xec\xb4\x88", "12346 Hz \xc2\xb7 0.35 \xec\xb4\x88");
    tidy ("v1.2.3456 1.234e-05 +0.0 dB", "v1.2.3456 1.234e-05 +0.0 dB");

    int opened = 0;
    for (const auto& b : builtInPlugins())
    {
        auto* track = b.isInstrument ? session.addBuiltInTrack (b.id, b.name) : host;
        const te::Plugin::Ptr plugin (track == nullptr ? nullptr : b.isInstrument ? session.instrumentOf (*track) : session.addEffectPlugin (*track, describe (b)));
        if (! check (plugin != nullptr, "(" + b.name + ", for its screens)"))
            continue;
        session.select (track, nullptr);
        main.showPanel (MainComponent::Panel::plugins);
        pump (60);
        juce::StringArray bad;
        for (const auto& [view, viewName] : { std::pair (View::quick, "quick"), std::pair (View::native, "screen"), std::pair (View::params, "knobs") })
        {
            if (view == View::quick && ! b.isInstrument)
                continue;
            main.setSize (412, 880);
            main.pluginsArea().openView (track->itemID, plugin->itemID, view);
            pump (160);
            if (main.pluginsArea().detail() == nullptr || main.pluginsArea().detail()->view() != view)
                continue; // 자기 화면이 없는 것
            ++opened;
            for (const auto& [name, w, h] : { std::tuple<const char*, int, int> { "up", 412, 880 }, { "side", 832, 384 }, { "small", 360, 700 }, { "tiny", 360, 640 } })
            {
                main.setSize (w, h);
                pump (160);
                juce::StringArray here;
                if (main.pluginsArea().detail() == nullptr)
                    here.add ("closed");
                test::outside (main, here);
                test::squeezed (main, here);
                test::barelyScrolls (main, here);
                test::cutChoices (main, here);
                // 간단히: 손잡이는 손가락 크기, 건반은 알림이 덮지 않는다
                if (auto* quick = main.pluginsArea().detail() != nullptr ? main.pluginsArea().detail()->quickView() : nullptr)
                {
                    int smallest = 1000;
                    for (int i = 0; i < quick->numKnobs(); ++i)
                        smallest = juce::jmin (smallest, quick->knob (i)->slider().getWidth(), quick->knob (i)->slider().getHeight());
                    if (smallest < 44)
                        here.add ("knobs of " + String (smallest) + " px");
                }
                if (auto* keys = main.pluginsArea().detail() != nullptr ? main.pluginsArea().detail()->keysShown() : nullptr)
                {
                    main.snackbar().show ("test");
                    if (main.getLocalArea (keys, keys->getLocalBounds()).intersects (main.snackbar().getBounds()))
                        here.add ("a notice covers the keys");
                    main.snackbar().setVisible (false);
                }
                for (const auto& line : here)
                    bad.add (String (viewName) + " " + name + ": " + line);
                if (String (name) != "tiny" && (view != View::native || b.ours())) // 남이 그린 화면의 글자는 우리가 고를 수 없다
                    snapshot ("scr-" + b.id + "-" + viewName + "-" + name);
            }
        }
        check (bad.isEmpty(), b.name + ": its screens fit a phone held either way" + (bad.isEmpty() ? String() : " (" + bad.joinIntoString ("; ").substring (0, 500) + ")"));
        main.pluginsArea().closeDetail();
        if (b.isInstrument)
            session.deleteTrack (*track);
        else
            session.removePlugin (*plugin);
        pump (40);
    }
    check (opened > 40, "(" + String (opened) + " screens of built-in instruments and effects)");

    // 플러그인 목록이 열려 있을 때 뜬 알림은 타일의 단추를 덮지 않는다 (세운 작은 폰에서 '화면' 을 눌렀는데 알림이 눌렸다)
    {
        session.select (host, nullptr);
        main.pluginsArea().closeDetail();
        main.showPanel (MainComponent::Panel::plugins);
        juce::StringArray covered;
        for (const auto& [w, h] : { std::pair (412, 880), std::pair (360, 640), std::pair (832, 384), std::pair (640, 360), std::pair (1205, 753) })
        {
            main.setSize (w, h);
            pump (200);
            main.snackbar().show ("test");
            const auto notice = main.snackbar().getBounds();
            for (int i = 0; i < main.pluginsArea().numTiles(); ++i)
                for (auto* child : main.pluginsArea().tile (i)->getChildren())
                    if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->isShowing() && main.getLocalArea (button, button->getLocalBounds()).intersects (notice))
                        covered.add (String (w) + "x" + String (h) + " " + (button->getTitle().isNotEmpty() ? button->getTitle() : button->getButtonText()));
            main.snackbar().setVisible (false);
        }
        check (main.pluginsArea().numTiles() > 0 && covered.isEmpty(), "a notice leaves the buttons of the plug-in tiles free (" + covered.joinIntoString (", ") + ")");
    }

    // 눕힌 휴대폰에서 악기를 열면 화면을 다 쓰고, 세우면 트랙과 나누고, 닫으면 목록이 트랙과 나란하다. 사람이 나눠 놓은 것은 그대로 둔다
    {
        auto& plugins = main.pluginsArea();
        auto* inst = session.instrumentOf (*host);
        session.select (host, nullptr);
        main.showPanel (MainComponent::Panel::none);
        main.setSize (832, 384);
        main.showPanel (MainComponent::Panel::plugins);
        pump (300);
        const auto list = main.isMaximized();
        plugins.openDefaultForTest (host->itemID, inst->itemID);
        pump (300);
        const auto whole = main.isMaximized();
        main.setSize (412, 880);
        pump (300);
        const auto upright = main.isMaximized();
        main.setSize (832, 384);
        pump (300);
        const auto back = main.isMaximized();
        main.toggleMaximized();
        pump (200);
        plugins.openView (host->itemID, inst->itemID, View::params);
        pump (300);
        const auto split = main.isMaximized();
        plugins.closeDetail();
        main.showPanel (MainComponent::Panel::none);
        pump (300);
        main.showPanel (MainComponent::Panel::plugins);
        plugins.openDefaultForTest (host->itemID, inst->itemID);
        pump (300);
        const auto again = main.isMaximized();
        plugins.closeDetail();
        pump (300);
        check (! list && whole && ! upright && back && ! split && again && ! main.isMaximized(),
               "an instrument opened on a phone held sideways takes the whole screen; upright it shares it with the tracks; a split made by hand stays (" + String ((int) list) + String ((int) whole)
                   + String ((int) upright) + String ((int) back) + String ((int) split) + String ((int) again) + String ((int) main.isMaximized()) + ")");

        // 떠 있던 알림은 돌린 뒤에도 화면 안에 있다
        main.setSize (412, 880);
        plugins.openView (host->itemID, inst->itemID, View::native);
        pump (300);
        main.snackbar().show ("test");
        main.setSize (832, 384);
        pump (100);
        const auto notice = main.snackbar().getBounds();
        check (main.getLocalBounds().contains (notice), "a notice stays on the screen when the phone is turned (" + notice.toString() + ")");
        main.snackbar().setVisible (false);
        plugins.closeDetail();
    }
    main.showPanel (MainComponent::Panel::none);
    main.setBounds (oldBounds);
    pump (100);
    std::cout << "screens: " << (juce::Time::getMillisecondCounter() - started) / 1000 << " s" << std::endl;
}

} // namespace pd
