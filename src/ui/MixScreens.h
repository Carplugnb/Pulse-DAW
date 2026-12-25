#pragma once

#include "OwnScreens.h"
#include "../plugins/mix/PulseComp.h"
#include "../plugins/mix/PulseDelay.h"
#include "../plugins/mix/PulseDrive.h"
#include "../plugins/mix/PulseEq.h"
#include "../plugins/mix/PulseMotion.h"
#include "../plugins/mix/PulseShape.h"
#include <juce_dsp/juce_dsp.h>

namespace pd
{

/** 큰 그림 하나와 그 아래의 손잡이들: 믹스에 쓰는 이펙트의 화면은 모두 이 모양이다.
    손잡이가 다 들어가지 않으면 옆으로 밀고, 세워 든 폰에서는 여러 줄로 쌓는다. 그림은 어느 크기에서나 보인다. */
class GraphScreen : public juce::Component
{
public:
    GraphScreen (te::Plugin& plugin, own::Processor& p) : controls_ (plugin, p)
    {
        setOpaque (true);
        addAndMakeVisible (view_);
        view_.setViewedComponent (&row_, false);
        view_.setScrollBarsShown (false, false, true, true);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
        addChildComponent (bar_);
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::editorBack); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        if (r.isEmpty() || graph_ == nullptr)
            return;
        const auto count = (int) cells_.size();
        const auto upright = r.getWidth() < 540 && r.getHeight() > r.getWidth();
        const auto tall = r.getHeight() >= 330;
        const auto columns = upright ? juce::jmax (3, r.getWidth() / 86) : count;
        const auto rows = upright ? (count + columns - 1) / juce::jmax (1, columns) : 1;
        const auto cellH = juce::jlimit (82, 112, r.getHeight() * 3 / 10);
        const auto below = r.removeFromBottom (upright ? juce::jmin (rows * cellH, r.getHeight() * 55 / 100) : cellH);
        r.removeFromBottom (6);
        bar_.setVisible (barHeight_ > 0 && tall);
        if (bar_.isVisible())
        {
            bar_.setBounds (r.removeFromBottom (barHeight_));
            r.removeFromBottom (6);
        }
        graph_->setBounds (r);
        view_.setBounds (below);
        const auto cellW = upright ? below.getWidth() / columns : juce::jlimit (76, 124, below.getWidth() / juce::jmax (1, count));
        const auto wide = juce::jmax (below.getWidth(), upright ? 0 : cellW * count);
        row_.setSize (wide, upright ? juce::jmax (below.getHeight(), rows * cellH) : below.getHeight());
        const auto left = upright ? 0 : (wide - cellW * count) / 2;
        for (int i = 0; i < count; ++i)
            cells_[(size_t) i]->setBounds (left + (i % columns) * cellW, (i / columns) * cellH, cellW, juce::jmin (cellH, below.getHeight()));
    }

    // 시험에서 쓴다
    juce::Component& graph() { return *graph_; }
    int numCells() const { return (int) cells_.size(); }
    juce::Component& cell (int i) { return *cells_[(size_t) i]; }
    juce::Component* cellNamed (const juce::String& name)
    {
        for (auto& c : cells_)
            if (c->getTitle() == name)
                return c.get();
        return nullptr;
    }
    juce::Viewport& cellView() { return view_; }

protected:
    void setGraph (std::unique_ptr<juce::Component> g) { graph_ = std::move (g); addAndMakeVisible (*graph_); }
    void setBar (int height) { barHeight_ = height; }
    void clearCells()
    {
        knobs_.clear();
        choices_.clear();
        cells_.clear();
    }
    parts::Knob& knob (int index, const char* label = nullptr)
    {
        auto k = controls_.knob (index, label);
        auto& out = *k;
        out.setTitle (out.label());
        out.onChange = [this] { if (graph_ != nullptr) graph_->repaint(); };
        knobs_.push_back ({ index, &out });
        row_.addAndMakeVisible (out);
        cells_.push_back (std::move (k));
        return out;
    }
    parts::ChoiceCell& choice (int index, const char* label = nullptr)
    {
        auto c = controls_.choice (index, label);
        auto& out = *c;
        choices_.push_back ({ index, &out });
        row_.addAndMakeVisible (out);
        cells_.push_back (std::move (c));
        return out;
    }
    template <typename T> T& addCell (std::unique_ptr<T> c)
    {
        auto& out = *c;
        row_.addAndMakeVisible (out);
        cells_.push_back (std::move (c));
        return out;
    }
    void refreshCells()
    {
        for (auto& [index, k] : knobs_)
            k->refresh();
        for (auto& [index, c] : choices_)
            c->setValue (std::round (controls_.processor().get (index)));
    }
    void dim (int index, bool d)
    {
        for (auto& [i, k] : knobs_)
            if (i == index)
                k->setDimmed (d);
        for (auto& [i, c] : choices_)
            if (i == index)
                c->setDimmed (d);
    }
    /** 그림을 잡고 놓을 때: 되돌리기 한 번으로 묶이게 */
    void grab (std::initializer_list<int> indices, bool on)
    {
        if (paramGestureHook())
            for (auto i : indices)
                if (auto* p = controls_.parameter (i))
                    paramGestureHook() (*p, on);
    }

    OwnControls controls_;
    juce::Component bar_;

private:
    std::unique_ptr<juce::Component> graph_;
    juce::Viewport view_;
    juce::Component row_;
    std::vector<std::unique_ptr<juce::Component>> cells_;
    std::vector<std::pair<int, parts::Knob*>> knobs_;
    std::vector<std::pair<int, parts::ChoiceCell*>> choices_;
    int barHeight_ = 0;
};

//==============================================================================
/** 소리의 주파수 그림: 20 Hz ~ 20 kHz 를 로그로 나눈 자리마다 몇 dB 인지 */
class Spectrum
{
public:
    static constexpr int order = 12, size = 1 << order, places = 200;
    static float freqAt (float x) { return 20.0f * std::pow (1000.0f, x); }
    static float xOf (float f) { return std::log10 (juce::jmax (1.0f, f) / 20.0f) / 3.0f; }

    Spectrum() : work_ ((size_t) size * 2)
    {
        for (int i = 0; i < size; ++i)
            window_[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        db_.fill (-120.0f);
    }
    /** 새로 들은 것이 있으면 다시 셈하고, 없으면 천천히 가라앉힌다. 그릴 것이 달라졌으면 true */
    bool update (const mix::Tap& tap, double rate)
    {
        const auto fresh = tap.read (work_.data(), size, seen_);
        if (! fresh)
        {
            auto moved = false;
            for (auto& v : db_)
                if (v > -119.0f)
                {
                    v = juce::jmax (-120.0f, v - 4.0f);
                    moved = true;
                }
            return moved;
        }
        for (int i = 0; i < size; ++i)
            work_[(size_t) i] *= window_[(size_t) i];
        std::fill (work_.begin() + size, work_.end(), 0.0f);
        fft_.performFrequencyOnlyForwardTransform (work_.data(), true);
        const auto bin = (float) (rate / size);
        for (int p = 0; p < places; ++p)
        {
            const auto low = freqAt (((float) p - 0.5f) / (places - 1)) / bin, high = freqAt (((float) p + 0.5f) / (places - 1)) / bin;
            auto m = 0.0f;
            if (high - low < 1.5f) // 낮은 데서는 칸 사이를 잇는다
            {
                const auto at = 0.5f * (low + high);
                const auto i = juce::jlimit (0, size / 2 - 1, (int) at);
                m = work_[(size_t) i] + (work_[(size_t) i + 1] - work_[(size_t) i]) * (at - (float) i);
            }
            else
                for (int i = juce::jlimit (0, size / 2, (int) std::ceil (low)); i <= juce::jmin (size / 2, (int) high); ++i)
                    m = juce::jmax (m, work_[(size_t) i]);
            // 음악은 높을수록 작다: 옥타브마다 4.5 dB 를 올려 평평하게 보이게
            const auto now = juce::Decibels::gainToDecibels (m * 4.0f / (float) size, -120.0f) + 4.5f * std::log2 (freqAt ((float) p / (places - 1)) / 1000.0f);
            auto& v = db_[(size_t) p];
            v += (now - v) * (now > v ? 0.55f : 0.16f);
        }
        return true;
    }
    float at (int place) const { return db_[(size_t) place]; }
    juce::Path path (juce::Rectangle<float> r, bool closed) const
    {
        juce::Path p;
        for (int i = 0; i < places; ++i)
        {
            const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / (places - 1), r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, (db_[(size_t) i] + 84.0f) / 84.0f));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        if (closed)
        {
            p.lineTo (r.getBottomRight());
            p.lineTo (r.getBottomLeft());
            p.closeSubPath();
        }
        return p;
    }

private:
    juce::dsp::FFT fft_ { order };
    std::array<float, (size_t) size> window_ {};
    std::vector<float> work_;
    std::array<float, places> db_ {};
    unsigned seen_ = 0;
};

