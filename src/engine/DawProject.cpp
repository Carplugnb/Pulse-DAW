#include "DawProject.h"
#include "AudioDecode.h"
#include <map>

namespace pd::dawproject
{

//==============================================================================
TempoMap::TempoMap (std::vector<Point> points) : points_ (std::move (points))
{
    std::stable_sort (points_.begin(), points_.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });
    for (auto& p : points_)
        p.value = juce::jlimit (20.0, 999.0, p.value);
    if (points_.empty())
        points_.push_back ({ 0.0, 120.0, true });
    points_.front().beat = 0.0;
    points_.back().hold = true;
    double at = 0.0;
    for (size_t i = 0; i < points_.size(); ++i)
    {
        seconds_.push_back (at);
        if (i + 1 < points_.size())
            at += segment (i, points_[i + 1].beat - points_[i].beat);
    }
}

double TempoMap::segment (size_t i, double beats) const
{
    const auto& p = points_[i];
    if (! p.hold && i + 1 < points_.size())
        if (const auto length = points_[i + 1].beat - p.beat; length > 1.0e-9)
            // 빠르기가 박에 대해 곧게 변한다: 60 / (v + k b) 를 적분한다
            if (const auto k = (points_[i + 1].value - p.value) / length; std::abs (k) > 1.0e-6)
                return 60.0 / k * std::log ((p.value + k * beats) / p.value);
    return beats * 60.0 / p.value;
}

double TempoMap::secondsAt (double beat) const
{
    size_t i = 0;
    while (i + 1 < points_.size() && points_[i + 1].beat <= beat)
        ++i;
    return seconds_[i] + segment (i, beat - points_[i].beat);
}

double TempoMap::beatAt (double seconds) const
{
    size_t i = 0;
    while (i + 1 < points_.size() && seconds_[i + 1] <= seconds)
        ++i;
    const auto& p = points_[i];
    const auto t = seconds - seconds_[i];
    if (! p.hold && i + 1 < points_.size())
        if (const auto length = points_[i + 1].beat - p.beat; length > 1.0e-9)
            if (const auto k = (points_[i + 1].value - p.value) / length; std::abs (k) > 1.0e-6)
                return p.beat + p.value / k * (std::exp (t * k / 60.0) - 1.0);
    return p.beat + t * p.value / 60.0;
}

double TempoMap::bpmAt (double beat) const
{
    size_t i = 0;
    while (i + 1 < points_.size() && points_[i + 1].beat <= beat)
        ++i;
    const auto& p = points_[i];
    if (! p.hold && i + 1 < points_.size())
        if (const auto length = points_[i + 1].beat - p.beat; length > 1.0e-9)
            return p.value + (points_[i + 1].value - p.value) * (beat - p.beat) / length;
    return p.value;
}

//==============================================================================
namespace
{
    enum class Unit { beats, seconds };
    constexpr double forever = 1.0e12, tiny = 1.0e-6;

    Unit unitOf (const juce::XmlElement& e, const char* attribute, Unit inherited)
    {
        const auto t = e.getStringAttribute (attribute);
        return t == "seconds" ? Unit::seconds : t == "beats" ? Unit::beats : inherited;
    }

    juce::Colour colourOf (const juce::XmlElement& e)
    {
        const auto t = e.getStringAttribute ("color").trimCharactersAtStart ("#");
        return t.length() == 6 ? juce::Colour (0xff000000u | (juce::uint32) t.getHexValue32())
             : t.length() == 8 ? juce::Colour (0xff000000u | ((juce::uint32) t.getHexValue64() >> 8)) // #rrggbbaa
                               : juce::Colour();
    }

    float gainToDb (double gain) { return (float) juce::jlimit (-100.0, 12.0, juce::Decibels::gainToDecibels (gain, -100.0)); }

    /** 안쪽 시간 [from, to) 가 편곡의 어디에 놓이는지. 안쪽 1 은 편곡의 beatsPerUnit 박 */
    struct Window
    {
        double at = 0.0, from = 0.0, to = forever, beatsPerUnit = 1.0;
        Unit unit = Unit::beats;
        bool whole = false; // 맨 바깥 (편곡 전체): 초로 적혀 있으면 빠르기의 흐름대로 옮긴다
    };

    /** 리전 하나에서 나온 것 */
    struct Found
    {
        std::vector<Note> notes; // start 는 편곡의 박
        bool anyNotes = false;   // 비어 있어도 노트 리전인지
        std::vector<AudioPart> audio;
    };

    struct Look // 겹친 리전 가운데 가장 안쪽이 정한 모습
    {
        juce::String name;
        juce::Colour colour;
        bool muted = false;
        double fadeIn = 0.0, fadeOut = 0.0; // 박
        double start = 0.0, end = 0.0;      // 페이드가 걸리는 리전의 앞뒤 (편곡의 박)
    };

