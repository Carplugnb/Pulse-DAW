#pragma once

#include "../net/Http.h"
#include <array>
#include <optional>
#include <vector>

/** 대화창에서 말을 나눌 AI 서비스들과, 그들의 말. 여기는 보낼 글을 짓고 온 글을 읽기만 한다: 보내고 기다리는 것은 Chat.cpp, 키와 로그인은 Accounts.cpp.
    모양은 각 회사의 공개 문서를 따른다:
    OpenAI Responses (developers.openai.com/api), Gemini generateContent (ai.google.dev), Claude Messages (platform.claude.com/docs) */
namespace pd::ai
{

enum class Who { chatgpt, gemini, claude };
inline constexpr std::array<Who, 3> everyone { Who::chatgpt, Who::gemini, Who::claude };
juce::String idOf (Who);   // "chatgpt" (파일에 적는 이름)
juce::String nameOf (Who); // "ChatGPT"
std::optional<Who> whoIs (const juce::String& id);

struct Model
{
    juce::String id, name;
    int most = 0; // 한 번에 적을 수 있는 토큰 (모르면 0)
};

/** 왜 안 됐는지 */
struct Trouble
{
    enum class Kind
    {
        none,
        offline, // 닿지 못했거나, 오다가 끊겼다
        signIn,  // 키나 로그인을 받아 주지 않는다
        plan,    // 이 계정으로는 쓸 수 없다 (요금제 · 나라)
        credit,  // 미리 채워 둔 돈이 없다
        limit,   // 쓸 수 있는 양을 넘었다
        busy,    // 그쪽이 바쁘다: 조금 뒤에 다시
        model,   // 그 모델이 없다
        blocked, // 그쪽의 안전 규칙에 걸렸다
        tooLong, // 대화가 너무 길다
        other
    };
    Kind kind = Kind::none;
    juce::String detail {}; // 서비스가 적어 보낸 말 (영어)
    int waitSeconds = 0;    // 이만큼 쉬면 다시 된다고 했다
    explicit operator bool() const { return kind != Kind::none; }
};

/** 사람에게 보일 말. plan: ChatGPT 요금제로 이은 것 */
juce::String tell (const Trouble&, Who, bool plan);

/** AI 의 답 하나. 오는 대로 채워진다 */
struct Turn
{
    struct Call { juce::String id, name, arguments; }; // arguments: JSON 글
    juce::String text;
    std::vector<Call> calls;
    juce::String preparing;  // 지금 적고 있는 부름 (도구의 이름)
    juce::var kept;          // 다음에 그대로 돌려줄 것 (서비스마다 모양이 다르다)
    bool whole = false;      // 끝까지 왔다
    bool cut = false;        // 너무 길어 중간에 잘렸다
    juce::int64 in = 0, cached = 0, out = 0; // 토큰
    Trouble trouble;
    juce::var work;          // 읽는 동안의 것
};

/** 지나온 말 하나 */
struct Step
{
    enum class Kind { person, mind, results };
    struct Result { Turn::Call call; juce::var content; bool failed = false; }; // content: MCP 의 모양 [{type: text}, {type: image}]
    Kind kind = Kind::person;
    juce::String text;
    juce::var kept;              // mind: 서비스가 준 그대로. 다른 서비스로 바꾸면 비운다
    std::vector<Result> results; // results: 앞의 답이 부른 도구들의 결과
};

struct ToolCard { juce::String name, description; juce::var schema; };

class Mind
{
public:
    /** plan: OpenAI 의 키가 아니라 사용자의 ChatGPT 요금제로 */
    static std::unique_ptr<Mind> of (Who, bool plan = false);
    virtual ~Mind() = default;

    struct Ask
    {
        juce::String key;          // 키 또는 토큰
        Model model;
        juce::String instructions;
        std::vector<ToolCard> tools;
        const std::vector<Step>* past = nullptr;
        juce::String talk;         // 이 대화의 이름 (같은 앞부분을 서비스가 기억해 두게)
    };
    virtual net::Exchange ask (const Ask&) const = 0;
    /** 온 사건 하나를 답에 보탠다 */
    virtual void read (const juce::String& event, const juce::String& data, Turn&) const = 0;

    virtual net::Exchange askModels (const juce::String& key) const = 0;
    /** 대화에 쓸 수 있는 것만. 앞의 것이 처음 고르는 것 */
    virtual std::vector<Model> readModels (const juce::var& answer) const = 0;

    /** 2xx 가 아닌 답의 까닭 */
    virtual Trouble trouble (const net::Reply&) const = 0;

    /** 서비스의 자리 (시험은 이 기기 안의 흉내로) */
    juce::String base;
};

} // namespace pd::ai
