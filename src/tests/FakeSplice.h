#pragma once
#include "TestUtils.h"
#include "../net/SpliceCatalog.h"
#include <juce_cryptography/juce_cryptography.h>

namespace pd::test
{

/** Splice 공식 연결의 흉내: 같은 차례(찾기 → 등록 → 로그인 → 토큰 → 도구)와 같은 글 모양. 진짜 서버에는 가지 않는다. */
class FakeSplice : private juce::Thread
{
public:
    FakeSplice() : juce::Thread ("Fake Splice")
    {
        for (int p = 48211; p < 48260 && port_ == 0; ++p)
            if (socket_.createListener (p, "127.0.0.1"))
                port_ = p;
        writeSineWav (sound_.getFile(), 0.4, 220.0);
        startThread();
    }
    ~FakeSplice() override
    {
        signalThreadShouldExit();
        socket_.close();
        stopThread (3000);
    }

    juce::String base() const { return "http://127.0.0.1:" + juce::String (port_); }
    juce::String mcp() const { return base() + "/mcp"; }

    // 서버의 성격 (시험이 바꾼다)
    std::atomic<bool> refuseAppScheme { false }, refuseRefresh { false }, plainJson { false };
    std::atomic<int> registrations { 0 }, refreshes { 0 }, initialises { 0 }, calls { 0 }, downloads { 0 }, badRequests { 0 };
    /** 지금 토큰을 못 쓰게 한다 (시간이 지난 것처럼). */
    void expireToken() { const juce::ScopedLock sl (lock_); access_ = "expired-" + juce::Uuid().toString(); }
    /** 등록한 앱들을 잊는다. */
    void forgetClients() { const juce::ScopedLock sl (lock_); clients_.clear(); }
    /** 서버가 이어 둔 것을 잊는다 (다시 켜진 것처럼). */
    void forgetSessions() { const juce::ScopedLock sl (lock_); session_ = {}; }
    juce::String lastTool() const { const juce::ScopedLock sl (lock_); return tool_; }
    juce::var lastArguments() const { const juce::ScopedLock sl (lock_); return arguments_; }

    /** 브라우저에서 사용자가 로그인하고 허락한 셈 치고, 앱으로 돌아올 주소를 만든다. */
    juce::String approve (const juce::String& authorizeAddress)
    {
        const juce::ScopedLock sl (lock_);
        challenge_ = query (authorizeAddress, "code_challenge");
        redirect_ = query (authorizeAddress, "redirect_uri");
        if (! clients_.contains (query (authorizeAddress, "client_id")) || query (authorizeAddress, "code_challenge_method") != "S256" || query (authorizeAddress, "resource") != mcp())
            ++badRequests;
        code_ = "code-" + juce::Uuid().toString();
        return redirect_ + "?code=" + code_ + "&state=" + query (authorizeAddress, "state");
    }

    static juce::String query (const juce::String& address, const juce::String& name)
    {
        for (const auto& part : juce::StringArray::fromTokens (address.contains ("?") ? address.fromFirstOccurrenceOf ("?", false, false) : address, "&", {}))
            if (part.upToFirstOccurrenceOf ("=", false, false) == name)
                return juce::URL::removeEscapeChars (part.fromFirstOccurrenceOf ("=", false, false));
        return {};
    }