//==============================================================================
/** Pulse EQ 의 화면. 점을 끌면 자리와 크기, 두 손가락을 벌리면 폭, 빈 곳을 두 번 톡 하면 새 점. 뒤에는 지금 나는 소리가 그려진다. */
/** 그림 귀퉁이의 작은 안내 글. 곡선이 지나가도 읽히게 바탕을 깐다 */
inline void hint (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Justification where)
{
    g.setFont (theme::small (10.5f));
    const auto w = juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 12.0f);
    const auto box = where.appliedToRectangle (juce::Rectangle<float> (w, 18.0f), r);
    g.setColour (theme::surfaceLowest.withAlpha (0.78f));
    g.fillRoundedRectangle (box, 5.0f);
    g.setColour (theme::textDim);
    g.drawFittedText (text, box.toNearestInt(), juce::Justification::centred, 1, 0.7f);
}

class EqScreen : public GraphScreen, private juce::Timer
{
public:
    EqScreen (te::Plugin& plugin, mix::PulseEqProcessor& p) : GraphScreen (plugin, p), plugin_ (&plugin), eq_ (p)
    {
        auto g = std::make_unique<Canvas> (*this);
        canvas_ = g.get();
        setGraph (std::move (g));
        setBar (46);
        for (int b = 0; b < bands; ++b)
        {
            auto* chip = chips_.add (new Chip (*this, b));
            bar_.addAndMakeVisible (chip);
        }
        ui::style (listen_, ui::Variant::secondary);
        listen_.setButtonText (ui::u8 ("이 대역만 듣기"));
        listen_.setClickingTogglesState (true);
        listen_.onClick = [this] { setListening (listen_.getToggleState()); };
        bar_.addAndMakeVisible (listen_);
        eq_.before().watch (true);
        eq_.after().watch (true);
        choose (3);
        startTimerHz (30);
    }
    ~EqScreen() override
    {
        eq_.listenTo (-1);
        eq_.before().watch (false);
        eq_.after().watch (false);
    }

