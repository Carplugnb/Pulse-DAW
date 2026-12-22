#pragma once

#include "../engine/Session.h"
#include "../engine/Score.h"
#include "Theme.h"
#include "A11y.h"

namespace pd
{

/** 악보 보기: 고른 MIDI 리전을 오선보로 (16분음표에 맞춰, 마디를 넘는 음은 붙임줄).
    가운데 C 위아래로 높은음 · 낮은음자리표 (한쪽뿐이면 하나). 조표는 프로젝트 조를 따른다.
    줄을 넘겨 가며 아래로 쌓고, 재생 중이면 지금 마디가 보이게 내려간다. 마디를 톡 하면 그 자리로 재생 위치를 옮긴다. */
class ScoreView : public juce::Component, private juce::Timer
{
public:
    explicit ScoreView (Session& s) : session_ (s)
    {
        view_.setViewedComponent (&page_, false);
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);
        page_.owner = this;
        setTitle (juce::String::fromUTF8 ("악보"));
        startTimerHz (8);
    }

    void resized() override
    {
        view_.setBounds (getLocalBounds());
        layout();
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }

    const score::Score& currentScore() const { return score_; }
    int numSystems() const { return (int) systems_.size(); }
    /** 그 박이 화면(페이지)에서 놓이는 자리 (없으면 -1, -1). 시험 · 재생 위치용. */
    juce::Point<float> pointForBeat (double beat) const
    {
        for (auto& sys : systems_)
            for (auto& ml : sys.measures)
            {
                const auto& m = score_.measures[(size_t) ml.index];
                if (beat >= m.startBeat - 1.0e-6 && beat < m.startBeat + m.lengthBeats - 1.0e-6)
                    return { xForBeat (ml, m, beat), (float) sys.top + staffTop (0) };
            }
        return { -1.0f, -1.0f };
    }
    juce::Component& page() { return page_; }
    /** 노트가 바뀌었는지 보고 다시 만든다 (보통 1/8초마다). */
    void refreshNow() { rebuild (true); }

private:
    struct MeasureLayout { int index; float x, w; };
    struct System { int top; bool first; std::vector<MeasureLayout> measures; };

    float sp() const { return 9.0f; } // 줄 사이
    bool grand() const { return score_.treble && score_.bass; }
    /** 시스템 위에서 오선 위쪽 줄까지 (staff 0 = 위 오선). */
    float staffTop (int staff) const { return sp() * 5.0f + (staff == 1 && grand() ? sp() * 11.0f : 0.0f); }
    int systemHeight() const { return juce::roundToInt (sp() * (grand() ? 25.0f : 14.0f)); }
    float prefixWidth (bool first) const { return sp() * (3.5f + 1.1f * (float) std::abs (score_.fifths) + (first ? 2.8f : 0.6f)); }

    float xForBeat (const MeasureLayout& ml, const score::Measure& m, double beat) const
    {
        const auto pad = sp() * 1.6f;
        return ml.x + pad + (float) ((beat - m.startBeat) / m.lengthBeats) * (ml.w - pad * 1.6f);
    }

    void timerCallback() override
    {
        if (! ui::isVisibleInTree (*this))
            return; // 악보 보기가 아닐 때는 쉰다 (보이면 다음 번에 바로 맞춘다)
        rebuild (false);
        // 재생 중: 지금 줄이 보이게
        if (session_.isPlaying() && ! systems_.empty())
        {
            const auto p = pointForBeat (session_.positionBeats());
            if (p.y >= 0.0f)
            {
                const auto top = (int) p.y - juce::roundToInt (staffTop (0));
                if (top < view_.getViewPositionY() || top + systemHeight() > view_.getViewPositionY() + view_.getHeight())
                    view_.setViewPosition (0, juce::jmax (0, top - 8));
            }
            page_.repaint();
        }
        else if (std::abs (lastPlayhead_ - session_.positionBeats()) > 1.0e-6)
            page_.repaint();
        lastPlayhead_ = session_.positionBeats();
    }

