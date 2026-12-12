// 앱 자체 업데이트의 기기 쪽 (안드로이드: PocketUpdate.java를 JNI로)
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "Updater.h"
#include "Version.h"
#include "AppSettings.h"

namespace pd::updater
{

bool isNewer (const Info& info) { return compareVersions (info.version, appVersion) > 0; }

bool dueForAutoCheck()
{
    const auto last = settings::file().getValue ("updateCheckedAt", "0").getLargeIntValue();
    return juce::Time::currentTimeMillis() - last > 20LL * 60 * 60 * 1000; // 하루에 한 번쯤
}

void markChecked()
{
    settings::file().setValue ("updateCheckedAt", juce::String (juce::Time::currentTimeMillis()));
    settings::file().saveIfNeeded();
}

#if JUCE_ANDROID
namespace
{
    /** com.pocketdaw.app.PocketUpdate (메시지 스레드에서 부르면 앱 클래스 로더로 찾는다) */
    jclass updateClass (JNIEnv* env)
    {
        static jclass cls = nullptr;
        if (cls == nullptr)
        {
            if (auto local = env->FindClass ("com/pocketdaw/app/PocketUpdate"))
            {
                cls = (jclass) env->NewGlobalRef (local);
                env->DeleteLocalRef (local);
            }
            if (env->ExceptionCheck())
                env->ExceptionClear();
        }
        return cls;
    }

    bool clearException (JNIEnv* env)
    {
        if (! env->ExceptionCheck())
            return false;
        env->ExceptionClear();
        return true;
    }
}

bool canInstallHere() { auto* env = juce::getEnv(); return env != nullptr && updateClass (env) != nullptr; }

bool installAllowed()
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? updateClass (env) : nullptr;
    if (cls == nullptr)
        return false;
    auto m = env->GetStaticMethodID (cls, "canInstall", "(Landroid/content/Context;)Z");
    const auto ok = m != nullptr && env->CallStaticBooleanMethod (cls, m, juce::getAppContext().get());
    return ! clearException (env) && ok;
}

void openInstallPermissionSettings()
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? updateClass (env) : nullptr;
    if (cls == nullptr)
        return;
    if (auto m = env->GetStaticMethodID (cls, "openInstallSettings", "(Landroid/content/Context;)V"))
        env->CallStaticVoidMethod (cls, m, juce::getAppContext().get());
    clearException (env);
}

juce::String install (const juce::File& apk)
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? updateClass (env) : nullptr;
    if (cls == nullptr)
        return juce::String::fromUTF8 ("설치 기능을 찾지 못했어요");
    auto m = env->GetStaticMethodID (cls, "install", "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;");
    if (m == nullptr)
    {
        clearException (env);
        return juce::String::fromUTF8 ("설치 기능을 찾지 못했어요");
    }
    auto path = env->NewStringUTF (apk.getFullPathName().toRawUTF8());
    auto result = (jstring) env->CallStaticObjectMethod (cls, m, juce::getAppContext().get(), path);
    env->DeleteLocalRef (path);
    if (clearException (env) || result == nullptr)
        return juce::String::fromUTF8 ("설치를 시작하지 못했어요");
    const auto text = juce::juceString (result);
    env->DeleteLocalRef (result);
    return text;
}

juce::String lastInstallStatus()
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? updateClass (env) : nullptr;
    if (cls == nullptr)
        return {};
    auto f = env->GetStaticFieldID (cls, "lastStatus", "Ljava/lang/String;");
    if (f == nullptr)
    {
        clearException (env);
        return {};
    }
    auto s = (jstring) env->GetStaticObjectField (cls, f);
    const auto text = s != nullptr ? juce::juceString (s) : juce::String();
    if (s != nullptr)
        env->DeleteLocalRef (s);
    return text;
}
#else
bool canInstallHere() { return false; }
bool installAllowed() { return false; }
void openInstallPermissionSettings() {}
juce::String install (const juce::File&) { openReleasesPage(); return {}; }
juce::String lastInstallStatus() { return {}; }
#endif

} // namespace pd::updater