    /** 진짜 서버의 답과 같은 모양 (이름과 번호는 지어낸 것). */
    static juce::String page (int number)
    {
        if (number > 1)
            return "## Search results for: \"test\"\nShowing 1 of 11 total results\n\n### 11. PULSE_128_pad_last_Am.wav\nBPM: 128 | Key: a minor | Duration: 15.0s | Type: loop\n"
                   "**Pack:** Test Pack\n**Tags:** pad\n**Link:** https://splice.com/sounds/sample/11/last\n**Asset UUID:** 00000000-0000-0000-0000-000000000011\n";
        return "## Search results for: \"test\"\nShowing 10 of 11 total results\n\n"
               "### 1. PULSE_128_keys_warm_Am.wav\nBPM: 128 | Key: a minor | Duration: 7.5s | Type: loop\n**Pack:** Test Pack\n**Tags:** keys, chords, warm\n"
               "**Link:** https://splice.com/sounds/sample/01/warm\n**Asset UUID:** 00000000-0000-0000-0000-000000000001\n\n"
               "### 2. PULSE_kick_hard.wav\nDuration: 0.3s | Type: oneshot\n**Pack:** Test Pack\n**Tags:** drums, kicks\n"
               "**Link:** https://splice.com/sounds/sample/02/kick\n**Asset UUID:** 00000000-0000-0000-0000-000000000002\n\n"
               "### 3. PULSE_126_lead_C#.wav\nBPM: 126 | Key: c# | Duration: 15.2s | Type: loop\n**Pack:** Other. Pack\n**Tags:** synth, lead\n"
               "**Link:** https://splice.com/sounds/sample/03/lead\n**Asset UUID:** 00000000-0000-0000-0000-000000000003\n\n"
               "More results are available: call describe_a_sound again with the same arguments and page=2.\n\nNext steps you can offer the user: find_similar_sounds finds more.\n";
    }
    static juce::String compatible()
    {
        return "## Sounds that fit with your selection\nBest fit first\n\n### 1. PULSE_128_bass_Amin.wav\n**Fits at its original pitch** (a)\nBPM: 128 | Key: a minor | Duration: 15.0s | Type: loop\n"
               "**Pack:** Test Pack\n**Tags:** bass\n**Link:** https://splice.com/sounds/sample/21/bass\n**Asset UUID:** 00000000-0000-0000-0000-000000000021\n\n"
               "### 2. PULSE_125_bass_Gm.wav\n**Fits when pitched -3 semitones** (to e)\nBPM: 125 | Key: g minor | Duration: 15.4s | Type: loop\n"
               "**Pack:** Test Pack\n**Tags:** bass\n**Link:** https://splice.com/sounds/sample/22/bass\n**Asset UUID:** 00000000-0000-0000-0000-000000000022\n\n"
               "### 3. PULSE_124_bass_Dm.wav\n**Fits when pitched +2 semitones** (to e)\nBPM: 124 | Key: d minor | Duration: 7.7s | Type: loop\n"
               "**Pack:** Test Pack\n**Tags:** bass\n**Link:** https://splice.com/sounds/sample/23/bass\n**Asset UUID:** 00000000-0000-0000-0000-000000000023\n";
    }

private:
    struct Request
    {
        juce::String method, path, body;
        juce::StringPairArray headers;
    };

    void run() override
    {
        while (! threadShouldExit())
        {
            const std::unique_ptr<juce::StreamingSocket> client (socket_.waitForNextConnection());
            if (client == nullptr)
            {
                wait (20);
                continue;
            }
            Request r;
            if (read (*client, r))
                answer (*client, r);
            client->close();
        }
    }

    static bool read (juce::StreamingSocket& s, Request& r)
    {
        juce::MemoryOutputStream in;
        int headEnd = -1;
        size_t wanted = 0;
        while (s.waitUntilReady (true, 2000) == 1)
        {
            char buffer[4096];
            const auto n = s.read (buffer, sizeof buffer, false);
            if (n <= 0)
                break;
            in.write (buffer, (size_t) n);
            const juce::String all = in.toUTF8();
            if (headEnd < 0 && (headEnd = all.indexOf ("\r\n\r\n")) >= 0)
            {
                const auto lines = juce::StringArray::fromLines (all.substring (0, headEnd));
                r.method = lines[0].upToFirstOccurrenceOf (" ", false, false);
                r.path = lines[0].fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
                for (int i = 1; i < lines.size(); ++i)
                    r.headers.set (lines[i].upToFirstOccurrenceOf (":", false, false).trim(), lines[i].fromFirstOccurrenceOf (":", false, false).trim());
                wanted = (size_t) headEnd + 4 + (size_t) r.headers["Content-Length"].getIntValue();
            }
            if (headEnd >= 0 && in.getDataSize() >= wanted)
            {
                r.body = juce::String::fromUTF8 (static_cast<const char*> (in.getData()) + headEnd + 4, (int) (in.getDataSize() - (size_t) headEnd - 4));
                return true;
            }
        }
        return false;
    }

