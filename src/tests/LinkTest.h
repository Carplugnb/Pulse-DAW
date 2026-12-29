#pragma once

#include "../Edition.h"
#include "TestUtils.h"
#include "ClockedAudioDevice.h"
#include "LinkPeer.h"
#include "../engine/LinkSync.h"

namespace pd::test
{

/** 다른 앱과 빠르기 · 박자 맞추기 (Ableton Link): 상대 앱 하나를 진짜로 연결해서, 나온 소리가 상대의 박에 맞는지 잰다.
    PD_SELFTEST_ONLY=link */
inline void selfTestLink (Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED && ! JUCE_ANDROID
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    const auto until = [&pump] (int ms, const std::function<bool()>& done)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
        while (! done() && juce::Time::getMillisecondCounterHiRes() < end)
            pump (10);
        return done();
    };

    if (! edition::link)
    {
        Session session (freshFolder ("link"), false);
        session.link().setEnabled (true);
        check (! session.link().isEnabled(), "this build has no Link, and switching it on does nothing");
        return;
    }
    Session session (freshFolder ("link"), false);
    session.newProject (true);
    session.setLoopEnabled (false);
    ClockedAudioDevice::clockScale() = 1.0002; // 소리 장치의 시계는 컴퓨터의 시계와 조금 다르다 (0.02 %)
    if (! check (useClockedAudio (session, 256), "a clocked output for the Link test"))
        return;
    for (auto* t : session.tracks())
        session.setMute (*t, true); // 메트로놈만 듣는다
    session.setMetronomeEnabled (true);
    session.setMetronomeAccent (true);
    session.setBpm (120.0);

    auto& link = session.link();
    double followedFrom = 0.0, followedTo = 0.0;
    link.onTempoFollowed = [&] (double from, double to) { followedFrom = from; followedTo = to; };

    // 혼자일 때는 기다리지 않고 바로 튼다
    link.setEnabled (true);
    pump (100);
    session.togglePlay();
    pump (150);
    check (link.isEnabled() && ! link.isWaiting() && session.isPlaying() && session.positionBeats() > 0.02, "alone, Link doesn't hold up playback");
    session.stopAndRewind();

    LinkPeer peer (97.0);
    peer.enable (true);
    if (! until (6000, [&] { return peer.peers() > 0 && link.numPeers() > 0; }))
    {
        check.note ("Link test skipped: this machine can't reach itself over the network");
        ClockedAudioDevice::clockScale() = 1.0;
        return;
    }
    pump (300);
    check (link.isFollowing() && link.numPeers() == 1, "another app on the network is found");
    check (std::abs (peer.tempo() - session.bpm()) < 0.01, "both have one tempo (" + juce::String (peer.tempo(), 2) + ", " + juce::String (session.bpm(), 2) + ")");

    // 빠르기: 어느 쪽에서 바꾸든
    session.setBpm (120.0);
    until (1000, [&] { return std::abs (peer.tempo() - 120.0) < 0.01; });
    peer.setTempo (128.0);
    until (1000, [&] { return std::abs (session.bpm() - 128.0) < 0.01; });
    check (std::abs (session.bpm() - 128.0) < 0.01, "the other app's tempo change is followed (" + juce::String (session.bpm(), 2) + ")");
    check (followedTo > 0.0 && std::abs (followedFrom - followedTo) > 0.01, "and the first one is reported (" + juce::String (followedFrom, 1) + " to " + juce::String (followedTo, 1) + ")");
    session.undo();
    until (1000, [&] { return std::abs (peer.tempo() - session.bpm()) < 0.01; });
    check (std::abs (session.bpm() - 128.0) > 0.01 && std::abs (peer.tempo() - session.bpm()) < 0.01, "undo puts the song's tempo back, for both (" + juce::String (peer.tempo(), 2) + ")");
    session.setBpm (126.0);
    until (1000, [&] { return std::abs (peer.tempo() - 126.0) < 0.01; });
    check (std::abs (peer.tempo() - 126.0) < 0.01, "a tempo change here reaches the other app");

