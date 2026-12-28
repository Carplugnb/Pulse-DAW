// Session 의 뼈대: 엔진 · 오디오 장치 · 타이머 · 프로젝트 끼우기 · 고르기 · 되돌리기. 나머지는 주제별 Session*.cpp 에 있다.
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "LinkSync.h"
#include "Metronome.h"
#include "VoiceScore.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

static constexpr const char* nativeBufferKey = "nativeBuffer"; // 기기가 한 번에 주고받는 묶음 (audiostream::nativeBuffer)

//==============================================================================
/** 렌더링 같은 긴 작업을 그 자리에서 끝까지 돌린다.
    (기본 구현은 아무것도 하지 않는다. 진행 표시는 나중에 여기서 붙인다) */
struct PocketUIBehaviour : public te::UIBehaviour
{
    void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job) override
    {
        while (job.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
        {
        }
    }
};

std::unique_ptr<te::UIBehaviour> Session::makeUIBehaviour()
{
    return std::make_unique<PocketUIBehaviour>();
}

/** 오디오 그래프를 기기의 큰 코어 수만큼만 나눠 돌린다 (DeviceTuning.h 참고). */
struct PocketEngineBehaviour : public te::EngineBehaviour
{
    int getNumberOfCPUsToUseForAudio() override { return tuning::audioThreadCount(); }

    /** 소리 장치는 Session 이 연다 (출력만). 엔진이 먼저 열게 두면 처음 켤 때 마이크까지 열었다가 닫고 다시 연다. */
    bool autoInitialiseDeviceManager() override { return false; }

    /** 뮤트한 트랙도 다른 트랙을 누르는 데(사이드체인) 쓰이면 엔진이 계속 돌린다. 그때 울림으로 보내는 소리까지 나가지 않게 한다 */
    bool shouldProcessAuxSendWhenTrackIsMuted (te::AuxSendPlugin& send) override
    {
        const auto* track = send.getOwnerTrack();
        return track == nullptr || ! track->processAudioNodesWhileMuted();
    }

    /** 리전 파라미터 (원래 노트는 그대로, 재생할 때만): 세기 더하기 · 조옮김 · 딜레이(ms). Session::setClipPlayParams 참고. */
    juce::MidiMessageSequence createPlaybackMidiSequence (const te::MidiList& source, te::MidiClip& clip, te::MidiList::TimeBase tb, bool mpe) override
    {
        // 스텝 시퀀서의 확률 · 반복(래칫): 노트에 붙은 값으로 들리는 노트만 바꾼다 (원래 노트는 그대로)
        const te::MidiList* listToPlay = &source;
        std::unique_ptr<te::MidiList> varied;
        bool needsVariation = false;
        for (auto* n : source.getNotes())
            if ((int) n->state.getProperty (Session::idStepChance, 100) < 100 || (int) n->state.getProperty (Session::idStepRepeat, 1) > 1)
            {
                needsVariation = true;
                break;
            }
        if (needsVariation)
        {
            varied = std::make_unique<te::MidiList>();
            varied->copyFrom (source, nullptr);
            const int seed = clip.state.getProperty (Session::idStepSeed, 0);
            juce::Array<te::MidiNote*> notes (varied->getNotes());
            for (auto* n : notes)
            {
                const int chance = n->state.getProperty (Session::idStepChance, 100);
                const int repeat = juce::jlimit (1, 8, (int) n->state.getProperty (Session::idStepRepeat, 1));
                const auto start = n->getStartBeat().inBeats();
                if (chance < 100)
                {
                    // 자리 · 음 · 씨앗으로 정해지는 주사위 (루프 바퀴마다 다르고, 다시 들어도 같다)
                    juce::Random dice ((juce::int64) (std::llround (start * 960.0) * 131 + n->getNoteNumber() * 7919 + seed * 104729));
                    if (dice.nextInt (100) >= chance)
                    {
                        varied->removeNote (*n, nullptr);
                        continue;
                    }
                }
                if (repeat > 1)
                {
                    const auto length = n->getLengthBeats().inBeats();
                    const auto each = length / repeat;
                    const auto pitch = n->getNoteNumber(), velocity = n->getVelocity();
                    n->setStartAndLength (n->getStartBeat(), te::BeatDuration::fromBeats (each * 0.8), nullptr);
                    for (int r = 1; r < repeat; ++r)
                        varied->addNote (pitch, te::BeatPosition::fromBeats (start + each * r), te::BeatDuration::fromBeats (each * 0.8), velocity, 0, nullptr);
                }
            }
            listToPlay = varied.get();
        }
        auto seq = te::MidiList::createDefaultPlaybackMidiSequence (*listToPlay, clip, tb, mpe);
        // 리전 설정 + 트랙 설정 (조옮김 · 세기는 더하고, 건반 범위 밖의 음은 빼낸다)
        int velocity = clip.state.getProperty (Session::idVelocityOffset, 0);
        int transpose = clip.state.getProperty (Session::idPlayTranspose, 0);
        int keyLow = 0, keyHigh = 127;
        if (auto* track = clip.getTrack())
        {
            velocity += (int) track->state.getProperty (Session::idTrackVelocity, 0);
            transpose += (int) track->state.getProperty (Session::idTrackTranspose, 0);
            keyLow = track->state.getProperty (Session::idKeyLow, 0);
            keyHigh = track->state.getProperty (Session::idKeyHigh, 127);
        }
        const double delayMs = clip.state.getProperty (Session::idDelayMs, 0.0);
        if (velocity == 0 && transpose == 0 && std::abs (delayMs) < 0.01 && keyLow <= 0 && keyHigh >= 127)
            return seq;
        if (keyLow > 0 || keyHigh < 127)
        {
            for (int i = seq.getNumEvents(); --i >= 0;)
            {
                const auto& m = seq.getEventPointer (i)->message;
                if (m.isNoteOnOrOff())
                {
                    const auto played = juce::jlimit (0, 127, m.getNoteNumber() + transpose);
                    if (played < keyLow || played > keyHigh)
                        seq.deleteEvent (i, false);
                }
            }
            seq.updateMatchedPairs();
        }
        double shift = 0.0;
        if (std::abs (delayMs) >= 0.01 && tb != te::MidiList::TimeBase::beatsRaw)
        {
            shift = delayMs / 1000.0;
            if (tb == te::MidiList::TimeBase::beats)
                shift *= clip.edit.tempoSequence.getBeatsPerSecondAt (clip.getPosition().getStart(), true);
        }
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            auto& m = seq.getEventPointer (i)->message;
            if (m.isNoteOnOrOff())
            {
                if (transpose != 0)
                    m.setNoteNumber (juce::jlimit (0, 127, m.getNoteNumber() + transpose));
                if (velocity != 0 && m.isNoteOn())
                    m.setVelocity ((float) juce::jlimit (1, 127, m.getVelocity() + velocity) / 127.0f);
            }
            if (shift != 0.0)
                m.setTimeStamp (m.getTimeStamp() + shift);
        }
        return seq;
    }
};

