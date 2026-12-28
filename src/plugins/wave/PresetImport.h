#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/** 다른 신스가 저장한 소리를 Pulse Wave 의 소리로 옮긴다.

    .vital 파일(과 VitaRM 이 곡에 남긴 것)은 이름이 붙은 값의 목록(JSON)이다: 파형 표 · 필터 · 엔벨로프 · LFO · 모듈레이션이 모두 이름과 함께
    들어 있어, 저장한 파일을 읽어 보면 뜻을 안다. 값의 눈금(초의 네제곱근 · 음 번호 · 2의 거듭제곱 Hz)은 우리가 VitaRM 에 넣어 둔 소리들과
    두 신스가 내는 소리를 재어 맞췄다 (src/tests/StandInsTest.h). 그 신스의 소스는 보지 않았다.

    오실레이터가 셋이거나 스펙트럼을 비트는 소리는 똑같이 되지 않는다: 가까운 소리가 된다. 옮기지 못한 것은 left 에 적는다. */
namespace pd::wave
{

/** .vital 글(JSON) → Pulse Wave 가 저장하는 XML. 그 형식이 아니면 nullptr */
std::unique_ptr<juce::XmlElement> fromVital (const juce::var& preset, juce::StringArray* left = nullptr);

/** 옮겨서 Pulse Wave 에 넣는다 (BuiltInPlugin::loadPresetFile) */
bool loadVitalFile (juce::AudioProcessor& pulseWave, const juce::File&, juce::String& error);

} // namespace pd::wave
