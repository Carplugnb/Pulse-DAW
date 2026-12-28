#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** 버스 센드: 고른 트랙의 소리를 어느 버스로 얼마나 보낼지.
    리버브·딜레이는 늘 있고(처음 보낼 때 생긴다), 자유 버스는 "+ 새 버스" 로 만든다. 줄마다 그 버스의 이펙트를 열 수 있다. */
class BusSendsPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    BusSendsPage (Session& s, te::AudioTrack& track) : session_ (s), trackId_ (track.itemID)
    {
        ui::style (add_, ui::Variant::primary);
        add_.onClick = [this]
        {
            if (session_.createBus())
            {
                haptics::click();
                rebuild();
            }
        };
        addAndMakeVisible (add_);
        rebuild();
        startTimerHz (4);
    }

    /** 버스의 이펙트를 열 때 (그 버스 트랙을 고르고 플러그인 화면을 연다). */
    std::function<void (Session::Bus)> onOpenBus;

    int preferredHeight (int) override { return 90 + (int) rows_.size() * rowHeight; }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 10);
        add_.setBounds (r.removeFromBottom (44).removeFromLeft (juce::jmin (200, r.getWidth())));
        r.removeFromBottom (10);
        for (auto& row : rows_)
        {
            auto line = r.removeFromTop (rowHeight);
            row.label = line.removeFromLeft (juce::jmin (130, line.getWidth() / 3));
            row.open->setBounds (line.removeFromRight (88).reduced (0, 8));
            line.removeFromRight (8);
            row.slider->setBounds (line.reduced (0, 10));
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setFont (theme::font (14.0f, true));
        for (auto& row : rows_)
        {
            g.setColour (row.colour);
            g.fillRoundedRectangle (row.label.removeFromLeft (4).toFloat().reduced (0.0f, 12.0f), 2.0f);
            g.setColour (theme::text);
            g.drawFittedText (row.name, row.label.withTrimmedLeft (10), juce::Justification::centredLeft, 1, 0.7f);
        }
        if (track() == nullptr)
        {
            g.setColour (theme::textDim);
            g.drawText (ui::u8 ("트랙이 없어졌어요"), getLocalBounds(), juce::Justification::centred);
        }
    }

    // 시험용
    int rowCount() const { return (int) rows_.size(); }
    juce::Slider& sendSlider (int row) { return *rows_[(size_t) row].slider; }
    juce::TextButton& openButton (int row) { return *rows_[(size_t) row].open; }
    juce::TextButton& addButton() { return add_; }
    Session::Bus busOfRow (int row) const { return rows_[(size_t) row].bus; }

private:
    static constexpr int rowHeight = 52;

    struct Row
    {
        Session::Bus bus;
        juce::String name;
        juce::Colour colour;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::TextButton> open;
        juce::Rectangle<int> label;
        std::shared_ptr<bool> first = std::make_shared<bool> (true);
    };

    te::AudioTrack* track() const { return dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId_)); }

    std::vector<Session::Bus> shownBuses() const
    {
        auto list = session_.buses();
        for (auto b : { Session::Bus::reverb, Session::Bus::delay })
            if (std::find (list.begin(), list.end(), b) == list.end())
                list.push_back (b);
        std::sort (list.begin(), list.end(), [] (Session::Bus a, Session::Bus b) { return (int) a < (int) b; });
        return list;
    }

    void rebuild()
    {
        rows_.clear();
        shown_ = shownBuses();
        for (auto which : shown_)
        {
            Row row;
            row.bus = which;
            row.name = session_.busName (which);
            auto* busTrack = session_.bus (which);
            row.colour = busTrack != nullptr ? busTrack->getColour() : theme::lineMid;
            row.slider = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
            auto& sl = *row.slider;
            sl.setRange (0.0, 100.0, 1.0);
            sl.setTextValueSuffix (" %");
            sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 28);
            sl.setDoubleClickReturnValue (true, 0.0);
            sl.setWantsKeyboardFocus (false);
            if (auto* t = track())
                sl.setValue (std::round (session_.busSend (*t, which) * 100.0f), juce::dontSendNotification);
            sl.onDragStart = [first = row.first] { *first = true; };
            sl.onValueChange = [this, which, &sl, first = row.first]
            {
                if (auto* t = track())
                    session_.setBusSend (*t, which, (float) sl.getValue() / 100.0f, std::exchange (*first, false));
            };
            addAndMakeVisible (sl);
            row.open = std::make_unique<juce::TextButton> (ui::u8 ("이펙트"));
            ui::style (*row.open, ui::Variant::secondary);
            row.open->setTooltip (ui::u8 ("이 버스의 이펙트를 열어요 (넣고 바꾸기)"));
            row.open->onClick = [this, which]
            {
                session_.ensureBusForUi (which);
                if (onOpenBus)
                    onOpenBus (which);
            };
            addAndMakeVisible (*row.open);
            rows_.push_back (std::move (row));
        }
        add_.setEnabled ((int) session_.buses().size() < Session::maxBuses);
        resized();
        repaint();
        ui::sheetContentChanged (*this);
    }

    void timerCallback() override
    {
        if (shownBuses() != shown_)
        {
            rebuild();
            return;
        }
        if (auto* t = track())
            for (auto& row : rows_)
                if (! row.slider->isMouseButtonDown())
                    row.slider->setValue (std::round (session_.busSend (*t, row.bus) * 100.0f), juce::dontSendNotification);
    }

    Session& session_;
    const te::EditItemID trackId_;
    std::vector<Row> rows_;
    std::vector<Session::Bus> shown_;
    juce::TextButton add_ { ui::u8 ("+ 새 버스") };
};

} // namespace pd
