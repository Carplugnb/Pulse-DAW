#pragma once

#include "PluginControls.h"

/** 신스 · 이펙트 화면을 짓는 조각들: 노브 · 고르는 칸 · 그림 · 칸(카드)과, 칸을 화면에 맞춰 줄 세우는 바탕.
    4OSC 화면(FourOscScreen.h)과 우리 악기 · 이펙트 화면(OwnScreens.h)이 함께 쓴다. */
namespace pd
{

namespace parts
{
inline juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

using Format = std::function<juce::String (float)>;

inline juce::String seconds (float s)
{
    if (s < 1.0f)
        return juce::String (juce::roundToInt (s * 1000.0f)) + " ms";
    return juce::String (s, s < 10.0f ? 2 : 1) + " s";
}
inline juce::String percent (float v, float scale = 1.0f) { return juce::String (juce::roundToInt (v * scale)) + "%"; }
inline juce::String signedPercent (float v, float scale = 1.0f)
{
    const auto i = juce::roundToInt (v * scale);
    return (i > 0 ? "+" : "") + juce::String (i) + "%";
}
inline juce::String decibels (float db)
{
    if (db <= -99.5f)
        return u8 ("꺼짐");
    if (std::abs (db) >= 10.0f)
        return juce::String (juce::roundToInt (db)) + " dB";
    return juce::String (db, 1) + " dB";
}
inline float noteToHz (float note) { return 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f); }
inline juce::String hertz (float hz)
{
    if (hz >= 1000.0f)
        return juce::String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz";
    if (hz >= 100.0f)
        return juce::String (juce::roundToInt (hz)) + " Hz";
    return juce::String (hz, hz < 10.0f ? 2 : 1) + " Hz";
}

/** 칸 안의 노브: 이름 · 값 (한국어 이름, 읽기 쉬운 단위). 값 따라가기는 화면이 refresh() 로. */
class Knob : public juce::Component
{
public:
    Knob (te::AutomatableParameter* p, juce::String label, Format format, bool bipolar = false)
        : param_ (p), label_ (std::move (label)), format_ (std::move (format))
    {
        addAndMakeVisible (slider_);
        slider_.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider_.setRange (0.0, 1.0);
        if (bipolar)
            slider_.setSkewFactor (1.0, true); // 가운데에서 양쪽으로 그린다
        slider_.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider_.setWantsKeyboardFocus (false);
        slider_.setViewportIgnoreDragFlag (true); // 노브를 돌릴 때 칸 줄이 같이 밀리지 않게
        slider_.setSliderSnapsToMousePosition (false);
        slider_.setMouseDragSensitivity (200);
        slider_.setTitle (label_);
        if (param_ != nullptr)
        {
            slider_.setValue (param_->getCurrentNormalisedValue(), juce::dontSendNotification);
            slider_.setDoubleClickReturnValue (true, param_->valueRange.convertTo0to1 (param_->getDefaultValue().value_or (param_->getCurrentValue())));
        }
        slider_.onValueChange = [this]
        {
            if (param_ != nullptr)
                param_->setNormalisedParameter ((float) slider_.getValue(), juce::sendNotificationSync);
            repaint();
            if (onChange)
                onChange();
        };
        slider_.onDragStart = [this] { if (param_ != nullptr && paramGestureHook()) paramGestureHook() (*param_, true); };
        slider_.onDragEnd = [this] { if (param_ != nullptr && paramGestureHook()) paramGestureHook() (*param_, false); };
    }

    std::function<void()> onChange;
    juce::Slider& slider() { return slider_; }
    const juce::String& label() const { return label_; }
    void setLabel (const juce::String& l) { label_ = l; slider_.setTitle (l); repaint(); }
    te::AutomatableParameter* parameter() const { return param_.get(); }
    juce::String valueText() const { return format_ (param_ != nullptr ? param_->getCurrentValue() : (float) slider_.getValue()); }

    void setDimmed (bool d)
    {
        if (dimmed_ != d)
        {
            dimmed_ = d;
            slider_.setAlpha (d ? 0.4f : 1.0f);
            repaint();
        }
    }

    /** 바뀌었으면 true (그림 칸이 다시 그리게). */
    bool refresh()
    {
        if (param_ == nullptr || slider_.isMouseButtonDown())
            return false;
        const auto v = param_->getCurrentNormalisedValue();
        if (std::abs (v - slider_.getValue()) <= 1.0e-4)
            return false;
        slider_.setValue (v, juce::dontSendNotification);
        repaint();
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        auto value = r.removeFromBottom (14);
        auto name = r.removeFromBottom (15);
        g.setColour (dimmed_ ? theme::textDim : theme::text);
        g.setFont (theme::font (11.5f, true));
        g.drawFittedText (label_, name, juce::Justification::centred, 1, 0.65f);
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.5f));
        g.drawFittedText (valueText(), value, juce::Justification::centred, 1, 0.6f);
    }

    void resized() override { slider_.setBounds (getLocalBounds().withTrimmedBottom (29)); }

