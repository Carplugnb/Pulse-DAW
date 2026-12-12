// PocketDAW: mda RezFilter (MIT, Paul Kellett · JUCE 이식 M.I. Hollemans)를 앱 안에 넣는 묶음 파일.
// 여러 mda 플러그인이 같은 이름(Voice 등)을 쓰므로 플러그인마다 이름공간으로 감싼다.

#include <JuceHeader.h>
#include <cmath>
#include <cstring>
#include <algorithm>

#ifdef JucePlugin_Name
 #undef JucePlugin_Name
#endif
#define JucePlugin_Name "mda RezFilter"

namespace pocketdaw_mda_RezFilter
{
#include "../RezFilter/Source/PluginProcessor.cpp"
}

#undef JucePlugin_Name

juce::AudioProcessor* pocketdaw_mda_create_RezFilter() { return pocketdaw_mda_RezFilter::createPluginFilter(); }
