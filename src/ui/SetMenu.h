#pragma once

#include "../engine/TrackSets.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace pd
{

/** 세트(src/engine/TrackSets.h)를 갈래마다 하위 메뉴로 */
inline void fillSetMenu (juce::PopupMenu& menu, std::function<void (const sets::Set&)> pick)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    juce::StringArray groups;
    std::map<juce::String, juce::PopupMenu> byGroup;
    for (const auto& s : sets::all())
    {
        groups.addIfNotAlreadyThere (u8 (s.group));
        byGroup[u8 (s.group)].addItem (u8 (s.name) + u8 (" — ") + u8 (s.what), [pick, &s] { pick (s); });
    }
    for (const auto& g : groups)
        menu.addSubMenu (g, byGroup[g]);
}

} // namespace pd
