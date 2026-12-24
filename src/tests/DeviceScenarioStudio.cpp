#include "DeviceScenario.h"
#include "../engine/AudioBoost.h"
#include "../engine/PhoneMedia.h"
#include "../engine/TrackSets.h"
#include "../engine/VideoTrack.h"
#include "../engine/VoiceScore.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/wave/PulseWave.h"

namespace pd
{

/** 5: 직접 만든 것들이 진짜 기기에서 되는지와 그 무게: 노래하는 트랙(가사 → 준비 → 소리) · Pulse Wave · Pulse Reverb · Pulse Tune · 내보내기 · 영상(풀기 · 입히기).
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
            log ("BENCH " + what + ": load " + juce::String (load.average * 100.0, 0) + "% (worst block " + juce::String (load.worst * 100.0, 0) + "%), " + juce::String (xruns) + " dropouts in 4 s, peak "
                 + juce::String (peak_, 1) + " dB, buffer " + juce::String (session_.audioStream().buffer) + ", worst screen stall " + juce::String (worstGapMs_, 0) + " ms");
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
        log ("BENCH sixteen notes ready to sing in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms");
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
        log ("BENCH eight seconds of four singers exported in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms");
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
                log ("BENCH Pulse Wave's screen opened in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms");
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

    // ---- 영상: 기기의 코덱으로 시험 영상을 만들어 붙이고, 앞뒤로 찾아가고, 보며 재생하고, 곡을 입혀 내보낸 것을 다시 읽는다 ----
    if (! phonevideo::available())
        return;
    /** 시험 영상(makeTestVideo)의 이 시각의 밝기인지: 밝기 40 + 20 * 초 (좁은 범위의 YUV) */
    static const auto near = [] (const juce::Image& image, double seconds)
    {
        const auto want = 1.164 * (40 + 20 * (int) seconds - 16);
        return image.isValid() && std::abs (image.getPixelAt (image.getWidth() / 2, image.getHeight() / 2).getGreen() - want) < 9.0;
    };
    then (300, [this]
    {
        main_.closeHome();
        session_.newProject (Session::ProjectTemplate::empty);
        session_.setBpm (120.0);
        if (auto* t = session_.addSoundTrack ("grand"))
            writeTune (session_, *t, 0);
        session_.setLoopRange (0.0, 12.0);
        session_.setLoopEnabled (true);
        session_.audioFolder().createDirectory();
        const auto film = session_.audioFolder().getChildFile ("film.mp4");
        juce::String error;
        t0_ = juce::Time::getMillisecondCounterHiRes();
        const auto made = phonevideo::makeTestVideo (film, 6.0, 1280, 720, error);
        log ("BENCH six seconds of 720p test video encoded in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms");
        check (made && film.getSize() > 1000, "the device makes a test video (" + error + ")");
        if (made)
            session_.video().set (film, "film.mp4");
    });
    then (1500, [this]
    {
        if (! session_.video().has())
            return;
        check (main_.videoWindow() != nullptr && main_.videoWindow()->isVisible(), "a song with a video opens its window");
        juce::StringArray wrong;
        auto worst = 0.0;
        for (const auto t : { 0.5, 1.5, 2.5, 5.5, 3.5, 0.5 })
        {
            const auto from = juce::Time::getMillisecondCounterHiRes();
            const auto image = session_.video().waitFor (t, 3000);
            worst = juce::jmax (worst, juce::Time::getMillisecondCounterHiRes() - from);
            if (! near (image, t))
                wrong.add (juce::String (t, 1) + " s: " + (image.isValid() ? juce::String (image.getPixelAt (image.getWidth() / 2, image.getHeight() / 2).getGreen()) : juce::String ("none")));
        }
        const auto info = session_.video().info();
        check (wrong.isEmpty(), "each moment shows its own picture, forwards and back " + wrong.joinIntoString (", ") + " " + session_.video().problem());
        log ("BENCH video " + juce::String (info.width) + "x" + juce::String (info.height) + " " + info.codec + ", " + juce::String (info.seconds, 2) + " s, slowest jump " + juce::String (worst, 0) + " ms");
        snap ("s5-video");
    });
    measure ("a song with its video window open", true);
    then (100, [this]
    {
        if (! session_.video().has())
            return;
        Session::ExportOptions o;
        o.format = Session::ExportOptions::Format::mp4;
        const auto file = out_.getChildFile ("film-song.mp4");
        t0_ = juce::Time::getMillisecondCounterHiRes();
        const auto ok = session_.exportAudio (file, o);
        log ("BENCH the song put on six seconds of video in " + juce::String (juce::Time::getMillisecondCounterHiRes() - t0_, 0) + " ms");
        check (ok && file.getSize() > 10000, "the song is put on the video (" + session_.lastExportError() + ")");
        juce::String error;
        if (const auto back = phonevideo::Reader::open (file, 320, error))
            check (std::abs (back->info().seconds - 6.0) < 0.3 && near (back->frameAt (2.5), 2.5), "the picture in it is untouched (" + juce::String (back->info().seconds, 2) + " s)");
        else
            check (false, "the exported video opens (" + error + ")");
        const auto wav = out_.getChildFile ("film-song.wav");
        const auto decoded = phonemedia::decodeToWav (file, wav, error);
        check (decoded, "and has a sound track " + error);
        if (decoded)
        {
            juce::WavAudioFormat format;
            if (const std::unique_ptr<juce::AudioFormatReader> r { format.createReaderFor (new juce::FileInputStream (wav), true) })
            {
                juce::AudioBuffer<float> b ((int) r->numChannels, (int) juce::jmin ((juce::int64) 48000 * 10, r->lengthInSamples));
                r->read (&b, 0, b.getNumSamples(), 0, true, true);
                const auto seconds = (double) r->lengthInSamples / r->sampleRate;
                check (std::abs (seconds - 6.0) < 0.3 && b.getMagnitude (0, b.getNumSamples()) > 0.02f, "with the song in it, as long as the picture (" + juce::String (seconds, 2) + " s, peak " + juce::String (b.getMagnitude (0, b.getNumSamples()), 2) + ")");
            }
        }
        wav.deleteFile();
        file.deleteFile();
    });
}

} // namespace pd
