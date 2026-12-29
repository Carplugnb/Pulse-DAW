#pragma once
#include "StemSplitSheet.h"
#include "TouchMargin.h"

#include <juce_opengl/juce_opengl.h>
#include "../engine/Session.h"
#include "FileTransfer.h"
#include "../input/Actions.h"
#include "ControlBar.h"
#include "EditorPanel.h"
#include "KeyboardPanel.h"
#include "MixerView.h"
#include "PluginsArea.h"
#include "ProjectBrowser.h"
#include "../ai/Link.h"
#include "HomeScreen.h"
#include "ThumbBar.h"
#include "ExpressionStrip.h"
#include "InputMode.h"
#include "Haptics.h"
#include "SidePanels.h"
#include "SoundPreview.h"
#include "TracksArea.h"
#include "ViewBar.h"
#include "FloatingWindow.h"
#include "LicenceNotices.h"
#include "Motion.h"
#include "MidiLearnUi.h"
#include "Guide.h"
#include "PluginImport.h"

namespace pd
{
namespace ai { class Accounts; class Chat; }
class ChatView;

/** 작업 화면의 배치.

      ┌ 컨트롤 막대 (프로젝트 · 되돌리기 · 트랜스포트 · LCD · 루프 · 메트로놈 · 설정) ┐
      │ [브라우저/인스펙터  │ Tracks 영역 (메뉴 막대 + 트랙)                         │
      │  /AI 대화]          ├─ 손잡이 (끌어서 높이, 톡 = 최대화) ──────────────────┤
      │                     │ 아래 영역: 에디터 · 플러그인 · 믹서 · 건반 중 하나       │
      └ 보기 막대 (브라우저 · 인스펙터 · AI | 에디터 · 플러그인 · 믹서 · 건반) ─────────┘

    키보드 단축키는 여기서 Action으로 바꿔서, 마지막으로 만진 영역(트랙 또는 에디터)에 보낸다. */
class MainComponent : public juce::Component, public juce::DragAndDropContainer, public ActionTarget, private Session::Listener, private juce::Timer
{
public:
    enum class Panel { none, editor, plugins, mixer, keyboard };
    enum class Side { none, browser, inspector, chat };

    explicit MainComponent (Session&);

    /** 화면 스타일을 바꿨을 때 창이 화면 전체를 새로 만들도록 부른다. */
    std::function<void()> onRestyle;
    ~MainComponent() override;

    bool perform (Action) override;
    bool keyPressed (const juce::KeyPress&) override;

    /** 빈 곳을 누르면 JUCE 는 그 칸 안의 첫 '포커스 받는' 부품에 포커스를 준다. 그게 글자 칸이면
        화면 키보드가 저절로 올라온다 (홈을 손가락으로 밀기만 해도 '프로젝트 찾기' 가 잡히던 것).
        글자 칸은 직접 눌렀을 때만 포커스를 받게: 빈 곳은 위로 올라가 이 화면이 포커스를 가져간다 (키보드가 내려간다). */
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override
    {
        struct NoAutoTextFocus : juce::KeyboardFocusTraverser
        {
            juce::Component* getDefaultComponent (juce::Component* parent) override
            {
                auto* c = juce::KeyboardFocusTraverser::getDefaultComponent (parent);
                return dynamic_cast<juce::TextEditor*> (c) != nullptr ? nullptr : c;
            }
        };
        return std::make_unique<NoAutoTextFocus>();
    }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    void showPanel (Panel);
    void hidePanel() { showPanel (Panel::none); }
    bool isPanelVisible() const { return panel_ != Panel::none; }
    Panel currentPanel() const { return panel_; }
    void showSide (Side);
    Side currentSide() const { return side_; }

    /** 화면 위에 덮는 창 (플러그인 전체 편집 등). nullptr이면 닫는다. */
    void showOverlay (std::unique_ptr<juce::Component>);