std::unique_ptr<te::EngineBehaviour> Session::makeEngineBehaviour()
{
    return std::make_unique<PocketEngineBehaviour>();
}

/** 재생 장치는 출력만 연다.
    실기기 기록에서, 기본 장치로 열 때 입력(마이크)까지 열려다가 권한이 없어 실패하는 것을 봤다:
    Pixel 은 다시 시도해 출력만 열렸지만 Galaxy Tab 은 "Failed to create audio session" 으로 끝나 소리가 전혀 나지 않았다.
    입력은 녹음할 때 따로 여는 장치가 맡으므로(AudioRecorder), 여기서는 입력을 확실히 빼고 다시 연다. */
void Session::ensureOutputOnlyDevice()
{
    auto& dm = engine_.getDeviceManager().deviceManager;
    auto setup = dm.getAudioDeviceSetup();
    const auto wantsInput = setup.inputDeviceName.isNotEmpty() || setup.useDefaultInputChannels || setup.inputChannels.countNumberOfSetBits() > 0;
    juce::String error;

    if (dm.getCurrentAudioDevice() == nullptr || wantsInput)
    {
        setup.inputDeviceName = {};
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        setup.useDefaultOutputChannels = true;
        error = dm.setAudioDeviceSetup (setup, true);

        // 그래도 장치가 없으면: 기본 출력 장치 이름을 직접 넣어 한 번 더
        if (dm.getCurrentAudioDevice() == nullptr)
            if (auto* type = dm.getCurrentDeviceTypeObject())
            {
                type->scanForDevices();
                const auto outputs = type->getDeviceNames (false);
                if (! outputs.isEmpty())
                {
                    setup.outputDeviceName = outputs[juce::jmax (0, type->getDefaultDeviceIndex (false))];
                    error = dm.setAudioDeviceSetup (setup, true);
                }
            }
    }

    // 진단용: 지금 소리 장치가 어떤 상태인지 (설정 > 정보 > 성능 기록, 안드로이드는 logcat 에도)
    juce::String info;
    if (auto* d = dm.getCurrentAudioDevice())
        info << "audio " << d->getName() << " " << juce::roundToInt (d->getCurrentSampleRate()) << "Hz buffer " << d->getCurrentBufferSizeSamples()
             << " out " << d->getActiveOutputChannels().countNumberOfSetBits() << " in " << d->getActiveInputChannels().countNumberOfSetBits()
             << (d->isPlaying() ? " playing" : " NOT PLAYING");
    else
        info << "audio NO DEVICE";
    if (error.isNotEmpty())
        info << " error: " << error;
    perf::Log::get().audioInfo = info;
    perf::Log::get().log (info);
    perf::Log::get().liveInfo = [this]
    {
        juce::String t;
        if (auto* d = engine_.getDeviceManager().deviceManager.getCurrentAudioDevice())
            t << d->getName() << " " << juce::roundToInt (d->getCurrentSampleRate()) << "Hz buffer " << d->getCurrentBufferSizeSamples()
              << " out " << d->getActiveOutputChannels().countNumberOfSetBits() << " in " << d->getActiveInputChannels().countNumberOfSetBits()
              << (d->isPlaying() ? " playing" : " NOT PLAYING") << " xruns " << d->getXRunCount();
        else
            t << "NO DEVICE";
        t << " | tracks " << tracks().size() << " | cpu " << juce::String (juce::roundToInt (engine_.getDeviceManager().getCpuUsage() * 100.0f)) << "%"
          << " | mic " << (juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio) ? "granted" : "not granted");
        if (lastRecordError().isNotEmpty())
            t << " | record error: " << lastRecordError();
        return t;
    };
}

