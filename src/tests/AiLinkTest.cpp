// AI 연결의 길들: WebSocket 손님, 중계 서버와의 약속, 같은 Wi-Fi 의 작은 서버. 진짜 중계 서버와는 relay/test 가 맞춰 본다.
#include "AiTest.h"
#include "TestUtils.h"
#include "../ai/Link.h"
#include "../net/Secrets.h"
#include "../net/WebSocketClient.h"

namespace pd
{

#if JUCE_MODAL_LOOPS_PERMITTED
namespace
{
    using Clock = juce::Time;

    /** 메시지를 처리하며 기다린다 */
    bool until (int ms, const std::function<bool()>& done)
    {
        for (const auto end = Clock::getMillisecondCounterHiRes() + ms; ! done() && Clock::getMillisecondCounterHiRes() < end;)
            test::pumpMessages (5);
        return done();
    }

    /** 중계 서버 흉내: 붙은 앱 하나와 WebSocket 으로 말한다. 앱이 보낸 글자 덩이를 모아 둔다 */
    class FakeRelay : private juce::Thread
    {
    public:
        FakeRelay() : juce::Thread ("fake relay")
        {
            for (port = 8900; port < 8960 && ! listener_.createListener (port, "127.0.0.1"); ++port) {}
            startThread();
        }
        ~FakeRelay() override
        {
            signalThreadShouldExit();
            juce::StreamingSocket knock;
            knock.connect ("127.0.0.1", port, 200);
            listener_.close();
            drop();
            stopThread (3000);
        }

        juce::String address (const char* path = "/app") const { return "ws://127.0.0.1:" + juce::String (port) + path; }
        juce::StringArray messages() const { const juce::ScopedLock sl (lock_); return messages_; }
        juce::String request() const { const juce::ScopedLock sl (lock_); return request_; }
        juce::String last() const { const auto m = messages(); return m[m.size() - 1]; }

        void sendFrame (int first, const void* data, size_t size)
        {
            juce::MemoryOutputStream out;
            out.writeByte ((char) first);
            if (size < 126)
                out.writeByte ((char) size);
            else if (size < 65536)
            {
                out.writeByte (126);
                out.writeShortBigEndian ((short) size);
            }
            else
            {
                out.writeByte (127);
                out.writeInt64BigEndian ((juce::int64) size);
            }
            out.write (data, size);
            const juce::ScopedLock sl (lock_);
            if (app_ != nullptr)
                app_->write (out.getData(), (int) out.getDataSize());
        }
        void send (const juce::String& text) { sendFrame (0x81, text.toRawUTF8(), text.getNumBytesAsUTF8()); }
        void send (const juce::var& v) { send (ai::Endpoint::json (v)); }
        void close (int code)
        {
            const char body[] = { (char) (code >> 8), (char) code };
            sendFrame (0x88, body, 2);
        }
        /** 인사 없이 끊는다 (휴대폰의 네트워크가 바뀐 것처럼) */
        void drop()
        {
            const juce::ScopedLock sl (lock_);
            if (app_ != nullptr)
                app_->close();
        }

        int port = 0;
        std::atomic<int> connections { 0 }, pings { 0 }, pongs { 0 }, took { 0 }, closedWith { 0 };
        std::atomic<int> refuseWith { 0 };  // 0 이 아니면 악수 대신 이 번호로 답한다
        std::atomic<bool> welcome { true }; // hello 에 저절로 답할지

    private:
        bool read (juce::StreamingSocket& s, void* to, int size)
        {
            for (int done = 0; done < size;)
            {
                const auto ready = s.waitUntilReady (true, 100);
                if (ready < 0 || threadShouldExit() || ! s.isConnected())
                    return false;
                if (ready == 0)
                    continue;
                const auto n = s.read (static_cast<char*> (to) + done, size - done, false);
                if (n <= 0)
                    return false;
                done += n;
            }
            return true;
        }

