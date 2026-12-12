// PocketDAW: 리버브마다 원본 DSP 파일을 자기 네임스페이스 안에 포함하기 전에, 그 파일들이 쓰는
// 헤더를 전역에 먼저 넣어 둔다. (원본은 네 리버브가 같은 클래스·열거형 이름을 써서
// 한 앱에 넣으려면 네임스페이스로 나눠야 한다. 먼저 넣은 헤더는 포함 가드로 다시 들어가지 않는다.)
#pragma once

#include <cmath>
#include <math.h>
#include <cstdint>
#include <cstring>

#include "../common/Param.hpp"
#include "../common/AbstractDSP.hpp"
#include "shim/DistrhoPlugin.hpp"
#include "shim/extra/ScopedDenormalDisable.hpp"

// JUCE를 먼저 넣는다: freeverb의 fv3_defs.h가 isfinite 같은 이름을 매크로로 바꿔서 뒤에 오는 JUCE 헤더가 깨진다.
#include "DragonflyProcessor.h"

#include "freeverb/earlyref.hpp"
#include "freeverb/efilter.hpp"
#include "freeverb/nrev.hpp"
#include "freeverb/nrevb.hpp"
#include "freeverb/progenitor2.hpp"
#include "freeverb/strev.hpp"
#include "freeverb/zrev2.hpp"

namespace pocketdaw_dragonfly
{
/** 원본 Param 표를 우리 파라미터 정의로 옮긴다. */
template <size_t N>
std::vector<ParamSpec> paramsFrom (const Param (&table)[N])
{
    std::vector<ParamSpec> out;
    for (const auto& p : table)
        out.push_back ({ p.symbol, p.name, juce::String::fromUTF8 (p.unit), p.range_min, p.range_max, {} });
    return out;
}
} // namespace pocketdaw_dragonfly
