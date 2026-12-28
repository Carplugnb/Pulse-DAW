#pragma once
#include "../engine/PerfLog.h"

#include "ArrangeView.h"
#include "LiveLoopsView.h"
#include "Motion.h"
#include "Widgets.h"
#include "MoreTools.h"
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
        add_.onClick = [this] { arrange_.openAddTrack(); };
        add_.setTooltip (juce::String::fromUTF8 ("트랙 추가"));

        // Loop Grid 격자 ↔ 트랙 화면
        addChildComponent (liveLoops_);
        addAndMakeVisible (gridToggle_);
        gridToggle_.setTooltip (juce::String::fromUTF8 ("Loop Grid: 장면마다 루프를 틀고 멈추는 격자 ↔ 트랙 화면"));
        gridToggle_.onClick = [this] { setLiveLoopsShown (gridToggle_.getToggleState()); };
        liveLoops_.selectedRegion = [this] { return arrange_.session().selectedAnyClip(); };
        for (auto* b : { &launchQ_, &stopAll_, &backToArrangement_ })
        {
            addChildComponent (*b);
            b->setWantsKeyboardFocus (false);
        }
        launchQ_.setTooltip (juce::String::fromUTF8 ("칸을 틀고 멈추는 박자 단위"));
        launchQ_.onClick = [this] { showLaunchQuantisationMenu(); };
        stopAll_.setTooltip (juce::String::fromUTF8 ("도는 칸을 모두 멈춰요 (다음 경계에서)"));
        stopAll_.onClick = [this] { haptics::tick(); arrange_.session().stopAllCells(); };
        backToArrangement_.setTooltip (juce::String::fromUTF8 ("칸을 멈추고 트랙들이 다시 편곡(트랙 화면)의 리전을 틀어요"));
        backToArrangement_.onClick = [this] { haptics::tick(); arrange_.session().returnToArrangement(); };
        refreshLaunchQ();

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
        // '다른 도구' 메뉴에서 켠 것은 줄에 나와 있어야 한다
        const auto showWhatIsOn = [this] (bool on) { if (on && more_.isVisible()) resized(); };
        select_.onStateChange = [this, showWhatIsOn] (bool on) { arrange_.setSelectModifier (on); showWhatIsOn (on); };
        copy_.onStateChange = [this, showWhatIsOn] (bool on) { arrange_.setCopyModifier (on); showWhatIsOn (on); };

        addAndMakeVisible (snap_);
        addChildComponent (more_);

        // 도구 줄 접기: 오른쪽 끝 ⌃ → 얇은 띠만 남고, 띠를 누르면 다시 편다
        addAndMakeVisible (fold_);
        fold_.setTooltip (juce::String::fromUTF8 ("도구 줄 접기"));
        fold_.onClick = [this] { setToolsFolded (true); };
        addChildComponent (strip_);
        strip_.onOpen = [this] { setToolsFolded (false); };
        toolsFolded_ = settings::folded ("tracksTools");
        liveLoopsShown_ = settings::flag ("liveLoops");
        gridToggle_.setToggleState (liveLoopsShown_, juce::dontSendNotification);
        gridToggle_.setIcon (liveLoopsShown_ ? icons::Kind::tracksView : icons::Kind::liveLoops);
        snap_.onChange = [this] (double beats) { arrange_.setSnap (beats); };
    }

    ArrangeView& arrange() { return arrange_; }
    LiveLoopsView& liveLoops() { return liveLoops_; }
    IconButton& liveLoopsButton() { return gridToggle_; }
    IconButton& addButton() { return add_; }
    bool liveLoopsShown() const { return liveLoopsShown_; }
    juce::TextButton& launchQuantisationButton() { return launchQ_; }
    juce::TextButton& stopAllCellsButton() { return stopAll_; }
    juce::TextButton& backToArrangementButton() { return backToArrangement_; }

    /** Loop Grid 격자를 보이거나 트랙 화면으로 (기기에 기억한다). */
    void setLiveLoopsShown (bool shown)
    {
        haptics::tick();
        liveLoopsShown_ = shown;
        gridToggle_.setToggleState (shown, juce::dontSendNotification);
        gridToggle_.setIcon (shown ? icons::Kind::tracksView : icons::Kind::liveLoops);
        settings::setFlag ("liveLoops", shown);
        resized();
        repaint();
        if (shown)
            ui::popIn (liveLoops_, 180);
    }

    void showLaunchQuantisationMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("칸을 틀고 멈추는 단위"));
        const std::pair<double, const char*> options[] = { { 0.0, "바로" }, { 0.25, "한 박" }, { 1.0, "1 마디" }, { 2.0, "2 마디" }, { 4.0, "4 마디" } };
        auto& session = arrange_.session();
        for (auto [bars, label] : options)
            m.addItem (juce::String::fromUTF8 (label), true, std::abs (session.launchQuantisationBars() - bars) < 1.0e-6, [this, bars = bars]
            {
                arrange_.session().setLaunchQuantisationBars (bars);
                refreshLaunchQ();
            });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (launchQ_).withStandardItemHeight (44));
    }

    void refreshLaunchQ()
    {
        const auto bars = arrange_.session().launchQuantisationBars();
        launchQ_.setButtonText (bars <= 0.0 ? juce::String::fromUTF8 ("바로")
                                : bars < 1.0 ? juce::String::fromUTF8 ("한 박")
                                             : juce::String (juce::roundToInt (bars)) + juce::String::fromUTF8 (" 마디"));
    }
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
        resized(); // 칩의 글자와 너비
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
                                                 [this, id, param = ParamRef (target.param)]
                {
                    if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (arrange_.session().edit(), id)))
                        arrange_.setAutomationTarget (*track, param.get());
                    resized();
                });
            }
            if (! order.isEmpty())
                m.addSectionHeader (t->getName() + juce::String::fromUTF8 (" 트랙만"));
            for (auto& name : order)
                m.addSubMenu (name, byPlugin[name]);
        }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (autoParam_.isVisible() ? (juce::Component&) autoParam_ : more_).withStandardItemHeight (40));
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
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (autoWrite_.isVisible() ? (juce::Component&) autoWrite_ : more_).withStandardItemHeight (44));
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
            if (! liveLoopsShown_)
                toolPill_.draw (g);
        }
    }

    ToolPill& toolPill() { return toolPill_; }

    void resized() override
    {
        auto r = getLocalBounds();
        const auto toolButtons = { (juce::Component*) &add_, (juce::Component*) &trim_, (juce::Component*) &split_, (juce::Component*) &auto_,
                                   (juce::Component*) &select_, (juce::Component*) &copy_, (juce::Component*) &snap_, (juce::Component*) &fold_,
                                   (juce::Component*) &gridToggle_ };
        const auto liveButtons = { (juce::Component*) &launchQ_, (juce::Component*) &stopAll_, (juce::Component*) &backToArrangement_ };
        arrange_.setVisible (! liveLoopsShown_);
        liveLoops_.setVisible (liveLoopsShown_);
        strip_.setVisible (toolsFolded_);
        if (toolsFolded_)
        {
            for (auto* c : toolButtons)
                c->setVisible (false);
            for (auto* c : liveButtons)
                c->setVisible (false);
            autoParam_.setVisible (false);
            autoWrite_.setVisible (false);
            more_.clear();
            strip_.setBounds (r.removeFromTop (ui::FoldStrip::thickness));
            arrange_.setBounds (r);
            liveLoops_.setBounds (r);
            toolPill_.update (false);
            return;
        }
        for (auto* c : toolButtons)
            c->setVisible (true);
        auto bar = r.removeFromTop (barHeightFor (getHeight())).reduced (8, getHeight() < 260 ? 1 : theme::density::pick (3, 2)).withTrimmedBottom (1);
        arrange_.setBounds (r);
        liveLoops_.setBounds (r);
        fold_.setBounds (bar.removeFromRight (bar.getHeight()));
        bar.removeFromRight (4);

        const auto toolW = juce::jmax (theme::size::control + 8, bar.getHeight() + 10), narrow = 42, plusW = bar.getHeight() + 6;
        if (liveLoopsShown_)
        {
            // Loop Grid 에서는 편곡 도구 대신: 틀고 멈추는 단위 · 모두 멈춤 · 편곡으로 돌아가기
            const auto place = [&] (juce::Component& c, int w, int gap) { c.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (gap); };
            place (add_, plusW, 4);
            place (gridToggle_, plusW, 12);
            for (auto* c : { (juce::Component*) &trim_, (juce::Component*) &split_, (juce::Component*) &auto_, (juce::Component*) &select_,
                             (juce::Component*) &copy_, (juce::Component*) &snap_, (juce::Component*) &autoParam_, (juce::Component*) &autoWrite_ })
                c->setVisible (false);
            more_.clear();
            for (auto* c : liveButtons)
                c->setVisible (true);
            place (launchQ_, 84, 8);
            place (stopAll_, juce::jmin (112, juce::jmax (60, bar.getWidth() / 3)), 8);
            backToArrangement_.setVisible (bar.getWidth() >= 90);
            if (backToArrangement_.isVisible())
                place (backToArrangement_, juce::jmin (150, bar.getWidth()), 8);
            toolPill_.update (false);
            return;
        }
        for (auto* c : liveButtons)
            c->setVisible (false);

        const auto inAuto = arrange_.mode() == ArrangeView::Mode::automation;
        // 쓰기 모드 칩: 오토메이션 도구일 때, 그리고 쓰는 모드가 켜져 있으면 다른 도구에서도 (켜 둔 걸 잊지 않게)
        const auto writeOn = arrange_.session().automationWriteMode() != Session::AutoWriteMode::read;
        if (inAuto)
            refreshAutomationChip();
        autoParam_.setVisible (inAuto);
        autoWrite_.setVisible (inAuto || writeOn);

        // 도구는 기호로 (꾹 누르면 이름·설명). 다 못 놓으면 뒤 숫자가 큰 것부터 '다른 도구' 로
        using More = MoreTools;
        const auto rank = [] (const juce::Button& b, int usual) { return b.getToggleState() ? 0 : usual; };
        std::vector<More::Tool> tools {
            { &add_, plusW, narrow, 4, 0, {} },
            { &gridToggle_, plusW, narrow, 12, 9, More::press (juce::String::fromUTF8 ("Loop Grid: 칸을 눌러 루프를 틀기"), [this] { setLiveLoopsShown (true); }) },
            { &trim_, toolW, narrow, 4, rank (trim_, 1), More::mode (trim_, "화살표: 고르고 옮기기") },
            { &split_, toolW, narrow, 4, rank (split_, inAuto ? 5 : 2), More::mode (split_, "가위: 누른 자리에서 자르기") },
            { &auto_, toolW, narrow, 12, rank (auto_, 4), More::mode (auto_, "오토메이션 그리기") },
            { &select_, toolW, narrow, 4, rank (select_, 3), More::modifier (select_, "여러 개 고르기") },
            { &copy_, toolW, narrow, 12, rank (copy_, 7), More::modifier (copy_, "끌어서 복사하기") },
        };
        if (inAuto)
        {
            const auto textW = juce::GlyphArrangement::getStringWidthInt (theme::font (14.0f), autoParam_.getButtonText()) + 30;
            tools.push_back ({ &autoParam_, juce::jlimit (64, 220, textW), juce::jlimit (64, 110, textW), 6, 2,
                               More::press (juce::String::fromUTF8 ("그릴 것 · ") + autoParam_.getButtonText(), [this] { showAutomationTargets(); }) });
        }
        if (inAuto || writeOn)
            tools.push_back ({ &autoWrite_, 64, 64, 12, writeOn ? 1 : 3, More::press (juce::String::fromUTF8 ("오토메이션 쓰기 · ") + autoWrite_.getButtonText(), [this] { showAutomationWriteMenu(); }) });
        tools.push_back ({ &snap_, 96, 76, 0, 6, More::snap (snap_), true });
        more_.place (bar, std::move (tools));
        toolPill_.update (false);
    }

    MoreTools& moreTools() { return more_; }

    /** 폰 가로처럼 낮으면 메뉴 막대를 얇게. */
    static int barHeightFor (int areaHeight) { return areaHeight < 260 ? 38 : theme::density::pick (46, 40); } // 트랙 줄 자리를 넓히려고 얇게

private:
    ArrangeView arrange_;
    IconButton fold_ { "Fold tools", icons::Kind::chevronUp };
    MoreTools more_;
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
    LiveLoopsView liveLoops_ { arrange_.session() };
    IconButton gridToggle_ { "Loop Grid", icons::Kind::liveLoops, true };
    juce::TextButton launchQ_ { "1" }, stopAll_ { juce::String::fromUTF8 ("■ 모두 멈춤") }, backToArrangement_ { juce::String::fromUTF8 ("편곡으로 돌아가기") };
    bool liveLoopsShown_ = false;
};

} // namespace pd
