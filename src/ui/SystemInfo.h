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
/** 기기 전체 메모리 (MB). 0이면 모름. */
juce::int64 totalMemoryMB();
/** 시스템의 메모리 줄이기 요청(onTrimMemory)을 받기 시작한다 (메인 스레드에서 한 번). */
void watchMemory();
/** 같은 Wi-Fi 의 모두에게 보내는 소식(멀티캐스트)을 휴대폰이 거르지 않게 한다. 배터리를 더 쓰므로 Ableton Link 를 켠 동안만. */
void holdMulticast (bool hold);
/** 소리 장치(오디오 인터페이스 · 헤드셋)를 꽂거나 뺐다고 시스템이 알려 준 횟수. 안드로이드가 아니면 -1. */
int audioDeviceChanges();
/** 그 뒤 모인 가장 큰 요청 수준 (0 없음 · 5~15 실행 중 모자람 · 20 화면 뒤로 · 40~80 정리 직전). 가져가면 비운다. */
int takeMemoryTrimLevel();

/** 다른 앱에서 'Pulse로 열기' · '공유' 로 넘어온 파일 주소들 (content:// · file://). 한 번 가져가면 비운다. 안드로이드가 아니면 빈 목록. */
juce::StringArray takeSharedFiles();
/** 소리 파일이면 주소 앞에 이것이 붙어 온다 (PocketSystem.java 의 takeSharedUris). */
inline constexpr const char* sharedSoundPrefix = "sound:";
/** 안드로이드 content:// 주소의 파일을 destDir 안으로 복사한다 (ContentResolver). 실패하거나 안드로이드가 아니면 빈 File. */
juce::File copyContentUri (const juce::String& uri, const juce::File& destDir);
/** 파일을 모두가 보는 폴더에 넣는다: 소리는 음악 폴더(Music/Pulse), 나머지는 다운로드(Download/Pulse). 그 content:// 주소.
    안드로이드 10 미만이거나 실패하면 빈 글자. 큰 파일일 수 있으니 뒤의 스레드에서 부른다. */
juce::String saveToShared (const juce::File&, const juce::String& name, const juce::String& mime);
/** saveToShared 가 준 주소를 시스템 공유 창으로 (카카오톡 · 드라이브 · 메일 …). 메시지 스레드. */
bool shareUri (const juce::String& uri, const juce::String& mime, const juce::String& title);
/** 이름으로 정한 MIME ("audio/wav" …) */
juce::String mimeOf (const juce::String& fileName);
/** 시험용: 다른 앱에서 넘어온 것처럼. */
void pretendShared (const juce::String& url);

/** 액티비티가 닫히는 중인지 (뒤로 간 것이 아니라 끝나는 것). 안드로이드가 아니면 false. */
bool isClosing();

/** 글자를 치는 키보드가 달려 있는지 (블루투스 · 커버 …). 안드로이드가 아니면 true. */
bool hasKeyboard();

/** 이 앱이 맨 앞에 있는지 (다른 앱이나 시스템의 화면이 위에 있지 않은지). 안드로이드가 아니면 true. */
bool isInFront();

/** 시험용: 다른 화면을 앱 위에 띄운다 / 닫는다 (앱이 뒤로 갔다 온다). 안드로이드가 아니면 false. */
bool coverForTest (bool cover);

/** 화면 스레드의 자바 스택 (기기 시험의 기록용, StallTrace.h). 어느 스레드에서나. 안드로이드가 아니면 빈 글자. */
juce::String mainThreadJavaStack();

/** 제조사 · 모델 · 칩 ("samsung", "SM-X920", "MediaTek MT6989"). */
juce::StringArray deviceAndChip();
/** 칩 이름으로 짐작한 계열 ("Snapdragon", "Dimensity", "Exynos", "Tensor", 모르면 빈 문자열). */
juce::String chipFamily (const juce::String& chip);
}
