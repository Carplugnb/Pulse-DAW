#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../ArticulationSource.h"
#include "Rack.h"

namespace pd::sounds
{

/** 순정 소리 (Pulse Sounds): 녹음한 악기 · 합성기 · 톤휠 오르간을 한 플러그인으로. 소리 목록은 PatchBank.

    손잡이 여덟 개(macro1 … macro8)의 뜻은 소리마다 다르다. 그래서 프로젝트에는 손잡이 이름과 함께 적어 두고,
    나중에 소리의 손잡이 차례가 바뀌어도 이름으로 되찾는다. */
class PulseSoundsProcessor : public juce::AudioProcessor,
                             public ArticulationSource,
                             public juce::ChangeBroadcaster,
                             private juce::AsyncUpdater
{
public:
    PulseSoundsProcessor();
    ~PulseSoundsProcessor() override;

    /** 소리를 바꾼다. 손잡이는 그 소리의 처음 자리로 간다. 녹음은 뒤에서 열리고, 그때까지 앞 소리가 남는다. */
    void loadPatch (const juce::String& id);
    const Patch* patch() const { return shown_.load(); }
    juce::String patchId() const;
    /** 지금 정말 나는 소리 (고른 것이 아직 열리는 중이면 앞의 것) */
    const Patch* playing() const { const juce::SpinLock::ScopedLockType sl (lock_); return rack_.patch(); }
    bool isLoading() const { return loading_.load(); }
    /** 지금 쓰는 녹음 묶음 (합성하는 소리면 nullptr) */
    std::shared_ptr<SoundPack> pack() const { const juce::ScopedLock sl (info_); return pack_; }
    /** 녹음의 앞부분이 얼마나 풀렸는지 (0 … 1) */
    float progress() const;
    bool waitUntilLoaded (int timeoutMs);
    juce::String lastError() const;
    /** 소리를 제때 풀지 못해 빈 표본이 나간 횟수 */
    int dropouts() const { return dropouts_.load(); }

    juce::AudioParameterFloat& macro (int i) const { return *macros_[(size_t) i]; }
    /** 지금 소리에서 이 손잡이의 이름 (없는 손잡이면 빈 문자열) */
    juce::String macroName (int i) const;

    //==============================================================================
    juce::StringArray articulationNames() const override;
    juce::StringArray articulationShortNames() const override;
    int currentArticulation() const override { return articulation_->get(); }
    void setCurrentArticulation (int index) override;

    //==============================================================================
    const juce::String getName() const override { return "Pulse Sounds"; }
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void reset() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    double getTailLengthSeconds() const override { return 6.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    int getNumPrograms() override { return juce::jmax (1, (int) PatchBank::get().patches().size()); }
    int getCurrentProgram() override { return juce::jmax (0, PatchBank::get().indexOf (patchId())); }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static constexpr const char* firstPatch = "grand";

private:
    struct MacroParameter;
    struct Opening;                // 묶음을 여는 뒤 일 (앱 전체에 스레드 하나)
    struct Opener { juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Sound opener").withNumberOfThreads (1) }; };
    void handleAsyncUpdate() override { sendChangeMessage(); }
    void choose (const Patch*);    // 이름 · 손잡이만 그 소리로
    void open (const Patch*);
    void finishOpening (const Patch*, int serial);
    void handle (const juce::MidiMessage&, int articulation);

    std::array<juce::AudioParameterFloat*, Patch::maxMacros> macros_ {};
    juce::AudioParameterInt* articulation_ = nullptr;
    juce::AudioParameterFloat* gain_ = nullptr;

    juce::SpinLock lock_;          // rack_ 의 소리를 바꾸는 동안만
    Rack rack_;
    std::atomic<const Patch*> shown_ { nullptr };

    mutable juce::CriticalSection info_;
    juce::String id_, error_;
    std::shared_ptr<SoundPack> pack_;

    juce::MemoryBlock unknown_;    // 이 판이 모르는 소리의 저장값 (그대로 다시 저장한다)
    bool opened_once_ = false;     // 처음 소리는 쓰기 시작할 때 연다 (프로젝트를 열 때 피아노를 괜히 읽지 않게)

    juce::SharedResourcePointer<Opener> opener_;
    std::atomic<int> serial_ { 0 };
    std::atomic<bool> loading_ { false };
    std::atomic<int> dropouts_ { 0 };
    juce::WaitableEvent opened_ { true };

    juce::AudioBuffer<float> scratch_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseSoundsProcessor)
};

} // namespace pd::sounds
