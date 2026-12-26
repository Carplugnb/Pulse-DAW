#include "DeviceScenario.h"
#include "../engine/AudioBoost.h"
#include "../engine/DeviceTuning.h"
#include "../engine/StallTrace.h"
#include "../engine/Sounds.h"
#include "../ui/SystemInfo.h"
#include <fstream>
#include <map>
#if JUCE_LINUX || JUCE_ANDROID
 #include <sched.h>
 #include <sys/resource.h>
 #include <unistd.h>
#endif

namespace pd
{

/** 4: 한계 재기. 켜지는 시간 · 출력 지연 · 트랙을 늘려 가며 끊기지 않는 수 · 화면이 따라오는지 · 큰 프로젝트를 여는 시간.
    점수를 매기는 시험이 아니라 숫자를 남기는 시험이다 (summary.txt 의 BENCH 줄). */
namespace
{
/** 이 앱이 지금까지 쓴 CPU 시간 (ms, 모든 코어를 더한 것) */
double cpuTimeMs()
{
   #if JUCE_LINUX || JUCE_ANDROID
    rusage u {};
    if (getrusage (RUSAGE_SELF, &u) == 0)
        return (double) (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000.0 + (double) (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1000.0;
   #endif
    return 0.0;
}

/** 스레드마다 지금까지 쓴 CPU 시간 (ms). 이름이 같은 것은 더한다 */
std::map<std::string, double> threadTimes()
{
    std::map<std::string, double> times;
   #if JUCE_LINUX || JUCE_ANDROID
    for (const auto& task : juce::File ("/proc/self/task").findChildFiles (juce::File::findDirectories, false))
    {
        const auto folder = task.getFullPathName().toStdString();
        std::string name;
        std::getline (std::ifstream (folder + "/comm") >> std::ws, name);
        double ns = 0.0;
        if (std::ifstream (folder + "/schedstat") >> ns)
            times[name] += ns / 1.0e6;
    }
   #endif
    return times;
}

/** 그동안 CPU 를 가장 많이 쓴 스레드들: "AudioTrack 12.3, main 4.0" (한 코어의 %) */
juce::String busiestThreads (const std::map<std::string, double>& before, double ms, int most = 8)
{
    std::vector<std::pair<double, std::string>> used;
    for (const auto& [name, t] : threadTimes())
        if (const auto was = before.find (name); true)
            used.push_back ({ (t - (was != before.end() ? was->second : 0.0)) * 100.0 / ms, name });
    std::sort (used.rbegin(), used.rend());
    juce::StringArray s;
    for (const auto& [share, name] : used)
        if (share >= 0.1 && s.size() < most)
            s.add (juce::String (name) + " " + juce::String (share, 1));
    return s.joinIntoString (", ");
}

/** 재는 동안 코어들의 클럭 (가장 높은 클럭의 %). 클럭이 같은 이웃끼리 묶는다: "0-5 81%, 6-7 100%". 읽을 수 없는 기기에서는 비어 있다 */
struct Clocks
{
    void clear() { sums.assign (sums.size(), 0.0); times = 0; }
    void sample()
    {
       #if JUCE_LINUX || JUCE_ANDROID
        if (tops.empty())
            for (int i = 0; i < juce::SystemStats::getNumCpus(); ++i)
                tops.push_back (read (i, "cpuinfo_max_freq"));
        sums.resize (tops.size());
        for (int i = 0; i < (int) tops.size(); ++i)
            sums[(size_t) i] += read (i, "scaling_cur_freq");
        ++times;
       #endif
    }
    juce::String describe() const
    {
        juce::StringArray s;
        for (size_t i = 0, j = 0; i < tops.size() && times > 0; i = j)
        {
            auto sum = 0.0;
            for (j = i; j < tops.size() && juce::exactlyEqual (tops[j], tops[i]); ++j)
                sum += sums[j];
            if (tops[i] > 0.0 && sum > 0.0)
                s.add (juce::String (i) + (j - i > 1 ? "-" + juce::String (j - 1) : juce::String()) + " " + juce::String (juce::roundToInt (sum * 100.0 / (tops[i] * times * (double) (j - i)))) + "%");
        }
        return s.isEmpty() ? juce::String ("not readable") : s.joinIntoString (", ");
    }

private:
    static double read (int core, const char* name)
    {
        double v = 0.0;
       #if JUCE_LINUX || JUCE_ANDROID
        std::ifstream ("/sys/devices/system/cpu/cpu" + std::to_string (core) + "/cpufreq/" + name) >> v;
       #endif
        return v;
    }
    std::vector<double> tops, sums;
    int times = 0;
};
Clocks clocks;

/** 트랙 수마다 견주는 방식들: 예전 방식 · 지금 방식(큰 일꾼이 저마다 제 코어에) · 자리를 시스템에 맡기는 것 · 작은 일꾼도 제 코어에 · 깨어 기다리는 것 ·
    지금 방식에 버퍼까지 저절로 (AudioBoost.h 의 Seating). seats: 자리를 가리는 칩에서만 뜻이 있다 */
using audioboost::Seating;
struct BenchMode
{
    const char* name;
    bool boost;
    Seating seating;
    bool ownSlow, awake, autoBuffer, seats;
    bool likeTheApp() const { return boost && seating == Seating::chairs && ! ownSlow && ! awake; } // 앱이 곡을 틀 때 쓰는 방식
};
const BenchMode modes[] = { { "old", false, Seating::together, false, false, false, false },
                            { "new", true, Seating::chairs, false, false, false, false },
                            { "together", true, Seating::together, false, false, false, true },
                            { "own", true, Seating::chairs, true, false, false, true },
                            { "awake", true, Seating::chairs, false, true, false, false },
                            { "auto", true, Seating::chairs, false, false, true, false } };
constexpr int rounds = 2;         // 모두를 번갈아 두 번: 기기가 잠깐 바쁜 때가 한 방식에만 걸리지 않게
constexpr int pollsInRound = 25;  // 0.1초씩

/** 켠 지 얼마 안 된 기기는 뒤에서 앱을 설치하느라 바쁘다 (Test Lab 의 기기는 늘 그렇다). 작은 코어마다 잠깐씩 헛일을 해 보고 코어를 얼마나
    못 받았는지로 안다: 1초마다 못 받은 몫(0~1) */
struct CalmProbe final : public juce::Thread
{
    CalmProbe() : Thread ("Calm probe") { startThread(); }
    ~CalmProbe() override { stopThread (2000); }
    void run() override
    {
       #if JUCE_LINUX || JUCE_ANDROID
        const auto now = [] (clockid_t clock) { timespec t {}; clock_gettime (clock, &t); return (double) t.tv_sec * 1000.0 + (double) t.tv_nsec * 1.0e-6; };
        auto cores = tuning::seats().slow;
        if (cores.empty())
            cores = tuning::seats().fast;
        for (double wall = 0.0, had = 0.0, since = now (CLOCK_MONOTONIC); ! threadShouldExit();)
        {
            for (const auto core : cores)
            {
                cpu_set_t only;
                CPU_ZERO (&only);
                CPU_SET (core, &only);
                sched_setaffinity (0, sizeof (only), &only);
                const auto w = now (CLOCK_MONOTONIC), c = now (CLOCK_THREAD_CPUTIME_ID);
                while (now (CLOCK_THREAD_CPUTIME_ID) - c < 1.0) {}
                wall += now (CLOCK_MONOTONIC) - w;
                had += now (CLOCK_THREAD_CPUTIME_ID) - c;
            }
            if (const auto t = now (CLOCK_MONOTONIC); t - since > 1000.0)
            {
                kept = 1.0 - had / wall;
                calmFor = kept < 0.12 ? calmFor + (t - since) : 0.0;
                wall = had = 0.0;
                since = t;
            }
            wait (20);
        }
       #endif
    }
    std::atomic<double> kept { 0.0 }, calmFor { 0.0 }; // 몫 · 조용한 지 몇 ms
};

/** 흔히 함께 쓰는 악기들 (녹음 여덟 · 합성 넷) */
const char* const band[] = { "grand", "finger", "strings", "clean", "supersaw", "tine", "brass", "warmpad", "marimba", "acid", "flute", "organ-jazz" };
}

/** 녹음 악기와 신스를 섞은 트랙이 그만큼 될 때까지 더한다 */
void DeviceScenario::benchTracks (int wanted)
{
    then (100, [this, wanted]
    {
        if (std::all_of (std::begin (benchStopped_), std::end (benchStopped_), [] (bool stopped) { return stopped; }))
            return;
        const auto t = juce::Time::getMillisecondCounterHiRes();
        const auto had = session_.tracks().size();
        session_.batch ("Bench", [&]
        {
            while (session_.tracks().size() < wanted)
            {
                const auto i = session_.tracks().size();
                auto* track = session_.addSoundTrack (band[(size_t) i % std::size (band)], juce::String (i + 1));
                auto* clip = track != nullptr ? session_.createClip (*track, 0.0, 16.0) : nullptr;
                if (clip == nullptr)
                    break;
                // 8분음표 펼침 + 마디마다 화음: 한 트랙에서 네댓 소리가 늘 겹친다
                const auto* patch = sounds::PatchBank::get().find (session_.sound (*track));
                const auto root = patch != nullptr ? juce::jlimit (patch->lowest, juce::jmax (patch->lowest, patch->highest - 14), 57) : 57;
                static const int steps[] = { 0, 7, 12, 4, 7, 14, 12, 7 };
                for (int n = 0; n < 32; ++n)
                    clip->getSequence().addNote (root + steps[n % 8], te::BeatPosition::fromBeats (n * 0.5), te::BeatDuration::fromBeats (0.9), 70 + (n * 13) % 50, 0, nullptr);
                for (int bar = 0; bar < 4; ++bar)
                    for (const auto k : { 0, 4, 7 })
                        clip->getSequence().addNote (root + k, te::BeatPosition::fromBeats (bar * 4.0), te::BeatDuration::fromBeats (3.8), 80, 0, nullptr);
                session_.setVolumeDb (*track, -18.0f, false);
                if (i % 4 == 1)
                    session_.addEffect (*track, "compressor");
                if (i % 4 == 2)
                    session_.addEffect (*track, "4bandEq");
                if (i % 8 == 3)
                    session_.addEffect (*track, "reverb");
            }
        });
        log ("BENCH " + juce::String (session_.tracks().size() - had) + " tracks added in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t)) + " ms");
    });
    waitUntil ("sounds ready", 60000, [this]
    {
        for (auto* t : session_.tracks())
            if (auto* s = soundsOf (session_.instrumentOf (*t)); s != nullptr && (s->isLoading() || s->progress() < 1.0f))
                return false;
        return true;
    });
}

/** 방식들을 번갈아 재서 남긴다. early: 켜자마자, 기기가 뒤에서 바쁠 때 예전 방식과 지금 방식만 (이름 뒤에 _early) */
void DeviceScenario::benchModes (int wanted, bool early)
{
    for (int turn = 0; turn < rounds * (int) std::size (modes); ++turn)
    {
        const auto mode = turn % (int) std::size (modes);
        const auto last = turn >= (rounds - 1) * (int) std::size (modes);
        if ((modes[mode].seats && ! audioboost::seatsWorkers()) || (early && mode > 1))
            continue;
        then (200, [this, mode, turn]
        {
            if (turn < (int) std::size (modes))
                benchDrops_[mode] = 0;
            if (benchStopped_[mode])
                return;
            audioboost::setEnabled (modes[mode].boost);
            audioboost::setSeating (modes[mode].seating, modes[mode].ownSlow);
            audioboost::setAwake (modes[mode].awake);
            session_.setAutoBuffer (modes[mode].autoBuffer);
            session_.seek (0.0);
            if (! session_.isPlaying())
                session_.togglePlay();
            worstGapMs_ = lastPoll_ = 0.0;
            benchLate_ = lateSounds();
        });
        // 1초 자리를 잡은 뒤부터 센다 (시작하는 순간의 그래프 만들기는 따로 본다)
        then (1000, [this, mode]
        {
            if (benchStopped_[mode])
                return;
            if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
                xruns0_ = dev->getXRunCount();
            audioboost::takeLoad();
            audioboost::watch (true);
            clocks.clear();
            benchThreads0_ = threadTimes();
            t0_ = juce::Time::getMillisecondCounterHiRes();
        });
        for (int i = 0; i < pollsInRound; ++i)
            then (100, [this, mode]
            {
                if (benchStopped_[mode])
                    return;
                watchHealth ("bench");
                clocks.sample();
                main_.arrange().setScrollBeatsForTest (std::fmod (juce::Time::getMillisecondCounterHiRes() / 400.0, 12.0)); // 화면도 함께 움직인다
            });
        then (10, [this, wanted, mode, last, early]
        {
            if (benchStopped_[mode])
                return;
            auto* dev = session_.deviceManager().getCurrentAudioDevice();
            const auto xruns = dev != nullptr ? dev->getXRunCount() - xruns0_ : 0;
            const auto late = lateSounds() - benchLate_;
            const auto load = audioboost::takeLoad();
            const auto name = modes[mode].name + juce::String (early ? "_early" : "");
            log ("BENCH " + juce::String (wanted) + " tracks " + name + ": " + juce::String (xruns) + " dropouts in "
                 + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s, load " + juce::String (juce::roundToInt (load.average * 100.0))
                 + "% (worst block " + juce::String (juce::roundToInt (load.worst * 100.0)) + "%, " + juce::String (load.late) + " of " + juce::String (load.blocks) + " late), buffer "
                 + juce::String (session_.audioStream().buffer) + ", late samples " + juce::String (late) + ", worst screen stall " + juce::String (juce::roundToInt (worstGapMs_)) + " ms, memory "
                 + juce::String (peakMemoryKb() / 1024) + " MB, decoded sounds " + juce::String (soundMemoryMb()) + " MB");
            // 이만큼 멈추는 것은 벅차서가 아니라 어딘가에 걸린 것이다 (tools/patch_tracktion.sh 의 13 · 15). S24 가 2초씩 두 번 멈췄는데 표를 보고서야 알았다
            if (load.worstMs > 150.0)
            {
                if (modes[mode].likeTheApp())
                    stoodStill_ = juce::jmax (stoodStill_, load.worstMs);
                log ("BENCH the sound stood still for " + juce::String (juce::roundToInt (load.worstMs)) + " ms: " + juce::String (wanted) + " tracks " + name);
            }
            log ("BENCH shares, " + juce::String (wanted) + " " + name + ": " + audioboost::watched() + " | clocks " + clocks.describe());
            audioboost::watch (false);
            if (modes[mode].autoBuffer)
                log ("BENCH threads (% of one core): " + busiestThreads (benchThreads0_, juce::Time::getMillisecondCounterHiRes() - t0_));
            if (session_.isPlaying())
                session_.togglePlay();
            benchDrops_[mode] += xruns + late;
            if (! last || early)
                return;
            if (benchDrops_[mode] <= 1)
                benchBest_[mode] = wanted;
            else if (benchDrops_[mode] > 24)
                benchStopped_[mode] = true; // 더 늘려도 끊기기만 한다
        });
    }
}

void DeviceScenario::buildBench()
{
    // 켜자마자: 새로 켠 기기는 뒤에서 앱을 설치하느라 바쁘다. 그럴 때에도 예전 방식보다 끊기면 안 된다
    then (300, [this]
    {
        session_.newProject (Session::ProjectTemplate::empty);
        session_.setBpm (120.0);
        session_.setLoopRange (0.0, 16.0);
        session_.setLoopEnabled (true);
        main_.showPanel (MainComponent::Panel::none);
        calmProbe_ = std::make_shared<CalmProbe>();
    });
    then (1500, [this]
    {
        log ("BENCH early: small cores taken " + juce::String (juce::roundToInt (static_cast<CalmProbe&> (*calmProbe_).kept.load() * 100.0)) + "%");
        calmProbe_.reset();
    });
    for (const auto wanted : { 24, 32 })
    {
        benchTracks (wanted);
        benchModes (wanted, true);
    }

    then (300, [this]
    {
        session_.newProject (Session::ProjectTemplate::empty);
        calmProbe_ = std::make_shared<CalmProbe>();
        t0_ = juce::Time::getMillisecondCounterHiRes();
    });
    waitUntil ("the phone has calmed down", 150000, [this] { return static_cast<CalmProbe&> (*calmProbe_).calmFor.load() > 8000.0; });
    then (10, [this]
    {
        log ("BENCH waited " + juce::String (juce::roundToInt ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0)) + " s for the phone to calm down, small cores taken "
             + juce::String (juce::roundToInt (static_cast<CalmProbe&> (*calmProbe_).kept.load() * 100.0)) + "%");
        calmProbe_.reset();
    });
    then (300, [this]
    {
        log ("BENCH home screen " + juce::String (juce::roundToInt (stalltrace::sinceProcessStart() - 300.0)) + " ms after the process started");
        log ("device " + juce::SystemStats::getDeviceManufacturer() + " " + juce::SystemStats::getDeviceDescription() + ", cores " + juce::String (juce::SystemStats::getNumCpus())
             + ", RAM " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB");
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            log ("BENCH audio buffer " + juce::String (dev->getCurrentBufferSizeSamples()) + " of " + juce::String (juce::roundToInt (dev->getCurrentSampleRate())) + " Hz, output latency "
                 + juce::String (dev->getOutputLatencyInSamples() * 1000.0 / dev->getCurrentSampleRate(), 1) + " ms, buffers offered "
                 + [dev] { juce::StringArray s; for (auto b : dev->getAvailableBufferSizes()) s.add (juce::String (b)); return s.joinIntoString (" "); }());
        const auto t = juce::Time::getMillisecondCounterHiRes();
        session_.newProject (Session::ProjectTemplate::empty);
        log ("BENCH new project " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t)) + " ms");
        session_.setBpm (120.0);
        session_.setLoopRange (0.0, 16.0);
        session_.setLoopEnabled (true);
        main_.showPanel (MainComponent::Panel::none);
    });

    // 가만히 있을 때 쓰는 CPU (배터리 · 열): 예전 방식과 지금
    for (const auto boost : { false, true })
    {
        then (300, [boost] { audioboost::setEnabled (boost); });
        then (700, [this]
        {
            benchCpu0_ = cpuTimeMs();
            benchThreads0_ = threadTimes();
            t0_ = juce::Time::getMillisecondCounterHiRes();
        });
        then (3000, [this, boost]
        {
            const auto ms = juce::Time::getMillisecondCounterHiRes() - t0_;
            log ("BENCH idle, " + juce::String (boost ? "new" : "old") + ": " + juce::String (juce::roundToInt ((cpuTimeMs() - benchCpu0_) * 100.0 / ms)) + "% of one core");
            log ("BENCH idle threads (% of one core): " + busiestThreads (benchThreads0_, ms));
            if (boost)
                log ("BENCH audio threads: " + audioboost::describe());
        });
    }

    // 트랙 수들. 컴퓨터에서 짧게 돌릴 때는 PD_BENCH_TRACKS=16,32 처럼
    std::vector<int> counts { 16, 24, 32, 48, 64, 80, 96 };
    if (const auto some = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PD_BENCH_TRACKS", {}), ",", {}); ! some.isEmpty())
    {
        counts.clear();
        for (const auto& t : some)
            counts.push_back (t.getIntValue());
    }
    for (const auto wanted : counts)
    {
        benchTracks (wanted);
        benchModes (wanted, false);
        if (wanted == 16) // 곡을 연 채 가만히 있을 때: 여운까지 사라진 뒤
        {
            then (9000, [this]
            {
                benchCpu0_ = cpuTimeMs();
                benchThreads0_ = threadTimes();
                t0_ = juce::Time::getMillisecondCounterHiRes();
            });
            then (3000, [this]
            {
                const auto ms = juce::Time::getMillisecondCounterHiRes() - t0_;
                log ("BENCH idle with " + juce::String (session_.tracks().size()) + " tracks open: " + juce::String (juce::roundToInt ((cpuTimeMs() - benchCpu0_) * 100.0 / ms)) + "% of one core ("
                     + busiestThreads (benchThreads0_, ms) + ")");
            });
        }
    }

    then (300, [this]
    {
        audioboost::setEnabled (true);
        audioboost::setSeating (Seating::chairs, false);
        audioboost::setAwake (false);
        session_.setAutoBuffer (true);
        juce::StringArray reached;
        static_assert (std::size (modes) == numBenchModes);
        for (size_t i = 0; i < std::size (modes); ++i)
            if (! modes[i].seats || audioboost::seatsWorkers())
                reached.add (juce::String (modes[i].name) + " " + juce::String (benchBest_[i]));
        log ("BENCH most tracks without a dropout: " + reached.joinIntoString (", "));
        log ("BENCH afterwards: " + audioboost::describe());
        const auto best = *std::max_element (std::begin (benchBest_) + 1, std::end (benchBest_));
        check (best >= 16, "at least 16 instrument tracks play without a dropout (" + juce::String (best) + ")");
        check (stoodStill_ <= 0.0, "the sound never stands still, however many tracks there are (" + juce::String (juce::roundToInt (stoodStill_)) + " ms at worst)");
        // 큰 프로젝트 저장 · 다시 열기
        auto t = juce::Time::getMillisecondCounterHiRes();
        session_.save();
        const auto saved = juce::Time::getMillisecondCounterHiRes() - t;
        const auto file = session_.currentFile();
        const auto count = session_.tracks().size();
        t = juce::Time::getMillisecondCounterHiRes();
        const auto ok = session_.open (file);
        log ("BENCH " + juce::String (count) + " tracks saved in " + juce::String (juce::roundToInt (saved)) + " ms, opened in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t)) + " ms");
        check (ok && session_.tracks().size() == count, "the big project opens again");
        t0_ = juce::Time::getMillisecondCounterHiRes();
    });
    waitUntil ("sounds ready after opening", 60000, [this]
    {
        for (auto* t : session_.tracks())
            if (auto* s = soundsOf (session_.instrumentOf (*t)); s != nullptr && (s->isLoading() || s->progress() < 1.0f))
                return false;
        return true;
    });
    then (10, [this]
    {
        log ("BENCH all its sounds ready " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0_)) + " ms after opening");
        // 재생을 누른 뒤 첫 소리까지
        session_.seek (0.0);
        t0_ = juce::Time::getMillisecondCounterHiRes();
        session_.togglePlay();
        log ("BENCH play button returned in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0_)) + " ms");
        session_.takePeakDb (nullptr);
    });
    waitUntil ("first sound", 5000, [this] { return session_.takePeakDb (nullptr) > -60.0f; }, 3);
    then (10, [this]
    {
        log ("BENCH first sound " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0_)) + " ms after pressing play");
        session_.togglePlay();
    });

