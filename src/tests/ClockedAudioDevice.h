#pragma once

#include "../engine/Session.h"
#include <tracktion_graph/tracktion_graph.h>

#if JUCE_LINUX
 #include <sched.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

#if ! JUCE_ANDROID

namespace tracktion::inline graph { extern std::atomic<void (*) (int index)> pulseWorkerStarted; }

namespace pd::test
{

/** 안드로이드처럼: 오디오 콜백만 실시간이고 일꾼은 보통 스레드로 저마다 제 코어에 앉는다 (PD_REALTIME=1. 루트이거나 CAP_SYS_NICE 가 있어야 한다).
    소리 스레드가 무엇이든 돌며 기다리는 곳이 남아 있으면 소리가 1초 넘게 멈춘다 (tools/patch_tracktion.sh 의 13 · 15). */
inline bool likeAndroid() { return juce::SystemStats::getEnvironmentVariable ("PD_REALTIME", {}).isNotEmpty(); }

inline void beRealtime ([[maybe_unused]] int priority)
{
   #if JUCE_LINUX
    sched_param how {};
    how.sched_priority = priority;
    if (pthread_setschedparam (pthread_self(), priority > 0 ? SCHED_FIFO : SCHED_OTHER, &how) != 0)
        std::cout << "PD_REALTIME: not allowed here" << std::endl;
   #endif
}

inline void seatWorker ([[maybe_unused]] int index)
{
   #if JUCE_LINUX
    juce::Thread::sleep (30); // 엔진이 이 스레드를 만들자마자 우선순위를 올린다. 그다음에
    beRealtime (0);
    cpu_set_t seat;
    CPU_ZERO (&seat);
    CPU_SET (index % juce::jmax (1, juce::SystemStats::getNumCpus()), &seat);
    sched_setaffinity (0, sizeof (seat), &seat);
   #endif
}

/** 휴대폰에서는 더 급한 스레드(화면 · 무선)가 블록 한가운데에 소리 스레드를 다른 코어로 밀어내고, 소리 스레드는 거기서 일하던 일꾼을 밀어낸다.
    여기서도 블록마다 한 번, 아무 때나 아무 코어로 옮긴다. 블록이 끝나지 않으면 더 옮기지 않는다: 옮긴 덕분에 풀려 버리면 멈춤이 보이지 않는다 */
class Shover final : private juce::Thread
{
public:
    Shover (const std::atomic<juce::int64>& blocksStarted, [[maybe_unused]] int blockMicroseconds)
        : juce::Thread ("Shover"), blocks_ (blocksStarted), length_ (blockMicroseconds)
    {
       #if JUCE_LINUX
        victim_ = (int) syscall (SYS_gettid);
        startThread();
       #endif
    }
    ~Shover() override { stopThread (1000); }

private:
    void run() override
    {
       #if JUCE_LINUX
        beRealtime (3);
        juce::Random random;
        for (juce::int64 seen = 0; ! threadShouldExit();)
        {
            const auto now = blocks_.load();
            usleep ((useconds_t) (now == seen ? 200 : random.nextInt (length_)));
            if (std::exchange (seen, now) == now)
                continue;
            cpu_set_t there;
            CPU_ZERO (&there);
            CPU_SET (random.nextInt (juce::SystemStats::getNumCpus()), &there);
            sched_setaffinity (victim_, sizeof (there), &there);
        }
       #endif
    }

    const std::atomic<juce::int64>& blocks_;
    const int length_;
    int victim_ = 0;
};

/** 스피커가 없는 기계(개발 서버 · CI)에서 소리 장치 노릇을 한다: 실제 시간에 맞춰 블록을 달라고 하고, 받은 소리는 버린다.
    장치가 없으면 엔진이 재생 그래프를 만들지 않아서, 재생 · 끊김 · 그래프를 만드는 시간을 실기기에서만 볼 수 있었다. */
class ClockedAudioDevice : public juce::AudioIODevice, private juce::Thread
{
public:
    ClockedAudioDevice (const juce::String& typeName, int blockSize)
        : juce::AudioIODevice ("Clocked output", typeName), juce::Thread ("Clocked audio"), wantedBlock_ (blockSize) {}
    ~ClockedAudioDevice() override { close(); }

    juce::StringArray getOutputChannelNames() override { return { "1", "2" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 44100.0, 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 64, 128, 256, 512, 1024, 2048 }; }
    int getDefaultBufferSize() override { return wantedBlock_; }

    juce::String open (const juce::BigInteger&, const juce::BigInteger& outputs, double rate, int block) override
    {
        close();
        rate_ = rate > 7000.0 ? rate : 48000.0;
        block_ = block > 0 ? block : wantedBlock_;
        active_ = outputs;
        open_ = true;
        return {};
    }
    void close() override { stop(); open_ = false; }
    bool isOpen() override { return open_; }

