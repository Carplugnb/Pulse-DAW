#include "Chords.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace pd::chords
{

const std::vector<QualityInfo>& qualities()
{
    static const std::vector<QualityInfo> all {
        { Quality::major,    "maj",   "",      { 0, 4, 7 } },
        { Quality::minor,    "min",   "m",     { 0, 3, 7 } },
        { Quality::dom7,     "7",     "7",     { 0, 4, 7, 10 } },
        { Quality::maj7,     "maj7",  "maj7",  { 0, 4, 7, 11 } },
        { Quality::min7,     "m7",    "m7",    { 0, 3, 7, 10 } },
        { Quality::six,      "6",     "6",     { 0, 4, 7, 9 } },
        { Quality::min6,     "m6",    "m6",    { 0, 3, 7, 9 } },
        { Quality::sus2,     "sus2",  "sus2",  { 0, 2, 7 } },
        { Quality::sus4,     "sus4",  "sus4",  { 0, 5, 7 } },
        { Quality::sus7,     "7sus4", "7sus4", { 0, 5, 7, 10 } },
        { Quality::dim,      "dim",   "dim",   { 0, 3, 6 } },
        { Quality::dim7,     "dim7",  "dim7",  { 0, 3, 6, 9 } },
        { Quality::halfDim7, "m7b5",  "m7b5",  { 0, 3, 6, 10 } },
        { Quality::aug,      "aug",   "aug",   { 0, 4, 8 } },
        { Quality::add9,     "add9",  "add9",  { 0, 4, 7, 14 } },
        { Quality::dom9,     "9",     "9",     { 0, 4, 7, 10, 14 } },
        { Quality::maj9,     "maj9",  "maj9",  { 0, 4, 7, 11, 14 } },
        { Quality::min9,     "m9",    "m9",    { 0, 3, 7, 10, 14 } },
        { Quality::minMaj7,  "mMaj7", "mMaj7", { 0, 3, 7, 11 } },
    };
    return all;
}

const QualityInfo& info (Quality q)
{
    for (const auto& i : qualities())
        if (i.quality == q)
            return i;
    return qualities().front();
}

std::optional<Quality> qualityFromId (const juce::String& id)
{
    for (const auto& i : qualities())
        if (id == i.id)
            return i.quality;
    return std::nullopt;
}

static int wrap (int pc) { return ((pc % 12) + 12) % 12; }

juce::String noteName (int pc, bool flats)
{
    static const char* sharp[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* flat[]  = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    return (flats ? flat : sharp)[wrap (pc)];
}

bool keyPrefersFlats (int tonic, bool minor)
{
    // 내림표 조: F Bb Eb Ab Db Gb (장조), D G C F Bb Eb (단조)
    const auto major = minor ? wrap (tonic + 3) : wrap (tonic);
    return major == 5 || major == 10 || major == 3 || major == 8 || major == 1 || major == 6;
}

juce::String name (const Chord& c, bool flats)
{
    auto text = noteName (c.root, flats) + info (c.quality).suffix;
    if (c.bass >= 0 && wrap (c.bass) != wrap (c.root))
        text << "/" << noteName (c.bass, flats);
    return text;
}

static std::optional<int> parseNote (const juce::String& s, int& used)
{
    used = 0;
    if (s.isEmpty())
        return std::nullopt;
    static const int letters[] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    const auto first = juce::CharacterFunctions::toUpperCase (s[0]);
    if (first < 'A' || first > 'G')
        return std::nullopt;
    auto pc = letters[first - 'A'];
    used = 1;
    if (s.length() > 1)
    {
        const auto accidental = s[1];
        if (accidental == '#' || accidental == 0x266F) { ++pc; used = 2; }
        else if (accidental == 'b' || accidental == 0x266D) { --pc; used = 2; }
    }
    return wrap (pc);
}

std::optional<Chord> parse (const juce::String& textIn)
{
    auto text = textIn.trim().removeCharacters (" ()");
    if (text.isEmpty())
        return std::nullopt;

    int used = 0;
    const auto root = parseNote (text, used);
    if (! root)
        return std::nullopt;
    auto rest = text.substring (used);

    Chord c;
    c.root = *root;
    if (rest.containsChar ('/'))
    {
        int bassUsed = 0;
        const auto bass = parseNote (rest.fromLastOccurrenceOf ("/", false, false), bassUsed);
        if (! bass)
            return std::nullopt;
        c.bass = *bass == c.root ? -1 : *bass;
        rest = rest.upToLastOccurrenceOf ("/", false, false);
    }

    static const std::pair<const char*, Quality> aliases[] = {
        { "", Quality::major }, { "M", Quality::major }, { "maj", Quality::major }, { "major", Quality::major },
        { "m", Quality::minor }, { "min", Quality::minor }, { "-", Quality::minor }, { "minor", Quality::minor },
        { "7", Quality::dom7 }, { "dom7", Quality::dom7 },
        { "maj7", Quality::maj7 }, { "M7", Quality::maj7 }, { "Maj7", Quality::maj7 }, { "^7", Quality::maj7 },
        { "m7", Quality::min7 }, { "min7", Quality::min7 }, { "-7", Quality::min7 },
        { "6", Quality::six }, { "m6", Quality::min6 }, { "min6", Quality::min6 },
        { "sus2", Quality::sus2 }, { "sus4", Quality::sus4 }, { "sus", Quality::sus4 },
        { "7sus4", Quality::sus7 }, { "7sus", Quality::sus7 },
        { "dim", Quality::dim }, { "o", Quality::dim }, { "dim7", Quality::dim7 }, { "o7", Quality::dim7 },
        { "m7b5", Quality::halfDim7 }, { "min7b5", Quality::halfDim7 }, { "-7b5", Quality::halfDim7 },
        { "aug", Quality::aug }, { "+", Quality::aug },
        { "add9", Quality::add9 }, { "add2", Quality::add9 },
        { "9", Quality::dom9 }, { "maj9", Quality::maj9 }, { "M9", Quality::maj9 }, { "m9", Quality::min9 }, { "min9", Quality::min9 },
        { "mMaj7", Quality::minMaj7 }, { "mM7", Quality::minMaj7 }, { "mmaj7", Quality::minMaj7 },
    };
    for (const auto& [alias, quality] : aliases)
        if (rest == alias)
        {
            c.quality = quality;
            return c;
        }
    // 기호로 쓴 것들
    const auto symbol = rest.replace (juce::String::fromUTF8 ("\xc2\xb0"), "o").replace (juce::String::fromUTF8 ("\xc3\xb8"), "m7b5")
                            .replace (juce::String::fromUTF8 ("\xe2\x99\xad"), "b").replace (juce::String::fromUTF8 ("\xce\x94"), "maj");
    if (symbol != rest)
        if (auto again = parse (noteName (c.root) + symbol + (c.bass >= 0 ? "/" + noteName (c.bass) : juce::String())))
            return again;
    return std::nullopt;
}

std::vector<int> pitchClasses (const Chord& c)
{
    std::vector<int> pcs;
    for (auto i : info (c.quality).intervals)
    {
        const auto pc = wrap (c.root + i);
        if (std::find (pcs.begin(), pcs.end(), pc) == pcs.end())
            pcs.push_back (pc);
    }
    return pcs;
}

/** 오른손에 둘 음 (근음부터의 음정). 다섯 음이면 5도를 뺀다. */
static std::vector<int> handIntervals (const Chord& c)
{
    auto intervals = info (c.quality).intervals;
    if (intervals.size() > 4)
        intervals.erase (std::remove (intervals.begin(), intervals.end(), 7), intervals.end());
    return intervals;
}

std::vector<int> voicing (const Chord& c, int centre, const std::vector<int>& previous)
{
    const auto intervals = handIntervals (c);
    const auto n = (int) intervals.size();
    std::vector<int> best;
    double bestCost = 1.0e9;

    for (int inversion = 0; inversion < n; ++inversion)
    {
        // 닫힌 자리: 아래 음부터 차례로 다음 높은 같은 음이름
        std::vector<int> shape;
        int last = -1000;
        for (int k = 0; k < n; ++k)
        {
            const auto interval = intervals[(size_t) ((inversion + k) % n)] + (inversion + k >= n ? 12 : 0);
            auto note = 48 + wrap (c.root) + interval; // C3 옥타브에서 시작해 아래위로 옮겨 본다
            while (note <= last)
                note += 12;
            shape.push_back (note);
            last = note;
        }
        for (int shift = -24; shift <= 36; shift += 12)
        {
            std::vector<int> notes;
            for (auto note : shape)
                notes.push_back (note + shift);
            const auto mean = std::accumulate (notes.begin(), notes.end(), 0.0) / (double) n;
            if (notes.front() < 36 || notes.back() > 96)
                continue;
            double cost = std::abs (mean - (double) centre) * (previous.empty() ? 1.0 : 0.3);
            if (! previous.empty())
                for (auto note : notes)
                {
                    int nearest = 1000;
                    for (auto p : previous)
                        nearest = std::min (nearest, std::abs (p - note));
                    cost += nearest;
                }
            if (cost < bestCost - 1.0e-9)
            {
                bestCost = cost;
                best = notes;
            }
        }
    }
    return best;
}

int bassNote (const Chord& c, int lowest)
{
    return lowest + wrap (c.effectiveBass() - lowest);
}

std::optional<Chord> detect (const std::array<double, 12>& weightsIn, int lowest)
{
    const auto peak = *std::max_element (weightsIn.begin(), weightsIn.end());
    if (peak <= 1.0e-9)
        return std::nullopt;
    std::array<double, 12> w {};
    double total = 0.0;
    for (int i = 0; i < 12; ++i)
    {
        w[(size_t) i] = juce::jmax (0.0, weightsIn[(size_t) i] / peak);
        total += w[(size_t) i];
    }

    static const Quality candidates[] = { Quality::major, Quality::minor, Quality::dom7, Quality::maj7, Quality::min7, Quality::six, Quality::min6,
                                          Quality::sus4, Quality::sus2, Quality::sus7, Quality::dim, Quality::dim7, Quality::halfDim7, Quality::aug };
    std::optional<Chord> best;
    double bestScore = -1.0e9;
    for (int root = 0; root < 12; ++root)
    {
        for (const auto q : candidates)
        {
            const auto& intervals = info (q).intervals;
            double inside = 0.0;
            int missing = 0;
            for (auto i : intervals)
            {
                const auto weight = w[(size_t) wrap (root + i)];
                inside += weight;
                // 7화음의 5도는 빠져도 된다
                if (weight < 0.12 && ! (i == 7 && intervals.size() == 4))
                    ++missing;
            }
            auto score = inside / total - 0.22 * missing - 0.05 * (double) (intervals.size() - 3)
                       + (lowest == root ? 0.1 : 0.0) + 0.08 * w[(size_t) root];
            if (score > bestScore + 1.0e-9)
            {
                bestScore = score;
                Chord c;
                c.root = root;
                c.quality = q;
                best = c;
            }
        }
    }
    if (! best || bestScore < 0.6)
        return std::nullopt;

    // 슬래시 코드: 가장 낮은 음이 근음이 아닌 화음 음이면
    if (lowest >= 0 && wrap (lowest) != best->root && w[(size_t) wrap (lowest)] > 0.2)
    {
        const auto pcs = pitchClasses (*best);
        if (std::find (pcs.begin(), pcs.end(), wrap (lowest)) != pcs.end())
            best->bass = wrap (lowest);
    }
    return best;
}

const std::vector<Progression>& progressions (bool minor)
{
    using Q = Quality;
    static const std::vector<Progression> major {
        { "I - V - vi - IV", { { 0, Q::major }, { 7, Q::major }, { 9, Q::minor }, { 5, Q::major } } },
        { "vi - IV - I - V", { { 9, Q::minor }, { 5, Q::major }, { 0, Q::major }, { 7, Q::major } } },
        { "I - vi - IV - V", { { 0, Q::major }, { 9, Q::minor }, { 5, Q::major }, { 7, Q::major } } },
        { "IV - V - iii - vi", { { 5, Q::major }, { 7, Q::major }, { 4, Q::minor }, { 9, Q::minor } } },
        { "ii - V - I - I", { { 2, Q::min7 }, { 7, Q::dom7 }, { 0, Q::maj7 }, { 0, Q::maj7 } } },
        { "I - V - vi - iii - IV - I - IV - V", { { 0, Q::major }, { 7, Q::major }, { 9, Q::minor }, { 4, Q::minor },
                                                  { 5, Q::major }, { 0, Q::major }, { 5, Q::major }, { 7, Q::major } } },
        { "12-bar blues", { { 0, Q::dom7 }, { 0, Q::dom7 }, { 0, Q::dom7 }, { 0, Q::dom7 }, { 5, Q::dom7 }, { 5, Q::dom7 },
                            { 0, Q::dom7 }, { 0, Q::dom7 }, { 7, Q::dom7 }, { 5, Q::dom7 }, { 0, Q::dom7 }, { 7, Q::dom7 } } },
    };
    static const std::vector<Progression> minorKey {
        { "i - VI - III - VII", { { 0, Q::minor }, { 8, Q::major }, { 3, Q::major }, { 10, Q::major } } },
        { "i - iv - v - i", { { 0, Q::minor }, { 5, Q::minor }, { 7, Q::minor }, { 0, Q::minor } } },
        { "i - VII - VI - V", { { 0, Q::minor }, { 10, Q::major }, { 8, Q::major }, { 7, Q::major } } },
        { "i - iv - VII - III", { { 0, Q::minor }, { 5, Q::minor }, { 10, Q::major }, { 3, Q::major } } },
        { "VI - VII - i - i", { { 8, Q::major }, { 10, Q::major }, { 0, Q::minor }, { 0, Q::minor } } },
        { "ii - V - i - i", { { 2, Q::halfDim7 }, { 7, Q::dom7 }, { 0, Q::min7 }, { 0, Q::min7 } } },
    };
    return minor ? minorKey : major;
}

std::vector<Chord> chordsOf (const Progression& p, int tonic)
{
    std::vector<Chord> out;
    for (const auto& [semitones, quality] : p.steps)
        out.push_back ({ wrap (tonic + semitones), quality, -1 });
    return out;
}

} // namespace pd::chords
