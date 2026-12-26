#pragma once

#include "TestUtils.h"
#include "../engine/Session.h"
#include "../engine/TrackSets.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/mix/PulseComp.h"
#include "../plugins/mix/PulseDelay.h"
#include "../plugins/mix/PulseDrive.h"
#include "../plugins/mix/PulseEq.h"
#include "../plugins/mix/PulseMotion.h"
#include "../plugins/mix/PulseShape.h"

namespace pd
{

/** 믹스에 쓰는 이펙트: Pulse EQ · Comp · Delay · Shape · Motion · Drive. PD_SELFTEST_ONLY=mix */
namespace mixtest
{
constexpr double rate = 48000.0;

/** 언제나 재생 중인 시계 (120 BPM). 블록마다 run 이 앞으로 돌린다 */
struct Clock : public juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (120.0);
        p.setPpqPosition (beat);
        p.setIsPlaying (true);
        return p;
    }
    double beat = 0.0;
};

/** 소리를 블록으로 나눠 흘려보낸다 (버퍼는 필요하면 네 채널: 뒤의 둘은 다른 트랙) */
inline void run (juce::AudioProcessor& p, juce::AudioBuffer<float>& b, int block = 512, Clock* head = nullptr)
{
    p.setPlayHead (head);
    p.setRateAndBufferSizeDetails (rate, block);
    p.prepareToPlay (rate, block);
    juce::MidiBuffer none;
    for (int at = 0; at < b.getNumSamples(); at += block)
    {
        juce::AudioBuffer<float> part (b.getArrayOfWritePointers(), b.getNumChannels(), at, juce::jmin (block, b.getNumSamples() - at));
        p.processBlock (part, none);
        if (head != nullptr)
            head->beat += part.getNumSamples() / rate * 2.0;
    }
}
inline juce::AudioBuffer<float> sine (double hz, float level, double seconds, int channels = 2)
{
    juce::AudioBuffer<float> b (channels, (int) (rate * seconds));
    b.clear();
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c)
            b.setSample (c, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate));
    return b;
}
/** 노래 비슷한 것: 낮은음 · 화음 · 하이햇이 박자마다 */
inline juce::AudioBuffer<float> music (double seconds)
{
    juce::AudioBuffer<float> b (2, (int) (rate * seconds));
    juce::Random dice (7);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto t = i / rate, beat = std::fmod (t, 0.5);
        const auto low = 0.35 * std::sin (6.2832 * 55.0 * t) * std::exp (-beat * 5.0), mid = 0.10 * (std::sin (6.2832 * 220.0 * t) + std::sin (6.2832 * 277.2 * t) + std::sin (6.2832 * 329.6 * t));
        const auto hat = 0.08 * (dice.nextDouble() * 2.0 - 1.0) * std::exp (-std::fmod (t, 0.25) * 40.0);
        b.setSample (0, i, (float) (low + mid + hat));
        b.setSample (1, i, (float) (low + mid * 0.9 - hat * 0.6));
    }
    return b;
}
inline float level (const juce::AudioBuffer<float>& b, double from, double seconds)
{
    return juce::Decibels::gainToDecibels (test::rms (b, (int) (from * rate), (int) (seconds * rate)), -120.0f);
}
/** 이 음만의 크기 (dB) */
inline float tone (const juce::AudioBuffer<float>& b, int channel, double hz, double from, double seconds, double sampleRate = rate)
{
    auto re = 0.0, im = 0.0;
    const auto start = (int) (from * sampleRate), n = juce::jmin ((int) (seconds * sampleRate), b.getNumSamples() - start);
    for (int i = 0; i < n; ++i)
    {
        const auto w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n), a = juce::MathConstants<double>::twoPi * hz * i / sampleRate;
        re += w * b.getSample (channel, start + i) * std::cos (a);
        im += w * b.getSample (channel, start + i) * std::sin (a);
    }
    return juce::Decibels::gainToDecibels ((float) (4.0 * std::sqrt (re * re + im * im) / juce::jmax (1, n)), -120.0f);
}
} // namespace mixtest