private:
    ParamRef param_;
    juce::String label_;
    Format format_;
    juce::Slider slider_;
    bool dimmed_ = false;
};

/** 파형 모양 (작은 단추 · 미리보기 그림에 같이 쓴다). */
enum class Shape { sine, square, saw, sawDown, triangle, noise, random };

inline juce::Path shapePath (Shape s, juce::Rectangle<float> r, int cycles = 1, float pulseWidth = 0.5f)
{
    juce::Path p;
    const auto n = 64 * cycles;
    juce::Random rng (7);
    float held = 0.0f;
    for (int i = 0; i <= n; ++i)
    {
        const auto t = (float) i / (float) n * (float) cycles;
        const auto ph = t - std::floor (t);
        float y = 0.0f;
        switch (s)
        {
            case Shape::sine:     y = std::sin (ph * juce::MathConstants<float>::twoPi); break;
            case Shape::square:   y = ph < pulseWidth ? 1.0f : -1.0f; break;
            case Shape::saw:      y = 1.0f - 2.0f * ph; break;
            case Shape::sawDown:  y = 2.0f * ph - 1.0f; break;
            case Shape::triangle: y = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; break;
            case Shape::noise:    y = rng.nextFloat() * 2.0f - 1.0f; break;
            case Shape::random:   if (i % (n / juce::jmax (1, cycles * 4)) == 0) held = rng.nextFloat() * 2.0f - 1.0f; y = held; break;
        }
        const auto x = r.getX() + r.getWidth() * (float) i / (float) n;
        const auto yy = r.getCentreY() - y * r.getHeight() * 0.5f;
        if (i == 0)
            p.startNewSubPath (x, yy);
        else if (s == Shape::square || s == Shape::random)
        {
            // 계단: 세로로 먼저
            p.lineTo (x, p.getCurrentPosition().y);
            p.lineTo (x, yy);
        }
        else if ((s == Shape::saw || s == Shape::sawDown) && i > 0 && std::floor (t) != std::floor ((float) (i - 1) / (float) n * (float) cycles))
        {
            p.lineTo (x, p.getCurrentPosition().y);
            p.lineTo (x, yy);
        }
        else
            p.lineTo (x, yy);
    }
    return p;
}

/** 파형 고르기: 그림 단추 한 줄. */
class ShapePicker : public juce::Component, public juce::TooltipClient
{
public:
    ShapePicker (std::vector<std::pair<int, Shape>> options, juce::StringArray names) : options_ (std::move (options)), names_ (std::move (names)) {}

    std::function<void (int)> onPick;
    void setValue (int v) { if (value_ != v) { value_ = v; repaint(); } }
    int value() const { return value_; }
    int numOptions() const { return (int) options_.size(); }
    int optionValue (int i) const { return options_[(size_t) i].first; }
    juce::Rectangle<int> optionBounds (int i) const
    {
        const auto w = (float) getWidth() / (float) juce::jmax (1, (int) options_.size());
        return juce::Rectangle<float> (w * (float) i, 0.0f, w, (float) getHeight()).toNearestInt();
    }
    juce::String optionName (int i) const { return names_[i]; }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < (int) options_.size(); ++i)
        {
            auto r = optionBounds (i).toFloat().reduced (2.0f, 1.0f);
            const auto on = options_[(size_t) i].first == value_;
            g.setColour (on ? theme::selected : theme::raised);
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (on ? theme::onSelected : theme::text.withAlpha (0.85f));
            const auto icon = r.reduced (juce::jmax (5.0f, r.getWidth() * 0.22f), juce::jmax (5.0f, r.getHeight() * 0.28f));
            g.strokePath (shapePath (options_[(size_t) i].second, icon), juce::PathStrokeType (1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked())
            return;
        for (int i = 0; i < (int) options_.size(); ++i)
            if (optionBounds (i).contains (e.getPosition()))
            {
                value_ = options_[(size_t) i].first;
                repaint();
                if (onPick)
                    onPick (value_);
            }
    }

    juce::String getTooltip() override
    {
        const auto i = (int) (getMouseXYRelative().x * (int) options_.size() / juce::jmax (1, getWidth()));
        return names_[juce::jlimit (0, (int) options_.size() - 1, i)];
    }

private:
    std::vector<std::pair<int, Shape>> options_;
    juce::StringArray names_;
    int value_ = -1;
};

/** 고르는 칸 (노브 자리에 들어간다): 둥근 판에 지금 값, 톡 → 목록. 보이스 수 · 딜레이 길이처럼 몇 개 중 하나. */
class ChoiceCell : public juce::Component
{
public:
    ChoiceCell (juce::String label, std::vector<std::pair<float, juce::String>> options) : label_ (std::move (label)), options_ (std::move (options))
    {
        setTitle (label_);
    }

