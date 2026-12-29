#pragma once
#include "TestUtils.h"
#include "../ai/Json.h"
#include "../ai/Minds.h"
#include "../net/IdToken.h"
#include "../net/Secrets.h"
#include <juce_cryptography/juce_cryptography.h>

namespace pd::test
{

/** AI 서비스 셋과 OpenAI 의 로그인을 흉내 낸다 (이 기기 안에서만): 주소 · 머리글 · 조금씩 오는 답의 모양이 공개 문서와 같다. 진짜 서비스에는 가지 않는다.
    보낸 요청이 진짜 규격에 맞는지는 tools/check_ai_requests.py 가 회사들의 공식 SDK 로 본다 (PD_AI_KEEP 폴더에 남긴 것을). */
class FakeMinds : private juce::Thread
{
public:
    struct Seen
    {
        juce::String method, path, body;
        juce::StringPairArray headers;
        juce::var json() const { return juce::JSON::parse (body); }
    };
    /** 다음 물음에 줄 답 */
    struct Say
    {
        juce::StringArray words {};                                  // 조금씩 오는 글
        std::vector<std::pair<juce::String, juce::String>> calls {}; // 도구의 이름과 인자(JSON)
        int status = 200;                                            // 200 이 아니면 body 를 그대로
        juce::String body {}, header {};
        int pauseMs = 0;                                             // 조각 사이에 쉰다
        bool breakOff = false;                                       // 끝을 알리지 않고 끊는다
        juce::String finish {};                                      // 보통과 다르게 끝난다 (그 서비스의 말로)
    };

    FakeMinds() : juce::Thread ("Fake minds")
    {
        for (int p = 48311; p < 48380 && port_ == 0; ++p)
            if (socket_.createListener (p, "127.0.0.1"))
                port_ = p;
        startThread();
    }
    ~FakeMinds() override
    {
        signalThreadShouldExit();
        juce::StreamingSocket knock;
        knock.connect ("127.0.0.1", port_, 200);
        socket_.close();
        stopThread (5000);
    }

    juce::String base() const { return "http://127.0.0.1:" + juce::String (port_); }
    void next (Say s) { const juce::ScopedLock sl (lock_); says_.push_back (std::move (s)); }
    /** 말을 부탁한 물음들만 (모델 목록과 로그인은 뺀다) */
    std::vector<Seen> asked() const { const juce::ScopedLock sl (lock_); return asked_; }
    std::vector<Seen> all() const { const juce::ScopedLock sl (lock_); return seen_; }
    void forget() { const juce::ScopedLock sl (lock_); asked_.clear(); seen_.clear(); says_.clear(); }
    size_t left() const { const juce::ScopedLock sl (lock_); return says_.size(); }

    // 받아 주는 키 (이것이 아니면 401)
    static constexpr const char* openAiKey = "sk-proj-test-1234567890abcdefWXYZ";
    static constexpr const char* geminiKey = "AIzaTest1234567890abcdefghijkABCD";
    static constexpr const char* claudeKey = "sk-ant-api03-test1234567890abcdefQRST";

    // 로그인 서버의 성격 (시험이 바꾼다)
    std::atomic<bool> refusePlan { false }, refuseRefresh { false }, wrongSignature { false }, notEligible { false };
    std::atomic<int> registrations { 0 }, refreshes { 0 }, revokes { 0 };
    juce::String person { "person-1" };
    /** 지금 토큰이 끝난 것처럼 */
    void expireToken() { const juce::ScopedLock sl (lock_); access_ = "expired"; }

    /** 브라우저에서 사용자가 로그인하고 허락한 셈 치고, 앱으로 돌아올 주소를 만든다 */
    juce::String approve (const juce::String& authorize)
    {
        const juce::ScopedLock sl (lock_);
        const auto q = [&] (const char* n) { return net::valueIn (authorize, n); };
        challenge_ = q ("code_challenge");
        redirect_ = q ("redirect_uri");
        nonce_ = q ("nonce");
        client_ = q ("client_id");
        const auto fresh = client_ == "dynamic_agent_client";
        if (fresh)
            client_ = "oaiapp_" + juce::String (++registrations);
        code_ = "code+/" + juce::String (juce::Random::getSystemRandom().nextInt (1000000));
        const auto scope = refusePlan ? "openid profile email offline_access" : q ("scope");
        return redirect_ + "?code=" + juce::URL::addEscapeChars (code_, true) + "&state=" + q ("state") + (fresh ? "&client_id=" + client_ : juce::String()) + "&scope=" + juce::URL::addEscapeChars (scope, true);
    }

