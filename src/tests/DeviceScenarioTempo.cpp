// 1번 시나리오의 끝: 빠르기 창을 손가락으로 열어 두드려 보고, 같은 기기 안에 띄운 Link 상대와 박자를 맞춰 본다.
// (Link 는 데스크톱에서 소리의 때까지 재 본다: LinkTest.h. 여기서는 이 기기의 네트워크와 오디오 스레드에서도 도는지)
#include "DeviceScenario.h"
#include "../engine/AudioStream.h"
#include "../engine/LinkSync.h"
#include "../ui/MainComponent.h"
#include "../ui/TempoPad.h"

namespace pd
{

void DeviceScenario::buildTempo()
{
    const auto pad = [this]() -> TempoPad*
    {
        auto* sheet = dynamic_cast<ui::Sheet*> (main_.overlay());
        return sheet != nullptr ? dynamic_cast<TempoPad*> (sheet->content()) : nullptr;
    };
    then (600, [this]
    {
        if (session_.isPlaying())
            session_.togglePlay();
        main_.showOverlay (nullptr);
        session_.setBpm (120.0);
        tapOn (main_.controlBar().lcd().bpmSlider());
    });
    then (900, [this, pad]
    {
        check (pad() != nullptr, "a tap on the tempo opens its window");
        check (juce::approximatelyEqual (session_.bpm(), 120.0), "and doesn't change it (" + tempoNumber (session_.bpm()) + ")");
        snap ("16-tempo");
        tapTimes_.clear();
    });
    for (int i = 0; i < 6; ++i)
        then (480, [this, pad]
        {
            if (auto* p = pad())
            {
                tapTimes_.push_back (juce::Time::getMillisecondCounterHiRes());
                tapOn (p->tapButton());
            }
        });
    then (500, [this]
    {
        if (tapTimes_.size() < 2)
            return;
        const auto expected = 60000.0 * (double) (tapTimes_.size() - 1) / (tapTimes_.back() - tapTimes_.front());
        check (std::abs (session_.bpm() - expected) < 4.0, "tapping along with a finger sets the tempo (" + tempoNumber (session_.bpm()) + ", tapped at " + juce::String (expected, 1) + ")");
        snap ("16b-tempo-tapped");
        main_.showOverlay (nullptr);
        linkPeer_ = std::make_unique<test::LinkPeer> (100.0);
        session_.link().setEnabled (true);
        linkPeer_->enable (true);
    });
    waitUntil ("another Link app", 12000, [this] { return session_.link().numPeers() > 0 && linkPeer_->peers() > 0; });
    then (500, [this]
    {
        if (session_.link().numPeers() == 0)
        {
            log ("Link: two apps on this device don't see each other (no network?)");
            session_.link().setEnabled (false);
            linkPeer_.reset();
            return;
        }
        check (std::abs (linkPeer_->tempo() - session_.bpm()) < 0.01, "Link finds another app and both have one tempo (" + tempoNumber (session_.bpm()) + ")");
        session_.togglePlay();
    });
    then (60, [this]
    {
        if (linkPeer_ != nullptr)
            check (session_.link().isWaiting(), "play waits for the next bar (" + juce::String (session_.link().beatsUntilStart(), 2) + " beats)");
    });
    waitUntil ("Link start", 5000, [this] { return linkPeer_ == nullptr || ! session_.link().isWaiting(); });
    then (3500, [this]
    {
        if (linkPeer_ == nullptr)
            return;
        auto* device = session_.deviceManager().getCurrentAudioDevice();
        const auto delay = device != nullptr ? audiostream::outputDelay (*device) * 1000.0 : 0.0;
        const auto pretend = juce::SystemStats::getDeviceDescription().contains ("sdk_gphone"); // 가상 기기는 소리 시계가 흔들린다
        check (session_.isPlaying() && std::abs (session_.link().errorMs()) < (pretend ? 15.0 : 6.0),
               "and it plays in step with it (" + juce::String (session_.link().errorMs(), 2) + " ms off by its own measure, output delay " + juce::String (delay, 1) + " ms)");
        snap ("17-link");
        session_.togglePlay();
    });
    then (500, [this]
    {
        if (linkPeer_ == nullptr)
            return;
        check (! linkPeer_->isPlaying(), "stopping stops the other app");
        session_.link().setEnabled (false);
        linkPeer_.reset();
    });
}

} // namespace pd