    /** 안드로이드 뒤로 가기. 처리했으면 true. */
    bool backPressed();
    /** 오디오 설정 시트 (앱 안 오버레이). */
    void showAudioSettings();
    /** 설정 시트 (톱니). */
    void showSettingsMenu();

    // ---- 테스트용 ----
    TracksArea& tracksArea() { return tracks_; }
    ArrangeView& arrange() { return tracks_.arrange(); }
    StemProgressBar& stemProgressBar() { return stemProgress_; }
    /** 손가락 자리(TouchMargin) 켜기: 안드로이드는 처음부터, PC 는 시험에서 켠다. */
    void setTouchMargins (bool on) { touchMargins_ = on; if (on) ui::TouchMargin::installAll (*this); }
    EditorPanel& editorPanel() { return editor_; }
    PianoRoll& pianoRoll() { return editor_.roll(); }
    MixerView& mixer() { return mixer_; }
    PluginsArea& pluginsArea() { return plugins_; }
    BrowserPanel& browser() { return browser_; }
    KeyboardPanel& keyboardPanel() { return keyboard_; }
    InspectorPanel& inspector() { return inspector_; }
    ControlBar& controlBar() { return controlBar_; }
    InputModeTracker& inputMode() { return inputMode_; }
    ViewBar& viewBar() { return viewBar_; }
    ThumbBar& thumbBar() { return thumbBar_; }
    ExpressionStrip& expressionStrip() { return expressionStrip_; }

