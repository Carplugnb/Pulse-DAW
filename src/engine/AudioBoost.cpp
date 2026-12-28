#include "AudioBoost.h"
#include "DeviceTuning.h"
#include "PerfLog.h"
#include "../plugins/BuiltIns.h"
#include <tracktion_graph/tracktion_graph.h>
#include <algorithm>
#include <atomic>

#if JUCE_ANDROID
 #include <dlfcn.h>
 #include <sched.h>
 #include <sys/resource.h>
 #include <unistd.h>
#endif

// 엔진 쪽 갈고리 (tools/patch_tracktion.sh 4번, tools/patches/tracktion-cores.patch)
namespace tracktion::inline graph { extern std::atomic<void (*) (int index)> pulseWorkerStarted; }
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
std::atomic<int> workerIds[maxThreads] {}; // 일꾼 스레드의 번호 (0 = 빈 자리). 느린 코어의 일꾼은 음수로 적는다
std::atomic<int> audioId { 0 };            // 콜백 스레드의 번호
std::atomic<bool> threadsChanged { false };
cpu_set_t fastCores, slowCores, anyCore;
std::vector<int> fastOnes, slowOnes;  // 같은 것을 차례대로: 빠른 코어는 빠른 것부터, 느린 코어는 번호가 큰 것부터 (0번에는 시스템의 일이 몰린다)
bool choosy = false; // 자리를 가린다
float speedOf[CPU_SETSIZE] {};
int ticks = 0, restsSeen = 0;

cpu_set_t only (int cpu)
{
    cpu_set_t s;
    CPU_ZERO (&s);
    CPU_SET (cpu, &s);
    return s;
}

bool alive (int tid) { return tid > 0 && juce::File ("/proc/self/task/" + juce::String (tid)).isDirectory(); }

/** 스레드(0 = 지금 스레드)를 그 코어들에 앉힌다 */
bool seat (int tid, const cpu_set_t& on)
{
    return choosy && sched_setaffinity (tid, sizeof (cpu_set_t), &on) == 0;
}

/** 지금 앉은 코어의 빠르기 (엔진이 잰 시간을 코어끼리 견줄 수 있게 고칠 때) */
float speedNow()
{
    const auto cpu = sched_getcpu();
    return cpu >= 0 && cpu < CPU_SETSIZE && speedOf[cpu] > 0.0f ? speedOf[cpu] : 1.0f;
}

/** 콜백 스레드의 자리. 일이 가벼우면 어디든 (느린 코어가 전기를 훨씬 덜 쓴다), 무거워지면 바로 빠른 코어로.
    느린 코어로 갔다가 금방 돌아오면 다음에는 더 오래 기다린다: 두 자리를 왔다 갔다 하지 않게. */
struct CallbackSeat
{
    static constexpr double heavy = 0.30, light = 0.10; // 블록 길이에서 차지한 몫
    std::atomic<int> own { -1 };        // 일이 많을 때 앉는 코어 (-1 이면 빠른 코어 아무 데나)
    cpu_set_t fastSet() const { const auto c = own.load (std::memory_order_relaxed); return c >= 0 ? only (c) : fastCores; }
    std::atomic<bool> onFast { true };
    std::atomic<bool> stay { false };   // 곧 일이 늘 것이다 (재생을 눌렀다)
    double lightFor = 0.0, patience = 4.0, since = 0.0; // 초

    /** 콜백 스레드에서 블록마다 */
    void block (double share, double seconds)
    {
        since += seconds;
        const auto asked = stay.exchange (false, std::memory_order_relaxed);
        if (onFast.load (std::memory_order_relaxed))
        {
            lightFor = asked || share > light ? 0.0 : lightFor + seconds;
            if (lightFor > patience && seat (0, anyCore))
                move (false);
        }
        else if (asked || share > heavy)
        {
            seat (0, fastSet());
            if (! asked)
                patience = since < 10.0 ? juce::jmin (120.0, patience * 2.0) : 4.0;
            move (true);
        }
    }

