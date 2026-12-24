#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <juce_graphics/juce_graphics.h>

/** 영상 보며 곡 만들기: 기기에 든 코덱으로 영상을 풀어 작은 그림으로 내주고, 다 만든 곡을 그 영상에 입힌다 (화질은 그대로: 그림은 다시 줄이지 않는다).
    안드로이드에서만 된다. 데스크톱에서는 시험용 그림을 내주는 것(madeUp)으로 화면을 시험한다. */
namespace pd::phonevideo
{
struct Info
{
    double seconds = 0, fps = 30;
    int width = 0, height = 0; // 돌려 놓은 뒤 (세로로 찍은 영상은 세로가 길다)
    int turned = 0;            // 0 · 90 · 180 · 270
    juce::String codec;        // "video/avc" …
};

bool available();
/** 이름이 영상 파일인지 (확장자로) */
bool looksLikeVideo (const juce::String& fileName);

/** 영상 하나를 푼다. 뒤의 스레드 하나에서만 쓴다. */
class Reader
{
public:
    /** 그림은 긴 쪽이 maxSide 를 넘지 않게 줄여서 준다. 못 열면 nullptr 과 까닭 */
    static std::unique_ptr<Reader> open (const juce::File&, int maxSide, juce::String& error);
    virtual ~Reader() = default;

    const Info& info() const { return info_; }
    /** 이 시각(초)에 보일 그림. 앞으로 조금씩 가면 이어서 풀고, 멀리 가거나 뒤로 가면 가까운 온전한 그림을 찾아가 거기서부터 푼다.
        바뀐 것이 없으면 전과 같은 그림. 못 풀면 빈 그림 */
    virtual juce::Image frameAt (double seconds) = 0;

    /** 시험: 진짜 파일 대신 이것이 연다 */
    static inline std::function<std::unique_ptr<Reader> (const juce::File&)> madeUp;

protected:
    Info info_;
};

/** video 의 그림은 그대로 두고 소리를 wav 로 바꾼 mp4 를 만든다. wav 의 처음이 영상의 처음과 맞고, 길이는 영상을 따른다. */
bool withSound (const juce::File& video, const juce::File& wav, const juce::File& mp4, int kbps, juce::String& error, std::atomic<float>* progress = nullptr);

/** 시험: 초마다 밝기가 달라지는 짧은 영상을 만든다 (밝기 = 초 * 20 + 40) */
bool makeTestVideo (const juce::File& mp4, double seconds, int width, int height, juce::String& error);
} // namespace pd::phonevideo
