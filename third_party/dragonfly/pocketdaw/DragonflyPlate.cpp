// PocketDAW: Dragonfly Plate를 내장 이펙트로 만든다. 원본 DSP는 고치지 않고 네임스페이스 안에 포함한다.
#include "DragonflyPrelude.h"

namespace dragonfly_plate
{
#include "../plugins/dragonfly-plate-reverb/DistrhoPluginInfo.h"
#include "../plugins/dragonfly-plate-reverb/DSP.hpp"
#include "../plugins/dragonfly-plate-reverb/DSP.cpp"
}

namespace pocketdaw_dragonfly
{
std::unique_ptr<juce::AudioProcessor> createPlate()
{
    using namespace dragonfly_plate;
    Spec s;
    s.name = "Dragonfly Plate";
    s.params = paramsFrom (PARAMS);
    s.params[paramAlgorithm].choices = { "Simple (nrev)", "Nested (nrevb)", "Tank (strev)" };
    for (const auto& pr : presets)
        s.presets.push_back ({ pr.name, std::vector<float> (pr.params, pr.params + paramCount) });
    s.defaultPreset = DEFAULT_PRESET;
    s.createDsp = [] (double sr) { return std::unique_ptr<AbstractDSP> (new DragonflyReverbDSP (sr)); };
    return std::make_unique<Processor> (std::move (s));
}
} // namespace pocketdaw_dragonfly