    class Reader
    {
    public:
        explicit Reader (Song& s) : song_ (s) {}

        bool run (const juce::XmlElement& project)
        {
            if (! project.hasTagName ("Project"))
                return false;
            indexIds (project);
            if (auto* a = project.getChildByName ("Application"))
                song_.application = a->getStringAttribute ("name");

            const auto* arrangement = project.getChildByName ("Arrangement");
            readTempo (project.getChildByName ("Transport"), arrangement);
            if (auto* structure = project.getChildByName ("Structure"))
                for (auto* t : structure->getChildWithTagNameIterator ("Track"))
                    readTrack (*t, -1);
            if (arrangement != nullptr)
            {
                readMarkers (*arrangement);
                if (auto* lanes = arrangement->getChildByName ("Lanes"))
                    readLanes (*lanes, unitOf (*lanes, "timeUnit", unitOf (*arrangement, "timeUnit", Unit::beats)), -1);
            }
            tidy();
            return true;
        }

    private:
        void indexIds (const juce::XmlElement& e)
        {
            if (const auto id = e.getStringAttribute ("id"); id.isNotEmpty())
                byId_[id] = &e;
            for (auto* c : e.getChildIterator())
                indexIds (*c);
        }

        //==============================================================================
        void readTempo (const juce::XmlElement* transport, const juce::XmlElement* arrangement)
        {
            double bpm = 120.0;
            Signature first;
            if (transport != nullptr)
            {
                if (auto* t = transport->getChildByName ("Tempo"))
                    bpm = t->getDoubleAttribute ("value", 120.0);
                if (auto* s = transport->getChildByName ("TimeSignature"))
                    first = { 0.0, s->getIntAttribute ("numerator", 4), s->getIntAttribute ("denominator", 4) };
            }
            std::vector<Point> points { { 0.0, bpm, true } };
            if (auto* a = arrangement != nullptr ? arrangement->getChildByName ("TempoAutomation") : nullptr)
                for (auto* p : a->getChildWithTagNameIterator ("RealPoint"))
                {
                    const Point point { juce::jmax (0.0, p->getDoubleAttribute ("time")), p->getDoubleAttribute ("value", bpm), p->getStringAttribute ("interpolation") != "linear" };
                    if (point.beat < tiny)
                        points.front() = point;
                    else if (point.beat - points.back().beat < tiny)
                        points.back() = point; // 같은 자리에 둘이면 뒤의 것 (바로 바뀐다)
                    else
                        points.push_back (point);
                }
            song_.tempo = TempoMap (std::move (points));

            const auto valid = [] (const Signature& s) { return s.numerator >= 1 && s.numerator <= 32 && (s.denominator == 2 || s.denominator == 4 || s.denominator == 8 || s.denominator == 16); };
            song_.signatures.push_back (valid (first) ? first : Signature());
            if (auto* a = arrangement != nullptr ? arrangement->getChildByName ("TimeSignatureAutomation") : nullptr)
                for (auto* p : a->getChildWithTagNameIterator ("TimeSignaturePoint"))
                {
                    const Signature s { juce::jmax (0.0, p->getDoubleAttribute ("time")), p->getIntAttribute ("numerator", 4), p->getIntAttribute ("denominator", 4) };
                    if (! valid (s))
                        continue;
                    if (s.beat < tiny)
                        song_.signatures.front() = s;
                    else
                        song_.signatures.push_back (s);
                }
        }

        void readMarkers (const juce::XmlElement& arrangement)
        {
            if (auto* m = arrangement.getChildByName ("Markers"))
            {
                const auto unit = unitOf (*m, "timeUnit", unitOf (arrangement, "timeUnit", Unit::beats));
                for (auto* p : m->getChildWithTagNameIterator ("Marker"))
                {
                    const auto t = juce::jmax (0.0, p->getDoubleAttribute ("time"));
                    song_.markers.push_back ({ unit == Unit::seconds ? song_.tempo.beatAt (t) : t, p->getStringAttribute ("name") });
                }
            }
        }

        //==============================================================================
        static float volumeOf (const juce::XmlElement& p, double value)
        {
            return p.getStringAttribute ("unit") == "decibel" ? (float) juce::jlimit (-100.0, 12.0, value) : gainToDb (value);
        }
        static float panOf (const juce::XmlElement& p, double value)
        {
            return (float) juce::jlimit (-1.0, 1.0, p.getStringAttribute ("unit") == "normalized" ? value * 2.0 - 1.0 : value);
        }