    void move (bool fast)
    {
        onFast = fast;
        lightFor = since = 0.0;
        moves.fetch_add (1, std::memory_order_relaxed);
    }
    std::atomic<int> moves { 0 };
};
CallbackSeat callbackSeat;

/** 일꾼의 자리 (AudioBoost.h 의 Seating). 시스템이 고르게 두면 기기에 따라 둘이 한 코어에 몰리고, 콜백(실시간)이 앉은 코어로 깨어난 일꾼은
    콜백이 쉴 때까지 한 발짝도 못 간다. */
std::atomic<Seating> seating { Seating::chairs };
std::atomic<bool> slowApart { false }; // 작은 일꾼도 저마다 제 코어에
std::atomic<bool> seatAgain { false };
std::atomic<int> hops { 0 };           // 콜백이 코어를 옮긴 횟수 (옮길 때마다 비켜 앉히는 데 값이 든다)
// 콜백 스레드에서만
int callbackCpu = -1, restsSeated = 0;
int chairs[maxThreads] {};             // 큰 일꾼마다 앉은 코어 + 1 (0: 정해 주지 않았다)

bool isFast (int cpu) { return cpu >= 0 && cpu < CPU_SETSIZE && CPU_ISSET (cpu, &fastCores); }

/** 아무도 앉지 않은 빠른 코어 (콜백의 자리는 비워 둔다). 없으면 -1 */
int freeChair()
{
    for (const auto c : fastOnes)
        if (c != callbackCpu && c != callbackSeat.own.load (std::memory_order_relaxed) && std::none_of (std::begin (chairs), std::end (chairs), [c] (int taken) { return taken == c + 1; }))
            return c;
    return -1;
}

/** 큰 일꾼을 빈 의자에 앉힌다. 의자가 없거나 앉힐 수 없으면 (시스템이 식히느라 그 코어를 잠깐 껐다) 그 밖의 코어 아무 데나.
    끝난 스레드면 자리를 잡아 두지 않는다. */
void giveChair (int worker, int id, const cpu_set_t& otherwise)
{
    chairs[worker] = 0;
    if (const auto chair = freeChair(); chair >= 0 && seat (id, only (chair)))
        chairs[worker] = chair + 1;
    else
        seat (id, otherwise);
}

void seatEverybody()
{
    const auto how = seating.load (std::memory_order_relaxed);
    if (const auto own = how == Seating::fixed && ! fastOnes.empty() ? fastOnes.front() : -1; callbackSeat.own.exchange (own) != own)
        if (callbackSeat.onFast.load (std::memory_order_relaxed) && seat (0, callbackSeat.fastSet()))
            callbackCpu = sched_getcpu();
    auto others = fastCores;
    if (how != Seating::together && isFast (callbackCpu) && CPU_COUNT (&others) > 1)
        CPU_CLR (callbackCpu, &others);
    std::fill (std::begin (chairs), std::end (chairs), 0);
    // 작은 일꾼이 코어를 못 받아 쉬었으면 (PulseSlowCores) 다음에는 다르게 앉혀 본다: 여럿을 한 코어에 몰아 앉히는 기기가 있다
    restsSeated = tracktion::graph::pulseSlowCores.timesRested();
    const auto alone = slowApart.load (std::memory_order_relaxed) != (restsSeated % 2 != 0);
    size_t nextSlow = 0;
    for (int i = 0; i < maxThreads; ++i)
    {
        const auto id = workerIds[i].load (std::memory_order_relaxed);
        if (id > 0 && (how == Seating::chairs || how == Seating::fixed))
        {
            giveChair (i, id, others);
        }
        else if (id > 0)
        {
            seat (id, others);
        }
        else if (id < 0)
        {
            seat (-id, alone && nextSlow < slowOnes.size() ? only (slowOnes[nextSlow++]) : slowCores);
        }
    }
}

