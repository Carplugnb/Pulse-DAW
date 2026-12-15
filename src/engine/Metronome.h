#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include <atomic>
#include <vector>
#include "BarMap.h"

namespace pd
{

namespace te = tracktion;

/** 메트로놈의 공유 상태: 화면 쪽(메시지 스레드)이 정한 마디 지도와 녹음 여부를 오디오 스레드의 메트로놈이 읽는다.
    엔진에 딸린 메트로놈은 쓰지 않는다: 그것은 4분음표 박만 세고 박자표를 하나만 알아서,
    6/8 · 7/8 같은 박자와 곡 중간의 박자 변화를 제대로 세지 못한다. */
class MetronomeBus
{
public:
    static constexpr int maxSegments = 64;

    struct Snapshot
    {
        int count = 1;
        BarMap::Segment segments[maxSegments];

        /** 그 박이 든 구간의 번호 (곡 처음보다 앞은 0). */
        int indexAt (double beat) const
        {
            for (int i = count; --i > 0;)
                if (beat >= segments[i].beat - 1.0e-9)
                    return i;
            return 0;
        }
    };

    static MetronomeBus& shared()
    {
        static MetronomeBus bus;
        return bus;
    }

    /** 마디 지도가 바뀌었을 때 (메시지 스레드). 구간이 너무 많으면 앞의 것만 쓴다. */
    void setMap (const BarMap& map)
    {
        const juce::SpinLock::ScopedLockType sl (lock_);
        pending_.count = juce::jlimit (1, maxSegments, (int) map.segments.size());
        for (int i = 0; i < pending_.count; ++i)
            pending_.segments[i] = map.segments[(size_t) i];
        ++version_;
    }

    /** 새 지도가 있으면 가져온다 (오디오 스레드. 마침 바꾸는 중이면 다음 블록에 가져온다). */
    void fetch (Snapshot& into, int& seenVersion)
    {
        const auto v = version_.load();
        if (v == seenVersion)
            return;
        const juce::SpinLock::ScopedTryLockType sl (lock_);
        if (! sl.isLocked())
            return;
        into = pending_;
        seenVersion = version_.load();
    }

    /** 메트로놈이 켜져 있는지 (프로젝트 설정). */
    std::atomic<bool> enabled { false };
    /** 카운트인·펀치 프리롤 동안: 메트로놈이 꺼져 있어도, "녹음할 때만"이어도 울린다. */
    std::atomic<bool> forced { false };
    /** 지금 녹음 중인지 ("녹음할 때만 울리기"가 본다). */
    std::atomic<bool> recording { false };
    /** 시험용: 지금까지 울린 클릭 수 (센박, 여린박). */
    std::atomic<int> accents { 0 }, beats { 0 };

private:
    MetronomeBus() = default;

    juce::SpinLock lock_;
    Snapshot pending_;
    std::atomic<int> version_ { 1 };
};

//==============================================================================
/** 메트로놈: 숨은 트랙에 얹는 내부 플러그인. 재생 위치의 박자표에 맞춰 박자 단위마다 (6/8 이면 8분음표마다) 울리고,
    마디 첫 박은 높은 소리로 센다. 곡 처음보다 앞의 카운트인 구간에서도 첫 박자표대로 센다.
    켜고 끄기는 MetronomeBus 가 알려 주고, 음량·첫 박 강조·녹음할 때만 울리기는 프로젝트의 메트로놈 설정값을 읽는다.
    오프라인 렌더(내보내기·얼리기)에서는 아무 소리도 내지 않는다. */
class MetronomePlugin final : public te::Plugin
{
public:
    explicit MetronomePlugin (te::PluginCreationInfo info) : te::Plugin (info) {}
    ~MetronomePlugin() override { notifyListenersOfDeletion(); }

    static const char* getPluginName() { return "Metronome"; }
    static constexpr const char* xmlTypeName = "pulseMetronome";

    juce::String getName() const override { return getPluginName(); }
    juce::String getPluginType() override { return xmlTypeName; }
    juce::String getSelectableDescription() override { return getPluginName(); }
    BusLayout getBusses() const override { return BusLayout::singlePassThrough(); }

    bool producesAudioWhenNoAudioInput() override { return true; }
    bool canBeAddedToClip() override { return false; }
    bool canBeAddedToRack() override { return false; }
    bool canBeAddedToMaster() override { return false; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sampleRate_ = info.sampleRate > 0.0 ? info.sampleRate : 44100.0;
        buildSound (accent_, 1760.0);
        buildSound (beat_, 1174.66);
        current_ = nullptr;
        position_ = 0;
    }
    void deinitialise() override {}

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        if (fc.destBuffer == nullptr || fc.isRendering || fc.bufferNumSamples <= 0)
            return;