    std::function<void (float)> onChange;
    void setValue (float v) { if (! juce::approximatelyEqual (v, value_)) { value_ = v; repaint(); } }
    float value() const { return value_; }
    const juce::String& label() const { return label_; }
    void setDimmed (bool d) { if (dimmed_ != d) { dimmed_ = d; repaint(); } }

    juce::String valueText() const
    {
        const std::pair<float, juce::String>* best = nullptr;
        for (auto& o : options_)
            if (best == nullptr || std::abs (o.first - value_) < std::abs (best->first - value_))
                best = &o;
        return best != nullptr ? best->second : juce::String();
    }

    void choose (float v)
    {
        value_ = v;
        repaint();
        if (onChange)
            onChange (v);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        auto value = r.removeFromBottom (14);
        auto name = r.removeFromBottom (15);
        const auto side = (float) juce::jmin (r.getWidth(), r.getHeight()) - 10.0f;
        auto disc = r.toFloat().withSizeKeepingCentre (side, side);
        g.setColour (isMouseButtonDown() ? theme::raisedHi : theme::surfaceHighest);
        g.fillEllipse (disc);
        g.setColour (theme::secondaryContainer);
        g.drawEllipse (disc.reduced (2.0f), 3.0f);
        g.setColour (dimmed_ ? theme::textDim : theme::text);
        g.setFont (theme::font (juce::jlimit (12.0f, 20.0f, side * 0.3f), true));
        g.drawFittedText (valueText(), disc.toNearestInt().reduced (6, 0), juce::Justification::centred, 1, 0.6f);
        g.setFont (theme::font (11.5f, true));
        g.drawFittedText (label_, name, juce::Justification::centred, 1, 0.65f);
        juce::ignoreUnused (value);
    }

    void mouseDown (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        repaint();
        if (! e.mouseWasClicked())
            return;
        juce::PopupMenu m;
        m.addSectionHeader (label_);
        for (auto& o : options_)
            m.addItem (o.second, true, juce::approximatelyEqual (o.first, value_), [safe = juce::Component::SafePointer<ChoiceCell> (this), v = o.first]
            {
                if (safe != nullptr)
                    safe->choose (v);
            });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (44));
    }

private:
    juce::String label_;
    std::vector<std::pair<float, juce::String>> options_;
    float value_ = 0.0f;
    bool dimmed_ = false;
};

/** 그림 칸: 지금 값으로 다시 그린다. */
class Graph : public juce::Component
{
public:
    explicit Graph (std::function<void (juce::Graphics&, juce::Rectangle<float>)> draw) : draw_ (std::move (draw)) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::editorBack);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (theme::line);
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX() + 6.0f, r.getRight() - 6.0f);
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (getLocalBounds().reduced (1));
        draw_ (g, r.reduced (8.0f, 6.0f));
    }

private:
    std::function<void (juce::Graphics&, juce::Rectangle<float>)> draw_;
};

/** ADSR 곡선 (시간은 제곱근 눈금: 짧은 어택도 보이게). */
inline void drawEnvelope (juce::Graphics& g, juce::Rectangle<float> r, float a, float d, float sustain01, float rel)
{
    const auto len = [] (float s) { return std::sqrt (juce::jmax (0.0f, s)) + 0.04f; };
    const auto hold = 0.35f;
    const auto total = len (a) + len (d) + hold + len (rel);
    const auto x = [&] (float u) { return r.getX() + r.getWidth() * u / total; };
    const auto top = r.getY(), bottom = r.getBottom();
    const auto sy = bottom - (bottom - top) * juce::jlimit (0.0f, 1.0f, sustain01);
    juce::Path p;
    p.startNewSubPath (x (0.0f), bottom);
    p.lineTo (x (len (a)), top);
    // 디케이 · 릴리즈는 휘어지게 (엔진 ADSR 은 지수 곡선에 가깝다)
    const auto dx0 = x (len (a)), dx1 = x (len (a) + len (d));
    p.quadraticTo (dx0 + (dx1 - dx0) * 0.25f, sy, dx1, sy);
    const auto rx0 = x (len (a) + len (d) + hold), rx1 = x (total);
    p.lineTo (rx0, sy);
    p.quadraticTo (rx0 + (rx1 - rx0) * 0.25f, bottom, rx1, bottom);
    auto fill = p;
    fill.lineTo (x (0.0f), bottom);
    fill.closeSubPath();
    g.setColour (theme::primary.withAlpha (0.16f));
    g.fillPath (fill);
    g.setColour (theme::primary);
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // 단계 경계 점선
    g.setColour (theme::lineStrong);
    for (auto px : { dx0, dx1, rx0 })
        g.drawVerticalLine ((int) px, top, bottom);
}

/** 칸 (카드) 하나: 제목 · 켜기 · 조작 줄 · 그림 · 칸 격자(노브 · 고르는 칸) · 아래 단추.
    칸 격자의 줄 수는 높이에 맞춘다 (높으면 여러 줄로 좁게, 낮으면 한 줄로 넓게). */
