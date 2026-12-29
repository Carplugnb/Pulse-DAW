#pragma once

namespace pd
{
namespace test { struct Checker; }

/** AI 가 곡을 읽고 쓰는 글: 자리 · 음 이름 · 칸 · 이어 쓰기 · 목록. 틀린 글에는 고칠 수 있는 말을 돌려주는지도. PD_SELFTEST_ONLY=ai */
void selfTestAiText (test::Checker&);

/** 도구 하나하나로 곡 하나를 만들어 본다: 적은 대로 되는지, 안 되는 것은 까닭을 말하고 아무것도 바꾸지 않는지 */
void selfTestAiTools (test::Checker&);

/** 듣고 재는 것과 마스터링: 만들어 넣은 문제(너무 큰 트랙 · 겹치는 낮은음)를 찾아내는지 */
void selfTestAiListening (test::Checker&);

/** MCP 의 말: 두 시대의 인사 · 도구 목록 · 부르기 · 틀린 요청에 주는 답 */
void selfTestAiEndpoint (test::Checker&);

/** 말이 오가는 길: WebSocket, 중계 서버와의 약속(끊겨도 꼭 한 번), 같은 Wi-Fi 의 서버, 켜고 끄기 */
void selfTestAiLink (test::Checker&);

/** Pulse 안의 대화창: 조금씩 오는 답 · 로그인과 키 · 세 서비스의 말 · 부탁하고 고치고 답하는 한 바퀴 (기기 안의 흉내 서버와). PD_SELFTEST_ONLY=chat */
void selfTestAiChat (test::Checker&);

} // namespace pd
