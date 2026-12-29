#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "../Edition.h"
#include <juce_core/juce_core.h>
#include "DeviceScenario.h"
#include "../engine/PerfLog.h"
#include "../ui/AddTrackSheet.h"
#include "../ui/SessionPlayerSheet.h"
#include "../ui/StemSplitSheet.h"
#include "../ui/TouchDiagnostics.h"
#include "../ui/AppSettings.h"

namespace pd
{

namespace
{
const juce::String tag ("PulseScenario");

/** 30초짜리 시험 곡 (킥 · 하이햇 · 베이스 · 화음 · 모음 같은 노래) */
void writeSong (const juce::File& file)
{
    constexpr double sr = 44100.0;
    const int n = (int) (sr * 30.0);
    juce::AudioBuffer<float> b (2, n);
    b.clear();
    juce::Random rng (3);
    double bassPhase = 0.0, voicePhase = 0.0;
    const float bassHz[] = { 55.0f, 55.0f, 73.4f, 65.4f }, voiceHz[] = { 440.0f, 392.0f, 349.2f, 392.0f };
    for (int i = 0; i < n; ++i)
    {
        const auto t = (double) i / sr;
        const auto beat = std::fmod (t, 0.5);
        float v = 0.6f * (float) (std::sin (juce::MathConstants<double>::twoPi * (50.0 * beat + 1.1 * (1.0 - std::exp (-beat / 0.0136)))) * std::exp (-beat / 0.09));
        const auto off = std::fmod (t + 0.25, 0.5);
        v += 0.12f * (rng.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-off / 0.01);
        const auto bar = (int) (t / 2.0) % 4;
        bassPhase += bassHz[bar] / sr;
        v += 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * bassPhase);
        for (auto f : { 261.6, 329.6, 392.0 })
            v += 0.04f * (std::sin (juce::MathConstants<double>::twoPi * f * t) > 0.0 ? 1.0f : -1.0f);
        const auto hz = voiceHz[bar] * (1.0 + 0.01 * std::sin (juce::MathConstants<double>::twoPi * 5.0 * t));
        voicePhase += hz / sr;
        float voice = 0.0f;
        for (int h = 1; h < 14; ++h)
            voice += (float) (0.5 / h * std::sin (juce::MathConstants<double>::twoPi * h * voicePhase) * std::exp (-std::pow ((h * hz - 700.0) / 400.0, 2.0)));
        v += 0.5f * voice;
        b.setSample (0, i, v * 0.8f);
        b.setSample (1, i, v * 0.75f);
    }
    file.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (16)))
        writer->writeFromAudioSampleBuffer (b, 0, n);
}

juce::String describe (juce::Component& c)
{
    juce::String s;
    if (auto* b = dynamic_cast<juce::Button*> (&c))
        s = b->getButtonText();
    if (s.isEmpty())
        s = c.getTitle();
    if (s.isEmpty())
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*> (&c))
            s = tip->getTooltip();
    if (s.isEmpty())
        s = c.getName();
    if (s.isEmpty())
        if (auto* parent = c.getParentComponent())
            s = juce::String ("(") + typeid (c).name() + " in " + typeid (*parent).name() + ")";
    return s.substring (0, 40);
}
} // namespace

//==============================================================================
#if JUCE_ANDROID
static juce::LocalRef<jobject> activityIntent()
{
    auto* env = juce::getEnv();
    auto activity = juce::getMainActivity();
    if (activity == nullptr)
        return juce::LocalRef<jobject> (nullptr);
    const juce::LocalRef<jclass> cls { env->GetObjectClass (activity.get()) };
    const auto getIntent = env->GetMethodID (cls, "getIntent", "()Landroid/content/Intent;");
    if (getIntent == nullptr)
    {
        juce::jniCheckHasExceptionOccurredAndClear();
        return juce::LocalRef<jobject> (nullptr);
    }
    return juce::LocalRef<jobject> (env->CallObjectMethod (activity.get(), getIntent));
}
#endif

bool DeviceScenario::launchedAsTestLoop()
{
#if JUCE_ANDROID
    auto* env = juce::getEnv();
    auto intent = activityIntent();
    if (intent == nullptr)
        return false;
    const juce::LocalRef<jclass> cls { env->GetObjectClass (intent.get()) };
    const auto getAction = env->GetMethodID (cls, "getAction", "()Ljava/lang/String;");
    if (getAction == nullptr)
    {
        juce::jniCheckHasExceptionOccurredAndClear();
        return false;
    }
    const juce::LocalRef<jstring> action { (jstring) env->CallObjectMethod (intent.get(), getAction) };
    return action != nullptr && juce::juceString (action.get()) == "com.google.intent.action.TEST_LOOP";
#else
    return false;
#endif
}

int DeviceScenario::scenarioNumber()
{
    const auto fromEnv = juce::SystemStats::getEnvironmentVariable ("PD_SCENARIO", {}).getIntValue();
    if (fromEnv > 0)
        return fromEnv;
#if JUCE_ANDROID
    auto* env = juce::getEnv();
    auto intent = activityIntent();
    if (intent == nullptr)
        return 1;
    const juce::LocalRef<jclass> cls { env->GetObjectClass (intent.get()) };
    const auto getInt = env->GetMethodID (cls, "getIntExtra", "(Ljava/lang/String;I)I");
    if (getInt == nullptr)
    {
        juce::jniCheckHasExceptionOccurredAndClear();
        return 1;
    }
    const juce::LocalRef<jstring> key { juce::javaString ("scenario") };
    const auto n = (int) env->CallIntMethod (intent.get(), getInt, key.get(), 1);
    juce::jniCheckHasExceptionOccurredAndClear();
    return n > 0 ? n : 1;
#else
    return 1;
#endif
}

bool DeviceScenario::launchScenario (const juce::String& package, int scenario, juce::String& error)
{
#if JUCE_ANDROID
    auto* env = juce::getEnv();
    const auto activity = juce::getMainActivity();
    const juce::LocalRef<jclass> cls { env->FindClass ("android/content/Intent") };
    if (activity == nullptr || cls == nullptr)
    {
        juce::jniCheckHasExceptionOccurredAndClear();
        error = "no activity";
        return false;
    }
    const auto text = [] (const juce::String& s) { return juce::javaString (s); };
    const juce::LocalRef<jobject> intent { env->NewObject (cls.get(), env->GetMethodID (cls.get(), "<init>", "(Ljava/lang/String;)V"), text ("com.google.intent.action.TEST_LOOP").get()) };
    // 고치는 함수마다 같은 Intent 를 돌려준다
    const auto with = [&] (const char* name, const char* signature, auto... values)
    {
        const juce::LocalRef<jobject> same { env->CallObjectMethod (intent.get(), env->GetMethodID (cls.get(), name, signature), values...) };
    };
    with ("setPackage", "(Ljava/lang/String;)Landroid/content/Intent;", text (package).get());
    with ("setType", "(Ljava/lang/String;)Landroid/content/Intent;", text ("application/javascript").get());
    with ("putExtra", "(Ljava/lang/String;I)Landroid/content/Intent;", text ("scenario").get(), (jint) scenario);
    with ("addFlags", "(I)Landroid/content/Intent;", (jint) 0x10000000); // FLAG_ACTIVITY_NEW_TASK
    const juce::LocalRef<jclass> activityClass { env->GetObjectClass (activity.get()) };
    env->CallVoidMethod (activity.get(), env->GetMethodID (activityClass.get(), "startActivity", "(Landroid/content/Intent;)V"), intent.get());
    if (juce::jniCheckHasExceptionOccurredAndClear())
    {
        error = package + " is not installed";
        return false;
    }
    return true;
#else
    juce::ignoreUnused (package, scenario);
    error = "only on a device";
    return false;
#endif
}

juce::File DeviceScenario::stallFile()
{
    return defaultOutputFolder().getChildFile ("stalls-" + juce::String (scenarioNumber()) + ".txt");
}

