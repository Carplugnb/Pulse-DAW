#include <cstdlib>
#include <iostream>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Edition.h"
#include "engine/AudioBoost.h"
#include "engine/Leaving.h"
#include "engine/LinkSync.h"
#include "engine/StallTrace.h"
#include "engine/Session.h"
#include "tests/ClockedAudioDevice.h"
#include "tests/TestRuns.h"
#include "tests/DeviceScenario.h"
#include "ui/AppSettings.h"
#include "ui/KeyboardRoom.h"
#include "ui/MainComponent.h"
#include "ui/SystemInfo.h"
#include "bridge/RuntimeSetup.h"
#include "bridge/WinScreen.h"
#include "ui/Theme.h"

namespace pd
{

class MainWindow : public juce::DocumentWindow, private juce::Timer, private juce::FocusChangeListener
{
public:
    MainWindow (const juce::String& name, Session& session)
        : DocumentWindow (name, theme::surface, DocumentWindow::allButtons, false), session_ (session)
    {
        // 화면에 올리는 것은 다 갖춘 뒤에 한 번만: 먼저 올려 두면 모양을 바꿀 때마다 창을 새로 만든다 (안드로이드에서 켤 때 창을 세 번 만들었다)
        setUsingNativeTitleBar (true);
        setContentOwned (makeContent(), true);
        addToDesktop();

       #if JUCE_ANDROID || JUCE_IOS
        setFullScreen (true);
        applyImmersive();
        settings::onImmersiveChanged() = [this] { applyImmersive(); };
        // 상태 막대·내비게이션 막대·카메라 구멍 밑으로 화면이 들어가지 않게 (회전·막대 숨김 때 다시 잰다)
        startTimer (400);
        juce::Desktop::getInstance().addFocusChangeListener (this);
       #else
        setResizable (true, true);
        setResizeLimits (360, 480, 10000, 10000);
        centreWithSize (getWidth(), getHeight());
       #endif

        setVisible (true);
        getContentComponent()->grabKeyboardFocus();
    }

    ~MainWindow() override
    {
        juce::Desktop::getInstance().removeFocusChangeListener (this);
        settings::onImmersiveChanged() = nullptr;
        if (juce::Desktop::getInstance().getKioskModeComponent() == this)
            juce::Desktop::getInstance().setKioskModeComponent (nullptr);
    }

    MainComponent& main() { return *static_cast<MainComponent*> (getContentComponent()); }

    /** 전체 화면 (설정): 시스템 막대를 숨기는 키오스크 모드 (안드로이드는 몰입 모드) */
    void applyImmersive()
    {
       #if JUCE_ANDROID || JUCE_IOS
        auto& desktop = juce::Desktop::getInstance();
        if (settings::immersive())
            desktop.setKioskModeComponent (this, false);
        else if (desktop.getKioskModeComponent() == this)
        {
            desktop.setKioskModeComponent (nullptr);
            setFullScreen (true);
        }
       #endif
    }

