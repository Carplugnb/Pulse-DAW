// 실기기 시나리오 3 의 가운데: 곡을 트는 채로 기기를 세웠다 눕혔다 한다.
// 화면이 새 모양에 맞게 다시 놓이는지, 소리가 끊기지 않는지, 화면 자판이 올라와도 적는 칸이 보이는지, 기기의 언어가 바뀌어도 앱이 닫히지 않는지.
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "DeviceScenario.h"
#include "LayoutCheck.h"
#include "../ui/LyricsPage.h"

namespace pd
{

namespace
{
    int keyboardHeight()
    {
        auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        return d != nullptr ? d->keyboardInsets.getBottom() : 0;
    }

    /** 안드로이드가 이 앱에 알리는 언어를 바꾼다 (13 부터). 빈 글이면 기기의 언어로 되돌린다.
        설정에서 언어를 바꾼 것과 같은 일이 벌어진다: 받겠다고 적어 두지 않은 앱은 액티비티가 새로 만들어진다. */
    bool changeLanguage ([[maybe_unused]] const juce::String& tag)
    {
       #if JUCE_ANDROID
        if (juce::getAndroidSDKVersion() < 33)
            return false;
        auto* env = juce::getEnv();
        const juce::LocalRef<jobject> manager { env->CallObjectMethod (juce::getAppContext().get(), juce::AndroidContext.getSystemService, juce::javaString ("locale").get()) };
        if (manager == nullptr)
            return false;
        const juce::LocalRef<jclass> managerClass { env->GetObjectClass (manager) };
        const juce::LocalRef<jclass> listClass { env->FindClass ("android/os/LocaleList") };
        const auto parse = env->GetStaticMethodID (listClass, "forLanguageTags", "(Ljava/lang/String;)Landroid/os/LocaleList;");
        const auto set = env->GetMethodID (managerClass, "setApplicationLocales", "(Landroid/os/LocaleList;)V");
        if (parse != nullptr && set != nullptr)
        {
            const juce::LocalRef<jobject> list { env->CallStaticObjectMethod (listClass, parse, juce::javaString (tag).get()) };
            env->CallVoidMethod (manager, set, list.get());
        }
        return ! juce::jniCheckHasExceptionOccurredAndClear() && parse != nullptr && set != nullptr;
       #else
        return false;
       #endif
    }
}

bool DeviceScenario::tall() const { return main_.getHeight() > main_.getWidth(); }

bool DeviceScenario::fillsWindow() const { return top().getWidth() - main_.getWidth() <= 120 && top().getHeight() - main_.getHeight() <= 120; }

void DeviceScenario::turnDevice (bool upright)
{
    t0_ = juce::Time::getMillisecondCounterHiRes();
   #if JUCE_ANDROID
    juce::Desktop::getInstance().setOrientationsEnabled (upright ? juce::Desktop::upright : juce::Desktop::rotatedAntiClockwise);
   #else
    if (auto& window = top(); tall() != upright)
        window.setSize (window.getHeight(), window.getWidth());
   #endif
}

void DeviceScenario::turnSteps()
{
    /** 지금 열린 것을 그대로 두고 돌린다 */
    const auto turn = [this] (bool upright, const juce::String& what)
    {
        then (400, [this, upright] { turnDevice (upright); });
        waitUntil ("turning the device", 5000, [this, upright] { return tall() == upright; }, 20);
        then (900, [this, upright, what]
        {
            const auto took = juce::Time::getMillisecondCounterHiRes() - t0_ - 900.0;
            juce::StringArray bad;
            test::outside (main_, bad);
            test::squeezed (main_, bad);
            const auto size = juce::String (main_.getWidth()) + "x" + juce::String (main_.getHeight());
            check (tall() == upright && fillsWindow() && bad.isEmpty(), juce::String (upright ? "held upright" : "held sideways") + " with " + what + " open, everything is in its place (" + size
                                                           + ", " + juce::String (juce::roundToInt (took)) + " ms" + (bad.isEmpty() ? juce::String() : "; " + bad.joinIntoString ("; ").substring (0, 300)) + ")");
            check (session_.isPlaying(), "(the song goes on playing)");
            snap ("t-" + what.replaceCharacter (' ', '-') + (upright ? "-upright" : "-sideways"));
        });
    };
    const auto both = [turn] (const juce::String& what) { turn (true, what); turn (false, what); };

    // 7. 돌리기: 곡이 도는 동안, 열린 화면마다
    then (300, [this]
    {
        wasTall_ = tall();
        session_.seek (0.0);
        if (! session_.isPlaying())
            session_.togglePlay();
        if (auto* lead = session_.tracks().getFirst())
            session_.select (lead, dynamic_cast<te::MidiClip*> (lead->getClips().getFirst()));
        main_.showPanel (MainComponent::Panel::editor);
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            xruns0_ = dev->getXRunCount();
    });
    both ("the piano roll");
    then (100, [this] { main_.showPanel (MainComponent::Panel::mixer); });
    both ("the mixer");
    then (100, [this]
    {
        main_.showPanel (MainComponent::Panel::plugins);
        if (auto* lead = session_.tracks().getFirst())
            if (auto* instrument = session_.instrumentOf (*lead))
                main_.pluginsArea().openEditor (lead->itemID, instrument->itemID, true);
    });
    both ("a synth's screen");
    then (100, [this]
    {
        main_.pluginsArea().closeDetail();
        main_.showPanel (MainComponent::Panel::keyboard);
    });
    both ("the keyboard");
    then (100, [this] { main_.showExport(); });
    both ("the export sheet");
    then (100, [this]
    {
        main_.showOverlay (nullptr);
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            check (dev->getXRunCount() - xruns0_ <= 3, "turning the device ten times leaves the sound alone (" + juce::String (dev->getXRunCount() - xruns0_) + " xruns)");
        if (session_.isPlaying())
            session_.togglePlay();
    });

    // 8. 화면 자판: 세웠을 때와 눕혔을 때, 아래에서 올라온 시트의 글자 칸이 자판 위에 보이는지
    for (const auto upright : { true, false })
    {
        then (300, [this, upright] { turnDevice (upright); });
        waitUntil ("turning the device", 5000, [this, upright] { return tall() == upright; }, 20);
        then (700, [this]
        {
            auto* lead = session_.tracks().getFirst();
            auto* clip = lead != nullptr ? dynamic_cast<te::MidiClip*> (lead->getClips().getFirst()) : nullptr;
            if (clip == nullptr)
                return;
            auto page = std::make_unique<LyricsPage> (session_, *clip, std::vector<te::MidiNote*>());
            typing_ = &page->textBox();
            main_.showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("가사"), std::move (page)));
        });
        then (700, [this] { if (typing_ != nullptr) typing_->grabKeyboardFocus(); });
        waitUntil ("the on-screen keyboard", 4000, [] { return keyboardHeight() > 0; });
        then (900, [this, upright]
        {
            const auto covered = keyboardHeight();
            const juce::String way (upright ? "upright" : "sideways");
            if (typing_ == nullptr || covered <= 0)
            {
                log ("no on-screen keyboard here (" + way + ", focus " + juce::String (typing_ != nullptr && typing_->hasKeyboardFocus (true) ? "yes" : "no") + ")");
            }
            else
            {
                const auto edge = top().getScreenBounds().getBottom() - covered;
                const auto caret = typing_->localAreaToGlobal (typing_->getCaretRectangleForCharIndex (typing_->getCaretPosition()));
                check (caret.getBottom() <= edge && caret.getY() >= 0,
                       way + ": the line being typed stays above the on-screen keyboard (line ends at " + juce::String (caret.getBottom()) + ", keyboard from " + juce::String (edge) + ")");
            }
            snap ("t-typing-" + way);
            juce::Component::unfocusAllComponents();
            main_.showOverlay (nullptr);
        });
        waitUntil ("the keyboard to go away", 3000, [] { return keyboardHeight() <= 0; });
        then (400, [this] { check (main_.getY() >= 0, "(the screen comes back down when the keyboard goes away)"); });
    }

    // 9. 곡이 열려 있을 때 기기의 언어가 바뀌어도(오른쪽에서 왼쪽으로 쓰는 언어로도) 앱은 그대로 있다. 닫혔으면 시나리오가 끝나지 못한다
    then (100, [this]
    {
        if (! changeLanguage ("ar-EG"))
            log ("the language can't be changed from here");
    });
    then (2000, [this]
    {
        juce::StringArray bad;
        test::outside (main_, bad);
        check (session_.tracks().size() > 0 && fillsWindow() && bad.isEmpty(), "changing the phone's language leaves the song open" + (bad.isEmpty() ? juce::String() : " (" + bad.joinIntoString ("; ").substring (0, 300) + ")"));
        changeLanguage ({});
    });
    then (1500, [this] { check (fillsWindow(), "(and changing it back)"); });

    // 처음 들고 있던 방향으로
    then (100, [this] { turnDevice (wasTall_); });
    waitUntil ("turning the device back", 5000, [this] { return tall() == wasTall_; }, 20);
    then (600, [this]
    {
        settings::applyTurn();
        main_.showPanel (MainComponent::Panel::editor);
    });
}

} // namespace pd
