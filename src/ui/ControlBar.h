#pragma once
#include "../engine/PerfLog.h"
#include "LoadMeter.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/LinkSync.h"
#include "../engine/Session.h"
#include "../input/Actions.h"
#include "Icons.h"
#include "TempoPad.h"
#include "Haptics.h"

namespace pd
{

/** 박자표 고르기 메뉴 (LCD·설정에서). */
inline void showTimeSignatureMenu (Session& session, juce::Component& target, std::function<void()> after = {}, std::function<void()> openTempoTrack = {},
                                   std::function<void()> openSync = {})
{
    juce::PopupMenu m;
    if (openTempoTrack)
        m.addItem (juce::String::fromUTF8 ("템포 · 박자 변화 · 조 (") + session.keyName() + ")…", openTempoTrack);
    if (openSync)
        m.addItem (juce::String::fromUTF8 ("다른 기기와 맞추기 (Link)…"), true, session.link().isEnabled(), openSync);
    if (openTempoTrack || openSync)
        m.addSeparator();
    // 곡 중간에 박자가 바뀌는 곡이면 재생 위치에 걸린 박자표를 바꾼다
    m.addSectionHeader (session.timeSignatures().size() > 1 ? juce::String::fromUTF8 ("박자표 (재생 위치의 구간)") : juce::String::fromUTF8 ("박자표"));
    const std::pair<int, int> sigs[] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 7, 4 }, { 3, 8 }, { 5, 8 }, { 6, 8 }, { 7, 8 }, { 9, 8 }, { 12, 8 } };
    for (auto [n, d] : sigs)
    {
        const auto ticked = n == session.timeSigNumerator() && d == session.timeSigDenominator();
        m.addItem (juce::String (n) + "/" + juce::String (d), true, ticked, [&session, n, d, after]
        {
            session.setTimeSignature (n, d);
            if (after)
                after();
        });
    }
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&target));
}

/** 가운데 LCD: 마디.박.16분 위치와 템포. 템포는 좌우로 끌거나, 톡 해서 빠르기 창(적기 · 탭해서 재기)을 연다. */
class Lcd : public juce::Component
{
public:
    explicit Lcd (Session& s) : session_ (s)
    {
        addAndMakeVisible (bpm_);
        bpm_.setColour (juce::Slider::textBoxTextColourId, theme::lcdText);
        bpm_.setColour (juce::Slider::backgroundColourId, theme::lcdField);
        bpm_.setColour (juce::Slider::trackColourId, theme::lcdField);
        bpm_.onDragStart = [this] { session_.undoManager().beginNewTransaction ("Tempo"); };
        bpm_.onValueChange = [this] { session_.setBpmHere (bpm_.getValue()); };
        bpm_.onTap = [this] { if (onTempo != nullptr) onTempo(); };

        // 박자표: 눌러서 바꾼다
        addAndMakeVisible (sig_);
        sig_.setColour (juce::TextButton::buttonColourId, theme::lcdField);
        sig_.setColour (juce::TextButton::textColourOffId, theme::lcdText);
        sig_.setWantsKeyboardFocus (false);
        sig_.setTooltip (juce::String::fromUTF8 ("박자표"));
        sig_.onClick = [this] { showTimeSignatureMenu (session_, sig_, [this] { refresh(); }, onTempoTrack, onSync); };
    }

