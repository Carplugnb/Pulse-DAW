#include "DeviceScenario.h"
#include "../engine/StallTrace.h"
#include "../ui/SystemInfo.h"

namespace pd
{

/** 8: 앱이 뒤로 갔다 돌아오기를 거듭하고, GPU 그리기를 떼었다 붙이기를 거듭한다.
    9: 화면 스레드를 일부러 3.5초 세워, 멈춘 동안 모든 스레드의 자리가 적히는지 본다 (기록하는 쪽의 시험).
    10 부터 99: 곡을 틀어 놓은 채 켜고 바로 닫는다 (한 번에 여럿을 돌린다: 10,11,12 …).

    픽셀 8 에서 앱을 닫다가 화면 스레드가 멈춘 채로 남거나 (2026-12-26 · 27) 드라이버 안에서 꺼졌다 (27). 까닭과 고친 것은 tools/patch_juce_opengl.py.
    되풀이해서 잡고, 고친 것이 듣는지 본다. 멈추면 StallTrace 가 모든 스레드의 자리를 logcat 의 PulseStuck 줄로 적는다.
    69 까지는 앱이 하는 그대로다 (뒤로 갈 때 GPU 그리기를 먼저 놓는다). 70 부터는 견주려고 예전처럼 화면이 사라질 때까지 둔다: 픽셀 8 의 두 번이 모두
    그쪽이었다 (열두 번 가운데). 앱이 쓰지 않는 길이지만, 앱이 이미 뒤로 가 코어가 몇 개뿐일 때 닫으므로 까닭을 고쳤는지 보는 데는 더 모질다. */
void DeviceScenario::busySong()
{
    then (100, [this]
    {
        main_.closeHome();
        session_.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session_.tracks())
            session_.deleteTrack (*t);
        session_.setBpm (120.0);
        session_.setLoopRange (0.0, 16.0);
        session_.setLoopEnabled (true);
        for (int i = 0; i < 4; ++i)
            if (auto* t = session_.addBuiltInTrack ("pulse-wave", "Wave " + juce::String (i + 1)))
                if (auto* clip = session_.createClip (*t, 0.0, 16.0))
                    for (int n = 0; n < 32; ++n)
                        clip->getSequence().addNote (48 + i * 7 + n * 5 % 12, te::BeatPosition::fromBeats (n * 0.5), te::BeatDuration::fromBeats (0.45), 100, 0, nullptr);
        main_.showPanel (MainComponent::Panel::mixer); // 미터가 움직여 화면이 쉬지 않고 그려진다
        if (! session_.isPlaying())
            session_.togglePlay();
    });
}

