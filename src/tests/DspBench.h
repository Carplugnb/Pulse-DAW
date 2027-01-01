#pragma once

#include "TestUtils.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/sounds/PulseSounds.h"
#include <algorithm>
#include <map>
#if ! JUCE_WINDOWS
 #include <time.h>
#endif

namespace pd
{

/** `PocketDAW --dspbench`: 순정 악기와 이펙트 하나하나가 소리를 만드는 데 드는 CPU (한 코어의 %). 창도 소리 장치도 쓰지 않는다.

    - 악기는 여덟 박 동안 8분음표 펼침과 화음을 함께 친다 (기기 시나리오 4 와 같은 가락, 네댓 소리가 늘 겹친다)
    - 이펙트는 드럼 같은 잡음과 톱니 화음을 지나게 한다
    - PD_DSP_ONLY=글자 : 이름에 그 글자가 든 것만
    - PD_DSP_KEEP=폴더 : 나온 소리를 적어 둔다. 이미 적어 둔 것이 있으면 견줘서 얼마나 다른지 보인다 (고치기 전의 앱으로 먼저 적는다)
    고치기 전후를 같은 기계에서 견주는 데 쓴다. 숫자 하나하나보다 비율을 본다. */
inline int runDspBench()
{
    constexpr double rate = 48000.0;
    constexpr int block = 192; // 휴대폰의 흔한 묶음
    const auto only = juce::SystemStats::getEnvironmentVariable ("PD_DSP_ONLY", {});
    const auto keep = juce::SystemStats::getEnvironmentVariable ("PD_DSP_KEEP", {});
    if (keep.isNotEmpty())
        juce::File (keep).createDirectory();

    const auto cpuMs = []
    {
       #if JUCE_WINDOWS
        return juce::Time::getMillisecondCounterHiRes();
       #else
        timespec ts {};
        clock_gettime (CLOCK_THREAD_CPUTIME_ID, &ts);
        return (double) ts.tv_sec * 1000.0 + (double) ts.tv_nsec / 1.0e6;
       #endif
    };

    struct Total { double share = 0.0, most = 0.0; int count = 0; float apart = -200.0f; };
    std::map<juce::String, Total> totals;

    const auto inDb = [] (float gain) { return juce::Decibels::gainToDecibels (gain, -200.0f); };
    /** 적어 둔 소리와 가장 많이 다른 데 (그 소리의 가장 큰 데를 0 dB 로 보고). 처음이면 적는다 */
    const auto compare = [&] (const juce::String& name, const juce::AudioBuffer<float>& now)
    {
        if (keep.isEmpty())
            return -200.0f;
        const auto file = juce::File (keep).getChildFile (juce::File::createLegalFileName (name) + ".f32");
        const auto bytes = sizeof (float) * (size_t) now.getNumSamples();
        juce::MemoryBlock before;
        if (! file.existsAsFile())
        {
            juce::FileOutputStream out (file);
            for (int c = 0; c < 2; ++c)
                out.write (now.getReadPointer (c), bytes);
            return -200.0f;
        }
        if (! file.loadFileAsData (before) || before.getSize() != bytes * 2)
            return 200.0f;
        float most = 0.0f, peak = 1.0e-9f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < now.getNumSamples(); ++i)
            {
                const auto was = reinterpret_cast<const float*> (static_cast<const char*> (before.getData()) + bytes * (size_t) c)[i];
                most = juce::jmax (most, std::abs (was - now.getSample (c, i)));
                peak = juce::jmax (peak, std::abs (was));
            }
        return inDb (most / peak);
    };

