// 앱 자체 업데이트의 기기 쪽 (안드로이드: PocketUpdate.java를 JNI로)
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "Updater.h"
#include "Version.h"
#include "AppSettings.h"

namespace pd::updater
{

/** 지금 설치된 APK (안드로이드). 다른 곳에서는 없는 파일 */
static juce::File installedApk()
{
   #if JUCE_ANDROID
    auto* env = juce::getEnv();
    const auto context = juce::getAppContext();
    const juce::LocalRef<jclass> cls { env->GetObjectClass (context.get()) };
    if (auto m = env->GetMethodID (cls.get(), "getPackageCodePath", "()Ljava/lang/String;"))
    {
        const juce::LocalRef<jstring> path { (jstring) env->CallObjectMethod (context.get(), m) };
        if (! env->ExceptionCheck() && path != nullptr)
            return juce::File (juce::juceString (path.get()));
    }
    env->ExceptionClear();
   #endif
    return {};
}

void plan (Info& info)
{
    info.where.clear();
    if (info.sha256.length() == 64 && info.delta.isValid (info.size))
        info.where = locateParts (info.delta, installedApk());
}

bool receive (const Info& info, const juce::File& dest, const std::function<void (float)>& progress,
              const std::function<bool()>& shouldStop, juce::String& error)
{
    if (! info.where.empty())
    {
        int status = 0;
        const auto in = juce::URL (info.delta.url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                          .withConnectionTimeoutMs (20000)
                                                                          .withNumRedirectsToFollow (8)
                                                                          .withStatusCode (&status));
        if (in != nullptr && (status == 0 || status == 200)
            && assemble (info.delta, info.where, installedApk(), *in, dest, info.size, progress, shouldStop, error)
            && sha256Of (dest) == info.sha256)
            return true;
        dest.deleteFile();
        if (shouldStop && shouldStop())
            return false;
        juce::Logger::writeToLog ("PulseUpdate: delta failed (" + juce::String (status) + " " + error + "), downloading the whole APK");
        error.clear();
    }
    return download (info, dest, progress, shouldStop, error);
}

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

juce::String install (const juce::File& apk, const Channel& of)
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? updateClass (env) : nullptr;
    if (cls == nullptr)
        return juce::String::fromUTF8 ("설치 기능을 찾지 못했어요");
    auto m = env->GetStaticMethodID (cls, "install", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
    if (m == nullptr)
    {
        clearException (env);
        return juce::String::fromUTF8 ("설치 기능을 찾지 못했어요");
    }
    auto path = env->NewStringUTF (apk.getFullPathName().toRawUTF8());
    auto app = env->NewStringUTF (of.app);
    auto result = (jstring) env->CallStaticObjectMethod (cls, m, juce::getAppContext().get(), path, app);
    env->DeleteLocalRef (path);
    env->DeleteLocalRef (app);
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
static bool askAbout (const char* method, const Channel& of)
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? updateClass (env) : nullptr;
    if (cls == nullptr)
        return false;
    auto m = env->GetStaticMethodID (cls, method, "(Landroid/content/Context;Ljava/lang/String;)Z");
    if (m == nullptr)
        return ! clearException (env) && false;
    auto app = env->NewStringUTF (of.app);
    const auto yes = env->CallStaticBooleanMethod (cls, m, juce::getAppContext().get(), app) != 0;
    env->DeleteLocalRef (app);
    return ! clearException (env) && yes;
}
bool installed (const Channel& of) { return askAbout ("installed", of); }
bool open (const Channel& of) { return askAbout ("open", of); }
#else
bool canInstallHere() { return false; }
bool installAllowed() { return false; }
void openInstallPermissionSettings() {}
juce::String install (const juce::File&, const Channel& of) { openReleasesPage (of); return {}; }
juce::String lastInstallStatus() { return {}; }
bool installed (const Channel&) { return false; }
bool open (const Channel&) { return false; }
#endif

} // namespace pd::updater
