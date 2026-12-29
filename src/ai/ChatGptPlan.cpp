#include "ChatGptPlan.h"
#include "Json.h"
#include "../net/IdToken.h"
#include "../net/Secrets.h"
#include <juce_cryptography/juce_cryptography.h>

namespace pd::ai::plan
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

static constexpr const char* fresh = "dynamic_agent_client";              // 아직 등록하지 않은 앱이 처음에 대는 이름
static constexpr const char* permission = "chatgpt.tokens.use.direct";    // 요금제를 써도 된다
static constexpr const char* scopes = "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct";

bool Saved::mayAsk() const { return (access.isNotEmpty() || refresh.isNotEmpty()) && juce::StringArray::fromTokens (scope, " ", {}).contains (permission); }

juce::var Saved::json() const
{
    return object ({ { "host", host }, { "client", client }, { "subject", subject }, { "email", email }, { "identity", identity },
                     { "access", access }, { "refresh", refresh }, { "scope", scope }, { "expires", expires } });
}

Saved Saved::from (const juce::var& v)
{
    Saved s;
    s.host = v["host"].toString();
    s.client = v["client"].toString();
    s.subject = v["subject"].toString();
    s.email = v["email"].toString();
    s.identity = v["identity"].toString();
    s.access = v["access"].toString();
    s.refresh = v["refresh"].toString();
    s.scope = v["scope"].toString();
    s.expires = (juce::int64) v["expires"];
    return s;
}

Places Places::under (const juce::String& base)
{
    Places p;
    p.issuer = base;
    p.authorize = base + "/authorize";
    p.token = base + "/token";
    p.revoke = base + "/revoke";
    p.keys = base + "/keys";
    return p;
}

Attempt begin (Saved& s, const Places& at, const juce::String& redirect, bool another)
{
    if (s.host.isEmpty())
        s.host = "urn:uuid:" + juce::Uuid().toDashedString().toLowerCase();
    if (another)
        s.client = s.subject = s.email = s.identity = {};

    Attempt a;
    a.redirect = redirect;
    a.state = net::randomSecret();
    a.nonce = net::randomSecret();
    a.verifier = net::randomSecret();
    const auto known = s.client.isNotEmpty();
    a.address = at.authorize + "?"
                + net::formBody ({ { "response_type", "code" }, { "client_id", known ? s.client : juce::String (fresh) }, { "agent_name_hint", known ? juce::String() : juce::String ("Pulse") },
                                   { "ext_agent_host_id", s.host }, { "redirect_uri", redirect }, { "scope", scopes }, { "resource", at.resource },
                                   { "state", a.state }, { "nonce", a.nonce }, { "code_challenge", net::hashed (a.verifier) }, { "code_challenge_method", "S256" },
                                   { "login_hint", known ? s.email : juce::String() },
                                   // 앞에서 요금제를 쓰는 것을 허락하지 않았으면 그 물음을 다시 보여 준다
                                   { "prompt", known && s.identity.isNotEmpty() && ! s.mayAsk() ? "consent" : "" } });
    return a;
}

/** 토큰을 받아 달라고 한다 */
static net::Reply ask (const Places& at, const juce::String& body, net::Stopper& stopper)
{
    net::Exchange x;
    x.method = "POST";
    x.address = at.token;
    x.headers = { "Content-Type: application/x-www-form-urlencoded", "Accept: application/json" };
    x.body = body;
    return net::exchange (x, stopper);
}

static bool take (Saved& s, const juce::var& v)
{
    const auto access = v["access_token"].toString();
    if (access.isEmpty())
        return false;
    s.access = access;
    s.expires = juce::Time::currentTimeMillis() + juce::jmax ((juce::int64) 60, (juce::int64) v["expires_in"]) * 1000;
    if (const auto r = v["refresh_token"].toString(); r.isNotEmpty())
        s.refresh = r; // 한 번 쓰면 새것으로 바뀐다
    if (const auto granted = v["scope"].toString(); granted.isNotEmpty())
        s.scope = granted;
    return true;
}

/** {"error": "invalid_grant"} · {"error": {"code": …}} */
static juce::String codeIn (const net::Reply& r)
{
    const auto v = r.json();
    for (const auto& c : { v["error"]["code"], v["detail"]["code"], v["error"], v["code"] })
        if (c.isString() && c.toString().isNotEmpty())
            return c.toString();
    return {};
}

