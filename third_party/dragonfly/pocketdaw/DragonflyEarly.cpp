// PocketDAW: Dragonfly Early Reflections (GPLv3, Michael Willis · Rob van den Berg)의 DSP를 앱 안에 넣는다.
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

namespace dragonfly_early
{
#include "../plugins/dragonfly-early-reflections/DSP.cpp"
}



juce::AudioProcessor* pocketdaw_create_dragonfly_early()
{
    using namespace dragonfly_early;
    std::vector<pocketdaw_dragonfly::ParamDef> defs;
    for (const auto& p : PARAMS)
    {
        pocketdaw_dragonfly::ParamDef d { p.name, p.symbol, p.range_min, p.range_max, p.unit };
        if (p.id == paramProgram)
            for (const auto& pr : programs)
                d.choices.add (pr.name);
        defs.push_back (d);
    }
    // 이 리버브의 '프로그램'은 반사 모양 파라미터라, 그 이름들로 프리셋을 만든다 (나머지는 기본값)
    std::vector<pocketdaw_dragonfly::Program> list;
    for (int i = 0; i < PROGRAM_COUNT; ++i)
    {
        std::vector<float> values (DEFAULTS, DEFAULTS + paramCount);
        values[paramProgram] = (float) i;
        list.push_back ({ programs[i].name, values });
    }
    return new pocketdaw_dragonfly::Processor<DragonflyReverbDSP> ("Dragonfly Early Reflections", defs, list, DEFAULT_PROGRAM);
}
