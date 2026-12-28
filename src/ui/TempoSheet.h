#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "TempoPad.h"
#include "Theme.h"

namespace pd
{
/** 템포 · 박자 · 조 (글로벌 트랙): 곡 처음 템포와 곡 중간의 템포 변화, 곡 처음 박자표와 박자 변화, 프로젝트 조.
    손가락으로 고치기 쉽게 줄마다 "몇 마디부터 · 값" 스테퍼로 둔다. 모두 마디 선에만 놓인다. */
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
            // 재생 위치에 가까운 마디 선에. 이미 그 마디에 있으면 그다음 빈 마디에 넣는다
            const auto bars = session_.barMap();
            auto bar = bars.barAt (bars.roundToBar (session_.positionBeats()) + 1.0e-6);
            const auto taken = [&] (int b)
            {
                for (const auto& p : session_.tempoPoints())
                    if (std::abs (p.beat - bars.barStart (b)) < 1.0e-6)
                        return true;
                return false;
            };
            while (taken (bar))
                ++bar;
            const auto beat = bars.barStart (bar);
            session_.addTempoPoint (beat, session_.bpmAt (beat));
            rebuild();
        };
        content_.addAndMakeVisible (add_);

        ui::style (addSig_, ui::Variant::primary);
        addSig_.onClick = [this]
        {
            // 재생 위치의 마디부터. 이미 그 마디에 박자 변화가 있으면 그다음 빈 마디에 넣는다
            const auto bars = session_.barMap();
            auto bar = juce::jmax (1, bars.barAt (juce::jmax (0.0, session_.positionBeats())));
            const auto taken = [this] (int b)
            {
                for (const auto& sig : session_.timeSignatures())
                    if (sig.bar == b)
                        return true;
                return false;
            };
            while (taken (bar))
                ++bar;
            // 새 변화는 지금 그 자리의 박자와 다른 것으로 시작한다 (4/4 → 3/4, 그 밖에는 4/4): 넣자마자 눈에 보이게
            const auto& here = bars.segmentForBar (bar);
            const auto fourFour = here.numerator == 4 && here.denominator == 4;
            session_.addTimeSignature (bars.barStart (bar), fourFour ? 3 : 4, 4);
            rebuild();
        };
        content_.addAndMakeVisible (addSig_);

        content_.addAndMakeVisible (keyRoot_);
        keyRoot_.onChange = [this] (int v) { session_.setKey (v, session_.keyIsMinor()); refreshKey(); };
        ui::style (keyMode_, ui::Variant::secondary);
        keyMode_.onClick = [this] { session_.setKey (session_.keyRoot(), ! session_.keyIsMinor()); refreshKey(); };
        content_.addAndMakeVisible (keyMode_);
        rebuild();
    }

    int preferredHeight (int width) override { return contentHeight (contentWidth (width)); }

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
    juce::TextButton& rampButtonForTest (int row) { return rows_[(size_t) row]->ramp; }
    int sigRowCountForTest() const { return (int) sigRows_.size(); }
    juce::TextButton& addSigButton() { return addSig_; }
    ui::Stepper& numeratorStepperForTest (int row) { return sigRows_[(size_t) row]->numerator; }
    juce::TextButton& denominatorButtonForTest (int row) { return sigRows_[(size_t) row]->denominator; }
    ui::Stepper& sigBarStepperForTest (int row) { return sigRows_[(size_t) row]->bar; }
    juce::TextButton& sigRemoveButtonForTest (int row) { return sigRows_[(size_t) row]->remove; }