    /** 프로젝트 시트 (목록·새로·열기·저장·가져오기·내보내기). */
    void showProjects();
    /** 첫 화면 (프로젝트 목록 · 새로 만들기). 작업 중인 곡은 저장하고 재생은 멈춘다. */
    void showHome();
    /** 지금 프로젝트의 미리 보기 그림 (첫 화면 카드) 을 찍어 둔다. */
    void captureThumbnail();
    /** 첫 화면을 닫고 작업 화면으로. */
    void closeHome();
    bool homeShown() const { return home_ != nullptr && home_->isVisible(); }
    HomeScreen* home() { return home_.get(); }
    /** "트랙 추가" 창 (+ 단추). */
    void showAddTrack();
    /** 템포 변화 목록과 프로젝트 조 (글로벌 트랙). */
    void showTempoTrack();
    void showWhatsNew(); // 새로워진 점
    /** 새 판으로 바꾼 뒤 처음 켰으면 '새로워진 점' 을 권한다 (한 번) */
    void offerWhatsNew();
    void showSync(); // 다른 기기와 맞추기 (Ableton Link)
    void showAi();   // AI: 대화할 AI 잇기 · 다른 AI 앱에서 부르기
    ai::Link& aiLink() { return *ai_; }
    ai::Accounts& aiAccounts() { return *accounts_; }
    ai::Chat& aiChat() { return *chat_; }
    ChatView& chatView() { return *chatView_; }
    /** AI 와 대화하는 칸을 연다 */
    void showChat();
    /** 화면 자판이 올라오거나 내려갔다 (visible: 위에서부터 자판에 안 덮이는 높이, 0 = 자판이 없다).
        field 가 대화 칸의 것이면 그 칸의 아래 끝을 자판 위로 당기고 true: 화면을 밀어 올리지 않아도 된다 */
    bool fitChat (juce::Component* field, int visible);
    void showTempoPad(); // 빠르기: 적기 · 하나씩 · 탭해서 재기
    /** 코드 트랙의 코드 고르기 시트 (index -1 = 그 박에 새 코드). */
    void showChordSheet (double beat, int index);
    /** 트랙의 버스 센드 시트 (자유 버스 만들기 포함). */
    void showBusSends (te::AudioTrack&);
    void showSessionPlayer (te::MidiClip&);
    void showStemSplit (te::AudioClipBase&);
    /** 오디오 리전의 빠르기를 찾아 맞추기 (프로젝트 템포 · 리전 따라가기). */
    void showClipTempo (te::AudioClipBase&);
    /** 버스의 이펙트를 플러그인 화면에 연다. */
    void openEffect (te::AudioTrack&, const juce::String& id);
    void openBus (Session::Bus);
    /** 다른 앱에서 넘어온 것을 갈라 연다: 로그인하고 돌아온 주소 · 소리 · 플러그인 파일. */
    void openShared (const juce::StringArray&);
    void importSharedSounds (const juce::StringArray& uris);
    /** 파일들을 곡으로: 첫 화면에서는 새 곡, 만드는 중이면 그 곡에 (다른 DAW 의 곡은 늘 따로 연다). after: 다 읽은 뒤 */
    void openSongs (const juce::Array<juce::File>&, std::function<void()> after);
    /** 플러그인 추가 시트: 설치 파일만 고르면 준비 · 설치 · 트랙에 넣기까지 저절로. */
    void showPluginImport (const juce::StringArray& sharedFiles = {});
    /** 방금 설치한 플러그인을 새 트랙에 (악기 하나면 바로, 여럿이면 목록을 연다). */
    void pluginsReady (const juce::Array<juce::PluginDescription>&);
    PluginInstaller& pluginInstaller() { return installer_; }
    /** PC 브리지 (iLok 등 PC에서 돌리기) */
    void showPcBridge();
    /** 마스터링 도우미 (믹서 마스터의 "마스터링" · 프로젝트 내보내기 메뉴). */
    void showMastering();
    /** 오디오로 내보내기 시트. */
    void showExport();
    /** 따라 하기 목록 · 하나 시작하기 · 그만하기. */
    void showGuides();
    void startGuide (const juce::String& id);
    void endGuide();
    GuideOverlay* guideOverlay() { return guide_.get(); }
    juce::Component* overlay() { return overlay_.get(); }
    bool isMaximized() const { return maximized_; }
    /** 작은 화면에서 플러그인 화면이 창 전체를 혼자 쓰는 중 */
    bool pluginHasWholeWindow() const { return soloPlugin(); }
    bool isRenderingWithGpu() const { return gl_.isAttached(); }
    /** 앱이 뒤로 갔다 / 돌아왔다. 화면이 사라지기 전에 GPU 로 그리기를 놓는다 (App::suspended). */
    void setAway (bool away);
    bool isAway() const { return away_; }
    /** 시험: 뒤로 가도 GPU 그리기를 그대로 둔다 (0.21 까지처럼. 시나리오 8 이 둘을 견준다) */
    static bool keepGpuWhenAway;
    void toggleMaximized() { setMaximized (! maximized_); }
    /** 위 트랙과 아래 영역 사이 손잡이 (시험에서도 쓴다). */
    juce::Rectangle<int> handleArea() const;

private:
    /** 글자 칸에 포커스가 있을 때 다른 곳(포커스를 받지 않는 빈 곳 · 그림 · 목록)을 누르면 포커스를 이 화면으로
        가져와 화면 키보드를 내린다. JUCE 는 누른 곳의 부모가 글자 칸을 품고 있으면 포커스를 그대로 둔다. */
    struct DropTextFocus : juce::MouseListener
    {
        explicit DropTextFocus (MainComponent& m) : main (m) { juce::Desktop::getInstance().addGlobalMouseListener (this); }
        ~DropTextFocus() override { juce::Desktop::getInstance().removeGlobalMouseListener (this); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            auto* focused = juce::Component::getCurrentlyFocusedComponent();
            auto* text = dynamic_cast<juce::TextEditor*> (focused);
            auto* hit = e.eventComponent;
            if (text == nullptr || hit == nullptr || hit == text || text->isParentOf (hit) || ! main.isParentOf (hit))
                return;
            if (dynamic_cast<juce::TextEditor*> (hit) != nullptr)
                return;
            main.grabKeyboardFocus();
        }
        MainComponent& main;
    };
    DropTextFocus dropTextFocus_ { *this };

