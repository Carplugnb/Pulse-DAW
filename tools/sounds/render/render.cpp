/* 순정 소리를 파일로 뽑는 작은 프로그램 (앱을 통째로 만들지 않고 소리만 재 보려고).

   render <patches.json> <묶음 폴더> <소리 id> <출력.wav> [손잡이=값 …] < 악보
   환경: RATE · BLOCK · LIVE=1 (실제 재생처럼) · TRIM (dB, 끝의 천장에 닿지 않게 낮춰서 잴 때)
   악보: 한 줄에 하나씩 "초 on 음 세기(1-127)" · "초 off 음" · "초 cc 번호 값" · "초 bend -1…1" · "초 art 번호" · "초 end" */
#include "../../../src/plugins/sounds/Rack.h"
#include <iostream>

using namespace pd::sounds;

int main (int argc, char** argv)
{
    if (argc < 5)
        return 2;
    const auto bank = PatchBank::parse (juce::File (juce::String::fromUTF8 (argv[1])).loadFileAsString());
    for (const auto& p : bank.problems())
        std::cerr << "! " << p << std::endl;
    const auto* patch = bank.find (juce::String::fromUTF8 (argv[3]));
    if (patch == nullptr)
    {
        std::cerr << "no such sound " << argv[3] << std::endl;
        return 1;
    }
    auto trimmed = *patch;
    trimmed.values.fx.gain += juce::SystemStats::getEnvironmentVariable ("TRIM", "0").getFloatValue();
    patch = &trimmed;
    std::shared_ptr<SoundPack> pack;
    if (patch->pack.isNotEmpty())
    {
        juce::String error;
        pack = SoundPack::open (juce::File (juce::String::fromUTF8 (argv[2])).getChildFile (patch->pack + ".psnd"), error);
        if (pack == nullptr || ! pack->waitUntilReady (60000))
        {
            std::cerr << "pack: " << error << std::endl;
            return 1;
        }
    }
    const auto rate = juce::SystemStats::getEnvironmentVariable ("RATE", "48000").getDoubleValue();
    const auto block = juce::SystemStats::getEnvironmentVariable ("BLOCK", "256").getIntValue();
    const auto live = juce::SystemStats::getEnvironmentVariable ("LIVE", "0").getIntValue() != 0;
    auto rack = std::make_unique<Rack>();
    rack->prepare (rate, block);
    rack->load (patch, pack);
    rack->setOffline (! live);
    for (int i = 5; i < argc; ++i)
    {
        const auto s = juce::String::fromUTF8 (argv[i]);
        for (size_t m = 0; m < patch->macros.size(); ++m)
            if (patch->macros[m].name == s.upToFirstOccurrenceOf ("=", false, false))
                rack->setMacro ((int) m, s.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
    }

    struct Event { double at; std::string kind; double a = 0, b = 0; };
    std::vector<Event> events;
    std::string line;
    while (std::getline (std::cin, line))
    {
        std::istringstream in (line);
        Event e;
        if (in >> e.at >> e.kind)
        {
            in >> e.a >> e.b;
            events.push_back (e);
        }
    }
    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.at < b.at; });
    const auto length = events.empty() ? 1.0 : events.back().at;
    const auto total = (int) (length * rate);
    juce::AudioBuffer<float> out (2, total);
    out.clear();
    size_t next = 0;
    double slowest = 0.0, spent = 0.0;
    int most = 0;
    for (int at = 0; at < total;)
    {
        while (next < events.size() && (int) (events[next].at * rate) <= at)
        {
            const auto& e = events[next++];
            if (e.kind == "on") rack->noteOn ((int) e.a, (float) e.b / 127.0f);
            else if (e.kind == "off") rack->noteOff ((int) e.a);
            else if (e.kind == "cc" && (int) e.a == 64) rack->sustain (e.b >= 64);
            else if (e.kind == "cc" && (int) e.a == 1) rack->mod ((float) e.b / 127.0f);
            else if (e.kind == "cc" && (int) e.a == 11) rack->expression ((float) e.b / 127.0f);
            else if (e.kind == "bend") rack->bend ((float) e.a);
            else if (e.kind == "art") rack->setArticulation ((int) e.a);
        }
        auto n = juce::jmin (block, total - at);
        if (next < events.size())
            n = juce::jmin (n, juce::jmax (1, (int) (events[next].at * rate) - at));
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        rack->render (out.getWritePointer (0) + at, out.getWritePointer (1) + at, n, 120.0f);
        const auto t = juce::Time::getMillisecondCounterHiRes() - t0;
        spent += t;
        slowest = juce::jmax (slowest, t / (1000.0 * n / rate));
        most = juce::jmax (most, rack->sounding());
        at += n;
        if (live) // 실제 재생처럼 시간을 맞춘다 (뒤 스레드가 제때 푸는지)
            juce::Thread::sleep (juce::jmax (0, (int) (1000.0 * n / rate - t)));
    }
    juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[4])));
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (32));
    if (writer == nullptr)
        return 1;
    writer->writeFromAudioSampleBuffer (out, 0, total);
    std::cout << patch->id << "\tpeak " << juce::Decibels::gainToDecibels (out.getMagnitude (0, total), -120.0f)
              << "\tcpu " << 100.0 * spent / (1000.0 * total / rate) << "%\tworst " << 100.0 * slowest << "%\tvoices " << most
              << "\tdropouts " << rack->dropouts() << "\tMB " << (pack != nullptr ? (double) pack->memoryUsed() / 1048576.0 : 0.0) << std::endl;
    return 0;
}
