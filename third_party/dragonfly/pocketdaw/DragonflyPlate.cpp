// PocketDAW: Dragonfly Plate Reverb (GPLv3, Michael Willis · Rob van den Berg)의 DSP를 앱 안에 넣는다.
// 네 리버브가 같은 이름(DragonflyReverbDSP, PARAMS…)을 쓰므로 리버브마다 이름공간으로 감싼다.

#include "DragonflyAdapter.h"
#include <math.h>
#include <cstdint>
#include <cstring>
#include "DistrhoPlugin.hpp"
#include "extra/ScopedDenormalDisable.hpp"
#include <Param.hpp>
#include "AbstractDSP.hpp"
#include "freeverb/earlyref.hpp"
#include "freeverb/zrev2.hpp"
#include "freeverb/progenitor2.hpp"
#include "freeverb/nrev.hpp"
#include "freeverb/nrevb.hpp"
#include "freeverb/strev.hpp"

namespace dragonfly_plate
{
#include "../plugins/dragonfly-plate-reverb/DSP.cpp"
}



juce::AudioProcessor* pocketdaw_create_dragonfly_plate()
{
    using namespace dragonfly_plate;
    std::vector<pocketdaw_dragonfly::ParamDef> defs;
    for (const auto& p : PARAMS)
    {
        pocketdaw_dragonfly::ParamDef d { p.name, p.symbol, p.range_min, p.range_max, p.unit };
        if (p.id == paramAlgorithm)
            for (auto* n : algorithmNames)
                d.choices.add (n);
        defs.push_back (d);
    }
    std::vector<pocketdaw_dragonfly::Program> programs;
    for (const auto& preset : presets)
        programs.push_back ({ preset.name, std::vector<float> (preset.params, preset.params + paramCount) });
    return new pocketdaw_dragonfly::Processor<DragonflyReverbDSP> ("Dragonfly Plate", defs, programs, DEFAULT_PRESET);
}