    /** 색을 다시 정하고 화면을 처음부터 다시 만든다 (배경화면 색을 켜고 끌 때. 위젯마다 들고 있는 색까지 새로 받도록). */
    void restyle()
    {
        theme::apply();
        if (auto* lf = dynamic_cast<theme::LookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
            lf->refresh();
        setBackgroundColour (theme::surface);
        const auto wasHome = main().homeShown();
        setContentOwned (makeContent(), false);
        if (wasHome)
            main().showHome();
        getContentComponent()->grabKeyboardFocus();
    }

    /** 시스템 막대(상태·내비게이션)와 화면 구멍이 덮는 만큼 안쪽으로 들인다. */
    juce::BorderSize<int> getContentComponentBorder() const override
    {
        auto border = DocumentWindow::getContentComponentBorder();
       #if JUCE_ANDROID || JUCE_IOS
        auto ins = safeInsets();
        // 전체 화면(몰입)에서 가로로 쓸 때: 위쪽 남은 띠는 상태 막대가 아니라 태블릿의 창 손잡이(•••) 자리라 화면을 비워 둘 이유가 없다.
        // 가로 화면의 노치·펀치홀은 왼쪽·오른쪽 띠로 오므로 그것은 그대로 지킨다.
        if (settings::immersive() && getWidth() > getHeight() && ins.getTop() <= 48)
            ins.setTop (0);
        border = { border.getTop() + ins.getTop() - lift_, border.getLeft() + ins.getLeft(),
                   border.getBottom() + ins.getBottom() + lift_, border.getRight() + ins.getRight() };
       #endif
        return border;
    }

    juce::BorderSize<int> safeInsets() const
    {
        const auto screen = getScreenBounds();
        auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (screen);
        if (display == nullptr || screen.isEmpty())
            return {};
        // 화면 크기를 아직 옛것으로 알고 있다 (refreshDisplay): 자리로 셈하면 돌린 만큼을 막대가 덮은 줄 안다
        if (! coveredBy (*display, screen))
            return display->safeAreaInsets;

        const auto safe = display->safeAreaInsets.subtractedFrom (display->logicalBounds.getSmallestIntegerContainer());
        return { juce::jmax (0, safe.getY() - screen.getY()), juce::jmax (0, safe.getX() - screen.getX()),
                 juce::jmax (0, screen.getBottom() - safe.getBottom()), juce::jmax (0, screen.getRight() - safe.getRight()) };
    }

    static bool coveredBy (const juce::Displays::Display& display, juce::Rectangle<int> window)
    {
        return display.logicalBounds.getSmallestIntegerContainer().expanded (2).contains (window);
    }

    /** 화면의 크기와 화소 밀도를 안드로이드에 다시 묻는다. 달라졌으면 JUCE 가 창을 다시 놓는다. */
    static void askDisplayAgain()
    {
       #if JUCE_ANDROID || JUCE_IOS
        const_cast<juce::Displays&> (juce::Desktop::getInstance().getDisplays()).refresh();
       #endif
    }

    /** 기기를 돌린 바로 그때는 안드로이드가 화면 크기를 옛것으로 알려 줄 때가 있고, JUCE 는 그 뒤로 다시 묻지 않는다.
        (Windows 플러그인을 띄워 바쁜 휴대폰을 눕혔더니 앱이 왼쪽 절반에만 그려졌다) 창이 화면 밖으로 나가 있으면 다시 묻는다.
        본래 화면 밖에 걸쳐 있는 창(DeX)일 수도 있으니 같은 자리에서는 몇 번만 묻는다. */
    void refreshDisplay()
    {
       #if JUCE_ANDROID || JUCE_IOS
        const auto screen = getScreenBounds();
        auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (screen);
        if (display == nullptr || screen.isEmpty() || coveredBy (*display, screen))
            timesAsked_ = 0;
        else if (askedAt_ != screen || timesAsked_ < 20)
        {
            timesAsked_ = askedAt_ == screen ? timesAsked_ + 1 : 1;
            askedAt_ = screen;
            askDisplayAgain();
        }
       #endif
    }

    void timerCallback() override
    {
        refreshDisplay();
        const auto now = safeInsets();
        if (now != lastInsets_)
        {
            lastInsets_ = now;
            resized();
        }
        makeRoomForKeyboard();
    }

    /** 기기를 돌렸거나 자판 · 시스템 막대가 드나들었다: 다음 타이머를 기다리지 않고 바로 맞춘다 */
    void parentSizeChanged() override
    {
        DocumentWindow::parentSizeChanged();
       #if JUCE_ANDROID || JUCE_IOS
        // 이것이 먼저 불리고 창의 크기는 그 다음에 바뀐다: 바뀐 뒤에 잰다 (옛 크기로 재면 돌린 만큼을 막대가 덮은 줄 안다)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainWindow> (this)]
        {
            if (safe != nullptr && safe->getContentComponent() != nullptr)
                safe->timerCallback();
        });
       #endif
    }

    void globalFocusChanged (juce::Component*) override { makeRoomForKeyboard(); }

