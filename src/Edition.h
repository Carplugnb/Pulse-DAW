#pragma once

/** 이 빌드에 무엇이 들어 있는지. 값은 빌드가 정한다: CMakeLists.txt 의 -DPULSE_EDITION=open|closed, tools/gen_jucer.py --edition --store.

    PULSE_GPL_PARTS  1  공개판 (GPL-3.0-or-later): VitaRM · Dexed · OB-Xf · Dragonfly 가 함께 들어간다
                     0  소스를 닫고 파는 판: GPL · LGPL 부품이 하나도 들어가지 않는다 (tools/parts.py check 가 컴파일러가 읽은 파일로 확인한다)
    PULSE_LINK       1  Ableton Link 가 들어간다. GPL 이거나 Ableton 과 따로 계약해야 한다
    PULSE_WIN_LOCAL  1  Windows 플러그인을 이 앱 안에서 돌린다 (Wine · X 서버 · 런타임 내려받기). 0 이면 따로 까는 앱이 돌린다
    PULSE_STORE      1  구글 플레이에 올리는 빌드: 앱이 스스로를 바꾸지 않고, 실행할 코드를 내려받지 않는다
    PULSE_CHATGPT_PLAN 1  AI 대화에서 'ChatGPT 로 계속하기' (사용자의 ChatGPT 요금제로). OpenAI 가 오픈소스 프로젝트와 혼자 쓰는 앱에 열어 둔 길이다.
                       0  돈을 받고 파는 판: OpenAI 에 따로 신청해서 허락을 받을 때까지 API 키로만 (docs/EDITIONS.md) */
#ifndef PULSE_GPL_PARTS
 #define PULSE_GPL_PARTS 1
#endif
#ifndef PULSE_LINK
 #define PULSE_LINK PULSE_GPL_PARTS
#endif
#ifndef PULSE_STORE
 #define PULSE_STORE 0
#endif
#ifndef PULSE_WIN_LOCAL
 #define PULSE_WIN_LOCAL (PULSE_GPL_PARTS && ! PULSE_STORE)
#endif

#ifndef PULSE_CHATGPT_PLAN
 #define PULSE_CHATGPT_PLAN (! PULSE_STORE)
#endif

// 앱의 이름표 (applicationId). 두 판을 함께 깔 수 있게 다르다: 닫힌 판은 공개판에 Windows 플러그인을 맡긴다 (src/bridge/AddOn.h).
// tools/gen_jucer.py 가 여기서 읽는다. 한 번 스토어에 올린 것은 바꿀 수 없다.
#if PULSE_GPL_PARTS
 #define PULSE_APP_ID "com.pocketdaw.app"
#else
 #define PULSE_APP_ID "com.semantilabs.daw"
#endif

namespace pd::edition
{
constexpr bool gplParts = PULSE_GPL_PARTS != 0;
constexpr bool link = PULSE_LINK != 0;
constexpr bool store = PULSE_STORE != 0;
constexpr bool chatGptPlan = (PULSE_CHATGPT_PLAN) != 0;
constexpr bool windowsHere = PULSE_WIN_LOCAL != 0;
constexpr bool selfUpdate = ! store; // 받는 곳은 판마다 다르다 (src/ui/Updater.h 의 Channel)
} // namespace pd::edition