    static void send (juce::StreamingSocket& s, int status, const juce::String& type, const juce::MemoryBlock& body, const juce::String& extra = {})
    {
        const auto head = "HTTP/1.1 " + juce::String (status) + " X\r\nContent-Type: " + type + "\r\nConnection: close\r\nContent-Length: " + juce::String (body.getSize()) + "\r\n" + extra + "\r\n";
        s.write (head.toRawUTF8(), (int) head.getNumBytesAsUTF8());
        for (size_t at = 0; at < body.getSize();)
        {
            const auto n = s.write (static_cast<const char*> (body.getData()) + at, (int) juce::jmin ((size_t) 32768, body.getSize() - at));
            if (n <= 0)
                return;
            at += (size_t) n;
        }
    }
    static void send (juce::StreamingSocket& s, int status, const juce::String& type, const juce::String& body, const juce::String& extra = {})
    {
        send (s, status, type, juce::MemoryBlock (body.toRawUTF8(), body.getNumBytesAsUTF8()), extra);
    }

    static juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [name, value] : fields)
            o->setProperty (name, value);
        return juce::var (o);
    }

    void answer (juce::StreamingSocket& s, const Request& r)
    {
        const juce::ScopedLock sl (lock_);
        const juce::String json = "application/json";
        if (r.path == "/.well-known/oauth-protected-resource")
            return send (s, 200, json, juce::JSON::toString (object ({ { "resource", mcp() }, { "authorization_servers", juce::Array<juce::var> { base() } },
                                                                       { "scopes_supported", juce::Array<juce::var> { "openid", "offline_access" } } })));
        if (r.path == "/.well-known/oauth-authorization-server")
            return send (s, 200, json, juce::JSON::toString (object ({ { "authorization_endpoint", base() + "/oauth/authorize" }, { "token_endpoint", base() + "/oauth/token" },
                                                                       { "registration_endpoint", base() + "/oauth/register" } })));
        if (r.path == "/oauth/register")
        {
            const auto v = juce::JSON::parse (r.body);
            for (const auto& u : *v["redirect_uris"].getArray())
                if (refuseAppScheme && ! u.toString().startsWith ("http"))
                    return send (s, 400, json, "{\"error\":\"invalid_redirect_uri\",\"error_description\":\"redirect_uri not allowed\"}");
            ++registrations;
            clients_.add ("client-" + juce::String (registrations.load()));
            return send (s, 201, json, juce::JSON::toString (object ({ { "client_id", clients_[clients_.size() - 1] } })));
        }
        if (r.path == "/oauth/token")
            return token (s, r);
        if (r.path.startsWith ("/file/"))
        {
            ++downloads;
            juce::MemoryBlock wav;
            sound_.getFile().loadFileAsData (wav);
            return send (s, 200, "audio/wav", wav);
        }
        if (r.path == "/mcp")
            return tools (s, r);
        send (s, 404, "text/plain", "404 page not found");
    }

    void token (juce::StreamingSocket& s, const Request& r)
    {
        const auto grant = query (r.body, "grant_type");
        auto fine = clients_.contains (query (r.body, "client_id"));
        if (! fine)
            return send (s, 401, "application/json", "{\"error\":\"invalid_client\"}");
        if (grant == "authorization_code")
        {
            const auto verifier = query (r.body, "code_verifier");
            const auto hash = juce::SHA256 (verifier.toRawUTF8(), verifier.getNumBytesAsUTF8()).getRawData();
            const auto expected = juce::Base64::toBase64 (hash.getData(), hash.getSize()).replaceCharacters ("+/", "-_").removeCharacters ("=");
            fine = fine && query (r.body, "code") == code_ && query (r.body, "redirect_uri") == redirect_ && expected == challenge_ && verifier.length() >= 43;
            code_ = {}; // 한 번만
        }
        else
        {
            fine = fine && ! refuseRefresh && query (r.body, "refresh_token") == refresh_;
            refreshes += fine ? 1 : 0;
        }
        if (! fine)
            return send (s, 400, "application/json", "{\"error\":\"invalid_grant\"}");
        access_ = "access-" + juce::Uuid().toString();
        refresh_ = "refresh-" + juce::Uuid().toString();
        send (s, 200, "application/json", juce::JSON::toString (object ({ { "access_token", access_ }, { "refresh_token", refresh_ }, { "token_type", "Bearer" }, { "expires_in", 3600 } })));
    }

    void tools (juce::StreamingSocket& s, const Request& r)
    {
        if (r.headers["Authorization"] != "Bearer " + access_)
            return send (s, 401, "text/plain", "no bearer token");
        const auto v = juce::JSON::parse (r.body);
        const auto method = v["method"].toString();
        const auto reply = [&] (const juce::var& result, const juce::String& extra = {})
        {
            const auto text = juce::JSON::toString (object ({ { "jsonrpc", "2.0" }, { "id", v["id"] }, { "result", result } }), true);
            if (plainJson)
                send (s, 200, "application/json", text, extra);
            else
                send (s, 200, "text/event-stream", ": hello\n\nevent: message\ndata: {\"jsonrpc\":\"2.0\",\"method\":\"notifications/progress\"}\n\nevent: message\ndata: " + text + "\n\n", extra);
        };
        if (method == "initialize")
        {
            ++initialises;
            session_ = juce::Uuid().toString();
            return reply (object ({ { "protocolVersion", "2025-06-18" }, { "serverInfo", object ({ { "name", "fake" } }) } }), "Mcp-Session-Id: " + session_ + "\r\n");
        }
        if (r.headers["Mcp-Session-Id"] != session_ || session_.isEmpty())
            return send (s, 404, "text/plain", "session not found");
        if (r.headers["MCP-Protocol-Version"] != "2025-06-18")
            ++badRequests;
        if (method == "notifications/initialized")
            return send (s, 202, "text/plain", "");
        ++calls;
        tool_ = v["params"]["name"].toString();
        arguments_ = v["params"]["arguments"];
        juce::String text;
        auto failed = false;
        if (tool_ == "describe_a_sound")
            text = arguments_["query"].toString() == "nothing" ? juce::String ("## Search results for: \"nothing\"\nShowing 0 of 0 total results\n") : page (juce::jmax (1, (int) arguments_["page"]));
        else if (tool_ == "find_compatible_sounds" || tool_ == "find_similar_sounds")
        {
            text = compatible();
            if (auto* seeds = arguments_["seed_asset_uuids"].getArray())
                for (const auto& seed : *seeds)
                    if (const auto drums = seed.toString().endsWith ("02"); drums || seed.toString().endsWith ("99"))
                    {
                        failed = true;
                        text = drums ? "drums and percussion have no key, so sounds can't be fitted to them harmonically"
                                     : "a chosen sound has no compatibility data yet, so sounds that fit it can't be found; try another sound";
                    }
        }
        else if (tool_ == "download_asset")
        {
            failed = arguments_["asset_uuid"].toString().endsWith ("03");
            text = failed ? juce::String ("You do not have enough credits. See [plans](https://splice.com/plans)")
                          : "Ready: **PULSE.wav**\nPage: https://splice.com/sounds/sample/x\n[Download](" + base() + "/file/" + arguments_["asset_uuid"].toString() + "?sig=a%2Fb&x=1)\n";
        }
        reply (object ({ { "content", juce::Array<juce::var> { object ({ { "type", "text" }, { "text", text } }) } }, { "isError", failed } }));
    }

    juce::StreamingSocket socket_;
    int port_ = 0;
    juce::TemporaryFile sound_ { ".wav" };
    juce::CriticalSection lock_;
    juce::StringArray clients_;
    juce::String code_, challenge_, redirect_, access_, refresh_, session_, tool_;
    juce::var arguments_;
};

} // namespace pd::test
