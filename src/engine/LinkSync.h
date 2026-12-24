#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace pd
{

class Session;

/** Ableton Link: 같은 Wi-Fi 에 있는 다른 앱 · 컴퓨터(로직 · 라이브 · 다른 휴대폰의 앱)와 빠르기와 박자를 맞춘다.

    - 빠르기: 어느 쪽에서 바꾸든 모두 따라온다. 곡 중간에 템포가 바뀌는 곡이면 이 곡이 이끈다.
    - 시작: 연결된 앱이 있으면 재생을 눌러도 바로 틀지 않고, 다 같이 다음 마디가 시작할 때 튼다 (엔진의 시작을 붙잡아 두었다가
      그 순간의 오디오 블록에서 놓는다). 그래서 첫 소리부터 맞는다.
    - 재생 중: 소리가 실제로 들리는 때(기기의 지연까지)를 상대의 박과 견주어, 귀에 안 들리게 0.4% 안에서 빠르기를 더하고 빼며 붙어 간다.
    - 재생 · 정지도 함께 (고를 수 있다): 한쪽에서 틀면 다 같이 시작하고, 멈추면 다 같이 멈춘다.

    켜 둔 것은 기억하지 않는다: 앱을 켜자마자 옆 사람의 빠르기로 곡이 바뀌면 안 된다. */
class LinkSync : private juce::Timer
{
public:
    explicit LinkSync (Session&);
    ~LinkSync() override;

    void setEnabled (bool);
    bool isEnabled() const;
    /** 연결된 다른 앱의 수 */
    int numPeers() const;
    /** 켜져 있고 연결된 앱이 있다 */
    bool isFollowing() const;

    void setStartStopSync (bool);
    bool startStopSync() const;

    /** 소리가 기기가 알려 주는 것보다 늦게 나오는 스피커(블루투스 등)를 위해: 이만큼 (ms) 일찍 낸다 */
    void setNudgeMs (int);
    int nudgeMs() const;

    /** 재생을 눌렀고 다음 마디를 기다리는 중 */
    bool isWaiting() const;
    /** 기다리는 중이면 시작까지 남은 박 */
    double beatsUntilStart() const;
    /** 상대의 박과 어긋난 정도 (ms, + = 우리가 늦다). 재생 중에만 뜻이 있다 */
    double errorMs() const;

    /** 재생 중에 자리를 옮길 때: 상대의 마디와 어긋나지 않는, 가장 가까운 자리 */
    double aligned (double beat) const;

    std::function<void()> onChange;                      // 켜고 끔 · 연결 수
    std::function<void (double, double)> onTempoFollowed; // 연결되면서 이 곡의 빠르기가 바뀌었다 (전, 후)
    /** 켜고 끌 때 (안드로이드: 휴대폰의 Wi-Fi 가 여럿에게 보내는 소식을 거르지 않게 잡아 둔다) */
    static std::function<void (bool)> holdNetwork;

private:
    void timerCallback() override;

    Session& session_;
    struct Impl;
    std::unique_ptr<Impl> impl_; // 처음 켤 때 만든다
    bool startStop_ = true;
    int nudge_ = 0;
};

} // namespace pd
