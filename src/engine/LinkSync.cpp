#include "LinkSync.h"
#include "AudioStream.h"
#include "Session.h"
#include "../Edition.h"

#if PULSE_LINK
#if JUCE_LINUX || JUCE_ANDROID
 #define LINK_PLATFORM_LINUX 1
#elif JUCE_MAC
 #define LINK_PLATFORM_MACOSX 1
#elif JUCE_WINDOWS
 #define LINK_PLATFORM_WINDOWS 1
#endif
#include <ableton/Link.hpp>
#include <ableton/link/HostTimeFilter.hpp>

// 엔진 쪽 문 (tools/patch_tracktion.sh 10번)
namespace tracktion::inline engine
{
extern std::atomic<bool (*) (EditPlaybackContext&, double, bool)> pulseBlockStarting;
extern std::atomic<bool (*) (Edit&, double)> pulseHoldStart;
extern std::atomic<void (*) (int, double)> pulseBlockBegins;
}

namespace pd
{

std::function<void (bool)> LinkSync::holdNetwork;

namespace
{
/** -size/2 ~ size/2 로 접는다 */
double wrap (double v, double size)
{
    return v - size * std::round (v / size);
}

constexpr double tempoSame = 0.004; // 이보다 작은 차이는 같은 빠르기로 본다 (BPM)
}

//==============================================================================
struct LinkSync::Impl
{
    using Micros = std::chrono::microseconds;

    Impl (Session& s, double bpm) : session (s), link (bpm), sentTempo (bpm) {}

    Session& session;
    ableton::Link link;
    ableton::link::HostTimeFilter<ableton::Link::Clock> hostTime;

    // ---- 화면 스레드 ----
    double sentTempo = 120.0; // 우리와 Link 가 마지막으로 같았던 빠르기
    double smoothLatency = -1.0e9;
    int peers = 0;
    bool wePlayed = false, theyPlayed = false, greeted = false;

    // ---- 두 스레드 사이 ----
    std::atomic<te::Edit*> edit { nullptr }; // 주소만 견준다
    std::atomic<bool> follow { false };      // 켜져 있고 연결된 앱이 있다
    std::atomic<juce::int64> latencyUs { 0 };
    std::atomic<double> quantum { 4.0 };     // 한 마디 (4분음표 박)
    std::atomic<bool> waiting { false };
    std::atomic<double> startPhase { 0.0 }, startSeconds { 0.0 }, untilStart { 0.0 };
    std::atomic<float> error { 0.0f };

    // ---- 오디오 스레드 ----
    double sampleTime = 0.0, rate = 0.0, blockSeconds = 0.0;
    Micros blockHost { 0 };
    double smooth = 0.0;
    int skip = 0;
    bool nudged = false; // 빠르기를 건드려 두었다

    static std::atomic<Impl*> current; // 오디오 장치의 콜백 잠금 안에서 읽고, 그 잠금을 쥐고 바꾼다

    static void blockBegins (int numSamples, double sampleRate)
    {
        auto* self = current.load (std::memory_order_acquire);
        if (self == nullptr || sampleRate <= 0.0)
            return;
        if (! juce::approximatelyEqual (self->rate, sampleRate))
        {
            self->rate = sampleRate;
            self->sampleTime = 0.0;
            self->hostTime.reset();
        }
        self->blockHost = self->hostTime.sampleTimeToHostTime (self->sampleTime);
        self->sampleTime += numSamples;
        self->blockSeconds = numSamples / sampleRate;
    }

    static bool blockStarting (te::EditPlaybackContext& context, double startsAt, bool posted)
    {
        auto* self = current.load (std::memory_order_acquire);
        return self == nullptr || self->step (context, startsAt, posted);
    }

    static bool holdStart (te::Edit& e, double startsAt)
    {
        auto* self = current.load();
        return self != nullptr && self->hold (e, startsAt);
    }

