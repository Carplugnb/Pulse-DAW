#include "DeviceScenario.h"
#include "OrchestraTest.h"
#include "../engine/AudioBoost.h"
#include "../engine/TrackSets.h"
#include "../engine/VoiceScore.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/wave/PulseWave.h"

namespace pd
{

/** 5: 직접 만든 것들이 진짜 기기에서 되는지와 그 무게: 노래하는 트랙(가사 → 준비 → 소리) · Pulse Wave · Pulse Reverb · Pulse Tune · 내보내기.
    무게는 summary.txt 의 BENCH 줄에 남는다. */
namespace
{
/** 이 트랙의 네 마디: 음 열여섯 */
void writeTune (Session& session, te::AudioTrack& track, int shift)
{
    static const int tune[] = { 64, 67, 69, 67, 64, 62, 60, 62, 62, 64, 67, 64, 62, 60, 62, 60 };
    if (auto* clip = session.createClip (track, 0.0, 16.0))
        for (int i = 0; i < 16; ++i)
            clip->getSequence().addNote (tune[i] + shift, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (1.0), 80 + i * 7 % 40, 0, nullptr);
}
}

void DeviceScenario::buildStudio()
{
    // 재생하면서 4초 동안 부하와 끊김을 잰다
    const auto measure = [this] (const juce::String& what, bool mustBeClean)
    {
        then (100, [this]
        {
            session_.seek (0.0);
            if (! session_.isPlaying())
                session_.togglePlay();
            session_.takePeakDb (nullptr);
            worstGapMs_ = lastPoll_ = 0.0;
        });
        then (1200, [this]
        {
            if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
                xruns0_ = dev->getXRunCount();
            audioboost::takeLoad();
            peak_ = -100.0f;
        });
        for (int i = 0; i < 40; ++i)
            then (100, [this] { watchHealth ("studio"); peak_ = juce::jmax (peak_, session_.takePeakDb (nullptr)); });
        then (10, [this, what, mustBeClean]
        {
            auto* dev = session_.deviceManager().getCurrentAudioDevice();
            const auto xruns = dev != nullptr ? dev->getXRunCount() - xruns0_ : 0;
            const auto load = audioboost::takeLoad();
            log ("BENCH " + what + ": load " + juce::String (juce::roundToInt (load.average * 100.0)) + "% (worst block " + juce::String (juce::roundToInt (load.worst * 100.0)) + "%), " + juce::String (xruns) + " dropouts in 4 s, peak "
                 + juce::String (peak_, 1) + " dB, buffer " + juce::String (session_.audioStream().buffer) + ", worst screen stall " + juce::String (juce::roundToInt (worstGapMs_)) + " ms");
            check (peak_ > -40.0f && peak_ < 0.5f, what + " is heard (peak " + juce::String (peak_, 1) + " dB)");
            if (mustBeClean)
                check (xruns <= 2, what + " plays without dropouts (" + juce::String (xruns) + ")");
            if (session_.isPlaying())
                session_.togglePlay();
        });
    };

    // ---- 노래하는 트랙 ----
    then (300, [this]
    {
        session_.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session_.tracks())
            session_.deleteTrack (*t);
        session_.setBpm (120.0);
        session_.setLoopRange (0.0, 16.0);
        session_.setLoopEnabled (true);
        auto* t = session_.addBuiltInTrack ("pulse-voice", juce::String::fromUTF8 ("노래"));
        if (t == nullptr)
            return check (false, "a singing track");
        writeTune (session_, *t, 0);
        auto* clip = dynamic_cast<te::MidiClip*> (t->getClips().getFirst());
        const auto& all = clip->getSequence().getNotes();
        voicescore::spread ({ all.begin(), all.end() }, juce::String::fromUTF8 ("오늘 밤은 노래해 우리 둘이 여기 さくら"), nullptr);
        session_.select (t, clip);
        main_.showPanel (MainComponent::Panel::editor);
        t0_ = juce::Time::getMillisecondCounterHiRes();
        session_.voiceFeeder().flush();
        auto* singer = voicescore::voiceOf (session_, *t);
        check (singer != nullptr && singer->waitUntilReady (10000) && singer->missing() == 0, "the words are ready to sing");
        log ("BENCH sixteen notes ready to sing in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0_)) + " ms");
    });
    then (800, [this] { snap ("s1-lyrics"); });
    measure ("one singer", true);
    then (100, [this]
    {
        for (int i = 0; i < 3; ++i)
            if (auto* t = session_.addBuiltInTrack ("pulse-voice", "Chorus " + juce::String (i + 1)))
            {
                writeTune (session_, *t, i == 0 ? 4 : i == 1 ? 7 : -12);
                if (auto* singer = voicescore::voiceOf (session_, *t))
                    singer->set ("double", 1.0f);
                session_.setVolumeDb (*t, -9.0f, false);
            }
        session_.voiceFeeder().flush();
    });
    then (600, [this]
    {
        if (auto* t = session_.tracks().getFirst())
            if (auto* inst = session_.instrumentOf (*t))
            {
                session_.select (t, nullptr); // 고른 트랙의 화면만 열려 있는다
                main_.showPanel (MainComponent::Panel::plugins);
                main_.pluginsArea().openEditor (t->itemID, inst->itemID, true);
            }
    });
    measure ("four singers, three of them doubled", true);
    then (100, [this]
    {
        snap ("s2-voice-screen");
        main_.backPressed();
        t0_ = juce::Time::getMillisecondCounterHiRes();
        const auto file = out_.getChildFile ("song.wav");
        const auto ok = session_.exportWav (file, true);
        log ("BENCH eight seconds of four singers exported in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0_)) + " ms");
        check (ok && file.getSize() > 100000, "the song is exported");
        file.deleteFile();
    });

    // ---- Pulse Wave: 무거운 프리셋 여덟 트랙 ----
    then (300, [this]
    {
        session_.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session_.tracks())
            session_.deleteTrack (*t);
        session_.setBpm (120.0);
        session_.setLoopRange (0.0, 16.0);
        session_.setLoopEnabled (true);
        main_.showPanel (MainComponent::Panel::none);
    });
    static const char* const heavy[] = { "슈퍼소우 리드", "넓은 소우 패드", "퓨처 플럭", "퓨처 베이스 저음" };
    for (const auto count : { 4, 8 })
    {
        then (100, [this, count]
        {
            while (session_.tracks().size() < count)
            {
                const auto i = session_.tracks().size();
                auto* t = session_.addBuiltInTrack ("pulse-wave", "Wave " + juce::String (i + 1));
                if (t == nullptr)
                    return check (false, "a Pulse Wave track");
                session_.setProgram (*session_.instrumentOf (*t), wave::presetNamed (heavy[i % 4]));
                session_.setVolumeDb (*t, -14.0f, false);
                if (auto* clip = session_.createClip (*t, 0.0, 16.0))
                    for (int bar = 0; bar < 4; ++bar)
                        for (const auto k : { 0, 4, 7, 11 })
                            clip->getSequence().addNote ((i % 4 == 3 ? 36 : 60) + k, te::BeatPosition::fromBeats (bar * 4.0), te::BeatDuration::fromBeats (3.8), 96, 0, nullptr);
            }
        });
        measure (juce::String (count) + " Pulse Wave tracks, four notes each", count == 4);
    }
    then (100, [this]
    {
        // 화면: 노브와 그림이 많은 화면을 연 채로
        if (auto* t = session_.tracks().getFirst())
            if (auto* inst = session_.instrumentOf (*t))
            {
                session_.select (t, nullptr);
                t0_ = juce::Time::getMillisecondCounterHiRes();
                main_.showPanel (MainComponent::Panel::plugins);
                main_.pluginsArea().openEditor (t->itemID, inst->itemID, true);
                log ("BENCH Pulse Wave's screen opened in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0_)) + " ms");
            }
    });
    then (900, [this] { snap ("s3-wave-screen"); });

    // ---- 이펙트: 트랙마다 Pulse Reverb, 노래에 Pulse Tune ----
    then (100, [this]
    {
        main_.backPressed();
        while (session_.tracks().size() > 4)
            session_.deleteTrack (*session_.tracks().getLast());
        for (auto* t : session_.tracks())
            session_.addEffectPlugin (*t, describe (*findBuiltIn ("pulse-reverb")));
    });
    measure ("four Pulse Wave tracks with a Pulse Reverb each", false);
    then (200, [this] { snap ("s4-end"); });

    // ---- 믹스: 트랙마다 세트 하나 (EQ · 컴프 · …), 그리고 소리를 그리는 EQ 화면을 연 채로 ----
    then (100, [this]
    {
        static const char* const names[] = { "보컬 · 팝", "드럼 전체 · 단단하게", "베이스 · 단단하게", "일렉기타 · 솔로" };
        auto i = 0;
        for (auto* t : session_.tracks())
            for (const auto& s : sets::all())
                if (juce::String::fromUTF8 (s.name) == juce::String::fromUTF8 (names[i % 4]))
                {
                    check (sets::apply (session_, *t, s), "a set goes on (" + juce::String::fromUTF8 (s.name) + ")");
                    ++i;
                    break;
                }
        if (auto* t = session_.tracks().getFirst())
        {
            session_.select (t, nullptr);
            main_.showPanel (MainComponent::Panel::plugins);
            for (auto* p : session_.effectsOf (*t))
                if (builtInIdOf (*p) == "pulse-eq")
                {
                    main_.pluginsArea().openEditor (t->itemID, p->itemID, true);
                    break;
                }
        }
    });
    measure ("four tracks with a set of effects each, the EQ screen drawing", true);
    then (100, [this]
    {
        snap ("s4b-eq-screen");
        main_.backPressed();
        main_.showPanel (MainComponent::Panel::mixer);
    });
    then (600, [this] { snap ("s4c-mixer"); });

    // ---- 오케스트라: 처음 치는 큰 화음. 10초짜리 FLAC 스물넷을 한꺼번에 읽기 시작해도 끊기는 음이 없는지 ----
    then (100, [this]
    {
        chord_ = std::async (std::launch::async, []
        {
            const auto at = juce::Time::getMillisecondCounterHiRes();
            const FirstChord chord (24, 10.0);
            const auto made = juce::Time::getMillisecondCounterHiRes() - at;
            juce::String levels;
            const auto stopped = chord.play (levels);
            return std::pair { stopped, juce::String (juce::roundToInt (made)) + " ms to write it; " + levels };
        });
    });
    waitUntil ("the orchestra's first chord is played", 90000, [this] { return chord_.wait_for (std::chrono::seconds (0)) == std::future_status::ready; });
    then (10, [this]
    {
        if (! chord_.valid() || chord_.wait_for (std::chrono::seconds (0)) != std::future_status::ready)
            return; // 위에서 이미 실패로 적었다
        const auto [stopped, detail] = chord_.get();
        log ("BENCH orchestra's first chord, 24 notes of 10 s FLAC: " + juce::String (stopped) + " stopped (" + detail + ")");
        check (stopped == 0, "every note of a first chord keeps sounding (" + juce::String (stopped) + " stopped)");
    });
}

} // namespace pd
