#pragma once

#include "FourOscScreen.h"
#include "OwnScreens.h"
#include "../plugins/wave/PulseWave.h"

namespace pd
{

/** 움직이는 것마다 색 하나 (노브의 고리 · 칩 · 목록이 같은 색을 쓴다) */
inline juce::Colour sourceColour (int source)
{
    using namespace wave;
    if (source >= env1 && source <= env3) return juce::Colour (0xffffb870).withRotatedHue ((float) (source - env1) * 0.02f);
    if (source >= lfo1 && source <= lfo4) return juce::Colour (0xff7fe0c0).withRotatedHue ((float) (source - lfo1) * 0.035f);
    if (source >= macroA) return juce::Colour (0xffd0a8ff).withRotatedHue ((float) (source - macroA) * 0.02f);
    return juce::Colour (0xffff9ab0);
}

/** 신스의 노브. 평소에는 값을, 위에서 움직이는 것(LFO …)을 고르면 그것이 이 손잡이를 흔드는 양을 돌린다.
    연결된 것은 노브 둘레의 색 고리로 보이고, 소리가 나는 동안 지금 자리가 점으로 움직인다. */
class WaveKnob : public parts::Knob
{
public:
    WaveKnob (te::AutomatableParameter* p, juce::String label, parts::Format format, bool bipolar, wave::PulseWaveProcessor& synth, int index)
        : parts::Knob (p, std::move (label), std::move (format), bipolar), synth_ (synth), index_ (index)
    {
        amount_.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        amount_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        amount_.setRange (-1.0, 1.0);
        amount_.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        amount_.setWantsKeyboardFocus (false);
        amount_.setViewportIgnoreDragFlag (true);
        amount_.setSliderSnapsToMousePosition (false);
        amount_.setMouseDragSensitivity (320);
        amount_.setDoubleClickReturnValue (true, 0.0);
        amount_.onValueChange = [this] { synth_.setLink (source_, index_, (float) amount_.getValue()); repaint(); };
        amount_.onDragStart = [this] { if (onAmountStart) onAmountStart(); };
        amount_.onDragEnd = [this] { if (onAmountDone) onAmountDone(); };
        addChildComponent (amount_);
    }

    std::function<void()> onAmountStart, onAmountDone;
    juce::Slider& amountSlider() { return amount_; }
    int index() const { return index_; }

    /** 0 = 값, 그 밖 = 이 움직이는 것의 양 */
    void setSource (int source)
    {
        source_ = wave::canMove (index_) && (! wave::isGlobal (index_) || source == wave::wheel || source == wave::pressure || source >= wave::macroA || (source >= wave::lfo1 && source <= wave::lfo4)) ? source : 0;
        const auto away = source != 0 && source_ == 0;
        slider().setVisible (source_ == 0);
        amount_.setVisible (source_ != 0);
        setDimmed (away);
        slider().setEnabled (! away);
        if (source_ != 0)
        {
            amount_.setColour (juce::Slider::rotarySliderFillColourId, sourceColour (source_));
            amount_.setValue (synth_.linkAmount (source_, index_), juce::dontSendNotification);
        }
        repaint();
    }
    int source() const { return source_; }

    void resized() override
    {
        parts::Knob::resized();
        amount_.setBounds (slider().getBounds());
    }

    void paint (juce::Graphics& g) override
    {
        if (source_ == 0)
        {
            parts::Knob::paint (g);
            return;
        }
        auto r = getLocalBounds();
        auto value = r.removeFromBottom (14);
        auto name = r.removeFromBottom (15);
        g.setColour (theme::text);
        g.setFont (theme::font (11.5f, true));
        g.drawFittedText (label(), name, juce::Justification::centred, 1, 0.65f);
        const auto v = (float) amount_.getValue();
        g.setColour (std::abs (v) < 0.0005f ? theme::textDim : sourceColour (source_));
        g.setFont (theme::small (10.5f));
        g.drawFittedText (std::abs (v) < 0.0005f ? ui::u8 ("연결 안 됨") : (v > 0 ? "+" : "") + juce::String (v * 100.0f, std::abs (v) < 0.1f ? 1 : 0) + "%", value, juce::Justification::centred, 1, 0.6f);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        const auto base = parameter() != nullptr ? parameter()->getCurrentNormalisedValue() : 0.0f;
        const auto r = slider().getBounds().toFloat().reduced (4.0f);
        const auto size = juce::jmin (r.getWidth(), r.getHeight());
        const auto centre = r.getCentre().translated (0.0f, -1.0f);
        const auto start = juce::MathConstants<float>::pi * 1.25f, range = juce::MathConstants<float>::pi * 1.5f;
        auto radius = size * 0.5f - 0.5f;
        auto live = base;
        bool any = false;
        for (const auto& l : synth_.design().links)
            if (l.target == index_)
            {
                const auto to = juce::jlimit (0.0f, 1.0f, base + l.amount);
                juce::Path arc;
                arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, start + juce::jmin (base, to) * range, start + juce::jmax (base, to) * range + 0.02f, true);
                g.setColour (sourceColour (l.source).withAlpha (source_ == 0 || source_ == l.source ? 1.0f : 0.3f));
                g.strokePath (arc, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                live += l.amount * synth_.shown().source[l.source].load (std::memory_order_relaxed);
                any = true;
            }
        if (any && synth_.shown().voices.load (std::memory_order_relaxed) > 0)
        {
            const auto at = centre.getPointOnCircumference (radius, start + juce::jlimit (0.0f, 1.0f, live) * range);
            g.setColour (theme::text);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (at));
        }
    }
    bool hasLinks() const
    {
        for (const auto& l : synth_.design().links)
            if (l.target == index_)
                return true;
        return false;
    }

private:
    wave::PulseWaveProcessor& synth_;
    const int index_;
    int source_ = 0;
    juce::Slider amount_;
};

