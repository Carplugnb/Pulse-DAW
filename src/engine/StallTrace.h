#pragma once
#include <juce_core/juce_core.h>

/** 화면 스레드가 굳어 있는 동안 어느 함수에 있는지 스택을 떠서 남긴다 (기기 시험에서만 켠다).

    PerfLog 의 STALL 은 끝난 뒤에 "300ms 굳었다" 만 안다. 기기에서만 굳는 곳(창 만들기 · 오디오 장치 · 드라이버)은 그것으로 찾을 수 없었다.
    30Hz 타이머가 0.09초 넘게 돌지 않으면 지켜보는 스레드가 5ms 마다 화면 스레드에 신호를 보내 돌아갈 자리들을 적는다.
    남는 것은 라이브러리 이름과 그 안의 자리뿐이다. 함수 이름은 tools/stall_report.py 가 CI 의 기호 목록(symbols)으로 붙인다. */
namespace pd::stalltrace
{

/** 화면 스레드에서, 앱이 켜지자마자. 켜지는 동안(첫 beat 까지)은 통째로 적는다. */
void start (const juce::File& file);
/** 화면 스레드가 메시지를 돌고 있다 (30Hz 타이머) */
void beat();
void stop();
bool running();

/** 이제부터 화면 스레드가 ms 넘게 굳으면 끝나기를 기다리지 않고 바로, 모든 스레드가 어디에 있는지 적는다 (파일과 logcat 의 STUCK 줄).
    그러고도 20초를 더 굳어 있으면 시나리오를 실패로 적고 프로세스를 끝낸다: 다음 시나리오가 굳은 앱에 갇히지 않게. 0 이면 끈다 (처음에는 꺼져 있다).
    앱을 닫을 때처럼 오래 걸릴 일이 없는 동안에만 켠다. */
void expectQuick (int ms);

/** 켜지기까지의 이정표를 적는다 (켜져 있을 때만). 프로세스가 시작한 뒤 몇 ms 인지 함께 */
void mark (const char* what);

/** 이 프로세스가 시작한 뒤 지난 시간 (ms). 모르면 -1 */
double sinceProcessStart();

/** 화면 스레드의 자바 스택 (안드로이드에서만, SystemInfo 가 채운다): 안드로이드 쪽 일(창 배치 등)은 네이티브 스택만으로 알기 어렵다 */
extern juce::String (*javaStack)();

} // namespace pd::stalltrace
