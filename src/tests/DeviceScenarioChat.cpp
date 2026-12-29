#include "DeviceScenario.h"
#include "FakeMinds.h"
#include "../ui/ChatView.h"
#include "../ui/SystemInfo.h"
#include <ctime>

namespace pd
{

/** 101: Pulse 안의 AI 대화창. 서비스는 이 기기 안의 흉내 서버다 (FakeMinds.h): 진짜 계정은 쓰지 않는다.
    진짜 세 서비스에는 틀린 키만 한 번씩 보내서, 이 기기에서 그 서버까지 닿아 답(“그런 키는 없다”)을 읽는지 본다. */
void DeviceScenario::buildChat()
{
    using ai::Who;
    if (main_.aiAccounts().any())
    {
        // 누가 쓰는 기기다: 이어 둔 계정과 대화를 건드리지 않는다
        then (0, [this] { log ("an AI account is connected on this device: leaving it alone, nothing was tried"); });
        return;
    }
    struct State
    {
        test::FakeMinds minds;
        juce::String browser;
        int tracks = 0, dropped = 0;
        double since = 0.0;
        juce::int64 cpu = 0;
        std::function<void (const juce::String&)> openBrowser;
    };
    auto s = std::make_shared<State>();
    auto& accounts = main_.aiAccounts();
    auto& chat = main_.aiChat();
    auto& view = main_.chatView();
    const auto idle = [&chat] { return ! chat.isBusy(); };
    const auto line = [&chat] (int fromEnd) { return (int) chat.lines().size() > fromEnd ? chat.lines()[chat.lines().size() - 1 - (size_t) fromEnd].text : juce::String(); };

    busySong();
    then (800, [this]
    {
        if (session_.isPlaying())
            session_.togglePlay();
        main_.showChat();
    });
    then (700, [this, &view]
    {
        check (view.isVisible() && view.showsSetup(), "without an account the chat asks whom to talk with");
        snap ("chat1-setup");
    });

    // 진짜 서버들: 틀린 키
    static constexpr std::pair<Who, const char*> wrong[] { { Who::gemini, "AIzaSyPulseTestNotARealKey0000000000000" }, { Who::chatgpt, "sk-proj-PulseTestNotARealKey000000000000" }, { Who::claude, "sk-ant-api03-PulseTestNotARealKey00000000" } };
    for (const auto& [who, key] : wrong)
    {
        then (100, [&accounts, s, who = who, key = key]
        {
            s->since = juce::Time::getMillisecondCounterHiRes();
            accounts.useKey (who, key);
        });
        waitUntil (ai::nameOf (who) + "'s own server", 60000, [&accounts, who = who] { return accounts.of (who).busy == ai::Accounts::Busy::no; });
        then (50, [this, &accounts, s, who = who]
        {
            const auto& why = accounts.of (who).problem;
            const auto ms = juce::String (juce::Time::getMillisecondCounterHiRes() - s->since, 0) + " ms";
            if (why.contains (juce::String::fromUTF8 ("받아 주지 않아요")))
                check (true, "the real server of " + ai::nameOf (who) + " was reached and refused a made-up key (" + ms + ")");
            else if (! ai::Accounts::canReach() || why.contains (juce::String::fromUTF8 ("인터넷")))
                log ("could not reach " + ai::nameOf (who) + " from here (" + ms + "): " + why);
            else
                check (false, "the real server of " + ai::nameOf (who) + " answered something else (" + ms + "): " + why);
        });
    }
    then (200, [this] { snap ("chat2-wrong-keys"); });

    // 흉내 서버와: 키를 넣으면 대화가 열린다
    then (100, [&accounts, s]
    {
        accounts.useServersForTest (s->minds.base());
        accounts.useKey (Who::gemini, test::FakeMinds::geminiKey);
    });
    waitUntil ("the key to be checked", 15000, [&accounts] { return accounts.of (Who::gemini).connected; });
    then (600, [this, &view]
    {
        const auto file = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PocketDAW").getChildFile ("ai.accounts");
        juce::MemoryBlock kept;
        file.loadFileAsData (kept);
        const auto plain = juce::String::fromUTF8 (static_cast<const char*> (kept.getData()), (int) kept.getSize()).contains (test::FakeMinds::geminiKey);
        check (view.isVisible() && ! view.showsSetup() && kept.getSize() > 0, "with a key it can talk");
       #if JUCE_ANDROID
        check (! plain, "and the key is locked away, not written plainly (" + juce::String ((int) kept.getSize()) + " bytes)");
       #else
        juce::ignoreUnused (plain);
       #endif
        snap ("chat3-empty");
    });

    // 적기: 화면 자판이 올라와도 적는 칸이 보인다
    then (100, [this, &view] { tapOn (view.field()); });
    waitUntil ("the on-screen keyboard", 5000, []
    {
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        return d != nullptr && d->keyboardInsets.getBottom() > 0;
    });
    then (700, [this, &view]
    {
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const auto keyboard = d != nullptr ? d->keyboardInsets.getBottom() : 0;
        if (keyboard > 0)
        {
            const auto edge = juce::roundToInt (d->logicalBounds.getBottom()) - keyboard;
            const auto field = view.field().getScreenBounds();
            check (field.getBottom() <= edge + 1, "the line being typed stays above the on-screen keyboard (ends at " + juce::String (field.getBottom()) + ", keyboard from " + juce::String (edge) + ")");
        }
        else
            log ("no on-screen keyboard here");
        snap ("chat4-typing");
    });
    then (100, [this, s, &view]
    {
        s->tracks = session_.tracks().size();
        s->minds.next ({ { juce::String::fromUTF8 ("패드를 하나 "), juce::String::fromUTF8 ("더할게요.") }, { { "add_tracks", juce::String::fromUTF8 (R"({"tracks":[{"sound":"warm pad","name":"패드"}]})") } }, 200, {}, {}, 200 });
        s->minds.next ({ {}, { { "write_notes", juce::String::fromUTF8 (R"({"track":"패드","phrase":"A3+C4+E4/4 | F3+A3+C4/4 | C4+E4+G4/4 | G3+B3+D4/4 |"})") } } });
        s->minds.next ({ { juce::String::fromUTF8 ("잔잔한 코드 네 마디를 넣었어요."), juce::String::fromUTF8 (" 들어 보세요.") }, {}, 200, {}, {}, 200 });
        view.field().setText (juce::String::fromUTF8 ("잔잔한 코드 네 마디 넣어 줘"), true);
    });
    then (250, [this, s, &view]
    {
        s->since = juce::Time::getMillisecondCounterHiRes();
        tapOn (view.sendButton());
    });
    then (300, [this] { snap ("chat5-thinking"); });
    waitUntil ("the answer", 20000, idle, 20);
    then (400, [this, s, &chat, &view, line]
    {
        check (session_.tracks().size() == s->tracks + 1 && chat.lines().size() == 5 && view.undoButton().isVisible(), "a wish typed in is done and answered (" + juce::String (juce::Time::getMillisecondCounterHiRes() - s->since, 0) + " ms): " + line (0));
        snap ("chat6-done");
    });
    then (100, [this, &view] { tapOn (view.undoButton()); });
    then (900, [this, s] { check (session_.tracks().size() == s->tracks, "and one press takes it back"); });

    // 곡을 트는 동안 부탁해도 소리가 끊기지 않는지는 숫자로 남긴다
    then (100, [this, s, &chat]
    {
        s->minds.next ({ {}, { { "get_song", "{}" }, { "add_tracks", R"({"tracks":[{"sound":"warm pad"}]})" }, { "look", "{}" } } });
        s->minds.next ({ { "OK." } });
        session_.seek (0.0);
        session_.togglePlay();
        s->dropped = lateSounds();
        chat.say ("While it plays");
    });
    waitUntil ("the answer while playing", 20000, idle, 20);
    then (1500, [this, s]
    {
        log ("BENCH asking for things while the song plays: " + juce::String (lateSounds() - s->dropped) + " late blocks");
        check (session_.isPlaying(), "the song goes on playing");
        session_.togglePlay();
    });

    // 뒤에 있는 동안에도 끝까지 한다: 답 사이에 6초씩 걸리는 AI
    then (500, [this]
    {
        covered_ = systeminfo::coverForTest (true);
        if (! covered_)
            log ("nothing can be put in front of the app here: asking in front");
    });
    waitUntil ("the app to go away", 8000, [this] { return ! covered_ || main_.isAway(); }, 50);
    then (50, [s, &chat]
    {
        for (int i = 0; i < 4; ++i)
            s->minds.next ({ { "a", "b" }, { { "set_song", "{\"bpm\":" + juce::String (101 + i) + "}" } }, 200, {}, {}, 2500 });
        s->minds.next ({ { "Done." } });
        s->since = juce::Time::getMillisecondCounterHiRes();
        chat.say ("slowly");
    });
    waitUntil ("the slow answer", 120000, idle, 200);
    then (50, [this, s, line]
    {
        check (std::abs (session_.bpm() - 104.0) < 0.01 && line (0) == "Done.", "behind another app it goes on to the end (" + juce::String ((juce::Time::getMillisecondCounterHiRes() - s->since) / 1000.0, 1) + " s): " + line (0));
        systeminfo::coverForTest (false);
    });
    waitUntil ("the app to come back", 10000, [this] { return ! covered_ || ! main_.isAway(); }, 50);

    // ChatGPT 로 로그인: 브라우저에 가 있는 셈 치고 20초 뒤에 돌아온다
    if (ai::Accounts::planAllowed())
    {
        then (600, [this, s, &accounts]
        {
            s->openBrowser = std::exchange (accounts.onBrowser, nullptr);
            accounts.onBrowser = [s] (const juce::String& address) { s->browser = address; };
            accounts.signIn (false);
            covered_ = systeminfo::coverForTest (true);
        });
        waitUntil ("the app to go away again", 8000, [this] { return ! covered_ || main_.isAway(); }, 50);
        then (20000, [this, s, &accounts]
        {
            check (accounts.isWaitingForBrowser() && s->browser.isNotEmpty(), "while the browser is in front it still waits");
            const auto back = s->minds.approve (s->browser);
            s->since = juce::Time::getMillisecondCounterHiRes();
            juce::Thread::launch ([back] { net::Exchange x; net::Stopper st; x.address = back; net::exchange (x, st); });
        });
        waitUntil ("the sign-in", 20000, [&accounts] { return accounts.of (Who::chatgpt).connected; }, 20);
        then (100, [this, s, &accounts]
        {
            check (accounts.of (Who::chatgpt).plan && accounts.who() == Who::chatgpt, "signed in from behind (" + juce::String (juce::Time::getMillisecondCounterHiRes() - s->since, 0) + " ms with the signature checked): " + accounts.of (Who::chatgpt).label + accounts.of (Who::chatgpt).problem);
            systeminfo::coverForTest (false);
        });
        waitUntil ("the app to come back again", 10000, [this] { return ! covered_ || ! main_.isAway(); }, 50);
        then (900, [this, s, &chat, &view]
        {
            check (view.isVisible() && ! view.showsSetup(), "and back in the app the chat is open");
            snap ("chat7-plan");
            s->minds.next ({ { "Hello from the plan." } });
            chat.say ("hi");
        });
        waitUntil ("an answer on the plan", 15000, idle, 20);
        then (100, [this, s, line] { check (line (0) == "Hello from the plan." && s->minds.asked().back().headers["Authorization"].startsWith ("Bearer plan-"), "it talks on the plan: " + line (0)); });

        // 진짜 브라우저로도 (있으면): 흉내 로그인 화면이 바로 돌려보낸다. 브라우저의 첫 안내 화면이 막으면 적어 두기만 한다
        then (100, [this, s, &accounts]
        {
            accounts.forget (Who::chatgpt);
            accounts.onBrowser = s->openBrowser;
            s->since = juce::Time::getMillisecondCounterHiRes();
           #if JUCE_ANDROID
            accounts.signIn (true);
           #else
            juce::ignoreUnused (this);
           #endif
        });
       #if JUCE_ANDROID
        waitUntil ("the real browser", 45000, [&accounts, s] { return accounts.of (Who::chatgpt).connected || juce::Time::getMillisecondCounterHiRes() - s->since > 40000.0; }, 100);
        then (100, [this, s, &accounts]
        {
            log (juce::String ("a real browser ") + (accounts.of (Who::chatgpt).connected ? "came back after " + juce::String (juce::Time::getMillisecondCounterHiRes() - s->since, 0) + " ms" : juce::String ("did not come back (its first-run page, or there is none)"))
                 + (main_.isAway() ? ", the app is still behind it" : ", the app is in front"));
        });
       #endif
    }

    // 끝: 넣은 것을 모두 지운다
    then (300, [this, s, &accounts, &chat]
    {
        for (const auto w : ai::everyone)
            accounts.forget (w);
        chat.startOver();
        main_.showSide (MainComponent::Side::none);
        check (! accounts.any() && ! main_.viewBar().chatButton().isVisible(), "all of it can be taken away again");
    });
    then (1500, [this, s] { log ("the pretend services were asked " + juce::String ((int) s->minds.asked().size()) + " times"); });
}

} // namespace pd
