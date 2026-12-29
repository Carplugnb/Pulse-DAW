#pragma once
#include "Mcp.h"
#include "Wire.h"

/** 답이 조금씩 오는 HTTP 요청 (AI 와의 대화). JUCE 의 것은 안드로이드에서 읽는 동안에는 취소가 기다려서 화면이 멈춘다. 그래서 Wire 위에 따로 둔다:
    HTTP/1.1, 연결 하나에 요청 하나. 모두 기다리는 함수이므로 메시지 스레드에서 부르지 않는다. */
namespace pd::net
{

/** 하던 요청을 다른 스레드에서 그만두게 한다. 기다리지 않는다. */
class Stopper
{
public:
    void stop();
    bool stopped() const { return stopped_; }
    /** 새로 시작하기 전에 */
    void clear() { stopped_ = false; }

private:
    friend struct Open;
    juce::CriticalSection lock_;
    std::shared_ptr<Wire> wire_;
    std::atomic<bool> stopped_ { false };
};

struct Exchange
{
    juce::String method { "GET" }, address, body;
    juce::StringArray headers;     // "이름: 값"
    int connectMs = 15000;
    int silenceMs = 30000;         // 이만큼 아무것도 오지 않으면 끊긴 것으로 본다
};

/** 보내고 답을 받는다. onBytes 가 있으면 잘 된 답(2xx)의 본문은 오는 대로 그리로 가고, 없거나 실패한 답이면 body 에 모인다.
    status 0: 잇지 못했다. whole: 본문이 끝까지 왔다. */
struct Reply : Response { bool whole = false; };
Reply exchange (const Exchange&, Stopper&, const std::function<void (const char*, int)>& onBytes = {});

/** a=1&b=2 (빈 값은 뺀다) */
juce::String formBody (std::initializer_list<std::pair<const char*, juce::String>>);
/** 주소에 붙은 값 하나 */
juce::String valueIn (const juce::String& address, const juce::String& name);

} // namespace pd::net