void blockStarts()
{
    const auto cpu = sched_getcpu(), was = callbackCpu;
    const auto hopped = cpu != was;
    if (hopped)
    {
        hops.fetch_add (1, std::memory_order_relaxed);
        callbackCpu = cpu;
    }
    if (seatAgain.load (std::memory_order_relaxed) || restsSeated != tracktion::graph::pulseSlowCores.timesRested())
    {
        seatAgain = false;
        return seatEverybody();
    }
    if (! hopped)
        return;
    switch (seating.load (std::memory_order_relaxed))
    {
        case Seating::together:
            break;
        case Seating::apart:
            seatEverybody();
            break;
        case Seating::chairs:
        case Seating::fixed:
            // 콜백이 앉은 자리의 주인은 콜백이 비운 자리로 옮겨 앉는다
            for (int i = 0; i < maxThreads; ++i)
                if (const auto id = workerIds[i].load (std::memory_order_relaxed); id > 0 && chairs[i] == cpu + 1)
                    giveChair (i, id, fastCores);
            break;
    }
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

void workerStarted (int index)
{
    ++workersStarted;
    const auto tid = gettid();
    const auto slow = index >= tracktion::graph::pulseCores.fastWorkers;
    setpriority (PRIO_PROCESS, (id_t) tid, -19); // android.os.Process.THREAD_PRIORITY_URGENT_AUDIO
    seat (0, slow ? slowCores : fastCores);
    for (auto& slot : workerIds)
        if (int empty = slot.load(); (empty == 0 || ! alive (std::abs (empty))) && slot.compare_exchange_strong (empty, slow ? -tid : tid))
            break;
    threadsChanged = true;
    seatAgain = true;
}

void onAudioThread (juce::int64 took, juce::int64 length)
{
    if (const auto tid = gettid(); tid != audioId.load (std::memory_order_relaxed))
    {
        audioId = tid;
        seat (0, callbackSeat.fastSet());
        callbackSeat.onFast = true;
        threadsChanged = true;
    }
    else if (choosy)
    {
        callbackSeat.block ((double) took / (double) length, (double) length * 1.0e-9);
    }
    auto& h = hints();
    const juce::SpinLock::ScopedTryLockType sl (h.lock);
    if (sl.isLocked() && h.session != nullptr)
        h.report (h.session, juce::jmax ((int64_t) 1, (int64_t) ((double) took / (double) length * (double) Hints::nominalBlockNs)));
}

#else

void workerStarted (int) { ++workersStarted; }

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
    const auto& seats = tuning::seats();
    auto& cores = tracktion::graph::pulseCores;
    cores.fastWorkers = seats.fastThreads - 1;
    cores.fastSpeed = seats.fastSpeed;
    cores.slowSpeed = seats.slowSpeed;
    cores.slowFirst = seats.slowFirst;
   #if JUCE_ANDROID
    CPU_ZERO (&fastCores);
    CPU_ZERO (&slowCores);
    CPU_ZERO (&anyCore);
    for (const auto* from : { &seats.fast, &seats.slow })
        for (const auto i : *from)
            if (i < CPU_SETSIZE)
            {
                CPU_SET (i, from == &seats.fast ? &fastCores : &slowCores);
                CPU_SET (i, &anyCore);
                speedOf[i] = seats.speeds[(size_t) i];
            }
    fastOnes = seats.fast;
    std::sort (fastOnes.begin(), fastOnes.end(), [] (int a, int b) { return speedOf[a] > speedOf[b] || (! (speedOf[a] < speedOf[b]) && a > b); });
    slowOnes.assign (seats.slow.rbegin(), seats.slow.rend());
    // 모두 빠른 코어인 칩(스냅드래곤 8 Elite)은 시스템이 알아서 잘 나눈다. 작은 코어만 여덟인 칩(엑시노스 850)은 저마다 제 코어에
    choosy = ! seats.slow.empty() || seats.alike;
    cores.speedNow = speedNow;
    if (choosy)
        cores.blockStarts = blockStarts;
    tracktion::graph::pulseWatch.cpuNow = [] { return juce::jmax (0, sched_getcpu()); };
    hints(); // dlopen 은 여기서 (오디오 스레드에서 하지 않게)
   #endif
    tracktion::graph::pulseWorkerStarted = workerStarted;
    tracktion::engine::pulseBlockDone = blockDone;
    tracktion::engine::pulseGraphBuilt = [] (double ms) { perf::Log::get().add ("engine.graph", ms); };
    tracktion::engine::pulseSteadyLoad = false;
    // Pulse 의 악기 · 효과는 렌더할 때 소리를 다 읽고 나서 연주한다: 렌더 앞에서 0.5초를 기다리지 않아도 된다
    tracktion::engine::pulseReadyToRender = [] (const juce::PluginDescription& d) { return d.pluginFormatName == builtInFormatName; };
}