    /** 재생 중 소리 끊김이 몇 초 이어지면 알린다 (1초마다). */
    void watchDropouts();
    int lastXruns_ = -1, dropoutSeconds_ = 0;
    double lastDropoutNotice_ = -1.0e9;

    void selectionChanged() override { browser_.focusChanged(); }
    void editReplaced() override { browser_.projectReplaced(); repaint(); }
    void updateVisibility();
    /** 폰 가로처럼 낮고 넓으면 보기 막대를 왼쪽 세로 레일로 (아래 막대 높이만큼 위아래 공간이 는다). */
    bool railMode() const { return getHeight() < 520 && getWidth() >= getHeight() * 1.45; }
    juce::Rectangle<int> middleArea() const;
    /** 낮은 화면(폰 가로)에서 플러그인 화면을 크게 보는 중: 막대들을 모두 치우고 창 전체를 준다. */
    bool soloPlugin() const;
    /** 엄지 막대 너비 (꺼졌거나 폰 세로처럼 좁으면 0)와 붙는 쪽. */
    int thumbWidth() const;
    bool thumbOnRight() const;
    int sideWidth() const;

    /** 겹치는 창이 있으면 붙여 띄운 플러그인 화면을 숨기고 (OpenGL 화면은 위에 그린 것을 뚫고 보인다),
        안드로이드에서는 OpenGL 플러그인 화면이 보이지 않을 때만 앱 화면을 GPU로 그린다.
        두 OpenGL 화면이 겹치지 않도록 항상 '내려놓기 → 보이기 바꾸기 → 붙이기' 순서로 한다. */
    void updateCovering();
    void updateRenderer() { updateCovering(); }
    bool coveredNow() const;
    bool wantsGpu();
    void dropGpuIfNeeded();
    void setMaximized (bool);

    Session& session_;
    KeyMap keyMap_ = KeyMap::defaults();

    ControlBar controlBar_;
    ViewBar viewBar_;
    ThumbBar thumbBar_;
    ExpressionStrip expressionStrip_;

    /** 터치 진단 (설정에서 켬): 모든 손가락·마우스 이벤트가 어느 부품으로 갔는지 위에 적는다. */
    struct TouchProbe : public juce::Component
    {
        TouchProbe() { setInterceptsMouseClicks (false, false); setAlwaysOnTop (true); }
        void mouseDown (const juce::MouseEvent& e) override { note ("down", e); }
        void mouseDrag (const juce::MouseEvent& e) override { if (++drags_ % 8 == 0) note ("drag", e); }
        void mouseUp (const juce::MouseEvent& e) override { note ("up", e); }
        void note (const char* what, const juce::MouseEvent& e)
        {
            juce::String line;
            line << what << (e.source.isTouch() ? " touch#" + juce::String (e.source.getIndex()) : juce::String (" mouse")) << "  "
                 << typeid (*e.eventComponent).name() << " '" << e.eventComponent->getName() << "'  "
                 << e.getScreenPosition().toString();
            lines_.add (line);
            while (lines_.size() > 6)
                lines_.remove (0);
            repaint();
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black.withAlpha (0.75f));
            g.setColour (juce::Colours::white);
            g.setFont (theme::small (12.0f));
            g.drawMultiLineText (lines_.joinIntoString ("\n"), 8, 16, getWidth() - 16);
        }
        juce::StringArray lines_;
        int drags_ = 0;
    };
    std::unique_ptr<TouchProbe> touchProbe_;
public:
    /** 터치 진단 켜고 끄기 (설정 값을 따른다). */
    void updateTouchDiagnostics();
private:
    TracksArea tracks_;
    EditorPanel editor_;
    PluginsArea plugins_;
    MixerView mixer_;
    KeyboardPanel keyboard_;
    BrowserPanel browser_;
    haptics::MetronomePulse pulse_; // 메트로놈 진동
    ui::FoldStrip thumbStrip_ { {}, icons::Kind::chevronRight }; // 접힌 엄지 막대 (가장자리 띠)
    ui::Snackbar snackbar_;
    StemProgressBar stemProgress_ { session_ };
    SoundPreview addedPreview_ { session_ }; // "트랙 추가" 에서 고른 소리를 짧게 들려준다
    PluginInstaller installer_;
    InstallProgressBar installProgress_ { installer_ };
   #if JUCE_ANDROID
    bool touchMargins_ = true;
   #else
    bool touchMargins_ = juce::SystemStats::getEnvironmentVariable ("PD_TOUCH_MARGINS", {}).isNotEmpty();
   #endif
    MidiLearnBanner learnBanner_ { session_ };
    bool thumbFolded_ = false;
public:
    void setThumbFolded (bool);
    /** 아래에 잠깐 알림. */
    void notify (const juce::String& text) { snackbar_.show (text); }
    int freezeTicks_ = 0;
    InputModeTracker inputMode_;
    int bottomRowHeight() const;
    ui::Snackbar& snackbar() { return snackbar_; }
    MidiLearnBanner& midiLearnBanner() { return learnBanner_; }
    /** Splice 작게 띄우기 / 다시 붙이기. */
    void popOutSplice();
    void dockSplice();
    ui::FloatingWindow* spliceWindow() { return spliceWindow_.get(); }
    bool sideShown (Side s) const { return side_ == s; }

