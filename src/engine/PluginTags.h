#pragma once

#include <juce_core/juce_core.h>
#include <map>

/** 플러그인 이름만 보고는 찾기 어려우니, 쓰임새(보컬·드럼·공간감·따뜻하게…)로도 찾게 하는 꼬리표.
    브라우저의 필터 칩과 검색이 쓴다. 키는 엔진 이펙트 타입 이름(airwindows_…) 또는 내장 플러그인 id. */
namespace pd::tags
{

inline juce::StringArray split (const char* utf8) { return juce::StringArray::fromTokens (juce::String::fromUTF8 (utf8), ",", {}); }

inline const std::map<juce::String, juce::StringArray>& table()
{
    static const std::map<juce::String, juce::StringArray> t {
        // 엔진 이펙트 (Tracktion · Airwindows)
        { "4bandEq",                    split ("EQ,이퀄라이저,톤,보컬,마스터링,선명하게") },
        { "lowpass",                    split ("필터,로우컷,하이컷,어둡게") },
        { "airwindows_eq",              split ("EQ,이퀄라이저,톤,따뜻하게") },
        { "airwindows_highpass2",       split ("필터,로우컷,보컬,정리") },
        { "airwindows_air",             split ("고음,공기감,선명하게,보컬,마스터링") },
        { "airwindows_basskit",         split ("베이스,저음,서브,드럼") },
        { "compressor",                 split ("컴프,컴프레서,다이내믹,보컬,드럼,펀치") },
        { "airwindows_pressure4",       split ("컴프,컴프레서,드럼,펀치") },
        { "airwindows_buttercomp2",     split ("컴프,컴프레서,부드럽게,보컬,버스") },
        { "airwindows_varimu",          split ("컴프,컴프레서,따뜻하게,마스터링,버스") },
        { "airwindows_deess",           split ("디에서,치찰음,보컬") },
        { "reverb",                     split ("리버브,공간감,울림") },
        { "airwindows_pocketverbs",     split ("리버브,공간감,울림") },
        { "airwindows_nonlinearspace",  split ("리버브,공간감,넓게") },
        { "delay",                      split ("딜레이,에코,공간감") },
        { "airwindows_tapedelay",       split ("딜레이,에코,테이프,따뜻하게,로파이") },
        { "airwindows_starchild",       split ("딜레이,공간감,앰비언트") },
        { "chorus",                     split ("코러스,넓게,모듈레이션,기타") },
        { "phaser",                     split ("페이저,모듈레이션,기타") },
        { "airwindows_chorusensamble",  split ("코러스,넓게,패드") },
        { "airwindows_tremolo",         split ("트레몰로,모듈레이션,기타,건반") },
        { "airwindows_vibrato",         split ("비브라토,모듈레이션") },
        { "airwindows_wider",           split ("넓게,스테레오") },
        { "airwindows_density",         split ("새추레이션,따뜻하게,두껍게") },
        { "airwindows_purestdrive",     split ("드라이브,새추레이션,따뜻하게") },
        { "airwindows_drive",           split ("드라이브,디스토션,기타") },
        { "airwindows_mojo",            split ("새추레이션,따뜻하게") },
        { "airwindows_spiral2",         split ("새추레이션,부드럽게") },
        { "airwindows_derez2",          split ("로파이,비트크러셔") },
        { "airwindows_totape5",         split ("테이프,따뜻하게,로파이,마스터링") },
        { "airwindows_ironoxide5",      split ("테이프,따뜻하게") },
        { "airwindows_console5channel", split ("콘솔,아날로그,따뜻하게") },
        { "airwindows_console5buss",    split ("콘솔,아날로그,마스터링,버스") },
        { "airwindows_focus",           split ("새추레이션,선명하게") },
        { "pitchShifter",               split ("피치,음정,보컬") },

        // 내장 오픈소스 이펙트
        { "nam",            split ("기타,앰프,베이스,드라이브,디스토션,캐비닛,IR") },
        { "mda-ambience",   split ("리버브,공간감,드럼") },
        { "mda-delay",      split ("딜레이,에코,공간감") },
        { "mda-detune",     split ("넓게,두껍게,보컬,코러스") },
        { "mda-ringmod",    split ("링모듈레이터,효과음,금속") },
        { "mda-stereo",     split ("넓게,스테레오") },
        { "mda-image",      split ("넓게,스테레오,마스터링") },
        { "mda-dynamics",   split ("컴프,컴프레서,게이트,리미터,드럼") },
        { "mda-limiter",    split ("리미터,마스터링,음량") },
        { "pulse-master",   split ("마스터링,마스터,리미터,음량,EQ,톤,글루") },
        { "mda-overdrive",  split ("드라이브,따뜻하게,기타") },
        { "mda-bandisto",   split ("디스토션,멀티밴드,기타,베이스") },
        { "mda-degrade",    split ("로파이,비트크러셔") },
        { "mda-rezfilter",  split ("필터,레조넌스,신스,와우") },
        { "mda-subsynth",   split ("베이스,서브,저음,드럼") },
        { "mda-dither",     split ("디더,마스터링") },
        { "pulse-eq",        split ("EQ,이퀄라이저,로우컷,하이컷,필터,톤,보컬,드럼,베이스,기타,마스터링,선명하게,따뜻하게,다이내믹 EQ,미드사이드") },
        { "pulse-comp",      split ("컴프,컴프레서,다이내믹,디에서,치찰음,게이트,익스팬더,사이드체인,펌핑,보컬,드럼,베이스,기타,버스,글루,마스터링,펀치,따뜻하게") },
        { "pulse-shape",     split ("사이드체인,펌핑,게이트,트레몰로,필터,LFO,하우스,개러지,EDM,스터터,패드,베이스") },
        { "pulse-delay",     split ("딜레이,에코,메아리,핑퐁,테이프,리버스,공간감,보컬,기타,신스,로파이,넓게,덥") },
        { "pulse-motion",    split ("코러스,플랜저,페이저,비브라토,로터리,레슬리,앙상블,모듈레이션,넓게,패드,기타,건반") },
        { "pulse-drive",     split ("드라이브,디스토션,새추레이션,앰프,퍼즈,크런치,테이프,비트크러셔,로파이,기타,베이스,드럼,808,따뜻하게") },
        { "pulse-reverb",    split ("리버브,공간감,울림,홀,방,플레이트,스프링,게이트,쉬머,보컬,드럼,기타,오케스트라,앰비언트") },
        { "pulse-tune",      split ("음정,피치,튠,오토튠,보컬,노래,하드튠,포먼트,화음") },
        { "pulse-loudness",  split ("라우드니스,미터,LUFS,마스터링,음량") },
        { "dragonfly-hall",  split ("리버브,공간감,홀,보컬,오케스트라,피아노") },
        { "dragonfly-room",  split ("리버브,공간감,방,드럼,기타") },
        { "dragonfly-plate", split ("리버브,플레이트,보컬,드럼") },
        { "dragonfly-early", split ("리버브,공간감,초기 반사,위치감") },

        // 악기
        { "4osc:Bass",   split ("베이스,신스,4OSC,가벼움") },
        { "4osc:Lead",   split ("리드,신스,4OSC,가벼움") },
        { "4osc:Pad",    split ("패드,신스,4OSC,가벼움") },
        { "4osc:Keys",   split ("건반,신스,4OSC,가벼움") },
        { "4osc:Pluck",  split ("플럭,신스,4OSC,가벼움") },
        { "pulse-wave",  split ("웨이브테이블,신스,EDM,리드,베이스,패드,플럭,FM,아날로그,종,오르간,효과음,808,리스,워블,애시드,슈퍼소우,가벼움") },
        { "pulse-voice", split ("보컬,노래,목소리,가사,보컬로이드,우타우,UTAU,코러스,로봇,일본어,한국어") },
        { "dexed",       split ("FM,신스,전자피아노,벨,베이스,80년대") },
        { "obxf",        split ("아날로그,신스,패드,리드,브라스,80년대") },
        { "vial",        split ("웨이브테이블,신스,EDM,리드,베이스,패드,VitaRM,Vial,바이탈") },
        { "mda-epiano",  split ("피아노,전자피아노,로즈,건반,가벼움") },
        { "mda-piano",   split ("피아노,어쿠스틱,건반,가벼움") },
        { "mda-jx10",    split ("아날로그,신스,패드,리드,베이스,가벼움") },
        { "mda-dx10",    split ("FM,신스,벨,건반,가벼움") },
    };
    return t;
}

inline juce::StringArray tagsFor (const juce::String& key)
{
    const auto it = table().find (key);
    return it != table().end() ? it->second : juce::StringArray();
}

/** 필터 칩 (자주 찾는 쓰임새 순서). */
inline juce::StringArray effectChips()     { return split ("보컬,드럼,베이스,기타,마스터링,공간감,따뜻하게,선명하게,넓게,로파이"); }
inline juce::StringArray instrumentChips() { return split ("피아노,베이스,기타,드럼,현악,금관,목관,말렛,오르간,리드,패드,플럭,세계 악기,신스,FM,아날로그,가벼움"); }

/** 한국어·영어 어느 쪽으로 찾아도 맞게 (리버브 ↔ reverb). */
inline juce::StringArray synonyms (const juce::String& word)
{
    static const std::vector<juce::StringArray> groups {
        split ("리버브,reverb,울림,잔향,verb"), split ("딜레이,delay,에코,echo"), split ("컴프,컴프레서,compressor,comp"),
        split ("EQ,이퀄라이저,equalizer,이큐"), split ("피아노,piano,건반,keys"), split ("베이스,bass"), split ("드럼,drum,drums,킥,스네어"), split ("기타,guitar,gtr"), split ("현악,strings,string,스트링"), split ("금관,brass,브라스"), split ("목관,woodwind,wind"), split ("오르간,organ"), split ("벨,bell"), split ("플럭,pluck"), split ("색소폰,sax,saxophone"), split ("바이올린,violin"),
        split ("보컬,vocal,목소리,노래"), split ("공간감,space,ambience,앰비언스"), split ("따뜻하게,warm,웜"), split ("넓게,wide,wider,스테레오,stereo"),
        split ("드라이브,drive,overdrive,디스토션,distortion"), split ("필터,filter"), split ("리미터,limiter"), split ("코러스,chorus"),
        split ("신스,synth,신시사이저"), split ("패드,pad"), split ("리드,lead"), split ("로파이,lofi,lo-fi"), split ("테이프,tape"),
    };
    for (const auto& g : groups)
        if (g.contains (word, true))
            return g;
    return { word };
}

/** 검색어가 이 항목(제목·설명·분류·꼬리표)에 맞는지. 띄어 쓴 낱말은 모두 맞아야 한다. */
inline bool matches (const juce::String& query, const juce::String& haystack)
{
    const auto lower = haystack.toLowerCase();
    for (const auto& word : juce::StringArray::fromTokens (query.trim(), " ", {}))
    {
        bool any = false;
        for (const auto& s : synonyms (word.toLowerCase()))
            any = any || lower.contains (s.toLowerCase());
        if (! any)
            return false;
    }
    return true;
}

} // namespace pd::tags
