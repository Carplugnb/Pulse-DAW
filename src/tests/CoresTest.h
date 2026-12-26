#pragma once

#include "TestUtils.h"
#include "../engine/DeviceTuning.h"
#include <tracktion_graph/tracktion_graph.h>
#include <3rd_party/crill/spin_mutex.h>
#include <numeric>
#include <random>
#include <thread>

namespace tracktion::inline graph { extern std::atomic<void (*) (int index)> pulseWorkerStarted; }

/** 휴대폰마다 다른 코어 구성 (src/engine/Cores.h, tools/patches/tracktion-cores.patch). PD_SELFTEST_ONLY=cores

    기기 없이 보는 다섯 가지:
    1. 칩마다 자리가 맞게 정해지는지 (2019년부터의 흔한 칩 스물여섯)
    2. 같은 곡을 예전 방식과 지금 방식으로 나눠 만드는 것을 흉내 내어, 어느 칩에서도 나빠지지 않는지
    3. 뒤에서 앱을 설치하느라 작은 코어가 바쁜 휴대폰에서도 나빠지지 않는지 (갤럭시 A35 에서 나온 일)
    4. 진짜 스레드로: 느린 코어의 일꾼을 흉내 내어 (같은 일에 세 배 오래 쉰다) 노드마다 꼭 한 번씩 돌고, 버스와 마스터는 빠른 쪽이 맡고, 더 빨리 끝나는지
    5. 오디오 콜백(안드로이드에서 혼자 실시간이다)이 자물쇠를 기다리느라, 그것을 쥔 채 같은 코어에서 밀려난 스레드를 굶기지 않는지 */