    /** 시험에만 쓰는 열쇠 (tools 에서 만든 것, 어디에도 쓰이지 않는다) */
    static juce::var keys() { return ai::object ({ { "keys", ai::list ({ ai::object ({ { "kty", "RSA" }, { "kid", "test-1" }, { "alg", "RS256" }, { "use", "sig" }, { "n", modulus }, { "e", "AQAB" } }) }) } }); }
    static juce::String sign (const juce::var& claims)
    {
        const auto part = [] (const juce::var& v) { const auto s = juce::JSON::toString (v, true); return net::base64Url (s.toRawUTF8(), s.getNumBytesAsUTF8()); };
        const auto text = part (ai::object ({ { "alg", "RS256" }, { "kid", "test-1" }, { "typ", "JWT" } })) + "." + part (claims);
        const auto hash = juce::SHA256 (text.toRawUTF8(), text.getNumBytesAsUTF8()).getRawData();
        // 00 01 FF… 00 · SHA-256 이라는 표시 · 해시 (큰 자리부터)
        juce::String hex = "0001" + juce::String::repeatedString ("ff", 256 - 3 - 19 - 32) + "003031300d060960864801650304020105000420" + juce::String::toHexString (hash.getData(), (int) hash.getSize(), 0);
        juce::BigInteger m, d, n;
        m.parseString (hex, 16);
        d.parseString (secret, 16);
        const auto big = net::fromBase64Url (modulus);
        n.parseString (juce::String::toHexString (big.getData(), (int) big.getSize(), 0), 16);
        m.exponentModulo (d, n);
        auto bytes = m.toMemoryBlock();
        bytes.setSize (256, true);
        std::reverse (static_cast<char*> (bytes.getData()), static_cast<char*> (bytes.getData()) + 256);
        return text + "." + net::base64Url (bytes.getData(), 256);
    }

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            const std::unique_ptr<juce::StreamingSocket> client (socket_.waitForNextConnection());
            if (client == nullptr || threadShouldExit())
            {
                wait (20);
                continue;
            }
            Seen r;
            if (read (*client, r))
            {
                {
                    const juce::ScopedLock sl (lock_);
                    seen_.push_back (r);
                }
                answer (*client, r);
            }
            client->close();
        }
    }

    static bool read (juce::StreamingSocket& s, Seen& r)
    {
        std::string in;
        size_t head = std::string::npos, wanted = 0;
        while (s.waitUntilReady (true, 3000) == 1)
        {
            char buffer[16384];
            const auto n = s.read (buffer, sizeof buffer, false);
            if (n <= 0)
                return false;
            in.append (buffer, (size_t) n);
            if (head == std::string::npos && (head = in.find ("\r\n\r\n")) != std::string::npos)
            {
                const auto lines = juce::StringArray::fromLines (juce::String (in.substr (0, head)));
                r.method = lines[0].upToFirstOccurrenceOf (" ", false, false);
                r.path = lines[0].fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
                for (int i = 1; i < lines.size(); ++i)
                    r.headers.set (lines[i].upToFirstOccurrenceOf (":", false, false).trim(), lines[i].fromFirstOccurrenceOf (":", false, false).trim());
                wanted = head + 4 + (size_t) r.headers["Content-Length"].getIntValue();
            }
            if (head != std::string::npos && in.size() >= wanted)
            {
                r.body = juce::String::fromUTF8 (in.data() + head + 4, (int) (in.size() - head - 4));
                return true;
            }
        }
        return false;
    }

    static bool write (juce::StreamingSocket& s, const juce::String& text) { return write (s, text.toStdString()); }
    static bool write (juce::StreamingSocket& s, const char* text) { return write (s, std::string (text)); }
    static bool write (juce::StreamingSocket& s, const std::string& t)
    {
        for (size_t at = 0; at < t.size();)
        {
            const auto n = s.write (t.data() + at, (int) juce::jmin ((size_t) 16384, t.size() - at));
            if (n <= 0)
                return false;
            at += (size_t) n;
        }
        return true;
    }
    static void send (juce::StreamingSocket& s, int status, const juce::String& body, const juce::String& header = {})
    {
        write (s, "HTTP/1.1 " + juce::String (status) + " X\r\nContent-Type: application/json\r\nConnection: close\r\n" + (header.isNotEmpty() ? header + "\r\n" : juce::String())
                      + "Content-Length: " + juce::String (body.getNumBytesAsUTF8()) + "\r\n\r\n" + body);
    }
    static void send (juce::StreamingSocket& s, const juce::var& v, int status = 200) { send (s, status, juce::JSON::toString (v, true)); }

    void answer (juce::StreamingSocket& s, const Seen& r)
    {
        const auto path = r.path.upToFirstOccurrenceOf ("?", false, false);
        if (path.startsWith ("/auth/"))
            return signIn (s, r, path.substring (6));
        const auto who = path.startsWith ("/chatgpt/") ? ai::Who::chatgpt : path.startsWith ("/gemini/") ? ai::Who::gemini : ai::Who::claude;

        const auto bearer = r.headers["Authorization"].fromFirstOccurrenceOf ("Bearer ", false, false);
        const auto plan = bearer.startsWith ("plan-");
        juce::String access;
        {
            const juce::ScopedLock sl (lock_);
            access = access_;
        }
        if (who == ai::Who::chatgpt && bearer != openAiKey && (! plan || bearer != access))
            return send (s, 401, R"({"error":{"message":"Incorrect API key provided.","type":"invalid_request_error","param":null,"code":"invalid_api_key"}})");
        if (who == ai::Who::gemini && r.headers["x-goog-api-key"] != geminiKey)
            return send (s, 400, R"({"error":{"code":400,"message":"API key not valid. Please pass a valid API key.","status":"INVALID_ARGUMENT","details":[{"@type":"type.googleapis.com/google.rpc.ErrorInfo","reason":"API_KEY_INVALID","domain":"googleapis.com"}]}})");
        if (who == ai::Who::claude && r.headers["x-api-key"] != claudeKey)
            return send (s, 401, R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"},"request_id":"req_1"})");

        if (path.endsWith ("/models"))
            return send (s, 200, models (who, plan));
        if (plan && notEligible)
            return send (s, 403, R"({"error":{"message":"This user is not eligible.","type":"invalid_request_error","param":null,"code":"subscription_sharing_user_not_eligible"}})");

        Say say;
        {
            const juce::ScopedLock sl (lock_);
            asked_.push_back (r);
            keep (who, r);
            if (! says_.empty())
            {
                say = says_.front();
                says_.pop_front();
            }
            else
                say.words.add ("(no more answers)");
        }
        if (say.status != 200)
            return send (s, say.status, say.body, say.header);

        write (s, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream; charset=utf-8\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n");
        auto events = who == ai::Who::chatgpt ? openAi (say) : who == ai::Who::gemini ? gemini (say) : claude (say);
        if (say.breakOff)
            events.removeRange (events.size() - 1, 1);
        for (const auto& e : events)
        {
            // 글자가 조각 사이에서 잘려도 되는지: 사건 하나를 둘로 나눠 보낸다
            const auto bytes = e.toStdString();
            const auto half = bytes.size() / 2;
            const auto chunk = [&] (const std::string& piece) { return piece.empty() || write (s, juce::String::toHexString ((int) piece.size()).toStdString() + "\r\n" + piece + "\r\n"); };
            if (! chunk (bytes.substr (0, half)) || ! chunk (bytes.substr (half)))
                return;
            if (say.pauseMs > 0)
                wait (say.pauseMs);
            if (threadShouldExit())
                return;
        }
        if (! say.breakOff)
            write (s, "0\r\n\r\n");
    }

    /** 진짜 규격과 맞춰 볼 것을 남긴다 */
    static void keep (ai::Who who, const Seen& r)
    {
        if (const auto folder = juce::SystemStats::getEnvironmentVariable ("PD_AI_KEEP", {}); folder.isNotEmpty())
        {
            static std::atomic<int> count { 0 };
            const auto f = juce::File (folder).getChildFile (ai::idOf (who) + "-" + juce::String (++count).paddedLeft ('0', 3) + ".json");
            f.getParentDirectory().createDirectory();
            f.replaceWithText (r.body);
        }
    }

    static juce::String event (const juce::var& data, bool named = true)
    {
        return (named ? "event: " + data["type"].toString() + "\r\n" : juce::String()) + "data: " + juce::JSON::toString (data, true) + (named ? "\r\n\r\n" : "\n\n");
    }

    static juce::StringArray openAi (const Say& say)
    {
        using ai::object;
        using ai::list;
        juce::StringArray out;
        int n = 0;
        const auto add = [&] (juce::var v)
        {
            ai::put (v, "sequence_number", n++);
            out.add (event (v));
        };
        juce::Array<juce::var> items;
        add (object ({ { "type", "response.created" }, { "response", object ({ { "id", "resp_1" }, { "status", "in_progress" }, { "output", juce::Array<juce::var>() } }) } }));
        const auto thought = object ({ { "id", "rs_1" }, { "type", "reasoning" }, { "summary", juce::Array<juce::var>() }, { "encrypted_content", "gAAAAAB-secret-thought" }, { "status", juce::var() } });
        add (object ({ { "type", "response.output_item.added" }, { "output_index", 0 }, { "item", object ({ { "id", "rs_1" }, { "type", "reasoning" }, { "summary", juce::Array<juce::var>() } }) } }));
        add (object ({ { "type", "response.output_item.done" }, { "output_index", 0 }, { "item", thought } }));
        items.add (thought);
        if (! say.words.isEmpty())
        {
            const auto at = items.size();
            add (object ({ { "type", "response.output_item.added" }, { "output_index", at }, { "item", object ({ { "id", "msg_1" }, { "type", "message" }, { "status", "in_progress" }, { "role", "assistant" }, { "content", juce::Array<juce::var>() } }) } }));
            for (const auto& w : say.words)
                add (object ({ { "type", "response.output_text.delta" }, { "item_id", "msg_1" }, { "output_index", at }, { "content_index", 0 }, { "delta", w } }));
            const auto item = object ({ { "id", "msg_1" }, { "type", "message" }, { "status", "completed" }, { "role", "assistant" },
                                        { "content", list ({ object ({ { "type", "output_text" }, { "text", say.words.joinIntoString ({}) }, { "annotations", juce::Array<juce::var>() } }) }) } });
            add (object ({ { "type", "response.output_item.done" }, { "output_index", at }, { "item", item } }));
            items.add (item);
        }
        for (size_t i = 0; i < say.calls.size(); ++i)
        {
            const auto id = juce::String ((int) i + 1);
            const auto at = items.size();
            const auto item = object ({ { "id", "fc_" + id }, { "type", "function_call" }, { "status", "completed" }, { "call_id", "call_" + id }, { "name", say.calls[i].first }, { "arguments", say.calls[i].second } });
            add (object ({ { "type", "response.output_item.added" }, { "output_index", at }, { "item", object ({ { "id", "fc_" + id }, { "type", "function_call" }, { "status", "in_progress" }, { "call_id", "call_" + id }, { "name", say.calls[i].first }, { "arguments", "" } }) } }));
            add (object ({ { "type", "response.function_call_arguments.delta" }, { "item_id", "fc_" + id }, { "output_index", at }, { "delta", say.calls[i].second } }));
            add (object ({ { "type", "response.output_item.done" }, { "output_index", at }, { "item", item } }));
            items.add (item);
        }
        const auto usage = object ({ { "input_tokens", 1200 }, { "input_tokens_details", object ({ { "cached_tokens", 800 } }) }, { "output_tokens", 50 }, { "total_tokens", 1250 } });
        if (say.finish == "failed")
            add (object ({ { "type", "response.failed" }, { "response", object ({ { "id", "resp_1" }, { "status", "failed" }, { "error", object ({ { "code", "server_error" }, { "message", "The server had an error." } }) } }) } }));
        else if (say.finish.isNotEmpty())
            add (object ({ { "type", "response.incomplete" }, { "response", object ({ { "id", "resp_1" }, { "status", "incomplete" }, { "incomplete_details", object ({ { "reason", say.finish } }) }, { "output", items }, { "usage", usage } }) } }));
        else
            add (object ({ { "type", "response.completed" }, { "response", object ({ { "id", "resp_1" }, { "status", "completed" }, { "output", items }, { "usage", usage } }) } }));
        return out;
    }

    static juce::StringArray gemini (const Say& say)
    {
        using ai::object;
        using ai::list;
        juce::StringArray out;
        const auto usage = object ({ { "promptTokenCount", 1200 }, { "cachedContentTokenCount", 800 }, { "candidatesTokenCount", 30 }, { "thoughtsTokenCount", 20 }, { "totalTokenCount", 1250 } });
        const auto chunk = [&] (const juce::Array<juce::var>& parts, const juce::String& finish)
        {
            auto c = object ({ { "content", object ({ { "parts", parts }, { "role", "model" } }) }, { "index", 0 } });
            if (finish.isNotEmpty())
                ai::put (c, "finishReason", finish);
            out.add (event (object ({ { "candidates", list ({ c }) }, { "usageMetadata", usage }, { "modelVersion", "gemini-helium" }, { "responseId", "r1" } }), false));
        };
        for (const auto& w : say.words)
            chunk ({ object ({ { "text", w } }) }, {});
        juce::Array<juce::var> calls;
        for (size_t i = 0; i < say.calls.size(); ++i)
        {
            const auto part = object ({ { "functionCall", object ({ { "name", say.calls[i].first }, { "args", juce::JSON::parse (say.calls[i].second) } }) } });
            if (i == 0)
                ai::put (part, "thoughtSignature", "EqQBCqEBc2lnbmF0dXJl");
            else
                ai::put (part["functionCall"], "id", "gem-" + juce::String ((int) i + 1));
            calls.add (part);
        }
        if (calls.isEmpty())
            calls.add (object ({ { "text", "" }, { "thoughtSignature", "EqQBCqEBbGFzdA==" } }));
        chunk (calls, say.finish.isNotEmpty() ? say.finish : "STOP");
        return out;
    }

    static juce::StringArray claude (const Say& say)
    {
        using ai::object;
        juce::StringArray out;
        const auto add = [&] (const juce::var& v) { out.add (event (v)); };
        add (object ({ { "type", "message_start" }, { "message", object ({ { "id", "msg_1" }, { "type", "message" }, { "role", "assistant" }, { "content", juce::Array<juce::var>() }, { "model", "claude-sonnet-5-6" }, { "stop_reason", juce::var() },
                                                                           { "usage", object ({ { "input_tokens", 200 }, { "cache_read_input_tokens", 800 }, { "cache_creation_input_tokens", 200 }, { "output_tokens", 1 } }) } }) } }));
        out.add ("event: ping\r\ndata: {\"type\": \"ping\"}\r\n\r\n");
        int index = 0;
        const auto block = [&] (const juce::var& start, const std::vector<juce::var>& deltas)
        {
            add (object ({ { "type", "content_block_start" }, { "index", index }, { "content_block", start } }));
            for (const auto& d : deltas)
                add (object ({ { "type", "content_block_delta" }, { "index", index }, { "delta", d } }));
            add (object ({ { "type", "content_block_stop" }, { "index", index } }));
            ++index;
        };
        block (object ({ { "type", "thinking" }, { "thinking", "" }, { "signature", "" } }), { object ({ { "type", "thinking_delta" }, { "thinking", "Let me see." } }), object ({ { "type", "signature_delta" }, { "signature", "EqoB-signed" } }) });
        if (! say.words.isEmpty())
        {
            std::vector<juce::var> deltas;
            for (const auto& w : say.words)
                deltas.push_back (object ({ { "type", "text_delta" }, { "text", w } }));
            block (object ({ { "type", "text" }, { "text", "" }, { "citations", juce::var() } }), deltas);
        }
        for (size_t i = 0; i < say.calls.size(); ++i)
        {
            const auto& a = say.calls[i].second;
            block (object ({ { "type", "tool_use" }, { "id", "toolu_" + juce::String ((int) i + 1) }, { "name", say.calls[i].first }, { "input", object ({}) } }),
                   { object ({ { "type", "input_json_delta" }, { "partial_json", "" } }), object ({ { "type", "input_json_delta" }, { "partial_json", a.substring (0, a.length() / 2) } }), object ({ { "type", "input_json_delta" }, { "partial_json", a.substring (a.length() / 2) } }) });
        }
        add (object ({ { "type", "message_delta" }, { "delta", object ({ { "stop_reason", say.finish.isNotEmpty() ? say.finish : say.calls.empty() ? juce::String ("end_turn") : juce::String ("tool_use") }, { "stop_sequence", juce::var() } }) }, { "usage", object ({ { "output_tokens", 50 } }) } }));
        add (object ({ { "type", "message_stop" } }));
        return out;
    }

    static juce::String models (ai::Who who, bool plan)
    {
        if (who == ai::Who::chatgpt && plan)
            return R"({"models":[{"slug":"gpt-6.2-sol","display_name":"GPT-6.2 Sol","visibility":"list","supported_in_api":true},{"slug":"gpt-6.3-astra","display_name":"GPT-6.3 Astra","visibility":"list"},{"slug":"hidden-one","display_name":"Hidden","visibility":"hide"}]})";
        if (who == ai::Who::chatgpt)
            return R"({"object":"list","data":[{"id":"gpt-6-luna","object":"model","created":1786000000,"owned_by":"system"},{"id":"gpt-6.1-sol","object":"model","created":1787000000,"owned_by":"system"},{"id":"gpt-6.2-sol-2026-11-17","object":"model","created":1794800000,"owned_by":"system"},
{"id":"gpt-6.2-sol","object":"model","created":1794800000,"owned_by":"system"},{"id":"gpt-6.3-astra","object":"model","created":1797000000,"owned_by":"system"},{"id":"gpt-realtime-2","object":"model","created":1797000001,"owned_by":"system"},{"id":"gpt-image-2.6-sunburst","object":"model","created":1797000002,"owned_by":"system"},
{"id":"gpt-4.1","object":"model","created":1744000000,"owned_by":"system"},{"id":"text-embedding-3-large","object":"model","created":1705000000,"owned_by":"system"}]})";
        if (who == ai::Who::gemini)
            return R"({"models":[{"name":"models/gemini-2.5-flash-lite","displayName":"Gemini 2.5 Flash-Lite","supportedGenerationMethods":["generateContent","countTokens"]},{"name":"models/gemini-3.8-flash","displayName":"Gemini 3.8 Flash","supportedGenerationMethods":["generateContent"]},
{"name":"models/gemini-helium","displayName":"Gemini Helium","supportedGenerationMethods":["generateContent"]},{"name":"models/gemini-3.8-flash-tts","displayName":"TTS","supportedGenerationMethods":["generateContent"]},{"name":"models/text-embedding-005","displayName":"Embedding","supportedGenerationMethods":["embedContent"]}]})";
        return R"({"data":[{"type":"model","id":"claude-opus-5-6","display_name":"Claude Opus 5.6","created_at":"2026-12-01T00:00:00Z","lifecycle":"active","max_tokens":128000},{"type":"model","id":"claude-sonnet-5-6","display_name":"Claude Sonnet 5.6","created_at":"2026-12-01T00:00:00Z","lifecycle":"active","max_tokens":64000},
{"type":"model","id":"claude-old","display_name":"Old","created_at":"2024-01-01T00:00:00Z","lifecycle":"retired","max_tokens":4096}],"has_more":false})";
    }

    void signIn (juce::StreamingSocket& s, const Seen& r, const juce::String& what)
    {
        using ai::object;
        const juce::ScopedLock sl (lock_);
        const auto q = [&] (const char* n) { return net::valueIn ("?" + r.body, n); };
        if (what == "keys")
            return send (s, keys());
        if (what == "authorize") // 진짜 브라우저가 왔다: 로그인하고 허락한 셈 치고 돌려보낸다
        {
            const auto back = approve (r.path);
            write (s, "HTTP/1.1 302 Found\r\nLocation: " + back + "\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
            return;
        }
        if (what == "revoke")
        {
            ++revokes;
            refresh_ = {};
            return send (s, 200, juce::String());
        }
        if (what != "token")
            return send (s, 404, "{}");
        const auto refreshing = q ("grant_type") == "refresh_token";
        const auto fine = refreshing ? ! refuseRefresh && q ("refresh_token") == refresh_ && q ("client_id") == client_ && refresh_.isNotEmpty()
                                     : q ("code") == code_ && q ("redirect_uri") == redirect_ && net::hashed (q ("code_verifier")) == challenge_ && q ("client_id") == client_ && q ("resource").isNotEmpty();
        if (! fine)
            return send (s, 400, refreshing ? R"({"error":{"code":"refresh_token_reused","message":"used"}})" : R"({"error":"invalid_grant"})");
        code_ = {};
        refreshes += refreshing ? 1 : 0;
        access_ = "plan-" + juce::Uuid().toString();
        refresh_ = "refresh-" + juce::Uuid().toString();
        const auto body = object ({ { "access_token", access_ }, { "refresh_token", refresh_ }, { "token_type", "Bearer" }, { "expires_in", 3600 },
                                    { "scope", refusePlan ? "openid profile email offline_access" : "chatgpt.tokens.use.direct email offline_access openid profile resource.invoke" } });
        if (! refreshing)
        {
            auto id = sign (object ({ { "iss", base() + "/auth" }, { "sub", person }, { "aud", ai::list ({ juce::var (client_) }) }, { "email", person + "@example.com" }, { "nonce", nonce_ },
                                      { "exp", juce::Time::currentTimeMillis() / 1000 + 3600 } }));
            if (wrongSignature)
                id = id.dropLastCharacters (8) + "AAAAAAAA";
            ai::put (body, "id_token", id);
        }
        send (s, body);
    }

    static constexpr const char* modulus = "vqYyhO54q75v5IpD-kbT3TJrGbv1LBGP4l4ghDfDrjepAlA7uTqz1eXnNQZ5A7gyj-ZUN28SU2pDfHI1rpUJ2WGXcHjvISVyMJd5dphTRk-RZB4T1NUMP5Qxo6GMEMNmn9ZSqyno9rvDNHm2BZEi4diVvrlRWE7vg_GRM0A-"
                                           "ieN8K7339RZYdjq8e7LGvU4R1H8JE2N0jLkJr_aFRgeasKmiqkHfdSSHI1ROfvt1raDS2GMxJvJozgNiEJKxSqRLMJERNxT6fWyLBSENytJ4t4uP2qzk3zib3IRUEJh-BjOzbxZB3X4p_mTHip6otwgyBxmsJpWp_g9bby0qxzUSZQ";
    static constexpr const char* secret = "767d9d1079968e47820bacd3ab0db247dc3a2c78615cce5d7af7bd85ef92b308ed05ff0fdf83d899ac9612a2bf3bcc93c0540b2b98e0eeef309a7bf1595c500ec754f41675a94838bc72a88f490518c2033f126288f910efc30f46fff4a9c68855f742d216"
                                          "ee2fcb6afb8659d703e9862cb2852370a74e08171d607d56048875c3766a097a31e1bbccc7dec75936ddfb8ec054b5c116107b3555fa3ec6a3140084af8cb302aab28d1114687cff2d62e3b04a67b745c5bc811b71e874aa766cebba192a21901a533e17"
                                          "d1c05069e52ff149074354e7f454fd117aa84c80b3d6c6d5df17cb6284c0ca514f3ce22a9555b9e9ef35aa57e7434e168a8ab86d2e7b9";

    juce::CriticalSection lock_;
    std::deque<Say> says_;
    std::vector<Seen> seen_, asked_;
    juce::String access_, refresh_, challenge_, redirect_, nonce_, client_, code_;
    juce::StreamingSocket socket_;
    int port_ = 0;
};

} // namespace pd::test