    void refresh()
    {
        // 템포 변화가 있는 곡은 지금 위치의 템포를 보여 준다 (끌어서 바꾸는 것은 곡 처음 템포)
        if (! bpm_.isMouseButtonDown())
            bpm_.setValue (session_.bpmAt (session_.positionBeats()), juce::dontSendNotification);

        const auto sigText = juce::String (session_.timeSigNumerator()) + "/" + juce::String (session_.timeSigDenominator());
        if (sig_.getButtonText() != sigText)
            sig_.setButtonText (sigText);

        // 카운트인 중에는 남은 박을 센다 (-4, -3 ...). 다른 기기와 함께 시작하려고 다음 마디를 기다릴 때도
        auto& link = session_.link();
        const auto counting = link.isWaiting() ? link.beatsUntilStart()
                            : session_.isCountingIn() ? session_.recordingStartBeat() - session_.positionBeats() : 0.0;
        auto text = link.isWaiting() || session_.isCountingIn()
                        ? juce::String ("- ") + juce::String (juce::jmax (1, (int) std::ceil (counting - 1.0e-6))) + " -"
                        : session_.positionText (session_.positionBeats());

        // Link 를 켜 두면 아래 작은 글자가 연결 상태가 된다
        const auto peers = link.isEnabled() ? link.numPeers() : -1;
        if (peers != linkPeers_)
        {
            linkPeers_ = peers;
            repaint();
        }

        if (text != position_)
        {
            position_ = text;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        // LCD: 검은 판 위에 흰 숫자, 작은 단위 글자
        theme::drawCard (g, getLocalBounds().toFloat(), theme::lcd, theme::corner::card, theme::lcdEdge);

        auto text = getLocalBounds().withTrimmedRight (bpm_.getWidth() + (sig_.isVisible() ? sig_.getWidth() + 4 : 0) + 8);
        const auto h = (float) getHeight();
        auto label = text.removeFromBottom ((int) (h * 0.3f));
        g.setColour (theme::lcdText);
        g.setFont (theme::display (juce::jmin (22.0f, h * 0.48f)));
        g.drawText (position_, text.withTrimmedTop ((int) (h * 0.08f)), juce::Justification::centredBottom);
        g.setColour (linkPeers_ > 0 ? theme::primary : theme::textDim);
        g.setFont (theme::small (juce::jmin (10.0f, h * 0.22f)));
        const auto small = linkPeers_ > 0 ? "LINK " + juce::String (linkPeers_)
                         : linkPeers_ == 0 ? juce::String ("LINK ...")
                         : caption_.isNotEmpty() ? caption_ : juce::String ("BAR    BEAT    DIV");
        g.drawText (small, label.reduced (4, 0), juce::Justification::centredTop, true);
    }

    /** LCD 아래 작은 글자 (위 막대에 자리가 없으면 프로젝트 이름). 빈 문자열이면 BAR BEAT DIV. */
    void setCaption (const juce::String& c) { if (c != caption_) { caption_ = c; repaint(); } }
    const juce::String& caption() const { return caption_; }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        bpm_.setBounds (r.removeFromRight (juce::jmin (110, getWidth() / 2)));
        // 좁으면 박자표는 숨긴다 (설정에서도 바꿀 수 있다)
        sig_.setVisible (getWidth() >= 230);
        if (sig_.isVisible())
        {
            r.removeFromRight (4);
            // 손가락이 닿게 LCD 높이를 거의 다 쓴다
            sig_.setBounds (r.removeFromRight (46).withY (0).withHeight (getHeight()));
        }
    }

    /** 빠르기를 톡 하면 (빠르기 창) */
    std::function<void()> onTempo;
    /** 박자표 메뉴의 "템포 변화 · 조"를 누르면. */
    std::function<void()> onTempoTrack;
    /** 박자표 메뉴의 "다른 기기와 맞추기"를 누르면. */
    std::function<void()> onSync;
    TempoField& bpmSlider() { return bpm_; }
    juce::TextButton& signatureButton() { return sig_; }
    const juce::String& positionShown() const { return position_; }

private:
    Session& session_;
    TempoField bpm_;
    juce::TextButton sig_ { "4/4" };
    juce::String position_, caption_;
    int linkPeers_ = -1; // -1 = Link 꺼짐
};

/** 상단 컨트롤 막대: 프로젝트 · 되돌리기 | 처음으로 · 정지 · 재생 · LCD · 루프 · 메트로놈 | 설정
    보기 전환(에디터·믹서 등)은 화면 아래 보기 막대(ViewBar)에 있다. */