    // 저절로 고르는 버퍼: 치면서 20초 (끊기면 스스로 늘어나는지, 어디에 머무는지)
    then (300, [this]
    {
        session_.newProject (Session::ProjectTemplate::empty);
        const auto s = session_.audioStream();
        log ("BENCH stream: burst " + juce::String (s.burst) + ", capacity " + juce::String (s.capacity) + (s.exclusive ? ", exclusive" : ", shared") + ", live buffer "
             + juce::String (session_.bufferRule().quick()) + ", playback buffer " + juce::String (session_.bufferRule().relaxed()));
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            xruns0_ = dev->getXRunCount();
    });
    for (int i = 0; i < 80; ++i)
        then (250, [this, i]
        {
            for (const auto n : { 48, 60, 64, 67, 72 })
            {
                session_.previewNoteOff (n + (i % 3));
                session_.previewNoteOn (n + ((i + 1) % 3), 70 + i % 50);
            }
        });
    then (100, [this]
    {
        session_.allPreviewNotesOff();
        const auto s = session_.audioStream();
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            log ("BENCH automatic buffer after 20 s of piano: " + juce::String (s.buffer) + " (grown " + juce::String (s.grown) + " times, remembered " + juce::String (session_.bufferRule().quick())
                 + "), output latency " + juce::String (session_.outputLatencyMs(), 1) + " ms, " + juce::String (dev->getXRunCount() - xruns0_) + " dropouts");
        session_.setAutoBuffer (false); // 아래는 정한 버퍼로
    });

