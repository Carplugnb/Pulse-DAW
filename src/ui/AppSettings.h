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

/** 터치 진단: 손가락·마우스가 어느 부품에 닿았는지 화면 위에 적는다 (기기에서 문제 찾기용). */
inline bool touchDiagnostics() { return file().getBoolValue ("touchDiagnostics", false); }
inline void setTouchDiagnostics (bool on) { file().setValue ("touchDiagnostics", on); file().saveIfNeeded(); }

} // namespace pd::settings
