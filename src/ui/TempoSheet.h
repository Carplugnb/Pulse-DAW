#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Theme.h"

namespace pd
{
/** 템포·조 (글로벌 트랙): 곡 처음 템포, 곡 중간의 템포 변화 목록, 프로젝트 조.
    손가락으로 고치기 쉽게 줄마다 "몇 마디부터 · 몇 BPM" 스테퍼로 둔다. 마디 선에만 놓인다. */
class TempoPage : public juce::Component, public ui::SheetContent
{
public:
    explicit TempoPage (Session& s) : session_ (s)
    {
        view_.setViewedComponent (&content_, false);
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);

        ui::style (add_, ui::Variant::primary);
        add_.onClick = [this]
        {
            // 재생 위치의 마디에. 이미 그 마디에 있으면 그다음 빈 마디에 넣는다
            auto beat = session_.floorToBar (session_.positionBeats() + session_.beatsPerBar() * 0.5);
            const auto taken = [this] (double b)
            {
                for (const auto& p : session_.tempoPoints())
                    if (std::abs (p.beat - b) < 1.0e-6)
                        return true;
                return false;
            };
            while (taken (beat))
                beat += session_.beatsPerBar();
            session_.addTempoPoint (beat, session_.bpmAt (beat));
            rebuild();
        };
        content_.addAndMakeVisible (add_);

        content_.addAndMakeVisible (keyRoot_);
        keyRoot_.onChange = [this] (int v) { session_.setKey (v, session_.keyIsMinor()); refreshKey(); };
        ui::style (keyMode_, ui::Variant::secondary);
        keyMode_.onClick = [this] { session_.setKey (session_.keyRoot(), ! session_.keyIsMinor()); refreshKey(); };
        content_.addAndMakeVisible (keyMode_);
        rebuild();
    }

    int preferredHeight (int) override { return contentHeight() ; }

    void resized() override
    {
        view_.setBounds (getLocalBounds());
        layout();
    }

    /** 검사용. */
    int rowCountForTest() const { return (int) rows_.size(); }
    juce::TextButton& addButton() { return add_; }
    ui::Stepper& bpmStepperForTest (int row) { return *rows_[(size_t) row]->bpm; }
    juce::TextButton& removeButtonForTest (int row) { return rows_[(size_t) row]->remove; }

private:
    struct Row
    {
        Row() : bar (1, 9999, [] (int v) { return juce::String (v) + juce::String::fromUTF8 (" 마디부터"); }) {}
        ui::Stepper bar;
        std::unique_ptr<ui::Stepper> bpm = std::make_unique<ui::Stepper> (20, 400, [] (int v) { return juce::String (v) + " BPM"; });
        juce::TextButton remove { juce::String::fromUTF8 ("지우기") };
        juce::Label first;
    };

    struct Content : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::primary);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (juce::String::fromUTF8 ("템포"), 16, 4, getWidth() - 32, 24, juce::Justification::bottomLeft);
            g.drawText (juce::String::fromUTF8 ("조"), 16, keyTitleY, getWidth() - 32, 24, juce::Justification::bottomLeft);
        }
        int keyTitleY = 0;
    };

    static constexpr int rowH = 52;

    int contentHeight() const { return 32 + (int) rows_.size() * rowH + rowH + 8 + 28 + rowH + 16; }

    void refreshKey()
    {
        keyRoot_.setValue (session_.keyRoot());
        keyMode_.setButtonText (juce::String::fromUTF8 (session_.keyIsMinor() ? "단조" : "장조"));
    }

    void rebuild()
    {
        rows_.clear();
        const auto points = session_.tempoPoints();
        for (int i = 0; i < (int) points.size(); ++i)
        {
            auto row = std::make_unique<Row>();
            auto* r = row.get();
            const auto bar = (int) std::round (points[(size_t) i].beat / session_.beatsPerBar()) + 1;
            r->bar.setValue (bar);
            r->bpm->setValue (juce::roundToInt (points[(size_t) i].bpm));
            r->bpm->onChange = [this, i] (int v)
            {
                const auto now = session_.tempoPoints();
                if (i < (int) now.size())
                    session_.setTempoPoint (i, now[(size_t) i].beat, v);
            };
            content_.addAndMakeVisible (*r->bpm);
            if (i == 0)
            {
                r->first.setText (juce::String::fromUTF8 ("곡 처음"), juce::dontSendNotification);
                r->first.setFont (theme::font (theme::type::body));
                r->first.setColour (juce::Label::textColourId, theme::text);
                content_.addAndMakeVisible (r->first);
            }
            else
            {
                r->bar.onChange = [this, i] (int v)
                {
                    const auto now = session_.tempoPoints();
                    if (i < (int) now.size())
                        session_.setTempoPoint (i, (v - 1) * session_.beatsPerBar(), now[(size_t) i].bpm);
                    // 앞뒤 변화에 막혀 못 간 경우 실제 자리로 되돌려 보여 준다
                    const auto after = session_.tempoPoints();
                    if (i < (int) after.size())
                        rows_[(size_t) i]->bar.setValue ((int) std::round (after[(size_t) i].beat / session_.beatsPerBar()) + 1);
                };
                content_.addAndMakeVisible (r->bar);
                ui::style (r->remove, ui::Variant::ghost);
                r->remove.onClick = [this, i]
                {
                    // 눌린 버튼이 이 줄과 함께 없어지므로 다음 틱에 다시 만든다
                    juce::Component::SafePointer<TempoPage> safe (this);
                    juce::MessageManager::callAsync ([safe, i]
                    {
                        if (safe == nullptr)
                            return;
                        safe->session_.removeTempoPoint (i);
                        safe->rebuild();
                    });
                };
                content_.addAndMakeVisible (r->remove);
            }
            rows_.push_back (std::move (row));
        }
        add_.setButtonText (juce::String::fromUTF8 ("+ 재생 위치에 템포 변화 추가"));
        refreshKey();
        layout();
        if (auto* p = getParentComponent())
            p->resized();
    }

    void layout()
    {
        const auto w = juce::jmax (200, view_.getWidth() - 6);
        content_.setBounds (0, 0, w, contentHeight());
        int y = 32;
        for (auto& r : rows_)
        {
            auto area = juce::Rectangle<int> (16, y, w - 32, rowH).reduced (0, 6);
            r->remove.setBounds (area.removeFromRight (72));
            area.removeFromRight (8);
            r->bpm->setBounds (area.removeFromRight (juce::jmin (190, area.getWidth() / 2)));
            area.removeFromRight (8);
            r->bar.setBounds (area);
            r->first.setBounds (area);
            y += rowH;
        }
        add_.setBounds (juce::Rectangle<int> (16, y, w - 32, rowH).reduced (0, 6));
        y += rowH + 8;
        content_.keyTitleY = y;
        y += 28;
        auto key = juce::Rectangle<int> (16, y, w - 32, rowH).reduced (0, 6);
        keyMode_.setBounds (key.removeFromRight (96));
        key.removeFromRight (8);
        keyRoot_.setBounds (key.removeFromLeft (juce::jmin (220, key.getWidth())));
        content_.repaint();
    }

    Session& session_;
    juce::Viewport view_;
    Content content_;
    std::vector<std::unique_ptr<Row>> rows_;
    juce::TextButton add_, keyMode_;
    ui::Stepper keyRoot_ { 0, 11, [] (int v)
    {
        static const char* const names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return juce::String (names[juce::jlimit (0, 11, v)]);
    } };
};
} // namespace pd