namespace pd::test
{
namespace corestest
{
namespace tg = tracktion::graph;

struct Cluster { int count; float speed; };
struct Chip { const char* name; std::vector<Cluster> clusters; int fastThreads, slowThreads; };

/** 빠르기는 커널의 cpu_capacity ÷ 1024 언저리 (작은 코어부터 번호가 붙는다) */
inline const std::vector<Chip>& chips()
{
    static const std::vector<Chip> list {
        { "Snapdragon 8 Elite (2+6)",      { { 2, 1.0f }, { 6, 0.80f } }, 7, 0 },
        { "Snapdragon 8 Gen 3 (1+3+2+2)",  { { 1, 1.0f }, { 3, 0.80f }, { 2, 0.74f }, { 2, 0.27f } }, 6, 1 },
        { "Snapdragon 8 Gen 2 (1+4+3)",    { { 1, 1.0f }, { 4, 0.72f }, { 3, 0.26f } }, 5, 2 },
        { "Snapdragon 8 Gen 1 (1+3+4)",    { { 1, 1.0f }, { 3, 0.70f }, { 4, 0.24f } }, 4, 3 },
        { "Snapdragon 888 (1+3+4)",        { { 1, 1.0f }, { 3, 0.70f }, { 4, 0.23f } }, 4, 3 },
        { "Snapdragon 7+ Gen 2 (1+3+4)",   { { 1, 1.0f }, { 3, 0.72f }, { 4, 0.25f } }, 4, 3 },
        { "Snapdragon 6 Gen 1 (4+4)",      { { 4, 1.0f }, { 4, 0.33f } }, 4, 3 },
        { "Snapdragon 695 (2+6)",          { { 2, 1.0f }, { 6, 0.34f } }, 2, 4 },
        { "Snapdragon 680 (4+4)",          { { 4, 1.0f }, { 4, 0.45f } }, 4, 3 },
        { "Dimensity 9400 (1+3+4)",        { { 1, 1.0f }, { 3, 0.85f }, { 4, 0.58f } }, 7, 0 },
        { "Dimensity 9300 (1+3+4)",        { { 1, 1.0f }, { 3, 0.90f }, { 4, 0.62f } }, 7, 0 },
        { "Dimensity 8300 (1+3+4)",        { { 1, 1.0f }, { 3, 0.90f }, { 4, 0.28f } }, 4, 3 },
        { "Dimensity 7300 (4+4)",          { { 4, 1.0f }, { 4, 0.33f } }, 4, 3 },
        { "Dimensity 6300 (2+6)",          { { 2, 1.0f }, { 6, 0.33f } }, 2, 4 },
        { "Helio G99 (2+6)",               { { 2, 1.0f }, { 6, 0.37f } }, 2, 4 },
        { "Helio G85 (2+6)",               { { 2, 1.0f }, { 6, 0.45f } }, 2, 4 },
        { "Exynos 2400 (1+2+3+4)",         { { 1, 1.0f }, { 2, 0.78f }, { 3, 0.70f }, { 4, 0.25f } }, 6, 3 },
        { "Exynos 1480 (4+4)",             { { 4, 1.0f }, { 4, 0.34f } }, 4, 3 },
        { "Exynos 1330 (2+6)",             { { 2, 1.0f }, { 6, 0.33f } }, 2, 4 },
        { "Exynos 850 (8)",                { { 8, 1.0f } }, 7, 0 },
        { "Tensor G2 (2+2+4)",             { { 2, 1.0f }, { 2, 0.60f }, { 4, 0.18f } }, 4, 3 },
        { "Tensor G3 (1+4+4)",             { { 1, 1.0f }, { 4, 0.70f }, { 4, 0.22f } }, 5, 3 },
        { "Tensor G4 (1+3+4)",             { { 1, 1.0f }, { 3, 0.72f }, { 4, 0.23f } }, 4, 3 },
        { "Tensor G5 (1+5+2)",             { { 1, 1.0f }, { 5, 0.75f }, { 2, 0.28f } }, 6, 1 },
        { "Unisoc T606 (2+6)",             { { 2, 1.0f }, { 6, 0.43f } }, 2, 4 },
        { "Unisoc SC9863A (4+4)",          { { 4, 1.0f }, { 4, 0.75f } }, 7, 0 },
    };
    return list;
}

inline std::vector<tuning::Core> coresOf (const Chip& chip)
{
    std::vector<tuning::Core> cores;
    for (auto c = chip.clusters.rbegin(); c != chip.clusters.rend(); ++c)
        for (int i = 0; i < c->count; ++i)
            cores.push_back ({ juce::roundToInt (c->speed * 1024.0f), 0, 0 });
    return cores;
}

//==============================================================================
/** 뒤에서 하는 일이 작은 코어를 차지할 때 (앱 설치 · 백업): 작은 일꾼이 일하는 동안 often (ms 마다) 만큼의 가망으로 얼마쯤 (ms) 코어를 빼앗긴다 */
struct Busy
{
    double often = 0.0, howLong = 0.0;
    double keeps (double work, std::mt19937& rng) const
    {
        if (often <= 0.0 || std::uniform_real_distribution<double> (0.0, 1.0) (rng) > often * work)
            return 0.0;
        return std::exponential_distribution<double> (1.0 / howLong) (rng);
    }
};

/** 블록 하나를 사건 단위로 흉내 낸다. 무엇을 누구에게 줄지는 엔진이 쓰는 그 함수들이 정한다 (pulsePlanBlock · pulseSlowMayTake) */
struct Model
{
    static constexpr double block = 4.0;                       // ms
    static constexpr double wakeFast = 0.05, wakeSlow = 0.10;  // 자던 일꾼이 일을 시작할 때까지
    struct Song { std::vector<double> tracks; double busses = 0.08, master = 0.35; double work() const { return std::accumulate (tracks.begin(), tracks.end(), busses + master); } };

    const tuning::Seats seats;
    const bool before; // 0.19: 빠른 코어만 여섯까지, 트랙은 놓인 차례대로