/** 처음 켤 때 열 소리 장치를 열기 전에 정한다: 출력만, 기기의 원래 샘플레이트, 이 기기에 맞는 버퍼.
    그냥 열면 기본값(버퍼 40ms)으로 열었다가 버퍼를 맞추려고 닫고 다시 연다. 안드로이드에서는 여닫을 때마다 0.3~0.5초가 든다. */
void Session::prepareFirstAudioSetup()
{
    auto& dm = engine_.getDeviceManager().deviceManager;
    for (auto* type : dm.getAvailableDeviceTypes())
    {
        const auto outputs = type->getDeviceNames (false);
        if (outputs.isEmpty())
            continue;
        const auto name = outputs[juce::jlimit (0, outputs.size() - 1, type->getDefaultDeviceIndex (false))];
        const std::unique_ptr<juce::AudioIODevice> device (type->createDevice (name, {})); // 만들기만 하고 열지는 않는다
        if (device == nullptr)
            continue;
        const auto rate = tuning::pickSampleRate (device->getAvailableSampleRates(), device->getCurrentSampleRate());
        const auto buffer = tuning::pickBufferSize (device->getAvailableBufferSizes(), rate, tuning::bufferTargetMs (tuning::deviceInfo().klass));
        if (rate <= 0.0 || buffer <= 0)
            continue;

        juce::XmlElement setup ("DEVICESETUP"); // juce::AudioDeviceManager 가 저장하는 모양 그대로
        setup.setAttribute ("deviceType", type->getTypeName());
        setup.setAttribute ("audioOutputDeviceName", name);
        setup.setAttribute ("audioInputDeviceName", "");
        setup.setAttribute ("audioDeviceRate", rate);
        setup.setAttribute ("audioDeviceBufferSize", buffer);
        setup.setAttribute ("audioDeviceInChans", "0");
        engine_.getPropertyStorage().setXmlProperty (te::SettingID::audio_device_setup, setup);
        return;
    }
}

void Session::applyLowLatencyDefaults()
{
    auto& dm = engine_.getDeviceManager().deviceManager;
    auto* device = dm.getCurrentAudioDevice();
    if (device == nullptr)
        return;

    auto setup = dm.getAudioDeviceSetup();
    setup.sampleRate = tuning::pickSampleRate (device->getAvailableSampleRates(), device->getCurrentSampleRate());
    static const auto klass = tuning::deviceInfo().klass; // 기기 등급마다 버퍼 목표가 다르다
    setup.bufferSize = tuning::pickBufferSize (device->getAvailableBufferSizes(), setup.sampleRate, tuning::bufferTargetMs (klass));

    if (! juce::approximatelyEqual (setup.sampleRate, device->getCurrentSampleRate())
        || setup.bufferSize != device->getCurrentBufferSizeSamples())
    {
        const auto error = dm.setAudioDeviceSetup (setup, true);
        if (error.isNotEmpty())
            juce::Logger::writeToLog ("low latency setup failed: " + error);
    }
}

//==============================================================================
audiostream::State Session::audioStream()
{
    auto* d = deviceManager().getCurrentAudioDevice();
    return d != nullptr ? audiostream::read (*d) : audiostream::State();
}

void Session::noteLivePlaying()
{
    liveUntilMs_ = juce::Time::getMillisecondCounterHiRes() + 8000.0;
}

void Session::setAutoBuffer (bool on)
{
    if (autoBuffer_ == on)
        return;
    autoBuffer_ = on;
    if (auto* d = deviceManager().getCurrentAudioDevice(); d != nullptr && ! on)
        audiostream::set (*d, d->getCurrentBufferSizeSamples(), 0); // 사람이 정한 버퍼로
}