    static constexpr int bands = mix::PulseEqProcessor::bands;
    using P = mix::PulseEqProcessor;
    int chosen() const { return chosen_; }
    /** 그려 둔 곡선의 이 주파수에서의 높이 (dB) */
    float curveAt (float hz) const { return curve_[(size_t) juce::jlimit (0, Spectrum::places - 1, juce::roundToInt (Spectrum::xOf (hz) * (float) (Spectrum::places - 1)))]; }
    /** 이 대역의 손잡이를 아래에 놓는다 */
    void choose (int band)
    {
        band = juce::jlimit (0, bands - 1, band);
        const auto kind = (int) eq_.get (P::index (band, P::kind));
        if (band == chosen_ && kind == shownKind_)
            return;
        chosen_ = band;
        shownKind_ = kind;
        clearCells();
        // 낮은 화면에는 대역 줄이 없다: 첫 칸에서 고른다
        std::vector<std::pair<float, juce::String>> all;
        for (int b = 0; b < bands; ++b)
            all.push_back ({ (float) b, juce::String (b + 1) + ui::u8 ("번") });
        auto pick = std::make_unique<parts::ChoiceCell> (ui::u8 ("대역"), all);
        pick->setValue ((float) band);
        pick->onChange = [safe = juce::Component::SafePointer<EqScreen> (this)] (float v)
        {
            juce::MessageManager::callAsync ([safe, v] { if (safe != nullptr) safe->choose ((int) v); });
        };
        addCell (std::move (pick));
        choice (P::index (band, P::on), "켜기");
        choice (P::index (band, P::kind), "종류").onChange = [this, i = P::index (band, P::kind)] (float v)
        {
            controls_.set (i, v);
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<EqScreen> (this)] { if (safe != nullptr) safe->choose (safe->chosen_); });
        };
        knob (P::index (band, P::freq), "자리");
        const auto cuts = kind == mix::BandSettings::lowCut || kind == mix::BandSettings::highCut, notch = kind == mix::BandSettings::notch;
        if (! cuts && ! notch)
            knob (P::index (band, P::gain), "크기");
        if (cuts)
            choice (P::index (band, P::slope), "가파름");
        if (kind != mix::BandSettings::tilt)
            knob (P::index (band, P::width), cuts ? "울림" : "좁게");
        if (! cuts && ! notch)
        {
            knob (P::index (band, P::range), "움직임");
            knob (P::index (band, P::threshold), "움직이는 크기");
        }
        choice (P::index (band, P::where), "어디를");
        knob (P::output, "내보내는 크기");
        choice (P::level, "크기 맞추기");
        choice (P::key, "다른 트랙에 맞춰");
        if (eq_isListening())
            eq_.listenTo (chosen_);
        for (auto* c : chips_)
            c->repaint();
        canvas_->repaint();
        resized();
    }
    void setListening (bool on)
    {
        listen_.setToggleState (on, juce::dontSendNotification);
        eq_.listenTo (on ? chosen_ : -1);
    }
    void resized() override
    {
        GraphScreen::resized();
        auto r = bar_.getLocalBounds();
        listen_.setBounds (r.removeFromRight (juce::jmin (130, r.getWidth() / 5)));
        r.removeFromRight (8);
        for (int i = 0; i < chips_.size(); ++i)
            chips_[i]->setBounds (juce::Rectangle<int> (r.getX() + r.getWidth() * i / chips_.size(), r.getY(), r.getWidth() / chips_.size(), r.getHeight()).reduced (3, 1));
    }

    static juce::Colour colourOf (int band)
    {
        static const juce::uint32 all[] = { 0xffff8a80, 0xffffb56b, 0xffffe082, 0xffa5e887, 0xff80e8d6, 0xff8ab4f8, 0xffb79cff, 0xffff9ce0 };
        return juce::Colour (all[(size_t) band % std::size (all)]);
    }

    //==========================================================================
    /** 점과 곡선이 있는 그림 */
    class Canvas : public juce::Component
    {
    public:
        explicit Canvas (EqScreen& o) : owner_ (o) { setViewportIgnoreDragFlag (true); setTitle (ui::u8 ("이퀄라이저 그림")); }

        juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (1.0f).withTrimmedBottom (16.0f); }
        juce::Point<float> pointOf (int band) const
        {
            const auto r = plot();
            const auto s = owner_.eq_.band (band);
            const auto flat = s.cuts() || s.kind == mix::BandSettings::notch;
            return { r.getX() + r.getWidth() * Spectrum::xOf (s.freq), yOf (flat ? 0.0f : s.gain) };
        }
        float yOf (float db) const { const auto r = plot(); return r.getCentreY() - r.getHeight() * 0.5f * db / owner_.scale_; }

        void paint (juce::Graphics& g) override
        {
            const auto all = getLocalBounds().toFloat();
            g.setColour (theme::surfaceLowest);
            g.fillRoundedRectangle (all, 10.0f);
            const auto r = plot();
            juce::Graphics::ScopedSaveState state (g);
            juce::Path clip;
            clip.addRoundedRectangle (all.reduced (1.0f), 10.0f);
            g.reduceClipRegion (clip);
            // 눈금
            g.setFont (theme::small (10.0f));
            for (const auto f : { 30.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
            {
                const auto x = r.getX() + r.getWidth() * Spectrum::xOf (f);
                const auto strong = f == 100.0f || f == 1000.0f || f == 10000.0f;
                g.setColour (strong ? theme::lineStrong.withAlpha (0.8f) : theme::line);
                g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
                g.setColour (theme::textDim);
                g.drawText (f >= 1000.0f ? juce::String ((int) f / 1000) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 20.0f, r.getBottom() + 1.0f, 40.0f, 14.0f), juce::Justification::centred);
            }
            const auto step = owner_.scale_ > 13.0f ? 6 : 3;
            for (int db = -(int) owner_.scale_ + step; db < (int) owner_.scale_; db += step)
            {
                g.setColour (db == 0 ? theme::lineStrong : theme::line);
                g.drawHorizontalLine ((int) yOf ((float) db), r.getX(), r.getRight());
                if (db % (step * 2) == 0)
                {
                    g.setColour (theme::textDim);
                    g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (r.getRight() - 32.0f, yOf ((float) db) - 7.0f, 28.0f, 14.0f), juce::Justification::centredRight);
                }
            }
            // 들어온 소리와 나가는 소리
            g.setColour (theme::textDim.withAlpha (0.14f));
            g.fillPath (owner_.heard_.path (r, true));
            g.setColour (theme::primary.withAlpha (0.20f));
            g.fillPath (owner_.made_.path (r, true));
            g.setColour (theme::primary.withAlpha (0.55f));
            g.strokePath (owner_.made_.path (r, false), juce::PathStrokeType (1.2f));

            // 고른 대역 하나의 모양 · 모두 더한 곡선
            const auto line = [&] (const std::array<float, Spectrum::places>& v)
            {
                juce::Path p;
                for (int i = 0; i < Spectrum::places; ++i)
                {
                    const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / (Spectrum::places - 1), juce::jlimit (r.getY() - 40.0f, r.getBottom() + 40.0f, yOf (v[(size_t) i])));
                    if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
                }
                return p;
            };
            const auto c = colourOf (owner_.chosen_);
            if (owner_.eq_.get (P::index (owner_.chosen_, P::on)) > 0.5f)
            {
                auto one = line (owner_.oneCurve_);
                auto fill = one;
                fill.lineTo (r.getRight(), yOf (0.0f));
                fill.lineTo (r.getX(), yOf (0.0f));
                fill.closeSubPath();
                g.setColour (c.withAlpha (0.18f));
                g.fillPath (fill);
            }
            if (owner_.moving_)
            {
                g.setColour (theme::yellow.withAlpha (0.9f));
                g.strokePath (line (owner_.liveCurve_), juce::PathStrokeType (1.6f));
            }
            g.setColour (theme::text);
            g.strokePath (line (owner_.curve_), juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            for (int pass = 0; pass < 2; ++pass)
                for (int b = 0; b < bands; ++b)
                {
                    const auto chosen = b == owner_.chosen_;
                    if (chosen != (pass == 1))
                        continue;
                    const auto on = owner_.eq_.get (P::index (b, P::on)) > 0.5f;
                    if (! on && ! chosen)
                        continue;
                    const auto at = pointOf (b).withY (juce::jlimit (r.getY() + 12.0f, r.getBottom() - 12.0f, pointOf (b).y));
                    const auto size = chosen ? 28.0f : 22.0f;
                    const auto disc = juce::Rectangle<float> (size, size).withCentre (at);
                    g.setColour (theme::surfaceLowest.withAlpha (0.85f));
                    g.fillEllipse (disc.expanded (2.0f));
                    g.setColour (on ? colourOf (b) : theme::textDim);
                    if (chosen) g.fillEllipse (disc); else g.drawEllipse (disc.reduced (1.0f), 2.0f);
                    g.setColour (chosen ? theme::surfaceLowest : on ? colourOf (b) : theme::textDim);
                    g.setFont (theme::font (12.0f, true));
                    const auto where = (int) owner_.eq_.get (P::index (b, P::where));
                    g.drawText (where == 0 ? juce::String (b + 1) : juce::String (b + 1) + (where == 1 ? "M" : "S"), disc, juce::Justification::centred);
                }
            // 잡고 있는 점의 값: 음이름도 함께
            if (held_ >= 0)
            {
                const auto s = owner_.eq_.band (held_);
                const auto note = 69.0f + 12.0f * std::log2 (s.freq / 440.0f);
                const auto cents = juce::roundToInt ((note - std::round (note)) * 100.0f);
                auto text = own::text (own::Knob::Unit::hertz, s.freq) + "  " + juce::MidiMessage::getMidiNoteName (juce::roundToInt (note), true, true, 3)
                          + (cents == 0 ? juce::String() : (cents > 0 ? " +" : " ") + juce::String (cents));
                text << (s.cuts() || s.kind == mix::BandSettings::notch ? juce::String() : "   " + own::text (own::Knob::Unit::db, s.gain));
                g.setFont (theme::font (13.0f, true));
                const auto w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 20.0f;
                const auto p = pointOf (held_);
                const auto box = juce::Rectangle<float> (w, 26.0f).withCentre ({ juce::jlimit (r.getX() + w * 0.5f + 4.0f, r.getRight() - w * 0.5f - 4.0f, p.x), p.y > r.getY() + 74.0f ? p.y - 48.0f : p.y + 48.0f });
                g.setColour (theme::surfaceHighest);
                g.fillRoundedRectangle (box, 13.0f);
                g.setColour (theme::text);
                g.drawText (text, box, juce::Justification::centred);
            }
            else
            {
                g.setColour (theme::textDim);
                g.setFont (theme::small (10.5f));
                hint (g, ui::u8 ("점 끌기 = 자리 · 크기, 두 손가락 = 폭, 두 번 톡 = 새 점 · 처음으로"), r.reduced (8, 6), juce::Justification::topLeft);
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            touches_[e.source.getIndex()] = e.position;
            if (touches_.size() == 2 && owner_.chosen_ >= 0)
            {
                startPinch();
                return;
            }
            if (touches_.size() != 1)
                return;
            held_ = nearest (e.position);
            if (held_ < 0)
                return;
            owner_.choose (held_);
            offset_ = pointOf (held_) - e.position;
            owner_.grabBand (held_, true);
            grabbed_ = held_;
            haptics::tick();
            repaint();
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            touches_[e.source.getIndex()] = e.position;
            if (pinching_ && touches_.size() >= 2)
            {
                const auto ratio = juce::jlimit (0.1f, 10.0f, spread() / pinchFrom_);
                owner_.controls_.set (P::index (owner_.chosen_, P::width), juce::jlimit (0.1f, 24.0f, pinchQ_ / ratio));
                owner_.changed();
                return;
            }
            if (held_ < 0 || pinching_)
                return;
            move (held_, e.position + offset_);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            touches_.erase (e.source.getIndex());
            if (touches_.size() < 2)
                pinching_ = pinching_ && ! touches_.empty();
            if (! touches_.empty())
                return;
            pinching_ = false;
            if (grabbed_ >= 0)
                owner_.grabBand (grabbed_, false);
            grabbed_ = held_ = -1;
            repaint();
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (const auto b = nearest (e.position); b >= 0)
            {
                // 점을 두 번: 크기를 처음으로
                owner_.choose (b);
                owner_.controls_.set (P::index (b, P::gain), 0.0f);
                owner_.controls_.set (P::index (b, P::range), 0.0f);
                owner_.changed();
                return;
            }
            owner_.addPoint (freqAt (e.position.x), dbAt (e.position.y));
        }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            const auto i = P::index (owner_.chosen_, P::width);
            owner_.controls_.set (i, juce::jlimit (0.1f, 24.0f, owner_.eq_.get (i) * std::exp2 (w.deltaY * 1.5f)));
            owner_.changed();
        }
        float freqAt (float x) const { const auto r = plot(); return juce::jlimit (20.0f, 20000.0f, Spectrum::freqAt ((x - r.getX()) / juce::jmax (1.0f, r.getWidth()))); }
        float dbAt (float y) const { const auto r = plot(); return juce::jlimit (-24.0f, 24.0f, (r.getCentreY() - y) / (r.getHeight() * 0.5f) * owner_.scale_); }

    private:
        void move (int band, juce::Point<float> to)
        {
            const auto s = owner_.eq_.band (band);
            owner_.controls_.set (P::index (band, P::freq), freqAt (to.x));
            auto db = dbAt (to.y);
            if (s.cuts() || s.kind == mix::BandSettings::notch)
            {
                // 위아래로는 울림(폭)
                owner_.controls_.set (P::index (band, P::width), juce::jlimit (0.1f, 24.0f, 0.71f * std::exp2 (db * 0.25f)));
            }
            else
            {
                if (std::abs (db) < 0.35f)
                    db = 0.0f;
                owner_.controls_.set (P::index (band, P::gain), std::round (db * 10.0f) / 10.0f);
            }
            if (! s.on)
                owner_.controls_.set (P::index (band, P::on), 1.0f);
            owner_.changed();
        }
        int nearest (juce::Point<float> at) const
        {
            auto best = -1;
            auto distance = 34.0f;
            for (int b = 0; b < bands; ++b)
            {
                if (owner_.eq_.get (P::index (b, P::on)) < 0.5f && b != owner_.chosen_)
                    continue;
                const auto d = pointOf (b).getDistanceFrom (at) - (b == owner_.chosen_ ? 6.0f : 0.0f);
                if (d < distance)
                {
                    distance = d;
                    best = b;
                }
            }
            return best;
        }
        float spread() const
        {
            const auto a = touches_.begin()->second, b = std::next (touches_.begin())->second;
            return juce::jmax (20.0f, a.getDistanceFrom (b));
        }
        void startPinch()
        {
            pinching_ = true;
            pinchFrom_ = spread();
            pinchQ_ = owner_.eq_.get (P::index (owner_.chosen_, P::width));
            if (grabbed_ < 0)
            {
                grabbed_ = owner_.chosen_;
                owner_.grabBand (grabbed_, true);
            }
        }

        EqScreen& owner_;
        std::map<int, juce::Point<float>> touches_;
        juce::Point<float> offset_;
        int held_ = -1, grabbed_ = -1;
        bool pinching_ = false;
        float pinchFrom_ = 1.0f, pinchQ_ = 1.0f;
    };
    Canvas& canvas() { return *canvas_; }

    /** 빈 곳에 새 점: 쓰지 않는 대역 가운데 가장 가까운 것을 가져온다 */
    void addPoint (float freq, float db)
    {
        auto best = -1;
        auto distance = 1.0e9f;
        for (int b = 0; b < bands; ++b)
        {
            const auto s = eq_.band (b);
            if (s.on && ! s.flat())
                continue;
            const auto d = std::abs (std::log2 (s.freq / freq));
            if (d < distance)
            {
                distance = d;
                best = b;
            }
        }
        if (best < 0)
            return;
        haptics::tick();
        controls_.set (P::index (best, P::kind), (float) mix::BandSettings::bell);
        controls_.set (P::index (best, P::freq), freq);
        controls_.set (P::index (best, P::gain), std::round (db * 10.0f) / 10.0f);
        controls_.set (P::index (best, P::width), 1.0f);
        controls_.set (P::index (best, P::range), 0.0f);
        controls_.set (P::index (best, P::where), 0.0f);
        controls_.set (P::index (best, P::on), 1.0f);
        choose (best);
        changed();
    }

