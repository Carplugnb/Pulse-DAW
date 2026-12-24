#include "ScoreFiles.h"
#include "PerfLog.h"
#include "Session.h"
#include "VoiceScore.h"
#include <map>

namespace pd::scorefile
{
namespace
{
juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

juce::MemoryBlock bytesOf (const juce::File& f)
{
    juce::MemoryBlock data;
    f.loadFileAsData (data);
    return data;
}

/** 묶음(zip) 안에서 이름이 이것으로 끝나는 파일 */
juce::MemoryBlock entryOf (const juce::File& archive, const juce::String& ending)
{
    juce::ZipFile zip (archive);
    juce::MemoryBlock data;
    for (int i = 0; i < zip.getNumEntries(); ++i)
        if (zip.getEntry (i)->filename.replaceCharacter ('\\', '/').endsWithIgnoreCase (ending))
            if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i)); in != nullptr)
            {
                in->readIntoMemoryBlock (data);
                break;
            }
    return data;
}

/** 앞에 빈 마디가 붙는 형식(보컬로이드는 네 마디)에서 그만큼 당긴다 */
void pull (Song& s, double beats)
{
    if (beats <= 0.0)
        return;
    for (auto& t : s.tracks)
        for (auto& n : t.notes)
            n.beat -= beats;
    // 당긴 자리에서 이미 걸려 있던 템포 · 박자표는 곡의 처음 것이 된다
    const auto shift = [beats] (auto& list)
    {
        for (auto& x : list)
            x.beat -= beats;
        while (list.size() > 1 && list[1].beat <= 1.0e-6)
            list.erase (list.begin());
        if (! list.empty())
            list.front().beat = juce::jmax (0.0, list.front().beat);
    };
    shift (s.tempos);
    shift (s.meters);
}

//==============================================================================
/** UTAU: 음표가 차례로 이어지고(Length), 쉼표는 가사 R. 글은 대개 Shift_JIS */
std::optional<Song> readUst (const juce::File& f)
{
    const auto data = bytesOf (f);
    const auto text = voice::readText (data.getData(), data.getSize());
    if (! text.contains ("[#"))
        return {};
    Song s;
    s.kind = "UTAU";
    Track t;
    t.name = f.getFileNameWithoutExtension();
    juce::String section;
    std::map<juce::String, juce::String> values;
    double at = 0;
    const auto flush = [&]
    {
        if (section == "#SETTING")
        {
            if (const auto bpm = values["Tempo"].replaceCharacter (',', '.').getDoubleValue(); bpm > 0)
                s.tempos.push_back ({ 0, bpm });
            if (const auto name = values["ProjectName"].trim(); name.isNotEmpty())
                t.name = name;
        }
        else if (values.count ("Length") > 0 && section.substring (1).containsOnly ("0123456789"))
        {
            const auto length = values["Length"].getDoubleValue() / 480.0;
            if (const auto bpm = values["Tempo"].replaceCharacter (',', '.').getDoubleValue(); bpm > 0)
            {
                if (! s.tempos.empty() && std::abs (s.tempos.back().beat - at) < 1.0e-6)
                    s.tempos.back().bpm = bpm;
                else
                    s.tempos.push_back ({ at, bpm });
            }
            const auto written = values["Lyric"].trim();
            if (length > 0 && written.isNotEmpty() && written != "R" && written != "r" && ! written.startsWithIgnoreCase ("R "))
                t.notes.push_back ({ at, length, values["NoteNum"].getIntValue(), 100, lyricFrom (written) });
            at += length;
        }
        values.clear();
    };
    for (const auto& line : juce::StringArray::fromLines (text))
        if (line.startsWithChar ('['))
        {
            flush();
            section = line.fromFirstOccurrenceOf ("[", false, false).upToLastOccurrenceOf ("]", false, false);
        }
        else if (line.containsChar ('='))
            values[line.upToFirstOccurrenceOf ("=", false, false).trim()] = line.fromFirstOccurrenceOf ("=", false, false);
    flush();
    s.tracks.push_back (std::move (t));
    return s;
}

//==============================================================================
/** OpenUtau 의 YAML 에 드는 만큼만: 들여쓰기로 된 묶음과 목록, 한 줄짜리 값. { … } · [ … ] 는 글자 그대로 둔다. */
struct Yaml
{
    struct Line { int indent = 0; juce::String text; };
    std::vector<Line> lines;
    size_t at = 0;

