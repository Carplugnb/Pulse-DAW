// 따로 까는 플러그인 앱에 부탁하는 쪽 (안드로이드: WinHost.java 를 JNI 로)
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "AddOn.h"
#include "../Edition.h"

#if JUCE_ANDROID && ! PULSE_WIN_LOCAL
 #include <juce_audio_processors/juce_audio_processors.h>
 #include <sys/mman.h>
 #include <unistd.h>
#endif

namespace pd::bridge::addon
{
SharedMemory::~SharedMemory()
{
   #if JUCE_ANDROID && ! PULSE_WIN_LOCAL
    ::munmap (data_, size_);
   #endif
}

#if JUCE_ANDROID && ! PULSE_WIN_LOCAL
namespace
{
    jclass hostClass (JNIEnv* env)
    {
        static const jclass cls = [env]() -> jclass
        {
            auto local = env->FindClass ("com/pocketdaw/app/WinHost");
            if (env->ExceptionCheck())
                env->ExceptionClear();
            return local != nullptr ? (jclass) env->NewGlobalRef (local) : nullptr;
        }();
        return cls;
    }

    /** 정적 함수 하나를 부른다. 없거나 예외가 나면 otherwise */
    template <typename Result, typename Call>
    Result with (const char* name, const char* signature, Result otherwise, Call&& call)
    {
        auto* env = juce::getEnv();
        const auto cls = env != nullptr ? hostClass (env) : nullptr;
        const auto id = cls != nullptr ? env->GetStaticMethodID (cls, name, signature) : nullptr;
        if (id != nullptr)
        {
            auto r = call (env, cls, id);
            if (! env->ExceptionCheck())
                return r;
        }
        if (env != nullptr && env->ExceptionCheck())
            env->ExceptionClear();
        return otherwise;
    }

