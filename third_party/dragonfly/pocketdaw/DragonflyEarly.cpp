// PocketDAW: Dragonfly Early Reflections를 내장 이펙트로 만든다. 원본 DSP는 고치지 않고 네임스페이스 안에 포함한다.
#include "DragonflyPrelude.h"

namespace dragonfly_early
{
#include "../plugins/dragonfly-early-reflections/DistrhoPluginInfo.h"
#include "../plugins/dragonfly-early-reflections/DSP.hpp"
#include "../plugins/dragonfly-early-reflections/DSP.cpp"
}

namespace pocketdaw_dragonfly
{
std::unique_ptr<juce::AudioProcessor> createEarly()
{
    using namespace dragonfly_early;
    Spec s;
    s.name = "Dragonfly Early Reflections";
    s.params = paramsFrom (PARAMS);
    // 원본은 반사 패턴(Program) 하나를 고르는 방식이라, 패턴마다 기본값을 쓴 프리셋을 만든다.
    for (int i = 0; i < PROGRAM_COUNT; ++i)
        s.params[paramProgram].choices.add (programs[i].name);
    for (int i = 0; i < PROGRAM_COUNT; ++i)
    {
        std::vector<float> v (DEFAULTS, DEFAULTS + paramCount);
        v[paramProgram] = (float) i;
        s.presets.push_back ({ programs[i].name, v });
    }
    s.defaultPreset = DEFAULT_PROGRAM;
    s.createDsp = [] (double sr) { return std::unique_ptr<AbstractDSP> (new DragonflyReverbDSP (sr)); };
    return std::make_unique<Processor> (std::move (s));
}
} // namespace pocketdaw_dragonfly