    //==========================================================================
    /** 이 블록이 시작할 때 (오디오 스레드). 붙잡아 둔 시작이면, 이 블록에서 놓아도 되는지 */
    bool step (te::EditPlaybackContext& context, double startsAt, bool posted)
    {
        if (&context.edit != edit.load (std::memory_order_relaxed))
            return true;
        if (! follow.load (std::memory_order_relaxed))
        {
            waiting = false;
            letGo (context);
            return true;
        }

        const auto state = link.captureAudioSessionState();
        const auto heard = blockHost + Micros (latencyUs.load (std::memory_order_relaxed)); // 이 블록의 첫 소리가 들릴 때
        const auto bar = quantum.load (std::memory_order_relaxed);
        const auto bpm = juce::jmax (1.0, state.tempo());

        if (posted)
        {
            if (! waiting.load (std::memory_order_acquire))
                return true; // 우리가 붙잡은 시작이 아니다
            const auto beats = wrap (startPhase.load (std::memory_order_relaxed) - state.phaseAtTime (heard, bar), bar);
            const auto seconds = beats * 60.0 / bpm;
            untilStart.store (beats < 0.0 ? beats + bar : beats, std::memory_order_relaxed);
            if (seconds > blockSeconds * 0.5 || seconds < -blockSeconds * 2.0)
                return false;
            context.postPosition (te::TimePosition::fromSeconds (startSeconds.load (std::memory_order_relaxed)));
            waiting.store (false, std::memory_order_release);
            letGo (context);
            skip = 2; // 방금 정한 자리가 다음 블록부터 보인다
            return true;
        }

        const auto& tempo = context.edit.tempoSequence.getInternalSequence();
        const auto here = tempo.toBeats (te::TimePosition::fromSeconds (startsAt)).inBeats();
        const auto behind = wrap (state.beatAtTime (heard, bar) - here, 1.0);
        const auto ms = behind * 60000.0 / bpm;
        if (skip > 0)
            --skip;
        else if (std::abs (ms) > 40.0) // 자리를 옮겼거나, 상대의 박이 옮겨 갔다: 바로 그 자리로
        {
            context.postPosition (tempo.toTime (te::BeatPosition::fromBeats (here + behind)));
            letGo (context);
            skip = 2;
        }
        else // 조금씩: 1ms 에 0.2%, 많아야 0.4% (음높이로 7센트)
        {
            smooth += (ms - smooth) * 0.2;
            context.setTempoAdjustment (juce::jlimit (-0.004, 0.004, smooth * 0.002));
            nudged = true;
        }
        error.store ((float) ms, std::memory_order_relaxed);
        return true;
    }

    void letGo (te::EditPlaybackContext& context)
    {
        if (nudged)
            context.setTempoAdjustment (0.0);
        nudged = false;
        smooth = 0.0;
    }

    //==========================================================================
    /** 재생하려는 참 (화면 스레드). true 면 우리가 놓을 때까지 엔진이 기다린다 */
    bool hold (te::Edit& e, double startsAt)
    {
        if (! follow || &e != &session.edit())
            return false;
        const auto beat = e.tempoSequence.toBeats (te::TimePosition::fromSeconds (startsAt)).inBeats();
        const auto bars = session.barMap();
        const auto bar = bars.perBarAt (beat);
        const auto phase = juce::jlimit (0.0, bar, beat - bars.floorToBar (beat + 1.0e-6));
        edit = &e;
        quantum = bar;
        startPhase = phase;
        startSeconds = startsAt;
        untilStart = bar;
        waiting.store (true, std::memory_order_release);

        if (link.isStartStopSyncEnabled())
        {
            auto state = link.captureAppSessionState();
            if (! state.isPlaying())
            {
                const auto now = link.clock().micros();
                auto wait = phase - state.phaseAtTime (now, bar);
                if (wait <= 0.0)
                    wait += bar;
                state.setIsPlaying (true, state.timeAtBeat (state.beatAtTime (now, bar) + wait, bar));
                link.commitAppSessionState (state);
            }
        }
        return true;
    }

    void updateLatency (int nudgeMs)
    {
        auto* device = session.deviceManager().getCurrentAudioDevice();
        const auto seconds = device != nullptr ? audiostream::outputDelay (*device) : 0.0;
        const auto wanted = (juce::jlimit (0.0, 1.0, seconds) + nudgeMs / 1000.0) * 1.0e6;
        // 기기가 잰 값은 1~2 ms 씩 흔들린다: 크게 바뀐 것(버퍼 · 장치)만 바로, 나머지는 천천히
        smoothLatency = std::abs (wanted - smoothLatency) > 6000.0 ? wanted : smoothLatency + (wanted - smoothLatency) * 0.05;
        latencyUs = (juce::int64) smoothLatency;
    }