void Session::tickAudioStream()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto seconds = streamTickMs_ > 0.0 ? juce::jmin (1.0, (now - streamTickMs_) / 1000.0) : 0.0;
    streamTickMs_ = now;

    auto* device = deviceManager().getCurrentAudioDevice();
    if (device == nullptr || ! autoBuffer_)
        return;
    const auto s = audiostream::read (*device);
    if (! s.adjustable)
        return;

    if (s.asked == 0 || ! bufferRule_.isOpen()) // 막 연 장치
    {
        // 버퍼는 CPU 빠르기로만 정한다 (메모리는 상관없다)
        static const auto klass = [] { const auto d = tuning::deviceInfo(); return tuning::classify (0, d.topFreqKHz, d.bigCores); }();
        streamName_ = device->getName();
        if (s.burst > 0 && s.burst != audiostream::nativeBuffer()) // 지난번과 다른 장치로 소리가 나간다: 켤 때 넣어 줄 값을 고친다
        {
            audiostream::setNativeBuffer (s.burst);
            engine_.getPropertyStorage().setPropertyItem (te::SettingID::audio_device_setup, nativeBufferKey, s.burst);
        }
        savedBuffer_ = audiostream::BufferRule::Memory::fromString (loadBufferMemory != nullptr ? loadBufferMemory (streamName_) : juce::String());
        bufferRule_.open (s.burst, s.capacity, device->getCurrentSampleRate(), klass, savedBuffer_);
        perf::Log::get().log ("AUDIO stream " + streamName_ + (s.exclusive ? " exclusive" : " shared") + ", burst " + juce::String (s.burst) + ", capacity "
                              + juce::String (s.capacity) + ", live buffer " + juce::String (bufferRule_.quick()) + ", playback buffer " + juce::String (bufferRule_.relaxed()));
    }

    audiostream::BufferRule::Now n;
    n.seconds = seconds;
    n.live = now < liveUntilMs_.load() || recording_ || InputMonitorBus::shared().activeId() != 0;
    n.playing = isPlaying() || link_->isFollowing(); // 다른 기기와 맞출 때는 틀고 멈출 때 지연이 달라지지 않게
    n.buffer = s.buffer;
    n.grown = s.grown;
    n.wallMs = juce::Time::currentTimeMillis();
    if (const auto wanted = bufferRule_.step (n); wanted > 0 && wanted != s.asked)
        audiostream::set (*device, wanted, bufferRule_.ceiling());

    if (! (bufferRule_.memory() == savedBuffer_))
    {
        savedBuffer_ = bufferRule_.memory();
        if (saveBufferMemory != nullptr)
            saveBufferMemory (streamName_, savedBuffer_.toString());
    }
}

//==============================================================================
void Session::enableMidiInputs()
{
    for (auto& midiIn : engine_.getDeviceManager().getMidiInDevices())
    {
        midiIn->setMonitorMode (te::InputDevice::MonitorMode::on);
        midiIn->setEnabled (! mutedMidi_.contains (midiIn->getName()));
    }
}

void Session::setMutedMidiInputs (const juce::StringArray& names)
{
    if (names == mutedMidi_)
        return;
    mutedMidi_ = names;
    enableMidiInputs();
}

void Session::setMidiInputEnabled (const juce::MidiDeviceInfo& device, bool on)
{
    auto names = mutedMidi_;
    if (on)
        names.removeString (device.name);
    else
        names.addIfNotAlreadyThere (device.name);
    setMutedMidiInputs (names);
}

void Session::checkAudioDevices()
{
    if (audioDevicesMayHaveChanged != nullptr)
    {
        deviceCheckPending_ = audioDevicesMayHaveChanged() || deviceCheckPending_ || ! outputsKnown_;
        if (! deviceCheckPending_)
            return;
    }
    else if (recording_ || isPlaying())
        return; // 목록을 훑는 것만으로도 느린 곳 (PC): 재생·녹음 중에는 보지 않는다

    auto& dm = engine_.getDeviceManager().deviceManager;
    auto* type = dm.getCurrentDeviceTypeObject();
    if (type == nullptr)
        return;
    type->scanForDevices();
    const auto outputs = type->getDeviceNames (false);
    if (! outputsKnown_)
    {
        lastOutputs_ = outputs;
        outputsKnown_ = true;
        deviceCheckPending_ = false;
        return;
    }
    if (outputs == lastOutputs_)
    {
        deviceCheckPending_ = false;
        return;
    }

    auto setup = dm.getAudioDeviceSetup();
    const auto change = tuning::onDeviceListChanged (lastOutputs_, outputs, setup.outputDeviceName);
    if ((recording_ || isPlaying()) && ! change.lostCurrent)
        return; // 재생 · 녹음 중에는 쓰던 장치가 빠졌을 때만 옮긴다 (끊김 방지). 멈추면 다시 본다
    deviceCheckPending_ = false;
    lastOutputs_ = outputs;
    if (change.switchTo.isEmpty() || change.switchTo == setup.outputDeviceName)
        return;

    setup.outputDeviceName = change.switchTo;
    // 같은 이름의 입력이 있으면 함께 (오디오 인터페이스는 입출력이 한 장치)
    const auto inputs = type->getDeviceNames (true);
    if (inputs.contains (change.switchTo))
        setup.inputDeviceName = change.switchTo;
    else if (! inputs.contains (setup.inputDeviceName))
        setup.inputDeviceName = {};
    setup.useDefaultOutputChannels = true;
    const auto error = dm.setAudioDeviceSetup (setup, true);
    if (error.isEmpty())
        applyLowLatencyDefaults();

    if (onAudioNotice)
        onAudioNotice (error.isNotEmpty() ? juce::String::fromUTF8 ("오디오 장치를 열지 못했어요: ") + error
                       : change.lostCurrent ? juce::String::fromUTF8 ("오디오 장치가 빠져서 ") + change.switchTo + juce::String::fromUTF8 ("(으)로 돌아왔어요")
                                            : change.switchTo + juce::String::fromUTF8 ("(으)로 바꿨어요"));
}