juce::String finish (Saved& saved, const Places& at, const Attempt& a, const juce::String& address, net::Stopper& stopper)
{
    if (a.state.isEmpty() || ! net::sameSecret (net::valueIn (address, "state"), a.state))
        return "?";
    if (const auto refused = net::valueIn (address, "error"); refused.isNotEmpty())
        return refused == "access_denied" ? u8 ("로그인을 취소했어요") : u8 ("ChatGPT 가 로그인을 받아 주지 않았어요: ") + refused;

    auto s = saved;
    const auto issued = net::valueIn (address, "client_id");
    if (s.client.isEmpty() && (issued.isEmpty() || issued == fresh))
        return u8 ("앱을 등록하지 못했어요. 다시 해 주세요");
    if (s.client.isNotEmpty() && issued.isNotEmpty() && issued != s.client)
        return u8 ("다른 앱의 로그인이 돌아왔어요. 다시 해 주세요");
    if (s.client.isEmpty())
        s.client = issued;
    saved.client = s.client; // 토큰을 못 받아도 등록은 되어 있다: 다시 할 때 또 등록하지 않는다

    const auto r = ask (at, net::formBody ({ { "grant_type", "authorization_code" }, { "client_id", s.client }, { "code", net::valueIn (address, "code") },
                                             { "code_verifier", a.verifier }, { "redirect_uri", a.redirect }, { "resource", at.resource } }), stopper);
    if (r.status == 0)
        return u8 ("인터넷 연결을 확인해 주세요");
    const auto v = r.json();
    s.scope = net::valueIn (address, "scope");
    if (! r.ok() || ! take (s, v))
        return u8 ("로그인을 마치지 못했어요. 다시 해 주세요") + " (" + (codeIn (r).isNotEmpty() ? codeIn (r) : "HTTP " + juce::String (r.status)) + ")";

    // 누가 로그인했는지: OpenAI 가 서명한 것인지, 방금 우리가 부탁한 그 로그인인지
    s.identity = v["id_token"].toString();
    const auto who = net::IdToken::read (s.identity);
    net::Exchange x;
    x.address = at.keys;
    const auto keys = net::exchange (x, stopper);
    if (! keys.ok())
        return u8 ("로그인을 확인하지 못했어요. 인터넷을 확인하고 다시 해 주세요");
    if (! who.readable || who.issuer != at.issuer || ! who.audience.contains (s.client) || ! net::sameSecret (who.nonce, a.nonce)
        || who.expires * 1000 < juce::Time::currentTimeMillis() - 60000 || ! net::IdToken::isSigned (s.identity, keys.json()))
        return u8 ("로그인한 계정을 확인하지 못했어요. 다시 해 주세요");
    if (saved.subject.isNotEmpty() && saved.subject != who.subject)
        return u8 ("앞에 쓰던 계정이 아니에요. '다른 계정으로' 를 눌러 주세요");
    s.subject = who.subject;
    s.email = who.email;
    saved = s;
    return {};
}

juce::String token (Saved& s, const Places& at, bool renew, bool& changed, Trouble& trouble, net::Stopper& stopper)
{
    changed = false;
    const auto left = s.expires - juce::Time::currentTimeMillis();
    if (s.access.isNotEmpty() && ! renew && left > 5 * 60 * 1000)
        return s.access;
    if (s.refresh.isEmpty())
    {
        trouble = { Trouble::Kind::signIn };
        return {};
    }
    const auto r = ask (at, net::formBody ({ { "grant_type", "refresh_token" }, { "client_id", s.client }, { "refresh_token", s.refresh }, { "resource", at.resource } }), stopper);
    if (r.ok() && take (s, r.json()))
    {
        changed = true;
        return s.access;
    }
    if (r.status == 0 || r.status == 429 || r.status >= 500) // 잠깐의 문제: 로그인은 그대로 둔다
    {
        if (s.access.isNotEmpty() && ! renew && left > 0)
            return s.access;
        trouble = { r.status == 0 ? Trouble::Kind::offline : Trouble::Kind::busy, r.body.substring (0, 200) };
        return {};
    }
    s.access = s.refresh = {};
    changed = true;
    trouble = { Trouble::Kind::signIn, codeIn (r) };
    return {};
}

bool signOut (Saved& s, const Places& at, net::Stopper& stopper)
{
    auto gone = s.refresh.isEmpty();
    for (int attempt = 0; attempt < 2 && ! gone && ! stopper.stopped(); ++attempt)
    {
        net::Exchange x;
        x.method = "POST";
        x.address = at.revoke;
        x.headers = { "Content-Type: application/x-www-form-urlencoded" };
        x.body = net::formBody ({ { "token", s.refresh }, { "token_type_hint", "refresh_token" }, { "client_id", s.client } });
        gone = net::exchange (x, stopper).ok();
    }
    s.access = s.refresh = s.scope = s.identity = {};
    s.expires = 0;
    return gone;
}

} // namespace pd::ai::plan
