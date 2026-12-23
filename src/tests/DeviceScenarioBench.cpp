#include "DeviceScenario.h"
#include "../engine/AudioBoost.h"
#include "../engine/Sounds.h"
#include "../ui/SystemInfo.h"
#if JUCE_LINUX || JUCE_ANDROID
 #include <sys/resource.h>
 #include <unistd.h>
#endif

namespace pd
{

/** 4: 한계 재기. 켜지는 시간 · 출력 지연 · 트랙을 늘려 가며 끊기지 않는 수 · 화면이 따라오는지 · 큰 프로젝트를 여는 시간.
    점수를 매기는 시험이 아니라 숫자를 남기는 시험이다 (summary.txt 의 BENCH 줄). */
namespace
{
/** 프로세스가 시작한 뒤 지난 시간 (ms). 모르면 -1 */
double sinceProcessStart()
{
   #if JUCE_LINUX || JUCE_ANDROID
    const auto stat = juce::File ("/proc/self/stat").loadFileAsString().fromLastOccurrenceOf (")", false, false);
    const auto fields = juce::StringArray::fromTokens (stat, " ", {}); // [0] 은 빈 칸, 그 뒤 3번째 항목부터
    const auto uptime = juce::File ("/proc/uptime").loadFileAsString().upToFirstOccurrenceOf (" ", false, false).getDoubleValue();
    if (fields.size() > 20 && uptime > 0.0)
        return (uptime - fields[20].getDoubleValue() / (double) sysconf (_SC_CLK_TCK)) * 1000.0;
   #endif
    return -1.0;
}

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

/** 트랙 수마다 세 가지를 잰다: 예전 방식 · 오디오 스레드 고친 것(버퍼 그대로) · 버퍼까지 저절로 */
struct BenchMode { const char* name; bool boost, autoBuffer; };
const BenchMode modes[] = { { "old", false, false }, { "new", true, false }, { "auto", true, true } };

/** 흔히 함께 쓰는 악기들 (녹음 여덟 · 합성 넷) */
const char* const band[] = { "grand", "finger", "strings", "clean", "supersaw", "tine", "brass", "warmpad", "marimba", "acid", "flute", "organ-jazz" };
}

void DeviceScenario::buildBench()
{
    then (300, [this]
    {
        log ("BENCH home screen " + juce::String (sinceProcessStart() - 300.0, 0) + " ms after the process started");
        log ("device " + juce::SystemStats::getDeviceManufacturer() + " " + juce::SystemStats::getDeviceDescription() + ", cores " + juce::String (juce::SystemStats::getNumCpus())
             + ", RAM " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB");
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            log ("BENCH audio buffer " + juce::String (dev->getCurrentBufferSizeSamples()) + " of " + juce::String (dev->getCurrentSampleRate(), 0) + " Hz, output latency "
                 + juce::String (dev->getOutputLatencyInSamples() * 1000.0 / dev->getCurrentSampleRate(), 1) + " ms, buffers offered "
                 + [dev] { juce::StringArray s; for (auto b : dev->getAvailableBufferSizes()) s.add (juce::String (b)); return s.joinIntoString (" "); }());
        const auto t = juce::Time::getMillisecondCounterHiRes();
        session_.newProject (Session::ProjectTemplate::empty);
        log ("BENCH new project " + juce::String (juce::Time::getMillisecondCounterHiRes() - t, 0) + " ms");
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
            t0_ = juce::Time::getMillisecondCounterHiRes();
        });
        then (3000, [this, boost]
        {
            const auto ms = juce::Time::getMillisecondCounterHiRes() - t0_;
            log ("BENCH idle, " + juce::String (boost ? "new" : "old") + ": " + juce::String ((cpuTimeMs() - benchCpu0_) * 100.0 / ms, 0) + "% of one core");
            if (boost)
                log ("BENCH audio threads: " + audioboost::describe());
        });
    }

    for (const auto wanted : { 8, 16, 24, 32, 48, 64, 80, 96 })
    {
        then (100, [this, wanted]
        {
            if (benchStopped_[0] && benchStopped_[1] && benchStopped_[2])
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
            log ("BENCH " + juce::String (session_.tracks().size() - had) + " tracks added in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t, 0) + " ms");
        });
        waitUntil ("sounds ready", 60000, [this]
        {
            for (auto* t : session_.tracks())
                if (auto* s = soundsOf (session_.instrumentOf (*t)); s != nullptr && (s->isLoading() || s->progress() < 1.0f))
                    return false;
            return true;
        });
        for (int mode = 0; mode < (int) std::size (modes); ++mode)
        {
            then (200, [this, mode]
            {
                if (benchStopped_[mode])
                    return;
                audioboost::setEnabled (modes[mode].boost);
                session_.setAutoBuffer (modes[mode].autoBuffer);
                session_.seek (0.0);
                if (! session_.isPlaying())
                    session_.togglePlay();
                worstGapMs_ = lastPoll_ = 0.0;
                benchLate_ = lateSounds();
            });
            // 1.2초 자리를 잡은 뒤부터 센다 (시작하는 순간의 그래프 만들기는 따로 본다)
            then (1200, [this, mode]
            {
                if (benchStopped_[mode])
                    return;
                if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
                    xruns0_ = dev->getXRunCount();
                audioboost::takeLoad();
            });
            for (int i = 0; i < 40; ++i)
                then (100, [this, mode]
                {
                    if (benchStopped_[mode])
                        return;
                    watchHealth ("bench");
                    main_.arrange().setScrollBeatsForTest (std::fmod (juce::Time::getMillisecondCounterHiRes() / 400.0, 12.0)); // 화면도 함께 움직인다
                });
            then (10, [this, wanted, mode]
            {
                if (benchStopped_[mode])
                    return;
                auto* dev = session_.deviceManager().getCurrentAudioDevice();
                const auto xruns = dev != nullptr ? dev->getXRunCount() - xruns0_ : 0;
                const auto late = lateSounds() - benchLate_;
                const auto load = audioboost::takeLoad();
                log ("BENCH " + juce::String (wanted) + " tracks " + modes[mode].name + ": " + juce::String (xruns) + " dropouts in 4 s, load " + juce::String (load.average * 100.0, 0)
                     + "% (worst block " + juce::String (load.worst * 100.0, 0) + "%, " + juce::String (load.late) + " of " + juce::String (load.blocks) + " late), buffer "
                     + juce::String (session_.audioStream().buffer) + ", late samples " + juce::String (late) + ", worst screen stall " + juce::String (worstGapMs_, 0) + " ms, memory "
                     + juce::String (peakMemoryKb() / 1024) + " MB, decoded sounds " + juce::String (soundMemoryMb()) + " MB");
                if (session_.isPlaying())
                    session_.togglePlay();
                if (xruns <= 1 && late == 0)
                    benchBest_[mode] = wanted;
                else if (xruns > 12 || late > 40)
                    benchStopped_[mode] = true; // 더 늘려도 끊기기만 한다
            });
        }
    }

    then (300, [this]
    {
        audioboost::setEnabled (true);
        session_.setAutoBuffer (true);
        log ("BENCH most tracks without a dropout: old " + juce::String (benchBest_[0]) + ", new " + juce::String (benchBest_[1]) + ", new with automatic buffer " + juce::String (benchBest_[2]));
        const auto best = juce::jmax (benchBest_[1], benchBest_[2]);
        check (best >= 16, "at least 16 instrument tracks play without a dropout (" + juce::String (best) + ")");
        // 큰 프로젝트 저장 · 다시 열기
        auto t = juce::Time::getMillisecondCounterHiRes();
        session_.save();
        const auto saved = juce::Time::getMillisecondCounterHiRes() - t;
        const auto file = session_.currentFile();
        const auto count = session_.tracks().size();
        t = juce::Time::getMillisecondCounterHiRes();
        const auto ok = session_.open (file);
        log ("BENCH " + juce::String (count) + " tracks saved in " + juce::String (saved, 0) + " ms, opened in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t, 0) + " ms");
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
        log ("BENCH all its sounds ready " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms after opening");
        // 재생을 누른 뒤 첫 소리까지
        session_.seek (0.0);
        t0_ = juce::Time::getMillisecondCounterHiRes();
        session_.togglePlay();
        log ("BENCH play button returned in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms");
        session_.takePeakDb (nullptr);
    });
    waitUntil ("first sound", 5000, [this] { return session_.takePeakDb (nullptr) > -60.0f; });
    then (10, [this]
    {
        log ("BENCH first sound " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms after pressing play");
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
                     + " dropouts playing the piano for 3 s, load " + juce::String (audioboost::takeLoad().average * 100.0, 0) + "%");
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
