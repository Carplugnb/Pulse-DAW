#pragma once

#include "DeviceTuning.h"

/** 소리가 나가는 길: 지금 버퍼와 지연, 그리고 끊기지 않는 가장 작은 버퍼를 저절로 찾는 규칙.

    안드로이드의 스트림은 닫지 않고도 버퍼를 바꿀 수 있다 (소리가 끊기지 않는다). JUCE 는 열 때 한 번만 정하므로
    tools/patch_juce_android.py 가 문을 내 두었다. 다른 곳에서는 읽기만 되고 바꾸지 않는다. */
namespace pd::audiostream
{

struct State
{
    int buffer = 0;     // 지금 버퍼 (프레임)
    int burst = 0;      // 기기가 한 번에 주고받는 묶음
    int capacity = 0;   // 늘릴 수 있는 끝
    int grown = 0;      // 끊겨서 콜백이 스스로 늘린 횟수 (쌓인 값)
    int asked = 0;      // 마지막으로 정해 준 버퍼 (0 = 막 연 장치라 아직 정하지 않았다)
    bool exclusive = false;  // 다른 앱과 섞지 않는 빠른 길을 얻었는지
    bool adjustable = false; // 닫지 않고 바꿀 수 있는지 (안드로이드 Oboe)
};
State read (juce::AudioIODevice&);

/** 버퍼를 바꾼다 (프레임). ceiling 은 끊길 때 콜백이 스스로 늘릴 수 있는 끝. wanted 0 = 그대로 두고 늘리지도 않는다. */
void set (juce::AudioIODevice&, int wanted, int ceiling);

/** 기기가 한 번에 주고받는 묶음 (프레임, 0 = 모름). 재려면 스트림을 하나 열었다 닫아야 해서 0.1초 넘게 걸린다:
    한 번 잰 값을 적어 두었다가 다음에 켤 때 장치를 열기 전에 넣어 준다. 장치 목록이 바뀌면 저절로 다시 잰다. */
int nativeBuffer();
void setNativeBuffer (int frames);

/** 지금 만드는 소리가 실제로 들리기까지 (초). 안드로이드가 알려 주는 값에는 버퍼가 이미 들어 있다. */
double outputDelay (juce::AudioIODevice&);
/** 마이크에 들어온 소리가 앱에 닿기까지 (초) */
double inputDelay (juce::AudioIODevice&);

//==============================================================================
/** 버퍼를 고르는 규칙. 시계 · 장치 · 저장은 밖에서 준다 (시험할 수 있게).

    - 건반 · 패드 · MIDI 키보드를 치거나 녹음할 때는 '빠른 버퍼', 곡을 틀기만 할 때는 '넉넉한 버퍼'. 틀기만 할 때는 늦어도
      티가 나지 않으니 그만큼 무거운 곡이 끊기지 않는다.
    - 끊기면 콜백이 그 자리에서 한 단계 늘린다. 한 번은 잠깐(20초)만 그렇게 두고, 1분 안에 또 끊기면 한 단계 큰 것을 그 장치의 빠른 버퍼로 기억한다.
    - 한꺼번에 여러 단계가 늘었으면 버퍼가 작아서가 아니라 기기가 잠깐 멈춘 것이다: 기억하지 않고 곧 되돌린다.
    - 치면서 끊기지 않으면 낮춰 본다. 10 ms 보다 크면 30초마다 5분의 1씩, 그 아래로는 2분마다 한 묶음씩. 끊겼던 크기로는 하루 동안 내려가지 않는다.
    - 켤 때는 기억한 것이 커도 처음 크기의 두 배에서 시작한다: 무거운 곡 하나 때문에 다음 곡의 건반까지 늦지 않게. */
class BufferRule
{
public:
    /** 출력 장치마다 기억하는 것 (프레임, 벽시계 ms) */
    struct Memory
    {
        int quick = 0;               // 치거나 녹음할 때의 버퍼 (0 = 아직 모름)
        int tooSmall = 0;            // 여기서는 끊겼다
        juce::int64 tooSmallUntil = 0;

        juce::String toString() const;
        static Memory fromString (const juce::String&);
        bool operator== (const Memory& o) const { return quick == o.quick && tooSmall == o.tooSmall && tooSmallUntil == o.tooSmallUntil; }
    };

    /** 장치를 (다시) 열었을 때 */
    void open (int burst, int capacity, double rate, tuning::DeviceClass, const Memory&);
    bool isOpen() const { return burst_ > 0; }

    struct Now
    {
        double seconds = 0.0;  // 지난번 뒤로 흐른 시간
        bool live = false;     // 치는 중 · 녹음 중 · 입력 듣는 중
        bool playing = false;
        int buffer = 0, grown = 0; // 스트림에서 읽은 값
        juce::int64 wallMs = 0;
    };
    /** 스트림에 줄 버퍼 (프레임) */
    int step (const Now&);
    int ceiling() const { return ceiling_; }
    const Memory& memory() const { return memory_; }

    int quick() const { return memory_.quick; }
    int relaxed() const { return relaxed_; }

private:
    int frames (double ms) const;

    Memory memory_;
    int burst_ = 0, relaxed_ = 0, ceiling_ = 0, quickMin_ = 0, quickMax_ = 0, small_ = 0;
    double rate_ = 48000.0;
    int lastGrown_ = -1, boosted_ = 0;
    double boostLeft_ = 0.0, sinceGrowth_ = 1.0e9, clean_ = 0.0;
    bool wasQuick_ = true;
};

} // namespace pd::audiostream