    double finish (const Song& song, std::mt19937& rng, const Busy& busy = {}, tg::PulseSlowCores* watch = nullptr) const
    {
        struct Thread { double speed; bool fast, awake; double at; };
        std::vector<double> fastCores, slowCores;
        for (const auto i : seats.fast) fastCores.push_back (seats.speeds[(size_t) i]);
        for (const auto i : seats.slow) slowCores.push_back (seats.speeds[(size_t) i]);
        std::shuffle (fastCores.begin(), fastCores.end(), rng); // 어느 스레드가 어느 코어에 앉는지는 시스템이 정한다
        const auto numFast = before ? juce::jmin (6, (int) fastCores.size()) : seats.fastThreads, numSlow = before ? 0 : seats.slowThreads;

        const auto planWith = [&] (bool slowOnesBusy)
        {
            return tg::pulsePlanBlock (song.work() / block, { numFast - 1, numSlow }, seats.fastSpeed, seats.slowSpeed, seats.slowFirst && ! before, slowOnesBusy);
        };
        auto plan = planWith (false);
        if (watch != nullptr && numSlow > 0)
            if (const auto slowOnes = watch->next (block * 1.0e6, plan.atOnce.slow > 0); slowOnes != tg::PulseSlowCores::State::working)
            {
                plan = planWith (true);
                if (slowOnes == tg::PulseSlowCores::State::trying)
                    for (int i = 0; i < numSlow; ++i)
                        watch->note (tg::PulseSlowCores::trialWork, (juce::int64) (busy.keeps ((double) tg::PulseSlowCores::trialWork * 1.0e-6, rng) * 1.0e6));
            }
        std::uniform_real_distribution<double> late (0.6, 1.4);
        std::vector<Thread> threads;
        for (int i = 0; i < numFast; ++i)
            threads.push_back ({ fastCores[(size_t) i], true, i == 0, 0.0 });
        for (int i = 0; i < numSlow; ++i)
            threads.push_back ({ slowCores[(size_t) i], false, false, 0.0 });
        const auto call = [&] (tg::PulseCall c)
        {
            int fast = c.fast, slow = c.slow, called = 0;
            for (size_t i = 1; i < threads.size(); ++i)
                if (auto& t = threads[i]; (t.fast ? fast : slow)-- > 0 && ! t.awake)
                {
                    t.awake = true;
                    t.at = threads[0].at + 0.004 + (t.fast ? wakeFast : wakeSlow) * late (rng);
                    ++called;
                }
            if (called > 0)
                threads[0].at += 0.004 + 0.002 * called;
        };
        call (plan.atOnce);

        auto order = song.tracks;
        if (! before)
            std::sort (order.rbegin(), order.rend());
        auto left = std::accumulate (order.begin(), order.end(), 0.0), done = 0.0;
        auto fastPower = seats.fastSpeed * (double) (1 + plan.atOnce.fast);
        for (size_t begin = 0, end = order.size(), stage = 0; begin < end;)
        {
            Thread* next = nullptr;
            for (auto& t : threads)
                if (t.awake && (next == nullptr || t.at < next->at))
                    next = &t;
            if (next == &threads[0] && stage < 2 && next->at > (stage == 0 ? tg::pulseShareOfOneThread : tg::pulseHandsFull) * block)
            {
                call (++stage == 1 ? plan.soon : plan.late);
                fastPower = seats.fastSpeed * (double) numFast;
            }
            const auto cost = next->fast ? order[begin] : order[end - 1];
            if (! next->fast && ! tg::pulseSlowMayTake (cost, left - cost, next->speed, fastPower))
            {
                next->awake = false;
                threads.erase (threads.begin() + (next - threads.data()));
                continue;
            }
            if (next->fast)
                ++begin;
            else
                --end;
            left -= cost;
            const auto kept = next->fast ? 0.0 : busy.keeps (cost / next->speed, rng);
            if (watch != nullptr && ! next->fast)
                watch->note ((juce::int64) (cost / next->speed * 1.0e6), (juce::int64) (kept * 1.0e6));
            next->at += cost / next->speed + kept + 0.001;
            done = juce::jmax (done, next->at);
        }
        return done + (song.busses + song.master) / seats.fastSpeed;
    }
};

/** 곡을 seconds 초 틀 때 끊기는 번 수: 늦은 만큼 버퍼(ms)가 받아 준다 */
inline int dropoutsIn (const Model& model, int tracks, double seconds, const Busy& busy, bool watched, double buffer = 12.0)
{
    std::mt19937 rng (31);
    std::lognormal_distribution<double> cost (std::log (0.2) - 0.245, 0.7);
    Model::Song song;
    for (int i = 0; i < tracks; ++i)
        song.tracks.push_back (cost (rng));
    auto watch = std::make_unique<tg::PulseSlowCores>();
    int drops = 0;
    auto behind = 0.0;
    for (int i = 0; i < (int) (seconds * 1000.0 / Model::block); ++i)
    {
        behind = juce::jmax (0.0, behind + model.finish (song, rng, busy, watched ? watch.get() : nullptr) - Model::block);
        if (behind > buffer)
        {
            ++drops;
            behind = 0.0;
        }
    }
    return drops;
}

/** 스물에 열아홉 번은 제때 끝나는 가장 많은 트랙 수 */
inline int mostTracks (const Model& model)
{
    int most = 0;
    for (int n = 2; n <= 160; n += 2)
    {
        std::mt19937 rng ((unsigned) (n * 131 + 5));
        std::lognormal_distribution<double> cost (std::log (0.2) - 0.245, 0.7); // 트랙 하나에 0.2 ms 언저리, 몇은 훨씬 무겁다
        int late = 0;
        constexpr int tries = 100;
        for (int k = 0; k < tries; ++k)
        {
            Model::Song song;
            for (int i = 0; i < n; ++i)
                song.tracks.push_back (cost (rng));
            late += model.finish (song, rng) > 0.85 * Model::block ? 1 : 0;
        }
        if (late > tries / 20)
            break;
        most = n;
    }
    return most;
}

//==============================================================================
// 진짜 스레드로. 일은 '쉬기' 로 흉내 낸다: 코어가 둘뿐인 시험 기계에서도 스레드가 나란히 돈다
inline thread_local bool onSlowCore = false;

struct Sleeper final : public tg::Node
{
    Sleeper (int micros, std::vector<std::unique_ptr<tg::Node>> from) : cost (micros), inputs (std::move (from)) {}
    tg::NodeProperties getNodeProperties() override
    {
        tg::NodeProperties p;
        p.hasAudio = true;
        p.numberOfChannels = 1;
        p.nodeID = (size_t) this;
        return p;
    }
    std::vector<tg::Node*> getDirectInputNodes() override
    {
        std::vector<tg::Node*> v;
        for (auto& n : inputs)
            v.push_back (n.get());
        return v;
    }
    bool isReadyToProcess() override
    {
        return std::all_of (inputs.begin(), inputs.end(), [] (auto& n) { return n->hasProcessed(); });
    }
    void process (ProcessContext& pc) override
    {
        ++runs;
        ++(onSlowCore ? slowRuns : fastRuns);
        if (cost > 0)
            std::this_thread::sleep_for (std::chrono::microseconds (onSlowCore ? cost * 3 : cost));
        if (const auto ms = jamOnSlow.load(); ms > 0 && onSlowCore)
            std::this_thread::sleep_for (std::chrono::milliseconds (ms));
        choc::buffer::setAllSamples (pc.buffers.audio, [] { return 0.0f; });
        for (auto& n : inputs)
            choc::buffer::add (pc.buffers.audio, n->getProcessedOutput().audio);
        if (inputs.empty())
            choc::buffer::setAllSamples (pc.buffers.audio, [] { return 1.0f; });
    }
    int cost; // µs
    std::atomic<int> jamOnSlow { 0 }; // ms
    std::atomic<int> runs { 0 }, slowRuns { 0 }, fastRuns { 0 };
    std::vector<std::unique_ptr<tg::Node>> inputs;
};

/** 스물네 트랙 → 버스 셋 → 마스터 */
struct Phone
{
    Phone (int fastWorkers, int slowWorkers, bool plain, bool trustSlow = true)
        : saved { tg::pulseCores.fastWorkers, tg::pulseCores.fastSpeed, tg::pulseCores.slowSpeed, tg::pulseCores.slowFirst },
          hook (tg::pulseWorkerStarted.load())
    {
        tg::pulseCores.fastWorkers = fastWorkers;
        tg::pulseCores.fastSpeed = 1.0f;
        tg::pulseCores.slowSpeed = 1.0f / 3.0f;
        tg::pulseCores.slowFirst = true;
        tg::pulseCores.plain = plain;
        tg::pulseCores.trustSlow = trustSlow; // 시험 기계가 바빠서 늦게 깨는 것까지 세지 않게
        tg::pulseSlowCores.reset();
        tg::pulseWorkerStarted = [] (int index) { onSlowCore = index >= tg::pulseCores.fastWorkers; };
        player = std::make_unique<tg::LockFreeMultiThreadedNodePlayer> (tg::getPoolCreatorFunction (tg::ThreadPoolStrategy::lightweightSemHybrid));
        player->pulseSetLive (true);
        player->setNumThreads ((size_t) (fastWorkers + slowWorkers));
        std::vector<std::unique_ptr<tg::Node>> busses;
        for (int b = 0; b < 3; ++b)
        {
            std::vector<std::unique_ptr<tg::Node>> tracks;
            for (int i = 0; i < 8; ++i)
            {
                // 가벼운 것 여럿, 무거운 것 둘 (맨 뒤에: 놓인 차례대로 만들면 이것이 마지막까지 남는다)
                auto t = std::make_unique<Sleeper> (b == 2 && i >= 6 ? 3000 : 300 + 60 * i, std::vector<std::unique_ptr<tg::Node>>());
                nodes.push_back (t.get());
                tracks.push_back (std::move (t));
            }
            auto bus = std::make_unique<Sleeper> (200, std::move (tracks));
            shared.push_back (bus.get());
            busses.push_back (std::move (bus));
        }
        auto master = std::make_unique<Sleeper> (400, std::move (busses));
        shared.push_back (master.get());
        player->setNode (std::move (master), 48000.0, samples);
    }
    ~Phone()
    {
        player.reset();
        tg::pulseCores.fastWorkers = std::get<0> (saved);
        tg::pulseCores.fastSpeed = std::get<1> (saved);
        tg::pulseCores.slowSpeed = std::get<2> (saved);
        tg::pulseCores.slowFirst = std::get<3> (saved);
        tg::pulseCores.plain = false;
        tg::pulseCores.trustSlow = false;
        tg::pulseSlowCores.reset();
        tg::pulseWorkerStarted = hook;
    }
    float block()
    {
        out.clear();
        tg::Node::ProcessContext pc { (choc::buffer::FrameCount) samples, juce::Range<int64_t>::withStartAndLength (at, samples), { out, midi } };
        player->process (pc);
        at += samples;
        return out.getSample (0, 50);
    }
    static constexpr int samples = 960; // 20 ms
    std::unique_ptr<tg::LockFreeMultiThreadedNodePlayer> player;
    std::vector<Sleeper*> nodes, shared;
    choc::buffer::ChannelArrayBuffer<float> out { 1, (choc::buffer::FrameCount) samples };
    tracktion::engine::MidiMessageArray midi;
    int64_t at = 0;
    const std::tuple<int, float, float, bool> saved;
    void (*const hook) (int);
};
} // namespace corestest

#if JUCE_LINUX || JUCE_ANDROID
namespace corestest
{
/** 보통 스레드가 자물쇠를 쥐고 3 ms 어치 일을 하는 동안, 같은 코어에 앉은 실시간 스레드가 그 자물쇠를 기다린 시간 (ms).
    돌며 기다리면 쥔 쪽은 커널이 끼어들 때까지(1초에 한 번, 0.05초) 돌지 못한다. 실시간으로 올릴 수 없는 기계면 음수. */
template <typename Take, typename Give>
double realtimeWait (Take take, Give give)
{
    cpu_set_t seat;
    CPU_ZERO (&seat);
    if (sched_getaffinity (0, sizeof (seat), &seat) != 0)
        return -1.0;
    int core = 0;
    while (core < CPU_SETSIZE && ! CPU_ISSET (core, &seat))
        ++core;
    CPU_ZERO (&seat);
    CPU_SET (core, &seat);

    std::atomic<bool> held { false };
    std::atomic<double> waited { -1.0 };
    std::thread owner ([&]
    {
        sched_setaffinity (0, sizeof (seat), &seat);
        const auto worked = [] { timespec t {}; clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t); return (double) t.tv_sec * 1000.0 + (double) t.tv_nsec / 1.0e6; };
        take();
        held = true;
        for (const auto from = worked(); worked() - from < 3.0;) {}
        give();
    });
    std::thread audio ([&]
    {
        sched_setaffinity (0, sizeof (seat), &seat);
        sched_param how {};
        how.sched_priority = 2;
        if (pthread_setschedparam (pthread_self(), SCHED_FIFO, &how) != 0)
            return;
        while (! held)
            std::this_thread::sleep_for (std::chrono::microseconds (100));
        const auto from = juce::Time::getMillisecondCounterHiRes();
        take();
        waited = juce::Time::getMillisecondCounterHiRes() - from;
        give();
    });
    owner.join();
    audio.join();
    return waited;
}
}
#endif