    /** 빠르기: 마지막으로 같았던 값에서 어느 쪽이 움직였는지 보고 다른 쪽에 알린다 */
    void matchTempo (const std::function<void (double, double)>& followed)
    {
        auto state = link.captureAppSessionState();
        const auto theirs = state.tempo();
        const auto leads = session.tempoPoints().size() > 1; // 곡 중간에 템포가 바뀌는 곡은 이 곡이 이끈다
        const auto ours = leads ? session.bpmAt (session.positionBeats()) : session.bpm();
        const auto weMoved = std::abs (ours - sentTempo) > tempoSame;
        const auto theyMoved = std::abs (theirs - sentTempo) > tempoSame;
        if (weMoved || (theyMoved && leads))
        {
            state.setTempo (ours, link.clock().micros());
            link.commitAppSessionState (state);
            sentTempo = ours;
        }
        else if (theyMoved)
        {
            // 연결되고 처음 바뀌는 것은 되돌릴 수 있게. 그 뒤로 상대가 손잡이를 돌리는 것까지 되돌리기에 쌓지는 않는다
            session.followTempo (theirs, ! greeted);
            sentTempo = session.bpm(); // 우리가 다룰 수 있는 범위로 잘렸으면 그 값
            if (std::abs (sentTempo - theirs) > tempoSame)
            {
                state.setTempo (sentTempo, link.clock().micros());
                link.commitAppSessionState (state);
            }
            if (! greeted && followed != nullptr)
                followed (ours, sentTempo);
            greeted = true;
        }
    }

