#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "Theme.h"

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

/** 이번에 켜기 전에도 이 기기에서 쓴 적이 있는지 (처음 깐 것과 새 판으로 바꾼 것을 가른다). 무엇이든 적기 전에, 앱을 켤 때 처음으로 부른다. */
inline bool usedBefore() { static const bool before = file().getFile().existsAsFile(); return before; }
/** 마지막으로 켰던 판 (0.19 부터 적는다) */
inline juce::String lastVersion() { return file().getValue ("lastVersion", {}); }
inline void setLastVersion (const juce::String& v) { file().setValue ("lastVersion", v); file().saveIfNeeded(); }

/** 안드로이드에서 화면을 GPU(OpenGL)로 그릴지. 켜면 훨씬 빠르다. */
inline bool gpuRendering() { return file().getBoolValue ("gpuRendering", true); }
inline void setGpuRendering (bool on) { file().setValue ("gpuRendering", on); file().saveIfNeeded(); }

/** Material You: 안드로이드 12+ 배경화면 색을 앱 색으로. */
inline bool dynamicColour() { return file().getBoolValue ("dynamicColour", true); }
inline void setDynamicColour (bool on) { file().setValue ("dynamicColour", on); file().saveIfNeeded(); }

/** 엄지 막대 위치: "left" / "right" / "off". 기본은 왼쪽 (오른손은 화면을 만지고 왼손 엄지로 재생). */
inline juce::String thumbSide() { return file().getValue ("thumbSide", "left"); }

/** 자동 프리즈: 쉬는 동안 무거운 트랙을 오디오로 미리 렌더해 둔다 (CPU·배터리 아끼기). */
inline bool autoFreeze() { return file().getBoolValue ("autoFreeze", true); }
inline void setAutoFreeze (bool on) { file().setValue ("autoFreeze", on); file().saveIfNeeded(); }

/** 입력 방식에 맞추기: 마우스만 오래 쓰면 촘촘하게, 키보드 단축키를 쓰면 퀵바 접기 (손가락으로 만지면 되돌림). */
inline bool adaptToInput() { return file().getBoolValue ("adaptToInput", true); }
inline void setAdaptToInput (bool on) { file().setValue ("adaptToInput", on); file().saveIfNeeded(); }

/** 최근에 넣은 이펙트 ("type:reverb" 또는 "builtin:mda-delay"), 최근 것이 앞. */
inline juce::StringArray recentEffects() { return juce::StringArray::fromTokens (file().getValue ("recentEffects", {}), "\n", {}); }
inline void noteRecentEffect (const juce::String& key)
{
    auto list = recentEffects();
    list.removeString (key);
    list.insert (0, key);
    while (list.size() > 6)
        list.remove (list.size() - 1);
    file().setValue ("recentEffects", list.joinIntoString ("\n"));
    file().saveIfNeeded();
}

/** 마지막으로 내보낸 설정 ("M4A,24,0,1": 형식 · 비트 칸 · 샘플레이트 칸 · 노멀라이즈). 다음에 그대로 시작한다. */
inline juce::StringArray lastExport() { return juce::StringArray::fromTokens (file().getValue ("lastExport", {}), ",", {}); }
inline void setLastExport (const juce::StringArray& s) { file().setValue ("lastExport", s.joinIntoString (",")); file().saveIfNeeded(); }

/** 최근에 트랙에 쓴 순정 소리 (소리 id 또는 "kit:<킷>"), 최근 것이 앞. "트랙 추가" 창이 먼저 보여 준다. */
inline juce::StringArray recentSounds() { return juce::StringArray::fromTokens (file().getValue ("recentSounds", {}), "\n", {}); }
inline void noteRecentSound (const juce::String& id)
{
    auto list = recentSounds();
    if (id.isEmpty() || (! list.isEmpty() && list[0] == id))
        return;
    list.removeString (id);
    list.insert (0, id);
    while (list.size() > 10)
        list.remove (list.size() - 1);
    file().setValue ("recentSounds", list.joinIntoString ("\n"));
    file().saveIfNeeded();
}

/** 브라우저 즐겨찾기 ("4osc:Bass", "builtin:vial", "type:reverb", "bridge:<식별자>"), 넣은 순서대로. */
inline juce::StringArray favorites() { return juce::StringArray::fromTokens (file().getValue ("favorites", {}), "\n", {}); }
inline bool isFavorite (const juce::String& key) { return key.isNotEmpty() && favorites().contains (key); }
inline void setFavorite (const juce::String& key, bool on)
{
    auto list = favorites();
    list.removeString (key);
    if (on)
        list.add (key);
    file().setValue ("favorites", list.joinIntoString ("\n"));
    file().saveIfNeeded();
}

/** 화면 밀도: "auto"(큰 화면은 촘촘·폰은 넉넉), "dense", "touch". */
inline juce::String density() { return file().getValue ("density", "auto"); }
inline void setDensity (const juce::String& d) { file().setValue ("density", d); file().saveIfNeeded(); }
inline void applyDensity()
{
    const auto d = density();
    theme::density::mode() = d == "dense" ? theme::density::Mode::dense
                            : d == "touch" ? theme::density::Mode::touch : theme::density::Mode::automatic;
}
inline void setThumbSide (const juce::String& side) { file().setValue ("thumbSide", side); file().saveIfNeeded(); }