    /** 처음 쓰는 악기의 라이선스 고지 (묶음별 한 번, '다시 보지 않기'). 띄웠으면 true. */
    bool checkFirstUseNotices();
    bool firstUseNoticesEnabled_ = true; // 시험에서 끄고 따로 시험한다

    /** 샘플을 끄는 동안 작은 Splice 창은 반투명해지고 손이 통과한다 (창 아래 트랙에도 놓을 수 있게). */
    void dragOperationStarted (const juce::DragAndDropTarget::SourceDetails&) override
    {
        if (spliceWindow_ != nullptr)
        {
            spliceWindow_->setAlpha (0.35f);
            spliceWindow_->setInterceptsMouseClicks (false, false);
        }
    }
    void dragOperationEnded (const juce::DragAndDropTarget::SourceDetails&) override
    {
        if (spliceWindow_ != nullptr)
        {
            spliceWindow_->setAlpha (1.0f);
            spliceWindow_->setInterceptsMouseClicks (true, true);
        }
    }
    juce::Rectangle<int> floatingSpliceBounds() const;
    bool thumbFolded() const { return thumbFolded_; }
    ui::FoldStrip& thumbStrip() { return thumbStrip_; }
private:
    void timerCallback() override;
    /** 시스템이 메모리를 줄여 달라고 할 때 (onTrimMemory). level: 안드로이드 TRIM_MEMORY_* 값. */
    void releaseMemory (int level);
    ui::ScrollGuard scrollGuard_;
    InspectorPanel inspector_;
    InspectorView inspectorView_ { inspector_ };
    std::unique_ptr<juce::Component> overlay_;
    std::unique_ptr<GuideOverlay> guide_;
    std::unique_ptr<HomeScreen> home_;

