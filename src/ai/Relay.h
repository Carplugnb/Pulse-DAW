#pragma once

#include "Endpoint.h"

namespace pd::ai
{

/** 중계 서버에 붙어 있으면서, AI 앱이 부른 도구를 돌리고 답을 돌려보낸다 (맞은편: relay/src/room.ts).
    휴대폰의 연결은 자주 끊긴다. 끊기면 다시 붙고, 하던 일의 답은 상대가 받았다고 할 때까지 쥐고 있는다.
    모든 함수는 메시지 스레드에서. */
class Relay
{
public:
    enum class State
    {
        off,
        connecting,
        connected,
        waiting   // 못 이었다: 조금 뒤에 다시 해 본다
    };

    explicit Relay (Endpoint&);
    ~Relay();

    /** address: wss://중계 서버/app */
    void start (const juce::String& address, const juce::String& key);
    void stop();
    /** 기다리지 말고 지금 이어 본다 (앱으로 돌아왔을 때) */
    void hurry();
    State state() const;
    /** 도구를 돌리는 중이거나, 답을 아직 못 보냈다 */
    bool isBusy() const;
    std::function<void()> onChange;
    /** 이 주소로 말을 건 AI 앱의 이름을 알게 되었다 (붙을 때마다, 그리고 새 앱이 처음 왔을 때) */
    std::function<void (const juce::String& client)> onSeen;

private:
    struct Line;
    Endpoint& endpoint_;
    std::shared_ptr<Line> line_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Relay)
};

} // namespace pd::ai