void DeviceScenario::buildAway()
{
    busySong();
    then (1500, [this]
    {
        log ("drawing with the GPU: " + juce::String (main_.isRenderingWithGpu() ? "yes" : "no"));
        stalltrace::expectQuick (5000);
        rounds_ = 0;
    });
    // 떼었다 붙이기: 앱이 뒤로 갈 때 하는 일을 화면이 보이는 채로
    for (int i = 0; i < 60; ++i)
    {
        then (40 + i * 29 % 90, [this] { main_.setAway (true); });
        then (10 + i * 13 % 40, [this] { main_.setAway (false); rounds_ += main_.isRenderingWithGpu() ? 1 : 0; });
    }
    then (300, [this]
    {
        log ("drawing let go of and taken back " + juce::String (rounds_) + " times");
        snap ("a1-again");
    });
    // 드라이버가 돌아오지 않는 척: 화면은 3초 넘게 붙잡히지 않고, 그동안은 GPU 없이 그리다가, 드라이버가 돌아오면 다시 GPU 로 그린다
    then (300, [this]
    {
        covered_ = main_.isRenderingWithGpu();
        if (! covered_)
            return;
        juce::OpenGLContext::pulseClosingTestDelayMs = 6000;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        main_.setAway (true);
        const auto held = juce::Time::getMillisecondCounterHiRes() - start;
        main_.setAway (false);
        check (held > 2500.0 && held < 4500.0 && juce::OpenGLContext::pulseClosingIsStuck() && ! main_.isRenderingWithGpu(),
               "a driver that doesn't come back holds the screen for 3 seconds, not for ever (" + juce::String (held, 0) + " ms)");
    });
    then (1000, [this]
    {
        if (covered_)
            check (! main_.isRenderingWithGpu() && session_.isPlaying(), "the app goes on without the GPU meanwhile");
        snap ("a1b-without-the-gpu");
    });
    waitUntil ("the GPU to be back", 9000, [this] { return ! covered_ || main_.isRenderingWithGpu(); });
    then (500, [this]
    {
        if (covered_)
            check (main_.isRenderingWithGpu() && ! juce::OpenGLContext::pulseClosingIsStuck(), "and draws with it again once the driver is back");
        snap ("a1c-with-the-gpu");
    });
    // 뒤로 갔다 오기: 파일 고르기 화면이 위에 떴다 사라진다. 지금 방식으로 스무 번, 예전 방식으로 스무 번
    for (const auto keep : { false, true })
    {
        then (100, [this, keep]
        {
            MainComponent::keepGpuWhenAway = keep;
            rounds_ = 0;
            covered_ = systeminfo::coverForTest (true);
            if (covered_)
                systeminfo::coverForTest (false);
            else
                log ("nothing can be put in front of the app here");
        });
        then (1500, [] {});
        for (int i = 0; i < 20; ++i)
        {
            then (150 + i * 37 % 200, [this]
            {
                if (! covered_)
                    return;
                if (! session_.isPlaying())
                    session_.togglePlay(); // 뒤로 갈 때 멈춘다
                systeminfo::coverForTest (true);
            });
            waitUntil ("the app to go away", 5000, [this] { return ! covered_ || main_.isAway(); }, 20);
            then (250 + i * 53 % 400, [this] { if (covered_) systeminfo::coverForTest (false); });
            waitUntil ("the app to come back", 5000, [this] { return ! covered_ || ! main_.isAway(); }, 20);
            then (10, [this]
            {
                if (covered_ && main_.isAway() && ! systeminfo::isInFront()) // 위에 띄운 화면이 닫히지 않았다: 앱이 돌아오지 못한 것이 아니다
                {
                    log ("what was put in front of the app stays there on this device");
                    covered_ = false;
                }
                rounds_ += covered_ && ! main_.isAway() ? 1 : 0;
            });
        }
        then (500, [this, keep]
        {
            check (! covered_ || rounds_ == 20, juce::String ("the app went away and came back twenty times, ") + (keep ? "drawing until the screen is gone" : "letting go of the GPU first") + " (" + juce::String (rounds_) + ")");
            snap (keep ? "a3-back" : "a2-back");
        });
    }
    then (100, [this]
    {
        MainComponent::keepGpuWhenAway = false;
        stalltrace::expectQuick (0);
        if (session_.isPlaying())
            session_.togglePlay();
    });
}

void DeviceScenario::buildStuck()
{
    busySong();
    then (1000, [] { stalltrace::expectQuick (2000); });
    then (300, [] { juce::Thread::sleep (3500); });
    then (500, [this]
    {
        stalltrace::expectQuick (0);
        int threads = 0, answered = 0, reports = 0;
        for (const auto& line : juce::StringArray::fromLines (stallFile().loadFileAsString()))
        {
            reports += line.startsWith ("STUCK") ? 1 : 0;
            threads += line.startsWith ("T ") ? 1 : 0;
            answered += line.startsWith ("T ") && ! line.contains ("(no answer)") ? 1 : 0;
        }
        check (reports == 1 && threads > 5 && answered * 2 > threads, "a stuck screen is written down while it is stuck, with where every thread is (" + juce::String (reports) + " report, " + juce::String (answered) + " of " + juce::String (threads) + " threads)");
        if (session_.isPlaying())
            session_.togglePlay();
    });
}

void DeviceScenario::buildLeave()
{
    busySong();
    then (700 + number_ * 37 % 500, [this]
    {
        MainComponent::keepGpuWhenAway = number_ >= 70;
        check (session_.isPlaying(), juce::String ("closing while the song plays, ") + (MainComponent::keepGpuWhenAway ? "drawing until the screen is gone" : "letting go of the GPU first") + (main_.isRenderingWithGpu() ? "" : " (no GPU here)"));
    });
}

} // namespace pd