        void readTrack (const juce::XmlElement& e, int group)
        {
            const auto* channel = e.getChildByName ("Channel");
            const auto folder = e.getChildByName ("Track") != nullptr || e.getStringAttribute ("contentType").trim() == "tracks";
            if (folder)
            {
                if (group < 0) // 폴더 속의 폴더는 바깥 것에 합친다 (Pulse 의 묶음은 한 겹)
                {
                    Group g;
                    g.name = e.getStringAttribute ("name");
                    g.colour = colourOf (e);
                    group = (int) song_.groups.size();
                    if (channel != nullptr)
                    {
                        readStrip (*channel, g, groupStrip (group));
                        noteDevices (*channel);
                    }
                    song_.groups.push_back (std::move (g));
                }
                for (auto* t : e.getChildWithTagNameIterator ("Track"))
                    readTrack (*t, group);
                return;
            }

            const auto role = channel != nullptr ? channel->getStringAttribute ("role", "regular") : juce::String ("regular");
            if (role == "master")
            {
                noteDevices (*channel);
                return;
            }
            Track t;
            t.name = e.getStringAttribute ("name").trim();
            t.colour = colourOf (e);
            t.groupIndex = group;
            if (group >= 0)
                t.group = song_.groups[(size_t) group].name;
            const auto index = (int) song_.tracks.size();
            if (channel != nullptr)
            {
                readStrip (*channel, t, index);
                if (auto* devices = channel->getChildByName ("Devices"))
                    for (auto* d : devices->getChildIterator())
                    {
                        const auto* state = d->getChildByName ("State");
                        t.devices.push_back ({ d->getStringAttribute ("deviceName", d->getStringAttribute ("name", d->getTagName())), d->getStringAttribute ("deviceRole") == "instrument",
                                               state != nullptr ? state->getStringAttribute ("path") : juce::String() });
                    }
            }
            returns_.push_back (role == "effect" || role == "submix" || role == "vca");
            if (channel != nullptr)
                channelOf_[channel->getStringAttribute ("id")] = index;
            trackOf_[e.getStringAttribute ("id")] = index;
            song_.tracks.push_back (std::move (t));
        }

        /** 채널을 가리키는 번호: 트랙은 0부터, 묶음은 -1부터 거꾸로 */
        static int groupStrip (int group) { return -1 - group; }
        Strip& stripAt (int n) { return n >= 0 ? static_cast<Strip&> (song_.tracks[(size_t) n]) : song_.groups[(size_t) (-1 - n)]; }

        void readStrip (const juce::XmlElement& channel, Strip& s, int number)
        {
            if (auto* v = channel.getChildByName ("Volume"))
            {
                s.volumeDb = volumeOf (*v, v->getDoubleAttribute ("value", 1.0));
                params_[v->getStringAttribute ("id")] = { number, true, v };
            }
            if (auto* p = channel.getChildByName ("Pan"))
            {
                s.pan = panOf (*p, p->getDoubleAttribute ("value", p->getStringAttribute ("unit") == "normalized" ? 0.5 : 0.0));
                params_[p->getStringAttribute ("id")] = { number, false, p };
            }
            if (auto* m = channel.getChildByName ("Mute"))
                s.mute = m->getBoolAttribute ("value");
            s.solo = channel.getBoolAttribute ("solo");
            if (auto* sends = channel.getChildByName ("Sends"))
                for (auto* e : sends->getChildWithTagNameIterator ("Send"))
                {
                    const auto* enable = e->getChildByName ("Enable");
                    const auto* v = e->getChildByName ("Volume");
                    if (v != nullptr && (enable == nullptr || enable->getBoolAttribute ("value", true)))
                        sends_.push_back ({ number, e->getStringAttribute ("destination"), juce::Decibels::decibelsToGain (volumeOf (*v, v->getDoubleAttribute ("value"))) });
                }
        }

        void noteDevices (const juce::XmlElement& channel)
        {
            if (auto* devices = channel.getChildByName ("Devices"))
                for (auto* d : devices->getChildIterator())
                    song_.dropped.addIfNotAlreadyThere (d->getStringAttribute ("deviceName", d->getStringAttribute ("name", d->getTagName())));
        }

