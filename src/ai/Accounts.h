#pragma once

#include "ChatGptPlan.h"
#include <juce_events/juce_events.h>
#include <map>

namespace pd::ai
{

/** 대화창에서 쓸 AI 의 계정들: 키를 확인해서 넣고, ChatGPT 로 로그인하고, 어느 모델로 말할지 기억한다.
    비밀(키 · 토큰)은 ai.accounts 에 잠가 두고 (net/Vault.h), 나머지는 ai-chat.json 에 적는다. 비밀은 그 서비스로 가는 요청에만 쓰고, 기록 · 화면 · 버그 신고 어디에도 나가지 않는다.
    따로 적지 않은 것은 모두 메시지 스레드에서. */
class Accounts
{
public:
    explicit Accounts (const juce::File& folder);
    ~Accounts();

    enum class Busy { no, checking, browser }; // browser: 브라우저에서 로그인하기를 기다린다
    struct State
    {
        bool connected = false;
        bool plan = false;           // ChatGPT 요금제로 (키가 아니라)
        juce::String label;          // 누구의 것인지: "me@example.com" · "…a1B2"
        std::vector<Model> models;   // 앞의 것이 처음 고르는 것
        juce::String model;          // 고른 것 (비었으면 앞의 것)
        juce::int64 asked = 0;       // 목록을 받아 온 때
        Busy busy = Busy::no;
        juce::String problem;        // 방금 왜 안 됐는지 (사람에게)
    };
    const State& of (Who w) const { return states_.at (w); }
    bool any() const;
    /** 지금 말하는 상대. 이어 둔 것이 없으면 뜻이 없다 */
    Who who() const { return who_; }
    void choose (Who);
    Model model (Who) const;
    void chooseModel (Who, const juce::String& id);

    /** 이 빌드에서 ChatGPT 요금제로 로그인할 수 있는지 (src/Edition.h) */
    static bool planAllowed();
    /** 이 기기에서 서비스까지 이을 수 있는지 (데스크톱 시험판에서는 안 된다) */
    static bool canReach();
    /** canReach 이거나, 시험의 흉내 서버를 쓰는 중 */
    bool reachable() const { return canReach() || locker_->base.isNotEmpty(); }

    /** 서비스에 물어봐서 맞는 키면 잠가 둔다 */
    void useKey (Who, const juce::String& key);
    /** ChatGPT 로 계속하기: onBrowser 로 열 주소가 온다. another: 앞에 쓰던 것과 다른 계정으로 */
    void signIn (bool another);
    /** 확인하거나 기다리던 것을 그만둔다 */
    void cancel (Who);
    /** 끊는다: 키를 지우거나 로그아웃한다 */
    void forget (Who);
    /** 쓰다 보니 더는 받아 주지 않는다 (키를 지웠거나 로그인이 끝났다) */
    void lost (Who, const juce::String& problem);
    /** 앞에 적힌 까닭을 지운다 */
    void dismissProblem (Who);
    /** 하루가 지났으면 모델 목록을 새로 받아 온다 (새 모델이 나온다) */
    void refresh (Who);
    bool isWaitingForBrowser() const { return states_.at (Who::chatgpt).busy == Busy::browser; }

    std::function<void()> onChange;
    std::function<void (const juce::String& address)> onBrowser;
    std::function<void (Who)> onReady; // 막 이어졌다

    /** 여기부터는 뒤의 스레드에서 쓴다 (Chat). 이것이 살아 있는 동안에는 Accounts 가 없어져도 된다 */
    class Locker
    {
    public:
        /** 부를 때 쓸 키 또는 토큰. 안 되면 빈 글자와 trouble */
        juce::String secret (Who, bool renew, Trouble&, net::Stopper&);
        std::shared_ptr<const Mind> mind (Who) const;

    private:
        friend class Accounts;
        void load();       // 처음 쓸 때 한 번
        bool save() const; // 잠가 두지 못했으면 false
        plan::Places places() const;

        juce::File file;
        juce::String base; // 시험: 모든 서비스가 이 주소 밑에 있다
        mutable juce::CriticalSection lock;
        bool loaded = false;
        std::map<Who, juce::String> keys;
        plan::Saved saved;
    };
    std::shared_ptr<Locker> locker() const { return locker_; }
    /** 시험: 서비스들 대신 이 기기 안의 흉내로 (http://127.0.0.1:…) */
    void useServersForTest (const juce::String& base);

private:
    /** 뒤에서 하는 일 하나. 뒤의 스레드가 채우고, 끝나면 메시지 스레드가 읽는다 */
    struct Job
    {
        net::Stopper stopper;
        bool connected = false, plan = false, notOurs = false;
        juce::String label, problem;
        std::vector<Model> models;
    };
    void start (Who, Busy, std::function<void (Job&)>);
    void done (Who, const std::shared_ptr<Job>&);
    void returned (const juce::String& address);
    void save() const;
    void changed();

    const juce::File file_;
    std::shared_ptr<Locker> locker_ = std::make_shared<Locker>();
    std::map<Who, State> states_;
    std::map<Who, std::shared_ptr<Job>> jobs_;
    Who who_ = Who::chatgpt;
    std::unique_ptr<net::LoopbackListener> listener_;
    plan::Attempt attempt_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool> (true);
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Accounts)
};

} // namespace pd::ai