    /** 재생 · 정지: 마찬가지로 어느 쪽이 바뀌었는지 보고 */
    void matchPlaying()
    {
        const auto we = session.isPlaying();
        if (! link.isStartStopSyncEnabled() || peers == 0)
        {
            wePlayed = we;
            theyPlayed = link.captureAppSessionState().isPlaying();
            return;
        }
        auto state = link.captureAppSessionState();
        const auto they = state.isPlaying();
        if (we != wePlayed)
        {
            wePlayed = theyPlayed = we;
            if (they != we) // 시작은 hold() 가 이미 알렸다
            {
                state.setIsPlaying (we, link.clock().micros());
                link.commitAppSessionState (state);
            }
        }
        else if (they != theyPlayed)
        {
            theyPlayed = they;
            if (they != we)
                session.togglePlay();
            wePlayed = session.isPlaying();
        }
    }
};

std::atomic<LinkSync::Impl*> LinkSync::Impl::current { nullptr };

//==============================================================================
LinkSync::LinkSync (Session& s) : session_ (s) {}

LinkSync::~LinkSync()
{
    onChange = nullptr;
    setEnabled (false);
}

void LinkSync::setEnabled (bool on)
{
    if (on == isEnabled())
        return;
    if (on)
    {
        impl_ = std::make_unique<Impl> (session_, session_.bpm());
        impl_->edit = &session_.edit();
        impl_->wePlayed = session_.isPlaying();
        impl_->updateLatency (nudge_);
        if (holdNetwork != nullptr)
            holdNetwork (true);
        impl_->link.enableStartStopSync (startStop_);
        impl_->link.enable (true);
        te::pulseBlockBegins = Impl::blockBegins;
        te::pulseBlockStarting = Impl::blockStarting;
        te::pulseHoldStart = Impl::holdStart;
        Impl::current = impl_.get();
        startTimerHz (20);
    }
    else
    {
        stopTimer();
        {
            // 콜백이 쓰고 있지 않을 때 떼어 낸다. 빠르기를 건드려 두었으면 되돌리고
            const juce::ScopedLock sl (session_.deviceManager().getAudioCallbackLock());
            Impl::current = nullptr;
            if (auto* context = session_.edit().getTransport().getCurrentPlaybackContext())
                impl_->letGo (*context);
        }
        te::pulseBlockBegins = nullptr;
        te::pulseBlockStarting = nullptr; // 기다리던 시작은 엔진이 다음 블록에서 바로 놓는다
        te::pulseHoldStart = nullptr;
        impl_->link.enable (false);
        impl_.reset();
        if (holdNetwork != nullptr)
            holdNetwork (false);
    }
    if (onChange != nullptr)
        onChange();
}

bool LinkSync::isEnabled() const { return impl_ != nullptr; }
int LinkSync::numPeers() const { return impl_ != nullptr ? impl_->peers : 0; }
bool LinkSync::isFollowing() const { return impl_ != nullptr && impl_->follow; }

void LinkSync::setStartStopSync (bool on)
{
    startStop_ = on;
    if (impl_ != nullptr)
        impl_->link.enableStartStopSync (on);
}
bool LinkSync::startStopSync() const { return startStop_; }

void LinkSync::setNudgeMs (int ms)
{
    nudge_ = juce::jlimit (-300, 300, ms);
    if (impl_ != nullptr)
        impl_->updateLatency (nudge_);
}
int LinkSync::nudgeMs() const { return nudge_; }

bool LinkSync::isWaiting() const { return impl_ != nullptr && impl_->waiting && session_.isPlaying(); }
double LinkSync::beatsUntilStart() const { return isWaiting() ? impl_->untilStart.load() : 0.0; }
double LinkSync::errorMs() const { return impl_ != nullptr ? (double) impl_->error.load() : 0.0; }

double LinkSync::aligned (double beat) const
{
    if (! isFollowing())
        return beat;
    const auto bars = session_.barMap();
    const auto bar = bars.perBarAt (beat);
    const auto phase = beat - bars.floorToBar (beat + 1.0e-6);
    const auto state = impl_->link.captureAppSessionState();
    const auto theirs = state.phaseAtTime (impl_->link.clock().micros() + Impl::Micros (impl_->latencyUs.load()), bar);
    const auto moved = beat + wrap (theirs - phase, bar);
    return moved < 0.0 ? moved + bar : moved;
}

void LinkSync::timerCallback()
{
    auto& i = *impl_;
    i.edit = &session_.edit();
    const auto peers = (int) i.link.numPeers();
    const auto changed = peers != i.peers;
    if (changed && peers == 0)
        i.greeted = false;
    i.peers = peers;
    i.follow = peers > 0;
    i.updateLatency (nudge_);
    if (! i.waiting)
        i.quantum = session_.barMap().perBarAt (session_.positionBeats());
    if (changed && onChange != nullptr)
    {
        onChange(); // 빠르기보다 먼저: "빠르기를 바꿨어요 · 되돌리기" 알림이 "연결됐어요" 에 덮이지 않게
        if (impl_ == nullptr)
            return; // 그 안에서 껐다
    }
    i.matchTempo (onTempoFollowed);
    i.matchPlaying();
}

} // namespace pd

#else // Link 없이 빌드한 판 (src/Edition.h): 화면에 이 기능이 나오지 않고, 불러도 아무 일도 하지 않는다

namespace pd
{
std::function<void (bool)> LinkSync::holdNetwork;
struct LinkSync::Impl {};
LinkSync::LinkSync (Session& s) : session_ (s) { juce::ignoreUnused (session_); }
LinkSync::~LinkSync() = default;
void LinkSync::setEnabled (bool) {}
bool LinkSync::isEnabled() const { return false; }
int LinkSync::numPeers() const { return 0; }
bool LinkSync::isFollowing() const { return false; }
void LinkSync::setStartStopSync (bool on) { startStop_ = on; }
bool LinkSync::startStopSync() const { return startStop_; }
void LinkSync::setNudgeMs (int ms) { nudge_ = ms; }
int LinkSync::nudgeMs() const { return nudge_; }
bool LinkSync::isWaiting() const { return false; }
double LinkSync::beatsUntilStart() const { return 0.0; }
double LinkSync::errorMs() const { return 0.0; }
double LinkSync::aligned (double beat) const { return beat; }
void LinkSync::timerCallback() {}
} // namespace pd

#endif