    explicit Yaml (const juce::String& text)
    {
        for (const auto& l : juce::StringArray::fromLines (text))
        {
            const auto body = l.trimStart();
            if (body.isNotEmpty() && ! body.startsWithChar ('#') && ! body.startsWith ("---"))
                lines.push_back ({ l.length() - body.length(), body.trimEnd() });
        }
    }

    static juce::var scalar (juce::String v)
    {
        v = v.trim();
        if (v.length() >= 2 && ((v.startsWithChar ('"') && v.endsWithChar ('"')) || (v.startsWithChar ('\'') && v.endsWithChar ('\''))))
        {
            const auto twice = v.startsWithChar ('\'');
            v = v.substring (1, v.length() - 1);
            v = twice ? v.replace ("''", "'") : v.replace ("\\\"", "\"").replace ("\\\\", "\\");
        }
        return v;
    }

    /** "이름: 값" 의 쌍점 자리 (따옴표 안의 것은 아니다). 없으면 -1 */
    static int colon (const juce::String& t)
    {
        juce::juce_wchar quote = 0;
        for (int i = 0; i < t.length(); ++i)
        {
            const auto c = t[i];
            if (quote != 0)
                quote = c == quote ? 0 : quote;
            else if (c == '"' || c == '\'')
                quote = c;
            else if (c == ':' && (i + 1 == t.length() || t[i + 1] == ' '))
                return i;
        }
        return -1;
    }

    juce::var block (int indent)
    {
        if (at >= lines.size())
            return {};
        const auto isItem = [this] (size_t i) { return lines[i].text == "-" || lines[i].text.startsWith ("- "); };
        if (isItem (at))
        {
            juce::Array<juce::var> list;
            while (at < lines.size() && lines[at].indent == indent && isItem (at))
            {
                auto& l = lines[at];
                const auto rest = l.text.substring (1).trimStart();
                if (rest.isEmpty())
                {
                    ++at;
                    list.add (at < lines.size() && lines[at].indent > indent ? block (lines[at].indent) : juce::var());
                }
                else if (! rest.startsWithChar ('{') && ! rest.startsWithChar ('[') && ! rest.startsWithChar ('"') && ! rest.startsWithChar ('\'') && colon (rest) > 0)
                {
                    // "- 이름: 값" 은 그 자리에서 시작하는 묶음이다
                    l.indent += l.text.length() - rest.length();
                    l.text = rest;
                    list.add (block (l.indent));
                }
                else
                {
                    ++at;
                    list.add (scalar (rest));
                }
                while (at < lines.size() && lines[at].indent > indent) // 모르는 것 (여러 줄 글)
                    ++at;
            }
            return list;
        }
        auto* map = new juce::DynamicObject();
        juce::var out (map);
        while (at < lines.size() && lines[at].indent == indent && ! isItem (at))
        {
            const auto text = lines[at].text;
            const auto c = colon (text);
            ++at;
            if (c < 0)
                continue;
            const auto key = scalar (text.substring (0, c)).toString();
            const auto value = text.substring (c + 1).trim();
            juce::var v = scalar (value);
            if (value.isEmpty() && at < lines.size() && (lines[at].indent > indent || (lines[at].indent == indent && isItem (at))))
                v = block (lines[at].indent);
            while (at < lines.size() && lines[at].indent > indent)
                ++at;
            if (juce::Identifier::isValidIdentifier (key))
                map->setProperty (key, v);
        }
        return out;
    }
};

