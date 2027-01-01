#pragma once

#include "TestUtils.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/sounds/Dsp.h"
#include "../plugins/sounds/Fft.h"
#include "../plugins/sounds/PulseSounds.h"
#include <random>

namespace pd::test
{

/** 네 값씩 한꺼번에 하는 셈이 하나씩 하는 셈과 같은지, 그리고 묶음의 길이가 들쭉날쭉해도 순정 소리가 그대로인지.
    `PD_SELFTEST_ONLY=dsp PocketDAW --selftest` 로 이것만 돌릴 수 있다. 얼마나 빠른지는 --dspbench 가 잰다. */
inline void selfTestDsp (Checker& check)
{
    namespace dsp = sounds::dsp;
    const auto inDb = [] (double v) { return juce::String (20.0 * std::log10 (std::max (1.0e-12, v)), 1) + " dB"; };
    std::mt19937 random (20270101);
    std::uniform_real_distribution<float> bi (-1.0f, 1.0f);

    // 함수들
    {
        auto sine = 0.0, circle = 0.0, exp = 0.0, log = 0.0, tanh = 0.0, soft = 0.0;
        for (int i = 0; i < 40000; i += 4)
        {
            const auto x = dsp::F4 { 0.0f, 1.0f, 2.0f, 3.0f } + (float) i; // 0 … 40000
            dsp::F4 s, c;
            dsp::sinCos ((x - 20000.0f) * 1.0e-4f, s, c);
            const auto a = dsp::sine (x * 5.0e-5f), e = dsp::exp ((x - 20000.0f) * 1.0e-3f), l = dsp::log2 ((x + 1.0f) * 1.0e-3f), t = dsp::tanh ((x - 20000.0f) * 3.0e-4f), f = dsp::soft ((x - 20000.0f) * 3.0e-4f);
            for (int j = 0; j < 4; ++j)
            {
                const auto at = (double) (i + j), turn = (at - 20000.0) * 1.0e-4;
                sine = std::max (sine, std::abs (a[j] - std::sin (juce::MathConstants<double>::twoPi * at * 5.0e-5)));
                circle = std::max ({ circle, std::abs (s[j] - std::sin (juce::MathConstants<double>::twoPi * turn)), std::abs (c[j] - std::cos (juce::MathConstants<double>::twoPi * turn)) });
                const auto wanted = std::exp ((double) (((float) at - 20000.0f) * 1.0e-3f));
                exp = std::max (exp, std::abs (e[j] - wanted) / wanted);
                log = std::max (log, std::abs (l[j] - std::log2 ((double) (((float) at + 1.0f) * 1.0e-3f))));
                tanh = std::max (tanh, std::abs (t[j] - std::tanh ((at - 20000.0) * 3.0e-4)));
                soft = std::max (soft, (double) std::abs (f[j] - dsp::soft (((float) at - 20000.0f) * 3.0e-4f)));
            }
        }
        check (sine < 3.0e-6 && circle < 3.0e-6 && exp < 3.0e-6 && log < 3.0e-6 && tanh < 3.0e-6 && soft < 1.0e-6,
               "the four-at-a-time sine, exp, log2, tanh and soft clip agree with the standard ones (" + inDb (sine) + ", " + inDb (circle) + ", " + inDb (exp) + ", " + inDb (log) + ", "
                   + inDb (tanh) + ", " + inDb (soft) + ")");
    }

    // 푸리에 변환: 뜻대로 셈한 것과
    {
        auto worst = 0.0, back = 0.0;
        for (int n = 2; n <= 512; n *= 2)
        {
            std::vector<std::complex<float>> a ((size_t) n);
            std::vector<float> x ((size_t) n), re ((size_t) n / 2 + 1), im ((size_t) n / 2 + 1), again ((size_t) n);
            for (int i = 0; i < n; ++i)
            {
                a[(size_t) i] = { bi (random), bi (random) };
                x[(size_t) i] = bi (random);
            }
            const auto from = a;
            wave::fft (a, false);
            if (n >= 4)
                wave::realToBins (x.data(), re.data(), im.data(), n);
            for (int k = 0; k < n; ++k)
            {
                std::complex<double> sum, real;
                for (int i = 0; i < n; ++i)
                {
                    const auto turn = std::polar (1.0, -juce::MathConstants<double>::twoPi * (double) ((juce::int64) k * i % n) / n);
                    sum += std::complex<double> (from[(size_t) i]) * turn;
                    real += (double) x[(size_t) i] * turn;
                }
                worst = std::max (worst, std::abs (sum - std::complex<double> (a[(size_t) k])) / std::sqrt ((double) n));
                if (n >= 4 && k <= n / 2)
                    worst = std::max (worst, std::abs (real - std::complex<double> (re[(size_t) k], im[(size_t) k])) / std::sqrt ((double) n));
            }
            wave::fft (a, true);
            if (n >= 4)
                wave::binsToReal (re.data(), im.data(), again.data(), n);
            for (int i = 0; i < n; ++i)
            {
                back = std::max (back, (double) std::abs (a[(size_t) i] / (float) n - from[(size_t) i]));
                if (n >= 4)
                    back = std::max (back, (double) std::abs (again[(size_t) i] / (float) n - x[(size_t) i]));
            }
        }
        check (worst < 2.0e-5 && back < 2.0e-5, "the Fourier transforms are right, and come back to where they started (" + inDb (worst) + ", " + inDb (back) + ")");
    }

    // 필터를 겹쳐 돌리기: 한 표본씩 차례로 지난 것과 (묶음의 길이가 무엇이든)
    {
        dsp::Biquad one[3], two[3];
        for (auto* set : { one, two })
        {
            set[0].set (dsp::Biquad::Kind::highpass, 90.0f, 0.7f, 0.0f, 48000.0f);
            set[1].set (dsp::Biquad::Kind::peak, 1200.0f, 1.4f, 7.0f, 48000.0f);
            set[2].set (dsp::Biquad::Kind::highShelf, 6000.0f, 0.7f, -5.0f, 48000.0f);
        }
        auto apart = 0.0f;
        for (int n = 1; n < 70; ++n)
        {
            std::vector<float> l ((size_t) n), r ((size_t) n), wantL ((size_t) n), wantR ((size_t) n);
            for (size_t i = 0; i < (size_t) n; ++i)
            {
                l[i] = wantL[i] = bi (random);
                r[i] = wantR[i] = bi (random);
                for (auto& b : one)
                {
                    wantL[i] = b.tick (0, wantL[i]);
                    wantR[i] = b.tick (1, wantR[i]);
                }
            }
            dsp::Biquad::process ({ &two[0], &two[1], &two[2] }, l.data(), r.data(), n);
            for (size_t i = 0; i < (size_t) n; ++i)
                apart = std::max ({ apart, std::abs (l[i] - wantL[i]), std::abs (r[i] - wantR[i]) });
        }
        check (apart < 1.0e-5f, "filters run side by side give the same sound as one after another (" + inDb (apart) + ")");
    }

    // 모든 순정 악기와 이펙트: 묶음이 1 … 97 표본으로 들쭉날쭉해도 고른 묶음과 같은 크기의 소리
    {
        constexpr double rate = 48000.0;
        constexpr int length = 48000, most = 192;
        std::vector<const BuiltInPlugin*> all = ourEffects();
        for (const auto* id : { "sounds", "pulse-wave", "drums", "pulse-voice" })
            if (const auto* info = findBuiltIn (id))
                all.push_back (info);
        juce::StringArray wrong, loud;
        for (const auto* info : all)
        {
            WrappedProcessor p (info->create(), describe (*info), info);
            p.setNonRealtime (true);
            p.setPlayConfigDetails (p.getTotalNumInputChannels(), 2, rate, most);
            p.prepareToPlay (rate, most);
            const auto instrument = p.getTotalNumInputChannels() == 0;
            if (auto* s = dynamic_cast<sounds::PulseSoundsProcessor*> (&p.inner()))
                s->waitUntilLoaded (60000);
            const auto play = [&] (bool uneven)
            {
                p.reset();
                std::mt19937 sizes (7);
                juce::AudioBuffer<float> heard (2, length);
                heard.clear();
                for (int at = 0; at < length;)
                {
                    const auto n = std::min (length - at, uneven ? 1 + (int) (sizes() % 97) : most);
                    juce::AudioBuffer<float> b (std::max (2, p.getTotalNumInputChannels()), n);
                    b.clear();
                    juce::MidiBuffer midi;
                    if (instrument)
                    {
                        for (const auto& [when, note, on] : { std::tuple { 10, 48, true }, { 20, 60, true }, { 9000, 64, true }, { 15000, 60, false }, { 18001, 67, true }, { 40000, 48, false } })
                            if (when >= at && when < at + n)
                                midi.addEvent (on ? juce::MidiMessage::noteOn (1, note, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, note), when - at);
                    }
                    else
                        for (int c = 0; c < 2; ++c)
                            for (int i = 0; i < n; ++i)
                            {
                                const auto t = (at + i) % 12000;
                                b.setSample (c, i, 0.5f * std::exp (-0.0004f * (float) t) * std::sin (0.021f * (float) (at + i) * (c == 0 ? 1.0f : 1.5f)));
                            }
                    p.processBlock (b, midi);
                    for (int c = 0; c < 2; ++c)
                        heard.copyFrom (c, at, b, c, 0, n);
                    at += n;
                }
                return heard;
            };
            const auto even = play (false), uneven = play (true);
            auto broken = false;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < length; ++i)
                    broken = broken || ! std::isfinite (uneven.getSample (c, i)) || std::abs (uneven.getSample (c, i)) > 8.0f;
            const auto a = even.getRMSLevel (0, 0, length) + even.getRMSLevel (1, 0, length), b = uneven.getRMSLevel (0, 0, length) + uneven.getRMSLevel (1, 0, length);
            const auto apart = juce::Decibels::gainToDecibels (b) - juce::Decibels::gainToDecibels (a);
            loud.add (info->id + " " + juce::String (apart, 2));
            if (broken || a < 1.0e-4f || std::abs (apart) > 1.0f)
                wrong.add (info->id + (broken ? " broken" : " " + juce::String (apart, 2) + " dB"));
        }
        check (wrong.isEmpty(), "every built-in sounds the same in uneven blocks (" + (wrong.isEmpty() ? loud : wrong).joinIntoString (", ") + ")");
    }
}

} // namespace pd::test