juce::File DeviceScenario::defaultOutputFolder()
{
#if JUCE_ANDROID
    auto* env = juce::getEnv();
    const auto& context = juce::getAppContext();
    const juce::LocalRef<jclass> cls { env->GetObjectClass (context.get()) };
    const auto getDir = env->GetMethodID (cls, "getExternalFilesDir", "(Ljava/lang/String;)Ljava/io/File;");
    if (getDir != nullptr)
    {
        const juce::LocalRef<jobject> dir { env->CallObjectMethod (context.get(), getDir, nullptr) };
        if (dir != nullptr)
        {
            const juce::LocalRef<jclass> fileCls { env->GetObjectClass (dir.get()) };
            const auto getPath = env->GetMethodID (fileCls, "getAbsolutePath", "()Ljava/lang/String;");
            const juce::LocalRef<jstring> path { (jstring) env->CallObjectMethod (dir.get(), getPath) };
            if (path != nullptr)
                return juce::File (juce::juceString (path.get())).getChildFile ("scenario");
        }
    }
    juce::jniCheckHasExceptionOccurredAndClear();
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("scenario");
#else
    return juce::File::getCurrentWorkingDirectory().getChildFile ("scenario-output");
#endif
}

void DeviceScenario::finishActivity()
{
#if JUCE_ANDROID
    auto* env = juce::getEnv();
    auto activity = juce::getMainActivity();
    if (activity == nullptr)
        return;
    const juce::LocalRef<jclass> cls { env->GetObjectClass (activity.get()) };
    if (const auto finish = env->GetMethodID (cls, "finish", "()V"))
        env->CallVoidMethod (activity.get(), finish);
    juce::jniCheckHasExceptionOccurredAndClear();
#endif
}

//==============================================================================
DeviceScenario::DeviceScenario (Session& s, MainComponent& m, juce::File outDir, std::function<void()> onFinished)
    : session_ (s), main_ (m), out_ (std::move (outDir)), onFinished_ (std::move (onFinished))
{
    number_ = scenarioNumber();
    // 시나리오 여럿을 한 번에 돌리면(Test Lab 2,3) 결과가 서로 지우지 않게 2번부터는 하위 폴더에
    if (number_ > 1)
        out_ = out_.getChildFile ("scenario-" + juce::String (number_));
    // 1번의 폴더 안에는 다른 시나리오의 결과 폴더가 있다: 그것은 남긴다
    for (const auto& old : out_.findChildFiles (juce::File::findFilesAndDirectories, false))
        if (! old.getFileName().startsWith (old.isDirectory() ? "scenario-" : "stalls-")) // 막 적기 시작한 멈춤 기록도 (StallTrace.h)
            old.deleteRecursively();
    out_.createDirectory(); // 상위 폴더까지 만든다
    startedAt_ = juce::Time::currentTimeMillis();
    ui::MenuSpy::onShow = [this] (const juce::PopupMenu& m)
    {
        ++menus_;
        lastMenu_ = m;
    };
    main_.firstUseNoticesEnabled_ = false;
    if (number_ == 2)
        buildWine();
    else if (number_ == 3)
        buildSong();
    else if (number_ == 4)
        buildBench();
    else if (number_ == 5)
        buildStudio();
    else if (number_ == 6)
        buildLend();
    else if (number_ == 7)
        buildBorrow();
    else if (number_ == 8)
        buildAway();
    else if (number_ == 9)
        buildStuck();
    else if (number_ == 100)
        buildAi();
    else if (number_ == 101)
        buildChat();
    else if (number_ >= 10)
        buildLeave();
    else
        build();
    log ("start scenario " + juce::String (number_) + ", output " + out_.getFullPathName());
    // 30초 시험 곡은 뒤에서 미리 만든다 (화면을 멈추지 않게)
    if (number_ == 1)
        songThread_ = std::thread ([this] { writeSong (out_.getChildFile ("scenario-song.wav")); songReady_ = true; });
    // PC 에서 폰 크기로 돌려 보려고: PD_SCENARIO_SIZE=780x360
    if (const auto size = juce::SystemStats::getEnvironmentVariable ("PD_SCENARIO_SIZE", {}); size.containsChar ('x'))
        main_.getTopLevelComponent()->setSize (size.upToFirstOccurrenceOf ("x", false, false).getIntValue(), size.fromFirstOccurrenceOf ("x", false, false).getIntValue());
    // PC 에서 알림 창 닫기를 시험하려고 (안드로이드는 처음 켤 때 진짜 안내가 뜬다)
    if (juce::SystemStats::getEnvironmentVariable ("PD_SCENARIO_ALERT", {}).isNotEmpty())
        juce::MessageManager::callAsync ([]
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Test notice").withMessage ("hello").withButton ("OK", 1),
                                          juce::ModalCallbackFunction::create ([] (int) {}));
        });
    startTimer (number_ >= 10 && number_ < 100 ? 1500 : 4000); // 앱이 다 뜰 때까지
}

DeviceScenario::~DeviceScenario()
{
    if (songThread_.joinable())
        songThread_.join();
    if (bgThread_.joinable())
        bgThread_.join();
    ui::MenuSpy::onShow = nullptr;
}

void DeviceScenario::timerCallback()
{
    stopTimer();
    // 단계마다: delayMs 만큼 기다린 뒤 run. until 이 있으면 참이 될 때까지 delayMs 마다 본다.
    // 단계 안에서 넣은 터치(누르기 → 떼기 등)는 큐 앞에 들어가 다음 단계보다 먼저 돈다.
    while (! steps_.empty())
    {
        auto& step = steps_.front();
        if (step.until)
        {
            if (stepStarted_ == 0)
                stepStarted_ = juce::Time::getMillisecondCounter();
            const auto waited = (int) (juce::Time::getMillisecondCounter() - stepStarted_);
            bool done = false;
            try { done = step.until(); } catch (...) { done = true; }
            if (! done && waited < step.timeoutMs)
            {
                startTimer (step.delayMs);
                return;
            }
            if (! done)
                log ("timeout: " + step.name + " (" + juce::String (waited) + " ms)");
            stepStarted_ = 0;
            steps_.pop_front();
            continue;
        }
        if (! waited_ && step.delayMs > 0)
        {
            waited_ = true;
            startTimer (step.delayMs);
            return;
        }
        waited_ = false;
        // 알림 창(기기 안내 · 백그라운드 제한 등)이 떠 있으면 사람처럼 먼저 닫는다
        if (auto* alert = step.name == "touch" ? nullptr : visibleAlert())
        {
            if (dismissAttempts_++ < 3)
            {
                dismissAlert (*alert);
                startTimer (600);
                return;
            }
            check (false, "a notice could not be closed with a tap: " + alert->getName());
            alert->exitModalState (0);
        }
        dismissAttempts_ = 0;
        auto run = std::move (step.run);
        steps_.pop_front();
        try
        {
            PD_PERF ("scenario.step"); // 시나리오 자신이 만든 멈춤을 앱의 멈춤과 가르려고
            if (run)
                run();
        }
        catch (const std::exception& e)
        {
            check (false, juce::String ("step threw ") + e.what());
        }
    }
    // 끝
    report_.insert (0, "Pulse device scenario: " + juce::String (ok_) + " ok, " + juce::String (failed_) + " failed, "
                           + juce::String ((juce::Time::currentTimeMillis() - startedAt_) / 1000) + " s");
    out_.getChildFile ("summary.txt").replaceWithText (report_.joinIntoString ("\n"));
    log (failed_ == 0 ? "SCENARIO PASSED" : "SCENARIO FAILED");
    if (onFinished_)
        onFinished_();
}

//==============================================================================
/** 안드로이드는 손가락(터치), PC 는 터치 입력이 없어 마우스로 (두 손가락은 안드로이드에서만) */
static juce::MouseInputSource::InputSourceType sourceType()
{
#if JUCE_ANDROID
    return juce::MouseInputSource::InputSourceType::touch;
#else
    return juce::MouseInputSource::InputSourceType::mouse;
#endif
}

juce::ComponentPeer* DeviceScenario::peer() const { return top().getPeer(); }

