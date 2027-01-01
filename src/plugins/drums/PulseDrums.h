#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "KitPlayer.h"
#include "SynthKit.h"
#include "../BlockLock.h"
#include "../sounds/Dsp.h"

namespace pd::drums
{

/** Pulse Drums: 드럼 킷. 진짜로 녹음한 킷과 전자 킷(resources/sounds/drums), 그리고 옛 합성 킷.
    C1(36)부터 16음이 드럼 패드 16개와 맞고 (GM 드럼 자리), 52 위로는 심벌과 타악기가 이어진다. */
class PulseDrumsProcessor final : public juce::AudioProcessor,
                                  private juce::AsyncUpdater
{
public:
    /** 프로그램 하나 = 킷 하나 + 어울리는 손잡이 값 */
    struct Preset
    {
        const char* id;     // 킷 폴더 이름. "synth0" … "synth4" = 합성 킷
        const char* name;
        float level, tune, decay, drive, tone, room;
    };
    static const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "studio",  "스튜디오",      0.95f, 0.0f, 1.0f, 0.30f, 0.6f, 0.50f },
            { "vintage", "빈티지",        0.95f, 0.0f, 1.0f, 0.40f, 0.6f, 0.52f },
            { "jazz",    "재즈",          1.00f, 0.0f, 1.0f, 0.06f, 0.6f, 0.50f },
            { "tr808",   "808",           0.80f, 0.0f, 1.0f, 0.10f, 0.6f, 0.30f },
            { "trap",    "트랩",          0.80f, 0.0f, 1.0f, 0.15f, 0.6f, 0.30f },
            { "house",   "하우스",        0.85f, 0.0f, 1.0f, 0.15f, 0.6f, 0.38f },
            { "lofi",    "로파이",        0.95f, 0.0f, 1.0f, 0.35f, 0.6f, 0.44f },
            { "synth0",  "합성 808",      0.90f, 0.0f, 1.0f, 0.15f, 0.6f, 0.0f },
            { "synth1",  "합성 타이트",   0.90f, 2.0f, 0.6f, 0.25f, 0.75f, 0.0f },
            { "synth2",  "합성 붐",       0.90f, -3.0f, 1.8f, 0.30f, 0.45f, 0.0f },
            { "synth3",  "합성 로파이",   0.90f, -1.0f, 0.8f, 0.70f, 0.25f, 0.0f },
            { "synth4",  "합성 브라이트", 0.90f, 4.0f, 0.9f, 0.10f, 1.0f, 0.0f },
        };
        return p;
    }
    /** 진짜 드럼을 녹음한 킷인지 (나머지는 전자 드럼) */
    static bool isRecorded (const juce::String& id) { return id == "studio" || id == "vintage" || id == "jazz"; }
    static int presetIndex (const juce::String& id)
    {
        for (size_t i = 0; i < presets().size(); ++i)
            if (id == presets()[i].id)
                return (int) i;
        return -1;
    }

    PulseDrumsProcessor()
        : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
        const auto percent = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; });
        const auto semitones = juce::AudioParameterFloatAttributes().withStringFromValueFunction ([u8] (float v, int) { return (v > 0.0f ? "+" : "") + juce::String (v, 1) + u8 (" 반음"); });
        // 차례와 id 는 바꾸지 않는다 (저장된 오토메이션이 가리킨다). 새 것은 끝에
        addParameter (level_ = new juce::AudioParameterFloat ({ "level", 1 }, u8 ("크기"), { 0.0f, 1.5f }, 0.95f, percent));
        addParameter (tune_ = new juce::AudioParameterFloat ({ "tune", 1 }, u8 ("음높이"), { -12.0f, 12.0f }, 0.0f, semitones));
        addParameter (decay_ = new juce::AudioParameterFloat ({ "decay", 1 }, u8 ("길이"), { 0.4f, 2.5f }, 1.0f, percent));
        addParameter (drive_ = new juce::AudioParameterFloat ({ "drive", 1 }, u8 ("뭉치기"), { 0.0f, 1.0f }, 0.3f, percent));
        addParameter (tone_ = new juce::AudioParameterFloat ({ "tone", 1 }, u8 ("밝기"), { 0.0f, 1.0f }, 0.6f, percent));
        addParameter (room_ = new juce::AudioParameterFloat ({ "room", 2 }, u8 ("방 울림"), { 0.0f, 1.0f }, 0.5f, percent));
    }
    ~PulseDrumsProcessor() override { cancelPendingUpdate(); }

    const juce::String getName() const override { return "Pulse Drums"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }

    int getNumPrograms() override { return (int) presets().size(); }
    int getCurrentProgram() override { return program_; }
    const juce::String getProgramName (int i) override
    {
        return juce::isPositiveAndBelow (i, getNumPrograms()) ? juce::String::fromUTF8 (presets()[(size_t) i].name) : juce::String();
    }
    void changeProgramName (int, const juce::String&) override {}
    void setCurrentProgram (int i) override
    {
        if (! juce::isPositiveAndBelow (i, getNumPrograms()))
            return;
        const auto& p = presets()[(size_t) i];
        *level_ = p.level;
        *tune_ = p.tune;
        *decay_ = p.decay;
        *drive_ = p.drive;
        *tone_ = p.tone;
        *room_ = p.room;
        chooseKit (i);
    }
    juce::String kitId() const { return presets()[(size_t) program_].id; }

    /** 이 음들을 곧 연주한다: 고른 킷에 없는 타악기가 있으면 미리 읽어 둔다 (재생을 누를 때 부른다). */
    void expectNote (int note)
    {
        if (kit_ != nullptr && percussion_ == nullptr && juce::isPositiveAndBelow (note, 128) && note > 51 && kit_->padOf[(size_t) note] < 0)
            loadPercussion();
    }
    /** 다 읽을 때까지 기다린다 (시험 · 파일로 뽑기) */
    bool waitUntilLoaded (int timeoutMs) const
    {
        return (kit_ == nullptr || kit_->waitUntilComplete (timeoutMs)) && (percussion_ == nullptr || percussion_->waitUntilComplete (timeoutMs));
    }
    bool playsRecordedKit() const { return kit_ != nullptr; }

    /** 처음부터 다시: 번갈아 쓰는 녹음과 잡음도 처음 것부터 (같은 곡은 언제 뽑아도 같은 소리) */
    void reset() override
    {
        const juce::SpinLock::ScopedLockType sl (lock_);
        synth_.prepare (getSampleRate());
        player_.prepare (getSampleRate());
        toneLow_ = {};
    }

    void prepareToPlay (double sampleRate, int blockSize) override
    {
        {
            const juce::SpinLock::ScopedLockType sl (lock_);
            synth_.prepare (sampleRate);
            player_.prepare (sampleRate);
            toneLow_ = {};
            toneCoefficient_ = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 3200.0 / juce::jmax (8000.0, sampleRate)));
        }
        scratch_.setSize (2, juce::jmax (blockSize, 64));
        prepared_ = true;
        chooseKit (program_); // 소리는 실제로 쓰일 때 읽는다 (목록에 보이려고 만들어진 것은 읽지 않는다)
    }
    void releaseResources() override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("PulseDrums");
        xml.setAttribute ("kit", kitId());
        xml.setAttribute ("program", juce::jmax (0, program_ - firstSynth())); // 옛 버전이 읽는 자리 (합성 킷 번호)
        xml.setAttribute ("percussion", percussionWanted_.load() ? 1 : 0);
        for (auto* p : parameters())
            xml.setAttribute (p->getParameterID(), (double) p->get());
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr || ! xml->hasTagName ("PulseDrums"))
            return;
        // 킷 이름이 없으면 녹음 킷이 생기기 전의 프로젝트: 그때의 합성 킷 그대로
        auto index = xml->hasAttribute ("kit") ? presetIndex (xml->getStringAttribute ("kit"))
                                               : firstSynth() + juce::jlimit (0, 4, xml->getIntAttribute ("program", 0));
        if (index < 0)
            index = 0;
        *room_ = presets()[(size_t) index].room;
        for (auto* p : parameters())
            if (xml->hasAttribute (p->getParameterID()))
                *p = (float) xml->getDoubleAttribute (p->getParameterID(), (double) p->get());
        percussionWanted_ = xml->getBoolAttribute ("percussion", false);
        chooseKit (index);
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        const auto total = buffer.getNumSamples();
        if (isNonRealtime()) // 파일로 뽑을 때는 소리를 다 읽고 나서
        {
            for (const auto m : midi)
                if (m.getMessage().isNoteOn())
                    expectNote (m.getMessage().getNoteNumber());
            waitUntilLoaded (30000);
        }

        const BlockLock lock (lock_, isNonRealtime());
        if (! lock.held())
        {
            midi.clear();
            return;
        }

        KitPlayer::Settings s;
        s.tune = std::pow (2.0f, tune_->get() / 12.0f);
        s.decay = decay_->get();
        s.room = 2.8f * std::pow (room_->get(), 2.5f); // 가운데는 녹음한 그대로의 절반, 끝까지 올리면 방이 드럼만큼 크다
        const auto tone = tone_->get();

        auto event = midi.cbegin();
        const auto limit = scratch_.getNumSamples();
        for (int done = 0; done < total;)
        {
            for (; event != midi.cend() && (*event).samplePosition <= done; ++event)
                handle ((*event).getMessage());
            auto n = juce::jmin (total - done, limit);
            if (event != midi.cend())
                n = juce::jmin (n, juce::jmax (1, (*event).samplePosition - done));

            scratch_.clear (0, n);
            auto* l = scratch_.getWritePointer (0);
            auto* r = scratch_.getWritePointer (1);
            player_.render (l, r, n, s);
            if (! synth_.silent())
                synth_.render (l, r, n, s.tune, s.decay, tone);
            finish (l, r, n, tone);
            for (int c = 0; c < juce::jmin (2, buffer.getNumChannels()); ++c)
                buffer.copyFrom (c, done, scratch_, c, 0, n);
            done += n;
        }
        midi.clear();
    }

