#include "DeviceScenario.h"
#include "../engine/StallTrace.h"
#include "../ui/SystemInfo.h"

namespace pd
{

/** 8: 앱이 뒤로 갔다 돌아오기를 거듭하고, GPU 그리기를 떼었다 붙이기를 거듭한다.
    10 부터 39: 곡을 틀어 놓은 채 켜고 바로 닫는다 (한 번에 여럿을 돌린다: 10,11,12 …).

    픽셀 8 에서 앱을 닫다가 화면 스레드가 멈춘 채로 남은 적이 있다 (2026-12-26, 일흔여섯 번 닫은 가운데 한 번). 되풀이해서 그 자리를 잡고,
    고친 것이 듣는지 본다. 멈추면 StallTrace 가 모든 스레드의 자리를 logcat 의 PulseStuck 줄로 적는다.
    GPU 그리기를 두는 방식 둘을 견준다: 화면이 사라질 때까지 두기(예전) · 뒤로 갈 때 먼저 놓기(지금). 켜고 닫기는 짝수가 예전 방식이다. */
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
            then (10, [this] { rounds_ += covered_ && ! main_.isAway() ? 1 : 0; });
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

void DeviceScenario::buildLeave()
{
    busySong();
    then (700 + number_ * 37 % 500, [this]
    {
        MainComponent::keepGpuWhenAway = number_ % 2 == 0;
        check (session_.isPlaying(), juce::String ("closing while the song plays, ") + (MainComponent::keepGpuWhenAway ? "drawing until the screen is gone" : "letting go of the GPU first") + (main_.isRenderingWithGpu() ? "" : " (no GPU here)"));
    });
}

} // namespace pd
