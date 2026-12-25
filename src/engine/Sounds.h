#pragma once

#include "Session.h"
#include "../plugins/sounds/PulseSounds.h"

namespace pd
{

/** 순정 소리(Pulse Sounds)면 그 프로세서, 아니면 nullptr */
sounds::PulseSoundsProcessor* soundsOf (te::Plugin*);

/** 화면에 보일 파라미터 이름. 순정 소리의 손잡이는 고른 소리에 따라 이름이 바뀐다. */
juce::String parameterName (te::AutomatableParameter&);
/** 엔진이 플러그인마다 덧붙이는 손잡이(원래 소리 · 거친 소리)인지: 플러그인 자신의 것보다 뒤에 보인다 */
bool isEngineLevel (te::AutomatableParameter&);
/** 지금 소리에는 없는 손잡이 (목록에 보이지 않게) */
bool isUnusedParameter (te::AutomatableParameter&);

/** 소리를 골랐을 때 짧게 들려줄 악보 */
struct PreviewNote { int atMs, pitch, lengthMs, velocity; };
std::vector<PreviewNote> previewPhrase (const sounds::Patch*);
std::vector<PreviewNote> drumPhrase();

/** 표준 MIDI 파일의 악기 번호(0 … 127) · 트랙 이름에 어울리는 소리 id */
juce::String soundForProgram (int gmProgram);
juce::String soundForName (const juce::String& trackName, int lowestNote);
/** 드럼 채널의 킷 번호에 어울리는 Pulse Drums 킷 */
juce::String drumKitForProgram (int gmProgram);

} // namespace pd
