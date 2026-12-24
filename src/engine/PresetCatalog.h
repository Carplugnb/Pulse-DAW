#pragma once
#include <juce_core/juce_core.h>

/** 악기별 무료 프리셋 받는 곳 (프리셋 탭의 '무료 프리셋 받기').
    앱에는 재배포가 분명히 허락된 것(CC0·CC-BY·GPL 등)만 넣는다. 그 밖의 무료 프리셋은 만든 이의 페이지에서
    사용자가 직접 받고(앱이 대신 받거나 다시 올리지 않는다), 받은 zip을 '파일에서 가져오기'로 고르면 읽을 수 있는 것만 풀어 넣는다. */
namespace pd::presetcatalog
{
struct Source
{
    juce::String name;    // 화면에 보일 이름
    juce::String url;     // 만든 이의 페이지
    juce::String terms;   // 쓰는 조건 한 줄 (만든 이가 밝힌 것)
};

/** 앱이 원래 배포처에서 바로 받아 넣는 묶음 (만든 이가 공개 배포로 밝힌 것만). 받은 zip은 그 악기 프리셋 폴더로 풀린다. */
struct Download
{
    juce::String name, url, packName, terms;
    std::function<bool (const juce::String&)> skip; // 넣지 않을 파일
};

inline std::vector<Download> downloadsFor (const juce::String& builtInId)
{
    if (builtInId == "dexed")
        return { { juce::String::fromUTF8 ("DX7 공개 패치 모음 받기 (약 7,000개)"),
                   "https://homepages.abdn.ac.uk/d.j.benson/pages/dx7/dx7patch.zip",
                   "DX7 Public Domain (Dave Benson)",
                   juce::String::fromUTF8 ("Dave Benson 페이지의 퍼블릭 도메인 패치 모음 · 야마하 공장 ROM(rom1a~rom4b)은 빼고 넣어요"),
                   [] (const juce::String& entry)
                   {
                       // 야마하 공장 ROM 카트리지는 넣지 않는다
                       return entry.fromLastOccurrenceOf ("/", false, false).toLowerCase().startsWith ("rom");
                   } } };
    return {};
}

/** 플러그인 키(presets::keyOf와 같은 "builtin:dexed" 꼴 또는 내장 id)로 찾는다. */
inline std::vector<Source> sourcesFor (const juce::String& builtInId)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    if (builtInId == "dexed")
        return {
            { u8 ("Dexed Cart 1.0 (BlackWinny 정리판)"), "https://www.audiobombs.com/items/1038/dexed-cart-1.0",
              u8 ("인터넷에 공개된 6-OP 패치를 중복 없이 모은 것") },
            { u8 ("Bobby Blues DX7 모음"), "http://bobbyblues.recup.ch/yamaha_dx7/dx7_patches.html", u8 ("공개 DX7 패치 대형 모음") },
        };
    if (builtInId == "vial" || builtInId == "pulse-wave")
    {
        // Pulse Wave 는 .vital 을 자기 손잡이로 옮겨서 연다 (wave/PresetImport.h): 똑같지는 않다고 말해 둔다
        const auto moved = builtInId == "pulse-wave" ? u8 (" · 가까운 소리로 옮겨서 열어요") : juce::String();
        return {
            { u8 ("muted.io 무료 Vital 프리셋 50개"), "https://muted.io/vital-presets/",
              u8 ("개인·상업 작업에 자유 사용, 표기 의무 없음 (만든 이 안내)") + moved },
            { u8 ("Cool WAV · Vitality Vol. 3 (20개)"), "https://coolwav.gumroad.com/l/vitalityvol3", u8 ("0원부터 · CC0 샘플 사용") + moved },
            { u8 ("Vital 포럼 무료 프리셋"), "https://forum.vital.audio/", u8 ("올린 사람마다 조건이 달라요") + moved },
        };
    }
    if (builtInId == "nam")
        return {
            { u8 ("TONE3000 (NAM 모델·IR)"), "https://www.tone3000.com/",
              u8 ("모델마다 라이선스가 표시돼요 (T3K 등) · .nam은 모델, .wav는 캐비닛 IR") },
        };
    return {};
}
}
