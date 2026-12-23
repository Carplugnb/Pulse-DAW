#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "AppAssets.h"

#if JUCE_ANDROID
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
#else
std::unique_ptr<juce::InputStream> open (const juce::String& path)
{
    const auto from = [&path] (const juce::File& root) -> std::unique_ptr<juce::InputStream>
    {
        const auto f = root.getChildFile (path);
        return f.existsAsFile() ? f.createInputStream() : nullptr;
    };
    // 실행 파일 옆(배포본)이 먼저, 없으면 소스의 resources (개발할 때)
    auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    if (auto s = from (dir.getChildFile ("resources")))
        return s;
   #ifdef PD_RESOURCES_DIR
    if (auto s = from (juce::File (PD_RESOURCES_DIR)))
        return s;
   #endif
    for (; dir.exists() && ! dir.isRoot(); dir = dir.getParentDirectory())
        if (auto s = from (dir.getChildFile ("resources")))
            return s;
    return {};
}
#endif

bool load (const juce::String& path, juce::MemoryBlock& into)
{
    into.reset();
    auto in = open (path);
    return in != nullptr && in->readIntoMemoryBlock (into) > 0;
}

} // namespace pd::assets
