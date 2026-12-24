#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <functional>
#include <vector>

/** 이 판에 없는 내장 플러그인이 든 곡을 열 때, 가장 가까운 우리 것으로 바꿔 소리가 나게 한다.

    소스를 닫은 판에는 GPL 부품(VitaRM · Dexed · OB-Xf · Dragonfly)이 없다 (src/Edition.h). 공개판에서 만든 곡을 그대로 열면 그 트랙이
    조용해지므로, 곡에 남아 있는 플러그인의 설정을 읽어
    - VitaRM → Pulse Wave: 파형 표 · 필터 · 엔벨로프 · LFO · 모듈레이션까지 옮긴다 (plugins/wave/PresetImport.h)
    - Dexed · OB-Xf → Pulse Wave: 소리 이름 · 갈래와 트랙의 음역을 보고 가까운 소리를 고른다
    - Dragonfly → Pulse Reverb: 길이 · 크기 · 처음 틈 · 섞는 양을 옮긴다
    바꾸기 전의 설정은 곡 안에 그대로 남긴다 (PULSEORIGINAL). 똑같은 소리는 아니므로 무엇을 바꿨는지 사용자에게 알린다. */
namespace pd::standins
{

namespace te = tracktion;

/** 플러그인 하나를 대신할 것: 우리 플러그인의 id, 보여 줄 소리 이름, 넣을 상태 */
struct Made
{
    juce::String id, sound;
    juce::MemoryBlock state;
};

/** 대신할 것이 있는 이름인지 ("vial" · "dexed" · "obxf" · "dragonfly-hall" …) */
bool covers (const juce::String& id);
/** 저장된 상태를 읽어 대신할 것을 만든다. meanNote: 그 트랙이 치는 음의 가운데 (모르면 60) */
Made make (const juce::String& id, const juce::MemoryBlock& state, float meanNote = 60.0f);

struct Swap { juce::String track, was, now; };

/** 곡(열기 전의 상태)에서 이 판에 없는 것을 모두 바꾼다. missing: 없는 것으로 칠 이름 (시험용, 비우면 정말로 없는 것만) */
std::vector<Swap> apply (te::Engine&, juce::ValueTree song, const std::function<bool (const juce::String&)>& missing = {});

/** 플러그인 하나의 저장된 상태(프리셋 파일 속의 PLUGIN)를 대신할 것의 상태로. 대신할 것이 없으면 빈 것 */
juce::ValueTree converted (te::Engine&, const juce::ValueTree& plugin);
/** 이 판에 없는 플러그인 가운데 이것이 대신하는 것들의 프리셋 폴더 이름 */
juce::StringArray foldersFor (const juce::String& id);

/** "악기 2개를 Pulse Wave 로, 리버브 1개를 Pulse Reverb 로 바꿨어요…" (바꾼 것이 없으면 빈 글) */
juce::String sentence (const std::vector<Swap>&);

} // namespace pd::standins
