// Pulse Orchestra 를 되풀이해 내보낸다: 바쁜 기계에서 음이 드물게 빠지는지 (PD_SELFTEST_ONLY=orchestra, PD_REPEAT=번)
#include "OrchestraTest.h"
#include "TestUtils.h"
#include "../engine/Articulations.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/orchestra/OrchestraProcessor.h"

namespace pd
{

void selfTestOrchestraRepeat (test::Checker& check)
{
    namespace orc = orchestra;
    const auto folder = test::freshFolder ("orchestra-repeat"), lib = test::freshFolder ("orchestra-repeat-lib");
    test::writeSineWav (lib.getChildFile ("tone.wav"), 1.5, 262.0);
    for (const auto& [name, volume] : { std::pair<const char*, int> { "TestStrSus.sfz", -24 }, { "TestStrPizz.sfz", 0 } })
        lib.getChildFile (name).replaceWithText ("<region> sample=tone.wav lokey=0 hikey=127 pitch_keycenter=60 ampeg_release=0.02 volume=" + juce::String (volume) + "\n");
    const auto scanned = orc::Library::scanFolder (lib, "user");
    {
        Session session (folder, false);
        session.newProject (Session::ProjectTemplate::empty);
        session.setBpm (120.0);
        auto* t = session.addBuiltInTrack ("orchestra");
        auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
        auto* wrapped = inst != nullptr ? dynamic_cast<WrappedProcessor*> (dynamic_cast<te::ExternalPlugin*> (inst)->getAudioPluginInstance()) : nullptr;
        auto* orch = wrapped != nullptr ? dynamic_cast<orc::OrchestraProcessor*> (&wrapped->inner()) : nullptr;
        if (! check (orch != nullptr && scanned.size() == 1 && scanned[0].articulations.size() == 2, "Pulse Orchestra goes on a track"))
            return;
        auto* clip = session.createClip (*t, 0.0, 4.0);
        auto& seq = clip->getSequence();
        const auto add = [&seq] (double beat, int art)
        {
            auto* n = seq.addNote (60, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            articulations::set (*n, art, nullptr);
        };
        add (0.0, 1);
        add (2.0, 2);
        test::pumpMessages (60);
        session.setLoopRange (0.0, 4.0);

        const auto times = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("PD_REPEAT", "10").getIntValue());
        const auto reload = juce::SystemStats::getEnvironmentVariable ("PD_RELOAD", "1") == "1";
        juce::StringArray lost;
        for (int i = 0; i < times; ++i)
        {
            if (reload || i == 0)
            {
                orch->loadInstrumentDirect (scanned[0]);
                orch->waitUntilLoaded (20000);
            }
            double sr = 44100.0;
            const auto a = test::renderToBuffer (session, sr, true);
            // 한 박(0.5초) 동안 울리고 한 박 쉰다. 0.02초 칸마다 소리가 있는지: 음이 통째로 빠지거나 중간에서 끊기지 않아야 한다
            const auto cell = (int) (sr * 0.02);
            juce::String shape;
            int sounding[2] {};
            for (int k = 0; k < 100 && (k + 1) * cell <= a.getNumSamples(); ++k)
            {
                const auto on = test::rms (a, k * cell, cell) > 0.0005f;
                shape << (on ? "#" : ".");
                sounding[k / 50] += on ? 1 : 0;
            }
            if (sounding[0] < 24 || sounding[1] < 24)
                lost.add (juce::String (i) + ": " + shape);
        }
        check (lost.isEmpty(), "every note is there in " + juce::String (times) + " exports " + lost.joinIntoString (" | "));
    }
    folder.deleteRecursively();
    lib.deleteRecursively();
}

//==============================================================================
namespace
{
    /** 그 높이의 소리가 얼마나 있는지 (Goertzel) */
    float levelAt (const std::vector<float>& x, double hz, double rate)
    {
        const auto w = juce::MathConstants<double>::twoPi * hz / rate, c = 2.0 * std::cos (w);
        double a = 0.0, b = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const auto window = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / (double) x.size());
            const auto t = window * x[i] + c * a - b;
            b = a;
            a = t;
        }
        return (float) (4.0 * std::sqrt (juce::jmax (0.0, a * a + b * b - c * a * b)) / (double) x.size());
    }
} // namespace

