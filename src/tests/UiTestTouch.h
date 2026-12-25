#pragma once

#include "TestUtils.h"
#include "ClockedAudioDevice.h"
#include "../ui/ChordSheet.h"
#include "../ui/RegionParamsSheet.h"
#include "../ui/TempoSheet.h"

namespace pd
{

/** 손가락으로 미는 것과 누르는 것이 섞이지 않는지: 진짜 창에 입력을 넣는다. PD_UITEST_ONLY=touch
    (단추 위에서 밀기 시작하면 내용이 손가락을 따라오므로 손을 뗄 때 그 단추가 눌리곤 했다.
    리눅스의 JUCE 에는 터치 입력이 없어서 마우스로 같은 길을 지난다. 시트의 스크롤은 마우스로도 밀린다) */
template <typename Pump>
void uiTestTouch (Session& session, MainComponent& main, test::Checker& check, const Pump& pump)
{
    using juce::String;
    const auto oldBounds = main.getBounds();
    const auto putOnScreen = main.getPeer() == nullptr;
    main.setBounds (0, 0, 832, 384); // 눕힌 휴대폰: 웬만한 시트가 다 밀린다
    if (putOnScreen)
        main.addToDesktop (0);
    main.setVisible (true);
    main.closeHome();
    pump (300);
    const juce::ScopeGuard offScreen { [&]
    {
        main.showOverlay (nullptr);
        if (putOnScreen)
            main.removeFromDesktop();
        main.setBounds (oldBounds);
        pump (100);
    } };
    auto* peer = main.getPeer();
    if (! check (peer != nullptr, "(the window is on the screen for touches)"))
        return;

    const auto send = [&] (juce::Point<float> at, bool down)
    {
        juce::Desktop::setMousePosition (main.localPointToGlobal (at.roundToInt())); // 단추는 진짜 포인터가 제 위에 있는지도 본다
        juce::ModifierKeys::currentModifiers = down ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys();
        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at, juce::ModifierKeys::currentModifiers, 1.0f,
                                juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, 0);
        pump (12);
    };
    const auto middle = [&] (juce::Component& c) { return main.getLocalArea (&c, c.getLocalBounds()).getCentre().toFloat(); };
    const std::function<juce::Viewport* (juce::Component&)> findView = [&] (juce::Component& c) -> juce::Viewport*
    {
        for (auto* child : c.getChildren())
        {
            if (! child->isShowing())
                continue;
            if (auto* view = dynamic_cast<juce::Viewport*> (child); view != nullptr && view->canScrollVertically())
                return view;
            if (auto* view = findView (*child))
                return view;
        }
        return nullptr;
    };
    const auto swipe = [&] (juce::Point<float> from, juce::Point<float> by, int msEach = 0)
    {
        send (from, true);
        for (int i = 1; i <= 8; ++i)
        {
            send (from + by * ((float) i / 8.0f), true);
            pump (juce::jmax (1, msEach));
        }
        send (from + by, false);
        // 미끄러지다 멈출 때까지
        auto* view = dynamic_cast<ui::Sheet*> (main.overlay()) != nullptr ? findView (*main.overlay()) : nullptr;
        for (int i = 0, still = 0, last = -1; view != nullptr && i < 60 && still < 3; ++i)
        {
            pump (50);
            still = view->getViewPositionY() == last ? still + 1 : 0;
            last = view->getViewPositionY();
        }
        pump (60);
    };
    const auto tap = [&] (juce::Point<float> at)
    {
        send (at, true);
        pump (40);
        send (at, false);
        pump (250);
    };
    /** 시트 안에서 지금 통째로 보이는 T 를 모두 */
    const auto shown = [&] (auto* kind)
    {
        using T = std::remove_pointer_t<decltype (kind)>;
        std::vector<T*> out;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (! child->isShowing())
                    continue;
                if (auto* t = dynamic_cast<T*> (child); t != nullptr && t->isEnabled())
                    if (auto* view = t->template findParentComponentOfClass<juce::Viewport>())
                        if (view->getLocalBounds().contains (view->getLocalArea (t, t->getLocalBounds())))
                            out.push_back (t);
                walk (*child);
            }
        };
        if (auto* overlay = main.overlay())
            walk (*overlay);
        return out;
    };
    struct Presses : juce::Button::Listener
    {
        void buttonClicked (juce::Button*) override { ++count; }
        int count = 0;
    } presses;

    /** 버튼 위에서 밀기 시작: 밀리기만 하고 눌리지 않는다. 그 다음 그냥 톡 하면 눌린다 */
    const auto pushFrom = [&] (juce::Button& button, const String& what, float distance)
    {
        auto* view = button.findParentComponentOfClass<juce::Viewport>();
        const auto before = view->getViewPositionY();
        const auto on = button.getToggleState();
        presses.count = 0;
        button.addListener (&presses);
        swipe (middle (button), { 0.0f, distance });
        const auto moved = view->getViewPositionY() - before;
        check (std::abs (moved) >= 30 && presses.count == 0 && button.getToggleState() == on && ! button.isDown(),
               what + ": scrolling with the finger on a button moves the list and does not press it (moved " + String (moved) + ", pressed " + String (presses.count) + ")");
        button.removeListener (&presses);
    };

    // 설정: 스위치 · 칸 고르기
    main.showSettingsMenu();
    pump (400);
    if (const auto toggles = shown ((ui::Toggle*) nullptr); toggles.empty())
        if (auto* sheet = main.overlay()) // 스위치가 보일 때까지 조금 민다
            for (int i = 0; i < 8 && shown ((ui::Toggle*) nullptr).empty(); ++i)
                swipe (sheet->getLocalBounds().getCentre().toFloat().withX (300.0f), { 0.0f, -100.0f });
    const auto toggles = shown ((ui::Toggle*) nullptr);
    if (check (! toggles.empty(), "(a switch in the settings)"))
    {
        ui::Toggle& toggle = *toggles.back();
        pushFrom (toggle, "settings", -110.0f);
        const auto was = toggle.getToggleState();
        auto* view = toggle.findParentComponentOfClass<juce::Viewport>();
        view->setViewPosition (0, juce::jmax (0, view->getViewedComponent()->getLocalPoint (&toggle, juce::Point<int>()).y - 60));
        pump (60);
        tap (middle (toggle));
        check (toggle.getToggleState() != was, "and a plain tap still flips the switch");
        tap (middle (toggle));
        check (toggle.getToggleState() == was, "(and flips it back)");
    }
    ui::Segmented* choice = nullptr;
    std::function<void (juce::Component&)> findChoice = [&] (juce::Component& c)
    {
        for (auto* child : c.getChildren())
            if (choice != nullptr)
                return;
            else if (auto* found = dynamic_cast<ui::Segmented*> (child); found != nullptr && found->isShowing() && found->findParentComponentOfClass<juce::Viewport>() != nullptr)
                choice = found;
            else
                findChoice (*child);
    };
    if (auto* overlay = main.overlay())
        findChoice (*overlay);
    if (choice != nullptr)
    {
        auto* view = choice->findParentComponentOfClass<juce::Viewport>();
        view->setViewPosition (0, juce::jmax (0, view->getViewedComponent()->getLocalPoint (choice, juce::Point<int>()).y - view->getViewHeight() / 2));
        pump (100);
    }
    if (check (choice != nullptr, "(a row of choices in the settings)"))
    {
        const auto was = choice->selected();
        const auto area = main.getLocalArea (choice, choice->getLocalBounds());
        const auto other = was == 0 ? area.getRight() - 20 : area.getX() + 20;
        auto* view = choice->findParentComponentOfClass<juce::Viewport>();
        const auto before = view->getViewPositionY();
        swipe (juce::Point<int> (other, area.getCentreY()).toFloat(), { 0.0f, before > 120 ? 90.0f : -90.0f });
        check (view->getViewPositionY() != before && choice->selected() == was, "scrolling with the finger on a row of choices does not choose one");
    }
    main.showOverlay (nullptr);

    // 눕힌 휴대폰의 코드 시트: 아래쪽까지 밀 수 있고, 미는 동안 코드가 바뀌지 않는다
    main.showChordSheet (0.0, -1);
    pump (400);
    if (auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay()); check (sheet != nullptr, "(the chord sheet)"))
    {
        const auto buttons = shown ((juce::TextButton*) nullptr);
        if (check (! buttons.empty(), "the chord sheet scrolls on a phone held sideways"))
        {
            juce::TextButton& button = *buttons.back();
            pushFrom (button, "chords", -120.0f);
            auto* view = button.findParentComponentOfClass<juce::Viewport>();
            for (int i = 0; i < 6; ++i)
                swipe (view->localAreaToGlobal (view->getLocalBounds()).getCentre().toFloat() - main.getScreenPosition().toFloat(), { 0.0f, -140.0f });
            auto* page = view->getViewedComponent();
            check (view->getViewPositionY() + view->getViewHeight() >= page->getHeight() - 1, "and gets to its last buttons");
        }
    }
    main.showOverlay (nullptr);

    // 누르고 있으면 되풀이되는 − · + 단추: 그 위에서 천천히 밀어도 값이 달라지지 않고, 누르고 있으면 여전히 되풀이된다
    main.showTempoTrack();
    pump (400);
    if (auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay()); check (sheet != nullptr, "(the tempo sheet)"))
    {
        auto* page = dynamic_cast<TempoPage*> (sheet->content());
        juce::TextButton* plus = nullptr;
        for (auto* c : page->bpmStepperForTest (0).getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "+")
                plus = b;
        if (check (plus != nullptr, "(its + button)"))
        {
            auto* view = plus->findParentComponentOfClass<juce::Viewport>();
            const auto bpm = page->bpmStepperForTest (0).value(), top = view->getViewPositionY();
            swipe (middle (*plus), { 0.0f, -90.0f }, 110);
            check (view->getViewPositionY() != top && page->bpmStepperForTest (0).value() == bpm,
                   "scrolling slowly with the finger on a + button does not count up (" + String (bpm) + " -> " + String (page->bpmStepperForTest (0).value()) + ")");
            for (int still = 0, i = 0; still < 4 && i < 40; ++i) // 미끄러지던 것이 다 멎을 때까지 (아직이면 제자리로 다시 밀려 간다)
            {
                view->setViewPosition (0, 0);
                pump (60);
                still = view->getViewPositionY() == 0 ? still + 1 : 0;
            }
            // 앞의 밀기에서 옮긴 포인터의 신호는 창에서 다른 신호(그리기가 끝났다는 것)가 올 때에야 읽힌다. 누르고 있는 중에 읽히면 옛 자리까지 민 것이 된다
            juce::Desktop::setMousePosition (main.localPointToGlobal (middle (*plus).roundToInt()));
            main.repaint();
            pump (200);
            send (middle (*plus), true);
            pump (900);
            send (middle (*plus), false);
            check (page->bpmStepperForTest (0).value() >= bpm + 3, "and holding it still does (" + String (page->bpmStepperForTest (0).value()) + ")");
        }
    }
    main.showOverlay (nullptr);

    // 막 뜬 알림: 그 밑을 누르려던 손가락과 길게 누른 손가락은 알림의 동작을 일으키지 않는다. 보고 나서 톡 하면 된다
    {
        int done = 0;
        auto& notice = main.snackbar();
        notice.show (ui::u8 ("이 소리는 약 120 BPM 이에요"), ui::u8 ("프로젝트를 맞추기"), [&done] { ++done; });
        const auto action = [&] { return main.getLocalArea (&notice, notice.getLocalBounds()).toFloat().removeFromRight (90.0f).getCentre(); };
        pump (30);
        send (action(), true);
        pump (60);
        send (action(), false);
        const auto early = done;
        pump (400);
        send (action(), true);
        pump (650);
        send (action(), false);
        const auto longPress = done;
        const auto stays = notice.isVisible();
        tap (action());
        check (early == 0 && longPress == 0 && stays && done == 1 && ! notice.isVisible(),
               "a finger already on its way to something underneath does not press a notice's button; a tap a moment later does (" + String (early) + " " + String (longPress) + " " + String (done) + ")");
    }

    // 스텝 칸: 재생하는 동안 쪽이 따라가다가, 칸을 만지면 그 재생 동안은 머문다
    if (auto* drums = session.addBuiltInTrack ("drums"))
    {
        auto* clip = session.createClip (*drums, 0.0, 16.0);
        session.select (drums, clip);
        main.showPanel (MainComponent::Panel::editor);
        main.editorPanel().setStepMode (true);
        pump (300);
        auto& grid = main.editorPanel().stepGrid();
        if (check (test::useClockedAudio (session, 512), "(a clocked output, so that the song really plays)"))
        {
            const auto pageBeats = grid.stepsPerPage() * 0.25;
            const auto stop = [&] { if (session.isPlaying()) session.togglePlay(); pump (200); };
            /** 쪽이 바뀌기 조금 전부터 틀어, 넘어간 뒤의 쪽을 본다. touch = 넘어가기 전에 칸 하나를 만진다 */
            const auto pageAfter = [&] (bool touch)
            {
                stop();
                session.seek (pageBeats - 1.5);
                pump (100);
                session.togglePlay();
                pump (250);
                if (touch)
                {
                    grid.pressAt (grid.cellBounds (0, grid.page() * grid.stepsPerPage() + 2).getCentre());
                    grid.release();
                }
                test::pumpUntil ([&] { return session.positionBeats() > pageBeats + 0.5; }, 4000);
                pump (120);
                return grid.page();
            };
            const auto followed = pageAfter (false), stayed = pageAfter (true), again = pageAfter (false);
            stop();
            check (followed == 1 && stayed == 0 && again == 1,
                   "the step grid follows the song until a step is touched, and follows again the next time it plays (pages " + String (followed) + " " + String (stayed) + " " + String (again) + ")");

            // 많이 벌린 화면: 재생 위치를 따라 넘긴 쪽은 거의 다 앞으로 나올 자리다 (누르고 있는 동안에는 넘기지 않는다)
            main.showPanel (MainComponent::Panel::none);
            pump (200);
            auto& arrange = main.arrange();
            while (arrange.pixelsPerBeat() < 180.0 && arrange.perform (Action::zoomIn)) {}
            const auto page = (arrange.getWidth() - (double) arrange.pointFor (arrange.scrollBeats(), 0).x) / arrange.pixelsPerBeat();
            const auto leadAfterFlip = [&] (bool holding)
            {
                stop();
                session.seek (0.0);
                arrange.setScrollBeatsForTest (0.0);
                pump (100);
                session.seek (page - 1.0);
                session.togglePlay();
                const auto hold = main.getLocalPoint (&arrange, arrange.pointFor (arrange.scrollBeats() + page * 0.4, 0).withY (((float) arrange.getHeight() + arrange.rulerHeightForTest()) * 0.5f)).toFloat();
                if (holding)
                    send (hold, true);
                test::pumpUntil ([&] { return holding ? session.positionBeats() > page + 0.3 : arrange.scrollBeats() > 0.0; }, 4000);
                const auto scrolled = arrange.scrollBeats();
                const auto lead = (session.positionBeats() - scrolled) / page;
                if (holding)
                    send (hold, false);
                return scrolled > 0.0 ? lead : -1.0;
            };
            const auto held = leadAfterFlip (true), lead = leadAfterFlip (false);
            stop();
            check (held < 0.0 && lead >= 0.0 && lead < 0.35,
                   "zoomed in, the page turns with the song and shows what comes next; it waits while a finger is down (" + String (page, 1) + " beats a page, playhead at " + String (lead, 2) + ", held " + String (held, 2) + ")");
            while (arrange.pixelsPerBeat() > 24.0 && arrange.perform (Action::zoomOut)) {}
            session.seek (0.0);
            arrange.setScrollBeatsForTest (0.0);
            session.deviceManager().closeAudioDevice();
        }
        main.editorPanel().setStepMode (false);
        main.showPanel (MainComponent::Panel::none);
        session.deleteTrack (*drums);
        pump (100);
    }

    // 슬라이더를 끄는 동안에는 밀리지 않는다
    if (auto* track = session.addBuiltInTrack ("pulse-wave", "Touch"))
    {
        auto* clip = session.createClip (*track, 0.0, 4.0);
        main.showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("리전"), std::make_unique<RegionParamsPage> (session, *clip)));
        pump (400);
        if (const auto sliders = shown ((juce::Slider*) nullptr); check (! sliders.empty(), "the region sheet scrolls too"))
        {
            juce::Slider& slider = *sliders.front();
            auto* view = slider.findParentComponentOfClass<juce::Viewport>();
            const auto value = slider.getValue();
            swipe (middle (slider), { 80.0f, 24.0f });
            check (view->getViewPositionY() == 0 && std::abs (slider.getValue() - value) > 1.0e-6, "dragging a slider changes its value and the sheet stays still ("
                                                                                                       + String (value, 1) + " -> " + String (slider.getValue(), 1) + ")");
        }
        main.showOverlay (nullptr);
        session.deleteTrack (*track);
    }
}

} // namespace pd
