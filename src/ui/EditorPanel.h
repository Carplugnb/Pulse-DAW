#pragma once
#include "../engine/PerfLog.h"

#include "PianoRoll.h"
#include "ControllerLane.h"
#include "StepGrid.h"
#include "AudioRegionEditor.h"
#include "ScoreView.h"
#include "Motion.h"
#include "Widgets.h"
#include "MoreTools.h"
#include "Components.h"
#include "AppSettings.h"
#include "Haptics.h"
#include "FileTransfer.h"
#include "LyricsPage.h"

namespace pd
{

/** 에디터 영역: 위 메뉴 막대(편집 모드 · Select · Copy · Snap · 클립 이름) + 피아노롤. */
class EditorPanel : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    explicit EditorPanel (Session& s) : session_ (s), roll_ (s), lane_ (s, roll_), steps_ (s), audio_ (s), score_ (s)
    {
        addAndMakeVisible (roll_);
        addChildComponent (audio_);
        addChildComponent (score_);
        addChildComponent (lane_);
        addChildComponent (steps_);

        // 컨트롤러 레인 (세기·CC·피치 벤드): 피아노 롤 아래에 펴고 접는다
        addAndMakeVisible (laneToggle_);
        laneToggle_.setWantsKeyboardFocus (false);
        laneToggle_.setClickingTogglesState (true);
        laneToggle_.setTooltip (juce::String::fromUTF8 ("컨트롤러 레인: 세기·모듈레이션·피치 벤드 등을 아래에 그려요"));
        laneToggle_.onClick = [this] { setLaneShown (laneToggle_.getToggleState()); };
        laneShown_ = settings::flag ("controllerLane");
        laneToggle_.setToggleState (laneShown_, juce::dontSendNotification);
        laneOpen_.snap (laneShown_ ? 1.0f : 0.0f);
        laneOpen_.onUpdate = [this] { resized(); };

        // 피아노 롤 ↔ 스텝 시퀀서 (같은 리전의 노트를 다른 모양으로 본다)
        addAndMakeVisible (stepMode_);
        stepMode_.setWantsKeyboardFocus (false);
        stepMode_.setTooltip (juce::String::fromUTF8 ("스텝 시퀀서 ↔ 피아노 롤: 칸을 눌러 비트를 찍어요"));
        stepMode_.onClick = [this] { setStepMode (! stepMode_on_); };
        // 악보 보기 (같은 리전을 오선보로)
        addAndMakeVisible (scoreMode_);
        scoreMode_.setWantsKeyboardFocus (false);
        scoreMode_.setTooltip (juce::String::fromUTF8 ("악보 ↔ 피아노 롤: 리전을 오선보로 봐요"));
        scoreMode_.onClick = [this] { setScoreMode (! scoreOn_); };

        const std::pair<ModeButton*, PianoRoll::Mode> modes[] = { { &trim_, PianoRoll::Mode::trim }, { &pencil_, PianoRoll::Mode::pencil },
                                                                  { &brush_, PianoRoll::Mode::brush }, { &velocity_, PianoRoll::Mode::velocity } };
        for (auto [b, m] : modes)
        {
            addAndMakeVisible (*b);
            b->onClick = [this, m = m, b = b]
            {
                if (b->getToggleState())
                    roll_.setMode (m);
                showWhatIsOn();
            };
        }
        trim_.setToggleState (true, juce::dontSendNotification);

        for (auto* b : { &select_, &copy_ })
        {
            addAndMakeVisible (*b);
            b->editCounter = [this] { return roll_.editCount(); };
        }
        select_.onStateChange = [this] (bool on) { roll_.setSelectModifier (on); if (on) showWhatIsOn(); };
        copy_.onStateChange = [this] (bool on) { roll_.setCopyModifier (on); if (on) showWhatIsOn(); };

        addAndMakeVisible (snap_);
        addChildComponent (more_);

