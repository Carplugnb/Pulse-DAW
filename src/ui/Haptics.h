#pragma once

#include <juce_events/juce_events.h>
#include <atomic>

namespace pd::haptics
{

/** 진동 세기. tick은 스냅·격자 걸림, click은 단추, heavy는 길게 누르기·강박. */
enum class Kind { tick, click, heavy };

/** 짧은 진동 한 번 (안드로이드만. 다른 곳에선 아무것도 안 한다). 어느 스레드에서 불러도 된다. */
void play (Kind);

/** 앱 설정 "햅틱"이 켜져 있을 때만. 설정은 메인 스레드가 바꾸고 여기선 읽기만 한다. */
void setEnabled (bool);
bool enabled();

inline void tick() { if (enabled()) play (Kind::tick); }
inline void click() { if (enabled()) play (Kind::click); }
inline void heavy() { if (enabled()) play (Kind::heavy); }

/** 이 기기에 진동기가 있는지 (설정 화면에 보일지 정할 때). */
bool available();

/** 시험용: 지금까지 울린 횟수 (종류별). 데스크톱에서도 센다. */
int count (Kind);
void resetCounts();

/** 메트로놈 진동: 메인 스레드가 30Hz로 "지금 몇 박·템포·켜짐"을 알려 주면, 고해상도 타이머가 그 사이를
    이어 그려 박을 넘을 때 진동한다. 마디 첫 박은 세게. 출력 지연만큼 늦춰 소리와 맞춘다. */
class MetronomePulse : private juce::HighResolutionTimer
{
public:
    MetronomePulse() = default;
    ~MetronomePulse() override { stopTimer(); }

    struct State
    {
        bool active = false;    // 재생 중이고 메트로놈(또는 카운트인)이 울리는 중
        double beat = 0;        // 지금 위치 (4분음표 박)
        double bpm = 120;
        double unit = 1;        // 박자표 한 칸 (4/4 → 1, 6/8 → 0.5)
        double perBar = 4;      // 한 마디
        double latencyMs = 0;   // 출력 지연 (소리가 늦게 나오는 만큼 진동도 늦춘다)
    };

    /** 메인 스레드에서. active가 바뀌면 타이머를 켜고 끈다. */
    void update (const State&);

    /** 시험용: 시각(ms)을 직접 주고 한 번 돌린다. 울렸으면 종류, 아니면 -1. */
    int stepAt (double nowMs);
    /** 시험용: 타이머 없이 stepAt만으로 돌린다. */
    void setManual (bool manual) { manual_ = manual; }
    double anchorMs() const { return anchorMs_; }

private:
    void hiResTimerCallback() override { stepAt (juce::Time::getMillisecondCounterHiRes()); }

    juce::SpinLock lock_;
    State state_;
    double anchorMs_ = 0;
    double lastBeat_ = -1.0e9;
    bool running_ = false, manual_ = false;
};

} // namespace pd::haptics
