// PocketDAW: Dexed 카트리지(.syx)를 앱 프리셋 폴더·파일 고르기에서 불러오는 연결 코드.
// DX7 sysex는 32음색 묶음(카트리지)이라, 불러오면 프로그램 목록이 그 32개로 바뀐다.

#include "PluginProcessor.h"

namespace pocketdaw_dexed
{

bool loadPresetFile (juce::AudioProcessor& p, const juce::File& file, juce::String& error)
{
    auto& dexed = static_cast<DexedAudioProcessor&> (p);
    Cartridge cart;
    if (cart.load (file) < 0)
    {
        error = "not a DX7 sysex file";
        return false;
    }
    dexed.loadCartridge (cart);
    dexed.setCurrentProgram (0);
    return true;
}

} // namespace pocketdaw_dexed