double Session::roundTripLatencyMs() const
{
    auto* d = engine_.getDeviceManager().deviceManager.getCurrentAudioDevice();
    if (d == nullptr || d->getCurrentSampleRate() <= 0.0)
        return 0.0;
   #if JUCE_ANDROID
    return 1000.0 * (audiostream::inputDelay (*d) + audiostream::outputDelay (*d)); // 두 값에 버퍼가 들어 있다
   #else
    const auto samples = d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() + 2 * d->getCurrentBufferSizeSamples();
    return 1000.0 * samples / d->getCurrentSampleRate();
   #endif
}

//==============================================================================
Session::Session (const juce::File& projectsFolder, bool openLastProject) : folder_ (projectsFolder)
{
    folder_.createDirectory();
    link_ = std::make_unique<LinkSync> (*this);
    liveLoopTimer_.tick = [this] { pollLiveLoops(); };

   #if TRACKTION_AIR_WINDOWS
    // Airwindows 이펙트(MIT)는 엔진이 저절로 등록하지 않으므로 직접 등록한다.
    engine_.getPluginManager().initialiseAirWindows();
   #endif

    // 앱 안에 넣은 악기 · 이펙트
    voice::PulseVoiceProcessor::voicesFolder = [] { return folders::voices(); };
    registerBuiltIns (engine_);
    engine_.getPluginManager().createBuiltInType<InputMonitorPlugin>(); // 입력 모니터링용 내부 플러그인
    engine_.getPluginManager().createBuiltInType<MetronomePlugin>();    // 메트로놈 (숨은 트랙에 얹는다)
    // 다른 OS용 플러그인(Windows VST3 등)을 별도 프로세스로 띄우는 브리지
    bridge::registerFormat (engine_);

    // 출력 2채널. 녹음을 붙일 때 입력 채널과 RECORD_AUDIO 권한을 추가한다.
    // 저장된 장치 설정이 없으면(처음 켤 때) 모바일 저지연 값으로 연다. 사용자가 바꾼 값은 엔진이 저장해 둔다.
    auto& storage = engine_.getPropertyStorage();
    const auto firstRun = storage.getXmlProperty (te::SettingID::audio_device_setup) == nullptr;
    audiostream::setNativeBuffer ((int) storage.getPropertyItem (te::SettingID::audio_device_setup, nativeBufferKey, 0));
   #if JUCE_ANDROID
    if (firstRun)
        prepareFirstAudioSetup();
   #endif
    engine_.getDeviceManager().initialise (0, 2);
    ensureOutputOnlyDevice();
   #if JUCE_ANDROID
    if (firstRun)
        applyLowLatencyDefaults();
    if (const auto known = audiostream::nativeBuffer(); known > 0)
        storage.setPropertyItem (te::SettingID::audio_device_setup, nativeBufferKey, known);
   #else
    juce::ignoreUnused (firstRun);
   #endif

    enableMidiInputs();
    lastMidiDeviceCount_ = engine_.getDeviceManager().getNumMidiInDevices();
    attachMidiTap(); // MIDI 배우기·할당: 컨트롤러의 CC 를 엿듣는다

    // 지난번에 깔끔하게 닫히지 않았으면 (앱이 죽었으면) 알린다. 자동 저장이 있어 대개 거의 그대로다
    const auto running = folder_.getChildFile (".running");
    if (running.existsAsFile())
        recoveryMessage_ = juce::String::fromUTF8 ("지난번에 앱이 갑자기 닫혔어요. 마지막 자동 저장(")
                           + running.getLastModificationTime().formatted ("%H:%M") + juce::String::fromUTF8 (" 무렵)으로 열었어요");
    running.replaceWithText ("1");

    bool opened = false;
    if (openLastProject)
        if (const auto projects = listProjects(); ! projects.isEmpty())
            opened = open (projects.getFirst());

    if (! opened)
        newProject (true);

    articulationSync_ = std::make_unique<articulations::Sync> (*this);
    voiceFeeder_ = std::make_unique<voicescore::Feeder> (*this);
    startTimer (1000);
}

Session::~Session()
{
    *alive_ = false; // 뒤에서 마이크를 열던 일이 돌아와도 손대지 않게
    link_->setEnabled (false); // 다른 기기에서 먼저 빠진다 (아래에서 멈추는 것이 상대까지 멈추지 않게)
    perf::Log::get().liveInfo = nullptr;
    stopTimer();
    if (recording_)
        stopRecording();
    finishAutomationWrites();
    finishAutoSave();
    if (hasUnsavedChanges())
        save();
    folder_.getChildFile (".running").deleteFile(); // 깔끔하게 닫힘

    stemJob_.reset(); // 나누던 일은 멈춘다
    exportJob_.reset();
    clearMeters();
    cancelAllFreezeJobs();
    articulationSync_.reset();
    voiceFeeder_.reset();
    gestureWatches_.clear();
    InputMonitorBus::shared().setActive (0);
    if (recDeviceManager_ != nullptr)
    {
        recDeviceManager_->removeAudioCallback (&InputMonitorBus::shared());
        recDeviceManager_->closeAudioDevice();
        recDeviceManager_.reset();
    }
    edit_->getUndoManager().removeChangeListener (&undoWatch_);
    if (learnWatcher_ != nullptr)
        edit_->getParameterChangeHandler().removeListener (*learnWatcher_);
    detachMidiTap();
    midiTap_.reset();
    edit_->getTransport().stop (false, true);
    edit_.reset();
    engine_.getTemporaryFileManager().getTempDirectory().deleteRecursively();
}

