#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** 리전 설정: 원래 노트 · 파일은 그대로 두고 재생할 때만 바뀌는 값.
    MIDI = 세기 더하기 · 조옮김 · 딜레이 · 퀀타이즈(강도), 오디오 = 미세 조정 (센트).
    슬라이더를 두 번 톡 = 0 으로. 잇달아 바꾼 것은 되돌리기 한 번. */
class RegionParamsPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    RegionParamsPage (Session& s, te::Clip& clip) : session_ (s), clipId_ (clip.itemID), midi_ (dynamic_cast<te::MidiClip*> (&clip) != nullptr),
                                                   quantize_ (Session::regionQuantizeNames())
    {
        const auto p = session_.clipPlayParams (clip);
        if (midi_)
        {
            setUp (velocity_, ui::u8 ("세기 더하기"), -99, 99, 1, p.velocity, [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v); });
            setUp (transpose_, ui::u8 ("조옮김"), -24, 24, 1, p.transpose,
                   [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + ui::u8 (" 반음"); });
            setUp (delay_, ui::u8 ("딜레이 (- 당기기 · + 늦추기)"), -200, 200, 1, p.delayMs,
                   [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + " ms"; });
            quantize_.setSelected (p.quantize);
            quantize_.onChange = [this] (int) { haptics::tick(); apply(); };
            addAndMakeVisible (quantize_);
            setUp (strength_, ui::u8 ("퀀타이즈 강도"), 0, 100, 1, p.strength * 100.0, [] (double v) { return juce::String ((int) v) + "%"; }, 100.0);
        }
        else
            setUp (fine_, ui::u8 ("미세 조정"), -50, 50, 1, p.fineCents, [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + ui::u8 (" 센트"); });
        startTimerHz (4);
    }

    int preferredHeight (int) override { return midi_ ? 4 * rowH + 2 * 22 + 52 + 24 : rowH + 24; }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (18, 8);
        for (auto* row : rows_)
        {
            auto line = r.removeFromTop (rowH);
            row->label = line.removeFromTop (22);
            row->slider.setBounds (line.withSizeKeepingCentre (line.getWidth(), 44));
            if (row == &delay_)
            {
                // 딜레이 다음에 퀀타이즈 칸
                quantizeLabel_ = r.removeFromTop (22);
                quantize_.setBounds (r.removeFromTop (44));
                r.removeFromTop (8);
            }
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setFont (theme::font (theme::type::label, false));
        for (auto* row : rows_)
        {
            g.setColour (theme::textDim);
            g.drawText (row->name, row->label, juce::Justification::centredLeft, true);
            g.setColour (theme::text);
            g.drawText (row->format (row->slider.getValue()), row->label, juce::Justification::centredRight, true);
        }
        if (midi_)
        {
            g.setColour (theme::textDim);
            g.drawText (ui::u8 ("퀀타이즈 (노트는 그대로, 들릴 때만)"), quantizeLabel_, juce::Justification::centredLeft, true);
        }
    }

    // 시험용
    juce::Slider& velocitySlider() { return velocity_.slider; }
    juce::Slider& delaySlider() { return delay_.slider; }
    juce::Slider& fineSlider() { return fine_.slider; }
    ui::Segmented& quantizeControl() { return quantize_; }

private:
    static constexpr int rowH = 68;
    struct Row
    {
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::String name;
        std::function<juce::String (double)> format;
        juce::Rectangle<int> label;
    };

    void setUp (Row& row, const juce::String& name, double lo, double hi, double step, double value, std::function<juce::String (double)> fmt,
                double resetTo = 0.0)
    {
        row.name = name;
        row.format = std::move (fmt);
        row.slider.setRange (lo, hi, step);
        row.slider.setValue (value, juce::dontSendNotification);
        row.slider.setDoubleClickReturnValue (true, resetTo);
        row.slider.setTitle (name);
        row.slider.onValueChange = [this] { apply(); repaint(); };
        addAndMakeVisible (row.slider);
        rows_.push_back (&row);
    }

    te::Clip* clip() const { return te::findClipForID (session_.edit(), clipId_); }

    void apply()
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        auto p = session_.clipPlayParams (*c);
        if (midi_)
        {
            p.velocity = (int) velocity_.slider.getValue();
            p.transpose = (int) transpose_.slider.getValue();
            p.delayMs = delay_.slider.getValue();
            p.quantize = quantize_.selected();
            p.strength = (float) strength_.slider.getValue() / 100.0f;
        }
        else
            p.fineCents = (int) fine_.slider.getValue();
        session_.setClipPlayParams (*c, p);
    }

    void timerCallback() override
    {
        // 되돌리기 등으로 바뀌었으면 따라간다 (끄는 중이 아니면)
        auto* c = clip();
        if (c == nullptr)
            return;
        const auto p = session_.clipPlayParams (*c);
        const auto sync = [] (Row& row, double v)
        {
            if (! row.slider.isMouseButtonDown() && ! juce::approximatelyEqual (row.slider.getValue(), v))
                row.slider.setValue (v, juce::dontSendNotification);
        };
        if (midi_)
        {
            sync (velocity_, p.velocity);
            sync (transpose_, p.transpose);
            sync (delay_, p.delayMs);
            sync (strength_, p.strength * 100.0);
            quantize_.setSelected (p.quantize);
        }
        else
            sync (fine_, p.fineCents);
        repaint();
    }

    Session& session_;
    te::EditItemID clipId_;
    bool midi_;
    Row velocity_, transpose_, delay_, strength_, fine_;
    std::vector<Row*> rows_;
    ui::Segmented quantize_;
    juce::Rectangle<int> quantizeLabel_;
};

} // namespace pd
