#include "Secrets.h"
#include <juce_cryptography/juce_cryptography.h>

namespace pd::net
{

juce::String base64Url (const void* data, size_t size)
{
    return juce::Base64::toBase64 (data, size).replaceCharacters ("+/", "-_").removeCharacters ("=");
}

juce::String randomSecret()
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

juce::String hashed (const juce::String& text)
{
    const auto raw = juce::SHA256 (text.toUTF8()).getRawData();
    return base64Url (raw.getData(), raw.getSize());
}

bool sameSecret (const juce::String& a, const juce::String& b)
{
    const auto x = a.toStdString(), y = b.toStdString();
    unsigned different = x.size() == y.size() ? 0u : 1u;
    for (size_t i = 0; i < x.size(); ++i)
        different |= (unsigned) (unsigned char) x[i] ^ (unsigned) (unsigned char) (y.empty() ? 0 : y[i % y.size()]);
    return different == 0;
}

} // namespace pd::net
