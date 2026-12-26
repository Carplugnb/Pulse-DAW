#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

/** 다른 프로그램의 '음과 가사' 파일 읽기: UTAU (.ust) · OpenUtau (.ustx) · Vocaloid (.vsqx · .vpr) · Synthesizer V (.svp) ·
    VoiSona (.tssln) · CeVIO (.ccs) · 악보 MusicXML (.musicxml · .mxl).
    음높이 · 자리 · 가사 · 템포 · 박자표만 옮긴다. 목소리와 조율(피치 곡선 · 파라미터)은 프로그램마다 뜻이 달라서 옮기지 않는다. */
namespace pd::scorefile
{
struct Note
{
    double beat = 0, length = 0;
    int pitch = 60, velocity = 100;
    juce::String lyric; // 부르는 글자만 (연속음 별칭의 앞 모음 · 음높이 표시는 뺐다)
};
struct Track
{
    juce::String name;
    bool sings = true;   // 가사가 있다: 노래하는 트랙으로
    bool muted = false;
    std::vector<Note> notes;
};
struct Tempo { double beat = 0, bpm = 120; };
struct Meter { double beat = 0; int top = 4, bottom = 4; };
struct Song
{
    juce::String kind; // "UTAU" …
    std::vector<Track> tracks;
    std::vector<Tempo> tempos;
    std::vector<Meter> meters;
};

/** 이 확장자를 읽을 수 있는가 (점까지, 소문자) */
bool canRead (const juce::String& extension);
juce::StringArray extensions();
/** 뒤의 스레드에서 불러도 된다. 못 읽으면 까닭 */
std::optional<Song> read (const juce::File&, juce::String& error);

/** 다른 프로그램의 가사 한 칸 → 부르는 글자. 이어 부르기 표시(- · + · ー)는 ー, 쉼 · 숨이면 빈 글자 */
juce::String lyricFrom (const juce::String& written);
} // namespace pd::scorefile
