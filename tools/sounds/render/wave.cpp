/* Pulse Wave 프리셋을 파일로 뽑고 재는 작은 프로그램.

   wave list                          프리셋 이름들
   wave <번호|이름> <출력.wav> [손잡이=값 …] < 악보    (악보는 render.cpp 와 같다)
   환경: RATE · BLOCK · BPM */
#include "../../../src/plugins/wave/PulseWave.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

using namespace pd::wave;

struct Clock : juce::AudioPlayHead
{
    double bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); return p; }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto& all = factoryPresets();
    if (argc > 1 && juce::String (argv[1]) == "list")
    {
        for (size_t i = 0; i < all.size(); ++i)
            std::cout << i << "\t" << all[i].category << "\t" << all[i].name << std::endl;
        return 0;
    }
    if (argc < 3)
        return 2;
    PulseWaveProcessor synth;
    const auto wanted = juce::String::fromUTF8 (argv[1]);
    auto index = wanted.containsOnly ("0123456789") ? wanted.getIntValue() : -1;
    for (int i = 0; i < (int) all.size() && index < 0; ++i)
        if (all[(size_t) i].name == wanted)
            index = i;
    if (index < 0 && wanted != "init")
    {
        std::cerr << "no such preset " << wanted << std::endl;
        return 1;
    }
    if (index >= 0)
        synth.setCurrentProgram (index);
    for (int i = 3; i < argc; ++i)
    {
        const auto s = juce::String::fromUTF8 (argv[i]);
        const auto id = s.upToFirstOccurrenceOf ("=", false, false), value = s.fromFirstOccurrenceOf ("=", false, false);
        if (id == "a" || id == "b")
            synth.setTable (id == "b" ? 1 : 0, value);
        else if (id.containsChar ('>'))
            synth.setLink ([&] { for (int k = 0; k < numSources; ++k) if (id.upToFirstOccurrenceOf (">", false, false) == sourceId (k)) return k; return 0; }(),
                           synth.indexOf (id.fromFirstOccurrenceOf (">", false, false)), value.getFloatValue());
        else if (synth.indexOf (id) >= 0)
            synth.set (id, value.getFloatValue());
        else
            std::cerr << "? " << id << std::endl;
    }
    const auto rate = juce::SystemStats::getEnvironmentVariable ("RATE", "48000").getDoubleValue();
    const auto block = juce::SystemStats::getEnvironmentVariable ("BLOCK", "256").getIntValue();
    Clock clock;
    clock.bpm = juce::SystemStats::getEnvironmentVariable ("BPM", "120").getDoubleValue();
    synth.setPlayHead (&clock);
    synth.setPlayConfigDetails (0, 2, rate, block);
    synth.prepareToPlay (rate, block);

    struct Event { double at; juce::MidiMessage m; };
    std::vector<Event> events;
    std::string line;
    double length = 1.0;
    while (std::getline (std::cin, line))
    {
        std::istringstream in (line);
        double at = 0, a = 0, b = 0;
        std::string kind;
        if (! (in >> at >> kind))
            continue;
        in >> a >> b;
        length = std::max (length, at);
        if (kind == "on") events.push_back ({ at, juce::MidiMessage::noteOn (1, (int) a, (juce::uint8) b) });
        else if (kind == "off") events.push_back ({ at, juce::MidiMessage::noteOff (1, (int) a) });
        else if (kind == "cc") events.push_back ({ at, juce::MidiMessage::controllerEvent (1, (int) a, (int) b) });
        else if (kind == "bend") events.push_back ({ at, juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + (int) (a * 8191))) });
    }
    std::stable_sort (events.begin(), events.end(), [] (const Event& x, const Event& y) { return x.at < y.at; });
    const auto total = (int) (length * rate);
    juce::AudioBuffer<float> out (2, total);
    out.clear();
    double spent = 0.0, slowest = 0.0;
    int most = 0;
    size_t next = 0;
    for (int at = 0; at < total; at += block)
    {
        const auto n = juce::jmin (block, total - at);
        juce::MidiBuffer midi;
        while (next < events.size() && (int) (events[next].at * rate) < at + n)
        {
            midi.addEvent (events[next].m, juce::jmax (0, (int) (events[next].at * rate) - at));
            ++next;
        }
        juce::AudioBuffer<float> part (out.getArrayOfWritePointers(), 2, at, n);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        synth.processBlock (part, midi);
        const auto t = juce::Time::getMillisecondCounterHiRes() - t0;
        spent += t;
        slowest = juce::jmax (slowest, t / (1000.0 * n / rate));
        most = juce::jmax (most, synth.shown().voices.load());
    }
    juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[2])));
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (32));
    if (writer == nullptr)
        return 1;
    writer->writeFromAudioSampleBuffer (out, 0, total);
    std::cout << synth.getProgramName (juce::jmax (0, index)) << "\tpeak " << juce::Decibels::gainToDecibels (out.getMagnitude (0, total), -120.0f)
              << "\tcpu " << 100.0 * spent / (1000.0 * total / rate) << "%\tworst " << 100.0 * slowest << "%\tvoices " << most << std::endl;
    return 0;
}
