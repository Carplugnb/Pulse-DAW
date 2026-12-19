#pragma once

#include "PluginControls.h"

namespace pd
{

/** 내장 신스 4OSC (Tracktion) 의 Pulse 화면. 4OSC 는 자체 화면이 없어서 파라미터 목록만 보였다.
    오실레이터 4 · 필터 · 엔벨로프 · LFO · 이펙트 · 연주를 칸(카드)으로 나누고, 그림(파형 · 필터 곡선 · ADSR)은
    지금 값으로 그린다. 칸은 높이가 되면 두 줄, 낮으면 한 줄로 늘어서고 옆으로 민다. */
inline bool hasPulseScreen (te::Plugin& p) { return dynamic_cast<te::FourOscPlugin*> (&p) != nullptr; }

namespace fourosc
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
    te::AutomatableParameter::Ptr param_;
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

    /** 이 높이에서 칸 너비. */
    int widthFor (int h) const { return juce::jmax (minWidth_, columnsFor (h) * cellSize (h) + 2 * pad); }
    int cellFor (int h) const { return cellSize (h); }
    void setMinWidth (int w) { minWidth_ = w; }
    bool showsGraph (int h) const { return graph_ != nullptr && graphAllowed_ && rawArea (h) - graphMin - 6 >= minCell; }
    /** 화면이 좁으면 그림을 빼고 노브만 (칸을 다 보이게). */
    void setGraphAllowed (bool a) { graphAllowed_ = a; }

    /** 이 높이에서 칸 격자 줄 · 칸 수. */
    int rowsFor (int h) const
    {
        const auto n = juce::jmax (1, (int) cells_.size());
        const auto maxRows = juce::jmax (1, (n + minColumns_ - 1) / minColumns_);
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
        g.drawFittedText (title_, r.withTrimmedRight (power_ != nullptr ? 48 : 0), juce::Justification::centredLeft, 1, 0.7f);
    }

    void resized() override
    {
        const auto h = getHeight();
        auto r = getLocalBounds().reduced (pad, 0);
        auto titleRow = r.removeFromTop (titleHeight);
        if (power_ != nullptr)
            power_->setBounds (titleRow.removeFromRight (48).withTrimmedRight (-pad + 2)); // 손가락 크기 (44 이상)
        r.removeFromBottom (pad - 2);
        if (controls_ != nullptr)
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
                graph_->setBounds (r.removeFromTop (juce::jlimit (graphMin, juce::jmax (graphMin, 240), r.getHeight() - rows * cellH - 6)));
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
    /** 제목 · 조작 줄 · 아래 단추를 뺀 높이 (그림 + 칸 격자). */
    int rawArea (int h) const
    {
        return h - titleHeight - (pad - 2) - (controls_ != nullptr ? controlsHeight_ + 6 : 0) - (footer_ != nullptr ? footerHeight_ + 6 : 0);
    }
    /** 칸 격자에 쓸 높이 (그림이 있으면 그림에 3할 남짓은 준다). */
    int gridArea (int h) const
    {
        const auto raw = rawArea (h);
        if (! showsGraph (h))
            return raw;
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
    bool graphAllowed_ = true;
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
} // namespace fourosc

class FourOscScreen : public juce::Component, private juce::Timer
{
public:
    FourOscScreen (Session& s, te::FourOscPlugin& synth) : session_ (s), synth_ (&synth)
    {
        using namespace fourosc;
        setOpaque (true);
        addAndMakeVisible (viewport_);
        viewport_.setViewedComponent (&content_, false);
        viewport_.setScrollBarsShown (true, true);
        viewport_.setScrollBarThickness (8);
        viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);

        pages_ = std::make_unique<ui::Segmented> (juce::StringArray { u8 ("오실레이터"), u8 ("필터 · 엔벨로프"), u8 ("모듈레이션"), u8 ("이펙트 · 연주") });
        pages_->onChange = [this] (int i) { lastPage() = i; layoutSections(); };
        pages_->setSelected (lastPage());
        addChildComponent (*pages_);

        const auto st = [] (float v) { const auto i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i) + u8 (" 반음"); };
        const auto cents = [] (float v) { const auto i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i) + u8 (" 센트"); };
        const auto pct100 = [] (float v) { return percent (v, 100.0f); };
        const auto pct = [] (float v) { return percent (v); };
        const auto time = [] (float v) { return seconds (v); };