private:
    struct Row
    {
        Row() : bar (1, 9999, [] (int v) { return juce::String (v) + juce::String::fromUTF8 (" 마디부터"); }) {}
        ui::Stepper bar;
        double exact = 0.0; // 91.5 처럼 딱 떨어지지 않는 빠르기는 고치기 전까지 그대로 보여 준다
        std::unique_ptr<ui::Stepper> bpm = std::make_unique<ui::Stepper> (20, 400, [this] (int v)
        {
            return tempoNumber (juce::roundToInt (exact) == v ? exact : (double) v) + " BPM";
        });
        juce::TextButton remove { juce::String::fromUTF8 ("지우기") };
        juce::TextButton ramp { juce::String::fromUTF8 ("서서히") };
        juce::Label first;
    };

    struct SigRow
    {
        SigRow() : bar (2, 9999, [] (int v) { return juce::String (v) + juce::String::fromUTF8 (" 마디부터"); }),
                   numerator (1, 32, [] (int v) { return juce::String (v); }) {}
        ui::Stepper bar, numerator;
        juce::TextButton denominator, remove { juce::String::fromUTF8 ("지우기") };
        juce::Label first;
    };

    struct Content : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::primary);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (juce::String::fromUTF8 ("템포"), 16, 4, getWidth() - 32, 24, juce::Justification::bottomLeft);
            g.drawText (juce::String::fromUTF8 ("박자"), 16, sigTitleY, getWidth() - 32, 24, juce::Justification::bottomLeft);
            g.drawText (juce::String::fromUTF8 ("조"), 16, keyTitleY, getWidth() - 32, 24, juce::Justification::bottomLeft);
        }
        int sigTitleY = 0, keyTitleY = 0;
    };

    static constexpr int rowH = 52, lineH = rowH - 4;

    static int contentWidth (int viewWidth) { return juce::jmax (200, viewWidth - 6); }
    /** 곡 중간의 변화는 '몇 마디부터 · 값 · 단추들' 이라 세워 든 휴대폰에서는 두 줄로 나눈다 (곡 처음은 늘 한 줄) */
    static bool twoLines (int row, int width) { return row > 0 && width < 540; }
    static int rowHeight (int row, int width) { return twoLines (row, width) ? rowH + lineH : rowH; }

    int contentHeight (int width) const
    {
        int h = 32 + rowH + 8 + 28 + rowH + 8 + 28 + rowH + 16; // 제목 셋 · 더하기 단추 둘 · 조
        for (int i = 0; i < (int) rows_.size(); ++i)
            h += rowHeight (i, width);
        for (int i = 0; i < (int) sigRows_.size(); ++i)
            h += rowHeight (i, width);
        return h;
    }

    void refreshKey()
    {
        keyRoot_.setValue (session_.keyRoot());
        keyMode_.setButtonText (juce::String::fromUTF8 (session_.keyIsMinor() ? "단조" : "장조"));
    }

    /** 눌린 버튼이 그 줄과 함께 없어질 때는 다음 틱에 다시 만든다. */
    void later (std::function<void (TempoPage&)> fn)
    {
        juce::Component::SafePointer<TempoPage> safe (this);
        juce::MessageManager::callAsync ([safe, fn = std::move (fn)]
        {
            if (safe != nullptr)
                fn (*safe);
        });
    }

    void rebuild()
    {
        const auto bars = session_.barMap();

        rows_.clear();
        const auto points = session_.tempoPoints();
        for (int i = 0; i < (int) points.size(); ++i)
        {
            auto row = std::make_unique<Row>();
            auto* r = row.get();
            r->bar.setValue (bars.barAt (points[(size_t) i].beat + 1.0e-6) + 1);
            r->exact = points[(size_t) i].bpm;
            r->bpm->setValue (juce::roundToInt (r->exact));
            r->bpm->onChange = [this, i] (int v)
            {
                const auto now = session_.tempoPoints();
                if (i < (int) now.size())
                    session_.setTempoPoint (i, now[(size_t) i].beat, v);
            };
            content_.addAndMakeVisible (*r->bpm);
            // 다음 템포 변화까지 서서히 (리타르단도 · 아첼레란도)
            if (i + 1 < (int) points.size())
            {
                ui::style (r->ramp, ui::Variant::secondary);
                r->ramp.setClickingTogglesState (true);
                r->ramp.setToggleState (std::abs (points[(size_t) i].curve) < 0.999f, juce::dontSendNotification);
                r->ramp.setTooltip (juce::String::fromUTF8 ("켜면 다음 템포 변화까지 서서히 바뀌어요"));
                r->ramp.onClick = [this, i, r] { session_.setTempoRamp (i, r->ramp.getToggleState()); };
                content_.addAndMakeVisible (r->ramp);
            }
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
                        session_.setTempoPoint (i, session_.barStartBeat (v - 1), now[(size_t) i].bpm);
                    // 앞뒤 변화에 막혀 못 간 경우 실제 자리로 되돌려 보여 준다
                    const auto after = session_.tempoPoints();
                    if (i < (int) after.size())
                        rows_[(size_t) i]->bar.setValue (session_.barIndexAt (after[(size_t) i].beat + 1.0e-6) + 1);
                };
                content_.addAndMakeVisible (r->bar);
                ui::style (r->remove, ui::Variant::ghost);
                r->remove.onClick = [this, i]
                {
                    later ([i] (TempoPage& page)
                    {
                        page.session_.removeTempoPoint (i);
                        page.rebuild();
                    });
                };
                content_.addAndMakeVisible (r->remove);
            }
            rows_.push_back (std::move (row));
        }
        add_.setButtonText (juce::String::fromUTF8 ("+ 재생 위치에 템포 변화 추가"));

        // 박자: 곡 처음의 박자표 + 박자 변화들
        sigRows_.clear();
        const auto sigs = session_.timeSignatures();
        for (int i = 0; i < (int) sigs.size(); ++i)
        {
            auto row = std::make_unique<SigRow>();
            auto* r = row.get();
            r->numerator.setValue (sigs[(size_t) i].numerator);
            r->numerator.onChange = [this, i] (int v)
            {
                const auto now = session_.timeSignatures();
                if (i < (int) now.size())
                    session_.setTimeSignatureAt (i, v, now[(size_t) i].denominator);
                refreshTempoBars();
            };
            content_.addAndMakeVisible (r->numerator);

            ui::style (r->denominator, ui::Variant::secondary);
            r->denominator.setButtonText ("/ " + juce::String (sigs[(size_t) i].denominator));
            r->denominator.setTooltip (juce::String::fromUTF8 ("박의 단위: 2분 · 4분 · 8분 · 16분음표"));
            r->denominator.onClick = [this, i]
            {
                const auto now = session_.timeSignatures();
                if (i >= (int) now.size())
                    return;
                const auto d = now[(size_t) i].denominator;
                const auto next = d == 2 ? 4 : d == 4 ? 8 : d == 8 ? 16 : 2;
                session_.setTimeSignatureAt (i, now[(size_t) i].numerator, next);
                sigRows_[(size_t) i]->denominator.setButtonText ("/ " + juce::String (next));
                refreshTempoBars();
            };
            content_.addAndMakeVisible (r->denominator);

            if (i == 0)
            {
                r->first.setText (juce::String::fromUTF8 ("곡 처음"), juce::dontSendNotification);
                r->first.setFont (theme::font (theme::type::body));
                r->first.setColour (juce::Label::textColourId, theme::text);
                content_.addAndMakeVisible (r->first);
            }
            else
            {
                r->bar.setValue (sigs[(size_t) i].bar + 1);
                r->bar.onChange = [this, i] (int v)
                {
                    const auto moved = session_.moveTimeSignature (i, v - 1);
                    // 다른 변화를 넘어가 순서가 바뀌면 줄을 다시 만든다. 그 마디에 이미 다른 변화가 있어 못 갔으면 실제 자리를 보여 준다
                    if (moved != i)
                        return later ([] (TempoPage& page) { page.rebuild(); });
                    const auto after = session_.timeSignatures();
                    if (i < (int) after.size())
                        sigRows_[(size_t) i]->bar.setValue (after[(size_t) i].bar + 1);
                    refreshTempoBars();
                };
                content_.addAndMakeVisible (r->bar);
                ui::style (r->remove, ui::Variant::ghost);
                r->remove.onClick = [this, i]
                {
                    later ([i] (TempoPage& page)
                    {
                        page.session_.removeTimeSignature (i);
                        page.rebuild();
                    });
                };
                content_.addAndMakeVisible (r->remove);
            }
            sigRows_.push_back (std::move (row));
        }
        addSig_.setButtonText (juce::String::fromUTF8 ("+ 재생 위치의 마디부터 박자 변화 추가"));

        refreshKey();
        layout();
        ui::sheetContentChanged (*this);
    }

    /** 박자가 바뀌면 마디 번호가 달라진다: 템포 줄의 "몇 마디부터"를 다시 읽는다 (템포 변화의 박 자리는 그대로다). */
    void refreshTempoBars()
    {
        const auto points = session_.tempoPoints();
        for (size_t i = 0; i < rows_.size() && i < points.size(); ++i)
            rows_[i]->bar.setValue (session_.barIndexAt (points[i].beat + 1.0e-6) + 1);
    }

    void layout()
    {
        const auto w = contentWidth (view_.getWidth());
        content_.setBounds (0, 0, w, contentHeight (w));
        int y = 32;
        const auto line = [&] (int top) { return juce::Rectangle<int> (16, top, w - 32, rowH).reduced (0, 6); };
        for (int i = 0; i < (int) rows_.size(); ++i)
        {
            auto& r = *rows_[(size_t) i];
            auto area = line (y);
            const auto two = twoLines (i, w);
            if (i > 0 || w >= 540) // 줄이 넉넉하면 곡 처음도 다른 줄과 칸을 맞춘다
            {
                r.remove.setBounds (area.removeFromRight (72));
                area.removeFromRight (8);
            }
            if (two)
            {
                r.bar.setBounds (area);
                area = line (y + lineH);
            }
            if (r.ramp.getParentComponent() != nullptr || w >= 540)
            {
                r.ramp.setBounds (area.removeFromRight (76));
                area.removeFromRight (8);
            }
            r.bpm->setBounds (two ? area : area.removeFromRight (juce::jmin (170, area.getWidth() - 84)));
            if (! two)
            {
                area.removeFromRight (8);
                r.bar.setBounds (area);
                r.first.setBounds (area);
            }
            y += rowHeight (i, w);
        }
        add_.setBounds (juce::Rectangle<int> (16, y, w - 32, rowH).reduced (0, 6));
        y += rowH + 8;

        content_.sigTitleY = y;
        y += 28;
        for (int i = 0; i < (int) sigRows_.size(); ++i)
        {
            auto& r = *sigRows_[(size_t) i];
            auto area = line (y);
            const auto two = twoLines (i, w);
            if (i > 0 || w >= 540)
            {
                r.remove.setBounds (area.removeFromRight (72));
                area.removeFromRight (8);
            }
            if (two)
            {
                r.bar.setBounds (area);
                area = line (y + lineH);
            }
            r.denominator.setBounds (area.removeFromRight (64));
            area.removeFromRight (6);
            r.numerator.setBounds (two ? area : area.removeFromRight (juce::jmin (130, area.getWidth() - 84)));
            if (! two)
            {
                area.removeFromRight (8);
                r.bar.setBounds (area);
                r.first.setBounds (area);
            }
            y += rowHeight (i, w);
        }
        addSig_.setBounds (juce::Rectangle<int> (16, y, w - 32, rowH).reduced (0, 6));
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
    std::vector<std::unique_ptr<SigRow>> sigRows_;
    juce::TextButton add_, addSig_, keyMode_;
    ui::Stepper keyRoot_ { 0, 11, [] (int v)
    {
        static const char* const names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return juce::String (names[juce::jlimit (0, 11, v)]);
    } };
};
} // namespace pd
