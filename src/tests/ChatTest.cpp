// AI 대화창의 속: 조금씩 오는 답 읽기 · 스트리밍 HTTP · 로그인의 서명 · 세 서비스의 말 · 키와 로그인 · 부탁하고 고치고 답하는 한 바퀴.
// 서비스는 이 기기 안의 흉내다 (FakeMinds.h). 보내는 글이 진짜 규격에 맞는지는 tools/check_ai_requests.py 가 본다.
#include "AiTest.h"
#include "FakeMinds.h"
#include "../ai/Chat.h"
#include "../net/EventStream.h"
#include "../net/IdToken.h"
#include "../net/Vault.h"

namespace pd
{

#if JUCE_MODAL_LOOPS_PERMITTED
namespace
{
    using ai::Who;
    using test::FakeMinds;
    using Kind = ai::Trouble::Kind;

    juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }
    double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    bool until (int ms, const std::function<bool()>& done)
    {
        for (const auto end = nowMs() + ms; ! done() && nowMs() < end;)
            test::pumpMessages (5);
        return done();
    }

    /** 뒤의 스레드에서 돌리고 기다린다 */
    template <typename Fn>
    auto aside (Fn fn)
    {
        struct Out { decltype (fn()) value {}; std::atomic<bool> done { false }; };
        auto out = std::make_shared<Out>();
        juce::Thread::launch ([out, fn]
        {
            out->value = fn();
            out->done = true;
        });
        until (60000, [&] { return out->done.load(); });
        return out->value;
    }

    const char* keyOf (Who w) { return w == Who::chatgpt ? FakeMinds::openAiKey : w == Who::gemini ? FakeMinds::geminiKey : FakeMinds::claudeKey; }

    /** 브라우저가 돌아온 주소를 여는 것처럼 */
    int visit (const juce::String& address)
    {
        return aside ([address]
        {
            net::Exchange x;
            x.address = address;
            net::Stopper stopper;
            return net::exchange (x, stopper).status;
        });
    }

    /** 무엇이든 정해 둔 글로 답하는 서버 */
    struct Plain : juce::Thread
    {
        Plain() : juce::Thread ("plain server")
        {
            for (port = 48400; port < 48460 && ! socket.createListener (port, "127.0.0.1"); ++port) {}
            startThread();
        }
        ~Plain() override
        {
            signalThreadShouldExit();
            juce::StreamingSocket knock;
            knock.connect ("127.0.0.1", port, 200);
            socket.close();
            stopThread (4000);
        }
        void run() override
        {
            while (! threadShouldExit())
            {
                const std::unique_ptr<juce::StreamingSocket> s (socket.waitForNextConnection());
                if (s == nullptr || threadShouldExit())
                    continue;
                char buffer[4096];
                std::string all;
                for (size_t head = std::string::npos; s->waitUntilReady (true, 1000) == 1;)
                {
                    const auto n = s->read (buffer, sizeof buffer, false);
                    if (n <= 0)
                        break;
                    all.append (buffer, (size_t) n);
                    head = all.find ("\r\n\r\n");
                    if (head != std::string::npos && all.size() >= head + 4 + (size_t) juce::String (all.substr (0, head)).fromFirstOccurrenceOf ("Content-Length: ", false, false).getIntValue())
                        break;
                }
                std::vector<std::string> now;
                {
                    const juce::ScopedLock sl (guard);
                    heard = juce::String::fromUTF8 (all.data(), (int) all.size());
                    now = pieces;
                }
                for (const auto& piece : now)
                {
                    s->write (piece.data(), (int) piece.size());
                    wait (pause);
                    if (threadShouldExit())
                        break;
                }
                for (int i = 0; i < holdMs / 20 && ! threadShouldExit(); ++i)
                    wait (20);
                s->close();
            }
        }
        net::Reply ask (net::Exchange x, net::Stopper& stopper, std::function<void (const char*, int)> onBytes = {})
        {
            x.address = "http://127.0.0.1:" + juce::String (port) + x.address;
            return aside ([x, &stopper, onBytes] { return net::exchange (x, stopper, onBytes); });
        }
        void say (std::vector<std::string> p) { const juce::ScopedLock sl (guard); pieces = std::move (p); }
        juce::String got() const { const juce::ScopedLock sl (guard); return heard; }

        juce::StreamingSocket socket;
        int port = 0;
        std::atomic<int> pause { 1 }, holdMs { 0 };

    private:
        juce::CriticalSection guard; // 답할 글과 들은 글: 시험과 서버가 함께 쓴다
        std::vector<std::string> pieces;
        juce::String heard;
    };

    void streams (test::Checker& check)
    {
        // 사건 나누기: 어디서 잘려도 같은 것이 나온다
        const std::string text = ": hello\r\n\r\nevent: a\r\ndata: {\"x\": \"\xed\x95\x9c\xea\xb8\x80\"}\r\n\r\ndata: one\ndata: two\n\nid: 3\rdata:no space\r\revent: last\ndata: end";
        juce::StringArray wrong;
        for (size_t cut = 0; cut <= text.size(); ++cut)
        {
            juce::StringArray got;
            net::EventStream events;
            events.onEvent = [&got] (const juce::String& e, const juce::String& d) { got.add (e + "|" + d); };
            events.feed (text.data(), (int) cut);
            events.feed (text.data() + cut, (int) (text.size() - cut));
            events.finish();
            if (got != juce::StringArray { "a|{\"x\": \"" + u8 ("한글") + "\"}", "|one\ntwo", "|no space", "last|end" })
                wrong.add (juce::String ((int) cut) + ": " + got.joinIntoString (" / "));
        }
        check (wrong.isEmpty(), "events come out the same wherever the stream is cut" + (wrong.isEmpty() ? juce::String() : ": " + wrong[0]));

        Plain server;
        net::Stopper stopper;
        std::string live;
        const auto keep = [&live] (const char* b, int n) { live.append (b, (size_t) n); };
        server.say ({ "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nX-Two: a\r\nX-Two: b\r\n\r\n5;x=1\r\nhel", "lo\r\n", "6\r\n world\r\n0\r\n\r\n" });
        net::Exchange x;
        x.address = "/v1/thing?a=1";
        x.method = "POST";
        x.headers = { "Authorization: Bearer k", "X-Evil: a\r\nInjected: b" };
        x.body = u8 ("{\"말\": 1}");
        auto r = server.ask (x, stopper, keep);
        check (r.status == 200 && r.whole && live == "hello world" && r.body.isEmpty() && r.headers["x-two"] == "a,b", "a chunked answer arrives piece by piece: " + juce::String (live));
        check (server.got().startsWith ("POST /v1/thing?a=1 HTTP/1.1\r\nHost: 127.0.0.1:" + juce::String (server.port) + "\r\n") && server.got().contains ("\r\nContent-Length: 10\r\n") && server.got().contains ("\r\nAuthorization: Bearer k\r\n")
                   && ! server.got().contains ("\r\nInjected") && server.got().endsWith (u8 ("{\"말\": 1}")),
               "the request is well formed: " + server.got().upToFirstOccurrenceOf ("\r\n\r\n", false, false).replace ("\r\n", " / "));
        live.clear();
        server.say ({ "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n" });
        r = server.ask (x, stopper, keep);
        check (r.status == 200 && ! r.whole && live == "hello", "an answer that breaks off is not taken as whole");
        server.say ({ "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 429 Slow\r\nContent-Length: 7\r\nRetry-After: 12\r\n\r\n{\"a\":1}" });
        live.clear();
        r = server.ask (x, stopper, keep);
        check (r.status == 429 && r.whole && live.empty() && (int) r.json()["a"] == 1 && r.headers["retry-after"] == "12", "a refusal's body is kept, not streamed");
        server.say ({ "HTTP/1.1 200 OK\r\n\r\nto the ", "end" });
        r = server.ask (x, stopper);
        check (r.whole && r.body == "to the end", "without a length it reads to the end");
        x.silenceMs = 600;
        server.say ({ "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc" });
        server.holdMs = 4000;
        auto start = nowMs();
        r = server.ask (x, stopper);
        check (r.status == 200 && ! r.whole && nowMs() - start < 2500.0, "silence is noticed: " + juce::String (nowMs() - start, 0) + " ms");
        x.silenceMs = 60000;
        std::atomic<bool> over { false };
        x.address = "http://127.0.0.1:" + juce::String (server.port) + "/";
        juce::Thread::launch ([&] { net::exchange (x, stopper); over = true; });
        until (500, [] { return false; });
        start = nowMs();
        stopper.stop();
        const auto took = nowMs() - start;
        check (until (3000, [&] { return over.load(); }) && took < 50.0, "stopping never waits: " + juce::String (took, 1) + " ms, over after " + juce::String (nowMs() - start, 0) + " ms");
        r = aside ([&] { net::Stopper s; net::Exchange e; e.address = "http://example.com/"; return net::exchange (e, s); });
        check (r.status == 0, "plain http goes nowhere but this device");
        check (net::formBody ({ { "a", "x y&z=1+2" }, { "b", "" }, { "c", u8 ("한") } }) == "a=x%20y%26z%3D1%2B2&c=%ED%95%9C" && net::valueIn ("http://h/p?a=1&b=x%2By+z#f", "b") == "x+y z", "forms and addresses carry any text: " + net::formBody ({ { "a", "x y&z=1+2" }, { "c", u8 ("한") } }));
    }

