#include "Session.h"

namespace pd
{

// Flex (Logic 의 Flex Time): 엔진의 워프 마커를 쓴다. 마커는 (파일의 소리 시각, 들리는 시각) 짝이고,
// 재생할 때 엔진이 마커 사이를 타임 스트레치로 늘이고 줄인다 (음높이 그대로).
// "들리는 시각" 은 리전 안의 내용 시각(초): 리전 처음 = 오프셋, 속도 비율을 곱한 값이다.

bool Session::clipFlexOn (const te::AudioClipBase& c) const { return c.getWarpTime(); }

void Session::setClipFlex (te::AudioClipBase& c, bool on)
{
    if (on == c.getWarpTime())
        return;
    batch (on ? "TimeBend on" : "TimeBend off", [&]
    {
        if (on)
        {
            // 엔진은 템포를 따라가는(박으로 재생하는) 리전에서만 워프 마커를 듣는다: 지금 빠르기 그대로 템포 따라가기로
            setClipFollowsTempo (c, true);
            if (c.getTimeStretchMode() == te::TimeStretcher::disabled)
                c.setTimeStretchMode (te::TimeStretcher::checkModeIsAvailable (te::TimeStretcher::defaultMode));
            c.setUsesProxy (false); // 워프는 실시간 재생 경로에서만 듣는다
            (void) c.getWarpTimeManager(); // 처음·끝 마커가 생긴다
        }
        c.setWarpTime (on);
    });
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
}

std::vector<Session::FlexMarker> Session::flexMarkers (te::AudioClipBase& c) const
{
    std::vector<FlexMarker> out;
    // Flex 가 꺼져 있으면 읽기만: getWarpTimeManager() 는 처음 부를 때 마커를 프로젝트에 써 넣어서
    // (리전을 편집기에 보이기만 해도) 이름 없는 되돌리기 단계가 생긴다
    if (! c.getWarpTime())
        return out;
    for (auto* m : c.getWarpTimeManager().getMarkers())
        out.push_back ({ m->sourceTime.inSeconds(), m->warpTime.inSeconds() });
    std::sort (out.begin(), out.end(), [] (const FlexMarker& a, const FlexMarker& b) { return a.warpSeconds < b.warpSeconds; });
    return out;
}

double Session::flexSourceAt (te::AudioClipBase& c, double warp) const
{
    if (! c.getWarpTime())
        return warp;
    const auto m = flexMarkers (c);
    if (m.size() < 2)
        return warp;
    if (warp <= m.front().warpSeconds)
        return m.front().sourceSeconds + (warp - m.front().warpSeconds);
    if (warp >= m.back().warpSeconds)
        return m.back().sourceSeconds + (warp - m.back().warpSeconds);
    for (size_t i = 1; i < m.size(); ++i)
        if (warp <= m[i].warpSeconds)
        {
            const auto span = m[i].warpSeconds - m[i - 1].warpSeconds;
            const auto t = span > 1.0e-9 ? (warp - m[i - 1].warpSeconds) / span : 0.0;
            return m[i - 1].sourceSeconds + t * (m[i].sourceSeconds - m[i - 1].sourceSeconds);
        }
    return warp;
}

double Session::flexWarpAt (te::AudioClipBase& c, double source) const
{
    if (! c.getWarpTime())
        return source;
    auto m = flexMarkers (c);
    if (m.size() < 2)
        return source;
    std::sort (m.begin(), m.end(), [] (const FlexMarker& a, const FlexMarker& b) { return a.sourceSeconds < b.sourceSeconds; });
    if (source <= m.front().sourceSeconds)
        return m.front().warpSeconds + (source - m.front().sourceSeconds);
    if (source >= m.back().sourceSeconds)
        return m.back().warpSeconds + (source - m.back().sourceSeconds);
    for (size_t i = 1; i < m.size(); ++i)
        if (source <= m[i].sourceSeconds)
        {
            const auto span = m[i].sourceSeconds - m[i - 1].sourceSeconds;
            const auto t = span > 1.0e-9 ? (source - m[i - 1].sourceSeconds) / span : 0.0;
            return m[i - 1].warpSeconds + t * (m[i].warpSeconds - m[i - 1].warpSeconds);
        }
    return source;
}

int Session::addFlexMarker (te::AudioClipBase& c, double warp)
{
    if (! c.getWarpTime())
        setClipFlex (c, true);
    const auto m = flexMarkers (c);
    if (m.size() >= 2 && (warp <= m.front().warpSeconds + 0.01 || warp >= m.back().warpSeconds - 0.01))
        return -1;
    for (size_t i = 0; i < m.size(); ++i)
        if (std::abs (m[i].warpSeconds - warp) < 0.01)
            return (int) i; // 이미 거기 있다
    newTransaction ("Add TimeBend marker");
    const auto source = flexSourceAt (c, warp);
    c.getWarpTimeManager().insertMarker (te::WarpMarker (te::TimePosition::fromSeconds (source), te::TimePosition::fromSeconds (warp)));
    const auto after = flexMarkers (c);
    for (size_t i = 0; i < after.size(); ++i)
        if (std::abs (after[i].warpSeconds - warp) < 1.0e-6)
            return (int) i;
    return -1;
}

/** 엔진 목록의 번호 (정렬한 번호와 다를 수 있다). */
static int engineIndexOf (te::WarpTimeManager& wtm, double warpSeconds)
{
    const auto& markers = wtm.getMarkers();
    for (int i = 0; i < markers.size(); ++i)
        if (std::abs (markers[i]->warpTime.inSeconds() - warpSeconds) < 1.0e-6)
            return i;
    return -1;
}

double Session::moveFlexMarker (te::AudioClipBase& c, int index, double warp, bool startTransaction)
{
    const auto m = flexMarkers (c);
    if (index <= 0 || index >= (int) m.size() - 1)
        return index >= 0 && index < (int) m.size() ? m[(size_t) index].warpSeconds : warp;
    // 이웃 마커와 20ms 넘게 떨어져 있게 (뒤집히거나 0 길이가 되지 않게)
    warp = juce::jlimit (m[(size_t) index - 1].warpSeconds + 0.02, m[(size_t) index + 1].warpSeconds - 0.02, warp);
    auto& wtm = c.getWarpTimeManager();
    const auto engineIndex = engineIndexOf (wtm, m[(size_t) index].warpSeconds);
    if (engineIndex < 0)
        return warp;
    if (startTransaction)
        newTransaction ("Move TimeBend marker");
    return wtm.moveMarker (engineIndex, te::TimePosition::fromSeconds (warp)).inSeconds();
}

void Session::removeFlexMarker (te::AudioClipBase& c, int index)
{
    const auto m = flexMarkers (c);
    if (index <= 0 || index >= (int) m.size() - 1)
        return;
    auto& wtm = c.getWarpTimeManager();
    const auto engineIndex = engineIndexOf (wtm, m[(size_t) index].warpSeconds);
    if (engineIndex < 0)
        return;
    newTransaction ("Remove TimeBend marker");
    wtm.removeMarker (engineIndex);
}

void Session::resetFlex (te::AudioClipBase& c)
{
    const auto m = flexMarkers (c);
    if (m.size() <= 2)
        return;
    batch ("Reset flex", [&]
    {
        for (int i = (int) m.size() - 2; i >= 1; --i)
            removeFlexMarker (c, i);
    });
}

std::vector<double> Session::transientSeconds (te::AudioClipBase& c)
{
    const auto file = c.getAudioFile().getFile();
    const auto key = file.getFullPathName() + ":" + juce::String (file.getLastModificationTime().toMilliseconds());
    if (const auto it = transientCache_.find (key); it != transientCache_.end())
        return it->second;

    std::vector<double> out;
    std::unique_ptr<juce::AudioFormatReader> reader (engine_.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
    if (reader != nullptr && reader->sampleRate > 0.0 && reader->lengthInSamples > 0)
    {
        // 10ms 칸마다 크기(RMS). 앞 50ms 평균보다 갑자기 커지고(×2) 충분히 크면(-36 dB) 트랜지언트. 서로 60ms 넘게 떨어진 것만
        const auto rate = reader->sampleRate;
        const auto hop = juce::jmax (1, (int) (rate * 0.01));
        const auto total = (int) juce::jmin ((juce::int64) (rate * 60.0 * 10.0), reader->lengthInSamples); // 10분까지
        juce::AudioBuffer<float> buffer ((int) reader->numChannels, hop);
        std::vector<float> rms;
        for (int at = 0; at + hop <= total; at += hop)
        {
            reader->read (&buffer, 0, hop, at, true, true);
            double sum = 0.0;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                for (int i = 0; i < hop; ++i)
                    sum += (double) buffer.getSample (ch, i) * buffer.getSample (ch, i);
            rms.push_back ((float) std::sqrt (sum / (double) (hop * juce::jmax (1, buffer.getNumChannels()))));
        }
        const auto floor = juce::Decibels::decibelsToGain (-36.0f);
        double last = -1.0;
        for (size_t i = 1; i < rms.size(); ++i)
        {
            float before = 0.0f;
            int n = 0;
            for (size_t k = (i >= 5 ? i - 5 : 0); k < i; ++k, ++n)
                before += rms[k];
            before = n > 0 ? before / (float) n : 0.0f;
            if (rms[i] > floor && rms[i] > before * 2.0f + 0.002f && rms[i] > rms[i - 1] * 1.3f)
            {
                const auto t = (double) i * hop / rate;
                if (last < 0.0 || t - last > 0.06)
                {
                    out.push_back (t);
                    last = t;
                }
            }
        }
    }
    transientCache_[key] = out;
    return out;
}

/** 템포를 따라가는 리전: 파일의 1박 = 60 / 파일 BPM 초. */
static double fileSecondsPerBeat (const te::AudioClipBase& c)
{
    const auto bpm = c.getLoopInfo().getBpm (c.getAudioFile().getInfo());
    return bpm > 0.0 ? 60.0 / bpm : 0.5;
}

double Session::clipSecondsAtBeat (const te::AudioClipBase& c, double beat) const
{
    if (c.getAutoTempo())
        return (c.getOffsetInBeats().inBeats() + beat - c.getStartBeat().inBeats()) * fileSecondsPerBeat (c);
    const auto start = c.getPosition().getStart().inSeconds();
    return c.getPosition().getOffset().inSeconds() + (beatsToSeconds (beat) - start) * c.getSpeedRatio();
}

double Session::beatAtClipSeconds (const te::AudioClipBase& c, double seconds) const
{
    if (c.getAutoTempo())
        return c.getStartBeat().inBeats() + seconds / fileSecondsPerBeat (c) - c.getOffsetInBeats().inBeats();
    const auto start = c.getPosition().getStart().inSeconds();
    return secondsToBeats (start + (seconds - c.getPosition().getOffset().inSeconds()) / juce::jmax (0.01, c.getSpeedRatio()));
}

} // namespace pd