//==============================================================================
/** Pulse Wave 의 화면. 위의 칩에서 움직이는 것(LFO · 엔벨로프 · 매크로 …)을 고르면 모든 노브가 '그것이 흔드는 양' 이 된다.
    파형 · 엔벨로프 · LFO 는 그림을 손가락으로 만진다. */
class WaveScreen : public SectionScreen, private juce::Timer, private juce::ChangeListener
{
public:
    WaveScreen (Session& session, te::Plugin& plugin, wave::PulseWaveProcessor& p)
        : SectionScreen ({ ui::u8 ("오실레이터"), ui::u8 ("필터"), ui::u8 ("엔벨로프"), "LFO", ui::u8 ("이펙트"), ui::u8 ("연주") }, page()),
          session_ (session), controls_ (plugin, p), synth_ (p)
    {
        using namespace wave;
        using ui::u8;

        // 위: 무엇을 돌릴지 (값 · 엔벨로프 · LFO …)
        static constexpr int order[] = { off, lfo1, lfo2, lfo3, lfo4, env2, env3, macroA, macroB, macroC, macroD, velocitySource, keySource, wheel, pressure, randomSource, env1 };
        for (auto s : order)
        {
            auto* chip = chips_.add (new SourceChip (s));
            chip->onClick = [this, s] { haptics::tick(); chooseSource (s); };
            chipRow_.addAndMakeVisible (chip);
        }
        chipView_.setViewedComponent (&chipRow_, false);
        chipView_.setScrollBarsShown (false, false, false, true);
        chipView_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        addAndMakeVisible (chipView_);

        for (int o = 0; o < 2; ++o)
            addOscillator (o);
        {
            auto s = std::make_unique<parts::Section> (u8 ("서브 · 노이즈"), 3);
            s->setMinWidth (220);
            choice (*s, subShape, "서브 모양");
            knob (*s, subLevel, "서브 음량");
            knob (*s, subOctave, "서브 옥타브");
            choice (*s, noiseKind, "노이즈");
            knob (*s, noiseLevel, "노이즈 음량");
            knob (*s, noiseTone, "노이즈 밝기");
            choice (*s, subRoute, "서브 보낼 곳");
            choice (*s, noiseRoute, "노이즈 보낼 곳");
            add (std::move (s), 0);
        }
        for (int f = 0; f < 2; ++f)
        {
            auto s = std::make_unique<parts::Section> (u8 ("필터 ") + juce::String (f + 1), 3);
            s->setMinWidth (260);
            const auto first = f1Kind + f * filterSize;
            choice (*s, first, "종류");
            knob (*s, first + 1, "밝기");
            knob (*s, first + 2, "울림");
            knob (*s, first + 3, "밀기");
            knob (*s, first + 4, "건반 따라");
            knob (*s, first + 5, "섞기");
            if (f == 1)
                choice (*s, filterOrder, "잇기");
            auto g = std::make_unique<TouchGraph> ([this, f] (juce::Graphics& gr, juce::Rectangle<float> r) { drawFilter (gr, r, f); });
            // 끌면: 가로 = 밝기, 세로 = 울림
            g->onDown = [this, first] (juce::Point<float> at) { from_ = at; start_[0] = normalised (first + 1); start_[1] = normalised (first + 2); gesture ({ first + 1, first + 2 }, true); };
            g->onDrag = [this, first] (juce::Point<float> at)
            {
                setNormalised (first + 1, start_[0] + (at.x - from_.x));
                setNormalised (first + 2, start_[1] + (from_.y - at.y));
            };
            g->onUp = [this, first] { gesture ({ first + 1, first + 2 }, false); };
            s->setGraph (std::move (g));
            add (std::move (s), 1);
        }
        for (int e = 0; e < 3; ++e)
        {
            auto s = std::make_unique<parts::Section> (e == 0 ? u8 ("음량 엔벨로프") : u8 ("엔벨로프 ") + juce::String (e + 1), 3);
            s->setMinWidth (270);
            static constexpr const char* names[] = { "어택", "홀드", "디케이", "서스테인", "릴리즈", "휘어짐" };
            for (int i = 0; i < envSize; ++i)
                knob (*s, e1A + e * envSize + i, names[i]);
            auto g = std::make_unique<TouchGraph> ([this, e] (juce::Graphics& gr, juce::Rectangle<float> r) { drawEnvelope (gr, r, e); });
            g->onDown = [this, e] (juce::Point<float> at) { grabEnvelope (e, at); };
            g->onDrag = [this, e] (juce::Point<float> at) { dragEnvelope (e, at); };
            g->onUp = [this, e] { gesture ({ e1A + e * envSize, e1A + e * envSize + 2, e1A + e * envSize + 3, e1A + e * envSize + 4 }, false); };
            s->setGraph (std::move (g));
            add (std::move (s), 2);
        }
        for (int l = 0; l < 4; ++l)
        {
            auto s = std::make_unique<parts::Section> ("LFO " + juce::String (l + 1), 3);
            s->setMinWidth (260);
            const auto first = l1Rate + l * lfoSize;
            choice (*s, first + 2, "모양");
            choice (*s, first + 1, "박자");
            knob (*s, first, "빠르기");
            choice (*s, first + 3, "방식");
            knob (*s, first + 4, "서서히");
            auto g = std::make_unique<TouchGraph> ([this, l] (juce::Graphics& gr, juce::Rectangle<float> r) { drawLfo (gr, r, l); });
            g->onDown = [this, l] (juce::Point<float> at) { shaping(); grabPoint (l, at); };
            g->onDrag = [this, l] (juce::Point<float> at) { dragPoint (l, at); };
            g->onUp = [this] { point_ = -1; saved(); };
            g->onDoubleTap = [this, l] { removePoint (l); };
            s->setGraph (std::move (g));
            add (std::move (s), 3);
        }
        effect ("드라이브", { driveAmount, driveTone, driveMix }, { "세기", "밝기", "섞기" }, driveKind, "종류");
        effect ("꽉 누르기", { squash }, { "세기" });
        effect ("코러스", { chorusMix, chorusRate, chorusDepth }, { "양", "빠르기", "깊이" });
        effect ("페이저", { phaserMix, phaserRate, phaserDepth, phaserFeedback }, { "양", "빠르기", "깊이", "되먹임" });
        effect ("딜레이", { delayMix, delayFeedback, delayTone, delayWide }, { "양", "되먹임", "밝기", "좌우" }, delayTime, "길이");
        effect ("리버브", { reverbMix, reverbDecay, reverbSize }, { "양", "길이", "크기" }, reverbKind, "종류");
        effect ("EQ", { eqLow, eqMid, eqHigh }, { "저음", "중음", "고음" });
        {
            auto s = std::make_unique<parts::Section> (u8 ("매크로"), 2);
            s->setMinWidth (180);
            for (int i = 0; i < 4; ++i)
                macros_.push_back (&knob (*s, macro1 + i));
            macroSection_ = s.get();
            add (std::move (s), 5);
        }
        {
            auto s = std::make_unique<parts::Section> (u8 ("연주"), 3);
            s->setMinWidth (260);
            choice (*s, voiceMode, "방식");
            knob (*s, voiceCount, "음 수");
            knob (*s, glide, "글라이드");
            choice (*s, glideAlways, "늘 글라이드");
            knob (*s, bendRange, "벤드 폭");
            knob (*s, velocity, "세기 감도");
            knob (*s, wave::tune, "음높이");
            knob (*s, drift, "흔들림");
            knob (*s, volume, "음량");
            add (std::move (s), 5);
        }
        {
            // 지금 이어진 것들: 톡 → 그 움직이는 것으로 바로
            auto s = std::make_unique<parts::Section> (u8 ("이어진 것"), 1);
            s->setMinWidth (230);
            links_ = std::make_unique<LinkList> (synth_, [this] (int source) { chooseSource (source); }, [this] { shaping(); }, [this] { saved(); });
            s->setControls (links_.get(), 220);
            linkSection_ = s.get();
            add (std::move (s), 5);
        }
        synth_.addChangeListener (this);
        chooseSource (off);
        designChanged();
        startTimerHz (24);
    }

