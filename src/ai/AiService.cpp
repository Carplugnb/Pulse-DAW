#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "AiService.h"
#include <juce_events/juce_events.h>
#include <map>

namespace pd::ai::service
{

#if JUCE_ANDROID
template <typename Fn>
static bool withClass (Fn fn)
{
    static jclass cls = nullptr; // 메시지 스레드에서만 부른다
    auto* env = juce::getEnv();
    if (env == nullptr)
        return false;
    if (cls == nullptr)
    {
        if (const juce::LocalRef<jclass> c { env->FindClass ("com/pocketdaw/app/AiService") }; c != nullptr)
            cls = (jclass) env->NewGlobalRef (c.get());
        juce::jniCheckHasExceptionOccurredAndClear();
        if (cls == nullptr)
            return false;
    }
    const auto result = fn (env, cls);
    return ! juce::jniCheckHasExceptionOccurredAndClear() && result;
}

static bool ask (const char* method)
{
    return withClass ([method] (JNIEnv* env, jclass c)
    {
        const auto m = env->GetStaticMethodID (c, method, "(Landroid/content/Context;)Z");
        return m != nullptr && env->CallStaticBooleanMethod (c, m, juce::getAppContext().get());
    });
}

static bool start (const juce::String& title, const juce::String& off)
{
    return withClass ([&] (JNIEnv* env, jclass c)
    {
        const auto m = env->GetStaticMethodID (c, "start", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Z");
        return m != nullptr && env->CallStaticBooleanMethod (c, m, juce::getAppContext().get(), juce::javaString (title).get(), juce::javaString (off).get());
    });
}

void prepare()
{
    withClass ([] (JNIEnv* env, jclass c)
    {
        const auto activity = juce::getMainActivity();
        const auto m = env->GetStaticMethodID (c, "prepare", "(Landroid/app/Activity;)Z");
        return m != nullptr && activity != nullptr && env->CallStaticBooleanMethod (c, m, activity.get());
    });
}
#else
static bool ask (const char*) { return false; }
static bool start (const juce::String&, const juce::String&) { return false; }
void prepare() {}
#endif

void stayAwake (bool on) { ask (on ? "holdAwake" : "letSleep"); }

namespace
{
    struct Keeper : private juce::Timer
    {
        void look()
        {
            if (! away || reasons.empty())
            {
                stopTimer();
                if (std::exchange (running, false))
                    ask ("stop");
                shown = {};
                return;
            }
            if (! isTimerRunning())
                startTimer (1000);
            // 안드로이드는 앱이 뒤로 간 지 몇 초가 지나면 서비스를 시작하지 못하게 한다: 한 번 안 되면 다음에 뒤로 갈 때까지 그만둔다
            if (refused || juce::Time::getMillisecondCounterHiRes() - leftAt < 950.0)
                return;
            const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
            const auto title = reasons.count (Why::link) != 0 ? u8 ("AI 와 이어져 있어요") : reasons.count (Why::talk) != 0 ? u8 ("AI 가 곡을 만들고 있어요") : u8 ("로그인을 기다리고 있어요");
            if (running && title == shown)
                return;
            running = start (title, reasons.count (Why::link) != 0 ? u8 ("연결 끄기") : u8 ("그만하기"));
            refused = ! running;
            shown = title;
        }
        void timerCallback() override
        {
            if (running && ask ("takeOffAsked"))
            {
                running = false; // 서비스는 스스로 멈췄다
                const auto all = std::exchange (reasons, {});
                for (const auto& [why, off] : all)
                    if (off)
                        off();
            }
            look();
        }
        std::map<Why, std::function<void()>> reasons;
        bool away = false, running = false, refused = false;
        double leftAt = 0.0;
        juce::String shown;
    };
    Keeper& keeper()
    {
        static auto* k = new Keeper(); // 앱이 끝날 때 타이머가 먼저 사라지므로 지우지 않는다
        return *k;
    }
}

void want (Why w, std::function<void()> off)
{
    keeper().reasons[w] = std::move (off);
    keeper().look();
}

void enough (Why w)
{
    if (keeper().reasons.erase (w) > 0)
        keeper().look();
}

void setAway (bool away)
{
    auto& k = keeper();
    if (std::exchange (k.away, away) == away)
        return;
    k.refused = false;
    k.leftAt = juce::Time::getMillisecondCounterHiRes();
    k.look();
}

} // namespace pd::ai::service