        // 오실레이터 4개: 모양 · 음높이 · 미세 · 음량 · 펄스 폭 · 디튠 · 퍼짐 · 보이스
        for (int i = 0; i < synth.oscParams.size(); ++i)
        {
            auto* o = synth.oscParams[i];
            auto sec = std::make_unique<Section> ("OSC " + juce::String (i + 1), 2);
            sec->setMinWidth (220);
            sec->add (std::make_unique<Knob> (o->tune.get(), u8 ("음높이"), st, true));
            sec->add (std::make_unique<Knob> (o->fineTune.get(), u8 ("미세"), cents, true));
            sec->add (std::make_unique<Knob> (o->level.get(), u8 ("음량"), decibels));
            sec->add (std::make_unique<Knob> (o->pulseWidth.get(), u8 ("펄스 폭"), pct100));
            sec->add (std::make_unique<Knob> (o->detune.get(), u8 ("디튠"), [] (float v) { return percent (v, 200.0f); }));
            sec->add (std::make_unique<Knob> (o->spread.get(), u8 ("퍼짐"), [] (float v) { return signedPercent (v); }, true));
            sec->add (std::make_unique<Knob> (o->pan.get(), u8 ("좌우"), [] (float v) { return signedPercent (v, 100.0f); }, true));
            std::vector<std::pair<float, juce::String>> voiceOptions;
            for (int v = 1; v <= 8; ++v)
                voiceOptions.push_back ({ (float) v, juce::String (v) });
            auto& voices = sec->add (std::make_unique<ChoiceCell> (u8 ("보이스"), voiceOptions));
            voices.onChange = [this, i] (float v) { synth_->oscParams[i]->voicesValue = juce::roundToInt (v); repaintGraphs(); };

            auto picker = std::make_unique<ShapePicker> (std::vector<std::pair<int, Shape>> { { 1, Shape::sine }, { 2, Shape::square }, { 3, Shape::saw },
                                                                                             { 4, Shape::triangle }, { 5, Shape::noise } },
                                                         juce::StringArray { u8 ("사인"), u8 ("사각"), u8 ("톱니"), u8 ("삼각"), u8 ("노이즈") });
            picker->onPick = [this, i] (int w) { setOscWave (i, w); };
            sec->setControls (picker.get());
            auto& power = sec->addPower ([this, i] (bool on) { setOscWave (i, on ? juce::jmax (1, lastWave_[(size_t) i]) : 0); });
            power.setTooltip (u8 ("이 오실레이터 켜기 · 끄기"));

            sec->setGraph (std::make_unique<Graph> ([this, i] (juce::Graphics& g, juce::Rectangle<float> r) { drawOscillator (g, r, i); }));
            pickers_.push_back (std::move (picker));
            oscSections_.push_back (sec.get());
            add (std::move (sec), 0);
            lastWave_.push_back (juce::jmax (1, (int) o->waveShapeValue.get()));
        }

