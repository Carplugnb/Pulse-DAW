#pragma once
#include <functional>
#include <juce_core/juce_core.h>

/** 다른 앱(Claude · 브라우저 …)에 가 있는 동안 안드로이드가 Pulse 를 얼리지 않게 한다 (AiService.java). 그동안 알림이 보이고, 거기서 끌 수 있다.
    데스크톱에서는 아무것도 하지 않는다. 모두 메시지 스레드에서. */
namespace pd::ai::service
{
enum class Why
{
    link,   // AI 앱이 부르기를 기다린다
    talk,   // 대화창의 AI 가 일하는 중이다
    signIn  // 브라우저에서 로그인하고 돌아오기를 기다린다
};
/** 이 까닭으로 뒤에서도 살아 있어야 한다. off: 사람이 알림에서 '끄기' 를 눌렀을 때 */
void want (Why, std::function<void()> off);
void enough (Why);
/** 앱이 뒤로 갔다 · 돌아왔다. 파일 고르기처럼 금방 돌아올 때는 알림이 번쩍이지 않게 조금 뒤에 시작한다 */
void setAway (bool);

/** 사람이 처음 켰을 때: 뒤에 있는 동안 보일 알림을 허락받는다 */
void prepare();
/** 도구를 돌리는 동안 기기가 잠들지 않게 */
void stayAwake (bool);
} // namespace pd::ai::service
