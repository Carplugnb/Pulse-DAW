#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace pd::tempo
{

/** 오디오의 빠르기 짐작: 스펙트럼 변화(온셋) 곡선의 자기상관에서 박 간격을 찾는다.
    60~200 BPM 사이, 사람 귀처럼 80~160 쪽을 조금 더 믿는다. */
struct Guess
{
    double bpm = 0.0;           // 0 = 못 찾음
    double firstBeatSeconds = 0.0; // 첫 박 자리 (소리 시작부터)
    float confidence = 0.0f;    // 0~1 (0.35 아래면 믿기 어렵다)
    bool found() const { return bpm > 0.0; }
};

/** 모노 샘플에서. */
Guess detect (const float* samples, int numSamples, double sampleRate);

/** 파일 앞부분(최대 maxSeconds)에서. */
Guess detect (juce::AudioFormatReader&, double maxSeconds = 90.0);

} // namespace pd::tempo
