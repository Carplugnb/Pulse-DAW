#include "DeviceScenario.h"
#include "../ai/AiService.h"
#include "../net/WebSocketClient.h"
#include "../ui/SystemInfo.h"
#include <ctime>

namespace pd
{

/** 100: AI 연결. 이 기기 안에서 AI 앱이 하듯 도구를 부르고, 다른 앱을 보는 동안에도(안드로이드가 뒤의 앱을 얼리는 시간을 넘겨) 답이 오는지 본다.
    밖으로 나가는 길(TLS)은 아무 웹 서버에나 붙어서, 인증서가 틀린 서버는 거절하는지도 본다. */

namespace
{
    /** 도구 하나를 부르고 온 답 (뒤의 스레드에서 기다린다) */
    struct Asked
    {
        std::atomic<bool> done { false };
        juce::String tool, text; // text: 답의 글. 못 받았으면 빈 글자
        bool failed = true, picture = false;
        double ms = 0.0;
    };

    std::shared_ptr<Asked> ask (const juce::String& address, const juce::String& tool, const juce::String& arguments = "{}")
    {
        auto asked = std::make_shared<Asked>();
        asked->tool = tool;
        juce::Thread::launch ([asked, address, tool, arguments]
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto path = "/" + address.fromFirstOccurrenceOf ("//", false, false).fromFirstOccurrenceOf ("/", false, false);
            const auto port = address.fromLastOccurrenceOf (":", false, false).getIntValue();
            const auto body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"" + tool + "\",\"arguments\":" + arguments + "}}";
            juce::StreamingSocket s;
            std::string all;
            if (s.connect ("127.0.0.1", port, 3000))
            {
                const auto request = "POST " + path + " HTTP/1.1\r\nHost: pulse\r\nContent-Length: " + juce::String ((int) body.getNumBytesAsUTF8()) + "\r\n\r\n" + body;
                s.write (request.toRawUTF8(), (int) request.getNumBytesAsUTF8());
                char part[8192];
                while (s.waitUntilReady (true, 120000) == 1)
                {
                    const auto n = s.read (part, (int) sizeof part, false);
                    if (n <= 0)
                        break;
                    all.append (part, (size_t) n);
                }
            }
            const auto result = juce::JSON::parse (juce::String::fromUTF8 (all.data(), (int) all.size()).fromFirstOccurrenceOf ("\r\n\r\n", false, false))["result"];
            asked->text = result["content"][0]["text"].toString();
            asked->picture = result["content"].size() > 1 && result["content"][1]["data"].toString().length() > 4000;
            asked->failed = (bool) result["isError"] || asked->text.isEmpty();
            asked->ms = juce::Time::getMillisecondCounterHiRes() - start;
            asked->done = true;
        });
        return asked;
    }

    struct Tls { std::atomic<bool> done { false }; juce::String text; bool good = false, reached = false; };
}

