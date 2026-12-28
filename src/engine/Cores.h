#pragma once

#include <juce_core/juce_core.h>
#include <vector>

/** 휴대폰의 코어는 서로 다르다. 어떤 코어가 있는지 읽고, 소리를 만드는 스레드를 몇 개 · 어디에 앉힐지 정한다.

    흔한 모양 (가장 빠른 코어가 1):
    - 2 + 6: 가장 많이 팔리는 보급형 (헬리오 G99 · 디멘시티 6300 · 엑시노스 1330 · 스냅드래곤 4/6 · 유니속 T606). 빠른 것 둘, 0.35~0.45 짜리 여섯
    - 4 + 4: 중급형 (엑시노스 1380/1480 · 스냅드래곤 7s · 디멘시티 7300)
    - 1 + 3 + 4, 1 + 4 + 3, 1 + 2 + 3 + 4: 고급형. 1 · 0.7~0.8 · 0.2~0.3
    - 큰 코어만 여덟: 스냅드래곤 8 Elite (2 + 6) · 디멘시티 9300/9400 (1 + 3 + 4)
    - 작은 코어만 여덟: 저가형 (엑시노스 850 · 유니속 SC9863A)

    빠른 코어에는 무거운 트랙과 모두가 기다리는 것(버스 · 마스터)을, 느린 코어에는 가벼운 트랙을 준다. 나누는 일은 엔진이 블록마다 한다
    (tools/patches/tracktion-cores.patch, 표시 pulseCores). 견준 숫자는 docs/AUDIO.md, 기기 없이 견주는 시험은 src/tests/CoresTest.h.

    계산은 순수 함수로 두어 기기 없이도 시험할 수 있게 한다. */
namespace pd::tuning
{

struct Core
{
    int capacity = 0;        // /sys/.../cpu_capacity (0~1024). 없으면 0
    juce::int64 maxFreq = 0; // cpuinfo_max_freq (kHz). 없으면 0
    int part = 0;            // /proc/cpuinfo 의 CPU part (만든 곳 << 12 | 종류). 없으면 0
};

/** 클럭 하나에 하는 일 (Cortex-A53 이 1). 커널이 코어의 힘을 알려 주지 않는 옛 기기에서만 쓴다. */
inline double workPerClock (int part)
{
    struct Known { int part; double work; };
    static const Known table[] = {
        { 0x41d04, 0.8 }, { 0x41d03, 1.0 }, { 0x41d05, 1.2 }, { 0x41d46, 1.45 }, { 0x41d80, 1.6 },                     // A35 · A53 · A55 · A510 · A520
        { 0x41d07, 1.7 }, { 0x41d08, 1.9 }, { 0x41d09, 2.0 }, { 0x41d0a, 2.5 }, { 0x41d0b, 3.0 }, { 0x41d0d, 3.4 },   // A57 · A72 · A73 · A75 · A76 · A77
        { 0x41d41, 3.6 }, { 0x41d47, 3.9 }, { 0x41d4d, 4.1 }, { 0x41d81, 4.3 }, { 0x41d87, 4.7 },                     // A78 · A710 · A715 · A720 · A725
        { 0x41d44, 4.6 }, { 0x41d48, 5.0 }, { 0x41d4e, 5.5 }, { 0x41d82, 6.0 }, { 0x41d85, 6.8 },                     // X1 · X2 · X3 · X4 · X925
        { 0x51800, 2.0 }, { 0x51801, 1.0 }, { 0x51802, 2.5 }, { 0x51803, 1.2 }, { 0x51804, 3.0 }, { 0x51805, 1.2 },   // 퀄컴 Kryo 2xx · 3xx · 4xx (큰 것 · 작은 것)
        { 0x51001, 5.8 }, { 0x53001, 2.6 }, { 0x53002, 3.8 }, { 0x53003, 4.0 }, { 0x53004, 4.2 },                     // Oryon · 삼성 M1 · M3 · M4 · M5
    };
    for (const auto& k : table)
        if (k.part == part)
            return k.work;
    return 0.0;
}

/** 코어마다의 빠르기. 가장 빠른 것이 1, 알 수 없으면 모두 1. */
inline std::vector<float> coreSpeeds (const std::vector<Core>& cores)
{
    std::vector<double> power;
    const auto all = [&cores] (auto&& has) { return std::all_of (cores.begin(), cores.end(), has); };
    if (all ([] (const Core& c) { return c.capacity > 0; }))
        for (const auto& c : cores)
            power.push_back (c.capacity);
    else if (all ([] (const Core& c) { return c.maxFreq > 0 && workPerClock (c.part) > 0.0; }))
        for (const auto& c : cores)
            power.push_back ((double) c.maxFreq * workPerClock (c.part));
    else if (all ([] (const Core& c) { return c.maxFreq > 0; }))
    {
        // 클럭만 안다: 클럭이 뚜렷이 낮으면 (4분의 3 아래) 구조도 작은 코어로 본다
        juce::int64 top = 1;
        for (const auto& c : cores)
            top = juce::jmax (top, c.maxFreq);
        for (const auto& c : cores)
        {
            const auto share = (double) c.maxFreq / (double) top;
            power.push_back (share >= 0.75 ? share : share * 0.5);
        }
    }
    else
        return std::vector<float> (cores.size(), 1.0f);

    const auto top = *std::max_element (power.begin(), power.end());
    std::vector<float> speeds;
    for (const auto p : power)
        speeds.push_back ((float) (p / top));
    return speeds;
}

/** 소리를 만드는 스레드가 앉을 자리 */
struct Seats
{
    std::vector<int> fast, slow;      // 코어 번호
    std::vector<float> speeds;        // 코어 번호마다
    int fastThreads = 1;              // 콜백 스레드를 넣어서
    int slowThreads = 0;
    float fastSpeed = 1.0f, slowSpeed = 1.0f; // 그 코어들의 평균
    bool slowFirst = false;           // 빠른 코어가 둘뿐이면 하나는 화면 몫으로 두고 느린 코어부터 부른다
    bool alike = false;               // 알아보니 모두 같은 코어다 (작은 코어만 여덟인 보급형. 알 수 없는 것과는 다르다)

