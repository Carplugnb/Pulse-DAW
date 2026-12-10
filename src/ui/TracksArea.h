#pragma once

#include "ArrangeView.h"
#include "Widgets.h"

namespace pd
{

/** Tracks 영역: 위 메뉴 막대(트랙 추가 · Trim/Split · Select/Copy · Snap) + 어레인지 화면. */
class TracksArea : public juce::Component
{
public:
    explicit TracksArea (Session& s) : arrange_ (s)
    {
        addAndMakeVisible (arrange_);

        addAndMakeVisible (add_);
        add_.onClick = [this] { arrange_.showAddTrackMenu(); };
        add_.setTooltip (juce::String::fromUTF8 ("트랙 추가"));

        for (auto* b : { &trim_, &split_ })
            addAndMakeVisible (*b);
        trim_.setToggleState (true, juce::dontSendNotification);
        trim_.onClick = [this] { if (trim_.getToggleState()) arrange_.setMode (ArrangeView::Mode::trim); };
        split_.onClick = [this] { if (split_.getToggleState()) arrange_.setMode (ArrangeView::Mode::split); };

        for (auto* b : { &select_, &copy_ })
        {
            addAndMakeVisible (*b);
            b->editCounter = [this] { return arrange_.editCount(); };
        }
        select_.onStateChange = [this] (bool on) { arrange_.setSelectModifier (on); };
        copy_.onStateChange = [this] (bool on) { arrange_.setCopyModifier (on); };

        addAndMakeVisible (snap_);
        snap_.onChange = [this] (double beats) { arrange_.setSnap (beats); };
    }

    ArrangeView& arrange() { return arrange_; }
    ModeButton& trimButton() { return trim_; }
    ModeButton& splitButton() { return split_; }
    ModifierButton& selectButton() { return select_; }
    ModifierButton& copyButton() { return copy_; }

    void paint (juce::Graphics& g) override
    {
        paintMenuBar (g, getLocalBounds().removeFromTop (barHeightFor (getHeight())), theme::surface);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto bar = r.removeFromTop (barHeightFor (getHeight())).reduced (8, getHeight() < 260 ? 3 : 6).withTrimmedBottom (1);
        arrange_.setBounds (r);

        const auto narrow = getWidth() < 520;
        const auto place = [&] (juce::Component& c, int w, int gap = 4) { c.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (gap); };
        place (add_, bar.getHeight() + 6, 12);
        place (trim_, narrow ? 52 : 64);
        place (split_, narrow ? 52 : 64, 12);
        select_.setButtonText (narrow ? "Sel" : "Select");
        place (select_, narrow ? 46 : 64);
        place (copy_, narrow ? 50 : 58, 12);
        snap_.setVisible (bar.getWidth() >= 92);
        if (snap_.isVisible())
            snap_.setBounds (bar.removeFromRight (juce::jmin (110, bar.getWidth())));
    }

    /** 폰 가로처럼 낮으면 메뉴 막대를 얇게. */
    static int barHeightFor (int areaHeight) { return areaHeight < 260 ? 38 : 46; }

private:
    ArrangeView arrange_;
    IconButton add_ { "Add track", icons::Kind::plus };
    ModeButton trim_ { "Trim", juce::String::fromUTF8 ("Trim: 클립 선택·이동·길이 조절"), 3001 },
               split_ { "Split", juce::String::fromUTF8 ("Split: 클립을 누른 자리에서 자르기"), 3001 };
    ModifierButton select_ { "Select", juce::String::fromUTF8 ("Select: 누르고 있는 동안 클립 여러 개 고르기 (Shift)") },
                   copy_ { "Copy", juce::String::fromUTF8 ("Copy: 끌면 복사 (Alt)") };
    SnapButton snap_ { { { "Auto", 0.0 }, { "Bar", 4.0 }, { "Beat", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 } }, 0 };
};

} // namespace pd
