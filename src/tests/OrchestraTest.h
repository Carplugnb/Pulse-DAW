#pragma once
#include <juce_core/juce_core.h>

namespace pd
{
namespace test { struct Checker; }

/** 같은 곡을 되풀이해 내보내 음이 빠지지 않는지 본다. PD_SELFTEST_ONLY=orchestra, PD_REPEAT=번 (바쁜 기계에서 더 많이) */
void selfTestOrchestraRepeat (test::Checker&);

/** Pulse Orchestra 로 처음 치는 큰 화음: 긴 소리를 한꺼번에 읽기 시작할 때, 디스크와 풀기를 기다리다 끊기는 음이 없어야 한다 */
class FirstChord
{
public:
    /** 음마다 긴 FLAC 하나씩인 악기를 만든다 (몇 초 걸린다) */
    FirstChord (int notes, double seconds);
    ~FirstChord();

    /** 악기를 새로 읽고 실시간으로 한 번 친다 (2초). 1초 뒤까지 남지 못한 음의 수 */
    int play (juce::String& levels) const;

private:
    static constexpr int lowest = 36;
    const int notes_;
    const juce::File folder_;
};

/** PD_CHORD=음 수, PD_SECONDS=소리 길이, PD_LOADS=번 */
void selfTestOrchestraChord (test::Checker&);
} // namespace pd