class ControlBar : public juce::Component, private juce::Timer
{
public:
    ControlBar (Session& s, ActionTarget& target) : session_ (s), target_ (target), lcd_ (s), load_ (s)
    {
        addAndMakeVisible (load_);
        for (auto* b : allButtons())
            addAndMakeVisible (b);
        addAndMakeVisible (lcd_);
        lcd_.onTempoTrack = [this] { target_.perform (Action::showTempoTrack); };

        connect (menu_, Action::showProjects);
        connect (title_, Action::showProjects);
        addChildComponent (title_);
        connect (undo_, Action::undo);
        connect (redo_, Action::redo);
        connect (stop_, Action::stopAndRewind);
        connect (play_, Action::togglePlay);
        connect (record_, Action::toggleRecord);
        connect (cycle_, Action::toggleLoop);
        connect (click_, Action::toggleMetronome);
        cycle_.onHold = [this] { showCycleMenu(); };
        rewind_.onClick = [this] { session_.seek (0.0); };
        settings_.onClick = [this] { if (onSettings) onSettings(); };

        // 재생·정지는 손가락이 닿는 순간 반응해야 박자를 맞출 수 있다
        for (auto* b : { &rewind_, &stop_, &play_, &record_ })
            b->setTriggeredOnMouseDown (true);
        record_.setOnColours (theme::red, theme::onRed);
        record_.setIconColour (theme::red);

        play_.setTintOnly (true);
        cycle_.setOnColours (theme::yellow, theme::onYellow);
        menu_.setTooltip (juce::String::fromUTF8 ("프로젝트 목록 (Ctrl+O)"));
        undo_.setTooltip (juce::String::fromUTF8 ("되돌리기 (Ctrl+Z)"));
        redo_.setTooltip (juce::String::fromUTF8 ("다시 실행 (Ctrl+Shift+Z)"));
        rewind_.setTooltip (juce::String::fromUTF8 ("처음으로"));
        stop_.setTooltip (juce::String::fromUTF8 ("정지 (Enter)"));
        play_.setTooltip (juce::String::fromUTF8 ("재생 (Space)"));
        record_.setTooltip (juce::String::fromUTF8 ("녹음 (R) — 선택한 트랙에 화면 건반·MIDI 건반으로 친 것을 남겨요"));
        cycle_.setTooltip (juce::String::fromUTF8 ("루프 (C) — 길게 누르면 펀치 녹음"));
        click_.setTooltip (juce::String::fromUTF8 ("메트로놈 (K)"));
        settings_.setTooltip (juce::String::fromUTF8 ("설정"));

        startTimerHz (20);
    }

    std::function<void()> onSettings;
    juce::Component& settingsButton() { return settings_; }
    juce::Component& playButton() { return play_; }
    juce::Component& recordButton() { return record_; }
    IconButton& cycleButton() { return cycle_; }

    /** 사이클 단추를 길게 누르면: 사이클 · 펀치 녹음. */
    juce::PopupMenu cycleMenu()
    {
        juce::PopupMenu m;
        m.addItem (juce::String::fromUTF8 ("사이클 (구간 반복)"), true, session_.loopEnabled(), [this]
        {
            target_.perform (Action::toggleLoop);
            timerCallback();
        });
        m.addItem (juce::String::fromUTF8 ("펀치 녹음 (구간에서만 녹음)"), true, session_.punchEnabled(), [this]
        {
            target_.perform (Action::togglePunch);
            timerCallback();
        });
        return m;
    }
    void showCycleMenu()
    {
        haptics::tick();
        ui::showMenu (cycleMenu(), juce::PopupMenu::Options().withTargetComponent (cycle_).withStandardItemHeight (44));
    }

    /** 폰 세로 화면처럼 좁으면 위에는 메뉴·되돌리기·LCD·설정만 두고, 재생 단추 줄은 엄지가 닿는 아래로 내린다
        (bottomRow, 보기 막대 바로 위). 폰 가로처럼 낮으면 얇게. */
    static int heightFor (int width, int height)
    {
        if (width < 560)
            return 56;
        return height < 520 ? 46 : theme::density::pick (54, 46);
    }
    static int bottomRowHeightFor (int width) { return width < 560 ? 56 : 0; }

