#pragma once

#include "FakeMinds.h"
#include "../ui/AiPage.h"
#include "../ui/ChatView.h"
#include "../ui/MainComponent.h"

namespace pd
{

/** Pulse 안의 AI 대화창: 잇기 · 부탁하기 · 되돌리기 · 안 될 때 · 휴대폰을 세우고 눕혔을 때. 서비스는 기기 안의 흉내다. PD_UITEST_ONLY=ai */
template <typename Snapshot, typename Pump, typename LastMenu>
void uiTestChat (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump, const LastMenu& lastMenu)
{
    using ai::Who;
    using Kind = ai::Chat::Line::Kind;
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    const auto until = [&] (int ms, const std::function<bool()>& done)
    {
        for (int i = 0; i < ms / 10 && ! done(); ++i)
            pump (10);
        return done();
    };
    // 정말로 눈에 보이고, 다른 것에 덮이지 않았는지
    const auto inView = [&] (juce::Component& c)
    {
        for (auto* p = &c; p != &main; p = p->getParentComponent())
            if (p == nullptr || ! p->isVisible() || p->getBounds().isEmpty())
                return false;
        const auto at = main.getLocalArea (&c, c.getLocalBounds());
        auto* hit = main.getComponentAt (at.getCentre());
        return main.getLocalBounds().contains (at) && hit != nullptr && (hit == &c || c.isParentOf (hit));
    };
    const auto press = [] (juce::Button& b) { if (b.isEnabled() && b.onClick) b.onClick(); };

    test::FakeMinds minds;
    auto& accounts = main.aiAccounts();
    auto& chat = main.aiChat();
    auto& view = main.chatView();
    accounts.useServersForTest (minds.base());
    for (const auto w : ai::everyone)
        accounts.forget (w);
    view.hasKeyboard = [] { return false; };
    const auto wasLevel = main.aiLink().level();
    main.aiLink().setLevel (ai::Level::change);
    main.setSize (1280, 800);
    main.showOverlay (nullptr);
    session.newProject (Session::ProjectTemplate::empty);
    if (main.homeShown())
        main.closeHome();
    main.showSide (MainComponent::Side::none);
    main.showPanel (MainComponent::Panel::none);
    main.snackbar().setVisible (false);
    pump (300);

    // 이어 둔 것이 없으면 화면에 단추도 없다. 설정으로 열면 누구와 할지 고른다
    check (! main.viewBar().chatButton().isVisible() && ! main.perform (Action::toggleChat), "without an AI there is no button for it");
    main.showChat();
    pump (300);
    check (main.currentSide() == MainComponent::Side::chat && view.showsSetup() && inView (view.card (Who::chatgpt).mainButton()) && inView (view.card (Who::gemini).mainButton()) && inView (view.card (Who::claude).mainButton()) && ! view.field().isVisible(),
           "the chat first asks whom to talk with");
    snapshot ("130-chat-setup");

    // 키 넣기: 틀린 키는 까닭을 말하고, 맞으면 바로 대화로
    press (view.card (Who::gemini).mainButton());
    pump (300);
    auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
    auto* keyPage = sheet != nullptr ? dynamic_cast<AiKeyPage*> (sheet->content()) : nullptr;
    if (! check (keyPage != nullptr && inView (keyPage->pasteButton()) && inView (keyPage->openButton()) && inView (keyPage->field()), "a key has a page of its own"))
        return;
    snapshot ("131-chat-key");
    juce::SystemClipboard::copyTextToClipboard ("AIzaWrong1234567890abcdefghijkABCD");
    press (keyPage->pasteButton());
    until (5000, [&] { return accounts.of (Who::gemini).busy == ai::Accounts::Busy::no; });
    pump (300);
    check (keyPage->statusText().contains (u8 ("받아 주지 않아요")) && main.overlay() == sheet, "a wrong key says so, right there: " + keyPage->statusText());
    snapshot ("131-chat-key-wrong");
    juce::SystemClipboard::copyTextToClipboard (juce::String (" ") + test::FakeMinds::geminiKey + "\n");
    press (keyPage->pasteButton());
    until (5000, [&] { return accounts.of (Who::gemini).connected; });
    pump (500);
    check (main.overlay() == nullptr && main.currentSide() == MainComponent::Side::chat && ! view.showsSetup() && inView (view.field()) && inView (view.suggestion (0)) && main.snackbar().isVisible() && main.snackbar().text() == u8 ("Gemini 와 이어졌어요") && inView (main.viewBar().chatButton()),
           "the right one goes straight to the chat: " + main.snackbar().text());
    main.snackbar().setVisible (false);
    pump (100);
    snapshot ("132-chat-empty");

    // 좁은 화면에서 브라우저가 덮고 있어도, 고른 영역이 보이게 비킨다 (대화 칸이 아니어도)
    main.setSize (384, 800);
    pump (200);
    main.showSide (MainComponent::Side::browser);
    pump (300);
    main.perform (Action::toggleMixer);
    pump (300);
    check (main.currentSide() == MainComponent::Side::none && main.currentPanel() == MainComponent::Panel::mixer, "on a phone, choosing the mixer closes the browser that covered it");
    main.showPanel (MainComponent::Panel::none);
    main.setSize (1280, 800);
    main.showChat();
    pump (300);

    // 막대의 단추로 여닫기
    press (main.viewBar().chatButton());
    pump (300);
    check (main.currentSide() == MainComponent::Side::none && ! view.isVisible(), "its button closes it");
    press (main.viewBar().chatButton());
    pump (300);
    check (inView (view.field()) && view.getWidth() >= 300 && view.getWidth() <= 380 && view.getX() <= main.viewBar().getRight(), "and opens it beside the song: " + view.getBounds().toString());

    // 부탁: 권하는 말을 한 번 톡
    minds.next ({ { u8 ("좋아요, "), u8 ("드럼부터 놓을게요.") }, { { "add_tracks", juce::String::fromUTF8 (R"({"tracks":[{"sound":"studio drums","name":"드럼"},{"sound":"finger","name":"베이스"}]})") } }, 200, {}, {}, 150 });
    minds.next ({ {}, { { "write_notes", juce::String::fromUTF8 (R"({"track":"드럼","grid":"kick: x...x...x...x...\nsnare: ....x.......x...\nhat: ..x...x...x...x.","times":8})") }, { "write_notes", juce::String::fromUTF8 (R"({"track":"베이스","phrase":"A1/1.5 A1/0.5 C2/1 E2/1 | F1/4 | C2/4 | G1/4 |","times":2})") } }, 200, {}, {}, 100 });
    minds.next ({ { u8 ("**드럼**과 **베이스**로 8마디를 만들었어요. "), u8 ("드럼은 정박에 킥을 두고,\n- 스네어는 2박과 4박\n- 하이햇은 사이사이\n\n베이스는 Am · F · C · G 를 따라가요. 재생해서 들어 보세요.") }, {}, 200, {}, {}, 60 });
    const auto asked = view.suggestion (0).getButtonText();
    const auto tracksBefore = session.tracks().size();
    check (asked.contains (u8 ("드럼과 베이스")), "a song with nothing in it yet gets ways to start: " + asked);
    press (view.suggestion (0));
    check (chat.isBusy() && view.shownText().size() == 1 && view.shownText()[0] == asked && ! view.suggestion (0).isVisible() && chat.doing() == u8 ("생각하는 중…"), "one tap asks: " + asked);
    snapshot ("133-chat-thinking");
    until (5000, [&] { return view.shownText().size() == 2; });
    snapshot ("133-chat-writing");
    until (10000, [&] { return chat.state() == ai::Chat::State::working || ! chat.isBusy(); });
    snapshot ("133-chat-working");
    check (until (20000, [&] { return ! chat.isBusy(); }) && session.tracks().size() == tracksBefore + 2 && minds.left() == 0, "and the song has it: " + juce::String (session.tracks().size()) + " tracks");
    pump (200);
    check (view.shownText().size() == 6 && view.undoButton().isVisible() && inView (view.undoButton()) && view.undoButton().getButtonText() == u8 ("3가지 모두 되돌리기") && ! main.snackbar().isVisible(), "what was done is in the talk, with a way back: " + view.shownText().joinIntoString (" | "));
    snapshot ("134-chat-done");
    press (view.undoButton());
    pump (300);
    check (session.tracks().size() == tracksBefore && session.isBlank(), "one press takes all of it back");
    check (! view.undoButton().isVisible() && view.shownText()[view.shownText().size() - 1].contains (u8 ("되돌렸어요")), "and it says so: " + view.shownText()[view.shownText().size() - 1]);

    // 직접 적기: 자판의 줄바꿈은 줄바꿈이고, 글이 길어지면 칸이 커진다. 달린 키보드에서는 엔터가 보내기
    const auto oneLine = view.field().getHeight();
    view.field().setText (u8 ("첫 줄"), true);
    pump (60);
    check (view.sendButton().isEnabled(), "with something written it can be sent");
    view.field().keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    check (! chat.isBusy(), "with the keyboard on the screen, return is only a new line");
    view.field().setText (u8 ("첫 줄\n둘째 줄\n셋째 줄은 조금 길어서 저절로 넘어가는지도 함께 봐요 이렇게 길게 적으면 돼요"), true);
    pump (60);
    check (view.field().getHeight() >= oneLine * 2, "the box grows with the text: " + juce::String (oneLine) + " to " + juce::String (view.field().getHeight()));
    snapshot ("135-chat-long-text");
    minds.next ({ { u8 ("네.") } });
    press (view.sendButton());
    check (until (5000, [&] { return ! chat.isBusy(); }) && view.field().isEmpty() && view.field().getHeight() == oneLine, "sending empties it");

    // 멈추기
    minds.next ({ { "a ", "b ", "c ", "d ", "e ", "f " }, {}, 200, {}, {}, 300 });
    view.say (u8 ("천천히 말해 줘"));
    until (3000, [&] { return chat.state() == ai::Chat::State::writing; });
    press (view.sendButton());
    check (until (1500, [&] { return ! chat.isBusy(); }) && ! view.sendButton().isEnabled(), "the same button stops it");

    // 안 될 때: 까닭과 단추
    minds.next ({ {}, {}, 429, R"({"error":{"code":429,"message":"Quota","details":[{"violations":[{"quotaId":"PerDay"}]}]}})" });
    view.say (u8 ("코드 바꿔 줘"));
    until (5000, [&] { return ! chat.isBusy(); });
    pump (150);
    check (chat.lines().back().kind == Kind::trouble && inView (view.againButton()) && inView (view.fixButton()) && view.fixButton().getButtonText() == u8 ("모델 고르기"), "when the day's share is used up it offers another model: " + chat.lines().back().text);
    snapshot ("136-chat-limit");
    press (view.fixButton());
    pump (100);
    {
        juce::StringArray entries;
        std::function<void()> flash;
        const auto menu = lastMenu();
        for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
        {
            entries.add (it.getItem().text);
            if (it.getItem().text == "Gemini 3.8 Flash")
                flash = it.getItem().action;
        }
        check (flash != nullptr && entries.contains ("Gemini Helium") && entries.contains (u8 ("다른 AI 잇기 · 끊기…")), "the menu has the models: " + entries.joinIntoString (" / "));
        juce::PopupMenu::dismissAllActiveMenus();
        if (flash)
            flash();
    }
    check (accounts.model (Who::gemini).id == "gemini-3.8-flash", "and picking one takes: " + accounts.model (Who::gemini).id);
    minds.next ({ { u8 ("바꿨어요.") } });
    press (view.againButton());
    check (until (5000, [&] { return ! chat.isBusy(); }) && chat.lines().back().text == u8 ("바꿨어요.") && minds.asked().back().path.contains ("gemini-3.8-flash"), "trying again goes to that one");
    // 키가 막혔을 때
    minds.next ({ {}, {}, 403, R"({"error":{"code":403,"message":"blocked","status":"PERMISSION_DENIED"}})" });
    view.say (u8 ("한 번 더"));
    until (5000, [&] { return ! chat.isBusy(); });
    pump (150);
    check (view.showsSetup() && view.card (Who::gemini).problem().isNotEmpty() && ! main.viewBar().chatButton().isVisible(), "a key that no longer works leads back to connecting: " + view.card (Who::gemini).problem());
    snapshot ("137-chat-key-lost");
    accounts.useKey (Who::gemini, test::FakeMinds::geminiKey);
    until (5000, [&] { return accounts.of (Who::gemini).connected; });
    pump (300);
    check (! view.showsSetup() && view.shownText().size() > 5, "and once it works again the talk is still there");
    main.snackbar().setVisible (false);

    // 새 대화
    press (view.freshButton());
    pump (100);
    check (view.shownText().isEmpty() && inView (view.suggestion (0)), "a new talk starts clean");

    // ChatGPT 로 로그인
    if (ai::Accounts::planAllowed())
    {
        const auto openBrowser = std::exchange (accounts.onBrowser, nullptr);
        juce::String address;
        accounts.onBrowser = [&address] (const juce::String& a) { address = a; };
        main.showAi();
        pump (300);
        sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        auto* hub = sheet != nullptr ? dynamic_cast<AiPage*> (sheet->content()) : nullptr;
        if (check (hub != nullptr && inView (hub->talkButton()), "the AI page now opens the talk"))
        {
            snapshot ("138-ai-hub-connected");
            press (hub->card (Who::chatgpt).mainButton());
            until (5000, [&] { return address.isNotEmpty(); });
            pump (400);
            check (accounts.isWaitingForBrowser() && hub->card (Who::chatgpt).mainButton().getButtonText() == u8 ("그만두기"), "while the browser is open it waits: " + hub->card (Who::chatgpt).detail());
            snapshot ("138-ai-hub-waiting");
            const auto back = minds.approve (address);
            juce::Thread::launch ([back] { net::Exchange x; net::Stopper s; x.address = back; net::exchange (x, s); });
            until (15000, [&] { return accounts.of (Who::chatgpt).connected; });
            pump (400);
            check (accounts.of (Who::chatgpt).plan && main.overlay() == nullptr && main.currentSide() == MainComponent::Side::chat && main.snackbar().text().contains (u8 ("ChatGPT 요금제로")) && view.whoButton().getButtonText() == "ChatGPT", "signed in, it goes to the chat and says whose plan it uses: " + main.snackbar().text());
            snapshot ("139-chat-plan");
            main.snackbar().setVisible (false);
        }
        accounts.onBrowser = openBrowser;
    }

    // 휴대폰: 세우면 아래에서 올라온 판, 눕히면 왼쪽 칸이나 전체. 자리마다 곡이 함께 보이는지
    session.newProject (Session::ProjectTemplate::empty);
    for (const auto& [w, h, name] : { std::tuple (384, 800, "140-chat-upright"), std::tuple (360, 640, "141-chat-small"), std::tuple (780, 360, "142-chat-sideways"), std::tuple (640, 360, "143-chat-small-sideways") })
    {
        const juce::String n (name);
        chat.startOver();
        main.showSide (MainComponent::Side::none);
        main.setSize (w, h);
        pump (250);
        auto& bar = main.viewBar();
        juce::String crowded;
        juce::Array<juce::Component*> buttons;
        for (auto* c : bar.getChildren())
            if (dynamic_cast<IconButton*> (c) != nullptr && c->isVisible()) // 손가락 몫의 여백(TouchMargin)은 겹쳐도 된다
                buttons.add (c);
        for (auto* c : buttons)
        {
            if (! bar.getLocalBounds().contains (c->getBounds()) || juce::jmin (c->getWidth(), c->getHeight()) < 34)
                crowded << c->getName() << " " << c->getBounds().toString() << "; ";
            for (auto* o : buttons)
                if (o != c && o->getBounds().intersects (c->getBounds()))
                    crowded << c->getName() << " over " << o->getName() << "; ";
        }
        if (buttons.size() != 7)
            crowded << buttons.size() << " buttons";
        check (crowded.isEmpty() && bar.chatButton().isVisible(), n + ": seven buttons fit: " + (crowded.isEmpty() ? bar.chatButton().getBounds().toString() : crowded));
        snapshot (n + "-bar");

        press (bar.chatButton());
        pump (400);
        check (inView (view.field()) && inView (view.sendButton()) && inView (view.whoButton()) && inView (view.closeButton()), n + ": the box to write in is there: " + view.getBounds().toString());
        const auto upright = w < 700 && h > w;
        if (upright)
            check (view.getY() >= main.getHeight() / 5 && view.getBottom() <= bar.getY() + 1 && view.getWidth() == w, n + ": the tracks are still seen above it");
        snapshot (n + "-empty");
        // 화면 자판이 올라오면: 적는 칸은 그 위에, 앞의 말과 트랙도 함께 보인다. 다른 칸에 적을 때는 이 칸이 움직이지 않는다
        {
            const auto before = view.getBounds();
            const auto visible = h - (upright ? h * 38 / 100 : h * 55 / 100);
            check (! main.fitChat (&main.browser().searchBox(), visible) && view.getBounds() == before, n + ": typing elsewhere leaves it alone");
            const auto fits = main.fitChat (&view.field(), visible);
            const auto line = main.getLocalArea (&view.field(), view.field().getLocalBounds());
            check (fits && line.getBottom() <= visible && line.getHeight() >= 36 && view.getY() >= main.getLocalArea (&main.arrange(), main.arrange().getLocalBounds()).getY() - 60 && view.viewport().getHeight() >= (upright ? 110 : 30),
                   n + ": with the keyboard up the line being typed is right above it: to " + juce::String (line.getBottom()) + " of " + juce::String (visible) + ", the talk has " + juce::String (view.viewport().getHeight()));
            snapshot (n + "-typing");
            check (! main.fitChat (nullptr, 0) && view.getBounds() == before, n + ": and goes back when the keyboard does");
        }
        view.field().grabKeyboardFocus();
        minds.next ({ { u8 ("만들어 볼게요.") }, { { "add_tracks", juce::String::fromUTF8 (R"({"tracks":[{"sound":"warm pad","name":"패드"}]})") }, { "write_notes", juce::String::fromUTF8 (R"({"track":"패드","phrase":"A3+C4+E4/4 | F3+A3+C4/4 | C4+E4+G4/4 | G3+B3+D4/4 |"})") } } });
        minds.next ({ {}, { { "show", juce::String::fromUTF8 (R"({"what":"piano_roll","track":"패드"})") } } });
        minds.next ({ { u8 ("잔잔한 코드 네 마디를 패드로 넣었어요. 더 어둡게 할까요?") } });
        view.field().setText (u8 ("잔잔한 코드 진행 하나 만들어 줘"), true);
        pump (60);
        press (view.sendButton());
        check (chat.isBusy() && ! view.field().hasKeyboardFocus (true), n + ": sent, and the keyboard goes away so the song can be seen");
        until (15000, [&] { return ! chat.isBusy(); });
        pump (400);
        check (chat.lines().size() >= 5 && chat.lines().back().text.contains (u8 ("더 어둡게")) && main.currentPanel() == MainComponent::Panel::editor, n + ": done, and the piano roll is open: " + view.shownText().joinIntoString (" | "));
        snapshot (n + "-done");
        if (view.isShort())
        {
            check (w < 700 && inView (view.field()) && view.getHeight() <= ChatView::shortHeight, n + ": folded to one line so the piano roll is seen");
            const auto roll = main.getLocalArea (&main.pianoRoll(), main.pianoRoll().getLocalBounds());
            check (! roll.intersects (view.getBounds()) && roll.getHeight() > 60, n + ": and nothing covers the notes: " + roll.toString() + " over " + view.getBounds().toString());
            press (bar.chatButton());
            pump (300);
            check (main.currentSide() == MainComponent::Side::chat && ! view.isShort(), n + ": its button unfolds it");
            check (inView (view.undoButton()), n + ": opened again, there is the way back");
            snapshot (n + "-again");
            // 펴 둔 채로 다른 영역을 고르면 비켜 준다
            main.perform (Action::toggleMixer);
            pump (300);
            check (view.isShort() && main.currentPanel() == MainComponent::Panel::mixer, n + ": and it steps aside for the mixer");
            snapshot (n + "-mixer");
        }
        // 돌려도 쓰던 대로
        if (upright)
        {
            view.field().setText (u8 ("적다가 돌려도 남는다"), true);
            pump (60);
            main.setSize (h, w);
            pump (300);
            check (view.isVisible() && (h < 700 || ! view.isShort()) && view.field().getText().isNotEmpty() && inView (view.field()), n + ": turned on its side, the talk and the words being typed are still there");
            snapshot (n + "-turned");
            view.field().clear();
            main.setSize (w, h);
            pump (300);
        }
        // 뒤로 가기로 닫힌다
        main.backPressed();
        pump (300);
        check (main.currentSide() == MainComponent::Side::none || main.currentPanel() == MainComponent::Panel::none, n + ": back closes it");
        main.showSide (MainComponent::Side::none);
        main.showPanel (MainComponent::Panel::none);
        for (auto* t : session.tracks())
            session.deleteTrack (*t);
        // 알림은 적는 칸을 덮지 않는다
        for (const auto withChat : { true, false })
        {
            main.showSide (withChat ? MainComponent::Side::chat : MainComponent::Side::none);
            pump (300);
            main.snackbar().show (u8 ("트랙을 지웠어요"), u8 ("되돌리기"), [] {});
            pump (50);
            if (withChat)
                check (inView (view.field()) && ! main.snackbar().getBounds().intersects (main.getLocalArea (&view.field(), view.field().getLocalBounds())) && main.getLocalBounds().contains (main.snackbar().getBounds()),
                       n + ": a notice leaves the line being typed alone: " + main.snackbar().getBounds().toString());
            main.snackbar().setVisible (false);
        }
    }

    // 다시 넓게: 고르는 화면이 좁은 곳에서도 되는지
    for (const auto w : ai::everyone)
        accounts.forget (w);
    main.setSize (384, 800);
    main.showChat();
    pump (400);
    check (view.showsSetup() && inView (view.card (Who::chatgpt).mainButton()), "on a phone the choice of AI is in the same place");
    snapshot ("144-chat-upright-setup");
    main.showSide (MainComponent::Side::none);
    main.setSize (1280, 800);
    accounts.useServersForTest ({});
    chat.startOver();
    main.aiLink().setLevel (wasLevel);
    view.hasKeyboard = [] { return systeminfo::hasKeyboard(); };
    session.newProject (Session::ProjectTemplate::empty);
    main.snackbar().setVisible (false);
    pump (200);
}

} // namespace pd