        // 필터
        {
            auto sec = std::make_unique<Section> (u8 ("필터"), 3);
            sec->setMinWidth (260);
            sec->add (std::make_unique<Knob> (synth.filterFreq.get(), u8 ("밝기"), [] (float v) { return hertz (noteToHz (v)); }));
            sec->add (std::make_unique<Knob> (synth.filterResonance.get(), u8 ("울림"), pct));
            sec->add (std::make_unique<Knob> (synth.filterAmount.get(), u8 ("엔벨로프 양"), [] (float v) { return signedPercent (v, 100.0f); }, true));
            sec->add (std::make_unique<Knob> (synth.filterKey.get(), u8 ("건반 따라"), pct));
            sec->add (std::make_unique<Knob> (synth.filterVelocity.get(), u8 ("세기 감도"), pct));
            filterType_ = std::make_unique<ui::Segmented> (juce::StringArray { u8 ("끔"), "LP", "HP", "BP", u8 ("노치") });
            filterType_->onChange = [this] (int i)
            {
                synth_->filterTypeValue = i;
                filterSection_->setOn (i != 0);
                repaintGraphs();
            };
            filterSlope_ = std::make_unique<ui::Segmented> (juce::StringArray { "12", "24 dB" });
            filterSlope_->onChange = [this] (int i) { synth_->filterSlopeValue = i == 0 ? 12 : 24; repaintGraphs(); };
            filterRow_.addAndMakeVisible (*filterType_);
            filterRow_.addAndMakeVisible (*filterSlope_);
            filterRow_.onResize = [this]
            {
                auto r = filterRow_.getLocalBounds();
                filterSlope_->setBounds (r.removeFromRight (juce::jlimit (86, 120, r.getWidth() / 3)));
                r.removeFromRight (6);
                filterType_->setBounds (r);
            };
            sec->setControls (&filterRow_);
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r) { drawFilter (g, r); }));
            filterSection_ = sec.get();
            add (std::move (sec), 1);
        }

        // 필터 엔벨로프 · 음량 엔벨로프 (그림은 지금 ADSR)
        {
            auto sec = std::make_unique<Section> (u8 ("필터 엔벨로프"), 4);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (synth.filterAttack.get(), u8 ("어택"), time));
            sec->add (std::make_unique<Knob> (synth.filterDecay.get(), u8 ("디케이"), time));
            sec->add (std::make_unique<Knob> (synth.filterSustain.get(), u8 ("서스테인"), pct));
            sec->add (std::make_unique<Knob> (synth.filterRelease.get(), u8 ("릴리즈"), time));
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                drawEnvelope (g, r, synth_->filterAttack->getCurrentValue(), synth_->filterDecay->getCurrentValue(),
                              synth_->filterSustain->getCurrentValue() / 100.0f, synth_->filterRelease->getCurrentValue());
            }));
            add (std::move (sec), 1);
        }
        {
            auto sec = std::make_unique<Section> (u8 ("음량 엔벨로프"), 4);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (synth.ampAttack.get(), u8 ("어택"), time));
            sec->add (std::make_unique<Knob> (synth.ampDecay.get(), u8 ("디케이"), time));
            sec->add (std::make_unique<Knob> (synth.ampSustain.get(), u8 ("서스테인"), pct));
            sec->add (std::make_unique<Knob> (synth.ampRelease.get(), u8 ("릴리즈"), time));
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                drawEnvelope (g, r, synth_->ampAttack->getCurrentValue(), synth_->ampDecay->getCurrentValue(),
                              synth_->ampSustain->getCurrentValue() / 100.0f, synth_->ampRelease->getCurrentValue());
            }));
            add (std::move (sec), 1);
        }

        // LFO 2개: 모양 · 빠르기 · 깊이 · 보내는 양 + 보낼 곳 (4OSC 모듈레이션 매트릭스)
        for (int i = 0; i < synth.lfoParams.size(); ++i)
        {
            auto* l = synth.lfoParams[i];
            auto sec = std::make_unique<Section> ("LFO " + juce::String (i + 1), 3);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (l->rate.get(), u8 ("빠르기"), [] (float v) { return hertz (v); }));
            sec->add (std::make_unique<Knob> (l->depth.get(), u8 ("깊이"), pct100));
            auto amount = std::make_unique<Knob> (nullptr, u8 ("보내는 양"), [] (float v) { return signedPercent (v, 100.0f); }, true);
            amount->slider().setRange (-1.0, 1.0);
            amount->slider().setValue (0.0, juce::dontSendNotification);
            amount->slider().setDoubleClickReturnValue (true, 0.0);
            amount->onChange = [this, i] { applyLfoAmount (i); };
            lfoAmounts_.push_back (&sec->add (std::move (amount)));

            auto picker = std::make_unique<ShapePicker> (std::vector<std::pair<int, Shape>> { { 1, Shape::sine }, { 2, Shape::triangle }, { 3, Shape::saw },
                                                                                             { 4, Shape::sawDown }, { 5, Shape::square }, { 6, Shape::random } },
                                                         juce::StringArray { u8 ("사인"), u8 ("삼각"), u8 ("톱니 위"), u8 ("톱니 아래"), u8 ("사각"), u8 ("랜덤") });
            picker->onPick = [this, i] (int w) { synth_->lfoParams[i]->waveShapeValue = w; repaintGraphs(); };
            sec->setControls (picker.get());

            auto target = std::make_unique<juce::TextButton>();
            ui::style (*target, ui::Variant::secondary);
            target->onClick = [this, i] { showLfoTargets (i); };
            sec->setFooter (target.get());
            sec->setGraph (std::make_unique<Graph> ([this, i] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                const Shape shapes[] = { Shape::sine, Shape::sine, Shape::triangle, Shape::saw, Shape::sawDown, Shape::square, Shape::random };
                auto* lp = synth_->lfoParams[i];
                const auto depth = juce::jlimit (0.05f, 1.0f, lp->depth->getCurrentValue());
                // 1초에 몇 번 (2초 창): 빠를수록 촘촘히
                const auto cycles = juce::jlimit (1, 24, juce::roundToInt (lp->rate->getCurrentValue() * 2.0f));
                g.setColour (theme::primary);
                g.strokePath (shapePath (shapes[juce::jlimit (0, 6, (int) lp->waveShapeValue.get())], r.withSizeKeepingCentre (r.getWidth(), r.getHeight() * depth), cycles),
                              juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                g.setColour (theme::textDim);
                g.setFont (theme::small (10.0f));
                g.drawText (u8 ("2초"), r, juce::Justification::bottomRight);
            }));
            lfoTargets_.push_back (std::move (target));
            pickers_.push_back (std::move (picker));
            lfoSections_.push_back (sec.get());
            add (std::move (sec), 2);
        }

        // 모드 엔벨로프 2개: 음을 누를 때마다 도는 ADSR 을 보낼 곳으로 (음높이 내려 찍기 · 필터 쓸기 같은 것)
        for (int e = 0; e < synth.modEnvParams.size(); ++e)
        {
            auto* me = synth.modEnvParams[e];
            const auto index = synth.lfoParams.size() + e; // 보낼 곳 번호: LFO 1 · 2 다음 (4OSC 의 env1 · env2)
            auto sec = std::make_unique<Section> (u8 ("모드 엔벨로프 ") + juce::String (e + 1), 3);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (me->modAttack.get(), u8 ("어택"), time));
            sec->add (std::make_unique<Knob> (me->modDecay.get(), u8 ("디케이"), time));
            sec->add (std::make_unique<Knob> (me->modSustain.get(), u8 ("서스테인"), pct));
            sec->add (std::make_unique<Knob> (me->modRelease.get(), u8 ("릴리즈"), time));
            auto amount = std::make_unique<Knob> (nullptr, u8 ("보내는 양"), [] (float v) { return signedPercent (v, 100.0f); }, true);
            amount->slider().setRange (-1.0, 1.0);
            amount->slider().setValue (0.0, juce::dontSendNotification);
            amount->slider().setDoubleClickReturnValue (true, 0.0);
            amount->onChange = [this, index] { applyLfoAmount (index); };
            lfoAmounts_.push_back (&sec->add (std::move (amount)));
            auto target = std::make_unique<juce::TextButton>();
            ui::style (*target, ui::Variant::secondary);
            target->onClick = [this, index] { showLfoTargets (index); };
            sec->setFooter (target.get());
            sec->setGraph (std::make_unique<Graph> ([this, e] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                auto* mp = synth_->modEnvParams[e];
                drawEnvelope (g, r, mp->modAttack->getCurrentValue(), mp->modDecay->getCurrentValue(),
                              mp->modSustain->getCurrentValue() / 100.0f, mp->modRelease->getCurrentValue());
            }));
            lfoTargets_.push_back (std::move (target));
            add (std::move (sec), 2);
        }

        // 연주: 보이스 방식 · 글라이드 · 세기 감도 · 전체 음량
        {
            auto sec = std::make_unique<Section> (u8 ("연주"), 3);
            sec->setMinWidth (230);
            sec->add (std::make_unique<Knob> (synth.legato.get(), u8 ("글라이드"), [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
            sec->add (std::make_unique<Knob> (synth.ampVelocity.get(), u8 ("세기 감도"), pct));
            sec->add (std::make_unique<Knob> (synth.masterLevel.get(), u8 ("전체 음량"), decibels));
            voiceMode_ = std::make_unique<ui::Segmented> (juce::StringArray { u8 ("모노"), u8 ("레가토"), u8 ("폴리") });
            voiceMode_->onChange = [this] (int i) { synth_->voiceModeValue = i; };
            sec->setControls (voiceMode_.get());
            // 세기 → 소리 크기 (엔진과 같은 식): 세기 감도를 돌리면 곡선이 바뀐다
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                const auto sens = synth_->ampVelocity->getCurrentValue() / 100.0f;
                const auto gainOf = [sens] (float vel) { const auto v = vel * sens + 1.0f - sens; return v * std::pow (25.0f, v) * 0.04f; };
                juce::Path p;
                for (int i = 0; i <= 64; ++i)
                {
                    const auto vel = (float) i / 64.0f;
                    const juce::Point<float> pt { r.getX() + r.getWidth() * vel, r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, gainOf (vel)) };
                    if (i == 0)
                        p.startNewSubPath (pt);
                    else
                        p.lineTo (pt);
                }
                g.setColour (theme::primary);
                g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (theme::textDim);
                g.setFont (theme::small (10.0f));
                g.drawText (u8 ("세기 → 소리 크기"), r, juce::Justification::topLeft);
            }));
            add (std::move (sec), 3);
        }

        // 이펙트: 디스토션 · 코러스 · 딜레이 · 리버브 (칸마다 켜기)
        effect (u8 ("디스토션"), synth.distortionOnValue, { { synth.distortion.get(), u8 ("드라이브"), pct100 } });
        effect (u8 ("코러스"), synth.chorusOnValue,
                { { synth.chorusSpeed.get(), u8 ("빠르기"), [] (float v) { return hertz (v); } },
                  { synth.chorusDepth.get(), u8 ("깊이"), [] (float v) { return juce::String (v, 1) + " ms"; } },
                  { synth.chorusWidth.get(), u8 ("넓이"), pct100 },
                  { synth.chorusMix.get(), u8 ("양"), pct100 } });
        auto& delay = effect (u8 ("딜레이"), synth.delayOnValue,
                              { { synth.delayFeedback.get(), u8 ("되돌림"), decibels },
                                { synth.delayCrossfeed.get(), u8 ("좌우 교차"), decibels },
                                { synth.delayMix.get(), u8 ("양"), pct100 } });
        auto& delayTime = delay.add (std::make_unique<ChoiceCell> (u8 ("길이"), std::vector<std::pair<float, juce::String>> {
                                                                                   { 0.25f, "1/16" }, { 0.5f, "1/8" }, { 0.75f, "1/8." }, { 1.0f, "1/4" },
                                                                                   { 1.5f, "1/4." }, { 2.0f, "1/2" }, { 3.0f, u8 ("3박") }, { 4.0f, u8 ("4박") } }));
        delayTime.onChange = [this] (float v) { synth_->delayValue = v; };
        effect (u8 ("리버브"), synth.reverbOnValue,
                { { synth.reverbSize.get(), u8 ("공간 크기"), pct100 },
                  { synth.reverbDamping.get(), u8 ("먹먹함"), pct100 },
                  { synth.reverbWidth.get(), u8 ("넓이"), pct100 },
                  { synth.reverbMix.get(), u8 ("양"), pct100 } });

        for (auto& sec : sections_)
            content_.addAndMakeVisible (*sec);
        syncFromSynth();
        startTimerHz (15);
    }

    // 테스트에서 쓴다
    int numSections() const { return (int) sections_.size(); }
    fourosc::Section& section (int i) { return *sections_[(size_t) i]; }
    fourosc::Section* findSection (const juce::String& title)
    {
        for (auto& s : sections_)
            if (s->title() == title)
                return s.get();
        return nullptr;
    }
    int pageOf (const fourosc::Section& s) const
    {
        for (size_t i = 0; i < sections_.size(); ++i)
            if (sections_[i].get() == &s)
                return pageOf_[i];
        return -1;
    }
    fourosc::ShapePicker& oscWavePicker (int osc) { return *pickers_[(size_t) osc]; }
    ui::Segmented& filterTypeControl() { return *filterType_; }
    ui::Segmented& pageControl() { return *pages_; }
    bool showsPages() const { return pages_->isVisible(); }
    juce::TextButton& lfoTargetButton (int i) { return *lfoTargets_[(size_t) i]; }
    fourosc::Knob& lfoAmountKnob (int i) { return *lfoAmounts_[(size_t) i]; }
    juce::Viewport& viewport() { return viewport_; }
    int rowsUsed() const { return rows_; }

    void showPage (int p)
    {
        pages_->setSelected (p);
        lastPage() = p;
        layoutSections();
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::editorBack); }

    void resized() override { layoutSections(); }

    /** LFO 의 보낼 곳 (모듈레이션 대상). */
    struct Target
    {
        juce::String name;
        te::AutomatableParameter* param;
    };
    juce::Array<Target> lfoTargetsList() const
    {
        juce::Array<Target> t;
        t.add ({ fourosc::u8 ("밝기 (필터)"), synth_->filterFreq.get() });
        t.add ({ fourosc::u8 ("울림 (필터)"), synth_->filterResonance.get() });
        for (int i = 0; i < synth_->oscParams.size(); ++i)
        {
            t.add ({ fourosc::u8 ("음높이 · OSC ") + juce::String (i + 1), synth_->oscParams[i]->tune.get() });
            t.add ({ fourosc::u8 ("펄스 폭 · OSC ") + juce::String (i + 1), synth_->oscParams[i]->pulseWidth.get() });
            t.add ({ fourosc::u8 ("음량 · OSC ") + juce::String (i + 1), synth_->oscParams[i]->level.get() });
        }
        t.add ({ fourosc::u8 ("전체 음량"), synth_->masterLevel.get() });
        return t;
    }

    /** 모듈레이션 소스 번호 (0 · 1 = LFO, 2 · 3 = 모드 엔벨로프) 가 지금 보내는 곳들. */
    juce::Array<te::AutomatableParameter*> lfoTargets (int source) const
    {
        juce::Array<te::AutomatableParameter*> found;
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + source);
        for (auto& t : lfoTargetsList())
            if (synth_->getModulationDepth (src, t.param) >= -1.0f)
                found.add (t.param);
        return found;
    }
    /** 첫 보낼 곳 (없으면 nullptr). */
    te::AutomatableParameter* lfoTarget (int source) const { const auto all = lfoTargets (source); return all.isEmpty() ? nullptr : all.getFirst(); }

    /** 보낼 곳 하나를 더하거나 뺀다 (여러 곳에 같은 양으로). */
    void toggleLfoTarget (int source, te::AutomatableParameter* param)
    {
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + source);
        if (synth_->getModulationDepth (src, param) >= -1.0f)
            synth_->clearModulation (src, param);
        else
        {
            const auto amount = (float) lfoAmounts_[(size_t) source]->slider().getValue();
            synth_->setModulationDepth (src, param, std::abs (amount) < 0.01f ? 0.5f : amount);
        }
        static_cast<te::Plugin*> (synth_)->flushPluginStateToValueTree();
        session_.edit().markAsChanged();
        syncLfoTargets();
    }
    juce::String sourceName (int source) const
    {
        const auto lfos = synth_->lfoParams.size();
        return source < lfos ? "LFO " + juce::String (source + 1) : fourosc::u8 ("모드 엔벨로프 ") + juce::String (source - lfos + 1);
    }

    void setLfoTarget (int lfo, te::AutomatableParameter* param, float amount)
    {
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + lfo);
        for (auto& t : lfoTargetsList())
            if (synth_->getModulationDepth (src, t.param) >= -1.0f)
                synth_->clearModulation (src, t.param);
        if (param != nullptr)
            synth_->setModulationDepth (src, param, juce::jlimit (-1.0f, 1.0f, amount));
        static_cast<te::Plugin*> (synth_)->flushPluginStateToValueTree(); // 매트릭스는 상태 트리에 적어야 저장된다
        session_.edit().markAsChanged();
        syncLfoTargets();
    }