    ~WaveScreen() override
    {
        if (innerOf<wave::PulseWaveProcessor> (&controls_.plugin()) == &synth_)
            synth_.removeChangeListener (this);
    }

    // 시험에서 쓴다
    int source() const { return source_; }
    WaveKnob* knobFor (int index) const { const auto it = knobs_.find (index); return it != knobs_.end() ? it->second : nullptr; }
    juce::Button& tableButton (int osc) { return *tables_[osc]; }
    juce::Component& chipFor (int source)
    {
        for (auto* c : chips_)
            if (c->source == source)
                return *c;
        return *chips_[0];
    }

    /** 무엇을 돌릴지: 0 = 값, 그 밖 = 그 움직이는 것이 흔드는 양 */
    void chooseSource (int s)
    {
        source_ = s;
        for (auto* c : chips_)
            c->setToggleState (c->source == s, juce::dontSendNotification);
        for (auto& [index, k] : knobs_)
            k->setSource (s);
        // 고른 것의 손잡이가 있는 쪽은 그대로 두고, 칩만 보이는 자리로
        if (auto* c = dynamic_cast<SourceChip*> (&chipFor (s)))
        {
            const auto view = chipView_.getViewArea();
            if (c->getX() < view.getX() || c->getRight() > view.getRight())
                chipView_.setViewPosition (juce::jlimit (0, juce::jmax (0, chipRow_.getWidth() - view.getWidth()), c->getX() - view.getWidth() / 3), 0);
        }
    }

    /** 앞뒤의 표로 */
    void stepTable (int o, int by)
    {
        const auto& all = wave::recipe::all();
        int at = 0;
        for (size_t i = 0; i < all.size(); ++i)
            if (synth_.design().table[(size_t) o] == all[i].id)
                at = (int) i;
        haptics::tick();
        shaping();
        synth_.setTable (o, all[(size_t) ((at + by + (int) all.size()) % (int) all.size())].id);
        saved();
    }

protected:
    juce::Rectangle<int> sectionArea() override
    {
        auto r = getLocalBounds();
        auto row = r.removeFromTop (48).reduced (8, 2);
        // 낮은 화면(눕힌 폰)에서는 쪽 단추와 한 줄에. 세운 폰은 너비가 모자라다
        beside_ = {};
        if (getHeight() < 340 && getWidth() >= 540)
        {
            beside_ = row.removeFromLeft (juce::jmin (430, row.getWidth() * 11 / 20));
            row.removeFromLeft (8);
        }
        chipView_.setBounds (row);
        int x = 0;
        for (auto* c : chips_)
        {
            const auto w = c->bestWidth();
            c->setBounds (x, 0, w, 44);
            x += w + 6;
        }
        chipRow_.setSize (x, 44);
        return r;
    }
    juce::Rectangle<int> pageBar (juce::Rectangle<int>& area) override { return beside_.isEmpty() ? SectionScreen::pageBar (area) : beside_; }

private:
    static int& page() { static int p = 0; return p; }