    /** 화면 자판이 올라와 있으면 글자를 적는 칸이 그 위에 보이게 화면을 밀어 올린다. 따로 뜬 알림창에서 적는 중이면 그 창을 올린다. */
    void makeRoomForKeyboard()
    {
        auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
        auto* content = getContentComponent();
        if (display == nullptr || content == nullptr)
            return;
        const auto cover = display->keyboardInsets.getBottom();
        auto* field = juce::Component::getCurrentlyFocusedComponent();
        if (auto* top = field != nullptr ? field->getTopLevelComponent() : nullptr; cover > 0 && top != nullptr && top != this)
        {
            const auto edge = getScreenBounds().getBottom() - safeInsets().getBottom() - cover - 8;
            if (top->getBottom() > edge)
                top->setTopLeftPosition (top->getX(), juce::jmax (safeInsets().getTop() + 8, edge - top->getHeight()));
            return;
        }
        // AI 대화 칸은 스스로 자판 위로 줄어든다: 적는 동안에도 앞의 말과 곡이 보인다
        auto* main = dynamic_cast<MainComponent*> (content);
        const auto fits = main != nullptr && main->fitChat (field, cover > 0 ? content->getHeight() - cover : 0);
        const auto lift = cover > 0 && ! fits ? ui::liftForKeyboard (*content, field, content->getHeight() - cover) : 0;
        if (std::exchange (lift_, lift) != lift)
            resized();
    }

    MainComponent* makeContent()
    {
        auto* c = new MainComponent (session_);
        c->onRestyle = [this] { restyle(); };
        return c;
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    Session& session_;
    juce::BorderSize<int> lastInsets_;
    int lift_ = 0; // 화면 자판 때문에 밀어 올린 만큼
    juce::Rectangle<int> askedAt_; // refreshDisplay: 어느 자리에서
    int timesAsked_ = 0;           // 몇 번 물었는지
};

/** --runtime-setup: Windows 플러그인 런타임을 받아 깔고 준비하는 것만 (UI 없이). 단계가 바뀔 때마다 한 줄씩 찍는다.
    --while-playing 을 붙이면 켤 때 뒤에서 받는 것처럼, 처음 20초는 재생 중인 셈으로 (무거운 일이 그동안 미뤄지는지). */
class RuntimeCheck : private juce::Timer
{
public:
    RuntimeCheck (bool whilePlaying, std::function<void (int)> done) : done_ (std::move (done))
    {
        std::cout << "runtime-setup: " << bridge::setup::latestUrls().joinIntoString (", ") << std::endl;
        bridge::setup::setBusy (whilePlaying);
        bridge::setup::start (! whilePlaying);
        if (whilePlaying)
            juce::Timer::callAfterDelay (20000, [] { std::cout << "runtime-setup: (stopped playing)" << std::endl; bridge::setup::setBusy (false); });
        startTimer (300);
    }

private:
    void timerCallback() override
    {
        const auto s = bridge::setup::status();
        const auto line = bridge::setup::describe (s);
        if (line != last_ && (s.stage != bridge::setup::Stage::downloading || juce::Time::getMillisecondCounter() - lastPrint_ > 1000))
        {
            last_ = line;
            lastPrint_ = juce::Time::getMillisecondCounter();
            std::cout << "runtime-setup: [" << (int) s.stage << "] " << line << std::endl;
        }
        const auto elapsed = juce::Time::getMillisecondCounter() - started_;
        if (s.stage == bridge::setup::Stage::ready || s.stage == bridge::setup::Stage::failed || s.stage == bridge::setup::Stage::waitingForWifi
            || elapsed > 20u * 60u * 1000u)
        {
            stopTimer();
            std::cout << "runtime-setup: " << (s.stage == bridge::setup::Stage::ready ? "READY" : "NOT READY") << " version="
                      << bridge::setup::installedVersion() << " after " << (elapsed / 1000u) << " s" << std::endl;
            done_ (s.stage == bridge::setup::Stage::ready ? 0 : 1);
        }
    }