private:
    static int firstSynth()
    {
        static const int i = presetIndex ("synth0");
        return i;
    }
    std::array<juce::AudioParameterFloat*, 6> parameters() const { return { level_, tune_, decay_, drive_, tone_, room_ }; }

    void chooseKit (int index)
    {
        program_ = index;
        if (! prepared_)
            return;
        const juce::String id (presets()[(size_t) index].id);
        if (kit_ != nullptr && kit_->id == id)
        {
            if (percussionWanted_)
                loadPercussion();
            return;
        }
        auto kit = id.startsWith ("synth") ? nullptr : DrumKit::get (id);
        {
            const juce::SpinLock::ScopedLockType sl (lock_);
            player_.setKit (0, kit.get());
            synth_.stopAll();
            std::swap (kit_, kit);
        }
        // 옛 킷(kit)은 여기서 놓는다: 아무도 안 쓰면 메모리가 비워진다
        if (kit_ != nullptr && percussionWanted_)
            loadPercussion();
    }

    void loadPercussion()
    {
        percussionWanted_ = true;
        if (percussion_ != nullptr)
            return;
        auto kit = DrumKit::get ("perc");
        const juce::SpinLock::ScopedLockType sl (lock_);
        player_.setKit (1, kit.get());
        percussion_ = std::move (kit);
    }
    void handleAsyncUpdate() override { loadPercussion(); }

    void handle (const juce::MidiMessage& m)
    {
        if (m.isNoteOn())
        {
            auto note = m.getNoteNumber();
            if (kit_ == nullptr)
            {
                synth_.trigger (note, m.getFloatVelocity());
                return;
            }
            if (note == 35 && kit_->padOf[35] < 0)
                note = 36; // GM 의 두 번째 킥
            if (! player_.noteOn (note, m.getFloatVelocity()) && percussion_ == nullptr && note > 51 && ! percussionWanted_.exchange (true))
                triggerAsyncUpdate(); // 타악기를 처음 만났다: 뒤에서 읽어 다음부터 난다
        }
        else if (m.isAllNotesOff() || m.isAllSoundOff())
        {
            player_.release();
            synth_.stopAll();
        }
    }

    /** 다 섞은 뒤: 밝기 → 뭉치기(부드럽게 눌러 킥과 스네어가 겹쳐도 깨지지 않게) → 크기 */
    void finish (float* l, float* r, int n, float tone)
    {
        const auto tilt = kit_ == nullptr ? 0.0f : tone > 0.6f ? (tone - 0.6f) / 0.4f * 8.0f : (tone - 0.6f) / 0.6f * 14.0f;
        const auto high = juce::Decibels::decibelsToGain (tilt);
        const auto drive = 1.0f + drive_->get() * 5.0f;
        const auto level = level_->get() / std::tanh (drive);
        // 두 채널의 두 표본씩 한꺼번에: 필터는 차례대로, 포화는 넷을 함께
        namespace dsp = sounds::dsp;
        auto lowL = toneLow_[0], lowR = toneLow_[1];
        const auto tone1 = [&] (float& low, float x) { low += toneCoefficient_ * (x - low); return (low + (x - low) * high) * drive; };
        for (int i = 0; i < n; i += 2)
        {
            const auto last = i + 1 < n ? i + 1 : i; // 홀수로 끝나면 마지막 것만
            const auto a = tone1 (lowL, l[i]), b = tone1 (lowR, r[i]);
            const auto c = last > i ? tone1 (lowL, l[last]) : 0.0f, d = last > i ? tone1 (lowR, r[last]) : 0.0f;
            const auto y = dsp::tanh (dsp::F4 { a, b, c, d }) * level;
            l[i] = y[0];
            r[i] = y[1];
            if (last > i)
            {
                l[last] = y[2];
                r[last] = y[3];
            }
        }
        toneLow_ = { lowL, lowR };
    }

    juce::SpinLock lock_; // 킷을 바꾸는 순간만 잡는다 (오디오 쪽은 기다리지 않고 한 토막 쉰다)
    KitPlayer player_;
    SynthKit synth_;
    std::shared_ptr<const DrumKit> kit_, percussion_;
    std::atomic<bool> percussionWanted_ { false };
    bool prepared_ = false;
    int program_ = 0;
    juce::AudioBuffer<float> scratch_ { 2, 512 };
    std::array<float, 2> toneLow_ {};
    float toneCoefficient_ = 0.3f;
    juce::AudioParameterFloat *level_ = nullptr, *tune_ = nullptr, *decay_ = nullptr, *drive_ = nullptr, *tone_ = nullptr, *room_ = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseDrumsProcessor)
};

} // namespace pd::drums
