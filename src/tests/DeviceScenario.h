#pragma once
#include "LinkPeer.h"
#include "../ui/MainComponent.h"
#include <atomic>
#include <deque>
#include <future>
#include <map>
#include <thread>

namespace pd::bridge { class RemoteEditorView; }

namespace pd
{
class AddTrackPage;

/** 실기기 조작성 시나리오 (Firebase Test Lab "게임 루프" 로 켜진다. PC 는 `--scenario`).
    진짜 창에 터치를 넣어(손가락과 같은 길: 창 → 부품 찾기 → 메뉴 · 시트) 정해진 순서로 써 보고
    걸린 시간 · 소리 · 녹음 · 터치 대상 크기(mm) · Stem Separator 속도를 재서 로그(태그 PulseScenario)와
    결과 폴더(요약 · 화면 PNG)에 남긴다. 끝나면 앱을 닫는다. */
class DeviceScenario : private juce::Timer
{
public:
    DeviceScenario (Session&, MainComponent&, juce::File outDir, std::function<void()> onFinished);
    ~DeviceScenario() override;

    /** 안드로이드: 게임 루프로 켜졌는지 (TEST_LOOP 인텐트). */
    static bool launchedAsTestLoop();
    /** 몇 번 시나리오인지 (게임 루프 인텐트의 scenario, PC 는 PD_SCENARIO): 1 조작성 · 2 Windows 플러그인 · 3 곡 만들기 · 4 한계 재기 · 5 노래와 직접 만든 악기 · 8 뒤로 갔다 오기 · 9 멈춤 기록 · 10~99 켜고 닫기 · 100 AI 연결 · 101 AI 대화창 */
    static int scenarioNumber();
    /** 결과 폴더: 안드로이드는 /sdcard/Android/data/<패키지>/files/scenario (Test Lab 이 가져간다). */
    static juce::File defaultOutputFolder();
    /** 켜지는 동안과 화면이 굳는 동안의 스택 기록 (StallTrace.h, 시나리오마다 하나) */
    static juce::File stallFile();
    /** 안드로이드: 액티비티를 닫는다 (게임 루프가 끝났다고 알린다). */
    static void finishActivity();

private:
    juce::Component::SafePointer<juce::Slider> vitKnob_;
    double vitKnobValue_ = 0;
    struct Step
    {
        int delayMs = 0;
        std::function<void()> run;
        std::function<bool()> until; // 있으면 참이 될 때까지 (또는 timeoutMs) 기다린다
        int timeoutMs = 0;
        juce::String name;
    };
    void then (int delayMs, std::function<void()> fn) { steps_.push_back ({ delayMs, std::move (fn), {}, 0, {} }); }
    void waitUntil (const juce::String& name, int timeoutMs, std::function<bool()> cond, int everyMs = 100) { steps_.push_back ({ everyMs, {}, std::move (cond), timeoutMs, name }); }
    void timerCallback() override;
    void build();
    void buildWine();  // 2: Wine + Box64 런타임 설치 · 접두 · 검사 · 플러그인 띄우기 · 소리 · 화면 멈춤
    void buildSong();  // 3: 곡 하나를 처음부터 끝까지 (DeviceScenarioSong.cpp)
    void buildBench(); // 4: 한계 재기 (DeviceScenarioBench.cpp)
    void buildStudio(); // 5: 노래하는 트랙 · 직접 만든 신스와 이펙트 (DeviceScenarioStudio.cpp)
    void buildAway();   // 8: 뒤로 갔다 오기 (DeviceScenarioAway.cpp)
    void buildStuck();  // 9: 멈춘 화면을 적는지
    void buildLeave();  // 10 부터 99: 켜고 바로 닫기
    void buildAi();     // 100: AI 연결 (DeviceScenarioAi.cpp)
    void buildChat();   // 101: AI 대화창 (DeviceScenarioChat.cpp)
    void busySong();
    int rounds_ = 0;
    std::future<std::pair<int, juce::String>> chord_; // 뒤에서 치는 첫 화음: 끊긴 음의 수와 자세한 것
    int lateSounds() const;
    juce::int64 soundMemoryMb() const;
    void benchTracks (int wanted);
    void benchModes (int wanted, bool early);
    static constexpr int numBenchModes = 6;
    bool benchStopped_[numBenchModes] {}; // 견주는 방식마다 (DeviceScenarioBench.cpp 의 modes)
    int benchBest_[numBenchModes] {}, benchDrops_[numBenchModes] {}, benchLate_ = 0, benchBuffer0_ = 0;
    double stoodStill_ = 0.0; // 소리가 0.15초 넘게 멈춘 가운데 가장 긴 것 (ms)
    std::shared_ptr<juce::Thread> calmProbe_;
    double benchCpu0_ = 0.0;
    std::map<std::string, double> benchThreads0_;
    juce::Array<int> benchBuffers_;
    void handleSteps(); // 1 가운데 길이 손잡이 부분 (DeviceScenarioMore.cpp)
    void turnSteps();   // 3 가운데: 곡을 트는 채로 기기를 돌린다 · 화면 자판 (DeviceScenarioTurn.cpp)
    void turnDevice (bool upright);
    bool tall() const;
    /** 앱이 창을 다 쓰고 있는지 (상태 막대 · 카메라 구멍의 자리는 빼고) */
    bool fillsWindow() const;
    bool wasTall_ = false;
    juce::Component::SafePointer<juce::TextEditor> typing_;
    void buildTempo();  // 1 의 끝: 빠르기 창 · Link (DeviceScenarioTempo.cpp)
    std::vector<double> tapTimes_;
    std::unique_ptr<test::LinkPeer> linkPeer_;
    /** 기다리는 동안 화면 스레드가 얼마나 멈췄는지 · 메모리 · 자식 프로세스를 재서 남긴다 */
    void watchHealth (const juce::String& phase);
    void pluginSteps(); // 2 · 7: 플러그인 하나를 넣고 소리와 화면을 본다
    void buildLend();   // 6 공개판: 닫힌 판에 플러그인을 빌려준다
    void buildBorrow(); // 7 닫힌 판: 공개판이 돌리는 플러그인을 쓴다
    /** 함께 깔아 둔 다른 앱의 시나리오를 띄운다 */
    static bool launchScenario (const juce::String& package, int scenario, juce::String& error);
    double lastBusy_ = 0.0;
    int number_ = 1;
    double lastPoll_ = 0.0, worstGapMs_ = 0.0;
    juce::String watchedPhase_;
    juce::uint32 lastHealthLog_ = 0;
    std::atomic<bool> bgDone_ { false };
    juce::String bgResult_;
    juce::File extraZip_;
    juce::String extraName_;
    std::thread bgThread_;

