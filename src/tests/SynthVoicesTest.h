#pragma once

#include "TestUtils.h"
#include "../plugins/BuiltIns.h"
#include "../Edition.h"

#if PULSE_GPL_PARTS
namespace pocketdaw_vial // third_party/vital/pocketdaw/VialAdapter.cpp
{
int readyVoices (juce::AudioProcessor&);
int playingVoices (juce::AudioProcessor&);
}

namespace pd::test
{

/** 내장 신스의 목소리와 소리 스레드의 약속. PD_SELFTEST_ONLY=voices */
inline void selfTestSynthVoices (Checker& check)
{
    const BuiltInPlugin* info = nullptr;
    for (const auto& p : builtInPlugins())
        if (p.id == "vial")
            info = &p;
    if (! check (info != nullptr, "VitaRM is built in"))
        return;
    WrappedProcessor wrapped (info->create(), describe (*info), info);
    auto& synth = wrapped.inner();
    constexpr double rate = 48000.0;
    constexpr int block = 512;
    wrapped.setPlayConfigDetails (0, 2, rate, block);

    juce::AudioBuffer<float> buffer (2, block);
    // 음을 이만큼 한꺼번에 누르고 잠깐 돌린 뒤, 울리는 목소리 수와 소리 크기
    const auto chord = [&] (int notes, int blocks = 12)
    {
        struct Result { int playing = 0; float peak = 0.0f; bool sane = true; } r;
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                for (int i = 0; i < notes; ++i)
                    midi.addEvent (juce::MidiMessage::noteOn (1, 30 + i * 2, 0.6f), 0);
            buffer.clear();
            wrapped.processBlock (buffer, midi);
            const auto peak = buffer.getMagnitude (0, block);
            r.sane = r.sane && std::isfinite (peak) && peak < 20.0f;
            r.peak = juce::jmax (r.peak, peak);
        }
        r.playing = pocketdaw_vial::playingVoices (synth);
        for (int b = 0; b < 200 && pocketdaw_vial::playingVoices (synth) > 0; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent (juce::MidiMessage::allNotesOff (1), 0);
            buffer.clear();
            wrapped.processBlock (buffer, midi);
        }
        return r;
    };

    // 목소리는 쓸 만큼만 만들어 둔다: 8음짜리 소리면 8 + 사라지는 중인 8, 그리고 하나 (둘씩 짝이라 18)
    check (pocketdaw_vial::readyVoices (synth) == 0, "a VitaRM that isn't playing yet has no voices made");
    wrapped.prepareToPlay (rate, block);
    const auto ready = pocketdaw_vial::readyVoices (synth);
    check (ready == 18, "an 8-note patch gets the voices it can use, not all 34 (" + juce::String (ready) + ")");
    auto r = chord (8);
    check (r.sane && r.peak > 0.01f && r.playing == 8, "eight notes sound together (" + juce::String (r.playing) + ", peak " + juce::String (r.peak, 2) + ")");
    r = chord (16, 40);
    check (r.sane && r.playing == 8, "sixteen at once keep the last eight (" + juce::String (r.playing) + ")");

    // 더 많은 음으로 바꾸면 화면 스레드가 목소리를 더 만든다. 그 사이에 쳐도 있는 목소리로 울린다
    juce::AudioProcessorParameter* polyphony = nullptr;
    for (auto* p : wrapped.getParameters())
        if (p->getName (64) == "Polyphony")
            polyphony = p;
    if (check (polyphony != nullptr, "VitaRM's polyphony is a parameter"))
    {
        polyphony->setValueNotifyingHost ((24.0f - 1.0f) / 31.0f);
        r = chord (24, 4);
        check (r.sane && r.playing > 8 && r.playing <= ready, "right after asking for more, notes use the voices there are (" + juce::String (r.playing) + ")");
       #if JUCE_MODAL_LOOPS_PERMITTED // 메시지 루프를 돌려야 해서 데스크톱에서만
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        check (pocketdaw_vial::readyVoices (synth) == 34, "then the rest are made off the audio thread (" + juce::String (pocketdaw_vial::readyVoices (synth)) + ")");
        r = chord (24);
        check (r.sane && r.playing == 24, "and 24 notes sound together (" + juce::String (r.playing) + ")");
       #endif
    }

    // 플러그인이 멈춰 달라고 하면 그 동안은 조용하다 (프리셋을 바꾸는 동안 소리 스레드가 엔진을 건드리지 않게)
    const auto peakWhile = [&]
    {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
        float peak = 0.0f;
        for (int b = 0; b < 6; ++b)
        {
            for (int c = 0; c < 2; ++c)
                juce::FloatVectorOperations::fill (buffer.getWritePointer (c), 0.5f, block);
            wrapped.processBlock (buffer, midi);
            peak = juce::jmax (peak, buffer.getMagnitude (0, block));
        }
        return peak;
    };
    synth.suspendProcessing (true);
    check (peakWhile() < 1.0e-6f, "a plug-in that asks for a pause gets silence");
    synth.suspendProcessing (false);
    std::atomic<bool> held { false }, done { false };
    juce::Thread::launch ([&]
    {
        const juce::ScopedLock sl (synth.getCallbackLock());
        held = true;
        while (! done)
            juce::Thread::sleep (1);
        held = false;
    });
    while (! held)
        juce::Thread::sleep (1);
    const auto before = juce::Time::getMillisecondCounterHiRes();
    const auto quiet = peakWhile();
    const auto took = juce::Time::getMillisecondCounterHiRes() - before;
    done = true;
    check (quiet < 1.0e-6f && took < 100.0, "and one that is busy doesn't make the audio thread wait (" + juce::String (took, 1) + " ms)");
    while (held)
        juce::Thread::sleep (1);
    check (peakWhile() > 0.001f, "it plays again after that");
}

} // namespace pd::test
#else
namespace pd::test
{
inline void selfTestSynthVoices (Checker&) {}
}
#endif