        void run() override
        {
            while (! threadShouldExit())
            {
                std::shared_ptr<juce::StreamingSocket> s (listener_.waitForNextConnection());
                if (s == nullptr || threadShouldExit())
                    continue;
                std::string head;
                char c = 0;
                while ((head.size() < 4 || head.compare (head.size() - 4, 4, "\r\n\r\n") != 0) && read (*s, &c, 1))
                    head.push_back (c);
                const auto text = juce::String (head);
                const auto key = text.fromFirstOccurrenceOf ("Sec-WebSocket-Key: ", false, true).upToFirstOccurrenceOf ("\r\n", false, false);
                const auto answer = refuseWith > 0 ? "HTTP/1.1 " + juce::String (refuseWith.load()) + " No\r\nContent-Length: 0\r\n\r\n"
                                                   : "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + net::WebSocketClient::acceptFor (key) + "\r\n\r\n";
                {
                    const juce::ScopedLock sl (lock_);
                    request_ = text;
                    app_ = s;
                    s->write (answer.toRawUTF8(), (int) answer.getNumBytesAsUTF8());
                }
                ++connections;
                if (refuseWith == 0)
                    while (take (*s)) {}
                const juce::ScopedLock sl (lock_);
                app_ = nullptr;
            }
        }

        bool take (juce::StreamingSocket& s)
        {
            juce::uint8 h[2], more[8], mask[4];
            if (! read (s, h, 2))
                return false;
            auto size = (juce::uint64) (h[1] & 0x7f);
            const auto extra = size == 126 ? 2 : size == 127 ? 8 : 0;
            if (extra > 0)
            {
                if (! read (s, more, extra))
                    return false;
                size = 0;
                for (int i = 0; i < extra; ++i)
                    size = (size << 8) | more[i];
            }
            if ((h[1] & 0x80) == 0 || ! read (s, mask, 4)) // 손님은 꼭 가려서 보낸다
                return false;
            juce::MemoryBlock body ((size_t) size);
            if (size > 0 && ! read (s, body.getData(), (int) size))
                return false;
            for (size_t i = 0; i < (size_t) size; ++i)
                body[i] = (char) ((juce::uint8) body[i] ^ mask[i % 4]);
            switch (h[0] & 0x0f)
            {
                case 1:
                {
                    const auto text = juce::String::fromUTF8 (static_cast<const char*> (body.getData()), (int) size);
                    if (text == "ping")
                    {
                        ++pings;
                        send (juce::String ("pong"));
                        break;
                    }
                    if (text.contains ("\"type\":\"took\"")) // 받았다는 말은 따로 센다
                    {
                        ++took;
                        break;
                    }
                    {
                        const juce::ScopedLock sl (lock_);
                        messages_.add (text);
                    }
                    if (welcome && text.contains ("\"type\":\"hello\""))
                        send (juce::String (R"({"type":"welcome"})"));
                    break;
                }
                case 8: closedWith = size >= 2 ? (int) juce::ByteOrder::bigEndianShort (body.getData()) : 1005; return false;
                case 10: ++pongs; break;
                default: break;
            }
            return true;
        }

        juce::StreamingSocket listener_;
        juce::CriticalSection lock_;
        std::shared_ptr<juce::StreamingSocket> app_;
        juce::String request_;
        juce::StringArray messages_;
    };

    juce::var callFor (const juce::String& id, const juce::String& tool, const juce::String& args = "{}")
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("type", "call");
        o->setProperty ("id", id);
        o->setProperty ("tool", tool);
        o->setProperty ("arguments", juce::JSON::parse (args));
        o->setProperty ("client", "claude-ai");
        return o;
    }