        // 도구 줄 접기: 오른쪽 끝 ⌃ → 얇은 띠만 남고, 띠를 누르면 다시 편다
        addAndMakeVisible (fold_);
        fold_.setTooltip (juce::String::fromUTF8 ("도구 줄 접기"));
        fold_.onClick = [this] { setToolsFolded (true); };
        addChildComponent (strip_);
        strip_.onOpen = [this] { setToolsFolded (false); };
        toolsFolded_ = settings::folded ("editorTools");
        snap_.onChange = [this] (double beats) { roll_.setGrid (beats); };

        addAndMakeVisible (quantize_);
        quantize_.onClick = [this] { roll_.quantizeSelection(); };
        quantize_.setTooltip (juce::String::fromUTF8 ("퀀타이즈 (Q): 고른 노트(없으면 전부)를 스냅 값에 맞춰요"));

        for (auto* b : { &octDown_, &octUp_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
            b->setRepeatSpeed (400, 150);
        }
        octUp_.onClick = [this] { roll_.octave (1); };
        octDown_.onClick = [this] { roll_.octave (-1); };
        octUp_.setTooltip (juce::String::fromUTF8 ("옥타브 위로: 고른 노트 (없으면 보는 음역) (Shift+↑)"));
        octDown_.setTooltip (juce::String::fromUTF8 ("옥타브 아래로: 고른 노트 (없으면 보는 음역) (Shift+↓)"));

        // 주법: 악기가 주법을 내놓을 때만 보인다. 고른 노트에 붙이고, 새 노트·건반 연주의 주법도 된다.
        // 노래하는 트랙에서는 같은 자리가 '가사' 다.
        addChildComponent (art_);
        art_.onClick = [this]
        {
            if (roll_.isSinging())
                roll_.editLyrics();
            else
                showArticulationMenu();
        };
        roll_.onLyrics = [this] (te::MidiClip& clip, std::vector<te::MidiNote*> chosen)
        {
            if (FileTransfer::showOver)
                FileTransfer::showOver (std::make_unique<ui::Sheet> (juce::String::fromUTF8 ("가사"), std::make_unique<LyricsPage> (session_, clip, chosen)));
        };
        startTimerHz (3);

        addAndMakeVisible (title_);
        title_.setFont (theme::font (13.0f, true));
        title_.setJustificationType (juce::Justification::centredRight);
        title_.setInterceptsMouseClicks (false, false);

        session_.addListener (this);
        selectionChanged();
    }

    ~EditorPanel() override { session_.removeListener (this); }

    PianoRoll& roll() { return roll_; }
    ControllerLane& controllerLane() { return lane_; }
    juce::TextButton& laneButton() { return laneToggle_; }
    bool laneShown() const { return laneShown_; }
    /** 컨트롤러 레인을 펴고 접는다 (밀려 올라오고 내려간다). 기기에 기억한다. */
    void setLaneShown (bool on)
    {
        laneShown_ = on;
        settings::setFlag ("controllerLane", on);
        laneToggle_.setToggleState (on, juce::dontSendNotification);
        laneOpen_.set (on ? 1.0f : 0.0f, on ? 220 : 160);
        resized();
    }
    StepGrid& stepGrid() { return steps_; }
    juce::TextButton& stepModeButton() { return stepMode_; }
    bool stepMode() const { return stepMode_on_; }
    /** 스텝 시퀀서로 보기 (피아노 롤 도구들은 숨긴다). */
    void setStepMode (bool on)
    {
        if (on)
            scoreOn_ = false;
        scoreMode_.setButtonText (juce::String::fromUTF8 ("악보"));
        stepMode_on_ = on;
        stepMode_.setButtonText (juce::String::fromUTF8 (on ? "피아노 롤" : "스텝"));
        resized();
        repaint();
    }
    ScoreView& scoreView() { return score_; }
    juce::TextButton& scoreModeButton() { return scoreMode_; }
    bool scoreMode() const { return scoreOn_; }
    /** 악보로 보기 (피아노 롤 도구들은 숨긴다). */
    void setScoreMode (bool on)
    {
        if (on && stepMode_on_)
            setStepMode (false);
        scoreOn_ = on;
        scoreMode_.setButtonText (juce::String::fromUTF8 (on ? "피아노 롤" : "악보"));
        if (on)
            score_.refreshNow();
        resized();
        repaint();
    }
    ModeButton& modeButton (PianoRoll::Mode m)
    {
        switch (m)
        {
            case PianoRoll::Mode::pencil:   return pencil_;
            case PianoRoll::Mode::brush:    return brush_;
            case PianoRoll::Mode::velocity: return velocity_;
            default:                        return trim_;
        }
    }
    ModifierButton& selectButton() { return select_; }
    juce::TextButton& articulationButton() { return art_; }
    void refreshArticulations() { timerCallback(); }
    ModifierButton& copyButton() { return copy_; }

