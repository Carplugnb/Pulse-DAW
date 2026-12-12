#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "OrchestraLibrary.h"
#include "../ArticulationSource.h"

namespace sfz { class Sfizz; }

namespace pd::orchestra
{

/** Pulse Orchestra: SFZ 오케스트라 라이브러리(VSCO 2 CE, VPO 등)를 sfizz로 연주하는 내장 악기.

    악기 하나 = 주법별 SFZ 파일 여러 개. 주법마다 sfizz 인스턴스를 하나씩 두고, 노트가 들어오면
    그 노트의 주법(같은 자리의 폴리 애프터터치, 없으면 '현재 주법' 파라미터)에 맞는 인스턴스로 보낸다.
    CC·피치 벤드·서스테인은 모든 인스턴스에 보낸다. 프로그램 = 설치된 악기 목록. */
class OrchestraProcessor : public juce::AudioProcessor,
                           public ArticulationSource,
                           public juce::ChangeBroadcaster,
                           private juce::AsyncUpdater
{
public:
    OrchestraProcessor();
    ~OrchestraProcessor() override;

    //==============================================================================
    /** 악기를 바꾼다 (key = Instrument::key). 파일 읽기는 뒤 스레드에서 하고, 끝나면 소리가 바뀐다. */
    void loadInstrument (const juce::String& key);
    /** 시험·렌더링용: 지금 읽는 중인 악기가 준비될 때까지 기다린다. */
    bool waitUntilLoaded (int timeoutMs);
    /** 시험용: 라이브러리 목록 대신 이 악기를 바로 쓴다. */
    void loadInstrumentDirect (const Instrument&);

    juce::String instrumentKey() const;
    Instrument instrument() const;
    bool isLoading() const { return loading_.load(); }
    juce::String lastError() const;

    //==============================================================================
    // ArticulationSource
    juce::StringArray articulationNames() const override;
    juce::StringArray articulationShortNames() const override;
    int currentArticulation() const override;
    void setCurrentArticulation (int index) override;

    //==============================================================================
    const juce::String getName() const override { return "Pulse Orchestra"; }
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    double getTailLengthSeconds() const override { return 2.0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static constexpr int maxArticulations = 32;

private:
    struct Engine;
    void handleAsyncUpdate() override { sendChangeMessage(); }
    void startLoad (Instrument);
    void configure (Engine&) const;

    juce::AudioParameterInt* articulationParam_ = nullptr;
    juce::AudioParameterFloat* gainParam_ = nullptr;

    // 소리 내는 쪽: 오디오 스레드는 engineLock_을 잡은 동안만 engine_을 쓴다 (바꾸는 쪽은 블록 하나만큼 기다린다).
    juce::SpinLock engineLock_;
    std::unique_ptr<Engine> engine_;

    // 화면 쪽 정보 (메시지·읽기 스레드)
    mutable juce::CriticalSection infoLock_;
    Instrument instrument_;
    juce::String key_, error_;

    juce::ThreadPool loader_ { juce::ThreadPoolOptions{}.withThreadName ("Orchestra loader").withNumberOfThreads (1) };
    std::atomic<bool> loading_ { false };
    std::atomic<int> loadSerial_ { 0 };
    juce::WaitableEvent loaded_ { true };

    double sampleRate_ = 48000.0;
    int blockSize_ = 512;
    bool freeWheeling_ = false;
    juce::AudioBuffer<float> scratch_;
    std::array<int8_t, 128> noteArt_ {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrchestraProcessor)
};

} // namespace pd::orchestra