        auto& bus = MetronomeBus::shared();
        bus.fetch (map_, version_);

        auto& buffer = *fc.destBuffer;
        const auto start = fc.bufferStartSample, num = fc.bufferNumSamples;

        // 앞 블록에서 울리기 시작한 소리의 나머지
        render (buffer, start, num);

        const bool on = fc.isPlaying
                        && (bus.forced.load() || (bus.enabled.load() && (! edit.clickTrackRecordingOnly.get() || bus.recording.load())));
        if (! on)
            return;

        // 이 블록이 지나가는 박 범위 [b0, b1)
        te::tempo::Sequence::Position tempo (edit.tempoSequence.getInternalSequence());
        tempo.set (fc.editTime.getStart());
        const auto b0 = tempo.getBeats().inBeats();
        tempo.set (fc.editTime.getEnd());
        const auto b1 = tempo.getBeats().inBeats();
        if (! (b1 > b0))
            return;

        const auto emphasise = edit.clickTrackEmphasiseBars.get();
        const auto gain = edit.getClickTrackVolume();
        const auto blockSeconds = fc.editTime.getLength().inSeconds();

        // 클릭 자리: 구간(박자표)마다 시작 박 + k × 박자 단위. 다음 구간이 시작하면 거기서부터 다시 센다
        auto index = map_.indexAt (b0);
        auto* seg = &map_.segments[index];
        auto k = (juce::int64) std::ceil ((b0 - seg->beat) / seg->unit() - 1.0e-7);
        for (int guard = 0; guard < 4096; ++guard)
        {
            auto p = seg->beat + (double) k * seg->unit();
            if (index + 1 < map_.count && p >= map_.segments[index + 1].beat - 1.0e-7)
            {
                seg = &map_.segments[++index];
                k = 0;
                p = seg->beat;
            }
            if (p >= b1 - 1.0e-9)
                break;

            if (p >= b0 - 1.0e-7)
            {
                const auto time = tempo.set (te::BeatPosition::fromBeats (p));
                const auto fraction = blockSeconds > 0.0 ? (time - fc.editTime.getStart()).inSeconds() / blockSeconds : 0.0;
                const auto offset = juce::jlimit (0, num - 1, juce::roundToInt (fraction * num));
                const auto barStart = ((k % seg->numerator) + seg->numerator) % seg->numerator == 0;

                current_ = emphasise && barStart ? &accent_ : &beat_;
                level_ = gain * (emphasise ? (barStart ? 1.0f : 0.7f) : 0.85f);
                position_ = 0;
                (barStart ? bus.accents : bus.beats).fetch_add (1);
                render (buffer, start + offset, num - offset);
            }
            ++k;
        }
    }

private:
    void buildSound (std::vector<float>& sound, double hz) const
    {
        // 짧은 나무토막 소리: 기본음 + 옥타브 위 조금, 빠르게 잦아든다 (50ms)
        const auto length = (int) (sampleRate_ * 0.05);
        sound.resize ((size_t) juce::jmax (1, length));
        const auto attack = juce::jmax (1.0, sampleRate_ * 0.0004);
        for (int i = 0; i < length; ++i)
        {
            const auto t = (double) i / sampleRate_;
            const auto env = std::exp (-t / 0.009) * juce::jmin (1.0, (double) i / attack);
            const auto fade = juce::jmin (1.0, (double) (length - i) / (sampleRate_ * 0.004)); // 끝을 0 으로
            sound[(size_t) i] = (float) (0.8 * env * fade * (std::sin (juce::MathConstants<double>::twoPi * hz * t)
                                                             + 0.25 * std::sin (juce::MathConstants<double>::twoPi * hz * 2.0 * t)));
        }
    }

    void render (juce::AudioBuffer<float>& buffer, int start, int num)
    {
        if (current_ == nullptr || num <= 0)
            return;
        const auto remaining = (int) current_->size() - position_;
        const auto n = juce::jmin (num, remaining);
        if (n > 0)
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.addFrom (c, start, current_->data() + position_, n, level_);
        position_ += juce::jmax (0, n);
        if (position_ >= (int) current_->size())
            current_ = nullptr;
    }

    double sampleRate_ = 44100.0;
    std::vector<float> accent_, beat_;
    const std::vector<float>* current_ = nullptr;
    int position_ = 0;
    float level_ = 0.0f;
    MetronomeBus::Snapshot map_;
    int version_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MetronomePlugin)
};

} // namespace pd