    /** 폰 세로에서 화면 아래에 두는 재생 단추 줄. MainComponent가 자기 자식으로 붙여 자리를 정한다. */
    juce::Component& bottomRow() { return bottomRow_; }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("bar.paint");
        // 짙은 회색 + 아래 경계선
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    void resized() override
    {
        const auto gap = 6;
        const auto place = [&] (juce::Component& c, juce::Rectangle<int>& area, bool fromLeft, int width)
        {
            c.setBounds (fromLeft ? area.removeFromLeft (width) : area.removeFromRight (width));
            fromLeft ? area.removeFromLeft (gap) : area.removeFromRight (gap);
        };

        const auto phone = getWidth() < 560;
        for (auto* b : transportButtons())
            if (b->getParentComponent() != (phone ? &bottomRow_ : (juce::Component*) this))
                (phone ? (juce::Component&) bottomRow_ : (juce::Component&) *this).addAndMakeVisible (b);

        if (phone)
        {
            // 위: 메뉴 · 되돌리기 · 다시 실행 · LCD · 설정 / 아래(엄지 쪽): 처음으로 · 정지 · 재생 · 녹음 · 루프 · 메트로놈
            auto row1 = getLocalBounds().withTrimmedBottom (2).reduced (8, 6);
            const auto s = row1.getHeight();
            undo_.setVisible (true);
            redo_.setVisible (true);
            rewind_.setVisible (true);
            place (menu_, row1, true, s);
            place (undo_, row1, true, s);
            place (redo_, row1, true, s);
            place (settings_, row1, false, s);
            place (load_, row1, false, 28);
            lcd_.setBounds (row1);
            title_.setVisible (false);
            updateCaption();
            bottomRow_.resized();
            return;
        }

        auto r = getLocalBounds().withTrimmedBottom (2).reduced (8, getHeight() < 56 ? 4 : 7);
        const auto s = r.getHeight();
        const auto narrow = getWidth() < 700;

        // 작은 폰의 가로 화면: '처음으로' 대신 되돌리기를 둔다 (정지를 누르면 어차피 처음으로 간다)
        place (menu_, r, true, s);
        undo_.setVisible (true);
        redo_.setVisible (! narrow);
        rewind_.setVisible (! narrow);
        place (undo_, r, true, s);
        if (! narrow)
            place (redo_, r, true, s);
        place (settings_, r, false, s);
        const auto leftEdge = r.getX();

        // 가운데 묶음
        const auto buttonsW = (narrow ? 5 : 6) * (s + gap);
        const auto lcdWidth = juce::jlimit (150, 300, r.getWidth() - buttonsW - 20);
        auto centre = r.withSizeKeepingCentre (juce::jmin (buttonsW + lcdWidth, r.getWidth()), s);
        if (! narrow)
            place (rewind_, centre, true, s);
        place (stop_, centre, true, s);
        place (play_, centre, true, s);
        place (record_, centre, true, s);
        place (click_, centre, false, s);
        place (cycle_, centre, false, s);
        place (load_, centre, false, 30);
        lcd_.setBounds (centre);

        // 프로젝트 이름: 왼쪽 단추들과 가운데 묶음 사이 (자리가 모자라면 줄임표, 아주 좁으면 숨김)
        const auto titleRight = (narrow ? stop_ : rewind_).getX() - gap * 2;
        title_.setVisible (titleRight - leftEdge >= 72);
        title_.setBounds (leftEdge, r.getY(), juce::jmax (0, titleRight - leftEdge), s);
        updateCaption();
    }

    /** 위 막대에 이름 칸이 없으면 LCD 아래 글자로 프로젝트 이름을 보인다. */
    void updateCaption() { lcd_.setCaption (title_.isVisible() ? juce::String() : title_.name); }

