#include "Mcp.h"
#include "../ui/Version.h"
#include <juce_cryptography/juce_cryptography.h>

namespace pd::net
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

/** 진행 중인 연결을 Canceller 에 알려 둔다. */
struct Watched
{
    Watched (Canceller* c, juce::WebInputStream& s) : canceller (c)
    {
        if (canceller != nullptr)
        {
            const juce::ScopedLock sl (canceller->lock_);
            canceller->current_ = &s;
            if (canceller->cancelled_)
                s.cancel();
        }
    }
    ~Watched()
    {
        if (canceller != nullptr)
        {
            const juce::ScopedLock sl (canceller->lock_);
            canceller->current_ = nullptr;
        }
    }
    Canceller* const canceller;
};

void Canceller::cancel()
{
    const juce::ScopedLock sl (lock_);
    cancelled_ = true;
    if (current_ != nullptr)
        current_->cancel();
}

Response request (const juce::String& method, const juce::String& address, const juce::String& body, const juce::StringArray& headers,
                  Canceller* canceller, const std::function<bool (const juce::String&)>& enough)
{
    Response r;
    auto url = juce::URL::createWithoutParsing (address); // 서명이 붙은 주소를 한 글자도 바꾸지 않게
    const auto post = method == "POST";
    if (post)
        url = url.withPOSTData (body);
    juce::WebInputStream in (url, post);
    in.withExtraHeaders (headers.joinIntoString ("\r\n")).withConnectionTimeout (20000).withNumRedirectsToFollow (post ? 0 : 5).withCustomRequestCommand (method);
    const Watched watched (canceller, in);
    if (! in.connect (nullptr))
        return r;
    r.status = in.getStatusCode();
    r.headers = in.getResponseHeaders();
    juce::MemoryOutputStream out;
    char buffer[4096];
    while (out.getDataSize() < 8 * 1024 * 1024)
    {
        const auto n = in.read (buffer, sizeof buffer);
        if (n <= 0)
            break;
        out.write (buffer, (size_t) n);
        if (enough != nullptr && enough (out.toUTF8()))
            break;
    }
    r.body = out.toUTF8();
    return r;
}

std::pair<int, juce::int64> download (const juce::String& address, const juce::File& to, Canceller* canceller)
{
    juce::WebInputStream in (juce::URL::createWithoutParsing (address), false);
    in.withConnectionTimeout (20000).withNumRedirectsToFollow (5);
    const Watched watched (canceller, in);
    if (! in.connect (nullptr))
        return { 0, 0 };
    const auto status = in.getStatusCode();
    to.deleteFile(); // 있던 파일 뒤에 이어 쓰지 않게
    juce::FileOutputStream out (to);
    if (status >= 400 || ! out.openedOk())
        return { status, 0 };
    juce::int64 got = 0;
    juce::HeapBlock<char> buffer (65536);
    for (;;)
    {
        const auto n = in.read (buffer, 65536);
        if (n <= 0)
            break;
        if (! out.write (buffer, (size_t) n))
            return { status, 0 }; // 자리가 없다
        got += n;
    }
    // 중간에 끊긴 파일을 다 받은 것으로 치지 않는다
    const auto expected = in.getTotalLength();
    const auto whole = (canceller == nullptr || ! canceller->cancelled()) && (expected <= 0 || got >= expected);
    return { status, whole ? got : 0 };
}

static juce::String escape (const juce::String& s) { return juce::URL::addEscapeChars (s, true); }

static juce::String form (std::initializer_list<std::pair<const char*, juce::String>> fields)
{
    juce::StringArray out;
    for (const auto& [name, value] : fields)
        if (value.isNotEmpty())
            out.add (juce::String (name) + "=" + escape (value));
    return out.joinIntoString ("&");
}

static juce::String base64Url (const void* data, size_t size)
{
    return juce::Base64::toBase64 (data, size).replaceCharacters ("+/", "-_").removeCharacters ("=");
}

