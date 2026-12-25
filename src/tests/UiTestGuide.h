#pragma once
#include "TestUtils.h"
#include "../ui/MainComponent.h"

namespace pd
{

/** 따라 하기: 첫 화면의 안내 → 첫 곡을 사용자가 하듯 끝까지 → 모든 걸음이 어느 화면 크기에서나 자리를 가리키는지. */
template <typename Snapshot, typename Pump>
void uiTestGuide (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    const auto until = [] (const std::function<bool()>& f) { return test::pumpUntil (f, 4000); };
    const auto step = [&main] { return main.guideOverlay() != nullptr ? main.guideOverlay()->step() : -1; };
    for (const auto& l : guide::lessons())
        settings::setFlag (juce::String ("guide.") + l.id, false);
    settings::setFlag ("welcomeClosed", false);

    main.setSize (1280, 800);
    main.showHome();
    pump (80);
    auto* home = main.home();
    check (home->welcomeCard().isVisible() && home->welcomeCard().getY() < home->continueCard().getY(), "a first-time user is greeted with the first-song guide");
    snapshot ("80-guide-home");
    home->guidesButton().triggerClick();
    pump (80);
    {
        auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        auto* list = sheet != nullptr ? dynamic_cast<GuideListPage*> (sheet->content()) : nullptr;
        check (list != nullptr && list->numRows() == (int) guide::lessons().size(), "the guide button lists every lesson");
        snapshot ("81-guide-list");
        main.showOverlay (nullptr);
    }

    // 첫 곡: 사용자가 하는 것처럼 진짜 단추로
    home->welcomeCard().startButton().triggerClick();
    until ([&] { return main.guideOverlay() != nullptr; });
    pump (60);
    if (! check (step() == 0 && ! main.homeShown() && session.tracks().size() == 3, "the first-song guide opens a new song with a band ready to play"))
        return;
    auto* g = main.guideOverlay();
    const auto playAt = g->target().getCentre();
    check (! g->target().isEmpty() && ! g->cardBounds().intersects (g->target()) && main.getLocalBounds().contains (g->cardBounds()), "it points at the play button, with the card beside it");
    auto* under = main.getComponentAt (playAt);
    check (under != nullptr && under != g && ! g->isParentOf (under), "a touch outside the card goes to the real button");
    snapshot ("82-guide-play");
    session.togglePlay();
    until ([&] { return step() == 1; });
    pump (60);
    check (step() == 1 && dynamic_cast<ui::Sheet*> (main.overlay()) != nullptr && ! g->target().isEmpty(), "playing moves it on to the drummer's styles");
    snapshot ("83-guide-style");
    auto* drums = session.tracks()[0];
    const auto kitBefore = session.drumKit (*drums);
    g->doItButton().triggerClick();
    until ([&] { return step() == 2; });
    pump (80);
    check (step() == 2 && kitBefore == "studio" && session.drumKit (*drums) == "house", "'do it for me' picks House, and the kit follows the style (" + kitBefore + " → " + session.drumKit (*drums) + ")");
    check (main.currentPanel() == MainComponent::Panel::keyboard && session.selectedTrack() != nullptr && session.selectedTrack()->getName() == "Melody" && main.overlay() == nullptr,
           "a melody track and the keyboard are ready");
    snapshot ("84-guide-melody");
    for (int i = 0; i < 9; ++i)
    {
        session.flashbackNote (60 + (i % 5) * 2, 96, true);
        test::pumpMessages (20);
        session.flashbackNote (60 + (i % 5) * 2, 0, false);
    }
    until ([&] { return step() == 3; });
    pump (60);
    check (step() == 3 && ! g->target().isEmpty(), "after a few notes it shows the capture button");
    main.keyboardPanel().captureButton().triggerClick();
    until ([&] { return step() == 4; });
    pump (60);
    check (step() == 4 && ! session.selectedTrack()->getClips().isEmpty() && main.currentPanel() == MainComponent::Panel::mixer && ! g->target().isEmpty(),
           "what was played becomes a region, and the mixer opens");
    snapshot ("85-guide-mixer");
    session.setVolumeDb (*drums, session.volumeDb (*drums) - 4.0f, true);
    until ([&] { return step() == 5; });
    check (step() == 5 && ! g->endButton().isVisible(), "moving the fader leads to exporting");
    g->nextButton().triggerClick();
    until ([&] { return main.guideOverlay() == nullptr; });
    check (main.guideOverlay() == nullptr && guide::finished ("song"), "finishing closes the guide and is remembered");
    if (session.isPlaying())
        session.togglePlay();
    main.showHome();
    pump (60);
    check (! home->welcomeCard().isVisible(), "the greeting does not come back after the first song");
    main.closeHome();

    // 비트: '대신 해 줘' 만 눌러도 끝까지 간다
    main.startGuide ("beat");
    pump (60);
    for (int i = 0; i < 5 && main.guideOverlay() != nullptr; ++i)
    {
        const auto at = step();
        check (! main.guideOverlay()->target().isEmpty(), "beat step " + juce::String (at + 1) + " points at something");
        if (at == 0)
            snapshot ("86-guide-beat");
        if (at == 4)
            snapshot ("87-guide-kit");
        main.guideOverlay()->doItButton().triggerClick();
        until ([&] { return step() != at; });
        pump (40);
    }
    check (step() == 5, "'do it for me' walks through the whole beat lesson");
    {
        auto* t = session.tracks()[0];
        auto* c = dynamic_cast<te::MidiClip*> (t->getClips().getFirst());
        check (c != nullptr && c->getSequence().getNumNotes() == 4 * (4 + 2 + 8) && session.drumKit (*t) == "house", "and leaves a four-bar beat behind");
    }
    main.guideOverlay()->nextButton().triggerClick();
    until ([&] { return main.guideOverlay() == nullptr; });
    if (session.isPlaying())
        session.togglePlay();

    // 노래시키기: 가사가 음에 들어가고, 부르는 법이 바뀐다
    main.startGuide ("sing");
    pump (200);
    for (int i = 0; i < 3 && main.guideOverlay() != nullptr; ++i)
    {
        const auto at = step();
        until ([&] { return main.guideOverlay() == nullptr || ! main.guideOverlay()->target().isEmpty(); });
        check (main.guideOverlay() != nullptr && ! main.guideOverlay()->target().isEmpty(), "singing step " + juce::String (at + 1) + " points at something");
        snapshot ("88-guide-sing-" + juce::String (at + 1));
        main.guideOverlay()->doItButton().triggerClick();
        until ([&] { return step() != at; });
        pump (60);
    }
    {
        auto* t = session.tracks().isEmpty() ? nullptr : session.tracks().getLast();
        auto* singer = t != nullptr ? voicescore::voiceOf (session, *t) : nullptr;
        auto* c = t != nullptr ? dynamic_cast<te::MidiClip*> (t->getClips().getFirst()) : nullptr;
        juce::String words;
        if (c != nullptr)
            for (auto* n : c->getSequence().getNotes())
                words << voicescore::get (*n);
        check (step() == 3 && words.length() == 13 && singer != nullptr && singer->getProgramName (singer->getCurrentProgram()).contains (juce::String::fromUTF8 ("트로트")), "'do it for me' writes the words and changes how they are sung (" + words + ")");
    }
    while (main.guideOverlay() != nullptr)
    {
        const auto at = step();
        main.guideOverlay()->nextButton().triggerClick();
        until ([&] { return main.guideOverlay() == nullptr || step() != at; });
    }
    if (session.isPlaying())
        session.togglePlay();

    // 어느 크기에서나: 카드가 화면 안에 있고 글이 잘리지 않고 가리킨 자리를 덮지 않는다
    juce::StringArray bad;
    for (const auto size : { juce::Point<int> (1280, 800), juce::Point<int> (800, 360), juce::Point<int> (412, 880) })
    {
        main.setSize (size.x, size.y);
        for (const auto& l : guide::lessons())
        {
            main.startGuide (l.id);
            pump (60);
            for (int guard = 0; guard < 8 && main.guideOverlay() != nullptr; ++guard)
            {
                auto* o = main.guideOverlay();
                const auto name = juce::String (size.x) + "x" + juce::String (size.y) + " " + l.id + " " + juce::String (o->step() + 1);
                const auto& s = l.steps[(size_t) o->step()];
                const auto needed = s.where != nullptr && juce::String (l.id) != "windows";
                if (needed)
                    until ([&] { return main.guideOverlay() == nullptr || ! main.guideOverlay()->target().isEmpty(); });
                if (! main.getLocalBounds().contains (o->cardBounds()))
                    bad.add (name + ": card off screen " + o->cardBounds().toString());
                if (needed && o->target().isEmpty())
                    bad.add (name + ": nothing to point at");
                const auto hidden = o->cardBounds().getIntersection (o->target());
                if (! hidden.isEmpty() && hidden.getWidth() * hidden.getHeight() * 2 > o->target().getWidth() * o->target().getHeight())
                    bad.add (name + ": the card hides the target");
                if (o->doItButton().isVisible() && o->doItButton().getWidth() < 60)
                    bad.add (name + ": no room for its button");
                if (size.x == 800 && o->step() == 0)
                    snapshot ("88-guide-phone-" + juce::String (l.id));
                const auto at = o->step();
                o->nextButton().triggerClick();
                until ([&] { return main.guideOverlay() == nullptr || main.guideOverlay()->step() != at; });
                pump (30);
            }
            main.endGuide();
            main.showOverlay (nullptr);
            main.showSide (MainComponent::Side::none);
            if (session.isPlaying())
                session.togglePlay();
        }
    }
    check (bad.isEmpty(), "every step fits on a tablet and on a phone, both ways up" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString (" | ")));