private:
    struct Chip : public juce::Component
    {
        Chip (EqScreen& o, int b) : owner (o), band (b) { setTitle (juce::String (b + 1) + ui::u8 ("번 대역")); }
        void paint (juce::Graphics& g) override
        {
            const auto on = owner.eq_.get (P::index (band, P::on)) > 0.5f, chosen = owner.chosen_ == band;
            auto r = getLocalBounds().toFloat();
            g.setColour (chosen ? theme::surfaceHighest : theme::surfaceHigh);
            g.fillRoundedRectangle (r, 12.0f);
            if (chosen)
            {
                g.setColour (colourOf (band));
                g.drawRoundedRectangle (r.reduced (1.0f), 12.0f, 1.6f);
            }
            const auto colour = on ? colourOf (band) : theme::textDim.withAlpha (0.4f);
            if (r.getWidth() < 62.0f)
            {
                // 세워 든 휴대폰: 주파수를 적을 자리가 없다. 그림 위의 점처럼 색 동그라미 안에 번호를 적는다
                const auto dot = r.withSizeKeepingCentre (22.0f, 22.0f);
                g.setColour (colour);
                if (chosen)
                    g.fillEllipse (dot);
                else
                    g.drawEllipse (dot.reduced (0.9f), 1.8f);
                g.setColour (chosen && on ? theme::background : on ? theme::text : theme::textDim);
                g.setFont (theme::font (12.0f, true));
                g.drawText (juce::String (band + 1), dot, juce::Justification::centred, false);
                return;
            }
            g.setColour (colour);
            g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ r.getX() + 16.0f, r.getCentreY() }));
            g.setColour (on ? theme::text : theme::textDim);
            g.setFont (theme::font (12.0f, chosen));
            const auto s = owner.eq_.band (band);
            g.drawFittedText (own::text (own::Knob::Unit::hertz, s.freq), r.withTrimmedLeft (26.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! getLocalBounds().contains (e.getPosition()) || ui::ScrollGuard::scrolling (e))
                return;
            haptics::tick();
            // 고른 것을 다시 톡 하면 켜고 끈다
            if (owner.chosen_ == band)
            {
                const auto i = P::index (band, P::on);
                owner.controls_.set (i, owner.eq_.get (i) > 0.5f ? 0.0f : 1.0f);
                owner.changed();
            }
            else
                owner.choose (band);
        }
        EqScreen& owner;
        const int band;
    };

    bool eq_isListening() const { return listen_.getToggleState(); }
    void grabBand (int b, bool on) { grab ({ P::index (b, P::freq), P::index (b, P::gain), P::index (b, P::width), P::index (b, P::on) }, on); }
    void changed()
    {
        curveKnown_ = false;
        refresh();
        canvas_->repaint();
    }
    void refresh()
    {
        refreshCells();
        if ((int) eq_.get (P::index (chosen_, P::kind)) != shownKind_)
            choose (chosen_);
        dim (P::index (chosen_, P::threshold), std::abs (eq_.get (P::index (chosen_, P::range))) < 0.05f);
    }
    /** 곡선을 다시 셈한다 (달라졌을 때만). 그림을 다시 그려야 하면 true */
    bool solve()
    {
        const auto s = eq_.settings();
        auto same = curveKnown_ && s.output == last_.output && s.level == last_.level && lastChosen_ == chosen_;
        auto moving = false;
        std::array<float, bands> offsets {};
        for (int b = 0; b < bands; ++b)
        {
            const auto &x = s.band[(size_t) b], &y = last_.band[(size_t) b];
            same = same && x.on == y.on && x.kind == y.kind && x.freq == y.freq && x.gain == y.gain && x.q == y.q && x.slope == y.slope && x.range == y.range && x.where == y.where;
            offsets[(size_t) b] = x.on ? eq_.offset (b) : 0.0f;
            moving = moving || std::abs (offsets[(size_t) b]) > 0.05f;
        }
        if (same && ! moving && ! moving_)
            return false;
        const auto rate = eq_.rate();
        for (int i = 0; i < Spectrum::places; ++i)
        {
            const auto h = std::sin (juce::MathConstants<double>::pi * juce::jmin ((double) Spectrum::freqAt ((float) i / (Spectrum::places - 1)), rate * 0.4999) / rate);
            power_[(size_t) i] = h * h;
        }
        const auto add = [&] (std::array<float, Spectrum::places>& to, const mix::BandSettings& b, float gain)
        {
            mix::Coefs c[4];
            const auto n = mix::makeSections (b, gain, rate, c);
            for (int i = 0; i < Spectrum::places; ++i)
            {
                auto p = 1.0;
                for (int k = 0; k < n; ++k)
                    p *= c[k].power (power_[(size_t) i]);
                to[(size_t) i] += (float) (10.0 * std::log10 (juce::jmax (1.0e-12, p)));
            }
        };
        curve_.fill (0.0f);
        oneCurve_.fill (0.0f);
        auto top = 0.0f;
        for (int b = 0; b < bands; ++b)
        {
            const auto& x = s.band[(size_t) b];
            if (! x.on)
                continue;
            top = juce::jmax (top, std::abs (x.gain), x.moves() ? std::abs (x.gain + x.range) : 0.0f);
            if (! x.flat())
                add (curve_, x, x.gain);
            if (b == chosen_)
                add (oneCurve_, x, x.gain);
        }
        liveCurve_ = curve_;
        if (moving)
        {
            liveCurve_.fill (0.0f);
            for (int b = 0; b < bands; ++b)
                if (s.band[(size_t) b].on && ! s.band[(size_t) b].flat())
                    add (liveCurve_, s.band[(size_t) b], s.band[(size_t) b].gain + offsets[(size_t) b]);
        }
        moving_ = moving;
        scale_ = top > 11.5f ? 26.0f : 13.0f;
        last_ = s;
        lastChosen_ = chosen_;
        curveKnown_ = true;
        return true;
    }
    void timerCallback() override
    {
        refresh();
        if (! ui::onScreen (*this))
            return;
        const auto a = heard_.update (eq_.before(), eq_.rate()), b = made_.update (eq_.after(), eq_.rate());
        const auto c = solve();
        if (a || b || c)
            canvas_->repaint();
        if (c)
            for (auto* chip : chips_)
                chip->repaint();
    }

    te::Plugin::Ptr plugin_;
    mix::PulseEqProcessor& eq_;
    Canvas* canvas_ = nullptr;
    juce::OwnedArray<Chip> chips_;
    juce::TextButton listen_;
    Spectrum heard_, made_;
    std::array<float, Spectrum::places> curve_ {}, oneCurve_ {}, liveCurve_ {};
    std::array<double, Spectrum::places> power_ {};
    mix::Equalizer::Settings last_;
    int chosen_ = -1, shownKind_ = -1, lastChosen_ = -1;
    float scale_ = 13.0f;
    bool curveKnown_ = false, moving_ = false;
};