class Section : public juce::Component
{
public:
    Section (juce::String title, int minColumns) : title_ (std::move (title)), minColumns_ (minColumns) {}

    const juce::String& title() const { return title_; }

    Knob& add (std::unique_ptr<Knob> k)
    {
        addAndMakeVisible (*k);
        cells_.push_back (k.get());
        knobs_.push_back (std::move (k));
        return *knobs_.back();
    }
    ChoiceCell& add (std::unique_ptr<ChoiceCell> c)
    {
        addAndMakeVisible (*c);
        cells_.push_back (c.get());
        choices_.push_back (std::move (c));
        return *choices_.back();
    }
    Knob& knob (int i) { return *knobs_[(size_t) i]; }
    int numKnobs() const { return (int) knobs_.size(); }
    ChoiceCell& choice (int i) { return *choices_[(size_t) i]; }
    int numChoices() const { return (int) choices_.size(); }
    juce::Component& cell (int i) { return *cells_[(size_t) i]; }
    int numCells() const { return (int) cells_.size(); }

    void setControls (juce::Component* c, int height = 32) { controls_ = c; controlsHeight_ = height; if (c != nullptr) addAndMakeVisible (c); }
    void setFooter (juce::Component* c, int height = 36) { footer_ = c; footerHeight_ = height; if (c != nullptr) addAndMakeVisible (c); }
    void setGraph (std::unique_ptr<Graph> gr) { graph_ = std::move (gr); addAndMakeVisible (*graph_); }
    Graph* graph() { return graph_.get(); }

    /** 제목 줄의 켜기 단추 (꺼지면 칸이 흐려진다). */
    IconButton& addPower (std::function<void (bool)> onToggle)
    {
        power_ = std::make_unique<IconButton> ("On", icons::Kind::power, true);
        addAndMakeVisible (*power_);
        power_->onClick = [this, onToggle] { setOn (power_->getToggleState()); onToggle (power_->getToggleState()); };
        return *power_;
    }
    IconButton* power() { return power_.get(); }
    void setOn (bool on)
    {
        if (power_ != nullptr)
            power_->setToggleState (on, juce::dontSendNotification);
        if (on_ != on)
        {
            on_ = on;
            for (auto& k : knobs_)
                k->setDimmed (! on);
            for (auto& c : choices_)
                c->setDimmed (! on);
            if (graph_ != nullptr)
                graph_->setAlpha (on ? 1.0f : 0.45f);
            repaint();
        }
    }
    bool isOn() const { return on_; }

    /** 노브 칸 크기 한도 (화면 너비에 맞추려고 줄일 때). 0 = 없음. */
    void setCellLimit (int px) { cellLimit_ = px; }
    /** 칸 격자 줄 수 한도 (너비가 되면 줄을 덜 써서 노브를 크게). 0 = 없음. */
    void setRowCap (int rows) { rowCap_ = rows; }

    /** 칸을 빽빽하게: 열 수를 지키지 않고 아래로 더 쌓는다 (칸이 많아 옆으로 넘칠 때). */
    void setTight (bool t) { tight_ = t; }
    /** 이 너비로 한 줄을 다 쓸 때 (세워 든 폰): 칸 수와, 그림까지 넉넉한 높이 */
    int columnsAcross (int w) const { return juce::jlimit (1, juce::jmax (1, (int) cells_.size()), (w - 2 * pad) / 78); }
    int heightAcross (int w) const
    {
        const auto rows = cells_.empty() ? 0 : ((int) cells_.size() + columnsAcross (w) - 1) / columnsAcross (w);
        return titleHeight + (pad - 2) + (controls_ != nullptr ? controlsHeight_ + 6 : 0) + (footer_ != nullptr ? footerHeight_ + 6 : 0) + (graph_ != nullptr ? 126 : 0) + rows * (78 + 22);
    }

    /** 이 높이에서 칸 너비. */
    int widthFor (int h) const { return juce::jmax (minWidth_, columnsFor (h) * cellSize (h) + 2 * pad); }
    int cellFor (int h) const { return cellSize (h); }
    void setMinWidth (int w) { minWidth_ = w; }
    bool showsGraph (int h) const { return graph_ != nullptr && (across_ || (graphAllowed_ && rawArea (h) - graphMin - 6 >= minCell)); }
    void setAcross (bool a) { across_ = a; }
    /** 화면이 좁으면 그림을 빼고 노브만 (칸을 다 보이게). */
    void setGraphAllowed (bool a) { graphAllowed_ = a; }

    /** 이 높이에서 칸 격자 줄 · 칸 수. */
    int rowsFor (int h) const
    {
        const auto n = juce::jmax (1, (int) cells_.size());
        if (across_)
            return (n + columnsAcross (getWidth()) - 1) / columnsAcross (getWidth());
        const auto maxRows = tight_ ? n : juce::jmax (1, (n + minColumns_ - 1) / minColumns_);
        const auto r = juce::jlimit (1, juce::jmin (n, maxRows), gridArea (h) / (minCell + 2));
        return rowCap_ > 0 ? juce::jmin (r, rowCap_) : r;
    }
    int columnsFor (int h) const
    {
        const auto n = juce::jmax (1, (int) cells_.size());
        return (n + rowsFor (h) - 1) / rowsFor (h);
    }

