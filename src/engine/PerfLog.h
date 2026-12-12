#pragma once
#include <juce_core/juce_core.h>
#include <map>
#if JUCE_ANDROID
 #include <android/log.h>
#endif

/** 느린 곳 찾기: 메시지 스레드에서 오래 걸린 일을 이름별로 모은다 (설정 → 정보 → 성능 기록).
    기기에서만 느린 문제는 여기서 재현할 수 없어서, 기기가 직접 어디가 느린지 적게 한다. */
namespace pd::perf
{
struct Stat { int count = 0, slow = 0; double totalMs = 0.0, maxMs = 0.0; };

struct Log
{
    std::map<juce::String, Stat> stats;
    juce::StringArray events;      // 느렸던 일 (최근 60개)
    double lastTickMs = 0.0, worstGapMs = 0.0;
    int stalls = 0, ticks = 0;
    juce::String lastScope;

    static Log& get() { static Log l; return l; }

    void add (const char* name, double ms)
    {
        auto& s = stats[name];
        ++s.count;
        s.totalMs += ms;
        s.maxMs = juce::jmax (s.maxMs, ms);
        lastScope = name;
        if (ms >= 24.0)
        {
            ++s.slow;
            note (juce::String (name) + " " + juce::String (ms, 0) + "ms");
        }
    }

    void note (const juce::String& text)
    {
        events.add (juce::Time::getCurrentTime().toString (false, true, true, true) + "  " + text);
        while (events.size() > 60)
            events.remove (0);
       #if JUCE_ANDROID
        // Firebase Test Lab 같은 곳에서 logcat 으로 바로 볼 수 있게 (태그 PulsePerf)
        __android_log_print (ANDROID_LOG_WARN, "PulsePerf", "%s", text.toRawUTF8());
       #endif
    }

    /** 30Hz 타이머에서 부른다: 간격이 크게 벌어졌으면 메시지 스레드가 그동안 막혀 있었다. */
    void tick()
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (lastTickMs > 0.0)
        {
            const auto gap = now - lastTickMs;
            ++ticks;
            if (gap > 150.0)
            {
                ++stalls;
                worstGapMs = juce::jmax (worstGapMs, gap);
                note ("STALL " + juce::String (gap, 0) + "ms (after " + lastScope + ")");
            }
        }
        lastTickMs = now;
    }

    juce::String report() const
    {
        juce::String t;
        t << "Pulse perf  " << juce::SystemStats::getDeviceDescription() << " · " << juce::SystemStats::getOperatingSystemName()
          << " · cores " << juce::SystemStats::getNumCpus() << "\n"
          << "stalls " << stalls << " / ticks " << ticks << " · worst gap " << juce::String (worstGapMs, 0) << "ms\n\n"
          << "name · count · avg ms · max ms · slow(>=24ms)\n";
        std::vector<std::pair<juce::String, Stat>> sorted (stats.begin(), stats.end());
        std::sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.second.totalMs > b.second.totalMs; });
        for (const auto& [name, s] : sorted)
            t << name << " · " << s.count << " · " << juce::String (s.totalMs / juce::jmax (1, s.count), 1) << " · "
              << juce::String (s.maxMs, 0) << " · " << s.slow << "\n";
        t << "\nrecent slow events\n" << events.joinIntoString ("\n");
        return t;
    }
};

struct Scope
{
    explicit Scope (const char* n) : name (n), start (juce::Time::getMillisecondCounterHiRes()) {}
    ~Scope() { Log::get().add (name, juce::Time::getMillisecondCounterHiRes() - start); }
    const char* name;
    double start;
};
}
#define PD_PERF(name) const pd::perf::Scope pdPerfScope_ { name }
