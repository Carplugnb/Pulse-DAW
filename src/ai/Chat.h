#pragma once

#include "Accounts.h"
#include "Link.h"

namespace pd::ai
{

/** 대화창: 사람이 적은 말을 고른 AI 에게 보내고, AI 가 부른 도구를 이 기기에서 해 주고, 할 일이 없을 때까지 되풀이한다.
    중계 서버를 지나지 않는다: 앱이 그 회사의 서버에 바로 묻는다. 대화는 앱이 켜져 있는 동안만 기억한다. 모두 메시지 스레드에서. */
class Chat : private juce::Timer
{
public:
    Chat (Link&, Accounts&);
    ~Chat() override;

    struct Line
    {
        enum class Kind
        {
            person,  // 사람이 적은 말
            mind,    // AI 의 말
            did,     // AI 가 한 일 ("트랙 3개를 만들었어요")
            trouble, // 안 된 까닭
            note     // 앱이 알려 주는 말
        };
        Kind kind = Kind::person;
        juce::String text;
        int id = 0;           // 늘어나기만 하는 번호
        Trouble::Kind why = Trouble::Kind::none; // trouble
    };
    /** 오래된 것부터 */
    const std::deque<Line>& lines() const { return lines_; }

    enum class State { idle, thinking, writing, working, waiting, stopping };
    State state() const { return state_; }
    bool isBusy() const { return state_ != State::idle; }
    /** 지금 하는 일: "생각하는 중…" · "음 적기…" (쉬고 있으면 빈 글자) */
    juce::String doing() const;

    void say (const juce::String& text);
    void stop();
    /** 문제가 나서 멈춘 자리에서 다시 */
    bool canTryAgain() const;
    void tryAgain();
    /** 새 대화 */
    void startOver();

    /** 마지막으로 부탁한 일에서 고친 것 가운데 지금 되돌릴 수 있는 걸음 수 (그 뒤에 사람이 고쳤으면 0) */
    int undoable() const;
    void undoLast();

    struct Used { juce::int64 in = 0, out = 0; };
    Used used() const { return used_; } // 이 대화에서 오간 토큰

    std::function<void()> onChange;

private:
    struct Run;
    void next();
    void finished();
    void work();
    void rest (); // 할 일이 끝났다
    void failed (const Trouble&);
    void timerCallback() override;
    Line& add (Line::Kind, const juce::String& text);
    void changed();
    void matchMind();
    void shorten (int keepTalks);
    static juce::String instructions();

    Link& link_;
    Accounts& accounts_;
    std::deque<Line> lines_;
    int lastId_ = 0;
    State state_ = State::idle;
    juce::String doing_;

    std::vector<Step> past_;       // AI 에게 보내는 지나온 말
    Who mind_ = Who::chatgpt;      // past_ 가 누구의 모양인지
    juce::String mindModel_, talk_;
    std::shared_ptr<Run> run_;     // 지금 기다리는 답
    int writing_ = 0;              // 오고 있는 글이 들어가는 줄의 id

    std::vector<Turn::Call> calls_;
    std::vector<Step::Result> results_;
    int rounds_ = 0, turnChanges_ = 0, ticket_ = 0;
    bool shortened_ = false;
    juce::String aside_;           // 다음 말에 곁들여 AI 에게 알려 줄 것
    juce::int64 lastIn_ = 0;
    Used used_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool> (true);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Chat)
};

} // namespace pd::ai