    // ---- AI 연결 (ai/Link.h) ----
    void setUpAi();
    /** AI 가 부탁한 화면을 띄운다 */
    bool showForAi (const juce::String& what, te::AudioTrack*, te::Clip*, double beat);
    /** AI 가 한 일을 알린다: 앞에 있으면 바로, 뒤에 있었으면 돌아왔을 때 한 줄로 */
    void tellAiDid (const ai::Link::Did&);
    /** AI 화면을 이 시트에 (안쪽 페이지로 이어지는 것까지) */
    std::unique_ptr<juce::Component> makeAiPage (ui::Sheet&);
    /** 폰을 세운 화면에서 대화 칸은 옆이 아니라 아래에서 올라온다: 그때의 자리 (아니면 빈 것) */
    juce::Rectangle<int> chatSheet() const;
    int chatHeight() const;
    int chatBottom_ = 0; // 대화 칸에 적는 동안 화면 자판의 위 끝 (0 = 자판이 없다)
    std::unique_ptr<ai::Link> ai_;
    std::unique_ptr<ai::Accounts> accounts_;
    std::unique_ptr<ai::Chat> chat_;
    std::unique_ptr<ChatView> chatView_;
    std::unique_ptr<juce::Component> songCover_;
    /** 곡을 듣고 재는 동안 덮어서 만지지 못하게 한다 (빈 글자: 걷는다). 취소하거나 뒤로 가면 그 일을 멈춘다 */
    void coverSong (const juce::String& title);
    int aiChangesAway_ = 0;
    juce::String aiLinkedAway_; // 뒤에 있는 동안 처음 이어진 AI 앱
    bool workSeen_ = false;
    std::unique_ptr<ui::FloatingWindow> spliceWindow_;
    void raiseFloating();
    juce::OpenGLContext gl_;
    /** GPU로 그리는 스레드의 우선순위를 화면 그리기 수준으로 올린다 (안드로이드).
        기본 우선순위로 두면 스케줄러가 작은 코어에 올려, 화면 한 장에 수백 ms가 걸리고 그동안
        메시지 스레드(터치 처리)도 같이 막힌다. */
    struct RenderPriority final : juce::OpenGLRenderer
    {
        void newOpenGLContextCreated() override { raised = false; }
        void renderOpenGL() override;
        void openGLContextClosing() override {}
        bool raised = false;
    } renderPriority_;
    void renderProbeTick();
    int probePhase_ = 0, probeStep_ = 0;
    bool probeForceSoftware_ = false;
    bool away_ = false;
    double probeSum_[2] {}, probeMax_[2] {}, probeFrame_[2] {};
    double hapticLatencyMs_ = -1.0;
    juce::String shownRecordError_;
    FileTransfer transfer_ { session_ };
    void report (bool ok, const juce::String& message);

    Panel panel_ = Panel::editor;
    Side side_ = Side::none;
    // 열리고 닫히는 움직임: 0 = 닫힘, 1 = 다 열림. 닫히는 동안에는 직전에 보이던 것을 계속 그린다
    ui::Tween panelOpen_ { 1.0f }, sideOpen_ { 0.0f }, panelFade_ { 1.0f };
    Panel shownPanel_ = Panel::editor;
    Side shownSide_ = Side::none;
    ui::RippleLayer ripple_;
    int fullSideWidth() const;
    void applyShown();
    float panelFraction_ = 0.46f;
    float fractionBeforeDetail_ = 0.0f;
    bool maximized_ = false, autoMaximized_ = false;
    /** 휴대폰을 눕혔다: 높이가 모자라서 음을 다듬는 화면, 믹서, 열어 둔 악기 · 이펙트 하나는 처음부터 화면을 다 쓴다 (손잡이를 톡 하면 트랙과 나눠 본다).
        플러그인 목록은 나눈 채로 둔다: 트랙을 골라 가며 보는 화면이다 */
    bool phoneSideways() const { return getHeight() < 420 && getWidth() > getHeight(); }
    bool wantsWholePhone (Panel p) const { return p == Panel::editor || p == Panel::mixer || (p == Panel::plugins && plugins_.detail() != nullptr); }
    bool wasWide_ = true;
    bool splitSideways_ = false; // 눕힌 휴대폰에서 사람이 트랙과 나눠 놓았다 (돌렸다 와도 그대로)
    bool wasSideways_ = false, fillsPhone_ = false; // fillsPhone_: 눕혀서 저절로 커졌다 (사람이 손잡이로 키운 것과 다르다)
    void fitPanelToPhone();
    float dragStartFraction_ = 0.0f;
    bool draggingHandle_ = false;
    enum class Area { arrange, editor } lastArea_ = Area::arrange;

    // 손가락으로 잡기 좋게 (큰 화면은 얇게, 잡는 범위는 위아래로 10씩 더 넓다)
    static int handleHeight() { return theme::density::pick (20, 14); }
};

} // namespace pd
