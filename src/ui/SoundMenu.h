#pragma once

#include "AppSettings.h"
#include "../engine/Sounds.h"
#include "../plugins/drums/PulseDrums.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace pd
{

/** 순정 소리를 갈래별 하위 메뉴로 (트랙 만들기 · 트랙의 악기 바꾸기). choose 는 소리 id, 드럼은 "kit:<킷>" 을 받는다. */
inline void addSoundItems (juce::PopupMenu& m, const juce::String& current, std::function<void (const juce::String& id, const juce::String& name)> choose)
{
    const auto& bank = sounds::PatchBank::get();
    for (const auto& c : bank.categories())
    {
        juce::PopupMenu sub;
        bool here = false;
        for (const auto& p : bank.patches())
            if (p.category == c.id)
            {
                here = here || p.id == current;
                sub.addItem (p.name + " - " + p.about, true, p.id == current, [choose, id = p.id, name = p.name] { choose (id, name); });
            }
        m.addSubMenu (c.name, sub, true, nullptr, here);
    }
    juce::PopupMenu kits;
    bool here = false;
    for (const auto& k : drums::PulseDrumsProcessor::presets())
    {
        const auto id = "kit:" + juce::String::fromUTF8 (k.id);
        if (id.startsWith ("kit:synth"))
            continue;
        here = here || id == current;
        const auto name = juce::String::fromUTF8 (k.name) + juce::String::fromUTF8 (" 킷");
        kits.addItem (name, true, id == current, [choose, id, name] { choose (id, name); });
    }
    m.addSubMenu (juce::String::fromUTF8 ("드럼"), kits, true, nullptr, here);
}

/** 이 트랙이 쓰는 소리 (addSoundItems 의 id 꼴) */
inline juce::String currentSound (const Session& session, te::AudioTrack& t)
{
    if (const auto kit = session.drumKit (t); kit.isNotEmpty())
        return "kit:" + kit;
    return session.sound (t);
}

/** addSoundItems 가 준 id 로 트랙의 악기를 바꾼다 */
inline void applySound (Session& session, te::AudioTrack& t, const juce::String& id)
{
    settings::noteRecentSound (id);
    if (! id.startsWith ("kit:"))
    {
        session.setSound (t, id);
        return;
    }
    if (session.drumKit (t).isEmpty())
        session.setBuiltInInstrument (t, "drums");
    session.setDrumKit (t, id.fromFirstOccurrenceOf (":", false, false));
}

/** … 새 트랙으로 */
inline te::AudioTrack* addTrackWithSound (Session& session, const juce::String& id, const juce::String& name)
{
    settings::noteRecentSound (id);
    if (! id.startsWith ("kit:"))
        return session.addSoundTrack (id, name);
    auto* t = session.addBuiltInTrack ("drums", name);
    if (t != nullptr)
        session.setDrumKit (*t, id.fromFirstOccurrenceOf (":", false, false));
    return t;
}

} // namespace pd