    void secrets (test::Checker& check)
    {
        // 파이썬의 cryptography 로 서명한 표본
        static const char* const sample = "eyJhbGciOiJSUzI1NiIsImtpZCI6InRlc3QtMSIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJodHRwczovL2F1dGgub3BlbmFpLmNvbSIsInN1YiI6InVzZXItYWJjIiwiYXVkIjpbIm9haWFwcF90ZXN0Il0sImV4cCI6NDEwMjQ0NDgwMCwibm9uY2UiOiJuLTEiLCJlbWFpbCI6InBlcnNvbkBleGFtcGxlLmNvbSJ9."
                                          "HzPkrwsBY9YYicB7d-3oIi52d8tQLL5UL7lAu8pE27Rtll91-6QYf8j9f56dC2iYL0D7f6bxsuiQI65GdJU92sKvZcdTrjyMwXiskNH1Bhy_og0n_KRag8RqjzmTacGurUGVIi5xW7vmcril885doTtvXFInzGlkArMPWI3656_aThhPJ9u0gnaO-i88YxZu8OqQy9oofTtEs-MQIItrb08NA"
                                          "UW3xSUPwNv8rR9ZcvpjPh9iHQ7LmJsmC7ryPa7CJTrqjfvO0yT1d4KMJbT0VrwY_iXWBgHEE7ASNaVkl5w27_kyZe9hC2KqjmvkjIujnj7kQoihMYsRb1tScRK1FQ";
        const auto who = net::IdToken::read (sample);
        check (who.readable && who.subject == "user-abc" && who.email == "person@example.com" && who.issuer == "https://auth.openai.com" && who.audience == juce::StringArray { "oaiapp_test" } && who.nonce == "n-1" && who.expires == 4102444800, "an identity token is read");
        const auto start = nowMs();
        const auto fine = net::IdToken::isSigned (sample, FakeMinds::keys());
        const auto took = nowMs() - start;
        const juce::String s (sample);
        auto other = FakeMinds::keys();
        other["keys"].getArray()->getReference (0).getDynamicObject()->setProperty ("kid", "another");
        check (fine && ! net::IdToken::isSigned (s.replaceSection (s.length() - 10, 1, s[s.length() - 10] == 'A' ? "B" : "A"), FakeMinds::keys()) && ! net::IdToken::isSigned (s.replaceSection (100, 1, s[100] == 'a' ? "b" : "a"), FakeMinds::keys())
                   && ! net::IdToken::isSigned (sample, other) && ! net::IdToken::isSigned ("a.b.c", FakeMinds::keys()) && ! net::IdToken::isSigned ({}, {}),
               "its signature is checked, and a changed one is refused: " + juce::String (took, 0) + " ms");

        const auto file = test::freshFolder ("vault").getChildFile ("secret");
        check (net::vault::read (file).isEmpty() && net::vault::write (file, u8 ("열쇠 1")) && net::vault::write (file, u8 ("열쇠 2")) && net::vault::read (file) == u8 ("열쇠 2") && file.getParentDirectory().getNumberOfChildFiles (juce::File::findFiles) == 1, "secrets are kept and replaced");
    }

    /** 온 글을 통째로 읽힌다 */
    ai::Turn hear (const ai::Mind& m, const juce::StringArray& events)
    {
        ai::Turn t;
        for (const auto& e : events)
            m.read ({}, e, t);
        return t;
    }
    ai::Trouble refused (const ai::Mind& m, int status, const juce::String& body, const juce::String& retryAfter = {})
    {
        net::Reply r;
        r.status = status;
        r.body = body;
        if (retryAfter.isNotEmpty())
            r.headers.set ("Retry-After", retryAfter);
        return m.trouble (r);
    }