/** 짐작할 수 없는 글 (운영체제의 난수). */
static juce::String secret()
{
    juce::uint8 bytes[32] = {};
    juce::FileInputStream random (juce::File ("/dev/urandom"));
    if (! random.openedOk() || random.read (bytes, sizeof bytes) != (int) sizeof bytes)
    {
        // 윈도우 등: 판마다 다른 값들을 섞어 해시한다
        juce::MemoryOutputStream mix;
        for (int i = 0; i < 4; ++i)
            mix << juce::Uuid().toString();
        mix << juce::Time::getHighResolutionTicks();
        const auto hash = juce::SHA256 (mix.getData(), mix.getDataSize()).getRawData();
        memcpy (bytes, hash.getData(), juce::jmin (sizeof bytes, hash.getSize()));
    }
    return base64Url (bytes, sizeof bytes);
}

static juce::String queryValue (const juce::String& address, const juce::String& name)
{
    for (const auto& part : juce::StringArray::fromTokens (address.fromFirstOccurrenceOf ("?", false, false).upToFirstOccurrenceOf ("#", false, false), "&", {}))
        if (part.upToFirstOccurrenceOf ("=", false, false) == name)
            return juce::URL::removeEscapeChars (part.fromFirstOccurrenceOf ("=", false, false));
    return {};
}

static bool isSecure (const juce::String& address)
{
    return address.startsWith ("https://") || address.startsWith ("http://127.0.0.1:"); // 뒤의 것은 이 기기 안 (시험)
}

static constexpr juce::int64 signInLife = 10 * 60 * 1000; // 로그인 창을 열고 이만큼 안에 돌아와야 한다

//==============================================================================
Account::Account (juce::String resource, juce::File store, Canceller* c) : resource_ (std::move (resource)), store_ (std::move (store)), canceller_ (c)
{
    const auto v = juce::JSON::parse (store_.loadFileAsString());
    if (v["resource"].toString() != resource_)
        return;
    authorizeUrl_ = v["authorize"].toString();
    tokenUrl_ = v["token"].toString();
    registerUrl_ = v["register"].toString();
    scope_ = v["scope"].toString();
    clientId_ = v["client"].toString();
    clientSecret_ = v["clientSecret"].toString();
    redirect_ = v["redirect"].toString();
    access_ = v["access"].toString();
    refresh_ = v["refresh"].toString();
    expiresAt_ = (juce::int64) v["expires"];
    connected_ = access_.isNotEmpty();
    startedAt_ = (juce::int64) v["startedAt"];
    if (juce::isPositiveAndBelow (juce::Time::currentTimeMillis() - startedAt_, signInLife))
    {
        verifier_ = v["verifier"].toString();
        state_ = v["state"].toString();
    }
}

void Account::save() const
{
    auto* o = new juce::DynamicObject();
    const juce::var v (o);
    o->setProperty ("resource", resource_);
    o->setProperty ("authorize", authorizeUrl_);
    o->setProperty ("token", tokenUrl_);
    o->setProperty ("register", registerUrl_);
    o->setProperty ("scope", scope_);
    o->setProperty ("client", clientId_);
    o->setProperty ("clientSecret", clientSecret_);
    o->setProperty ("redirect", redirect_);
    o->setProperty ("access", access_);
    o->setProperty ("refresh", refresh_);
    o->setProperty ("expires", expiresAt_);
    if (state_.isNotEmpty())
    {
        o->setProperty ("state", state_);
        o->setProperty ("verifier", verifier_);
        o->setProperty ("startedAt", startedAt_);
    }
    store_.getParentDirectory().createDirectory();
    store_.replaceWithText (juce::JSON::toString (v));
}

juce::String Account::redirect() const
{
    const juce::ScopedLock sl (lock_);
    return redirect_;
}