std::optional<Song> readUstx (const juce::File& f)
{
    const auto data = bytesOf (f);
    Yaml yaml (juce::String::fromUTF8 (static_cast<const char*> (data.getData()), (int) data.getSize()).trimCharactersAtStart (juce::String::charToString (0xfeff)));
    if (yaml.lines.empty())
        return {};
    const auto top = yaml.block (yaml.lines.front().indent);
    if (! top["voice_parts"].isArray())
        return {};
    Song s;
    s.kind = "OpenUtau";
    const auto ticks = juce::jmax (1.0, (double) top["resolution"].toString().getDoubleValue() > 0 ? top["resolution"].toString().getDoubleValue() : 480.0);
    if (auto* tempos = top["tempos"].getArray())
        for (const auto& t : *tempos)
            s.tempos.push_back ({ t["position"].toString().getDoubleValue() / ticks, t["bpm"].toString().getDoubleValue() });
    else if (const auto bpm = top["bpm"].toString().getDoubleValue(); bpm > 0)
        s.tempos.push_back ({ 0, bpm });
    if (auto* meters = top["time_signatures"].getArray())
    {
        double beat = 0;
        int bar = 0, n = 4, d = 4;
        for (const auto& m : *meters)
        {
            const auto here = m["bar_position"].toString().getIntValue();
            beat += (here - bar) * n * 4.0 / d;
            bar = here;
            n = juce::jmax (1, m["beat_per_bar"].toString().getIntValue());
            d = juce::jmax (1, m["beat_unit"].toString().getIntValue());
            s.meters.push_back ({ beat, n, d });
        }
    }
    else if (const auto n = top["beat_per_bar"].toString().getIntValue(); n > 0)
        s.meters.push_back ({ 0, n, juce::jmax (1, top["beat_unit"].toString().getIntValue()) });
    if (auto* tracks = top["tracks"].getArray())
        for (const auto& t : *tracks)
        {
            Track track;
            track.name = t["track_name"].toString();
            track.muted = t["mute"].toString() == "true";
            s.tracks.push_back (std::move (track));
        }
    for (const auto& p : *top["voice_parts"].getArray())
    {
        const auto index = juce::jmax (0, p["track_no"].toString().getIntValue());
        while ((int) s.tracks.size() <= index)
            s.tracks.push_back ({});
        auto& track = s.tracks[(size_t) index];
        if (track.name.isEmpty())
            track.name = p["name"].toString();
        const auto from = p["position"].toString().getDoubleValue();
        if (auto* notes = p["notes"].getArray())
            for (const auto& n : *notes)
                track.notes.push_back ({ (from + n["position"].toString().getDoubleValue()) / ticks, n["duration"].toString().getDoubleValue() / ticks, n["tone"].toString().getIntValue(), 100,
                                         lyricFrom (n["lyric"].toString()) });
    }
    return s;
}

//==============================================================================
/** 보컬로이드 3 · 4: XML. 앞에 빈 마디(preMeasure)가 있다 */
std::optional<Song> readVsqx (const juce::File& f)
{
    const auto xml = juce::parseXML (f);
    if (xml == nullptr || ! xml->getTagName().startsWithIgnoreCase ("vsq"))
        return {};
    const auto old = xml->hasTagName ("vsq3");
    const auto* master = xml->getChildByName ("masterTrack");
    if (master == nullptr)
        return {};
    const auto number = [] (const juce::XmlElement& e, const char* tag) { return e.getChildElementAllSubText (tag, {}).getDoubleValue(); };
    const auto ticks = juce::jmax (1.0, number (*master, "resolution"));
    Song s;
    s.kind = "Vocaloid";
    const auto pre = (int) number (*master, "preMeasure");
    double beat = 0, preBeats = pre * 4.0;
    int bar = 0, n = 4, d = 4;
    for (auto* e : master->getChildWithTagNameIterator ("timeSig"))
    {
        const auto here = (int) number (*e, old ? "posMes" : "m");
        beat += (here - bar) * n * 4.0 / d;
        bar = here;
        n = juce::jmax (1, (int) number (*e, old ? "nume" : "nu"));
        d = juce::jmax (1, (int) number (*e, old ? "denomi" : "de"));
        s.meters.push_back ({ beat, n, d });
        if (here <= pre)
            preBeats = beat + (pre - here) * n * 4.0 / d;
    }
    for (auto* e : master->getChildWithTagNameIterator ("tempo"))
        s.tempos.push_back ({ number (*e, old ? "posTick" : "t") / ticks, number (*e, old ? "bpm" : "v") / 100.0 });
    for (auto* e : xml->getChildWithTagNameIterator ("vsTrack"))
    {
        Track track;
        track.name = e->getChildElementAllSubText (old ? "trackName" : "name", {}).trim();
        for (auto* part : e->getChildWithTagNameIterator (old ? "musicalPart" : "vsPart"))
        {
            const auto from = number (*part, old ? "posTick" : "t");
            for (auto* note : part->getChildWithTagNameIterator ("note"))
                track.notes.push_back ({ (from + number (*note, old ? "posTick" : "t")) / ticks, number (*note, old ? "durTick" : "dur") / ticks, (int) number (*note, old ? "noteNum" : "n"),
                                         juce::jlimit (1, 127, (int) number (*note, old ? "velocity" : "v") + 36), lyricFrom (note->getChildElementAllSubText (old ? "lyric" : "y", {})) });
        }
        s.tracks.push_back (std::move (track));
    }
    pull (s, preBeats);
    return s;
}