/** 위치는 화면 좌표. 그 자리의 맨 위 창(메뉴가 따로 뜬 PC 창 포함)으로 보낸다. */
juce::Point<float> DeviceScenario::toPeer (juce::Component& c, juce::Point<float> local) const { return c.localPointToGlobal (local); }

static juce::ComponentPeer* peerAt (juce::Point<float> screen)
{
    for (int i = juce::ComponentPeer::getNumPeers(); --i >= 0;)
        if (auto* p = juce::ComponentPeer::getPeer (i); p != nullptr && p->getComponent().isShowing()
                                                         && p->getComponent().getScreenBounds().toFloat().contains (screen))
            return p;
    return nullptr;
}

void DeviceScenario::touch (juce::Point<float> screen, bool down, int index)
{
    send (screen, down, index, juce::ModifierKeys::leftButtonModifier);
}

void DeviceScenario::send (juce::Point<float> screen, bool down, int index, int button, juce::ComponentPeer* target)
{
    auto* p = target != nullptr && juce::ComponentPeer::isValidPeer (target) ? target : peerAt (screen);
    if (p == nullptr)
        p = peer();
    if (p == nullptr)
        return;
    const auto pos = p->globalToLocal (screen);
    const auto mods = down ? juce::ModifierKeys (button) : juce::ModifierKeys();
    juce::ModifierKeys::currentModifiers = mods;
    if (juce::SystemStats::getEnvironmentVariable ("PD_SCENARIO_DEBUG", {}).isNotEmpty())
    {
        auto* hit = p->getComponent().getComponentAt (pos.toInt());
        log (juce::String (down ? "down " : "up ") + screen.toString() + " -> " + (hit != nullptr ? describe (*hit) : juce::String ("nothing")));
    }
    p->handleMouseEvent (sourceType(), pos, mods, down ? 1.0f : juce::MouseInputSource::defaultPressure,
                         juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, index);
}

void DeviceScenario::move (juce::Point<float> screen, int index)
{
    auto* p = peerAt (screen);
    if (p == nullptr)
        p = peer();
    if (p == nullptr)
        return;
    const auto mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
    juce::ModifierKeys::currentModifiers = mods;
    p->handleMouseEvent (sourceType(), p->globalToLocal (screen), mods, 1.0f, juce::MouseInputSource::defaultOrientation,
                         juce::Time::currentTimeMillis(), {}, index);
}

void DeviceScenario::tapAt (juce::Point<float> pos)
{
    touch (pos, true);
    steps_.push_front ({ 80, [this, pos] { touch (pos, false); }, {}, 0, "touch" });
}

/** 밀어서 보는 목록 안에 있으면 보이는 곳으로 (작은 화면에서는 메뉴 아래쪽이 가려진다. 쓰는 사람도 밀어서 본다). */
static void bringIntoView (juce::Component& c)
{
    for (auto* p = c.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (auto* v = dynamic_cast<juce::Viewport*> (p); v != nullptr && v->getViewedComponent() != nullptr)
        {
            auto& content = *v->getViewedComponent();
            const auto at = content.getLocalArea (&c, c.getLocalBounds()).getCentreY() - v->getViewHeight() / 2;
            v->setViewPosition (v->getViewPositionX(), juce::jlimit (0, juce::jmax (0, content.getHeight() - v->getViewHeight()), at));
            return;
        }
}

void DeviceScenario::tapOn (juce::Component& c)
{
    bringIntoView (c);
    // 그 부품이 있는 창으로 (알림 창처럼 따로 뜬 창도)
    const auto pos = toPeer (c, c.getLocalBounds().getCentre().toFloat());
    auto* target = c.getPeer();
    // 그 자리를 다른 것이 덮고 있으면 손가락은 그것을 누른다 (까닭을 찾을 수 있게 적어 둔다)
    if (auto* window = c.getTopLevelComponent())
        if (auto* hit = window->getComponentAt (window->getLocalPoint (&c, c.getLocalBounds().getCentre())); hit != &c && hit != nullptr && ! c.isParentOf (hit))
            log ("  something covers what is tapped: " + juce::String (typeid (*hit).name()) + " " + hit->getTitle() + " " + window->getLocalArea (hit, hit->getLocalBounds()).toString()
                 + " over " + juce::String (typeid (c).name()) + " " + c.getTitle() + " " + window->getLocalArea (&c, c.getLocalBounds()).toString());
    send (pos, true, 0, juce::ModifierKeys::leftButtonModifier, target);
    steps_.push_front ({ 80, [this, pos, target] { send (pos, false, 0, juce::ModifierKeys::leftButtonModifier, target); }, {}, 0, "touch" });
}

void DeviceScenario::pressOn (juce::Component& c, int ms)
{
    bringIntoView (c);
    const auto pos = toPeer (c, c.getLocalBounds().getCentre().toFloat());
    touch (pos, true);
    steps_.push_front ({ ms, [this, pos] { touch (pos, false); }, {}, 0, "touch" });
    steps_.push_front ({ ms / 2, [this, pos] { move (pos.translated (1.0f, 0.0f)); }, {}, 0, "touch" });
}

void DeviceScenario::holdAt (juce::Point<float> pos)
{
#if JUCE_ANDROID
    // 진짜 손가락처럼 누르는 동안 조금씩 떨린다 (가만히 누른 흉내로는 손끝 아래 메뉴가 떨림에 닫히는 문제를 못 잡았다)
    touch (pos, true);
    static const float wobble[][2] = { { 1.5f, -1.0f }, { 3.0f, 0.5f }, { 2.0f, 2.5f }, { -1.0f, 3.5f }, { -3.0f, 1.0f },
                                       { -2.0f, -2.5f }, { 2.5f, -4.0f }, { 5.5f, -2.0f }, { 6.5f, 3.0f } };
    std::vector<Step> seq;
    for (const auto& w : wobble)
        seq.push_back ({ 80, [this, pos, dx = w[0], dy = w[1]] { move (pos.translated (dx, dy)); }, {}, 0, "touch" });
    seq.push_back ({ 60, [this, pos] { touch (pos.translated (6.5f, 3.0f), false); }, {}, 0, "touch" });
    for (auto it = seq.rbegin(); it != seq.rend(); ++it)
        steps_.push_front (*it);
#else
    // PC 는 길게 누르기 대신 오른쪽 클릭이 같은 메뉴를 연다
    send (pos, true, 0, juce::ModifierKeys::rightButtonModifier);
    steps_.push_front ({ 80, [this, pos] { send (pos, false, 0, juce::ModifierKeys::rightButtonModifier); }, {}, 0, "touch" });
#endif
}

void DeviceScenario::dragAt (juce::Point<float> from, juce::Point<float> to, int ms)
{
    touch (from, true);
    std::vector<Step> seq;
    constexpr int parts = 12;
    for (int i = 1; i <= parts; ++i)
        seq.push_back ({ ms / parts, [this, from, to, i] { move (from + (to - from) * ((float) i / (float) parts)); }, {}, 0, "touch" });
    seq.push_back ({ 0, [this, to] { touch (to, false); }, {}, 0, "touch" });
    for (auto it = seq.rbegin(); it != seq.rend(); ++it)
        steps_.push_front (*it);
}

AddTrackPage* DeviceScenario::addTrackPage() const
{
    auto* sheet = dynamic_cast<ui::Sheet*> (main_.overlay());
    return sheet != nullptr ? dynamic_cast<AddTrackPage*> (sheet->content()) : nullptr;
}

void DeviceScenario::openAddTrack (const juce::String& what, std::function<void (AddTrackPage&)> choose)
{
    then (600, [this]
    {
        tracksBefore_ = session_.tracks().size();
        menus_ = 0;
        if (main_.isMaximized()) // 눕힌 휴대폰에서는 피아노 롤이 트랙을 다 덮는다: 손잡이를 톡 해서 나눠 보는 것과 같다
            main_.toggleMaximized();
        auto& add = main_.tracksArea().addButton();
        if (! add.isShowing())
            log ("+ is not showing: " + add.getScreenBounds().toString() + ", overlay " + juce::String (main_.overlay() != nullptr ? "open" : "none"));
        tapOn (add);
        lastPoll_ = juce::Time::getMillisecondCounterHiRes();
    });
    // 앞의 화면이 아직 닫히는 중이면 톡이 그쪽으로 간다: 1초 뒤에 다시 (쓰는 사람도 다시 누른다)
    waitUntil ("add-track sheet", 3500, [this]
    {
        if (addTrackPage() != nullptr)
            return true;
        if (const auto now = juce::Time::getMillisecondCounterHiRes(); now - lastPoll_ > 1000.0)
        {
            lastPoll_ = now;
            log ("the sheet did not open, tapping + again");
            tapOn (main_.tracksArea().addButton());
        }
        return false;
    });
    then (600, [this, what, choose = std::move (choose)]
    {
        auto* page = addTrackPage();
        check (page != nullptr, "+ opens the new-track sheet (" + what + ")");
        if (page != nullptr)
            choose (*page);
    });
}

juce::Component* DeviceScenario::findByTitle (const juce::String& text, bool exact) const
{
    juce::Component* found = nullptr;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        if (found != nullptr || ! c.isShowing())
            return;
        juce::String title;
        if (auto* h = c.getAccessibilityHandler())
            title = h->getTitle();
        if (title.isEmpty())
            if (auto* b = dynamic_cast<juce::Button*> (&c))
                title = b->getButtonText();
        if (title.isNotEmpty() && (exact ? title == text : title.contains (text)))
        {
            found = &c;
            return;
        }
        for (auto* child : c.getChildren())
            walk (*child);
    };
    walk (top());
    // 창 밖에 뜬 메뉴 (데스크톱)
    for (int i = 0; found == nullptr && i < juce::Desktop::getInstance().getNumComponents(); ++i)
        if (auto* d = juce::Desktop::getInstance().getComponent (i); d != &top())
            walk (*d);
    return found;
}