//==============================================================================
/** Pulse Comp 의 화면: 흘러가는 소리와 줄어든 양. 기준선을 끌고, '소리에 맞추기' 로 저절로 정한다. */
class CompScreen : public GraphScreen, private juce::Timer
{
public:
    using P = mix::PulseCompProcessor;
    CompScreen (te::Plugin& plugin, P& p) : GraphScreen (plugin, p), plugin_ (&plugin), comp_ (p)
    {
        auto g = std::make_unique<TouchGraph> ([this] (juce::Graphics& gr, juce::Rectangle<float> r) { draw (gr, r); });
        g->onDown = [this] (juce::Point<float> at) { held_ = true; grab ({ P::threshold }, true); drag (at); };
        g->onDrag = [this] (juce::Point<float> at) { drag (at); };
        g->onUp = [this] { held_ = false; grab ({ P::threshold }, false); };
        setGraph (std::move (g));
        setBar (46);
        ui::style (fit_, ui::Variant::primary);
        fit_.setButtonText (ui::u8 ("소리에 맞추기"));
        fit_.setTooltip (ui::u8 ("방금 들은 소리에 맞춰 기준을 저절로 정해요"));
        fit_.onClick = [this] { fit(); };
        bar_.addAndMakeVisible (fit_);
        bar_.addAndMakeVisible (say_);
        say_.setFont (theme::font (12.5f));
        say_.setColour (juce::Label::textColourId, theme::textDim);
        say_.setMinimumHorizontalScale (0.7f);
        rebuild();
        startTimerHz (30);
    }

    /** 최근에 들은 소리를 평균 3 dB 쯤 누르게 (치찰음 · 문은 그 자리에 맞게) */
    void fit()
    {
        haptics::tick();
        if (comp_.listened() < 0.6f)
        {
            note_ = ui::u8 ("먼저 재생해 주세요. 몇 초만 들으면 돼요.");
            noteLeft_ = 90;
            return;
        }
        grab ({ P::threshold }, true);
        controls_.set (P::threshold, std::round (comp_.suggestThreshold (3.0f) * 2.0f) / 2.0f);
        grab ({ P::threshold }, false);
        note_ = ui::u8 ("기준을 ") + own::text (own::Knob::Unit::db, comp_.get (P::threshold)) + ui::u8 (" 로 맞췄어요");
        noteLeft_ = 90;
        graph().repaint();
    }
    juce::TextButton& fitButton() { return fit_; }
    void resized() override
    {
        GraphScreen::resized();
        auto r = bar_.getLocalBounds();
        fit_.setBounds (r.removeFromLeft (132).reduced (0, 1));
        r.removeFromLeft (10);
        say_.setBounds (r);
    }

private:
    void rebuild()
    {
        style_ = (int) comp_.get (P::style);
        const auto ess = style_ == mix::Compressor::deess, gate = style_ == mix::Compressor::gate;
        clearCells();
        choice (P::style, "방식").onChange = [this] (float v)
        {
            controls_.set (P::style, v);
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<CompScreen> (this)] { if (safe != nullptr) safe->rebuild(); });
        };
        knob (P::threshold, gate ? "열리는 크기" : "기준");
        knob (P::ratio);
        if (ess)
            knob (P::focus);
        knob (P::attack, gate ? "여는 빠르기" : nullptr);
        if (gate)
            knob (P::hold);
        knob (P::release, gate ? "닫는 빠르기" : nullptr);
        knob (P::range);
        if (! ess && ! gate)
        {
            knob (P::knee);
            choice (P::autoRelease);
            knob (P::makeup);
            choice (P::autoMakeup);
            knob (P::warmth);
        }
        knob (P::mix);
        if (! ess)
            knob (P::lowCut);
        choice (P::key);
        choice (P::hearKey);
        resized();
    }
    void drag (juce::Point<float> at)
    {
        controls_.set (P::threshold, juce::jlimit (-70.0f, 0.0f, std::round ((6.0f - at.y * 72.0f) * 2.0f) / 2.0f));
        graph().repaint();
    }
    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto y = [&r] (float db) { return r.getY() + r.getHeight() * juce::jlimit (0.0f, 1.0f, (6.0f - db) / 72.0f); };
        g.setFont (theme::small (10.0f));
        for (const auto db : { 0, -12, -24, -36, -48, -60 })
        {
            g.setColour (theme::line);
            g.drawHorizontalLine ((int) y ((float) db), r.getX(), r.getRight());
            g.setColour (theme::textDim);
            g.drawText (juce::String (db), juce::Rectangle<float> (r.getRight() - 26.0f, y ((float) db) - 6.0f, 24.0f, 12.0f), juce::Justification::centredRight);
        }
        const auto curveWide = juce::jmin (r.getHeight(), r.getWidth() * 0.28f);
        const auto flow = r.withTrimmedRight (curveWide + 14.0f);
        // 흘러가는 소리 (회색) · 줄이고 난 뒤 (파랑) · 줄인 양 (위에서 내려오는 노랑)
        const auto now = comp_.drawn();
        const auto count = juce::jmin (P::history - 8, juce::jmax (60, (int) (flow.getWidth() / 2.0f)));
        juce::Path in, out, cut;
        const auto x = [&] (int i) { return flow.getX() + flow.getWidth() * (float) i / (float) (count - 1); };
        in.startNewSubPath (flow.getBottomLeft());
        out.startNewSubPath (flow.getBottomLeft());
        cut.startNewSubPath (flow.getTopLeft());
        for (int i = 0; i < count; ++i)
        {
            const auto at = now - (unsigned) count + (unsigned) i;
            const auto known = now >= (unsigned) count || (unsigned) i >= (unsigned) count - now;
            const auto level = known ? comp_.heardAt (at) : -100.0f, down = known ? comp_.reducedAt (at) : 0.0f;
            in.lineTo (x (i), y (level));
            out.lineTo (x (i), y (level + down));
            cut.lineTo (x (i), flow.getY() + flow.getHeight() * juce::jlimit (0.0f, 1.0f, -down / 36.0f));
        }
        in.lineTo (flow.getBottomRight());
        out.lineTo (flow.getBottomRight());
        cut.lineTo (flow.getTopRight());
        in.closeSubPath();
        out.closeSubPath();
        cut.closeSubPath();
        g.setColour (theme::textDim.withAlpha (0.28f));
        g.fillPath (in);
        g.setColour (theme::primary.withAlpha (0.45f));
        g.fillPath (out);
        g.setColour (theme::yellow.withAlpha (0.75f));
        g.fillPath (cut);

        // 기준선
        const auto s = comp_.settings();
        g.setColour (held_ ? theme::text : theme::primary);
        g.fillRect (juce::Rectangle<float> (r.getX(), y (s.threshold) - 1.0f, r.getWidth(), 2.0f));
        const auto tag = ui::u8 ("기준 ") + own::text (own::Knob::Unit::db, s.threshold);
        g.setFont (theme::font (11.0f, true));
        const auto w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), tag) + 14.0f;
        const auto box = juce::Rectangle<float> (r.getX() + 2.0f, y (s.threshold) - 10.0f, w, 20.0f);
        g.fillRoundedRectangle (box, 10.0f);
        g.setColour (held_ ? theme::surfaceLowest : theme::onPrimary);
        g.drawText (tag, box, juce::Justification::centred);

        // 들어간 크기 → 나온 크기
        const auto side = juce::Rectangle<float> (r.getRight() - curveWide, r.getY(), curveWide, r.getHeight());
        juce::Path p;
        for (int i = 0; i <= 72; ++i)
        {
            const auto level = -66.0f + (float) i;
            const juce::Point<float> pt (side.getX() + side.getWidth() * (float) i / 72.0f, y (level + mix::Compressor::curve (s, level)));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (theme::line);
        g.drawLine (side.getX(), y (-66.0f), side.getRight(), y (6.0f), 1.0f);
        g.setColour (theme::text);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (now > 0)
        {
            const auto level = comp_.heardAt (now - 1);
            if (level > -66.0f)
            {
                g.setColour (theme::yellow);
                g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ side.getX() + side.getWidth() * juce::jlimit (0.0f, 1.0f, (level + 66.0f) / 72.0f), y (level + comp_.reducedAt (now - 1)) }));
            }
        }
    }
    void timerCallback() override
    {
        refreshCells();
        if ((int) comp_.get (P::style) != style_)
            rebuild();
        if (! ui::onScreen (*this))
            return;
        const auto now = comp_.drawn();
        if (now != lastDrawn_)
        {
            lastDrawn_ = now;
            graph().repaint();
        }
        if (noteLeft_ > 0)
            --noteLeft_;
        const auto down = now > 0 ? comp_.reducedAt (now - 1) : 0.0f;
        slowDown_ += (down - slowDown_) * 0.15f;
        const auto text = noteLeft_ > 0 ? note_
                        : style_ == mix::Compressor::gate ? (slowDown_ < -1.0f ? ui::u8 ("닫혀 있어요") : ui::u8 ("열려 있어요"))
                        : slowDown_ < -0.2f ? ui::u8 ("지금 ") + juce::String (-slowDown_, 1) + ui::u8 (" dB 줄이는 중")
                                            : ui::u8 ("기준선을 위아래로 끌거나, 재생하고 '소리에 맞추기' 를 눌러요");
        say_.setText (text, juce::dontSendNotification);
    }

    te::Plugin::Ptr plugin_;
    P& comp_;
    juce::TextButton fit_;
    juce::Label say_;
    juce::String note_;
    int style_ = -1, noteLeft_ = 0;
    unsigned lastDrawn_ = 0;
    float slowDown_ = 0.0f;
    bool held_ = false;
};

