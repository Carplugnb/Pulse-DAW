#pragma once

#include <juce_core/juce_core.h>

/** 기기 상태와 시스템 설정 (안드로이드는 android/java/.../PocketSystem.java, 다른 곳은 무난한 값). */
namespace pd::systeminfo
{
/** 배터리 최적화에서 빠져 있는지 (백그라운드에서 끊기지 않게). 안드로이드가 아니면 true. */
bool batteryUnrestricted();
/** 시스템 확인 창을 띄운다 (안 되면 앱 정보 화면). */
void requestBatteryUnrestricted();
/** 앱 정보 화면 (삼성 '절전 앱' 등). */
void openAppSettings();
/** 발열: -1 모름, 0 없음 … 3 심함 … 6 꺼짐 직전. */
int thermalStatus();
/** 쓸 수 있는 메모리 (MB). 시스템이 모자라다고 보면 음수. 0이면 모름. */
juce::int64 availableMemoryMB();
/** 제조사 · 모델 · 칩 ("samsung", "SM-X920", "MediaTek MT6989"). */
juce::StringArray deviceAndChip();
/** 칩 이름으로 짐작한 계열 ("Snapdragon", "Dimensity", "Exynos", "Tensor", 모르면 빈 문자열). */
juce::String chipFamily (const juce::String& chip);
}