juce::Component* DeviceScenario::findByTooltip (const juce::String& prefix) const
{
    juce::Component* found = nullptr;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        if (found != nullptr || ! c.isShowing())
            return;
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*> (&c); tip != nullptr && tip->getTooltip().startsWith (prefix))
        {
            found = &c;
            return;
        }
        for (auto* child : c.getChildren())
            walk (*child);
    };
    walk (top());
    return found;
}

juce::AlertWindow* DeviceScenario::visibleAlert() const
{
    for (int i = juce::Desktop::getInstance().getNumComponents(); --i >= 0;)
        if (auto* a = dynamic_cast<juce::AlertWindow*> (juce::Desktop::getInstance().getComponent (i)); a != nullptr && a->isShowing())
            return a;
    juce::AlertWindow* found = nullptr;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        if (found != nullptr || ! c.isShowing())
            return;
        if (auto* a = dynamic_cast<juce::AlertWindow*> (&c))
            found = a;
        for (auto* child : c.getChildren())
            walk (*child);
    };
    walk (top());
    return found;
}

void DeviceScenario::dismissAlert (juce::AlertWindow& alert)
{
    juce::TextButton* pick = nullptr;
    for (auto* child : alert.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->isShowing())
            if (pick == nullptr || b->getButtonText() == "OK" || b->getButtonText() == juce::String::fromUTF8 ("나중에"))
                pick = b;
    log ("notice \"" + alert.getName() + "\"" + (pick != nullptr ? " -> tap " + pick->getButtonText() : juce::String (" (no button)")));
    if (pick != nullptr)
    {
        const auto pos = pick->localPointToGlobal (pick->getLocalBounds().getCentre().toFloat());
        auto* target = pick->getPeer();
        send (pos, true, 0, juce::ModifierKeys::leftButtonModifier, target);
        steps_.push_front ({ 80, [this, pos, target] { send (pos, false, 0, juce::ModifierKeys::leftButtonModifier, target); }, {}, 0, "touch" });
    }
}

bool DeviceScenario::invokeMenuItem (const juce::String& text)
{
    std::function<bool (const juce::PopupMenu&)> walk = [&] (const juce::PopupMenu& m)
    {
        for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
        {
            auto& item = it.getItem();
            if (item.subMenu != nullptr && walk (*item.subMenu))
                return true;
            if (item.text.startsWith (text) && item.isEnabled && item.action != nullptr)
            {
                item.action();
                return true;
            }
        }
        return false;
    };
    return walk (lastMenu_);
}

//==============================================================================
void DeviceScenario::check (bool ok, const juce::String& what)
{
    (ok ? ok_ : failed_)++;
    log ((ok ? "[ok]   " : "[FAIL] ") + what);
}

void DeviceScenario::log (const juce::String& line)
{
    report_.add (line);
    juce::Logger::writeToLog (tag + ": " + line);
}

void DeviceScenario::snap (const juce::String& name)
{
    // 메인 화면은 OpenGL 로 그려서 통째로 찍으면 비어 나온다: 자식 부품을 하나씩 찍어 겹친다. 따로 뜬 창(알림 · 메뉴)도 그 자리에.
    auto& t = top();
    juce::Image image (juce::Image::RGB, juce::jmax (1, t.getWidth()), juce::jmax (1, t.getHeight()), true);
    {
        juce::Graphics g (image);
        g.fillAll (theme::background);
        std::function<void (juce::Component&, juce::Point<int>)> drawRoot = [&] (juce::Component& c, juce::Point<int> origin)
        {
            for (auto* child : c.getChildren())
            {
                if (! child->isVisible())
                    continue;
                if (juce::OpenGLContext::getContextAttachedTo (*child) != nullptr || child->getCachedComponentImage() != nullptr)
                {
                    juce::Graphics::ScopedSaveState save (g);
                    g.setOrigin (origin + child->getPosition());
                    g.reduceClipRegion (child->getLocalBounds());
                    child->paint (g);
                    drawRoot (*child, {}); // 원점을 이미 옮겼다
                }
                else
                    g.drawImageAt (child->createComponentSnapshot (child->getLocalBounds(), true, 1.0f), origin.x + child->getX(), origin.y + child->getY());
            }
        };
        drawRoot (t, {});
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
            if (auto* d = juce::Desktop::getInstance().getComponent (i); d != nullptr && d != &t && d->isShowing())
                g.drawImageAt (d->createComponentSnapshot (d->getLocalBounds(), true, 1.0f), d->getScreenX() - t.getScreenX(), d->getScreenY() - t.getScreenY());
    }
    const auto file = out_.getChildFile (name + ".png");
    file.deleteFile();
    juce::FileOutputStream out (file);
    if (out.openedOk())
        juce::PNGImageFormat().writeImageToStream (image, out);
    log ("screenshot " + file.getFileName());
}

double DeviceScenario::mmPerPixel() const
{
    // JUCE 논리 픽셀 → 실제 mm (Display::dpi 는 물리 화소 기준, scale 은 논리 1px 의 물리 화소 수)
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay(); d != nullptr && d->dpi > 1.0)
        return 25.4 * d->scale / d->dpi;
    return 25.4 / 160.0;
}

juce::int64 DeviceScenario::peakMemoryKb()
{
    const auto status = juce::File ("/proc/self/status").loadFileAsString();
    for (auto line : juce::StringArray::fromLines (status))
        if (line.startsWith ("VmHWM:"))
            return line.fromFirstOccurrenceOf (":", false, false).trim().getLargeIntValue();
    return 0;
}