//==============================================================================
/** Pulse Delay 의 화면: 되풀이되는 메아리를 막대로 (위 = 왼쪽, 아래 = 오른쪽). 끌면 간격과 되풀이가 바뀐다. */
class DelayScreen : public GraphScreen, private juce::Timer
{
public:
    using P = mix::PulseDelayProcessor;
    DelayScreen (te::Plugin& plugin, P& p) : GraphScreen (plugin, p), plugin_ (&plugin), delay_ (p)
    {
        auto g = std::make_unique<TouchGraph> ([this] (juce::Graphics& gr, juce::Rectangle<float> r) { draw (gr, r); });
        g->onDown = [this] (juce::Point<float> at)
        {
            from_ = at;
            feedback0_ = delay_.get (P::feedback);
            time0_ = delay_.get (P::left);
            beat0_ = delay_.get (P::beatLeft);
            grab ({ P::feedback, P::left, P::beatLeft }, true);
        };
        g->onDrag = [this] (juce::Point<float> at)
        {
            controls_.set (P::feedback, juce::jlimit (0.0f, 1.05f, feedback0_ + (from_.y - at.y) * 1.2f));
            if (delay_.get (P::sync) > 0.5f)
                controls_.set (P::beatLeft, juce::jlimit (0.0f, 12.0f, std::round (beat0_ + (at.x - from_.x) * 12.0f)));
            else
                controls_.set (P::left, juce::jlimit (0.005f, 3.0f, time0_ * std::exp2 ((at.x - from_.x) * 5.0f)));
            graph().repaint();
        };
        g->onUp = [this] { grab ({ P::feedback, P::left, P::beatLeft }, false); };
        setGraph (std::move (g));
        rebuild();
        startTimerHz (15);
    }

private:
    void rebuild()
    {
        synced_ = delay_.get (P::sync) > 0.5f;
        clearCells();
        choice (P::style);
        choice (P::sync).onChange = [this] (float v)
        {
            controls_.set (P::sync, v);
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<DelayScreen> (this)] { if (safe != nullptr) safe->rebuild(); });
        };
        if (synced_)
        {
            choice (P::beatLeft);
            choice (P::beatRight);
        }
        else
        {
            knob (P::left);
            knob (P::right);
        }
        for (auto i : { P::feedback, P::mix, P::bounce, P::lowCut, P::highCut, P::duck, P::blur, P::drive, P::wow, P::width })
            knob (i);
        choice (P::freeze);
        resized();
    }
    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto bpm = delay_.bpm();
        const auto s = delay_.settings (bpm);
        const auto beat = 60.0f / (float) bpm;
        const auto span = juce::jlimit (beat * 2.0f, 12.0f, juce::jmax (s.left, s.right) * 7.5f);
        const auto x = [&] (float seconds) { return r.getX() + 6.0f + (r.getWidth() - 12.0f) * seconds / span; };
        g.setFont (theme::small (10.0f));
        for (int b = 0; (float) b * beat < span; ++b)
        {
            g.setColour (b % 4 == 0 ? theme::lineStrong : theme::line);
            g.drawVerticalLine ((int) x ((float) b * beat), r.getY(), r.getBottom());
        }
        const auto middle = r.getCentreY(), tall = r.getHeight() * 0.46f;
        const auto bar = [&] (float seconds, float level, bool up, juce::Colour c)
        {
            if (level < 0.004f || seconds > span)
                return;
            const auto h = tall * juce::jlimit (0.0f, 1.0f, 1.0f + 20.0f * std::log10 (level) / 48.0f);
            const auto w = juce::jlimit (4.0f, 14.0f, r.getWidth() / 60.0f);
            const auto spread = s.blur * 0.5f * juce::jmax (s.left, s.right);
            if (s.blur > 0.02f)
            {
                g.setColour (c.withAlpha (0.18f));
                g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (x (seconds), up ? middle - h : middle, x (juce::jmin (span, seconds + spread)), up ? middle : middle + h), 4.0f);
            }
            g.setColour (c);
            g.fillRoundedRectangle (juce::Rectangle<float> (x (seconds) - w * 0.5f, up ? middle - h : middle + 1.0f, w, h), 3.0f);
        };
        bar (0.0f, 1.0f, true, theme::text.withAlpha (0.55f));
        bar (0.0f, 1.0f, false, theme::text.withAlpha (0.55f));
        const auto wet = juce::jmin (1.0f, s.mix * 2.0f);
        if (s.bounce > 0.5f)
        {
            auto level = wet;
            auto at = 0.0f;
            for (int i = 0; i < 48; ++i)
            {
                at += i % 2 == 0 ? s.left : s.right;
                bar (at, level, i % 2 == 0, i % 2 == 0 ? theme::primary : theme::green);
                level *= s.freeze ? 1.0f : juce::jmin (1.0f, s.feedback);
            }
        }
        else
            for (int side = 0; side < 2; ++side)
            {
                auto level = wet;
                for (int i = 1; i < 48; ++i)
                {
                    bar ((side == 0 ? s.left : s.right) * (float) i, level, side == 0, side == 0 ? theme::primary : theme::green);
                    level *= s.freeze ? 1.0f : juce::jmin (1.0f, s.feedback);
                }
            }
        g.setColour (theme::textDim);
        hint (g, ui::u8 ("왼쪽 ") + own::text (own::Knob::Unit::seconds, s.left) + ui::u8 (" · 오른쪽 ") + own::text (own::Knob::Unit::seconds, s.right), r, juce::Justification::topRight);
        hint (g, ui::u8 ("끌어서: 가로 간격 · 세로 되풀이"), r, juce::Justification::bottomRight);
    }
    void timerCallback() override
    {
        refreshCells();
        if ((delay_.get (P::sync) > 0.5f) != synced_)
            rebuild();
        if (ui::onScreen (*this))
            graph().repaint();
    }

    te::Plugin::Ptr plugin_;
    P& delay_;
    juce::Point<float> from_;
    float feedback0_ = 0, time0_ = 0, beat0_ = 0;
    bool synced_ = true;
};

