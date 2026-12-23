#pragma once

#include "../engine/Sounds.h"
#include "AppSettings.h"

namespace pd
{

/** 고른 악기를 짧게 들려준다. 녹음한 소리는 다 열릴 때까지 기다렸다가, 그 악기에 어울리는 악보로 (베이스는 리듬, 패드는 긴 화음 …).
    재생 · 녹음 중이거나 설정에서 끄면 조용히. */
class SoundPreview : private juce::Timer
{
public:
    explicit SoundPreview (Session& s) : session_ (s) {}
    ~SoundPreview() override { stop(); }

    /** 고른 트랙의 악기로 */
    void play()
    {
        stop();
        if (! settings::browserPreview() || session_.isPlaying() || session_.isRecording())
            return;
        auto* track = session_.selectedTrack();
        if (track == nullptr)
            return;
        ++played_;
        if (session_.drumKit (*track).isNotEmpty())
            session_.prepareDrumPads (*track, 36);
        trackId_ = track->itemID;
        asked_ = juce::Time::getMillisecondCounter();
        startTimer (10);
    }

    void stop()
    {
        stopTimer();
        started_ = false;
        for (const auto note : held_)
            session_.previewNoteOff (note);
        held_.clear();
        events_.clear();
    }

    /** 시험용: 지금까지 들려준 횟수 */
    int played() const { return played_; }
    bool isPlaying() const { return isTimerRunning(); }

private:
    struct Event { int at, note, velocity; }; // velocity 0: 놓기

    void timerCallback() override
    {
        auto* track = session_.selectedTrack();
        if (track == nullptr || track->itemID != trackId_ || session_.isPlaying() || session_.isRecording())
        {
            stop();
            return;
        }
        const auto now = juce::Time::getMillisecondCounter();
        if (! started_)
        {
            // 악기가 막 바뀌었으면 소리를 낼 준비가 될 때까지 (녹음한 소리는 파일을 열고 앞부분을 풀 때까지)
            auto* s = soundsOf (session_.instrumentOf (*track));
            const auto drums = session_.drumKit (*track).isNotEmpty();
            const auto ready = s == nullptr || (! s->isLoading() && s->progress() >= 1.0f);
            const auto waited = (int) (now - asked_);
            if (waited < (drums ? 300 : 160) || (! ready && waited < 6000))
                return;
            for (const auto& n : drums ? drumPhrase() : previewPhrase (s != nullptr ? s->patch() : nullptr))
            {
                events_.push_back ({ n.atMs, n.pitch, n.velocity });
                events_.push_back ({ n.atMs + n.lengthMs, n.pitch, 0 });
            }
            std::stable_sort (events_.begin(), events_.end(), [] (const Event& a, const Event& b) { return a.at < b.at || (a.at == b.at && a.velocity < b.velocity); });
            started_ = true;
            startedAt_ = now;
        }
        while (! events_.empty() && events_.front().at <= (int) (now - startedAt_))
        {
            const auto e = events_.front();
            events_.erase (events_.begin());
            if (e.velocity > 0)
            {
                session_.previewNoteOn (e.note, e.velocity);
                held_.push_back (e.note);
            }
            else if (const auto it = std::find (held_.begin(), held_.end(), e.note); it != held_.end())
            {
                held_.erase (it);
                session_.previewNoteOff (e.note);
            }
        }
        if (events_.empty())
            stop();
    }

    Session& session_;
    te::EditItemID trackId_;
    std::vector<Event> events_;
    std::vector<int> held_;
    juce::uint32 asked_ = 0, startedAt_ = 0;
    bool started_ = false;
    int played_ = 0;
};

} // namespace pd