    void paint (juce::Graphics& g) override
    {
        theme::drawCard (g, getLocalBounds().toFloat(), theme::surfaceHigh, 14.0f);
        auto r = getLocalBounds().reduced (pad, 0).removeFromTop (titleHeight);
        g.setColour (on_ ? theme::text : theme::textDim);
        g.setFont (theme::font (13.0f, true));
        g.drawFittedText (title_, compact (getHeight()) ? r.withWidth (titleWidth()) : r.withTrimmedRight (power_ != nullptr ? 48 : 0), juce::Justification::centredLeft, 1, 0.7f);
    }

    void resized() override
    {
        const auto h = getHeight();
        auto r = getLocalBounds().reduced (pad, 0);
        auto titleRow = r.removeFromTop (titleHeight);
        if (power_ != nullptr)
            power_->setBounds (titleRow.removeFromRight (48).withTrimmedRight (-pad + 2)); // 손가락 크기 (44 이상)
        r.removeFromBottom (pad - 2);
        if (compact (h))
            controls_->setBounds (titleRow.withTrimmedLeft (titleWidth() + 6).withTrimmedRight (power_ != nullptr ? 4 : 0).withSizeKeepingCentre (titleRow.getWidth() - titleWidth() - (power_ != nullptr ? 10 : 6), juce::jmin (controlsHeight_, titleHeight)));
        else if (controls_ != nullptr)
        {
            controls_->setBounds (r.removeFromTop (controlsHeight_));
            r.removeFromTop (6);
        }
        if (footer_ != nullptr)
        {
            footer_->setBounds (r.removeFromBottom (footerHeight_));
            r.removeFromBottom (6);
        }
        const auto rows = rowsFor (h), cols = columnsFor (h);
        // 칸 높이는 격자 몫 안에서 (그림 최소 높이를 지킨다)
        const auto cellH = juce::jmin (juce::jmin (r.getHeight(), gridArea (h)) / rows, cellSize (h) + 22);
        if (graph_ != nullptr)
        {
            const auto withGraph = showsGraph (h);
            graph_->setVisible (withGraph);
            if (withGraph)
            {
                // 그림은 남는 높이만큼 (너무 커지지는 않게, 남으면 아래가 빈다)
                graph_->setBounds (r.removeFromTop (juce::jlimit (graphMin, 420, r.getHeight() - rows * cellH - 6)));
                r.removeFromTop (6);
            }
        }
        // 칸은 가로로 고르게, 위에서부터
        const auto cellW = r.getWidth() / cols;
        auto grid = r.withHeight (cellH * rows);
        for (int i = 0; i < (int) cells_.size(); ++i)
            cells_[(size_t) i]->setBounds (grid.getX() + (i % cols) * cellW, grid.getY() + (i / cols) * cellH, cellW, cellH);
    }

    static constexpr int titleHeight = 44, pad = 10, minCell = 70, maxCell = 100, graphMin = 48;

private:
    /** 낮은 화면(눕힌 폰)에서는 조작 줄을 제목 옆에 둔다 */
    bool compact (int h) const { return controls_ != nullptr && h < 230 && ! across_; }
    int titleWidth() const { return juce::jmin (150, juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (13.0f, true), title_)) + 8); }
    /** 제목 · 조작 줄 · 아래 단추를 뺀 높이 (그림 + 칸 격자). */
    int rawArea (int h) const
    {
        return h - titleHeight - (pad - 2) - (controls_ != nullptr && ! compact (h) ? controlsHeight_ + 6 : 0) - (footer_ != nullptr ? footerHeight_ + 6 : 0);
    }
    /** 칸 격자에 쓸 높이 (그림이 있으면 그림에 3할 남짓은 준다). */
    int gridArea (int h) const
    {
        const auto raw = rawArea (h);
        if (! showsGraph (h))
            return raw;
        if (across_)
            return raw - 126;
        return juce::jmin (raw - graphMin - 6, (int) ((float) raw * 0.68f));
    }
    int cellSize (int h) const
    {
        // 칸 높이에서 이름 · 값 글자(약 30)를 빼면 노브 크기 → 칸 너비는 노브보다 조금 넓게
        auto c = juce::jlimit (minCell - 8, maxCell, gridArea (h) / rowsFor (h) - 6);
        if (cellLimit_ > 0)
            c = juce::jmin (c, cellLimit_);
        return c;
    }

    juce::String title_;
    int minColumns_ = 2, minWidth_ = 0, cellLimit_ = 0, rowCap_ = 0;
    bool graphAllowed_ = true, tight_ = false, across_ = false;
    std::vector<std::unique_ptr<Knob>> knobs_;
    std::vector<std::unique_ptr<ChoiceCell>> choices_;
    std::vector<juce::Component*> cells_;
    juce::Component* controls_ = nullptr;
    juce::Component* footer_ = nullptr;
    int controlsHeight_ = 32, footerHeight_ = 36;
    std::unique_ptr<Graph> graph_;
    std::unique_ptr<IconButton> power_;
    bool on_ = true;
};
} // namespace parts

