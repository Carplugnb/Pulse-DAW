#pragma once

#include "TestUtils.h"
#include "../ui/AiPage.h"
#include "../ui/ExportCards.h"
#include "../ui/MainComponent.h"
#include "../ui/SettingsSheet.h"

namespace pd
{

/** 다른 AI 앱과 잇는 화면: 설정에서 켜기 · 주소 복사 · AI 가 한 일을 알리고 되돌리기 · 듣는 동안 덮기 · 뒤에 있다 돌아왔을 때. PD_UITEST_ONLY=ai
    (Pulse 안의 대화창은 UiTestChat.h) */
template <typename Snapshot, typename Pump>
void uiTestAi (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    main.setSize (1280, 800);
    session.newProject (Session::ProjectTemplate::empty);
    if (main.homeShown())
        main.closeHome();
    main.showSide (MainComponent::Side::none);
    main.showPanel (MainComponent::Panel::none);
    pump (120);
    auto& link = main.aiLink();
    const auto wasOn = link.isOn(), wasNearby = link.nearby();
    const auto wasLevel = link.level();
    link.setOn (false);
    link.renewAddress(); // 앞서 돌린 시험에서 말을 건 AI 앱을 잊는다
    link.setNearby (false);
    link.setLevel (ai::Level::change);
    main.aiAccounts().useServersForTest ("http://127.0.0.1:1"); // 화면에는 되는 기기처럼 보이게

    struct Asked { bool done = false, failed = true; juce::String text; int pictures = 0; };
    const auto ask = [&] (const char* tool, const char* arguments)
    {
        auto asked = std::make_shared<Asked>();
        link.endpoint().call (tool, juce::JSON::parse (juce::String::fromUTF8 (arguments)), "claude-ai", [asked] (juce::var r)
        {
            asked->done = true;
            asked->failed = (bool) r["isError"];
            asked->text = r["content"][0]["text"].toString();
            asked->pictures = r["content"].size() - 1;
        });
        return asked;
    };

    // 설정 → AI
    main.showSettingsMenu();
    pump (200);
    auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
    SettingsPage* settingsPage = nullptr;
    std::function<void (juce::Component&)> find = [&] (juce::Component& c)
    {
        if (auto* p = dynamic_cast<SettingsPage*> (&c))
            settingsPage = p;
        for (auto* child : c.getChildren())
            find (*child);
    };
    if (sheet != nullptr)
        find (*sheet);
    if (! check (settingsPage != nullptr && settingsPage->aiButton().isVisible() && ! settingsPage->aiButton().getBounds().isEmpty(), "settings has a row for AI"))
        return;
    snapshot ("120-settings-ai");
    settingsPage->aiButton().onClick();
    pump (300);
    // 정말로 눈에 보이는지: 부모가 모두 보이고, 놓인 자리가 화면 안이다
    const auto inView = [] (juce::Component& c, juce::Component& in)
    {
        for (auto* p = &c; p != &in; p = p->getParentComponent())
            if (p == nullptr || ! p->isVisible() || p->getBounds().isEmpty())
                return false;
        return in.getLocalBounds().contains (in.getLocalArea (&c, c.getLocalBounds()));
    };
    auto* hub = sheet != nullptr ? dynamic_cast<AiPage*> (sheet->content()) : nullptr;
    snapshot ("121-ai-hub");
    if (! check (hub != nullptr && sheet->title() == "AI" && inView (hub->card (ai::Who::chatgpt), *hub) && inView (hub->card (ai::Who::gemini), *hub) && inView (hub->card (ai::Who::claude), *hub) && ! inView (hub->talkButton(), *hub),
                 "it leads to the AI page, where one can be connected to talk with"))
        return;
    // 가장 흔히 쓰는 길 하나만 눈에 띈다 (이 판에서 되면)
    check (hub->card (ai::Who::chatgpt).mainButton().getButtonText() == (ai::Accounts::planAllowed() ? u8 ("ChatGPT 로 계속하기") : u8 ("키 넣기")) && hub->card (ai::Who::gemini).mainButton().getButtonText() == u8 ("키 넣기")
               && hub->card (ai::Who::chatgpt).otherButton().isVisible() == ai::Accounts::planAllowed(),
           "each says how: " + hub->card (ai::Who::chatgpt).mainButton().getButtonText());
    hub->viewport().setViewPosition (0, 100000);
    pump (100);
    snapshot ("121-ai-hub-more");
    check (inView (hub->appsButton(), *hub) || hub->viewport().getViewHeight() < 420, "and further down are the other AI apps");

    // → 다른 AI 앱에서 부탁하기
    hub->appsButton().onClick();
    pump (300);
    auto* page = dynamic_cast<AiAppsPage*> (sheet->content());
    if (! check (page != nullptr && ! link.isOn() && inView (page->onSwitch(), *page) && ! inView (page->copyButton(), *page) && ! inView (page->appControl(), *page), "the page for other AI apps starts with only the switch and what it means"))
        return;
    snapshot ("121-ai-off");

    page->onSwitch().setToggleState (true, juce::sendNotificationSync);
    pump (400);
    check (link.isOn() && page->statusText().isNotEmpty() && page->statusText() != u8 ("꺼짐") && inView (page->appControl(), *page) && inView (page->copyButton(), *page) && inView (page->openButton(), *page),
           "one switch turns it on, and the steps are there: " + page->statusText());
    link.pretendForTest (ai::Relay::State::connected, {});
    pump (400);
    check (page->statusText() == u8 ("준비됐어요") && inView (page->copyButton(), *page), "connected to the relay is not yet connected to an AI: " + page->statusText());
    snapshot ("122-ai-steps");
    page->copyButton().onClick();
    pump (60);
    check (juce::SystemClipboard::getTextFromClipboard() == link.address() && page->copyButton().getButtonText() == u8 ("복사했어요"), "the address goes to the clipboard");

    // 앱마다 넣는 곳과 조건이 다르다
    juce::String opened;
    page->openPage = [&opened] (const juce::String& address) { opened = address; };
    page->openButton().onClick();
    check (opened == "https://claude.ai/customize/connectors" && page->stepText().contains ("claude.ai"), "Claude's page to paste it in: " + opened);
    for (const auto& [index, where, what] : { std::tuple (1, "https://chatgpt.com/", "Add custom MCP server"), std::tuple (2, "https://gemini.google.com/", "Connected Apps") })
    {
        page->appControl().setSelected (index);
        page->appControl().onChange (index);
        pump (350);
        page->openButton().onClick();
        check (opened.startsWith (where) && page->stepText().contains (what) && inView (page->copyButton(), *page), "and the one of the next app: " + opened + ", " + page->stepText());
        snapshot (index == 1 ? "122-ai-steps-chatgpt" : "122-ai-steps-gemini");
    }
    page->appControl().setSelected (0);
    page->appControl().onChange (0);
    pump (350);

    const auto first = link.address();
    page->renew();
    check (link.address() != first && link.address().startsWith ("https://"), "and can be made anew");
    link.setLevel (ai::Level::look);
    page->nearbySwitch().setToggleState (true, juce::sendNotificationSync);
    pump (400);
    check (link.nearby(), "and the nearby way: " + link.nearbyAddress().upToFirstOccurrenceOf ("/mcp", false, false));
    for (const auto& [index, command] : { std::pair (0, "claude mcp add --scope user --transport http pulse "), std::pair (1, "codex mcp add pulse --url "), std::pair (2, "gemini mcp add --scope user --transport http pulse ") })
    {
        page->appControl().setSelected (index);
        page->appControl().onChange (index);
        pump (350);
        page->commandButton().onClick();
        check (juce::SystemClipboard::getTextFromClipboard() == command + link.nearbyAddress(), "one line for that company's tool on a computer: " + juce::String (command));
    }
    page->appControl().setSelected (0);
    page->appControl().onChange (0);
    pump (350);
    // AI 앱이 처음 말을 걸면 알리고, 걸음 대신 부탁해 볼 말이 나온다
    main.snackbar().setVisible (false);
    ask ("get_song", "{}");
    link.pretendForTest (ai::Relay::State::connected, "claude-ai");
    pump (400);
    check (page->statusText() == u8 ("Claude 와 이어져 있어요") && main.snackbar().isVisible() && main.snackbar().text() == u8 ("Claude 와 이어졌어요") && ! inView (page->copyButton(), *page) && inView (page->exampleButton (1), *page), "once an AI has called, the page says so and has things to ask: " + page->statusText());
    snapshot ("122-ai-linked");
    page->exampleButton (1).onClick();
    check (juce::SystemClipboard::getTextFromClipboard().contains (u8 ("믹스")), "one tap copies what to ask: " + juce::SystemClipboard::getTextFromClipboard());
    page->appControl().setSelected (1);
    page->appControl().onChange (1);
    pump (350);
    check (inView (page->copyButton(), *page) && ! inView (page->exampleButton (1), *page), "another app still has its steps to do");
    page->appControl().setSelected (0);
    page->appControl().onChange (0);
    pump (350);
    link.pretendForTest (ai::Relay::State::waiting, "claude-ai");
    pump (400);
    check (page->statusText() == u8 ("서버에 닿지 못했어요"), "and when the relay can't be reached: " + page->statusText());
    snapshot ("122-ai-waiting");
    link.pretendForTest (ai::Relay::State::connected, "claude-ai");
    main.snackbar().setVisible (false);
    sheet->back();
    pump (200);
    hub = dynamic_cast<AiPage*> (sheet->content());
    check (hub != nullptr && sheet->depth() == 2, "back leads to the AI page again");

    // 보기만: 거절한다
    auto a = ask ("add_tracks", R"({"tracks":[{"sound":"warm pad"}]})");
    pump (200);
    check (a->done && a->failed && session.tracks().size() <= 1 && ! main.snackbar().isVisible(), "with looking only nothing changes, and nobody is told");
    hub->levelControl().setSelected (1);
    hub->levelControl().onChange (1);
    check (link.level() == ai::Level::change, "one press lets it change things too");

    // AI 가 고치면 알리고, 되돌리기 단추가 있다
    main.showOverlay (nullptr);
    pump (300);
    const auto before = session.tracks().size();
    a = ask ("add_tracks", R"({"tracks":[{"sound":"studio drums","name":"드럼"},{"sound":"finger","name":"베이스"},{"sound":"warm pad","name":"패드"}]})");
    pump (400);
    check (a->done && ! a->failed && session.tracks().size() == before + 3 && main.snackbar().isVisible() && main.snackbar().text() == u8 ("Claude · 트랙 3개를 만들었어요") && main.snackbar().actionLabel() == u8 ("되돌리기"),
           "what the AI does is told, with a way back: " + main.snackbar().text());
    snapshot ("123-ai-told");
    main.perform (Action::undo);
    pump (200);
    check (session.tracks().size() == before && ! main.snackbar().isVisible(), "undo takes all three back at once");
    main.perform (Action::redo);
    pump (200);
    ask ("write_notes", R"({"track":"드럼","grid":"kick: x...x...x...x...\nclap: ....x.......x...\nhat: ..x...x...x...x.","times":4})");
    ask ("write_notes", R"({"track":"베이스","phrase":"A1/1.5 A1/0.5 C2/1 E2/1 | F1/4 | C2/4 | G1/4 |"})");
    a = ask ("show", R"({"what":"piano_roll","track":"드럼"})");
    pump (500);
    check (a->done && ! a->failed && main.currentPanel() == MainComponent::Panel::editor, "it can open the piano roll");
    snapshot ("124-ai-piano-roll");
    a = ask ("show", R"({"what":"mixer"})");
    pump (300);
    check (! a->failed && main.currentPanel() == MainComponent::Panel::mixer, "and the mixer");
    a = ask ("look", "{}");
    pump (400);
    check (a->done && ! a->failed && a->pictures == 1 && a->text.contains ("1280 by 800"), "and sees the screen: " + a->text);

    // 듣는 동안에는 곡을 덮고, 뒤로 가기로 멈출 수 있다
    a = ask ("listen", R"({"from":"1","to":"5"})");
    pump (60);
    ProgressCard* card = nullptr;
    for (auto* c : main.getChildren())
        if (auto* p = dynamic_cast<ProgressCard*> (c); p != nullptr && p->isVisible())
            card = p;
    check (card != nullptr && card->getBounds() == main.getLocalBounds() && ! a->done, "while it listens the song is covered");
    snapshot ("125-ai-listening");
    for (int i = 0; i < 600 && ! a->done; ++i)
        pump (50);
    pump (100);
    auto covered = false;
    for (auto* c : main.getChildren())
        covered = covered || dynamic_cast<ProgressCard*> (c) != nullptr;
    check (a->done && ! a->failed && a->pictures == 1 && ! covered, "and uncovered when it is done");
    a = ask ("listen", R"({"by_track":true})");
    pump (40);
    if (! a->done)
        main.backPressed();
    for (int i = 0; i < 600 && ! a->done; ++i)
        pump (50);
    check (a->done && a->failed && a->text.contains ("stopped"), "back stops it, and the AI is told so: " + a->text);

    // 뒤에 있는 동안 한 일은 돌아왔을 때 한 줄로
    main.snackbar().setVisible (false);
    main.setAway (true);
    ask ("set_song", R"({"bpm":95})");
    ask ("change_tracks", R"({"tracks":[{"track":"베이스","volume_db":-6}]})");
    pump (300);
    check (! main.snackbar().isVisible(), "behind another app nothing is shown");
    main.setAway (false);
    pump (200);
    check (main.snackbar().isVisible() && main.snackbar().text() == u8 ("그동안 AI 가 2가지를 바꿨어요") && main.snackbar().actionLabel() == u8 ("보기"), "and coming back one line tells: " + main.snackbar().text());
    main.showAi();
    pump (400);
    sheet = dynamic_cast<ui::Sheet*> (main.overlay());
    hub = sheet != nullptr ? dynamic_cast<AiPage*> (sheet->content()) : nullptr;
    if (check (hub != nullptr, "the AI page opens by itself too"))
    {
        const auto lines = hub->historyText();
        check (lines.size() == 8 && lines[0].contains (u8 ("베이스")) && lines[1].contains ("95 BPM"), "with what the AI did, newest first: " + lines.joinIntoString (" / ", 0, 3));
        hub->viewport().setViewPosition (0, 100000);
        pump (100);
        snapshot ("126-ai-history");
    }

    // 휴대폰 크기 (눕힌 것과 세운 것): 이어지기 전과 뒤
    for (const auto& [w, h, name] : { std::tuple (780, 360, "127-ai-phone"), std::tuple (384, 800, "128-ai-phone-upright") })
        for (const auto linked : { false, true })
        {
            main.setSize (w, h);
            link.pretendForTest (ai::Relay::State::connected, linked ? "claude-ai" : "");
            main.showAi();
            pump (400);
            const auto shot = juce::String (name) + (linked ? "-linked" : "-steps");
            auto* s = dynamic_cast<ui::Sheet*> (main.overlay());
            auto* front = s != nullptr ? dynamic_cast<AiPage*> (s->content()) : nullptr;
            if (! check (front != nullptr && inView (front->card (ai::Who::chatgpt).mainButton(), *front), shot + ": connecting one to talk with is in view"))
                continue;
            if (! linked)
                snapshot (juce::String (name) + "-hub");
            front->appsButton().onClick();
            pump (300);
            if (auto* p = dynamic_cast<AiAppsPage*> (s->content()))
            {
                snapshot (shot);
                check (inView (p->onSwitch(), *p) && (h < 500 || inView (linked ? p->exampleButton (0) : p->copyButton(), *p)), shot + ": the switch and the next thing to do are in view");
                p->viewport().setViewPosition (0, 300);
                pump (80);
                snapshot (shot + "-more");
            }
        }
    main.setSize (1280, 800);
    main.showOverlay (nullptr);
    link.setOn (wasOn);
    link.setNearby (wasNearby);
    link.setLevel (wasLevel);
    main.aiAccounts().useServersForTest ({});
    main.showPanel (MainComponent::Panel::none);
    session.newProject (Session::ProjectTemplate::empty);
    main.snackbar().setVisible (false);
    pump (150);
}

} // namespace pd