/** 보컬로이드 5 · 6: zip 안의 JSON */
std::optional<Song> readVpr (const juce::File& f)
{
    const auto data = entryOf (f, "sequence.json");
    const auto top = juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (data.getData()), (int) data.getSize()));
    if (! top["tracks"].isArray())
        return {};
    Song s;
    s.kind = "Vocaloid";
    constexpr double ticks = 480.0;
    const auto master = top["masterTrack"];
    if ((bool) master["tempo"]["global"]["isEnabled"])
        s.tempos.push_back ({ 0, (double) master["tempo"]["global"]["value"] / 100.0 });
    else if (auto* events = master["tempo"]["events"].getArray())
        for (const auto& e : *events)
            s.tempos.push_back ({ (double) e["pos"] / ticks, (double) e["value"] / 100.0 });
    if (auto* events = master["timeSig"]["events"].getArray())
    {
        double beat = 0;
        int bar = 0, n = 4, d = 4;
        for (const auto& e : *events)
        {
            beat += ((int) e["bar"] - bar) * n * 4.0 / d;
            bar = (int) e["bar"];
            n = juce::jmax (1, (int) e["numer"]);
            d = juce::jmax (1, (int) e["denom"]);
            s.meters.push_back ({ beat, n, d });
        }
    }
    for (const auto& t : *top["tracks"].getArray())
    {
        Track track;
        track.name = t["name"].toString();
        track.muted = (bool) t["isMuted"];
        if (auto* parts = t["parts"].getArray())
            for (const auto& p : *parts)
                if (auto* notes = p["notes"].getArray())
                    for (const auto& n : *notes)
                        track.notes.push_back ({ ((double) p["pos"] + (double) n["pos"]) / ticks, (double) n["duration"] / ticks, (int) n["number"],
                                                 juce::jlimit (1, 127, (int) n["velocity"] + 36), lyricFrom (n["lyric"].toString()) });
        s.tracks.push_back (std::move (track));
    }
    return s;
}

//==============================================================================
/** Synthesizer V: 끝에 0 이 붙은 JSON. 한 박 = 705600000. 트랙은 제 음들(mainGroup)과, 이름표로 가리키는 묶음(library)들 */
std::optional<Song> readSvp (const juce::File& f)
{
    const auto data = bytesOf (f);
    auto size = data.getSize();
    while (size > 0 && static_cast<const char*> (data.getData())[size - 1] == 0)
        --size;
    const auto top = juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (data.getData()), (int) size));
    if (! top["tracks"].isArray())
        return {};
    constexpr double blicks = 705600000.0;
    Song s;
    s.kind = "Synthesizer V";
    if (auto* tempos = top["time"]["tempo"].getArray())
        for (const auto& t : *tempos)
            s.tempos.push_back ({ (double) t["position"] / blicks, (double) t["bpm"] });
    if (auto* meters = top["time"]["meter"].getArray())
    {
        double beat = 0;
        int bar = 0, n = 4, d = 4;
        for (const auto& m : *meters)
        {
            beat += ((int) m["index"] - bar) * n * 4.0 / d;
            bar = (int) m["index"];
            n = juce::jmax (1, (int) m["numerator"]);
            d = juce::jmax (1, (int) m["denominator"]);
            s.meters.push_back ({ beat, n, d });
        }
    }
    std::map<juce::String, juce::var> library;
    if (auto* groups = top["library"].getArray())
        for (const auto& g : *groups)
            library[g["uuid"].toString()] = g;
    for (const auto& t : *top["tracks"].getArray())
    {
        Track track;
        track.name = t["name"].toString();
        track.muted = (bool) t["mixer"]["mute"];
        const auto add = [&track] (const juce::var& group, const juce::var& reference)
        {
            if ((bool) reference["isInstrumental"])
                return;
            const auto shift = (double) reference["blickOffset"];
            const auto up = (int) reference["pitchOffset"];
            if (auto* notes = group["notes"].getArray())
                for (const auto& n : *notes)
                    track.notes.push_back ({ ((double) n["onset"] + shift) / blicks, (double) n["duration"] / blicks, (int) n["pitch"] + up, 100, lyricFrom (n["lyrics"].toString()) });
        };
        add (t["mainGroup"], t["mainRef"]);
        if (auto* groups = t["groups"].getArray())
            for (const auto& g : *groups)
                if (const auto known = library.find (g["groupID"].toString()); known != library.end())
                    add (known->second, g);
        s.tracks.push_back (std::move (track));
    }
    return s;
}

