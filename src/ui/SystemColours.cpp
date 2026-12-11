// Material You: 안드로이드 12+의 배경화면 색 팔레트(android.R.color.system_accent1_0 …)를 읽는다.
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "Theme.h"

namespace pd::theme
{

bool readDynamicPalette (DynamicPalette& out)
{
   #if JUCE_ANDROID
    auto* env = juce::getEnv();
    if (env == nullptr)
        return false;
    const auto clear = [env] { if (env->ExceptionCheck()) { env->ExceptionClear(); return true; } return false; };

    int sdk = 0;
    if (auto version = env->FindClass ("android/os/Build$VERSION"))
    {
        if (auto field = env->GetStaticFieldID (version, "SDK_INT", "I"))
            sdk = env->GetStaticIntField (version, field);
        env->DeleteLocalRef (version);
    }
    clear();
    if (sdk < 31)
        return false;

    auto context = juce::getAppContext();
    if (context.get() == nullptr)
        return false;
    auto contextClass = env->GetObjectClass (context.get());
    auto getColor = env->GetMethodID (contextClass, "getColor", "(I)I");
    env->DeleteLocalRef (contextClass);
    auto colorClass = env->FindClass ("android/R$color");
    if (clear() || getColor == nullptr || colorClass == nullptr)
        return false;

    static const int steps[13] = { 0, 10, 50, 100, 200, 300, 400, 500, 600, 700, 800, 900, 1000 };
    const auto readRow = [&] (const char* prefix, juce::Colour* row)
    {
        for (int i = 0; i < 13; ++i)
        {
            const auto name = juce::String (prefix) + "_" + juce::String (steps[i]);
            auto field = env->GetStaticFieldID (colorClass, name.toRawUTF8(), "I");
            if (clear() || field == nullptr)
                return false;
            const auto id = env->GetStaticIntField (colorClass, field);
            const auto argb = env->CallIntMethod (context.get(), getColor, id);
            if (clear())
                return false;
            row[i] = juce::Colour ((juce::uint32) argb);
        }
        return true;
    };

    const auto ok = readRow ("system_accent1", out.accent1) && readRow ("system_accent2", out.accent2)
                    && readRow ("system_accent3", out.accent3) && readRow ("system_neutral1", out.neutral1)
                    && readRow ("system_neutral2", out.neutral2);
    env->DeleteLocalRef (colorClass);
    return ok;
   #else
    juce::ignoreUnused (out);
    return false;
   #endif
}

} // namespace pd::theme
