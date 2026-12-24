#include "AudioBoost.h"
#include "DeviceTuning.h"
#include "PerfLog.h"
#include "../plugins/BuiltIns.h"
#include <atomic>

#if JUCE_ANDROID
 #include <dlfcn.h>
 #include <sched.h>
 #include <sys/resource.h>
 #include <unistd.h>
#endif

// 엔진 쪽 갈고리 (tools/patch_tracktion.sh 4번)
namespace tracktion::inline graph { extern std::atomic<void (*)()> pulseWorkerStarted; }
namespace tracktion::inline engine
{
extern std::atomic<void (*) (juce::int64, juce::int64, int, double)> pulseBlockDone;
extern std::atomic<bool> pulseSteadyLoad;
extern std::atomic<void (*) (double)> pulseGraphBuilt;
extern std::atomic<bool (*) (const juce::PluginDescription&)> pulseReadyToRender; // 8번
}

namespace pd::audioboost
{
namespace
{
std::atomic<bool> enabled { true };

//==============================================================================
// 부하: 오디오 스레드가 더하고, 묻는 쪽(메시지 스레드)이 가져가며 비운다
std::atomic<juce::int64> busyNs { 0 }, lengthNs { 0 }, worstPerMille { 0 };
std::atomic<int> blocks { 0 }, lateBlocks { 0 }, workersStarted { 0 };

//==============================================================================
#if JUCE_ANDROID

constexpr int maxThreads = 16;
std::atomic<int> workerIds[maxThreads] {}; // 일꾼 스레드의 번호 (0 = 빈 자리)
std::atomic<int> audioId { 0 };            // 콜백 스레드의 번호
std::atomic<bool> threadsChanged { false };
std::atomic<int> raised { 0 }, seated { 0 };
cpu_set_t bigCores;
int numBigCores = 0; // 0 = 코어를 가리지 않는다

bool alive (int tid) { return tid > 0 && juce::File ("/proc/self/task/" + juce::String (tid)).isDirectory(); }

/** 너무 작은 코어에는 앉지 않는다 (지금 스레드) */
bool seat()
{
    return numBigCores > 0 && sched_setaffinity (0, sizeof (bigCores), &bigCores) == 0;
}

/** 안드로이드의 성능 힌트(ADPF). Android 13 부터 있고, 없으면 아무것도 하지 않는다. */
struct Hints
{
    using GetManager = void* (*)();
    using Create = void* (*) (void* manager, const int32_t* tids, size_t count, int64_t targetNs);
    using Report = int (*) (void* session, int64_t actualNs);
    using Close = void (*) (void* session);

    Hints()
    {
        auto* lib = dlopen ("libandroid.so", RTLD_NOW);
        if (lib == nullptr)
            return;
        getManager = (GetManager) dlsym (lib, "APerformanceHint_getManager");
        create = (Create) dlsym (lib, "APerformanceHint_createSession");
        report = (Report) dlsym (lib, "APerformanceHint_reportActualWorkDuration");
        close = (Close) dlsym (lib, "APerformanceHint_closeSession");
    }

    bool available() const { return getManager != nullptr && create != nullptr && report != nullptr && close != nullptr; }

    /** 블록 하나를 이만큼 걸려 만들면 알맞다고 알린다: 블록 길이의 0.35. 넘으면 클럭이 오르고, 남으면 내려간다.
        일꾼을 하나 더 깨우는 자리(tools/patch_tracktion.sh 13번의 pulseShareOfOneThread)와 같은 값이다. */
    static constexpr int64_t nominalBlockNs = 4'000'000;
    static constexpr double wantedShare = 0.35;

    GetManager getManager = nullptr;
    Create create = nullptr;
    Report report = nullptr;
    Close close = nullptr;

