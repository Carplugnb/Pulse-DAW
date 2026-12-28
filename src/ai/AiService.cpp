#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "AiService.h"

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

void prepare()
{
    withClass ([] (JNIEnv* env, jclass c)
    {
        const auto activity = juce::getMainActivity();
        const auto m = env->GetStaticMethodID (c, "prepare", "(Landroid/app/Activity;)Z");
        return m != nullptr && activity != nullptr && env->CallStaticBooleanMethod (c, m, activity.get());
    });
}
bool start() { return ask ("start"); }
void stop() { ask ("stop"); }
bool takeOffAsked() { return ask ("takeOffAsked"); }
void stayAwake (bool on) { ask (on ? "holdAwake" : "letSleep"); }
#else
void prepare() {}
bool start() { return false; }
void stop() {}
bool takeOffAsked() { return false; }
void stayAwake (bool) {}
#endif

} // namespace pd::ai::service
