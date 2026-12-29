#pragma once

#include "NearbyServer.h"
#include "Relay.h"

namespace pd::ai
{

/** AI 연결의 주인: 켜고 끄기, 어디까지 할 수 있는지, 붙여 넣을 주소, AI 가 한 일. 화면은 ui/AiPage.h, 앱에는 MainComponent 가 하나 둔다.
    꺼져 있는 것이 처음이고, 사람이 켜기 전에는 밖으로 아무 연결도 하지 않는다. 모두 메시지 스레드에서. */
class Link : private juce::Timer
{
public:
    /** store: 설정과 열쇠를 적는 파일 (앱만 읽는 폴더에. 구글 백업에서 빠진다: android/res/xml/backup_rules.xml) */
    Link (Session&, juce::File store);
    ~Link() override;

    /** 중계 서버 (relay/wrangler.jsonc 의 주소와 같게) */
    static constexpr const char* relayHost = "pulse-relay.semanti-symptom.org";

    bool isOn() const { return on_; }
    void setOn (bool);
    Level level() const { return level_; }
    void setLevel (Level);
    /** 같은 Wi-Fi 에서 바로 붙는 길도 연다 */
    bool nearby() const { return nearby_; }
    void setNearby (bool);
    /** 주소를 새로 만든다: 예전 주소로는 더 붙을 수 없다 */
    void renewAddress();

    /** AI 앱에 붙여 넣는 주소 (중계 서버를 지난다) */
    juce::String address() const;
    /** 같은 네트워크에서 바로 붙는 주소. 꺼 두었거나 네트워크가 없으면 빈 글자 */
    juce::String nearbyAddress() const;
    Relay::State state() const { return pretended_ ? pretended_->state : relay_.state(); }
    /** 이 기기에서 중계 서버에 붙을 수 있는지 (데스크톱 시험판에서는 안 된다) */
    bool canReachRelay() const;
    /** 이 주소로 마지막에 말을 건 AI 앱 ("Claude"). 아직 없으면 빈 글자 */
    juce::String aiApp() const;
    /** 이 이름의 앱이 이 주소로 말을 건 적이 있는지 */
    bool hasApp (const juce::String& name) const;
    /** 화면 시험: 이렇게 이어진 것처럼 보인다 */
    void pretendForTest (Relay::State state, const juce::String& client) { pretended_ = Pretended { state, client }; changed(); }

    struct Did
    {
        juce::Time at;
        juce::String what;   // "트랙 5개를 만들었어요" · 곡을 바꾸지 않았으면 도구의 이름
        juce::String client; // "Claude" …
        bool changed = false, failed = false;
        bool talked = false; // 대화창에서 부탁한 일
    };
    /** 새것부터 (백 개까지) */
    const std::deque<Did>& history() const { return history_; }

    /** 앱이 뒤로 갔다 · 돌아왔다. 뒤에 있는 동안에도 이어져 있게 한다 (삼십 분 동안 부름이 없으면 쉰다) */
    void setAway (bool);

    std::function<void()> onChange;          // 화면을 다시 그릴 만한 것이 바뀌었다
    std::function<void (const Did&)> onDid;
    std::function<void (const juce::String& app)> onLinked; // 이 주소로 AI 앱이 처음 말을 걸었다

    Tools& tools() { return tools_; }
    Endpoint& endpoint() { return endpoint_; }
    /** 대화창의 AI 가 부른 도구. AI 앱이 부른 것과 같은 길을 간다: 허락한 만큼만 하고, 기록도 남는다 */
    void call (const juce::String& tool, const juce::var& arguments, const juce::String& who, std::function<void (const Answer&, const Did&)> done);

private:
    void timerCallback() override;
    void apply();
    void save() const;
    void changed();
    void keepAwake();
    void seen (const juce::String& client);
    const Did& record (const juce::String& title, bool changes, const Answer&, const juce::String& who, bool talked);
    juce::String relayUrl() const;

    const juce::File store_;
    Tools tools_;
    Endpoint endpoint_;
    Relay relay_;
    std::unique_ptr<NearbyServer> server_;

    bool on_ = false, nearby_ = false;
    Level level_ = Level::change;
    juce::String key_, relay_url_; // relay_url_: 파일에 적어 둔 다른 중계 서버 (시험 · 직접 여는 사람)
    juce::StringArray clients_;    // 이 주소로 말을 건 AI 앱들이 댄 이름 (마지막에 말을 건 것이 맨 앞)
    struct Pretended { Relay::State state; juce::String client; };
    std::optional<Pretended> pretended_;

    bool away_ = false, resting_ = false, awake_ = false;
    juce::int64 lastCall_ = 0, awakeSince_ = 0;
    juce::String shownNearby_;
    std::deque<Did> history_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Link)
};

} // namespace pd::ai
