#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "Vault.h"

#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace pd::net::vault
{

#if JUCE_ANDROID
static jclass vaultClass = nullptr;

void prepare()
{
    auto* env = juce::getEnv();
    if (vaultClass != nullptr || env == nullptr)
        return;
    if (const juce::LocalRef<jclass> c { env->FindClass ("com/pocketdaw/app/PulseVault") }; c != nullptr)
        vaultClass = (jclass) env->NewGlobalRef (c.get());
    juce::jniCheckHasExceptionOccurredAndClear();
}

/** 자바의 byte[] → byte[] 함수 하나를 부른다. 안 되면 false */
static bool turn (const char* method, const juce::MemoryBlock& in, juce::MemoryBlock& out)
{
    auto* env = juce::getEnv();
    if (vaultClass == nullptr || env == nullptr)
        return false;
    const auto m = env->GetStaticMethodID (vaultClass, method, "([B)[B");
    const juce::LocalRef<jbyteArray> from { env->NewByteArray ((jsize) in.getSize()) };
    env->SetByteArrayRegion (from, 0, (jsize) in.getSize(), static_cast<const jbyte*> (in.getData()));
    const juce::LocalRef<jbyteArray> to { (jbyteArray) env->CallStaticObjectMethod (vaultClass, m, from.get()) };
    if (juce::jniCheckHasExceptionOccurredAndClear() || to == nullptr)
        return false;
    out.setSize ((size_t) env->GetArrayLength (to));
    env->GetByteArrayRegion (to, 0, (jsize) out.getSize(), static_cast<jbyte*> (out.getData()));
    return true;
}
#else
void prepare() {}
#endif

bool write (const juce::File& file, const juce::String& text)
{
    juce::MemoryBlock data (text.toRawUTF8(), text.getNumBytesAsUTF8());
   #if JUCE_ANDROID
    juce::MemoryBlock locked;
    if (! turn ("seal", data, locked))
        return false;
    data.swapWith (locked);
   #endif
    file.getParentDirectory().createDirectory();
    const juce::TemporaryFile fresh (file);
    {
        juce::FileOutputStream out (fresh.getFile());
        if (! out.openedOk())
            return false;
       #if ! JUCE_WINDOWS
        chmod (fresh.getFile().getFullPathName().toRawUTF8(), 0600); // 적기 전에
       #endif
        if (! out.write (data.getData(), data.getSize()))
            return false;
        out.flush();
        if (out.getStatus().failed())
            return false;
    }
    return fresh.overwriteTargetFileWithTemporary();
}

juce::String read (const juce::File& file)
{
    juce::MemoryBlock data;
    if (! file.existsAsFile() || ! file.loadFileAsData (data) || data.isEmpty())
        return {};
   #if JUCE_ANDROID
    juce::MemoryBlock plain;
    if (! turn ("open", data, plain))
        return {};
    data.swapWith (plain);
   #endif
    return juce::String::fromUTF8 (static_cast<const char*> (data.getData()), (int) data.getSize());
}

} // namespace pd::net::vault