/** 칸을 늘어놓는 화면. 다 들어가면 한 화면에, 아니면 쪽으로 나누고 옆으로 민다. 칸은 높이가 되면 여러 줄, 낮으면 한 줄. */
class SectionScreen : public juce::Component
{
public:
    /** remembered: 마지막에 본 쪽 (화면마다 하나) */
    SectionScreen (juce::StringArray pageNames, int& remembered) : lastPage_ (remembered), pageCount_ (pageNames.size())
    {
        setOpaque (true);
        addAndMakeVisible (viewport_);
        viewport_.setViewedComponent (&content_, false);
        viewport_.setScrollBarThickness (8);
        viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
        pages_ = std::make_unique<ui::Segmented> (pageNames);
        pages_->onChange = [this] (int i) { lastPage_ = i; layoutSections(); };
        pages_->setSelected (lastPage_);
        addChildComponent (*pages_);
    }

    // 시험에서 쓴다
    int numSections() const { return (int) sections_.size(); }
    parts::Section& section (int i) { return *sections_[(size_t) i]; }
    parts::Section* findSection (const juce::String& title)
    {
        for (auto& s : sections_)
            if (s->title() == title)
                return s.get();
        return nullptr;
    }
    int pageOf (const parts::Section& s) const
    {
        for (size_t i = 0; i < sections_.size(); ++i)
            if (sections_[i].get() == &s)
                return pageOf_[i];
        return -1;
    }
    ui::Segmented& pageControl() { return *pages_; }
    bool showsPages() const { return pages_->isVisible(); }
    int numPages() const { return pageCount_; }
    juce::Viewport& viewport() { return viewport_; }
    int rowsUsed() const { return rows_; }

    void showPage (int p)
    {
        pages_->setSelected (p);
        lastPage_ = p;
        layoutSections();
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::editorBack); }
    void resized() override { layoutSections(); }

