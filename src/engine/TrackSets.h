#pragma once

#include "Session.h"

/** 세트: 쓰임새(보컬 · 킥 · 통기타 …)를 고르면 이펙트 몇 개와 울림 · 메아리가 맞춰진 값으로 한 번에 들어간다.
    소리를 듣고 저절로 정하는 것이 아니다: 고른 쓰임새마다 정해 둔 값이 있을 뿐이다 (docs/DESIGN.md '바꾸지 않는 것'). */
namespace pd::sets
{

struct Step
{
    const char* plugin;   // 내장 이펙트의 id
    const char* preset;   // 그 이펙트의 프리셋 이름
    std::vector<std::pair<const char*, float>> values = {}; // 프리셋에서 달리할 손잡이
};

struct Set
{
    const char* group;
    const char* name;
    const char* what;     // 한 줄 설명
    std::vector<Step> steps;
    float room = 0.0f, echo = 0.0f; // 리버브 · 딜레이 버스로 보내는 양 (0 … 1)
};

const std::vector<Set>& all();
/** 트랙의 이펙트를 이 세트로 바꾼다. 되돌리기 한 번 */
bool apply (Session&, te::AudioTrack&, const Set&);

} // namespace pd::sets
