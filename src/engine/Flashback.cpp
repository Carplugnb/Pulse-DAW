// 방금 연주 넣기: 녹음을 걸지 않고 친 것을 늘 조금 기억해 두었다가, 원하면 리전으로 넣는다.
#include "Session.h"
#include <set>

namespace pd
{

namespace
{
constexpr double restGapMs = 4000.0;   // 이만큼 쉬면 그 앞은 다른 연주
constexpr size_t maxEvents = 20000;    // 오래된 것부터 버린다
constexpr double maxAgeMs = 10.0 * 60.0 * 1000.0;
} // namespace

void Session::flashbackNote (int pitch, int velocity, bool on, double ms)
{
    if (recording_)
        return; // 녹음 중인 것은 녹음이 맡는다
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (ms < 0.0)
        ms = now;
    FlashEvent e;
    e.ms = ms;
    e.pitch = juce::jlimit (0, 127, pitch);
    e.value = on ? juce::jlimit (1, 127, velocity) : 0;
    e.on = on && velocity > 0;
    if (edit_ != nullptr && isPlaying())
        e.beat = juce::jmax (0.0, positionBeats() - (now - ms) / 1000.0 * bpmAt (positionBeats()) / 60.0);
    flashback_.push_back (e);
    while (flashback_.size() > maxEvents || (! flashback_.empty() && ms - flashback_.front().ms > maxAgeMs))
        flashback_.pop_front();
}

void Session::flashbackController (int type, int value, double ms)
{
    if (recording_)
        return;
    // 아무 노트도 없는 사이의 CC 만으로는 연주가 아니다: 마지막 노트 뒤 쉬는 동안이면 버린다
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (ms < 0.0)
        ms = now;
    if (flashback_.empty() || ms - flashback_.back().ms > restGapMs)
        return;
    FlashEvent e;
    e.ms = ms;
    e.controller = type;
    e.value = value;
    if (edit_ != nullptr && isPlaying())
        e.beat = juce::jmax (0.0, positionBeats() - (now - ms) / 1000.0 * bpmAt (positionBeats()) / 60.0);
    flashback_.push_back (e);
}

/** 마지막 연주 덩어리의 시작 번호. 누르고 있던 음이 있는 동안은 쉬어도 끊지 않는다. */
static size_t lastPhraseStart (const std::deque<Session::FlashEvent>& events)
{
    if (events.empty())
        return 0;
    std::set<int> heldBackwards; // 뒤에서 보며: 끔은 봤는데 켬은 아직 못 본 음
    const auto playing = events.back().beat >= 0.0;
    size_t start = events.size() - 1;
    for (size_t i = events.size(); i-- > 0;)
    {
        const auto& e = events[i];
        if ((e.beat >= 0.0) != playing)
            break;
        if (i + 1 < events.size() && heldBackwards.empty() && events[i + 1].ms - e.ms > restGapMs)
            break;
        // 재생 중 사이클로 되감긴 자리: 그 앞 바퀴는 넣지 않는다 (뒤 바퀴에 노트가 있을 때)
        if (playing && i + 1 < events.size() && e.beat > events[i + 1].beat + 0.5)
        {
            bool notesAfter = false;
            for (auto j = i + 1; j < events.size() && ! notesAfter; ++j)
                notesAfter = events[j].controller < 0 && events[j].on;
            if (notesAfter)
                break;
        }
        if (e.controller < 0)
        {
            if (e.on)
                heldBackwards.erase (e.pitch);
            else
                heldBackwards.insert (e.pitch);
        }
        start = i;
    }
    return start;
}

int Session::flashbackNoteCount() const
{
    int n = 0;
    for (auto i = lastPhraseStart (flashback_); i < flashback_.size(); ++i)
        n += flashback_[i].controller < 0 && flashback_[i].on ? 1 : 0;
    return n;
}

te::MidiClip* Session::captureFlashback()
{
    auto* track = selectedTrack();
    if (edit_ == nullptr || track == nullptr || flashbackNoteCount() == 0)
        return nullptr;
    std::vector<FlashEvent> phrase (flashback_.begin() + (std::ptrdiff_t) lastPhraseStart (flashback_), flashback_.end());

    // 박 위치: 재생 중이었으면 친 자리, 멈춰 있었으면 재생 위치(박에 맞춰)부터 지금 빠르기로
    if (phrase.front().beat < 0.0)
    {
        const auto start = std::floor (positionBeats() + 1.0e-6);
        const auto bps = bpmAt (start) / 60.0;
        const auto firstMs = phrase.front().ms;
        for (auto& e : phrase)
            e.beat = start + (e.ms - firstMs) / 1000.0 * bps;
    }

    struct Note { int pitch, velocity; double start, end; };
    std::vector<Note> notes;
    std::map<int, size_t> open;
    double last = phrase.back().beat;
    for (const auto& e : phrase)
    {
        if (e.controller >= 0)
            continue;
        if (e.on)
        {
            if (auto it = open.find (e.pitch); it != open.end())
                notes[it->second].end = e.beat;
            open[e.pitch] = notes.size();
            notes.push_back ({ e.pitch, e.value, e.beat, -1.0 });
        }
        else if (auto it = open.find (e.pitch); it != open.end())
        {
            notes[it->second].end = e.beat;
            open.erase (it);
        }
    }
    for (auto& n : notes)
        if (n.end <= n.start)
            n.end = juce::jmax (n.start + 0.25, last);

    double lo = 1.0e12, hi = 0.0;
    for (const auto& n : notes)
    {
        lo = std::min (lo, n.start);
        hi = std::max (hi, n.end);
    }
    const auto bar = beatsPerBarAt (lo);
    const auto clipStart = std::floor (lo / bar + 1.0e-6) * bar;
    const auto clipEnd = juce::jmax (clipStart + bar, std::ceil (hi / bar - 1.0e-6) * bar);

    te::MidiClip* made = nullptr;
    batch ("Capture performance", [&]
    {
        made = createClip (*track, clipStart, clipEnd - clipStart);
        if (made == nullptr)
            return;
        auto& seq = made->getSequence();
        for (const auto& n : notes)
            seq.addNote (n.pitch, te::BeatPosition::fromBeats (n.start - clipStart), te::BeatDuration::fromBeats (n.end - n.start), n.velocity, 0, &undoManager());
        for (const auto& e : phrase)
            if (e.controller >= 0 && e.beat >= clipStart && e.beat <= clipEnd)
            {
                const auto bend = e.controller == te::MidiControllerEvent::pitchWheelType;
                seq.addControllerEvent (te::BeatPosition::fromBeats (e.beat - clipStart), e.controller, bend ? e.value : e.value << 7, &undoManager());
            }
        made->setName (juce::String::fromUTF8 ("방금 연주"));
    });
    if (made != nullptr)
    {
        flashback_.clear(); // 같은 연주를 두 번 넣지 않게
        select (track, made);
    }
    return made;
}

} // namespace pd
