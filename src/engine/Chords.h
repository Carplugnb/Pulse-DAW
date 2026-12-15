#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <optional>
#include <vector>

namespace pd::chords
{

/** 화음의 종류. 순서가 고르기 화면의 순서다. */
enum class Quality
{
    major, minor, dom7, maj7, min7, six, min6, sus2, sus4, sus7, dim, dim7, halfDim7, aug, add9, dom9, maj9, min9, minMaj7
};

struct QualityInfo
{
    Quality quality;
    const char* id;     // 저장용 ("maj7")
    const char* suffix; // 이름 뒤에 붙는 글자 ("maj7", 장3화음은 "")
    std::vector<int> intervals;
};

const std::vector<QualityInfo>& qualities();
const QualityInfo& info (Quality);
std::optional<Quality> qualityFromId (const juce::String&);

struct Chord
{
    int root = 0;                     // 0 = C … 11 = B
    Quality quality = Quality::major;
    int bass = -1;                    // 베이스 음 (슬래시 코드), -1 = 근음

    bool operator== (const Chord& o) const { return root == o.root && quality == o.quality && effectiveBass() == o.effectiveBass(); }
    bool operator!= (const Chord& o) const { return ! (*this == o); }
    int effectiveBass() const { return bass >= 0 ? bass : root; }
};

/** 음 이름 (0 = C). flats = 내림표로 (Bb, Eb …) */
juce::String noteName (int pitchClass, bool flats = false);
/** 조에 맞춰 올림·내림 중 무엇으로 쓸지 (F 장조·D 단조처럼 내림표 조면 true) */
bool keyPrefersFlats (int tonic, bool minor);

/** "C", "Am7", "F/C", "Bbmaj7" */
juce::String name (const Chord&, bool flats = false);
/** "Am7", "F#m7b5", "C/G", "Bbmaj7", "Dsus4", "Cmaj9" … 못 읽으면 nullopt */
std::optional<Chord> parse (const juce::String&);

/** 화음을 이루는 음 (0~11, 근음부터) */
std::vector<int> pitchClasses (const Chord&);

/** 화음 소리 (오른손): centre 근처에서, previous 가 있으면 그 소리와 가장 가깝게 (성부 진행). 낮은 음부터. */
std::vector<int> voicing (const Chord&, int centre = 62, const std::vector<int>& previous = {});
/** 베이스 음 하나 (lowest 이상의 첫 옥타브) */
int bassNote (const Chord&, int lowest = 36);

/** Chord Finder: 음높이 무게(12칸, C부터)와 가장 낮은 음(-1 = 모름)으로 화음을 찾는다. 확신이 낮으면 nullopt. */
std::optional<Chord> detect (const std::array<double, 12>& weights, int lowestPitchClass = -1);

/** 자주 쓰는 코드 진행 (조에 맞춰 마디마다 하나씩). steps: (으뜸음에서 반음 수, 종류) */
struct Progression
{
    const char* name;
    std::vector<std::pair<int, Quality>> steps;
};
const std::vector<Progression>& progressions (bool minor);
/** 그 조의 코드들로. */
std::vector<Chord> chordsOf (const Progression&, int tonic);

} // namespace pd::chords
