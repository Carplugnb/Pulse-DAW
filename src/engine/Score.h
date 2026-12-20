#pragma once

#include "BarMap.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace pd::score
{

/** 악보로 옮길 노트 (곡 박 단위). */
struct InNote
{
    double start = 0.0, length = 0.0;
    int pitch = 60;
};

/** 오선 위 한 칸: 음표(화음) 또는 쉼표. value 는 점을 뺀 길이 (4 = 온음표 … 0.25 = 16분음표). */
struct Item
{
    double beat = 0.0, length = 0.0;
    double value = 1.0;
    bool dotted = false, rest = true, tieToNext = false;
    std::vector<int> pitches;
};

struct Measure
{
    int bar = 0;
    double startBeat = 0.0, lengthBeats = 4.0;
    int numerator = 4, denominator = 4;
    std::vector<Item> staves[2]; // 0 = 높은음자리표, 1 = 낮은음자리표
};

struct Score
{
    bool treble = true, bass = false;
    int fifths = 0; // 조표: + 샵 수, - 플랫 수
    std::vector<Measure> measures;
};

/** 조 (근음 0..11, 단조) → 조표의 샵(+) · 플랫(-) 수. */
inline int fifthsForKey (int root, bool minor)
{
    static const int major[12] = { 0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };
    return major[((minor ? root + 3 : root) % 12 + 12) % 12];
}

/** 음 이름: step 0..6 = C D E F G A B, alter -1 · 0 · +1, octave 는 C4 = 4. */
struct Spelled
{
    int step = 0, octave = 4, alter = 0;
    int diatonic() const { return octave * 7 + step; }
};

inline Spelled spell (int midi, int fifths)
{
    static const int sharpStep[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    static const int sharpAlt[12]  = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };
    static const int flatStep[12]  = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
    static const int flatAlt[12]   = { 0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0 };
    const auto pc = ((midi % 12) + 12) % 12;
    Spelled s;
    s.octave = (int) std::floor (midi / 12.0) - 1;
    if (fifths < 0)
    {
        s.step = flatStep[pc];
        s.alter = flatAlt[pc];
    }
    else
    {
        s.step = sharpStep[pc];
        s.alter = sharpAlt[pc];
    }
    return s;
}

/** 조표가 그 음 이름(step)에 붙이는 변화 (+1 · -1 · 0). */
inline int keyAlter (int step, int fifths)
{
    static const int sharpOrder[7] = { 3, 0, 4, 1, 5, 2, 6 }; // F C G D A E B
    static const int flatOrder[7] = { 6, 2, 5, 1, 4, 0, 3 };  // B E A D G C F
    for (int i = 0; i < std::abs (fifths); ++i)
        if ((fifths > 0 ? sharpOrder[i] : flatOrder[i]) == step)
            return fifths > 0 ? 1 : -1;
    return 0;
}

/** 오선 아래 첫 줄에서 몇 칸 위인지 (줄 = 짝수). 높은음자리표 첫 줄 E4, 낮은음자리표 첫 줄 G2. */
inline int staffPosition (const Spelled& s, bool treble)
{
    return s.diatonic() - (treble ? 4 * 7 + 2 : 2 * 7 + 4);
}

/** 길이(박)를 쓸 수 있는 음표 값 하나로: 가장 큰 것부터. */
inline void pickValue (double beats, double& value, bool& dotted)
{
    static const double values[] = { 4.0, 3.0, 2.0, 1.5, 1.0, 0.75, 0.5, 0.25 };
    for (auto v : values)
        if (v <= beats + 1.0e-6)
        {
            dotted = v == 3.0 || v == 1.5 || v == 0.75;
            value = dotted ? v / 1.5 : v;
            return;
        }
    value = 0.25;
    dotted = false;
}

/** 노트들을 마디 · 오선 · 음표 · 쉼표로 (16분음표에 맞춰). from · to: 보일 범위 (박). */
inline Score build (std::vector<InNote> notes, const BarMap& bars, double from, double to, int keyRoot, bool minor)
{
    Score sc;
    sc.fifths = fifthsForKey (keyRoot, minor);
    constexpr double grid = 0.25;
    const auto q = [] (double b) { return std::round (b / grid) * grid; };
    for (auto& n : notes)
    {
        const auto s = q (n.start), e = std::max (q (n.start + n.length), s + grid);
        n.start = s;
        n.length = e - s;
    }
    // 오선: 가운데 C(60) 위는 높은음, 아래는 낮은음. 한쪽뿐이면 그 오선만.
    bool hasHigh = false, hasLow = false;
    for (auto& n : notes)
        (n.pitch >= 60 ? hasHigh : hasLow) = true;
    sc.treble = hasHigh || ! hasLow;
    sc.bass = hasLow;

    // 마디
    const auto firstBar = bars.barAt (from + 1.0e-9);
    auto lastBar = bars.barAt (std::max (from, to - 1.0e-6));
    for (int b = firstBar; b <= lastBar; ++b)
    {
        Measure m;
        m.bar = b;
        m.startBeat = bars.barStart (b);
        m.lengthBeats = bars.barStart (b + 1) - m.startBeat;
        const auto& seg = bars.segmentAt (m.startBeat);
        m.numerator = seg.numerator;
        m.denominator = seg.denominator;
        sc.measures.push_back (m);
    }
    if (sc.measures.empty())
        return sc;
    const auto songStart = sc.measures.front().startBeat;
    const auto songEnd = sc.measures.back().startBeat + sc.measures.back().lengthBeats;

    for (int staff = 0; staff < 2; ++staff)
    {
        if ((staff == 0 && ! sc.treble) || (staff == 1 && ! sc.bass))
            continue;
        const auto onStaff = [&] (int p) { return sc.treble && sc.bass ? (staff == 0 ? p >= 60 : p < 60) : true; };
        // 같은 자리에서 시작하는 노트 = 화음. 다음 화음이 오면 거기서 끊는다 (한 성부)
        std::map<double, std::pair<double, std::vector<int>>> chords;
        for (auto& n : notes)
            if (onStaff (n.pitch) && n.start < songEnd && n.start + n.length > songStart)
            {
                auto& c = chords[std::max (n.start, songStart)];
                c.first = std::max (c.first, std::min (n.start + n.length, songEnd) - std::max (n.start, songStart));
                if (std::find (c.second.begin(), c.second.end(), n.pitch) == c.second.end())
                    c.second.push_back (n.pitch);
            }
        struct Ev { double start, end; std::vector<int> pitches; };
        std::vector<Ev> events;
        for (auto it = chords.begin(); it != chords.end(); ++it)
        {
            auto next = std::next (it);
            auto end = it->first + it->second.first;
            if (next != chords.end())
                end = std::min (end, next->first);
            auto pitches = it->second.second;
            std::sort (pitches.begin(), pitches.end());
            events.push_back ({ it->first, end, pitches });
        }
        // 마디마다 채운다: 빈 곳은 쉼표, 마디를 넘는 음은 붙임줄
        size_t mi = 0;
        const auto put = [&] (double start, double end, const std::vector<int>* pitches)
        {
            auto t = start;
            while (t < end - 1.0e-6)
            {
                while (mi + 1 < sc.measures.size() && t >= sc.measures[mi].startBeat + sc.measures[mi].lengthBeats - 1.0e-6)
                    ++mi;
                auto& m = sc.measures[mi];
                const auto barEnd = m.startBeat + m.lengthBeats;
                const auto room = std::min (end, barEnd) - t;
                Item item;
                item.beat = t;
                if (pitches == nullptr && t <= m.startBeat + 1.0e-6 && room >= m.lengthBeats - 1.0e-6)
                {
                    // 마디 전체가 빔: 온쉼표 하나
                    item.length = m.lengthBeats;
                    item.value = 4.0;
                }
                else
                {
                    pickValue (room, item.value, item.dotted);
                    item.length = item.value * (item.dotted ? 1.5 : 1.0);
                }
                item.rest = pitches == nullptr;
                if (pitches != nullptr)
                    item.pitches = *pitches;
                t += item.length;
                item.tieToNext = pitches != nullptr && t < end - 1.0e-6;
                m.staves[staff].push_back (item);
            }
        };
        auto cursor = songStart;
        for (auto& e : events)
        {
            if (e.start > cursor + 1.0e-6)
                put (cursor, e.start, nullptr);
            put (e.start, e.end, &e.pitches);
            cursor = e.end;
        }
        if (cursor < songEnd - 1.0e-6)
            put (cursor, songEnd, nullptr);
    }
    return sc;
}

} // namespace pd::score
