#!/usr/bin/env python3
"""안드로이드 빌드 전에 JUCE 의 Oboe(오디오) 코드를 고친다. 여러 번 돌려도 한 번만 들어간다.

  tools/patch_juce_android.py <JUCE modules 폴더>

앱 쪽 짝은 src/engine/AudioStream.h (버퍼 조절) 와 src/engine/AudioBoost.h (성능 힌트) 다.

1. pulseNativeBuffer: 기기가 한 번에 주고받는 크기를 물을 때마다 스트림을 새로 열었다. 수십 ms 가 걸리고,
   소리가 나는 중이면 빠른 길(exclusive)을 빼앗아 끊기게 할 수도 있다. 한 번만 재고, 장치 목록이 바뀌면 다시 잰다.
2. pulseScan: scanForDevices() 가 아무것도 하지 않아서, 앱을 켠 뒤에 꽂은 오디오 인터페이스가 목록에 없었다.
3. pulseStream: 버퍼를 스트림을 닫지 않고 바꾼다. 콜백이 블록마다 앱이 정한 크기에 맞추고, 끊기면 그 자리에서 한 단계 늘린다.
4. pulseLatency: 막 연 스트림은 지연을 아직 모른다 (-1 샘플). 0 으로 알린다.
5. pulseInputOnly: 녹음용으로 입력만 열 때도 박자를 맞추려고 출력 스트림을 하나 더 연다. 그것까지 빠른 길(exclusive)을 달라고 하면
   재생 중인 스트림이 밀려나 끊긴다. 소리를 내지 않는 스트림이니 보통 길(shared)로 연다.
6. pulseKnownBuffer: 1번의 값을 앱이 기억해 두었다가 켤 때 돌려준다 (재느라 S24 에서 0.13초 걸리던 것).
"""
import sys
from pathlib import Path

modules = Path(sys.argv[1])
oboe = modules / "juce_audio_devices" / "native" / "juce_Oboe_android.cpp"
src = oboe.read_text(encoding="utf-8")


def patch(marker, *edits):
    """marker 가 없으면 고침을 모두 넣는다. 자리를 못 찾으면 멈춘다 (JUCE 판이 바뀐 것)."""
    global src
    if marker in src:
        print(f"Oboe {marker}: 이미 적용됨")
        return
    fresh = src
    for anchor, replacement in edits:
        if fresh.count(anchor) != 1:
            sys.exit(f"Oboe {marker}: 넣을 자리를 못 찾음 ({fresh.count(anchor)}곳): {anchor.strip()[:80]}")
        fresh = fresh.replace(anchor, replacement)
    if marker not in fresh:
        sys.exit(f"Oboe {marker}: 표시가 빠졌음")
    src = fresh
    print(f"Oboe {marker}: 적용")


# 예전 고침(0.15 까지): Oboe 가 스스로 맺는 성능 힌트. 콜백 스레드만 넣어서 일꾼 스레드에는 듣지 않았다 → AudioBoost 가 맡는다
old_hint = """
            // PocketDAW: ADPF 성능 힌트 (부하가 늘 때 클럭을 빨리 올린다)
            if (stream != nullptr)
                stream->setPerformanceHintEnabled (true);
"""
src = src.replace(old_hint, "")

patch("pulseNativeBuffer", ("""    static int getNativeBufferSize()
    {
        auto bufferSizeHint = AndroidHighPerformanceAudioHelpers::getNativeBufferSizeHint();
""", """    // [Pulse] pulseNativeBuffer: 0 = 아직 재지 않았다
    static std::atomic<int>& pulseNativeBuffer()
    {
        static std::atomic<int> frames { 0 };
        return frames;
    }

    static int getNativeBufferSize()
    {
        if (const auto known = pulseNativeBuffer().load(); known > 0)
            return known;

        const auto measured = pulseMeasureNativeBufferSize();
        pulseNativeBuffer() = measured;
        return measured;
    }

    static int pulseMeasureNativeBufferSize()
    {
        auto bufferSizeHint = AndroidHighPerformanceAudioHelpers::getNativeBufferSizeHint();
"""))

patch("pulseScan", ("""    void scanForDevices() override {}
""", """    void scanForDevices() override
    {
        // [Pulse] pulseScan: 앱을 켠 뒤에 꽂거나 뺀 장치도 알아본다
        const auto names = [this] { return getDeviceNames (false).joinIntoString ("\\n") + "\\n\\n" + getDeviceNames (true).joinIntoString ("\\n"); };
        const auto before = names();
        inputDevices.clear();
        outputDevices.clear();
        checkAvailableDevices();

        if (names() != before)
            OboeAudioIODevice::pulseNativeBuffer() = 0;
    }
"""))