//==============================================================================
void Session::timerCallback()
{
    PD_PERF ("session.timer");
    pollStemJob();
    static int ticks = 0;
    ++ticks;
    if (autoSaveJob_.valid() && autoSaveJob_.wait_for (std::chrono::seconds (0)) == std::future_status::ready)
        finishAutoSave();
    // 모바일 앱은 언제든 꺼지거나 죽을 수 있어서 바뀐 게 있으면 조용히 저장한다 (녹음 중에는 녹음이 끝난 뒤에)
    pollAutoSave (ticks);
    pollBridged();
    // 살아 있다는 표시 (앱이 죽었을 때 마지막 자동 저장 시각을 알리는 데 쓴다)
    if (ticks % 30 == 0)
        folder_.getChildFile (".running").setLastModificationTime (juce::Time::getCurrentTime());

    sampleTrackCpu();
    pollFreezeJobs();
    pollInputMonitor();
    repairStackRouting();

    // USB 오디오 인터페이스를 꽂거나 뺐을 때 (안드로이드는 시스템이 알려 주므로 1초마다, 다른 곳은 훑어야 해서 2초마다)
    if (audioDevicesMayHaveChanged != nullptr || ticks % 2 == 0)
        checkAudioDevices();

    // USB/블루투스 MIDI 장치를 꽂거나 뺐을 때
    const auto count = engine_.getDeviceManager().getNumMidiInDevices();
    if (count != lastMidiDeviceCount_)
    {
        lastMidiDeviceCount_ = count;
        enableMidiInputs();
        callLater (300, [this] { routeMidiInputsToSelectedTrack(); });
        attachMidiTap();
    }
}

void Session::clearMeters()
{
    for (auto& [id, m] : meters_)
        if (m->measurer != nullptr)
            m->measurer->removeClient (m->client);

    meters_.clear();
}

void Session::installEdit (std::unique_ptr<te::Edit> newEdit, const juce::File& file)
{
    finishAutoSave(); // 옛 프로젝트를 아직 쓰는 중이면 다 쓴 뒤에
    if (recording_ && edit_ != nullptr)
        stopRecording(); // 지금 프로젝트에 남기고 바꾼다
    resumeSuspendedLoop();
    if (edit_ != nullptr)
        finishAutomationWrites();
    gestureWatches_.clear(); // 옛 프로젝트의 플러그인을 붙잡고 있지 않게
    heldKnobs_.clear();
    turnedKnobs_.clear();
    pluginBefore_.reset();
    // 입력 모니터링은 프로젝트를 바꾸면 끈다
    InputMonitorBus::shared().setActive (0);
    if (recDeviceManager_ != nullptr)
        recDeviceManager_->removeAudioCallback (&InputMonitorBus::shared());
    closeInputDeviceIfUnused();
    allPreviewNotesOff();
    clearMeters();

    if (edit_ != nullptr)
    {
        edit_->getTransport().stop (false, true);
        edit_->getUndoManager().removeChangeListener (&undoWatch_);
        if (learnWatcher_ != nullptr)
            edit_->getParameterChangeHandler().removeListener (*learnWatcher_);
    }
    cancelAllFreezeJobs();

    learnTarget_ = nullptr;
    // 옛 프로젝트는 화면들이 그 플러그인 · 리전을 놓을 때까지 (아래 editReplaced) 살려 둔다. 먼저 지우면, 화면이 마지막으로
    // 붙들고 있던 플러그인이 지워지면서 없어진 프로젝트를 건드린다 (다른 프로젝트를 연 뒤 가끔 멈추거나 꺼지던 것)
    const std::unique_ptr<te::Edit> retired (std::move (edit_));
    if (retired != nullptr)
        retired->getTransport().freePlaybackContext();
    edit_ = std::move (newEdit);
    file_ = file;
    undoWatch_.onChange = [this]
    {
        repairStackRouting();
        syncMetronome(); // 되돌리기로 박자표가 바뀌었을 수 있다
        mappingCache_.clear(); // 되돌리기로 MIDI 할당이나 플러그인이 바뀌었을 수 있다. 뺀 플러그인을 붙잡고 있지도 않게
        mappingCacheDirty_ = true;
    };
    edit_->getUndoManager().addChangeListener (&undoWatch_);
    if (learnWatcher_ == nullptr)
        learnWatcher_ = std::make_unique<LearnWatcher> (*this);
    edit_->getParameterChangeHandler().addListener (*learnWatcher_);
    mappingCache_.clear();
    mappingCacheDirty_ = true;

    auto& master = edit_->getMasterPluginList();
    if (master.findFirstPluginOfType<te::LevelMeterPlugin>() == nullptr)
        if (auto meter = edit_->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}))
            master.insertPlugin (meter, -1, nullptr);

    // 저장할 때 모니터가 켜져 있었으면 그 플러그인이 파일에 남아 있다: 지우고 시작한다 (이제 막 연 프로젝트라 되돌리기 기록은 비어 있다)
    if (const auto stale = monitorPluginsIn (*edit_); ! stale.isEmpty())
    {
        for (auto* p : stale)
            p->deleteFromParent();
        edit_->getUndoManager().clearUndoHistory();
    }

    // 박자표를 우리 목록으로 옮기고(예전 프로젝트), 숨은 메트로놈 트랙을 둔다. 막 연 프로젝트라 되돌리기 기록에는 남기지 않는다
    migrateTimeSignature();
    ensureClickTrack();
    pendingReturn_.clear();
    for (auto* t : te::getAudioTracks (*edit_))
        t->playSlotClips = false; // 열면 늘 편곡부터 (Loop Grid 칸은 눌러야 돈다)
    edit_->getUndoManager().clearUndoHistory();
    syncMetronome();
    MetronomeBus::shared().recording = false;

    // 재생 위치는 곡 처음보다 (카운트인 박 수 + 0.5초)까지만 앞으로 갈 수 있다. 엔진 쪽 카운트인 설정이 "없음"이면
    // 곡 맨 앞에서 카운트인·펀치 프리롤을 시작할 자리가 없어서(0.5초 앞에서 시작해 버려서) 녹음이 밀려 놓인다.
    // 엔진의 녹음 기능은 쓰지 않으므로 이 설정은 그 한계를 두 마디로 넓히는 데만 쓰인다.
    if (edit_->getCountInMode() != te::Edit::CountIn::twoBar)
        edit_->setCountInMode (te::Edit::CountIn::twoBar);

    prepareFreezeFolder();
    trackCpu_.clear();
    lastUndoUnits_ = -1;
    edit_->getTransport().ensureContextAllocated();

    const auto allTracks = tracks();
    selectedTrackId_ = allTracks.isEmpty() ? te::EditItemID() : allTracks.getFirst()->itemID;
    selectedClipId_ = {};

    for (auto* t : allTracks)
    {
        if (auto* clip = dynamic_cast<te::MidiClip*> (t->getClips().getFirst()))
        {
            selectedTrackId_ = t->itemID;
            selectedClipId_ = clip->itemID;
            break;
        }
    }

    routeMidiInputsToSelectedTrack();
    listeners_.call ([] (Listener& l) { l.editReplaced(); });
    notifySelection();
}