    int threads() const { return fastThreads + slowThreads; }
    juce::String describe() const
    {
        juce::String t;
        t << fastThreads << " on " << (int) fast.size() << " fast cores";
        if (slowThreads > 0)
            t << " + " << slowThreads << " on " << (int) slow.size() << " slow ones (x" << juce::String (slowSpeed / fastSpeed, 2) << ")";
        return t;
    }
};

inline Seats planSeats (const std::vector<Core>& cores)
{
    Seats s;
    s.speeds = coreSpeeds (cores);
    const auto total = (int) cores.size();
    if (total == 0)
        return s;

    // 빠른 코어: 가장 빠른 것의 절반 이상. 하나뿐이면 (유난히 빠른 것 하나) 그다음 빠른 무리까지
    auto sorted = s.speeds;
    std::sort (sorted.rbegin(), sorted.rend());
    auto least = 0.5f;
    if (total > 1 && sorted[1] < least)
        least = 0.5f * sorted[1];
    float fastSum = 0.0f, slowSum = 0.0f;
    for (int i = 0; i < total; ++i)
    {
        const auto isFast = s.speeds[(size_t) i] >= least;
        (isFast ? s.fast : s.slow).push_back (i);
        (isFast ? fastSum : slowSum) += s.speeds[(size_t) i];
    }

    const auto numFast = (int) s.fast.size(), numSlow = (int) s.slow.size();
    s.alike = total > 2 && std::all_of (cores.begin(), cores.end(), [&cores] (const Core& c)
    {
        return (c.capacity > 0 || c.maxFreq > 0) && c.capacity == cores.front().capacity && c.maxFreq == cores.front().maxFreq && c.part == cores.front().part;
    });
    s.fastSpeed = fastSum / (float) numFast;
    // 느린 코어가 없고 코어가 많으면 하나는 화면과 시스템 몫으로 남긴다
    s.fastThreads = juce::jlimit (1, 8, numSlow == 0 && numFast >= 6 ? numFast - 1 : numFast);
    if (numSlow > 0)
    {
        s.slowSpeed = slowSum / (float) numSlow;
        s.slowThreads = juce::jlimit (0, 4, numSlow - 1);
        s.slowFirst = numFast <= 2;
    }
    return s;
}

/** 이 기기의 코어들 (안드로이드 · 리눅스) */
inline std::vector<Core> readCores()
{
    const juce::File root ("/sys/devices/system/cpu");
    // 잠깐 꺼 둔 코어도 센다
    auto n = root.getChildFile ("possible").loadFileAsString().trim().fromLastOccurrenceOf ("-", false, false).getIntValue() + 1;
    if (n <= 1)
        n = juce::SystemStats::getNumCpus();

    std::vector<Core> cores ((size_t) n);
    int at = -1, maker = 0;
    for (const auto& line : juce::StringArray::fromLines (juce::File ("/proc/cpuinfo").loadFileAsString()))
    {
        const auto value = line.fromFirstOccurrenceOf (":", false, false).trim();
        if (line.startsWith ("processor"))
            at = value.getIntValue();
        else if (line.startsWith ("CPU implementer"))
            maker = value.getHexValue32();
        else if (line.startsWith ("CPU part") && juce::isPositiveAndBelow (at, n))
            cores[(size_t) at].part = (maker << 12) | value.getHexValue32();
    }
    for (int i = 0; i < n; ++i)
    {
        const auto dir = root.getChildFile ("cpu" + juce::String (i));
        cores[(size_t) i].capacity = dir.getChildFile ("cpu_capacity").loadFileAsString().trim().getIntValue();
        cores[(size_t) i].maxFreq = dir.getChildFile ("cpufreq/cpuinfo_max_freq").loadFileAsString().trim().getLargeIntValue();
    }
    return cores;
}

/** 이 기기의 자리 (한 번만 정한다). 데스크톱에서는 코어가 모두 같다고 본다. */
inline const Seats& seats()
{
    static const Seats s = []
    {
       #if JUCE_ANDROID
        return planSeats (readCores());
       #else
        return planSeats (std::vector<Core> ((size_t) juce::jmax (1, juce::SystemStats::getNumCpus())));
       #endif
    }();
    return s;
}

} // namespace pd::tuning
