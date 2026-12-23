#pragma once

#include <juce_core/juce_core.h>

/** 오디오를 만드는 스레드들이 제때 돌게 한다 (안드로이드. 다른 곳에서는 부하만 잰다).

    소리는 블록(보통 2~10ms)마다 제시간에 만들어져야 한다. 안드로이드에서 이것을 막던 것 셋을 고친다.

    1. 그래프를 나눠 만드는 일꾼 스레드가 보통 우선순위(nice 0)로 돌았다. 오디오 스레드는 일꾼이 끝나기를 기다리는데,
       화면을 그리는 스레드가 일꾼보다 먼저라서 화면이 바쁘면 소리가 끊겼다. → 오디오 우선순위(nice -19)로 올리고,
       너무 작은 코어에는 앉지 않게 한다 (가장 느린 일꾼이 블록 전체의 끝나는 때를 정한다).
    2. 엔진이 콜백마다 빈 일을 돌려 블록 시간의 80%를 채웠다 (클럭이 내려가지 않게 하려고). 가만히 있어도 큰 코어 하나가
       계속 돌아 배터리와 열을 먹었고, 한 번 밀리면 따라잡을 시간이 20%밖에 없었다. → 끈다.
    3. 그 대신 시스템의 성능 힌트(ADPF, Android 13+)에 콜백 스레드와 일꾼을 함께 넣고 실제로 걸린 시간을 알려 준다.
       일이 늘면 그 스레드가 도는 코어의 클럭이 바로 오르고, 한가하면 내려간다.

    엔진 쪽 갈고리는 tools/patch_tracktion.sh 의 pulseAudioThreads. */
namespace pd::audioboost
{

/** 앱이 켜질 때 한 번, 엔진이 스레드를 만들기 전에 (메시지 스레드). */
void install();

/** 메시지 스레드에서 1초쯤마다: 스레드가 바뀌었으면 성능 힌트를 새로 맺는다. */
void tick();

/** 잰 부하. 콜백이 실제로 일한 시간 ÷ 블록의 길이. */
struct Load
{
    double average = 0.0; // 0..1 (1 을 넘으면 밀린다)
    double worst = 0.0;   // 가장 오래 걸린 블록
    int blocks = 0;       // 잰 블록 수
    int late = 0;         // 블록 길이를 넘긴 수
};
/** 지난번에 부른 뒤부터 지금까지 (부르면 다시 0부터). */
Load takeLoad();

/** 기록 · 시험용: 지금 상태 한 줄 ("5 workers at nice -19 on 6 big cores, hint session on 6 threads"). */
juce::String describe();

/** 시험용(기기에서 앞뒤를 비교할 때): 예전 방식으로 되돌리거나 다시 켠다. 새로 만들어지는 일꾼부터 듣는다. */
void setEnabled (bool);
bool isEnabled();

} // namespace pd::audioboost