/** 터치 진단: 손가락·마우스가 어느 부품에 닿았는지 화면 위에 적는다 (기기에서 문제 찾기용). */
inline bool touchDiagnostics() { return file().getBoolValue ("touchDiagnostics", false); }
inline void setTouchDiagnostics (bool on) { file().setValue ("touchDiagnostics", on); file().saveIfNeeded(); }

/** 단추·스냅·길게 누르기 햅틱. */
// MIDI 를 이미 있는 리전 위에 녹음할 때 그 리전에 합치기 (끄면 새 리전)
inline bool midiMerge() { return file().getBoolValue ("midiMerge", false); }
inline void setMidiMerge (bool on) { file().setValue ("midiMerge", on); file().saveIfNeeded(); }

// 재생 위치 따라가기 (Catch Playhead): 재생 중 재생 위치가 화면 밖으로 나가면 트랙 · 피아노 롤 · 오디오 편집기가 한 쪽 넘긴다
inline bool catchPlayhead() { return file().getBoolValue ("catchPlayhead", true); }
/** 브라우저에서 악기 · 프리셋을 고르면 짧게 들려주기 */
/** 녹음에 쓸 입력 장치 (빈 문자열 = 저절로) · 쓰지 않기로 한 MIDI 건반 */
inline juce::String audioInput() { return file().getValue ("audioInput"); }
inline void setAudioInput (const juce::String& name) { file().setValue ("audioInput", name); file().saveIfNeeded(); }
inline juce::StringArray mutedMidi() { auto a = juce::StringArray::fromLines (file().getValue ("mutedMidi")); a.removeEmptyStrings(); return a; }
inline void setMutedMidi (const juce::StringArray& names) { file().setValue ("mutedMidi", names.joinIntoString ("\n")); file().saveIfNeeded(); }

/** 버퍼를 저절로 고를지, 그리고 출력 장치마다 찾은 값 (안드로이드. engine/AudioStream.h) */
inline bool autoBuffer() { return file().getBoolValue ("autoBuffer", true); }
inline void setAutoBuffer (bool on) { file().setValue ("autoBuffer", on); file().saveIfNeeded(); }
inline juce::String bufferMemory (const juce::String& device) { return file().getValue ("buffer." + device.replaceCharacters (" =", "__")); }
inline void setBufferMemory (const juce::String& device, const juce::String& memory)
{
    file().setValue ("buffer." + device.replaceCharacters (" =", "__"), memory);
    file().saveIfNeeded();
}

inline bool browserPreview() { return file().getBoolValue ("browserPreview", true); }
inline void setBrowserPreview (bool on) { file().setValue ("browserPreview", on); file().saveIfNeeded(); }
/** 전체 화면: 상태 막대 · 내비게이션(작업 표시줄) 막대를 숨기고 그 자리까지 앱을 그린다 (가장자리에서 쓸면 잠깐 나온다). */
inline bool immersive() { return file().getBoolValue ("immersive", true); }
inline void setImmersive (bool on) { file().setValue ("immersive", on); file().saveIfNeeded(); }
/** 화면 방향: "auto" = 기기를 따라 (기기의 자동 회전 설정도 그대로 지킨다), "wide" = 늘 가로로, "tall" = 늘 세로로 */
inline juce::String turn() { return file().getValue ("turn", "auto"); }
inline void setTurn (const juce::String& t) { file().setValue ("turn", t); file().saveIfNeeded(); }
inline void applyTurn()
{
    using D = juce::Desktop;
    const auto t = turn();
    D::getInstance().setOrientationsEnabled (t == "wide" ? D::rotatedClockwise + D::rotatedAntiClockwise
                                             : t == "tall" ? D::upright + D::upsideDown : D::allOrientations);
}
/** 전체 화면을 바꾼 것을 창에 알린다 (Main.cpp 가 정한다) */
inline std::function<void()>& onImmersiveChanged() { static std::function<void()> f; return f; }
inline void setCatchPlayhead (bool on) { file().setValue ("catchPlayhead", on); file().saveIfNeeded(); }

inline bool haptics() { return file().getBoolValue ("haptics", true); }
inline void setHaptics (bool on) { file().setValue ("haptics", on); file().saveIfNeeded(); }

/** 메트로놈이 울릴 때 진동도 (강박은 세게). */
inline bool metronomeHaptics() { return file().getBoolValue ("metronomeHaptics", true); }
inline void setMetronomeHaptics (bool on) { file().setValue ("metronomeHaptics", on); file().saveIfNeeded(); }

/** 접어 둔 것 (도구 줄·트랙 헤더·엄지 막대·인스펙터 섹션 …). 기기에 기억한다. */
/** 한 번만 할 일 표시 (안내를 보였는지 등). */
inline bool flag (const juce::String& key) { return file().getBoolValue ("flag." + key, false); }
inline void setFlag (const juce::String& key, bool on) { file().setValue ("flag." + key, on); file().saveIfNeeded(); }

inline bool folded (const juce::String& key) { return file().getBoolValue ("fold." + key, false); }
inline void setFolded (const juce::String& key, bool on) { file().setValue ("fold." + key, on); file().saveIfNeeded(); }

/** 녹음 전 카운트인 마디 수 (0·1·2). */
inline int countInBars() { return juce::jlimit (0, 2, file().getIntValue ("countInBars", 1)); }
inline void setCountInBars (int bars) { file().setValue ("countInBars", bars); file().saveIfNeeded(); }

} // namespace pd::settings