    void rebuild (bool force)
    {
        auto* clip = session_.selectedClip();
        std::vector<score::InNote> notes;
        juce::String key;
        double from = 0.0, to = 4.0;
        if (clip != nullptr)
        {
            from = session_.clipStartBeat (*clip);
            to = from + session_.clipLengthBeats (*clip);
            const auto offset = clip->getOffsetInBeats().inBeats();
            for (auto* n : clip->getSequence().getNotes())
            {
                const auto s = from + n->getStartBeat().inBeats() - offset;
                if (s + 1.0e-6 < from || s >= to - 1.0e-6)
                    continue;
                notes.push_back ({ s, std::min (n->getLengthBeats().inBeats(), to - s), n->getNoteNumber() });
                key << juce::String (s, 3) << ":" << n->getNoteNumber() << ":" << juce::String (n->getLengthBeats().inBeats(), 3) << ";";
            }
        }
        key << from << "-" << to << "k" << session_.keyRoot() << (session_.keyIsMinor() ? "m" : "") << "w" << getWidth();
        for (int b = session_.barIndexAt (from); b <= session_.barIndexAt (to) + 1; ++b)
            key << "|" << session_.barMap().segmentAt (session_.barMap().barStart (b)).numerator;
        if (! force && key == key_)
            return;
        key_ = key;
        hasClip_ = clip != nullptr;
        score_ = hasClip_ ? score::build (notes, session_.barMap(), from, to, session_.keyRoot(), session_.keyIsMinor()) : score::Score();
        // 마디 a11y: 마디마다 짚을 수 있게 ("3마디: C4 E4 G4 2분음표, ...")
        layout();
    }

    void layout()
    {
        systems_.clear();
        const auto width = (float) juce::jmax (200, getWidth() - 8);
        const auto minW = [this] (const score::Measure& m)
        {
            size_t n = 1;
            for (auto& s : m.staves)
                n = std::max (n, s.size());
            return std::max (sp() * 12.0f, (float) n * sp() * 3.4f + sp() * 3.0f);
        };
        size_t i = 0;
        int top = 4;
        while (i < score_.measures.size())
        {
            System sys;
            sys.top = top;
            sys.first = systems_.empty();
            auto x = 6.0f + prefixWidth (sys.first);
            float used = 0.0f;
            while (i < score_.measures.size())
            {
                const auto w = minW (score_.measures[i]);
                if (! sys.measures.empty() && x + used + w > width)
                    break;
                sys.measures.push_back ({ (int) i, 0.0f, w });
                used += w;
                ++i;
            }
            // 줄 끝까지 늘인다 (마지막 줄은 너무 늘이지 않는다)
            const auto stretch = i < score_.measures.size() ? (width - x) / used : std::min (1.6f, (width - x) / used);
            for (auto& ml : sys.measures)
            {
                ml.x = x;
                ml.w *= stretch;
                x += ml.w;
            }
            systems_.push_back (sys);
            top += systemHeight();
        }
        page_.setSize (juce::jmax (1, getWidth() - (top > getHeight() ? 6 : 0)), juce::jmax (getHeight(), top + 8));
        updateProxies();
        page_.repaint();
    }

    juce::String describe (const score::Item& it) const
    {
        static const char* values[] = { "16분", "8분", "4분", "2분", "온" };
        const auto v = it.value >= 4.0 ? 4 : it.value >= 2.0 ? 3 : it.value >= 1.0 ? 2 : it.value >= 0.5 ? 1 : 0;
        auto s = (it.dotted ? juce::String::fromUTF8 ("점") : juce::String()) + juce::String::fromUTF8 (values[v]) + juce::String::fromUTF8 (it.rest ? "쉼표" : "음표");
        if (! it.rest)
        {
            juce::StringArray names;
            for (auto p : it.pitches)
                names.add (juce::MidiMessage::getMidiNoteName (p, score_.fifths >= 0, true, 4));
            s = names.joinIntoString (" ") + " " + s;
        }
        return s;
    }

    void updateProxies()
    {
        proxies_.clear();
        for (auto& sys : systems_)
            for (auto& ml : sys.measures)
            {
                const auto& m = score_.measures[(size_t) ml.index];
                juce::StringArray parts;
                for (int st = 0; st < 2; ++st)
                    for (auto& it : m.staves[st])
                        parts.add (describe (it));
                auto* p = proxies_.add (new a11y::Proxy());
                p->setTitle (juce::String (m.bar + 1) + juce::String::fromUTF8 ("마디: ") + parts.joinIntoString (", "));
                const auto beat = m.startBeat;
                p->onPress = [this, beat] { session_.seek (beat); };
                p->setBounds (juce::Rectangle<float> (ml.x, (float) sys.top, ml.w, (float) systemHeight()).toNearestInt());
                page_.addAndMakeVisible (p);
            }
    }

