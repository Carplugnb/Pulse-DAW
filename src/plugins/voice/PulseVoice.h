#pragma once

#include "../OwnProcessor.h"
#include "Bank.h"
#include <thread>

namespace pd::voice
{

/** Pulse Voice: 가사로 부르는 악기. 피아노 롤의 음마다 적은 가사를 부른다.

    MIDI 로는 가사도, 다음 음도 알 수 없어서 (첫소리는 박보다 먼저 시작해야 한다) 악보를 통째로 미리 받는다 (setScore, 넣어 주는 쪽은
    engine/VoiceScore). 받은 악보는 뒤 스레드에서 계획(Plan)이 되고, 소리 스레드는 곡의 자리에 맞춰 그 계획을 읽는다. 그래서 늦어짐이 없고,
    어디서 틀어도 바로 부른다. 건반으로 치면 그때그때 정해 둔 가사를 돌아가며 부른다.
    목소리: 앱에 든 로봇 목소리, 또는 사용자가 받아 온 목소리 라이브러리(Bank). */
class PulseVoiceProcessor final : public own::Processor, public juce::ChangeBroadcaster
{
public:
    enum { size, breath, tension, energy, glide, turn, scoop, sway, vibrato, vibratoRate, vibratoFrom, doubling, volume };

    static std::vector<own::Knob> table();
    static std::vector<own::Preset> presets();

    PulseVoiceProcessor();
    ~PulseVoiceProcessor() override;

    void prepareToPlay (double rate, int blockSize) override;
    void reset() override;
    double getTailLengthSeconds() const override { return 0.3; }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    // 메시지 스레드
    /** 이 트랙의 악보 (시간은 곡의 처음부터 초). 같으면 아무것도 안 한다. */
    void setScore (std::vector<Note>);
    const std::vector<Note>& score() const { return score_; }
    /** 부를 목소리: 비어 있으면 로봇, 아니면 목소리 폴더 */
    void setVoice (const juce::File& folder);
    const juce::File& voiceFolder() const { return folder_; }
    juce::String voiceName() const;
    std::shared_ptr<Bank> bank() const { const juce::ScopedLock sl (workLock_); return bank_; }
    /** 건반으로 칠 때 부를 가사 */
    void setLiveLyric (const juce::String&);
    juce::String liveLyric() const { return live_; }

    /** 뒤에서 준비하는 중인가, 마지막에 못 찾은 음절의 수, 까닭 */
    bool isPreparing() const { return busy_.load(); }
    int missing() const { return missing_.load(); }
    juce::String problem() const { const juce::ScopedLock sl (workLock_); return problem_; }
    /** 지금 악보가 다 준비될 때까지 기다린다 (내보내기 · 시험) */
    bool waitUntilReady (int timeoutMs);

    std::shared_ptr<const Plan> plan() const { const juce::SpinLock::ScopedLockType sl (planLock_); return shownPlan_; }
    Style style() const;
    Character character() const;
    /** 지금 부르는 음 (화면). 없으면 0 */
    float nowSinging() const { return now_.load(); }

    /** 목소리 라이브러리가 모이는 폴더를 정하는 쪽 (앱이 정해 준다). 상태에는 이 폴더에서부터의 이름만 적는다: 다른 기기에서도 찾게 */
    static inline std::function<juce::File()> voicesFolder;

private:
    void saveMore (juce::XmlElement&) override;
    void loadMore (const juce::XmlElement&) override;
    void work();
    void ask();

    /** 건반으로 부르는 소리 하나 */
    struct Live
    {
        std::shared_ptr<const Sound> sound;
        double place = 0;       // 소리 안의 자리 (초)
        float pitch = 60, from = 60, since = 10, level = 0, gain = 1;
        int note = -1;
        bool held = false;
    };
    bool liveMoment (float seconds, Moment&, float& hz);
    void noteOn (int note, float velocity);
    void noteOff (int note);

    struct Ready
    {
        std::shared_ptr<const Plan> plan;
        std::vector<std::shared_ptr<const Sound>> live;
    };

    // 메시지 스레드가 정하고, 일하는 스레드가 가져간다
    std::vector<Note> score_;
    juce::File folder_;
    juce::String live_;
    juce::CriticalSection workLock_;
    juce::String problem_;
    std::shared_ptr<Bank> bank_;
    juce::uint32 asked_ = 0, made_ = 0;
    juce::WaitableEvent wake_, done_ { true };
    std::atomic<bool> quit_ { false }, busy_ { false };
    std::atomic<int> missing_ { 0 };
    std::thread worker_;

    // 소리 스레드
    mutable juce::SpinLock planLock_;
    std::shared_ptr<const Ready> ready_, playing_;
    std::shared_ptr<const Plan> shownPlan_;
    bool fresh_ = false;
    Synth synth_, second_;
    Reader reader_, secondReader_;
    Live now1_;
    int liveAt_ = 0;
    double rate_ = 0, expected_ = -1.0;
    std::vector<float> a_, b_;
    std::atomic<float> now_ { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseVoiceProcessor)
};

} // namespace pd::voice