    //==========================================================================
    /** 움직이는 것 하나의 칩 (색 점 + 이름) */
    struct SourceChip : public juce::Button
    {
        explicit SourceChip (int s) : juce::Button (s == 0 ? ui::u8 ("값") : juce::String::fromUTF8 (wave::sourceName (s))), source (s) { setWantsKeyboardFocus (false); }
        int bestWidth() const { return juce::jmax (52, juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), getButtonText())) + (source == 0 ? 24 : 38)); }
        void paintButton (juce::Graphics& g, bool, bool down) override
        {
            const auto on = getToggleState();
            auto r = getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth(), 34.0f);
            const auto c = source == 0 ? theme::primary : sourceColour (source);
            const auto dark = juce::Colour (0xff10151a); // 고른 칩은 밝은 색 바탕이다
            g.setColour (on ? c : down ? theme::raisedHi : theme::surfaceHigh);
            g.fillRoundedRectangle (r, 10.0f);
            auto text = r.reduced (10.0f, 0.0f);
            if (source != 0)
            {
                g.setColour (on ? dark : c);
                g.fillEllipse (text.removeFromLeft (9.0f).withSizeKeepingCentre (9.0f, 9.0f));
                text.removeFromLeft (5.0f);
            }
            g.setColour (on ? dark : theme::text);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (getButtonText(), text, source == 0 ? juce::Justification::centred : juce::Justification::centredLeft);
        }
        const int source;
    };

    /** 이어진 것들의 목록: 색 · 이름 → 손잡이 · 양 · 빼기 */
    struct LinkList : public juce::Component, private juce::ListBoxModel
    {
        LinkList (wave::PulseWaveProcessor& s, std::function<void (int)> choose, std::function<void()> changing, std::function<void()> changed)
            : synth (s), onChoose (std::move (choose)), onChanging (std::move (changing)), onChanged (std::move (changed))
        {
            list.setModel (this);
            list.setRowHeight (44);
            list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            addAndMakeVisible (list);
        }
        int getNumRows() override { return (int) synth.design().links.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
        {
            const auto& links = synth.design().links;
            if (! juce::isPositiveAndBelow (row, (int) links.size()))
                return;
            const auto& l = links[(size_t) row];
            auto r = juce::Rectangle<int> (0, 0, w, h);
            g.setColour (sourceColour (l.source));
            g.fillEllipse (r.removeFromLeft (16).toFloat().withSizeKeepingCentre (9.0f, 9.0f));
            auto close = r.removeFromRight (36);
            g.setColour (theme::textDim);
            g.setFont (theme::font (18.0f));
            g.drawText (juce::String::fromUTF8 ("×"), close, juce::Justification::centred);
            g.setFont (theme::small (11.0f));
            g.drawText ((l.amount > 0 ? "+" : "") + juce::String (l.amount * 100.0f, std::abs (l.amount) < 0.1f ? 1 : 0) + "%", r.removeFromRight (50), juce::Justification::centredRight);
            g.setColour (theme::text);
            g.setFont (theme::font (12.0f));
            g.drawFittedText (juce::String::fromUTF8 (wave::sourceName (l.source)) + juce::String::fromUTF8 (" → ") + juce::String::fromUTF8 (synth.knobs()[(size_t) l.target].name), r.reduced (4, 0),
                              juce::Justification::centredLeft, 2, 0.75f);
        }
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override
        {
            const auto& links = synth.design().links;
            if (! juce::isPositiveAndBelow (row, (int) links.size()))
                return;
            const auto l = links[(size_t) row];
            haptics::tick();
            if (e.x > list.getWidth() - 44)
            {
                onChanging();
                synth.setLink (l.source, l.target, 0.0f);
                onChanged();
            }
            else
                onChoose (l.source);
        }
        void resized() override { list.setBounds (getLocalBounds()); }
        void paintOverChildren (juce::Graphics& g) override
        {
            if (getNumRows() > 0)
                return;
            g.setColour (theme::textDim);
            g.setFont (theme::font (12.0f));
            g.drawFittedText (ui::u8 ("위에서 LFO 같은 것을 고르고 노브를 돌리면 이어져요"), getLocalBounds().reduced (10), juce::Justification::centred, 4);
        }
        wave::PulseWaveProcessor& synth;
        std::function<void (int)> onChoose;
        std::function<void()> onChanging, onChanged;
        juce::ListBox list;
    };

    //==========================================================================
    WaveKnob& knob (parts::Section& s, int index, const char* label = nullptr)
    {
        auto k = std::make_unique<WaveKnob> (controls_.parameter (index), juce::String::fromUTF8 (label != nullptr ? label : synth_.knobs()[(size_t) index].name), controls_.format (index),
                                             controls_.isBipolar (index), synth_, index);
        k->onAmountStart = [this] { shaping(); };
        k->onAmountDone = [this] { saved(); };
        auto& ref = *k;
        s.add (std::move (k));
        knobs_[index] = &ref;
        return ref;
    }
    void choice (parts::Section& s, int index, const char* label)
    {
        choices_.push_back ({ index, &s.add (controls_.choice (index, label)) });
    }
    void effect (const char* title, std::vector<int> params, std::vector<const char*> names, int kind = -1, const char* kindName = nullptr)
    {
        auto s = std::make_unique<parts::Section> (ui::u8 (title), juce::jmin (3, (int) params.size() + (kind >= 0 ? 1 : 0)));
        s->setMinWidth (params.size() > 1 ? 190 : 120);
        if (kind >= 0)
            choice (*s, kind, kindName);
        for (size_t i = 0; i < params.size(); ++i)
            knob (*s, params[i], names[i]);
        add (std::move (s), 4);
    }

    void addOscillator (int o)
    {
        using namespace wave;
        const auto base = o * oscSize;
        auto s = std::make_unique<parts::Section> (o == 0 ? ui::u8 ("오실레이터 A") : ui::u8 ("오실레이터 B"), 3);
        s->setMinWidth (300);
        knob (*s, base + aPos, "파형 자리");
        knob (*s, base + aLevel, "음량");
        knob (*s, base + aSemi, "음높이");
        knob (*s, base + aFine, "미세");
        knob (*s, base + aVoices, "겹 수");
        knob (*s, base + aDetune, "벌어짐");
        choice (*s, base + aWarp, "비틀기");
        knob (*s, base + aWarpAmount, "비트는 양");
        knob (*s, base + aSpread, "퍼짐");
        knob (*s, base + aBlend, "겹 섞기");
        knob (*s, base + aPan, "좌우");
        choice (*s, base + aRoute, "보낼 곳");
        knob (*s, base + aPhase, "시작 위상");
        knob (*s, base + aRandom, "위상 흩기");

        auto* button = tables_.add (new juce::TextButton());
        ui::style (*button, ui::Variant::secondary);
        button->onClick = [this, o] { showTables (o); };
        auto* prev = arrows_.add (new IconButton ("Previous table", icons::Kind::left));
        auto* next = arrows_.add (new IconButton ("Next table", icons::Kind::right));
        prev->onClick = [this, o] { stepTable (o, -1); };
        next->onClick = [this, o] { stepTable (o, 1); };
        auto* row = rows2_.add (new ResizeRow());
        for (juce::Component* c : { (juce::Component*) prev, (juce::Component*) button, (juce::Component*) next })
            row->addAndMakeVisible (c);
        row->onResize = [row, prev, button, next]
        {
            auto r = row->getLocalBounds();
            prev->setBounds (r.removeFromLeft (44));
            next->setBounds (r.removeFromRight (44));
            button->setBounds (r.reduced (4, 0));
        };
        s->setControls (row, 40);

        auto& power = s->addPower ([this, base] (bool on) { controls_.set (base + aOn, on ? 1.0f : 0.0f); });
        power.setTooltip (ui::u8 ("이 오실레이터 켜기 · 끄기"));
        auto g = std::make_unique<TouchGraph> ([this, o] (juce::Graphics& gr, juce::Rectangle<float> r) { drawTable (gr, r, o); });
        g->onDown = [this, base] (juce::Point<float> at) { from_ = at; start_[0] = normalised (base + aPos); gesture ({ base + aPos }, true); };
        g->onDrag = [this, base] (juce::Point<float> at) { setNormalised (base + aPos, start_[0] + (from_.y - at.y) * 1.2f + (at.x - from_.x) * 0.6f); };
        g->onUp = [this, base] { gesture ({ base + aPos }, false); };
        s->setGraph (std::move (g));
        oscSections_[(size_t) o] = s.get();
        add (std::move (s), 0);
    }

    float normalised (int index) const { auto* p = controls_.parameter (index); return p != nullptr ? p->getCurrentNormalisedValue() : 0.0f; }
    void setNormalised (int index, float v)
    {
        if (auto* p = controls_.parameter (index))
            p->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, v), juce::sendNotificationSync);
    }
    void gesture (std::initializer_list<int> params, bool on)
    {
        if (paramGestureHook())
            for (auto i : params)
                if (auto* p = controls_.parameter (i))
                    paramGestureHook() (*p, on);
    }
    /** 표 · 이어진 것 · 그린 LFO 는 손잡이가 아니라서, 바꾸기 앞(shaping)과 뒤(saved)의 소리를 통째로 적어 되돌릴 수 있게 한다 */
    void shaping() { session_.beginPluginChange (controls_.plugin()); }
    void saved()
    {
        session_.endPluginChange (controls_.plugin(), "Shape the sound");
        session_.edit().markAsChanged();
    }

    //==========================================================================
    void showTables (int o)
    {
        juce::PopupMenu m;
        juce::String group;
        const auto& now = synth_.design().table[(size_t) o];
        juce::PopupMenu sub;
        const auto close = [&] { if (group.isNotEmpty()) m.addSubMenu (group, sub); sub = {}; };
        for (const auto& r : wave::recipe::all())
        {
            if (group != juce::String::fromUTF8 (r.group))
            {
                close();
                group = juce::String::fromUTF8 (r.group);
            }
            sub.addItem (juce::String::fromUTF8 (r.name), true, now == r.id, [safe = juce::Component::SafePointer<WaveScreen> (this), o, id = juce::String (r.id)]
            {
                if (safe != nullptr)
                {
                    safe->shaping();
                    safe->synth_.setTable (o, id);
                    safe->saved();
                }
            });
        }
        close();
        m.addSeparator();
        m.addItem (ui::u8 ("소리 파일에서 만들기…"), [safe = juce::Component::SafePointer<WaveScreen> (this), o] { if (safe != nullptr) safe->importTable (o); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (tables_[o]).withStandardItemHeight (44));
    }
    void importTable (int o)
    {
        chooser_ = std::make_unique<juce::FileChooser> (ui::u8 ("웨이브테이블 (한 주기, 또는 2048 표본씩 이어 붙인 WAV)"), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [safe = juce::Component::SafePointer<WaveScreen> (this), o] (const juce::FileChooser& fc)
        {
            const auto url = fc.getURLResult();
            if (safe == nullptr || url.isEmpty())
                return;
            // 안드로이드의 파일 주소는 그대로 열 수 없어서 잠깐 옮겨 적는다
            const auto name = preset_ui::nameOf (url);
            const auto temp = folders::cache().getChildFile ("wavetable").getChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : "table.wav"));
            temp.getParentDirectory().createDirectory();
            juce::String error = ui::u8 ("파일을 열지 못했어요");
            auto ok = false;
            if (auto in = ui::openUrlStream (url))
            {
                {
                    juce::FileOutputStream out (temp);
                    out.setPosition (0);
                    out.truncate();
                    out.writeFromInputStream (*in, 64 * 1024 * 1024);
                }
                safe->shaping();
                ok = safe->synth_.importTable (o, temp, error);
                temp.deleteFile();
            }
            safe->saved(); // 못 읽었으면 바뀐 것이 없어 적히지 않는다
            if (! ok && safe->session_.onAudioNotice)
                safe->session_.onAudioNotice (error);
        });
    }

    //==========================================================================
    void drawTable (juce::Graphics& g, juce::Rectangle<float> r, int o)
    {
        const auto t = synth_.table (o);
        if (t == nullptr)
            return;
        // 장들을 뒤에서 앞으로 겹쳐 세우고, 지금 자리의 파형을 굵게
        const auto shown = juce::jmin (14, t->frames);
        const auto depthX = juce::jmin (r.getWidth() * 0.22f, 60.0f), depthY = r.getHeight() * 0.42f;
        const auto w = r.getWidth() - depthX, h = (r.getHeight() - depthY) * 0.42f;
        const auto live = synth_.shown().voices.load() > 0;
        const auto position = juce::jlimit (0.0f, 1.0f, live ? synth_.shown().position[o].load() : synth_.get (o * wave::oscSize + wave::aPos));
        const auto path = [&] (float at)
        {
            const auto place = at * (float) (t->frames - 1);
            const auto f = juce::jmin (juce::jmax (0, t->frames - 2), (int) place);
            const auto part = t->frames > 1 ? place - (float) f : 0.0f;
            const auto* a = t->shape.data() + (size_t) (f * 128);
            const auto* b = t->shape.data() + (size_t) (juce::jmin (t->frames - 1, f + 1) * 128);
            const auto x0 = r.getX() + depthX * at, y0 = r.getBottom() - h - 2.0f - depthY * at;
            juce::Path p;
            for (int i = 0; i <= 128; ++i)
            {
                const auto v = a[i & 127] + (b[i & 127] - a[i & 127]) * part;
                const juce::Point<float> pt (x0 + w * (float) i / 128.0f, y0 - h * juce::jlimit (-1.2f, 1.2f, v) * 0.8f);
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            return p;
        };
        for (int i = shown - 1; i >= 0; --i)
        {
            const auto at = shown > 1 ? (float) i / (float) (shown - 1) : 0.0f;
            g.setColour (theme::primary.withAlpha (0.13f + 0.12f * (1.0f - at)));
            g.strokePath (path (at), juce::PathStrokeType (1.0f));
        }
        g.setColour (theme::primary);
        g.strokePath (path (position), juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawFilter (juce::Graphics& g, juce::Rectangle<float> r, int f)
    {
        using namespace wave;
        const auto first = f1Kind + f * filterSize;
        const auto kind = (int) synth_.get (first);
        const auto live = synth_.shown().voices.load() > 0;
        const auto cut = live ? synth_.shown().cut[f].load() : synth_.get (first + 1);
        const std::array<float, 4> now { (float) kind, cut, synth_.get (first + 2), synth_.get (first + 5) };
        auto& cache = curves_[(size_t) f];
        if (cache.key != now)
        {
            // 짧은 소리(임펄스)를 진짜 필터에 넣어 보고 그 주파수 모양을 그린다: 종류가 무엇이든 맞다
            cache.key = now;
            probe_.prepare (48000.0f);
            probe_.clear();
            constexpr int n = 2048;
            std::vector<float> l ((size_t) n, 0.0f), rr ((size_t) n, 0.0f);
            l[0] = 0.02f;
            for (int i = 0; i < n; i += chunk)
                probe_.process (l.data() + i, rr.data() + i, chunk, kind, cut, now[2], 0.0f, now[3]);
            std::vector<std::complex<float>> a ((size_t) n);
            for (int i = 0; i < n; ++i)
                a[(size_t) i] = l[(size_t) i] * 50.0f;
            wave::fft (a, false);
            for (int i = 0; i < 128; ++i)
            {
                const auto hz = 20.0f * std::pow (1000.0f, (float) i / 127.0f);
                const auto bin = hz * (float) n / 48000.0f;
                const auto k = juce::jlimit (0, n / 2 - 1, (int) bin);
                const auto m = std::abs (a[(size_t) k]) + (std::abs (a[(size_t) k + 1]) - std::abs (a[(size_t) k])) * (bin - (float) k);
                cache.db[(size_t) i] = juce::Decibels::gainToDecibels (m, -60.0f);
            }
        }
        juce::Path p;
        for (int i = 0; i < 128; ++i)
        {
            const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / 127.0f, r.getY() + r.getHeight() * juce::jlimit (0.0f, 1.0f, (18.0f - cache.db[(size_t) i]) / 60.0f));
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        auto fill = p;
        fill.lineTo (r.getRight(), r.getBottom());
        fill.lineTo (r.getX(), r.getBottom());
        fill.closeSubPath();
        g.setColour (theme::primary.withAlpha (kind == filterOff ? 0.05f : 0.16f));
        g.fillPath (fill);
        g.setColour (kind == filterOff ? theme::textDim : theme::primary);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.0f));
        g.drawText (kind == filterOff ? ui::u8 ("꺼짐") : parts::hertz (cut), r, juce::Justification::topRight);
    }

    //==========================================================================
    /** 엔벨로프 그림의 가로 자리: 시간은 제곱근 눈금 */
    struct EnvelopeShape { float a, h, d, s, r, total; float x (float u) const { return u / total; } };
    EnvelopeShape shapeOf (int e) const
    {
        const auto first = wave::e1A + e * wave::envSize;
        const auto len = [] (float s) { return std::sqrt (juce::jmax (0.0f, s)) * 0.7f + 0.05f; };
        EnvelopeShape v { len (synth_.get (first)), synth_.get (first + 1) < 0.001f ? 0.0f : len (synth_.get (first + 1)), len (synth_.get (first + 2)), synth_.get (first + 3), len (synth_.get (first + 4)), 0 };
        v.total = juce::jmax (1.6f, v.a + v.h + v.d + 0.3f + v.r);
        return v;
    }
    void drawEnvelope (juce::Graphics& g, juce::Rectangle<float> r, int e)
    {
        const auto v = shapeOf (e);
        const auto curve = synth_.get (wave::e1A + e * wave::envSize + 5);
        const auto X = [&] (float u) { return r.getX() + r.getWidth() * v.x (u); };
        const auto Y = [&] (float level) { return r.getBottom() - r.getHeight() * level; };
        juce::Path p;
        p.startNewSubPath (X (0), Y (0));
        for (int i = 1; i <= 16; ++i) { const auto x = (float) i / 16.0f; p.lineTo (X (v.a * x), Y (x + curve * 0.7f * x * (1.0f - x))); }
        p.lineTo (X (v.a + v.h), Y (1));
        for (int i = 1; i <= 24; ++i) { const auto x = (float) i / 24.0f; p.lineTo (X (v.a + v.h + v.d * x), Y (v.s + (1.0f - v.s) * wave::Envelope::bend (x, curve))); }
        const auto off = v.a + v.h + v.d + 0.3f;
        p.lineTo (X (off), Y (v.s));
        for (int i = 1; i <= 24; ++i) { const auto x = (float) i / 24.0f; p.lineTo (X (off + v.r * x), Y (v.s * wave::Envelope::bend (x, curve))); }
        auto fill = p;
        fill.lineTo (X (0), Y (0));
        fill.closeSubPath();
        const auto c = e == 0 ? theme::primary : sourceColour (wave::env1 + e);
        g.setColour (c.withAlpha (0.16f));
        g.fillPath (fill);
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // 잡는 점 셋: 어택 끝 · 디케이 끝(서스테인 높이) · 릴리즈 끝
        for (const auto& pt : { juce::Point<float> (X (v.a), Y (1)), juce::Point<float> (X (v.a + v.h + v.d), Y (v.s)), juce::Point<float> (X (off + v.r), Y (0)) })
        {
            g.setColour (theme::text);
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (pt));
        }
        if (synth_.shown().voices.load() > 0)
        {
            g.setColour (theme::text.withAlpha (0.8f));
            const auto y = Y (juce::jlimit (0.0f, 1.0f, synth_.shown().source[wave::env1 + e].load()));
            g.fillRoundedRectangle (juce::Rectangle<float> (r.getX() - 5.0f, y - 1.5f, 8.0f, 3.0f), 1.5f);
        }
    }
    void grabEnvelope (int e, juce::Point<float> at)
    {
        const auto v = shapeOf (e);
        const float xs[] = { v.x (v.a), v.x (v.a + v.h + v.d), v.x (v.a + v.h + v.d + 0.3f + v.r) };
        handle_ = 0;
        for (int i = 1; i < 3; ++i)
            if (std::abs (xs[i] - at.x) < std::abs (xs[handle_] - at.x))
                handle_ = i;
        from_ = at;
        const auto first = wave::e1A + e * wave::envSize;
        start_[0] = synth_.get (first + (handle_ == 0 ? 0 : handle_ == 1 ? 2 : 4));
        start_[1] = v.s;
        start_[2] = v.total;
        gesture ({ first, first + 2, first + 3, first + 4 }, true);
    }
    void dragEnvelope (int e, juce::Point<float> at)
    {
        const auto first = wave::e1A + e * wave::envSize;
        const auto index = first + (handle_ == 0 ? 0 : handle_ == 1 ? 2 : 4);
        const auto root = juce::jmax (0.0f, std::sqrt (start_[0]) + (at.x - from_.x) * start_[2] / 0.7f);
        controls_.set (index, juce::jlimit (synth_.knobs()[(size_t) index].low, 16.0f, root * root));
        if (handle_ == 1)
            controls_.set (first + 3, juce::jlimit (0.0f, 1.0f, start_[1] + (from_.y - at.y)));
    }

    //==========================================================================
    void drawLfo (juce::Graphics& g, juce::Rectangle<float> r, int l)
    {
        using namespace wave;
        const auto shape = (int) synth_.get (l1Rate + l * lfoSize + 2);
        const auto c = sourceColour (lfo1 + l);
        juce::Path p;
        Lfo probe;
        probe.held = 0.55f;
        probe.next = -0.4f;
        std::array<float, 257> drawn {};
        const auto& points = synth_.design().points[(size_t) l];
        if (shape == 7)
            for (int i = 0; i <= 256; ++i)
                drawn[(size_t) i] = PulseWaveProcessor::curve (points, (float) i / 256.0f);
        for (int i = 0; i <= 160; ++i)
        {
            probe.phase = juce::jmin (0.9999f, (float) i / 160.0f);
            auto v = probe.read (shape, drawn.data());
            if (shape == 5) // 계단 무작위: 여섯 칸을 보여 준다
                v = recipe::dice ((int) (probe.phase * 6.0f), 5) * 2.0f - 1.0f;
            const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / 160.0f, r.getCentreY() - r.getHeight() * 0.46f * v);
            if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
        }
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        if (shape == 7)
            for (size_t i = 0; i < points.size(); ++i)
            {
                g.setColour ((int) i == point_ ? theme::text : c);
                g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ r.getX() + r.getWidth() * points[i].x, r.getCentreY() - r.getHeight() * 0.46f * points[i].y }));
            }
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.0f));
        g.drawText (shape == 7 ? ui::u8 ("톡 = 점 놓기 · 두 번 톡 = 지우기") : ui::u8 ("만지면 그리기로 바뀌어요"), r, juce::Justification::topRight);
        if (synth_.shown().voices.load() > 0)
        {
            const auto y = r.getCentreY() - r.getHeight() * 0.46f * synth_.shown().source[lfo1 + l].load();
            g.setColour (theme::text.withAlpha (0.8f));
            g.fillRoundedRectangle (juce::Rectangle<float> (r.getX() - 5.0f, y - 1.5f, 8.0f, 3.0f), 1.5f);
        }
    }
    void grabPoint (int l, juce::Point<float> at)
    {
        const auto shapeIndex = wave::l1Rate + l * wave::lfoSize + 2;
        auto points = synth_.design().points[(size_t) l];
        if ((int) synth_.get (shapeIndex) != 7 || points.empty())
        {
            // 지금 모양에서 시작해 그리기로
            if (points.empty())
            {
                const auto shape = (int) synth_.get (shapeIndex);
                wave::Lfo probe;
                for (const auto x : { 0.0f, 0.125f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 0.875f, 1.0f })
                {
                    probe.phase = juce::jmin (0.999f, x);
                    points.push_back ({ x, shape < 5 ? probe.read (shape, nullptr) : probe.read (1, nullptr) });
                }
            }
            controls_.set (shapeIndex, 7.0f);
        }
        const auto y = 1.0f - 2.0f * at.y;
        point_ = -1;
        for (size_t i = 0; i < points.size(); ++i)
            if (std::abs (points[i].x - at.x) < 0.045f && std::abs (points[i].y - y) < 0.35f)
                point_ = (int) i;
        if (point_ < 0 && points.size() < 48)
        {
            const auto where = std::find_if (points.begin(), points.end(), [&] (const auto& p) { return p.x > at.x; });
            point_ = (int) (where - points.begin());
            points.insert (where, { at.x, y });
        }
        synth_.setPoints (l, points);
        dragPoint (l, at);
    }
    void dragPoint (int l, juce::Point<float> at)
    {
        auto points = synth_.design().points[(size_t) l];
        if (! juce::isPositiveAndBelow (point_, (int) points.size()))
            return;
        const auto i = (size_t) point_;
        const auto low = i > 0 ? points[i - 1].x : 0.0f, high = i + 1 < points.size() ? points[i + 1].x : 1.0f;
        // 처음과 끝의 점은 위아래로만. 가로는 1/16 자리에 붙는다
        if (i > 0 && i + 1 < points.size())
        {
            const auto snapped = std::round (at.x * 16.0f) / 16.0f;
            points[i].x = juce::jlimit (low, high, std::abs (snapped - at.x) < 0.012f ? snapped : at.x);
        }
        points[i].y = juce::jlimit (-1.0f, 1.0f, 1.0f - 2.0f * at.y);
        if (std::abs (points[i].y) < 0.05f)
            points[i].y = 0.0f;
        synth_.setPoints (l, points);
    }
    void removePoint (int l)
    {
        shaping();
        auto points = synth_.design().points[(size_t) l];
        if (juce::isPositiveAndBelow (point_, (int) points.size()) && point_ > 0 && point_ + 1 < (int) points.size())
        {
            points.erase (points.begin() + point_);
            synth_.setPoints (l, points);
        }
        point_ = -1;
        saved();
    }

    //==========================================================================
    void changeListenerCallback (juce::ChangeBroadcaster*) override { designChanged(); }
    void designChanged()
    {
        for (int o = 0; o < 2; ++o)
        {
            tables_[o]->setButtonText (synth_.tableName (o));
            if (auto* g = oscSections_[(size_t) o]->graph())
                g->repaint();
        }
        for (auto& [index, k] : knobs_)
        {
            if (k->source() != 0 && ! k->amountSlider().isMouseButtonDown())
                k->setSource (source_);
            k->repaint();
        }
        links_->list.updateContent();
        links_->list.repaint();
        links_->repaint();
    }

    void timerCallback() override
    {
        refreshSections();
        for (auto& [index, cell] : choices_)
            cell->setValue (std::round (synth_.get (index)));
        for (int o = 0; o < 2; ++o)
            oscSections_[(size_t) o]->setOn (synth_.get (o * wave::oscSize + wave::aOn) > 0.5f);
        const auto playing = synth_.shown().voices.load() > 0;
        if (playing || wasPlaying_)
        {
            for (auto& [index, k] : knobs_)
                if (k->isShowing() && k->hasLinks())
                    k->repaint();
            for (auto& s : sections_)
                if (s->isVisible() && s->graph() != nullptr)
                    s->graph()->repaint();
        }
        wasPlaying_ = playing;
        // 매크로의 이름은 프리셋마다 다르다
        if (++tick_ % 12 == 0)
            for (int i = 0; i < (int) macros_.size(); ++i)
                if (const auto name = synth_.macroName (i); macros_[(size_t) i]->label() != (name.isNotEmpty() ? name : ui::u8 ("매크로 ") + juce::String (i + 1)))
                    macros_[(size_t) i]->setLabel (name.isNotEmpty() ? name : ui::u8 ("매크로 ") + juce::String (i + 1));
    }

    Session& session_;
    OwnControls controls_;
    wave::PulseWaveProcessor& synth_;
    juce::OwnedArray<SourceChip> chips_;
    juce::Component chipRow_;
    juce::Viewport chipView_;
    juce::Rectangle<int> beside_; // 쪽 단추가 칩과 한 줄일 때 그 자리
    std::map<int, WaveKnob*> knobs_;
    std::vector<std::pair<int, parts::ChoiceCell*>> choices_;
    juce::OwnedArray<juce::TextButton> tables_;
    juce::OwnedArray<IconButton> arrows_;
    juce::OwnedArray<ResizeRow> rows2_;
    std::array<parts::Section*, 2> oscSections_ {};
    std::vector<WaveKnob*> macros_;
    parts::Section *macroSection_ = nullptr, *linkSection_ = nullptr;
    std::unique_ptr<LinkList> links_;
    std::unique_ptr<juce::FileChooser> chooser_;
    struct Curve { std::array<float, 4> key { -1, -1, -1, -1 }; std::array<float, 128> db {}; };
    std::array<Curve, 2> curves_;
    wave::Filter probe_;
    juce::Point<float> from_;
    float start_[3] {};
    int source_ = 0, handle_ = 0, point_ = -1, tick_ = 0;
    bool wasPlaying_ = false;
};

} // namespace pd
