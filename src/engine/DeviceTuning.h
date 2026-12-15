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

/** 오디오 장치 목록이 바뀌었을 때 할 일 (USB 오디오 인터페이스를 꽂고 뺄 때).
    - 새로 나타난 바깥 장치(USB·블루투스·HDMI 아닌 것 중 USB 우선)가 있으면 그리로 바꾼다.
    - 지금 쓰던 장치가 사라졌으면 목록의 첫 장치(보통 기기 스피커)로 돌아간다.
    - 아니면 그대로 (빈 문자열). */
struct DeviceChange
{
    juce::String switchTo;   // 바꿀 출력 장치 이름 (없으면 그대로)
    bool lostCurrent = false; // 쓰던 장치가 빠졌는지
};

inline bool looksExternal (const juce::String& name)
{
    const auto n = name.toLowerCase();
    return n.contains ("usb") || n.contains ("interface") || n.contains ("audio class") || n.contains ("dock");
}

inline DeviceChange onDeviceListChanged (const juce::StringArray& before, const juce::StringArray& after, const juce::String& current)
{
    DeviceChange c;
    juce::StringArray added;
    for (auto& n : after)
        if (! before.contains (n))
            added.add (n);

    for (auto& n : added)
        if (looksExternal (n))
        {
            c.switchTo = n;
            return c;
        }

    if (current.isNotEmpty() && ! after.contains (current) && ! after.isEmpty())
    {
        c.lostCurrent = true;
        c.switchTo = after[0];
    }
    return c;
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

//==============================================================================
/** 기기 등급. 기준(권장)은 스냅드래곤 8 Elite급 (큰 코어 4개 이상 · 3 GHz 넘음 · RAM 12 GB 안팎).
    안드로이드 기기는 갈래가 많아서, 등급마다 기본값을 조금씩 바꾸고 낮은 기기에는 처음에 안내를 띄운다. */
enum class DeviceClass { recommended, capable, low };

struct DeviceInfo
{
    int ramMB = 0;
    juce::int64 topFreqKHz = 0;
    int bigCores = 0, totalCores = 0;
    DeviceClass klass = DeviceClass::capable;
};

/** 숫자만으로 정한다 (시험할 수 있게). 모르는 값(0)은 좋게 본다 (데스크톱 등). */
inline DeviceClass classify (int ramMB, juce::int64 topFreqKHz, int bigCores)
{
    const auto ramKnown = ramMB > 0, freqKnown = topFreqKHz > 0;
    if ((ramKnown && ramMB < 5500) || (freqKnown && topFreqKHz < 2200000) || (bigCores > 0 && bigCores < 2))
        return DeviceClass::low;
    if ((! ramKnown || ramMB >= 7500) && (! freqKnown || topFreqKHz >= 3000000) && (bigCores == 0 || bigCores >= 4))
        return DeviceClass::recommended;
    return DeviceClass::capable;
}

inline DeviceInfo deviceInfo()
{
    DeviceInfo d;
    d.ramMB = juce::SystemStats::getMemorySizeInMegabytes();
   #if JUCE_ANDROID
    const auto cores = readCores();
    d.totalCores = (int) cores.size();
    for (auto& c : cores)
        d.topFreqKHz = juce::jmax (d.topFreqKHz, c.maxFreq);
    d.bigCores = pickAudioCores (cores, 16);
   #else
    d.totalCores = juce::SystemStats::getNumCpus();
   #endif
    d.klass = classify (d.ramMB, d.topFreqKHz, d.bigCores);
    return d;
}

/** 등급에 맞춘 오디오 버퍼 목표 (ms). 낮은 기기는 끊김을 막으려고 넉넉하게. */
inline double bufferTargetMs (DeviceClass c) { return c == DeviceClass::low ? 20.0 : c == DeviceClass::capable ? 12.0 : 10.0; }

/** 낮은 기기에 보여 줄 안내. */
inline juce::StringArray adviceFor (DeviceClass c)
{
    if (c == DeviceClass::recommended)
        return {};
    juce::StringArray a;
    a.add (juce::String::fromUTF8 ("오디오 버퍼를 넉넉하게 잡았어요 (끊김 대신 조금 늦게). 설정 → 오디오에서 바꿀 수 있어요"));
    a.add (juce::String::fromUTF8 ("쉬는 동안 무거운 트랙을 자동으로 얼려요 (설정 → 성능 → 자동 프리즈)"));
    if (c == DeviceClass::low)
    {
        a.add (juce::String::fromUTF8 ("악기는 '가벼움' 칩이 붙은 것(4OSC·mda)이 편해요. VitaRM 같은 큰 신스는 트랙 수를 줄여 주세요"));
        a.add (juce::String::fromUTF8 ("Windows 플러그인 브리지(Wine)는 무거워요. 가능하면 PC 브리지를 쓰세요"));
        a.add (juce::String::fromUTF8 ("화면 그리기를 GPU 대신 CPU로 바꾸면 더 안정적인 기기도 있어요 (설정 → 화면)"));
    }
    return a;
}

inline juce::String className (DeviceClass c)
{
    return c == DeviceClass::recommended ? juce::String::fromUTF8 ("권장 사양")
         : c == DeviceClass::capable     ? juce::String::fromUTF8 ("보통 사양")
                                         : juce::String::fromUTF8 ("낮은 사양");
}

} // namespace pd::tuning
