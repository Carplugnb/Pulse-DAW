// 기기 상태와 시스템 설정. 안드로이드는 PocketSystem.java를 JNI로 부른다.
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "SystemInfo.h"

namespace pd::systeminfo
{

juce::String chipFamily (const juce::String& chip)
{
    const auto c = chip.toLowerCase();
    if (c.contains ("qualcomm") || c.contains ("snapdragon") || c.startsWith ("sm") || c.contains (" sm"))
        return "Snapdragon";
    if (c.contains ("mediatek") || c.contains ("dimensity") || c.contains ("mt6"))
        return "Dimensity";
    if (c.contains ("exynos") || c.contains ("s5e") || c.contains ("samsung"))
        return "Exynos";
    if (c.contains ("tensor") || c.contains ("google"))
        return "Tensor";
    return {};
}

juce::String mimeOf (const juce::String& fileName)
{
    static const std::pair<const char*, const char*> kinds[] = { { ".wav", "audio/x-wav" }, { ".aiff", "audio/x-aiff" }, { ".aif", "audio/x-aiff" }, { ".flac", "audio/flac" },
                                                                 { ".ogg", "audio/ogg" }, { ".m4a", "audio/mp4" }, { ".mid", "audio/midi" }, { ".zip", "application/zip" } };
    for (const auto& [ext, mime] : kinds)
        if (fileName.endsWithIgnoreCase (ext))
            return mime;
    return "application/octet-stream";
}

#if JUCE_ANDROID
namespace
{
    jclass systemClass (JNIEnv* env)
    {
        static jclass cls = nullptr;
        if (cls == nullptr)
        {
            if (auto local = env->FindClass ("com/pocketdaw/app/PocketSystem"))
            {
                cls = (jclass) env->NewGlobalRef (local);
                env->DeleteLocalRef (local);
            }
            if (env->ExceptionCheck())
                env->ExceptionClear();
        }
        return cls;
    }

