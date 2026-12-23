#pragma once

#include <juce_core/juce_core.h>

/** 휴대폰에 흔한 소리 · 영상 파일 (m4a · aac · mp4 · 3gp · mov · webm …). JUCE 는 이 형식을 읽지 못해서, 기기에 든 코덱
    (NDK MediaExtractor · MediaCodec · MediaMuxer)으로 WAV 로 풀고, 완성한 곡을 m4a 로 줄인다. 안드로이드에서만 된다. */
namespace pd::phonemedia
{

bool available();

/** 이름이 이런 파일인지 (확장자로) */
bool looksLikeMedia (const juce::String& fileName);

/** 파일 고르기 창에 더할 꼴 ("*.m4a;*.aac;…"). 못 푸는 기기에서는 빈 글자 */
juce::String patterns();

/** 파일 안의 첫 소리 트랙을 WAV(24비트)로 푼다. 세 분짜리 노래가 몇 초. */
bool decodeToWav (const juce::File& source, const juce::File& wav, juce::String& error);

/** WAV 를 AAC-LC(.m4a)로 줄인다. kbps 는 두 채널을 합친 값 */
bool encodeM4a (const juce::File& wav, const juce::File& m4a, int kbps, juce::String& error);

} // namespace pd::phonemedia