inline void selfTestMixEffects (test::Checker& check)
{
    using namespace mixtest;
    using juce::String;

    // ---- EQ: 화면의 곡선과 진짜 소리가 같은가 ----
    {
        using P = mix::PulseEqProcessor;
        P eq;
        auto through = music (1.0);
        const auto before = through;
        run (eq, through);
        auto worst = 0.0f;
        for (int i = 0; i < before.getNumSamples(); ++i)
            worst = juce::jmax (worst, std::abs (through.getSample (0, i) - before.getSample (0, i)));
        check (worst < 1.0e-6f, "a new EQ changes nothing (" + String (worst, 7) + ")");

        const auto setUp = [&eq] (std::initializer_list<std::pair<const char*, float>> v)
        {
            eq.setCurrentProgram (0);
            for (const auto& [id, value] : v)
                eq.set (id, value);
        };
        setUp ({ { "b1_on", 1 }, { "b1_freq", 100 }, { "b3_freq", 400 }, { "b3_gain", -7 }, { "b3_q", 2 }, { "b5_freq", 3000 }, { "b5_gain", 6 }, { "b7_freq", 9000 }, { "b7_gain", 5 }, { "level", 0 } });
        auto off = 0.0f;
        for (const auto hz : { 60.0, 100.0, 250.0, 400.0, 1000.0, 3000.0, 8000.0, 14000.0 })
        {
            auto b = sine (hz, 0.1f, 0.6);
            run (eq, b);
            auto want = 0.0f;
            const auto s = eq.settings();
            for (const auto& band : s.band)
                if (band.on)
                    want += mix::responseDb (band, band.gain, (float) hz, rate);
            off = juce::jmax (off, std::abs (tone (b, 0, hz, 0.3, 0.3) - (-20.0f + want)));
        }
        check (off < 0.15f, "the drawn curve is what you hear (within " + String (off, 2) + " dB)");

        // 크기 맞추기: 많이 올려도 소리 크기는 비슷하다
        setUp ({ { "b4_freq", 900 }, { "b4_gain", 12 }, { "b4_q", 0.4f }, { "level", 1 } });
        auto kept = music (3.0);
        const auto was = level (kept, 1.0, 2.0);
        run (eq, kept);
        check (std::abs (level (kept, 1.0, 2.0) - was) < 5.0f, "matching keeps the loudness after a big boost (" + String (was, 1) + " -> " + String (level (kept, 1.0, 2.0), 1) + " dB)");

        // 움직이는 대역: 큰 소리만 누른다
        setUp ({ { "b5_freq", 3000 }, { "b5_range", -9 }, { "b5_threshold", -30 }, { "level", 0 } });
        auto quiet = sine (3000, 0.005f, 1.0), loud = sine (3000, 0.5f, 1.0);
        run (eq, quiet);
        run (eq, loud);
        const auto small = tone (quiet, 0, 3000, 0.5, 0.4) + 46.0f, big = tone (loud, 0, 3000, 0.5, 0.4) + 6.0f;
        check (std::abs (small) < 0.3f && big < -6.0f, "a moving band only acts when it gets loud (" + String (small, 1) + " dB quiet, " + String (big, 1) + " dB loud)");

        // 양옆만: 가운데 소리는 그대로
        setUp ({ { "b1_on", 1 }, { "b1_freq", 200 }, { "b1_where", 2 }, { "level", 0 } });
        auto centre = sine (80, 0.2f, 0.6), side = sine (80, 0.2f, 0.6);
        side.applyGain (1, 0, side.getNumSamples(), -1.0f);
        run (eq, centre);
        run (eq, side);
        check (std::abs (tone (centre, 0, 80, 0.3, 0.3) + 14.0f) < 0.2f && tone (side, 0, 80, 0.3, 0.3) < -35.0f,
               "cutting the sides leaves the middle (" + String (tone (centre, 0, 80, 0.3, 0.3), 1) + " / " + String (tone (side, 0, 80, 0.3, 0.3), 1) + " dB)");
    }

    // ---- 컴프레서 ----
    {
        using P = mix::PulseCompProcessor;
        P comp;
        comp.set ("threshold", -24);
        comp.set ("ratio", 4);
        comp.set ("automakeup", 0);
        auto b = sine (400, 0.5f, 1.0, 4);
        run (comp, b);
        // 사인의 크기는 재는 법에 따라 평균(-9 dB)과 꼭대기(-6 dB) 사이다: 줄인 양도 곡선의 그 사이여야 한다
        const auto down = tone (b, 0, 400, 0.6, 0.3) + 6.02f, least = mix::Compressor::curve (comp.settings(), -9.03f), most = mix::Compressor::curve (comp.settings(), -6.02f);
        check (down < least && down > most - 0.2f, "it turns down by what its curve says (" + String (down, 1) + " dB, curve " + String (least, 1) + " … " + String (most, 1) + ")");

        // 저절로 맞추기
        P fit;
        auto song = music (6.0);
        run (fit, song);
        fit.set ("threshold", fit.suggestThreshold (3.0f));
        auto again = music (6.0);
        juce::MidiBuffer none;
        auto sum = 0.0f;
        auto count = 0;
        const auto from = fit.drawn();
        for (int at = 0; at + 480 <= again.getNumSamples(); at += 480)
        {
            juce::AudioBuffer<float> part (again.getArrayOfWritePointers(), 2, at, 480);
            fit.processBlock (part, none);
        }
        for (auto i = from; i < fit.drawn(); ++i, ++count)
            sum += fit.reducedAt (i);
        check (count > 100 && sum / (float) count < -0.8f && sum / (float) count > -6.0f, "'fit to the sound' picks a sensible threshold (" + String (fit.get (P::threshold), 1) + " dB, turning down " + String (sum / (float) juce::jmax (1, count), 1) + " dB on average)");

        // 문
        P gate;
        for (const auto& [id, v] : std::initializer_list<std::pair<const char*, float>> { { "style", 5 }, { "threshold", -30 }, { "ratio", 10 }, { "range", 50 }, { "hold", 0.02f }, { "release", 0.03f } })
            gate.set (id, v);
        auto noisy = sine (300, 0.3f, 1.0);
        noisy.applyGain ((int) (rate * 0.4), noisy.getNumSamples() - (int) (rate * 0.4), 0.01f);
        run (gate, noisy);
        check (level (noisy, 0.1, 0.2) > -14.0f && level (noisy, 0.8, 0.15) < -80.0f, "the gate opens for sound and closes in the gaps (" + String (level (noisy, 0.1, 0.2), 0) + " / " + String (level (noisy, 0.8, 0.15), 0) + " dB)");

        // 치찰음: 높은 소리가 셀 때만, 낮은 소리는 두고
        P ess;
        for (const auto& [id, v] : std::initializer_list<std::pair<const char*, float>> { { "style", 4 }, { "threshold", -36 }, { "ratio", 6 } })
            ess.set (id, v);
        auto voice = sine (300, 0.2f, 0.8);
        const auto hiss = sine (8000, 0.2f, 0.8);
        for (int c = 0; c < 2; ++c)
            voice.addFrom (c, 0, hiss, c, 0, voice.getNumSamples());
        run (ess, voice);
        check (std::abs (tone (voice, 0, 300, 0.4, 0.3) + 13.98f) < 0.6f && tone (voice, 0, 8000, 0.4, 0.3) < -19.0f,
               "de-essing takes the hiss, not the voice (" + String (tone (voice, 0, 300, 0.4, 0.3), 1) + " / " + String (tone (voice, 0, 8000, 0.4, 0.3), 1) + " dB)");

        // 다른 트랙에 맞춰
        P duck;
        for (const auto& [id, v] : std::initializer_list<std::pair<const char*, float>> { { "threshold", -30 }, { "ratio", 8 }, { "attack", 0.001f }, { "automakeup", 0 }, { "key", 1 } })
            duck.set (id, v);
        auto pad = sine (300, 0.3f, 1.0, 4);
        for (int i = (int) (rate * 0.5); i < pad.getNumSamples(); ++i)
            for (int c = 2; c < 4; ++c)
                pad.setSample (c, i, 0.7f * (float) std::sin (i * 0.02));
        run (duck, pad);
        check (level (pad, 0.2, 0.2) > -14.0f && level (pad, 0.7, 0.2) < -25.0f, "it can follow another track (" + String (level (pad, 0.2, 0.2), 1) + " -> " + String (level (pad, 0.7, 0.2), 1) + " dB)");
    }

    // ---- 딜레이: 박자에 맞는 자리에 메아리 ----
    {
        mix::PulseDelayProcessor d;
        d.set ("beat", 7); // 점 8분 = 0.375초 (120)
        d.set ("mix", 1);
        d.set ("feedback", 0.5f);
        juce::AudioBuffer<float> b (2, (int) (rate * 2.0));
        b.clear();
        for (int i = 0; i < 240; ++i)
            for (int c = 0; c < 2; ++c)
                b.setSample (c, i, 0.8f * std::sin ((float) i * 0.13f));
        Clock clock;
        run (d, b, 512, &clock);
        const auto at = [&b] (double t) { return b.getMagnitude (0, (int) ((t - 0.004) * rate), (int) (0.016 * rate)); };
        check (at (0.375) > 0.4f && at (0.75) > 0.15f && at (0.55) < 0.01f && at (0.02) < 0.01f, "echoes land on the beat (" + String (at (0.375), 2) + " at 0.375 s, " + String (at (0.75), 2) + " at 0.75 s)");
    }

    // ---- 조용하면 쉰다: 여운을 자르지 않고, 소리가 오면 바로 깬다 ----
    {
        const auto block = [] (WrappedProcessor& p, float first) // 한 블록의 가장 큰 값
        {
            juce::AudioBuffer<float> b (p.getTotalNumInputChannels(), 480);
            b.clear();
            b.setSample (0, 0, first);
            b.setSample (1, 0, first);
            juce::MidiBuffer none;
            p.processBlock (b, none);
            return b.getMagnitude (0, 0, 480);
        };
        juce::StringArray never, deaf;
        for (const auto& info : builtInPlugins())
        {
            if (info.isInstrument)
                continue;
            WrappedProcessor p (info.create(), describe (info), &info);
            if (dynamic_cast<own::Processor*> (&p.inner()) == nullptr && info.id != "pulse-master" && ! info.id.startsWith ("dragonfly-"))
                continue;
            p.prepareToPlay (rate, 480);
            block (p, 0.5f);
            auto seconds = 0.0;
            for (; seconds < 40.0 && ! p.sleeping(); seconds += 0.01)
                block (p, 0.0f);
            if (seconds >= 40.0)
                never.add (info.id);
            const auto resting = block (p, 0.0f);
            auto woken = 0.0f;
            for (int i = 0; i < 100; ++i)
                woken = juce::jmax (woken, block (p, i == 0 ? 0.5f : 0.0f));
            if (resting != 0.0f || woken < 1.0e-4f)
                deaf.add (info.id);
        }
        check (never.isEmpty() && deaf.isEmpty(), "the effects rest while it is quiet and wake with the first sound" + (never.isEmpty() ? String() : " (never rest: " + never.joinIntoString (", ") + ")")
                   + (deaf.isEmpty() ? String() : " (do not wake: " + deaf.joinIntoString (", ") + ")"));

        const auto* info = findBuiltIn ("pulse-delay");
        WrappedProcessor p (info->create(), describe (*info), info);
        p.prepareToPlay (rate, 480);
        for (const auto& [id, value] : std::initializer_list<std::pair<const char*, float>> { { "sync", 0 }, { "time", 1.9f }, { "feedback", 0.5f } })
            dynamic_cast<own::Processor&> (p.inner()).set (id, value);
        for (int i = 0; i < 1000; ++i) // 잠들 때까지
            block (p, 0.0f);
        const auto slept = p.sleeping();
        block (p, 0.5f);
        auto first = 0.0f, second = 0.0f;
        for (int i = 1; i < 420; ++i)
        {
            const auto m = block (p, 0.0f);
            (i < 250 ? first : second) = juce::jmax (i < 250 ? first : second, m);
        }
        check (slept && first > 0.05f && second > 0.02f, "a long echo is not cut off by the silence before it (" + String (first, 2) + " at 1.9 s, " + String (second, 2) + " at 3.8 s)");
    }

    // ---- 모든 프리셋: 소리가 나고, 터지지 않고, 크기가 너무 달라지지 않는다. 저장한 것이 그대로 돌아온다 ----
    for (const auto* id : { "pulse-eq", "pulse-comp", "pulse-delay", "pulse-shape", "pulse-motion", "pulse-drive" })
    {
        const auto* info = findBuiltIn (id);
        if (! check (info != nullptr, String (id) + " is in the list"))
            continue;
        const auto dry = music (2.0);
        const auto was = level (dry, 0.5, 1.5);
        juce::StringArray bad;
        auto loudest = -100.0f, softest = 100.0f;
        auto spent = 0.0;
        int count = 0;
        const auto made = info->create();
        auto* p = dynamic_cast<own::Processor*> (made.get());
        for (int i = 0; i < p->getNumPrograms(); ++i)
        {
            p->setCurrentProgram (i);
            juce::AudioBuffer<float> b (4, dry.getNumSamples());
            b.clear();
            for (int c = 0; c < 2; ++c)
            {
                b.copyFrom (c, 0, dry, c, 0, dry.getNumSamples());
                b.copyFrom (c + 2, 0, dry, c, 0, dry.getNumSamples());
            }
            Clock clock;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            run (*p, b, 512, &clock);
            spent += juce::Time::getMillisecondCounterHiRes() - t0;
            ++count;
            const auto now = level (b, 0.5, 1.5) - was;
            loudest = juce::jmax (loudest, now);
            softest = juce::jmin (softest, now);
            const auto peak = b.getMagnitude (0, 0, b.getNumSamples());
            if (! std::isfinite (now) || ! std::isfinite (peak) || peak > 4.0f || now > 9.0f || now < -30.0f)
                bad.add (p->getProgramName (i) + " (" + String (now, 1) + " dB, peak " + String (peak, 2) + ")");
        }
        check (bad.isEmpty(), String (info->name) + ": all " + String (count) + " presets sound, none blows up (" + String (softest, 1) + " … " + String (loudest, 1) + " dB, " + String (spent / count / 20.0, 2) + "% of a core) " + bad.joinIntoString (", "));

        p->setCurrentProgram (p->getNumPrograms() - 1);
        juce::MemoryBlock state;
        p->getStateInformation (state);
        const auto other = info->create();
        other->setStateInformation (state.getData(), (int) state.getSize());
        auto same = other->getCurrentProgram() == p->getCurrentProgram();
        const auto* q = dynamic_cast<own::Processor*> (other.get());
        for (int i = 0; i < (int) p->knobs().size(); ++i)
            same = same && std::abs (p->get (i) - q->get (i)) <= std::abs (p->get (i)) * 1.0e-3f + 1.0e-4f;
        if (auto* shape = dynamic_cast<mix::PulseShapeProcessor*> (p))
            same = same && mix::PulseShapeProcessor::text (shape->nodes()) == mix::PulseShapeProcessor::text (dynamic_cast<const mix::PulseShapeProcessor*> (q)->nodes());
        check (same, String (info->name) + " comes back from a saved song as it was");
    }
}

