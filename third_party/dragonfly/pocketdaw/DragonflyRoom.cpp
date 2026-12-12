// PocketDAW: Dragonfly Room를 내장 이펙트로 만든다. 원본 DSP는 고치지 않고 네임스페이스 안에 포함한다.
#include "DragonflyPrelude.h"

namespace dragonfly_room
{
#include "../plugins/dragonfly-room-reverb/DistrhoPluginInfo.h"
#include "../plugins/dragonfly-room-reverb/DSP.hpp"
#include "../plugins/dragonfly-room-reverb/DSP.cpp"
}

namespace pocketdaw_dragonfly
{
std::unique_ptr<juce::AudioProcessor> createRoom()
{
    using namespace dragonfly_room;
    Spec s;
    s.name = "Dragonfly Room";
    s.params = paramsFrom (PARAMS);
    // 원본의 뱅크·프리셋을 "뱅크 / 프리셋" 이름의 평평한 목록으로
    for (int b = 0; b < NUM_BANKS; ++b)
        for (int p = 0; p < PRESETS_PER_BANK; ++p)
        {
            const auto& pr = banks[b].presets[p];
            s.presets.push_back ({ juce::String (banks[b].name) + " / " + pr.name,
                                   std::vector<float> (pr.params, pr.params + paramCount) });
        }
    s.defaultPreset = DEFAULT_BANK * PRESETS_PER_BANK + DEFAULT_PRESET;
    s.createDsp = [] (double sr) { return std::unique_ptr<AbstractDSP> (new DragonflyReverbDSP (sr)); };
    return std::make_unique<Processor> (std::move (s));
}
} // namespace pocketdaw_dragonfly