    void minds (test::Checker& check)
    {
        juce::StringArray tooLong;
        for (const auto& t : ai::Tools::list())
            if (t.description.length() > 1000 || t.name.length() > 60)
                tooLong.add (t.name);
        check (tooLong.isEmpty(), "every tool's description fits what the services take (1024 letters): " + tooLong.joinIntoString (", "));

        std::vector<ai::Step> past (5);
        past[0].text = "Hi";
        past[1].kind = ai::Step::Kind::mind;
        past[1].text = "Hello";
        past[2].text = "Do it";
        past[3].kind = ai::Step::Kind::mind;
        past[4].kind = ai::Step::Kind::results;
        const auto text = [] (const char* t) { return ai::object ({ { "type", "text" }, { "text", t } }); };
        const auto picture = ai::object ({ { "type", "image" }, { "mimeType", "image/jpeg" }, { "data", "QUJD" } });
        const auto fill = [&] (const juce::var& kept, const char* a, const char* b)
        {
            past[3].kept = kept;
            past[4].results = { { { a, "look", "{}" }, ai::list ({ text ("Seen."), picture }), false }, { { b, "get_song", "{}" }, ai::list ({ text ("No.") }), true } };
        };
        ai::Mind::Ask ask;
        ask.key = "KEY";
        ask.instructions = "Be kind.";
        ask.talk = "talk-1";
        ask.past = &past;
        for (const auto& t : ai::Tools::list())
            ask.tools.push_back ({ t.name, t.description, t.schema });

        {
            const auto m = ai::Mind::of (Who::chatgpt);
            auto t = hear (*m, { R"({"type":"response.output_item.done","item":{"id":"rs_1","type":"reasoning","summary":[],"encrypted_content":"enc","status":null}})",
                                 R"({"type":"response.output_text.delta","item_id":"m1","delta":"Fir"})", R"({"type":"response.output_text.delta","item_id":"m1","delta":"st"})", R"({"type":"response.output_text.delta","item_id":"m2","delta":"Second"})",
                                 R"({"type":"response.output_item.added","item":{"type":"function_call","name":"look"}})" });
            check (t.text == "First\n\nSecond" && t.preparing == "look" && ! t.whole, "OpenAI: text comes bit by bit, and the tool being written is known early");
            m->read ({}, R"({"type":"response.output_item.done","item":{"id":"fc_1","type":"function_call","call_id":"c1","name":"look","arguments":"{\"a\":1}","status":"completed"}})", t);
            m->read ({}, R"({"type":"response.completed","response":{"output":[],"usage":{"input_tokens":10,"input_tokens_details":{"cached_tokens":4},"output_tokens":3}}})", t);
            check (t.whole && t.calls.size() == 1 && t.calls[0].id == "c1" && t.calls[0].arguments == "{\"a\":1}" && t.in == 10 && t.cached == 4 && t.out == 3 && t.preparing.isEmpty(), "a call and what it cost");
            ask.model = { "gpt-6.2-sol", "" };
            fill (t.kept, "c1", "c2");
            const auto x = m->ask (ask);
            const auto v = juce::JSON::parse (x.body);
            const auto in = v["input"];
            check (x.address == "https://api.openai.com/v1/responses" && x.headers.contains ("Authorization: Bearer KEY") && v["model"].toString() == "gpt-6.2-sol" && ! (bool) v["store"] && (bool) v["stream"] && v["tools"].size() == 26 && ! (bool) v["tools"][0]["strict"]
                       && ! v.hasProperty ("instructions") && ! v.hasProperty ("max_output_tokens") && ! v.hasProperty ("temperature"),
                   "OpenAI: the request has only fields a ChatGPT plan may send");
            check (in.size() == 8 && in[0]["role"].toString() == "developer" && in[1]["content"][0]["text"].toString() == "Hi" && in[2]["content"].toString() == "Hello" && in[4]["encrypted_content"].toString() == "enc" && ! in[4].hasProperty ("status")
                       && in[5]["call_id"].toString() == "c1" && in[6]["output"][1]["image_url"].toString() == "data:image/jpeg;base64,QUJD" && in[7]["output"].toString() == "No.",
                   "and the talk so far, thoughts and pictures included: " + juce::JSON::toString (in, true).substring (0, 300));
            check (refused (*m, 401, R"({"error":{"message":"x","code":"invalid_api_key"}})").kind == Kind::signIn && refused (*m, 429, R"({"error":{"message":"You exceeded your current quota","code":"insufficient_quota"}})").kind == Kind::credit
                       && refused (*m, 403, R"({"error":{"code":"subscription_sharing_user_not_eligible"}})").kind == Kind::plan && refused (*m, 503, R"({"error":{"code":"subscription_sharing_usage_unavailable"}})").kind == Kind::busy
                       && refused (*m, 400, R"({"error":{"code":"context_length_exceeded"}})").kind == Kind::tooLong && refused (*m, 404, R"({"error":{"code":"model_not_found"}})").kind == Kind::model && refused (*m, 0, {}).kind == Kind::offline && refused (*m, 502, "<html>").kind == Kind::busy,
                   "OpenAI's refusals are told apart");
            const auto a = refused (*m, 429, R"({"error":{"message":"Rate limit reached. Please try again in 1.2s. Visit","code":"rate_limit_exceeded"}})"), b = refused (*m, 429, R"({"error":{"message":"Please try again in 6m0s.","code":"rate_limit_exceeded"}})"),
                       c = refused (*m, 429, R"({"error":{"message":"Please try again in 20ms.","code":"rate_limit_exceeded"}})"), d = refused (*m, 429, R"({"error":{"message":"The usage limit has been reached","code":"subscription_sharing_usage_limit_exceeded"}})");
            check (a.kind == Kind::limit && a.waitSeconds == 2 && b.waitSeconds == 360 && c.waitSeconds == 1 && d.kind == Kind::limit && d.waitSeconds == 0, "and how long to wait is read: " + juce::String (a.waitSeconds) + ", " + juce::String (b.waitSeconds) + ", " + juce::String (c.waitSeconds));
            check (hear (*m, { R"({"type":"error","code":"rate_limit_exceeded","message":"slow"})" }).trouble.kind == Kind::limit && hear (*m, { R"({"type":"response.failed","response":{"error":{"code":"server_error","message":"x"}}})" }).trouble.kind == Kind::busy, "also when it goes wrong half way");
        }
        {
            const auto m = ai::Mind::of (Who::gemini);
            auto t = hear (*m, { R"({"candidates":[{"content":{"parts":[{"text":"think","thought":true}],"role":"model"}}]})", R"({"candidates":[{"content":{"parts":[{"text":"One "}],"role":"model"}}]})", R"({"candidates":[{"content":{"parts":[{"text":"two"}],"role":"model"}}]})",
                                 R"({"candidates":[{"content":{"parts":[{"functionCall":{"name":"look","args":{"a":0.5}},"thoughtSignature":"sig"},{"functionCall":{"id":"g2","name":"get_song","args":{}}}],"role":"model"},"finishReason":"STOP"}],"usageMetadata":{"promptTokenCount":9,"candidatesTokenCount":2,"thoughtsTokenCount":5}})",
                                 R"({"usageMetadata":{"promptTokenCount":9,"candidatesTokenCount":2,"thoughtsTokenCount":5}})" });
            check (t.whole && t.text == "One two" && t.calls.size() == 2 && t.calls[0].arguments == "{\"a\":0.5}" && t.calls[1].id == "g2" && t.in == 9 && t.out == 7 && t.kept["parts"].size() == 4 && t.kept["parts"][1]["text"].toString() == "One two" && t.kept["parts"][2]["thoughtSignature"].toString() == "sig",
                   "Gemini: text, thoughts, calls and their signature: " + juce::JSON::toString (t.kept, true));
            ask.model = { "gemini-helium", "" };
            fill (t.kept, t.calls[0].id.toRawUTF8(), "g2");
            auto x = m->ask (ask);
            auto v = juce::JSON::parse (x.body);
            auto parts = v["contents"][4]["parts"];
            check (x.address == "https://generativelanguage.googleapis.com/v1beta/models/gemini-helium:streamGenerateContent?alt=sse" && x.headers.contains ("x-goog-api-key: KEY") && ! x.address.contains ("KEY") && v["systemInstruction"]["parts"][0]["text"].toString() == "Be kind."
                       && v["tools"][0]["functionDeclarations"].size() == 26 && v["contents"].size() == 5 && v["contents"][1]["role"].toString() == "model" && parts.size() == 2 && ! parts[0]["functionResponse"].hasProperty ("id")
                       && parts[0]["functionResponse"]["response"]["output"].toString() == "Seen." && parts[0]["functionResponse"]["parts"][0]["inlineData"]["data"].toString() == "QUJD" && parts[1]["functionResponse"]["id"].toString() == "g2" && parts[1]["functionResponse"]["response"]["error"].toString() == "No.",
                   "Gemini: the request, with the key in a header and never in the address");
            ask.model = { "gemini-2.5-flash-lite", "" };
            v = juce::JSON::parse (m->ask (ask).body);
            parts = v["contents"][4]["parts"];
            check (parts.size() == 3 && ! parts[0]["functionResponse"].hasProperty ("parts") && parts[2]["inlineData"]["mimeType"].toString() == "image/jpeg", "older ones get the picture beside the results");
            const auto minute = refused (*m, 429, R"([{"error":{"code":429,"message":"Quota exceeded","status":"RESOURCE_EXHAUSTED","details":[{"@type":"q","violations":[{"quotaId":"GenerateRequestsPerMinutePerProjectPerModel-FreeTier"}]},{"@type":"r","retryDelay":"33.5s"}]}}])"),
                       day = refused (*m, 429, R"({"error":{"code":429,"message":"Quota exceeded","status":"RESOURCE_EXHAUSTED","details":[{"@type":"q","violations":[{"quotaId":"GenerateRequestsPerDayPerProjectPerModel-FreeTier"}]},{"@type":"r","retryDelay":"12s"}]}})");
            check (minute.kind == Kind::limit && minute.waitSeconds == 34 && day.kind == Kind::limit && day.waitSeconds == 0, "a minute's limit is waited out, a day's is not");
            check (refused (*m, 400, R"({"error":{"code":400,"message":"API key not valid.","details":[{"reason":"API_KEY_INVALID"}]}})").kind == Kind::signIn && refused (*m, 403, R"({"error":{"code":403,"message":"blocked","status":"PERMISSION_DENIED"}})").kind == Kind::signIn
                       && refused (*m, 400, R"({"error":{"code":400,"message":"User location is not supported for the API use."}})").kind == Kind::plan && refused (*m, 503, R"({"error":{"code":503,"message":"overloaded"}})").kind == Kind::busy
                       && refused (*m, 400, R"({"error":{"code":400,"message":"The input token count (2000000) exceeds the maximum number of tokens allowed (1048576)."}})").kind == Kind::tooLong,
                   "Gemini's refusals are told apart");
            check (hear (*m, { R"({"promptFeedback":{"blockReason":"SAFETY"}})" }).trouble.kind == Kind::blocked && hear (*m, { R"({"candidates":[{"finishReason":"MALFORMED_FUNCTION_CALL"}]})" }).trouble.kind == Kind::busy
                       && hear (*m, { R"({"candidates":[{"content":{"parts":[{"text":"a"}]},"finishReason":"MAX_TOKENS"}]})" }).cut && hear (*m, { R"({"candidates":[{"finishReason":"RECITATION"}]})" }).trouble.kind == Kind::blocked,
                   "and its ways to stop");
        }
        {
            const auto m = ai::Mind::of (Who::claude);
            auto t = hear (*m, { R"({"type":"message_start","message":{"usage":{"input_tokens":5,"cache_read_input_tokens":90,"cache_creation_input_tokens":5,"output_tokens":1}}})",
                                 R"({"type":"content_block_start","index":0,"content_block":{"type":"thinking","thinking":"","signature":""}})", R"({"type":"content_block_delta","index":0,"delta":{"type":"thinking_delta","thinking":"hm"}})", R"({"type":"content_block_delta","index":0,"delta":{"type":"signature_delta","signature":"sg"}})", R"({"type":"content_block_stop","index":0})",
                                 R"({"type":"content_block_start","index":1,"content_block":{"type":"text","text":""}})", R"({"type":"content_block_stop","index":1})",
                                 R"({"type":"content_block_start","index":2,"content_block":{"type":"text","text":"","citations":null}})", R"({"type":"content_block_delta","index":2,"delta":{"type":"text_delta","text":"Sure"}})", R"({"type":"content_block_stop","index":2})",
                                 R"({"type":"content_block_start","index":3,"content_block":{"type":"tool_use","id":"t1","name":"look","input":{}}})" });
            check (t.preparing == "look" && t.text == "Sure", "Claude: text and the tool being written");
            for (const auto* e : { R"({"type":"content_block_delta","index":3,"delta":{"type":"input_json_delta","partial_json":"{\"a\":"}})", R"({"type":"content_block_delta","index":3,"delta":{"type":"input_json_delta","partial_json":" 2}"}})", R"({"type":"content_block_stop","index":3})",
                                   R"({"type":"content_block_start","index":4,"content_block":{"type":"tool_use","id":"t2","name":"get_song","input":{}}})", R"({"type":"content_block_stop","index":4})",
                                   R"({"type":"message_delta","delta":{"stop_reason":"tool_use"},"usage":{"output_tokens":44}})", R"({"type":"message_stop"})" })
                m->read ({}, e, t);
            check (t.whole && t.calls.size() == 2 && t.calls[0].arguments == "{\"a\": 2}" && juce::JSON::parse (t.calls[1].arguments).isObject() && t.kept.size() == 4 && t.kept[0]["signature"].toString() == "sg" && ! t.kept[1].hasProperty ("citations") && (int) t.kept[2]["input"]["a"] == 2 && t.in == 100 && t.cached == 90 && t.out == 44,
                   "its calls, thoughts and cost, and no empty text: " + juce::JSON::toString (t.kept, true));
            ask.model = { "claude-sonnet-5-6", "", 64000 };
            fill (t.kept, "t1", "t2");
            const auto x = m->ask (ask);
            const auto v = juce::JSON::parse (x.body);
            const auto results = v["messages"][4]["content"];
            check (x.address == "https://api.anthropic.com/v1/messages" && x.headers.contains ("x-api-key: KEY") && x.headers.contains ("anthropic-version: 2023-06-01") && (int) v["max_tokens"] == 32000 && v["system"][0]["cache_control"]["type"].toString() == "ephemeral" && v["tools"].size() == 26
                       && v["messages"].size() == 5 && results[0]["tool_use_id"].toString() == "t1" && results[0]["content"][1]["source"]["media_type"].toString() == "image/jpeg" && ! (bool) results[0]["is_error"] && (bool) results[1]["is_error"],
                   "Claude: the request");
            check (refused (*m, 401, R"({"type":"error","error":{"type":"authentication_error","message":"x"}})").kind == Kind::signIn && refused (*m, 529, R"({"type":"error","error":{"type":"overloaded_error"}})").kind == Kind::busy
                       && refused (*m, 400, R"({"type":"error","error":{"type":"invalid_request_error","message":"Your credit balance is too low"}})").kind == Kind::credit && refused (*m, 429, R"({"type":"error","error":{"type":"rate_limit_error"}})", "21").waitSeconds == 21
                       && refused (*m, 400, R"({"type":"error","error":{"type":"invalid_request_error","message":"prompt is too long: 210000 tokens"}})").kind == Kind::tooLong && hear (*m, { R"({"type":"error","error":{"type":"overloaded_error","message":"x"}})" }).trouble.kind == Kind::busy,
                   "Claude's refusals are told apart");
        }
        for (const auto w : ai::everyone)
            for (const auto k : { Kind::offline, Kind::signIn, Kind::plan, Kind::credit, Kind::limit, Kind::busy, Kind::model, Kind::blocked, Kind::tooLong, Kind::other })
                if (const auto t = ai::tell ({ k, "detail", 0 }, w, false); t.length() < 10 || ! t.endsWithChar (k == Kind::other ? 'l' : '.'))
                    check (false, "every trouble has words: " + t);
    }

    /** 한 사람의 자리: 흉내 서버와 새 폴더 */
    struct Desk
    {
        explicit Desk (Session& s) : folder (test::freshFolder ("chat")), link (s, folder.getChildFile ("ai.json")), accounts (std::make_unique<ai::Accounts> (folder))
        {
            accounts->useServersForTest (minds.base());
            listen();
            chat = std::make_unique<ai::Chat> (link, *accounts);
        }
        void listen()
        {
            accounts->onBrowser = [this] (const juce::String& a) { browser = a; };
            accounts->onReady = [this] (Who w) { ready.push_back (w); };
        }
        /** 앱을 껐다 켠다 */
        void restart()
        {
            chat = nullptr;
            accounts = std::make_unique<ai::Accounts> (folder);
            accounts->useServersForTest (minds.base());
            listen();
            chat = std::make_unique<ai::Chat> (link, *accounts);
        }
        bool put (Who w, const juce::String& key)
        {
            accounts->useKey (w, key);
            return until (10000, [&] { return accounts->of (w).busy == ai::Accounts::Busy::no; }) && accounts->of (w).connected;
        }
        /** 브라우저에서 로그인하고 허락한 것처럼 */
        bool signIn (bool another = false)
        {
            browser = {};
            accounts->signIn (another);
            if (! until (5000, [&] { return browser.isNotEmpty(); }))
                return false;
            if (visit (minds.approve (browser)) != 200)
                return false;
            return until (20000, [&] { return accounts->of (Who::chatgpt).busy == ai::Accounts::Busy::no; }) && accounts->of (Who::chatgpt).connected;
        }
        bool rest (int ms = 30000) { return until (ms, [&] { return ! chat->isBusy(); }); }
        juce::String talk() const
        {
            juce::StringArray out;
            for (const auto& l : chat->lines())
                out.add (juce::String ("pmdtn").substring ((int) l.kind, (int) l.kind + 1) + ":" + l.text);
            return out.joinIntoString (" | ");
        }

        FakeMinds minds;
        juce::File folder;
        ai::Link link;
        std::unique_ptr<ai::Accounts> accounts;
        std::unique_ptr<ai::Chat> chat;
        juce::String browser;
        std::vector<Who> ready;
    };

    void accounts (test::Checker& check, Session& session)
    {
        Desk d (session);
        auto* a = d.accounts.get();
        check (! a->any(), "at first nobody is connected");
        a->useKey (Who::gemini, "hello");
        check (a->of (Who::gemini).problem.contains (u8 ("키가 아닌")) && a->of (Who::gemini).busy == ai::Accounts::Busy::no, "something that is no key is not sent anywhere");
        a->useKey (Who::gemini, FakeMinds::claudeKey);
        check (a->of (Who::gemini).problem == u8 ("이건 Claude 의 키예요.") && d.minds.all().empty(), "another company's key is noticed: " + a->of (Who::gemini).problem);
        check (! d.put (Who::gemini, "AIzaWrong1234567890abcdefghijkABCD") && a->of (Who::gemini).problem.contains (u8 ("받아 주지 않아요")) && ! d.folder.getChildFile ("ai.accounts").existsAsFile(), "a wrong key is refused and not kept: " + a->of (Who::gemini).problem);
        for (const auto w : ai::everyone)
            check (d.put (w, "  " + juce::String (keyOf (w)) + "\n") && a->who() == w && a->of (w).label == u8 ("…") + juce::String (keyOf (w)).getLastCharacters (4) && ! a->of (w).plan && a->of (w).problem.isEmpty(), ai::nameOf (w) + " takes its key: " + a->of (w).label);
        check (d.ready.size() == 3 && a->model (Who::chatgpt).id == "gpt-6.2-sol" && a->model (Who::chatgpt).name == "GPT-6.2 Sol" && a->model (Who::gemini).id == "gemini-helium" && a->model (Who::claude).id == "claude-sonnet-5-6" && a->model (Who::claude).most == 64000, "each starts on a sensible model");
        const auto names = [&] (Who w) { juce::StringArray n; for (const auto& m : a->of (w).models) n.add (m.id); return n.joinIntoString (" "); };
        check (names (Who::chatgpt) == "gpt-6.2-sol gpt-6.3-astra gpt-6.1-sol gpt-6-luna" && names (Who::gemini) == "gemini-helium gemini-2.5-flash-lite gemini-3.8-flash" && names (Who::claude) == "claude-sonnet-5-6 claude-opus-5-6", "and only models one can talk with are offered: " + names (Who::chatgpt));

        a->chooseModel (Who::claude, "claude-opus-5-6");
        const auto plain = d.folder.getChildFile ("ai-chat.json").loadFileAsString(), locked = d.folder.getChildFile ("ai.accounts").loadFileAsString();
        check (! plain.contains (FakeMinds::openAiKey) && ! plain.contains (FakeMinds::geminiKey) && ! plain.contains (FakeMinds::claudeKey) && locked.contains (FakeMinds::geminiKey), "the keys are only in the locked file");
        a->choose (Who::gemini);
        d.restart();
        a = d.accounts.get();
        check (a->who() == Who::gemini && a->of (Who::claude).connected && a->model (Who::claude).id == "claude-opus-5-6", "all of it is there after a restart");
        a->forget (Who::gemini);
        check (! a->of (Who::gemini).connected && a->who() != Who::gemini && until (3000, [&] { return ! d.folder.getChildFile ("ai.accounts").loadFileAsString().contains (FakeMinds::geminiKey); }), "forgetting one removes its key from the file");
    }

    void signIn (test::Checker& check, Session& session)
    {
        Desk d (session);
        if (! ai::Accounts::planAllowed())
        {
            d.accounts->signIn (false);
            check (d.browser.isEmpty() && ! d.accounts->isWaitingForBrowser(), "this edition does not sign in with ChatGPT");
            return;
        }
        auto& a = *d.accounts;
        const auto state = [&]() -> const ai::Accounts::State& { return a.of (Who::chatgpt); };
        a.signIn (false);
        check (until (5000, [&] { return d.browser.isNotEmpty(); }) && a.isWaitingForBrowser(), "a page is opened to sign in");
        const auto q = [&] (const char* n) { return net::valueIn (d.browser, n); };
        check (d.browser.startsWith (d.minds.base() + "/auth/authorize?") && q ("client_id") == "dynamic_agent_client" && q ("agent_name_hint") == "Pulse" && q ("ext_agent_host_id").startsWith ("urn:uuid:") && q ("response_type") == "code"
                   && q ("redirect_uri").startsWith ("http://127.0.0.1:") && q ("redirect_uri").endsWith ("/callback") && q ("scope") == "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct" && q ("resource") == "https://api.openai.com/v1"
                   && q ("code_challenge_method") == "S256" && q ("code_challenge").length() == 43 && q ("state").length() == 43 && q ("nonce").length() == 43 && q ("prompt").isEmpty(),
               "it asks as OpenAI's guide says: " + d.browser.upToFirstOccurrenceOf ("&state", false, false));
        const auto host = q ("ext_agent_host_id");
        const auto back = d.minds.approve (d.browser);
        check (visit (back.upToFirstOccurrenceOf ("?", false, false) + "?code=x&state=someone-else") == 200 && until (3000, [&] { return a.isWaitingForBrowser(); }) && ! state().connected, "an answer to someone else's question is not taken");
        visit (back);
        check (until (20000, [&] { return state().connected; }) && state().plan && state().label == "person-1@example.com" && state().problem.isEmpty() && a.model (Who::chatgpt).id == "gpt-6.2-sol" && state().models.size() == 2, "signed in, with the plan's own models: " + state().label + state().problem);
        check (! d.folder.getChildFile ("ai-chat.json").loadFileAsString().contains ("plan-") && d.folder.getChildFile ("ai.accounts").loadFileAsString().contains ("refresh-"), "tokens are only in the locked file");

        // 토큰이 끝나면 저절로 새로 받는다
        d.minds.next ({ { "Hi." } });
        d.chat->say ("hello");
        d.rest();
        check (! d.chat->isBusy() && d.talk() == "p:hello | m:Hi." && d.minds.asked().back().headers["Authorization"].startsWith ("Bearer plan-"), "it talks on the person's plan: " + d.talk());
        d.minds.expireToken();
        d.minds.next ({ { "Again." } });
        d.chat->say ("still there?");
        d.rest();
        check (! d.chat->isBusy() && d.talk().endsWith ("m:Again.") && d.minds.refreshes == 1, "a token that ran out is renewed without a word: " + d.talk());
        d.restart();
        d.minds.next ({ { "Back." } });
        d.chat->say ("after a restart");
        d.rest();
        check (! d.chat->isBusy() && d.talk().endsWith ("m:Back.") && d.minds.refreshes == 1, "and it lasts over a restart");
        d.minds.notEligible = true;
        d.chat->say ("may I?");
        d.rest();
        check (! d.chat->isBusy() && d.chat->lines().back().why == Kind::plan && d.chat->lines().back().text.contains (u8 ("요금제")), "a plan that may not is told so: " + d.chat->lines().back().text);
        d.minds.notEligible = false;
        d.minds.expireToken();
        d.minds.refuseRefresh = true;
        d.chat->say ("hello?");
        d.rest();
        check (! d.chat->isBusy() && d.chat->lines().back().why == Kind::signIn && ! d.accounts->of (Who::chatgpt).connected, "when it can't be renewed the person signs in again: " + d.chat->lines().back().text);
        d.minds.refuseRefresh = false;

        // 다시 로그인: 앞의 등록을 쓴다
        const auto before = d.minds.registrations.load();
        check (d.signIn() && d.minds.registrations == before && net::valueIn (d.browser, "client_id").startsWith ("oaiapp_") && net::valueIn (d.browser, "ext_agent_host_id") == host && net::valueIn (d.browser, "agent_name_hint").isEmpty() && net::valueIn (d.browser, "login_hint") == "person-1@example.com", "the second time it is the same app on the same device");
        d.accounts->forget (Who::chatgpt);
        check (until (5000, [&] { return d.minds.revokes == 1; }) && ! d.accounts->any(), "leaving hands the token back");
        until (500, [] { return false; });
        check (! d.folder.getChildFile ("ai.accounts").loadFileAsString().contains ("refresh-"), "and forgets it here");
        d.minds.person = "person-2";
        check (! d.signIn() && d.accounts->of (Who::chatgpt).problem.contains (u8 ("앞에 쓰던 계정이 아니에요")), "another account needs to be asked for: " + d.accounts->of (Who::chatgpt).problem);
        check (d.signIn (true) && d.accounts->of (Who::chatgpt).label == "person-2@example.com" && d.minds.registrations == before + 1, "and then it is a new registration");

        // 허락하지 않았을 때, 서명이 다를 때, 그만둘 때
        d.accounts->forget (Who::chatgpt);
        until (1000, [&] { return d.minds.revokes == 2; });
        d.minds.refusePlan = true;
        check (! d.signIn (true) && d.accounts->of (Who::chatgpt).problem.contains (u8 ("허락되지 않았어요")), "without leave to use the plan it is not connected: " + d.accounts->of (Who::chatgpt).problem);
        d.minds.refusePlan = false;
        check (d.signIn() && net::valueIn (d.browser, "prompt") == "consent", "and next time that question is asked again");
        d.accounts->forget (Who::chatgpt);
        d.minds.wrongSignature = true;
        check (! d.signIn (true) && d.accounts->of (Who::chatgpt).problem.contains (u8 ("확인하지 못했어요")), "a token OpenAI did not sign is refused: " + d.accounts->of (Who::chatgpt).problem);
        d.minds.wrongSignature = false;
        d.browser = {};
        d.accounts->signIn (true);
        until (3000, [&] { return d.browser.isNotEmpty(); });
        const auto redirect = net::valueIn (d.browser, "redirect_uri");
        d.accounts->cancel (Who::chatgpt);
        check (! d.accounts->isWaitingForBrowser() && visit (redirect + "?code=1&state=" + net::valueIn (d.browser, "state")) == 0, "giving up closes the door");
        d.browser = {};
        d.accounts->signIn (true);
        until (3000, [&] { return d.browser.isNotEmpty(); });
        visit (net::valueIn (d.browser, "redirect_uri") + "?error=access_denied&state=" + net::valueIn (d.browser, "state"));
        check (until (5000, [&] { return d.accounts->of (Who::chatgpt).problem == u8 ("로그인을 취소했어요"); }) && ! d.accounts->isWaitingForBrowser(), "saying no in the browser is told as that: " + d.accounts->of (Who::chatgpt).problem);
    }

    void talks (test::Checker& check, Session& session)
    {
        Desk d (session);
        for (const auto w : ai::everyone)
        {
            const auto name = ai::nameOf (w) + ": ";
            session.newProject (Session::ProjectTemplate::empty);
            for (auto* t : session.tracks())
                session.deleteTrack (*t);
            session.undoManager().clearUndoHistory();
            d.minds.forget();
            check (d.put (w, keyOf (w)), name + "connected");
            d.chat->startOver();
            check (d.chat->lines().empty() && ! d.chat->isBusy() && d.chat->undoable() == 0, name + "a clean page");

            d.minds.next ({ { "Let me ", "look." }, { { "get_song", "{}" }, { "add_tracks", R"({"tracks":[{"sound":"studio drums","name":"Drums"},{"sound":"finger","name":"Bass"}]})" } } });
            d.minds.next ({ {}, { { "write_notes", R"({"track":"Drums","grid":"kick: x...x...x...x...\nhat: ..x...x...x...x.","times":2})" }, { "write_notes", R"({"track":"Nope","phrase":"C2/4"})" } } });
            d.minds.next ({ { u8 ("**드럼**과 베이스를 "), u8 ("넣었어요.") } });
            d.chat->say (u8 ("드럼이랑 베이스 넣어 줘"));
            check (d.chat->isBusy() && d.chat->doing().isNotEmpty() && ! d.chat->canTryAgain(), name + "it says it is thinking: " + d.chat->doing());
            d.chat->say ("not now"); // 하는 중에는 받지 않는다
            d.rest();
            check (! d.chat->isBusy() && session.tracks().size() == 2 && ! session.tracks()[0]->getClips().isEmpty(), name + "what was asked is done");
            check (d.talk() == u8 ("p:드럼이랑 베이스 넣어 줘 | m:Let me look. | d:트랙 2개를 만들었어요 | d:") + d.chat->lines()[3].text + u8 (" | m:**드럼**과 베이스를 넣었어요."), name + "and told: " + d.talk());

            const auto asked = d.minds.asked();
            check (asked.size() == 3 && d.minds.left() == 0, name + "in three questions: " + juce::String ((int) asked.size()));
            if (asked.size() == 3)
            {
                const auto first = asked[0].body, last = asked[2].body;
                check (first.contains ("<pulse>") && first.contains ("No tracks yet.") && first.contains ("Stopped at 1:1") && first.contains (u8 ("드럼이랑 베이스 넣어 줘")), name + "the song as it is goes along with the words");
                check (last.contains ("There is no track \\\"Nope\\\"") && last.contains ("Added") && last.contains (w == Who::chatgpt ? "gAAAAAB-secret-thought" : w == Who::gemini ? "EqQBCqEBc2lnbmF0dXJl" : "EqoB-signed"), name + "the results go back, with the thoughts the service gave");
            }
            check (d.chat->used().in == 3600 && d.chat->used().out == 150, name + "and what it cost is added up: " + juce::String (d.chat->used().in));
            check (d.link.history().size() >= 4 && d.link.history().front().talked && d.link.history().front().client == ai::nameOf (w) && d.link.aiApp().isEmpty(), name + "it is in the record of what AI did, and isn't taken for an outside app");

            // 한 번에 되돌리고, 다음 말에 알려 준다
            check (d.chat->undoable() == 2, name + "two changes can be taken back: " + juce::String (d.chat->undoable()));
            d.chat->undoLast();
            check (until (3000, [&] { return session.tracks().size() == 0; }) && d.chat->undoable() == 0 && d.chat->lines().back().text == u8 ("2가지를 되돌렸어요"), name + "with one press: " + d.chat->lines().back().text);
            d.minds.next ({ { "OK." } });
            d.chat->say ("hm");
            d.rest();
            check (d.minds.asked().back().body.contains ("took your last changes back"), name + "and the AI is told");
            d.minds.next ({ { "Sure." }, { { "set_song", R"({"bpm":90})" } } });
            d.minds.next ({ { "Done." } });
            d.chat->say ("slower");
            d.rest();
            session.undoManager().beginNewTransaction ("Tempo");
            session.setBpm (100.0);
            check (d.chat->undoable() == 0, name + "after the person's own change the button is gone");

            // 멈추기
            d.minds.next ({ { "One ", "two ", "three ", "four ", "five ", "six ", "seven ", "eight " }, { { "set_song", R"({"bpm":60})" } }, 200, {}, {}, 250 });
            d.chat->say ("count");
            check (until (5000, [&] { return d.chat->lines().back().kind == ai::Chat::Line::Kind::mind && d.chat->lines().back().text.contains ("two"); }), name + "words show as they come");
            const auto start = nowMs();
            d.chat->stop();
            check (nowMs() - start < 50.0 && d.rest (2000) && std::abs (session.bpm() - 100.0) < 0.01 && d.chat->lines().back().text.startsWith ("One two"), name + "and stop at once: " + juce::String (nowMs() - start, 0) + " ms, " + d.chat->lines().back().text);
            d.minds.next ({ { "Yes." } });
            d.chat->say ("go on");
            d.rest();
            check (! d.chat->isBusy() && d.chat->lines().back().text == "Yes." && d.minds.asked().back().body.contains ("One two"), name + "the talk goes on from there: " + d.chat->lines().back().text);
        }
    }

    void troubles (test::Checker& check, Session& session)
    {
        Desk d (session);
        d.put (Who::gemini, FakeMinds::geminiKey);
        const auto count = [&] { return (int) d.minds.asked().size(); };
        const auto fresh = [&]
        {
            d.minds.forget();
            d.chat->startOver();
        };

        fresh();
        d.minds.next ({ {}, {}, 429, R"({"error":{"code":429,"message":"Quota","status":"RESOURCE_EXHAUSTED","details":[{"retryDelay":"2s"}]}})" });
        d.minds.next ({ { "Here." } });
        d.chat->say ("hi");
        check (until (3000, [&] { return d.chat->state() == ai::Chat::State::waiting; }) && d.chat->doing().isNotEmpty(), "a short limit is waited out: " + d.chat->doing());
        d.rest();
        check (! d.chat->isBusy() && d.talk() == "p:hi | m:Here." && count() == 2, "and then it goes on by itself: " + d.talk());

        fresh();
        d.minds.next ({ { "Half an ans" }, {}, 200, {}, {}, 0, true });
        d.minds.next ({ { "A whole answer." } });
        d.chat->say ("hi");
        d.rest();
        check (! d.chat->isBusy() && d.talk() == "p:hi | m:A whole answer." && count() == 2, "an answer that breaks off is asked for again, and the half is gone: " + d.talk());

        fresh();
        d.minds.next ({ {}, {}, 503, R"({"error":{"code":503,"message":"overloaded"}})" });
        d.minds.next ({}); // 아무 말도 없이 끝난다
        d.minds.next ({ { "Now." } });
        d.chat->say ("hi");
        d.rest();
        check (! d.chat->isBusy() && d.talk() == "p:hi | m:Now." && count() == 3, "a busy server and an empty answer too: " + d.talk());

        fresh();
        d.minds.next ({ {}, {}, 429, R"({"error":{"code":429,"message":"Quota","details":[{"violations":[{"quotaId":"PerDay"}]}]}})" });
        d.chat->say ("hi");
        d.rest();
        check (! d.chat->isBusy() && d.chat->lines().back().why == Kind::limit && d.chat->lines().back().text.contains (u8 ("내일")) && d.chat->canTryAgain() && count() == 1, "a day's limit is told, not waited for: " + d.chat->lines().back().text);
        d.minds.next ({ { "Better." } });
        d.chat->tryAgain();
        d.rest();
        check (! d.chat->isBusy() && d.talk() == "p:hi | m:Better." && ! d.chat->canTryAgain(), "one press asks again: " + d.talk());

        d.minds.next ({ { "No" }, {}, 200, {}, {}, 0, false, "SAFETY" });
        d.chat->say ("something bad");
        d.rest();
        check (! d.chat->isBusy() && d.chat->lines().back().why == Kind::blocked && ! d.talk().contains ("m:No"), "a blocked answer is told: " + d.chat->lines().back().text);
        d.minds.next ({ { "A long ans" }, {}, 200, {}, {}, 0, false, "MAX_TOKENS" });
        d.chat->say ("tell me everything");
        d.rest();
        check (! d.chat->isBusy() && d.chat->lines().back().kind == ai::Chat::Line::Kind::note && d.talk().contains ("m:A long ans | n:"), "one cut short says how to go on: " + d.chat->lines().back().text);

        // 너무 길면 오래된 결과를 줄이고 다시
        fresh();
        d.minds.next ({ {}, { { "look", "{}" }, { "list_sounds", "{}" } } });
        d.minds.next ({ { "Seen." } });
        d.chat->say ("look around");
        d.rest();
        const auto whole = d.minds.asked().back().body.length();
        d.minds.next ({ {}, {}, 400, R"({"error":{"code":400,"message":"exceeds the maximum number of tokens allowed"}})" });
        d.minds.next ({ { "Fine." } });
        d.chat->say ("more");
        const auto shorter = d.rest() ? d.minds.asked().back().body.length() : 0;
        check (d.chat->lines().back().text == "Fine." && shorter > 0 && shorter < whole - 3000 && d.minds.asked().back().body.contains ("(shortened; call the tool again"), "when the talk is too long, old results are shortened: " + juce::String (whole) + " to " + juce::String (shorter));

        // 잘못된 부름
        fresh();
        d.minds.next ({ {}, { { "no_such_tool", "{}" }, { "set_song", R"({"bpm":"fast"})" } } });
        d.minds.next ({ { "Sorry." } });
        d.chat->say ("x");
        d.rest();
        check (! d.chat->isBusy() && d.talk() == "p:x | m:Sorry." && d.minds.asked().back().body.contains ("There is no tool called") && d.minds.asked().back().body.contains ("bpm must be a number"), "a bad call is answered, not shown: " + d.talk());

        // 보기만 허락했으면
        d.link.setLevel (ai::Level::look);
        fresh();
        d.minds.next ({ {}, { { "set_song", R"({"bpm":77})" } } });
        d.minds.next ({ { "I may only look." } });
        d.chat->say ("77");
        d.rest();
        check (! d.chat->isBusy() && std::abs (session.bpm() - 77.0) > 1.0 && d.minds.asked().back().body.contains ("allowed looking at the song but not changing it"), "looking only means looking only");
        d.link.setLevel (ai::Level::change);

        // 상대를 바꾸면 지나온 말은 글로만 간다
        fresh();
        d.minds.next ({ { "I am Gemini." }, { { "get_song", "{}" } } });
        d.minds.next ({ { "Looked." } });
        d.chat->say ("who?");
        d.rest();
        d.put (Who::claude, FakeMinds::claudeKey);
        d.minds.next ({ { "I am Claude." } });
        d.chat->say ("and you?");
        const auto turned = d.rest() ? d.minds.asked().back() : FakeMinds::Seen();
        check (turned.path == "/claude/messages" && turned.body.contains ("I am Gemini.") && turned.body.contains ("Looked.") && ! turned.body.contains ("functionCall") && ! turned.body.contains ("tool_result") && turned.json()["messages"].size() == 4, "changing to another AI takes the words along, nothing else: " + juce::String (turned.json()["messages"].size()));

        // 도구가 도는 중에 멈추면, 하던 것은 끝내고 나머지는 하지 않는다
        fresh();
        d.minds.next ({ {}, { { "set_song", R"({"bpm":71})" }, { "set_song", R"({"bpm":72})" }, { "set_song", R"({"bpm":73})" } } });
        d.chat->onChange = [&] { if (std::abs (session.bpm() - 71.0) < 0.01) d.chat->stop(); };
        d.chat->say ("tempo");
        d.rest();
        check (! d.chat->isBusy() && session.bpm() < 72.5 && ! d.chat->canTryAgain(), "stopping between tools leaves the rest undone: " + juce::String (session.bpm()));
        d.chat->onChange = nullptr;
        d.minds.next ({ { "OK." } });
        d.chat->say ("fine");
        d.rest();
        check (! d.chat->isBusy() && d.minds.asked().back().body.contains ("The person stopped you before this ran."), "and the AI knows which");

        // 끝없이 부르면
        fresh();
        for (int i = 0; i < 60; ++i)
            d.minds.next ({ {}, { { "get_song", "{}" } } });
        d.chat->say ("loop");
        d.rest (60000);
        check (! d.chat->isBusy() && count() == 40 && d.chat->lines().back().text.contains (u8 ("계속해 줘")), "it does not go on for ever: " + juce::String (count()));

        // 키가 막히면 다시 이으라고 한다. 닿지 않으면 그렇다고 한다
        fresh();
        d.minds.next ({ {}, {}, 401, R"({"type":"error","error":{"type":"authentication_error","message":"revoked"}})" });
        d.chat->say ("hi");
        d.rest();
        check (! d.chat->isBusy() && d.chat->lines().back().why == Kind::signIn && ! d.accounts->of (Who::claude).connected, "a key that stopped working is told: " + d.chat->lines().back().text);
        d.accounts->useServersForTest ("http://127.0.0.1:1");
        d.accounts->choose (Who::gemini);
        d.chat->startOver();
        d.chat->say ("anyone?");
        d.rest();
        check (! d.chat->isBusy() && d.chat->lines().back().why == Kind::offline, "and when nobody can be reached: " + d.chat->lines().back().text);

        // 답을 기다리는 중에 앱이 닫혀도
        d.accounts->useServersForTest (d.minds.base());
        d.chat->startOver();
        d.minds.next ({ { "a", "b", "c", "d" }, {}, 200, {}, {}, 300 });
        d.chat->say ("bye");
        until (400, [] { return false; });
        d.chat = nullptr;
        d.accounts = nullptr;
        until (300, [] { return false; });
        check (true, "closing in the middle is fine");
    }
}
#endif

void selfTestAiChat (test::Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    streams (check);
    secrets (check);
    minds (check);
    const auto folder = test::freshFolder ("ai-chat-songs");
    {
        Session session (folder, false);
        session.newProject (true);
        accounts (check, session);
        signIn (check, session);
        talks (check, session);
        troubles (check, session);
    }
    folder.deleteRecursively();
   #else
    juce::ignoreUnused (check);
   #endif
}

} // namespace pd
