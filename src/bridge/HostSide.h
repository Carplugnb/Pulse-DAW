#pragma once

#include <juce_core/juce_core.h>

/** 다른 앱(소스를 닫은 판의 Pulse)의 부탁으로 Windows 플러그인을 대신 돌려 주는 쪽 (안드로이드: HostService.java).
    같은 열쇠로 서명한 앱은 그냥 쓰고, 다른 앱은 사용자가 여기서 허락한 것만 쓴다. */
namespace pd::bridge::hostside
{
/** 써도 되는지 물어 온 앱 */
struct Asker
{
    juce::String package, signature;
    bool allowed = false;
};
juce::Array<Asker> askers();
void setAllowed (const juce::String& package, const juce::String& signature, bool);
/** 부탁한 앱이 써도 되나. 처음 보는 앱이면 물어 온 앱으로 적어 두고 false. */
bool ask (const juce::String& package, const juce::String& signature);
} // namespace pd::bridge::hostside
