#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace pd
{

/** 브라우저에 보여 주는 내장 이펙트 목록.
    전부 앱 안에 컴파일되어 들어가 있어서 안드로이드(arm64)에서도 에뮬레이션 없이 돈다.
    - Tracktion 기본 이펙트 (GPLv3, Tracktion Engine)
    - Airwindows (MIT, Chris Johnson) 중 자주 쓰는 것을 골라서 분야별로 정리
    - 앱 안에 넣은 오픈소스 이펙트 (Dragonfly Reverb 등): type이 "pocketdaw:<id>"이고 BuiltIns.cpp에 정의돼 있다 */
struct EffectInfo
{
    const char* type;      // Tracktion 플러그인 타입 이름 (xmlTypeName)
    const char* name;      // 화면에 보이는 이름
    const char* category;  // 분류 (한국어)
    const char* source;    // 출처 표시
};

inline const std::vector<EffectInfo>& builtInEffects()
{
    static const std::vector<EffectInfo> list
    {
        // 기본
        { "4bandEq",              "EQ (4 Band)",         "EQ·필터",   "Tracktion" },
        { "lowpass",              "Low/High Pass",       "EQ·필터",   "Tracktion" },
        { "airwindows_eq",        "EQ",                  "EQ·필터",   "Airwindows" },
        { "airwindows_highpass2", "Highpass 2",          "EQ·필터",   "Airwindows" },
        { "airwindows_air",       "Air",                 "EQ·필터",   "Airwindows" },
        { "airwindows_basskit",   "Bass Kit",            "EQ·필터",   "Airwindows" },

        { "compressor",           "Compressor",          "다이내믹",  "Tracktion" },
        { "airwindows_pressure4", "Pressure 4",          "다이내믹",  "Airwindows" },
        { "airwindows_buttercomp2", "ButterComp 2",      "다이내믹",  "Airwindows" },
        { "airwindows_varimu",    "VariMu",              "다이내믹",  "Airwindows" },
        { "airwindows_deess",     "DeEss",               "다이내믹",  "Airwindows" },

        { "reverb",               "Reverb",              "공간",      "Tracktion" },
        { "airwindows_pocketverbs", "PocketVerbs",       "공간",      "Airwindows" },
        { "airwindows_nonlinearspace", "Nonlinear Space", "공간",     "Airwindows" },
        { "delay",                "Delay",               "공간",      "Tracktion" },
        { "airwindows_tapedelay", "Tape Delay",          "공간",      "Airwindows" },
        { "airwindows_starchild", "StarChild",           "공간",      "Airwindows" },
        { "pocketdaw:dragonfly_hall",  "Dragonfly Hall",  "공간", "Dragonfly" },
        { "pocketdaw:dragonfly_room",  "Dragonfly Room",  "공간", "Dragonfly" },
        { "pocketdaw:dragonfly_plate", "Dragonfly Plate", "공간", "Dragonfly" },
        { "pocketdaw:dragonfly_early", "Dragonfly Early Reflections", "공간", "Dragonfly" },

        { "chorus",               "Chorus",              "모듈레이션", "Tracktion" },
        { "phaser",               "Phaser",              "모듈레이션", "Tracktion" },
        { "airwindows_chorusensamble", "Chorus Ensemble", "모듈레이션", "Airwindows" },
        { "airwindows_tremolo",   "Tremolo",             "모듈레이션", "Airwindows" },
        { "airwindows_vibrato",   "Vibrato",             "모듈레이션", "Airwindows" },
        { "airwindows_wider",     "Wider",               "모듈레이션", "Airwindows" },

        { "airwindows_density",   "Density",             "드라이브",  "Airwindows" },
        { "airwindows_purestdrive", "Purest Drive",      "드라이브",  "Airwindows" },
        { "airwindows_drive",     "Drive",               "드라이브",  "Airwindows" },
        { "airwindows_mojo",      "Mojo",                "드라이브",  "Airwindows" },
        { "airwindows_spiral2",   "Spiral 2",            "드라이브",  "Airwindows" },
        { "airwindows_derez2",    "DeRez 2 (Lo-fi)",     "드라이브",  "Airwindows" },
        { "airwindows_totape5",   "ToTape 5",            "드라이브",  "Airwindows" },
        { "airwindows_ironoxide5", "IronOxide 5",        "드라이브",  "Airwindows" },

        { "airwindows_console5channel", "Console 5 Channel", "콘솔", "Airwindows" },
        { "airwindows_console5buss",    "Console 5 Buss",    "콘솔", "Airwindows" },
        { "airwindows_focus",     "Focus",               "콘솔",      "Airwindows" },
        { "pitchShifter",         "Pitch Shift",         "기타",      "Tracktion" },
    };
    return list;
}

inline const EffectInfo* findEffect (const juce::String& type)
{
    for (const auto& e : builtInEffects())
        if (type == e.type)
            return &e;

    return nullptr;
}

} // namespace pd
