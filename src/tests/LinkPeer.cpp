#include "LinkPeer.h"
#include "../Edition.h"
#include <juce_core/juce_core.h>

#if PULSE_LINK
#if JUCE_LINUX || JUCE_ANDROID
 #define LINK_PLATFORM_LINUX 1
#elif JUCE_MAC
 #define LINK_PLATFORM_MACOSX 1
#elif JUCE_WINDOWS
 #define LINK_PLATFORM_WINDOWS 1
#endif
#include <ableton/Link.hpp>

namespace pd::test
{

struct LinkPeer::Impl
{
    explicit Impl (double bpm) : link (bpm) { link.enableStartStopSync (true); }
    ableton::Link link;
    // 두 시계의 차이 (한 번 재 두면 시험하는 동안은 같다)
    const double offsetUs = (double) link.clock().micros().count() - juce::Time::getMillisecondCounterHiRes() * 1000.0;
};

LinkPeer::LinkPeer (double bpm) : impl_ (std::make_unique<Impl> (bpm)) {}
LinkPeer::~LinkPeer() = default;

void LinkPeer::enable (bool on) { impl_->link.enable (on); }
int LinkPeer::peers() const { return (int) impl_->link.numPeers(); }
double LinkPeer::tempo() const { return impl_->link.captureAppSessionState().tempo(); }

void LinkPeer::setTempo (double bpm)
{
    auto state = impl_->link.captureAppSessionState();
    state.setTempo (bpm, impl_->link.clock().micros());
    impl_->link.commitAppSessionState (state);
}

bool LinkPeer::isPlaying() const { return impl_->link.captureAppSessionState().isPlaying(); }

void LinkPeer::setPlaying (bool on)
{
    auto state = impl_->link.captureAppSessionState();
    state.setIsPlaying (on, impl_->link.clock().micros());
    impl_->link.commitAppSessionState (state);
}

double LinkPeer::phaseAt (double ms, double beatsPerBar) const
{
    return impl_->link.captureAppSessionState().phaseAtTime (std::chrono::microseconds ((juce::int64) (ms * 1000.0 + impl_->offsetUs)), beatsPerBar);
}

} // namespace pd::test

#else // Link 없이 빌드한 판: 상대가 없다

namespace pd::test
{
struct LinkPeer::Impl {};
LinkPeer::LinkPeer (double) {}
LinkPeer::~LinkPeer() = default;
void LinkPeer::enable (bool) {}
int LinkPeer::peers() const { return 0; }
double LinkPeer::tempo() const { return 0.0; }
void LinkPeer::setTempo (double) {}
bool LinkPeer::isPlaying() const { return false; }
void LinkPeer::setPlaying (bool) {}
double LinkPeer::phaseAt (double, double) const { return 0.0; }
} // namespace pd::test

#endif