    std::function<void (int)> done_;
    juce::String last_;
    juce::uint32 lastPrint_ = 0;
    const juce::uint32 started_ = juce::Time::getMillisecondCounter();
};

class App : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "PocketDAW"; }
    const juce::String getApplicationVersion() override { return "0.3.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String& commandLine) override
    {
        // 실기기 조작성 시나리오: Test Lab 게임 루프(안드로이드) 또는 --scenario (PC)
        const auto scenario = commandLine.contains ("--scenario") || DeviceScenario::launchedAsTestLoop();
        if (scenario)
        {
            // 켜지는 동안, 그리고 화면이 굳을 때마다 어느 함수에 있는지 적는다
            systeminfo::mainThreadJavaStack(); // 자바 클래스는 화면 스레드에서 한 번 찾아 둔다
            stalltrace::javaStack = systeminfo::mainThreadJavaStack;
            stalltrace::start (DeviceScenario::stallFile());
        }
        audioboost::install(); // 엔진이 오디오 스레드를 만들기 전에
        LinkSync::holdNetwork = systeminfo::holdMulticast;
       #if JUCE_ANDROID
        // 일부 기기(안드로이드 15 에뮬레이터 등)는 HOME 이 비어 있다. 내장 신스(OB-Xf 등)가 HOME 아래에 공장 패치를 풀다가
        // 예외로 앱이 죽었다 (Firebase Test Lab). 비었거나 쓸 수 없으면 앱 자료 폴더로 둔다.
        {
            const auto* home = std::getenv ("HOME");
            if (home == nullptr || *home == 0 || ! juce::File (juce::String::fromUTF8 (home)).hasWriteAccess())
                ::setenv ("HOME", juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getFullPathName().toRawUTF8(), 1);
        }
        // Java 클래스는 메인 스레드에서 찾아 둔다 (브리지 스레드의 FindClass 는 앱 클래스를 못 찾는다)
        pd::winscreen::available();
       #endif
        // 기본은 Material 3 (자동 시험도 이 모양으로 찍는다). 시험에서는 배경화면 색을 쓰지 않는다.
        theme::setUseDynamicColour (false);
        theme::apply();
        lookAndFeel_.refresh();
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel_);

        if (commandLine.contains ("--selftest"))
        {
            setApplicationReturnValue (selfTestMain());
            quit();
            return;
        }

       #if JUCE_MODAL_LOOPS_PERMITTED
        if (commandLine.contains ("--paintbench"))
        {
            setApplicationReturnValue (benchMain (true));
            quit();
            return;
        }

        if (commandLine.contains ("--perfbench"))
        {
            setApplicationReturnValue (benchMain (false));
            quit();
            return;
        }

        if (commandLine.contains ("--uitest"))
        {
            const auto outDir = juce::File::getCurrentWorkingDirectory().getChildFile ("uitest-output");
            setApplicationReturnValue (uiTestMain (outDir));
            quit();
            return;
        }
       #endif

        // 런타임 미리 받기만 해 보기 (PC 시험: PD_RUNTIME_BASE 로 받을 곳을 바꾼다). 단계를 찍고 끝나면 닫는다
        if (commandLine.contains ("--runtime-setup"))
        {
            folders::ensureAll();
            runtimeCheck_ = std::make_unique<RuntimeCheck> (commandLine.contains ("--while-playing"), [this] (int rc) { setApplicationReturnValue (rc); quit(); });
            return;
        }

        settings::usedBefore(); // 설정을 적기 전에 봐 둔다
        theme::setUseDynamicColour (settings::dynamicColour());
        settings::applyDensity();
        settings::applyTurn(); // 창을 만들기 전에
        theme::apply();
        lookAndFeel_.refresh();

        // 앱 전용 폴더를 갖추고, 예전 자리에 남은 것을 한 번 정리한다 (엔진을 만들기 전에)
        folders::ensureAll();
        folders::migrateOnce();
        folders::renameLegacyFolders();
        if (edition::windowsHere)
            bridge::setup::finishPending(); // 받아 둔 새 Windows 런타임이 있으면 프로젝트를 열기 전에 갈아 끼운다

        session_ = std::make_unique<Session> (Session::defaultProjectsFolder(), true);
        stalltrace::mark ("session ready");
        window_ = std::make_unique<MainWindow> ("Pulse", *session_); // 보이는 이름 (내부 이름·데이터 폴더는 PocketDAW 그대로)
        stalltrace::mark ("window ready");

        if (! scenario)
        {
            window_->main().showHome(); // 켜면 프로젝트 목록부터
            window_->main().offerWhatsNew();
            // Windows 플러그인용 런타임을 뒤에서 미리 받아 깔아 둔다 (안드로이드, Wi-Fi 에서). 켜는 일을 방해하지 않게 조금 뒤에
            if (edition::windowsHere)
                juce::Timer::callAfterDelay (8000, [] { bridge::setup::startAtLaunch(); });
        }
       #if ! JUCE_ANDROID
        if (scenario)
            test::useClockedAudio (*session_); // 스피커가 없는 기계에서도 재생이 도는 것처럼 (PD_CLOCKED_AUDIO)
       #endif
        if (scenario)
            scenario_ = std::make_unique<DeviceScenario> (*session_, window_->main(), DeviceScenario::defaultOutputFolder(), [this]
            {
                juce::MessageManager::callAsync ([this]
                {
                    scenario_.reset();
                    if (session_ != nullptr)
                        session_->save();
                    stalltrace::expectQuick (5000);
                    stalltrace::mark ("leaving");
                    DeviceScenario::finishActivity();
                    quit();
                });
            });
    }

