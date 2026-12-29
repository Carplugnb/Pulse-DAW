#pragma once

#include "Minds.h"

/** ChatGPT 로 로그인해서 그 사람의 요금제로 말을 나눈다 (OpenAI 의 Sign in with ChatGPT).
    이 기기에서 도는 오픈소스 앱에 열려 있는 길이다: developers.openai.com/siwc/token-sharing-open-source
    파는 앱은 OpenAI 에 따로 신청해야 한다 (src/Edition.h 의 PULSE_CHATGPT_PLAN).

    앱에 심어 둔 비밀은 없다. 처음 로그인할 때 그 사람 앞으로 앱이 하나 등록되고, 받은 번호와 토큰은 잠가서 이 기기에만 둔다.
    기다리는 함수(finish · token · signOut)는 뒤의 스레드에서. */
namespace pd::ai::plan
{

/** 잠가 두는 것 */
struct Saved
{
    juce::String host;     // 이 기기의 표시 (urn:uuid:…). 로그아웃해도 그대로 둔다
    juce::String client;   // 이 사람 앞으로 등록된 번호. 로그아웃해도 그대로 둔다
    juce::String subject, email;
    juce::String identity, access, refresh, scope;
    juce::int64 expires = 0; // access 가 끝나는 때 (ms)

    /** 로그인했고, 요금제를 써도 된다고 했다 */
    bool mayAsk() const;
    juce::var json() const;
    static Saved from (const juce::var&);
};

/** 서버의 자리 (시험은 이 기기 안의 흉내로) */
struct Places
{
    juce::String issuer { "https://auth.openai.com" };
    juce::String authorize { issuer + "/api/accounts/authorize" }, token { issuer + "/api/accounts/oauth/token" }, revoke { issuer + "/api/accounts/oauth/revoke" },
                 keys { issuer + "/.well-known/jwks.json" }, resource { "https://api.openai.com/v1" };
    /** 흉내 서버: 모두 이 주소 밑에 있다 */
    static Places under (const juce::String& base);
};

/** 브라우저에 가 있는 동안의 것. 안드로이드가 그 사이 앱을 끄면 처음부터 다시 한다 */
struct Attempt
{
    juce::String address;  // 브라우저로 열 주소
    juce::String redirect, state, nonce, verifier;
};

/** another: 다른 계정으로 (새로 등록한다). 아니면 앞에 쓰던 계정으로 */
Attempt begin (Saved&, const Places&, const juce::String& redirect, bool another);
/** 돌아온 주소로 마무리한다. 안 되면 까닭(사람에게 보일 말). 우리가 시작한 것이 아니면 "?" */
juce::String finish (Saved&, const Places&, const Attempt&, const juce::String& address, net::Stopper&);
/** 부를 때 쓸 토큰. 곧 끝나거나 renew 면 새로 받는다 (changed: saved 를 다시 잠가 둘 것). 안 되면 빈 글자와 trouble */
juce::String token (Saved&, const Places&, bool renew, bool& changed, Trouble&, net::Stopper&);
/** 토큰을 거두어 달라고 하고 잊는다. 거두지 못했으면 false (토큰은 어쨌든 잊는다) */
bool signOut (Saved&, const Places&, net::Stopper&);

} // namespace pd::ai::plan
