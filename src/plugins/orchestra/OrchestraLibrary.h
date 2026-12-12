#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace pd::orchestra
{

/** 오케스트라 샘플 라이브러리 (SFZ) 목록과 악기·주법 찾기.

    앱 데이터의 Instruments/<묶음 id>/ 아래에 SFZ 라이브러리를 둔다. Pulse는 라이브러리를 앱에 넣어 배포하지 않고,
    사용자가 원래 배포처에서 받은 것을 앱이 받아 주거나(VSCO 2 CE, GitHub) 사용자가 zip을 가져온다(VPO 등).

    SFZ 파일 이름에서 악기(같은 줄기)와 주법을 알아낸다.
      VSCO 2 CE: ViolinEnsSusVib.sfz → 악기 ViolinEns, 주법 sustain-vib  (CamelCase 끝말)
      VPO:       1st-violins-SEC-staccato.sfz → 악기 1st-violins-SEC, 주법 staccato  (- 로 나뉜 낱말)
      NBO 등:    cellos_pizzi.sfz → 악기 cellos, 주법 pizzicato
    여러 주법을 한 파일에 키스위치로 묶은 것(-KS)은 따로 쓰지 않는다 (주법을 파일별로 나눠 Pulse가 고르므로). */

struct Articulation
{
    juce::String id;        // "staccato"
    juce::String name;      // "스타카토"
    juce::String shortName; // "Stac" (피아노롤 노트 안에 쓰는 짧은 이름)
    juce::File sfz;
};

struct Instrument
{
    juce::String key;     // "vsco2ce/ViolinEns" (프로젝트에 저장되는 값)
    juce::String name;    // "바이올린 섹션"
    juce::String packId;  // "vsco2ce"
    int family = 9;       // 정렬용: 0 현 1 목관 2 금관 3 타악 4 건반 9 기타
    std::vector<Articulation> articulations;

    juce::String displayName() const; // "바이올린 섹션 · VSCO"
};

/** 라이브러리 묶음 하나 (배포처·라이선스·고지문). */
struct Pack
{
    juce::String id;          // "vsco2ce"
    juce::String name;        // "VSCO 2 Community Edition"
    juce::String shortName;   // "VSCO"
    juce::String licence;     // "CC0 1.0"
    juce::String homepage;    // 원래 배포 페이지
    juce::String downloadUrl; // 앱이 직접 받을 수 있으면 그 주소 (없으면 사용자가 zip을 가져온다)
    juce::String notice;      // 처음 불러올 때·렌더링할 때 보여 줄 고지문
};

/** 알려진 묶음들 (VSCO 2 CE, VPO, 그 밖에 가져온 SFZ). */
const std::vector<Pack>& knownPacks();
const Pack* findPack (const juce::String& id);

/** 앱 데이터의 Instruments 폴더 (없으면 만든다). */
juce::File libraryFolder();
juce::File packFolder (const juce::String& packId);
bool isPackInstalled (const juce::String& packId);

/** sfizz 엔진 자체의 고지문 (BSD-2). */
juce::String engineNotice();

//==============================================================================
/** 파일 이름 하나를 읽은 결과. */
struct ParsedName
{
    juce::String stem;    // 악기 줄기
    juce::String artId;   // 주법 id
    bool skip = false;    // 키스위치 묶음(-KS) 등 따로 쓰지 않는 파일
};
ParsedName parseSfzName (const juce::String& fileNameWithoutExtension);

/** 주법 id → 보이는 이름·짧은 이름·정렬 순서. */
juce::String articulationName (const juce::String& id);
juce::String articulationShortName (const juce::String& id);
int articulationOrder (const juce::String& id);

/** 악기 줄기 → 보이는 이름("바이올린 섹션")과 갈래. */
juce::String instrumentName (const juce::String& stem, int* familyOut = nullptr);

//==============================================================================
/** 설치된 묶음을 훑어 만든 악기 목록. 메시지 스레드에서 쓴다. */
class Library
{
public:
    static Library& get();

    /** 폴더를 다시 훑는다 (설치·가져오기 뒤). 처음 쓸 때는 알아서 한 번 훑는다. */
    void rescan();
    const std::vector<Instrument>& instruments();
    const Instrument* find (const juce::String& key);

    /** 한 폴더만 훑어 악기 목록을 만든다 (시험용·rescan 내부). */
    static std::vector<Instrument> scanFolder (const juce::File& folder, const juce::String& packId);

    /** 바뀔 때마다 늘어난다 (화면이 목록을 다시 읽을지 판단). */
    int generation() const { return generation_; }

private:
    std::vector<Instrument> instruments_;
    bool scanned_ = false;
    int generation_ = 0;
};

} // namespace pd::orchestra