    /** 위 막대의 프로젝트 이름 (누르면 프로젝트 화면). */
    struct ProjectTitle : juce::Button
    {
        ProjectTitle() : juce::Button ("Project") { setWantsKeyboardFocus (false); }
        juce::String name;
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat();
            if (over || down)
            {
                g.setColour (theme::text.withAlpha (down ? 0.10f : 0.06f));
                g.fillRoundedRectangle (r.reduced (0.0f, 2.0f), r.getHeight() * 0.5f - 2.0f);
            }
            auto t = r.reduced (10.0f, 0.0f);
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::caption));
            g.drawText (juce::String::fromUTF8 ("프로젝트"), t.removeFromTop (t.getHeight() * 0.42f), juce::Justification::bottomLeft, true);
            g.setColour (theme::text);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (name, t, juce::Justification::topLeft, true);
        }
    };
    /** 프로젝트 이름 (좁은 화면에서는 숨는다: 그때는 맨 왼쪽 단추가 같은 일을 한다) */
    juce::Button& projectTitle() { return title_; }
    juce::Button& projectsButton() { return title_.isVisible() ? (juce::Button&) title_ : (juce::Button&) menu_; }
    juce::String projectTitleText() const { return title_.name; }

    Lcd& lcd() { return lcd_; }
    LoadMeter& loadMeter() { return load_; }

private:
    /** 폰 세로의 아래 재생 줄: 단추를 고르게 나눠 놓는다 (재생·녹음이 가운데, 엄지가 닿는 곳). */
    struct BottomRow : public juce::Component
    {
        explicit BottomRow (ControlBar& o) : owner (o) {}
        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::surface);
            g.setColour (theme::separator);
            g.fillRect (0, 0, getWidth(), 1);
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (8, 6).withTrimmedTop (1);
            const auto buttons = owner.transportButtons();
            const auto s = juce::jmin (r.getHeight(), r.getWidth() / (int) buttons.size());
            const auto cell = r.getWidth() / (int) buttons.size();
            for (size_t i = 0; i < buttons.size(); ++i)
                buttons[i]->setBounds (juce::Rectangle<int> (r.getX() + (int) i * cell, r.getY(), cell, r.getHeight()).withSizeKeepingCentre (s, s));
        }
        ControlBar& owner;
    };

    std::vector<juce::Component*> transportButtons()
    {
        return { &rewind_, &stop_, &play_, &record_, &cycle_, &click_ };
    }

    std::vector<juce::Component*> allButtons()
    {
        return { &menu_, &undo_, &redo_, &rewind_, &stop_, &play_, &record_, &cycle_, &click_, &settings_ };
    }

    void connect (juce::Button& b, Action a)
    {
        b.onClick = [this, a]
        {
            if (a == Action::togglePlay || a == Action::toggleRecord || a == Action::stopAndRewind)
                haptics::click();
            else
                haptics::tick();
            target_.perform (a);
            timerCallback();
        }; // 상태(재생 아이콘 등)를 바로 보여 준다
    }

    void timerCallback() override
    {
        play_.setIcon (session_.isPlaying() ? icons::Kind::pause : icons::Kind::play);
        play_.setToggleState (session_.isPlaying(), juce::dontSendNotification);
        cycle_.setToggleState (session_.loopEnabled(), juce::dontSendNotification);
        cycle_.setBadge (session_.punchEnabled() ? theme::red : juce::Colour());
        record_.setToggleState (session_.isRecording() || session_.isPreparingRecording(), juce::dontSendNotification);
        click_.setToggleState (session_.metronomeEnabled(), juce::dontSendNotification);
        undo_.setEnabled (session_.undoManager().canUndo());
        redo_.setEnabled (session_.undoManager().canRedo());
        lcd_.refresh();
        if (const auto n = session_.projectName(); n != title_.name)
        {
            title_.name = n;
            title_.setTooltip (n + juce::String::fromUTF8 (" · 프로젝트 (Ctrl+O)"));
            title_.repaint();
            updateCaption();
        }
    }

    Session& session_;
    ActionTarget& target_;
    IconButton menu_ { "Projects", icons::Kind::home },
               undo_ { "Undo", icons::Kind::undo },
               redo_ { "Redo", icons::Kind::redo },
               rewind_ { "Go to start", icons::Kind::rewind },
               stop_ { "Stop", icons::Kind::stop },
               play_ { "Play", icons::Kind::play },
               record_ { "Record", icons::Kind::record, true },
               cycle_ { "Cycle", icons::Kind::cycle },
               click_ { "Metronome", icons::Kind::metronome },
               settings_ { "Settings", icons::Kind::settings };
    Lcd lcd_;
    ProjectTitle title_;
    LoadMeter load_;
    BottomRow bottomRow_ { *this };
};

} // namespace pd
