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
    double lastTickMs = 0.0, worstGapMs = 0.0, lastSummaryMs = 0.0, frameStartMs = 0.0;
    int stalls = 0, ticks = 0;
    juce::String audioInfo; // 소리 장치 상태 (Session 이 채운다)
    std::function<juce::String()> liveInfo; // 기록을 볼 때의 상태 (소리 장치, 녹음 오류 등)
    juce::String frameTrail;
    int trailCount = 0, frames = 0;
    double lastFrameMs = 0.0, lastGapMs = 0.0;
    juce::String lastScope, frameContext; // frameContext: 느린 화면이 어떤 화면이었는지 (크기·패널)

    static Log& get() { static Log l; return l; }

    void add (const char* name, double ms, const juce::String* ctx = nullptr)
    {
        auto& s = stats[name];
        ++s.count;
        s.totalMs += ms;
        s.maxMs = juce::jmax (s.maxMs, ms);
        lastScope = name;
        if (frameStartMs > 0.0 && trailCount < 28)
        {
            // 화면 한 장 안에서 각 부분이 끝난 시각 (느린 화면이면 기록에 붙인다: 사이가 벌어진 곳이 느린 곳)
            ++trailCount;
            frameTrail << " " << name << "@" << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - frameStartMs);
        }
        if (ms >= 24.0)
        {
            ++s.slow;
            note (juce::String (name) + " " + juce::String (juce::roundToInt (ms)) + "ms" + (ctx != nullptr ? " " + *ctx : juce::String()));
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

    /** 기록에 남기고 안드로이드에서는 logcat 에도 (note 와 같다, 이름만 뜻을 밝힘) */
    void log (const juce::String& text) { note (text); }

    /** 30Hz 타이머에서 부른다: 간격이 크게 벌어졌으면 메시지 스레드가 그동안 막혀 있었다. */
    void tick()
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (lastTickMs > 0.0)
        {
            const auto gap = now - lastTickMs;
            lastGapMs = gap;
            ++ticks;
            if (gap > 150.0)
            {
                ++stalls;
                worstGapMs = juce::jmax (worstGapMs, gap);
                note ("STALL " + juce::String (juce::roundToInt (gap)) + "ms (after " + lastScope + ")");
            }
        }
        lastTickMs = now;

       #if JUCE_ANDROID
        // 10초마다 요약 한 줄 (logcat 태그 PulsePerf): 실기기 자동 시험에서 어디에 시간이 가는지 본다
        if (now - lastSummaryMs > 10000.0)
        {
            lastSummaryMs = now;
            __android_log_print (ANDROID_LOG_WARN, "PulsePerf", "%s", summary().toRawUTF8());
        }
       #endif
    }

    /** 한 줄 요약: 멈춤 횟수와, 시간을 가장 많이 쓴 일 여덟 개 (이름 횟수x평균/최대ms) */
    juce::String summary() const
    {
        juce::String t;
        t << "SUM stalls " << stalls << "/" << ticks << " worst " << juce::String (juce::roundToInt (worstGapMs)) << "ms |";
        std::vector<std::pair<juce::String, Stat>> sorted (stats.begin(), stats.end());
        std::sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.second.totalMs > b.second.totalMs; });
        int n = 0;
        for (const auto& [name, st] : sorted)
        {
            if (++n > 8)
                break;
            t << " " << name << " " << st.count << "x" << juce::String (st.totalMs / juce::jmax (1, st.count), 1)
              << "/" << juce::String (juce::roundToInt (st.maxMs));
        }
        return t;
    }

    /** 화면 한 장 그리기: 맨 위 부품의 paint 에서 시작, paintOverChildren 에서 끝 */
    void frameBegin()
    {
        frameStartMs = juce::Time::getMillisecondCounterHiRes();
        frameTrail.clear();
        trailCount = 0;
    }
    void frameEnd()
    {
        if (frameStartMs > 0.0)
        {
            const auto ms = juce::Time::getMillisecondCounterHiRes() - frameStartMs;
            frameStartMs = 0.0; // 먼저 꺼서 main.frame 자신은 흔적에 안 남게
            const auto ctx = frameContext + " |" + frameTrail;
            add ("main.frame", ms, &ctx);
            lastFrameMs = ms;
            ++frames;
        }
    }

    juce::String report() const
    {
        juce::String t;
        t << "Pulse perf  " << juce::SystemStats::getDeviceDescription() << juce::String::fromUTF8 (" · ") << juce::SystemStats::getOperatingSystemName()
          << juce::String::fromUTF8 (" · cores ") << juce::SystemStats::getNumCpus() << "\n"
          << "start: " << audioInfo << "\n"
          << "now:   " << (liveInfo ? liveInfo() : juce::String()) << "\n"
          << "stalls " << stalls << " / ticks " << ticks << juce::String::fromUTF8 (" · worst gap ") << juce::String (juce::roundToInt (worstGapMs)) << "ms\n\n"
          << juce::String::fromUTF8 ("name · count · avg ms · max ms · slow(>=24ms)\n");
        std::vector<std::pair<juce::String, Stat>> sorted (stats.begin(), stats.end());
        std::sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.second.totalMs > b.second.totalMs; });
        for (const auto& [name, s] : sorted)
            t << name << juce::String::fromUTF8 (" · ") << s.count << juce::String::fromUTF8 (" · ") << juce::String (s.totalMs / juce::jmax (1, s.count), 1) << juce::String::fromUTF8 (" · ")
              << juce::String (juce::roundToInt (s.maxMs)) << juce::String::fromUTF8 (" · ") << s.slow << "\n";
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
#define PD_PERF_CAT2(a, b) a##b
#define PD_PERF_CAT(a, b) PD_PERF_CAT2 (a, b)
#define PD_PERF(name) const pd::perf::Scope PD_PERF_CAT (pdPerfScope_, __LINE__) { name }
