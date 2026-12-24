#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "AppAssets.h"

#if JUCE_ANDROID
 #include <android/asset_manager.h>
 #include <android/asset_manager_jni.h>
 #include <sys/mman.h>
 #include <unistd.h>
namespace juce
{
std::unique_ptr<InputStream> makeAndroidInputStreamWrapper (LocalRef<jobject> stream);
}
#endif

namespace pd::assets
{

#if JUCE_ANDROID
std::unique_ptr<juce::InputStream> open (const juce::String& path)
{
    auto* env = juce::getEnv();
    const juce::LocalRef<jobject> manager { env->CallObjectMethod (juce::getAppContext().get(), juce::AndroidContext.getAssets) };
    if (manager == nullptr)
        return {};
    const juce::LocalRef<jclass> managerClass { env->GetObjectClass (manager) };
    const auto openMethod = env->GetMethodID (managerClass, "open", "(Ljava/lang/String;)Ljava/io/InputStream;");
    if (openMethod == nullptr)
    {
        juce::jniCheckHasExceptionOccurredAndClear();
        return {};
    }
    const juce::LocalRef<jobject> stream { env->CallObjectMethod (manager, openMethod, juce::javaString (path).get()) };
    juce::jniCheckHasExceptionOccurredAndClear();
    if (stream == nullptr)
        return {};
    return juce::makeAndroidInputStreamWrapper (stream);
}

static Mapped mapInApk (const juce::String& path)
{
    auto* env = juce::getEnv();
    const juce::LocalRef<jobject> manager { env->CallObjectMethod (juce::getAppContext().get(), juce::AndroidContext.getAssets) };
    auto* assets = manager != nullptr ? AAssetManager_fromJava (env, manager.get()) : nullptr;
    auto* asset = assets != nullptr ? AAssetManager_open (assets, path.toRawUTF8(), AASSET_MODE_RANDOM) : nullptr;
    if (asset == nullptr)
        return {};
    off64_t start = 0, length = 0;
    const auto fd = AAsset_openFileDescriptor64 (asset, &start, &length); // 압축해서 넣은 것이면 음수
    AAsset_close (asset);
    if (fd < 0)
        return {};
    const auto page = (off64_t) sysconf (_SC_PAGESIZE);
    const auto from = start / page * page;
    const auto bytes = (size_t) (start - from + length);
    auto* p = mmap (nullptr, bytes, PROT_READ, MAP_PRIVATE, fd, from);
    close (fd);
    if (p == MAP_FAILED)
        return {};
    return { std::shared_ptr<void> (p, [bytes] (void* m) { munmap (m, bytes); }), static_cast<const char*> (p) + (start - from), (size_t) length };
}
#else
/** 실행 파일 옆(배포본)이 먼저, 없으면 소스의 resources (개발할 때) */
static juce::File find (const juce::String& path)
{
    auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    if (const auto f = dir.getChildFile ("resources").getChildFile (path); f.existsAsFile())
        return f;
   #ifdef PD_RESOURCES_DIR
    if (const auto f = juce::File (PD_RESOURCES_DIR).getChildFile (path); f.existsAsFile())
        return f;
   #endif
    for (; dir.exists() && ! dir.isRoot(); dir = dir.getParentDirectory())
        if (const auto f = dir.getChildFile ("resources").getChildFile (path); f.existsAsFile())
            return f;
    return {};
}

std::unique_ptr<juce::InputStream> open (const juce::String& path)
{
    const auto f = find (path);
    return f != juce::File() ? f.createInputStream() : nullptr;
}
#endif

bool load (const juce::String& path, juce::MemoryBlock& into)
{
    into.reset();
    auto in = open (path);
    return in != nullptr && in->readIntoMemoryBlock (into) > 0;
}

Mapped map (const juce::String& path)
{
   #if JUCE_ANDROID
    if (auto m = mapInApk (path); m.data != nullptr)
        return m;
   #else
    if (const auto f = find (path); f != juce::File())
    {
        auto file = std::make_shared<juce::MemoryMappedFile> (f, juce::MemoryMappedFile::readOnly);
        if (file->getData() != nullptr)
            return { file, static_cast<const char*> (file->getData()), file->getSize() };
    }
   #endif
    auto block = std::make_shared<juce::MemoryBlock>();
    if (! load (path, *block))
        return {};
    return { block, static_cast<const char*> (block->getData()), block->getSize() };
}

} // namespace pd::assets