private:
    struct KnobSpec
    {
        te::AutomatableParameter* param;
        juce::String label;
        fourosc::Format format;
    };

    fourosc::Section& add (std::unique_ptr<fourosc::Section> sec, int page)
    {
        sections_.push_back (std::move (sec));
        pageOf_.push_back (page);
        return *sections_.back();
    }

    fourosc::Section& effect (const juce::String& name, juce::CachedValue<bool>& on, std::vector<KnobSpec> knobs)
    {
        auto sec = std::make_unique<fourosc::Section> (name, juce::jmin (2, (int) knobs.size()));
        sec->setMinWidth (knobs.size() > 1 ? 200 : 130);
        for (auto& k : knobs)
            sec->add (std::make_unique<fourosc::Knob> (k.param, k.label, k.format));
        auto* value = &on;
        sec->addPower ([this, value] (bool v) { *value = v; });
        effects_.push_back ({ sec.get(), value });
        return add (std::move (sec), 3);
    }

    static int& lastPage() { static int p = 0; return p; }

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
        bool fits = false, graphs = true;
    };

    /** 이 칸들을 w×h 안에 놓을 방법. 화면 줄 수(1~3)마다, 칸 격자를 덜 쌓는 것(노브가 크다)부터 해 보고,
        조금 넘치면 노브를 살짝 줄여 맞춘다. 끝까지 안 들어가면 가장 좁은 것으로 두고 옆으로 민다. */
    Plan plan (const std::vector<fourosc::Section*>& secs, int w, int h, bool mayDropGraphs) const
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
            int cell = fourosc::Section::maxCell, natural = fourosc::Section::maxCell;
            for (int r = 0; r < rows; ++r)
            {
                int cols = 0, fixed = 2 * margin - gap, nat = 0, count = 0;
                for (size_t i = 0; i < secs.size(); ++i)
                    if (p.rowOf[i] == r)
                    {
                        cols += secs[i]->columnsFor (p.rowH);
                        fixed += 2 * fourosc::Section::pad + gap;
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
                s->setGraphAllowed (graphs);
            for (int i = 1; i <= maxRows; ++i)
            {
                const auto rows = anyGraph ? i : maxRows + 1 - i;
                for (int cap = 1; cap <= 4; ++cap)
                    if (attempt (rows, cap, true, p))
                        return (p.graphs = graphs, p);
                if (attempt (rows, 0, true, p))
                    return (p.graphs = graphs, p);
            }
        }
        for (auto* s : secs)
            s->setGraphAllowed (true);
        attempt (maxRows, 0, false, best);
        return best;
    }

    void layoutSections()
    {
        auto area = getLocalBounds();
        if (area.isEmpty())
            return;
        constexpr int gap = 8, margin = 8;

        std::vector<fourosc::Section*> all;
        for (auto& s : sections_)
            all.push_back (s.get());

        // 다 들어가면 한 화면에, 아니면 쪽(오실레이터 · 필터 … )으로 나눈다
        auto chosen = plan (all, area.getWidth(), area.getHeight(), false); // 다 한 화면에: 그림은 빼지 않는다
        std::vector<fourosc::Section*> shown = all;
        if (! chosen.fits)
        {
            pages_->setVisible (true);
            auto bar = area.removeFromTop (54).reduced (margin, 5); // 손가락 크기 쪽 단추 (44)
            pages_->setBounds (bar.withSizeKeepingCentre (juce::jmin (bar.getWidth(), 560), bar.getHeight()));
            shown.clear();
            for (size_t i = 0; i < sections_.size(); ++i)
                if (pageOf_[i] == pages_->selected())
                    shown.push_back (sections_[i].get());
            chosen = plan (shown, area.getWidth(), area.getHeight(), true);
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
            s->setCellLimit (chosen.cellLimit);
            s->setRowCap (chosen.rowCap);
        }

        // 줄마다 남는 폭은 칸에 나눠 준다 (너무 늘이지는 않고 가운데로)
        const auto vw = area.getWidth();
        const auto contentW = juce::jmax (vw, chosen.width);
        const auto scroll = chosen.width > vw ? viewport_.getScrollBarThickness() : 0;
        content_.setSize (contentW, juce::jmax (area.getHeight() - scroll, chosen.rows * chosen.rowH + (chosen.rows - 1) * gap + 2 * margin));
        for (int r = 0; r < chosen.rows; ++r)
        {
            std::vector<int> widths;
            std::vector<fourosc::Section*> row;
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

    void setOscWave (int osc, int wave)
    {
        auto* o = synth_->oscParams[osc];
        if (wave > 0)
            lastWave_[(size_t) osc] = wave;
        o->waveShapeValue = wave;
        // 켜는데 음량이 바닥이면 들리게 올린다
        if (wave > 0 && o->level->getCurrentValue() <= -99.0f)
            o->level->setParameter (-6.0f, juce::sendNotificationSync);
        syncFromSynth();
        repaintGraphs();
    }

    void applyLfoAmount (int lfo)
    {
        const auto targets = lfoTargets (lfo);
        const auto amount = (float) lfoAmounts_[(size_t) lfo]->slider().getValue();
        if (targets.isEmpty())
        {
            // 보낼 곳 없이 양을 돌리면 밝기로 보낸다 (가장 흔한 쓰임)
            if (std::abs (amount) > 0.01f)
                setLfoTarget (lfo, synth_->filterFreq.get(), amount);
            return;
        }
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + lfo);
        for (auto* p : targets)
            synth_->setModulationDepth (src, p, amount);
        amountDirty_ = true;
    }

    void showLfoTargets (int lfo)
    {
        juce::PopupMenu m;
        m.addSectionHeader (sourceName (lfo) + fourosc::u8 (" 보낼 곳 (여러 곳 고르기)"));
        const auto current = lfoTargets (lfo);
        m.addItem (fourosc::u8 ("없음 (모두 끊기)"), true, current.isEmpty(), [this, lfo] { setLfoTarget (lfo, nullptr, 0.0f); });
        for (auto& t : lfoTargetsList())
            m.addItem (t.name, true, current.contains (t.param), [this, lfo, p = t.param] { toggleLfoTarget (lfo, p); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (lfoTargets_[(size_t) lfo].get()).withStandardItemHeight (44));
    }

    void syncLfoTargets()
    {
        const auto targets = lfoTargetsList();
        for (int i = 0; i < (int) lfoTargets_.size(); ++i)
        {
            const auto all = lfoTargets (i);
            auto* p = all.isEmpty() ? nullptr : all.getFirst();
            juce::String name = fourosc::u8 ("없음");
            for (auto& t : targets)
                if (t.param == p)
                    name = t.name;
            if (all.size() > 1)
                name << fourosc::u8 (" 외 ") << (all.size() - 1);
            const auto text = fourosc::u8 ("보낼 곳: ") + name;
            if (lfoTargets_[(size_t) i]->getButtonText() != text)
                lfoTargets_[(size_t) i]->setButtonText (text);
            auto& amount = *lfoAmounts_[(size_t) i];
            amount.setDimmed (p == nullptr);
            if (p != nullptr && ! amount.slider().isMouseButtonDown())
            {
                const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + i);
                const auto d = synth_->getModulationDepth (src, p);
                if (std::abs (d - amount.slider().getValue()) > 1.0e-4)
                {
                    amount.slider().setValue (d, juce::dontSendNotification);
                    amount.repaint();
                }
            }
        }
    }

    /** 신스 쪽 값(되돌리기 · 프리셋으로 바뀐 것까지)을 화면에 맞춘다. */
    void syncFromSynth()
    {
        for (size_t i = 0; i < oscSections_.size(); ++i)
        {
            auto* o = synth_->oscParams[(int) i];
            const auto wave = o->waveShapeValue.get();
            pickers_[i]->setValue (wave);
            oscSections_[i]->setOn (wave > 0);
            oscSections_[i]->choice (0).setValue ((float) o->voicesValue.get());
        }
        for (size_t i = 0; i < lfoSections_.size(); ++i)
            pickers_[oscSections_.size() + i]->setValue (synth_->lfoParams[(int) i]->waveShapeValue.get());
        const auto type = juce::jlimit (0, 4, synth_->filterTypeValue.get());
        if (filterType_->selected() != type)
            filterType_->setSelected (type);
        const auto slope = synth_->filterSlopeValue.get() == 24 ? 1 : 0;
        if (filterSlope_->selected() != slope)
            filterSlope_->setSelected (slope);
        filterSection_->setOn (type != 0);
        const auto mode = juce::jlimit (0, 2, synth_->voiceModeValue.get());
        if (voiceMode_->selected() != mode)
            voiceMode_->setSelected (mode);
        for (auto& [sec, value] : effects_)
            sec->setOn (value->get());
        if (auto* delay = findSection (fourosc::u8 ("딜레이")))
            delay->choice (0).setValue (synth_->delayValue.get());
        syncLfoTargets();
    }

    void repaintGraphs()
    {
        for (auto& s : sections_)
            if (auto* gr = s->graph())
                gr->repaint();
    }

    void timerCallback() override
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
        // 매트릭스 양은 손을 뗀 뒤 상태에 적는다 (저장되게)
        if (amountDirty_ && ! anyLfoAmountDown())
        {
            amountDirty_ = false;
            static_cast<te::Plugin*> (synth_)->flushPluginStateToValueTree();
            session_.edit().markAsChanged();
        }
        // 되돌리기 · 프리셋은 4번에 1번 (값 몇 개라 가볍다)
        if (++tick_ % 4 == 0)
            syncFromSynth();
    }

    bool anyLfoAmountDown() const
    {
        for (auto* k : lfoAmounts_)
            if (k->slider().isMouseButtonDown())
                return true;
        return false;
    }

    static bool anyKnobDown (fourosc::Section& s)
    {
        for (int k = 0; k < s.numKnobs(); ++k)
            if (s.knob (k).slider().isMouseButtonDown())
                return true;
        return false;
    }

    void drawOscillator (juce::Graphics& g, juce::Rectangle<float> r, int i)
    {
        using namespace fourosc;
        auto* op = synth_->oscParams[i];
        const auto wave = op->waveShapeValue.get();
        if (wave <= 0)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::small (11.0f));
            g.drawText (u8 ("꺼짐"), r, juce::Justification::centred);
            return;
        }
        const Shape shapes[] = { Shape::sine, Shape::sine, Shape::square, Shape::saw, Shape::triangle, Shape::noise };
        // 높이 = 음량, 펄스 폭은 사각파에 그대로, 겹친 보이스는 디튠만큼 다른 주기로 흐리게
        const auto gain = juce::Decibels::decibelsToGain (op->level->getCurrentValue(), -100.0f);
        const auto h = r.getHeight() * juce::jlimit (0.06f, 1.0f, gain);
        const auto voices = juce::jlimit (1, 8, op->voicesValue.get());
        const auto detune = op->detune->getCurrentValue();
        for (int v = voices - 1; v >= 0; --v)
        {
            const auto off = voices > 1 ? ((float) v / (float) (voices - 1) - 0.5f) * detune * 0.6f : 0.0f;
            auto path = shapePath (shapes[juce::jlimit (0, 5, wave)], r.withSizeKeepingCentre (r.getWidth() * (1.0f + off), h), 2, op->pulseWidth->getCurrentValue());
            g.setColour (v == 0 ? theme::primary : theme::primary.withAlpha (0.3f));
            g.strokePath (path, juce::PathStrokeType (v == 0 ? 2.0f : 1.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
        const auto tune = juce::roundToInt (op->tune->getCurrentValue());
        if (tune != 0)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::small (10.0f));
            g.drawText ((tune > 0 ? "+" : "") + juce::String (tune), r, juce::Justification::topRight);
        }
    }

    /** 필터 곡선: 엔진과 같은 계수 (IIR, 같은 Q 식) 로 크기 응답을 그린다. */
    void drawFilter (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto type = synth_->filterTypeValue.get();
        const auto sr = 48000.0;
        const auto cutoff = juce::jlimit (8.0f, 20000.0f, fourosc::noteToHz (synth_->filterFreq->getCurrentValue()));
        const auto q = 0.70710678118655f / (1.0f - (synth_->filterResonance->getCurrentValue() / 100.0f) * 0.99f);
        const auto make = [&] (float qq)
        {
            switch (type)
            {
                case 1: return juce::IIRCoefficients::makeLowPass (sr, cutoff, qq);
                case 2: return juce::IIRCoefficients::makeHighPass (sr, cutoff, qq);
                case 3: return juce::IIRCoefficients::makeBandPass (sr, cutoff, qq);
                case 4: return juce::IIRCoefficients::makeNotchFilter (sr, cutoff, qq);
                default: return juce::IIRCoefficients();
            }
        };
        const auto c1 = make (q), c2 = make (0.70710678118655f);
        const auto mag = [] (const juce::IIRCoefficients& c, double f, double fs)
        {
            const auto w = juce::MathConstants<double>::twoPi * f / fs;
            const std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
            const auto* k = c.coefficients;
            const auto num = (double) k[0] + (double) k[1] * z1 + (double) k[2] * z2;
            const auto den = 1.0 + (double) k[3] * z1 + (double) k[4] * z2;
            return std::abs (num / den);
        };
        const auto lo = std::log (20.0), hi = std::log (20000.0);
        const auto xOf = [&] (double f) { return r.getX() + r.getWidth() * (float) ((std::log (f) - lo) / (hi - lo)); };
        constexpr double topDb = 18.0, bottomDb = -36.0;
        const auto yOf = [&] (double db) { return r.getY() + r.getHeight() * (float) ((topDb - juce::jlimit (bottomDb, topDb, db)) / (topDb - bottomDb)); };

        g.setColour (theme::lineMid);
        g.drawHorizontalLine ((int) yOf (0.0), r.getX(), r.getRight());
        for (auto f : { 100.0, 1000.0, 10000.0 })
            g.drawVerticalLine ((int) xOf (f), r.getY(), r.getBottom());

        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const auto f = std::exp (lo + (hi - lo) * i / 120.0);
            double db = 0.0;
            if (type != 0)
            {
                auto m = mag (c1, f, sr);
                if (synth_->filterSlopeValue.get() == 24)
                    m *= mag (c2, f, sr);
                db = juce::Decibels::gainToDecibels (m, -100.0);
            }
            const auto px = xOf (f), py = yOf (db);
            if (i == 0)
                p.startNewSubPath (px, py);
            else
                p.lineTo (px, py);
        }
        auto fill = p;
        fill.lineTo (r.getRight(), r.getBottom());
        fill.lineTo (r.getX(), r.getBottom());
        fill.closeSubPath();
        g.setColour (theme::primary.withAlpha (type != 0 ? 0.16f : 0.06f));
        g.fillPath (fill);
        g.setColour (type != 0 ? theme::primary : theme::textDim);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFont (theme::small (10.0f));
        if (type != 0)
        {
            g.setColour (theme::text);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ xOf (cutoff), yOf (juce::Decibels::gainToDecibels (mag (c1, cutoff, sr), -100.0)) }));
            g.setColour (theme::textDim);
            g.drawText (fourosc::hertz (cutoff), r, juce::Justification::topRight);
        }
        else
        {
            g.setColour (theme::textDim);
            g.drawFittedText (fourosc::u8 ("필터 꺼짐 · LP 를 고르면 밝기가 들려요"), r.toNearestInt(), juce::Justification::centredTop, 2, 0.7f);
        }
    }

    /** onResize 를 받는 빈 판 (조작 줄 묶음). */
    struct Row : public juce::Component
    {
        std::function<void()> onResize;
        void resized() override { if (onResize) onResize(); }
    };

    Session& session_;
    te::FourOscPlugin* synth_;
    juce::Viewport viewport_;
    juce::Component content_;
    std::unique_ptr<ui::Segmented> pages_;
    std::vector<std::unique_ptr<fourosc::Section>> sections_;
    std::vector<int> pageOf_;
    std::vector<fourosc::Section*> oscSections_, lfoSections_;
    std::vector<std::pair<fourosc::Section*, juce::CachedValue<bool>*>> effects_;
    fourosc::Section* filterSection_ = nullptr;
    std::vector<std::unique_ptr<fourosc::ShapePicker>> pickers_;
    std::vector<std::unique_ptr<juce::TextButton>> lfoTargets_;
    std::vector<fourosc::Knob*> lfoAmounts_;
    std::vector<int> lastWave_;
    std::unique_ptr<ui::Segmented> filterType_, filterSlope_, voiceMode_;
    Row filterRow_;
    int rows_ = 1, tick_ = 0;
    bool amountDirty_ = false;
};

} // namespace pd