    /** 한 번 데운 뒤 세 번 재서 가장 빠른 것 (다른 일에 밀린 것을 뺀다) */
    const auto measure = [&] (const juce::String& group, const juce::String& name, WrappedProcessor& p, double seconds, const std::function<void (juce::AudioBuffer<float>&, juce::MidiBuffer&, int)>& feed)
    {
        const auto blocks = (int) (seconds * rate / block);
        juce::AudioBuffer<float> heard (2, blocks * block);
        juce::AudioBuffer<float> buffer (juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), block);
        juce::MidiBuffer midi;
        double best = 1.0e9;
        for (int turn = 0; turn < 4; ++turn)
        {
            p.reset();
            double spent = 0.0;
            for (int b = 0; b < blocks; ++b)
            {
                midi.clear();
                buffer.clear();
                feed (buffer, midi, b * block);
                const auto t = cpuMs();
                p.processBlock (buffer, midi);
                spent += cpuMs() - t;
                if (turn == 3)
                    for (int c = 0; c < 2; ++c)
                        heard.copyFrom (c, b * block, buffer, c, 0, block);
            }
            if (turn > 0)
                best = juce::jmin (best, spent);
        }
        const auto share = best / (seconds * 1000.0) * 100.0;
        const auto apart = compare (group + " " + name, heard);
        auto& t = totals[group];
        t.share += share;
        t.most = juce::jmax (t.most, share);
        t.apart = juce::jmax (t.apart, apart);
        ++t.count;
        std::cout << (group + " " + name).paddedRight (' ', 46) << juce::String (share, 3).paddedLeft (' ', 9) << " %"
                  << (keep.isEmpty() ? juce::String() : "   apart " + juce::String (apart, 1) + " dB")
                  << "   level " << juce::String (inDb (heard.getMagnitude (0, heard.getNumSamples())), 1) << " dB" << std::endl;
    };
    const auto wanted = [&only] (const juce::String& name) { return only.isEmpty() || name.containsIgnoreCase (only); };

    // ---- 악기 ----
    const auto play = [&] (int root)
    {
        return [root] (juce::AudioBuffer<float>&, juce::MidiBuffer& midi, int from)
        {
            static const int steps[] = { 0, 7, 12, 4, 7, 14, 12, 7 };
            const auto at = [&] (int sample, const juce::MidiMessage& m)
            {
                if (sample >= from && sample < from + block)
                    midi.addEvent (m, sample - from);
            };
            constexpr int half = 12000; // 120 BPM 의 8분음표
            for (int n = 0; n < 16; ++n)
            {
                at (n * half, juce::MidiMessage::noteOn (1, root + steps[n % 8], (juce::uint8) (70 + (n * 13) % 50)));
                at (n * half + 21600, juce::MidiMessage::noteOff (1, root + steps[n % 8]));
            }
            for (int bar = 0; bar < 2; ++bar)
                for (const auto k : { -12, -8, -5 })
                {
                    at (bar * half * 8 + 1, juce::MidiMessage::noteOn (1, root + k, (juce::uint8) 80));
                    at (bar * half * 8 + half * 8 - 600, juce::MidiMessage::noteOff (1, root + k));
                }
        };
    };
    const auto make = [&] (const char* id)
    {
        const auto* info = findBuiltIn (id);
        auto p = std::make_unique<WrappedProcessor> (info->create(), describe (*info), info);
        p->setNonRealtime (true); // 녹음을 다 풀고 나서 잰다
        p->setPlayConfigDetails (p->getTotalNumInputChannels(), 2, rate, block);
        p->prepareToPlay (rate, block);
        return p;
    };
    if (auto p = make ("sounds"))
        for (const auto& patch : sounds::PatchBank::get().patches())
        {
            static const char* const engines[] = { "sampler", "synth", "organ" };
            const auto group = juce::String (engines[(int) patch.engine]);
            if (! wanted (group + " " + patch.id))
                continue;
            auto& s = dynamic_cast<sounds::PulseSoundsProcessor&> (p->inner());
            s.loadPatch (patch.id);
            if (! s.waitUntilLoaded (60000) || s.lastError().isNotEmpty())
            {
                std::cout << group << " " << patch.id << ": " << s.lastError() << std::endl;
                continue;
            }
            measure (group, patch.id, *p, 4.5, play (juce::jlimit (patch.lowest + 12, juce::jmax (patch.lowest + 12, patch.highest - 14), 60)));
        }
    for (const auto* id : { "pulse-wave", "drums", "pulse-voice" })
    {
        auto p = make (id);
        for (int i = 0; i < p->getNumPrograms(); ++i)
        {
            const auto name = juce::String (i).paddedLeft ('0', 2) + " " + p->getProgramName (i);
            if (! wanted (juce::String (id) + " " + name))
                continue;
            p->setCurrentProgram (i);
            test::pumpMessages (40); // 표를 짜는 일은 메시지로 온다
            measure (id, name, *p, 4.5, play (juce::String (id) == "drums" ? 48 : 60));
        }
    }

    // ---- 이펙트 ----
    juce::AudioBuffer<float> song (2, (int) (rate * 4.0));
    {
        juce::Random random (20270101);
        for (int i = 0; i < song.getNumSamples(); ++i)
        {
            const auto beat = (float) (i % 12000) / 12000.0f;
            const auto hit = random.nextFloat() * 2.0f - 1.0f;
            auto chord = 0.0f;
            for (const auto hz : { 110.0, 164.8, 220.0, 277.2 })
                chord += (float) (std::fmod (i * hz / rate, 1.0) * 2.0 - 1.0);
            song.setSample (0, i, 0.35f * hit * std::exp (-14.0f * beat) + 0.09f * chord);
            song.setSample (1, i, 0.25f * hit * std::exp (-22.0f * beat) + 0.1f * chord);
        }
    }
    for (const auto* info : ourEffects())
    {
        auto p = make (info->id.toRawUTF8());
        for (int i = 0; i < p->getNumPrograms(); ++i)
        {
            const auto name = juce::String (i).paddedLeft ('0', 2) + " " + p->getProgramName (i);
            if (! wanted (info->id + " " + name))
                continue;
            p->setCurrentProgram (i);
            measure (info->id, name, *p, 4.0, [&song] (juce::AudioBuffer<float>& b, juce::MidiBuffer&, int from)
            {
                for (int c = 0; c < 2; ++c)
                    b.copyFrom (c, 0, song, c, from, block);
            });
        }
    }

    std::cout << std::endl;
    for (const auto& [group, t] : totals)
        std::cout << "TOTAL " << group.paddedRight (' ', 16) << juce::String (t.count).paddedLeft (' ', 4) << " sounds, average " << juce::String (t.share / t.count, 3).paddedLeft (' ', 7) << " %, most "
                  << juce::String (t.most, 3).paddedLeft (' ', 7) << " %" << (keep.isEmpty() ? juce::String() : ", furthest apart " + juce::String (t.apart, 1) + " dB") << std::endl;
    return 0;
}

} // namespace pd
