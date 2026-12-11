#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <vector>

/** 모바일 SoC(스냅드래곤 등)에 맞춘 오디오 설정 고르기.

    - 샘플레이트: 안드로이드 오디오 경로의 기본(네이티브) 값은 거의 모든 기기에서 48kHz다.
      JUCE는 따로 정하지 않으면 44.1kHz로 여는데, 그러면 시스템이 리샘플링을 하고
      저지연 경로(FastMixer/MMAP)를 못 탄다. 그래서 48kHz가 있으면 그걸 고른다.
    - 버퍼: JUCE 기본은 40ms 정도라 건반 치기에 느리다. 기기 버스트의 배수 중 10ms 이상인 가장 작은 값.
    - 오디오 스레드 수: big.LITTLE 기기에서 작은 코어(A510/A520 등)에 그래프 일을 나누면
      그 코어가 블록마다 가장 늦게 끝나 전체가 기다린다. 큰 코어 수만큼만 쓴다.

    계산은 순수 함수로 두어 기기 없이도 시험할 수 있게 한다. */
namespace pd::tuning
{

inline double pickSampleRate (const juce::Array<double>& available, double current)
{
    for (auto r : available)
        if (juce::approximatelyEqual (r, 48000.0))
            return 48000.0;
    return current;
}

inline int pickBufferSize (const juce::Array<int>& available, double sampleRate, double targetMs = 10.0)
{
    if (available.isEmpty() || sampleRate <= 0.0)
        return 0;

    auto sizes = available;
    sizes.sort();
    const auto wanted = sampleRate * targetMs / 1000.0;

    for (auto s : sizes)
        if ((double) s >= wanted)
            return s;

    return sizes.getLast();
}

struct Core
{
    int capacity = 0;        // /sys/.../cpu_capacity (0~1024). 없으면 0
    juce::int64 maxFreq = 0; // cpuinfo_max_freq (kHz). 없으면 0
};

/** 오디오에 쓸 코어 수. 큰 코어가 둘 이상이면 작은 코어 무리는 뺀다. */
inline int pickAudioCores (const std::vector<Core>& cores, int maxThreads = 6)
{
    const auto total = (int) cores.size();
    if (total <= 2)
        return juce::jmax (1, total);

    int topCap = 0;
    juce::int64 topFreq = 0;
    for (auto& c : cores)
    {
        topCap = juce::jmax (topCap, c.capacity);
        topFreq = juce::jmax (topFreq, c.maxFreq);
    }

    int big = 0;
    for (auto& c : cores)
    {
        if (topCap > 0 && c.capacity > 0)
            big += c.capacity * 2 >= topCap ? 1 : 0;           // 성능이 맨 위의 절반 이상
        else if (topFreq > 0 && c.maxFreq > 0)
            big += (double) c.maxFreq >= 0.75 * (double) topFreq ? 1 : 0;
        else
            ++big;
    }

    if (big < 2)
        big = total;

    return juce::jlimit (1, maxThreads, big);
}

inline std::vector<Core> readCores()
{
    std::vector<Core> cores;
    const auto n = juce::SystemStats::getNumCpus();

    for (int i = 0; i < n; ++i)
    {
        const auto dir = juce::File ("/sys/devices/system/cpu/cpu" + juce::String (i));
        Core c;
        c.capacity = dir.getChildFile ("cpu_capacity").loadFileAsString().trim().getIntValue();
        c.maxFreq = dir.getChildFile ("cpufreq/cpuinfo_max_freq").loadFileAsString().trim().getLargeIntValue();
        cores.push_back (c);
    }

    return cores;
}

/** 이 기기에서 오디오 그래프에 쓸 스레드 수 (오디오 콜백 스레드 포함). */
inline int audioThreadCount()
{
   #if JUCE_ANDROID
    static const int n = pickAudioCores (readCores());
    return n;
   #else
    return juce::jmax (1, juce::SystemStats::getNumCpus());
   #endif
}

} // namespace pd::tuning
