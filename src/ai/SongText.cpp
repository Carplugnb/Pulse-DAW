#include "SongText.h"
#include <algorithm>
#include <map>

namespace pd::ai::text
{

namespace
{
    constexpr double close = 1.0e-4;

    /** 사람과 AI 가 적는 1.333 · 0.67 을 셋잇단음 자리로. 일부러 어긋나게 둔 자리(사람이 친 것)는 건드리지 않는다. */
    double tidy (double beats)
    {
        const auto nearest = std::round (beats * 48.0) / 48.0;
        return std::abs (nearest - beats) < 0.0045 ? nearest : beats;
    }

    juce::String line (int n) { return "Line " + juce::String (n) + ": "; }

    struct Drum { int note; const char* name; std::vector<const char*> also; };
    const std::vector<Drum>& drums()
    {
        static const std::vector<Drum> list {
            { 36, "kick", { "bd", "bass drum", "bassdrum", "kick1" } },
            { 35, "kick2", {} },
            { 38, "snare", { "sd", "sn", "snare1" } },
            { 40, "snare2", {} },
            { 39, "clap", { "cp", "claps", "handclap" } },
            { 37, "rim", { "rimshot", "sidestick", "side stick", "stick" } },
            { 42, "hat", { "hh", "hihat", "hi-hat", "closed hat", "closedhat", "ch", "chh" } },
            { 46, "openhat", { "oh", "open hat", "ohh", "open hihat", "open hi-hat" } },
            { 44, "pedalhat", { "ph", "pedal hat", "foot hat" } },
            { 49, "crash", { "cr", "crash1" } },
            { 57, "crash2", {} },
            { 51, "ride", { "rd", "ride1" } },
            { 59, "ride2", {} },
            { 53, "ridebell", { "ride bell", "bell" } },
            { 52, "china", {} },
            { 55, "splash", {} },
            { 50, "tom1", { "hightom", "high tom", "ht" } },
            { 48, "tom2", { "himidtom", "hi-mid tom" } },
            { 47, "tom3", { "midtom", "mid tom", "mt", "tom" } },
            { 45, "tom4", { "lowtom", "low tom", "lt" } },
            { 43, "floortom", { "floor tom", "ft", "tom5" } },
            { 41, "floortom2", { "tom6" } },
            { 54, "tambourine", { "tamb" } },
            { 56, "cowbell", { "cb" } },
            { 70, "shaker", { "maracas", "sh" } },
            { 82, "shaker2", {} },
            { 69, "cabasa", {} },
            { 60, "bongohigh", { "bongo", "high bongo" } },
            { 61, "bongolow", { "low bongo" } },
            { 62, "congamute", { "mute conga" } },
            { 63, "congahigh", { "conga", "open conga" } },
            { 64, "congalow", { "low conga" } },
            { 65, "timbalehigh", { "timbale" } },
            { 66, "timbalelow", {} },
            { 67, "agogohigh", { "agogo" } },
            { 68, "agogolow", {} },
            { 75, "claves", { "clave" } },
            { 76, "woodblockhigh", { "woodblock" } },
            { 77, "woodblocklow", {} },
            { 80, "trianglemute", {} },
            { 81, "triangle", {} },
            { 83, "sleighbell", { "jingle bell", "jingle" } },
            { 84, "windchime", { "chimes" } } };
        return list;
    }

    int velocityOf (juce::juce_wchar c)
    {
        switch (c)
        {
            case 'X': return 120;
            case 'x': return 100;
            case 'o': return 72;
            case ',': return 45;
            default: break;
        }
        return c >= '1' && c <= '9' ? juce::roundToInt ((double) (c - '0') * 127.0 / 9.0) : 0;
    }

    char stepFor (int velocity) { return velocity >= 112 ? 'X' : velocity >= 86 ? 'x' : velocity >= 58 ? 'o' : ','; }

    /** 길이: 1 · 0.5 · 1/2 */
    std::optional<double> readLength (const juce::String& s)
    {
        const auto t = s.trim();
        if (t.isEmpty() || ! t.containsOnly ("0123456789./"))
            return {};
        auto v = t.getDoubleValue();
        if (t.containsChar ('/'))
        {
            const auto below = t.fromFirstOccurrenceOf ("/", false, false).getDoubleValue();
            if (below <= 0.0)
                return {};
            v = t.upToFirstOccurrenceOf ("/", false, false).getDoubleValue() / below;
        }
        v = tidy (v);
        return v > 0.0 && v <= 4096.0 ? std::optional<double> (v) : std::nullopt;
    }

