#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace pd
{

/** 플러그인이 준 글자의 숫자가 소수점 아래로 길게 늘어지면 (80.0000000 · 0.000499534 secs) 뜻이 있는 세 자리만 남긴다. 두 자리까지는 그대로 둔다 */
inline juce::String tidyNumbers (const juce::String& text)
{
    const auto in = text.toStdString();
    const auto digit = [&in] (size_t i) { return i < in.size() && in[i] >= '0' && in[i] <= '9'; };
    const auto runFrom = [&digit] (size_t i) { while (digit (i)) ++i; return i; };
    std::string out;
    for (size_t i = 0; i < in.size();)
    {
        if (! digit (i))
        {
            out += in[i++];
            continue;
        }
        const auto point = runFrom (i);
        const auto end = point < in.size() && in[point] == '.' ? runFrom (point + 1) : point;
        const auto next = end < in.size() ? in[end] : ' ';
        // 1.2.345 같은 판 번호와 1.234e-05 는 건드리지 않는다
        if (end < point + 4 || next == '.' || next == 'e' || next == 'E' || (i >= 2 && in[i - 1] == '.' && digit (i - 2)))
        {
            out.append (in, i, juce::jmax (end, i + 1) - i);
            i = juce::jmax (end, i + 1);
            continue;
        }
        const auto value = juce::String (in.substr (i, end - i)).getDoubleValue();
        auto places = 3 - (int) (point - i);
        if (value < 1.0)
        {
            auto first = point + 1;
            while (first < end && in[first] == '0')
                ++first;
            places = first == end ? 0 : (int) (first - point) + 2;
        }
        auto shown = places > 0 ? juce::String (value, places) : juce::String ((juce::int64) std::llround (value));
        if (shown.containsChar ('.'))
            shown = shown.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        if (shown == "0" && ! out.empty() && out.back() == '-')
            out.pop_back();
        out += shown.toStdString();
        i = end;
    }
    return juce::String::fromUTF8 (out.c_str());
}

/** 손잡이 아래에 보일 지금 값 */
inline juce::String valueText (tracktion::AutomatableParameter& p) { return tidyNumbers (p.getCurrentValueAsString()); }

} // namespace pd
