#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <memory>

/** 다른 서비스의 공식 연결(MCP 서버)에 사용자의 계정으로 붙는다.
    로그인은 그 서비스의 화면(브라우저)에서 하고, 앱은 받은 토큰만 기기 안에 둔다. 화면·엔진과 상관없는 코드라 셀프테스트로 확인한다.
    모든 함수는 기다리므로 메시지 스레드에서 부르지 말 것. */
namespace pd::net
{

struct Response
{
    int status = 0; // 0 = 연결하지 못했다
    juce::String body;
    juce::StringPairArray headers;
    bool ok() const { return status >= 200 && status < 300; }
    juce::var json() const { return juce::JSON::parse (body); }
};

/** 화면이 닫힐 때 기다리던 요청을 바로 그만둔다. */
class Canceller
{
public:
    void cancel();
    bool cancelled() const { return cancelled_; }

private:
    friend struct Watched;
    juce::CriticalSection lock_;
    juce::WebInputStream* current_ = nullptr;
    std::atomic<bool> cancelled_ { false };
};

/** `enough` 가 true 를 돌려주면 끝까지 기다리지 않고 멈춘다 (서버가 열어 두는 흐름을 읽을 때). */
Response request (const juce::String& method, const juce::String& address, const juce::String& body, const juce::StringArray& headers = {},
                  Canceller* = nullptr, const std::function<bool (const juce::String& soFar)>& enough = {});

/** 파일로 받는다. 돌려주는 것은 상태 번호와 받은 크기. */
std::pair<int, juce::int64> download (const juce::String& address, const juce::File& to, Canceller* = nullptr);

/** 계정 연결 (OAuth 2.1, 공개 클라이언트 + PKCE). 서버가 알려 주는 주소를 따라가므로 서비스마다 따로 적을 것이 없다. */
class Account
{
public:
    /** resource: MCP 서버 주소, store: 토큰을 둘 파일 (앱만 읽는 폴더). */
    Account (juce::String resource, juce::File store, Canceller* = nullptr);

    /** 기다리지 않는다 (화면이 물어도 된다). */
    bool isConnected() const { return connected_; }

    /** 연결 시작: 브라우저로 열 주소. redirects 는 우리에게 돌아올 주소들(앞의 것부터 써 본다). 실패하면 빈 글과 error.
        fresh: 앱 등록부터 새로 (서버가 앞의 등록을 잊었을 때). */
    juce::String begin (const juce::StringArray& redirects, juce::String& error, bool fresh = false);
    /** begin 이 고른, 돌아올 주소. */
    juce::String redirect() const;
    /** 돌아온 주소(code·state 가 붙어 있다)로 마무리. */
    bool finish (const juce::String& address, juce::String& error);

    /** 요청에 붙일 토큰. 곧 끝나거나 forceRefresh 면 새로 받는다. 다시 로그인해야 하면 빈 글. */
    juce::String token (bool forceRefresh);
    void forget();

private:
    bool discover (juce::String& error);
    bool registerClient (const juce::StringArray& redirects, juce::String& error);
    bool takeTokens (const juce::var& json);
    void forgetClientIfUnknown (const Response&);
    void save() const;

    const juce::String resource_;
    const juce::File store_;
    Canceller* const canceller_;
    mutable juce::CriticalSection lock_;
    juce::String authorizeUrl_, tokenUrl_, registerUrl_, scope_;
    juce::String clientId_, clientSecret_, redirect_, access_, refresh_;
    juce::int64 expiresAt_ = 0;
    std::atomic<bool> connected_ { false };
    // 연결하는 동안만. 브라우저에 가 있는 사이 안드로이드가 앱을 끄기도 해서 파일에도 잠깐 둔다
    juce::String verifier_, state_;
    juce::int64 startedAt_ = 0;
};

/** 브라우저가 돌아올 곳: 이 기기 안에서만 열리는 작은 문. */
class LoopbackListener : private juce::Thread
{
public:
    /** appAddress: 돌아온 화면에 놓을 '앱으로 돌아가기' 의 주소 (안드로이드). 비우면 창을 닫으라고만 한다 */
    explicit LoopbackListener (juce::String appAddress = {});
    ~LoopbackListener() override;
    /** http://127.0.0.1:포트/callback. 열지 못했으면 빈 글. */
    juce::String address() const;
    /** 돌아온 주소 전체. 소식 스레드에서 불린다. */
    std::function<void (const juce::String&)> onRedirect;

private:
    void run() override;
    const juce::String appAddress_;
    juce::StreamingSocket socket_;
    int port_ = 0;
};

/** MCP 서버의 도구를 부른다. */
class McpClient
{
public:
    McpClient (juce::String address, Account& account, Canceller* c = nullptr) : address_ (std::move (address)), account_ (account), canceller_ (c) {}

    struct Result
    {
        juce::String text;        // 도구가 돌려준 글
        juce::var structured;     // 있으면 같은 내용의 JSON
        juce::String error;       // 비어 있지 않으면 실패 (사람에게 보여 줄 말)
        bool signInAgain = false;
        bool ok() const { return error.isEmpty(); }
    };
    Result call (const juce::String& tool, const juce::var& arguments);
    /** 계정이 바뀌었다: 다음에 부를 때 처음부터 인사한다. */
    void reset() { ready_ = false; session_ = {}; }

private:
    juce::var rpc (const juce::String& method, const juce::var& params, bool expectAnswer, Result&);
    bool initialise (Result&);

    const juce::String address_;
    Account& account_;
    Canceller* const canceller_;
    juce::String session_, protocol_ { "2025-06-18" };
    bool ready_ = false;
    int nextId_ = 1;
};

/** SSE 흐름에서 이 번호의 답을 찾는다 (없으면 void). JSON 하나만 온 본문도 읽는다. */
juce::var findAnswer (const juce::String& body, int id);

} // namespace pd::net
