#pragma once

#include "MixScreens.h"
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
    static const juce::StringArray all { "pulse-wave", "pulse-voice", "pulse-reverb", "pulse-tune", "pulse-eq", "pulse-comp", "pulse-delay", "pulse-shape", "pulse-motion", "pulse-drive" };
    return all.contains (id);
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
    if (auto* e = innerOf<mix::PulseEqProcessor> (&p))
        return std::make_unique<EqScreen> (p, *e);
    if (auto* c = innerOf<mix::PulseCompProcessor> (&p))
        return std::make_unique<CompScreen> (p, *c);
    if (auto* d = innerOf<mix::PulseDelayProcessor> (&p))
        return std::make_unique<DelayScreen> (p, *d);
    if (auto* c = innerOf<mix::PulseShapeProcessor> (&p))
        return std::make_unique<ShapeScreen> (s, p, *c);
    if (auto* m = innerOf<mix::PulseMotionProcessor> (&p))
        return std::make_unique<MotionScreen> (p, *m);
    if (auto* d = innerOf<mix::PulseDriveProcessor> (&p))
        return std::make_unique<DriveScreen> (p, *d);
    return {};
}

} // namespace pd