    /** 도구 줄을 접는다 (띠만 남김). 기기에 기억한다. */
    void setToolsFolded (bool f)
    {
        haptics::tick();
        toolsFolded_ = f;
        settings::setFolded ("editorTools", f);
        resized();
        repaint();
    }
    bool toolsFolded() const { return toolsFolded_; }
    ui::FoldStrip& foldStrip() { return strip_; }
    IconButton& foldButton() { return fold_; }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("editor.paint");
        if (! toolsFolded_ && ! audioMode_)
        {
            paintMenuBar (g, getLocalBounds().removeFromTop (barHeightFor (getHeight())), theme::surface);
            toolPill_.draw (g);
        }
    }

    ToolPill& toolPill() { return toolPill_; }

    void resized() override
    {
        auto r = getLocalBounds();
        const auto toolButtons = { (juce::Component*) &trim_, (juce::Component*) &pencil_, (juce::Component*) &brush_, (juce::Component*) &velocity_,
                                   (juce::Component*) &select_, (juce::Component*) &copy_, (juce::Component*) &snap_, (juce::Component*) &quantize_,
                                   (juce::Component*) &octDown_, (juce::Component*) &octUp_, (juce::Component*) &title_, (juce::Component*) &fold_,
                                   (juce::Component*) &art_ };
        strip_.setVisible (toolsFolded_);
        audio_.setVisible (audioMode_);
        if (audioMode_)
        {
            // 오디오 리전: 파형 편집기가 자리를 다 쓴다 (자기 도구 줄이 있다)
            more_.clear();
            for (auto* c : toolButtons)
                c->setVisible (false);
            for (juce::Component* c : { (juce::Component*) &roll_, (juce::Component*) &lane_, (juce::Component*) &steps_,
                                        (juce::Component*) &stepMode_, (juce::Component*) &laneToggle_, (juce::Component*) &score_,
                                        (juce::Component*) &scoreMode_ })
                c->setVisible (false);
            if (toolsFolded_)
                strip_.setBounds (r.removeFromTop (ui::FoldStrip::thickness));
            audio_.setBounds (r);
            toolPill_.update (false);
            return;
        }
        // 피아노 롤과 그 아래 컨트롤러 레인 (열리는 동안에는 열린 만큼만 올라와 있다)
        const auto placeEditors = [this] (juce::Rectangle<int> area)
        {
            score_.setVisible (scoreOn_);
            if (scoreOn_)
            {
                score_.setBounds (area);
                for (juce::Component* c : { (juce::Component*) &roll_, (juce::Component*) &lane_, (juce::Component*) &steps_ })
                    c->setVisible (false);
                return;
            }
            steps_.setBounds (area);
            // 낮은 화면(폰 가로)에서는 피아노 롤이 쓸 자리가 먼저다: 레인을 펴 두었어도 자리가 생길 때까지 숨는다
            const auto roomy = area.getHeight() >= 250;
            const auto open = stepMode_on_ || ! roomy ? 0.0f : laneOpen_.get();
            const auto full = juce::jlimit (84, 170, area.getHeight() * 30 / 100);
            const auto shown = juce::roundToInt ((float) full * open);
            lane_.setVisible (shown > 0);
            if (shown > 0)
                lane_.setBounds (area.removeFromBottom (shown).withHeight (full));
            roll_.setBounds (area);
            roll_.setVisible (! stepMode_on_);
            steps_.setVisible (stepMode_on_);
        };
        if (toolsFolded_)
        {
            more_.clear();
            for (auto* c : toolButtons)
                c->setVisible (false);
            stepMode_.setVisible (false);
            scoreMode_.setVisible (false);
            laneToggle_.setVisible (false);
            strip_.setBounds (r.removeFromTop (ui::FoldStrip::thickness));
            placeEditors (r);
            toolPill_.update (false);
            return;
        }
        const auto otherView = stepMode_on_ || scoreOn_;
        for (auto* c : toolButtons)
            c->setVisible (! otherView);
        auto bar = r.removeFromTop (barHeightFor (getHeight())).reduced (8, getHeight() < 260 ? 1 : theme::density::pick (3, 2)).withTrimmedBottom (1);
        placeEditors (r);
        fold_.setVisible (true);
        fold_.setBounds (bar.removeFromRight (bar.getHeight()));
        bar.removeFromRight (4);
        if (otherView)
        {
            // 스텝 시퀀서와 악보에서는 피아노 롤 도구가 필요 없다: 보기를 바꾸는 단추와 리전 이름만 남긴다
            laneToggle_.setVisible (false);
            more_.clear();
            for (auto [view, on] : { std::pair (&stepMode_, stepMode_on_), std::pair (&scoreMode_, scoreOn_) })
            {
                view->setVisible (true);
                view->setBounds (bar.removeFromRight (on ? 84 : 56));
                bar.removeFromRight (4);
            }
            title_.setVisible (true);
            title_.setBounds (bar.withTrimmedRight (4));
            toolPill_.update (false);
            return;
        }

        // 도구는 기호로 (꾹 누르면 이름·설명). 글자보다 좁아서 화면을 더 쓴다. 다 못 놓으면 뒤 숫자가 큰 것부터 '다른 도구' 로
        using More = MoreTools;
        const auto toolW = juce::jmax (theme::size::control + 8, bar.getHeight() + 10), narrow = 42, touch = theme::size::touch;
        const auto rank = [] (const juce::Button& b, int usual) { return b.getToggleState() ? 0 : usual; };
        std::vector<More::Tool> tools {
            { &trim_, toolW, narrow, 4, 0, More::mode (trim_, "화살표: 고르고 옮기기") },
            { &pencil_, toolW, narrow, 4, rank (pencil_, 2), More::mode (pencil_, "연필: 음 그리기") },
            { &brush_, toolW, narrow, 4, rank (brush_, 4), More::mode (brush_, "붓: 음을 이어서 그리기") },
            { &velocity_, toolW, narrow, 4, rank (velocity_, 5), More::mode (velocity_, "세기: 음을 위아래로 끌기") },
            { &laneToggle_, toolW, narrow, 12, 8, More::press (juce::String::fromUTF8 ("컨트롤러 (세기 · 벤드 · CC) 펴기"), [this] { setLaneShown (! laneShown_); }, laneShown_) },
            { &select_, toolW, narrow, 4, rank (select_, 3), More::modifier (select_, "여러 개 고르기") },
            { &copy_, toolW, narrow, 12, rank (copy_, 7), More::modifier (copy_, "끌어서 복사하기") },
            { &snap_, 96, 76, 4, 6, More::snap (snap_) },
            { &quantize_, 40, 40, 8, 10, More::press (juce::String::fromUTF8 ("퀀타이즈: 박에 맞추기"), [this] { roll_.quantizeSelection(); }) },
            { &octDown_, touch, touch, 4, 11, More::press (juce::String::fromUTF8 ("한 옥타브 아래로"), [this] { roll_.octave (-1); }) },
            { &octUp_, touch, touch, 8, 11, More::press (juce::String::fromUTF8 ("한 옥타브 위로"), [this] { roll_.octave (1); }) },
        };
        // 좁은 화면의 노래하는 트랙: '가사' 는 언제나 보인다 (가사 없이는 노래가 안 된다)
        if (singing_ && getWidth() < 860)
            tools.push_back ({ &art_, 72, 72, 8, 1, {}, true });
        else if (hasArticulations_)
            tools.push_back ({ &art_, 150, 96, 8, 5, More::press (art_.getButtonText(), art_.onClick) });
        else
            art_.setVisible (false);
        tools.push_back ({ &stepMode_, 56, 56, 4, 9, More::press (juce::String::fromUTF8 ("스텝 시퀀서로 보기"), [this] { setStepMode (true); }), true });
        tools.push_back ({ &scoreMode_, 56, 56, 8, 9, More::press (juce::String::fromUTF8 ("악보로 보기"), [this] { setScoreMode (true); }), true });
        bar = more_.place (bar, std::move (tools));

        title_.setBounds (bar);
        title_.setVisible (bar.getWidth() > 80);
        toolPill_.update (false);
    }