//==============================================================================
/** Pulse Shape 의 화면: 한 바퀴의 곡선을 손가락으로 그린다. 점은 끌고, 점 사이를 위아래로 끌면 휜다. */
class ShapeScreen : public GraphScreen, private juce::Timer
{
public:
    using P = mix::PulseShapeProcessor;
    ShapeScreen (Session& session, te::Plugin& plugin, P& p) : GraphScreen (plugin, p), session_ (session), plugin_ (&plugin), shape_ (p)
    {
        auto g = std::make_unique<TouchGraph> ([this] (juce::Graphics& gr, juce::Rectangle<float> r) { draw (gr, r); });
        g->onDown = [this] (juce::Point<float> at) { session_.beginPluginChange (*plugin_); take (at); }; // 점은 손잡이가 아니라서 통째로 적어 되돌린다
        g->onDrag = [this] (juce::Point<float> at) { drag (at); };
        g->onUp = [this] { point_ = bend_ = -1; saved(); graph().repaint(); };
        g->onDoubleTap = [this] { remove(); };
        setGraph (std::move (g));
        for (auto i : { P::length, P::key })
            choice (i);
        for (auto i : { P::volume, P::filter, P::pan, P::smooth, P::mix })
            knob (i);
        choice (P::highpass);
        knob (P::ring);
        knob (P::shift);
        knob (P::sensitivity);
        startTimerHz (30);
    }

private:
    void saved()
    {
        session_.endPluginChange (*plugin_, "Shape the curve");
        session_.edit().markAsChanged();
    }
    void take (juce::Point<float> at)
    {
        haptics::tick();
        auto nodes = shape_.nodes();
        const auto y = 1.0f - at.y;
        point_ = bend_ = -1;
        auto best = 0.07f;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const auto dx = nodes[i].x - at.x, dy = (nodes[i].y - y) * 0.5f;
            if (const auto d = std::sqrt (dx * dx + dy * dy); d < best)
            {
                best = d;
                point_ = (int) i;
            }
        }
        last_ = point_;
        if (point_ >= 0)
            return;
        // 선 위를 잡으면 휘고, 떨어진 곳을 톡 하면 새 점
        if (std::abs (P::curve (nodes, at.x) - y) < 0.12f)
        {
            for (size_t i = 0; i + 1 < nodes.size(); ++i)
                if (at.x >= nodes[i].x && at.x < nodes[i + 1].x && std::abs (nodes[i].y - nodes[i + 1].y) > 0.02f)
                    bend_ = (int) i;
            if (bend_ >= 0)
            {
                bendFrom_ = nodes[(size_t) bend_].bend;
                from_ = at;
                return;
            }
        }
        if (nodes.size() < 64)
        {
            const auto where = std::find_if (nodes.begin(), nodes.end(), [&] (const auto& n) { return n.x > at.x; });
            point_ = last_ = (int) (where - nodes.begin());
            nodes.insert (where, { at.x, y, 0.0f });
            shape_.setNodes (nodes);
            drag (at);
        }
    }
    void drag (juce::Point<float> at)
    {
        auto nodes = shape_.nodes();
        if (bend_ >= 0 && bend_ + 1 < (int) nodes.size())
        {
            const auto rises = nodes[(size_t) bend_ + 1].y > nodes[(size_t) bend_].y;
            nodes[(size_t) bend_].bend = juce::jlimit (-1.0f, 1.0f, bendFrom_ + (at.y - from_.y) * (rises ? 2.2f : -2.2f));
        }
        else if (juce::isPositiveAndBelow (point_, (int) nodes.size()))
        {
            const auto i = (size_t) point_;
            nodes[i].y = juce::jlimit (0.0f, 1.0f, 1.0f - at.y);
            if (nodes[i].y > 0.97f) nodes[i].y = 1.0f;
            if (nodes[i].y < 0.03f) nodes[i].y = 0.0f;
            if (i > 0 && i + 1 < nodes.size())
            {
                const auto grid = 16.0f, near = std::round (at.x * grid) / grid;
                nodes[i].x = juce::jlimit (nodes[i - 1].x, nodes[i + 1].x, std::abs (near - at.x) < 0.012f ? near : at.x);
            }
        }
        else
            return;
        shape_.setNodes (nodes);
        graph().repaint();
    }
    void remove()
    {
        auto nodes = shape_.nodes();
        if (last_ > 0 && last_ + 1 < (int) nodes.size())
        {
            session_.beginPluginChange (*plugin_);
            nodes.erase (nodes.begin() + last_);
            shape_.setNodes (nodes);
            saved();
        }
        point_ = last_ = -1;
        graph().repaint();
    }
    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        for (int i = 0; i <= 16; ++i)
        {
            g.setColour (i % 4 == 0 ? theme::lineStrong : theme::line);
            g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) i / 16.0f), r.getY(), r.getBottom());
        }
        const auto& nodes = shape_.nodes();
        juce::Path p;
        const auto many = juce::jmax (120, (int) (r.getWidth() / 2.0f));
        for (int i = 0; i <= many; ++i)
        {
            const auto x = (float) i / (float) many;
            const juce::Point<float> pt (r.getX() + r.getWidth() * x, r.getBottom() - r.getHeight() * P::curve (nodes, juce::jmin (0.9999f, x)));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        auto fill = p;
        fill.lineTo (r.getBottomRight());
        fill.lineTo (r.getBottomLeft());
        fill.closeSubPath();
        g.setColour (theme::primary.withAlpha (0.18f));
        g.fillPath (fill);
        g.setColour (theme::primary);
        g.strokePath (p, juce::PathStrokeType (2.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const auto held = (int) i == point_;
            g.setColour (held ? theme::text : theme::primary);
            g.fillEllipse (juce::Rectangle<float> (held ? 16.0f : 11.0f, held ? 16.0f : 11.0f).withCentre ({ r.getX() + r.getWidth() * nodes[i].x, r.getBottom() - r.getHeight() * nodes[i].y }));
        }
        if (const auto at = shape_.position(); at >= 0.0f)
        {
            const auto x = at + shape_.get (P::shift) * 0.0f;
            const auto place = juce::Point<float> (r.getX() + r.getWidth() * x, r.getBottom() - r.getHeight() * P::curve (nodes, x));
            g.setColour (theme::text.withAlpha (0.35f));
            g.drawVerticalLine ((int) place.x, r.getY(), r.getBottom());
            g.setColour (theme::yellow);
            g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (place));
        }
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.5f));
        hint (g, ui::u8 ("톡 = 점 놓기 · 선을 끌면 휘어요 · 두 번 톡 = 지우기"), r, juce::Justification::topRight);
    }
    void timerCallback() override
    {
        refreshCells();
        const auto keyed = shape_.get (P::key) > 0.5f, filters = shape_.get (P::filter) > 0.001f;
        dim (P::sensitivity, ! keyed);
        dim (P::shift, keyed);
        dim (P::ring, ! filters);
        dim (P::highpass, ! filters);
        if (! ui::onScreen (*this))
            return;
        const auto at = shape_.position();
        if (at >= 0.0f || lastPosition_ >= 0.0f || shape_.getCurrentProgram() != program_)
            graph().repaint();
        lastPosition_ = at;
        program_ = shape_.getCurrentProgram();
    }

    Session& session_;
    te::Plugin::Ptr plugin_;
    P& shape_;
    int point_ = -1, bend_ = -1, last_ = -1, program_ = -1;
    float bendFrom_ = 0.0f, lastPosition_ = -1.0f;
    juce::Point<float> from_;
};