//==============================================================================
te::AudioTrack* Session::selectedTrack() const
{
    if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, selectedTrackId_)))
        return t;

    return tracks().getFirst();
}

te::MidiClip* Session::selectedClip() const
{
    return dynamic_cast<te::MidiClip*> (selectedAnyClip());
}

te::Clip* Session::selectedAnyClip() const
{
    if (selectedClipId_.isInvalid())
        return nullptr;

    return te::findClipForID (*edit_, selectedClipId_);
}

te::Clip* Session::clipToOpen() const
{
    auto* track = selectedTrack();
    if (track == nullptr)
        return nullptr;

    const auto now = positionBeats();
    te::Clip* best = nullptr;
    auto bestDistance = 0.0;
    for (auto* c : track->getClips())
    {
        const auto start = clipStartBeat (*c), end = start + clipLengthBeats (*c);
        const auto distance = now < start ? start - now : juce::jmax (0.0, now - end);
        if (best == nullptr || distance < bestDistance)
        {
            best = c;
            bestDistance = distance;
        }
    }
    return best;
}

void Session::select (te::AudioTrack* track, te::Clip* clip)
{
    if (clip != nullptr)
        if (auto* owner = dynamic_cast<te::AudioTrack*> (clip->getTrack()))
            track = owner;

    const auto newTrack = track != nullptr ? track->itemID : te::EditItemID();
    const auto newClip = clip != nullptr ? clip->itemID : te::EditItemID();

    if (newTrack == selectedTrackId_ && newClip == selectedClipId_)
        return;

    if (newTrack != selectedTrackId_)
        allPreviewNotesOff();

    const auto trackChanged = newTrack != selectedTrackId_;
    selectedTrackId_ = newTrack;
    selectedClipId_ = newClip;

    // 자동으로 얼린 트랙은 고르면 녹인다 (고치려는 것이므로)
    if (trackChanged && track != nullptr && isAutoFrozen (*track))
        setTrackFrozen (*track, false);

    if (trackChanged)
        routeMidiInputsToSelectedTrack();

    notifySelection();
}

static void syncParametersFromState (te::Edit& edit)
{
    auto& um = edit.getUndoManager();
    for (auto* plugin : te::getAllPlugins (edit, true))
        for (auto* param : plugin->getAutomatableParameters())
            param->updateFromAttachedValue();
    // 맞추면서 값은 그대로인 채 저장값을 써 넣은 것(기본값 같은)이 새 되돌리기 단계로 남았으면 걷어 낸다.
    // 그대로 두면 빈 단계가 생기고, 다시 하기 기록이 지워진다 (JUCE 는 걷어 내면 다시 하기 기록을 되살린다)
    if (um.getNumActionsInCurrentTransaction() > 0)
        um.undoCurrentTransactionOnly();
}

