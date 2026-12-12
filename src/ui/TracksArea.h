#pragma once
#include "../engine/PerfLog.h"

#include "ArrangeView.h"
#include "Widgets.h"
#include "Components.h"
#include "AppSettings.h"
#include "Haptics.h"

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

        for (auto* b : { &trim_, &split_, &auto_ })
            addAndMakeVisible (*b);
        auto_.onClick = [this]
        {
            if (auto_.getToggleState())
                arrange_.setMode (ArrangeView::Mode::automation);
            resized();
        };
        // 오토메이션일 때만 보이는 칩: 무엇을 그릴지 (음량 ↔ 팬)
        addChildComponent (autoParam_);
        autoParam_.setTooltip (juce::String::fromUTF8 ("오토메이션 대상: 누르면 음량 ↔ 팬"));
        autoParam_.onClick = [this]
        {
            const auto pan = arrange_.automationParam() == Session::AutoParam::volume;
            arrange_.setAutomationParam (pan ? Session::AutoParam::pan : Session::AutoParam::volume);
            autoParam_.setButtonText (juce::String::fromUTF8 (pan ? "팬" : "음량"));
        };
        trim_.setToggleState (true, juce::dontSendNotification);
        trim_.onClick = [this] { if (trim_.getToggleState()) arrange_.setMode (ArrangeView::Mode::trim); resized(); };
        split_.onClick = [this] { if (split_.getToggleState()) arrange_.setMode (ArrangeView::Mode::split); resized(); };

        for (auto* b : { &select_, &copy_ })
        {
            addAndMakeVisible (*b);
            b->editCounter = [this] { return arrange_.editCount(); };
        }
        select_.onStateChange = [this] (bool on) { arrange_.setSelectModifier (on); };
        copy_.onStateChange = [this] (bool on) { arrange_.setCopyModifier (on); };

        addAndMakeVisible (snap_);

        // 도구 줄 접기: 오른쪽 끝 ⌃ → 얇은 띠만 남고, 띠를 누르면 다시 편다
        addAndMakeVisible (fold_);
        fold_.setTooltip (juce::String::fromUTF8 ("도구 줄 접기"));
        fold_.onClick = [this] { setToolsFolded (true); };
        addChildComponent (strip_);
        strip_.onOpen = [this] { setToolsFolded (false); };
        toolsFolded_ = settings::folded ("tracksTools");
        snap_.onChange = [this] (double beats) { arrange_.setSnap (beats); };
    }

    ArrangeView& arrange() { return arrange_; }
    ModeButton& trimButton() { return trim_; }
    ModeButton& splitButton() { return split_; }
    ModeButton& automationButton() { return auto_; }
    juce::TextButton& automationParamButton() { return autoParam_; }
    ModifierButton& selectButton() { return select_; }
    ModifierButton& copyButton() { return copy_; }

    /** 도구 줄을 접는다 (띠만 남김). 기기에 기억한다. */
    void setToolsFolded (bool f)
    {
        haptics::tick();
        toolsFolded_ = f;
        settings::setFolded ("tracksTools", f);
        resized();
        repaint();
    }
    bool toolsFolded() const { return toolsFolded_; }
    ui::FoldStrip& foldStrip() { return strip_; }
    IconButton& foldButton() { return fold_; }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("tracks.paint");
        if (! toolsFolded_)
            paintMenuBar (g, getLocalBounds().removeFromTop (barHeightFor (getHeight())), theme::surface);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const auto toolButtons = { (juce::Component*) &add_, (juce::Component*) &trim_, (juce::Component*) &split_, (juce::Component*) &auto_,
                                   (juce::Component*) &select_, (juce::Component*) &copy_, (juce::Component*) &snap_, (juce::Component*) &fold_ };
        strip_.setVisible (toolsFolded_);
        if (toolsFolded_)
        {
            for (auto* c : toolButtons)
                c->setVisible (false);
            autoParam_.setVisible (false);
            strip_.setBounds (r.removeFromTop (ui::FoldStrip::thickness));
            arrange_.setBounds (r);
            return;
        }
        for (auto* c : toolButtons)
            c->setVisible (true);
        auto bar = r.removeFromTop (barHeightFor (getHeight())).reduced (8, getHeight() < 260 ? 3 : theme::density::pick (6, 5)).withTrimmedBottom (1);
        arrange_.setBounds (r);
        fold_.setBounds (bar.removeFromRight (bar.getHeight()));
        bar.removeFromRight (4);

        // 도구는 기호로 (꾹 누르면 이름·설명)
        const auto place = [&] (juce::Component& c, int w, int gap = 4) { c.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (gap); };
        const auto toolW = juce::jmax (theme::size::control + 8, bar.getHeight() + 10);
        place (add_, bar.getHeight() + 6, 12);
        place (trim_, toolW);
        place (split_, toolW);
        place (auto_, toolW, 12);
        place (select_, toolW);
        place (copy_, toolW, 12);
        const auto inAuto = arrange_.mode() == ArrangeView::Mode::automation;
        autoParam_.setVisible (inAuto && bar.getWidth() >= 150);
        if (autoParam_.isVisible())
            place (autoParam_, 64, 12);
        snap_.setVisible (bar.getWidth() >= 76);
        if (snap_.isVisible())
            snap_.setBounds (bar.removeFromRight (juce::jmin (96, bar.getWidth())));
    }

    /** 폰 가로처럼 낮으면 메뉴 막대를 얇게. */
    static int barHeightFor (int areaHeight) { return areaHeight < 260 ? 40 : theme::density::pick (50, 45); }

private:
    ArrangeView arrange_;
    IconButton fold_ { "Fold tools", icons::Kind::chevronUp };
    ui::FoldStrip strip_ { juce::String::fromUTF8 ("트랙 도구"), icons::Kind::chevronDown };
    bool toolsFolded_ = false;
    IconButton add_ { "Add track", icons::Kind::plus };
    ModeButton trim_ { "Trim", juce::String::fromUTF8 ("Trim: 클립 선택·이동·길이 조절"), 3001, icons::Kind::trimTool },
               split_ { "Split", juce::String::fromUTF8 ("Split: 클립을 누른 자리에서 자르기"), 3001, icons::Kind::splitTool },
               auto_ { "Auto", juce::String::fromUTF8 ("오토메이션: 빈 곳을 톡 = 점 찍기 · 점을 끌어 옮기기 · 길게 누르거나 두 번 톡 = 지우기"), 3001, icons::Kind::automationTool };
    juce::TextButton autoParam_ { juce::String::fromUTF8 ("음량") };
    ModifierButton select_ { "Select", juce::String::fromUTF8 ("Select: 누르고 있는 동안 클립 여러 개 고르기 (Shift)"), icons::Kind::selectMod },
                   copy_ { "Copy", juce::String::fromUTF8 ("Copy: 끌면 복사 (Alt)"), icons::Kind::copyMod };
    SnapButton snap_ { { { "Auto", 0.0 }, { "Bar", 4.0 }, { "Beat", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 } }, 0 };
};

} // namespace pd
