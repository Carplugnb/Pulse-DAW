#pragma once
#include <juce_core/juce_core.h>

/** JSON 을 짓는 작은 도구 (src/ai 안에서) */
namespace pd::ai
{
/** {"a": 1, …} */
inline juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* o = new juce::DynamicObject();
    const juce::var holder (o);
    for (const auto& [name, value] : fields)
        o->setProperty (name, value);
    return holder;
}
inline juce::var list (std::initializer_list<juce::var> items) { return juce::Array<juce::var> (items); }
/** 있는 것에 하나 더 */
inline void put (const juce::var& to, const char* name, const juce::var& value) { to.getDynamicObject()->setProperty (name, value); }
/** 비어 있지도, null 도 아니다 */
inline bool given (const juce::var& v) { return ! v.isVoid() && ! v.isUndefined(); }
} // namespace pd::ai
