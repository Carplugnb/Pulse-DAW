// 다른 앱의 부탁을 받는 쪽: HostService.java 가 부르는 함수들과, 누구에게 허락했는지
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "HostSide.h"
#include "Bridge.h"
#include "RuntimeSetup.h"
#include "../Edition.h"
#include "../engine/AppFolders.h"

namespace pd::bridge::hostside
{
namespace
{
    juce::CriticalSection lock;
    juce::File listFile() { return knownPluginsFile().getSiblingFile ("apps-allowed.json"); }

    juce::Array<Asker> read()
    {
        juce::Array<Asker> out;
        if (const auto v = juce::JSON::parse (listFile()); const auto* list = v.getArray())
            for (const auto& x : *list)
                out.add ({ x["package"].toString(), x["signature"].toString(), (bool) x["allowed"] });
        return out;
    }
    void write (const juce::Array<Asker>& all)
    {
        juce::Array<juce::var> list;
        for (const auto& a : all)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("package", a.package);
            o->setProperty ("signature", a.signature);
            o->setProperty ("allowed", a.allowed);
            list.add (juce::var (o));
        }
        listFile().getParentDirectory().createDirectory();
        listFile().replaceWithText (juce::JSON::toString (juce::var (list)));
    }
}

juce::Array<Asker> askers()
{
    const juce::ScopedLock sl (lock);
    return read();
}

void setAllowed (const juce::String& package, const juce::String& signature, bool allowed)
{
    const juce::ScopedLock sl (lock);
    auto all = read();
    for (auto& a : all)
        if (a.package == package && a.signature == signature)
            a.allowed = allowed;
    write (all);
}

bool ask (const juce::String& package, const juce::String& signature)
{
    if (package.isEmpty() || signature.isEmpty())
        return false;
    const juce::ScopedLock sl (lock);
    auto all = read();
    for (const auto& a : all)
        if (a.package == package && a.signature == signature)
            return a.allowed;
    if (all.size() < 32)
    {
        all.add ({ package, signature, false });
        write (all);
    }
    return false;
}
} // namespace pd::bridge::hostside

#if JUCE_ANDROID && PULSE_WIN_LOCAL
namespace
{
juce::String whyNot; // 마지막으로 못 띄운 까닭 (부탁은 하나씩 온다: 다음 부탁 앞에 읽는다)
juce::CriticalSection whyLock;
jstring give (JNIEnv* env, const juce::String& s) { return env->NewStringUTF (s.toRawUTF8()); }
}

extern "C"
{
/** 준비 단계 (0 없음 · 1 준비 중 · 2 준비됨), 한마디, 목록의 판 */
JNIEXPORT jstring JNICALL Java_com_pocketdaw_app_HostService_nStatus (JNIEnv* env, jclass)
{
    using pd::bridge::setup::Stage;
    const auto st = pd::bridge::setup::status();
    const auto busy = st.stage == Stage::checking || st.stage == Stage::downloading || st.stage == Stage::installing || st.stage == Stage::preparing;
    auto ready = st.stage == Stage::ready;
    if (! ready && ! busy)
        for (const auto& r : pd::bridge::findRuntimes()) // 앱을 켜지 않고 서비스만 떴을 때: 깔려 있으면 준비된 것
            ready = ready || (r.windowsPaths && r.isAvailable() && pd::bridge::isPrefixReady (r));
    if (! ready && ! busy)
        pd::bridge::setup::start (false); // 처음이다: Wi-Fi 면 받아 깔기 시작한다
    const auto list = pd::bridge::knownPluginsFile();
    return give (env, juce::String (ready ? 2 : busy ? 1 : 0) + "\n" + pd::bridge::setup::describe (st).replaceCharacter ('\n', ' ') + "\n"
                          + juce::String (list.getLastModificationTime().toMilliseconds()) + "-" + juce::String (list.getSize()));
}

JNIEXPORT jstring JNICALL Java_com_pocketdaw_app_HostService_nPlugins (JNIEnv* env, jclass)
{
    return give (env, pd::bridge::knownPluginsFile().loadFileAsString());
}

/** 소리를 주고받을 파일: 이 기기의 경로, 플러그인 쪽에서 여는 경로 */
JNIEXPORT jstring JNICALL Java_com_pocketdaw_app_HostService_nShared (JNIEnv* env, jclass, jint size)
{
    if (size <= 0 || size > 16 << 20)
        return give (env, {});
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lent");
    folder.createDirectory();
    // 다 쓴 것(하루 지난 것)은 치운다: 비춰 보는 쪽이 끝나면 저절로 풀리지만 파일은 남는다
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, false))
        if (juce::Time::getCurrentTime() - f.getLastModificationTime() > juce::RelativeTime::days (1))
            f.deleteFile();
    const auto file = folder.getNonexistentChildFile ("block-" + juce::String (juce::Time::currentTimeMillis()), "");
    {
        juce::FileOutputStream out (file);
        juce::HeapBlock<char> zeros (64 * 1024, true);
        for (int written = 0; out.openedOk() && written < size; written += 64 * 1024)
            out.write (zeros, (size_t) juce::jmin (64 * 1024, size - written));
    }
    if (file.getSize() < size)
        return give (env, {});
    pd::bridge::Runtime windows;
    windows.windowsPaths = true;
    return give (env, file.getFullPathName() + "\n" + windows.toHostPath (file));
}

JNIEXPORT jint JNICALL Java_com_pocketdaw_app_HostService_nStart (JNIEnv*, jclass, jint port)
{
    juce::String error;
    const auto id = port > 1023 && port < 65536 ? pd::bridge::startHostForOthers (port, error) : 0;
    const juce::ScopedLock sl (whyLock);
    whyNot = error;
    return id;
}
JNIEXPORT jstring JNICALL Java_com_pocketdaw_app_HostService_nWhy (JNIEnv* env, jclass)
{
    const juce::ScopedLock sl (whyLock);
    return give (env, whyNot);
}
/** 돌고 있으면 -1000 */
JNIEXPORT jint JNICALL Java_com_pocketdaw_app_HostService_nExitCode (JNIEnv*, jclass, jint id) { return pd::bridge::hostForOthersExit (id).value_or (-1000); }
JNIEXPORT void JNICALL Java_com_pocketdaw_app_HostService_nKill (JNIEnv*, jclass, jint id) { pd::bridge::killHostForOthers (id); }

JNIEXPORT jobjectArray JNICALL Java_com_pocketdaw_app_HostService_nLinks (JNIEnv* env, jclass)
{
    const auto links = pd::bridge::takeOpenedLinks();
    auto* const out = env->NewObjectArray (links.size(), env->FindClass ("java/lang/String"), nullptr);
    for (int i = 0; i < links.size(); ++i)
        env->SetObjectArrayElement (out, i, give (env, links[i]));
    return out;
}

JNIEXPORT jboolean JNICALL Java_com_pocketdaw_app_HostService_nAllowed (JNIEnv*, jclass, jstring package, jstring signature)
{
    return pd::bridge::hostside::ask (juce::juceString (package), juce::juceString (signature)) ? JNI_TRUE : JNI_FALSE;
}
}
#endif