//==============================================================================
/** 악보 (MusicXML, partwise): 파트마다 트랙 하나. 붙임줄은 한 음으로 잇고, 이조 악기는 들리는 음으로 */
std::optional<Song> readMusicXml (const juce::File& f)
{
    std::unique_ptr<juce::XmlElement> xml;
    if (f.hasFileExtension ("mxl"))
    {
        const auto container = juce::parseXML (entryOf (f, "META-INF/container.xml").toString());
        juce::String path;
        if (container != nullptr)
            if (auto* roots = container->getChildByName ("rootfiles"))
                if (auto* first = roots->getChildByName ("rootfile"))
                    path = first->getStringAttribute ("full-path");
        const auto data = path.isNotEmpty() ? entryOf (f, path) : juce::MemoryBlock();
        xml = juce::parseXML (juce::String::fromUTF8 (static_cast<const char*> (data.getData()), (int) data.getSize()));
    }
    else
        xml = juce::parseXML (f);
    if (xml == nullptr || ! xml->hasTagName ("score-partwise"))
        return {};
    std::map<juce::String, juce::String> names;
    if (auto* list = xml->getChildByName ("part-list"))
        for (auto* p : list->getChildWithTagNameIterator ("score-part"))
            names[p->getStringAttribute ("id")] = p->getChildElementAllSubText ("part-name", {}).trim();

    Song s;
    s.kind = "MusicXML";
    auto first = true;
    for (auto* part : xml->getChildWithTagNameIterator ("part"))
    {
        Track track;
        track.name = names[part->getStringAttribute ("id")];
        double barStart = 0, divisions = 1;
        int transpose = 0, top = 4, bottom = 4;
        std::map<juce::String, size_t> held; // 붙임줄로 이어지는 중인 음 (성부 + 음높이)
        auto lyrics = 0;
        for (auto* bar : part->getChildWithTagNameIterator ("measure"))
        {
            double at = 0, reached = 0, chordAt = 0;
            for (auto* e : bar->getChildIterator())
            {
                const auto length = e->getChildElementAllSubText ("duration", "0").getDoubleValue() / divisions;
                const auto tempo = [&] (const juce::XmlElement* sound)
                {
                    if (first && sound != nullptr && sound->hasAttribute ("tempo"))
                        s.tempos.push_back ({ barStart + at, sound->getDoubleAttribute ("tempo") });
                };
                if (e->hasTagName ("attributes"))
                {
                    if (const auto v = e->getChildElementAllSubText ("divisions", {}).getDoubleValue(); v > 0)
                        divisions = v;
                    if (auto* t = e->getChildByName ("transpose"))
                        transpose = t->getChildElementAllSubText ("chromatic", "0").getIntValue() + 12 * t->getChildElementAllSubText ("octave-change", "0").getIntValue();
                    if (auto* t = e->getChildByName ("time"))
                    {
                        top = juce::jlimit (1, 32, t->getChildElementAllSubText ("beats", "4").getIntValue());
                        bottom = juce::jlimit (1, 32, t->getChildElementAllSubText ("beat-type", "4").getIntValue());
                        if (first)
                            s.meters.push_back ({ barStart, top, bottom });
                    }
                }
                else if (e->hasTagName ("sound"))
                    tempo (e);
                else if (e->hasTagName ("direction"))
                    tempo (e->getChildByName ("sound"));
                else if (e->hasTagName ("backup"))
                    at = juce::jmax (0.0, at - length);
                else if (e->hasTagName ("forward"))
                    at += length;
                else if (e->hasTagName ("note") && e->getChildByName ("grace") == nullptr)
                {
                    const auto chord = e->getChildByName ("chord") != nullptr;
                    const auto from = chord ? chordAt : at;
                    if (! chord)
                    {
                        chordAt = at;
                        at += length;
                    }
                    if (auto* p = e->getChildByName ("pitch"))
                    {
                        static const juce::String steps ("C D EF G A B");
                        const auto pitch = 12 * (p->getChildElementAllSubText ("octave", "4").getIntValue() + 1) + steps.indexOfChar (p->getChildElementAllSubText ("step", "C")[0])
                                           + juce::roundToInt (p->getChildElementAllSubText ("alter", "0").getDoubleValue()) + transpose;
                        const auto key = e->getChildElementAllSubText ("voice", "1") + "/" + juce::String (pitch);
                        auto starts = false, stops = false;
                        for (auto* tie : e->getChildWithTagNameIterator ("tie"))
                            (tie->getStringAttribute ("type") == "start" ? starts : stops) = true;
                        if (const auto known = held.find (key); stops && known != held.end())
                            track.notes[known->second].length = barStart + from + length - track.notes[known->second].beat;
                        else
                        {
                            juce::String word;
                            for (auto* l : e->getChildWithTagNameIterator ("lyric"))
                                if (l->getStringAttribute ("number", "1") == "1")
                                    word = l->getChildElementAllSubText ("text", {}).trim();
                            lyrics += word.isNotEmpty() ? 1 : 0;
                            held[key] = track.notes.size();
                            track.notes.push_back ({ barStart + from, length, juce::jlimit (0, 127, pitch), 100, word.isNotEmpty() ? lyricFrom (word) : juce::String() });
                        }
                        if (! starts)
                            held.erase (key);
                    }
                }
                reached = juce::jmax (reached, at);
            }
            barStart += reached > 0 ? reached : top * 4.0 / bottom;
        }
        track.sings = lyrics > 0;
        if (track.sings) // 가사가 없는 음은 앞 음절을 이어 부른다
            for (auto& n : track.notes)
                if (n.lyric.isEmpty())
                    n.lyric = u8 ("ー");
        s.tracks.push_back (std::move (track));
        first = false;
    }
    return s;
}