    // 세워 든 휴대폰의 스텝 칸은 한 쪽에 8칸: 안내가 그것에 맞게 말하고, 시키는 대로 누르면 된다. 돌리면 말도 바뀐다
    {
        main.setSize (412, 880);
        main.startGuide ("beat");
        until ([&] { return main.guideOverlay() != nullptr && ! main.guideOverlay()->target().isEmpty(); });
        auto* o = main.guideOverlay();
        auto& grid = main.editorPanel().stepGrid();
        if (check (o != nullptr && step() == 0 && grid.stepsPerPage() == 8, "(the beat guide on a phone held upright)"))
        {
            check (o->stepText().contains (">") && o->target().getWidth() > main.getWidth() / 2, "it says to turn the page for the second half and points at the whole row (" + o->target().toString() + ")");
            snapshot ("88-guide-upright-beat");
            const auto row = 36 - grid.basePitch();
            for (const auto page : { 0, 1 })
            {
                grid.setPage (page);
                for (const auto cell : { page * 8, page * 8 + 4 })
                {
                    grid.pressAt (grid.cellBounds (row, cell).getCentre());
                    grid.release();
                }
            }
            until ([&] { return step() == 1; });
            check (step() == 1, "doing just that finishes the step");
            main.setSize (880, 412);
            pump (300);
            check (grid.stepsPerPage() == 16 && ! o->stepText().contains (juce::String::fromUTF8 ("쪽을 넘겨")) && grid.page() == 0, "turned sideways, a page holds the whole bar and the words follow");
            main.setSize (412, 880);
            pump (300);
            check (grid.page() == 1, "and turned back, the page is the one that was open");
        }
        main.endGuide();
    }

    // 플러그인 설치가 끝나면 새 트랙에 저절로
    {
        main.setSize (1280, 800);
        main.showPluginImport();
        pump (60);
        snapshot ("89-plugin-install");
        const auto before = session.tracks().size();
        main.pluginsReady ({ describe (*findBuiltIn ("mda-piano")) });
        pump (120);
        check (main.overlay() == nullptr && session.tracks().size() == before + 1 && main.currentPanel() == MainComponent::Panel::plugins,
               "an installed plug-in goes onto a new track by itself");
        main.pluginsReady ({ describe (*findBuiltIn ("mda-piano")), describe (*findBuiltIn ("mda-dx10")) });
        pump (60);
        check (session.tracks().size() == before + 1 && main.snackbar().isVisible() && main.snackbar().actionLabel() == ui::u8 ("보기"), "several at once are only announced");
        main.snackbar().setVisible (false);
    }
    settings::setFlag ("welcomeClosed", true);
    main.showPanel (MainComponent::Panel::editor);
}

} // namespace pd
