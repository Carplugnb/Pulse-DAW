#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/Session.h"
#include "tests/PaintBench.h"
#include "tests/SelfTest.h"
#include "tests/UiTest.h"
#include "ui/AppSettings.h"
#include "ui/MainComponent.h"
#include "ui/Theme.h"

namespace pd
{

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (const juce::String& name, Session& session)
        : DocumentWindow (name, theme::background, DocumentWindow::allButtons), session_ (session)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (makeContent(), true);

       #if JUCE_ANDROID || JUCE_IOS
        setFullScreen (true);
       #else
        setResizable (true, true);
        setResizeLimits (360, 480, 10000, 10000);
        centreWithSize (getWidth(), getHeight());
       #endif

        setVisible (true);
        getContentComponent()->grabKeyboardFocus();
    }

    MainComponent& main() { return *static_cast<MainComponent*> (getContentComponent()); }

    /** 스타일을 바꾸고 화면을 처음부터 다시 만든다 (위젯마다 들고 있는 색까지 새로 받도록). */
    void restyle (theme::Style s)
    {
        theme::apply (s);
        if (auto* lf = dynamic_cast<theme::LookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
            lf->refresh();
        setBackgroundColour (theme::background);
        setContentOwned (makeContent(), false);
        getContentComponent()->grabKeyboardFocus();
    }

    MainComponent* makeContent()
    {
        auto* c = new MainComponent (session_);
        c->onRestyle = [this] (theme::Style s) { restyle (s); };
        return c;
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    Session& session_;
};

class App : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "PocketDAW"; }
    const juce::String getApplicationVersion() override { return "0.3.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String& commandLine) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel_);

        if (commandLine.contains ("--selftest"))
        {
            setApplicationReturnValue (runSelfTest());
            quit();
            return;
        }

       #if JUCE_MODAL_LOOPS_PERMITTED
        if (commandLine.contains ("--paintbench"))
        {
            setApplicationReturnValue (runPaintBench());
            quit();
            return;
        }

        if (commandLine.contains ("--uitest"))
        {
            const auto outDir = juce::File::getCurrentWorkingDirectory().getChildFile ("uitest-output");
            setApplicationReturnValue (runUiTest (outDir));
            quit();
            return;
        }
       #endif

        if (settings::themeName() == "nothing")
        {
            theme::apply (theme::Style::nothing);
            lookAndFeel_.refresh();
        }

        session_ = std::make_unique<Session> (Session::defaultProjectsFolder(), true);
        window_ = std::make_unique<MainWindow> (getApplicationName(), *session_);
    }

    void shutdown() override
    {
        window_.reset();
        session_.reset(); // 바뀐 게 있으면 여기서 저장된다
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    /** 안드로이드에서 앱이 뒤로 가거나 다른 앱으로 넘어갈 때. 언제 꺼질지 모르니 바로 저장한다. */
    void suspended() override
    {
        if (session_ != nullptr)
        {
            if (session_->isPlaying())
                session_->togglePlay();
            session_->save();
        }
    }

    bool backButtonPressed() override
    {
        return window_ != nullptr && window_->main().backPressed();
    }

    void systemRequestedQuit() override { quit(); }

private:
    theme::LookAndFeel lookAndFeel_;
    std::unique_ptr<Session> session_;
    std::unique_ptr<MainWindow> window_;
};

} // namespace pd

START_JUCE_APPLICATION (pd::App)