void tick()
{
   #if JUCE_ANDROID
    // 앱이 뒤로 갔다 오면 시스템이 앉을 수 있는 코어를 바꾸면서 우리가 정한 자리를 지운다: 가끔 보고 다시 앉힌다
    if (choosy && ++ticks % 4 == 0)
        for (auto& slot : workerIds)
            if (const auto id = slot.load(); id != 0)
            {
                const auto& wanted = id < 0 ? slowCores : fastCores;
                cpu_set_t now, beyond;
                CPU_ZERO (&now);
                if (sched_getaffinity (std::abs (id), sizeof (now), &now) != 0)
                {
                    slot = 0; // 끝난 스레드 (곡을 바꾸면 일꾼도 새로 생긴다)
                    threadsChanged = seatAgain = true;
                    continue;
                }
                CPU_AND (&beyond, &now, &wanted);
                if (! CPU_EQUAL (&beyond, &now))
                {
                    seat (std::abs (id), wanted);
                    seatAgain = true; // 저마다의 자리는 콜백 스레드가 다시 정한다
                }
            }
    if (const auto rests = tracktion::graph::pulseSlowCores.timesRested(); rests != restsSeen)
    {
        restsSeen = rests;
        perf::Log::get().log ("AUDIO slow cores are busy with something else, their workers rest (" + juce::String (rests) + ")");
    }
    if (! threadsChanged.exchange (false))
        return;
    auto& h = hints();
    if (! h.available())
        return;
    std::vector<int32_t> tids;
    if (const auto audio = audioId.load(); alive (audio))
        tids.push_back (audio);
    for (auto& slot : workerIds)
        if (const auto id = slot.load(); id != 0 && ! alive (std::abs (id)))
            slot = 0;
        else if (id > 0)
            tids.push_back (id); // 느린 코어의 일꾼은 넣지 않는다: 힌트를 주면 시스템이 빠른 코어로 올리려 한다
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
    l.worstMs = l.blocks > 0 ? l.worst * (double) length * 1.0e-6 / l.blocks : 0.0;
    l.late = lateBlocks.exchange (0);
    return l;
}

juce::String describe()
{
    juce::String t = tuning::seats().describe();
   #if JUCE_ANDROID
    int fast = 0, slow = 0, nice = 0;
    for (auto& slot : workerIds)
        if (const auto id = slot.load(); alive (std::abs (id)))
        {
            ++(id > 0 ? fast : slow);
            nice = getpriority (PRIO_PROCESS, (id_t) std::abs (id));
        }
    const auto audio = audioId.load();
    const auto policy = audio > 0 ? sched_getscheduler (audio) & ~SCHED_RESET_ON_FORK : -1; // 안드로이드는 실시간 스레드에 이 표시를 함께 단다
    t << "; now " << fast << " + " << slow << " workers at nice " << nice
      << ", audio thread " << (policy == SCHED_FIFO ? "real-time" : policy == SCHED_RR ? "round-robin" : "normal");
    if (choosy)
        t << (callbackSeat.onFast.load() ? " on the fast cores" : " on any core") << " (moved " << callbackSeat.moves.load() << " times)";
    if (const auto rests = tracktion::graph::pulseSlowCores.timesRested(); rests > 0)
        t << ", slow workers rested " << rests << " times";
    t << (hints().session != nullptr ? ", hint session on " + juce::String (hints().threads) + " threads"
                                     : juce::String (hints().available() ? ", no hint session" : ", no performance hints on this system"));
   #else
    t << "; ";
    t << workersStarted.load() << " workers started";
   #endif
    return t;
}