    // 낮은 버퍼에서도 되는지: 고를 수 있는 가장 작은 버퍼부터, 건반 트랙 하나로
    then (300, [this]
    {
        session_.newProject (Session::ProjectTemplate::empty);
        benchBuffers_.clear();
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
        {
            benchBuffer0_ = dev->getCurrentBufferSizeSamples();
            for (auto b : dev->getAvailableBufferSizes())
                if (b < benchBuffer0_ && benchBuffers_.size() < 4)
                    benchBuffers_.add (b);
        }
    });
    for (int k = 0; k < 4; ++k)
    {
        then (200, [this, k]
        {
            if (k >= benchBuffers_.size())
                return;
            auto setup = session_.deviceManager().getAudioDeviceSetup();
            setup.bufferSize = benchBuffers_[k];
            const auto error = session_.deviceManager().setAudioDeviceSetup (setup, true);
            if (error.isNotEmpty())
                log ("BENCH buffer " + juce::String (benchBuffers_[k]) + ": " + error);
        });
        then (900, [this, k]
        {
            if (k >= benchBuffers_.size())
                return;
            if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
                xruns0_ = dev->getXRunCount();
            for (const auto n : { 48, 60, 64, 67, 72 })
                session_.previewNoteOn (n, 96);
        });
        for (int i = 0; i < 12; ++i)
            then (250, [this, i, k]
            {
                if (k >= benchBuffers_.size())
                    return;
                for (const auto n : { 48, 60, 64, 67, 72 })
                {
                    session_.previewNoteOff (n + (i % 3));
                    session_.previewNoteOn (n + ((i + 1) % 3), 80 + i * 3);
                }
            });
        then (100, [this, k]
        {
            if (k >= benchBuffers_.size())
                return;
            session_.allPreviewNotesOff();
            if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
                log ("BENCH buffer " + juce::String (dev->getCurrentBufferSizeSamples()) + ": output latency "
                     + juce::String (dev->getOutputLatencyInSamples() * 1000.0 / dev->getCurrentSampleRate(), 1) + " ms, " + juce::String (dev->getXRunCount() - xruns0_)
                     + " dropouts playing the piano for 3 s, load " + juce::String (juce::roundToInt (audioboost::takeLoad().average * 100.0)) + "%");
        });
    }
    then (200, [this]
    {
        auto setup = session_.deviceManager().getAudioDeviceSetup();
        setup.bufferSize = benchBuffer0_;
        session_.deviceManager().setAudioDeviceSetup (setup, true);
        session_.setAutoBuffer (true);
        snap ("b1-end");
    });
}

int DeviceScenario::lateSounds() const
{
    int n = 0;
    for (auto* t : session_.tracks())
        if (auto* s = soundsOf (session_.instrumentOf (*t)))
            n += s->dropouts();
    return n;
}

juce::int64 DeviceScenario::soundMemoryMb() const
{
    std::set<sounds::SoundPack*> seen;
    juce::int64 bytes = 0;
    for (auto* t : session_.tracks())
        if (auto* s = soundsOf (session_.instrumentOf (*t)))
            if (const auto pack = s->pack(); pack != nullptr && seen.insert (pack.get()).second)
                bytes += pack->memoryUsed();
    return bytes >> 20;
}

} // namespace pd