/** 곡 안에서: 트랙에 넣고, 박자에 맞춰 움직이고, 딜레이 버스가 이것을 쓴다. 다른 트랙을 듣는 것은 selfTestSidechain 에서 */
inline void selfTestMixInSession (test::Checker& check)
{
    using juce::String;
    const auto folder = test::freshFolder ("mix");
    Session session (folder, false);
    session.newProject (Session::ProjectTemplate::empty);
    session.setBpm (120.0);
    auto sr = 44100.0;
    auto* pad = session.addBuiltInTrack ("pulse-wave", "Pad");
    if (! check (pad != nullptr, "a track for the mixing effects"))
        return;
    session.setProgram (*session.instrumentOf (*pad), wave::presetNamed ("넓은 소우 패드"));
    if (auto* c = session.createClip (*pad, 0.0, 8.0))
        c->getSequence().addNote (48, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (8.0), 100, 0, nullptr);
    session.setLoopRange (0.0, 8.0);

    auto* shape = session.addEffectPlugin (*pad, describe (*findBuiltIn ("pulse-shape")));
    check (shape != nullptr && session.canSidechain (*shape) && session.programNames (*shape).size() >= 15, "Pulse Shape goes on a track and can listen to another");
    const auto song = test::renderToBuffer (session, sr, true);
    const auto part = [&] (double beat, double beats) { return juce::Decibels::gainToDecibels (test::rms (song, (int) (beat * 0.5 * sr), (int) (beats * 0.5 * sr)), -100.0f); };
    check (part (6.02, 0.06) < part (6.7, 0.2) - 12.0f && part (5.02, 0.06) < part (5.7, 0.2) - 12.0f,
           "it pumps with the beat in a rendered song (" + String (part (6.02, 0.06), 0) + " -> " + String (part (6.7, 0.2), 0) + " dB)");

    auto* bus = session.ensureBusForUi (Session::Bus::delay);
    juce::String on;
    if (bus != nullptr)
        for (auto* p : bus->pluginList.getPlugins())
            if (auto* d = innerOf<mix::PulseDelayProcessor> (p))
                on << builtInIdOf (*p) << " " << juce::roundToInt (d->get (mix::PulseDelayProcessor::mix) * 100.0f) << "%";
    check (on == "pulse-delay 100%", "the delay bus uses Pulse Delay, echoes only (" + on + ")");

    // 세트: 적힌 프리셋이 모두 있고, 넣으면 이펙트와 센드가 한 번에, 되돌리기도 한 번
    juce::StringArray missing;
    for (const auto& s : sets::all())
        for (const auto& step : s.steps)
        {
            const auto* info = findBuiltIn (step.plugin);
            const auto made = info != nullptr ? info->create() : nullptr;
            const auto* own = dynamic_cast<own::Processor*> (made.get());
            if (own == nullptr || (juce::String (step.preset).isNotEmpty() && own->indexOfPreset (juce::String::fromUTF8 (step.preset)) < 0))
                missing.add (juce::String::fromUTF8 (s.name) + ": " + juce::String::fromUTF8 (step.preset));
            for (const auto& [id, value] : step.values)
                if (own != nullptr && (own->indexOf (id) < 0 || value < own->knobs()[(size_t) own->indexOf (id)].low || value > own->knobs()[(size_t) own->indexOf (id)].high))
                    missing.add (juce::String::fromUTF8 (s.name) + ": " + id);
        }
    check (missing.isEmpty() && sets::all().size() >= 30, String ((int) sets::all().size()) + " sets, every preset in them exists " + missing.joinIntoString (", "));
    const auto effects = [&]
    {
        juce::StringArray on;
        for (auto* p : session.effectsOf (*pad))
            on.add (builtInIdOf (*p) + ":" + session.programNames (*p)[p->getAutomatableParameters().isEmpty() ? 0 : innerOf<own::Processor> (p)->getCurrentProgram()]);
        return on.joinIntoString (" > ");
    };
    const auto before = effects();
    const auto sentBefore = session.busSend (*pad, Session::Bus::reverb);
    sets::apply (session, *pad, sets::all().front());
    const auto after = effects();
    check (session.effectsOf (*pad).size() == 3 && after.contains (juce::String::fromUTF8 ("또렷하게")) && after.contains (juce::String::fromUTF8 ("치찰음")) && session.busSend (*pad, Session::Bus::reverb) > 0.15f,
           "a set puts its effects on in one go (" + after + ", room " + String (session.busSend (*pad, Session::Bus::reverb), 2) + ")");
    const auto heard = test::renderToBuffer (session, sr, true);
    check (test::rms (heard) > 0.003f && heard.getMagnitude (0, heard.getNumSamples()) < 1.5f, "and the song still sounds");
    session.undo();
    check (effects() == before && std::abs (session.busSend (*pad, Session::Bus::reverb) - sentBefore) < 0.01f, "one undo takes it all back (" + effects() + ")");

    // 우리 이펙트가 목록 맨 앞에, 자주 쓰는 차례로
    juce::StringArray first;
    for (const auto* p : ourEffects())
        first.add (p->id);
    check (first.size() == 10 && first[0] == "pulse-eq" && first[1] == "pulse-comp", "our own effects lead the list (" + first.joinIntoString (", ") + ")");
    folder.deleteRecursively();
}

} // namespace pd