    MoreTools& moreTools() { return more_; }

    static int barHeightFor (int panelHeight) { return panelHeight < 260 ? 38 : theme::density::pick (46, 40); }

private:
    /** '다른 도구' 메뉴에서 켠 것은 줄에 나와 있어야 한다 */
    void showWhatIsOn()
    {
        if (more_.isVisible())
            resized();
    }

    void selectionChanged() override
    {
        const auto audio = dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()) != nullptr;
        if (audio != audioMode_)
        {
            audioMode_ = audio;
            resized();
            repaint();
        }
        auto* clip = session_.selectedClip();
        title_.setText (clip != nullptr ? clip->getName() + "  " + juce::String (session_.barIndexAt (session_.clipStartBeat (*clip) + 1.0e-6) + 1)
                                              + juce::String::fromUTF8 ("마디~")
                                        : juce::String(),
                        juce::dontSendNotification);
    }

    void editReplaced() override { selectionChanged(); }

    // 주법 단추: 지금 트랙 악기의 주법 목록이 있는지, 현재 주법 이름을 주기적으로 맞춘다
    void timerCallback() override
    {
        auto* source = roll_.articulationSource();
        const auto names = source != nullptr ? source->articulationNames() : juce::StringArray();
        const auto singing = roll_.isSinging();
        const auto has = singing || ! names.isEmpty();
        auto label = juce::String::fromUTF8 (singing ? "가사" : "주법");
        if (has && ! singing)
        {
            const auto common = roll_.commonArticulation (roll_.selectedNotes());
            const auto shown = ! roll_.selectedNotes().empty() ? (common > 0 ? common - 1 : -1) : source->currentArticulation();
            label = juce::isPositiveAndBelow (shown, names.size()) ? names[shown]
                    : (common == 0 ? juce::String::fromUTF8 ("주법 없음") : juce::String::fromUTF8 ("주법 여러 개"));
        }
        if (art_.getButtonText() != label)
        {
            art_.setButtonText (label);
            art_.setTooltip (juce::String::fromUTF8 (singing ? "가사: 고른 음에, 고른 것이 없으면 리전 전체에 가사를 적어요"
                                                             : "주법: 고른 노트의 주법을 바꾸고, 새로 찍는 노트와 건반 연주에도 써요"));
        }
        if (has != hasArticulations_ || singing != singing_)
        {
            hasArticulations_ = has;
            singing_ = singing;
            resized();
        }
    }

    void showArticulationMenu()
    {
        auto* source = roll_.articulationSource();
        if (source == nullptr)
            return;
        const auto names = source->articulationNames();
        const auto selected = roll_.selectedNotes();
        const auto common = roll_.commonArticulation (selected);
        juce::PopupMenu m;
        m.addSectionHeader (selected.empty() ? juce::String::fromUTF8 ("새 노트·건반 연주의 주법")
                                             : juce::String::fromUTF8 ("고른 노트 ") + juce::String ((int) selected.size()) + juce::String::fromUTF8 ("개의 주법"));
        for (int i = 0; i < names.size(); ++i)
        {
            const auto ticked = selected.empty() ? source->currentArticulation() == i : common == i + 1;
            m.addItem (names[i], true, ticked, [this, i]
            {
                if (auto* s = roll_.articulationSource())
                    s->setCurrentArticulation (i);
                if (! roll_.selectedNotes().empty())
                    roll_.setSelectionArticulation (i + 1);
                timerCallback();
            });
        }
        if (! selected.empty())
        {
            m.addSeparator();
            m.addItem (juce::String::fromUTF8 ("정하지 않음 (악기의 현재 주법을 따름)"), true, common == 0, [this] { roll_.setSelectionArticulation (0); timerCallback(); });
        }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&art_));
    }

    IconButton fold_ { "Fold tools", icons::Kind::chevronUp };
    MoreTools more_;
    ui::FoldStrip strip_ { juce::String::fromUTF8 ("편집 도구"), icons::Kind::chevronDown };
    bool toolsFolded_ = false;
    Session& session_;
    PianoRoll roll_;
    ControllerLane lane_;
    juce::TextButton laneToggle_ { "CC" };
    bool laneShown_ = false;
    ui::Tween laneOpen_ { 0.0f };
    StepGrid steps_;
    AudioRegionEditor audio_;
    ScoreView score_;
    bool audioMode_ = false;