    // 소리: 장치에 나간 메트로놈의 때를 상대의 박과 견준다
    struct Click { double ms; float peak; };
    std::vector<Click> clicks;
    std::mutex guard;
    double quietSince = 0.0;
    ClockedAudioDevice::listen ([&] (const juce::AudioBuffer<float>& b, double heardMs, double rate)
    {
        const auto* d = b.getReadPointer (0);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto ms = heardMs + i * 1000.0 / rate;
            const auto level = std::abs (d[i]);
            if (level < 0.004f)
                continue;
            const std::scoped_lock sl (guard);
            if (ms - quietSince > 120.0)
                clicks.push_back ({ ms, 0.0f });
            quietSince = ms;
            clicks.back().peak = juce::jmax (clicks.back().peak, level);
        }
    });
    const auto listen = [&]
    {
        const std::scoped_lock sl (guard);
        return clicks;
    };
    const auto forget = [&]
    {
        const std::scoped_lock sl (guard);
        clicks.clear();
        quietSince = 0.0;
    };
    // 상대의 박에서 얼마나 떨어졌나 (ms). 마디의 몇 번째 박인지도
    const auto offBeat = [&] (const Click& c, int& beat)
    {
        const auto phase = peer.phaseAt (c.ms, 4.0);
        beat = juce::roundToInt (phase) % 4;
        return (phase - std::round (phase)) * 60000.0 / session.bpm();
    };

    pump (230); // 아무 때나 누른다
    forget();
    const auto pressed = juce::Time::getMillisecondCounterHiRes();
    session.togglePlay();
    pump (40);
    check (link.isWaiting() && session.isPlaying(), "play waits for the next bar (" + juce::String (link.beatsUntilStart(), 2) + " beats)");
    check (until (2500, [&] { return ! link.isWaiting(); }), "and starts when it comes");
    pump (4200);
    auto heard = listen();
    if (check (heard.size() >= 6, "the metronome is heard (" + juce::String ((int) heard.size()) + " clicks)"))
    {
        int beat = 0;
        const auto first = offBeat (heard.front(), beat);
        check (beat == 0 && std::abs (first) < 3.0 && heard.front().ms > pressed,
               "the first click lands on the other app's first beat (beat " + juce::String (beat + 1) + ", " + juce::String (first, 2) + " ms off)");
        check (heard.front().peak > heard[1].peak * 1.05f, "and it is this song's first beat too (" + juce::String (heard.front().peak, 2) + ", " + juce::String (heard[1].peak, 2) + ")");
        double worst = 0.0;
        for (const auto& c : heard)
            worst = juce::jmax (worst, std::abs (offBeat (c, beat)));
        check (worst < 4.0, "every click stays with the other app (at most " + juce::String (worst, 2) + " ms off)");
    }
    check (peer.isPlaying(), "the other app is told to play");

    // 재생 중에 자리를 옮겨도 마디가 맞는다
    session.seek (session.barStartBeat (6));
    pump (700);
    {
        const auto here = session.positionBeats();
        const auto theirs = peer.phaseAt (juce::Time::getMillisecondCounterHiRes(), 4.0);
        const auto difference = here - theirs - 4.0 * std::round ((here - theirs) / 4.0);
        check (here > 21.0 && here < 29.0 && std::abs (difference) < 0.12, "moving the playhead keeps the bars together (beat " + juce::String (here, 2) + " here, "
                   + juce::String (theirs, 2) + " there)");
    }
    forget();
    pump (2600);
    {
        double worst = 0.0;
        int beat = 0;
        heard = listen();
        for (const auto& c : heard)
            worst = juce::jmax (worst, std::abs (offBeat (c, beat)));
        check (heard.size() >= 4 && worst < 3.0, "and it settles again (at most " + juce::String (worst, 2) + " ms off, " + juce::String ((int) heard.size()) + " clicks)");
    }

    // 상대가 재생 중에 빠르기를 바꾼다
    peer.setTempo (140.0);
    pump (1500);
    forget();
    pump (2400);
    {
        double worst = 0.0;
        int beat = 0;
        heard = listen();
        for (const auto& c : heard)
            worst = juce::jmax (worst, std::abs (offBeat (c, beat)));
        check (heard.size() >= 4 && worst < 4.0 && std::abs (session.bpm() - 140.0) < 0.01, "a tempo change while playing is followed on the beat (at most " + juce::String (worst, 2) + " ms off)");
    }

    // 재생 · 정지도 함께
    peer.setPlaying (false);
    check (until (1000, [&] { return ! session.isPlaying(); }), "the other app stops this one");
    session.stopAndRewind();
    pump (200);
    peer.setPlaying (true);
    check (until (1000, [&] { return session.isPlaying(); }) && until (2500, [&] { return ! link.isWaiting(); }), "and starts it, on a bar");
    pump (300);
    session.togglePlay();
    check (until (1000, [&] { return ! peer.isPlaying(); }), "stopping here stops the other app");
    pump (100);
    link.setStartStopSync (false);
    session.togglePlay();
    until (2500, [&] { return ! link.isWaiting(); });
    pump (200);
    check (session.isPlaying() && ! peer.isPlaying(), "with that switched off, each app plays when it likes");

    // 기다리는 동안 멈추면 시작하지 않는다
    session.stopAndRewind();
    pump (100);
    session.togglePlay();
    pump (30);
    const auto waited = link.isWaiting();
    session.togglePlay();
    forget();
    pump (2500);
    check (waited && ! session.isPlaying() && session.positionBeats() < 0.05 && listen().empty(), "stopping during the wait cancels the start");

    // 끄면 전처럼 바로
    link.setEnabled (false);
    pump (50);
    session.togglePlay();
    pump (200);
    check (session.isPlaying() && ! link.isWaiting() && session.positionBeats() > 0.1, "switched off, play is immediate again");
    session.stopAndRewind();
    check (until (6000, [&] { return peer.peers() == 0; }), "and the other app sees this one leave");

    ClockedAudioDevice::listen (nullptr);
    ClockedAudioDevice::clockScale() = 1.0;
   #else
    juce::ignoreUnused (check);
   #endif
}

} // namespace pd::test