    juce::SpinLock lock; // 오디오 스레드는 잡아 보기만 한다
    void* session = nullptr;
    int threads = 0;
};
Hints& hints() { static Hints h; return h; }

void workerStarted()
{
    ++workersStarted;
    if (! enabled.load())
        return;
    const auto tid = gettid();
    if (setpriority (PRIO_PROCESS, (id_t) tid, -19) == 0) // android.os.Process.THREAD_PRIORITY_URGENT_AUDIO
        ++raised;
    if (seat())
        ++seated;
    for (auto& slot : workerIds)
        if (int empty = slot.load(); (empty == 0 || ! alive (empty)) && slot.compare_exchange_strong (empty, tid))
            break;
    threadsChanged = true;
}

void onAudioThread (juce::int64 took, juce::int64 length)
{
    if (! enabled.load (std::memory_order_relaxed))
        return;
    if (const auto tid = gettid(); tid != audioId.load (std::memory_order_relaxed))
    {
        audioId = tid;
        seat();
        threadsChanged = true;
    }
    auto& h = hints();
    const juce::SpinLock::ScopedTryLockType sl (h.lock);
    if (sl.isLocked() && h.session != nullptr)
        h.report (h.session, juce::jmax ((int64_t) 1, (int64_t) ((double) took / (double) length * (double) Hints::nominalBlockNs)));
}

#else

void workerStarted() { ++workersStarted; }

#endif

void blockDone (juce::int64 start, juce::int64 end, int samples, double rate)
{
    if (samples <= 0 || rate <= 0.0)
        return;
    static const auto nsPerTick = 1.0e9 / (double) juce::Time::getHighResolutionTicksPerSecond();
    const auto took = (juce::int64) ((double) (end - start) * nsPerTick);
    const auto length = (juce::int64) ((double) samples * 1.0e9 / rate);
    busyNs.fetch_add (took, std::memory_order_relaxed);
    lengthNs.fetch_add (length, std::memory_order_relaxed);
    blocks.fetch_add (1, std::memory_order_relaxed);
    const auto perMille = took * 1000 / juce::jmax ((juce::int64) 1, length);
    if (perMille > worstPerMille.load (std::memory_order_relaxed))
        worstPerMille.store (perMille, std::memory_order_relaxed);
    if (took > length)
        lateBlocks.fetch_add (1, std::memory_order_relaxed);
   #if JUCE_ANDROID
    onAudioThread (took, length);
   #endif
}

} // namespace

//==============================================================================
void install()
{
   #if JUCE_ANDROID
    // 가장 센 코어의 절반도 안 되는 코어는 뺀다 (DeviceTuning 의 pickAudioCores 와 같은 기준)
    const auto cores = tuning::readCores();
    int top = 0;
    juce::int64 topFreq = 0;
    for (const auto& c : cores)
    {
        top = juce::jmax (top, c.capacity);
        topFreq = juce::jmax (topFreq, c.maxFreq);
    }
    CPU_ZERO (&bigCores);
    int big = 0;
    for (int i = 0; i < (int) cores.size() && i < CPU_SETSIZE; ++i)
        if (top > 0 ? cores[(size_t) i].capacity * 2 >= top : topFreq > 0 && (double) cores[(size_t) i].maxFreq >= 0.75 * (double) topFreq)
        {
            CPU_SET (i, &bigCores);
            ++big;
        }
    numBigCores = big >= 2 && big < (int) cores.size() ? big : 0;
    hints(); // dlopen 은 여기서 (오디오 스레드에서 하지 않게)
   #endif
    tracktion::graph::pulseWorkerStarted = workerStarted;
    tracktion::engine::pulseBlockDone = blockDone;
    tracktion::engine::pulseGraphBuilt = [] (double ms) { perf::Log::get().add ("engine.graph", ms); };
    tracktion::engine::pulseSteadyLoad = ! enabled.load();
    // Pulse 의 악기 · 효과는 렌더할 때 소리를 다 읽고 나서 연주한다: 렌더 앞에서 0.5초를 기다리지 않아도 된다
    tracktion::engine::pulseReadyToRender = [] (const juce::PluginDescription& d) { return d.pluginFormatName == builtInFormatName; };
}

void tick()
{
   #if JUCE_ANDROID
    if (! threadsChanged.exchange (false))
        return;
    auto& h = hints();
    if (! h.available())
        return;
    std::vector<int32_t> tids;
    if (enabled.load())
    {
        if (const auto audio = audioId.load(); alive (audio))
            tids.push_back (audio);
        for (auto& slot : workerIds)
            if (const auto tid = slot.load(); alive (tid))
                tids.push_back (tid);
            else if (tid != 0)
                slot = 0;
    }
    void* fresh = nullptr;
    if (! tids.empty())
        if (auto* manager = h.getManager())
            fresh = h.create (manager, tids.data(), tids.size(), (int64_t) (Hints::nominalBlockNs * Hints::wantedShare));
    {
        const juce::SpinLock::ScopedLockType sl (h.lock);
        std::swap (h.session, fresh);
        h.threads = h.session != nullptr ? (int) tids.size() : 0;
    }
    if (fresh != nullptr)
        h.close (fresh);
    perf::Log::get().log ("AUDIO " + describe());
   #endif
}

Load takeLoad()
{
    Load l;
    const auto busy = busyNs.exchange (0), length = lengthNs.exchange (0);
    l.average = length > 0 ? (double) busy / (double) length : 0.0;
    l.worst = (double) worstPerMille.exchange (0) / 1000.0;
    l.blocks = blocks.exchange (0);
    l.late = lateBlocks.exchange (0);
    return l;
}

juce::String describe()
{
    juce::String t;
   #if JUCE_ANDROID
    int now = 0, nice = 0;
    for (auto& slot : workerIds)
        if (const auto tid = slot.load(); alive (tid))
        {
            ++now;
            nice = getpriority (PRIO_PROCESS, (id_t) tid);
        }
    const auto audio = audioId.load();
    const auto policy = audio > 0 ? sched_getscheduler (audio) & ~SCHED_RESET_ON_FORK : -1; // 안드로이드는 실시간 스레드에 이 표시를 함께 단다
    t << now << " workers at nice " << nice << (numBigCores > 0 ? " on " + juce::String (numBigCores) + " big cores" : juce::String (" on any core"))
      << ", audio thread " << (policy == SCHED_FIFO ? "real-time" : policy == SCHED_RR ? "round-robin" : "normal")
      << (hints().session != nullptr ? ", hint session on " + juce::String (hints().threads) + " threads"
                                     : juce::String (hints().available() ? ", no hint session" : ", no performance hints on this system"));
    if (! enabled.load())
        t << " (off)";
   #else
    t << workersStarted.load() << " workers started";
   #endif
    return t;
}

void setEnabled (bool on)
{
    enabled = on;
    tracktion::engine::pulseSteadyLoad = ! on;
   #if JUCE_ANDROID
    // 이미 있는 일꾼도 바꾼다 (우선순위는 밖에서 바꿀 수 있고, 코어도 번호로 정한다)
    cpu_set_t any;
    CPU_ZERO (&any);
    for (int i = 0; i < juce::SystemStats::getNumCpus() && i < CPU_SETSIZE; ++i)
        CPU_SET (i, &any);
    for (auto& slot : workerIds)
        if (const auto tid = slot.load(); alive (tid))
        {
            setpriority (PRIO_PROCESS, (id_t) tid, on ? -19 : 0);
            if (numBigCores > 0)
                sched_setaffinity (tid, sizeof (cpu_set_t), on ? &bigCores : &any);
        }
    if (const auto audio = audioId.load(); numBigCores > 0 && alive (audio))
        sched_setaffinity (audio, sizeof (cpu_set_t), on ? &bigCores : &any);
    threadsChanged = true;
   #endif
}

bool isEnabled() { return enabled.load(); }

} // namespace pd::audioboost