/** 되돌리기는 빠르기만 되돌린다. 루프 구간과 (멈춰 있을 때의) 재생 위치는 초로 적혀 있어서 그대로 두면 마디에서 밀린다: 박 자리를 지키게 다시 놓는다. */
struct Session::BeatKeeper
{
    explicit BeatKeeper (Session& s) : session (s) {}
    ~BeatKeeper()
    {
        if (tempo() == before)
            return;
        session.edit_->getTransport().setLoopRange ({ te::TimePosition::fromSeconds (session.beatsToSeconds (loopStart)),
                                                      te::TimePosition::fromSeconds (session.beatsToSeconds (loopEnd)) });
        if (! session.isPlaying())
            session.seek (position);
    }
    size_t tempo() const
    {
        juce::ignoreUnused (session.beatsToSeconds (1.0)); // 엔진은 빠르기를 바꾼 뒤 처음 셈할 때에야 표를 새로 만든다
        return session.edit_->tempoSequence.getInternalSequence().hash();
    }

    Session& session;
    const size_t before = tempo();
    const double loopStart = session.loopStartBeat(), loopEnd = session.loopEndBeat(), position = session.positionBeats();
};

bool Session::undo()
{
    recordTurnedKnobs();
    const BeatKeeper keep (*this);
    // 리전 파라미터는 재생 그래프를 다시 만들어야 들린다
    const auto rebuild = undoManager().getUndoDescription() == regionParamsTransaction || undoManager().getUndoDescription() == trackParamsTransaction;
    const auto sounds = soundMarks();
    const auto ok = undoManager().undo();
    if (ok)
    {
        syncParametersFromState (*edit_);
        restoreSounds (sounds);
    }
    if (ok && rebuild)
        edit_->restartPlayback();
    return ok;
}

bool Session::redo()
{
    const BeatKeeper keep (*this);
    const auto rebuild = undoManager().getRedoDescription() == regionParamsTransaction || undoManager().getRedoDescription() == trackParamsTransaction;
    const auto sounds = soundMarks();
    const auto ok = undoManager().redo();
    if (ok)
    {
        syncParametersFromState (*edit_);
        restoreSounds (sounds);
    }
    if (ok && rebuild)
        edit_->restartPlayback();
    return ok;
}

void Session::newTransaction (const char* name)
{
    if (batchDepth_ > 0)
        return;
    recordTurnedKnobs(); // 막 놓은 손잡이는 그 앞의 일이다
    edit_->getUndoManager().beginNewTransaction (name);
}

void Session::batch (const char* name, const std::function<void()>& fn)
{
    newTransaction (name);
    // 엔진은 바뀐 뒤 350ms 가 지나면 새 (이름 없는) 되돌리기 단계를 연다. 묶음 안에서 메시지 루프가 돌면
    // (새 트랙 · 새 파일 읽기 등) 묶음이 두 단계로 갈려 되돌리기를 두 번 눌러야 했다: 묶음 동안은 막는다
    const te::Edit::UndoTransactionInhibitor inhibit (*edit_);
    ++batchDepth_;
    fn();
    --batchDepth_;
}

void Session::callLater (int ms, std::function<void()> fn)
{
    juce::Timer::callAfterDelay (ms, [alive = alive_, fn = std::move (fn)]
    {
        if (alive->load())
            fn();
    });
}

void Session::notifySelection()
{
    if (notifyHold_ > 0)
    {
        notifyPending_ = true;
        return;
    }
    listeners_.call ([] (Listener& l) { l.selectionChanged(); });
}

void Session::routeMidiInputsToSelectedTrack()
{
    auto* track = selectedTrack();
    if (track == nullptr)
        return;

    for (auto* instance : edit_->getAllInputDevices())
        if (instance->getInputDevice().getDeviceType() == te::InputDevice::physicalMidiDevice)
            [[maybe_unused]] auto result = instance->setTarget (track->itemID, true, nullptr, 0);
}

double Session::outputLatencyMs() const
{
    if (auto* device = engine_.getDeviceManager().deviceManager.getCurrentAudioDevice())
        return 1000.0 * audiostream::outputDelay (*device);
    return 0.0;
}

float Session::takePeakDb (te::AudioTrack* track)
{
    te::LevelMeterPlugin* plugin = track != nullptr ? track->getLevelMeterPlugin()
                                                    : edit_->getMasterPluginList().findFirstPluginOfType<te::LevelMeterPlugin>();
    if (plugin == nullptr)
        return -100.0f;

    const auto key = track != nullptr ? track->itemID : te::EditItemID();
    auto& m = meters_[key];
    if (m == nullptr)
        m = std::make_unique<MeterClient>();

    if (m->measurer != &plugin->measurer)
    {
        if (m->measurer != nullptr)
            m->measurer->removeClient (m->client);

        m->plugin = plugin;
        m->measurer = &plugin->measurer;
        m->measurer->addClient (m->client);
    }

    return juce::jmax (m->client.getAndClearAudioLevel (0).dB, m->client.getAndClearAudioLevel (1).dB);
}

} // namespace pd
