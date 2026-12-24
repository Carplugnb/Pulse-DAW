#pragma once

#include "AppSettings.h"
#include "../engine/AppFolders.h"
#include "../engine/Sounds.h"
#include "../engine/VoiceScore.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/drums/PulseDrums.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace pd
{

/** 노래하는 목소리의 목록: "voice:" 로봇 · "voice:#<스타일>" 로봇의 다른 부르는 법 · "voice:<폴더>" 가져온 목소리 */
struct VoiceItem { juce::String id, name, about; };
inline std::vector<VoiceItem> voiceItems()
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    std::vector<VoiceItem> all { { "voice:", u8 ("로봇 목소리"), u8 ("가사를 적으면 불러요 · 가나 · 로마자 · 한글") } };
    const auto root = folders::voices();
    for (const auto& f : voice::findVoices (root))
        all.push_back ({ "voice:" + f.getRelativePathFrom (root), f.getFileName(), u8 ("가져온 목소리") });
    for (const auto& p : voice::PulseVoiceProcessor::presets())
        if (! p.values.empty())
            all.push_back ({ "voice:#" + p.name, p.name, u8 ("로봇 목소리의 부르는 법") });
    return all;
}

/** 노래하는 트랙의 목소리를 고른다 (voiceItems 의 id) */
inline void applyVoice (Session& session, te::AudioTrack& t, const juce::String& id)
{
    auto* plugin = session.instrumentOf (t);
    auto* singer = voicescore::voiceOf (session, t);
    if (singer == nullptr || plugin == nullptr)
        return;
    const auto what = id.fromFirstOccurrenceOf (":", false, false);
    session.changePlugin (*plugin, "Choose a voice", [&]
    {
        if (what.startsWith ("#"))
        {
            const auto& all = singer->presetList();
            for (int i = 0; i < (int) all.size(); ++i)
                if (all[(size_t) i].name == what.substring (1))
                    session.setProgram (*plugin, i);
        }
        singer->setVoice (what.isEmpty() || what.startsWith ("#") ? juce::File() : folders::voices().getChildFile (what));
    });
}

/** 순정 소리를 갈래별 하위 메뉴로 (트랙 만들기 · 트랙의 악기 바꾸기). choose 는 소리 id, 드럼은 "kit:<킷>", 노래하는 목소리는 "voice:…" 를 받는다. */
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
    juce::PopupMenu voices;
    for (const auto& v : voiceItems())
        voices.addItem (v.name, true, v.id == current, [choose, id = v.id, name = v.name] { choose (id, name); });
    m.addSubMenu (juce::String::fromUTF8 ("노래하는 목소리"), voices, true, nullptr, current.startsWith ("voice:"));
}

/** 이 트랙이 쓰는 소리 (addSoundItems 의 id 꼴) */
inline juce::String currentSound (const Session& session, te::AudioTrack& t)
{
    if (const auto kit = session.drumKit (t); kit.isNotEmpty())
        return "kit:" + kit;
    if (auto* inst = session.instrumentOf (t); innerOf<voice::PulseVoiceProcessor> (inst) != nullptr)
    {
        const auto folder = innerOf<voice::PulseVoiceProcessor> (inst)->voiceFolder();
        return "voice:" + (folder != juce::File() ? folder.getRelativePathFrom (folders::voices()) : juce::String());
    }
    return session.sound (t);
}

/** addSoundItems 가 준 id 로 트랙의 악기를 바꾼다 */
inline void applySound (Session& session, te::AudioTrack& t, const juce::String& id)
{
    settings::noteRecentSound (id);
    if (id.startsWith ("voice:"))
    {
        if (voicescore::voiceOf (session, t) == nullptr)
            session.setBuiltInInstrument (t, "pulse-voice");
        applyVoice (session, t, id);
        return;
    }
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
    if (id.startsWith ("voice:"))
    {
        auto* t = session.addBuiltInTrack ("pulse-voice", name);
        if (t != nullptr)
            applyVoice (session, *t, id);
        return t;
    }
    if (! id.startsWith ("kit:"))
        return session.addSoundTrack (id, name);
    auto* t = session.addBuiltInTrack ("drums", name);
    if (t != nullptr)
        session.setDrumKit (*t, id.fromFirstOccurrenceOf (":", false, false));
    return t;
}

} // namespace pd
