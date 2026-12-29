#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_graphics/juce_graphics.h>
#include <array>
#include <vector>

/** 렌더한 소리를 재서 AI 가 읽을 숫자와 그림으로 만든다. 엔진을 모르는 함수들이고, 뒤의 스레드에서 돈다. */
namespace pd::ai::ear
{

/** 3분의 1 옥타브 칸 (31.5 Hz … 16 kHz) */
constexpr int numBands = 28;
double bandCentre (int band);

struct Heard
{
    double seconds = 0.0;
    float lufs = -200.0f, loudest = -200.0f, range = 0.0f;    // 통합 · 가장 큰 3초 · LRA
    float peakDb = -200.0f, truePeakDb = -200.0f;
    int clipped = 0;                                          // 0 dBFS 에 닿은 표본
    float correlation = 1.0f, lowCorrelation = 1.0f;          // 좌우가 닮은 정도 (전체 · 150 Hz 아래)
    float side = 0.0f;                                        // 좌우로 갈라진 소리의 몫 (0 = 모노)
    std::vector<float> momentary;                             // 0.1초마다의 크기 (LUFS, 400 ms)
    std::array<double, numBands> bands {};                    // 칸마다의 에너지 (들리는 크기로 보정하지 않은 것)
    std::vector<std::pair<double, double>> silences;          // 조용한 자리 (초), 0.5초 넘는 것
    bool quiet() const { return lufs < -65.0f; }
};

Heard measure (const juce::AudioBuffer<float>&, double rate);

/** 어느 음역에 있는 소리인지: 에너지의 가운데 80% 가 든 곳 (Hz) */
std::pair<double, double> span (const Heard&);
/** 두 소리가 같은 음역에서 비슷한 크기로 겹치는 곳 (Hz 범위와 심한 정도 0 … 1). 거의 없으면 정도가 0 */
struct Crowd { double low = 0.0, high = 0.0, amount = 0.0; };
Crowd crowding (const Heard& a, const Heard& b, const Heard& mix);

/** 그림에 적을 것들: 시간은 초 */
struct Mark { double at = 0.0; juce::String name; bool bar = false; };
struct Lane { juce::String name; std::vector<float> momentary; };
/** 위: 크기의 흐름과 마디 · 구간. 가운데: 시간에 따른 주파수. 아래: 트랙마다 언제 얼마나 큰지 (lanes 가 있을 때).
    오래 걸리는 주파수 그림은 뒤의 스레드에서 (paint), 글자는 메시지 스레드에서 (label) 적는다. */
juce::Image paint (const juce::AudioBuffer<float>&, double rate, int numLanes);
void label (juce::Image&, double rate, const Heard&, const std::vector<Mark>&, const std::vector<Lane>&);

} // namespace pd::ai::ear