        //==============================================================================
        /** 편곡의 줄들. 줄은 track 을 적거나, 바깥 줄의 트랙을 물려받는다 */
        void readLanes (const juce::XmlElement& e, Unit unit, int track)
        {
            for (auto* c : e.getChildIterator())
            {
                auto here = track;
                if (const auto id = c->getStringAttribute ("track"); id.isNotEmpty())
                    if (const auto found = trackOf_.find (id); found != trackOf_.end())
                        here = found->second;
                const auto own = unitOf (*c, "timeUnit", unit);
                if (c->hasTagName ("Lanes"))
                    readLanes (*c, own, here);
                else if (c->hasTagName ("Points"))
                    readAutomation (*c, own);
                else if (here >= 0 && c->hasTagName ("Clips"))
                {
                    for (auto* clip : c->getChildWithTagNameIterator ("Clip"))
                        addClip (*clip, own, song_.tracks[(size_t) here]);
                }
                else if (here >= 0 && c->hasTagName ("Notes")) // 리전 없이 줄에 바로 적힌 노트
                {
                    Found found;
                    Window all;
                    all.unit = own;
                    all.whole = true;
                    readNotes (*c, all, found);
                    addNotes (found, {}, song_.tracks[(size_t) here]);
                }
            }
        }

        void readAutomation (const juce::XmlElement& e, Unit unit)
        {
            const auto* target = e.getChildByName ("Target");
            const auto found = target != nullptr ? params_.find (target->getStringAttribute ("parameter")) : params_.end();
            if (found == params_.end())
                return;
            const auto& [number, volume, param] = found->second;
            auto& strip = stripAt (number);
            juce::XmlElement like (*param); // 값의 단위는 점이 적거나 손잡이를 따른다
            if (e.hasAttribute ("unit"))
                like.setAttribute ("unit", e.getStringAttribute ("unit"));
            std::vector<Point> points;
            for (auto* p : e.getChildWithTagNameIterator ("RealPoint"))
            {
                const auto time = juce::jmax (0.0, p->getDoubleAttribute ("time")), value = p->getDoubleAttribute ("value");
                points.push_back ({ unit == Unit::seconds ? song_.tempo.beatAt (time) : time, volume ? volumeOf (like, value) : panOf (like, value),
                                    p->getStringAttribute ("interpolation") != "linear" });
            }
            std::stable_sort (points.begin(), points.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });
            (volume ? strip.volume : strip.panning) = std::move (points);
        }

        //==============================================================================
        /** 안쪽 시각 → 편곡의 박 */
        double place (const Window& w, double t) const
        {
            if (w.whole)
                return w.unit == Unit::seconds ? song_.tempo.beatAt (t) : t;
            return w.at + (t - w.from) * w.beatsPerUnit;
        }

        void addClip (const juce::XmlElement& e, Unit unit, Track& track)
        {
            Window all;
            all.unit = unit;
            all.whole = true;
            Found found;
            readClip (e, all, {}, found, 0);
            const auto start = place (all, juce::jmax (0.0, e.getDoubleAttribute ("time")));
            const auto end = place (all, juce::jmax (0.0, e.getDoubleAttribute ("time") + e.getDoubleAttribute ("duration")));
            Look look;
            look.name = e.getStringAttribute ("name").trim();
            look.colour = colourOf (e);
            look.muted = ! e.getBoolAttribute ("enable", true);
            look.start = start;
            look.end = end;
            if (found.anyNotes || ! found.notes.empty() || found.audio.empty())
                addNotes (found, look, track);
            for (auto& a : found.audio)
                track.audio.push_back (std::move (a));
        }

