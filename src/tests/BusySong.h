#pragma once
#include "TestUtils.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"

namespace pd::test
{
/** 소리가 저마다 다른 길로 나가는 곡: 함께 쓰는 울림 · 메아리로 보내는 트랙, 묶음과 그 구성원,
    들리지 않으면서 다른 트랙을 누르기만 하는 트랙, 무작위로 시작하는 신스, 번갈아 쓰는 드럼 녹음, 물결치는 이펙트 */
struct BusySong
{
    static constexpr double bpm = 120.0, beats = 8.0;
    te::AudioTrack *keys = nullptr, *wave = nullptr, *voice = nullptr, *drums = nullptr, *group = nullptr, *bass = nullptr, *pad = nullptr, *ghost = nullptr; // 트랙 순서대로

    explicit BusySong (Session& session)
    {
        session.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session.tracks())
            session.deleteTrack (*t);
        session.setBpm (bpm);
        session.setLoopRange (0.0, beats);

        int at = 0;
        const auto add = [&] (const juce::String& instrument, const char* effect)
        {
            auto* t = session.addBuiltInTrack (instrument);
            session.addEffectPlugin (*t, describe (*findBuiltIn (effect)));
            session.setVolumeDb (*t, -9.0f, false);
            session.setPan (*t, at % 2 == 0 ? -0.4f : 0.4f, false);
            if (auto* clip = session.createClip (*t, 0.0, beats))
                for (int i = 0; i < (int) beats; ++i)
                    clip->getSequence().addNote (instrument == "drums" ? 36 + i % 4 : 60 + at * 4 + i % 3, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.8), 90, 0, nullptr);
            ++at;
            return t;
        };
        keys = add ("sounds", "pulse-reverb");
        wave = add ("pulse-wave", "pulse-delay");
        voice = add ("pulse-voice", "pulse-motion");
        drums = add ("drums", "pulse-drive");
        bass = add ("pulse-wave", "pulse-comp");
        pad = add ("sounds", "pulse-eq");
        ghost = add ("drums", "pulse-comp"); // 들리지 않고 베이스를 누르기만 한다

        auto* squash = session.effectsOf (*bass).getLast();
        const auto programs = session.programNames (*squash);
        for (int i = 0; i < programs.size(); ++i)
            if (programs[i].contains (juce::String::fromUTF8 ("킥에 맞춰")))
                session.setProgram (*squash, i);
        session.setSidechainSource (*squash, ghost);
        ghost->setMute (true);
        group = session.createStack ({ bass, pad }, "Group");
        session.addEffectPlugin (*group, describe (*findBuiltIn ("pulse-eq")));
        session.setBusSend (*keys, Session::Bus::reverb, 0.6f, false);
        session.setBusSend (*pad, Session::Bus::reverb, 0.4f, false);
        session.setBusSend (*drums, Session::Bus::delay, 0.5f, false);
        session.setBusSend (*group, Session::Bus::delay, 0.3f, false);
        session.edit().getMasterVolumePlugin()->setVolumeDb (0.0f); // 트랙마다 뽑은 것은 마스터를 거치지 않는다
        pumpMessages (300);
    }
};

/** 두 소리가 가장 많이 다른 데 (dB). 길이가 다르거나 소리가 없으면 0 */
inline float apartDb (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumSamples() != b.getNumSamples() || a.getNumChannels() != 2 || b.getNumChannels() != 2 || a.getMagnitude (0, a.getNumSamples()) < 0.02f)
        return 0.0f;
    auto most = 0.0f;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            most = juce::jmax (most, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return juce::Decibels::gainToDecibels (most, -200.0f);
}
} // namespace pd::test