//==============================================================================
/** CeVIO 와 VoiSona 의 노래 하나 (Tempo · Beat · Score): 파일의 꼴은 달라도 속은 같다. 한 박 = 960, 도 = 0 … 시 = 11 */
void readSong (const juce::ValueTree& from, Song& s, Track& track)
{
    constexpr double ticks = 960.0;
    if (s.tempos.empty())
        for (const auto& e : from.getChildWithName ("Tempo"))
            s.tempos.push_back ({ (double) e["Clock"] / ticks, (double) e["Tempo"] });
    if (s.meters.empty())
        for (const auto& e : from.getChildWithName ("Beat"))
            s.meters.push_back ({ (double) e["Clock"] / ticks, juce::jmax (1, (int) e["Beats"]), juce::jmax (1, (int) e["BeatType"]) });
    for (const auto& n : from.getChildWithName ("Score"))
        if (n.hasType ("Note"))
            track.notes.push_back ({ (double) n["Clock"] / ticks, (double) n["Duration"] / ticks, ((int) n["PitchOctave"] + 1) * 12 + (int) n["PitchStep"], 100, lyricFrom (n["Lyric"].toString()) });
}

/** VoiSona: 이름 붙은 나무(juce::ValueTree)를 그대로 적은 파일. 트랙마다 노래 엔진의 상태가 또 하나의 나무로 들어 있다 */
std::optional<Song> readTssln (const juce::File& f)
{
    const auto data = bytesOf (f);
    if (! juce::String::fromUTF8 (static_cast<const char*> (data.getData()), (int) juce::jmin (data.getSize(), (size_t) 10)).startsWith ("TSSolution"))
        return {};
    const auto top = juce::ValueTree::readFromData (data.getData(), data.getSize());
    Song s;
    s.kind = "VoiSona";
    for (const auto& t : top.getChildWithName ("Tracks"))
    {
        const auto* state = t["PluginData"].getBinaryData();
        if ((int) t["Type"] != 0 || state == nullptr) // 0 = 노래
            continue;
        // 플러그인으로 쓴 것은 앞에 머리말이 붙는다: 나무의 이름이 나오는 데부터 읽는다
        const std::string_view all (static_cast<const char*> (state->getData()), state->getSize());
        const auto at = all.find ("StateInformation");
        if (at == std::string_view::npos)
            continue;
        Track track;
        track.name = t["Name"].toString();
        readSong (juce::ValueTree::readFromData (all.data() + at, all.size() - at).getChildWithName ("Song"), s, track);
        s.tracks.push_back (std::move (track));
    }
    return s;
}

