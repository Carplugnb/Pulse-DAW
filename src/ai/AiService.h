#pragma once
#include <juce_core/juce_core.h>

/** Pulse 를 AI 와 이어 둔 채 다른 앱(Claude …)으로 갔을 때 안드로이드가 Pulse 를 얼리지 않게 한다 (AiService.java). 데스크톱에서는 아무것도 하지 않는다. */
namespace pd::ai::service
{
/** 사람이 연결을 켰을 때: 뒤에 있는 동안 보일 알림을 허락받는다 */
void prepare();
/** 앱이 앞에 있거나 막 뒤로 갈 때만 시작할 수 있다. 시작했으면 true */
bool start();
void stop();
/** 사람이 알림에서 '끄기' 를 눌렀는지 (한 번 알려 주고 잊는다) */
bool takeOffAsked();
/** 도구를 돌리는 동안 기기가 잠들지 않게 */
void stayAwake (bool);
} // namespace pd::ai::service
