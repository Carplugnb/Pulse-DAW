#pragma once

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <optional>

/** 다른 DAW 의 곡 읽기: DAWproject (github.com/bitwig/dawproject). Bitwig · Studio One · Cubase 등이 내보낸다.

    DAW 마다 같은 것을 다르게 적는다: 리전 속의 리전, 되풀이, 박자 맞춤(warp), 박이나 초로 적은 시간, 폴더 트랙.
    여기서 모두 풀어서 "편곡의 몇 박에 무엇이 얼마 동안" 의 평평한 목록으로 만든다. 엔진은 부르지 않는다. */
namespace pd::dawproject
{

struct Note
{
    double start = 0.0, length = 0.0; // 박, 리전의 앞에서부터
    int key = 60;
    float velocity = 0.8f;            // 0..1
};

struct MidiPart
{
    double start = 0.0, length = 0.0; // 편곡의 박
    juce::String name;
    juce::Colour colour;
    bool muted = false;
    std::vector<Note> notes;
};

struct AudioPart
{
    double start = 0.0, length = 0.0; // 편곡의 박
    juce::String name, path;          // path: 묶음 안의 이름, external 이면 그 컴퓨터의 경로
    bool external = false;
    double offset = 0.0;              // 파일의 몇 초부터
    double secondsPerBeat = 0.0;      // 파일의 몇 초가 한 박인지 (늘이거나 줄인다). 0 이면 원래 빠르기로
    double fadeIn = 0.0, fadeOut = 0.0; // 박
    juce::Colour colour;
    bool muted = false;
};

struct Point { double beat = 0.0, value = 0.0; bool hold = false; }; // hold: 다음 점까지 그대로 있다가 바뀐다

struct Device
{
    juce::String name;
    bool instrument = false;
    juce::String state;               // 소리를 저장한 파일 (.vstpreset · .fxp). unpack 뒤에는 푼 파일의 경로
};

/** 채널 하나 (트랙과 묶음에 같다) */
struct Strip
{
    float volumeDb = 0.0f, pan = 0.0f;  // pan: -1..1
    bool mute = false, solo = false;
    float room = 0.0f, echo = 0.0f;     // 함께 쓰는 울림 · 메아리로 보내는 양 (0..1). 저쪽의 리턴이 메아리인지는 이름으로 가린다
    std::vector<Point> volume, panning; // 오토메이션: dB, -1..1
};

struct Track : Strip
{
    juce::String name, group;         // group: 가장 바깥 폴더의 이름 (없으면 빈 글자)
    int groupIndex = -1;              // 이름이 같은 폴더를 가르려고
    juce::Colour colour;
    std::vector<Device> devices;
    std::vector<MidiPart> midi;
    std::vector<AudioPart> audio;
};

struct Group : Strip { juce::String name; juce::Colour colour; };

struct Signature { double beat = 0.0; int numerator = 4, denominator = 4; };
struct Marker { double beat = 0.0; juce::String name; };

/** 빠르기의 흐름: 박 ↔ 초. hold 가 아니면 다음 점까지 곧게 변한다 */
class TempoMap
{
public:
    explicit TempoMap (std::vector<Point> points = { { 0.0, 120.0, true } });
    double secondsAt (double beat) const;
    double beatAt (double seconds) const;
    double bpmAt (double beat) const;
    const std::vector<Point>& points() const { return points_; }

private:
    double segment (size_t i, double beats) const; // i 번째 점에서 beats 만큼 가는 데 걸리는 초
    std::vector<Point> points_;
    std::vector<double> seconds_;
};

struct Song
{
    juce::String application;
    TempoMap tempo;
    std::vector<Signature> signatures; // 첫 것은 0박
    std::vector<Marker> markers;
    std::vector<Group> groups;
    std::vector<Track> tracks;         // 적힌 차례대로. 마스터와 빈 리턴 트랙은 뺀다
    juce::StringArray dropped;         // 가져오지 못한 것 (리턴 트랙 · 마스터의 이펙트 이름)
    int averagedWarps = 0;             // 박자 맞춤이 너무 잘아서 평균 빠르기로 옮긴 오디오 리전 수
};

/** project.xml 을 읽는다. DAWproject 가 아니면 비어 있다. */
std::optional<Song> read (const juce::XmlElement& project);

/** 파일을 연다: project.xml 을 읽고, 곡에 쓰인 소리 파일을 folder 에 풀어 둔다 (몇 초가 걸릴 수 있어 뒤의 스레드에서).
    path 는 푼 파일의 경로로 바뀌고, 찾지 못한 소리는 path 가 빈 글자가 된다. */
struct Bundle
{
    Song song;
    int missingSounds = 0;
};
std::optional<Bundle> unpack (const juce::File& archive, const juce::File& folder, juce::String& error);

/** .vstpreset · .fxp 에서 JUCE 로 만든 플러그인의 상태를 꺼낸다 (Vital · Dexed · OB-Xf 는 우리 안에도 있어서, 상태를 그대로 넣으면 같은 소리가 난다).
    JUCE 가 뒤에 붙이는 제 꼬리표는 뗀다. 알 수 없는 형식이면 비어 있다. */
juce::MemoryBlock juceStateOf (const juce::MemoryBlock& presetFile);

} // namespace pd::dawproject
