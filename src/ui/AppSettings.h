#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace pd::settings
{

/** 화면 관련 설정 (프로젝트와 상관없이 기기마다 남는 것). */
inline juce::PropertiesFile& file()
{
    static juce::PropertiesFile props ([]
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "PocketDAW";
        o.folderName = "PocketDAW";
        o.filenameSuffix = ".ui.settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    return props;
}

/** 안드로이드에서 화면을 GPU(OpenGL)로 그릴지. 켜면 훨씬 빠르다. */
inline bool gpuRendering() { return file().getBoolValue ("gpuRendering", true); }
inline void setGpuRendering (bool on) { file().setValue ("gpuRendering", on); file().saveIfNeeded(); }

/** 화면 스타일 이름 ("logic" / "nothing"). */
inline juce::String themeName() { return file().getValue ("theme", "logic"); }
inline void setThemeName (const juce::String& name) { file().setValue ("theme", name); file().saveIfNeeded(); }

/** 엄지 막대 위치: "left" / "right" / "off". 기본은 왼쪽 (오른손은 화면을 만지고 왼손 엄지로 재생). */
inline juce::String thumbSide() { return file().getValue ("thumbSide", "left"); }
inline void setThumbSide (const juce::String& side) { file().setValue ("thumbSide", side); file().saveIfNeeded(); }

} // namespace pd::settings
