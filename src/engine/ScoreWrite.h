#pragma once

#include "ScoreFiles.h"
#include "Session.h"

/** 음과 가사를 다른 노래 프로그램의 파일로 쓴다: 여기서 만든 가락을 VoiSona · Synthesizer V · Vocaloid · UTAU 에서 부르게 하려고.
    음높이 · 자리 · 가사 · 템포 · 박자표만 적는다 (목소리와 조율은 그 프로그램에서 고른다). */
namespace pd::scorefile
{
struct Format
{
    const char* extension; // 점까지
    const char* programs;  // 이 파일을 여는 곳
    bool oneTrack;         // 트랙 하나만 담는다
};
const std::vector<Format>& writable();

bool write (const Song&, const juce::String& extension, const juce::String& title, juce::OutputStream&);

/** 곡에서 노래하는 트랙들의 악보. only 를 주면 그 트랙만 (노래하는 트랙이 아니어도). 리전의 되풀이 · 조옮김까지 들리는 그대로, 겹친 음은 다음 음에서 끝난다 */
Song scoreOf (Session&, te::AudioTrack* only = nullptr);
} // namespace pd::scorefile