/** CeVIO: XML. 트랙(Unit)의 이름은 묶음(Group)에 있고, 곡은 빈 마디 하나 뒤에서 시작한다 */
std::optional<Song> readCcs (const juce::File& f)
{
    const auto xml = juce::parseXML (f);
    const auto* sequence = xml != nullptr && xml->hasTagName ("Scenario") ? xml->getChildByName ("Sequence") : nullptr;
    const auto* scene = sequence != nullptr ? sequence->getChildByName ("Scene") : nullptr;
    const auto* units = scene != nullptr ? scene->getChildByName ("Units") : nullptr;
    if (units == nullptr)
        return {};
    Song s;
    s.kind = "CeVIO";
    for (auto* unit : units->getChildWithTagNameIterator ("Unit"))
    {
        const auto* song = unit->getChildByName ("Song");
        if (unit->getStringAttribute ("Category") != "SingerSong" || song == nullptr)
            continue;
        Track track;
        if (const auto* groups = scene->getChildByName ("Groups"))
            if (const auto* group = groups->getChildByAttribute ("Id", unit->getStringAttribute ("Group")))
            {
                track.name = group->getStringAttribute ("Name");
                track.muted = group->getBoolAttribute ("IsMuted");
            }
        readSong (juce::ValueTree::fromXml (*song), s, track);
        s.tracks.push_back (std::move (track));
    }
    // 첫 마디가 정말 비어 있을 때만 당긴다
    const auto bar = s.meters.empty() ? 4.0 : s.meters.front().top * 4.0 / s.meters.front().bottom;
    auto first = 1.0e9;
    for (const auto& t : s.tracks)
        for (const auto& n : t.notes)
            first = juce::jmin (first, n.beat);
    if (first >= bar - 1.0e-6 && first < 1.0e9)
        pull (s, bar);
    return s;
}
} // namespace

//==============================================================================
juce::StringArray extensions() { return { ".ust", ".ustx", ".vsqx", ".vpr", ".svp", ".tssln", ".ccs", ".musicxml", ".mxl" }; }
bool canRead (const juce::String& extension) { return extensions().contains (extension.toLowerCase()); }

juce::String lyricFrom (const juce::String& written)
{
    auto t = written.trim();
    if (t == "-" || t.startsWithChar ('+') || t == u8 ("ー") || t == u8 ("〜") || t == "~" || t == "*")
        return u8 ("ー");
    if (t.equalsIgnoreCase ("R") || t.equalsIgnoreCase ("br") || t.equalsIgnoreCase ("sil") || t.equalsIgnoreCase ("pau") || t == u8 ("息") || t == u8 ("・"))
        return u8 ("っ");
    // 연속음 별칭 "a か" · "- か": 앞은 앞 음의 모음이다
    if (const auto space = t.indexOfAnyOf (" 　"); space == 1 || (space == 2 && t.startsWithChar ('*')))
        t = t.substring (space + 1).trim();
    // 발음 기호를 함께 적은 것 "か[k a]", 뒤에 붙은 음높이 · 표정 표시 "か_C4" · "か↑"
    if (const auto bracket = t.indexOfChar ('['); bracket > 0)
        t = t.substring (0, bracket);
    if (const auto under = t.indexOfChar ('_'); under > 0)
        t = t.substring (0, under);
    return t.trimCharactersAtStart (u8 ("※$＄")).trimCharactersAtEnd (u8 ("↑↓'’\"?!,.・、。※$＄")).trim(); // ※ · $ · ’: CeVIO 의 창법 표시
}