public:
    AudioRegionEditor& audioEditor() { return audio_; }
    bool audioMode() const { return audioMode_; }
private:
    juce::TextButton stepMode_ { juce::String::fromUTF8 ("스텝") };
    bool stepMode_on_ = false;
    juce::TextButton scoreMode_ { juce::String::fromUTF8 ("악보") };
    bool scoreOn_ = false;
    juce::TextButton octDown_ { juce::String::fromUTF8 ("8▼") }, octUp_ { juce::String::fromUTF8 ("8▲") };
    ModeButton trim_ { "Trim", juce::String::fromUTF8 ("Trim: 노트 선택·이동·길이 조절 (꾹 누르면 소리 듣기)"), 2001, icons::Kind::trimTool },
               pencil_ { "Pencil", juce::String::fromUTF8 ("Pencil: 빈 곳을 눌러 노트 추가, 노트를 눌러 삭제"), 2001, icons::Kind::pencilTool },
               brush_ { "Brush", juce::String::fromUTF8 ("Brush: 문질러서 노트 여러 개 칠하기, 꾹 누르면 삭제"), 2001, icons::Kind::brushTool },
               velocity_ { "Velocity", juce::String::fromUTF8 ("Velocity: 노트를 위아래로 끌어 세기 바꾸기"), 2001, icons::Kind::velocityTool };
    ModifierButton select_ { "Select", juce::String::fromUTF8 ("Select: 누르고 있는 동안 여러 개 고르기 (Shift)"), icons::Kind::selectMod },
                   copy_ { "Copy", juce::String::fromUTF8 ("Copy: 끌면 복사 (Alt)"), icons::Kind::copyMod };
    ToolPill toolPill_ { *this, { &trim_, &pencil_, &brush_, &velocity_ } }; // 고른 도구를 따라 미끄러지는 바탕
    SnapButton snap_ { { { "Off", 0.0 }, { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 }, { "1/8T", 1.0 / 3.0 }, { "1/16T", 1.0 / 6.0 } }, 3 };
    juce::TextButton quantize_ { "Q" };
    juce::TextButton art_ { juce::String::fromUTF8 ("주법") };
    bool hasArticulations_ = false, singing_ = false;
    juce::Label title_;
};

} // namespace pd