        void addNotes (Found& found, const Look& look, Track& track)
        {
            MidiPart part;
            part.name = look.name;
            part.colour = look.colour;
            part.muted = look.muted;
            part.start = look.start;
            auto end = look.end;
            if (look.end <= look.start) // 리전 없이 적힌 노트: 노트를 감싸는 마디
            {
                part.start = forever;
                for (const auto& n : found.notes)
                    part.start = juce::jmin (part.start, std::floor (n.start / 4.0) * 4.0), end = juce::jmax (end, std::ceil ((n.start + n.length) / 4.0) * 4.0);
            }
            part.length = end - part.start;
            if (part.length < 1.0 / 64.0 || part.start >= forever)
                return;
            for (auto n : found.notes)
            {
                n.start -= part.start;
                part.notes.push_back (n);
            }
            std::stable_sort (part.notes.begin(), part.notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
            track.midi.push_back (std::move (part));
        }

        void readClip (const juce::XmlElement& e, const Window& outer, Look look, Found& found, int depth)
        {
            if (depth > 6)
                return;
            const auto time = e.getDoubleAttribute ("time"), duration = e.getDoubleAttribute ("duration", forever);
            const auto from = juce::jmax (time, outer.whole ? 0.0 : outer.from), to = juce::jmin (time + duration, outer.to);
            if (to - from < tiny)
                return;
            const auto start = place (outer, from), end = place (outer, to);
            if (end - start < tiny)
                return;

            if (const auto n = e.getStringAttribute ("name").trim(); n.isNotEmpty())
                look.name = n;
            if (const auto c = colourOf (e); ! c.isTransparent())
                look.colour = c;
            look.muted = look.muted || ! e.getBoolAttribute ("enable", true);

            const auto unit = unitOf (e, "contentTimeUnit", outer.unit);
            // 편곡의 한 박 동안 안쪽 시간이 얼마나 가는지: 박이면 그대로, 초면 이 자리의 빠르기로
            const auto secondsPerBeat = end < forever ? (song_.tempo.secondsAt (end) - song_.tempo.secondsAt (start)) / (end - start) : 60.0 / song_.tempo.bpmAt (start);
            const auto perBeat = unit == Unit::seconds ? secondsPerBeat : 1.0;

            if (e.hasAttribute ("fadeInTime") || e.hasAttribute ("fadeOutTime"))
            {
                const auto scale = unitOf (e, "fadeTimeUnit", unit) == Unit::seconds ? 1.0 / secondsPerBeat : 1.0;
                look.fadeIn = juce::jmax (0.0, e.getDoubleAttribute ("fadeInTime")) * scale;
                look.fadeOut = juce::jmax (0.0, e.getDoubleAttribute ("fadeOutTime")) * scale;
                look.start = place (outer, time); // 잘려 보이는 쪽에는 페이드가 없다
                look.end = time + duration < forever ? place (outer, time + duration) : forever;
            }

            const auto loopFrom = e.getDoubleAttribute ("loopStart"), loopTo = e.getDoubleAttribute ("loopEnd");
            const auto loops = e.hasAttribute ("loopEnd") && loopTo - loopFrom > 1.0 / 256.0;
            // 앞이 잘려 보이면 그만큼 안쪽도 지나 있다
            auto position = e.getDoubleAttribute ("playStart") + (start - place (outer, time)) * perBeat;
            const auto stop = e.hasAttribute ("playStop") && ! loops ? e.getDoubleAttribute ("playStop") : forever;
            if (loops && position >= loopTo)
                position = loopFrom + std::fmod (position - loopFrom, loopTo - loopFrom);

            for (auto [at, pass] = std::pair { start, 0 }; end - at > tiny && pass < 2000; ++pass)
            {
                const auto length = juce::jmin (end - at, ((loops ? loopTo : stop) - position) / perBeat);
                if (length <= tiny)
                    break;
                const Window w { at, position, position + length * perBeat, 1.0 / perBeat, unit, false };
                if (const auto ref = byId_.find (e.getStringAttribute ("reference")); e.hasAttribute ("reference") && ref != byId_.end())
                    readContent (*ref->second, w, look, found, depth);
                else
                    for (auto* c : e.getChildIterator())
                        readContent (*c, w, look, found, depth);
                at += length;
                position = loopFrom;
                if (! loops)
                    break;
            }
        }

        void readContent (const juce::XmlElement& e, const Window& w, const Look& look, Found& found, int depth)
        {
            if (e.hasTagName ("Notes"))
                readNotes (e, w, found);
            else if (e.hasTagName ("Clips"))
            {
                for (auto* c : e.getChildWithTagNameIterator ("Clip"))
                    readClip (*c, w, look, found, depth + 1);
            }
            else if (e.hasTagName ("Lanes"))
            {
                for (auto* c : e.getChildIterator())
                    readContent (*c, w, look, found, depth);
            }
            else if (e.hasTagName ("Warps"))
                readWarps (e, w, look, found);
            else if (e.hasTagName ("Audio"))
            {
                // 박자에 맞추지 않은 소리: 원래 빠르기로. 안쪽 시간이 박으로 적혀 있으면 그만큼의 초로
                const auto offset = w.unit == Unit::seconds ? w.from : w.from * 60.0 / song_.tempo.bpmAt (w.at);
                addAudio (e, w.at, (w.to - w.from) * w.beatsPerUnit, offset, 0.0, look, found, w.unit);
            }
        }

        void readNotes (const juce::XmlElement& e, const Window& w, Found& found)
        {
            found.anyNotes = true;
            const auto scale = unitOf (e, "timeUnit", w.unit) == w.unit || w.whole ? 1.0
                             : w.unit == Unit::beats ? song_.tempo.bpmAt (w.at) / 60.0 : 60.0 / song_.tempo.bpmAt (w.at);
            for (auto* n : e.getChildWithTagNameIterator ("Note"))
            {
                const auto from = n->getDoubleAttribute ("time") * scale, to = juce::jmin (from + n->getDoubleAttribute ("duration") * scale, w.to);
                if (from < w.from - tiny || from >= w.to - tiny)
                    continue; // 리전 밖에서 시작한 노트는 어느 DAW 나 울리지 않는다
                Note note;
                note.start = place (w, from);
                note.length = juce::jmax (1.0 / 128.0, place (w, to) - note.start);
                note.key = juce::jlimit (0, 127, n->getIntAttribute ("key", 60));
                note.velocity = (float) juce::jlimit (0.0, 1.0, n->getDoubleAttribute ("vel", 0.8));
                found.notes.push_back (note);
            }
        }

        /** 박자 맞춤: (박, 파일의 초) 점들을 곧은 줄 몇 개로 줄이고, 줄마다 늘이는 정도가 다른 조각으로 놓는다 */
        void readWarps (const juce::XmlElement& e, const Window& w, const Look& look, Found& found)
        {
            const auto* audio = e.getChildByName ("Audio");
            if (audio == nullptr)
            {
                for (auto* c : e.getChildIterator()) // 소리가 아닌 것을 맞춘 드문 경우: 안쪽을 그대로
                    if (! c->hasTagName ("Warp"))
                        readContent (*c, w, look, found, 0);
                return;
            }
            struct Pair { double time, content; };
            std::vector<Pair> pairs;
            for (auto* p : e.getChildWithTagNameIterator ("Warp"))
                pairs.push_back ({ p->getDoubleAttribute ("time"), p->getDoubleAttribute ("contentTime") });
            std::stable_sort (pairs.begin(), pairs.end(), [] (const Pair& a, const Pair& b) { return a.time < b.time; });
            pairs.erase (std::unique (pairs.begin(), pairs.end(), [] (const Pair& a, const Pair& b) { return b.time - a.time < tiny; }), pairs.end());
            if (pairs.size() < 2)
            {
                const auto offset = (pairs.empty() ? 0.0 : pairs[0].content) + (w.from - (pairs.empty() ? 0.0 : pairs[0].time)) * (w.unit == Unit::seconds ? 1.0 : 60.0 / song_.tempo.bpmAt (w.at));
                addAudio (*audio, w.at, (w.to - w.from) * w.beatsPerUnit, offset, 0.0, look, found);
                return;
            }
            const auto contentAt = [&pairs] (double t)
            {
                size_t i = 0;
                while (i + 2 < pairs.size() && pairs[i + 1].time <= t)
                    ++i;
                const auto& a = pairs[i];
                const auto& b = pairs[i + 1];
                return a.content + (b.content - a.content) * (t - a.time) / (b.time - a.time);
            };

            std::vector<Pair> line { { w.from, contentAt (w.from) } };
            for (const auto& p : pairs)
                if (p.time > w.from + tiny && p.time < w.to - tiny)
                    line.push_back (p);
            line.push_back ({ w.to, contentAt (w.to) });

            // 5ms 안에서 곧은 것끼리 잇는다
            std::vector<size_t> corners { 0 };
            for (size_t i = 0; i + 1 < line.size();)
            {
                auto end = i + 1;
                const auto straight = [&line] (size_t a, size_t b)
                {
                    for (auto k = a + 1; k < b; ++k)
                        if (std::abs (line[a].content + (line[b].content - line[a].content) * (line[k].time - line[a].time) / (line[b].time - line[a].time) - line[k].content) > 0.005)
                            return false;
                    return true;
                };
                while (end + 1 < line.size() && straight (i, end + 1))
                    ++end;
                corners.push_back (end);
                i = end;
            }
            if (corners.size() > 33)
            {
                corners = { 0, line.size() - 1 };
                ++song_.averagedWarps;
            }
            for (size_t i = 0; i + 1 < corners.size(); ++i)
            {
                const auto& a = line[corners[i]];
                const auto& b = line[corners[i + 1]];
                const auto at = w.at + (a.time - w.from) * w.beatsPerUnit, length = (b.time - a.time) * w.beatsPerUnit;
                if (length < tiny || b.content - a.content < tiny)
                    continue;
                addAudio (*audio, at, length, a.content, (b.content - a.content) / length, look, found);
            }
        }

        /** unit: 이 소리의 길이가 적힌 단위 (따로 적지 않았을 때) */
        void addAudio (const juce::XmlElement& e, double start, double length, double offset, double secondsPerBeat, const Look& look, Found& found, Unit unit = Unit::seconds)
        {
            const auto* file = e.getChildByName ("File");
            if (file == nullptr || length < tiny)
                return;
            AudioPart a;
            a.start = start;
            a.length = length;
            a.path = file->getStringAttribute ("path");
            a.external = file->getBoolAttribute ("external");
            a.name = look.name.isNotEmpty() ? look.name : a.path.fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false);
            a.colour = look.colour;
            a.muted = look.muted;
            // 파일이 앞에서 비어 있으면 (음수 자리) 그만큼 늦게 시작한다
            const auto rate = secondsPerBeat > 0.0 ? secondsPerBeat : 60.0 / song_.tempo.bpmAt (start);
            if (offset < 0.0)
            {
                a.start += -offset / rate;
                a.length -= -offset / rate;
                offset = 0.0;
            }
            // 파일보다 길게 놓인 리전은 소리가 있는 데까지만 (뒤는 어차피 조용하다)
            if (const auto seconds = e.getDoubleAttribute ("duration"); seconds > 0.0 && unitOf (e, "timeUnit", unit) == Unit::seconds)
                a.length = juce::jmin (a.length, (seconds - offset) / rate);
            if (a.length < 1.0 / 128.0)
                return;
            a.offset = offset;
            // 원래 빠르기와 같으면 늘이지 않는다 (늘이면 소리가 조금 흐려진다)
            const auto natural = 60.0 / song_.tempo.bpmAt (a.start);
            a.secondsPerBeat = secondsPerBeat > 0.0 && std::abs (secondsPerBeat - natural) > natural * 0.0005 ? secondsPerBeat : 0.0;
            if (std::abs (a.start - look.start) < 0.001)
                a.fadeIn = juce::jmin (look.fadeIn, a.length);
            if (std::abs (a.start + a.length - look.end) < 0.001)
                a.fadeOut = juce::jmin (look.fadeOut, a.length);
            found.audio.push_back (std::move (a));
        }