void DeviceScenario::buildAi()
{
    struct State
    {
        juce::String address;
        std::shared_ptr<Asked> asked;
        std::vector<std::shared_ptr<Asked>> away;
        std::shared_ptr<Tls> tls = std::make_shared<Tls>();
        int tracks = 0;
        std::clock_t cpu = 0;
        double since = 0.0;
    };
    auto s = std::make_shared<State>();
    const auto call = [this, s] (int delay, const juce::String& tool, const juce::String& arguments, int timeoutMs, const juce::String& name, std::function<void (const Asked&)> then_ = {})
    {
        then (delay, [s, tool, arguments] { s->asked = ask (s->address, tool, arguments); });
        waitUntil (name, timeoutMs, [s] { return s->asked->done.load(); }, 20);
        then (10, [this, s, name, then_]
        {
            check (! s->asked->failed, name + " (" + juce::String (s->asked->ms, 0) + " ms): " + s->asked->text.substring (0, 160).replaceCharacter ('\n', '/'));
            if (then_)
                then_ (*s->asked);
        });
    };

    busySong();
    then (800, [this, s]
    {
        if (session_.isPlaying())
            session_.togglePlay();
        main_.showAi();
    });
    then (600, [this] { snap ("ai1-page-off"); });
    then (100, [this]
    {
        main_.aiLink().setNearby (true);
        main_.aiLink().setOn (true);
    });
    then (1500, [this, s]
    {
        s->address = main_.aiLink().nearbyAddress();
        if (s->address.isEmpty()) // 네트워크가 없는 기기: 주소는 이 기기 안에서만 쓰므로 자리만 있으면 된다
            log ("this device has no home network address");
        check (main_.aiLink().isOn() && s->address.isNotEmpty(), "the AI link is on, with an address for the same network (" + s->address.upToFirstOccurrenceOf ("/mcp", false, false) + ")");
        log ("relay state " + juce::String ((int) main_.aiLink().state()));
        snap ("ai2-page-on");
    });
    then (200, [this] { main_.showOverlay (nullptr); });

    // 앞에 있을 때
    call (300, "get_song", "{}", 5000, "an AI reads the song");
    then (10, [this, s] { s->tracks = session_.tracks().size(); });
    call (50, "add_tracks", R"({"tracks":[{"sound":"studio drums"},{"sound":"finger","volume_db":-3},{"sound":"warm pad","reverb":40}]})", 15000, "adds three tracks",
          [this, s] (const Asked&) { check (session_.tracks().size() == s->tracks + 3, "and they are there"); });
    then (400, [this] { check (main_.snackbar().isVisible(), "the person is told: " + main_.snackbar().text()); snap ("ai3-told"); });
    call (50, "write_notes", R"({"track":"5","grid":"kick: x...x...x...x...\nclap: ....x.......x...\nhat: ..x...x...x...x.","times":4})", 5000, "writes a beat");
    call (50, "write_notes", R"({"track":"6","phrase":"A1/1.5 A1/0.5 C2/1 E2/1 | F1/4 | C2/4 | G1/4 |"})", 5000, "writes a bass line");
    call (50, "listen", R"({"from":"1","to":"5","by_track":true})", 90000, "listens to four bars", [this] (const Asked& a) { check (a.picture, "and sends a picture of the sound"); });
    call (50, "look", "{}", 15000, "looks at the screen", [this] (const Asked& a) { check (a.picture, "and gets a picture of it"); });
    call (50, "show", R"({"what":"piano_roll","track":"5","at":"3"})", 5000, "opens the piano roll");
    then (600, [this]
    {
        check (std::abs (session_.positionBeats() - 2.0 * session_.beatsPerBarAt (0.0)) < 0.01, "at the bar it asked for (" + juce::String (session_.positionBeats(), 2) + ")");
        snap ("ai4-piano-roll");
    });
    call (50, "undo", R"({"steps":1})", 5000, "takes its last change back");

    // 뒤에 있을 때: 위에 다른 화면을 띄우고 75초 동안 5초마다 부른다
    then (300, [this]
    {
        covered_ = systeminfo::coverForTest (true);
        if (! covered_)
            log ("nothing can be put in front of the app here: calling it in front");
    });
    waitUntil ("the app to go away", 8000, [this] { return ! covered_ || main_.isAway(); }, 50);
    then (50, [this, s]
    {
        s->cpu = std::clock();
        s->since = juce::Time::getMillisecondCounterHiRes();
    });
    const auto rounds = juce::SystemStats::getEnvironmentVariable ("PD_SCENARIO_QUICK", {}).isNotEmpty() ? 3 : 15;
    for (int i = 0; i < rounds; ++i)
        then (i == 0 ? 1000 : 5000, [s, i]
        {
            const auto tool = i == 3 ? "listen" : i == 5 ? "play" : i == 6 ? "play" : i % 2 == 0 ? "get_song" : "set_song";
            const auto args = i == 3 ? juce::String (R"({"from":"1","to":"3","picture":false})") : i == 5 ? juce::String (R"({"action":"play","from":"1"})") : i == 6 ? juce::String (R"({"action":"stop"})")
                            : i % 2 == 0 ? juce::String ("{}") : "{\"bpm\":" + juce::String (100 + i) + "}";
            s->away.push_back (ask (s->address, tool, args));
        });
    waitUntil ("the last answer", 30000, [s] { return std::all_of (s->away.begin(), s->away.end(), [] (const auto& a) { return a->done.load(); }); });
    then (100, [this, s, rounds]
    {
        int good = 0;
        double worst = 0.0;
        juce::StringArray bad;
        for (const auto& a : s->away)
        {
            good += a->failed ? 0 : 1;
            if (a->tool != "listen")
                worst = juce::jmax (worst, a->ms);
            if (a->failed)
                bad.add (a->tool + ": " + (a->text.isEmpty() ? juce::String ("no answer") : a->text.substring (0, 120)));
        }
        check (good == rounds, "while the app is behind another one, " + juce::String (good) + " of " + juce::String (rounds) + " calls are answered (slowest " + juce::String (worst, 0) + " ms)" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString ("; ")));
        if (covered_)
            check (main_.isAway(), "and it was behind all the time");
        const auto wall = (juce::Time::getMillisecondCounterHiRes() - s->since) / 1000.0;
        log ("BENCH behind another app with the AI link on: " + juce::String (100.0 * (double) (std::clock() - s->cpu) / (double) CLOCKS_PER_SEC / juce::jmax (1.0, wall), 1) + "% of one core over " + juce::String (wall, 0) + " s, calls included");
        systeminfo::coverForTest (false);
    });
    waitUntil ("the app to come back", 10000, [this] { return ! covered_ || ! main_.isAway(); }, 50);
    then (900, [this]
    {
        if (covered_)
            check (main_.snackbar().isVisible(), "coming back, one line tells what changed meanwhile: " + main_.snackbar().text());
        snap ("ai5-back");
        main_.showAi();
    });
    then (700, [this] { snap ("ai6-history"); });

    // 밖으로 나가는 길: 인증서가 맞는 서버에는 붙고, 틀린 서버에는 붙지 않는다
    then (100, [s]
    {
        net::Wire::prepare();
        juce::Thread::launch ([tls = s->tls]
        {
            if (net::Wire::canBeSecure())
            {
                net::WebSocketClient good, wrongHost, expired, selfSigned;
                good.open ("wss://github.com/pulse-relay-test", {}, 10000); // WebSocket 이 아니라는 답이 오면 TLS 는 된 것이다
                tls->reached = good.status() > 0;
                const auto refused = ! wrongHost.open ("wss://wrong.host.badssl.com/", {}, 10000) && wrongHost.status() == 0 && ! expired.open ("wss://expired.badssl.com/", {}, 10000) && expired.status() == 0
                                     && ! selfSigned.open ("wss://self-signed.badssl.com/", {}, 10000) && selfSigned.status() == 0;
                tls->good = refused;
                tls->text = "a good server answers " + juce::String (good.status()) + ", servers with a wrong, expired or home-made certificate are " + (refused ? "refused" : "NOT refused");
            }
            else
                tls->text = "no TLS here";
            tls->done = true;
        });
    });
    waitUntil ("the servers outside", 60000, [s] { return s->tls->done.load(); });
    then (100, [this, s]
    {
        if (s->tls->reached)
            check (s->tls->good, s->tls->text);
        else
            log ("outside: " + s->tls->text);
        log ("relay state " + juce::String ((int) main_.aiLink().state()));
        main_.aiLink().setOn (false);
        check (main_.aiLink().nearbyAddress().isEmpty() && main_.aiLink().state() == ai::Relay::State::off, "and off is off");
        main_.showOverlay (nullptr);
    });
}

} // namespace pd