void Account::forget()
{
    const juce::ScopedLock sl (lock_);
    access_ = refresh_ = verifier_ = state_ = {};
    expiresAt_ = 0;
    connected_ = false;
    save(); // 등록한 앱 번호는 남긴다: 다시 연결할 때 새로 등록하지 않게
}

bool Account::discover (juce::String& error)
{
    const auto origin = resource_.upToFirstOccurrenceOf ("/", false, false) + "//"
                        + resource_.fromFirstOccurrenceOf ("//", false, false).upToFirstOccurrenceOf ("/", false, false);
    const auto info = request ("GET", origin + "/.well-known/oauth-protected-resource", {}, {}, canceller_);
    if (info.status == 0)
    {
        error = u8 ("인터넷 연결을 확인해 주세요");
        return false;
    }
    const auto described = info.json();
    auto server = described["authorization_servers"][0].toString();
    if (server.isEmpty())
        server = origin;
    juce::StringArray scopes;
    if (auto* list = described["scopes_supported"].getArray())
        for (const auto& s : *list)
            scopes.add (s.toString());
    scope_ = scopes.joinIntoString (" ");

    const auto about = request ("GET", server.trimCharactersAtEnd ("/") + "/.well-known/oauth-authorization-server", {}, {}, canceller_).json();
    authorizeUrl_ = about["authorization_endpoint"].toString();
    tokenUrl_ = about["token_endpoint"].toString();
    registerUrl_ = about["registration_endpoint"].toString();
    const auto fine = isSecure (authorizeUrl_) && isSecure (tokenUrl_) && isSecure (registerUrl_);
    if (! fine)
        error = u8 ("로그인 주소를 받지 못했어요. 잠시 뒤에 다시 해 주세요");
    return fine;
}

bool Account::registerClient (const juce::StringArray& redirects, juce::String& error)
{
    // 돌아올 주소를 모두 알리고, 받아 주지 않으면 하나씩 다시
    juce::Array<juce::StringArray> attempts { redirects };
    for (const auto& r : redirects)
        attempts.addIfNotAlreadyThere (juce::StringArray (r));

    for (const auto& attempt : attempts)
    {
        auto* o = new juce::DynamicObject();
        const juce::var v (o);
        juce::Array<juce::var> uris, grants { "authorization_code", "refresh_token" }, responses { "code" };
        for (const auto& r : attempt)
            uris.add (r);
        o->setProperty ("client_name", "Pulse");
        o->setProperty ("redirect_uris", uris);
        o->setProperty ("grant_types", grants);
        o->setProperty ("response_types", responses);
        o->setProperty ("token_endpoint_auth_method", "none");
        if (scope_.isNotEmpty())
            o->setProperty ("scope", scope_);
        const auto r = request ("POST", registerUrl_, juce::JSON::toString (v, true), { "Content-Type: application/json", "Accept: application/json" }, canceller_);
        const auto json = r.json();
        if (r.ok() && json["client_id"].toString().isNotEmpty())
        {
            clientId_ = json["client_id"].toString();
            clientSecret_ = json["client_secret"].toString();
            redirect_ = attempt[0];
            return true;
        }
        if (r.status == 0)
        {
            error = u8 ("인터넷 연결을 확인해 주세요");
            return false;
        }
        error = json["error_description"].toString();
        if (error.isEmpty())
            error = u8 ("이 앱을 등록하지 못했어요") + " (HTTP " + juce::String (r.status) + ")";
    }
    return false;
}