FirstChord::FirstChord (int notes, double seconds) : notes_ (notes), folder_ (test::freshFolder ("orchestra-chord"))
{
    // 음마다 긴 FLAC 하나씩. 풀기가 쉬워지지 않게 잡음을 조금 섞는다
    juce::String sfz;
    juce::Random random (7);
    juce::FlacAudioFormat flac;
    const auto n = (int) (44100.0 * seconds);
    juce::AudioBuffer<float> b (2, n);
    for (int key = lowest; key < lowest + notes; ++key)
    {
        const auto step = juce::MathConstants<double>::twoPi * juce::MidiMessage::getMidiNoteInHertz (key) / 44100.0;
        for (int k = 0; k < n; ++k)
        {
            const auto x = 0.2f * (float) std::sin (step * k);
            b.setSample (0, k, x + 0.01f * (random.nextFloat() - 0.5f));
            b.setSample (1, k, x + 0.01f * (random.nextFloat() - 0.5f));
        }
        const auto name = "n" + juce::String (key) + ".flac";
        if (std::unique_ptr<juce::OutputStream> out = folder_.getChildFile (name).createOutputStream())
            if (std::unique_ptr<juce::AudioFormatWriter> w { flac.createWriterFor (out.get(), 44100.0, 2, 16, {}, 0) })
            {
                out.release(); // 이제 쓰는 쪽 것
                w->writeFromAudioSampleBuffer (b, 0, n);
            }
        sfz << "<region> sample=" << name << " key=" << key << " pitch_keycenter=" << key << " ampeg_release=0.05\n";
    }
    folder_.getChildFile ("ChordSus.sfz").replaceWithText (sfz);
}

FirstChord::~FirstChord() { folder_.deleteRecursively(); }

int FirstChord::play (juce::String& levels) const
{
    constexpr double rate = 48000.0;
    constexpr int block = 480;
    const auto found = orchestra::Library::scanFolder (folder_, "user");
    if (found.size() != 1)
        return notes_;

    orchestra::OrchestraProcessor orch;
    orch.setRateAndBufferSizeDetails (rate, block);
    orch.prepareToPlay (rate, block);
    orch.loadInstrumentDirect (found[0]);
    orch.waitUntilLoaded (30000);

    // 실시간처럼 10 ms 마다 한 블록. 0.1초에 화음을 누르고, 1초 뒤부터 다시 1초를 듣는다
    std::vector<float> heard;
    juce::AudioBuffer<float> audio (2, block);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < 210; ++i)
    {
        while (juce::Time::getMillisecondCounterHiRes() < start + i * 10.0)
            juce::Thread::sleep (1);
        juce::MidiBuffer midi;
        if (i == 10)
            for (int k = 0; k < notes_; ++k)
                midi.addEvent (juce::MidiMessage::noteOn (1, lowest + k, (juce::uint8) 100), 0);
        orch.processBlock (audio, midi);
        if (i >= 110)
            heard.insert (heard.end(), audio.getReadPointer (0), audio.getReadPointer (0) + block);
    }

    int stopped = 0;
    levels.clear();
    for (int k = 0; k < notes_; ++k)
    {
        const auto level = levelAt (heard, juce::MidiMessage::getMidiNoteInHertz (lowest + k), rate);
        levels << juce::String (level, 3) << " ";
        stopped += level < 0.02f ? 1 : 0;
    }
    return stopped;
}

void selfTestOrchestraChord (test::Checker& check)
{
    const auto setting = [] (const char* name, const char* usual) { return juce::SystemStats::getEnvironmentVariable (name, usual).getIntValue(); };
    const auto notes = juce::jlimit (1, 60, setting ("PD_CHORD", "36"));
    const FirstChord chord (notes, juce::jmax (3, setting ("PD_SECONDS", "15")));
    for (int i = 0, n = juce::jmax (1, setting ("PD_LOADS", "1")); i < n; ++i)
    {
        juce::String levels;
        const auto stopped = chord.play (levels);
        check (stopped == 0, "a first chord of " + juce::String (notes) + " long notes keeps sounding"
                                 + (stopped == 0 ? juce::String() : " (" + juce::String (stopped) + " stopped: " + levels + ")"));
    }
}

} // namespace pd
