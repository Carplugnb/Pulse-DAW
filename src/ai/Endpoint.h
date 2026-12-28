#pragma once

#include "Tools.h"
#include <map>

/** MCP(Model Context Protocol)의 말: HTTP 요청 하나를 받아 답 하나를 만든다. 소켓은 모른다 (NearbyServer.h).

    두 시대의 말을 다 알아듣는다:
    - 2026-07-28 부터: 요청마다 _meta 에 판 번호와 할 수 있는 것을 적어 온다. 인사(initialize)도 세션도 없다.
    - 2025-11-25 까지: initialize 로 시작한다. 세션 번호는 주지 않는다 (줄 의무가 없고, 우리는 기억할 것이 없다).
    규격: https://modelcontextprotocol.io/specification/2026-07-28 (중계 서버 relay/src/mcp.ts 도 같은 규칙) */
namespace pd::ai
{

struct HttpRequest
{
    juce::String method;                          // "POST"
    std::map<juce::String, juce::String> headers; // 이름은 소문자
    juce::String body;
    juce::String header (const char* name) const { const auto i = headers.find (name); return i != headers.end() ? i->second : juce::String(); }
};

struct HttpReply
{
    int status = 200;
    juce::String body;                            // 비어 있지 않으면 application/json
    juce::String allow;                           // 405 일 때
};

/** AI 가 어디까지 할 수 있는지 */
enum class Level { look, change };

class Endpoint
{
public:
    Endpoint (Tools&, std::function<Level()> level);
    ~Endpoint();

    /** 아무 스레드에서나. reply 는 바로, 또는 도구가 끝난 뒤 메시지 스레드에서 한 번 불린다 */
    void handle (const HttpRequest&, std::function<void (HttpReply)> reply);

    /** 도구 하나를 부르고 MCP 의 결과(content · isError)로 돌려준다. 메시지 스레드에서 (중계 서버로 온 부름도 이리로) */
    void call (const juce::String& tool, const juce::var& arguments, const juce::String& client, std::function<void (juce::var result)> done);

    /** 도구를 부른 뒤마다 (메시지 스레드): 화면의 기록과 알림 */
    std::function<void (const Tool&, const Answer&, const juce::String& client)> onCalled;
    /** 인사를 나눈 AI 앱의 이름 ("claude-ai" …) */
    std::function<void (const juce::String& client)> onHello;

    // 알려 줄 것들 (중계 서버에도 같은 것을 준다)
    static juce::var serverInfo();
    /** 언제나 전부. AI 앱은 목록을 한참 기억하므로, '보기만' 일 때 빼면 나중에 허락해도 없는 줄 안다. 허락하지 않은 것은 부를 때 거절한다 */
    static juce::var tools();
    static juce::String json (const juce::var&);

    static constexpr const char* modern = "2026-07-28";
    static const juce::StringArray& legacy(); // 새것부터

private:
    Tools& tools_;
    const std::function<Level()> level_;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>> (true);
    juce::CriticalSection lock_;
    juce::String lastClient_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Endpoint)
};

} // namespace pd::ai