juce::String Account::begin (const juce::StringArray& redirects, juce::String& error, bool fresh)
{
    const juce::ScopedLock sl (lock_);
    error = {};
    if (fresh)
        clientId_ = clientSecret_ = {};
    if (redirects.isEmpty() || ! discover (error))
        return {};
    if (clientId_.isEmpty() || ! redirects.contains (redirect_))
        if (! registerClient (redirects, error))
            return {};
    verifier_ = secret();
    state_ = secret();
    startedAt_ = juce::Time::currentTimeMillis();
    save();
    const auto hash = juce::SHA256 (verifier_.toRawUTF8(), verifier_.getNumBytesAsUTF8()).getRawData();
    return authorizeUrl_ + (authorizeUrl_.containsChar ('?') ? "&" : "?")
           + form ({ { "response_type", "code" }, { "client_id", clientId_ }, { "redirect_uri", redirect_ }, { "scope", scope_ },
                     { "state", state_ }, { "code_challenge", base64Url (hash.getData(), hash.getSize()) },
                     { "code_challenge_method", "S256" }, { "resource", resource_ } });
}

bool Account::takeTokens (const juce::var& json)
{
    const auto access = json["access_token"].toString();
    if (access.isEmpty())
        return false;
    access_ = access;
    if (const auto refresh = json["refresh_token"].toString(); refresh.isNotEmpty())
        refresh_ = refresh;
    const auto seconds = (juce::int64) json["expires_in"];
    expiresAt_ = seconds > 0 ? juce::Time::currentTimeMillis() + seconds * 1000 : 0;
    connected_ = true;
    save();
    return true;
}

bool Account::finish (const juce::String& address, juce::String& error)
{
    const juce::ScopedLock sl (lock_);
    error = {};
    // 우리가 시작한 연결에 대한 답인지 (남이 보낸 주소로 남의 계정에 붙지 않게)
    if (state_.isEmpty() || queryValue (address, "state") != state_)
    {
        error = u8 ("이 앱에서 시작한 연결이 아니에요. 다시 연결해 주세요");
        return false;
    }
    const auto verifier = std::exchange (verifier_, {});
    state_ = {};
    save();
    if (const auto refused = queryValue (address, "error"); refused.isNotEmpty())
    {
        error = refused == "access_denied" ? u8 ("연결을 취소했어요") : u8 ("연결하지 못했어요: ") + refused;
        return false;
    }
    const auto r = request ("POST", tokenUrl_,
                            form ({ { "grant_type", "authorization_code" }, { "code", queryValue (address, "code") }, { "redirect_uri", redirect_ },
                                    { "client_id", clientId_ }, { "client_secret", clientSecret_ }, { "code_verifier", verifier }, { "resource", resource_ } }),
                            { "Content-Type: application/x-www-form-urlencoded", "Accept: application/json" }, canceller_);
    if (r.ok() && takeTokens (r.json()))
        return true;
    forgetClientIfUnknown (r);
    error = r.status == 0 ? u8 ("인터넷 연결을 확인해 주세요") : u8 ("연결을 마치지 못했어요. 다시 해 주세요") + " (HTTP " + juce::String (r.status) + ")";
    return false;
}

/** 서버가 우리 앱의 등록을 잊었으면 다음에 새로 등록한다. */
void Account::forgetClientIfUnknown (const Response& r)
{
    if (r.json()["error"].toString() != "invalid_client")
        return;
    clientId_ = clientSecret_ = {};
    save();
}

juce::String Account::token (bool forceRefresh)
{
    const juce::ScopedLock sl (lock_);
    const auto soon = expiresAt_ > 0 && juce::Time::currentTimeMillis() > expiresAt_ - 60000;
    if (access_.isEmpty() || (! soon && ! forceRefresh))
        return access_;
    if (refresh_.isNotEmpty())
    {
        const auto r = request ("POST", tokenUrl_,
                                form ({ { "grant_type", "refresh_token" }, { "refresh_token", refresh_ }, { "client_id", clientId_ },
                                        { "client_secret", clientSecret_ }, { "resource", resource_ } }),
                                { "Content-Type: application/x-www-form-urlencoded", "Accept: application/json" }, canceller_);
        if (r.ok() && takeTokens (r.json()))
            return access_;
        if (r.status == 0 || r.status >= 500)
            return access_; // 잠깐의 문제: 로그인은 그대로 두고 다음에 다시
        forgetClientIfUnknown (r);
    }
    access_ = refresh_ = {};
    connected_ = false;
    save();
    return {};
}

