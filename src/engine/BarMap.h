#pragma once

#include <juce_core/juce_core.h>
#include <vector>
#include <cmath>

namespace pd
{

/** 박자표 하나: 몇 번째 마디부터 (0부터 센다) 몇 분의 몇 박자인지. */
struct TimeSig
{
    int bar = 0;
    int numerator = 4, denominator = 4;
};

/** 곡의 마디 지도. 박자 변화는 늘 마디 선에서 일어나고, 박(beat)은 언제나 4분음표 하나다.
    마디 번호 ↔ 박 위치를 오가고, 그 자리의 한 마디 길이·박자 단위를 알려 준다.
    값 형식이라 화면이 그릴 때 한 번 받아 두고 여러 번 물어도 된다. */
struct BarMap
{
    struct Segment
    {
        int bar = 0;        // 이 박자가 시작하는 마디 (0부터)
        double beat = 0.0;  // 그 마디의 시작 박
        int numerator = 4, denominator = 4;

        /** 한 마디의 길이 (4분음표 박): 4/4 → 4, 3/4 → 3, 6/8 → 3, 7/8 → 3.5 */
        double perBar() const { return numerator * 4.0 / denominator; }
        /** 박자표의 한 칸 (4분음표 박): 4/4 → 1, 6/8 → 0.5 */
        double unit() const { return 4.0 / denominator; }
    };

    std::vector<Segment> segments; // 적어도 하나 (0마디 · 0박에서 시작)

    BarMap() { segments.push_back ({}); }

    /** 마디 순서로 정리해 만든다. 0마디의 박자표가 없으면 4/4 로 시작한다. 같은 마디에 둘이면 뒤의 것. */
    explicit BarMap (std::vector<TimeSig> sigs)
    {
        std::stable_sort (sigs.begin(), sigs.end(), [] (const TimeSig& a, const TimeSig& b) { return a.bar < b.bar; });
        Segment current;
        bool first = true;
        for (const auto& s : sigs)
        {
            const auto bar = juce::jmax (0, s.bar);
            Segment next;
            next.bar = bar;
            next.numerator = juce::jlimit (1, 32, s.numerator);
            next.denominator = s.denominator == 2 || s.denominator == 8 || s.denominator == 16 ? s.denominator : 4;

            if (first && bar > 0)
            {
                segments.push_back ({}); // 곡 처음은 4/4
                current = segments.back();
            }
            if (! segments.empty() && segments.back().bar == bar)
            {
                next.beat = segments.back().beat;
                segments.back() = next; // 같은 마디: 뒤의 것이 이긴다
            }
            else
            {
                next.beat = segments.empty() ? 0.0 : current.beat + (bar - current.bar) * current.perBar();
                segments.push_back (next);
            }
            current = segments.back();
            first = false;
        }
        if (segments.empty())
            segments.push_back ({});

        // 앞의 것과 박자가 같은 변화는 뜻이 없으므로 합친다 (지도만. 저장된 목록은 그대로)
        for (size_t i = segments.size(); --i > 0;)
            if (segments[i].numerator == segments[i - 1].numerator && segments[i].denominator == segments[i - 1].denominator)
                segments.erase (segments.begin() + (long) i);
    }

    /** 그 박이 든 구간. 곡 처음보다 앞(카운트인)은 첫 박자표가 거꾸로 이어진다. 금방 사라질 지도에는 값으로 돌려준다
        (barMap().segmentAt (…) 를 붙잡아 두면 지워진 자리를 읽었다). */
    Segment segmentAt (double beat) const&& { return static_cast<const BarMap&> (*this).segmentAt (beat); }
    const Segment& segmentAt (double beat) const&
    {
        for (size_t i = segments.size(); --i > 0;)
            if (beat >= segments[i].beat - 1.0e-9)
                return segments[i];
        return segments.front();
    }

    Segment segmentForBar (int bar) const&& { return static_cast<const BarMap&> (*this).segmentForBar (bar); }
    const Segment& segmentForBar (int bar) const&
    {
        for (size_t i = segments.size(); --i > 0;)
            if (bar >= segments[i].bar)
                return segments[i];
        return segments.front();
    }

    /** 그 박이 든 마디 (0부터, 곡 처음보다 앞은 음수). */
    int barAt (double beat) const
    {
        const auto& s = segmentAt (beat);
        return s.bar + (int) std::floor ((beat - s.beat) / s.perBar() + 1.0e-9);
    }

    /** 그 마디의 시작 박. */
    double barStart (int bar) const
    {
        const auto& s = segmentForBar (bar);
        return s.beat + (bar - s.bar) * s.perBar();
    }

    double floorToBar (double beat) const { return barStart (barAt (beat)); }

    double ceilToBar (double beat) const
    {
        const auto start = floorToBar (beat);
        return beat - start < 1.0e-9 ? start : barStart (barAt (beat) + 1);
    }

    /** 가장 가까운 마디 선. */
    double roundToBar (double beat) const
    {
        const auto lo = floorToBar (beat), hi = barStart (barAt (beat) + 1);
        return beat - lo < hi - beat ? lo : hi;
    }

    double perBarAt (double beat) const { return segmentAt (beat).perBar(); }
    double unitAt (double beat) const { return segmentAt (beat).unit(); }

    /** LCD 표기 "마디.박.분할" (1부터). 박은 박자표의 한 칸, 분할은 그 4분의 1. */
    juce::String positionText (double beat) const
    {
        beat = juce::jmax (0.0, beat);
        const auto& s = segmentAt (beat);
        const auto bar = barAt (beat);
        const auto inBar = juce::jmax (0.0, beat - barStart (bar));
        const auto unit = s.unit();
        const auto beatIndex = juce::jmin ((int) std::floor (inBar / unit + 1.0e-9), s.numerator - 1);
        const auto inBeat = juce::jmax (0.0, inBar - beatIndex * unit);
        const auto div = juce::jlimit (0, 3, (int) std::floor (inBeat / (unit / 4.0) + 1.0e-9));
        return juce::String (bar + 1) + "." + juce::String (beatIndex + 1) + "." + juce::String (div + 1);
    }

    /** [from, to) 에 놓인 격자선을 왼쪽부터 차례로 알려 준다: 마디 선과, wantUnits 면 박자 단위(4/4 의 박, 6/8 의 8분음표) 선.
        fn (박 위치, 마디 선인지, 마디 번호). */
    template <typename Fn>
    void forEachLine (double from, double to, bool wantUnits, Fn&& fn) const
    {
        for (int bar = barAt (from), guard = 0; guard < 100000; ++bar, ++guard)
        {
            const auto start = barStart (bar);
            if (start >= to)
                break;
            const auto& seg = segmentForBar (bar);
            if (start >= from - 1.0e-9)
                fn (start, true, bar);
            if (! wantUnits)
                continue;
            for (int k = 1; k < seg.numerator; ++k)
            {
                const auto beat = start + k * seg.unit();
                if (beat >= to)
                    break;
                if (beat >= from - 1.0e-9)
                    fn (beat, false, bar);
            }
        }
    }

    /** 박자가 하나뿐인지 (곡 중간에 바뀌지 않는지). */
    bool isUniform() const { return segments.size() == 1; }
};

} // namespace pd
