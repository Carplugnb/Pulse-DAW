#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Theme.h"

namespace pd
{

/** 트랙 설정 (MIDI 트랙): 리전 노트는 그대로 두고 이 트랙에서 들릴 때만 바뀌는 값.
    조옮김 · 세기 더하기 · 건반 범위 (가장 낮은 음 ~ 가장 높은 음, 밖의 음은 안 들린다).
    슬라이더를 두 번 톡 = 기본값. 잇달아 바꾼 것은 되돌리기 한 번. */
class TrackParamsPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    TrackParamsPage (Session& s, te::AudioTrack& t) : session_ (s), trackId_ (t.itemID)
    {
        const auto p = session_.trackPlayParams (t);
        setUp (transpose_, ui::u8 ("조옮김"), -36, 36, p.transpose, 0, [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + ui::u8 (" 반음"); });
        setUp (velocity_, ui::u8 ("세기 더하기"), -99, 99, p.velocity, 0, [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v); });
        setUp (low_, ui::u8 ("가장 낮은 음"), 0, 127, p.keyLow, 0, noteName);
        setUp (high_, ui::u8 ("가장 높은 음"), 0, 127, p.keyHigh, 127, noteName);
        startTimerHz (4);
    }

    int preferredHeight (int) override { return 4 * rowH + 16; }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (18, 8);
        for (auto* row : rows_)
        {
            auto line = r.removeFromTop (rowH);
            row->label = line.removeFromTop (22);
            row->slider.setBounds (line.withSizeKeepingCentre (line.getWidth(), 44));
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
    }

    // 시험용
    juce::Slider& transposeSlider() { return transpose_.slider; }
    juce::Slider& lowSlider() { return low_.slider; }

private:
    static constexpr int rowH = 68;
    static juce::String noteName (double v) { return juce::MidiMessage::getMidiNoteName ((int) v, true, true, 3); }

    struct Row
    {
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::String name;
        std::function<juce::String (double)> format;
        juce::Rectangle<int> label;
    };

    void setUp (Row& row, const juce::String& name, double lo, double hi, double value, double resetTo, std::function<juce::String (double)> fmt)
    {
        row.name = name;
        row.format = std::move (fmt);
        row.slider.setRange (lo, hi, 1.0);
        row.slider.setValue (value, juce::dontSendNotification);
        row.slider.setDoubleClickReturnValue (true, resetTo);
        row.slider.setTitle (name);
        row.slider.onValueChange = [this, &row]
        {
            // 범위가 뒤집히지 않게: 낮은 음을 올리면 높은 음도 따라 올라간다
            if (&row == &low_ && high_.slider.getValue() < low_.slider.getValue())
                high_.slider.setValue (low_.slider.getValue(), juce::dontSendNotification);
            if (&row == &high_ && low_.slider.getValue() > high_.slider.getValue())
                low_.slider.setValue (high_.slider.getValue(), juce::dontSendNotification);
            apply();
            repaint();
        };
        addAndMakeVisible (row.slider);
        rows_.push_back (&row);
    }

    te::AudioTrack* track() const { return dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId_)); }

    void apply()
    {
        if (auto* t = track())
            session_.setTrackPlayParams (*t, { (int) transpose_.slider.getValue(), (int) velocity_.slider.getValue(),
                                               (int) low_.slider.getValue(), (int) high_.slider.getValue() });
    }

    void timerCallback() override
    {
        auto* t = track();
        if (t == nullptr)
            return;
        const auto p = session_.trackPlayParams (*t);
        const auto sync = [] (Row& row, double v)
        {
            if (! row.slider.isMouseButtonDown() && ! juce::approximatelyEqual (row.slider.getValue(), v))
                row.slider.setValue (v, juce::dontSendNotification);
        };
        sync (transpose_, p.transpose);
        sync (velocity_, p.velocity);
        sync (low_, p.keyLow);
        sync (high_, p.keyHigh);
        repaint();
    }

    Session& session_;
    te::EditItemID trackId_;
    Row transpose_, velocity_, low_, high_;
    std::vector<Row*> rows_;
};

} // namespace pd
