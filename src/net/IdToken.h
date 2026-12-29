#pragma once
#include <juce_core/juce_core.h>

namespace pd::net
{

/** 로그인한 사람이 누구인지 적힌 표 (OpenID Connect 의 ID 토큰: 점으로 나눈 세 토막의 base64url) */
struct IdToken
{
    juce::String issuer, subject, email, nonce, key; // key: 서명한 열쇠의 이름 (kid)
    juce::StringArray audience;
    juce::int64 expires = 0;                         // 초
    bool readable = false;

    static IdToken read (const juce::String& token);
    /** 서버가 내놓은 열쇠 목록(JWKS) 가운데 이 토큰의 것으로 서명을 확인한다 (RS256) */
    static bool isSigned (const juce::String& token, const juce::var& keys);
};

/** base64url (채움이 있든 없든) → 바이트. 글이 아니면 빈 것 */
juce::MemoryBlock fromBase64Url (const juce::String&);

} // namespace pd::net