//==============================================================================
/** Pulse Motion 의 화면: 좌우의 물결. 끌면 빠르기와 깊이. */
class MotionScreen : public GraphScreen, private juce::Timer
{
public:
    using P = mix::PulseMotionProcessor;
    MotionScreen (te::Plugin& plugin, P& p) : GraphScreen (plugin, p), plugin_ (&plugin), motion_ (p)
    {
        auto g = std::make_unique<TouchGraph> ([this] (juce::Graphics& gr, juce::Rectangle<float> r) { draw (gr, r); });
        g->onDown = [this] (juce::Point<float> at) { from_ = at; rate0_ = motion_.get (P::rate); depth0_ = motion_.get (P::depth); grab ({ P::rate, P::depth }, true); };
        g->onDrag = [this] (juce::Point<float> at)
        {
            controls_.set (P::rate, juce::jlimit (0.03f, 10.0f, rate0_ * std::exp2 ((at.x - from_.x) * 5.0f)));
            controls_.set (P::depth, juce::jlimit (0.0f, 1.0f, depth0_ + (from_.y - at.y)));
            graph().repaint();
        };
        g->onUp = [this] { grab ({ P::rate, P::depth }, false); };
        setGraph (std::move (g));
        choice (P::kind);
        knob (P::rate);
        choice (P::sync);
        for (auto i : { P::depth, P::feedback, P::mix, P::width })
            knob (i);
        choice (P::fast);
        startTimerHz (30);
    }

private:
    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto kind = (int) motion_.get (P::kind);
        const auto turning = kind == P::rotary, group = kind == P::ensemble;
        const auto speed = turning ? (motion_.get (P::fast) > 0.5f ? 6.7f : 0.8f) : group ? 0.62f : motion_.shownSpeed();
        const auto depth = turning ? 0.8f : group ? 0.6f : motion_.get (P::depth);
        const auto width = motion_.get (P::width);
        for (int side = 0; side < 2; ++side)
        {
            juce::Path p;
            const auto offset = side == 0 ? 0.0f : kind == P::chorus ? 0.5f : 0.25f * width + (turning ? 0.06f : 0.0f);
            for (int i = 0; i <= 200; ++i)
            {
                const auto t = (float) i / 200.0f * 2.5f + phase_ + offset;
                const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / 200.0f, r.getCentreY() - r.getHeight() * 0.42f * depth * std::sin (juce::MathConstants<float>::twoPi * t));
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            g.setColour ((side == 0 ? theme::primary : theme::green).withAlpha (0.9f));
            g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.5f));
        g.drawText (juce::String (speed, speed < 1.0f ? 2 : 1) + " Hz", r, juce::Justification::topRight);
        if (! turning && ! group)
            hint (g, ui::u8 ("끌어서: 가로 빠르기 · 세로 깊이"), r, juce::Justification::bottomRight);
    }
    void timerCallback() override
    {
        refreshCells();
        const auto kind = (int) motion_.get (P::kind);
        const auto turning = kind == P::rotary, group = kind == P::ensemble;
        dim (P::rate, turning || group || motion_.get (P::sync) > 0.5f);
        dim (P::sync, turning || group);
        dim (P::depth, turning || group);
        dim (P::feedback, kind != P::flanger && kind != P::phaser);
        dim (P::fast, ! turning);
        if (! ui::onScreen (*this))
            return;
        const auto speed = turning ? (motion_.get (P::fast) > 0.5f ? 6.7f : 0.8f) : group ? 0.62f : motion_.shownSpeed();
        phase_ += juce::jmin (0.2f, speed / 30.0f);
        phase_ -= std::floor (phase_);
        graph().repaint();
    }

    te::Plugin::Ptr plugin_;
    P& motion_;
    juce::Point<float> from_;
    float rate0_ = 0, depth0_ = 0, phase_ = 0;
};

//==============================================================================
/** Pulse Drive 의 화면: 들어간 소리가 어떤 모양으로 나오는지. 끌면 세기와 밝기. */
class DriveScreen : public GraphScreen, private juce::Timer
{
public:
    using P = mix::PulseDriveProcessor;
    DriveScreen (te::Plugin& plugin, P& p) : GraphScreen (plugin, p), plugin_ (&plugin), drive_ (p)
    {
        auto g = std::make_unique<TouchGraph> ([this] (juce::Graphics& gr, juce::Rectangle<float> r) { draw (gr, r); });
        g->onDown = [this] (juce::Point<float> at) { from_ = at; amount0_ = drive_.get (P::amount); tone0_ = drive_.get (P::tone); grab ({ P::amount, P::tone }, true); };
        g->onDrag = [this] (juce::Point<float> at)
        {
            controls_.set (P::amount, juce::jlimit (0.0f, 1.0f, amount0_ + (from_.y - at.y)));
            controls_.set (P::tone, juce::jlimit (0.0f, 1.0f, tone0_ + (at.x - from_.x)));
        };
        g->onUp = [this] { grab ({ P::amount, P::tone }, false); };
        setGraph (std::move (g));
        choice (P::kind);
        for (auto i : { P::amount, P::tone, P::bass, P::middle, P::treble, P::keepLow, P::squash, P::output, P::mix })
            knob (i);
        startTimerHz (15);
    }

private:
    /** 물결 하나를 진짜 셈에 흘려 본다 (값이 달라졌을 때만) */
    void solve()
    {
        std::array<float, P::mix + 1> now {};
        for (int i = 0; i <= P::mix; ++i)
            now[(size_t) i] = drive_.get (i);
        if (now == last_)
            return;
        last_ = now;
        P probe;
        for (int i = 0; i <= P::mix; ++i)
            probe.parameter (i)->setValue (drive_.parameter (i)->getValue());
        constexpr int size = 480;
        probe.prepareToPlay (48000.0, size);
        juce::AudioBuffer<float> buffer (2, size);
        juce::MidiBuffer none;
        for (int rep = 0; rep < 8; ++rep)
        {
            for (int i = 0; i < size; ++i)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, i, 0.5f * std::sin (juce::MathConstants<float>::twoPi * (float) i / (float) size * 2.0f)); // 200 Hz
            probe.processBlock (buffer, none);
        }
        for (int i = 0; i < size; ++i)
            wave_[(size_t) i] = buffer.getSample (0, i);
        graph().repaint();
    }
    void draw (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto path = [&] (auto&& value, float peak)
        {
            juce::Path p;
            for (int i = 0; i < 480; i += 2)
            {
                const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / 478.0f, r.getCentreY() - r.getHeight() * 0.44f * value (i) / peak);
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            return p;
        };
        auto peak = 0.5f;
        for (auto v : wave_)
            peak = juce::jmax (peak, std::abs (v));
        g.setColour (theme::textDim.withAlpha (0.5f));
        g.strokePath (path ([] (int i) { return 0.5f * std::sin (juce::MathConstants<float>::twoPi * (float) i / 240.0f); }, peak), juce::PathStrokeType (1.4f));
        g.setColour (theme::primary);
        g.strokePath (path ([this] (int i) { return wave_[(size_t) i]; }, peak), juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.5f));
        hint (g, ui::u8 ("가는 선 = 들어간 소리 · 굵은 선 = 나온 소리"), r, juce::Justification::topRight);
        hint (g, ui::u8 ("끌어서: 세로 세기 · 가로 밝기"), r, juce::Justification::bottomRight);
    }
    void timerCallback() override
    {
        refreshCells();
        if (ui::onScreen (*this))
            solve();
    }

    te::Plugin::Ptr plugin_;
    P& drive_;
    juce::Point<float> from_;
    float amount0_ = 0, tone0_ = 0;
    std::array<float, P::mix + 1> last_ { -99.0f };
    std::array<float, 480> wave_ {};
};

} // namespace pd