    // 터치 (창 기준 좌표)
    juce::ComponentPeer* peer() const;
    juce::Point<float> toPeer (juce::Component&, juce::Point<float> local) const;
    void touch (juce::Point<float> peerPos, bool down, int index = 0);
    void move (juce::Point<float> peerPos, int index = 0);
    void send (juce::Point<float> screen, bool down, int index, int button, juce::ComponentPeer* target = nullptr);
    /** 톡 (누르고 80ms 뒤 뗀다) · 길게 (700ms) · 끌기 */
    void tapAt (juce::Point<float> peerPos);
    void tapOn (juce::Component&);
    void pressOn (juce::Component&, int ms);
    void holdAt (juce::Point<float> peerPos);
    void dragAt (juce::Point<float> from, juce::Point<float> to, int ms);

    // 화면 찾기
    juce::Component* findByTitle (const juce::String& text, bool exact = false) const;
    juce::Component* findByTooltip (const juce::String& prefix) const;
    juce::Component& top() const { return *main_.getTopLevelComponent(); }

    /** + 를 손가락으로 누르고 "트랙 추가" 창이 뜨면 choose 를 한다 (앞 화면이 닫히는 중이라 안 떴으면 다시 누른다). */
    void openAddTrack (const juce::String& what, std::function<void (AddTrackPage&)> choose);
    AddTrackPage* addTrackPage() const;

    void check (bool ok, const juce::String& what);
    /** 마지막으로 뜬 메뉴(하위 메뉴까지)에서 그 글자로 시작하는 항목을 직접 고른다 (손가락으로 안 될 때 이어 가려고). */
    bool invokeMenuItem (const juce::String& text);
    juce::AlertWindow* visibleAlert() const;
    void dismissAlert (juce::AlertWindow&);
    void log (const juce::String& line);
    void snap (const juce::String& name);
    void auditTouchTargets (const juce::String& screen);
    double mmPerPixel() const;
    static juce::int64 peakMemoryKb();

    Session& session_;
    MainComponent& main_;
    juce::File out_;
    int frames0_ = 0;
    juce::Image before_;
    bridge::RemoteEditorView* remoteView();
    static int colourCount (const juce::Image&);
    /** 플러그인 화면 그림: 앱 안 X 서버로 보이면 그 화면을, 아니면 받은 그림을. 1초에 한 번만 새로 읽는다. */
    juce::Image screenImage (bool fresh = false);
    juce::Image screenCache_;
    double screenCacheAt_ = 0;
    /** 앱과 자식 프로세스(Wine · Box64)의 메모리(PSS)를 적는다. */
    void logMemory (const juce::String& label);
    std::function<void()> onFinished_;
    std::deque<Step> steps_;
    juce::uint32 stepStarted_ = 0;
    bool waited_ = false;
    int dismissAttempts_ = 0;
    bool muteBefore_ = false;
    int marginRow_ = 0;
    double sliderBefore_ = 0.0, zoomBefore_ = 0.0;
    juce::Point<float> pinchCentre_;
    int ok_ = 0, failed_ = 0;
    juce::StringArray report_;
    juce::int64 startedAt_ = 0;
    // 재는 동안 쓰는 값
    double t0_ = 0.0, beat0_ = 0.0;
    float peak_ = -100.0f;
    int xruns0_ = 0, menus_ = 0;
    int tracksBefore_ = 0;
    bool covered_ = false;
    te::EditItemID songClip_, joinTrack_;
    te::EditItemID handleClip_; // 길이 손잡이를 볼 리전
    int handleRow_ = 0;
    double handleLength_ = 0.0;
    juce::Point<float> handleAt_;
    std::unique_ptr<juce::ChildProcess> linkOpener_; // Wine 안에서 인터넷 주소를 여는 프로그램
    juce::StringArray links_;
    juce::String menuText_;
    juce::PopupMenu lastMenu_;
    std::thread songThread_;
    std::atomic<bool> songReady_ { false };
};

} // namespace pd