    juce::String text (const char* name)
    {
        return with<juce::String> (name, "()Ljava/lang/String;", {}, [] (JNIEnv* env, jclass c, jmethodID m) -> juce::String
        {
            const juce::LocalRef<jstring> s ((jstring) env->CallStaticObjectMethod (c, m));
            return s != nullptr ? juce::juceString (s.get()) : juce::String();
        });
    }
}

bool connect (int timeoutMs)
{
    return with<bool> ("connect", "(Landroid/content/Context;I)Z", false, [timeoutMs] (JNIEnv* env, jclass c, jmethodID m)
    {
        return env->CallStaticBooleanMethod (c, m, juce::getAppContext().get(), (jint) timeoutMs) != 0;
    });
}

Status status()
{
    const auto installed = with<bool> ("installed", "(Landroid/content/Context;)Z", false, [] (JNIEnv* env, jclass c, jmethodID m)
    {
        return env->CallStaticBooleanMethod (c, m, juce::getAppContext().get()) != 0;
    });
    Status s;
    if (! installed)
        return s;
    s.stage = Stage::waiting;
    if (! connect (0))
        return s;
    // 약속의 판 · 준비 단계 · 한마디 · 목록의 판
    const auto lines = juce::StringArray::fromLines (text ("status"));
    if (lines.size() < 4)
        return s;
    switch (lines[1].getIntValue())
    {
        case 1: s.stage = Stage::preparing; break;
        case 2: s.stage = Stage::ready; break;
        case 3: s.stage = Stage::notAllowed; break;
        default: break;
    }
    s.text = lines[2];
    s.listVersion = lines[3];
    return s;
}

juce::String plugins() { return text ("plugins"); }

bool openApp()
{
    return with<bool> ("openApp", "(Landroid/content/Context;)Z", false, [] (JNIEnv* env, jclass c, jmethodID m)
    {
        return env->CallStaticBooleanMethod (c, m, juce::getAppContext().get()) != 0;
    });
}

std::unique_ptr<SharedMemory> SharedMemory::create (size_t size)
{
    static juce::CriticalSection one; // 이름은 바로 앞에 만든 것의 이름이다
    const juce::ScopedLock sl (one);
    const auto fd = with<int> ("shared", "(I)I", -1, [size] (JNIEnv* env, jclass c, jmethodID m) { return (int) env->CallStaticIntMethod (c, m, (jint) size); });
    if (fd < 0)
        return {};
    auto* const data = ::mmap (nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ::close (fd);
    if (data == MAP_FAILED)
        return {};
    return std::unique_ptr<SharedMemory> (new SharedMemory (data, size, text ("sharedName")));
}

int start (int port, juce::String& error)
{
    const auto id = with<int> ("start", "([Ljava/lang/String;)I", 0, [port] (JNIEnv* env, jclass c, jmethodID m)
    {
        const juce::LocalRef<jobjectArray> args (env->NewObjectArray (2, juce::JavaString, nullptr));
        env->SetObjectArrayElement (args.get(), 0, juce::javaString ("--connect").get());
        env->SetObjectArrayElement (args.get(), 1, juce::javaString (juce::String (port)).get());
        return (int) env->CallStaticIntMethod (c, m, args.get());
    });
    if (id == 0)
        error = text ("lastError");
    return id;
}

std::optional<int> exitCode (int id)
{
    const auto code = with<int> ("exitCode", "(I)I", 255, [id] (JNIEnv* env, jclass c, jmethodID m) { return (int) env->CallStaticIntMethod (c, m, (jint) id); });
    return code == -1000 ? std::nullopt : std::optional<int> (code);
}

void kill (int id)
{
    with<bool> ("kill", "(I)V", false, [id] (JNIEnv* env, jclass c, jmethodID m) { env->CallStaticVoidMethod (c, m, (jint) id); return true; });
}

static juce::StringArray strings (JNIEnv* env, jobject array)
{
    juce::StringArray out;
    const juce::LocalRef<jobjectArray> all ((jobjectArray) array);
    for (jsize i = 0; all != nullptr && i < env->GetArrayLength (all.get()); ++i)
    {
        const juce::LocalRef<jstring> s ((jstring) env->GetObjectArrayElement (all.get(), i));
        if (s != nullptr)
            out.add (juce::juceString (s.get()));
    }
    return out;
}

juce::StringArray links()
{
    return with<juce::StringArray> ("links", "()[Ljava/lang/String;", {}, [] (JNIEnv* env, jclass c, jmethodID m) { return strings (env, env->CallStaticObjectMethod (c, m)); });
}

bool files (juce::StringArray& lines)
{
    if (! connect (20000)) // 그 앱이 꺼져 있었으면 켜지는 동안
        return false;
    for (int total = 1; lines.size() < total;)
    {
        // 첫 줄은 모두 몇 개인지
        auto some = with<juce::StringArray> ("files", "(I)[Ljava/lang/String;", {}, [from = lines.size()] (JNIEnv* env, jclass c, jmethodID m) { return strings (env, env->CallStaticObjectMethod (c, m, (jint) from)); });
        if (some.isEmpty())
            return false; // 아직 이 부탁을 모르는 옛 판
        total = some[0].getIntValue();
        some.remove (0);
        if (some.isEmpty())
            break;
        lines.addArray (some);
    }
    return true;
}

bool copyFile (const juce::String& path, const juce::File& to)
{
    return with<bool> ("copyFile", "(Ljava/lang/String;Ljava/lang/String;)J", false, [&] (JNIEnv* env, jclass c, jmethodID m)
    {
        return env->CallStaticLongMethod (c, m, juce::javaString (path).get(), juce::javaString (to.getFullPathName()).get()) >= 0;
    });
}
#else
bool connect (int) { return false; }
Status status() { return {}; }
juce::String plugins() { return {}; }
bool openApp() { return false; }
std::unique_ptr<SharedMemory> SharedMemory::create (size_t) { return {}; }
int start (int, juce::String& error) { error = "no add-on"; return 0; }
std::optional<int> exitCode (int) { return 255; }
void kill (int) {}
juce::StringArray links() { return {}; }
bool files (juce::StringArray&) { return false; }
bool copyFile (const juce::String&, const juce::File&) { return false; }
#endif
} // namespace pd::bridge::addon