void setEnabled (bool on)
{
    enabled = on;
    tracktion::graph::pulseCores.plain = ! on;
}

void setSeating ([[maybe_unused]] Seating how, [[maybe_unused]] bool eachSlowWorkerApart)
{
   #if JUCE_ANDROID
    seating = how;
    slowApart = eachSlowWorkerApart;
    seatAgain = true;
   #endif
}

void setAwake (bool on)
{
    tracktion::graph::pulseCores.awakeFor = on ? 1'000'000 : 0;
}

void watch (bool on)
{
    auto& w = tracktion::graph::pulseWatch;
    w.on = false;
    w.clear();
   #if JUCE_ANDROID
    hops = 0;
   #endif
    w.on = on;
}

juce::String watched()
{
    const auto& w = tracktion::graph::pulseWatch;
    const auto n = (double) juce::jmax (1u, w.blocks.load());
    const auto ms = [n] (juce::int64 ns) { return juce::String ((double) ns * 1.0e-6 / n, 2); };
    juce::String t;
    t << "block " << ms (w.length.load()) << " ms, called " << juce::String ((double) w.fastCalled.load() / n, 1) << " big + " << juce::String ((double) w.slowCalled.load() / n, 1)
      << " small, more later in " << juce::roundToInt (100.0 * (double) w.calledLater.load() / n) << "%, small ones resting in " << juce::roundToInt (100.0 * (double) w.slowResting.load() / n)
      << "%, " << ms (w.tail.load()) << " ms after the last track was taken";
   #if JUCE_ANDROID
    t << ", callback changed cores " << hops.load() << " times in " << (int) n << " blocks";
   #endif
    for (size_t i = 0; i < w.threads.size(); ++i)
    {
        const auto& one = w.threads[i];
        if (one.blocks.load() == 0)
            continue;
        t << " | " << (i == 0 ? juce::String ("callback") : ((int) i <= tracktion::graph::pulseCores.fastWorkers ? "big " : "small ") + juce::String (i)) << ": "
          << ms (one.busy.load()) << " ms (" << ms (one.onCore.load()) << " with a core), " << juce::String ((double) one.pieces.load() / n, 1) << " pieces, in " << juce::roundToInt (100.0 * one.blocks.load() / n) << "% of blocks, +"
          << juce::String ((double) one.late.load() * 1.0e-6 / one.blocks.load(), 2) << " ms, cpu";
        for (size_t c = 0; c < one.cpu.size(); ++c)
            if (const auto k = one.cpu[c].load(); k * 50 > one.blocks.load())
                t << " " << (int) c << ":" << juce::roundToInt (100.0 * k / one.blocks.load()) << "%";
        if (const auto woken = (double) one.woken.load(); woken > 0.0)
            t << ", woke in " << juce::roundToInt (100.0 * woken / n) << "% after " << juce::String ((double) one.delay.load() * 1.0e-6 / woken, 2) << " (worst "
              << juce::String ((double) one.longestDelay.load() * 1.0e-6, 1) << ") ms, " << juce::roundToInt (100.0 * one.shared.load() / woken) << "% on a core in use";
        t << ", kept " << juce::String ((double) one.longestKept.load() * 1.0e-6, 1) << " ms at worst";
    }
    return t;
}

/** 재생을 누르기 직전에 부른다: 일이 늘고 나서 옮기면 첫 블록이 늦는다 (메시지 스레드) */
void expectLoad()
{
   #if JUCE_ANDROID
    if (const auto audio = audioId.load(); choosy && ! callbackSeat.onFast.load() && audio > 0)
        seat (audio, callbackSeat.fastSet());
    callbackSeat.stay = true;
   #endif
}

bool isEnabled() { return enabled.load(); }

bool seatsWorkers()
{
   #if JUCE_ANDROID
    return choosy;
   #else
    return false;
   #endif
}

} // namespace pd::audioboost
