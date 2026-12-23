#include "AudioStream.h"

#if JUCE_ANDROID
namespace juce
{
// tools/patch_juce_android.py 가 juce_Oboe_android.cpp 에 넣는다
bool pulseSetStream (AudioIODevice&, int wanted, int ceiling);
bool pulseGetStream (AudioIODevice&, int* values);
void pulseSetNativeBuffer (int frames);
int pulseGetNativeBuffer();
}
#endif

namespace pd::audiostream
{

State read (juce::AudioIODevice& device)
{
    State s;
    s.buffer = device.getCurrentBufferSizeSamples();
   #if JUCE_ANDROID
    int v[6] {};
    if (juce::pulseGetStream (device, v) && v[1] > 0)
    {
        s.buffer = v[0] > 0 ? v[0] : s.buffer;
        s.burst = v[1];
        s.capacity = v[2];
        s.grown = v[3];
        s.exclusive = v[4] != 0;
        s.asked = v[5];
        s.adjustable = s.capacity > s.burst;
    }
   #endif
    return s;
}

void set (juce::AudioIODevice& device, int wanted, int ceiling)
{
   #if JUCE_ANDROID
    juce::pulseSetStream (device, wanted, ceiling);
   #else
    juce::ignoreUnused (device, wanted, ceiling);
   #endif
}

int nativeBuffer()
{
   #if JUCE_ANDROID
    return juce::pulseGetNativeBuffer();
   #else
    return 0;
   #endif
}

void setNativeBuffer (int frames)
{
   #if JUCE_ANDROID
    juce::pulseSetNativeBuffer (frames);
   #else
    juce::ignoreUnused (frames);
   #endif
}

double outputDelay (juce::AudioIODevice& device)
{
    const auto rate = device.getCurrentSampleRate();
    if (rate <= 0.0)
        return 0.0;
    const auto reported = juce::jmax (0, device.getOutputLatencyInSamples());
   #if JUCE_ANDROID
    // 스트림이 잰 값: 지금 쓰는 자리가 스피커에 닿기까지 (버퍼 포함). 아직 못 쟀으면 버퍼만큼은 늦는다
    return (reported > 0 ? reported : read (device).buffer) / rate;
   #else
    return (reported + device.getCurrentBufferSizeSamples()) / rate;
   #endif
}

double inputDelay (juce::AudioIODevice& device)
{
    const auto rate = device.getCurrentSampleRate();
    return rate > 0.0 ? juce::jmax (0, device.getInputLatencyInSamples()) / rate : 0.0;
}

//==============================================================================
juce::String BufferRule::Memory::toString() const
{
    return juce::String (quick) + "," + juce::String (tooSmall) + "," + juce::String (tooSmallUntil);
}

BufferRule::Memory BufferRule::Memory::fromString (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, ",", {});
    Memory m;
    if (parts.size() == 3)
    {
        m.quick = juce::jmax (0, parts[0].getIntValue());
        m.tooSmall = juce::jmax (0, parts[1].getIntValue());
        m.tooSmallUntil = parts[2].getLargeIntValue();
    }
    return m;
}

/** ms 를 묶음(burst)의 배수로 (올림) */
int BufferRule::frames (double ms) const
{
    return juce::jmax (1, (int) std::ceil (rate_ * ms / 1000.0 / burst_ - 1.0e-6)) * burst_;
}

void BufferRule::open (int burst, int capacity, double rate, tuning::DeviceClass klass, const Memory& remembered)
{
    burst_ = juce::jmax (1, burst);
    rate_ = juce::jmax (8000.0, rate);
    capacity = capacity > burst_ ? capacity / burst_ * burst_ : 0;
    const auto within = [capacity] (int f) { return capacity > 0 ? juce::jmin (f, capacity) : f; };

    using C = tuning::DeviceClass;
    ceiling_ = within (frames (80.0));
    quickMin_ = within (juce::jmax (2 * burst_, frames (3.0)));
    quickMax_ = within (frames (40.0));
    relaxed_ = within (frames (klass == C::recommended ? 20.0 : klass == C::capable ? 24.0 : 32.0));

    memory_ = remembered;
    if (memory_.quick <= 0)
        memory_.quick = frames (klass == C::recommended ? 6.0 : klass == C::capable ? 10.0 : 16.0);
    memory_.quick = juce::jlimit (quickMin_, juce::jmax (quickMin_, quickMax_), (memory_.quick + burst_ - 1) / burst_ * burst_);

    lastGrown_ = -1;
    boosted_ = 0;
    boostLeft_ = clean_ = 0.0;
    sinceGrowth_ = 1.0e9;
    wasQuick_ = true;
}

int BufferRule::step (const Now& n)
{
    if (! isOpen())
        return 0;
    sinceGrowth_ += n.seconds;
    boostLeft_ = juce::jmax (0.0, boostLeft_ - n.seconds);

    if (lastGrown_ >= 0 && n.grown > lastGrown_)
    {
        // 콜백이 끊김을 보고 늘려 두었다
        if (wasQuick_)
        {
            const auto again = sinceGrowth_ < 60.0;
            if (again && n.buffer > memory_.quick)
            {
                memory_.tooSmall = memory_.quick;
                memory_.tooSmallUntil = n.wallMs + (juce::int64) 7 * 24 * 3600 * 1000;
                memory_.quick = juce::jmin (n.buffer, quickMax_);
            }
        }
        boosted_ = juce::jmax (boosted_ * (boostLeft_ > 0.0 ? 1 : 0), juce::jmin (n.buffer, ceiling_));
        boostLeft_ = 20.0;
        sinceGrowth_ = clean_ = 0.0;
    }
    lastGrown_ = n.grown;

    const auto quickNow = n.live || ! n.playing;
    if (n.live && wasQuick_ && boostLeft_ <= 0.0)
    {
        clean_ += n.seconds;
        const auto smaller = memory_.quick - burst_;
        if (clean_ >= 180.0 && smaller >= quickMin_ && (smaller > memory_.tooSmall || n.wallMs >= memory_.tooSmallUntil))
        {
            memory_.quick = smaller;
            clean_ = 0.0;
        }
    }
    wasQuick_ = quickNow;

    auto wanted = quickNow ? memory_.quick : juce::jmax (relaxed_, memory_.quick);
    if (boostLeft_ > 0.0)
        wanted = juce::jmax (wanted, boosted_);
    return juce::jmin (wanted, ceiling_);
}

} // namespace pd::audiostream