    /** 바이트를 그대로 보내고 끊길 때까지 온 것을 받는다 (메시지를 처리하며) */
    juce::String http (int port, const juce::String& request)
    {
        struct Got { std::atomic<bool> done { false }; juce::String text; };
        auto got = std::make_shared<Got>();
        juce::Thread::launch ([got, port, request]
        {
            juce::StreamingSocket s;
            if (s.connect ("127.0.0.1", port, 2000))
            {
                s.write (request.toRawUTF8(), (int) request.getNumBytesAsUTF8());
                std::string all;
                char part[4096];
                while (s.waitUntilReady (true, 20000) == 1)
                {
                    const auto n = s.read (part, (int) sizeof part, false);
                    if (n <= 0)
                        break;
                    all.append (part, (size_t) n);
                }
                got->text = juce::String::fromUTF8 (all.data(), (int) all.size());
            }
            got->done = true;
        });
        until (30000, [&] { return got->done.load(); });
        return got->text;
    }
    juce::String post (const juce::String& path, const juce::String& body, const juce::String& headers = {})
    {
        return "POST " + path + " HTTP/1.1\r\nHost: pulse\r\nContent-Type: application/json\r\n" + headers + "Content-Length: " + juce::String ((int) body.getNumBytesAsUTF8()) + "\r\n\r\n" + body;
    }
}
#endif

