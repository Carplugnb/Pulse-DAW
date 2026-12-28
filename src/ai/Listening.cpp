// 듣고 재기: listen · master. 렌더와 셈은 뒤에서 하고, 그동안 곡을 만지지 못하게 덮는다.
#include "Ear.h"
#include "Hands.h"

namespace pd::ai
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

namespace
{
    juce::String lu (float v) { return v < -69.0f ? juce::String ("silent") : juce::String (v, 1) + " LUFS"; }
    juce::String hz (double v) { return v < 1000.0 ? juce::String (juce::roundToInt (v / 5.0) * 5) + " Hz" : text::number (v / 1000.0, 1) + " kHz"; }

    /** 뒤에서 재어 온 것 */
    struct Report
    {
        double rate = 44100.0;
        ear::Heard mix;
        std::array<float, 9> tone {};
        juce::Image picture;
        std::vector<std::pair<juce::File, ear::Heard>> stems;
        juce::String error;
    };

    struct Source { int number; juce::String id, name; bool effect; }; // 스템 파일 앞의 번호 → 트랙 (effect: 리버브 · 딜레이 버스)

    /** 부른 쪽은 4분까지 기다린다 (중계 서버는 230초). 그보다 오래 걸릴 일은 시작하지 않거나 하다가 멈춘다 */
    struct Clock
    {
        double started = juce::Time::getMillisecondCounterHiRes();
        bool rendering = true, tooLate = false;
        double seconds() const { return (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0; }
    };
    constexpr double mostSeconds = 190.0;
}

void Tools::Impl::listen (const Args& a, Done done)
{
    const auto end = songEnd();
    if (end < 0.5)
        throw Problem { "The song is empty, so there is nothing to listen to." };
    const auto from = position (a, "from", 0.0), to = juce::jmin (position (a, "to", end), end);
    if (to < from + 0.5)
        throw Problem { "\"to\" must come after \"from\", and both inside the song (it ends at " + at (end) + ")." };
    const auto seconds = session.beatsToSeconds (to) - session.beatsToSeconds (from);
    if (seconds > 720.0)
        throw Problem { "That is " + juce::String (juce::roundToInt (seconds / 60.0)) + " minutes. Listen to at most 12 minutes at a time." };

    const auto byTrack = a.flag ("by_track"), wantsPicture = a.flag ("picture", true);
    auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pulse-listen", {});
    folder.createDirectory();

    // 트랙마다의 파일은 앞에 번호가 붙는다 (Export.cpp 의 planStems 와 같은 차례)
    std::vector<Source> sources;
    int number = 0;
    for (auto* t : session.tracks())
        sources.push_back ({ ++number, id (*t), t->getName(), false });
    for (const auto& [bus, t] : session.busTracks())
        sources.push_back ({ ++number, id (*t), session.busName (bus), true });

    Session::ExportOptions o;
    o.bitDepth = 32;
    o.sampleRate = 44100.0;
    o.fromBeat = from;
    o.toBeat = to;
    o.tailSeconds = to > end - 1.0e-3 ? 1.0 : 0.0;

    if (tools.screen.busy)
        tools.screen.busy (true);
    const auto finish = [this, folder, done = std::move (done)] (Answer answer)
    {
        folder.deleteRecursively();
        if (tools.screen.busy)
            tools.screen.busy (false);
        done (std::move (answer));
    };
    const auto fail = [finish] (const juce::String& why)
    {
        Answer answer;
        answer.failed = true;
        answer.text = why;
        finish (std::move (answer));
    };

    const auto clock = std::make_shared<Clock>();
    const auto measure = [this, folder, finish, fail, sources, from, to, wantsPicture, clock, still = alive] (bool tracksToo, juce::String about)
    {
        clock->rendering = false;
        juce::Thread::launch ([this, folder, finish, fail, sources, from, to, byTrack = tracksToo, about, wantsPicture, still]
        {
            auto report = std::make_shared<Report>();
            juce::AudioBuffer<float> audio;
            if (readRendered (folder.getChildFile ("mix.wav"), audio, report->rate))
            {
                report->mix = ear::measure (audio, report->rate);
                report->tone = Session::toneAgainstPop (audio, report->rate);
                if (byTrack)
                    for (const auto& f : folder.getChildFile ("tracks").findChildFiles (juce::File::findFiles, false, "*.wav"))
                    {
                        juce::AudioBuffer<float> one;
                        double rate = 44100.0;
                        if (readRendered (f, one, rate))
                            report->stems.push_back ({ f, ear::measure (one, rate) });
                    }
                std::sort (report->stems.begin(), report->stems.end(), [] (const auto& x, const auto& y) { return x.first.getFileName().getIntValue() < y.first.getFileName().getIntValue(); });
                if (wantsPicture)
                    report->picture = ear::paint (audio, report->rate, (int) report->stems.size());
            }
            else
                report->error = "Pulse couldn't render that part.";

            juce::MessageManager::callAsync ([this, finish, fail, report, sources, from, to, about, still]
            {
                if (! *still)
                    return;
                if (report->error.isNotEmpty())
                    return fail (report->error);

                const auto& mix = report->mix;
                Answer out;
                juce::String s;
                const auto start = session.beatsToSeconds (from);
                s << "Measured " << range (from, to) << " (" << text::number (mix.seconds, 1) << " s).\n";
                if (mix.quiet())
                {
                    out.text = s + "It is silent. Check that the tracks have notes there, that nothing is muted, and that the faders are up.";
                    return finish (std::move (out));
                }
                s << "Loudness: " << lu (mix.lufs) << " overall, loudest three seconds " << lu (mix.loudest) << ", range " << juce::String (mix.range, 1) << " LU. True peak " << juce::String (mix.truePeakDb, 1) << " dB"
                  << (mix.clipped > 3 ? ", CLIPPING on " + juce::String (mix.clipped) + " samples" : juce::String (", no clipping")) << ".\n";

                // 구간마다의 크기
                std::vector<ear::Mark> marks;
                std::vector<std::pair<double, juce::String>> sections;
                for (const auto& m : session.markers())
                    if (m.beat < to - 0.01)
                        sections.push_back ({ juce::jmax (from, m.beat), m.name });
                while (sections.size() > 1 && sections[1].first <= from + 0.01)
                    sections.erase (sections.begin());
                if (sections.size() > 1)
                {
                    juce::StringArray parts;
                    for (size_t i = 0; i < sections.size(); ++i)
                    {
                        const auto a0 = session.beatsToSeconds (sections[i].first) - start, a1 = (i + 1 < sections.size() ? session.beatsToSeconds (sections[i + 1].first) : session.beatsToSeconds (to)) - start;
                        double energy = 0.0;
                        int n = 0;
                        for (size_t k = 0; k < mix.momentary.size(); ++k)
                            if (const auto t = (double) k * 0.1; t >= a0 + 0.3 && t < a1 && mix.momentary[k] > -70.0f)
                            {
                                energy += std::pow (10.0, mix.momentary[k] / 10.0);
                                ++n;
                            }
                        if (n > 0)
                            parts.add (sections[i].second + " " + juce::String (10.0 * std::log10 (energy / n), 1));
                    }
                    s << "By section (LUFS): " << parts.joinIntoString (", ") << ".\n";
                }

                static const char* const octaves[] = { "63 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz", "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
                juce::StringArray tone;
                for (size_t b = 0; b < report->tone.size(); ++b)
                    tone.add (juce::String (octaves[b]) + " " + (std::isnan (report->tone[b]) ? juce::String ("nothing") : (report->tone[b] > 0 ? "+" : "") + juce::String (report->tone[b], 1)));
                s << "Balance against an average pop mix (dB more or less than usual, a rough guide): " << tone.joinIntoString (", ") << ".\n";
                s << "Stereo: " << (mix.side < 0.01f ? juce::String ("practically mono") : juce::String (juce::roundToInt (mix.side * 100.0f)) + "% of the sound is at the sides, left and right match " + juce::String (mix.correlation, 2)
                                       + " (below 0 loses sound in mono)") << (mix.side >= 0.01f && mix.lowCorrelation < 0.6f ? "; the bass below 150 Hz is wide, which gets weak in mono" : "") << ".\n";
                if (! mix.silences.empty())
                {
                    juce::StringArray holes;
                    for (const auto& [x, y] : mix.silences)
                        if (holes.size() < 8)
                            holes.add (range (session.secondsToBeats (start + x), session.secondsToBeats (start + y)));
                    s << "Silent: " << holes.joinIntoString (", ") << ".\n";
                }

                std::vector<ear::Lane> lanes;
                if (! report->stems.empty())
                {
                    s << "Each track on its own, after its fader and effects (loudness, true peak, where most of it lies):";
                    std::vector<std::pair<juce::String, const ear::Heard*>> heard; // 서로 가리는지 볼 것: 울림은 제 소리와 겹치기 마련이라 뺀다
                    for (const auto& [file, h] : report->stems)
                    {
                        const auto n = file.getFileName().getIntValue();
                        const auto src = std::find_if (sources.begin(), sources.end(), [n] (const Source& x) { return x.number == n; });
                        if (src == sources.end())
                            continue;
                        const auto name = src->id + " \"" + src->name + "\"";
                        lanes.push_back ({ brief (src->name, 7), h.momentary });
                        s << "\n- " << name << ": " << lu (h.lufs);
                        if (h.quiet())
                            continue;
                        const auto [low, high] = ear::span (h);
                        s << ", " << juce::String (h.truePeakDb, 1) << " dB, " << hz (low) << " to " << hz (high);
                        if (! src->effect)
                            heard.push_back ({ name, &h });
                    }
                    struct Pair { double amount; juce::String text; };
                    std::vector<Pair> crowded;
                    for (size_t i = 0; i < heard.size(); ++i)
                        for (size_t j = i + 1; j < heard.size(); ++j)
                            if (const auto c = ear::crowding (*heard[i].second, *heard[j].second, mix); c.amount > 0.16)
                                crowded.push_back ({ c.amount, heard[i].first + " and " + heard[j].first + " (" + hz (c.low) + " to " + hz (c.high) + ")" });
                    std::sort (crowded.begin(), crowded.end(), [] (const Pair& x, const Pair& y) { return x.amount > y.amount; });
                    if (! crowded.empty())
                    {
                        s << "\nSimilar level in the same range, so they may hide each other when they play together: ";
                        for (size_t i = 0; i < juce::jmin ((size_t) 5, crowded.size()); ++i)
                            s << (i > 0 ? "; " : "") << crowded[i].text;
                        s << ".";
                    }
                    s << "\n";
                }

                if (report->picture.isValid())
                {
                    // 마디 선: 너무 촘촘하지 않게 1 · 2 · 4 · 8 마디마다
                    const auto bars = map();
                    const auto first = bars.barAt (from + 1.0e-4), last = bars.barAt (to - 1.0e-4);
                    auto every = 1;
                    while ((last - first + 1) / every > 32)
                        every *= 2;
                    for (int bar = first; bar <= last; ++bar)
                        if ((bar - first) % every == 0 && bars.barStart (bar) >= from - 1.0e-4)
                            marks.push_back ({ session.beatsToSeconds (bars.barStart (bar)) - start, juce::String (bar + 1), true });
                    for (const auto& [beat, name] : sections)
                        marks.push_back ({ session.beatsToSeconds (beat) - start, brief (name, 18), false });
                    ear::label (report->picture, report->rate, mix, marks, lanes);
                    for (const auto quality : { 0.75f, 0.55f, 0.4f })
                    {
                        juce::MemoryOutputStream stream;
                        juce::JPEGImageFormat jpeg;
                        jpeg.setQuality (quality);
                        jpeg.writeImageToStream (report->picture, stream);
                        out.picture = stream.getMemoryBlock();
                        if (out.picture.getSize() < 100 * 1024)
                            break;
                    }
                    out.pictureType = "image/jpeg";
                    s << "In the picture: loudness on top with section names and bar numbers, below it low to high frequencies over time" << (lanes.empty() ? "." : ", then when each track plays.");
                }
                out.text = s.trimEnd() + (about.isNotEmpty() ? "\n" + about : juce::String());
                finish (std::move (out));
            });
        });
    };

    static const char* const tooLong = "Measuring that much would take too long on this device. Ask for fewer bars.";
    static const char* const withoutTracks = "The tracks one by one are missing: rendering each of them would take too long on this device for so many bars. Ask for fewer bars with by_track.";
    session.startExport (folder.getChildFile ("mix.wav"), o, false, [this, folder, o, byTrack, measure, fail, clock, tracks = (int) sources.size(), still = alive] (juce::Array<juce::File> files, juce::String error)
    {
        if (! *still)
            return;
        if (files.isEmpty())
            return fail (clock->tooLate ? juce::String (tooLong) : error.isEmpty() ? juce::String ("The person stopped it before it was done.") : "Pulse couldn't render that part. " + error);
        if (! byTrack)
            return measure (false, {});
        // 트랙 하나를 렌더하는 데는 모두를 함께 렌더하는 것의 사분의 일쯤 걸린다
        if (const auto mix = clock->seconds(); mix + mix * 0.3 * tracks > mostSeconds)
            return measure (false, withoutTracks);
        session.startExport (folder.getChildFile ("tracks"), o, true, [measure, fail, clock, still] (juce::Array<juce::File> done, juce::String trackError)
        {
            if (! *still)
                return;
            if (done.isEmpty() && trackError.isEmpty() && ! clock->tooLate)
                return fail ("The person stopped it before it was done.");
            measure (! done.isEmpty(), done.isEmpty() ? withoutTracks : "");
        });
    });
    juce::Timer::callAfterDelay ((int) (mostSeconds * 1000.0), [this, clock, still = alive]
    {
        if (! *still || ! clock->rendering)
            return;
        clock->tooLate = true;
        session.cancelExport();
    });
}

//==============================================================================
void Tools::Impl::master (const Args& a, Done done)
{
    if (songEnd() < 0.5)
        throw Problem { "The song is empty, so there is nothing to master." };
    if (tools.screen.busy)
        tools.screen.busy (true);
    // 되돌리기에 AI 가 한 일로 적히게 (Session 은 제 이름으로 적는다)
    session.startMasterAssist ((float) a.number ("loudness", -14.0), (float) a.number ("ceiling", -1.0), [this, done = std::move (done), still = alive] (Session::MasterPlan plan)
    {
        if (! *still)
            return;
        if (tools.screen.busy)
            tools.screen.busy (false);
        Answer out;
        out.failed = ! plan.ok;
        if (! plan.ok)
            out.text = plan.stopped ? juce::String ("The person stopped it before it was done.") : "Mastering didn't work: " + plan.error;
        else
        {
            const auto sign = [] (float v) { return (v > 0.0f ? "+" : "") + juce::String (v, 1); };
            session.undoManager().setCurrentTransactionName ("AI: master");
            out.text = "Mastered: " + juce::String (plan.beforeLufs, 1) + " to " + juce::String (plan.afterLufs, 1) + " LUFS, true peak " + juce::String (plan.beforePeakDb, 1) + " to " + juce::String (plan.afterPeakDb, 1)
                     + " dB. Tone: low " + sign (plan.low) + ", mid " + sign (plan.mid) + ", presence " + sign (plan.presence) + ", air " + sign (plan.air) + " dB. Glue " + juce::String (juce::roundToInt (plan.glue * 100.0f))
                     + "%, width " + juce::String (juce::roundToInt (plan.width * 100.0f)) + "%."
                     + (plan.afterLufs < plan.targetLufs - 0.7f ? " It stops short of the target because pushing further would distort." : "");
            out.said = u8 ("마스터링했어요 · ") + juce::String (plan.afterLufs, 1) + " LUFS";
        }
        done (std::move (out));
    });
}

} // namespace pd::ai
