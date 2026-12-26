#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** MIDI 컨트롤러 할당 (설정 → MIDI 컨트롤러): 이어진 것 목록과 지우기, "배우기 시작". */
class MidiAssignmentsPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    MidiAssignmentsPage (Session& s, std::function<void()> closeSheet) : session_ (s), close_ (std::move (closeSheet))
    {
        ui::style (learn_, ui::Variant::primary);
        learn_.onClick = [this]
        {
            session_.setMidiLearn (true);
            haptics::click();
            if (close_)
                close_();
        };
        addAndMakeVisible (learn_);
        ui::style (clear_, ui::Variant::destructive);
        clear_.onClick = [this] { session_.clearMidiMappings(); rebuild(); };
        addAndMakeVisible (clear_);
        rebuild();
        startTimerHz (4); // 배우는 동안 다른 곳에서 바뀐 것을 보여 준다
    }

    int preferredHeight (int) override { return 150 + juce::jmax (1, (int) rows_.size()) * rowHeight; }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 12);
        auto top = r.removeFromTop (48);
        learn_.setBounds (top.removeFromLeft (juce::jmin (220, top.getWidth() / 2)));
        top.removeFromLeft (8);
        clear_.setBounds (top.removeFromRight (juce::jmin (140, top.getWidth())));
        r.removeFromTop (60); // 설명 글
        for (auto& row : rows_)
        {
            auto line = r.removeFromTop (rowHeight);
            row.remove->setBounds (line.removeFromRight (rowHeight).reduced (6));
            row.bounds = line;
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (16, 12).withTrimmedTop (56);
        g.setColour (theme::textDim);
        g.setFont (theme::small (12.5f));
        g.drawFittedText (ui::u8 ("배우기: 화면의 페이더·노브를 움직인 다음 컨트롤러의 손잡이를 돌리면 둘이 이어져요. "
                                  "여러 개를 차례로 잇고 위쪽 띠의 \"끝\"을 눌러요. 할당은 이 프로젝트에 저장돼요."),
                          r.removeFromTop (52), juce::Justification::topLeft, 3);
        g.setFont (theme::font (14.0f));
        if (rows_.empty())
        {
            g.drawText (ui::u8 ("아직 이어진 컨트롤러가 없어요"), r.removeFromTop (rowHeight), juce::Justification::centredLeft, false);
            return;
        }
        for (auto& row : rows_)
        {
            g.setColour (theme::separator);
            g.fillRect (row.bounds.getX(), row.bounds.getBottom() - 1, getWidth() - 32, 1);
            g.setColour (theme::primary);
            g.setFont (theme::font (14.0f, true));
            auto line = row.bounds;
            g.drawText (row.control, line.removeFromLeft (130), juce::Justification::centredLeft, false);
            g.setColour (theme::text);
            g.setFont (theme::font (14.0f));
            g.drawText (row.target, line, juce::Justification::centredLeft, true);
        }
    }

    int rowsForTest() const { return (int) rows_.size(); }
    juce::TextButton& learnButton() { return learn_; }

private:
    static constexpr int rowHeight = 48;

    struct Row
    {
        juce::String control, target;
        std::unique_ptr<juce::TextButton> remove;
        juce::Rectangle<int> bounds;
    };

    void rebuild()
    {
        rows_.clear();
        const auto maps = session_.midiMappings();
        for (int i = 0; i < (int) maps.size(); ++i)
        {
            Row row;
            row.control = "CC " + juce::String (maps[(size_t) i].controller) + (maps[(size_t) i].channel != 1 ? "  ch " + juce::String (maps[(size_t) i].channel) : juce::String());
            row.target = maps[(size_t) i].name;
            row.remove = std::make_unique<juce::TextButton> (juce::String::fromUTF8 ("\xc3\x97")); // ×
            ui::style (*row.remove, ui::Variant::ghost);
            row.remove->setTooltip (ui::u8 ("이 할당 지우기"));
            row.remove->onClick = [this, i] { session_.removeMidiMapping (i); juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MidiAssignmentsPage> (this)] { if (safe != nullptr) safe->rebuild(); }); };
            addAndMakeVisible (*row.remove);
            rows_.push_back (std::move (row));
        }
        shown_ = maps.size();
        clear_.setEnabled (! maps.empty());
        resized();
        repaint();
        ui::sheetContentChanged (*this);
    }

    void timerCallback() override
    {
        if (session_.midiMappings().size() != shown_)
            rebuild();
    }

    Session& session_;
    std::function<void()> close_;
    juce::TextButton learn_ { ui::u8 ("배우기 시작") }, clear_ { ui::u8 ("모두 지우기") };
    std::vector<Row> rows_;
    size_t shown_ = 0;
};

/** 배우는 동안 화면 위쪽에 뜨는 띠: 할 일과 지금 고른 조절기, "끝". 화면의 다른 곳은 그대로 만질 수 있다. */
class MidiLearnBanner : public juce::Component, private juce::Timer
{
public:
    explicit MidiLearnBanner (Session& s) : session_ (s)
    {
        ui::style (done_, ui::Variant::primary);
        done_.onClick = [this]
        {
            session_.setMidiLearn (false);
            haptics::tick();
            refresh();
        };
        addAndMakeVisible (done_);
        setInterceptsMouseClicks (true, true);
        startTimerHz (8);
        refresh();
    }

    void resized() override
    {
        done_.setBounds (getLocalBounds().reduced (8).removeFromRight (86));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::primaryContainer);
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (theme::onPrimaryContainer);
        auto text = r.reduced (20.0f, 4.0f).withTrimmedRight (96.0f);
        g.setFont (theme::font (14.0f, true));
        g.drawText (ui::u8 ("MIDI 배우기"), text.removeFromTop (text.getHeight() * 0.5f), juce::Justification::bottomLeft, false);
        g.setFont (theme::small (12.5f));
        const auto target = session_.midiLearnTargetName();
        g.drawText (target.isEmpty() ? ui::u8 ("화면의 페이더·노브를 움직인 다음 컨트롤러를 돌리세요")
                                     : ui::u8 ("지금: ") + target + ui::u8 ("  →  컨트롤러를 돌리세요"),
                    text, juce::Justification::topLeft, true);
    }

    juce::TextButton& doneButton() { return done_; }

private:
    void refresh()
    {
        const auto active = session_.midiLearnActive();
        if (active != isVisible())
        {
            setVisible (active);
            if (active)
                toFront (false);
        }
        const auto target = session_.midiLearnTargetName();
        if (target != lastTarget_)
        {
            lastTarget_ = target;
            repaint();
        }
    }

    void timerCallback() override { refresh(); }

    Session& session_;
    juce::TextButton done_ { ui::u8 ("끝") };
    juce::String lastTarget_;
};

} // namespace pd
