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
        autoParam_.onClick = [this] { showAutomationTargets(); };
        // 오토메이션 쓰기 모드 칩: 읽기 / 터치 / 래치 (재생 중 손잡이를 움직이면 기록할지)
        addChildComponent (autoWrite_);
        autoWrite_.setTooltip (juce::String::fromUTF8 ("오토메이션 쓰기: 재생 중 페이더·노브 움직임을 기록"));
        autoWrite_.onClick = [this] { showAutomationWriteMenu(); };
        refreshAutomationWriteChip();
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

    /** 칩의 글자를 지금 상태에 맞춘다 (고른 트랙의 대상, 없으면 음량/팬). */
    void refreshAutomationChip()
    {
        auto* t = arrange_.session().selectedTrack();
        auto label = juce::String::fromUTF8 (arrange_.automationParam() == Session::AutoParam::pan ? "팬" : "음량");
        if (t != nullptr)
            if (const auto name = arrange_.automationTargetName (*t); name.isNotEmpty())
                label = name;
        autoParam_.setButtonText (label);
    }

    /** 무엇을 그릴지: 음량·팬(모든 트랙), 그리고 고른 트랙의 악기·이펙트 파라미터. */
    void chooseAutomation (Session::AutoParam which)
    {
        if (auto* t = arrange_.session().selectedTrack())
            arrange_.setAutomationTarget (*t, nullptr);
        arrange_.setAutomationParam (which);
        refreshAutomationChip();
    }

    void showAutomationTargets()
    {
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("모든 트랙"));
        auto* t = arrange_.session().selectedTrack();
        auto* current = t != nullptr ? arrange_.autoParamFor (*t) : nullptr;
        const auto custom = t != nullptr && current != arrange_.session().volumeOrPanParam (*t, arrange_.automationParam());
        m.addItem (juce::String::fromUTF8 ("음량"), true, ! custom && arrange_.automationParam() == Session::AutoParam::volume,
                   [this] { chooseAutomation (Session::AutoParam::volume); });
        m.addItem (juce::String::fromUTF8 ("팬"), true, ! custom && arrange_.automationParam() == Session::AutoParam::pan,
                   [this] { chooseAutomation (Session::AutoParam::pan); });

        if (t != nullptr)
        {
            // 플러그인마다 하위 메뉴로 (파라미터가 많다)
            std::map<juce::String, juce::PopupMenu> byPlugin;
            juce::StringArray order;
            const auto id = t->itemID;
            for (auto& target : arrange_.session().automationTargets (*t))
            {
                if (target.plugin.isEmpty())
                    continue;
                order.addIfNotAlreadyThere (target.plugin);
                const auto marked = target.param->getCurve().getNumPoints() > 0 ? juce::String::fromUTF8 (" •") : juce::String();
                byPlugin[target.plugin].addItem (target.name + marked, true, target.param == current,
                                                 [this, id, param = te::AutomatableParameter::Ptr (target.param)]
                {
                    if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (arrange_.session().edit(), id)))
                        arrange_.setAutomationTarget (*track, param.get());
                    refreshAutomationChip();
                });
            }
            if (! order.isEmpty())
                m.addSectionHeader (t->getName() + juce::String::fromUTF8 (" 트랙만"));
            for (auto& name : order)
                m.addSubMenu (name, byPlugin[name]);
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (autoParam_).withStandardItemHeight (40));
    }
    juce::TextButton& automationParamButton() { return autoParam_; }
    juce::TextButton& automationWriteButton() { return autoWrite_; }

    /** 쓰기 모드 칩의 글자와 색을 지금 모드에 맞춘다 (쓰는 모드면 빨갛게: 움직이면 기록된다는 표시). */
    void refreshAutomationWriteChip()
    {
        using Mode = Session::AutoWriteMode;
        const auto mode = arrange_.session().automationWriteMode();
        autoWrite_.setButtonText (juce::String::fromUTF8 (mode == Mode::touch ? "터치" : mode == Mode::latch ? "래치" : "읽기"));
        const auto writing = mode != Mode::read;
        autoWrite_.setColour (juce::TextButton::buttonColourId, writing ? theme::red.withAlpha (0.85f) : theme::raised);
        autoWrite_.setColour (juce::TextButton::textColourOffId, writing ? juce::Colours::white : theme::text);
    }

    void setAutomationWriteMode (Session::AutoWriteMode mode)
    {
        arrange_.session().setAutomationWriteMode (mode);
        refreshAutomationWriteChip();
        resized();
    }

    void showAutomationWriteMenu()
    {
        using Mode = Session::AutoWriteMode;
        const auto mode = arrange_.session().automationWriteMode();
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("재생 중 손잡이를 움직이면"));
        m.addItem (juce::String::fromUTF8 ("읽기 - 기록하지 않아요"), true, mode == Mode::read, [this] { setAutomationWriteMode (Mode::read); });
        m.addItem (juce::String::fromUTF8 ("터치 - 잡고 있는 동안만 기록하고, 놓으면 원래대로"), true, mode == Mode::touch, [this] { setAutomationWriteMode (Mode::touch); });
        m.addItem (juce::String::fromUTF8 ("래치 - 놓아도 멈출 때까지 그 값으로 기록"), true, mode == Mode::latch, [this] { setAutomationWriteMode (Mode::latch); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (autoWrite_).withStandardItemHeight (44));
    }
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
        {
            paintMenuBar (g, getLocalBounds().removeFromTop (barHeightFor (getHeight())), theme::surface);
            toolPill_.draw (g);
        }
    }

    ToolPill& toolPill() { return toolPill_; }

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
            autoWrite_.setVisible (false);
            strip_.setBounds (r.removeFromTop (ui::FoldStrip::thickness));
            arrange_.setBounds (r);
            toolPill_.update (false);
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
        if (inAuto)
            refreshAutomationChip();
        autoParam_.setVisible (inAuto && bar.getWidth() >= 150);
        if (autoParam_.isVisible())
            place (autoParam_, juce::jlimit (64, 220, juce::GlyphArrangement::getStringWidthInt (theme::font (14.0f), autoParam_.getButtonText()) + 30), 6);
        // 쓰기 모드 칩: 오토메이션 도구일 때, 그리고 쓰는 모드가 켜져 있으면 다른 도구에서도 (켜 둔 걸 잊지 않게)
        const auto writeOn = arrange_.session().automationWriteMode() != Session::AutoWriteMode::read;
        autoWrite_.setVisible ((inAuto || writeOn) && bar.getWidth() >= 70);
        if (autoWrite_.isVisible())
            place (autoWrite_, 64, 12);
        snap_.setVisible (bar.getWidth() >= 76);
        if (snap_.isVisible())
            snap_.setBounds (bar.removeFromRight (juce::jmin (96, bar.getWidth())));
        toolPill_.update (false);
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
    juce::TextButton autoWrite_ { juce::String::fromUTF8 ("읽기") };
    ModifierButton select_ { "Select", juce::String::fromUTF8 ("Select: 누르고 있는 동안 클립 여러 개 고르기 (Shift)"), icons::Kind::selectMod },
                   copy_ { "Copy", juce::String::fromUTF8 ("Copy: 끌면 복사 (Alt)"), icons::Kind::copyMod };
    SnapButton snap_ { { { "Auto", 0.0 }, { "Bar", 4.0 }, { "Beat", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 } }, 0 };
    ToolPill toolPill_ { *this, { &trim_, &split_, &auto_ } }; // 고른 도구를 따라 미끄러지는 바탕
};

} // namespace pd
