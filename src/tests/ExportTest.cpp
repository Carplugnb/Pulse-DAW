#include "ExportTest.h"
#include "TestUtils.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"

namespace pd
{

namespace
{
    constexpr double bpm = 120.0, slot = 8.0; // 악기 하나에 여덟 박(4초): 0박과 4박에 한 박짜리 음, 나머지는 꼬리

    /** 칸(0.1초)마다의 크기, dB */
    std::vector<float> shapeOf (const juce::AudioBuffer<float>& a, double rate, double from, double seconds)
    {
        std::vector<float> out;
        const auto cell = (int) (rate * 0.1);
        for (int i = 0; i < juce::roundToInt (seconds * 10.0); ++i)
        {
            const auto at = (int) (rate * from) + i * cell;
            out.push_back (at + cell <= a.getNumSamples() ? juce::Decibels::gainToDecibels (test::rms (a, at, cell), -100.0f) : -100.0f);
        }
        return out;
    }

    /** 한쪽에서는 들리는데 다른 쪽에서는 아닌 칸 */
    int differentCells (const std::vector<float>& a, const std::vector<float>& b)
    {
        int n = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const auto loud = juce::jmax (a[i], b[i]), quiet = juce::jmin (a[i], b[i]);
            n += loud > -45.0f && quiet < loud - 9.0f ? 1 : 0;
        }
        return n;
    }

    juce::String show (const std::vector<float>& s)
    {
        juce::String t;
        for (const auto v : s)
            t << (v > -20.0f ? "#" : v > -35.0f ? "+" : v > -50.0f ? "-" : ".");
        return t;
    }
} // namespace

void selfTestColdExport (test::Checker& check)
{
    const auto folder = test::freshFolder ("cold-export");
    juce::StringArray names;
    juce::File file;
    {
        Session session (folder, false);
        session.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session.tracks())
            session.deleteTrack (*t);
        session.setBpm (bpm);
        for (const auto& b : builtInPlugins())
        {
            if (! b.isInstrument || b.id == "orchestra") // 오케스트라는 라이브러리가 있어야 한다 (OrchestraTest)
                continue;
            auto* t = session.addBuiltInTrack (b.id, b.name);
            if (t == nullptr)
                continue;
            auto* clip = session.createClip (*t, slot * names.size(), slot);
            for (const auto beat : { 0.0, 4.0 })
                clip->getSequence().addNote (b.id == "drums" ? 38 : 60, te::BeatPosition::fromBeats (beat), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            names.add (b.name);
        }
        test::pumpMessages (200);
        file = session.currentFile();
        check (names.size() >= 4 && session.save(), "a song with every built-in instrument is saved (" + names.joinIntoString (", ") + ")");
    }

    const auto times = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("PD_REPEAT", "2").getIntValue());
    juce::StringArray wrong;
    for (int round = 0; round < times; ++round)
    {
        Session session (folder, false);
        if (! session.open (file))
        {
            wrong.add ("not opened");
            break;
        }
        session.setLoopRange (0.0, slot * names.size());
        double rate = 44100.0;
        const auto cold = test::renderToBuffer (session, rate, true); // 열자마자
        test::pumpMessages (1500);
        const auto warm = test::renderToBuffer (session, rate, true);
        const auto length = slot * 60.0 / bpm;
        for (int i = 0; i < names.size(); ++i)
        {
            const auto a = shapeOf (cold, rate, i * length, length), b = shapeOf (warm, rate, i * length, length);
            const auto heard = std::any_of (b.begin(), b.begin() + 5, [] (float v) { return v > -45.0f; }) && std::any_of (b.begin() + 20, b.begin() + 25, [] (float v) { return v > -45.0f; });
            if (! heard || differentCells (a, b) > 1)
                wrong.add (names[i] + (heard ? "" : " (silent)") + "\n    cold " + show (a) + "\n    warm " + show (b));
        }
    }
    check (wrong.isEmpty(), "a song exported right after it is opened sounds as it does later, " + juce::String (names.size()) + " instruments"
                                + (wrong.isEmpty() ? juce::String() : "\n  " + wrong.joinIntoString ("\n  ")));
    folder.deleteRecursively();
}

} // namespace pd
