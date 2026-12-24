#include "Session.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/drums/PulseDrums.h"

namespace pd
{

// 드럼 킷(Pulse Drums) 고르기: 연주 스타일에 맞는 킷, 재생 전에 타악기 읽어 두기.

static drums::PulseDrumsProcessor* drumsOf (te::Plugin* plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        if (auto* wrapped = dynamic_cast<WrappedProcessor*> (ext->getAudioPluginInstance()))
            return dynamic_cast<drums::PulseDrumsProcessor*> (&wrapped->inner());
    return nullptr;
}

juce::String Session::drumKit (te::AudioTrack& track) const
{
    auto* p = drumsOf (instrumentOf (track));
    return p != nullptr ? p->kitId() : juce::String();
}

bool Session::setDrumKit (te::AudioTrack& track, const juce::String& kit)
{
    auto* plugin = instrumentOf (track);
    const auto index = drums::PulseDrumsProcessor::presetIndex (kit);
    if (drumsOf (plugin) == nullptr || index < 0)
        return false;
    setProgram (*plugin, index);
    return true;
}

juce::String Session::drumKitForStyle (int style)
{
    // Pop · Rock · Hip-Hop · Funk · House · Ballad
    static const char* const kits[] = { "studio", "vintage", "trap", "vintage", "house", "studio" };
    return kits[(size_t) juce::jlimit (0, (int) std::size (kits) - 1, style)];
}

void Session::prepareDrumKits()
{
    for (auto* track : tracks())
    {
        auto* p = drumsOf (instrumentOf (*track));
        if (p == nullptr || ! p->playsRecordedKit())
            continue;
        for (auto* clip : track->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                for (auto* note : midi->getSequence().getNotes())
                    p->expectNote (note->getNoteNumber());
    }
}

void Session::prepareDrumPads (te::AudioTrack& track, int lowestNote)
{
    if (auto* p = drumsOf (instrumentOf (track)))
        for (int note = lowestNote; note < lowestNote + 16; ++note)
            p->expectNote (note);
}

} // namespace pd