/** 지금 화면에서 누를 수 있는 것들의 크기 (mm). 7mm(약 44dp) 보다 작은 것을 적는다. */
void DeviceScenario::auditTouchTargets (const juce::String& screen)
{
    const auto mm = mmPerPixel();
    int total = 0;
    juce::StringArray small;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        if (! c.isShowing())
            return;
        const auto interactive = (dynamic_cast<juce::Button*> (&c) != nullptr || dynamic_cast<juce::Slider*> (&c) != nullptr
                                  || dynamic_cast<juce::ComboBox*> (&c) != nullptr || dynamic_cast<ui::Segmented*> (&c) != nullptr)
                                 && c.isEnabled() && ! c.getBounds().isEmpty();
        if (interactive)
        {
            ++total;
            // 실제로 손가락이 닿는 자리 (TouchMargin 이 있으면 그만큼 넓다)
            const auto touchArea = ui::TouchMargin::touchBoundsOf (c);
            auto w = (double) touchArea.getWidth() * mm, h = (double) touchArea.getHeight() * mm;
            if (auto* seg = dynamic_cast<ui::Segmented*> (&c))
                for (int i = 0; i < seg->numOptions(); ++i)
                    w = juce::jmin (w, (double) seg->cellAt ((float) i).getWidth() * mm);
            if (juce::jmin (w, h) < 6.8)
                small.add (describe (c) + " " + juce::String (w, 1) + "x" + juce::String (h, 1) + "mm");
        }
        for (auto* child : c.getChildren())
            walk (*child);
    };
    walk (top());
    log ("touch targets on " + screen + ": " + juce::String (total) + " controls, " + juce::String (small.size()) + " under 6.8 mm (about 44 dp)");
    for (auto& s : small)
        log ("  small: " + s);
}