    std::optional<std::vector<int>> readChord (const juce::String& s)
    {
        std::vector<int> out;
        for (const auto& part : juce::StringArray::fromTokens (s, "+", {}))
        {
            const auto p = readPitch (part);
            if (! p.has_value())
                return {};
            if (std::find (out.begin(), out.end(), *p) == out.end())
                out.push_back (*p);
        }
        return out.empty() ? std::nullopt : std::optional<std::vector<int>> (out);
    }

    juce::String pitchHelp (const juce::String& given)
    {
        return "can't read the pitch \"" + given + "\". Write a name with its octave (C4 is middle C; F#3, Bb2), a MIDI number, or a drum name (kick, snare, hat ...). Join a chord with + (C4+E4+G4).";
    }

    /** 마디 선이 아닌 자리에 | 가 있으면 할 말 */
    juce::String barHelp (const BarMap& map, double at, double start)
    {
        const auto bar = map.barAt (at + close);
        const auto from = juce::jmax (start, map.barStart (bar));
        return "the bar line falls at " + position (map, at) + ", not at the end of a bar. Bar " + juce::String (bar + 1) + " needs "
               + number (map.barStart (bar + 1) - from) + " quarter notes, but " + number (at - from) + " are written.";
    }

    bool onBarLine (const BarMap& map, double beat) { return std::abs (map.roundToBar (beat) - beat) < 1.0e-3; }
}

juce::String number (double v, int places)
{
    auto s = juce::String (v, places);
    if (s.containsChar ('.'))
        s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    return s == "-0" ? "0" : s;
}

juce::String position (const BarMap& map, double beat)
{
    beat = juce::jmax (0.0, beat);
    auto bar = map.barAt (beat + close);
    const auto inBar = juce::jmax (0.0, beat - map.barStart (bar));
    return juce::String (bar + 1) + ":" + number (1.0 + inBar / map.unitAt (map.barStart (bar)));
}

std::optional<double> readPosition (const BarMap& map, const juce::String& given, double songEnd)
{
    const auto s = given.trim().toLowerCase();
    if (s == "start")
        return 0.0;
    if (s == "end" && songEnd >= 0.0)
        return songEnd;
    if (s.isEmpty() || ! s.containsOnly ("0123456789.:"))
        return {};

    double bar = 0.0, beat = 1.0;
    if (s.containsChar (':'))
    {
        const auto barText = s.upToFirstOccurrenceOf (":", false, false), beatText = s.fromFirstOccurrenceOf (":", false, false);
        if (barText.isEmpty() || beatText.isEmpty() || ! barText.containsOnly ("0123456789") || beatText.containsChar (':'))
            return {};
        bar = barText.getDoubleValue();
        beat = beatText.getDoubleValue();
    }
    else
    {
        const auto parts = juce::StringArray::fromTokens (s, ".", {});
        if (parts.size() == 1)
            bar = s.getDoubleValue();
        else if (parts.size() == 3) // 화면 표기: 마디.박.분할
        {
            bar = parts[0].getDoubleValue();
            beat = parts[1].getDoubleValue() + (parts[2].getDoubleValue() - 1.0) / 4.0;
        }
        else
            return {}; // 5.5 는 다섯째 마디의 가운데인지 다섯째 박인지 알 수 없다
    }
    if (bar < 1.0 || beat < 1.0 || bar > 100000.0)
        return {};
    const auto start = map.barStart ((int) bar - 1);
    return start + tidy ((beat - 1.0) * map.unitAt (start));
}

juce::String positionHelp (const juce::String& given)
{
    return "Can't read the position \"" + given + "\". Write bar:beat, counted from 1: \"5:1\" is the start of bar 5, \"5:3.5\" is halfway through its third beat.";
}

//==============================================================================
juce::String pitchName (int pitch, bool flats)
{
    static const char* const sharps[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* const flatNames[] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    pitch = juce::jlimit (0, 127, pitch);
    return juce::String ((flats ? flatNames : sharps)[pitch % 12]) + juce::String (pitch / 12 - 1);
}

juce::String drumName (int pitch)
{
    for (const auto& d : drums())
        if (d.note == pitch)
            return d.name;
    return {};
}

juce::String drumNames()
{
    juce::StringArray names;
    for (const auto& d : drums())
        names.add (d.name);
    return names.joinIntoString (", ");
}

std::optional<int> readPitch (const juce::String& given)
{
    const auto s = given.trim();
    if (s.isEmpty())
        return {};
    if (s.containsOnly ("0123456789"))
    {
        const auto n = s.getIntValue();
        return n <= 127 ? std::optional<int> (n) : std::nullopt;
    }
    const auto lower = s.toLowerCase();
    static const int white[] = { 9, 11, 0, 2, 4, 5, 7 }; // a … g
    if (const auto c = lower[0]; c >= 'a' && c <= 'g')
    {
        int i = 1, step = white[c - 'a'];
        for (; i < s.length(); ++i)
        {
            const auto a = s[i];
            if (a == '#' || a == (juce::juce_wchar) 0x266f)
                ++step;
            else if (a == 'b' || a == (juce::juce_wchar) 0x266d)
                --step;
            else
                break;
        }
        const auto octave = s.substring (i);
        if (octave.isNotEmpty() && octave.containsOnly ("-0123456789") && octave.substring (1).containsOnly ("0123456789") && octave != "-")
        {
            const auto n = (octave.getIntValue() + 1) * 12 + step;
            return n >= 0 && n <= 127 ? std::optional<int> (n) : std::nullopt;
        }
    }
    const auto plain = lower.replaceCharacter ('_', ' ');
    for (const auto& d : drums())
    {
        if (plain == d.name || plain.removeCharacters (" -") == d.name)
            return d.note;
        for (const auto* other : d.also)
            if (plain == other)
                return d.note;
    }
    return {};
}

//==============================================================================
Parsed readEvents (const BarMap& map, const juce::String& text)
{
    Parsed out;
    int lineNumber = 0;
    bool first = true;
    const auto lines = juce::StringArray::fromTokens (text.replace ("\r", ""), "\n;", "\"");
    for (const auto& raw : lines)
    {
        ++lineNumber;
        auto l = raw.trim();
        if (l.isEmpty() || l.startsWithChar ('/') || l.startsWith ("--"))
            continue;
        juce::String lyric;
        if (l.containsChar ('"'))
        {
            lyric = l.fromFirstOccurrenceOf ("\"", false, false).upToFirstOccurrenceOf ("\"", false, false).trim();
            l = l.upToFirstOccurrenceOf ("\"", false, false).trim();
        }
        auto parts = juce::StringArray::fromTokens (l, " \t,", {});
        parts.removeEmptyStrings();
        if (parts.size() < 2 || parts.size() > 4)
        {
            out.error = line (lineNumber) + "write \"position pitch length velocity\", for example \"5:1 C4 1 90\". Got \"" + raw.trim() + "\".";
            return out;
        }
        const auto at = readPosition (map, parts[0]);
        if (! at.has_value())
        {
            out.error = line (lineNumber) + positionHelp (parts[0]);
            return out;
        }
        const auto pitches = readChord (parts[1]);
        if (! pitches.has_value())
        {
            out.error = line (lineNumber) + pitchHelp (parts[1]);
            return out;
        }
        const auto length = parts.size() > 2 ? readLength (parts[2]) : std::optional<double> (0.25);
        if (! length.has_value())
        {
            out.error = line (lineNumber) + "can't read the length \"" + parts[2] + "\". Lengths are in quarter notes: 1, 0.5, 0.25, 1/3.";
            return out;
        }
        auto velocity = 100;
        if (parts.size() > 3)
        {
            velocity = parts[3].getIntValue();
            if (! parts[3].containsOnly ("0123456789") || velocity < 1 || velocity > 127)
            {
                out.error = line (lineNumber) + "the velocity must be 1 to 127, not \"" + parts[3] + "\".";
                return out;
            }
        }
        const auto top = *std::max_element (pitches->begin(), pitches->end());
        for (const auto p : *pitches)
            out.notes.push_back ({ *at, *length, p, velocity, p == top ? lyric : juce::String() });
        out.from = first ? *at : juce::jmin (out.from, *at);
        out.end = juce::jmax (out.end, *at + *length);
        first = false;
    }
    if (out.notes.empty())
        out.error = "No notes were given.";
    return out;
}

Parsed readPhrase (const BarMap& map, double from, const juce::String& text)
{
    Parsed out;
    out.from = from;
    auto at = from;
    double length = 1.0;
    int velocity = 100;
    auto tokens = juce::StringArray::fromTokens (text.replace ("|", " | "), " \t\r\n", {});
    tokens.removeEmptyStrings();
    int count = 0;
    std::vector<size_t> last; // 바로 앞의 음들 (~ 로 잇기)
    for (const auto& token : tokens)
    {
        ++count;
        if (token == "|")
        {
            if (! onBarLine (map, at))
            {
                out.error = "After item " + juce::String (count - 1) + " " + barHelp (map, at, from) + " Nothing was written.";
                return out;
            }
            continue;
        }
        auto body = token;
        if (body.containsChar ('@'))
        {
            const auto v = body.fromLastOccurrenceOf ("@", false, false);
            velocity = v.getIntValue();
            if (! v.containsOnly ("0123456789") || velocity < 1 || velocity > 127)
            {
                out.error = "\"" + token + "\": the number after @ is a velocity from 1 to 127.";
                return out;
            }
            body = body.upToLastOccurrenceOf ("@", false, false);
        }
        if (body.containsChar ('/'))
        {
            const auto l = readLength (body.fromFirstOccurrenceOf ("/", false, false));
            if (! l.has_value())
            {
                out.error = "\"" + token + "\": the number after / is a length in quarter notes (1, 0.5, 0.25).";
                return out;
            }
            length = *l;
            body = body.upToFirstOccurrenceOf ("/", false, false);
        }
        const auto lower = body.toLowerCase();
        if (lower == "r" || lower == "rest")
            last.clear();
        else if (lower == "~") // 앞 음을 이만큼 더 끈다
        {
            for (const auto i : last)
                out.notes[i].length += length;
        }
        else
        {
            const auto pitches = readChord (body);
            if (! pitches.has_value())
            {
                out.error = "Item " + juce::String (count) + ": " + pitchHelp (body);
                return out;
            }
            last.clear();
            for (const auto p : *pitches)
            {
                last.push_back (out.notes.size());
                out.notes.push_back ({ at, length, p, velocity, {} });
            }
        }
        at = tidy (at + length);
    }
    out.end = at;
    if (out.notes.empty())
        out.error = "The phrase has no notes.";
    return out;
}

Parsed readGrid (const BarMap& map, double from, double step, const juce::String& text)
{
    Parsed out;
    out.from = from;
    struct Lane { int pitch; std::vector<juce::juce_wchar> steps; juce::String name; };
    std::vector<Lane> lanes;
    size_t longest = 0;
    int lineNumber = 0;
    for (const auto& raw : juce::StringArray::fromTokens (text.replace ("\r", ""), "\n;", {}))
    {
        ++lineNumber;
        const auto l = raw.trim();
        if (l.isEmpty())
            continue;
        const auto name = l.upToFirstOccurrenceOf (":", false, false).trim();
        const auto pitch = readPitch (name);
        if (! l.containsChar (':') || ! pitch.has_value())
        {
            out.error = line (lineNumber) + "write \"name: x...x...\". " + (l.containsChar (':') ? pitchHelp (name) + " Drum names: " + drumNames() + "." : juce::String ("There is no colon in \"" + l + "\"."));
            return out;
        }
        Lane lane { *pitch, {}, name };
        for (const auto c : l.fromFirstOccurrenceOf (":", false, false))
        {
            if (c == ' ' || c == '\t')
                continue;
            if (c == '|')
            {
                const auto at = from + (double) lane.steps.size() * step;
                if (! lane.steps.empty() && ! onBarLine (map, at))
                {
                    out.error = line (lineNumber) + barHelp (map, at, from) + " One character is " + number (step) + " quarter notes. Nothing was written.";
                    return out;
                }
                continue;
            }
            if (c != '.' && c != '-' && velocityOf (c) == 0)
            {
                out.error = line (lineNumber) + "\"" + juce::String::charToString (c) + "\" is not a step. Use X (accent), x, o (soft), , (ghost), 1-9 (velocity), - (hold) and . (rest).";
                return out;
            }
            lane.steps.push_back (c);
        }
        if (lane.steps.empty())
        {
            out.error = line (lineNumber) + "there are no steps after the colon.";
            return out;
        }
        longest = juce::jmax (longest, lane.steps.size());
        lanes.push_back (std::move (lane));
    }
    if (lanes.empty())
    {
        out.error = "The grid is empty.";
        return out;
    }
    for (const auto& lane : lanes)
        if (longest % lane.steps.size() != 0)
        {
            out.error = "\"" + lane.name + "\" has " + juce::String ((int) lane.steps.size()) + " steps but the longest line has " + juce::String ((int) longest)
                        + ". Shorter lines repeat, so they must fit into the longest one a whole number of times.";
            return out;
        }
    for (const auto& lane : lanes)
        for (size_t i = 0; i < longest; ++i)
        {
            const auto velocity = velocityOf (lane.steps[i % lane.steps.size()]);
            if (velocity == 0)
                continue;
            size_t held = 1;
            while (i + held < longest && held < lane.steps.size() && lane.steps[(i + held) % lane.steps.size()] == '-')
                ++held;
            out.notes.push_back ({ from + (double) i * step, (double) held * step, lane.pitch, velocity, {} });
        }
    out.end = from + (double) longest * step;
    if (out.notes.empty())
        out.error = "The grid has only rests.";
    std::stable_sort (out.notes.begin(), out.notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
    return out;
}

//==============================================================================
juce::String writeEvents (const BarMap& map, const std::vector<Note>& given, bool drumTrack, bool flats)
{
    auto notes = given;
    std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat - close || (std::abs (a.beat - b.beat) <= close && a.pitch < b.pitch); });
    juce::StringArray lines;
    for (size_t i = 0; i < notes.size();)
    {
        // 함께 치는 화음은 한 줄로 (자리 · 길이 · 세기가 모두 같을 때만)
        const auto& n = notes[i];
        juce::String pitches, lyric = n.lyric;
        size_t j = i;
        for (; j < notes.size(); ++j)
        {
            const auto& m = notes[j];
            if (j > i && (std::abs (m.beat - n.beat) > close || std::abs (m.length - n.length) > close || m.velocity != n.velocity))
                break;
            const auto name = drumTrack ? drumName (m.pitch) : juce::String();
            pitches << (j > i ? "+" : "") << (name.isNotEmpty() ? name : pitchName (m.pitch, flats));
            if (m.lyric.isNotEmpty())
                lyric = m.lyric;
        }
        lines.add (position (map, n.beat) + " " + pitches + " " + number (n.length) + " " + juce::String (n.velocity) + (lyric.isNotEmpty() ? " \"" + lyric + "\"" : juce::String()));
        i = j;
    }
    return lines.joinIntoString ("\n");
}

juce::String writeGrid (const BarMap& map, const std::vector<Note>& notes, double from, double to)
{
    constexpr double step = 0.25;
    if (notes.empty())
        return {};
    std::map<int, int> lanes; // 음 → 줄 차례 (낮은 음부터)
    for (const auto& n : notes)
    {
        const auto at = n.beat / step;
        if (std::abs (at - std::round (at)) > 0.02)
            return {}; // 칸에 맞지 않는다: 어긋난 자리를 잃지 않게 목록으로 적는다
        lanes[n.pitch] = 0;
    }
    size_t widest = 0;
    std::map<int, juce::String> names;
    for (const auto& [pitch, unused] : lanes)
    {
        juce::ignoreUnused (unused);
        const auto name = drumName (pitch);
        names[pitch] = name.isNotEmpty() ? name : pitchName (pitch);
        widest = juce::jmax (widest, (size_t) names[pitch].length());
    }

    struct Bar { juce::String text; juce::StringArray numbers; };
    std::vector<Bar> bars;
    const auto firstBar = map.barAt (from + close), lastBar = map.barAt (juce::jmax (from, to - close));
    for (int bar = firstBar; bar <= lastBar; ++bar)
    {
        const auto start = map.barStart (bar), end = map.barStart (bar + 1);
        const auto steps = juce::roundToInt ((end - start) / step);
        juce::StringArray rows;
        for (const auto& [pitch, name] : names)
        {
            std::string row ((size_t) steps, '.');
            bool any = false;
            for (const auto& n : notes)
                if (n.pitch == pitch && n.beat >= start - close && n.beat < end - close)
                {
                    row[(size_t) juce::jlimit (0, steps - 1, juce::roundToInt ((n.beat - start) / step))] = stepFor (n.velocity);
                    any = true;
                }
            if (any)
                rows.add (name.paddedRight (' ', (int) widest) + ": " + juce::String (row));
        }
        const auto text = rows.isEmpty() ? juce::String ("(empty)") : rows.joinIntoString ("\n");
        const auto same = std::find_if (bars.begin(), bars.end(), [&] (const Bar& b) { return b.text == text; });
        if (same != bars.end())
            same->numbers.add (juce::String (bar + 1));
        else
            bars.push_back ({ text, { juce::String (bar + 1) } });
    }
    juce::StringArray out;
    for (const auto& b : bars)
        out.add ((b.numbers.size() == 1 ? "Bar " : "Bars ") + b.numbers.joinIntoString (", ") + "\n" + b.text);
    return out.joinIntoString ("\n");
}

std::vector<size_t> singableOrder (const std::vector<Note>& notes)
{
    std::vector<size_t> order;
    for (size_t i = 0; i < notes.size(); ++i)
        order.push_back (i);
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b)
    {
        return notes[a].beat < notes[b].beat - close || (std::abs (notes[a].beat - notes[b].beat) <= close && notes[a].pitch > notes[b].pitch);
    });
    std::vector<size_t> top;
    for (const auto i : order)
        if (top.empty() || std::abs (notes[top.back()].beat - notes[i].beat) > close)
            top.push_back (i);
    return top;
}

} // namespace pd::ai::text