    template <typename Fn>
    auto call (Fn fn, decltype (fn (nullptr, nullptr)) fallback)
    {
        auto* env = juce::getEnv();
        auto cls = env != nullptr ? systemClass (env) : nullptr;
        if (cls == nullptr)
            return fallback;
        auto result = fn (env, cls);
        if (env->ExceptionCheck())
        {
            env->ExceptionClear();
            return fallback;
        }
        return result;
    }
}

bool batteryUnrestricted()
{
    return call ([] (JNIEnv* env, jclass cls) -> bool
    {
        auto m = env->GetStaticMethodID (cls, "isIgnoringBatteryOptimizations", "(Landroid/content/Context;)Z");
        return m != nullptr && env->CallStaticBooleanMethod (cls, m, juce::getAppContext().get());
    }, true);
}

void requestBatteryUnrestricted()
{
    call ([] (JNIEnv* env, jclass cls) -> bool
    {
        if (auto m = env->GetStaticMethodID (cls, "requestIgnoreBatteryOptimizations", "(Landroid/content/Context;)V"))
            env->CallStaticVoidMethod (cls, m, juce::getAppContext().get());
        return true;
    }, false);
}

juce::StringArray takeSharedFiles()
{
    return call ([] (JNIEnv* env, jclass cls) -> juce::StringArray
    {
        juce::StringArray out;
        auto activity = juce::getMainActivity();
        auto m = env->GetStaticMethodID (cls, "takeSharedUris", "(Landroid/app/Activity;)[Ljava/lang/String;");
        if (m == nullptr || activity == nullptr)
            return out;
        const juce::LocalRef<jobjectArray> arr { (jobjectArray) env->CallStaticObjectMethod (cls, m, activity.get()) };
        if (env->ExceptionCheck() || arr == nullptr)
            return out;
        for (jsize i = 0, n = env->GetArrayLength (arr.get()); i < n; ++i)
        {
            const juce::LocalRef<jstring> s { (jstring) env->GetObjectArrayElement (arr.get(), i) };
            if (s != nullptr)
                out.add (juce::juceString (s.get()));
        }
        return out;
    }, juce::StringArray());
}

void pretendShared (const juce::String& address)
{
    call ([&] (JNIEnv* env, jclass cls) -> bool
    {
        auto m = env->GetStaticMethodID (cls, "pretendShared", "(Landroid/app/Activity;Ljava/lang/String;)V");
        if (m == nullptr)
            return false;
        const juce::LocalRef<jstring> a { juce::javaString (address) };
        env->CallStaticVoidMethod (cls, m, juce::getMainActivity().get(), a.get());
        return true;
    }, false);
}

/** 액티비티에 묻는다: 인자 없이 예 · 아니오로 답하는 것 */
static bool askActivity (const char* question)
{
    auto* env = juce::getEnv();
    const auto activity = juce::getMainActivity();
    if (env == nullptr || activity == nullptr)
        return false;
    const juce::LocalRef<jclass> cls { env->GetObjectClass (activity.get()) };
    const auto m = env->GetMethodID (cls, question, "()Z");
    const auto yes = m != nullptr && env->CallBooleanMethod (activity.get(), m);
    return ! juce::jniCheckHasExceptionOccurredAndClear() && yes;
}

bool isClosing() { return askActivity ("isFinishing"); }
bool isInFront() { return askActivity ("hasWindowFocus"); }

bool hasKeyboard()
{
    return call ([] (JNIEnv* env, jclass cls) -> bool
    {
        auto m = env->GetStaticMethodID (cls, "hasKeyboard", "(Landroid/content/Context;)Z");
        return m != nullptr && env->CallStaticBooleanMethod (cls, m, juce::getAppContext().get());
    }, false);
}

bool coverForTest (bool cover)
{
    return call ([cover] (JNIEnv* env, jclass cls) -> bool
    {
        auto activity = juce::getMainActivity();
        auto m = env->GetStaticMethodID (cls, "coverForTest", "(Landroid/app/Activity;Z)Z");
        return m != nullptr && activity != nullptr && env->CallStaticBooleanMethod (cls, m, activity.get(), (jboolean) cover);
    }, false);
}

juce::File copyContentUri (const juce::String& uri, const juce::File& destDir)
{
    destDir.createDirectory();
    const auto path = call ([&] (JNIEnv* env, jclass cls) -> juce::String
    {
        auto m = env->GetStaticMethodID (cls, "copyContentUri", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
        if (m == nullptr)
            return {};
        const juce::LocalRef<jstring> u { juce::javaString (uri) }, d { juce::javaString (destDir.getFullPathName()) };
        const juce::LocalRef<jstring> r { (jstring) env->CallStaticObjectMethod (cls, m, juce::getAppContext().get(), u.get(), d.get()) };
        return r != nullptr ? juce::juceString (r.get()) : juce::String();
    }, juce::String());
    return path.isNotEmpty() ? juce::File (path) : juce::File();
}

void openAppSettings()
{
    call ([] (JNIEnv* env, jclass cls) -> bool
    {
        if (auto m = env->GetStaticMethodID (cls, "openAppSettings", "(Landroid/content/Context;)V"))
            env->CallStaticVoidMethod (cls, m, juce::getAppContext().get());
        return true;
    }, false);
}

int thermalStatus()
{
    return call ([] (JNIEnv* env, jclass cls) -> int
    {
        auto m = env->GetStaticMethodID (cls, "thermalStatus", "(Landroid/content/Context;)I");
        return m != nullptr ? (int) env->CallStaticIntMethod (cls, m, juce::getAppContext().get()) : -1;
    }, -1);
}

juce::int64 availableMemoryMB()
{
    return call ([] (JNIEnv* env, jclass cls) -> juce::int64
    {
        auto m = env->GetStaticMethodID (cls, "availableMemoryMB", "(Landroid/content/Context;)J");
        return m != nullptr ? (juce::int64) env->CallStaticLongMethod (cls, m, juce::getAppContext().get()) : 0;
    }, (juce::int64) 0);
}

juce::int64 totalMemoryMB()
{
    return call ([] (JNIEnv* env, jclass cls) -> juce::int64
    {
        auto m = env->GetStaticMethodID (cls, "totalMemoryMB", "(Landroid/content/Context;)J");
        return m != nullptr ? (juce::int64) env->CallStaticLongMethod (cls, m, juce::getAppContext().get()) : 0;
    }, (juce::int64) 0);
}

void watchMemory()
{
    call ([] (JNIEnv* env, jclass cls) -> int
    {
        if (auto m = env->GetStaticMethodID (cls, "watchMemory", "(Landroid/content/Context;)V"))
            env->CallStaticVoidMethod (cls, m, juce::getAppContext().get());
        return 0;
    }, 0);
}

juce::String saveToShared (const juce::File& file, const juce::String& name, const juce::String& mime)
{
    return call ([&] (JNIEnv* env, jclass cls) -> juce::String
    {
        const auto m = env->GetStaticMethodID (cls, "saveToShared", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
        if (m == nullptr)
            return {};
        const juce::LocalRef<jstring> uri ((jstring) env->CallStaticObjectMethod (cls, m, juce::getAppContext().get(), juce::javaString (file.getFullPathName()).get(),
                                                                                  juce::javaString (name).get(), juce::javaString (mime).get()));
        return uri != nullptr ? juce::juceString (uri.get()) : juce::String();
    }, juce::String());
}

bool shareUri (const juce::String& uri, const juce::String& mime, const juce::String& title)
{
    return call ([&] (JNIEnv* env, jclass cls) -> bool
    {
        const auto m = env->GetStaticMethodID (cls, "share", "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z");
        const auto activity = juce::getMainActivity();
        return m != nullptr && activity != nullptr
               && env->CallStaticBooleanMethod (cls, m, activity.get(), juce::javaString (uri).get(), juce::javaString (mime).get(), juce::javaString (title).get());
    }, false);
}

int audioDeviceChanges()
{
    return call ([] (JNIEnv* env, jclass cls) -> int
    {
        static const auto m = env->GetStaticMethodID (cls, "audioDeviceChanges", "(Landroid/content/Context;)I");
        return m != nullptr ? (int) env->CallStaticIntMethod (cls, m, juce::getAppContext().get()) : 0;
    }, 0);
}

int takeMemoryTrimLevel()
{
    return call ([] (JNIEnv* env, jclass cls) -> int
    {
        auto m = env->GetStaticMethodID (cls, "takeTrimLevel", "()I");
        return m != nullptr ? (int) env->CallStaticIntMethod (cls, m) : 0;
    }, 0);
}

void holdMulticast (bool hold)
{
    call ([hold] (JNIEnv* env, jclass cls) -> bool
    {
        static const auto m = env->GetStaticMethodID (cls, "holdMulticast", "(Landroid/content/Context;Z)V");
        if (m != nullptr)
            env->CallStaticVoidMethod (cls, m, juce::getAppContext().get(), (jboolean) hold);
        return true;
    }, false);
}

juce::String mainThreadJavaStack()
{
    return call ([] (JNIEnv* env, jclass cls) -> juce::String
    {
        static const auto m = env->GetStaticMethodID (cls, "mainStack", "()Ljava/lang/String;");
        if (m == nullptr)
            return {};
        const juce::LocalRef<jstring> text ((jstring) env->CallStaticObjectMethod (cls, m));
        return text != nullptr ? juce::juceString (text.get()) : juce::String();
    }, juce::String());
}

juce::StringArray deviceAndChip()
{
    const auto text = call ([] (JNIEnv* env, jclass cls) -> juce::String
    {
        auto m = env->GetStaticMethodID (cls, "chipName", "()Ljava/lang/String;");
        if (m == nullptr)
            return {};
        auto s = (jstring) env->CallStaticObjectMethod (cls, m);
        const auto r = juce::juceString (s);
        env->DeleteLocalRef (s);
        return r;
    }, juce::String());
    return juce::StringArray::fromTokens (text, "|", {});
}

#else

juce::String mainThreadJavaStack() { return {}; }
void holdMulticast (bool) {}
bool batteryUnrestricted() { return true; }
void requestBatteryUnrestricted() {}
void openAppSettings() {}
int thermalStatus() { return -1; }
juce::int64 availableMemoryMB() { return 0; }
juce::int64 totalMemoryMB() { return (juce::int64) juce::SystemStats::getMemorySizeInMegabytes(); }
void watchMemory() {}
int audioDeviceChanges() { return -1; }
juce::String saveToShared (const juce::File&, const juce::String&, const juce::String&) { return {}; }
bool shareUri (const juce::String&, const juce::String&, const juce::String&) { return false; }
int takeMemoryTrimLevel() { return 0; }
static juce::StringArray& sharedForTest() { static juce::StringArray a; return a; }
juce::StringArray takeSharedFiles() { auto out = sharedForTest(); sharedForTest().clear(); return out; }
void pretendShared (const juce::String& url) { sharedForTest().add (url); }
bool isClosing() { return false; }
bool isInFront() { return true; }
bool hasKeyboard() { return true; }
bool coverForTest (bool) { return false; }
juce::File copyContentUri (const juce::String&, const juce::File&) { return {}; }
juce::StringArray deviceAndChip()
{
    return { juce::SystemStats::getDeviceManufacturer(), juce::SystemStats::getDeviceDescription(), juce::SystemStats::getCpuModel() };
}

#endif

} // namespace pd::systeminfo