        //==============================================================================
        /** 비어 있는 리턴 트랙은 빼고 (보내기를 가져오지 못해 소리가 없다), 이름 없는 트랙에 이름을 준다 */
        void tidy()
        {
            std::vector<Track> kept;
            readSends();
            for (size_t i = 0; i < song_.tracks.size(); ++i)
            {
                auto& t = song_.tracks[i];
                if (returns_[i] && t.midi.empty() && t.audio.empty())
                {
                    for (const auto& d : t.devices)
                        song_.dropped.addIfNotAlreadyThere (d.name);
                    continue;
                }
                if (t.name.isEmpty())
                    t.name = ! t.midi.empty() && t.midi[0].name.isNotEmpty() ? t.midi[0].name : ! t.audio.empty() ? t.audio[0].name : "Track " + juce::String ((int) i + 1);
                kept.push_back (std::move (t));
            }
            song_.tracks = std::move (kept);
        }

        struct Param { int strip; bool volume; const juce::XmlElement* element; };
        Song& song_;
        std::map<juce::String, const juce::XmlElement*> byId_;
        std::map<juce::String, Param> params_;
        std::map<juce::String, int> trackOf_;
        /** 리턴 채널로 보내는 양을 트랙에 적는다. 리턴의 이름이나 그 이펙트가 메아리면 메아리, 아니면 울림 */
        void readSends()
        {
            for (const auto& s : sends_)
            {
                const auto found = channelOf_.find (s.to);
                if (found == channelOf_.end() || ! returns_[(size_t) found->second] || s.amount < 0.001f)
                    continue;
                const auto& to = song_.tracks[(size_t) found->second];
                auto names = to.name;
                for (const auto& d : to.devices)
                    names << " " << d.name;
                const auto echoes = names.containsIgnoreCase ("delay") || names.containsIgnoreCase ("echo") || names.contains (juce::String::fromUTF8 ("딜레이")) || names.contains (juce::String::fromUTF8 ("메아리"));
                auto& from = stripAt (s.from);
                auto& amount = echoes ? from.echo : from.room;
                amount = juce::jmax (amount, juce::jmin (1.0f, s.amount * juce::Decibels::decibelsToGain (to.volumeDb)));
            }
        }

