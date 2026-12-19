#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <vector>

namespace pd::pitch
{

/** 한 음 (단선율 녹음: 보컬 · 악기 하나). 시각은 파일 안의 초. */
struct Note
{
    double start = 0.0, end = 0.0;
    float midi = 0.0f; // 소수점 = 반음보다 덜 (69.25 = A4 에서 25센트 높게)
    int nearest() const { return (int) std::lround (midi); }
    float cents() const { return (midi - (float) nearest()) * 100.0f; }
};

/** YIN 으로 10ms 마다 음높이를 재고, 이어지는 같은 음을 하나로 묶는다. 60 Hz ~ 1 kHz, 60ms 보다 짧은 음은 버린다. */
std::vector<Note> detectNotes (const float* samples, int numSamples, double sampleRate);
std::vector<Note> detectNotes (juce::AudioFormatReader&);

/** 한 구간의 음높이 (YIN, Hz). 소리가 없거나 음이 아니면 0. 시험에서 쓴다. */
float frequencyOf (const float* samples, int numSamples, double sampleRate);

juce::String noteName (int midi);

} // namespace pd::pitch
