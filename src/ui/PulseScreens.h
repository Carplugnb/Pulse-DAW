#pragma once

#include "OwnScreens.h"
#include "VoiceScreen.h"
#include "WaveScreen.h"

namespace pd
{

/** 우리 악기 · 이펙트가 직접 그린 화면이 있는지, 있으면 만든다 */
inline bool hasPulseScreen (te::Plugin& p)
{
    if (dynamic_cast<te::FourOscPlugin*> (&p) != nullptr)
        return true;
    const auto id = builtInIdOf (p);
    return id == "pulse-wave" || id == "pulse-voice" || id == "pulse-reverb" || id == "pulse-tune";
}
inline std::unique_ptr<juce::Component> makePulseScreen (Session& s, te::Plugin& p)
{
    if (auto* synth = dynamic_cast<te::FourOscPlugin*> (&p))
        return std::make_unique<FourOscScreen> (s, *synth);
    if (auto* w = innerOf<wave::PulseWaveProcessor> (&p))
        return std::make_unique<WaveScreen> (s, p, *w);
    if (auto* v = innerOf<voice::PulseVoiceProcessor> (&p))
        return std::make_unique<VoiceScreen> (s, p, *v);
    if (auto* r = innerOf<reverb::PulseReverbProcessor> (&p))
        return std::make_unique<ReverbScreen> (p, *r);
    if (auto* t = innerOf<tune::PulseTuneProcessor> (&p))
        return std::make_unique<TuneScreen> (s, p, *t);
    return {};
}

} // namespace pd