    // ---- 그리기 ----
    struct Page : public juce::Component
    {
        ScoreView* owner = nullptr;
        void paint (juce::Graphics& g) override { owner->paintPage (g); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            // 끌어 넘긴 것이 아니면: 톡 한 마디 · 자리로 재생 위치를 옮긴다
            if (e.getDistanceFromDragStart() > 8 || e.mods.isPopupMenu())
                return;
            owner->seekAt (e.position);
        }
    };

    void seekAt (juce::Point<float> p)
    {
        for (auto& sys : systems_)
            if (p.y >= (float) sys.top && p.y < (float) (sys.top + systemHeight()))
                for (auto& ml : sys.measures)
                    if (p.x >= ml.x && p.x < ml.x + ml.w)
                    {
                        const auto& m = score_.measures[(size_t) ml.index];
                        const auto pad = sp() * 1.6f;
                        const auto frac = juce::jlimit (0.0, 1.0, (double) ((p.x - ml.x - pad) / (ml.w - pad * 1.6f)));
                        session_.seek (m.startBeat + std::floor (frac * m.lengthBeats / 0.25 + 0.5) * 0.25);
                        page_.repaint();
                        return;
                    }
    }

    void paintPage (juce::Graphics& g)
    {
        g.fillAll (theme::background);
        if (! hasClip_)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (14.0f));
            g.drawText (juce::String::fromUTF8 ("MIDI 리전을 고르면 악보로 보여요."), getLocalBounds(), juce::Justification::centred);
            return;
        }
        const auto clip = g.getClipBounds();
        for (auto& sys : systems_)
        {
            if (sys.top > clip.getBottom() || sys.top + systemHeight() < clip.getY())
                continue;
            paintSystem (g, sys);
        }
        // 재생 위치
        const auto p = pointForBeat (session_.positionBeats());
        if (p.x >= 0.0f)
        {
            g.setColour (theme::primary.withAlpha (0.85f));
            const auto top = p.y - sp() * 3.0f;
            g.fillRect (p.x - 1.0f, top, 2.0f, (float) systemHeight() - sp() * 4.0f);
        }
    }

    void paintSystem (juce::Graphics& g, const System& sys)
    {
        const auto s = sp();
        const auto left = 6.0f, right = sys.measures.empty() ? left : sys.measures.back().x + sys.measures.back().w;
        const auto ink = theme::text.withAlpha (0.92f);
        const auto staves = grand() ? 2 : 1;
        for (int st = 0; st < staves; ++st)
        {
            const auto treble = grand() ? st == 0 : score_.treble;
            const auto top = (float) sys.top + staffTop (st);
            g.setColour (ink.withAlpha (0.55f));
            for (int l = 0; l < 5; ++l)
                g.fillRect (left, top + s * (float) l - 0.5f, right - left, 1.0f);
            // 음자리표 · 조표 · (첫 줄) 박자표
            g.setColour (ink);
            drawClef (g, treble, left + s * 0.4f, top);
            auto x = left + s * 3.3f;
            static const int sharpPos[2][7] = { { 8, 5, 9, 6, 3, 7, 4 }, { 6, 3, 7, 4, 1, 5, 2 } };
            static const int flatPos[2][7] = { { 4, 7, 3, 6, 2, 5, 1 }, { 2, 5, 1, 4, 0, 3, -1 } };
            for (int k = 0; k < std::abs (score_.fifths); ++k)
            {
                const auto pos = score_.fifths > 0 ? sharpPos[treble ? 0 : 1][k] : flatPos[treble ? 0 : 1][k];
                drawAccidental (g, score_.fifths > 0 ? 1 : -1, x, yFor (top, pos));
                x += s * 1.1f;
            }
            if (sys.first && ! score_.measures.empty())
            {
                const auto& m0 = score_.measures.front();
                g.setFont (juce::FontOptions (s * 2.3f, juce::Font::bold));
                g.drawText (juce::String (m0.numerator), juce::Rectangle<float> (x + s * 0.4f, top - s * 0.25f, s * 2.0f, s * 2.2f), juce::Justification::centred);
                g.drawText (juce::String (m0.denominator), juce::Rectangle<float> (x + s * 0.4f, top + s * 1.95f, s * 2.0f, s * 2.2f), juce::Justification::centred);
            }
        }
        // 줄 앞 세로줄 (큰보표면 두 오선을 잇는다)
        const auto top0 = (float) sys.top + staffTop (0), bottom = (float) sys.top + staffTop (staves - 1) + s * 4.0f;
        g.setColour (ink);
        g.fillRect (left - 0.5f, top0, 1.2f, bottom - top0);

        for (auto& ml : sys.measures)
        {
            const auto& m = score_.measures[(size_t) ml.index];
            // 마디 번호 · 끝 세로줄
            g.setColour (theme::textDim);
            g.setFont (theme::font (10.0f));
            g.drawText (juce::String (m.bar + 1), juce::Rectangle<float> (ml.x + 2.0f, top0 - s * 2.4f, 40.0f, s * 1.6f), juce::Justification::bottomLeft);
            g.setColour (ink);
            const auto last = ml.index == (int) score_.measures.size() - 1;
            g.fillRect (ml.x + ml.w - (last ? 3.0f : 1.0f), top0, last ? 3.0f : 1.0f, bottom - top0);
            if (last)
                g.fillRect (ml.x + ml.w - 6.0f, top0, 1.0f, bottom - top0);
            for (int st = 0; st < staves; ++st)
            {
                const auto treble = grand() ? st == 0 : score_.treble;
                const auto staffIndex = grand() ? st : (score_.treble ? 0 : 1);
                paintStaffItems (g, ml, m, m.staves[staffIndex], treble, (float) sys.top + staffTop (st));
            }
        }
    }

    float yFor (float staffTopY, int pos) const { return staffTopY + sp() * 4.0f - (float) pos * sp() * 0.5f; }

    void paintStaffItems (juce::Graphics& g, const MeasureLayout& ml, const score::Measure& m, const std::vector<score::Item>& items, bool treble, float top)
    {
        const auto s = sp();
        const auto ink = theme::text.withAlpha (0.92f);
        std::map<int, int> shown; // 이 마디에서 이미 붙인 임시표 (diatonic → alter)
        for (size_t idx = 0; idx < items.size(); ++idx)
        {
            const auto& it = items[idx];
            const auto x = xForBeat (ml, m, it.beat);
            g.setColour (ink);
            if (it.rest)
            {
                drawRest (g, it, it.value >= 4.0 ? ml.x + ml.w * 0.5f : x, top);
                continue;
            }
            // 음 자리
            std::vector<int> positions;
            for (auto p : it.pitches)
            {
                const auto sp_ = score::spell (p, score_.fifths);
                const auto pos = score::staffPosition (sp_, treble);
                positions.push_back (pos);
                // 임시표: 조표 · 앞에서 붙인 것과 다르면
                const auto expected = shown.count (sp_.diatonic()) != 0 ? shown[sp_.diatonic()] : score::keyAlter (sp_.step, score_.fifths);
                if (sp_.alter != expected)
                {
                    drawAccidental (g, sp_.alter == 0 ? 0 : sp_.alter, x - s * 1.5f, yFor (top, pos));
                    shown[sp_.diatonic()] = sp_.alter;
                }
                // 덧줄
                g.setColour (ink.withAlpha (0.7f));
                for (int l = -2; l >= pos; l -= 2)
                    g.fillRect (x - s * 0.95f, yFor (top, l) - 0.5f, s * 1.9f, 1.0f);
                for (int l = 10; l <= pos; l += 2)
                    g.fillRect (x - s * 0.95f, yFor (top, l) - 0.5f, s * 1.9f, 1.0f);
                g.setColour (ink);
            }
            const auto hollow = it.value >= 2.0;
            for (size_t k = 0; k < positions.size(); ++k)
            {
                // 2도 화음은 옆으로 비킨다
                const auto shift = k > 0 && positions[k] - positions[k - 1] == 1 ? s * 1.1f : 0.0f;
                drawHead (g, x + shift, yFor (top, positions[k]), hollow);
                if (it.dotted)
                    g.fillEllipse (x + shift + s * 0.95f, yFor (top, positions[k] | 1) - s * 0.2f, s * 0.36f, s * 0.36f);
            }
            if (it.value < 4.0)
            {
                const auto low = *std::min_element (positions.begin(), positions.end());
                const auto high = *std::max_element (positions.begin(), positions.end());
                const auto up = (low + high) / 2.0 < 4.0;
                const auto sx = up ? x + s * 0.58f : x - s * 0.58f;
                const auto from = yFor (top, up ? low : high);
                const auto to = up ? yFor (top, high) - s * 3.4f : yFor (top, low) + s * 3.4f;
                g.fillRect (sx - 0.6f, std::min (from, to), 1.2f, std::abs (to - from));
                // 꼬리 (8분 1개, 16분 2개)
                const auto flags = it.value <= 0.25 ? 2 : it.value <= 0.5 ? 1 : 0;
                for (int f = 0; f < flags; ++f)
                {
                    juce::Path p;
                    const auto y0 = to + (up ? 1.0f : -1.0f) * (float) f * s * 0.85f;
                    p.startNewSubPath (sx, y0);
                    p.cubicTo (sx + s * 0.2f, y0 + (up ? 1.0f : -1.0f) * s * 0.9f, sx + s * 1.3f, y0 + (up ? 1.0f : -1.0f) * s * 1.2f, sx + s * 0.9f, y0 + (up ? 1.0f : -1.0f) * s * 2.4f);
                    g.strokePath (p, juce::PathStrokeType (1.4f));
                }
            }
            // 붙임줄: 다음 칸(다음 마디면 마디 끝까지)
            if (it.tieToNext)
            {
                const auto nextX = idx + 1 < items.size() ? xForBeat (ml, m, items[idx + 1].beat) : ml.x + ml.w + s * 0.4f;
                for (auto pos : positions)
                {
                    const auto y = yFor (top, pos) + (pos >= 4 ? -s * 0.7f : s * 0.7f);
                    juce::Path p;
                    p.startNewSubPath (x + s * 0.6f, y);
                    p.quadraticTo ((x + nextX) * 0.5f, y + (pos >= 4 ? -s * 0.8f : s * 0.8f), nextX - s * 0.6f, y);
                    g.strokePath (p, juce::PathStrokeType (1.1f));
                }
            }
        }
    }

    void drawHead (juce::Graphics& g, float cx, float cy, bool hollow)
    {
        const auto s = sp();
        juce::Path head;
        head.addEllipse (-s * 0.62f, -s * 0.42f, s * 1.24f, s * 0.84f);
        head.applyTransform (juce::AffineTransform::rotation (-0.35f).translated (cx, cy));
        if (hollow)
            g.strokePath (head, juce::PathStrokeType (1.6f));
        else
            g.fillPath (head);
    }

    void drawAccidental (juce::Graphics& g, int alter, float x, float y)
    {
        const auto s = sp();
        juce::Path p;
        if (alter > 0)
        {
            // 샵: 세로 둘 + 기운 가로 둘
            p.addRectangle (x - s * 0.3f, y - s * 1.3f, 1.0f, s * 2.5f);
            p.addRectangle (x + s * 0.25f, y - s * 1.4f, 1.0f, s * 2.5f);
            for (float dy : { -s * 0.45f, s * 0.45f })
            {
                juce::Path bar;
                bar.addRectangle (x - s * 0.6f, y + dy - s * 0.12f, s * 1.2f, s * 0.26f);
                bar.applyTransform (juce::AffineTransform::shear (0.0f, -0.35f).translated (0.0f, (x) * 0.35f));
                p.addPath (bar);
            }
        }
        else if (alter < 0)
        {
            // 플랫: 세로 + 둥근 배
            p.addRectangle (x - s * 0.35f, y - s * 1.8f, 1.1f, s * 2.3f);
            juce::Path belly;
            belly.startNewSubPath (x - s * 0.3f, y - s * 0.1f);
            belly.cubicTo (x + s * 0.6f, y - s * 0.7f, x + s * 0.7f, y + s * 0.1f, x - s * 0.3f, y + s * 0.5f);
            g.strokePath (belly, juce::PathStrokeType (1.4f));
        }
        else
        {
            // 제자리표
            p.addRectangle (x - s * 0.35f, y - s * 1.3f, 1.0f, s * 1.9f);
            p.addRectangle (x + s * 0.3f, y - s * 0.6f, 1.0f, s * 1.9f);
            p.addRectangle (x - s * 0.35f, y - s * 0.55f, s * 0.7f, s * 0.24f);
            p.addRectangle (x - s * 0.35f, y + s * 0.3f, s * 0.7f, s * 0.24f);
        }
        g.fillPath (p);
    }

    void drawRest (juce::Graphics& g, const score::Item& it, float x, float top)
    {
        const auto s = sp();
        if (it.value >= 4.0)
            g.fillRect (x - s * 0.6f, top + s * 1.0f, s * 1.2f, s * 0.5f); // 온쉼표: 넷째 줄에 매달림
        else if (it.value >= 2.0)
            g.fillRect (x - s * 0.6f, top + s * 1.5f, s * 1.2f, s * 0.5f); // 2분쉼표: 셋째 줄 위
        else if (it.value >= 1.0)
        {
            juce::Path p; // 4분쉼표: 번개 모양
            p.startNewSubPath (x - s * 0.2f, top + s * 0.6f);
            p.lineTo (x + s * 0.4f, top + s * 1.4f);
            p.lineTo (x - s * 0.2f, top + s * 2.1f);
            p.lineTo (x + s * 0.4f, top + s * 2.9f);
            p.quadraticTo (x - s * 0.5f, top + s * 2.6f, x + s * 0.1f, top + s * 3.5f);
            g.strokePath (p, juce::PathStrokeType (s * 0.28f));
        }
        else
        {
            const auto hooks = it.value <= 0.25 ? 2 : 1; // 8분 · 16분 쉼표
            for (int h = 0; h < hooks; ++h)
            {
                const auto y = top + s * (1.2f + (float) h);
                g.fillEllipse (x - s * 0.45f, y, s * 0.42f, s * 0.42f);
                g.drawLine (x - s * 0.1f, y + s * 0.3f, x + s * 0.4f, y, 1.2f);
            }
            g.drawLine (x + s * 0.4f, top + s * 1.2f, x - s * 0.1f, top + s * (2.8f + (float) hooks - 1.0f), 1.3f);
        }
        if (it.dotted)
            g.fillEllipse (x + s * 0.7f, top + s * 1.3f, s * 0.36f, s * 0.36f);
    }

    void drawClef (juce::Graphics& g, bool treble, float x, float top)
    {
        const auto s = sp();
        juce::Path p;
        if (treble)
        {
            // 높은음자리표: 둘째 줄(G4)을 감는 소용돌이 + 위로 솟는 줄기 + 아래 갈고리
            const auto gy = top + s * 3.0f, cx = x + s * 1.2f;
            p.startNewSubPath (cx + s * 0.25f, gy + s * 0.15f);
            p.cubicTo (cx - s * 0.6f, gy + s * 0.2f, cx - s * 0.5f, gy - s * 1.0f, cx + s * 0.3f, gy - s * 1.0f);
            p.cubicTo (cx + s * 1.4f, gy - s * 0.9f, cx + s * 1.3f, gy + s * 1.1f, cx + s * 0.1f, gy + s * 1.1f);
            p.cubicTo (cx - s * 1.4f, gy + s * 1.1f, cx - s * 1.3f, gy - s * 1.2f, cx + s * 0.1f, gy - s * 2.2f);
            p.cubicTo (cx + s * 1.1f, gy - s * 3.0f, cx + s * 1.0f, gy - s * 4.6f, cx + s * 0.4f, gy - s * 4.5f);
            p.cubicTo (cx - s * 0.2f, gy - s * 4.4f, cx - s * 0.1f, gy - s * 3.0f, cx + s * 0.1f, gy - s * 2.0f);
            p.lineTo (cx + s * 0.55f, gy + s * 2.2f);
            p.cubicTo (cx + s * 0.6f, gy + s * 3.0f, cx - s * 0.4f, gy + s * 3.0f, cx - s * 0.3f, gy + s * 2.3f);
            g.strokePath (p, juce::PathStrokeType (s * 0.22f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillEllipse (cx - s * 0.62f, gy + s * 1.95f, s * 0.6f, s * 0.6f);
        }
        else
        {
            // 낮은음자리표: 넷째 줄(F3)에서 시작하는 굽은 선 + 두 점
            const auto fy = top + s * 1.0f, cx = x + s * 0.5f;
            g.fillEllipse (cx - s * 0.15f, fy - s * 0.3f, s * 0.7f, s * 0.7f);
            p.startNewSubPath (cx + s * 0.1f, fy + s * 0.05f);
            p.cubicTo (cx + s * 0.3f, fy - s * 1.1f, cx + s * 2.2f, fy - s * 1.1f, cx + s * 2.1f, fy + s * 0.6f);
            p.cubicTo (cx + s * 2.0f, fy + s * 2.0f, cx + s * 0.8f, fy + s * 2.8f, cx - s * 0.1f, fy + s * 3.1f);
            g.strokePath (p, juce::PathStrokeType (s * 0.26f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillEllipse (cx + s * 2.45f, fy - s * 0.75f, s * 0.36f, s * 0.36f);
            g.fillEllipse (cx + s * 2.45f, fy + s * 0.35f, s * 0.36f, s * 0.36f);
        }
    }

    Session& session_;
    juce::Viewport view_;
    Page page_;
    score::Score score_;
    std::vector<System> systems_;
    juce::OwnedArray<a11y::Proxy> proxies_;
    juce::String key_;
    bool hasClip_ = false;
    double lastPlayhead_ = -1.0;
};

} // namespace pd