    void start (juce::AudioIODeviceCallback* c) override
    {
        if (! open_ || c == nullptr || callback_ == c)
            return;
        stop();
        c->audioDeviceAboutToStart (this);
        callback_ = c;
        startThread (juce::Thread::Priority::highest);
    }
    void stop() override
    {
        stopThread (3000);
        if (auto* c = std::exchange (callback_, nullptr))
            c->audioDeviceStopped();
    }
    bool isPlaying() override { return callback_ != nullptr; }
    juce::String getLastError() override { return {}; }

    int getCurrentBufferSizeSamples() override { return block_; }
    double getCurrentSampleRate() override { return rate_; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return active_; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return block_; }
    int getInputLatencyInSamples() override { return 0; }
    int getXRunCount() const noexcept override { return late_; }

    /** 시험에서 나간 소리를 듣는다: (블록, 그 첫 소리가 들리는 때 ms, 샘플레이트). 지연은 엔진에 알린 그대로 (버퍼 + 장치) */
    using Tap = std::function<void (const juce::AudioBuffer<float>&, double, double)>;
    static void listen (Tap f)
    {
        const juce::ScopedLock sl (tapGuard()); // 소리 스레드가 부르는 중이면 끝날 때까지
        tap() = std::move (f);
    }
    /** 이 장치의 시계가 컴퓨터보다 이만큼 느리다 (1.0002 = 0.02 %) */
    static double& clockScale() { static double s = 1.0; return s; }

private:
    static Tap& tap() { static Tap f; return f; }
    static juce::CriticalSection& tapGuard() { static juce::CriticalSection c; return c; }

    void run() override
    {
        juce::AudioBuffer<float> out (2, block_);
        const auto period = 1000.0 * block_ / rate_ * clockScale();
        std::atomic<juce::int64> started { 0 };
        std::unique_ptr<Shover> shover;
        if (likeAndroid())
        {
            beRealtime (2);
            shover = std::make_unique<Shover> (started, juce::roundToInt (period * 1000.0));
        }
        auto due = juce::Time::getMillisecondCounterHiRes() + period;
        while (! threadShouldExit())
        {
            out.clear();
            ++started;
            callback_->audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), juce::jmin (2, active_.countNumberOfSetBits()), block_, {});
            {
                const juce::ScopedLock sl (tapGuard());
                if (tap() != nullptr)
                    tap() (out, due - period + 2000.0 * block_ / rate_, rate_);
            }
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (now > due + period) // 장치의 버퍼가 비었을 만큼 늦었다
            {
                ++late_;
                due = now;
            }
            else if (now < due)
                wait (due - now);
            due += period;
        }
    }

    const int wantedBlock_;
    double rate_ = 48000.0;
    int block_ = 512;
    juce::BigInteger active_;
    std::atomic<bool> open_ { false };
    juce::AudioIODeviceCallback* callback_ = nullptr;
    std::atomic<int> late_ { 0 };
};

class ClockedAudioDeviceType : public juce::AudioIODeviceType
{
public:
    explicit ClockedAudioDeviceType (int blockSize) : juce::AudioIODeviceType (name()), block_ (blockSize) {}
    static const char* name() { return "Clocked"; }

    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool wantInputNames) const override { return wantInputNames ? juce::StringArray() : juce::StringArray { "Clocked output" }; }
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool asInput) const override { return d != nullptr && ! asInput ? 0 : -1; }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice (const juce::String& output, const juce::String&) override
    {
        return output.isNotEmpty() ? new ClockedAudioDevice (name(), block_) : nullptr;
    }

private:
    const int block_;
};

/** 이 장치로 연다. 블록 크기를 안 주면 PD_CLOCKED_AUDIO=512 처럼 환경 변수에서 (없으면 그대로 둔다). 붙였으면 true. */
inline bool useClockedAudio (Session& session, int blockSize = 0)
{
    const auto block = blockSize > 0 ? blockSize : juce::SystemStats::getEnvironmentVariable ("PD_CLOCKED_AUDIO", {}).getIntValue();
    if (block <= 0)
        return false;
    if (likeAndroid())
        tracktion::graph::pulseWorkerStarted = seatWorker;
    auto& dm = session.deviceManager();
    dm.addAudioDeviceType (std::make_unique<ClockedAudioDeviceType> (block));
    dm.setCurrentAudioDeviceType (ClockedAudioDeviceType::name(), true);
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.outputDeviceName = "Clocked output";
    setup.bufferSize = block;
    setup.sampleRate = 48000.0;
    setup.useDefaultInputChannels = false;
    setup.useDefaultOutputChannels = false;
    setup.outputChannels.setRange (0, 2, true);
    const auto error = dm.setAudioDeviceSetup (setup, true);
   #if JUCE_MODAL_LOOPS_PERMITTED
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200); // 엔진이 새 장치를 알아차릴 때까지
   #endif
    return error.isEmpty() && dm.getCurrentAudioDevice() != nullptr;
}

} // namespace pd::test

#endif // ! JUCE_ANDROID