//==============================================================================
void DeviceScenario::build()
{
    // 0. 기기 · 화면 · 오디오 정보
    then (500, [this]
    {
        const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        log ("device " + juce::SystemStats::getDeviceManufacturer() + " " + juce::SystemStats::getDeviceDescription() + ", " + juce::SystemStats::getOperatingSystemName()
             + ", cores " + juce::String (juce::SystemStats::getNumCpus()) + ", RAM " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB");
        if (d != nullptr)
            log ("screen " + d->logicalBounds.toString() + " logical, scale " + juce::String (d->scale, 2) + ", dpi " + juce::String (juce::roundToInt (d->dpi)) + ", window "
                 + top().getBounds().toString() + " = " + juce::String (juce::roundToInt (top().getWidth() * mmPerPixel())) + "x"
                 + juce::String (juce::roundToInt (top().getHeight() * mmPerPixel())) + " mm");
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
        {
            log ("audio " + dev->getTypeName() + " / " + dev->getName() + ", " + juce::String (juce::roundToInt (dev->getCurrentSampleRate())) + " Hz, buffer "
                 + juce::String (dev->getCurrentBufferSizeSamples()) + ", output latency " + juce::String (session_.outputLatencyMs(), 1) + " ms");
            xruns0_ = dev->getXRunCount();
        }
        else
            check (false, "an audio output device is open");
        check (peer() != nullptr, "the app window is on screen");
        // 첫 화면 (켜면 보이는 프로젝트 목록)
        main_.showHome();
    });
    then (700, [this]
    {
        check (main_.homeShown(), "the home screen shows");
        snap ("00-home");
        auditTouchTargets ("home");
        if (auto* h = main_.home())
            tapOn (h->continueCard().openButton()); // 손가락으로 '이어서 하기'
    });
    then (600, [this]
    {
        check (! main_.homeShown(), "'이어서 하기' opens the work screen");
        if (main_.homeShown())
            main_.closeHome();
        snap ("01-start");
        auditTouchTargets ("start");
    });

    // 1. 재생 5초: 재생 위치가 실제 시간만큼 가고, 마스터에 소리가 나오고, 끊김(xrun)이 없는지
    then (300, [this]
    {
        if (session_.isPlaying())
            session_.togglePlay();
        session_.seek (0.0);
        // 처음 켠 앱의 곡은 비어 있다: 들을 음을 넣는다
        for (auto* t : session_.tracks())
            for (auto* c : t->getClips())
                if (auto* m = dynamic_cast<te::MidiClip*> (c); m != nullptr && m->getSequence().getNumNotes() == 0)
                    for (int i = 0; i < 8; ++i)
                        m->getSequence().addNote (60 + i * 2, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.9), 100, 0, nullptr);
        if (auto* play = findByTooltip (juce::String::fromUTF8 ("재생")))
        {
            log ("tap play (" + describe (*play) + ")");
            tapOn (*play);
        }
        else
        {
            log ("no play button found, using the action");
            main_.perform (Action::togglePlay);
        }
        t0_ = juce::Time::getMillisecondCounterHiRes();
        beat0_ = session_.positionBeats();
        peak_ = -100.0f;
    });
    waitUntil ("playback", 5000, [this]
    {
        peak_ = juce::jmax (peak_, session_.takePeakDb (nullptr));
        if (juce::Time::getMillisecondCounterHiRes() - t0_ > 2500.0 && juce::Time::getMillisecondCounterHiRes() - t0_ < 2700.0)
            snap ("02-playing");
        return false;
    });
    then (0, [this]
    {
        const auto seconds = (juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0;
        const auto beats = session_.positionBeats() - beat0_;
        const auto expected = seconds * session_.bpm() / 60.0;
        check (session_.isPlaying(), "the play button starts playback");
        check (std::abs (beats - expected) < expected * 0.1 + 0.5,
               "the playhead moves in real time (" + juce::String (beats, 2) + " beats in " + juce::String (seconds, 1) + " s, expected " + juce::String (expected, 2) + ")");
        check (peak_ > -60.0f, "sound reaches the master output (peak " + juce::String (peak_, 1) + " dB)");
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            check (dev->getXRunCount() - xruns0_ <= 2, "no audio dropouts while playing (" + juce::String (dev->getXRunCount() - xruns0_) + " xruns)");
        main_.perform (Action::togglePlay);
    });

    // 2. + 단추 → "트랙 추가" 창 → 밴드 → Pulse Band 드러머 (손가락으로)
    openAddTrack ("usability", [this] (AddTrackPage& page)
    {
        snap ("03-add-menu");
        auditTouchTargets ("add track");
        check (page.numRows() >= 6, "the sheet starts with sounds to pick (" + juce::String (page.numRows()) + ")");
        tapOn (*page.tile (3));
    });
    waitUntil ("band menu", 3000, [this] { return menus_ >= 1; });
    then (700, [this]
    {
        if (auto* item = findByTitle (juce::String::fromUTF8 ("Pulse Band 드러머")))
        {
            check (true, "the band tile lists the drummer");
            pressOn (*item, 120);
        }
        else
        {
            check (false, "the band tile lists the drummer (going on through the menu itself)");
            ui::dismissAllMenus();
            invokeMenuItem (juce::String::fromUTF8 ("Pulse Band 드러머"));
        }
    });
    waitUntil ("player sheet", 4000, [this] { return dynamic_cast<ui::Sheet*> (main_.overlay()) != nullptr; });
    then (800, [this]
    {
        check (session_.tracks().size() == tracksBefore_ + 1, "picking Band Drums adds a track");
        auto* sheet = dynamic_cast<ui::Sheet*> (main_.overlay());
        auto* page = sheet != nullptr ? dynamic_cast<SessionPlayerPage*> (sheet->content()) : nullptr;
        check (page != nullptr, "the player sheet opens");
        snap ("05-player-sheet");
        auditTouchTargets ("player sheet");
        if (page != nullptr)
        {
            auto& slider = page->complexitySlider();
            sliderBefore_ = slider.getValue();
            dragAt (toPeer (slider, { slider.getWidth() * 0.5f, slider.getHeight() * 0.5f }), toPeer (slider, { slider.getWidth() * 0.9f, slider.getHeight() * 0.5f }), 400);
        }
    });
    then (600, [this]
    {
        auto* sheet = dynamic_cast<ui::Sheet*> (main_.overlay());
        if (auto* page = sheet != nullptr ? dynamic_cast<SessionPlayerPage*> (sheet->content()) : nullptr)
            check (page->complexitySlider().getValue() > sliderBefore_ + 0.1, "dragging the complexity slider with a finger moves it ("
                                                                             + juce::String (sliderBefore_, 2) + " -> " + juce::String (page->complexitySlider().getValue(), 2) + ")");
        main_.backPressed();
    });

    // 3. 리전을 길게 → 메뉴
    then (800, [this]
    {
        auto& arrange = main_.arrange();
        te::Clip* clip = nullptr;
        int row = -1;
        const auto rows = session_.visibleTracks();
        for (int i = 0; i < rows.size() && clip == nullptr; ++i)
            if (auto* c = rows[i]->getClips().getFirst())
                clip = c, row = i;
        if (clip == nullptr)
        {
            check (false, "a region to hold");
            return;
        }
        arrange.setScrollBeatsForTest (juce::jmax (0.0, session_.clipStartBeat (*clip) - 1.0));
        arrange.scrollToTrackForTest (row);
        arrange.finishMotionForTest();
        menus_ = 0;
        const auto p = arrange.pointFor (session_.clipStartBeat (*clip) + juce::jmin (1.0, session_.clipLengthBeats (*clip) * 0.5), row);
        holdAt (toPeer (arrange, p));
    });
    then (700, [this]
    {
        check (menus_ == 1, "holding a region with a finger opens its menu");
        snap ("06-region-menu");
        ui::dismissAllMenus();
    });

    // 3b. 작은 단추 바로 바깥을 눌러도 (손가락 자리) 그 단추가 눌린다: 첫 트랙의 M 왼쪽 5px (위는 헤더 밖, 아래는 볼륨 슬라이더가 바로 붙어 있다)
    then (300, [this]
    {
        // 맨 위 트랙이 다 보이게, 트랙 머리는 펼쳐서 (접혀 있으면 M 이 없다)
        main_.arrange().setHeadersFolded (false);
        main_.arrange().scrollToTrackForTest (0);
        main_.arrange().finishMotionForTest();
    });
    then (700, [this]
    {
        // 화면에 M 이 보이는 첫 트랙
        auto& arrange = main_.arrange();
        TrackHeader* header = nullptr;
        for (int i = 0; i < session_.visibleTracks().size() && header == nullptr; ++i)
            if (auto* h = arrange.header (i); h != nullptr && h->muteButton().isShowing() && h->getParentComponent() != nullptr
                                              && h->getParentComponent()->getScreenBounds().contains (h->muteButton().getScreenBounds().expanded (8)))
                header = h, marginRow_ = i;
        if (header == nullptr)
        {
            for (int i = 0; i < arrange.numHeaders(); ++i)
                if (auto* h = arrange.header (i))
                    log ("  header " + juce::String (i) + " showing " + juce::String ((int) h->isShowing()) + " mute " + juce::String ((int) h->muteButton().isShowing())
                         + " " + h->muteButton().getScreenBounds().toString() + " parent " + (h->getParentComponent() != nullptr ? h->getParentComponent()->getScreenBounds().toString() : juce::String()));
            return check (false, "a track header with its M button on screen");
        }
        auto& mute = header->muteButton();
        auto* track = session_.visibleTracks()[marginRow_];
        muteBefore_ = track != nullptr && track->isMuted (false);
        tapAt (toPeer (mute, { -5.0f, mute.getHeight() * 0.5f }));
    });
    then (400, [this]
    {
        auto* track = session_.visibleTracks()[marginRow_];
        const auto now = track != nullptr && track->isMuted (false);
        check (now != muteBefore_, "tapping just left of a small M button still toggles it (finger margin)");
        if (now != muteBefore_)
            if (auto* header = main_.arrange().header (marginRow_))
                tapOn (header->muteButton()); // 되돌린다
    });

    handleSteps();

    // 4. 두 손가락 벌려 확대
    then (500, [this]
    {
        // 두 손가락 모두 마디가 있는 자리에 (세운 작은 폰에서는 화면 한가운데에서 벌리면 한 손가락이 트랙 이름 위였다)
        auto& arrange = main_.arrange();
        const auto lanes = arrange.pointFor (arrange.scrollBeats(), 0).x;
        pinchCentre_ = toPeer (arrange, { (lanes + (float) arrange.getWidth()) * 0.5f, (float) arrange.getHeight() * 0.5f });
        zoomBefore_ = arrange.pixelsPerBeat();
        touch (pinchCentre_.translated (-60.0f, 0.0f), true, 0);
        touch (pinchCentre_.translated (60.0f, 0.0f), true, 1);
    });
    for (int i = 1; i <= 10; ++i)
        then (30, [this, i]
        {
            move (pinchCentre_.translated (-60.0f - 12.0f * (float) i, 0.0f), 0);
            move (pinchCentre_.translated (60.0f + 12.0f * (float) i, 0.0f), 1);
        });
    then (100, [this]
    {
        touch (pinchCentre_.translated (-180.0f, 0.0f), false, 0);
        touch (pinchCentre_.translated (180.0f, 0.0f), false, 1);
    });
    then (400, [this]
    {
        const auto after = main_.arrange().pixelsPerBeat();
       #if ! JUCE_ANDROID
        return log ("(two-finger zoom only on a touch screen)");
       #endif
        check (after > zoomBefore_ * 1.3, "spreading two fingers zooms in (" + juce::String (zoomBefore_, 1) + " -> " + juce::String (after, 1) + " px/beat)");
        snap ("07-zoomed");
    });

    // 5. 오디오 녹음 3초 (권한 · 입력 장치 · 녹음된 리전)
    then (600, [this]
    {
        log (juce::String ("mic permission ") + (juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio) ? "granted" : "NOT granted"));
        auto* t = session_.addAudioTrack();
        if (t != nullptr)
            session_.select (t, nullptr);
        tracksBefore_ = t != nullptr ? t->getClips().size() : 0;
        session_.seek (0.0);
        if (auto* rec = findByTooltip (juce::String::fromUTF8 ("녹음")))
            tapOn (*rec);
        else
            main_.perform (Action::toggleRecord);
    });
    then (4500, [this] { snap ("08-recording"); });
    then (500, [this]
    {
        check (session_.isRecording(), "the record button starts recording");
        main_.perform (Action::toggleRecord);
    });
    then (1500, [this]
    {
        auto* t = session_.selectedTrack();
        const auto clips = t != nullptr ? t->getClips().size() : 0;
        check (clips > tracksBefore_, "recording leaves an audio region (" + juce::String (clips) + ")");
    });

    // 6. Stem Separator: 30초 곡을 넣고, 리전을 길게 → Stem Separator → 나누기 → 끝날 때까지
    then (300, [this]
    {
        const auto song = out_.getChildFile ("scenario-song.wav");
        if (songThread_.joinable())
            songThread_.join(); // 시작할 때 뒤에서 만들어 둔 것 (보통은 이미 끝났다)
        juce::FileInputStream in (song);
        session_.seek (0.0);
        auto* clip = session_.importAudio (in, "Scenario Song.wav", 0.0, nullptr);
        check (clip != nullptr, "a 30 s song is imported");
        if (clip == nullptr)
            return;
        songClip_ = clip->itemID;
        tracksBefore_ = session_.tracks().size();
        auto& arrange = main_.arrange();
        const auto row = session_.visibleTracks().indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
        arrange.setScrollBeatsForTest (0.0);
        arrange.trackAdded(); // 파일을 가져올 때처럼: 줄을 만들고, 알림이 뜰 자리를 비우고 보여 준다
        arrange.scrollToTrackForTest (row);
        arrange.finishMotionForTest();
        menus_ = 0;
        holdAt (toPeer (arrange, arrange.pointFor (2.0, row)));
    });
    then (700, [this]
    {
        check (menus_ == 1, "holding the song region opens its menu");
        if (auto* item = findByTitle ("Stem Separator"))
            pressOn (*item, 200);
        else
            check (false, "the menu shows Stem Separator");
    });
    then (1000, [this]
    {
        auto* sheet = dynamic_cast<ui::Sheet*> (main_.overlay());
        auto* page = sheet != nullptr ? dynamic_cast<StemSplitPage*> (sheet->content()) : nullptr;
        check (page != nullptr && page->splitButton().isEnabled(), "the Stem Separator sheet opens and can split");
        snap ("09-stem-sheet");
        auditTouchTargets ("stem sheet");
        if (page != nullptr)
            tapOn (page->splitButton());
        t0_ = juce::Time::getMillisecondCounterHiRes();
    });
    then (8000, [this] { snap ("10-stem-progress"); });
    waitUntil ("stem split", 300000, [this] { return session_.stemSplitProgress() < 0.0f; });
    then (1500, [this]
    {
        const auto seconds = (juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0 - 1.5;
        check (session_.tracks().size() == tracksBefore_ + 4,
               "30 s of audio splits into four tracks (" + juce::String (seconds, 1) + " s, peak memory " + juce::String (peakMemoryKb() / 1024) + " MB)");
        // 새 트랙들이 화면에 보이는지 (아래에 숨어 있으면 사용자가 못 찾는다)
        auto& arrange = main_.arrange();
        const auto rows = session_.visibleTracks();
        int shown = 0;
        for (const auto& id : session_.lastStemTracks())
            for (int i = 0; i < rows.size(); ++i)
                if (rows[i]->itemID == id)
                {
                    const auto y = arrange.pointFor (0.0, i).y;
                    shown += y > 30.0f && y < (float) arrange.getHeight() ? 1 : 0;
                }
        const auto rowHeight = juce::jmax (1.0f, arrange.pointFor (0.0, 1).y - arrange.pointFor (0.0, 0).y);
        const auto fit = juce::jlimit (1, 4, (int) ((arrange.getHeight() - 30.0f) / rowHeight));
        check (shown >= fit, "the new stem tracks are scrolled into view (" + juce::String (shown) + " of 4 on screen, room for " + juce::String (fit) + ")");
        snap ("11-stems-done");
        main_.perform (Action::undo);
    });
    then (800, [this]
    {
        check (session_.tracks().size() == tracksBefore_, "one undo removes the stems");
        log ("peak memory " + juce::String (peakMemoryKb() / 1024) + " MB");
    });

    // 7. 트랙 머리를 길게 (M 단추 둘레 터치 자리 위에서) → 트랙 메뉴 (삭제 포함)
    then (500, [this]
    {
        auto& arrange = main_.arrange();
        arrange.setHeadersFolded (false);
        arrange.scrollToTrackForTest (0);
        arrange.finishMotionForTest();
    });
    then (600, [this]
    {
        auto& arrange = main_.arrange();
        TrackHeader* header = nullptr;
        for (int i = 0; i < arrange.numHeaders() && header == nullptr; ++i)
            if (auto* h = arrange.header (i); h != nullptr && h->muteButton().isShowing())
                header = h;
        if (header == nullptr)
            return check (false, "a track header to hold");
        menus_ = 0;
        menuText_.clear();
        // M 단추 왼쪽 5px: 단추의 터치 자리가 덮고 있는 곳 (톡은 M, 길게는 헤더)
        holdAt (toPeer (header->muteButton(), { -5.0f, header->muteButton().getHeight() * 0.5f }));
    });
    then (700, [this]
    {
        for (juce::PopupMenu::MenuItemIterator it (lastMenu_, true); it.next();)
            menuText_ << it.getItem().text << "\n";
        check (menus_ == 1 && menuText_.contains (juce::String::fromUTF8 ("트랙 삭제")),
               "holding a track header (even over a button's touch margin) opens the track menu with delete");
        snap ("12-track-menu");
        ui::dismissAllMenus();
    });

    // 8. 리전 합치기: 한 트랙의 MIDI 리전 둘 → 첫 리전을 길게 → 오른쪽 리전과 합치기
    then (500, [this]
    {
        auto* t = session_.addInstrumentTrack (InstrumentPreset::lead, "Join Test");
        if (t == nullptr)
            return check (false, "a track for joining");
        joinTrack_ = t->itemID;
        session_.createClip (*t, 0.0, 4.0);
        session_.createClip (*t, 8.0, 4.0);
        auto& arrange = main_.arrange();
        const auto row = session_.visibleTracks().indexOf (t);
        session_.seek (0.0); // 재생 중이면 화면이 재생 위치를 따라가서, 좁은 화면에서는 누를 자리가 밖으로 나갔다
        arrange.setScrollBeatsForTest (0.0);
        arrange.scrollToTrackForTest (row);
        arrange.finishMotionForTest();
    });
    then (600, [this]
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        if (t == nullptr)
            return;
        auto& arrange = main_.arrange();
        menus_ = 0;
        holdAt (toPeer (arrange, arrange.pointFor (2.0, session_.visibleTracks().indexOf (t))));
    });
    then (700, [this]
    {
        check (menus_ == 1, "holding a MIDI region opens its menu");
        snap ("13-join-menu");
        if (auto* item = findByTitle (juce::String::fromUTF8 ("오른쪽 리전과 합치기")))
            pressOn (*item, 200);
        else
        {
            check (false, "the region menu offers joining with the next region");
            ui::dismissAllMenus();
        }
    });
    then (800, [this]
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        const auto clips = t != nullptr ? t->getClips().size() : -1;
        const auto length = clips == 1 ? session_.clipLengthBeats (*t->getClips().getFirst()) : 0.0;
        check (clips == 1 && std::abs (length - 12.0) < 1.0e-3, "joining leaves one region over both (" + juce::String (clips) + " regions, "
                                                                     + juce::String (length, 2) + " beats)");
    });

    // 8b. 4OSC 신스 화면 (Pulse 가 그린 화면): 타일의 '화면' 을 손가락으로 → 쪽마다 찍는다
    then (500, [this]
    {
        for (auto* t : session_.tracks())
            if (dynamic_cast<te::FourOscPlugin*> (session_.instrumentOf (*t)) != nullptr)
            {
                session_.select (t, nullptr);
                break;
            }
        main_.showSide (MainComponent::Side::none);
        main_.showPanel (MainComponent::Panel::plugins);
    });
    then (800, [this]
    {
        auto* tile = main_.pluginsArea().tile (0);
        check (tile != nullptr && tile->nativeButton().isShowing(), "the 4OSC tile shows a button for its screen");
        if (tile != nullptr && tile->nativeButton().isShowing())
            tapOn (tile->nativeButton());
    });
    then (1200, [this]
    {
        auto* d = main_.pluginsArea().detail();
        auto* screen = d != nullptr ? d->fourOscScreen() : nullptr;
        check (screen != nullptr && main_.isMaximized(), "4OSC's synth screen opens big");
        snap ("13b-4osc");
        auditTouchTargets ("4osc screen");
    });
    for (int page = 1; page < 4; ++page)
    {
        then (300, [this, page]
        {
            auto* d = main_.pluginsArea().detail();
            if (auto* screen = d != nullptr ? d->fourOscScreen() : nullptr)
                screen->showPage (page);
        });
        then (500, [this, page] { snap ("13b-4osc-page" + juce::String (page + 1)); });
    }
    then (800, [this]
    {
        main_.backPressed();
        if (main_.isMaximized())
            main_.toggleMaximized();
    });

    // 9. VitaRM 자체 화면: 아래 칸 · 브라우저를 열었을 때 · 크게 (화면 녹화로 실제 모습을 본다) (공개판에만 있다)
    if (edition::gplParts)
    {
        then (500, [this]
        {
            auto* t = session_.addBuiltInTrack ("vial");
            check (t != nullptr, "a VitaRM track is added");
            if (t != nullptr)
                session_.select (t, nullptr);
            main_.showSide (MainComponent::Side::none);
            main_.showPanel (MainComponent::Panel::plugins);
        });
        then (800, [this]
        {
            if (auto* tile = main_.pluginsArea().tile (0))
            {
                log ("VIDEO-MARK vitarm-open");
                tile->nativeButton().onClick();
            }
            else
                check (false, "the VitaRM tile is shown");
        });
        then (3500, [this]
        {
            auto* d = main_.pluginsArea().detail();
            check (d != nullptr && d->nativeHolder() != nullptr, "VitaRM's own screen opens");
            // 작은 화면에서는 위 막대까지 덮고 혼자 쓴다 (soloPlugin)
            check (main_.pluginHasWholeWindow() || (main_.isMaximized() && main_.arrange().getHeight() < 40), "a plug-in's own screen opens full size over the tracks");
            if (d != nullptr && d->nativeHolder() != nullptr)
                log ("vitarm holder " + d->nativeHolder()->getScreenBounds().toString() + " " + touchdiag::describe (&d->nativeHolder()->editor()) + " "
                     + touchdiag::describeGL (d->nativeHolder()->editor()));
            snap ("14-vitarm");
            // 손가락으로 노브 하나를 위로 끌어 값이 바뀌는지 (소리만 나고 화면 조작이 안 되던 문제)
            vitKnob_ = nullptr;
            if (d != nullptr && d->nativeHolder() != nullptr)
            {
                std::function<void (juce::Component&)> find = [&] (juce::Component& c)
                {
                    for (auto* child : c.getChildren())
                    {
                        if (vitKnob_ != nullptr)
                            return;
                        if (! child->isShowing())
                            continue;
                        if (auto* sl = dynamic_cast<juce::Slider*> (child); sl != nullptr && sl->isRotary() && sl->isEnabled()
                                                                             && sl->getScreenBounds().getWidth() >= 24
                                                                             && d->nativeHolder()->getScreenBounds().contains (sl->getScreenBounds().getCentre()))
                            vitKnob_ = sl;
                        else
                            find (*child);
                    }
                };
                find (d->nativeHolder()->editor());
            }
            check (vitKnob_ != nullptr, "VitaRM shows a knob a finger can reach");
            if (vitKnob_ != nullptr)
            {
                vitKnobValue_ = vitKnob_->getValue();
                const auto at = toPeer (*vitKnob_, vitKnob_->getLocalBounds().getCentre().toFloat());
                log ("vitarm knob " + vitKnob_->getName() + " at " + at.toString() + " value " + juce::String (vitKnobValue_, 4));
                touch (at, true);
                std::vector<Step> seq;
                // 끝까지 올라간 노브는 아래로 (위로 끌면 값이 그대로라)
                const auto mid = (vitKnob_->getMinimum() + vitKnob_->getMaximum()) * 0.5;
                const auto dir = vitKnobValue_ > mid ? 12.0f : -12.0f;
                for (int i = 1; i <= 8; ++i)
                    seq.push_back ({ 40, [this, at, i, dir] { move (at.translated (0.0f, dir * (float) i)); }, {}, 0, "touch" });
                seq.push_back ({ 40, [this, at, dir] { touch (at.translated (0.0f, dir * 8.0f), false); }, {}, 0, "touch" });
                for (auto it = seq.rbegin(); it != seq.rend(); ++it)
                    steps_.push_front (*it);
            }
        });
        then (600, [this]
        {
            if (vitKnob_ != nullptr)
                check (std::abs (vitKnob_->getValue() - vitKnobValue_) > 1.0e-4,
                       "dragging a VitaRM knob with a finger changes it (" + juce::String (vitKnobValue_, 4) + " -> " + juce::String (vitKnob_->getValue(), 4) + ")");
            log ("VIDEO-MARK vitarm-browser");
            main_.showSide (MainComponent::Side::browser);
        });
        then (3500, [this]
        {
            if (auto* d = main_.pluginsArea().detail(); d != nullptr && d->nativeHolder() != nullptr)
                log ("vitarm holder (browser) " + d->nativeHolder()->getScreenBounds().toString() + " " + touchdiag::describeGL (d->nativeHolder()->editor()));
            log ("VIDEO-MARK vitarm-smaller");
            main_.showSide (MainComponent::Side::none);
            if (auto* d = main_.pluginsArea().detail())
                d->maximizeButton().onClick();
        });
        then (3500, [this]
        {
            if (auto* d = main_.pluginsArea().detail(); d != nullptr && d->nativeHolder() != nullptr)
                log ("vitarm holder (smaller) " + d->nativeHolder()->getScreenBounds().toString() + " " + touchdiag::describeGL (d->nativeHolder()->editor()));
            log ("VIDEO-MARK vitarm-end");
            if (auto* d = main_.pluginsArea().detail())
                d->maximizeButton().onClick();
        });
    }

    // 9-2. Pulse Wave 의 화면: 뜨고, 손가락으로 노브를 끌면 값이 바뀌고, 폰에서도 노브가 손가락 크기인지
    then (500, [this]
    {
        auto* t = session_.addBuiltInTrack ("pulse-wave");
        check (t != nullptr, "a Pulse Wave track is added");
        if (t != nullptr)
            session_.select (t, nullptr);
        main_.showSide (MainComponent::Side::none);
        main_.showPanel (MainComponent::Panel::plugins);
    });
    then (800, [this]
    {
        if (auto* tile = main_.pluginsArea().tile (0))
            tile->nativeButton().onClick();
        else
            check (false, "the Pulse Wave tile is shown");
    });
    then (1500, [this]
    {
        auto* d = main_.pluginsArea().detail();
        auto* screen = d != nullptr ? d->waveScreen() : nullptr;
        check (screen != nullptr, "Pulse Wave's own screen opens");
        snap ("14-pulsewave");
        vitKnob_ = nullptr;
        if (screen == nullptr)
            return;
        screen->showPage (1);
        auto* k = screen->knobFor (wave::f1Cut);
        vitKnob_ = k != nullptr && k->isShowing() ? &k->slider() : nullptr;
        check (vitKnob_ != nullptr && vitKnob_->getWidth() * mmPerPixel() > 5.0, "its filter knob is on screen, big enough for a finger (" + juce::String (vitKnob_ != nullptr ? vitKnob_->getWidth() * mmPerPixel() : 0.0, 1) + " mm)");
        if (vitKnob_ == nullptr)
            return;
        vitKnob_->setValue (0.4, juce::sendNotificationSync);
        vitKnobValue_ = vitKnob_->getValue();
        const auto at = toPeer (*vitKnob_, vitKnob_->getLocalBounds().getCentre().toFloat());
        touch (at, true);
        std::vector<Step> seq;
        for (int i = 1; i <= 8; ++i)
            seq.push_back ({ 40, [this, at, i] { move (at.translated (0.0f, -10.0f * (float) i)); }, {}, 0, "touch" });
        seq.push_back ({ 40, [this, at] { touch (at.translated (0.0f, -80.0f), false); }, {}, 0, "touch" });
        for (auto it = seq.rbegin(); it != seq.rend(); ++it)
            steps_.push_front (*it);
    });
    then (600, [this]
    {
        if (vitKnob_ != nullptr)
            check (vitKnob_->getValue() > vitKnobValue_ + 0.02, "dragging it up opens the filter (" + juce::String (vitKnobValue_, 3) + " -> " + juce::String (vitKnob_->getValue(), 3) + ")");
        snap ("14-pulsewave-filter");
        vitKnob_ = nullptr;
        main_.pluginsArea().closeDetail();
        if (main_.isMaximized())
            main_.toggleMaximized();
    });

    // 10. Splice 에서 찾기. 브라우저에서 로그인을 마치면 이 주소로 앱이 불린다 (시작한 적 없는 로그인이므로 거절해야 맞다).
    //     게임 루프의 앱은 시험 도구의 작업 안에서 돌아서 시스템이 부르면 앱이 한 벌 더 뜬다. 그래서 주소만 넣어 본다. 시스템이 부르는 길은 adb 로:
    //     am start -a android.intent.action.VIEW -c android.intent.category.BROWSABLE -d 'com.pocketdaw.app:/splice?code=test&state=none'
    then (800, [this]
    {
        main_.pluginsArea().closeDetail();
        main_.showPanel (MainComponent::Panel::none);
        main_.showSide (MainComponent::Side::browser);
        main_.browser().showSplice();
    });
    then (1500, [this]
    {
        check (main_.browser().splicePane().search().isShowing() && main_.isRenderingWithGpu() == settings::gpuRendering(), "Splice opens with the search in the app, not a web page");
        snap ("15-splice-search");
        systeminfo::pretendShared (juce::String (splice::Catalog::appRedirect) + "?code=test&state=none");
    });
    then (2500, [this]
    {
        check (main_.snackbar().isVisible() && main_.snackbar().text().contains (juce::String::fromUTF8 ("이 앱에서 시작한 연결이 아니에요")) && main_.overlay() == nullptr,
               "the address a browser returns to after signing in is understood (" + main_.snackbar().text() + ")");
        snap ("15-splice-return");
    });

    then (300, [this] { main_.showSide (MainComponent::Side::none); });
    buildTempo();
}

} // namespace pd