        struct Send { int from; juce::String to; float amount; };
        std::vector<Send> sends_;
        std::map<juce::String, int> channelOf_;
        std::vector<bool> returns_;
    };
}

std::optional<Song> read (const juce::XmlElement& project)
{
    Song song;
    if (! Reader (song).run (project))
        return {};
    return song;
}

std::optional<Bundle> unpack (const juce::File& archive, const juce::File& folder, juce::String& error)
{
    error = juce::String::fromUTF8 ("DAWproject 파일을 읽지 못했어요.");
    juce::ZipFile zip (archive);
    const auto* entry = zip.getEntry ("project.xml", true);
    const std::unique_ptr<juce::InputStream> in (entry != nullptr ? zip.createStreamForEntry (*entry) : nullptr);
    const auto xml = in != nullptr ? juce::parseXML (in->readEntireStreamAsString()) : nullptr;
    auto song = xml != nullptr ? read (*xml) : std::nullopt;
    if (! song.has_value() || song->tracks.empty())
        return {};
    error.clear();

    Bundle bundle { std::move (*song), 0 };
    std::map<juce::String, juce::String> ready; // 묶음 안의 이름 → 푼 파일
    folder.createDirectory();
    for (auto& t : bundle.song.tracks)
        for (auto& d : t.devices)
        {
            const auto* e = d.instrument && d.state.isNotEmpty() ? zip.getEntry (d.state.replaceCharacter ('\\', '/'), true) : nullptr;
            const std::unique_ptr<juce::InputStream> stream (e != nullptr ? zip.createStreamForEntry (*e) : nullptr);
            d.state.clear();
            if (stream == nullptr)
                continue;
            juce::MemoryBlock data;
            stream->readIntoMemoryBlock (data);
            const auto copy = folder.getNonexistentChildFile ("state", ".preset", false);
            if (copy.replaceWithData (data.getData(), data.getSize()))
                d.state = copy.getFullPathName();
        }
    for (auto& t : bundle.song.tracks)
        for (auto& a : t.audio)
        {
            auto found = ready.find (a.path);
            if (found == ready.end())
            {
                juce::String made;
                // 바깥 파일은 그 컴퓨터에만 있다
                const auto* e = a.external ? nullptr : zip.getEntry (a.path.replaceCharacter ('\\', '/'), true);
                if (const std::unique_ptr<juce::InputStream> stream (e != nullptr ? zip.createStreamForEntry (*e) : nullptr); stream != nullptr)
                {
                    const auto name = juce::File::createLegalFileName (a.path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
                    const auto copy = folder.getNonexistentChildFile (name.upToLastOccurrenceOf (".", false, false), "." + name.fromLastOccurrenceOf (".", false, false).toLowerCase(), false);
                    juce::FileOutputStream out (copy);
                    const auto written = out.openedOk() && out.writeFromInputStream (*stream, -1) > 0;
                    out.flush();
                    juce::String why;
                    const auto playable = written ? audiofiles::playable (copy, folder, why) : juce::File();
                    if (playable != copy)
                        copy.deleteFile();
                    made = playable.getFullPathName();
                }
                if (made.isEmpty())
                    ++bundle.missingSounds;
                found = ready.emplace (a.path, made).first;
            }
            a.path = found->second;
        }
    return bundle;
}

juce::MemoryBlock juceStateOf (const juce::MemoryBlock& file)
{
    const auto* bytes = static_cast<const char*> (file.getData());
    const auto size = file.getSize();
    const auto is = [&] (size_t at, const char* tag) { return at + 4 <= size && std::memcmp (bytes + at, tag, 4) == 0; };
    juce::MemoryBlock state;

    if (is (0, "VST3") && size > 48)
    {
        // "VST3" · 판 · 클래스 번호(32글자) · 목록의 자리 → "List" · 수 · { 이름, 자리, 크기 }…
        const auto list = (size_t) juce::ByteOrder::littleEndianInt64 (bytes + 40);
        if (! is (list, "List") || list + 8 > size)
            return {};
        const auto count = juce::ByteOrder::littleEndianInt (bytes + list + 4);
        for (size_t i = 0; i < juce::jmin (count, 64u); ++i)
        {
            const auto entry = list + 8 + i * 20;
            if (entry + 20 > size)
                return {};
            const auto at = (size_t) juce::ByteOrder::littleEndianInt64 (bytes + entry + 4), length = (size_t) juce::ByteOrder::littleEndianInt64 (bytes + entry + 12);
            if (is (entry, "Comp") && at <= size && length <= size - at)
                state.append (bytes + at, length);
        }
    }
    else if (is (0, "CcnK") && is (8, "FPCh") && size > 60)
    {
        // VST2 프로그램: 앞머리 56바이트 · 크기 · 상태 (모두 빅 엔디언)
        const auto length = (size_t) juce::ByteOrder::bigEndianInt (bytes + 56);
        if (length <= size - 60)
            state.append (bytes + 60, length);
    }
    if (state.isEmpty())
        return {};

    // 끝에 "크기(8바이트) JUCEPrivateData" 가 붙어 있으면 그 앞까지가 플러그인의 것
    static constexpr char tail[] = "JUCEPrivateData";
    constexpr auto tailSize = sizeof (tail) - 1;
    if (const auto n = state.getSize(); n >= tailSize + 8)
        if (const auto* s = static_cast<const char*> (state.getData()); std::memcmp (s + n - tailSize, tail, tailSize) == 0)
            if (const auto extra = (size_t) juce::ByteOrder::littleEndianInt64 (s + n - tailSize - 8) + tailSize + 8; extra <= n)
                state.setSize (n - extra);
    return state;
}

} // namespace pd::dawproject
