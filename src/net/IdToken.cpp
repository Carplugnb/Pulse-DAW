#include "IdToken.h"
#include <juce_cryptography/juce_cryptography.h>

namespace pd::net
{

juce::MemoryBlock fromBase64Url (const juce::String& text)
{
    auto t = text.trimCharactersAtEnd ("=").replaceCharacters ("-_", "+/");
    while (t.length() % 4 != 0)
        t << "=";
    juce::MemoryOutputStream out;
    return juce::Base64::convertFromBase64 (out, t) ? out.getMemoryBlock() : juce::MemoryBlock();
}

static juce::var part (const juce::String& token, int i)
{
    const auto data = fromBase64Url (juce::StringArray::fromTokens (token, ".", {})[i]);
    return juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (data.getData()), (int) data.getSize()));
}

IdToken IdToken::read (const juce::String& token)
{
    IdToken t;
    const auto body = part (token, 1);
    t.key = part (token, 0)["kid"].toString();
    t.issuer = body["iss"].toString();
    t.subject = body["sub"].toString();
    t.email = body["email"].toString();
    t.nonce = body["nonce"].toString();
    t.expires = (juce::int64) body["exp"];
    if (const auto* many = body["aud"].getArray())
        for (const auto& a : *many)
            t.audience.add (a.toString());
    else if (body["aud"].isString())
        t.audience.add (body["aud"].toString());
    t.readable = t.subject.isNotEmpty() && t.issuer.isNotEmpty();
    return t;
}

/** 큰 자리부터 적힌 수 */
static juce::BigInteger number (const juce::MemoryBlock& data)
{
    juce::MemoryBlock turned (data);
    std::reverse (static_cast<char*> (turned.getData()), static_cast<char*> (turned.getData()) + turned.getSize());
    juce::BigInteger n;
    n.loadFromMemoryBlock (turned);
    return n;
}

bool IdToken::isSigned (const juce::String& token, const juce::var& keys)
{
    const auto pieces = juce::StringArray::fromTokens (token, ".", {});
    const auto head = part (token, 0);
    const auto* list = keys["keys"].getArray();
    if (pieces.size() != 3 || head["alg"].toString() != "RS256" || list == nullptr)
        return false;
    const auto signature = fromBase64Url (pieces[2]);
    const auto signedText = pieces[0] + "." + pieces[1];
    const auto hash = juce::SHA256 (signedText.toRawUTF8(), signedText.getNumBytesAsUTF8()).getRawData();

    for (const auto& k : *list)
    {
        if (k["kty"].toString() != "RSA" || (head["kid"].toString().isNotEmpty() && k["kid"].toString() != head["kid"].toString()))
            continue;
        const auto modulus = fromBase64Url (k["n"].toString());
        const auto n = number (modulus), e = number (fromBase64Url (k["e"].toString()));
        auto value = number (signature);
        if (n.getHighestBit() < 2047 || e < juce::BigInteger (3) || signature.getSize() != modulus.getSize() || value >= n)
            continue;
        value.exponentModulo (e, n);

        // 풀면 이 모양이어야 한다 (PKCS#1 v1.5): 00 01 FF… 00, SHA-256 이라는 표시, 해시
        static constexpr juce::uint8 mark[] = { 0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00, 0x04, 0x20 };
        const auto size = modulus.getSize(), tail = sizeof mark + hash.getSize();
        juce::MemoryBlock expected (size);
        auto* x = static_cast<juce::uint8*> (expected.getData());
        std::fill (x, x + size, (juce::uint8) 0xff);
        x[0] = 0;
        x[1] = 1;
        x[size - tail - 1] = 0;
        std::copy (std::begin (mark), std::end (mark), x + size - tail);
        memcpy (x + size - hash.getSize(), hash.getData(), hash.getSize());
        if (value == number (expected))
            return true;
    }
    return false;
}

} // namespace pd::net