    void shutdown() override
    {
        leaving::guard (10000);
        stalltrace::mark ("closing");
        runtimeCheck_.reset();
        bridge::setup::stop();
        scenario_.reset();
        window_.reset();
        stalltrace::mark ("the window is gone");
        session_.reset(); // 바뀐 게 있으면 여기서 저장된다
        stalltrace::mark ("the session is gone");
        bridge::waitForLeavingHosts (2500); // 지운 플러그인의 프로세스를 남겨 두고 끝나지 않는다
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        stalltrace::stop();
    }

    /** 안드로이드에서 앱이 뒤로 가거나 다른 앱으로 넘어갈 때. 언제 꺼질지 모르니 바로 저장한다. */
    void suspended() override
    {
        if (window_ != nullptr && ! window_->main().homeShown())
            window_->main().captureThumbnail();
        if (session_ != nullptr)
        {
            // 다른 기기와 맞추는 중이었으면 먼저 빠진다 (우리가 멈춘다고 상대까지 멈추지 않게). 돌아오면 다시 켠다
            if (session_->link().isEnabled())
            {
                linkPaused_ = true;
                session_->link().setEnabled (false);
            }
            if (session_->isPlaying())
                session_->togglePlay();
            // 답이 늦은 Windows 플러그인을 오래 기다리면 안드로이드가 '응답 없음' 으로 앱을 닫는다
            const bridge::StatePatience patience (2500);
            session_->save();
        }
        if (window_ != nullptr)
            window_->main().setAway (true);
        if (systeminfo::isClosing())
            leaving::guard (10000);
    }

    void resumed() override
    {
        if (window_ != nullptr)
        {
            MainWindow::askDisplayAgain(); // 설정에서 화면 크게 보기를 바꾸고 돌아왔으면 창 크기는 그대로라 JUCE 가 모른다
            window_->main().setAway (false);
        }
        if (session_ != nullptr && std::exchange (linkPaused_, false))
            session_->link().setEnabled (true);
    }

    bool backButtonPressed() override
    {
        return window_ != nullptr && window_->main().backPressed();
    }

    void systemRequestedQuit() override { quit(); }

private:
    theme::LookAndFeel lookAndFeel_;
    std::unique_ptr<Session> session_;
    std::unique_ptr<DeviceScenario> scenario_;
    bool linkPaused_ = false; // 앱이 뒤로 가 있는 동안 Link 를 꺼 두었다
    std::unique_ptr<MainWindow> window_;
    std::unique_ptr<RuntimeCheck> runtimeCheck_;
};

} // namespace pd

START_JUCE_APPLICATION (pd::App)