std::optional<Song> read (const juce::File& f, juce::String& error)
{
    const auto ext = f.getFileExtension().toLowerCase();
    std::optional<Song> song;
    if (ext == ".ust")
        song = readUst (f);
    else if (ext == ".ustx")
        song = readUstx (f);
    else if (ext == ".vsqx")
        song = readVsqx (f);
    else if (ext == ".vpr")
        song = readVpr (f);
    else if (ext == ".svp")
        song = readSvp (f);
    else if (ext == ".tssln")
        song = readTssln (f);
    else if (ext == ".ccs")
        song = readCcs (f);
    else if (ext == ".musicxml" || ext == ".mxl")
        song = readMusicXml (f);
    if (! song.has_value())
    {
        error = u8 ("이 파일의 음과 가사를 읽지 못했어요");
        return {};
    }
    for (auto& t : song->tracks)
    {
        t.notes.erase (std::remove_if (t.notes.begin(), t.notes.end(), [] (const Note& n) { return n.length < 1.0e-4 || n.beat < -1.0e-6 || n.pitch < 0 || n.pitch > 127; }), t.notes.end());
        std::stable_sort (t.notes.begin(), t.notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
    }
    song->tracks.erase (std::remove_if (song->tracks.begin(), song->tracks.end(), [] (const Track& t) { return t.notes.empty(); }), song->tracks.end());
    song->tempos.erase (std::remove_if (song->tempos.begin(), song->tempos.end(), [] (const Tempo& t) { return t.bpm < 20.0 || t.bpm > 400.0; }), song->tempos.end());
    if (song->tracks.empty())
    {
        error = u8 ("이 파일에는 음이 없어요");
        return {};
    }
    return song;
}
} // namespace pd::scorefile

//==============================================================================
namespace pd
{
int Session::importScore (const scorefile::Song& song, double atBeat, juce::String& report)
{
    PD_PERF ("session.importScore");
    const auto empty = isBlank();
    int made = 0, sung = 0, words = 0;
    batch ("Import score", [&]
    {
        if (empty && atBeat < 1.0e-6)
        {
            auto& ts = edit_->tempoSequence;
            if (! song.tempos.empty())
            {
                setBpm (song.tempos.front().bpm);
                for (size_t i = 1; i < song.tempos.size(); ++i)
                    if (song.tempos[i].beat > song.tempos[i - 1].beat + 1.0e-6)
                        ts.insertTempo (te::BeatPosition::fromBeats (song.tempos[i].beat), song.tempos[i].bpm, 1.0f);
            }
            if (! song.meters.empty())
            {
                for (int i = (int) timeSignatures().size(); --i >= 1;)
                    removeTimeSignature (i);
                setTimeSignatureAt (0, song.meters.front().top, song.meters.front().bottom);
                for (size_t i = 1; i < song.meters.size(); ++i)
                    addTimeSignature (song.meters[i].beat + 0.01, song.meters[i].top, song.meters[i].bottom);
            }
        }
        for (const auto& t : song.tracks)
        {
            const auto name = t.name.isNotEmpty() ? t.name : juce::String::fromUTF8 (t.sings ? "노래" : "악보");
            auto* track = t.sings ? addBuiltInTrack ("pulse-voice", name) : addSoundTrack ("grand", name);
            if (track == nullptr)
                continue;
            const auto last = std::max_element (t.notes.begin(), t.notes.end(), [] (const auto& a, const auto& b) { return a.beat + a.length < b.beat + b.length; });
            const auto from = floorToBar (atBeat + t.notes.front().beat), to = ceilToBar (atBeat + last->beat + last->length);
            auto* clip = createClip (*track, from, juce::jmax (1.0, to - from));
            if (clip == nullptr)
                continue;
            for (const auto& n : t.notes)
                if (auto* note = clip->getSequence().addNote (n.pitch, te::BeatPosition::fromBeats (atBeat + n.beat - from), te::BeatDuration::fromBeats (n.length), n.velocity, 0, &undoManager()))
                    if (n.lyric.isNotEmpty())
                    {
                        voicescore::set (*note, n.lyric, &undoManager());
                        ++words;
                    }
            if (t.muted)
                setMute (*track, true);
            sung += t.sings ? 1 : 0;
            ++made;
        }
    });
    report = juce::String (made) + juce::String::fromUTF8 ("개 트랙을 가져왔어요 (") + song.kind + ")"
             + (sung > 0 ? juce::String::fromUTF8 (" · 가사 ") + juce::String (words) + juce::String::fromUTF8 ("개") : juce::String());
    return made;
}
} // namespace pd