void selfTestAiLink (test::Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    using Socket = net::WebSocketClient;
    // ---- WebSocket ----
    check (Socket::acceptFor ("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", "the WebSocket handshake of RFC 6455");
    {
        const auto a = Socket::Address::parse ("wss://pulse.example.org/app"), b = Socket::Address::parse ("ws://127.0.0.1:8791/app?x=1");
        check (a.has_value() && a->secure && a->port == 443 && a->host == "pulse.example.org" && a->path == "/app" && b.has_value() && ! b->secure && b->port == 8791 && b->path == "/app?x=1"
                   && ! Socket::Address::parse ("https://x").has_value() && ! Socket::Address::parse ("ws://").has_value(),
               "addresses are read");
        const auto s = net::randomSecret(), t = net::randomSecret();
        check (s.length() == 43 && s != t && s.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") && net::sameSecret (s, s) && ! net::sameSecret (s, t) && ! net::sameSecret (s, s.dropLastCharacters (1)) && ! net::sameSecret (s, {}),
               "secrets are random and compared whole");
        check (net::hashed ("mcp:abc") == "5HTkCayrIxtHYNpypzDoO0kBFstXXQK3Em_XlqEvIU0", "the address is made from the key the way the relay does it (relay/src/index.ts)");
    }
    {
        FakeRelay server;
        Socket ws;
        check (ws.open (server.address(), { "Authorization: Bearer abc" }, 3000) && ws.status() == 101 && server.request().startsWith ("GET /app HTTP/1.1\r\n") && server.request().contains ("\r\nAuthorization: Bearer abc\r\n"), "a WebSocket opens with its headers");
        auto back = 0;
        for (const auto length : { 1, 125, 126, 65535, 65536, 300000 }) // 길이를 적는 꼴이 바뀌는 자리들
        {
            const auto text = juce::String::repeatedString ("a", length);
            ws.send (text);
            const auto before = server.messages().size();
            until (3000, [&] { return server.messages().size() > before || server.last() == text; });
            until (3000, [&] { return server.last() == text; });
            server.send (server.last());
            if (const auto got = ws.receive(); got.has_value() && *got == text)
                ++back;
        }
        check (back == 6, "texts of every length go there and back (" + juce::String (back) + " of 6)");
        const auto korean = juce::String::fromUTF8 ("안녕하세요, 곡을 보여 주세요");
        const auto* raw = korean.toRawUTF8();
        const auto bytes = korean.getNumBytesAsUTF8();
        server.sendFrame (0x01, raw, 5);          // 글자 하나의 가운데서 자른다
        server.sendFrame (0x89, "hi", 2);         // 조각 사이에 끼어드는 ping
        server.sendFrame (0x00, raw + 5, 7);
        server.sendFrame (0x80, raw + 12, bytes - 12);
        const auto pieces = ws.receive();
        check (pieces.has_value() && *pieces == korean && until (1000, [&] { return server.pongs == 1; }), "a text in pieces is put together, and a ping in between is answered");
        server.close (4000);
        check (! ws.receive().has_value() && ws.closeCode() == 4000, "the reason for closing is known");
        Socket second;
        server.refuseWith = 404;
        check (! second.open (server.address(), {}, 3000) && second.status() == 404, "a server that isn't one says so");
        Socket nowhere;
        check (! nowhere.open ("ws://127.0.0.1:1/app", {}, 1000) && nowhere.status() == 0, "nobody there");
        server.refuseWith = 0;
        Socket rude;
        rude.open (server.address(), {}, 3000);
        const juce::uint8 masked[] = { 0x81, 0x81, 1, 2, 3, 4, 5 };
        server.sendFrame (0xc1, masked, 1); // 약속에 없는 칸
        check (! rude.receive().has_value() && until (1000, [&] { return server.closedWith == 1002; }), "a server that breaks the rules is left");
    }

    const auto folder = test::freshFolder ("ai-link");
    {
        Session session (folder, false);
        session.newProject (true);
        session.setBpm (120.0);

        // ---- 중계 서버와의 약속 ----
        {
            ai::Tools tools (session);
            ai::Endpoint endpoint (tools, [] { return ai::Level::change; });
            juce::StringArray called;
            endpoint.onCalled = [&] (const ai::Tool& t, const ai::Answer&, const juce::String& client) { called.add (client + " " + t.name); };
            FakeRelay server;
            ai::Relay relay (endpoint);
            juce::StringArray clients;
            relay.onSeen = [&] (const juce::String& client) { clients.add (client); };
            check (relay.state() == ai::Relay::State::off, "the relay link starts out off");
            relay.start (server.address(), "the-key");
            check (until (5000, [&] { return relay.state() == ai::Relay::State::connected; }) && server.request().contains ("Authorization: Bearer the-key"), "it connects with its key");
            const auto hello = juce::JSON::parse (server.messages()[0]);
            check (hello["type"].toString() == "hello" && hello["tools"].size() == (int) ai::Tools::list().size() && hello["instructions"].toString().isNotEmpty() && hello["server"]["name"].toString() == "pulse" && hello["run"].toString().isNotEmpty() && hello["calls"].size() == 0,
                   "and says what it can do (" + juce::String (server.messages()[0].length() / 1024) + " KB)");

            server.send (callFor ("one", "get_song"));
            until (5000, [&] { return server.messages().size() > 1; });
            const auto answer = juce::JSON::parse (server.last());
            check (answer["type"].toString() == "result" && answer["id"].toString() == "one" && answer["result"]["content"][0]["text"].toString().contains ("120 BPM") && ! (bool) answer["result"]["isError"] && called.joinIntoString (",") == "claude-ai get_song", "a call is answered");
            check (server.took == 1, "after saying that it was received");
            server.send (juce::String (R"({"type":"seen","client":"claude-ai"})"));
            check (until (2000, [&] { return clients.size() == 1; }) && clients[0] == "claude-ai", "the relay tells when an AI app calls for the first time");
            check (relay.isBusy(), "the answer is kept until the relay says it has it");
            server.send (juce::String (R"({"type":"got","id":"one"})"));
            check (until (2000, [&] { return ! relay.isBusy(); }), "and then forgotten");

            // 두 번 온 부름은 한 번만
            server.send (callFor ("two", "set_song", R"({"bpm": 100})"));
            until (5000, [&] { return server.messages().size() > 2; });
            session.setBpm (77.0);
            server.send (callFor ("two", "set_song", R"({"bpm": 100})"));
            until (5000, [&] { return server.messages().size() > 3; });
            check (server.messages().size() == 4 && server.messages()[2] == server.messages()[3] && std::abs (session.bpm() - 77.0) < 1.0e-6, "the same call twice is done once, and answered twice");

            // 답을 보낸 뒤 상대가 받았는지 모르는 채 끊겼다 → 다시 붙으면 또 보낸다
            const auto run = hello["run"].toString();
            auto seen = server.messages().size();
            server.drop();
            check (until (8000, [&] { return server.connections >= 2 && relay.state() == ai::Relay::State::connected && server.messages().size() >= seen + 2; }), "after the connection drops it comes back by itself");
            const auto again = juce::JSON::parse (server.messages()[seen]);
            check (again["type"].toString() == "hello" && again["run"].toString() == run && again["calls"].size() == 1 && again["calls"][0].toString() == "two" && server.messages()[seen + 1] == server.messages()[2], "names the calls it knows, and sends the answer nobody confirmed");
            server.send (juce::String (R"({"type":"got","id":"two"})"));

            // 끊긴 사이에 끝난 일
            server.welcome = false;
            seen = server.messages().size();
            server.drop();
            until (8000, [&] { return server.connections >= 3 && server.messages().size() > seen; }); // 붙기는 했지만 아직 인사를 받지 못했다
            seen = server.messages().size();
            server.send (callFor ("three", "get_song"));
            until (600, [] { return false; });
            check (server.messages().size() == seen, "nothing is sent before the welcome");
            server.send (juce::String (R"({"type":"welcome"})"));
            check (until (4000, [&] { return server.messages().size() == seen + 1; }) && juce::JSON::parse (server.last())["id"].toString() == "three", "and the waiting answer goes right after it");

            server.send (juce::String ("{not json"));
            server.send (juce::String (R"({"type":"something new","id":"x"})"));
            server.send (callFor ("four", "no_such_tool"));
            check (until (4000, [&] { return juce::JSON::parse (server.last())["id"].toString() == "four"; }) && (bool) juce::JSON::parse (server.last())["result"]["isError"], "words it doesn't know are passed over");

            relay.stop();
            check (relay.state() == ai::Relay::State::off && until (4000, [&] { return server.closedWith == 1000; }), "stop says goodbye");
            const auto count = server.connections.load();
            until (1500, [] { return false; });
            check (server.connections == count, "and stays away");
        }

        // ---- 같은 Wi-Fi ----
        {
            ai::Tools tools (session);
            ai::Endpoint endpoint (tools, [] { return ai::Level::change; });
            auto server = std::make_unique<ai::NearbyServer> (endpoint, "s3cret", 8960);
            const auto port = server->port();
            check (port >= 8960, "the nearby server opens (port " + juce::String (port) + ", " + server->address() + ")");
            const juce::String list = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})", path = "/mcp/s3cret";
            const auto body = [] (const juce::String& r) { return juce::JSON::parse (r.fromFirstOccurrenceOf ("\r\n\r\n", false, false)); };
            const auto good = http (port, post (path, list));
            check (good.startsWith ("HTTP/1.1 200 OK\r\n") && good.contains ("Content-Type: application/json") && body (good)["result"]["tools"].size() == (int) ai::Tools::list().size(), "tools/list over HTTP (" + juce::String (good.length() / 1024) + " KB)");
            check (http (port, post ("/mcp/guess", list)).startsWith ("HTTP/1.1 404") && http (port, post ("/", list)).startsWith ("HTTP/1.1 404") && http (port, "GET / HTTP/1.1\r\n\r\n").startsWith ("HTTP/1.1 404"), "without the secret there is nothing here");
            check (http (port, post (path, list, "Origin: http://evil.example\r\n")).startsWith ("HTTP/1.1 403"), "a web page can't call it");
            check (http (port, "GET " + path + " HTTP/1.1\r\n\r\n").startsWith ("HTTP/1.1 405"), "GET is 405");
            const auto call = http (port, post (path, R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"set_song","arguments":{"bpm":93}}})"));
            check (call.startsWith ("HTTP/1.1 200") && std::abs (session.bpm() - 93.0) < 1.0e-6 && ! (bool) body (call)["result"]["isError"], "tools/call set_song");
            check (http (port, "POST " + path + " HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n" + juce::String::toHexString (20) + "\r\n" + list.substring (0, 20) + "\r\n" + juce::String::toHexString (list.length() - 20) + "\r\n" + list.substring (20) + "\r\n0\r\n\r\n").startsWith ("HTTP/1.1 200"),
                   "a body in chunks");
            const auto patient = http (port, post (path, list, "Expect: 100-continue\r\n"));
            check (patient.startsWith ("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK"), "Expect: 100-continue");
            check (http (port, "POST " + path + " HTTP/1.1\r\nContent-Length: 99999999\r\n\r\n").startsWith ("HTTP/1.1 413") && http (port, "nonsense\r\n\r\n").startsWith ("HTTP/1.1 400")
                       && http (port, "POST " + path + " HTTP/1.1\r\nX: " + juce::String::repeatedString ("y", 40000) + "\r\n\r\n").startsWith ("HTTP/1.1 4"),
                   "too big and broken requests are turned away");
            ai::NearbyServer other (endpoint, "x", port);
            check (other.port() == port + 1, "a busy port is passed over");
            const auto start = Clock::getMillisecondCounterHiRes();
            server = nullptr;
            check (Clock::getMillisecondCounterHiRes() - start < 1500.0 && http (port, post (path, list)).isEmpty(), "closing it is quick, and then nobody answers");
        }

        // ---- 켜고 끄기 ----
        {
            const auto store = folder.getChildFile ("ai/ai.json");
            juce::String first;
            {
                ai::Link link (session, store);
                check (! link.isOn() && link.address().isEmpty() && link.state() == ai::Relay::State::off && ! store.existsAsFile() && link.level() == ai::Level::change, "AI is off until someone turns it on, and nothing is written");
                link.setOn (true);
                first = link.address();
                check (first.startsWith ("https://" + juce::String (ai::Link::relayHost) + "/mcp/") && first.length() > 60 && ! store.loadFileAsString().contains (first.fromLastOccurrenceOf ("/", false, false)), "turning it on makes an address, and the key in the file is another secret");
                link.setLevel (ai::Level::look);
                link.setNearby (true);
                check (link.nearbyAddress().isEmpty() || link.nearbyAddress().startsWith ("http://"), "the nearby address: " + link.nearbyAddress());
                int told = 0;
                juce::String linked;
                link.onLinked = [&] (const juce::String& app) { linked << app; };
                link.onDid = [&] (const ai::Link::Did&) { ++told; };
                link.endpoint().call ("set_song", juce::JSON::parse (R"({"bpm": 111})"), "claude-ai", [] (juce::var) {});
                link.setLevel (ai::Level::change);
                link.endpoint().call ("set_song", juce::JSON::parse (R"({"bpm": 111})"), "claude-code/2", [] (juce::var) {});
                link.endpoint().call ("get_song", {}, {}, [] (juce::var) {});
                const auto& h = link.history();
                check (told == 3 && h.size() == 3 && ! h[0].changed && h[0].client == "AI" && h[1].changed && h[1].client == "Claude Code" && h[1].what.contains ("111 BPM") && h[2].failed && ! h[2].changed && h[2].client == "Claude" && std::abs (session.bpm() - 111.0) < 1.0e-6,
                       "what the AI did is kept, newest first: " + h[1].what);
                check (linked == "ClaudeClaude Code" && link.aiApp() == "Claude Code" && link.hasApp ("Claude") && ! link.hasApp ("ChatGPT"), "each app is told once, when it first calls, and the last one is remembered: " + linked + ", " + link.aiApp());
                link.setLevel (ai::Level::look);
            }
            {
                ai::Link link (session, store);
                check (link.isOn() && link.nearby() && link.level() == ai::Level::look && link.address() == first, "the settings and the address stay after a restart");
                const auto before = link.aiApp();
                link.renewAddress();
                check (before == "Claude Code" && link.aiApp().isEmpty(), "and so does the app that used it, until the address changes");
                check (link.address() != first && link.isOn(), "a new address on request");
                link.endpoint().call ("get_song", {}, "codex-mcp-client", [] (juce::var) {});
                const auto codex = link.aiApp();
                link.endpoint().call ("get_song", {}, "gemini-cli-mcp-client", [] (juce::var) {});
                link.endpoint().call ("get_song", {}, "mcp-test-client", [] (juce::var) {}); // 이어지는지만 재 보는 것은 앱으로 치지 않는다
                check (codex == "Codex" && link.aiApp() == "Gemini CLI", "the tools on a computer go by their own names: " + codex + ", " + link.aiApp());
                link.setOn (false);
                check (link.state() == ai::Relay::State::off && link.nearbyAddress().isEmpty() && ! link.address().isEmpty(), "off closes both ways");
            }
        }
    }
    folder.deleteRecursively();
   #else
    juce::ignoreUnused (check);
   #endif
}

} // namespace pd