//==============================================================================
LoopbackListener::LoopbackListener() : juce::Thread ("Sign-in callback")
{
    // 등록한 주소가 다음에도 같도록 늘 같은 문부터 써 본다
    for (int port = 47811; port < 47821 && port_ == 0; ++port)
        if (socket_.createListener (port, "127.0.0.1"))
            port_ = port;
    if (port_ != 0)
        startThread();
}

LoopbackListener::~LoopbackListener()
{
    signalThreadShouldExit();
    socket_.close();
    stopThread (3000);
}

juce::String LoopbackListener::address() const
{
    return port_ == 0 ? juce::String() : "http://127.0.0.1:" + juce::String (port_) + "/callback";
}

void LoopbackListener::run()
{
    while (! threadShouldExit())
    {
        const std::unique_ptr<juce::StreamingSocket> client (socket_.waitForNextConnection());
        if (client == nullptr)
        {
            if (! threadShouldExit())
                wait (50);
            continue;
        }
        juce::String head;
        while (! threadShouldExit() && ! head.contains ("\r\n\r\n") && head.length() < 16384 && client->waitUntilReady (true, 3000) == 1)
        {
            char buffer[2048];
            const auto n = client->read (buffer, sizeof buffer, false);
            if (n <= 0)
                break;
            head << juce::String::fromUTF8 (buffer, n);
        }
        const auto path = head.upToFirstOccurrenceOf ("\r\n", false, false).fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
        const auto ours = path.startsWith ("/callback?");
        const auto page = u8 ("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'><title>Pulse</title>"
                              "<p style='font:18px sans-serif;margin:15vh auto;max-width:22em;text-align:center'>")
                          + (ours ? u8 ("이 창을 닫고 Pulse로 돌아가세요.") : u8 ("없는 주소예요.")) + "</p>";
        const auto answer = juce::String (ours ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found")
                            + "\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: " + juce::String ((int) page.getNumBytesAsUTF8()) + "\r\n\r\n" + page;
        client->write (answer.toRawUTF8(), (int) answer.getNumBytesAsUTF8());
        client->close();
        if (ours && onRedirect != nullptr)
            onRedirect (address() + path.fromFirstOccurrenceOf ("/callback", false, false));
    }
}

//==============================================================================
juce::var findAnswer (const juce::String& body, int id)
{
    const auto matches = [id] (const juce::var& v) { return v.isObject() && v.hasProperty ("id") && (int) v["id"] == id; };
    if (const auto whole = juce::JSON::parse (body); matches (whole))
        return whole;
    juce::String data;
    for (const auto& raw : juce::StringArray::fromLines (body + "\n\n"))
    {
        const auto line = raw.trimCharactersAtEnd ("\r");
        if (line.startsWith ("data:"))
            data << (data.isEmpty() ? "" : "\n") << line.substring (5).trimStart();
        else if (line.isEmpty() && data.isNotEmpty())
        {
            if (const auto v = juce::JSON::parse (data); matches (v))
                return v;
            data = {};
        }
    }
    return {};
}

juce::var McpClient::rpc (const juce::String& method, const juce::var& params, bool expectAnswer, Result& result)
{
    const auto id = nextId_++;
    auto* o = new juce::DynamicObject();
    const juce::var message (o);
    o->setProperty ("jsonrpc", "2.0");
    if (expectAnswer)
        o->setProperty ("id", id);
    o->setProperty ("method", method);
    if (! params.isVoid())
        o->setProperty ("params", params);
    const auto body = juce::JSON::toString (message, true);

    for (int attempt = 0; attempt < 2; ++attempt)
    {
        const auto token = account_.token (attempt > 0);
        if (token.isEmpty())
            break;
        juce::StringArray headers { "Content-Type: application/json", "Accept: application/json, text/event-stream", "Authorization: Bearer " + token };
        if (ready_)
            headers.add ("MCP-Protocol-Version: " + protocol_);
        if (session_.isNotEmpty())
            headers.add ("Mcp-Session-Id: " + session_);
        std::function<bool (const juce::String&)> enough;
        if (expectAnswer)
            enough = [id] (const juce::String& soFar) { return ! findAnswer (soFar, id).isVoid(); };
        const auto r = request ("POST", address_, body, headers, canceller_, enough);
        if (r.status == 401)
            continue; // 토큰이 끝났다: 새로 받아 한 번 더
        if (const auto s = r.headers["Mcp-Session-Id"]; s.isNotEmpty())
            session_ = s;
        if (r.status == 0)
            result.error = u8 ("인터넷 연결을 확인해 주세요");
        else if (r.status == 404 && session_.isNotEmpty())
            result.error = "session"; // 서버가 이 연결을 잊었다 (call 이 처음부터 다시 한다)
        else if (r.status == 429)
            result.error = u8 ("요청이 너무 많아요. 잠시 뒤에 다시 해 주세요");
        else if (! r.ok())
            result.error = u8 ("서버가 답하지 못했어요") + " (HTTP " + juce::String (r.status) + ")";
        if (! result.ok() || ! expectAnswer)
            return {};
        const auto answer = findAnswer (r.body, id);
        if (answer.isVoid())
            result.error = u8 ("서버의 답을 읽지 못했어요");
        else if (answer["error"].isObject())
            result.error = answer["error"]["message"].toString();
        return answer["result"];
    }
    result.signInAgain = true;
    result.error = u8 ("다시 로그인해 주세요");
    return {};
}

bool McpClient::initialise (Result& result)
{
    if (ready_)
        return true;
    session_ = {};
    auto* info = new juce::DynamicObject();
    info->setProperty ("name", "Pulse");
    info->setProperty ("version", juce::String (appVersion));
    auto* params = new juce::DynamicObject();
    const juce::var p (params);
    params->setProperty ("protocolVersion", protocol_);
    params->setProperty ("capabilities", juce::var (new juce::DynamicObject()));
    params->setProperty ("clientInfo", juce::var (info));
    const auto answer = rpc ("initialize", p, true, result);
    if (! result.ok())
        return false;
    if (const auto v = answer["protocolVersion"].toString(); v.isNotEmpty())
        protocol_ = v;
    ready_ = true;
    rpc ("notifications/initialized", {}, false, result);
    result.error = {}; // 알림에는 답이 없어도 된다
    return true;
}

McpClient::Result McpClient::call (const juce::String& tool, const juce::var& arguments)
{
    for (int attempt = 0;; ++attempt)
    {
        Result result;
        if (! initialise (result))
            return result;
        auto* o = new juce::DynamicObject();
        const juce::var params (o);
        o->setProperty ("name", tool);
        o->setProperty ("arguments", arguments);
        const auto answer = rpc ("tools/call", params, true, result);
        if (result.error == "session")
        {
            ready_ = false;
            if (attempt == 0)
                continue;
            result.error = u8 ("서버와 이어지지 않아요. 잠시 뒤에 다시 해 주세요");
        }
        if (! result.ok())
            return result;
        juce::StringArray texts;
        if (auto* parts = answer["content"].getArray())
            for (const auto& part : *parts)
                if (const auto type = part["type"].toString(); type == "text")
                    texts.add (part["text"].toString());
                else if (type == "resource_link")
                    texts.add (part["uri"].toString());
        result.text = texts.joinIntoString ("\n");
        result.structured = answer["structuredContent"];
        if ((bool) answer["isError"])
            result.error = result.text.isNotEmpty() ? result.text : u8 ("알 수 없는 문제가 생겼어요");
        return result;
    }
}

} // namespace pd::net
