#pragma once

#include "../engine/Session.h"
#include <functional>
#include <memory>

/** AI 연결: Claude 같은 AI 앱이 MCP(Model Context Protocol)로 열어 둔 곡을 읽고 고치는 도구들.

    여기는 '무엇을 할 수 있는지' 만 있다. 말이 오가는 길(HTTP · 중계 서버)은 McpEndpoint.h · Link.h 가 맡는다.
    지키는 것:
    - 열어 둔 곡과 앱에 든 소리만 만진다. 파일을 읽거나 지우지 않고, 아무것도 사거나 깔지 않는다.
    - 바꾸는 도구 하나 = 되돌리기 한 번. 하다가 안 되면 아무것도 바꾸지 않은 것으로 돌려놓는다.
    - 소리 자체는 밖으로 보내지 않는다: listen 은 재어 본 값과 그림만 준다. */
namespace pd::ai
{

/** 도구가 하는 일의 세기 */
enum class Kind { reads, plays, changes, removes };

struct Tool
{
    juce::String name, title; // title 은 AI 앱의 화면에 보인다 (한국어)
    juce::String description; // AI 가 읽는다 (영어)
    juce::var schema;         // 인자의 JSON Schema
    Kind kind = Kind::reads;
};

struct Answer
{
    juce::String text;          // AI 에게
    juce::MemoryBlock picture;  // 있으면 함께 보내는 그림
    juce::String pictureType;   // "image/jpeg"
    bool failed = false;
    juce::String said;          // 사람에게 보일 한 줄 ("드럼 트랙을 만들었어요"). 곡을 바꾼 도구만
};

/** 화면이 맡는 일 (시험에서는 비워 둔다) */
struct Screen
{
    std::function<juce::Image()> picture;                         // 지금 화면
    std::function<bool (const juce::String& where, te::AudioTrack*, te::Clip*, double beat)> show; // beat: 이 자리가 보이게 (-1: 그대로)
    std::function<void()> songOpened;                             // 새 곡을 열었다: 첫 화면이면 닫는다
    std::function<bool()> songHidden;                             // 첫 화면(곡 목록)이 덮고 있다
    std::function<void (bool)> busy;                              // 듣는 동안 곡을 만지지 못하게 덮는다
    std::function<bool()> handsOn;                                // 사람이 화면에서 무언가를 잡고 있다 (끌던 것이 사라지지 않게 손을 뗄 때까지 기다린다)
};

class Tools
{
public:
    explicit Tools (Session&);
    ~Tools();

    /** 모든 도구. 차례는 바뀌지 않는다 (AI 쪽이 기억해 두고 쓴다). */
    static const std::vector<Tool>& list();
    static const Tool* find (const juce::String& name);
    /** AI 에게 처음에 주는 안내 */
    static juce::String instructions();

    using Done = std::function<void (Answer)>;
    /** 메시지 스레드에서 부른다. 부른 차례대로 하나씩 하고, 끝나면 done 을 메시지 스레드에서 부른다.
        mayChange 가 false 면 곡을 바꾸는 도구는 거절한다. */
    void call (const juce::String& name, const juce::var& arguments, bool mayChange, Done);
    bool isWorking() const;

    /** 지금의 곡과, 사람이 보고 있는 자리 · 골라 둔 것 (영어, 대화창의 AI 에게). wholeSong: 길지 않으면 get_song 의 답을 통째로 */
    juce::String here (bool wholeSong) const;
    /** 되돌리기를 누르면 이만큼은 AI 가 고친 것이다 (사람이 고친 것이 나오면 거기까지) */
    int undoable() const;

    Screen screen;

    struct Impl; // Hands.h
private:
    std::unique_ptr<Impl> impl_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Tools)
};

} // namespace pd::ai
