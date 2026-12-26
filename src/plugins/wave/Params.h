#pragma once

#include "../OwnProcessor.h"
#include <array>

namespace pd::wave
{

/** 손잡이 번호. 오실레이터 둘 · 필터 둘 · 엔벨로프 셋 · LFO 넷은 같은 차례로 되풀이된다 (oscSize 등만큼 건너뛴다). */
enum Param
{
    aOn, aPos, aSemi, aFine, aLevel, aPan, aVoices, aDetune, aBlend, aSpread, aPhase, aRandom, aWarp, aWarpAmount, aRoute,
    bOn, bPos, bSemi, bFine, bLevel, bPan, bVoices, bDetune, bBlend, bSpread, bPhase, bRandom, bWarp, bWarpAmount, bRoute,
    subShape, subOctave, subLevel, subRoute,
    noiseKind, noiseLevel, noiseTone, noiseRoute,
    f1Kind, f1Cut, f1Reso, f1Drive, f1Key, f1Mix,
    f2Kind, f2Cut, f2Reso, f2Drive, f2Key, f2Mix,
    filterOrder,
    e1A, e1H, e1D, e1S, e1R, e1Curve,
    e2A, e2H, e2D, e2S, e2R, e2Curve,
    e3A, e3H, e3D, e3S, e3R, e3Curve,
    l1Rate, l1Sync, l1Shape, l1Mode, l1Rise,
    l2Rate, l2Sync, l2Shape, l2Mode, l2Rise,
    l3Rate, l3Sync, l3Shape, l3Mode, l3Rise,
    l4Rate, l4Sync, l4Shape, l4Mode, l4Rise,
    macro1, macro2, macro3, macro4,
    voiceCount, voiceMode, glide, glideAlways, bendRange, velocity, tune, drift, volume,
    driveKind, driveAmount, driveTone, driveMix,
    squash,
    chorusRate, chorusDepth, chorusMix,
    phaserRate, phaserDepth, phaserFeedback, phaserMix,
    delayTime, delayFeedback, delayTone, delayWide, delayMix,
    reverbKind, reverbSize, reverbDecay, reverbMix,
    eqLow, eqMid, eqHigh,
    numParams
};
constexpr int oscSize = bOn - aOn, filterSize = f2Kind - f1Kind, envSize = e2A - e1A, lfoSize = l2Rate - l1Rate;

/** 움직이는 것 (보내는 쪽) */
enum Source { off, env1, env2, env3, lfo1, lfo2, lfo3, lfo4, velocitySource, keySource, wheel, pressure, randomSource, macroA, macroB, macroC, macroD, numSources };
inline const char* sourceName (int s)
{
    static constexpr const char* names[numSources] = { "없음", "엔벨로프 1", "엔벨로프 2", "엔벨로프 3", "LFO 1", "LFO 2", "LFO 3", "LFO 4", "세기", "건반", "모드 휠", "누르기",
                                                       "음마다 다르게", "매크로 1", "매크로 2", "매크로 3", "매크로 4" };
    return names[s < 0 || s >= numSources ? 0 : s];
}
inline const char* sourceId (int s)
{
    static constexpr const char* ids[numSources] = { "off", "env1", "env2", "env3", "lfo1", "lfo2", "lfo3", "lfo4", "velocity", "key", "wheel", "pressure", "random", "m1", "m2", "m3", "m4" };
    return ids[s < 0 || s >= numSources ? 0 : s];
}

enum WarpKind { noWarp, syncWarp, bendWarp, squeezeWarp, leanWarp, mirrorWarp, stepWarp, fmWarp, ringWarp, amWarp, numWarps };
enum FilterKind { filterOff, low12, low24, ladder, high12, high24, band12, notch, comb, combInverse, vowelFilter, phaserFilter, numFilters };
enum Route { toFilter1, toFilter2, toBoth, direct };

inline const std::vector<const char*>& beatNames()
{
    static const std::vector<const char*> names { "초마다 (Hz)", "8마디", "4마디", "2마디", "1마디", "1/2", "1/2 셋잇단", "1/4", "1/4 점", "1/4 셋잇단", "1/8", "1/8 점", "1/8 셋잇단", "1/16", "1/16 셋잇단", "1/32" };
    return names;
}
/** 위 이름마다 한 바퀴의 길이 (4분음표) */
inline float beatLength (int i)
{
    static constexpr float beats[] = { 0, 32, 16, 8, 4, 2, 4.0f / 3.0f, 1, 1.5f, 2.0f / 3.0f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f };
    return beats[i < 0 || i > 15 ? 0 : i];
}

inline std::vector<own::Knob> knobTable()
{
    using U = own::Knob::Unit;
    std::vector<own::Knob> k;
    k.reserve (numParams);
    static const std::vector<const char*> warps { "없음", "싱크", "휘기", "좁히기", "기울이기", "접어 돌리기", "계단", "FM (다른 쪽)", "링 (다른 쪽)", "AM (다른 쪽)" };
    static const std::vector<const char*> routes { "필터 1", "필터 2", "둘 다", "바로" };
    static const char* oscIds[2][oscSize] = {
        { "a_on", "a_pos", "a_semi", "a_fine", "a_level", "a_pan", "a_voices", "a_detune", "a_blend", "a_spread", "a_phase", "a_random", "a_warp", "a_warpamt", "a_route" },
        { "b_on", "b_pos", "b_semi", "b_fine", "b_level", "b_pan", "b_voices", "b_detune", "b_blend", "b_spread", "b_phase", "b_random", "b_warp", "b_warpamt", "b_route" } };
    static const char* oscNames[2][oscSize] = {
        { "A 켜기", "A 파형 자리", "A 음높이", "A 미세", "A 음량", "A 좌우", "A 겹 수", "A 벌어짐", "A 겹 섞기", "A 퍼짐", "A 시작 위상", "A 위상 흩기", "A 비틀기", "A 비트는 양", "A 보낼 곳" },
        { "B 켜기", "B 파형 자리", "B 음높이", "B 미세", "B 음량", "B 좌우", "B 겹 수", "B 벌어짐", "B 겹 섞기", "B 퍼짐", "B 시작 위상", "B 위상 흩기", "B 비틀기", "B 비트는 양", "B 보낼 곳" } };
    for (int o = 0; o < 2; ++o)
    {
        const auto& id = oscIds[o];
        const auto& n = oscNames[o];
        k.push_back ({ id[0], n[0], 0, 1, o == 0 ? 1.0f : 0.0f, U::plain, 0, {}, true });
        k.push_back ({ id[1], n[1], 0, 1, 0, U::percent });
        k.push_back ({ id[2], n[2], -36, 36, 0, U::semitones });
        k.push_back ({ id[3], n[3], -100, 100, 0, U::cents });
        k.push_back ({ id[4], n[4], 0, 1, 0.75f, U::percent });
        k.push_back ({ id[5], n[5], -1, 1, 0, U::percent });
        k.push_back ({ id[6], n[6], 1, 16, 1, U::whole });
        k.push_back ({ id[7], n[7], 0, 100, 12, U::cents, 16 });
        k.push_back ({ id[8], n[8], 0, 1, 0.7f, U::percent });
        k.push_back ({ id[9], n[9], 0, 1, 0.6f, U::percent });
        k.push_back ({ id[10], n[10], 0, 1, 0, U::percent });
        k.push_back ({ id[11], n[11], 0, 1, 1, U::percent });
        k.push_back ({ id[12], n[12], 0, numWarps - 1, 0, U::plain, 0, warps });
        k.push_back ({ id[13], n[13], 0, 1, 0, U::percent });
        k.push_back ({ id[14], n[14], 0, 3, 0, U::plain, 0, routes });
    }
    k.push_back ({ "sub_shape", "서브 모양", 0, 3, 0, U::plain, 0, { "사인", "세모", "톱니", "네모" } });
    k.push_back ({ "sub_octave", "서브 옥타브", -3, 0, -1, U::whole });
    k.push_back ({ "sub_level", "서브 음량", 0, 1, 0, U::percent });
    k.push_back ({ "sub_route", "서브 보낼 곳", 0, 3, 3, U::plain, 0, routes });
    k.push_back ({ "noise_kind", "노이즈 종류", 0, 5, 0, U::plain, 0, { "하얀", "분홍", "갈색", "먼지", "바람", "디지털" } });
    k.push_back ({ "noise_level", "노이즈 음량", 0, 1, 0, U::percent });
    k.push_back ({ "noise_tone", "노이즈 밝기", 0, 1, 0.8f, U::percent });
    k.push_back ({ "noise_route", "노이즈 보낼 곳", 0, 3, 0, U::plain, 0, routes });
    static const std::vector<const char*> filters { "끔", "로우패스 12", "로우패스 24", "사다리 (따뜻함)", "하이패스 12", "하이패스 24", "밴드패스", "노치", "빗살", "빗살 (뒤집힘)", "모음", "페이저" };
    static const char* filterIds[2][filterSize] = { { "f1_kind", "f1_cut", "f1_reso", "f1_drive", "f1_key", "f1_mix" }, { "f2_kind", "f2_cut", "f2_reso", "f2_drive", "f2_key", "f2_mix" } };
    static const char* filterNames[2][filterSize] = { { "필터 1 종류", "필터 1 밝기", "필터 1 울림", "필터 1 밀기", "필터 1 건반 따라", "필터 1 섞기" },
                                                      { "필터 2 종류", "필터 2 밝기", "필터 2 울림", "필터 2 밀기", "필터 2 건반 따라", "필터 2 섞기" } };
    for (int f = 0; f < 2; ++f)
    {
        k.push_back ({ filterIds[f][0], filterNames[f][0], 0, numFilters - 1, f == 0 ? (float) low24 : 0.0f, U::plain, 0, filters });
        k.push_back ({ filterIds[f][1], filterNames[f][1], 20, 20000, 20000, U::hertz, 632.0f });
        k.push_back ({ filterIds[f][2], filterNames[f][2], 0, 1, 0.1f, U::percent });
        k.push_back ({ filterIds[f][3], filterNames[f][3], 0, 24, 0, U::db });
        k.push_back ({ filterIds[f][4], filterNames[f][4], 0, 1, 0, U::percent });
        k.push_back ({ filterIds[f][5], filterNames[f][5], 0, 1, 1, U::percent });
    }
    k.push_back ({ "filter_order", "필터 잇기", 0, 1, 0, U::plain, 0, { "차례로", "나란히" } });
    static const char* envIds[3][envSize] = { { "e1_a", "e1_h", "e1_d", "e1_s", "e1_r", "e1_curve" }, { "e2_a", "e2_h", "e2_d", "e2_s", "e2_r", "e2_curve" }, { "e3_a", "e3_h", "e3_d", "e3_s", "e3_r", "e3_curve" } };
    static const char* envNames[3][envSize] = { { "음량 어택", "음량 홀드", "음량 디케이", "음량 서스테인", "음량 릴리즈", "음량 휘어짐" },
                                                { "엔벨로프 2 어택", "엔벨로프 2 홀드", "엔벨로프 2 디케이", "엔벨로프 2 서스테인", "엔벨로프 2 릴리즈", "엔벨로프 2 휘어짐" },
                                                { "엔벨로프 3 어택", "엔벨로프 3 홀드", "엔벨로프 3 디케이", "엔벨로프 3 서스테인", "엔벨로프 3 릴리즈", "엔벨로프 3 휘어짐" } };
    for (int e = 0; e < 3; ++e)
    {
        k.push_back ({ envIds[e][0], envNames[e][0], 0, 16, 0.002f, U::seconds, 0.35f });
        k.push_back ({ envIds[e][1], envNames[e][1], 0, 4, 0, U::seconds, 0.3f });
        k.push_back ({ envIds[e][2], envNames[e][2], 0.002f, 16, e == 0 ? 0.5f : 0.4f, U::seconds, 0.5f });
        k.push_back ({ envIds[e][3], envNames[e][3], 0, 1, e == 0 ? 1.0f : 0.0f, U::percent });
        k.push_back ({ envIds[e][4], envNames[e][4], 0.002f, 16, 0.12f, U::seconds, 0.5f });
        k.push_back ({ envIds[e][5], envNames[e][5], 0, 1, 0.55f, U::percent });
    }
    static const std::vector<const char*> shapes { "사인", "세모", "톱니 ↗", "톱니 ↘", "네모", "계단 무작위", "흐르는 무작위", "그리기" };
    static const char* lfoIds[4][lfoSize] = { { "l1_rate", "l1_sync", "l1_shape", "l1_mode", "l1_rise" }, { "l2_rate", "l2_sync", "l2_shape", "l2_mode", "l2_rise" },
                                              { "l3_rate", "l3_sync", "l3_shape", "l3_mode", "l3_rise" }, { "l4_rate", "l4_sync", "l4_shape", "l4_mode", "l4_rise" } };
    static const char* lfoNames[4][lfoSize] = { { "LFO 1 빠르기", "LFO 1 박자", "LFO 1 모양", "LFO 1 방식", "LFO 1 서서히" }, { "LFO 2 빠르기", "LFO 2 박자", "LFO 2 모양", "LFO 2 방식", "LFO 2 서서히" },
                                                { "LFO 3 빠르기", "LFO 3 박자", "LFO 3 모양", "LFO 3 방식", "LFO 3 서서히" }, { "LFO 4 빠르기", "LFO 4 박자", "LFO 4 모양", "LFO 4 방식", "LFO 4 서서히" } };
    for (int l = 0; l < 4; ++l)
    {
        k.push_back ({ lfoIds[l][0], lfoNames[l][0], 0.02f, 40, l == 0 ? 5.0f : 1.0f, U::hertz, 2.0f });
        k.push_back ({ lfoIds[l][1], lfoNames[l][1], 0, 15, 0, U::plain, 0, beatNames() });
        k.push_back ({ lfoIds[l][2], lfoNames[l][2], 0, 7, 0, U::plain, 0, shapes });
        k.push_back ({ lfoIds[l][3], lfoNames[l][3], 0, 2, 0, U::plain, 0, { "음마다 처음부터", "계속 돌기", "한 번만" } });
        k.push_back ({ lfoIds[l][4], lfoNames[l][4], 0, 8, 0, U::seconds, 1.0f });
    }
    k.push_back ({ "m1", "매크로 1", 0, 1, 0, U::percent });
    k.push_back ({ "m2", "매크로 2", 0, 1, 0, U::percent });
    k.push_back ({ "m3", "매크로 3", 0, 1, 0, U::percent });
    k.push_back ({ "m4", "매크로 4", 0, 1, 0, U::percent });
    k.push_back ({ "voices", "함께 울리는 음", 1, 32, 16, U::whole });
    k.push_back ({ "mode", "연주 방식", 0, 2, 0, U::plain, 0, { "폴리", "모노", "레가토" } });
    k.push_back ({ "glide", "글라이드", 0, 2, 0, U::seconds, 0.2f });
    k.push_back ({ "glide_always", "늘 글라이드", 0, 1, 0, U::plain, 0, {}, true });
    k.push_back ({ "bend", "벤드 폭", 0, 24, 2, U::semitones });
    k.push_back ({ "velocity", "세기 감도", 0, 1, 0.5f, U::percent });
    k.push_back ({ "tune", "전체 음높이", -12, 12, 0, U::semitones });
    k.push_back ({ "drift", "아날로그 흔들림", 0, 1, 0.1f, U::percent });
    k.push_back ({ "volume", "전체 음량", -36, 12, 0, U::db, -6.0f });
    k.push_back ({ "drive_kind", "드라이브 종류", 0, 5, 0, U::plain, 0, { "따뜻하게", "진공관", "딱딱하게", "접기", "비트 줄이기", "퍼즈" } });
    k.push_back ({ "drive", "드라이브", 0, 1, 0, U::percent });
    k.push_back ({ "drive_tone", "드라이브 밝기", 0, 1, 1, U::percent });
    k.push_back ({ "drive_mix", "드라이브 섞기", 0, 1, 1, U::percent });
    k.push_back ({ "squash", "꽉 누르기", 0, 1, 0, U::percent });
    k.push_back ({ "chorus_rate", "코러스 빠르기", 0.05f, 6, 0.6f, U::hertz, 0.8f });
    k.push_back ({ "chorus_depth", "코러스 깊이", 0, 1, 0.5f, U::percent });
    k.push_back ({ "chorus_mix", "코러스 양", 0, 1, 0, U::percent });
    k.push_back ({ "phaser_rate", "페이저 빠르기", 0.02f, 8, 0.4f, U::hertz, 0.6f });
    k.push_back ({ "phaser_depth", "페이저 깊이", 0, 1, 0.6f, U::percent });
    k.push_back ({ "phaser_feedback", "페이저 되먹임", 0, 0.95f, 0.4f, U::percent });
    k.push_back ({ "phaser_mix", "페이저 양", 0, 1, 0, U::percent });
    k.push_back ({ "delay_time", "딜레이 길이", 1, 15, 10, U::plain, 0, beatNames() });
    k.push_back ({ "delay_feedback", "딜레이 되먹임", 0, 0.95f, 0.4f, U::percent });
    k.push_back ({ "delay_tone", "딜레이 밝기", 0, 1, 0.5f, U::percent });
    k.push_back ({ "delay_wide", "딜레이 좌우", 0, 1, 1, U::percent });
    k.push_back ({ "delay_mix", "딜레이 양", 0, 1, 0, U::percent });
    k.push_back ({ "reverb_kind", "리버브 종류", 0, 4, 2, U::plain, 0, { "방", "챔버", "홀", "대성당", "플레이트" } });
    k.push_back ({ "reverb_size", "리버브 크기", 0, 1, 0.5f, U::percent });
    k.push_back ({ "reverb_decay", "리버브 길이", 0.1f, 20, 2.2f, U::seconds, 2.2f });
    k.push_back ({ "reverb_mix", "리버브 양", 0, 1, 0, U::percent });
    k.push_back ({ "eq_low", "저음", -12, 12, 0, U::db });
    k.push_back ({ "eq_mid", "중음", -12, 12, 0, U::db });
    k.push_back ({ "eq_high", "고음", -12, 12, 0, U::db });
    jassert ((int) k.size() == numParams);
    return k;
}

/** 모듈레이션이 이 손잡이를 움직일 수 있는지 (고르는 것 · 켜고 끄는 것 · 음을 낼 때 정해지는 것은 아니다) */
inline bool canMove (int p)
{
    if (p < bOn + oscSize)
    {
        const auto i = p % oscSize;
        return i == aPos || (i >= aSemi && i <= aPan) || (i >= aDetune && i <= aSpread) || i == aWarpAmount;
    }
    if (p >= f1Kind && p < filterOrder)
    {
        const auto i = (p - f1Kind) % filterSize;
        return i != 0 && i != 4;
    }
    if (p >= l1Rate && p < macro1)
        return (p - l1Rate) % lfoSize == 0;
    if (p >= e1A && p < l1Rate)
        return (p - e1A) % envSize != 5;
    switch (p)
    {
        case subLevel: case noiseLevel: case noiseTone: case tune: case volume: case driveAmount: case driveTone: case driveMix: case squash:
        case chorusRate: case chorusDepth: case chorusMix: case phaserRate: case phaserDepth: case phaserFeedback: case phaserMix:
        case delayFeedback: case delayTone: case delayMix: case reverbSize: case reverbDecay: case reverbMix: case eqLow: case eqMid: case eqHigh:
            return true;
        default: return false;
    }
}
/** 전체에 하나뿐인 이펙트의 손잡이인지 (음마다가 아니라 전체 LFO · 매크로로만 움직인다) */
inline bool isGlobal (int p) { return p >= volume; }

} // namespace pd::wave
