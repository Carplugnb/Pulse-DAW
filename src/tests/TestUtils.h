#pragma once

#include "../bridge/Bridge.h"

#include "../engine/Session.h"
#include <array>
#include <iostream>
#include <numeric>

namespace pd::test
{

/** 실패 개수를 세면서 한 줄씩 결과를 찍는다. */
struct Checker
{
    int failures = 0, passes = 0;

    bool operator() (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "[ok]   " : "[FAIL] ") << what << std::endl;
        (ok ? passes : failures)++;
        return ok;
    }

    void note (const juce::String& text) { std::cout << "       " << text << std::endl; }

    int finish (const char* name)
    {
        std::cout << name << (failures == 0 ? " PASSED" : " FAILED") << " (" << passes << " ok, " << failures << " failed)" << std::endl;
        return failures == 0 ? 0 : 1;
    }
};

/** 메시지를 이만큼 처리하며 기다린다. 안드로이드에는 그런 길이 없어서 그냥 기다린다 (거기서는 이 시험들을 돌리지 않는다). */
inline void pumpMessages (int ms)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
   #else
    juce::Thread::sleep (ms);
   #endif
}

/** 창에 손가락 하나를 대거나(끌거나) 뗀다. 단추가 눌려 있다고 JUCE 에도 적어 둔다: 그러지 않으면 창 안의 창이 바뀔 때 X 가 보내는
    포인터 소식(Enter · Leave)에 끌던 것이 한 번 끊겨서, 느린 기계에서 가끔 한 걸음이 빠졌다. */
inline void finger (juce::ComponentPeer& peer, juce::Point<float> at, bool down)
{
    juce::ModifierKeys::currentModifiers = down ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier) : juce::ModifierKeys();
    peer.handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at, juce::ModifierKeys::currentModifiers, 1.0f,
                           juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, 0);
}

/** 테스트마다 비어 있는 임시 프로젝트 폴더. */
inline juce::File freshFolder (const juce::String& name)
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pocketdaw-" + name);
    f.deleteRecursively();
    f.createDirectory();
    return f;
}

/** 렌더링 결과를 읽어 온다. 실패하면 빈 버퍼. */
/** 브리지 검사용 VST3 신스 (POCKETDAW_TEST_VST3 또는 빌드 폴더). */
/** 시험용 사인파 WAV (seconds초, 스테레오 44.1kHz). */
inline bool writeSineWav (const juce::File& f, double seconds, double hz = 440.0)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    auto file = std::make_unique<juce::FileOutputStream> (f);
    if (! file->openedOk())
        return false;
    std::unique_ptr<juce::OutputStream> stream = std::move (file);
    auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (16));
    if (w == nullptr)
        return false;
    juce::AudioBuffer<float> b (2, (int) (44100.0 * seconds));
    for (int i = 0; i < b.getNumSamples(); ++i)
        b.setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / 44100.0)), b.setSample (1, i, b.getSample (0, i));
    return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

/** 브리지 VST2 검사용 신스 (.so). */
inline juce::File bridgeTestVst2()
{
    return bridge::executableFolder().getChildFile ("../../tests/vst2/out/PDTestVst2.so");
}

/** 설치 프로그램 시험 파일 (NSIS·MSI·zip SFX, tools/make_installer_fixtures.sh) */
inline juce::File installerFixtures()
{
    return bridge::executableFolder().getChildFile ("../../tests/installers");
}

inline juce::File bridgeTestPlugin()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("POCKETDAW_TEST_VST3", {});
    if (env.isNotEmpty())
        return juce::File (env);

    return bridge::executableFolder().getChildFile ("../../tests/plugin/PDTestSynth_artefacts/Release/VST3/PDTestSynth.vst3");
}

inline juce::AudioBuffer<float> renderToBuffer (Session& session, double& sampleRate, bool loopOnly = false)
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pocketdaw-render.wav");
    juce::AudioBuffer<float> buffer;

    if (! session.exportWav (file, loopOnly))
        return buffer;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (file) })
    {
        sampleRate = reader->sampleRate;
        buffer.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
    }

    file.deleteFile();
    return buffer;
}

inline float rms (const juce::AudioBuffer<float>& b, int start = 0, int num = -1)
{
    if (num < 0)
        num = b.getNumSamples() - start;
    if (num <= 0 || b.getNumChannels() == 0)
        return 0.0f;

    return b.getRMSLevel (0, start, num);
}

/** 두 소리의 음색이 얼마나 다른지 (dB): 대역 여섯의 몫을 견줘 가장 크게 다른 것. 크기만 다르면 0 이다.
    크기(rms)를 견주면, 처음 위상이 제멋대로인 신스에서는 다른 소리가 우연히 같은 크기일 때가 있다. */
inline float colourDifference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, double rate)
{
    const auto shares = [rate] (const juce::AudioBuffer<float>& sound)
    {
        constexpr double splits[] = { 150.0, 400.0, 1000.0, 2500.0, 6000.0 };
        std::array<double, std::size (splits)> low {};
        std::array<double, std::size (splits) + 1> energy {};
        for (int i = 0; i < sound.getNumSamples(); ++i)
        {
            auto rest = (double) sound.getSample (0, i);
            for (size_t k = 0; k < low.size(); ++k)
            {
                low[k] += (1.0 - std::exp (-juce::MathConstants<double>::twoPi * splits[k] / rate)) * (rest - low[k]);
                energy[k] += low[k] * low[k];
                rest -= low[k];
            }
            energy.back() += rest * rest;
        }
        const auto all = std::accumulate (energy.begin(), energy.end(), 1.0e-12);
        for (auto& e : energy)
            e = 10.0 * std::log10 (e / all + 1.0e-6);
        return energy;
    };
    const auto x = shares (a), y = shares (b);
    auto most = 0.0;
    for (size_t k = 0; k < x.size(); ++k)
        most = juce::jmax (most, std::abs (x[k] - y[k]));
    return (float) most;
}

} // namespace pd::test