inline void selfTestCores (Checker& check)
{
    using namespace corestest;
    using juce::String;

    // ---- 1. 자리 ----
    {
        juce::StringArray wrong;
        for (const auto& chip : chips())
        {
            const auto s = tuning::planSeats (coresOf (chip));
            if (s.fastThreads != chip.fastThreads || s.slowThreads != chip.slowThreads || (int) (s.fast.size() + s.slow.size()) != (int) coresOf (chip).size())
                wrong.add (String (chip.name) + ": " + s.describe());
        }
        check (wrong.isEmpty(), "every kind of chip gets its seats (" + String ((int) chips().size()) + " chips) " + wrong.joinIntoString (", "));

        // 커널이 코어의 힘을 알려 주지 않는 옛 기기: 클럭 × 코어의 종류로
        using tuning::Core;
        std::vector<Core> old;
        for (int i = 0; i < 6; ++i) old.push_back ({ 0, 2000000, 0x41d05 });   // A55 2.0 GHz
        for (int i = 0; i < 2; ++i) old.push_back ({ 0, 2200000, 0x41d0b });   // A76 2.2 GHz
        const auto byKind = tuning::planSeats (old);
        check (byKind.fastThreads == 2 && byKind.slowThreads == 4 && byKind.slowFirst && byKind.fast == std::vector<int> { 6, 7 } && byKind.slowSpeed > 0.25f && byKind.slowSpeed < 0.5f,
               "without the kernel's numbers the kind of core and its clock tell (" + byKind.describe() + ")");
        for (auto& c : old) c.part = 0;
        for (int i = 0; i < 6; ++i) old[(size_t) i].maxFreq = 1600000;
        const auto byClock = tuning::planSeats (old);
        check (byClock.fast.size() == 2 && byClock.slowThreads == 4, "and with nothing but the clocks, those (" + byClock.describe() + ")");
        const auto unknown = tuning::planSeats (std::vector<Core> (4));
        check (unknown.fastThreads == 4 && unknown.slowThreads == 0 && ! unknown.alike && tuning::planSeats (std::vector<Core> (8, Core { 1024, 2000000, 0x41d05 })).alike,
               "cores that tell nothing are all used alike, which is not the same as knowing that they are");
        const auto lonely = tuning::planSeats ({ { 300, 0, 0 }, { 300, 0, 0 }, { 300, 0, 0 }, { 480, 0, 0 }, { 480, 0, 0 }, { 1024, 0, 0 } });
        check (lonely.fast.size() >= 3, "one very fast core does not work alone (" + lonely.describe() + ")");
        check (tuning::seats().threads() >= 1 && tuning::audioThreadCount() == tuning::seats().threads(), "this machine has seats too (" + tuning::seats().describe() + ")");
    }

    // ---- 2. 흉내: 곡에 넣을 수 있는 트랙 수 ----
    {
        juce::StringArray worse;
        auto product = 1.0, budget = 1.0;
        int budgets = 0;
        for (const auto& chip : chips())
        {
            const auto seats = tuning::planSeats (coresOf (chip));
            const auto was = mostTracks ({ seats, true }), now = mostTracks ({ seats, false });
            const auto gain = (double) now / (double) juce::jmax (1, was);
            check.note ("model " + String (chip.name).paddedRight (' ', 32) + String (was).paddedLeft (' ', 4) + " -> " + String (now).paddedLeft (' ', 4) + " tracks  x" + String (gain, 2));
            product *= gain;
            if (seats.fast.size() == 2)
            {
                budget *= gain;
                ++budgets;
            }
            if (now < was)
                worse.add (String (chip.name) + " " + String (was) + " -> " + String (now));
        }
        const auto mean = std::pow (product, 1.0 / (double) chips().size()), cheap = std::pow (budget, 1.0 / (double) juce::jmax (1, budgets));
        check.note ("model, the mean of all chips: x" + String (mean, 2) + ", phones with two fast cores: x" + String (cheap, 2));
        check (worse.isEmpty() && mean > 1.3 && cheap > 1.5, "in the model no chip does worse than before, on average x" + String (mean, 2) + ", phones with two fast cores x" + String (cheap, 2)
                   + " " + worse.joinIntoString (", "));
    }

    // ---- 3. 작은 코어가 다른 일로 바쁜 휴대폰 ----
    {
        // 재는 것부터: 코어를 못 받으면 쉬고, 시험해 보고, 잘 되면 돌아온다. 거듭 못 받으면 더 오래 쉰다
        using State = tg::PulseSlowCores::State;
        auto watch = std::make_unique<tg::PulseSlowCores>();
        const auto run = [&watch] (double seconds, juce::int64 worked, juce::int64 kept)
        {
            auto state = watch->now();
            for (int i = 0; i < juce::roundToInt (seconds * 250.0); ++i)
            {
                watch->note (worked, kept);
                state = watch->next (4.0e6, true);
            }
            return state;
        };
        check (watch->next (4.0e6, false) == State::unknown && watch->next (4.0e6, true) == State::trying, "slow cores are tried out before they are needed for the first time");
        check (run (1.1, 100'000, 10'000) == State::working && run (20.0, 500'000, 100'000) == State::working && watch->timesRested() == 0, "and go on working as long as they mostly get to it");
        watch->note (300'000, 9'000'000);
        const auto after = watch->next (4.0e6, true);
        check (after == State::resting && watch->timesRested() == 1, "one that was kept from its work for 9 ms sends them to rest");
        auto blocks = 0;
        while (watch->next (4.0e6, true) == State::resting && blocks < 100000)
            ++blocks;
        check (watch->next (4.0e6, true) == State::trying && std::abs (blocks * 0.004 - 2.0) < 0.05, "for two seconds (" + String (blocks * 0.004, 2) + ")");
        check (run (1.1, 50'000, 2'000) == State::working, "then they are tried out, and come back when that goes well");
        run (0.1, 50'000, 90'000);
        check (watch->now() == State::resting && watch->timesRested() == 2, "many small delays add up");
        blocks = 0;
        while (watch->next (4.0e6, true) == State::resting && blocks < 100000)
            ++blocks;
        const auto longer = blocks * 0.004;
        run (0.2, 50'000, 200'000);
        check (longer > 3.9 && watch->now() == State::resting, "the next rest is longer (" + String (longer, 2) + " s), and a trial that goes wrong is over at once");
        for (int i = 0; i < 100000 && watch->now() != State::trying; ++i)
            watch->next (4.0e6, true);
        for (int i = 0; i < 300; ++i)
            watch->next (4.0e6, true);
        check (watch->now() == State::resting, "workers that don't even come to their trial stay away");
        watch->reset();
        run (2.0, 100'000, 1'000);
        for (int i = 0; i < 2400; ++i)
            watch->next (4.0e6, false);
        const auto still = watch->now();
        for (int i = 0; i < 200; ++i)
            watch->next (4.0e6, false);
        check (still == State::working && watch->now() == State::unknown, "and what they did ten seconds ago counts no more");

        // 흉내: 20초 동안 틀어 놓고 끊긴 번. 앱을 설치하는 동안의 작은 코어 (일 25 ms 에 한 번쯤, 12 ms 쯤 빼앗긴다)
        const Busy installing { 0.04, 12.0 };
        juce::StringArray worse;
        int unwatched = 0, watched = 0, was = 0;
        for (const auto& chip : chips())
        {
            const auto seats = tuning::planSeats (coresOf (chip));
            const auto tracks = juce::roundToInt (0.75 * mostTracks ({ seats, true }));
            const auto old = dropoutsIn ({ seats, true }, tracks, 20.0, installing, false), blind = dropoutsIn ({ seats, false }, tracks, 20.0, installing, false),
                       now = dropoutsIn ({ seats, false }, tracks, 20.0, installing, true), calm = dropoutsIn ({ seats, false }, tracks, 20.0, {}, true);
            check.note ("busy phone " + String (chip.name).paddedRight (' ', 32) + String (tracks).paddedLeft (' ', 3) + " tracks, dropouts in 20 s: before " + String (old) + ", without the watch "
                        + String (blind) + ", now " + String (now) + ", and in a calm one " + String (calm));
            was += old;
            unwatched += blind;
            watched += now;
            if (now > old + 3 || calm > 0)
                worse.add (String (chip.name) + " " + String (old) + " -> " + String (now));
        }
        check (worse.isEmpty() && unwatched > 10 * watched, "on a phone whose slow cores are busy with something else no chip does much worse than before (dropouts " + String (was) + " -> " + String (watched)
                   + ", " + String (unwatched) + " if nobody watched) " + worse.joinIntoString (", "));
    }

    // ---- 4. 진짜 스레드 ----
    {
        const auto run = [] (Phone& p, int blocks, bool& right)
        {
            std::vector<double> took;
            for (int i = 0; i < blocks; ++i)
            {
                const auto t = juce::Time::getMillisecondCounterHiRes();
                right = std::abs (p.block() - 24.0f) < 0.001f && right;
                took.push_back (juce::Time::getMillisecondCounterHiRes() - t);
            }
            std::sort (took.begin(), took.end());
            return took[took.size() / 2];
        };
        auto right = true;
        double was = 0.0, now = 0.0;
        {
            Phone p (1, 4, true); // 빠른 코어 둘 (부른 쪽까지)
            run (p, 10, right);
            was = run (p, 30, right);
        }
        {
            Phone p (1, 4, false);
            run (p, 10, right);
            now = run (p, 60, right);
            auto once = true;
            int slowTracks = 0, slowShared = 0, heavyOnSlow = 0;
            for (auto* n : p.nodes)
            {
                once = once && n->runs == 70;
                slowTracks += n->slowRuns;
                heavyOnSlow += n->cost > 1000 ? n->slowRuns.load() : 0;
            }
            for (auto* n : p.shared)
            {
                once = once && n->runs == 70;
                slowShared += n->slowRuns;
            }
            check (right && once, "every track, bus and the master run once in a block, whoever does it");
            check (slowTracks > 70 && heavyOnSlow <= 1, "slow cores take light tracks (" + String ((double) slowTracks / 70.0, 1) + " in a block) and leave the heavy ones (" + String (heavyOnSlow) + ")");
            check (slowShared <= 4, "what everybody waits for stays on the fast cores (" + String (slowShared) + " of 280 on slow ones)");
            check (now < was * 0.85, "and a block is done sooner: " + String (was, 1) + " -> " + String (now, 1) + " ms");
        }
        {
            // 느린 코어의 일꾼이 트랙을 쥔 채 멈추면 (다른 앱이 그 코어를 쓴다) 다음 블록부터 맡기지 않는다
            Phone p (1, 4, false, false);
            run (p, 60, right); // 처음 1초는 시험해 본다
            for (auto* n : p.nodes)
                n->jamOnSlow = 45;
            for (int i = 0; i < 6 && tg::pulseSlowCores.now() == tg::PulseSlowCores::State::working; ++i)
                run (p, 1, right);
            const auto rests = tg::pulseSlowCores.timesRested();
            run (p, 1, right);
            const auto count = [&p] { return std::accumulate (p.nodes.begin(), p.nodes.end(), 0, [] (int sum, auto* n) { return sum + n->slowRuns.load(); }); };
            const auto before = count();
            run (p, 20, right);
            check (right && rests >= 1 && count() == before, "a slow core that is kept from its work gets none for a while (" + String (rests) + " rests, " + String (count() - before) + " tracks)");
        }
        {
            // 많은 스레드가 짧은 일을 두고 다투어도 셈이 맞는다
            Phone p (3, 4, false);
            auto ok = true;
            for (auto* n : p.nodes)
                n->cost = 0;
            for (auto* n : p.shared)
                n->cost = 0;
            p.player->pulseSetLive (false); // 블록마다 모두 부른다
            for (int i = 0; i < 20000; ++i)
                ok = std::abs (p.block() - 24.0f) < 0.001f && ok;
            for (auto* n : p.nodes)
                ok = ok && n->runs == 20000;
            check (ok, "twenty thousand blocks fought over by eight threads all add up");
        }
    }

   #if JUCE_LINUX || JUCE_ANDROID
    // 5. 자물쇠: 갤럭시 S24 에서 소리와 화면이 2초 넘게 멈췄다 (tools/patch_tracktion.sh 의 15)
    {
        const auto see = [&check] (const char* name, double ms)
        {
            if (ms < 0.0)
                std::cout << "       (no real-time threads here: " << name << " not tried)" << std::endl;
            else
                check (ms < 60.0, String ("a real-time thread waiting for ") + name + " lets its owner finish (" + String (ms, 1) + " ms for 3 ms of work)");
        };
        juce::SpinLock a;
        see ("juce::SpinLock", realtimeWait ([&a] { a.enter(); }, [&a] { a.exit(); }));
        tg::RealTimeSpinLock b;
        see ("RealTimeSpinLock", realtimeWait ([&b] { b.lock(); }, [&b] { b.unlock(); }));
        crill::spin_mutex c;
        see ("crill::spin_mutex", realtimeWait ([&c] { c.lock(); }, [&c] { c.unlock(); }));
    }
   #endif
}

} // namespace pd::test
