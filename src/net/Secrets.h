#pragma once
#include <juce_core/juce_core.h>

namespace pd::net
{
/** 주소와 머리글에 그대로 넣을 수 있는 base64 (채움 없이) */
juce::String base64Url (const void* data, size_t size);
/** 짐작할 수 없는 글: 운영체제의 난수 32바이트 (43글자) */
juce::String randomSecret();
/** 글의 SHA-256 을 base64Url 로 */
juce::String hashed (const juce::String& text);
/** 두 글이 같은지. 어디까지 맞았는지가 걸린 시간에 드러나지 않게 */
bool sameSecret (const juce::String& a, const juce::String& b);
} // namespace pd::net