protected:
    parts::Section& add (std::unique_ptr<parts::Section> sec, int page)
    {
        sections_.push_back (std::move (sec));
        pageOf_.push_back (page);
        content_.addAndMakeVisible (*sections_.back());
        return *sections_.back();
    }
    /** 위에 늘 두는 것 (그림 등)의 자리를 뺀 나머지 */
    virtual juce::Rectangle<int> sectionArea() { return getLocalBounds(); }
    /** 쪽 단추의 자리 (area 에서 떼어 낸다). 손가락 크기 (44) */
    virtual juce::Rectangle<int> pageBar (juce::Rectangle<int>& area) { return area.removeFromTop (54).reduced (8, 5); }

    /** 보이는 칸의 노브를 지금 값에 맞춘다 (바뀌었으면 그림도 다시) */
    void refreshSections()
    {
        for (auto& s : sections_)
        {
            if (! s->isVisible())
                continue;
            bool changed = false;
            for (int k = 0; k < s->numKnobs(); ++k)
                changed = s->knob (k).refresh() || changed;
            if (changed || anyKnobDown (*s))
                if (auto* gr = s->graph())
                    gr->repaint();
        }
    }
    static bool anyKnobDown (parts::Section& s)
    {
        for (int k = 0; k < s.numKnobs(); ++k)
            if (s.knob (k).slider().isMouseButtonDown())
                return true;
        return false;
    }

    /** 줄 나누기: 순서 그대로, 줄마다 너비가 비슷하게. */
    static std::vector<int> splitRows (const std::vector<int>& widths, int rows)
    {
        std::vector<int> rowOf (widths.size(), 0);
        if (rows <= 1)
            return rowOf;
        int total = 0;
        for (auto w : widths)
            total += w;
        int run = 0, row = 0;
        for (size_t i = 0; i < widths.size(); ++i)
        {
            if (row < rows - 1 && run > 0 && run + widths[i] / 2 > total * (row + 1) / rows)
                ++row;
            rowOf[i] = row;
            run += widths[i];
        }
        return rowOf;
    }

    struct Plan
    {
        int rows = 1, rowH = 0, cellLimit = 0, rowCap = 0, width = 0;
        std::vector<int> rowOf;
        bool fits = false, graphs = true, tight = false;
    };

    /** 이 칸들을 w×h 안에 놓을 방법. 화면 줄 수(1~3)마다, 칸 격자를 덜 쌓는 것(노브가 크다)부터 해 보고,
        조금 넘치면 노브를 살짝 줄여 맞춘다. 끝까지 안 들어가면 가장 좁은 것으로 두고 옆으로 민다. */
    Plan plan (const std::vector<parts::Section*>& secs, int w, int h, bool mayDropGraphs) const
    {
        constexpr int gap = 8, margin = 8, minRow = 226;
        const auto maxRows = juce::jlimit (1, 3, (h - 2 * margin + gap) / (minRow + gap));

        const auto attempt = [&] (int rows, int cap, bool allowShrink, Plan& p)
        {
            p = {};
            p.rows = rows;
            p.rowH = (h - 2 * margin - (rows - 1) * gap) / rows;
            p.rowCap = cap;
            std::vector<int> widths;
            for (auto* s : secs)
            {
                s->setCellLimit (0);
                s->setRowCap (cap);
                widths.push_back (s->widthFor (p.rowH));
            }
            p.rowOf = splitRows (widths, rows);
            const auto rowWidth = [&] (int r)
            {
                int sum = 2 * margin - gap;
                for (size_t i = 0; i < secs.size(); ++i)
                    if (p.rowOf[i] == r)
                        sum += secs[i]->widthFor (p.rowH) + gap;
                return sum;
            };
            int need = 0;
            for (int r = 0; r < rows; ++r)
                need = juce::jmax (need, rowWidth (r));
            p.width = need;
            if (need <= w)
                return (p.fits = true);
            if (! allowShrink)
                return false;
            // 노브를 줄이면 들어가나: 줄마다 (너비 − 고정 부분) ÷ 칸 수
            int cell = parts::Section::maxCell, natural = parts::Section::maxCell;
            for (int r = 0; r < rows; ++r)
            {
                int cols = 0, fixed = 2 * margin - gap, nat = 0, count = 0;
                for (size_t i = 0; i < secs.size(); ++i)
                    if (p.rowOf[i] == r)
                    {
                        cols += secs[i]->columnsFor (p.rowH);
                        fixed += 2 * parts::Section::pad + gap;
                        nat += secs[i]->cellFor (p.rowH);
                        ++count;
                    }
                if (cols > 0)
                {
                    cell = juce::jmin (cell, (w - fixed) / cols);
                    natural = juce::jmin (natural, nat / count);
                }
            }
            // 손가락 크기 아래로, 또 원래보다 많이 작게는 줄이지 않는다
            if (cell < 62 || (cap > 0 && cell < natural * 85 / 100))
                return false;
            p.cellLimit = cell;
            for (auto* s : secs)
                s->setCellLimit (cell);
            need = 0;
            for (int r = 0; r < rows; ++r)
                need = juce::jmax (need, rowWidth (r));
            p.width = need;
            return (p.fits = need <= w);
        };

        // 그림이 없는 칸들(이펙트)은 낮게 여러 줄로 놓는 편이 덜 빈다
        const auto anyGraph = std::any_of (secs.begin(), secs.end(), [] (auto* s) { return s->graph() != nullptr; });
        Plan p, best;
        // 그림을 둔 채로 먼저, 안 되면 그림을 빼고 (옆으로 밀지 않고 칸이 다 보이게)
        for (auto graphs : { true, false })
        {
            if (! graphs && (! anyGraph || ! mayDropGraphs))
                break;
            for (auto* s : secs)
            {
                s->setGraphAllowed (graphs);
                s->setTight (false);
            }
            for (int i = 1; i <= maxRows; ++i)
            {
                const auto rows = anyGraph ? i : maxRows + 1 - i;
                for (int cap = 1; cap <= 4; ++cap)
                    if (attempt (rows, cap, true, p))
                        return (p.graphs = graphs, p);
                if (attempt (rows, 0, true, p))
                    return (p.graphs = graphs, p);
            }
            // 그래도 옆으로 넘치면: 칸을 아래로 더 쌓아서라도 한눈에
            if (! graphs || ! anyGraph)
            {
                for (auto* s : secs)
                    s->setTight (true);
                for (int cap = 2; cap <= 5; ++cap)
                    if (attempt (1, cap, true, p))
                        return (p.graphs = graphs, p.tight = true, p);
                for (auto* s : secs)
                    s->setTight (false);
            }
        }
        for (auto* s : secs)
            s->setGraphAllowed (true);
        attempt (maxRows, 0, false, best);
        return best;
    }

    void layoutSections()
    {
        auto area = sectionArea();
        if (area.isEmpty())
            return;
        constexpr int gap = 8, margin = 8;

        std::vector<parts::Section*> all;
        for (auto& s : sections_)
            all.push_back (s.get());

        // 세워 든 폰: 칸마다 한 줄을 다 쓰고 위아래로 민다
        const auto upright = area.getWidth() < 540 && area.getHeight() > area.getWidth() * 3 / 4;
        for (auto* s : all)
            s->setAcross (upright);
        // 한쪽으로만 밀린다: 세우면 위아래, 눕히면 옆
        viewport_.setScrollBarsShown (upright, ! upright);
        const auto barSize = viewport_.getScrollBarThickness();
        if (upright)
        {
            // 칸이 몇 없으면 쪽을 나누지 않고 한 줄로 잇는다
            const auto w = area.getWidth() - 2 * margin;
            auto together = 0;
            for (auto* s : all)
                together += s->heightAcross (w) + gap;
            const auto paged = together > area.getHeight() * 22 / 10;
            pages_->setVisible (paged);
            if (paged)
            {
                const auto bar = pageBar (area);
                pages_->setBounds (bar.withSizeKeepingCentre (juce::jmin (bar.getWidth(), 560), bar.getHeight()));
            }
            viewport_.setBounds (area);
            rows_ = 0;
            auto y = margin;
            for (size_t i = 0; i < sections_.size(); ++i)
            {
                auto& s = *sections_[i];
                s.setVisible (! paged || pageOf_[i] == pages_->selected());
                if (! s.isVisible())
                    continue;
                s.setCellLimit (0);
                s.setRowCap (0);
                const auto h = s.heightAcross (w);
                s.setBounds (margin, y, w, h);
                s.resized(); // 크기가 그대로여도 칸 나누는 법이 바뀌었을 수 있다
                y += h + gap;
                ++rows_;
            }
            // 막대는 칸 오른쪽의 빈 자리(margin)에 선다
            const auto tall = juce::jmax (area.getHeight(), y - gap + margin);
            content_.setSize (area.getWidth() - (tall > area.getHeight() ? barSize : 0), tall);
            return;
        }

        // 다 들어가면 한 화면에, 아니면 쪽(오실레이터 · 필터 … )으로 나눈다
        auto chosen = plan (all, area.getWidth(), area.getHeight(), false); // 다 한 화면에: 그림은 빼지 않는다
        std::vector<parts::Section*> shown = all;
        if (! chosen.fits)
        {
            pages_->setVisible (true);
            const auto bar = pageBar (area);
            pages_->setBounds (bar.withSizeKeepingCentre (juce::jmin (bar.getWidth(), 560), bar.getHeight()));
            shown.clear();
            for (size_t i = 0; i < sections_.size(); ++i)
                if (pageOf_[i] == pages_->selected())
                    shown.push_back (sections_[i].get());
            chosen = plan (shown, area.getWidth(), area.getHeight(), true);
            if (! chosen.fits) // 옆으로 밀어야 하면 막대가 설 자리를 뺀 높이로
                chosen = plan (shown, area.getWidth(), area.getHeight() - barSize, true);
        }
        else
            pages_->setVisible (false);

        viewport_.setBounds (area);
        rows_ = chosen.rows;
        for (auto& s : sections_)
            s->setVisible (std::find (shown.begin(), shown.end(), s.get()) != shown.end());
        for (auto* s : shown)
        {
            s->setGraphAllowed (chosen.graphs);
            s->setTight (chosen.tight);
            s->setCellLimit (chosen.cellLimit);
            s->setRowCap (chosen.rowCap);
        }

        // 줄마다 남는 폭은 칸에 나눠 준다 (너무 늘이지는 않고 가운데로)
        const auto vw = area.getWidth();
        const auto contentW = juce::jmax (vw, chosen.width);
        const auto scroll = chosen.width > vw ? barSize : 0;
        content_.setSize (contentW, juce::jmax (area.getHeight() - scroll, chosen.rows * chosen.rowH + (chosen.rows - 1) * gap + 2 * margin));
        for (int r = 0; r < chosen.rows; ++r)
        {
            std::vector<int> widths;
            std::vector<parts::Section*> row;
            int used = 2 * margin - gap;
            for (size_t i = 0; i < shown.size(); ++i)
                if (chosen.rowOf[i] == r)
                {
                    row.push_back (shown[i]);
                    widths.push_back (shown[i]->widthFor (chosen.rowH));
                    used += widths.back() + gap;
                }
            if (row.empty())
                continue;
            const auto stretch = used < contentW ? juce::jmin (1.3f, (float) (contentW - 2 * margin - (int) (row.size() - 1) * gap)
                                                                        / (float) juce::jmax (1, used - 2 * margin - (int) (row.size() - 1) * gap))
                                                 : 1.0f;
            int total = (int) (row.size() - 1) * gap;
            for (auto& w : widths)
                total += (w = juce::roundToInt ((float) w * stretch));
            auto x = juce::jmax (margin, (contentW - total) / 2);
            for (size_t i = 0; i < row.size(); ++i)
            {
                row[i]->setBounds (x, margin + r * (chosen.rowH + gap), widths[i], chosen.rowH);
                x += widths[i] + gap;
            }
        }
    }

    juce::Viewport viewport_;
    juce::Component content_;
    std::unique_ptr<ui::Segmented> pages_;
    std::vector<std::unique_ptr<parts::Section>> sections_;
    std::vector<int> pageOf_;
    int& lastPage_;
    const int pageCount_;
    int rows_ = 1;
};

/** onResize 를 받는 빈 판 (조작 줄 묶음). */
struct ResizeRow : public juce::Component
{
    std::function<void()> onResize;
    void resized() override { if (onResize) onResize(); }
};

} // namespace pd