patch("pulseStream", ("""    int getXRunCount() const noexcept override          { return session->getXRunCount(); }
""", """    int getXRunCount() const noexcept override          { return session->getXRunCount(); }

    /** [Pulse] pulseStream: 열어 둔 채로 바꾸는 버퍼 (프레임). wanted · ceiling 은 앱이 정하고, 나머지는 콜백이 알린다. */
    struct PulseStream
    {
        std::atomic<int> wanted { 0 }, ceiling { 0 };
        std::atomic<int> now { 0 }, burst { 0 }, capacity { 0 }, grown { 0 }, exclusive { 0 };
    };
    PulseStream pulseStream;
"""), ("""                // only output stream should be the master stream receiving callbacks
                jassert (stream->getDirection() == oboe::Direction::Output && stream == outputStream->getNativeStream().get());

                // Read input from Oboe
""", """                // only output stream should be the master stream receiving callbacks
                jassert (stream->getDirection() == oboe::Direction::Output && stream == outputStream->getNativeStream().get());

                pulseTune (*stream);

                // Read input from Oboe
"""), ("""        void printStreamDebugInfo ([[maybe_unused]] oboe::AudioStream* stream)
        {
""", """        /** [Pulse] 콜백마다: 앱이 정한 버퍼에 맞추고, 끊겼으면 바로 한 단계(반 배, 적어도 한 묶음) 늘린다 */
        void pulseTune (oboe::AudioStream& stream)
        {
            auto& p = owner.pulseStream;
            const auto xruns = stream.getXRunCount();

            if (pulseCallbacks == 0)
            {
                p.burst = stream.getFramesPerBurst();
                p.capacity = stream.getBufferCapacityInFrames();
                p.now = stream.getBufferSizeInFrames();
                p.exclusive = stream.getSharingMode() == oboe::SharingMode::Exclusive ? 1 : 0;
                pulseApplied = 0;
            }

            // 막 켜졌을 때(블록 백 개쯤)의 끊김은 세지 않는다
            if (++pulseCallbacks > 100 && xruns && xruns.value() > pulseXruns)
            {
                const auto burst = jmax (1, p.burst.load()), current = p.now.load(), top = p.ceiling.load();
                const auto bigger = (jmax (current + burst, current * 3 / 2) + burst - 1) / burst * burst;

                if (p.wanted.load() > 0 && current < top)
                {
                    p.wanted = jmin (bigger, top);
                    ++p.grown;
                }
            }

            if (xruns)
                pulseXruns = xruns.value();

            if (const auto wanted = p.wanted.load(); wanted > 0 && wanted != pulseApplied)
            {
                pulseApplied = wanted;

                if (const auto result = stream.setBufferSizeInFrames (wanted))
                    p.now = result.value();
            }
        }

        int pulseCallbacks = 0, pulseApplied = 0, pulseXruns = 0;

        void printStreamDebugInfo ([[maybe_unused]] oboe::AudioStream* stream)
        {
"""), ("""        void start() override
        {
            if (inputStream != nullptr)
                inputStream->start();
""", """        void start() override
        {
            pulseCallbacks = 0;

            if (inputStream != nullptr)
                inputStream->start();
"""), ("""bool isOboeAvailable()  { return OboeAudioIODeviceType::isOboeAvailable(); }
""", """bool isOboeAvailable()  { return OboeAudioIODeviceType::isOboeAvailable(); }

// [Pulse] 앱이 부르는 문 (src/engine/AudioStream.cpp 에 선언이 있다)
bool pulseSetStream (AudioIODevice& device, int wanted, int ceiling)
{
    if (auto* d = dynamic_cast<OboeAudioIODevice*> (&device))
    {
        d->pulseStream.ceiling = ceiling;
        d->pulseStream.wanted = wanted;
        return true;
    }

    return false;
}

/** now · burst · capacity · grown · exclusive · wanted 차례로 */
bool pulseGetStream (AudioIODevice& device, int* values)
{
    if (auto* d = dynamic_cast<OboeAudioIODevice*> (&device))
    {
        const auto& p = d->pulseStream;
        values[0] = p.now;
        values[1] = p.burst;
        values[2] = p.capacity;
        values[3] = p.grown;
        values[4] = p.exclusive;
        values[5] = p.wanted;
        return true;
    }

    return false;
}
"""))

patch("pulseLatency", ("""        int getOutputLatencyInSamples() override    { return outputLatency; }
        int getInputLatencyInSamples() override     { return inputLatency; }
""", """        // [Pulse] pulseLatency: 아직 재지 못했으면 0
        int getOutputLatencyInSamples() override    { return jmax (0, outputLatency); }
        int getInputLatencyInSamples() override     { return jmax (0, inputLatency); }
"""))

patch("pulseInputOnly", ("""            outputStream = std::make_unique<OboeStream> (outputDeviceId,
                                                         oboe::Direction::Output,
                                                         oboe::SharingMode::Exclusive,
""", """            // [Pulse] pulseInputOnly: 소리를 내지 않는 스트림이 재생 쪽의 빠른 길을 빼앗지 않게
            outputStream = std::make_unique<OboeStream> (outputDeviceId,
                                                         oboe::Direction::Output,
                                                         numOutputChannels > 0 ? oboe::SharingMode::Exclusive : oboe::SharingMode::Shared,
"""))

patch("pulseKnownBuffer", ("""    static bool isOboeAvailable()
    {
""", """    // [Pulse] pulseKnownBuffer
    static std::atomic<int>& pulseKnownBuffer()  { return OboeAudioIODevice::pulseNativeBuffer(); }

    static bool isOboeAvailable()
    {
"""), ("""bool isOboeAvailable()  { return OboeAudioIODeviceType::isOboeAvailable(); }
""", """bool isOboeAvailable()  { return OboeAudioIODeviceType::isOboeAvailable(); }

// [Pulse] pulseKnownBuffer: 기기가 한 번에 주고받는 크기 (0 = 모름). 앱이 지난번에 잰 값을 넣어 준다 (src/engine/AudioStream.cpp)
void pulseSetNativeBuffer (int frames)  { OboeAudioIODeviceType::pulseKnownBuffer() = jmax (0, frames); }
int pulseGetNativeBuffer()              { return OboeAudioIODeviceType::pulseKnownBuffer().load(); }
"""))

oboe.write_text(src, encoding="utf-8")
