#include "PerfLog.h"
#include "Session.h"
#include "MidiLearnParts.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "Metronome.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

static const juce::Identifier presetProperty ("pdPreset");

juce::String presetName (InstrumentPreset p)
{
    switch (p)
    {
        case InstrumentPreset::bass:  return "Bass";
        case InstrumentPreset::lead:  return "Lead";
        case InstrumentPreset::pad:   return "Pad";
        case InstrumentPreset::keys:  return "Keys";
        case InstrumentPreset::pluck: return "Pluck";
    }
    return {};
}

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

bool Session::hasUnsavedChanges()
{
    // 변경 표시는 UndoManager 알림으로 비동기로 켜지므로 밀린 알림을 먼저 처리한다.
    edit_->getUndoManager().dispatchPendingMessages();
    return edit_->hasChangedSinceSaved();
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
        t << " | tracks " << tracks().size() << " | cpu " << juce::String (engine_.getDeviceManager().getCpuUsage() * 100.0f, 0) << "%"
          << " | mic " << (juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio) ? "granted" : "not granted");
        if (lastRecordError().isNotEmpty())
            t << " | record error: " << lastRecordError();
        return t;
    };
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

void Session::checkAudioDevices()
{
    if (recording_ || isPlaying())
        return; // 재생·녹음 중에는 장치를 건드리지 않는다 (끊김 방지)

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
        return;
    }
    if (outputs == lastOutputs_)
        return;

    auto setup = dm.getAudioDeviceSetup();
    const auto change = tuning::onDeviceListChanged (lastOutputs_, outputs, setup.outputDeviceName);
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
    const auto samples = d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() + 2 * d->getCurrentBufferSizeSamples();
    return 1000.0 * samples / d->getCurrentSampleRate();
}

//==============================================================================
Session::Session (const juce::File& projectsFolder, bool openLastProject) : folder_ (projectsFolder)
{
    folder_.createDirectory();
    liveLoopTimer_.tick = [this] { pollLiveLoops(); };

   #if TRACKTION_AIR_WINDOWS
    // Airwindows 이펙트(MIT)는 엔진이 저절로 등록하지 않으므로 직접 등록한다.
    engine_.getPluginManager().initialiseAirWindows();
   #endif

    // 앱 안에 넣은 오픈소스 악기 (Dexed 등)
    registerBuiltIns (engine_);
    engine_.getPluginManager().createBuiltInType<InputMonitorPlugin>(); // 입력 모니터링용 내부 플러그인
    engine_.getPluginManager().createBuiltInType<MetronomePlugin>();    // 메트로놈 (숨은 트랙에 얹는다)
    // 다른 OS용 플러그인(Windows VST3 등)을 별도 프로세스로 띄우는 브리지
    bridge::registerFormat (engine_);

    // 출력 2채널. 녹음을 붙일 때 입력 채널과 RECORD_AUDIO 권한을 추가한다.
    // 저장된 장치 설정이 없으면(처음 켤 때) 모바일 저지연 값으로 연다. 사용자가 바꾼 값은 엔진이 저장해 둔다.
    const auto firstRun = engine_.getPropertyStorage().getXmlProperty (te::SettingID::audio_device_setup) == nullptr;
    engine_.getDeviceManager().initialise (0, 2);
    ensureOutputOnlyDevice();
   #if JUCE_ANDROID
    if (firstRun)
        applyLowLatencyDefaults();
   #else
    juce::ignoreUnused (firstRun);
   #endif

    for (auto& midiIn : engine_.getDeviceManager().getMidiInDevices())
    {
        midiIn->setMonitorMode (te::InputDevice::MonitorMode::on);
        midiIn->setEnabled (true);
    }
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
    startTimer (1000);
}

Session::~Session()
{
    *alive_ = false; // 뒤에서 마이크를 열던 일이 돌아와도 손대지 않게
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
    clearMeters();
    cancelAllFreezeJobs();
    articulationSync_.reset();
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

juce::File Session::defaultProjectsFolder()
{
    // 안드로이드에서는 앱 전용 저장소(/data/data/.../files)로 잡힌다.
    return folders::projects();
}

static juce::Array<te::Plugin*> monitorPluginsIn (te::Edit&);

//==============================================================================
void Session::timerCallback()
{
    PD_PERF ("session.timer");
    pollStemJob();
    // 자동 저장: 모바일 앱은 언제든 꺼지거나 죽을 수 있어서 바뀐 게 있으면 조용히 저장한다.
    // 멈춰 있으면 15초마다, 재생 중이면 1분마다 (녹음 중에는 녹음이 끝난 뒤에).
    static int ticks = 0;
    ++ticks;
    if (autoSaveJob_.valid() && autoSaveJob_.wait_for (std::chrono::seconds (0)) == std::future_status::ready)
        finishAutoSave();
    if (hasUnsavedChanges() && ! recording_)
    {
        const auto sinceSave = (juce::Time::getMillisecondCounterHiRes() - lastSaveMs_) / 1000.0;
        if ((! isPlaying() && ticks % 15 == 0) || (isPlaying() && sinceSave >= 60.0))
            autoSave();
    }
    // 살아 있다는 표시 (앱이 죽었을 때 마지막 자동 저장 시각을 알리는 데 쓴다)
    if (ticks % 30 == 0)
        folder_.getChildFile (".running").setLastModificationTime (juce::Time::getCurrentTime());

    sampleTrackCpu();
    pollFreezeJobs();
    pollInputMonitor();
    repairStackRouting();

    // USB 오디오 인터페이스를 꽂거나 뺐을 때 (2초마다)
    if (ticks % 2 == 0)
        checkAudioDevices();

    // USB/블루투스 MIDI 장치를 꽂거나 뺐을 때
    const auto count = engine_.getDeviceManager().getNumMidiInDevices();
    if (count != lastMidiDeviceCount_)
    {
        lastMidiDeviceCount_ = count;
        for (auto& midiIn : engine_.getDeviceManager().getMidiInDevices())
        {
            midiIn->setMonitorMode (te::InputDevice::MonitorMode::on);
            midiIn->setEnabled (true);
        }
        juce::Timer::callAfterDelay (300, [this] { routeMidiInputsToSelectedTrack(); });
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
    edit_ = std::move (newEdit);
    file_ = file;
    undoWatch_.onChange = [this]
    {
        repairStackRouting();
        syncMetronome(); // 되돌리기로 박자표가 바뀌었을 수 있다
        mappingCacheDirty_ = true; // 되돌리기로 MIDI 할당이나 플러그인이 바뀌었을 수 있다
    };
    edit_->getUndoManager().addChangeListener (&undoWatch_);
    if (learnWatcher_ == nullptr)
        learnWatcher_ = std::make_unique<LearnWatcher> (*this);
    edit_->getParameterChangeHandler().addListener (*learnWatcher_);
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

void Session::configureNewEdit()
{
    edit_->tempoSequence.getTempo (0)->setBpm (140.0);
    auto& transport = edit_->getTransport();
    transport.looping = true;
    transport.setLoopRange ({ {}, edit_->tempoSequence.toTime (beatPos (16.0)) });
}

juce::File Session::uniqueProjectFile (const juce::String& baseName) const
{
    auto name = juce::File::createLegalFileName (baseName.trim());
    if (name.isEmpty())
        name = "Untitled";

    auto f = folder_.getChildFile (name + fileExtension);
    for (int i = 2; f.exists(); ++i)
        f = folder_.getChildFile (name + " " + juce::String (i) + fileExtension);

    return f;
}

void Session::newProject (bool withDemo)
{
    newProject (withDemo ? ProjectTemplate::demo : ProjectTemplate::empty);
}

juce::String Session::templateName (ProjectTemplate t)
{
    switch (t)
    {
        case ProjectTemplate::beat:      return "Beat";
        case ProjectTemplate::band:      return "Band";
        case ProjectTemplate::recording: return "Recording";
        case ProjectTemplate::demo:      return "Demo";
        case ProjectTemplate::canon:     return "Canon (VitaRM)";
        case ProjectTemplate::empty:     break;
    }
    return "Untitled";
}

void Session::newProject (ProjectTemplate kind)
{
    finishAutoSave();
    if (edit_ != nullptr && hasUnsavedChanges())
        save();

    const auto file = uniqueProjectFile (templateName (kind));
    auto created = te::createEmptyEdit (engine_, file);
    for (auto* t : te::getAudioTracks (*created)) // 빈 Edit에 기본으로 들어 있는 트랙은 지우고 우리 트랙으로 채운다
        created->deleteTrack (t);

    // 트랙 · 리전을 만들 때마다 모든 패널이 새로 그리지 않게, 다 만든 뒤에 한 번만 알린다
    const ScopedNotifyOnce once (*this);
    installEdit (std::move (created), file);
    configureNewEdit();

    switch (kind)
    {
        case ProjectTemplate::demo:
            seedDemo();
            break;

        case ProjectTemplate::canon:
            seedCanonDemo();
            break;

        case ProjectTemplate::beat:
        {
            // 드럼 패드 · 베이스 · 건반에 빈 4마디 리전을 깔아 두고 드럼을 고른 채로 연다 (바로 찍어 넣게)
            auto* drums = addBuiltInTrack ("drums");
            if (drums != nullptr)
                drums->setName ("Drums");
            auto* bass = addInstrumentTrack (InstrumentPreset::bass, "Bass");
            auto* keys = addInstrumentTrack (InstrumentPreset::keys, "Keys");
            te::MidiClip* first = nullptr;
            for (auto* t : { drums, bass, keys })
                if (t != nullptr)
                    if (auto* c = createClip (*t, 0.0, 16.0); first == nullptr)
                        first = c;
            if (drums != nullptr && first != nullptr)
                select (drums, first);
            break;
        }

        case ProjectTemplate::band:
        {
            // Pulse Band 세 연주자 (코드 트랙을 따른다. 코드가 없으면 프로젝트 조의 으뜸 화음)
            const std::pair<PlayerKind, const char*> players[] = { { PlayerKind::drums, "Drums" }, { PlayerKind::bass, "Bass" }, { PlayerKind::keys, "Keys" } };
            te::AudioTrack* firstTrack = nullptr;
            te::MidiClip* firstClip = nullptr;
            for (const auto& [kindOf, name] : players)
            {
                auto* t = kindOf == PlayerKind::drums ? addBuiltInTrack ("drums")
                                                      : addInstrumentTrack (kindOf == PlayerKind::bass ? InstrumentPreset::bass : InstrumentPreset::keys);
                if (t == nullptr)
                    continue;
                t->setName (name);
                PlayerSettings settings;
                settings.kind = kindOf;
                auto* c = createSessionPlayer (*t, settings);
                if (firstTrack == nullptr)
                    firstTrack = t, firstClip = c;
            }
            if (firstTrack != nullptr)
                select (firstTrack, firstClip);
            break;
        }

        case ProjectTemplate::recording:
        {
            // 목소리·악기를 받을 오디오 트랙 하나 + 반주를 칠 건반 (오디오 트랙을 고른 채로: 녹음 단추가 바로 그 트랙에)
            auto* keys = addInstrumentTrack (InstrumentPreset::keys, "Keys");
            if (keys != nullptr)
                createClip (*keys, 0.0, 16.0);
            if (auto* voice = addAudioTrack ("Vocal"))
                select (voice, nullptr);
            break;
        }

        case ProjectTemplate::empty:
        {
            auto* t = addInstrumentTrack (InstrumentPreset::keys);
            if (auto* clip = createClip (*t, 0.0, 16.0))
                select (t, clip);
            break;
        }
    }

    undoManager().clearUndoHistory();
    save();
}

bool Session::open (const juce::File& file)
{
    if (! file.existsAsFile())
        return false;

    finishAutoSave(); // 같은 파일을 다시 열 때 쓰다 만 것을 읽지 않게
    if (edit_ != nullptr && hasUnsavedChanges())
        save();

    // 엔진은 불러올 때마다 새 ID를 붙이고 그 ID 이름의 임시 폴더에서 얼린 파일을 찾는다.
    // 같은 프로젝트는 같은 ID로 열어, 그 자리에 얼린 파일을 먼저 되돌려 둔다 (다시 렌더하지 않게).
    // 파일이 깨졌으면 백업으로 되살린다.
    auto loaded = loadEditOrBackup (file);
    if (loaded == nullptr)
        return false;

    installEdit (std::move (loaded), file);
    edit_->resetChangedStatus();
    return true;
}

bool Session::writeProjectFile (const juce::ValueTree& state, const juce::File& file)
{
    // 저장하는 도중에 앱이 죽어도 프로젝트가 깨지지 않게: 옆 파일에 다 쓴 뒤 한 번에 바꿔치기한다
    const auto temp = file.getSiblingFile (file.getFileName() + ".saving");
    temp.deleteFile();
    auto ok = false;
    if (const auto xml = state.createXml())
    {
        juce::FileOutputStream out (temp);
        if (out.openedOk())
        {
            xml->writeTo (out);
            out.flush();
            ok = out.getStatus().wasOk() && out.getPosition() > 0;
        }
    }
    ok = ok && temp.moveFileTo (file);
    temp.deleteFile();
    return ok;
}

bool Session::save()
{
    PD_PERF ("session.save");
    finishAutoSave();
    if (file_ == juce::File())
        return false;

    edit_->flushState();
    const auto ok = writeProjectFile (edit_->state, file_);
    if (ok)
    {
        edit_->resetChangedStatus();
        lastSaveMs_ = juce::Time::getMillisecondCounterHiRes();
        backupIfDue();
    }

    return ok;
}

void Session::autoSave()
{
    if (file_ == juce::File() || autoSaveJob_.valid() || edit_->isSaveInhibited())
        return; // 앞의 것을 아직 쓰는 중이거나, 렌더하느라 잠깐 바꿔 둔 상태면 다음 번에

    PD_PERF ("session.autosave");
    edit_->flushState();
    // 트리만 복사한다 (긴 글자는 나눠 쓰므로 가볍다). 뒤에서는 이 사본만 읽는다
    autoSaveJob_ = std::async (std::launch::async, [state = edit_->state.createCopy(), file = file_, dir = backupFolder (file_), backup = backupDue (false)]
    {
        const auto ok = writeProjectFile (state, file);
        if (ok && backup)
            writeBackup (file, dir);
        return ok;
    });
    edit_->resetChangedStatus();
    lastSaveMs_ = juce::Time::getMillisecondCounterHiRes();
}

void Session::finishAutoSave()
{
    if (! autoSaveJob_.valid())
        return;
    if (! autoSaveJob_.get() && edit_ != nullptr)
        edit_->markAsChanged(); // 못 썼다 (저장 공간 부족 등): 다음 번에 다시
}

//==============================================================================
juce::File Session::backupFolder (const juce::File& project) const
{
    return folder_.getChildFile (".backup").getChildFile (project.getFileNameWithoutExtension());
}

juce::Array<juce::File> Session::backupsIn (const juce::File& backupDir)
{
    auto files = backupDir.findChildFiles (juce::File::findFiles, false, "*" + juce::String (fileExtension));
    struct NewestFirst { static int compareElements (const juce::File& a, const juce::File& b)
                         { return b.getFileName().compare (a.getFileName()); } } order; // 이름이 시각이라 이름 순 = 시간 순
    files.sort (order);
    return files;
}

juce::Array<juce::File> Session::backupsOf (const juce::File& project) const { return backupsIn (backupFolder (project)); }

bool Session::backupDue (bool force)
{
    // 자동 저장과 별도로 5분마다 사본을 남긴다 (프로젝트마다 최근 10개). 잘못 지운 것·깨진 파일을 되살리는 용도
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (! force && lastBackupMs_ > 0.0 && now - lastBackupMs_ < 5.0 * 60.0 * 1000.0)
        return false;
    lastBackupMs_ = now;
    return true;
}

void Session::writeBackup (const juce::File& project, const juce::File& backupDir)
{
    backupDir.createDirectory();
    const auto name = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + juce::String (fileExtension);
    project.copyFileTo (backupDir.getChildFile (name));

    const auto all = backupsIn (backupDir);
    for (int i = maxBackups; i < all.size(); ++i)
        all[i].deleteFile();
}

void Session::backupIfDue (bool force)
{
    finishAutoSave();
    if (backupDue (force))
        writeBackup (file_, backupFolder (file_));
}

std::unique_ptr<te::Edit> Session::loadEditOrBackup (const juce::File& file)
{
    const auto tryLoad = [this] (const juce::File& f, const juce::File& editFile) -> std::unique_ptr<te::Edit>
    {
        const auto id = stableEditId (editFile);
        auto state = te::loadEditFromFile (engine_, f, te::ProjectItemRef (id));
        if (! state.isValid() || ! state.hasType (te::IDs::EDIT))
            return {};
        restoreFreezeFiles (editFile, te::ProjectItemRef (id));
        return te::Edit::createEdit (te::Edit::Options { engine_, state, te::ProjectItemRef (id), te::Edit::forEditing, nullptr,
                                                         te::Edit::getDefaultNumUndoLevels(), [editFile] { return editFile; } });
    };

    if (auto e = tryLoad (file, file))
        return e;

    // 깨진 프로젝트: 가장 최근 백업부터 열어 보고, 열리면 그것으로 되돌린다 (깨진 파일은 .broken으로 남긴다)
    for (const auto& b : backupsOf (file))
        if (auto e = tryLoad (b, file))
        {
            file.copyFileTo (file.getSiblingFile (file.getFileName() + ".broken"));
            b.copyFileTo (file);
            recoveryMessage_ = juce::String::fromUTF8 ("프로젝트 파일이 깨져 있어서 ") + b.getFileNameWithoutExtension()
                               + juce::String::fromUTF8 (" 백업으로 되살렸어요");
            return e;
        }

    return {};
}

bool Session::saveAs (const juce::String& name)
{
    const auto legal = juce::File::createLegalFileName (name.trim());
    if (legal.isEmpty())
        return false;

    const auto target = folder_.getChildFile (legal + fileExtension);
    if (target.exists() && target != file_)
        return false;

    const auto old = file_;
    file_ = target;
    edit_->editFileRetriever = [target] { return target; };

    if (! save())
    {
        file_ = old;
        return false;
    }

    notifySelection(); // 제목 표시 갱신용
    return true;
}

bool Session::deleteProject (const juce::File& f)
{
    finishAutoSave();
    if (f == file_ || f.getParentDirectory() != folder_)
        return false;

    folder_.getChildFile (".freeze").getChildFile (f.getFileNameWithoutExtension()).deleteRecursively();
    return f.deleteFile();
}

bool Session::renameProject (const juce::File& f, const juce::String& newName)
{
    const auto legal = juce::File::createLegalFileName (newName.trim());
    if (legal.isEmpty() || f.getParentDirectory() != folder_)
        return false;

    const auto target = folder_.getChildFile (legal + fileExtension);
    if (target == f)
        return true;
    if (target.exists())
        return false;

    if (f == file_)
    {
        // 열린 프로젝트: 새 이름으로 저장하고 옛 파일을 지운다 (오디오 폴더는 그대로 두어 참조가 깨지지 않게)
        const auto oldFreeze = freezeFolder();
        if (! saveAs (legal))
            return false;
        f.deleteFile();
        // 얼린 파일 폴더도 새 이름으로 옮긴다
        if (oldFreeze.isDirectory())
            oldFreeze.moveFileTo (freezeFolder());
        return true;
    }

    const auto oldFreeze = folder_.getChildFile (".freeze").getChildFile (f.getFileNameWithoutExtension());
    if (oldFreeze.isDirectory())
        oldFreeze.moveFileTo (oldFreeze.getSiblingFile (legal));
    return f.moveFileTo (target);
}

juce::File Session::duplicateProject (const juce::File& f)
{
    if (f.getParentDirectory() != folder_ || ! f.existsAsFile())
        return {};

    finishAutoSave();
    if (f == file_)
        save();

    auto base = f.getFileNameWithoutExtension() + juce::String::fromUTF8 (" 복사본");
    auto target = folder_.getChildFile (base + fileExtension);
    for (int n = 2; target.exists(); ++n)
        target = folder_.getChildFile (base + " " + juce::String (n) + fileExtension);

    return f.copyFileTo (target) ? target : juce::File();
}

Session::ProjectInfo Session::readProjectInfo (const juce::File& f)
{
    ProjectInfo info;
    if (auto xml = juce::XmlDocument::parse (f))
    {
        for (auto* t : xml->getChildWithTagNameIterator ("TRACK"))
        {
            if (t->hasAttribute ("pdBus"))
                continue; // 리버브 버스 같은 내부 트랙은 세지 않는다
            ++info.tracks;
            if (t->hasAttribute ("colour"))
                info.colours.add (juce::Colour::fromString (t->getStringAttribute ("colour")));
        }
        if (auto* tempoSeq = xml->getChildByName ("TEMPOSEQUENCE"))
            if (auto* tempo = tempoSeq->getChildByName ("TEMPO"))
                info.bpm = tempo->getDoubleAttribute ("bpm");
    }
    return info;
}

juce::Array<juce::File> Session::listProjects() const
{
    auto files = folder_.findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension);
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });
    return files;
}

bool Session::exportWav (const juce::File& file, bool loopRangeOnly)
{
    ExportOptions o;
    o.loopOnly = loopRangeOnly;
    o.tailSeconds = loopRangeOnly ? 0.0 : beatsToSeconds (4.0) - beatsToSeconds (0.0); // 리버브 꼬리 4박
    return exportAudio (file, o);
}

juce::String Session::extensionFor (ExportOptions::Format f)
{
    switch (f)
    {
        case ExportOptions::Format::flac: return ".flac";
        case ExportOptions::Format::ogg:  return ".ogg";
        case ExportOptions::Format::aiff: return ".aiff";
        case ExportOptions::Format::wav:  break;
    }
    return ".wav";
}

namespace
{
    /** 내보내기 공통: 범위·형식을 채운 렌더러 설정. */
    te::Renderer::Parameters exportParameters (Session& s, te::Engine& engine, const juce::File& file, const Session::ExportOptions& o)
    {
        const auto start = o.loopOnly ? s.loopStartBeat() : 0.0;
        const auto end = o.loopOnly ? s.loopEndBeat() : s.songLengthBeats();
        const auto tail = o.tailSeconds >= 0.0 ? o.tailSeconds : (o.loopOnly ? 0.0 : s.beatsToSeconds (s.beatsPerBarAt (0.0)) - s.beatsToSeconds (0.0));
        const te::TimeRange range (te::TimePosition::fromSeconds (s.beatsToSeconds (start)),
                                   te::TimePosition::fromSeconds (s.beatsToSeconds (end) + juce::jmax (0.0, tail)));

        auto& formats = engine.getAudioFileFormatManager();
        te::Renderer::Parameters r (s.edit());
        r.destFile = file;
        using F = Session::ExportOptions::Format;
        r.audioFormat = o.format == F::flac ? formats.getFlacFormat()
                      : o.format == F::ogg  ? formats.getOggFormat()
                      : o.format == F::aiff ? formats.getAiffFormat()
                                            : formats.getWavFormat();
        r.bitDepth = o.format == F::flac ? juce::jmin (24, o.bitDepth) : (o.format == F::ogg ? 16 : o.bitDepth);
        if (o.format == F::ogg)
            r.quality = juce::jlimit (0, juce::jmax (0, r.audioFormat->getQualityOptions().size() - 1), 8); // 약 256 kbps
        const auto deviceRate = engine.getDeviceManager().getSampleRate();
        r.sampleRateForAudio = o.sampleRate > 7000.0 ? o.sampleRate : (deviceRate > 7000.0 ? deviceRate : 44100.0);
        if (o.format == F::ogg)
            r.sampleRateForAudio = juce::jmin (48000.0, r.sampleRateForAudio);
        r.blockSizeForAudio = 512;
        r.time = range;
        r.usePlugins = true;
        r.useMasterPlugins = true;
        r.checkNodesForAudio = false; // 전부 뮤트여도 무음 파일을 만든다
        r.shouldNormalise = o.normalise;
        r.normaliseToLevelDb = -0.3f;
        return r;
    }
}

bool Session::exportAudio (const juce::File& file, const ExportOptions& o)
{
    if (isPlaying())
        togglePlay();

    // 트랙을 지정하는 renderToFile 은 고른 트랙의 뮤트를 풀어 버리므로(스템용),
    // 뮤트·솔로를 그대로 지키는 Parameters 방식으로 믹스를 렌더링한다.
    auto r = exportParameters (*this, engine_, file, o);
    r.tracksToDo.setRange (0, te::getAllTracks (*edit_).size(), true);
    file.deleteFile();
    ScopedArrangementOnly arrangementOnly (*edit_); // 내보내기는 편곡을 렌더한다
    return te::Renderer::renderToFile ("Export", r).existsAsFile();
}

juce::Array<juce::File> Session::exportStems (const juce::File& folder, const ExportOptions& o)
{
    if (isPlaying())
        togglePlay();
    folder.createDirectory();

    // 솔로는 잠시 풀고(되돌리기 기록 없이) 트랙 하나씩 렌더링한 뒤 원래대로
    const auto all = te::getAllTracks (*edit_);
    std::vector<std::pair<te::Track*, bool>> soloed;
    for (auto* t : all)
        if (t->state.getProperty (te::IDs::solo, false))
        {
            soloed.push_back ({ t, true });
            t->state.setProperty (te::IDs::solo, false, nullptr);
        }

    juce::Array<juce::File> made;
    juce::StringArray taken;
    int number = 0;
    ScopedArrangementOnly arrangementOnly (*edit_);
    for (auto* track : tracks())
    {
        ++number;
        if (track->isMuted (true)) // 제 묶음이 뮤트돼 있어도 건너뛴다
            continue;
        auto name = juce::File::createLegalFileName (juce::String (number).paddedLeft ('0', 2) + " " + track->getName());
        while (taken.contains (name))
            name << "_";
        taken.add (name);

        const auto file = folder.getChildFile (name + extensionFor (o.format));
        auto r = exportParameters (*this, engine_, file, o);
        r.tracksToDo.setBit (all.indexOf (track));
        // 묶음에 든 트랙은 묶음 트랙을 거쳐 나가고, 묶음 트랙의 스템은 구성원을 모두 모은 소리다
        if (auto* stack = stackOf (*track))
            r.tracksToDo.setBit (all.indexOf (stack));
        if (isStack (*track))
            for (auto* m : stackMembers (*track))
                r.tracksToDo.setBit (all.indexOf (m));
        // 폴더 트랙 안이면 부모도
        for (auto* p = track->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
            r.tracksToDo.setBit (all.indexOf (p));
        r.useMasterPlugins = false; // 스템은 마스터 효과 없이
        file.deleteFile();
        if (te::Renderer::renderToFile ("Stem", r).existsAsFile())
            made.add (file);
    }

    for (auto& [t, on] : soloed)
        t->state.setProperty (te::IDs::solo, on, nullptr);
    return made;
}

//==============================================================================
/** 자동화 가능한 파라미터는 저장값과 실제 파라미터를 함께 바꾼다.
    저장값만 바꾸면 소리에 반영되는 게 한 박자 늦어서, 바로 렌더링하면 이전 소리가 나온다. */
static void setParam (te::AutomatableParameter::Ptr& param, juce::CachedValue<float>& value, float v)
{
    value = v;
    if (param != nullptr)
        param->setParameter (v, juce::dontSendNotification);
}

static void setOsc (te::FourOscPlugin& s, int index, int wave, float levelDb, float tune = 0.0f,
                    int voices = 1, float detune = 0.0f, float spread = 0.0f)
{
    auto& o = *s.oscParams[index];
    o.waveShapeValue = wave; // te::Oscillator::Waves: 0 없음, 1 사인, 2 사각, 3 톱니, 4 삼각, 5 노이즈
    o.voicesValue = voices;
    setParam (o.level, o.levelValue, levelDb);
    setParam (o.tune, o.tuneValue, tune);
    setParam (o.detune, o.detuneValue, detune);
    setParam (o.spread, o.spreadValue, spread);
}

static void setAmp (te::FourOscPlugin& s, float a, float d, float sustainPercent, float r)
{
    setParam (s.ampAttack, s.ampAttackValue, a);
    setParam (s.ampDecay, s.ampDecayValue, d);
    setParam (s.ampSustain, s.ampSustainValue, sustainPercent);
    setParam (s.ampRelease, s.ampReleaseValue, r);
}

static void setFilter (te::FourOscPlugin& s, float freqNote, float resonance, float envAmount,
                       float decay, float sustainPercent)
{
    s.filterTypeValue = 1; // 로우패스
    setParam (s.filterFreq, s.filterFreqValue, freqNote);
    setParam (s.filterResonance, s.filterResonanceValue, resonance);
    setParam (s.filterAmount, s.filterAmountValue, envAmount);
    setParam (s.filterAttack, s.filterAttackValue, 0.0f);
    setParam (s.filterDecay, s.filterDecayValue, decay);
    setParam (s.filterSustain, s.filterSustainValue, sustainPercent);
    setParam (s.filterRelease, s.filterReleaseValue, 0.1f);
}

static void setReverb (te::FourOscPlugin& s, float mix, float size)
{
    s.reverbOnValue = mix > 0.0f;
    setParam (s.reverbMix, s.reverbMixValue, mix);
    setParam (s.reverbSize, s.reverbSizeValue, size);
    setParam (s.reverbDamping, s.reverbDampingValue, 0.5f);
    setParam (s.reverbWidth, s.reverbWidthValue, 1.0f);
}

void Session::applyPreset (te::AudioTrack& track, InstrumentPreset preset)
{
    auto* synth = synthOf (track);
    if (synth == nullptr)
    {
        removeInstruments (track);

        auto created = edit_->getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {});
        if (created == nullptr)
            return;

        track.pluginList.insertPlugin (created, 0, nullptr);
        synth = synthOf (track);
        if (synth == nullptr)
            return;
    }

    auto& s = *synth;
    for (int i = 0; i < 4; ++i)
        setOsc (s, i, 0, 0.0f);

    setReverb (s, 0.0f, 0.0f);
    setParam (s.masterLevel, s.masterLevelValue, 0.0f);

    switch (preset)
    {
        case InstrumentPreset::bass:
            setOsc (s, 0, 3, 0.0f);
            setOsc (s, 1, 2, -8.0f, -12.0f);
            setFilter (s, 66.0f, 20.0f, 0.35f, 0.25f, 10.0f);
            setAmp (s, 0.002f, 0.3f, 70.0f, 0.06f);
            setParam (s.masterLevel, s.masterLevelValue, -11.0f);
            break;

        case InstrumentPreset::lead:
            setOsc (s, 0, 3, 0.0f, 0.0f, 3, 0.12f, 50.0f);
            setOsc (s, 1, 2, -10.0f, 12.0f);
            setFilter (s, 100.0f, 15.0f, 0.1f, 0.3f, 70.0f);
            setAmp (s, 0.005f, 0.2f, 80.0f, 0.15f);
            setReverb (s, 0.15f, 0.5f);
            setParam (s.masterLevel, s.masterLevelValue, -13.0f);
            break;

        case InstrumentPreset::pad:
            setOsc (s, 0, 3, 0.0f, 0.0f, 4, 0.2f, 80.0f);
            setOsc (s, 1, 3, -12.0f, 12.0f, 2, 0.15f, 60.0f);
            setFilter (s, 88.0f, 10.0f, 0.0f, 0.5f, 80.0f);
            setAmp (s, 0.6f, 1.0f, 85.0f, 1.5f);
            setReverb (s, 0.35f, 0.8f);
            setParam (s.masterLevel, s.masterLevelValue, -16.0f);
            break;

        case InstrumentPreset::keys:
            setOsc (s, 0, 4, 0.0f);
            setOsc (s, 1, 1, -10.0f, 12.0f);
            setFilter (s, 105.0f, 5.0f, 0.2f, 0.4f, 40.0f);
            setAmp (s, 0.003f, 0.9f, 25.0f, 0.25f);
            setReverb (s, 0.12f, 0.4f);
            setParam (s.masterLevel, s.masterLevelValue, -15.0f);
            break;

        case InstrumentPreset::pluck:
            setOsc (s, 0, 2, 0.0f);
            setOsc (s, 1, 3, -6.0f, 0.0f, 2, 0.08f, 40.0f);
            setFilter (s, 60.0f, 25.0f, 0.6f, 0.18f, 0.0f);
            setAmp (s, 0.001f, 0.35f, 0.0f, 0.2f);
            setReverb (s, 0.2f, 0.5f);
            setParam (s.masterLevel, s.masterLevelValue, -11.0f);
            break;
    }

    track.state.setProperty (presetProperty, (int) preset, &undoManager());
}

std::optional<InstrumentPreset> Session::presetOf (const te::AudioTrack& track) const
{
    if (! track.state.hasProperty (presetProperty))
        return {};

    const auto v = (int) track.state[presetProperty];
    if (v < 0 || v >= numPresets)
        return {};

    return (InstrumentPreset) v;
}

void Session::removeInstruments (te::AudioTrack& track)
{
    for (auto* p : track.pluginList.getPlugins())
        if (p->isSynth())
            p->deleteFromParent();
}

static bool isChannelPlugin (te::Plugin*);

te::Plugin::Ptr Session::createExternal (const juce::PluginDescription& desc)
{
    lastPluginError_.clear();
    auto created = edit_->getPluginCache().createNewPlugin (te::ExternalPlugin::create (engine_, desc));
    auto* ext = dynamic_cast<te::ExternalPlugin*> (created.get());
    if (ext == nullptr)
    {
        lastPluginError_ = "plug-in could not be created";
        return {};
    }

    ext->initialiseFully();
    // 브리지 플러그인(Wine · PC)은 뒤에서 띄운다: 아직 인스턴스가 없어도 자리는 넣고, 다 뜨면 Tracktion 이 붙인다
    if (ext->getAudioPluginInstance() == nullptr && ! ext->isInitialisingAsync())
    {
        lastPluginError_ = ext->getLoadError();
        return {};
    }

    return created;
}

bool Session::setInstrumentPlugin (te::AudioTrack& track, const juce::PluginDescription& desc)
{
    if (! desc.isInstrument)
        return false;

    auto created = createExternal (desc);
    if (created == nullptr)
        return false;

    newTransaction ("Change instrument");
    removeInstruments (track);
    track.pluginList.insertPlugin (created, 0, nullptr);
    track.state.removeProperty (presetProperty, &undoManager());
    return true;
}

bool Session::setBuiltInInstrument (te::AudioTrack& track, const juce::String& id)
{
    auto* info = findBuiltIn (id);
    return info != nullptr && info->isInstrument && setInstrumentPlugin (track, describe (*info));
}

te::AudioTrack* Session::addPluginTrack (const juce::PluginDescription& desc)
{
    if (! desc.isInstrument)
        return nullptr;

    newTransaction ("Add track");

    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->setName (desc.name);
    track->setColour (trackPaletteColour (existing.size()));

    {
        const juce::ScopedValueSetter<int> svs (batchDepth_, batchDepth_ + 1); // 같은 되돌리기 단위로
        if (! setInstrumentPlugin (*track, desc))
        {
            edit_->deleteTrack (track.get());
            return nullptr;
        }
    }

    select (track.get(), nullptr);
    return track.get();
}

te::Plugin* Session::addEffectPlugin (te::AudioTrack& t, const juce::PluginDescription& desc)
{
    auto plugin = createExternal (desc);
    if (plugin == nullptr)
        return nullptr;

    newTransaction ("Add effect");
    const auto plugins = t.pluginList.getPlugins();
    int index = plugins.size();
    for (int i = 0; i < plugins.size(); ++i)
    {
        if (isChannelPlugin (plugins[i].get()))
        {
            index = i;
            break;
        }
    }

    t.pluginList.insertPlugin (plugin, index, nullptr);
    return plugin.get();
}

te::AudioTrack* Session::addSamplerTrack (const juce::File& sample)
{
    lastImportError_.clear();
    if (! sample.existsAsFile())
    {
        lastImportError_ = juce::String::fromUTF8 ("샘플 파일을 열지 못했어요.");
        return nullptr;
    }

    // 프로젝트와 함께 다니게 프로젝트의 오디오 폴더로 복사해 둔다
    auto copy = audioFolder().getChildFile (sample.getFileName());
    audioFolder().createDirectory();
    if (! copy.existsAsFile() && ! sample.copyFileTo (copy))
        copy = sample;

    newTransaction ("Add sampler track");
    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    auto created = edit_->getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {});
    auto* sampler = dynamic_cast<te::SamplerPlugin*> (created.get());
    if (sampler == nullptr)
    {
        edit_->deleteTrack (track.get());
        return nullptr;
    }
    track->pluginList.insertPlugin (created, 0, nullptr);

    const auto name = sample.getFileNameWithoutExtension();
    double seconds = 0.0;
    if (auto reader = std::unique_ptr<juce::AudioFormatReader> (engine_.getAudioFileFormatManager().readFormatManager.createReaderFor (copy)))
        seconds = reader->sampleRate > 0.0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
    // 길이를 주어야 소리가 난다 (0 이면 빈 구간)
    if (const auto error = seconds <= 0.0 ? juce::String::fromUTF8 ("읽을 수 없는 오디오 파일이에요.")
                                          : sampler->addSound (copy.getFullPathName(), name, 0.0, seconds, 0.0f);
        error.isNotEmpty())
    {
        lastImportError_ = error;
        edit_->deleteTrack (track.get());
        return nullptr;
    }
    sampler->setSoundParams (0, 60, 0, 127);
    // 짧은 소리(드럼·효과음)는 건반을 떼도 끝까지, 긴 소리는 누르는 동안만
    sampler->setSoundOpenEnded (0, seconds < 2.0);

    track->setName (name);
    track->setColour (trackPaletteColour (existing.size()));
    select (track.get(), nullptr);
    return track.get();
}

te::AudioTrack* Session::addAudioTrack (const juce::String& name)
{
    PD_PERF ("session.addAudioTrack");
    newTransaction ("Add audio track");
    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->setName (name.isNotEmpty() ? name : juce::String ("Audio"));
    track->setColour (trackPaletteColour (existing.size()));
    track->state.setProperty ("pocketdawAudio", true, &undoManager());
    select (track.get(), nullptr);
    return track.get();
}

te::AudioTrack* Session::addBuiltInTrack (const juce::String& id, const juce::String& name)
{
    PD_PERF ("session.addBuiltInTrack");
    auto* info = findBuiltIn (id);
    if (info == nullptr)
        return nullptr;

    auto* track = addPluginTrack (describe (*info));
    if (track != nullptr && name.isNotEmpty())
        track->setName (name);
    return track;
}

juce::StringArray Session::programNames (te::Plugin& p) const
{
    juce::StringArray names;
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
        for (int i = 0; i < ext->getNumPrograms(); ++i)
            names.add (ext->getProgramName (i));

    return names;
}

int Session::currentProgram (te::Plugin& p) const
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
        return ext->getCurrentProgram();

    return -1;
}

void Session::setProgram (te::Plugin& p, int index)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    if (ext == nullptr || ! juce::isPositiveAndBelow (index, ext->getNumPrograms()))
        return;

    ext->setCurrentProgram (index, true);
    p.state.removeProperty ("pdPresetName", nullptr); // 불러왔던 프리셋 파일 이름 (presets::loadedName) 대신 프로그램을 보인다
    edit_->markAsChanged();
}

juce::String Session::instrumentLabel (te::AudioTrack& track) const
{
    if (isStack (track))
        return "Stack";
    if (isAudioTrack (track))
        return "Audio";

    if (auto preset = presetOf (track); preset && synthOf (track) != nullptr)
        return presetName (*preset);

    if (auto* p = instrumentOf (track))
    {
        if (auto id = builtInIdOf (*p); id.isNotEmpty())
            return findBuiltIn (id)->name;

        return dynamic_cast<te::FourOscPlugin*> (p) != nullptr ? juce::String ("4OSC") : p->getName();
    }

    return "-";
}

te::FourOscPlugin* Session::synthOf (te::AudioTrack& track) const
{
    return track.pluginList.findFirstPluginOfType<te::FourOscPlugin>();
}

te::AudioTrack* Session::addInstrumentTrack (InstrumentPreset preset, const juce::String& name)
{
    PD_PERF ("session.addInstrumentTrack");
    newTransaction ("Add track");

    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->setName (name.isNotEmpty() ? name : presetName (preset));
    track->setColour (trackPaletteColour (existing.size()));
    applyPreset (*track, preset);
    select (track.get(), nullptr);
    return track.get();
}

void Session::deleteTrack (te::AudioTrack& track)
{
    if (isStack (track))
    {
        // 묶음 트랙을 지우면 묶음만 풀린다 (안의 트랙과 리전은 남는다)
        allPreviewNotesOff();
        const auto members = stackMembers (track).size();
        if (onRemoved)
            onRemoved (track.getName() + (members > 0 ? juce::String::fromUTF8 (" 묶음을 풀었어요 (안의 트랙은 그대로 있어요)")
                                                      : juce::String::fromUTF8 (" 묶음을 지웠어요")));
        dissolveStack (track);
        return;
    }

    newTransaction ("Delete track");
    allPreviewNotesOff();
    if (onRemoved)
        onRemoved (track.getName() + juce::String::fromUTF8 (" 트랙을 지웠어요"));

    const auto wasSelected = track.itemID == selectedTrackId_;
    edit_->deleteTrack (&track);

    if (wasSelected)
    {
        const auto remaining = tracks();
        selectedTrackId_ = remaining.isEmpty() ? te::EditItemID() : remaining.getFirst()->itemID;
        selectedClipId_ = {};
        routeMidiInputsToSelectedTrack();
        notifySelection();
    }
}

void Session::setTrackName (te::AudioTrack& t, const juce::String& name)
{
    if (name.trim().isEmpty() || name == t.getName())
        return;

    newTransaction ("Rename track");
    t.setName (name.trim());
}

void Session::setMute (te::AudioTrack& t, bool m)
{
    newTransaction ("Mute");
    t.setMute (m);
}

void Session::setSolo (te::AudioTrack& t, bool s)
{
    newTransaction ("Solo");
    t.setSolo (s);
}

void Session::setVolumeDb (te::AudioTrack& t, float db, bool startTransaction)
{
    // 오토메이션을 쓰는 중이면 그 쓰기 전체가 되돌리기 한 번이 되도록 새로 끊지 않는다
    if (startTransaction && ! isWritingAutomation (autoParam (t, AutoParam::volume)))
        newTransaction ("Volume");

    if (auto* vp = t.getVolumePlugin())
        vp->setVolumeDb (db);
}

//==============================================================================
static const juce::Identifier markersId { "PDMARKERS" }, markerId { "PDMARKER" }, markerBeatId { "beat" }, markerNameId { "name" };

/** 박 순서로 늘어놓은 마커 노드들 (저장은 넣은 순서 그대로) */
static std::vector<juce::ValueTree> sortedMarkers (const juce::ValueTree& editState)
{
    std::vector<juce::ValueTree> out;
    const auto list = editState.getChildWithName (markersId);
    for (int i = 0; i < list.getNumChildren(); ++i)
        out.push_back (list.getChild (i));
    std::stable_sort (out.begin(), out.end(), [] (const juce::ValueTree& a, const juce::ValueTree& b)
                      { return (double) a[markerBeatId] < (double) b[markerBeatId]; });
    return out;
}

std::vector<Session::Marker> Session::markers() const
{
    std::vector<Marker> out;
    for (auto& v : sortedMarkers (edit_->state))
        out.push_back ({ (double) v[markerBeatId], v[markerNameId].toString() });
    return out;
}

int Session::addMarker (double beat, const juce::String& name)
{
    newTransaction ("Add marker");
    auto* um = &undoManager();
    auto list = edit_->state.getOrCreateChildWithName (markersId, um);
    juce::ValueTree v (markerId);
    const auto at = juce::jmax (0.0, beat);
    v.setProperty (markerBeatId, at, nullptr);
    v.setProperty (markerNameId, name.isNotEmpty() ? name : juce::String::fromUTF8 ("마커 ") + juce::String (list.getNumChildren() + 1), nullptr);
    list.addChild (v, -1, um);
    edit_->markAsChanged();
    const auto sorted = sortedMarkers (edit_->state);
    for (int i = 0; i < (int) sorted.size(); ++i)
        if (sorted[(size_t) i] == v)
            return i;
    return -1;
}

void Session::renameMarker (int index, const juce::String& name)
{
    auto sorted = sortedMarkers (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) sorted.size()) || name.trim().isEmpty())
        return;
    newTransaction ("Rename marker");
    sorted[(size_t) index].setProperty (markerNameId, name.trim(), &undoManager());
    edit_->markAsChanged();
}

void Session::moveMarker (int index, double beat)
{
    auto sorted = sortedMarkers (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) sorted.size()))
        return;
    newTransaction ("Move marker");
    sorted[(size_t) index].setProperty (markerBeatId, juce::jmax (0.0, beat), &undoManager());
    edit_->markAsChanged();
}

void Session::removeMarker (int index)
{
    auto sorted = sortedMarkers (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) sorted.size()))
        return;
    newTransaction ("Remove marker");
    edit_->state.getChildWithName (markersId).removeChild (sorted[(size_t) index], &undoManager());
    edit_->markAsChanged();
}

bool Session::seekToMarker (int direction)
{
    const auto now = positionBeats();
    const auto all = markers();
    if (direction > 0)
    {
        for (auto& m : all)
            if (m.beat > now + 0.01)
            {
                seek (m.beat);
                return true;
            }
        return false;
    }
    for (auto it = all.rbegin(); it != all.rend(); ++it)
        if (it->beat < now - 0.01)
        {
            seek (it->beat);
            return true;
        }
    return false;
}

//==============================================================================
double Session::clipFadeInBeats (te::Clip& c) const
{
    if (auto* audio = dynamic_cast<te::AudioClipBase*> (&c))
    {
        const auto start = c.getPosition().getStart();
        return (edit_->tempoSequence.toBeats (start + audio->getFadeIn()) - edit_->tempoSequence.toBeats (start)).inBeats();
    }
    return 0.0;
}

double Session::clipFadeOutBeats (te::Clip& c) const
{
    if (auto* audio = dynamic_cast<te::AudioClipBase*> (&c))
    {
        const auto end = c.getPosition().getEnd();
        return (edit_->tempoSequence.toBeats (end) - edit_->tempoSequence.toBeats (end - audio->getFadeOut())).inBeats();
    }
    return 0.0;
}

void Session::setClipFades (te::Clip& c, double fadeInBeats, double fadeOutBeats, bool startTransaction)
{
    auto* audio = dynamic_cast<te::AudioClipBase*> (&c);
    if (audio == nullptr)
        return;

    if (startTransaction)
        newTransaction ("Fade");

    const auto length = clipLengthBeats (c);
    auto in = fadeInBeats < 0.0 ? clipFadeInBeats (c) : juce::jlimit (0.0, length, fadeInBeats);
    auto out = fadeOutBeats < 0.0 ? clipFadeOutBeats (c) : juce::jlimit (0.0, length, fadeOutBeats);
    // 둘이 겹치면 지금 고치는 쪽을 살리고 반대쪽을 줄인다
    if (in + out > length)
    {
        if (fadeInBeats >= 0.0 && fadeOutBeats < 0.0)
            out = length - in;
        else
            in = length - out;
    }

    const auto pos = c.getPosition();
    auto& ts = edit_->tempoSequence;
    const auto startBeat = ts.toBeats (pos.getStart()), endBeat = ts.toBeats (pos.getEnd());
    // 줄어드는 쪽을 먼저 넣는다 (Tracktion 이 둘의 합이 길이를 넘지 않게 스스로 자르므로)
    const auto fadeIn = ts.toTime (startBeat + te::BeatDuration::fromBeats (in)) - pos.getStart();
    const auto fadeOut = pos.getEnd() - ts.toTime (endBeat - te::BeatDuration::fromBeats (out));
    if (fadeOut < audio->getFadeOut())
    {
        audio->setFadeOut (fadeOut);
        audio->setFadeIn (fadeIn);
    }
    else
    {
        audio->setFadeIn (fadeIn);
        audio->setFadeOut (fadeOut);
    }
    edit_->markAsChanged();
}

//==============================================================================
static const juce::Identifier busId { "pdBus" };

juce::Array<te::AudioTrack*> Session::tracks() const
{
    auto all = te::getAudioTracks (*edit_);
    for (int i = all.size(); --i >= 0;)
        if (all[i]->state.hasProperty (busId))
            all.remove (i);
    return all;
}

struct BusSpec { const char* key; const char* name; const char* plugin; const char* wetParam; float wetValue; juce::uint32 colour; };
static const BusSpec& busSpec (Session::Bus b)
{
    // 리버브: 홀 리버브에서 원음을 0으로. 딜레이: 스테레오 딜레이를 효과음만(FX Mix 100%)으로.
    static const BusSpec specs[] = { { "reverb", "Reverb", "dragonfly-hall", "Dry Level", 0.0f, 0xff8fa3b8 },
                                     { "delay", "Delay", "mda-delay", "FX Mix", 1.0f, 0xffb89f8f } };
    return specs[(int) b];
}

static juce::String busKey (Session::Bus b)
{
    const auto n = (int) b;
    return n < Session::numBuses ? juce::String (busSpec (b).key) : "bus" + juce::String (n);
}

te::AudioTrack* Session::bus (Bus which) const
{
    const auto key = busKey (which);
    for (auto* t : te::getAudioTracks (*edit_))
        if (t->state[busId].toString() == key)
            return t;
    return nullptr;
}

std::optional<Session::Bus> Session::busOfTrack (te::AudioTrack& t) const
{
    if (! t.state.hasProperty (busId))
        return std::nullopt;
    const auto key = t.state[busId].toString();
    for (int n = 0; n < maxBuses; ++n)
        if (key == busKey ((Bus) n))
            return (Bus) n;
    return std::nullopt;
}

std::vector<std::pair<Session::Bus, te::AudioTrack*>> Session::busTracks() const
{
    // 트랙을 한 번만 훑는다 (전에는 버스 번호마다 다시 훑었고, 믹서가 1초에 30번 물었다)
    std::vector<std::pair<Bus, te::AudioTrack*>> out;
    for (auto* t : te::getAudioTracks (*edit_))
        if (const auto which = busOfTrack (*t))
            out.push_back ({ *which, t });
    std::stable_sort (out.begin(), out.end(), [] (const auto& a, const auto& b) { return (int) a.first < (int) b.first; });
    return out;
}

std::vector<Session::Bus> Session::buses() const
{
    std::vector<Bus> out;
    for (const auto& [which, track] : busTracks())
        if (out.empty() || out.back() != which)
            out.push_back (which);
    return out;
}

juce::String Session::busName (Bus which) const
{
    if (auto* t = bus (which))
        return t->getName();
    return (int) which < numBuses ? juce::String (busSpec (which).name) : "Bus " + juce::String ((int) which + 1);
}

void Session::setBusName (Bus which, const juce::String& name)
{
    if (auto* t = bus (which); t != nullptr && name.trim().isNotEmpty() && name.trim() != t->getName())
    {
        newTransaction ("Rename bus");
        t->setName (name.trim());
    }
}

std::optional<Session::Bus> Session::createBus (const juce::String& name)
{
    for (int n = numBuses; n < maxBuses; ++n)
    {
        if (bus ((Bus) n) != nullptr)
            continue;
        newTransaction ("New bus");
        if (ensureBus ((Bus) n) == nullptr)
            return std::nullopt;
        if (name.trim().isNotEmpty())
            bus ((Bus) n)->setName (name.trim());
        notifySelection();
        return (Bus) n;
    }
    return std::nullopt;
}

void Session::deleteBus (Bus which)
{
    auto* track = bus (which);
    if (track == nullptr)
        return;
    newTransaction ("Delete bus");
    for (auto* t : te::getAudioTracks (*edit_))
        if (auto* send = busSendPlugin (*t, which))
            send->deleteFromParent();
    edit_->deleteTrack (track);
    notifySelection();
}

te::Plugin* Session::busPlugin (Bus which) const
{
    if (auto* track = bus (which))
        for (auto* p : track->pluginList.getPlugins())
            if (dynamic_cast<te::ExternalPlugin*> (p) != nullptr)
                return p;
    return nullptr;
}

te::AudioTrack* Session::ensureBus (Bus which)
{
    if (auto* existing = bus (which))
        return existing;

    const auto user = (int) which >= numBuses;
    const auto& spec = busSpec (user ? Bus::reverb : which);
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, te::getAudioTracks (*edit_).getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->state.setProperty (busId, busKey (which), nullptr);
    track->setName (user ? "Bus " + juce::String ((int) which + 1) : juce::String (spec.name));
    track->setColour (user ? juce::Colour (0xff8fb8a3) : juce::Colour (spec.colour)); // 버스는 차분한 색 (트랙 색 팔레트와 구분)
    track->setSoloIsolate (true); // 다른 트랙을 솔로해도 버스는 같이 들린다

    if (auto ret = edit_->getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}))
    {
        if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (ret.get()))
            r->busNumber = (int) which;
        track->pluginList.insertPlugin (ret, 0, nullptr);
    }

    // 효과음만 내게 한다 (원음은 각 트랙에서 이미 나간다). 자유 버스는 비워 둔다 (사람이 이펙트를 넣는다)
    if (auto* info = user ? nullptr : findBuiltIn (spec.plugin))
        if (auto effect = createExternal (describe (*info)))
        {
            track->pluginList.insertPlugin (effect, 1, nullptr);
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (effect.get()))
                if (auto* instance = ext->getAudioPluginInstance())
                    for (auto* param : instance->getParameters())
                        if (param->getName (64) == spec.wetParam)
                            param->setValueNotifyingHost (spec.wetValue);
        }
    return track.get();
}

te::AuxSendPlugin* Session::busSendPlugin (te::AudioTrack& t, Bus which) const
{
    for (auto* p : t.pluginList.getPlugins())
        if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p); send != nullptr && send->getBusNumber() == (int) which)
            return send;
    return nullptr;
}

float Session::busSend (te::AudioTrack& t, Bus which) const
{
    if (auto* send = busSendPlugin (t, which))
    {
        const auto db = send->getGainDb();
        return db <= -60.0f ? 0.0f : juce::jlimit (0.0f, 1.0f, juce::Decibels::decibelsToGain (db));
    }
    return 0.0f;
}

void Session::setBusSend (te::AudioTrack& t, Bus which, float amount01, bool startTransaction)
{
    if (busOfTrack (t) || (int) which < 0 || (int) which >= maxBuses)
        return; // 버스에서 버스로는 보내지 않는다 (되먹임)
    const auto amount = juce::jlimit (0.0f, 1.0f, amount01);
    auto* send = busSendPlugin (t, which);
    if (send == nullptr && amount <= 0.001f)
        return; // 안 보내던 트랙을 0으로: 할 일 없음

    if (startTransaction && ! isWritingAutomation (send != nullptr ? send->gain.get() : nullptr))
        newTransaction ("Send");

    if (send == nullptr)
    {
        if (ensureBus (which) == nullptr)
            return;
        auto created = edit_->getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});
        send = dynamic_cast<te::AuxSendPlugin*> (created.get());
        if (send == nullptr)
            return;
        send->busNumber = (int) which;

        // 페이더 뒤에 둔다 (페이더를 내리면 보내는 양도 같이 줄고, 트랙을 얼려도 센드는 살아 있다)
        const auto plugins = t.pluginList.getPlugins();
        int index = plugins.size();
        for (int i = 0; i < plugins.size(); ++i)
            if (dynamic_cast<te::VolumeAndPanPlugin*> (plugins[i].get()) != nullptr)
                index = i + 1;
        t.pluginList.insertPlugin (created, index, nullptr);
    }

    send->setGainDb (amount <= 0.001f ? -100.0f : juce::Decibels::gainToDecibels (amount));
    edit_->markAsChanged();
}

float Session::busReturnDb (Bus which) const
{
    if (auto* track = bus (which))
        if (auto* vp = track->getVolumePlugin())
            return vp->getVolumeDb();
    return 0.0f;
}

void Session::setBusReturnDb (Bus which, float db, bool startTransaction)
{
    if (auto* track = bus (which))
        if (auto* vp = track->getVolumePlugin())
        {
            if (startTransaction)
                newTransaction ("Bus return");
            vp->setVolumeDb (juce::jlimit (-60.0f, 6.0f, db));
            edit_->markAsChanged();
        }
}

// 리버브는 이름으로도 (먼저 만든 API)
te::AudioTrack* Session::reverbBus() const { return bus (Bus::reverb); }
te::Plugin* Session::reverbBusPlugin() const { return busPlugin (Bus::reverb); }
float Session::reverbSend (te::AudioTrack& t) const { return busSend (t, Bus::reverb); }
void Session::setReverbSend (te::AudioTrack& t, float amount01, bool startTransaction) { setBusSend (t, Bus::reverb, amount01, startTransaction); }
float Session::reverbReturnDb() const { return busReturnDb (Bus::reverb); }
void Session::setReverbReturnDb (float db, bool startTransaction) { setBusReturnDb (Bus::reverb, db, startTransaction); }

//==============================================================================
te::AutomatableParameter* Session::autoParam (te::AudioTrack& t, AutoParam which) const
{
    if (auto* vp = t.getVolumePlugin())
        return which == AutoParam::volume ? vp->volParam.get() : vp->panParam.get();
    return nullptr;
}

std::vector<Session::AutoPoint> Session::automationFor (te::AutomatableParameter* p) const
{
    std::vector<AutoPoint> out;
    if (p != nullptr)
    {
        auto& curve = p->getCurve();
        for (int i = 0; i < curve.getNumPoints(); ++i)
            out.push_back ({ te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats(),
                             p->valueRange.convertTo0to1 (curve.getPointValue (i)), curve.getPointCurve (i) });
    }
    return out;
}

int Session::addAutomationPointFor (te::AutomatableParameter* p, double beat, float value01, bool startTransaction)
{
    if (p == nullptr)
        return -1;

    if (startTransaction)
        newTransaction ("Automation point");

    auto& curve = p->getCurve();
    auto* um = &undoManager();
    const auto value = p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, value01));
    const auto pos = te::EditPosition (te::BeatPosition::fromBeats (juce::jmax (0.0, beat)));

    // 첫 점: 곡 처음에 지금 값으로 닻을 하나 놓는다. 안 그러면 점 하나만으로 곡 전체가 그 값이 된다.
    if (curve.getNumPoints() == 0 && beat > 1.0e-6)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (0.0)), p->getCurrentValue(), 0.0f, um);

    const auto index = curve.addPoint (pos, value, 0.0f, um);
    p->updateStream();
    edit_->markAsChanged();
    return index;
}

int Session::moveAutomationPointFor (te::AutomatableParameter* p, int index, double beat, float value01, bool startTransaction)
{
    if (p == nullptr || ! juce::isPositiveAndBelow (index, p->getCurve().getNumPoints()))
        return -1;

    if (startTransaction)
        newTransaction ("Move automation point");

    auto& curve = p->getCurve();
    // 이웃 점 사이에서만 움직인다 (순서가 바뀌지 않게)
    const auto beatOf = [&] (int i) { return te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats(); };
    const auto lo = index > 0 ? beatOf (index - 1) : 0.0;
    const auto hi = index + 1 < curve.getNumPoints() ? beatOf (index + 1) : 1.0e9;
    const auto b = juce::jlimit (lo, juce::jmax (lo, hi), beat);
    const auto value = p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, value01));
    const auto moved = curve.movePoint (index, te::EditPosition (te::BeatPosition::fromBeats (b)), value, p->getValueRange(), false, &undoManager());
    p->updateStream();
    edit_->markAsChanged();
    return moved;
}

void Session::removeAutomationPointFor (te::AutomatableParameter* p, int index)
{
    if (p == nullptr || ! juce::isPositiveAndBelow (index, p->getCurve().getNumPoints()))
        return;

    newTransaction ("Remove automation point");
    p->getCurve().removePoint (index, &undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

void Session::clearAutomationFor (te::AutomatableParameter* p)
{
    if (p == nullptr || p->getCurve().getNumPoints() == 0)
        return;

    newTransaction ("Clear automation");
    p->getCurve().clear (&undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

void Session::writeAutomationRangeFor (te::AutomatableParameter* p, double from, double to, const std::vector<AutoPoint>& points, bool startTransaction)
{
    if (p == nullptr)
        return;
    if (startTransaction)
        newTransaction ("Draw automation");
    auto& curve = p->getCurve();
    auto* um = &undoManager();
    if (from > to)
        std::swap (from, to);
    if (curve.getNumPoints() == 0 && from > 1.0e-6)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (0.0)), p->getCurrentValue(), 0.0f, um);
    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        const auto b = te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats();
        if (b >= from - 1.0e-6 && b <= to + 1.0e-6)
            curve.removePoint (i, um);
    }
    for (const auto& pt : points)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (juce::jmax (0.0, pt.beat))),
                        p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, pt.value)), pt.curve, um);
    p->updateStream();
    edit_->markAsChanged();
}

void Session::setAutomationCurveFor (te::AutomatableParameter* p, int index, float c, bool startTransaction)
{
    if (p == nullptr || ! juce::isPositiveAndBelow (index, p->getCurve().getNumPoints()))
        return;
    if (startTransaction)
        newTransaction ("Bend automation");
    p->getCurve().setCurveValue (index, juce::jlimit (-1.0f, 1.0f, c), &undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

std::vector<int> Session::moveAutomationPointsFor (te::AutomatableParameter* p, const std::vector<int>& indices, double dBeats, float dValue, bool startTransaction)
{
    if (p == nullptr || indices.empty())
        return indices;
    if (startTransaction)
        newTransaction ("Move automation points");
    auto points = automationFor (p);
    std::vector<AutoPoint> moved;
    std::vector<bool> chosen (points.size(), false);
    for (auto i : indices)
        if (juce::isPositiveAndBelow (i, (int) points.size()))
            chosen[(size_t) i] = true;
    double lo = 1.0e12, hi = -1.0;
    for (size_t i = 0; i < points.size(); ++i)
        if (chosen[i])
        {
            lo = std::min (lo, points[i].beat);
            hi = std::max (hi, points[i].beat);
            auto q = points[i];
            q.beat = juce::jmax (0.0, q.beat + dBeats);
            q.value = juce::jlimit (0.0f, 1.0f, q.value + dValue);
            moved.push_back (q);
        }
    // 옮긴 점들이 지나가는 자리의 다른 점은 비킨다 (겹쳐 순서가 꼬이지 않게)
    const auto newLo = juce::jmax (0.0, lo + dBeats), newHi = juce::jmax (0.0, hi + dBeats);
    auto& curve = p->getCurve();
    auto* um = &undoManager();
    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        const auto b = te::toBeats (curve.getPointPosition (i), edit_->tempoSequence).inBeats();
        if (chosen[(size_t) i] || (b >= newLo - 1.0e-6 && b <= newHi + 1.0e-6 && ! (b >= lo - 1.0e-6 && b <= hi + 1.0e-6)))
            curve.removePoint (i, um);
    }
    std::vector<int> result;
    for (const auto& q : moved)
        curve.addPoint (te::EditPosition (te::BeatPosition::fromBeats (q.beat)), p->valueRange.convertFrom0to1 (q.value), q.curve, um);
    // 새 번호 찾기
    const auto now = automationFor (p);
    for (const auto& q : moved)
        for (int i = 0; i < (int) now.size(); ++i)
            if (std::abs (now[(size_t) i].beat - q.beat) < 1.0e-6 && std::abs (now[(size_t) i].value - q.value) < 1.0e-4f)
            {
                result.push_back (i);
                break;
            }
    p->updateStream();
    edit_->markAsChanged();
    return result;
}

void Session::removeAutomationPointsFor (te::AutomatableParameter* p, std::vector<int> indices)
{
    if (p == nullptr || indices.empty())
        return;
    newTransaction ("Remove automation points");
    std::sort (indices.rbegin(), indices.rend());
    for (auto i : indices)
        if (juce::isPositiveAndBelow (i, p->getCurve().getNumPoints()))
            p->getCurve().removePoint (i, &undoManager());
    p->updateStream();
    edit_->markAsChanged();
}

void Session::makeAutomationSteppedFor (te::AutomatableParameter* p, double from, double to)
{
    if (p == nullptr)
        return;
    const auto points = automationFor (p);
    std::vector<AutoPoint> out;
    for (size_t i = 0; i < points.size(); ++i)
    {
        if (points[i].beat < from - 1.0e-6 || points[i].beat > to + 1.0e-6)
            continue;
        if (i > 0 && points[i].beat - points[i - 1].beat > 2.0e-3 && std::abs (points[i].value - points[i - 1].value) > 1.0e-4f)
            out.push_back ({ points[i].beat - 1.0e-3, points[i - 1].value, 0.0f });
        out.push_back ({ points[i].beat, points[i].value, 0.0f });
    }
    writeAutomationRangeFor (p, from, to, out, true);
}

float Session::automationValueAtFor (te::AutomatableParameter* p, double beat) const
{
    if (p == nullptr)
        return 0.0f;

    // 점 사이는 직선으로 잇는다. (Tracktion 의 getValueAt 은 곡선의 시간 단위로 바꾸지 않고 숫자를 그대로 써서,
    // 박으로 물으면 틀린 값을 준다. 여기서 박 기준으로 직접 계산한다.)
    const auto points = automationFor (p);
    if (points.empty())
        return p->valueRange.convertTo0to1 (p->getCurrentValue());
    if (beat <= points.front().beat)
        return points.front().value;
    for (size_t i = 1; i < points.size(); ++i)
        if (beat <= points[i].beat)
        {
            const auto span = points[i].beat - points[i - 1].beat;
            const auto alpha = span > 1.0e-9 ? (float) ((beat - points[i - 1].beat) / span) : 1.0f;
            return points[i - 1].value + alpha * (points[i].value - points[i - 1].value);
        }
    return points.back().value;
}

juce::String Session::automationTextFor (te::AutomatableParameter* p, float value01) const
{
    if (p == nullptr)
        return {};
    const auto v = p->valueRange.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, value01));
    auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (p->getPlugin());
    if (vp == nullptr)
        return p->valueToString (v) + (p->getLabel().isNotEmpty() ? " " + p->getLabel() : juce::String()); // 플러그인 파라미터는 그 플러그인이 읽어 준다
    if (p == vp->volParam.get())
    {
        const auto db = te::volumeFaderPositionToDB (v);
        return db <= -99.0f ? juce::String ("-inf dB") : juce::String (db, 1) + " dB";
    }
    const auto pct = juce::roundToInt (v * 100.0f);
    return pct == 0 ? juce::String ("C") : (pct < 0 ? "L" + juce::String (-pct) : "R" + juce::String (pct));
}

//==============================================================================
// 오토메이션 실시간 쓰기
te::AutomatableParameter* Session::busSendParam (te::AudioTrack& t, Bus which) const
{
    if (auto* send = busSendPlugin (t, which))
        return send->gain.get();
    return nullptr;
}

/** 점들 사이를 직선으로 이은 값 (0..1). 점이 없으면 fallback. */
static float valueOnPoints (const std::vector<Session::AutoPoint>& points, double beat, float fallback)
{
    if (points.empty())
        return fallback;
    if (beat <= points.front().beat)
        return points.front().value;
    for (size_t i = 1; i < points.size(); ++i)
        if (beat <= points[i].beat)
        {
            const auto span = points[i].beat - points[i - 1].beat;
            const auto alpha = span > 1.0e-9 ? (float) ((beat - points[i - 1].beat) / span) : 1.0f;
            return points[i - 1].value + alpha * (points[i].value - points[i - 1].value);
        }
    return points.back().value;
}

/** (from, to] 안의 점을 지운다 (박 기준). */
static void removeCurvePointsBetween (te::AutomationCurve& curve, te::TempoSequence& ts, double fromExclusive, double toInclusive, juce::UndoManager* um)
{
    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        const auto beat = te::toBeats (curve.getPointPosition (i), ts).inBeats();
        if (beat <= fromExclusive + 1.0e-6)
            break; // 점은 시간 순서다
        if (beat <= toInclusive + 1.0e-6)
            curve.removePoint (i, um);
    }
}

static te::EditPosition beatPosition (double beat) { return te::EditPosition (te::BeatPosition::fromBeats (juce::jmax (0.0, beat))); }

void Session::setAutomationWriteMode (AutoWriteMode mode)
{
    if (mode == autoWriteMode_)
        return;
    if (mode == AutoWriteMode::read)
        finishAutomationWrites();
    autoWriteMode_ = mode;
}

bool Session::isWritingAutomation (const te::AutomatableParameter* p) const
{
    if (p != nullptr)
        for (const auto& w : autoWriters_)
            if (w.param.get() == p)
                return true;
    return false;
}

void Session::startAutoSegment (AutoWriter& w, double beat)
{
    auto& curve = w.param->getCurve();
    auto& ts = edit_->tempoSequence;
    auto* um = &undoManager();
    w.original = automationFor (w.param.get());
    // 이 자리의 지금까지 값으로 닻을 놓는다: 쓰기 시작한 자리 앞쪽 곡선이 달라지지 않게
    const auto before = valueOnPoints (w.original, beat, w.originalValue);
    removeCurvePointsBetween (curve, ts, beat - 2.0e-6, beat, um);
    curve.addPoint (beatPosition (beat), w.param->valueRange.convertFrom0to1 (before), 0.0f, um);
    w.lastBeat = beat;
    w.lastValue = before;
    w.holdPending = false;
}

void Session::closeAutoSegment (AutoWriter& w, double endBeat, bool returnToOriginal)
{
    auto& curve = w.param->getCurve();
    auto& ts = edit_->tempoSequence;
    auto* um = &undoManager();
    endBeat = juce::jmax (endBeat, w.lastBeat);

    // 마지막 값이 끝까지 이어진다
    removeCurvePointsBetween (curve, ts, w.lastBeat, endBeat, um);
    if (endBeat > w.lastBeat + 1.0e-6 || w.holdPending)
        curve.addPoint (beatPosition (endBeat), w.param->valueRange.convertFrom0to1 (w.lastValue), 0.0f, um);

    if (returnToOriginal)
    {
        // 짧은 경사(0.15초)를 두고 원래 곡선으로 돌아간다
        const auto back = endBeat + 0.15 * bpmAt (endBeat) / 60.0;
        const auto target = valueOnPoints (w.original, back, w.originalValue);
        removeCurvePointsBetween (curve, ts, endBeat, back, um);
        curve.addPoint (beatPosition (back), w.param->valueRange.convertFrom0to1 (target), 0.0f, um);
    }
    w.lastBeat = endBeat;
    w.holdPending = false;
}

void Session::writeAutoValue (AutoWriter& w, double now)
{
    auto& curve = w.param->getCurve();
    auto& ts = edit_->tempoSequence;
    auto* um = &undoManager();
    const auto value = w.param->valueRange.convertTo0to1 (w.param->getCurrentValue());

    // 재생 위치가 건너뛰었다 (루프가 돌았거나 다른 곳으로 옮겼다): 지금까지 쓴 구간을 마무리하고 새 자리에서 이어 쓴다
    if (now < w.lastBeat - 1.0e-3 || now > w.lastBeat + 8.0)
    {
        const auto wrapped = loopEnabled() && now < w.lastBeat && w.lastBeat <= loopEndBeat() + 1.0e-3 && now >= loopStartBeat() - 1.0e-3;
        closeAutoSegment (w, wrapped ? loopEndBeat() : w.lastBeat, true);
        startAutoSegment (w, wrapped ? loopStartBeat() : now);
    }

    removeCurvePointsBetween (curve, ts, w.lastBeat, now, um);
    if (std::abs (value - w.lastValue) > 1.0e-4f)
    {
        // 값이 바뀌었다: 직전까지는 옛 값이었다는 점 하나, 그리고 지금 값
        if (w.holdPending)
            curve.addPoint (beatPosition (w.lastBeat), w.param->valueRange.convertFrom0to1 (w.lastValue), 0.0f, um);
        curve.addPoint (beatPosition (now), w.param->valueRange.convertFrom0to1 (value), 0.0f, um);
        w.holdPending = false;
    }
    else if (now > w.lastBeat + 1.0e-9)
    {
        w.holdPending = true; // 같은 값이 이어지는 동안은 점을 찍지 않는다
    }
    w.lastBeat = now;
    w.lastValue = value;
}

void Session::beginParamGesture (te::AutomatableParameter* p)
{
    if (p == nullptr || autoWriteMode_ == AutoWriteMode::read || ! isPlaying())
        return;

    for (auto& w : autoWriters_)
        if (w.param.get() == p)
        {
            w.touching = true; // 래치로 이어 쓰던 것을 다시 잡았다
            return;
        }

    newTransaction ("Write automation");
    AutoWriter w;
    w.param = p;
    w.originalValue = p->valueRange.convertTo0to1 (p->getCurrentValue());
    autoWriters_.push_back (std::move (w));
    startAutoSegment (autoWriters_.back(), positionBeats());
    p->startRecordingStatus(); // 쓰는 동안에는 곡선이 손잡이를 끌고 가지 않는다
    edit_->markAsChanged();

    if (autoWriteTimer_.fn == nullptr)
        autoWriteTimer_.fn = [this] { automationWriteTick(); };
    autoWriteTimer_.startTimerHz (30);
}

void Session::endParamGesture (te::AutomatableParameter* p)
{
    for (size_t i = 0; i < autoWriters_.size(); ++i)
    {
        auto& w = autoWriters_[i];
        if (w.param.get() != p)
            continue;

        if (autoWriteMode_ != AutoWriteMode::touch)
        {
            w.touching = false; // 래치: 놓아도 그 값으로 계속 쓴다
            return;
        }
        // 터치: 놓는 순간까지 적고 원래 곡선으로 돌아간다
        if (isPlaying())
            writeAutoValue (w, positionBeats());
        closeAutoSegment (w, w.lastBeat, true);
        w.param->resetRecordingStatus();
        w.param->updateStream();
        autoWriters_.erase (autoWriters_.begin() + (std::ptrdiff_t) i);
        edit_->markAsChanged();
        break;
    }
    if (autoWriters_.empty())
        autoWriteTimer_.stopTimer();
}

void Session::automationWriteTick()
{
    if (autoWriters_.empty())
    {
        autoWriteTimer_.stopTimer();
        return;
    }
    if (! isPlaying())
    {
        finishAutomationWrites();
        return;
    }
    const auto now = positionBeats();
    for (auto& w : autoWriters_)
        writeAutoValue (w, now);
    edit_->markAsChanged();
}

void Session::finishAutomationWrites()
{
    autoWriteTimer_.stopTimer();
    if (autoWriters_.empty())
        return;

    const auto now = positionBeats();
    for (auto& w : autoWriters_)
    {
        // 멈춘 자리까지 (멈추면서 재생 위치가 뒤로 돌아갔으면 마지막으로 본 자리까지)
        const auto end = now >= w.lastBeat && now <= w.lastBeat + 8.0 ? now : w.lastBeat;
        // 터치는 언제나 원래로 돌아가고, 래치는 원래 곡선이 있었을 때만 (없었으면 그 값에 머문다)
        closeAutoSegment (w, end, autoWriteMode_ == AutoWriteMode::touch || ! w.original.empty());
        w.param->resetRecordingStatus();
        w.param->updateStream();
    }
    autoWriters_.clear();
    edit_->markAsChanged();
}

/** 플러그인 하나의 모든 파라미터에 귀를 대고, 그 플러그인 화면에서 손잡이를 잡고 놓는 것을 Session 에 알린다. */
struct Session::GestureWatch : te::AutomatableParameter::Listener
{
    GestureWatch (Session& s, te::Plugin& p) : session (s), plugin (&p)
    {
        for (auto* param : p.getAutomatableParameters())
            if (param != nullptr)
            {
                params.add (param);
                param->addListener (this);
            }
    }
    ~GestureWatch() override
    {
        for (auto* param : params)
            param->removeListener (this);
    }
    void curveHasChanged (te::AutomatableParameter&) override {}
    void parameterChangeGestureBegin (te::AutomatableParameter& p) override { session.beginParamGesture (&p); }
    void parameterChangeGestureEnd (te::AutomatableParameter& p) override { session.endParamGesture (&p); }

    Session& session;
    te::Plugin::Ptr plugin;
    juce::ReferenceCountedArray<te::AutomatableParameter> params;
    int users = 1;
};

void Session::watchPluginGestures (te::Plugin& plugin)
{
    for (auto& w : gestureWatches_)
        if (w->plugin.get() == &plugin)
        {
            ++w->users;
            return;
        }
    gestureWatches_.push_back (std::make_unique<GestureWatch> (*this, plugin));
}

void Session::unwatchPluginGestures (te::Plugin& plugin)
{
    for (size_t i = 0; i < gestureWatches_.size(); ++i)
        if (gestureWatches_[i]->plugin.get() == &plugin)
        {
            if (--gestureWatches_[i]->users <= 0)
                gestureWatches_.erase (gestureWatches_.begin() + (std::ptrdiff_t) i);
            return;
        }
}

// 음량·팬은 이름으로도 부를 수 있게 (트랙에서 파라미터를 찾아 위 함수로 넘긴다)
std::vector<Session::AutoPoint> Session::automation (te::AudioTrack& t, AutoParam which) const { return automationFor (autoParam (t, which)); }
int Session::addAutomationPoint (te::AudioTrack& t, AutoParam which, double beat, float value01, bool startTransaction) { return addAutomationPointFor (autoParam (t, which), beat, value01, startTransaction); }
int Session::moveAutomationPoint (te::AudioTrack& t, AutoParam which, int index, double beat, float value01, bool startTransaction) { return moveAutomationPointFor (autoParam (t, which), index, beat, value01, startTransaction); }
void Session::removeAutomationPoint (te::AudioTrack& t, AutoParam which, int index) { removeAutomationPointFor (autoParam (t, which), index); }
void Session::clearAutomation (te::AudioTrack& t, AutoParam which) { clearAutomationFor (autoParam (t, which)); }
float Session::automationValueAt (te::AudioTrack& t, AutoParam which, double beat) const { return automationValueAtFor (autoParam (t, which), beat); }
juce::String Session::automationText (te::AudioTrack& t, AutoParam which, float value01) const { return automationTextFor (autoParam (t, which), value01); }

/** 이 트랙에서 오토메이션할 수 있는 것들: 음량·팬, 그다음 악기와 이펙트의 파라미터. */
std::vector<Session::AutoTarget> Session::automationTargets (te::AudioTrack& t) const
{
    std::vector<AutoTarget> out;
    if (auto* vp = t.getVolumePlugin())
    {
        out.push_back ({ juce::String::fromUTF8 ("음량"), {}, vp->volParam.get() });
        out.push_back ({ juce::String::fromUTF8 ("팬"), {}, vp->panParam.get() });
    }
    // 센드 (한 번이라도 보낸 적이 있는 버스만: 센드 플러그인이 그때 생긴다)
    if (auto* param = busSendParam (t, Bus::reverb))
        out.push_back ({ juce::String::fromUTF8 ("리버브 센드"), juce::String::fromUTF8 ("센드"), param });
    if (auto* param = busSendParam (t, Bus::delay))
        out.push_back ({ juce::String::fromUTF8 ("딜레이 센드"), juce::String::fromUTF8 ("센드"), param });
    for (auto* plugin : t.pluginList.getPlugins())
    {
        if (isChannelPlugin (plugin))
            continue;
        int count = 0;
        for (auto* param : plugin->getAutomatableParameters())
        {
            if (param == nullptr || param->getParameterName().isEmpty())
                continue;
            out.push_back ({ param->getParameterName(), plugin->getName(), param });
            if (++count >= 64) // 파라미터가 수백 개인 신스도 있다: 메뉴가 감당할 만큼만
                break;
        }
    }
    return out;
}

void Session::setPan (te::AudioTrack& t, float p, bool startTransaction)
{
    if (startTransaction && ! isWritingAutomation (autoParam (t, AutoParam::pan)))
        newTransaction ("Pan");

    if (auto* vp = t.getVolumePlugin())
        vp->setPan (p);
}

float Session::volumeDb (te::AudioTrack& t) const
{
    auto* vp = t.getVolumePlugin();
    return vp != nullptr ? vp->getVolumeDb() : 0.0f;
}

float Session::pan (te::AudioTrack& t) const
{
    auto* vp = t.getVolumePlugin();
    return vp != nullptr ? vp->getPan() : 0.0f;
}

//==============================================================================
te::Plugin* Session::instrumentOf (te::AudioTrack& t) const
{
    for (auto* p : t.pluginList.getPlugins())
        if (p->isSynth())
            return p;

    return nullptr;
}

static bool isChannelPlugin (te::Plugin* p)
{
    // 얼리기 지점(FreezePointPlugin)도 사용자에게 보이는 이펙트가 아니다
    return dynamic_cast<te::VolumeAndPanPlugin*> (p) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr
        || dynamic_cast<te::FreezePointPlugin*> (p) != nullptr || dynamic_cast<MetronomePlugin*> (p) != nullptr
        || dynamic_cast<te::AuxSendPlugin*> (p) != nullptr || dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr // 센드·리턴은 믹서가 다룬다
        || dynamic_cast<InputMonitorPlugin*> (p) != nullptr; // 입력 모니터는 트랙 헤더의 단추로 켜고 끈다
}

//==============================================================================
static const juce::Identifier autoFrozenId { "pdAutoFrozen" };

juce::File Session::freezeFolder() const
{
    // 프로젝트 파일 이름으로 (이름을 바꾸면 같이 옮기고, 지우면 같이 지운다)
    return folder_.getChildFile (".freeze").getChildFile (file_.getFileNameWithoutExtension());
}

/** 엔진은 얼린 파일을 자기 임시 폴더(앱을 닫으면 지움)에서 찾고, 불러오는 순간 없으면 녹여 버린다.
    그래서 프로젝트 쪽(.freeze/<이름>)에 사본을 두고, 프로젝트를 열기 전에 엔진이 찾을 자리로 되돌려 둔다. */
te::ProjectItemID Session::stableEditId (const juce::File& editFile)
{
    const auto hash = (juce::uint32) editFile.getFullPathName().hashCode();
    return te::ProjectItemID ("0/" + juce::String::toHexString ((int) (hash & 0x7fffffff)));
}

void Session::restoreFreezeFiles (const juce::File& editFile, const te::ProjectItemRef& ref)
{
    const auto store = folder_.getChildFile (".freeze").getChildFile (editFile.getFileNameWithoutExtension());
    if (! store.isDirectory())
        return;

    const auto target = engine_.getTemporaryFileManager().getTempDirectory().getChildFile ("edit_" + ref.toIDForFilename());
    target.createDirectory();
    for (auto& f : store.findChildFiles (juce::File::findFiles, false, "*.freeze"))
        if (const auto dest = target.getChildFile (f.getFileName()); ! dest.existsAsFile())
            f.copyFileTo (dest);
}

void Session::prepareFreezeFolder()
{
    for (auto* t : tracks())
        if (t->isFrozen (te::Track::individualFreeze) && ! te::TemporaryFileManager::getFreezeFileForTrack (*t).existsAsFile())
        {
            t->unfreeze (te::Track::individualFreeze); // 파일을 잃었으면 녹인다 (소리가 비지 않게)
            t->state.removeProperty (autoFrozenId, nullptr);
        }
}

bool Session::isTrackFrozen (te::AudioTrack& t) const { return t.isFrozen (te::Track::individualFreeze); }
bool Session::isAutoFrozen (te::AudioTrack& t) const { return isTrackFrozen (t) && (bool) t.state.getProperty (autoFrozenId, false); }

juce::Result Session::setTrackFrozen (te::AudioTrack& t, bool frozen, bool automatic)
{
    if (frozen == isTrackFrozen (t))
        return juce::Result::ok();

    if (frozen)
    {
        if (inputMonitorTrack() == &t)
            setInputMonitor (nullptr); // 얼리면 이펙트를 거치지 않으니 입력 듣기는 끈다
        if (isPlaying() || recording_)
            edit_->getTransport().stop (false, true);
        allPreviewNotesOff();
        freezeFolder().createDirectory();
        const auto r = t.setFrozen (true, te::Track::individualFreeze);
        if (r.failed())
            return r;
        // 프로젝트 쪽에 사본 (다음에 열 때 다시 렌더하지 않게)
        const auto rendered = te::TemporaryFileManager::getFreezeFileForTrack (t);
        rendered.copyFileTo (freezeFolder().getChildFile (rendered.getFileName()));
        if (automatic)
            t.state.setProperty (autoFrozenId, true, nullptr);
    }
    else
    {
        t.unfreeze (te::Track::individualFreeze);
        const auto rendered = te::TemporaryFileManager::getFreezeFileForTrack (t);
        freezeFolder().getChildFile (rendered.getFileName()).deleteFile();
        rendered.deleteFile();
        t.state.removeProperty (autoFrozenId, nullptr);
    }

    edit_->getTransport().ensureContextAllocated();
    return juce::Result::ok();
}

//==============================================================================
// 뒤에서 얼리기

namespace
{
    // AudioTrack은 자기 상태 트리의 리스너다 (보호된 부모). frozenIndividually를 바꾸면 그 자리에서 렌더를 시작하므로,
    // 이미 렌더한 파일을 끼울 때는 이 리스너만 빼고 알린다 (캐시 값·재생 그래프 쪽은 그대로 알림을 받는다).
    struct TrackListenerAccess : te::AudioTrack
    {
        static juce::ValueTree::Listener* of (te::AudioTrack& t) { return &t; }
    };

    juce::int64 trackFingerprint (te::AudioTrack& t)
    {
        // 플러그인의 지금 상태를 트리에 담은 뒤 비교한다 (렌더 시작·끝 둘 다 같은 방법으로)
        for (auto* p : t.pluginList.getPlugins())
            p->flushPluginStateToValueTree();
        return t.state.toXmlString().hashCode64();
    }
}

struct Session::FreezeJob
{
    te::EditItemID trackId;
    bool automatic = false;
    int attempt = 0;
    juce::int64 fingerprint = 0;
    juce::File output;
    std::unique_ptr<te::Edit> renderEdit;
    std::shared_ptr<te::EditRenderer::Handle> handle;
    std::atomic<bool> finished { false }, ok { false };
    juce::String error;
    juce::CriticalSection lock;
};

juce::Result Session::startFreeze (te::AudioTrack& t, bool automatic, int attempt)
{
    PD_PERF ("session.startFreeze");
    if (isTrackFrozen (t) || isFreezing (t))
        return juce::Result::ok();
    if (inputMonitorTrack() == &t)
    {
        if (automatic)
            return juce::Result::fail (juce::String::fromUTF8 ("입력을 듣고 있는 트랙은 얼리지 않아요"));
        setInputMonitor (nullptr);
    }
    if (t.getOutput().getDestinationTrack() != nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("다른 트랙으로 보내는 트랙은 얼릴 수 없어요"));
    if (t.getClips().isEmpty())
        return juce::Result::fail (juce::String::fromUTF8 ("얼릴 클립이 없어요"));

    // 지금 플러그인 상태를 트리에 담아 복사한다 (트랙 하나 + 마스터만 남겨 가볍게)
    edit_->flushState();
    auto copy = edit_->state.createCopy();
    const auto id = t.itemID;
    for (int i = copy.getNumChildren(); --i >= 0;)
    {
        auto child = copy.getChild (i);
        if (child.hasType (te::IDs::TRACK) || child.hasType (te::IDs::FOLDERTRACK))
        {
            if (te::EditItemID::fromID (child) != id)
                copy.removeChild (i, nullptr);
            else
                child.removeProperty (te::IDs::playSlotClips, nullptr); // 얼리는 것은 편곡의 소리 (Loop Grid 칸을 틀고 있어도)
        }
    }
    auto masterPlugins = copy.getChildWithName (te::IDs::MASTERPLUGINS);
    if (masterPlugins.isValid())
        masterPlugins.removeAllChildren (nullptr);

    // 그 트랙: 소리 나게(뮤트·솔로 풀기), 볼륨·팬부터 뒤는 끄기 (얼린 뒤에도 그것들은 살아서 돈다 = Tracktion의 기본 얼림 지점과 같다)
    for (int i = 0; i < copy.getNumChildren(); ++i)
    {
        auto track = copy.getChild (i);
        if (! track.hasType (te::IDs::TRACK))
            continue;
        track.setProperty (te::IDs::mute, false, nullptr);
        track.setProperty (te::IDs::solo, false, nullptr);
        bool afterFader = false;
        for (int p = 0; p < track.getNumChildren(); ++p)
        {
            auto plugin = track.getChild (p);
            if (! plugin.hasType (te::IDs::PLUGIN))
                continue;
            if (plugin[te::IDs::type].toString() == te::VolumeAndPanPlugin::xmlTypeName)
                afterFader = true;
            if (afterFader)
                plugin.setProperty (te::IDs::enabled, false, nullptr);
        }
    }

    auto job = std::make_unique<FreezeJob>();
    job->trackId = id;
    job->automatic = automatic;
    job->attempt = attempt;
    job->fingerprint = trackFingerprint (t);
    freezeFolder().createDirectory();
    job->output = freezeFolder().getChildFile (".rendering-" + id.toString() + ".wav");
    job->output.deleteFile();

    const auto file = file_;
    job->renderEdit = te::Edit::createEdit (te::Edit::Options { engine_, copy, te::ProjectItemRef (te::ProjectItemID::createNewID (te::ProjectID (0))),
                                                                te::Edit::forRendering, nullptr, 0, [file] { return file; } });
    if (job->renderEdit == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("얼릴 복사본을 만들지 못했어요"));
    auto* renderTrack = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*job->renderEdit, id));
    if (renderTrack == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("얼릴 트랙을 찾지 못했어요"));

    auto& dm = engine_.getDeviceManager();
    te::Renderer::Parameters r (*job->renderEdit);
    juce::BigInteger tracks;
    tracks.setBit (renderTrack->getIndexInEditTrackList());
    r.tracksToDo = tracks;
    r.destFile = job->output;
    r.audioFormat = engine_.getAudioFileFormatManager().getFrozenFileFormat();
    r.blockSizeForAudio = juce::jmax (256, dm.getBlockSize());
    r.sampleRateForAudio = dm.getSampleRate();
    r.time = { {}, renderTrack->getLengthIncludingInputTracks() };
    juce::Array<te::EditItemID> ids { id };
    r.endAllowance = te::RenderOptions::findEndAllowance (*job->renderEdit, &ids, nullptr);
    r.canRenderInMono = true;
    r.mustRenderInMono = false;
    r.usePlugins = true;
    r.useMasterPlugins = false;

    auto* raw = job.get();
    job->handle = te::EditRenderer::render (r, [raw] (tl::expected<juce::File, std::string> result)
    {
        // 렌더 스레드에서 불린다: 표시만 하고 마무리는 메시지 스레드(pollFreezeJobs)에서
        const juce::ScopedLock sl (raw->lock);
        raw->ok = result.has_value();
        if (! result.has_value())
            raw->error = juce::String (result.error());
        raw->finished = true;
    });

    freezeJobs_[id] = std::move (job);
    return juce::Result::ok();
}

bool Session::isFreezing (te::AudioTrack& t) const { return freezeJobs_.count (t.itemID) > 0; }

float Session::freezeProgress (te::AudioTrack& t) const
{
    const auto it = freezeJobs_.find (t.itemID);
    if (it == freezeJobs_.end())
        return -1.0f;
    return it->second->finished ? 1.0f : (it->second->handle != nullptr ? it->second->handle->getProgress() : 0.0f);
}

void Session::cancelFreeze (te::AudioTrack& t)
{
    const auto it = freezeJobs_.find (t.itemID);
    if (it == freezeJobs_.end())
        return;
    auto job = std::move (it->second);
    freezeJobs_.erase (it);
    if (job->handle != nullptr)
        job->handle->cancel();
    job->handle.reset();     // 렌더 스레드가 끝날 때까지 기다린다
    job->renderEdit.reset(); // 메시지 스레드에서 치운다
    job->output.deleteFile();
}

void Session::cancelAllFreezeJobs()
{
    for (auto* t : edit_ != nullptr ? tracks() : juce::Array<te::AudioTrack*>())
        cancelFreeze (*t);
    for (auto& [id, job] : freezeJobs_)
    {
        if (job->handle != nullptr)
            job->handle->cancel();
        job->handle.reset();
        job->renderEdit.reset();
        job->output.deleteFile();
    }
    freezeJobs_.clear();
}

int Session::pollFreezeJobs()
{
    int done = 0;
    for (auto it = freezeJobs_.begin(); it != freezeJobs_.end();)
    {
        auto& job = *it->second;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, job.trackId));

        // 자동으로 얼리던 트랙을 사용자가 고르면 그만둔다 (지금 만지는 트랙이다)
        const auto abandon = t == nullptr || (job.automatic && job.trackId == selectedTrackId_);
        if (! abandon && ! job.finished)
        {
            ++it;
            continue;
        }

        auto owned = std::move (it->second);
        it = freezeJobs_.erase (it);
        owned->handle.reset();
        owned->renderEdit.reset();
        ++done;

        const auto skipForAWhile = [this, &owned]
        {
            if (owned->automatic)
                autoFreezeSkipUntilMs_[owned->trackId] = juce::Time::getMillisecondCounterHiRes() + 600000.0;
        };
        if (abandon)
        {
            owned->output.deleteFile();
            skipForAWhile();
            continue;
        }

        // 렌더하는 동안 트랙이 바뀌었으면 그 파일은 버린다 (손으로 얼린 것은 바뀐 상태로 다시 얼린다)
        if (owned->ok && trackFingerprint (*t) != owned->fingerprint)
        {
            owned->output.deleteFile();
            skipForAWhile();
            if (! owned->automatic && owned->attempt < 2)
                startFreeze (*t, false, owned->attempt + 1);
            else if (! owned->automatic && onFreezeFinished)
                onFreezeFinished (*t, false, juce::String::fromUTF8 ("트랙이 계속 바뀌어서 얼리지 못했어요"));
            continue;
        }

        const auto ok = owned->ok && adoptFreezeFile (*t, owned->output, owned->automatic);
        owned->output.deleteFile();
        if (! ok)
            skipForAWhile();
        if (onFreezeFinished)
            onFreezeFinished (*t, ok, ok ? juce::String() : (owned->error.isNotEmpty() ? owned->error : juce::String::fromUTF8 ("얼리지 못했어요")));
    }
    return done;
}

bool Session::adoptFreezeFile (te::AudioTrack& t, const juce::File& rendered, bool automatic)
{
    if (! rendered.existsAsFile() || rendered.getSize() == 0)
        return false;

    const auto freezeFile = te::TemporaryFileManager::getFreezeFileForTrack (t);
    freezeFile.getParentDirectory().createDirectory();
    freezeFile.deleteFile();
    if (! rendered.copyFileTo (freezeFile))
        return false;
    freezeFile.copyFileTo (freezeFolder().getChildFile (freezeFile.getFileName()));

    // 얼림 지점(FreezePoint)을 볼륨·팬 바로 앞에 둔다. Tracktion은 얼린 트랙에 얼림 지점이 없으면 바로 녹여 버린다.
    int fader = -1;
    for (int i = 0; i < t.pluginList.size(); ++i)
        if (dynamic_cast<te::VolumeAndPanPlugin*> (t.pluginList[i]) != nullptr)
        {
            fader = i;
            break;
        }
    if (t.pluginList.getPluginsOfType<te::FreezePointPlugin>().isEmpty())
        t.pluginList.insertPlugin (te::FreezePointPlugin::create(), fader >= 0 ? fader : t.pluginList.size());

    // 얼림 지점 앞의 플러그인(악기·이펙트)은 쉬게 하고, 트랙은 얼었다고 표시한다 (다시 렌더하지 않게 트랙 리스너만 빼고)
    for (auto* p : t.pluginList.getPlugins())
    {
        if (dynamic_cast<te::FreezePointPlugin*> (p) != nullptr)
            break;
        p->setFrozen (true);
    }
    t.state.setPropertyExcludingListener (TrackListenerAccess::of (t), te::IDs::frozenIndividually, true, nullptr);
    if (automatic)
        t.state.setProperty (autoFrozenId, true, nullptr);
    t.changed();
    edit_->restartPlayback();
    return isTrackFrozen (t);
}

double Session::measuredTrackCpu (te::AudioTrack& t) const
{
    const auto it = trackCpu_.find (t.itemID);
    return it != trackCpu_.end() ? it->second : 0.0;
}

void Session::setMeasuredTrackCpuForTesting (te::AudioTrack& t, double cpu) { trackCpu_[t.itemID] = cpu; }

void Session::ageTimersForTesting (double seconds)
{
    const auto past = juce::Time::getMillisecondCounterHiRes() - seconds * 1000.0;
    stoppedSinceMs_ = lastEditChangeMs_ = past;
    lastAutoFreezeMs_ = 0.0;
}

void Session::sampleTrackCpu()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();

    // 되돌리기 기록이 늘면 프로젝트를 고친 것
    const auto units = edit_->getUndoManager().getNumberOfUnitsTakenUpByStoredCommands();
    if (units != lastUndoUnits_)
    {
        lastUndoUnits_ = units;
        lastEditChangeMs_ = now;
    }

    if (! isPlaying())
    {
        if (stoppedSinceMs_ <= 0.0)
            stoppedSinceMs_ = now;
        return;
    }
    stoppedSinceMs_ = 0.0;

    for (auto* t : tracks())
    {
        if (isTrackFrozen (*t))
            continue;
        double cpu = 0.0;
        for (auto* p : t->pluginList.getPlugins())
            cpu += p->getCpuUsage();
        auto& slot = trackCpu_[t->itemID];
        slot = juce::jmax (cpu, slot * 0.98); // 가장 높았던 값을 기억하되 천천히 잊는다
    }
}

te::AudioTrack* Session::autoFreezeTick (double userIdleSeconds, const AutoFreezeRules& rules)
{
    if (! autoFreeze_ || isPlaying() || recording_ || edit_ == nullptr || ! freezeJobs_.empty())
        return nullptr; // 한 번에 하나씩 (뒤에서 얼리는 중이면 기다린다)

    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto secondsSince = [now] (double ms) { return ms <= 0.0 ? 0.0 : (now - ms) / 1000.0; };
    if (userIdleSeconds < rules.idleSeconds || secondsSince (stoppedSinceMs_) < rules.stoppedSeconds
        || secondsSince (lastEditChangeMs_) < rules.unchangedSeconds
        || (lastAutoFreezeMs_ > 0.0 && secondsSince (lastAutoFreezeMs_) < 10.0))
        return nullptr;

    // 가장 무거운 트랙 하나 (고른 트랙·이미 얼린 트랙·입력을 듣고 있는 트랙·렌더가 오래 걸릴 트랙은 빼고)
    te::AudioTrack* best = nullptr;
    double bestCpu = 0.0;
    auto* monitored = inputMonitorTrack();
    for (auto* t : tracks())
    {
        if (t->itemID == selectedTrackId_ || t == monitored || isTrackFrozen (*t) || isFreezing (*t) || t->getClips().isEmpty())
            continue;
        if (const auto skip = autoFreezeSkipUntilMs_.find (t->itemID); skip != autoFreezeSkipUntilMs_.end() && now < skip->second)
            continue;
        auto cpu = measuredTrackCpu (*t);
        // Wine(Box64) 플러그인은 다른 프로세스에서 돌아 여기 CPU 로 잡히지 않지만 가장 무겁다: 먼저 얼린다
        for (auto* plugin : t->pluginList)
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
                if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()); bridged != nullptr && bridged->isPipelined())
                    cpu = juce::jmax (cpu, 0.6);
        const auto length = t->getLengthIncludingInputTracks().inSeconds();
        const auto estimate = length * juce::jmax (cpu, 0.02) * 1.5 + 0.5;
        if (cpu >= rules.minCpu && estimate <= rules.maxRenderSeconds && cpu > bestCpu)
        {
            best = t;
            bestCpu = cpu;
        }
    }

    if (best == nullptr)
        return nullptr;

    lastAutoFreezeMs_ = now;
    return startFreeze (*best, true).wasOk() ? best : nullptr;
}

juce::Array<te::Plugin*> Session::effectsOf (te::AudioTrack& t) const
{
    juce::Array<te::Plugin*> result;
    for (auto* p : t.pluginList.getPlugins())
        if (! p->isSynth() && ! isChannelPlugin (p))
            result.add (p);

    return result;
}

void Session::copyChannelStrip (te::AudioTrack& t)
{
    stripCopy_ = {};
    if (auto* inst = instrumentOf (t))
    {
        inst->flushPluginStateToValueTree();
        stripCopy_.instrument = inst->state.createCopy();
    }
    for (auto* p : effectsOf (t))
    {
        p->flushPluginStateToValueTree();
        stripCopy_.effects.push_back (p->state.createCopy());
    }
    stripCopy_.from = t.getName();
}

bool Session::pasteChannelStrip (te::AudioTrack& t, bool withInstrument)
{
    if (! hasChannelStripCopy() || edit_ == nullptr)
        return false;
    withInstrument = withInstrument && stripCopy_.instrument.isValid() && ! isAudioTrack (t);
    bool ok = true;
    batch ("Paste channel strip", [&]
    {
        for (auto* p : effectsOf (t))
            p->deleteFromParent();
        if (withInstrument)
        {
            if (auto* old = instrumentOf (t))
                old->deleteFromParent();
            auto v = stripCopy_.instrument.createCopy();
            te::EditItemID::remapIDs (v, nullptr, *edit_);
            ok = t.pluginList.insertPlugin (v, 0) != nullptr && ok;
        }
        for (const auto& source : stripCopy_.effects)
        {
            const auto plugins = t.pluginList.getPlugins();
            int index = plugins.size();
            for (int i = 0; i < plugins.size(); ++i)
                if (isChannelPlugin (plugins[i].get()))
                {
                    index = i;
                    break;
                }
            auto v = source.createCopy();
            te::EditItemID::remapIDs (v, nullptr, *edit_);
            ok = t.pluginList.insertPlugin (v, index) != nullptr && ok;
        }
    });
    edit_->restartPlayback();
    return ok;
}

te::Plugin* Session::addEffect (te::AudioTrack& t, const juce::String& type)
{
    auto plugin = edit_->getPluginCache().createNewPlugin (type, {});
    if (plugin == nullptr)
        return nullptr;

    newTransaction ("Add effect");

    // 볼륨·팬 플러그인 바로 앞에 넣는다.
    const auto plugins = t.pluginList.getPlugins();
    int index = plugins.size();
    for (int i = 0; i < plugins.size(); ++i)
    {
        if (isChannelPlugin (plugins[i].get()))
        {
            index = i;
            break;
        }
    }

    t.pluginList.insertPlugin (plugin, index, nullptr);
    return plugin.get();
}

void Session::removePlugin (te::Plugin& p)
{
    newTransaction ("Remove plug-in");
    const auto name = p.getName();
    p.deleteFromParent();
    if (onRemoved)
        onRemoved (name + juce::String::fromUTF8 (" 플러그인을 뺐어요"));
}

void Session::movePlugin (te::Plugin& p, int delta)
{
    auto* track = dynamic_cast<te::AudioTrack*> (p.getOwnerTrack());
    if (track == nullptr || delta == 0)
        return;

    const auto effects = effectsOf (*track);
    const auto from = effects.indexOf (&p);
    const auto to = from + delta;
    if (from < 0 || ! juce::isPositiveAndBelow (to, effects.size()))
        return;

    newTransaction ("Move plug-in");

    // 이펙트들끼리만 자리를 바꾼다 (ValueTree에서 직접 옮겨 상태를 그대로 유지).
    auto parent = p.state.getParent();
    const auto targetIndex = parent.indexOf (effects[to]->state);
    parent.moveChild (parent.indexOf (p.state), targetIndex, &undoManager());
}

void Session::setPluginEnabled (te::Plugin& p, bool enabled)
{
    newTransaction ("Bypass");
    p.setEnabled (enabled);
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

bool Session::undo()
{
    // 리전 파라미터는 재생 그래프를 다시 만들어야 들린다
    const auto rebuild = undoManager().getUndoDescription() == regionParamsTransaction || undoManager().getUndoDescription() == trackParamsTransaction;
    const auto ok = undoManager().undo();
    if (ok)
        syncParametersFromState (*edit_);
    if (ok && rebuild)
        edit_->restartPlayback();
    return ok;
}

bool Session::redo()
{
    const auto rebuild = undoManager().getRedoDescription() == regionParamsTransaction || undoManager().getRedoDescription() == trackParamsTransaction;
    const auto ok = undoManager().redo();
    if (ok)
        syncParametersFromState (*edit_);
    if (ok && rebuild)
        edit_->restartPlayback();
    return ok;
}

void Session::newTransaction (const char* name)
{
    if (batchDepth_ == 0)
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

te::Clip* Session::splitClip (te::Clip& clip, double beat)
{
    const auto start = clipStartBeat (clip);
    const auto end = start + clipLengthBeats (clip);
    if (beat <= start + 1.0e-6 || beat >= end - 1.0e-6)
        return nullptr;

    auto* track = dynamic_cast<te::ClipTrack*> (clip.getTrack());
    if (track == nullptr)
        return nullptr;

    newTransaction ("Split clip");
    return track->splitClip (clip, te::TimePosition::fromSeconds (beatsToSeconds (beat)));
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

//==============================================================================
te::MidiClip* Session::createClip (te::AudioTrack& track, double startBeat, double lengthBeats)
{
    if (isStack (track))
        return nullptr; // 묶음 트랙은 소리를 모으기만 한다 (리전을 두지 않는다)
    newTransaction ("Create clip");

    startBeat = juce::jmax (0.0, startBeat);
    lengthBeats = juce::jmax (1.0, lengthBeats);
    const te::TimeRange range (te::TimePosition::fromSeconds (beatsToSeconds (startBeat)),
                               te::TimePosition::fromSeconds (beatsToSeconds (startBeat + lengthBeats)));

    auto clip = track.insertMIDIClip (track.getName(), range, nullptr);
    if (clip == nullptr)
        return nullptr;

    select (&track, clip.get());
    return clip.get();
}

double Session::clipStartBeat (const te::Clip& c) const
{
    return c.getStartBeat().inBeats();
}

double Session::clipLengthBeats (const te::Clip& c) const
{
    return c.getEndBeat().inBeats() - c.getStartBeat().inBeats();
}

void Session::moveClip (te::Clip& clip, double startBeat, te::AudioTrack* target)
{
    newTransaction ("Move clip");

    if (target != nullptr && target != clip.getTrack() && ! isStack (*target)) // 묶음 트랙 위에 놓으면 제 트랙에 남는다
        clip.moveTo (*target);

    clip.setStart (te::TimePosition::fromSeconds (beatsToSeconds (juce::jmax (0.0, startBeat))), false, true);

    if (clip.itemID == selectedClipId_)
        select (dynamic_cast<te::AudioTrack*> (clip.getTrack()), &clip);
}

void Session::resizeClip (te::Clip& clip, double lengthBeats)
{
    newTransaction ("Resize clip");

    const auto start = clipStartBeat (clip);
    const auto end = start + juce::jmax (1.0, lengthBeats);
    clip.setLength (te::TimeDuration::fromSeconds (beatsToSeconds (end) - beatsToSeconds (start)), true);
    // Pulse Band 리전은 늘린 만큼 이어서 연주한다
    if (auto* midi = dynamic_cast<te::MidiClip*> (&clip); midi != nullptr && isSessionPlayer (clip))
        regeneratePlayer (*midi);
}

te::Clip* Session::duplicateClip (te::Clip& clip)
{
    newTransaction ("Duplicate clip");

    const auto end = clipStartBeat (clip) + clipLengthBeats (clip);
    auto copy = te::duplicateClip (clip);
    if (copy == nullptr)
        return nullptr;

    copy->setStart (te::TimePosition::fromSeconds (beatsToSeconds (end)), false, true);
    select (dynamic_cast<te::AudioTrack*> (copy->getTrack()), copy.get());
    return copy.get();
}

void Session::setClipMuted (te::Clip& clip, bool muted)
{
    if (clip.isMuted() == muted)
        return;
    newTransaction (muted ? "Mute region" : "Unmute region");
    clip.setMuted (muted);
}

bool Session::isClipMuted (const te::Clip& clip) const { return clip.isMuted(); }

void Session::setClipColour (te::Clip& clip, juce::Colour colour)
{
    newTransaction ("Region colour");
    if (colour.isTransparent())
        clip.state.removeProperty ("pdColour", &edit_->getUndoManager());
    else
        clip.state.setProperty ("pdColour", colour.toString(), &edit_->getUndoManager());
}

juce::Colour Session::clipColour (const te::Clip& clip) const
{
    const auto v = clip.state["pdColour"].toString();
    return v.isEmpty() ? juce::Colour() : juce::Colour::fromString (v);
}

te::Clip* Session::repeatClip (te::Clip& clip, int times)
{
    te::Clip* last = nullptr;
    const auto id = clip.itemID;
    batch ("Repeat region", [&]
    {
        auto end = clipStartBeat (clip) + clipLengthBeats (clip);
        const auto length = clipLengthBeats (clip);
        for (int i = 0; i < juce::jlimit (1, 64, times); ++i)
        {
            auto* source = te::findClipForID (*edit_, id);
            if (source == nullptr)
                break;
            auto copy = te::duplicateClip (*source);
            if (copy == nullptr)
                break;
            copy->setStart (te::TimePosition::fromSeconds (beatsToSeconds (end)), false, true);
            end += length;
            last = copy.get();
        }
    });
    return last;
}

void Session::setTrackColour (te::AudioTrack& track, juce::Colour colour)
{
    newTransaction ("Track colour");
    track.setColour (colour);
}

const juce::Array<juce::Colour>& Session::palette()
{
    static const juce::Array<juce::Colour> colours {
        juce::Colour (0xff4fc36b), juce::Colour (0xff3f9be0), juce::Colour (0xffe8b530), juce::Colour (0xff2fc4c0),
        juce::Colour (0xffe0605c), juce::Colour (0xffb07be8), juce::Colour (0xffef8b3a), juce::Colour (0xffe36fa8),
        juce::Colour (0xff8fc94a), juce::Colour (0xff6f7ff0), juce::Colour (0xff9aa3ad), juce::Colour (0xffc9a26b)
    };
    return colours;
}

void Session::deleteClip (te::Clip& clip)
{
    newTransaction ("Delete clip");

    if (clip.itemID == selectedClipId_)
    {
        allPreviewNotesOff();
        selectedClipId_ = {};
        notifySelection();
    }

    clip.removeFromParent();
}

double Session::songLengthBeats() const
{
    double end = 0.0;
    for (auto* t : tracks())
        for (auto* c : t->getClips())
            end = juce::jmax (end, c->getEndBeat().inBeats());

    const auto bars = barMap();
    return juce::jmax (bars.barStart (4), bars.ceilToBar (end)); // 적어도 네 마디
}

//==============================================================================
void Session::togglePlay()
{
    auto& transport = edit_->getTransport();

    if (transport.isPlaying())
    {
        if (recording_)
            stopRecording();
        if (perfRecording_)
            finishPerformanceRecording (positionBeats());
        transport.stop (false, false);
        finishAutomationWrites();
        returnToArrangement (true); // 멈추면 Loop Grid 칸도 멈추고 트랙은 편곡으로 돌아간다
    }
    else
    {
        transport.play (false);
    }
}

void Session::stopAndRewind()
{
    if (recording_)
        stopRecording();
    if (perfRecording_)
        finishPerformanceRecording (positionBeats());

    auto& transport = edit_->getTransport();
    transport.stop (false, false);
    finishAutomationWrites();
    returnToArrangement (true);
    transport.setPosition (te::TimePosition::fromSeconds (beatsToSeconds (loopEnabled() ? loopStartBeat() : 0.0)));
}

bool Session::isPlaying() const
{
    return edit_->getTransport().isPlaying();
}

void Session::seek (double beat)
{
    edit_->getTransport().setPosition (te::TimePosition::fromSeconds (beatsToSeconds (juce::jmax (0.0, beat))));
}

double Session::positionBeats() const
{
    return edit_->tempoSequence.toBeats (edit_->getTransport().getPosition()).inBeats();
}

void Session::setBpm (double newBpm)
{
    // 루프 구간은 시간으로 저장되므로 템포를 바꾸기 전에 박 단위로 기억해 두었다가 다시 맞춘다.
    const auto loopStart = loopStartBeat();
    const auto loopEnd = loopEndBeat();
    const auto pos = positionBeats();

    edit_->tempoSequence.getTempo (0)->setBpm (juce::jlimit (20.0, 400.0, newBpm));

    edit_->getTransport().setLoopRange ({ te::TimePosition::fromSeconds (beatsToSeconds (loopStart)),
                                          te::TimePosition::fromSeconds (beatsToSeconds (loopEnd)) });
    if (! isPlaying())
        seek (pos);
}

double Session::bpm() const
{
    return edit_->tempoSequence.getTempo (0)->getBpm();
}

std::vector<Session::TempoPoint> Session::tempoPoints() const
{
    std::vector<TempoPoint> out;
    auto& ts = edit_->tempoSequence;
    for (int i = 0; i < ts.getNumTempos(); ++i)
        out.push_back ({ ts.getTempo (i)->getStartBeat().inBeats(), ts.getTempo (i)->getBpm(), ts.getTempo (i)->getCurve() });
    return out;
}

double Session::bpmAt (double beat) const
{
    // 서서히 바뀌는 구간에서도 그 자리의 실제 빠르기
    auto& ts = edit_->tempoSequence;
    return ts.getBpmAt (ts.toTime (te::BeatPosition::fromBeats (juce::jmax (0.0, beat))));
}

/** 템포 구조를 바꾸는 동안 리전·루프·재생 위치가 박 자리를 지키게 한다. */
template <typename Fn>
static void changeTempoMap (Session& s, te::Edit& edit, Fn&& fn)
{
    const auto loopStart = s.loopStartBeat(), loopEnd = s.loopEndBeat(), pos = s.positionBeats();
    te::EditTimecodeRemapperSnapshot snapshot;
    snapshot.savePreChangeState (edit);
    fn();
    snapshot.remapEdit (edit);
    edit.getTransport().setLoopRange ({ te::TimePosition::fromSeconds (s.beatsToSeconds (loopStart)),
                                        te::TimePosition::fromSeconds (s.beatsToSeconds (loopEnd)) });
    if (! s.isPlaying())
        s.seek (pos);
}

int Session::addTempoPoint (double beat, double newBpm)
{
    beat = juce::jmax (0.0, barMap().roundToBar (beat));
    newBpm = juce::jlimit (20.0, 400.0, newBpm);
    auto& ts = edit_->tempoSequence;
    for (int i = 0; i < ts.getNumTempos(); ++i)
        if (std::abs (ts.getTempo (i)->getStartBeat().inBeats() - beat) < 1.0e-6)
        {
            setTempoPoint (i, beat, newBpm);
            return i;
        }

    newTransaction ("Add tempo change");
    changeTempoMap (*this, *edit_, [&] { ts.insertTempo (te::BeatPosition::fromBeats (beat), newBpm, 1.0f); });
    for (int i = 0; i < ts.getNumTempos(); ++i)
        if (std::abs (ts.getTempo (i)->getStartBeat().inBeats() - beat) < 1.0e-6)
            return i;
    return -1;
}

void Session::setTempoRamp (int index, bool ramp)
{
    auto& ts = edit_->tempoSequence;
    if (! juce::isPositiveAndBelow (index, ts.getNumTempos()))
        return;
    newTransaction ("Tempo curve");
    changeTempoMap (*this, *edit_, [&] { ts.getTempo (index)->setCurve (ramp ? 0.0f : 1.0f); });
}

void Session::setTempoPoint (int index, double beat, double newBpm)
{
    auto& ts = edit_->tempoSequence;
    if (! juce::isPositiveAndBelow (index, ts.getNumTempos()))
        return;
    newBpm = juce::jlimit (20.0, 400.0, newBpm);
    if (index == 0)
    {
        newTransaction ("Tempo");
        setBpm (newBpm);
        return;
    }
    // 앞뒤 템포 변화를 넘어가지 않게, 마디 선에 맞춰
    // 앞뒤 템포 변화와 적어도 한 마디는 떨어지게, 마디 선에 맞춘다
    const auto bars = barMap();
    const auto lo = bars.barStart (bars.barAt (ts.getTempo (index - 1)->getStartBeat().inBeats()) + 1);
    const auto hi = index + 1 < ts.getNumTempos() ? bars.barStart (bars.barAt (ts.getTempo (index + 1)->getStartBeat().inBeats() - 1.0e-6)) - 1.0e-6 : 1.0e9;
    beat = juce::jlimit (lo, juce::jmax (lo, hi), bars.roundToBar (beat));
    beat = bars.floorToBar (beat + 1.0e-6);
    newTransaction ("Tempo change");
    changeTempoMap (*this, *edit_, [&] { ts.getTempo (index)->set (te::BeatPosition::fromBeats (beat), newBpm, ts.getTempo (index)->getCurve(), false); });
}

void Session::removeTempoPoint (int index)
{
    auto& ts = edit_->tempoSequence;
    if (index <= 0 || index >= ts.getNumTempos())
        return;
    newTransaction ("Remove tempo change");
    changeTempoMap (*this, *edit_, [&] { ts.removeTempo (index, false); });
}

static const juce::Identifier keyRootId { "pdKeyRoot" }, keyMinorId { "pdKeyMinor" };

void Session::setKey (int root, bool minor)
{
    newTransaction ("Key");
    edit_->state.setProperty (keyRootId, juce::jlimit (0, 11, root), &undoManager());
    edit_->state.setProperty (keyMinorId, minor, &undoManager());
}

int Session::keyRoot() const { return juce::jlimit (0, 11, (int) edit_->state.getProperty (keyRootId, 0)); }
bool Session::keyIsMinor() const { return (bool) edit_->state.getProperty (keyMinorId, false); }

juce::String Session::keyName() const
{
    static const char* const names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return juce::String (names[keyRoot()]) + (keyIsMinor() ? "m" : "");
}

bool Session::loopEnabled() const
{
    return edit_->getTransport().looping.get() || loopSuspended_;
}

void Session::setLoopEnabled (bool shouldLoop)
{
    if (loopSuspended_)
    {
        // 프리롤 동안 잠깐 꺼 둔 상태: 끄라고 하면 다시 켜지 않고, 켜라고 하면 프리롤이 끝날 때 켜진다
        loopSuspended_ = shouldLoop;
        return;
    }
    edit_->getTransport().looping = shouldLoop;
}

void Session::suspendLoopForPreroll (double prerollMs)
{
    // 엔진은 사이클이 켜진 채로 구간 앞에서 재생을 시작하면 곧바로 구간 처음으로 뛴다 (세는 마디가 사라진다).
    // 그래서 세는 동안만 사이클을 꺼 두었다가, 재생 위치가 구간 안에 들어온 뒤에 다시 켠다.
    auto& transport = edit_->getTransport();
    if (! transport.looping.get() || prerollMs <= 0.0)
        return;
    transport.looping = false;
    loopSuspended_ = true;
    const auto generation = ++loopResumeGeneration_;
    juce::Timer::callAfterDelay ((int) prerollMs + 60, [this, generation]
    {
        if (generation == loopResumeGeneration_)
            resumeSuspendedLoop();
    });
}

void Session::resumeSuspendedLoop()
{
    ++loopResumeGeneration_;
    if (std::exchange (loopSuspended_, false) && edit_ != nullptr)
        edit_->getTransport().looping = true;
}

void Session::setLoopRange (double startBeat, double endBeat)
{
    startBeat = juce::jmax (0.0, startBeat);
    endBeat = juce::jmax (startBeat + 1.0, endBeat);
    edit_->getTransport().setLoopRange ({ te::TimePosition::fromSeconds (beatsToSeconds (startBeat)),
                                          te::TimePosition::fromSeconds (beatsToSeconds (endBeat)) });
}

double Session::loopStartBeat() const
{
    return edit_->tempoSequence.toBeats (edit_->getTransport().getLoopRange().getStart()).inBeats();
}

double Session::loopEndBeat() const
{
    return edit_->tempoSequence.toBeats (edit_->getTransport().getLoopRange().getEnd()).inBeats();
}

// 메트로놈을 켰는지는 프로젝트의 click 설정 옆에 우리 이름으로 적는다.
// (엔진의 "active" 값을 켜면 엔진에 딸린 메트로놈이 같이 울리므로 그 값은 늘 꺼 둔다. ensureClickTrack 참고)
static const juce::Identifier metronomeOnId { "pdOn" };

bool Session::metronomeEnabled() const
{
    return (bool) edit_->state.getChildWithName (te::IDs::CLICKTRACK).getProperty (metronomeOnId, false);
}

void Session::setMetronomeEnabled (bool on)
{
    edit_->state.getOrCreateChildWithName (te::IDs::CLICKTRACK, nullptr).setProperty (metronomeOnId, on, nullptr);
    MetronomeBus::shared().enabled = on;
}

bool Session::metronomeSounding() const
{
    return MetronomeBus::shared().enabled.load() || MetronomeBus::shared().forced.load();
}

float Session::metronomeVolume() const { return edit_->clickTrackGain.get(); }
void Session::setMetronomeVolume (float g) { edit_->clickTrackGain = juce::jlimit (0.2f, 1.0f, g); }
bool Session::metronomeAccent() const { return edit_->clickTrackEmphasiseBars.get(); }
void Session::setMetronomeAccent (bool on) { edit_->clickTrackEmphasiseBars = on; }
bool Session::metronomeRecordingOnly() const { return edit_->clickTrackRecordingOnly.get(); }
void Session::setMetronomeRecordingOnly (bool on) { edit_->clickTrackRecordingOnly = on; }

bool Session::isCountingIn() const
{
    return recording_ && juce::Time::getMillisecondCounterHiRes() < recStartMs_;
}

//==============================================================================
// 박자표.
// 엔진(Tracktion)의 박자표는 늘 4/4 로 둔다: 엔진은 박자표의 분모에 따라 박 하나의 길이를 바꾸고(6/8 이면 박 = 8분음표)
// 메트로놈도 박자표 하나만 알아서, 우리 화면의 약속(박 = 언제나 4분음표)과 어긋난다.
// 진짜 박자표와 곡 중간의 박자 변화는 프로젝트 안의 우리 목록(PDTIMESIGS)에 마디 번호로 적어 둔다.
static const juce::Identifier sigsId { "PDTIMESIGS" }, sigId { "SIG" }, sigBarId { "bar" }, sigNumId { "num" }, sigDenId { "den" };

static int validDenominator (int d) { return d == 2 || d == 8 || d == 16 ? d : 4; }

static std::vector<TimeSig> readTimeSigs (const juce::ValueTree& editState)
{
    std::vector<TimeSig> sigs;
    for (const auto& c : editState.getChildWithName (sigsId))
        if (c.hasType (sigId))
            sigs.push_back ({ juce::jmax (0, (int) c[sigBarId]), juce::jlimit (1, 32, (int) c[sigNumId]), validDenominator ((int) c[sigDenId]) });
    std::stable_sort (sigs.begin(), sigs.end(), [] (const TimeSig& x, const TimeSig& y) { return x.bar < y.bar; });
    if (sigs.empty() || sigs.front().bar != 0)
        sigs.insert (sigs.begin(), TimeSig {});
    return sigs;
}

/** 저장된 목록에서 마디 순서로 index 번째인 항목 (0마디 항목이 저장돼 있지 않으면 index 0 은 없는 것으로 본다). */
static juce::ValueTree storedTimeSig (const juce::ValueTree& editState, int index)
{
    std::vector<juce::ValueTree> items;
    for (const auto& c : editState.getChildWithName (sigsId))
        if (c.hasType (sigId))
            items.push_back (c);
    std::stable_sort (items.begin(), items.end(), [] (const juce::ValueTree& x, const juce::ValueTree& y) { return (int) x[sigBarId] < (int) y[sigBarId]; });
    if (items.empty() || (int) items.front()[sigBarId] != 0)
        --index; // 목록 맨 앞의 4/4 는 저장된 것이 아니다
    return juce::isPositiveAndBelow (index, (int) items.size()) ? items[(size_t) index] : juce::ValueTree();
}

BarMap Session::barMap() const { return BarMap (readTimeSigs (edit_->state)); }

std::vector<Session::TimeSigChange> Session::timeSignatures() const
{
    const auto sigs = readTimeSigs (edit_->state);
    const BarMap map (sigs);
    std::vector<TimeSigChange> out;
    for (const auto& sig : sigs)
        out.push_back ({ sig.bar, map.barStart (sig.bar), sig.numerator, sig.denominator });
    return out;
}

void Session::syncMetronome()
{
    if (edit_ != nullptr)
        MetronomeBus::shared().setMap (barMap());
}

int Session::addTimeSignature (double atBeat, int numerator, int denominator)
{
    numerator = juce::jlimit (1, 32, numerator);
    denominator = validDenominator (denominator);
    const auto bar = juce::jmax (0, barMap().barAt (juce::jmax (0.0, atBeat)));

    newTransaction ("Time Signature");
    auto list = edit_->state.getOrCreateChildWithName (sigsId, &undoManager());
    juce::ValueTree item;
    for (const auto& c : list)
        if (c.hasType (sigId) && (int) c[sigBarId] == bar)
            item = c;
    if (! item.isValid())
    {
        item = juce::ValueTree (sigId);
        item.setProperty (sigBarId, bar, nullptr);
        list.addChild (item, -1, &undoManager());
    }
    item.setProperty (sigNumId, numerator, &undoManager());
    item.setProperty (sigDenId, denominator, &undoManager());

    syncMetronome();
    notifySelection(); // 화면이 눈금을 다시 그리도록
    const auto all = timeSignatures();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].bar == bar)
            return (int) i;
    return 0;
}

void Session::setTimeSignatureAt (int index, int numerator, int denominator)
{
    const auto all = timeSignatures();
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return;
    numerator = juce::jlimit (1, 32, numerator);
    denominator = validDenominator (denominator);
    if (all[(size_t) index].numerator == numerator && all[(size_t) index].denominator == denominator)
        return;
    addTimeSignature (all[(size_t) index].beat, numerator, denominator); // 그 마디의 항목을 고친다 (0마디 항목이 없었으면 만든다)
}

int Session::moveTimeSignature (int index, int bar)
{
    bar = juce::jmax (1, bar);
    auto item = index > 0 ? storedTimeSig (edit_->state, index) : juce::ValueTree();
    if (! item.isValid() || (int) item[sigBarId] == bar)
        return index;
    for (const auto& other : timeSignatures())
        if (other.bar == bar)
            return index; // 그 마디에는 이미 다른 박자 변화가 있다

    newTransaction ("Time Signature");
    item.setProperty (sigBarId, bar, &undoManager());
    syncMetronome();
    notifySelection();
    const auto all = timeSignatures();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].bar == bar)
            return (int) i;
    return index;
}

void Session::removeTimeSignature (int index)
{
    if (index <= 0)
        return; // 곡 처음의 박자표는 지울 수 없다
    auto item = storedTimeSig (edit_->state, index);
    if (! item.isValid())
        return;
    newTransaction ("Time Signature");
    item.getParent().removeChild (item, &undoManager());
    syncMetronome();
    notifySelection();
}

int Session::timeSigNumerator() const { return barMap().segmentAt (positionBeats()).numerator; }
int Session::timeSigDenominator() const { return barMap().segmentAt (positionBeats()).denominator; }

void Session::setTimeSignature (int numerator, int denominator)
{
    // 재생 위치에 걸려 있는 박자표 (그 마디나 그 앞에서 시작한 마지막 변화)
    const auto all = timeSignatures();
    const auto bar = barMap().barAt (juce::jmax (0.0, positionBeats()));
    int index = 0;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].bar <= bar)
            index = (int) i;
    setTimeSignatureAt (index, numerator, denominator);
}

void Session::migrateTimeSignature()
{
    auto* sig = edit_->tempoSequence.getTimeSig (0);
    const auto n = sig->numerator.get(), d = validDenominator (sig->denominator.get());

    if (! edit_->state.getChildWithName (sigsId).isValid())
    {
        // 이 목록이 없던 때의 프로젝트: 엔진의 박자표를 우리 목록의 첫 항목으로 옮긴다
        juce::ValueTree list (sigsId), first (sigId);
        first.setProperty (sigBarId, 0, nullptr);
        first.setProperty (sigNumId, juce::jlimit (1, 32, n), nullptr);
        first.setProperty (sigDenId, d, nullptr);
        list.addChild (first, -1, nullptr);
        edit_->state.addChild (list, -1, nullptr);

        // 그때는 분모가 4 가 아니면 박 하나가 그 음표 길이였다 (6/8 → 박 = 8분음표, 그래서 두 배로 빨리 들렸다).
        // 박을 4분음표로 통일하면서도 듣던 빠르기는 그대로이게 템포 숫자를 맞춘다 (120 이던 6/8 은 240 이 된다).
        if (d != 4)
            for (auto* tempo : edit_->tempoSequence.getTempos())
                tempo->setBpm (juce::jlimit (20.0, 300.0, tempo->getBpm() * d / 4.0));
    }

    if (sig->numerator.get() != 4 || sig->denominator.get() != 4)
    {
        sig->numerator = 4;
        sig->denominator = 4;
    }
}

/** 숨은 메트로놈 트랙 (엔진 메트로놈 대신 우리 것). 다른 트랙을 솔로해도 같이 들리고, 내보내기에는 섞이지 않는다. */
void Session::ensureClickTrack()
{
    te::AudioTrack* click = nullptr;
    for (auto* t : te::getAudioTracks (*edit_))
        if (t->state[busId].toString() == "click")
            click = t;

    if (click == nullptr)
    {
        auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, te::getAudioTracks (*edit_).getLast()), nullptr);
        if (track == nullptr)
            return;
        click = track.get();
        click->state.setProperty (busId, "click", nullptr);
        click->setName ("Click");
        click->setSoloIsolate (true);
    }

    if (click->pluginList.findFirstPluginOfType<MetronomePlugin>() == nullptr)
        if (auto plugin = edit_->getPluginCache().createNewPlugin (MetronomePlugin::xmlTypeName, {}))
            click->pluginList.insertPlugin (plugin, 0, nullptr);

    // 엔진에 딸린 메트로놈은 늘 꺼 둔다. 예전 프로젝트에서 켜져 있었으면 우리 설정으로 옮긴다
    if (edit_->clickTrackEnabled.get())
    {
        edit_->state.getOrCreateChildWithName (te::IDs::CLICKTRACK, nullptr).setProperty (metronomeOnId, true, nullptr);
        edit_->clickTrackEnabled = false;
    }
    MetronomeBus::shared().enabled = metronomeEnabled();
    MetronomeBus::shared().forced = false;
    countInForcedClick_ = false;
}

//==============================================================================
//==============================================================================
// MIDI 녹음
//
// 오디오 장치·MIDI 스레드와 상관없이 같은 시계(Time::getMillisecondCounterHiRes)로 이벤트 시각을 재고,
// 녹음을 시작한 순간의 (시각, 박)에서 템포로 박을 계산한다. 루프가 켜져 있으면 루프 끝을 넘으면 처음으로 접는다.
// (템포는 하나뿐이므로 이 계산이 재생 위치와 같다. 오디오 시계와 시스템 시계의 차이는 몇 분 동안 1ms 안쪽.)

bool Session::startRecording()
{
    auto* track = selectedTrack();
    if (track != nullptr && ! recording_ && isStack (*track))
    {
        // 묶음 트랙은 소리를 모으기만 한다
        lastRecordError_ = juce::String::fromUTF8 ("묶음 트랙에는 녹음할 수 없어요. 안의 트랙을 골라 주세요.");
        notifySelection();
        return false;
    }
    // 녹음 대기한 오디오 트랙이 있으면 그 트랙들에 한꺼번에 (고른 트랙이 MIDI 여도)
    if (! recording_ && (track == nullptr || isAudioTrack (*track)))
        if (const auto armed = armedAudioTracks(); ! armed.isEmpty())
            return startAudioRecording (armed.contains (track) ? *track : *armed.getFirst());
    if (track != nullptr && ! recording_ && isAudioTrack (*track))
        return startAudioRecording (*track); // 오디오 트랙이면 소리를 녹음한다
    if (track == nullptr || recording_)
        return false;

    {
        const juce::ScopedLock sl (recLock_);
        recEvents_.clear();
        recTrackId_ = track->itemID;
        recWrapped_ = false;

        if (const auto punchPrerollMs = beginPunch(); punchPrerollMs >= 0.0)
        {
            // 펀치: 사이클 구간에서만 받는다. 구간 끝에서 녹음이 저절로 끝난다 (재생은 그대로)
            recLoop_ = false;
            recBpm_ = bpmAt (recStartBeat_);
            recording_ = true;
            MetronomeBus::shared().recording = true;
            forceClickFor (punchPrerollMs);
            const auto generation = countInGeneration_;
            juce::Timer::callAfterDelay ((int) (recPunchOutMs_ - juce::Time::getMillisecondCounterHiRes()) + 40, [this, generation]
            {
                if (generation == countInGeneration_ && recording_ && recPunch_ && ! recAudio_)
                    stopRecording();
            });
        }
        else
        {
            recLoop_ = loopEnabled() && loopEndBeat() - loopStartBeat() > 0.25;
            recLoopStart_ = loopStartBeat();
            recLoopEnd_ = loopEndBeat();

            // 루프 녹음인데 재생 위치가 루프 밖이면 루프 처음부터
            if (recLoop_ && ! isPlaying() && (positionBeats() < recLoopStart_ || positionBeats() >= recLoopEnd_))
                seek (recLoopStart_);

            recStartBeat_ = positionBeats();
            recBpm_ = bpmAt (recStartBeat_);
            recStartMs_ = juce::Time::getMillisecondCounterHiRes();
            recording_ = true;
            MetronomeBus::shared().recording = true;

            // 카운트인: 멈춰 있을 때만. 그만큼 앞(음수 시간도 된다)에서 재생을 시작하고, 시작점에 닿기 전 입력은 버린다.
            if (countInBars_ > 0 && ! isPlaying())
            {
                const auto preroll = prerollBeats (recStartBeat_, countInBars_);
                const auto prerollMs = (beatsToSeconds (recStartBeat_) - beatsToSeconds (recStartBeat_ - preroll)) * 1000.0;
                const auto startTime = edit_->tempoSequence.toTime (te::BeatPosition::fromBeats (recStartBeat_ - preroll));
                suspendLoopForPreroll (prerollMs); // 사이클이 켜져 있어도 구간 앞에서부터 센다
                edit_->getTransport().setPosition (startTime);
                recStartMs_ += prerollMs;
                forceClickFor (prerollMs); // 메트로놈이 꺼져 있어도 세는 동안은 울린다
            }
        }
    }

    // 외부 MIDI 건반: 장치마다 건반 상태를 듣는다 (녹음하는 동안만, 장치를 붙잡아 둔다)
    recDevices_ = engine_.getDeviceManager().getMidiInDevices();
    for (auto& d : recDevices_)
        if (d != nullptr)
            d->keyboardState.addListener (&midiRecordListener_);

    if (! isPlaying())
        edit_->getTransport().play (false);

    notifySelection(); // 화면이 녹음 표시를 하도록
    return true;
}

/** 녹음을 시작한 박에서 그만큼 시간이 흐른 뒤의 박 (템포 트랙을 따라간다. 루프는 접지 않는다). */
double Session::unwrappedBeatAtTime (double timeMs) const
{
    return secondsToBeats (beatsToSeconds (recStartBeat_) + (timeMs - recStartMs_) / 1000.0);
}

double Session::beatAtTime (double timeMs) const
{
    auto seconds = beatsToSeconds (recStartBeat_) + (timeMs - recStartMs_) / 1000.0;
    if (recLoop_)
    {
        // 루프가 돌면 재생도 루프 처음으로 돌아간다: 시간으로 접은 뒤 박으로 바꾼다 (fmod 대신 floor: x86의 x87 상태에 기대지 않게)
        const auto loopStart = beatsToSeconds (recLoopStart_), loopEnd = beatsToSeconds (recLoopEnd_);
        const auto len = loopEnd - loopStart;
        if (seconds >= loopEnd && len > 1.0e-6)
        {
            const auto over = seconds - loopEnd;
            seconds = loopStart + (over - len * std::floor (over / len));
        }
    }
    return juce::jmax (0.0, secondsToBeats (seconds));
}

double Session::prerollBeats (double atBeat, int bars) const
{
    if (bars <= 0)
        return 0.0;

    // 재생 위치는 곡 처음보다 8박(+0.5초)까지만 앞으로 갈 수 있다 (installEdit 참고).
    // 곡 맨 앞에서 긴 마디(7/4 두 마디 등)를 세려면 넘치므로, 들어가는 마디 수만큼만 센다
    const auto map = barMap();
    const auto maxBefore = 8.0;
    const auto bar = map.barAt (atBeat);
    const auto onBarLine = atBeat - map.barStart (bar) < 1.0e-6;
    for (int n = bars; n >= 1; --n)
    {
        // 마디 선에서 시작하면 그 앞의 n 마디, 마디 중간이면 그 자리의 박자로 n 마디만큼
        const auto preroll = onBarLine ? atBeat - map.barStart (bar - n) : n * map.perBarAt (atBeat);
        if (atBeat - preroll >= -maxBefore - 1.0e-9)
            return preroll;
    }
    return atBeat + maxBefore; // 한 마디도 다 들어가지 않으면 (아주 긴 마디) 갈 수 있는 데까지
}

double Session::beginPunch()
{
    recPunch_ = false;
    recPunchOutMs_ = 0.0;
    const auto in = loopStartBeat(), out = loopEndBeat();
    if (! punch_ || out - in <= 0.25)
        return -1.0;

    // 프리롤: 카운트인 마디 수, 꺼 두었으면 한 마디 (들어갈 자리를 듣고 들어가게)
    const auto preroll = prerollBeats (in, juce::jmax (1, countInBars_));
    const auto prerollMs = (beatsToSeconds (in) - beatsToSeconds (in - preroll)) * 1000.0;
    auto& transport = edit_->getTransport();
    if (transport.isPlaying())
        transport.stop (false, false);
    suspendLoopForPreroll (prerollMs); // 펀치 구간이 곧 사이클 구간이라 사이클이 켜져 있기 쉽다: 그 앞에서부터 재생할 수 있게
    transport.setPosition (edit_->tempoSequence.toTime (te::BeatPosition::fromBeats (in - preroll)));

    recStartBeat_ = in;
    recStartMs_ = juce::Time::getMillisecondCounterHiRes() + prerollMs;
    recPunchOutBeat_ = out;
    recPunchOutMs_ = recStartMs_ + (beatsToSeconds (out) - beatsToSeconds (in)) * 1000.0;
    recPunch_ = true;
    ++countInGeneration_; // 앞서 예약해 둔 것(지난 녹음의 자동 정지 등)은 무른다
    return prerollMs;
}

void Session::forceClickFor (double ms)
{
    if (metronomeEnabled() || ms <= 0.0)
        return;
    MetronomeBus::shared().forced = true; // 되돌리기 기록에는 남기지 않는다
    countInForcedClick_ = true;
    const auto generation = ++countInGeneration_;
    juce::Timer::callAfterDelay ((int) ms + 30, [this, generation]
    {
        if (generation == countInGeneration_ && countInForcedClick_)
        {
            MetronomeBus::shared().forced = false;
            countInForcedClick_ = false;
        }
    });
}

double Session::recordingNowBeat() const
{
    return beatAtTime (juce::Time::getMillisecondCounterHiRes());
}

void Session::recordEventAt (double timeMs, int pitch, int velocity, bool noteOn)
{
    const juce::ScopedLock sl (recLock_);
    if (! recording_)
        return;

    // 펀치 구간이 끝난 뒤: 새로 누른 것은 버리고, 누르고 있던 것을 뗀 것은 구간 끝에서 끊는다
    if (recPunch_ && timeMs >= recPunchOutMs_)
    {
        if (noteOn && velocity > 0)
            return;
        timeMs = recPunchOutMs_;
    }

    // 카운트인 중 입력: 시작 직전(1/8박 안)에 누른 건 시작점으로 당기고, 그 앞은 버린다
    if (timeMs < recStartMs_)
    {
        const auto early = (recStartMs_ - timeMs) / 1000.0 * recBpm_ / 60.0;
        if (noteOn && velocity > 0 && early > 0.125)
            return;
        if (noteOn && velocity > 0)
            timeMs = recStartMs_;
        else
        {
            // 끔인데 켬이 버려졌으면 같이 버린다
            bool held = false;
            for (auto it = recEvents_.rbegin(); it != recEvents_.rend(); ++it)
                if (it->pitch == pitch && it->controller < 0)
                {
                    held = it->on && it->velocity > 0;
                    break;
                }
            if (! held)
                return;
            timeMs = recStartMs_;
        }
    }
    recEvents_.push_back ({ timeMs, juce::jlimit (0, 127, pitch), velocity, noteOn });
    if (recLoop_ && unwrappedBeatAtTime (timeMs) >= recLoopEnd_)
        recWrapped_ = true;
}

te::AudioTrack* Session::recordingTrack() const
{
    return dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, recTrackId_));
}

std::vector<Session::RecordedNote> Session::recordedSoFar() const
{
    std::vector<RecEvent> events;
    double nowMs = 0;
    {
        const juce::ScopedLock sl (recLock_);
        events = recEvents_;
        nowMs = juce::Time::getMillisecondCounterHiRes();
        if (recPunch_)
            nowMs = juce::jmin (nowMs, recPunchOutMs_); // 아직 누르고 있는 노트도 펀치 구간 끝에서 끊는다
    }

    // 노트 켬·끔을 짝지어 (박 단위) 노트로. 루프를 넘어간 노트는 루프 끝에서 자른다.
    std::vector<RecordedNote> notes;
    std::map<int, std::pair<double, int>> held; // pitch -> (시작 시각, 세기)
    const auto finish = [&] (int pitch, double onMs, int vel, double offMs)
    {
        const auto start = beatAtTime (onMs);
        auto length = unwrappedBeatAtTime (offMs) - unwrappedBeatAtTime (onMs);
        if (recLoop_ && start + length > recLoopEnd_)
            length = recLoopEnd_ - start;
        notes.push_back ({ start, juce::jmax (1.0 / 64.0, length), pitch, vel });
    };

    for (const auto& e : events)
    {
        if (e.controller >= 0)
            continue;
        if (e.on && e.velocity > 0)
        {
            if (auto it = held.find (e.pitch); it != held.end())
                finish (e.pitch, it->second.first, it->second.second, e.timeMs);
            held[e.pitch] = { e.timeMs, e.velocity };
        }
        else if (auto it = held.find (e.pitch); it != held.end())
        {
            finish (e.pitch, it->second.first, it->second.second, e.timeMs);
            held.erase (it);
        }
    }
    for (const auto& [pitch, h] : held)
        finish (pitch, h.first, h.second, nowMs);

    return notes;
}

//==============================================================================
void Session::setInputChannel (te::AudioTrack& t, int channel)
{
    newTransaction ("Track input");
    channel = juce::jlimit (0, 2, channel);
    if (channel == 0)
        t.state.removeProperty ("pdInput", &undoManager());
    else
        t.state.setProperty ("pdInput", channel, &undoManager());
    notifySelection();
}

void Session::setRecordArmed (te::AudioTrack& t, bool on)
{
    // 녹음 대기는 되돌리기에 남기지 않는다 (단추를 켜고 끄는 것)
    if (on)
        t.state.setProperty ("pdArm", true, nullptr);
    else
        t.state.removeProperty ("pdArm", nullptr);
    // Wine 플러그인: 녹음 대기 트랙은 직접 연주하므로 미리 처리를 짧게 (지연이 바뀌면 재생 그래프를 다시 짠다)
    bool latencyChanged = false;
    for (auto* plugin : t.pluginList)
        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
            if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()))
                latencyChanged = bridged->setLivePlaying (on) || latencyChanged;
    if (latencyChanged)
        edit_->restartPlayback();
    notifySelection();
}

juce::Array<te::AudioTrack*> Session::armedAudioTracks() const
{
    juce::Array<te::AudioTrack*> out;
    for (auto* t : tracks())
        if (isRecordArmed (*t) && const_cast<Session*> (this)->isAudioTrack (*t) && ! isStack (*t))
            out.add (t);
    return out;
}

bool Session::startAudioRecording (te::AudioTrack& track)
{
    PD_PERF ("session.startAudioRecording");
    lastRecordError_.clear();
    if (recording_ || ! isAudioTrack (track))
        return false;

    const auto notify = [this] { notifySelection(); };

    if (! recordTestInput_ && ! juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio))
    {
        // 처음 한 번: 권한을 묻고, 허용하면 이어서 녹음을 시작한다
        const auto id = track.itemID;
        juce::RuntimePermissions::request (juce::RuntimePermissions::recordAudio, [this, id, notify] (bool granted)
        {
            auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, id));
            if (granted && t != nullptr && ! recording_)
                startAudioRecording (*t);
            else if (! granted)
            {
                lastRecordError_ = juce::String::fromUTF8 ("마이크 권한이 없어서 녹음할 수 없어요. 설정에서 권한을 허용해 주세요.");
                notify();
            }
        });
        return false;
    }

    // 마이크가 아직 안 열렸으면 뒤에서 연다 (Oboe 입력을 여는 데 안드로이드에서 0.5~0.8초: 화면을 멈추지 않게).
    // 그동안 녹음 단추는 켜진 모양이고, 다시 누르면 취소된다. 열리면 이어서 녹음을 시작한다
    if (! recordTestInput_ && recDeviceManager_ == nullptr)
    {
        if (inputOpening_)
        {
            inputOpening_ = false;
            ++inputOpenGeneration_;
            notify();
            return false;
        }
        inputOpening_ = true;
        const auto generation = ++inputOpenGeneration_;
        const auto id = track.itemID;
        notify();
        juce::Thread::launch ([this, generation, id, alive = alive_]
        {
            auto manager = std::make_shared<std::unique_ptr<juce::AudioDeviceManager>> (std::make_unique<juce::AudioDeviceManager>());
            auto& m = **manager;
            auto error = m.initialise (2, 0, nullptr, true);
            if (error.isNotEmpty() || m.getCurrentAudioDevice() == nullptr)
                error = m.initialise (1, 0, nullptr, true);
            if (error.isEmpty() && m.getCurrentAudioDevice() == nullptr)
                error = "no input";
            juce::MessageManager::callAsync ([this, generation, id, alive, manager, error]
            {
                if (! *alive)
                    return;
                if (generation != inputOpenGeneration_)
                    return; // 그 사이 취소했다
                inputOpening_ = false;
                const auto notifyAll = [this] { notifySelection(); };
                if (error.isNotEmpty())
                {
                    lastRecordError_ = juce::String::fromUTF8 ("오디오 입력을 열 수 없어요") + " (" + error + ")";
                    notifyAll();
                    return;
                }
                if (recDeviceManager_ == nullptr)
                    recDeviceManager_ = std::move (*manager);
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, id)); t != nullptr && ! recording_)
                    startAudioRecording (*t);
                else
                    closeInputDeviceIfUnused();
                notifyAll();
            });
        });
        return true;
    }

    // 들어갈 트랙: 녹음 대기한 오디오 트랙들 (이 트랙이 그중 하나일 때), 아니면 이 트랙 하나
    recAudioTargets_.clear();
    if (const auto armed = armedAudioTracks(); armed.contains (&track))
        for (auto* t : armed)
            recAudioTargets_.add (t->itemID);
    else
        recAudioTargets_.add (track.itemID);
    recorder_ = std::make_unique<AudioRecorder>();
    recorder_->prepare (audioFolder().getChildFile (".recording.wav"));

    if (recordTestInput_)
        recorder_->open (44100.0, recordTestChannels_);
    else
    {
        // 입력 전용 장치 (재생 쪽 장치는 건드리지 않는다). 입력 모니터링이 이미 열어 두었으면 같이 쓴다
        if (! openInputDevice())
        {
            recorder_.reset();
            notify();
            return false;
        }
        recDeviceManager_->addAudioCallback (recorder_.get());
    }

    {
        const juce::ScopedLock sl (recLock_);
        recEvents_.clear();
        recTrackId_ = track.itemID;
        recLoop_ = false;
        recWrapped_ = false;
        recAudioLoop_ = false;

        // 프리롤(카운트인·펀치 앞 구간) 동안 들어온 소리는 버리고, 시작점에서 받기 시작한다
        const auto gateUntilStart = [this] (double prerollMs)
        {
            recorder_->setGate (false);
            const auto generation = ++countInGeneration_;
            if (! metronomeEnabled())
            {
                MetronomeBus::shared().forced = true; // 되돌리기 기록에는 남기지 않는다
                countInForcedClick_ = true;
            }
            juce::Timer::callAfterDelay ((int) prerollMs, [this, generation]
            {
                if (generation != countInGeneration_)
                    return;
                if (recAudio_ && recorder_ != nullptr)
                    recorder_->setGate (true);
                if (countInForcedClick_)
                {
                    MetronomeBus::shared().forced = false;
                    countInForcedClick_ = false;
                }
            });
            return generation;
        };

        if (const auto punchPrerollMs = beginPunch(); punchPrerollMs >= 0.0)
        {
            // 펀치: 사이클 구간에서만 받고, 구간 끝에서 녹음이 저절로 끝난다
            recBpm_ = bpmAt (recStartBeat_);
            recording_ = true;
            MetronomeBus::shared().recording = true;
            recAudio_ = true;
            const auto generation = gateUntilStart (punchPrerollMs);
            juce::Timer::callAfterDelay ((int) (recPunchOutMs_ - juce::Time::getMillisecondCounterHiRes()) + 40, [this, generation]
            {
                if (generation == countInGeneration_ && recording_ && recPunch_ && recAudio_)
                    stopAudioRecording();
            });
        }
        else
        {
            // 루프를 켜고 녹음하면 바퀴마다 한 테이크. 재생 위치가 루프 밖이면 루프 처음부터 시작한다
            recAudioLoop_ = loopEnabled() && loopEndBeat() - loopStartBeat() > 0.25;
            recAudioLoopStart_ = loopStartBeat();
            recAudioLoopEnd_ = loopEndBeat();
            if (recAudioLoop_ && ! isPlaying() && (positionBeats() < recAudioLoopStart_ || positionBeats() >= recAudioLoopEnd_))
                seek (recAudioLoopStart_);
            recStartBeat_ = positionBeats();
            recBpm_ = bpmAt (recStartBeat_);
            recStartMs_ = juce::Time::getMillisecondCounterHiRes();
            recording_ = true;
            MetronomeBus::shared().recording = true;
            recAudio_ = true;

            // 카운트인 (MIDI 녹음과 같다): 멈춰 있을 때만, 그만큼 앞에서 재생을 시작하고 세는 동안의 입력은 버린다
            if (countInBars_ > 0 && ! isPlaying())
            {
                const auto preroll = prerollBeats (recStartBeat_, countInBars_);
                const auto prerollMs = (beatsToSeconds (recStartBeat_) - beatsToSeconds (recStartBeat_ - preroll)) * 1000.0;
                suspendLoopForPreroll (prerollMs);
                edit_->getTransport().setPosition (edit_->tempoSequence.toTime (te::BeatPosition::fromBeats (recStartBeat_ - preroll)));
                recStartMs_ += prerollMs;
                gateUntilStart (prerollMs);
            }
        }
    }

    if (! isPlaying())
        edit_->getTransport().play (false);
    notify();
    return true;
}

void Session::feedRecordTestInput (const juce::AudioBuffer<float>& buffer)
{
    if (! recordTestInput_)
        return;
    const float* in[2] = { buffer.getReadPointer (0), buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : nullptr };
    if (recorder_ != nullptr)
        recorder_->audioDeviceIOCallbackWithContext (in, juce::jmin (2, buffer.getNumChannels()), nullptr, 0, buffer.getNumSamples(), {});
    // 입력 모니터링도 같은 입력을 받는다
    InputMonitorBus::shared().push (in[0], in[1] != nullptr ? in[1] : in[0], buffer.getNumSamples(), 44100.0);
}

//==============================================================================
// 입력 장치 (녹음과 입력 모니터링이 같이 쓴다)
bool Session::openInputDevice()
{
    PD_PERF ("session.openInputDevice");
    if (recordTestInput_ || recDeviceManager_ != nullptr)
        return true;

    // 입력 전용 장치를 따로 연다 (재생 쪽 장치는 건드리지 않는다)
    auto manager = std::make_unique<juce::AudioDeviceManager>();
    auto error = manager->initialise (2, 0, nullptr, true);
    if (error.isNotEmpty() || manager->getCurrentAudioDevice() == nullptr)
        error = manager->initialise (1, 0, nullptr, true);
    if (error.isNotEmpty() || manager->getCurrentAudioDevice() == nullptr)
    {
        lastRecordError_ = juce::String::fromUTF8 ("오디오 입력을 열 수 없어요") + (error.isNotEmpty() ? " (" + error + ")" : juce::String());
        return false;
    }
    recDeviceManager_ = std::move (manager);
    return true;
}

void Session::closeInputDeviceIfUnused()
{
    if (recDeviceManager_ == nullptr || recAudio_ || InputMonitorBus::shared().activeId() != 0)
        return;
    recDeviceManager_->closeAudioDevice();
    recDeviceManager_.reset();
}

//==============================================================================
// 입력 모니터링
static juce::Array<te::Plugin*> monitorPluginsIn (te::Edit& edit)
{
    juce::Array<te::Plugin*> found;
    for (auto* t : te::getAudioTracks (edit))
        for (auto* p : t->pluginList.getPlugins())
            if (dynamic_cast<InputMonitorPlugin*> (p) != nullptr)
                found.add (p);
    return found;
}

te::AudioTrack* Session::inputMonitorTrack() const
{
    const auto active = InputMonitorBus::shared().activeId();
    if (active == 0 || edit_ == nullptr)
        return nullptr;
    for (auto* p : monitorPluginsIn (*edit_))
        if (p->itemID.getRawID() == active)
            return dynamic_cast<te::AudioTrack*> (p->getOwnerTrack());
    return nullptr;
}

float Session::inputMonitorLevel()
{
    return InputMonitorBus::shared().activeId() != 0 ? InputMonitorBus::shared().level() : 0.0f;
}

bool Session::setInputMonitor (te::AudioTrack* track)
{
    lastRecordError_.clear();
    auto& bus = InputMonitorBus::shared();
    const auto notify = [this] { notifySelection(); };

    if (track == nullptr)
    {
        const auto stale = monitorPluginsIn (*edit_);
        if (bus.activeId() == 0 && stale.isEmpty())
            return true;
        bus.setActive (0);
        if (recDeviceManager_ != nullptr)
            recDeviceManager_->removeAudioCallback (&bus);
        if (! stale.isEmpty())
        {
            newTransaction ("Input monitoring off");
            for (auto* p : stale)
                p->deleteFromParent();
        }
        closeInputDeviceIfUnused();
        notify();
        return true;
    }

    if (! isAudioTrack (*track))
        return false;
    if (inputMonitorTrack() == track)
        return true;

    if (! recordTestInput_ && ! juce::RuntimePermissions::isGranted (juce::RuntimePermissions::recordAudio))
    {
        // 처음 한 번: 권한을 묻고, 허용하면 이어서 켠다
        const auto id = track->itemID;
        juce::RuntimePermissions::request (juce::RuntimePermissions::recordAudio, [this, id, notify] (bool granted)
        {
            auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, id));
            if (granted && t != nullptr)
                setInputMonitor (t);
            else if (! granted)
            {
                lastRecordError_ = juce::String::fromUTF8 ("마이크 권한이 없어서 입력을 들을 수 없어요. 설정에서 권한을 허용해 주세요.");
                notify();
            }
        });
        return false;
    }

    if (! openInputDevice())
    {
        notify();
        return false;
    }

    // 얼린 트랙은 렌더해 둔 소리만 나오므로 녹여서 이펙트를 다시 살린다
    if (isFreezing (*track))
        cancelFreeze (*track);
    if (isTrackFrozen (*track))
        setTrackFrozen (*track, false);

    newTransaction ("Input monitoring");
    for (auto* p : monitorPluginsIn (*edit_))
        p->deleteFromParent(); // 다른 트랙에 물려 있던 것, 되돌리기·복제로 남은 것

    auto plugin = edit_->getPluginCache().createNewPlugin (InputMonitorPlugin::xmlTypeName, {});
    if (plugin == nullptr)
    {
        closeInputDeviceIfUnused();
        return false;
    }
    track->pluginList.insertPlugin (plugin, 0, nullptr); // 맨 앞: 뒤의 이펙트를 모두 거친다
    bus.reset();
    bus.setActive (plugin->itemID.getRawID());
    if (recDeviceManager_ != nullptr)
    {
        recDeviceManager_->removeAudioCallback (&bus);
        recDeviceManager_->addAudioCallback (&bus);
    }
    notify();
    return true;
}

void Session::pollInputMonitor()
{
    auto& bus = InputMonitorBus::shared();
    if (bus.activeId() == 0 || edit_ == nullptr || inputMonitorTrack() != nullptr)
        return;

    // 켜 두었던 모니터 플러그인이 사라졌다 (되돌리기·트랙 삭제).
    // 되돌리기로 앞서 듣던 트랙의 것이 돌아와 있으면 그쪽으로 옮겨 듣고, 아무것도 없으면 입력도 닫는다
    if (const auto left = monitorPluginsIn (*edit_); ! left.isEmpty())
    {
        bus.reset();
        bus.setActive (left.getFirst()->itemID.getRawID());
    }
    else
    {
        bus.setActive (0);
        if (recDeviceManager_ != nullptr)
            recDeviceManager_->removeAudioCallback (&bus);
        closeInputDeviceIfUnused();
    }
    notifySelection();
}

float Session::recordInputLevel()
{
    return recorder_ != nullptr && recAudio_ ? recorder_->level() : 0.0f;
}

te::WaveAudioClip* Session::stopAudioRecording()
{
    if (! recAudio_)
        return nullptr;

    double inputLatencyMs = 0.0;
    if (recDeviceManager_ != nullptr)
    {
        if (auto* d = recDeviceManager_->getCurrentAudioDevice())
            inputLatencyMs = 1000.0 * d->getInputLatencyInSamples() / juce::jmax (1.0, d->getCurrentSampleRate());
        recDeviceManager_->removeAudioCallback (recorder_.get());
    }

    double outputLatencyMs = 0.0;
    if (auto* d = deviceManager().getCurrentAudioDevice())
        outputLatencyMs = 1000.0 * (d->getOutputLatencyInSamples() + d->getCurrentBufferSizeSamples()) / juce::jmax (1.0, d->getCurrentSampleRate());

    const auto startBeat = recStartBeat_;
    const auto startMs = recStartMs_;
    const auto bpmAtStart = recBpm_;
    const auto trackId = recTrackId_;
    const auto punched = recPunch_;
    const auto punchOutBeat = recPunchOutBeat_;
    {
        const juce::ScopedLock sl (recLock_);
        recording_ = false;
        MetronomeBus::shared().recording = false;
        recAudio_ = false;
        recPunch_ = false;
    }
    closeInputDeviceIfUnused(); // 입력 모니터링이 쓰고 있으면 열어 둔다

    ++countInGeneration_; // 세는 중에 멈췄으면 예약해 둔 일을 무른다
    resumeSuspendedLoop();
    if (countInForcedClick_)
    {
        MetronomeBus::shared().forced = false;
        countInForcedClick_ = false;
    }
    const auto file = recorder_->file();
    const auto rate = recorder_->sampleRate();
    const auto firstMs = recorder_->firstBlockMs();
    const auto samples = recorder_->stop();
    recorder_.reset();

    const auto notify = [this] { notifySelection(); };
    auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, trackId));
    if (! recAudioTargets_.contains (trackId))
        recAudioTargets_.insert (0, trackId);
    if (track == nullptr || samples < (juce::int64) (rate * 0.1))
    {
        file.deleteFile();
        if (track != nullptr)
            lastRecordError_ = juce::String::fromUTF8 ("입력이 들어오지 않았어요. 마이크나 오디오 인터페이스를 확인해 주세요.");
        notify();
        return nullptr;
    }

    // 놓을 자리: 녹음을 시작한 박에서, 입력이 실제로 들어오기 시작한 만큼 뒤로,
    // 그리고 들은 소리(출력 지연)와 받은 소리(입력 지연)만큼 앞으로 당긴다 (연주가 박에 맞게)
    const auto offsetMs = (firstMs > 0.0 ? firstMs - startMs : 0.0) - inputLatencyMs - outputLatencyMs;
    const auto at = juce::jmax (0.0, startBeat + offsetMs / 1000.0 * bpmAtStart / 60.0);

    // 트랙마다 고른 입력 채널만 떼어 낸 파일 (입력 1+2 면 원래 파일 그대로)
    const auto channelFile = [&] (int channel) -> juce::File
    {
        if (channel == 0)
            return file;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr)
            return file;
        const auto source = juce::jmin ((int) reader->numChannels, channel) - 1;
        const auto out = file.getSiblingFile (".recording-" + juce::String (channel) + ".wav");
        out.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (out);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (reader->sampleRate).withNumChannels (1).withBitsPerSample (24));
        if (writer == nullptr)
            return file;
        juce::AudioBuffer<float> buffer ((int) reader->numChannels, 32768);
        for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += buffer.getNumSamples())
        {
            const auto n = (int) juce::jmin ((juce::int64) buffer.getNumSamples(), reader->lengthInSamples - pos);
            reader->read (&buffer, 0, n, pos, true, true);
            writer->writeFromAudioSampleBuffer (buffer.getNumChannels() > 1 ? juce::AudioBuffer<float> (buffer.getArrayOfWritePointers() + source, 1, n)
                                                                              : juce::AudioBuffer<float> (buffer.getArrayOfWritePointers(), 1, n), 0, n);
        }
        writer.reset();
        return out;
    };

    te::WaveAudioClip* firstClip = nullptr;
    te::AudioTrack* firstTrack = nullptr;
    std::vector<juce::File> extracted;
    batch (punched ? "Punch record" : "Record audio", [&]
    {
    for (const auto& targetId : recAudioTargets_)
    {
        auto* target = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, targetId));
        if (target == nullptr)
            continue;
        auto* track = target;
        te::WaveAudioClip* clip = nullptr;
        const auto source = channelFile (recAudioTargets_.size() > 1 || inputChannelOf (*track) != 0 ? inputChannelOf (*track) : 0);
        if (source != file)
            extracted.push_back (source);
        if (punched)
        {
            // 펀치: 그 구간에 있던 소리는 새 녹음으로 바뀐다 (겹쳐서 같이 들리지 않게 그 구간만 도려낸다)
            const te::TimeRange range (te::TimePosition::fromSeconds (beatsToSeconds (startBeat)),
                                       te::TimePosition::fromSeconds (beatsToSeconds (punchOutBeat)));
            juce::Array<te::Clip*> under;
            for (auto* c : track->getClips())
                if (dynamic_cast<te::WaveAudioClip*> (c) != nullptr && c->getEditTimeRange().intersects (range))
                    under.add (c);
            for (auto* c : under)
                te::deleteRegionOfClip (*c, range);
        }

        juce::FileInputStream in (source);
        if (in.openedOk())
            clip = importAudio (in, "Rec " + juce::Time::getCurrentTime().formatted ("%H.%M.%S") + ".wav", at, track);

        // 펀치 구간을 넘겨 받은 꼬리(자동 정지가 조금 늦게 걸린 만큼)는 잘라 구간에 딱 맞춘다
        if (clip != nullptr && punched)
        {
            const auto end = juce::jmin (clipStartBeat (*clip) + clipLengthBeats (*clip), punchOutBeat);
            if (end > clipStartBeat (*clip) + 0.01)
                clip->setEnd (te::TimePosition::fromSeconds (beatsToSeconds (end)), true);
        }

    // 루프 녹음: 파일에는 여러 바퀴가 이어져 있다. 리전을 루프 구간에 맞추고 마지막으로 끝까지 돈 바퀴를 들려준다
    if (clip != nullptr && recAudioLoop_)
    {
        const auto loopLen = recAudioLoopEnd_ - recAudioLoopStart_;
        const auto total = samples / rate * bpmAtStart / 60.0;      // 녹음한 길이 (박)
        const auto lead = at - recAudioLoopStart_;   // 루프 처음보다 늦게(+) 또는 지연 보정으로 조금 이르게(-) 놓인 만큼
        const auto firstPass = recAudioLoopEnd_ - at;                 // 첫 바퀴에서 녹음된 길이
        // 테이크 0 = 첫 바퀴(루프 처음에서 시작했을 때만), 그 뒤로 한 바퀴씩. 절반도 못 돈 마지막 바퀴는 버린다
        const auto firstIsWhole = lead < 0.25; // 지연 보정으로 조금 어긋난 것은 온전한 첫 바퀴로 본다
        const auto later = (int) std::floor ((total - firstPass) / loopLen + 0.5);
        const auto count = (firstIsWhole ? 1 : 0) + juce::jmax (0, later);
        if (total > firstPass + loopLen * 0.5 && count >= 1)
        {
            const auto secondsPerBeat = 60.0 / bpmAtStart;
            // 파일 안에서 "루프 처음"에 해당하는 자리 (테이크 0 기준). 첫 바퀴를 버리면 둘째 바퀴가 테이크 0
            const auto base = (firstIsWhole ? -lead : firstPass) * secondsPerBeat;
            clip->state.setProperty ("pdTakeBase", base, &undoManager());
            clip->state.setProperty ("pdTakeLen", loopLen * secondsPerBeat, &undoManager());
            clip->state.setProperty ("pdTakeCount", count, &undoManager());
            const auto last = count - 1;
            clip->state.setProperty ("pdTake", last, &undoManager());
            const auto start = te::TimePosition::fromSeconds (beatsToSeconds (recAudioLoopStart_));
            const auto end = te::TimePosition::fromSeconds (beatsToSeconds (recAudioLoopEnd_));
            clip->setPosition ({ { start, end }, te::TimeDuration::fromSeconds (juce::jmax (0.0, base + last * loopLen * secondsPerBeat)) });
        }
    }
        if (firstClip == nullptr && clip != nullptr)
        {
            firstClip = clip;
            firstTrack = track;
        }
    }
    });
    file.deleteFile();
    for (auto& f : extracted)
        f.deleteFile();
    recAudioLoop_ = false;
    recAudioTargets_.clear();
    if (firstClip != nullptr)
        select (firstTrack, firstClip);
    notify();
    return firstClip;
}

int Session::clipTakeCount (const te::Clip& clip) const { return juce::jmax (0, (int) clip.state.getProperty ("pdTakeCount", 0)); }
int Session::clipTake (const te::Clip& clip) const { return (int) clip.state.getProperty ("pdTake", 0); }

void Session::setClipTake (te::Clip& clip, int take)
{
    const auto count = clipTakeCount (clip);
    if (count < 2)
        return;
    take = juce::jlimit (0, count - 1, take);
    const auto current = clipTake (clip);
    if (take == current)
        return;
    newTransaction ("Choose take");
    // 잘라 낸 조각도 제 자리의 소리를 유지하도록, 지금 오프셋에서 테이크 길이의 배수만큼만 옮긴다
    const auto len = (double) clip.state.getProperty ("pdTakeLen", 0.0);
    auto pos = clip.getPosition();
    pos.offset = te::TimeDuration::fromSeconds (juce::jmax (0.0, pos.getOffset().inSeconds() + (take - current) * len));
    clip.setPosition (pos);
    clip.state.setProperty ("pdTake", take, &undoManager());
}

std::vector<te::AudioClipBase*> Session::takeGroup (te::Clip& clip)
{
    std::vector<te::AudioClipBase*> group;
    auto* audio = dynamic_cast<te::AudioClipBase*> (&clip);
    auto* track = dynamic_cast<te::ClipTrack*> (clip.getTrack());
    if (audio == nullptr || track == nullptr || clipTakeCount (clip) < 2)
        return group;
    const auto file = audio->getAudioFile().getFile();
    const auto len = (double) clip.state.getProperty ("pdTakeLen", 0.0);
    for (auto* c : track->getClips())
        if (auto* a = dynamic_cast<te::AudioClipBase*> (c))
            if (clipTakeCount (*a) >= 2 && a->getAudioFile().getFile() == file && std::abs ((double) a->state.getProperty ("pdTakeLen", 0.0) - len) < 1.0e-6)
                group.push_back (a);
    std::sort (group.begin(), group.end(), [this] (auto* a, auto* b) { return clipStartBeat (*a) < clipStartBeat (*b); });
    return group;
}

double Session::takeSourceSeconds (const te::Clip& piece, int take, double beat) const
{
    const auto len = (double) piece.state.getProperty ("pdTakeLen", 0.0);
    const auto base = (double) piece.state.getProperty ("pdTakeBase", 0.0);
    // 이 조각의 처음이 루프 안의 몇 초인지 (오프셋 = 바탕 + 테이크 × 길이 + 루프 안 시각)
    const auto loopTimeAtStart = piece.getPosition().getOffset().inSeconds() - base - clipTake (piece) * len;
    const auto since = beatsToSeconds (beat) - beatsToSeconds (clipStartBeat (piece));
    return base + take * len + loopTimeAtStart + since;
}

void Session::compTake (te::Clip& anyPiece, double fromBeat, double toBeat, int take)
{
    if (toBeat < fromBeat)
        std::swap (fromBeat, toBeat);
    auto* track = dynamic_cast<te::ClipTrack*> (anyPiece.getTrack());
    if (track == nullptr || clipTakeCount (anyPiece) < 2 || toBeat - fromBeat < 1.0e-3)
        return;
    take = juce::jlimit (0, clipTakeCount (anyPiece) - 1, take);
    batch ("Comp takes", [&]
    {
        // 1) 구간 끝에서 자른다 (구간 안의 조각만 고르게)
        for (auto edge : { fromBeat, toBeat })
            for (auto* piece : takeGroup (anyPiece))
                if (edge > clipStartBeat (*piece) + 1.0e-4 && edge < clipStartBeat (*piece) + clipLengthBeats (*piece) - 1.0e-4)
                {
                    splitClip (*piece, edge);
                    break;
                }
        // 2) 구간 안 조각을 그 테이크로
        auto group = takeGroup (anyPiece);
        for (auto* piece : group)
        {
            const auto mid = clipStartBeat (*piece) + clipLengthBeats (*piece) * 0.5;
            if (mid > fromBeat && mid < toBeat)
                setClipTake (*piece, take);
        }
        // 3) 같은 테이크로 바로 이어지는 조각은 하나로 (잘게 쪼개지지 않게)
        group = takeGroup (anyPiece);
        for (size_t i = 0; i + 1 < group.size();)
        {
            auto* a = group[i];
            auto* b = group[i + 1];
            const auto aEnd = clipStartBeat (*a) + clipLengthBeats (*a);
            if (clipTake (*a) == clipTake (*b) && std::abs (aEnd - clipStartBeat (*b)) < 1.0e-4)
            {
                const auto end = b->getPosition().getEnd();
                deleteClip (*b);
                a->setEnd (end, false);
                group.erase (group.begin() + (long) i + 1);
                continue;
            }
            ++i;
        }
        // 4) 이음매에 짧은 페이드 (딸깍 없게)
        group = takeGroup (anyPiece);
        const auto fade = te::TimeDuration::fromSeconds (0.006);
        for (size_t i = 0; i < group.size(); ++i)
        {
            group[i]->setFadeIn (i > 0 ? fade : te::TimeDuration());
            group[i]->setFadeOut (i + 1 < group.size() ? fade : te::TimeDuration());
        }
    });
}

te::MidiClip* Session::stopRecording()
{
    if (inputOpening_)
    {
        // 마이크를 여는 중이었다: 열려도 녹음하지 않는다
        inputOpening_ = false;
        ++inputOpenGeneration_;
        notifySelection();
    }
    if (recAudio_)
    {
        stopAudioRecording();
        return nullptr;
    }
    if (! recording_)
        return nullptr;

    const auto notes = recordedSoFar();
    const auto controllers = recordedControllersSoFar();
    const auto punched = recPunch_;
    const auto endBeat = punched ? juce::jmin (recordingNowBeat(), recPunchOutBeat_) : recordingNowBeat();
    const auto unwrappedEnd = unwrappedBeatAtTime (juce::Time::getMillisecondCounterHiRes());
    {
        const juce::ScopedLock sl (recLock_);
        recording_ = false;
        MetronomeBus::shared().recording = false;
        recPunch_ = false;
        recEvents_.clear();
    }
    ++countInGeneration_; // 예약해 둔 일(펀치 자동 정지, 세는 동안의 메트로놈)을 무른다
    resumeSuspendedLoop();
    if (countInForcedClick_)
    {
        MetronomeBus::shared().forced = false;
        countInForcedClick_ = false;
    }
    for (auto& d : recDevices_)
        if (d != nullptr)
            d->keyboardState.removeListener (&midiRecordListener_);
    recDevices_.clear();

    auto* track = recordingTrack();
    te::MidiClip* clip = nullptr;
    if (track != nullptr && ! notes.empty())
    {
        const auto bars = barMap(); // 리전은 마디 선에 맞춘다 (박자 변화를 따라)
        double from = bars.floorToBar (recStartBeat_);
        double to = bars.ceilToBar (juce::jmax (endBeat, recStartBeat_ + 0.01));
        for (const auto& n : notes)
        {
            from = juce::jmin (from, bars.floorToBar (n.startBeat));
            to = juce::jmax (to, bars.ceilToBar (n.startBeat + n.lengthBeats));
        }
        if (recLoop_ && (recWrapped_ || unwrappedEnd >= recLoopEnd_))
        {
            from = juce::jmin (from, recLoopStart_);
            to = juce::jmax (recLoopEnd_, juce::jmin (to, recLoopEnd_));
        }
        if (punched)
        {
            // 펀치: 리전은 펀치 구간(을 담는 마디)만
            from = bars.floorToBar (recStartBeat_);
            to = bars.ceilToBar (recPunchOutBeat_);
        }
        to = juce::jmax (to, bars.barStart (bars.barAt (from) + 1));

        // 병합 녹음: 녹음한 구간과 겹치는 MIDI 리전이 있으면 새 리전 대신 그 리전에 합친다 (끝이 모자라면 늘린다)
        te::MidiClip* mergeInto = nullptr;
        if (midiMerge_)
        {
            const auto firstNote = notes.front().startBeat;
            for (auto* c : track->getClips())
                if (auto* m = dynamic_cast<te::MidiClip*> (c); m != nullptr && c->getClipSlot() == nullptr && ! isSessionPlayer (*c))
                {
                    const auto s0 = clipStartBeat (*m), s1 = s0 + clipLengthBeats (*m);
                    if (firstNote >= s0 - 1.0e-6 && firstNote < s1)
                        mergeInto = m;
                }
        }
        if (mergeInto != nullptr)
        {
            batch ("Record", [&]
            {
                const auto start = clipStartBeat (*mergeInto);
                auto end = start + clipLengthBeats (*mergeInto);
                for (const auto& n : notes)
                    end = juce::jmax (end, bars.ceilToBar (n.startBeat + n.lengthBeats));
                if (end > start + clipLengthBeats (*mergeInto) + 1.0e-6)
                    mergeInto->setEnd (te::TimePosition::fromSeconds (beatsToSeconds (end)), true);
                auto& seq = mergeInto->getSequence();
                const auto offset = mergeInto->getOffsetInBeats().inBeats();
                for (const auto& n : notes)
                    if (n.startBeat >= start)
                        seq.addNote (n.pitch, beatPos (n.startBeat - start + offset), beatLen (n.lengthBeats), n.velocity, 0, &undoManager());
                for (const auto& cc : controllers)
                    if (cc.beat >= start && cc.beat < end)
                        seq.addControllerEvent (beatPos (cc.beat - start + offset), cc.type,
                                                cc.type == te::MidiControllerEvent::pitchWheelType ? cc.value : (cc.value << 7), &undoManager());
                clip = mergeInto;
            });
        }
        else
        batch ("Record", [&]
        {
            const te::TimeRange range (te::TimePosition::fromSeconds (beatsToSeconds (from)), te::TimePosition::fromSeconds (beatsToSeconds (to)));
            auto c = track->insertMIDIClip (track->getName(), range, nullptr);
            if (c == nullptr)
                return;
            auto& seq = c->getSequence();
            for (const auto& n : notes)
                if (n.startBeat >= from && n.startBeat < to)
                    seq.addNote (n.pitch, beatPos (n.startBeat - from), beatLen (juce::jmin (n.lengthBeats, to - n.startBeat)),
                                 n.velocity, 0, &undoManager());
            for (const auto& cc : controllers)
                if (cc.beat >= from && cc.beat < to)
                    seq.addControllerEvent (beatPos (cc.beat - from), cc.type,
                                            cc.type == te::MidiControllerEvent::pitchWheelType ? cc.value : (cc.value << 7), &undoManager());
            clip = c.get();
        });
    }

    if (clip != nullptr)
        select (track, clip);
    else
        notifySelection();

    return clip;
}

void Session::previewController (int type, int value)
{
    const auto bend = type == te::MidiControllerEvent::pitchWheelType;
    value = juce::jlimit (0, bend ? 16383 : 127, value);
    flashbackController (type, value);
    {
        const juce::ScopedLock sl (recLock_);
        if (recording_ && ! recAudio_)
        {
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (now >= recStartMs_ && ! (recPunch_ && now >= recPunchOutMs_))
                recEvents_.push_back ({ now, value, 0, true, type });
        }
    }
    if (auto* t = selectedTrack())
        t->injectLiveMidiMessage (bend ? juce::MidiMessage::pitchWheel (1, value) : juce::MidiMessage::controllerEvent (1, type, value), previewSource_);
}

std::vector<Session::RecordedController> Session::recordedControllersSoFar() const
{
    std::vector<RecEvent> events;
    {
        const juce::ScopedLock sl (recLock_);
        events = recEvents_;
    }
    std::vector<RecordedController> out;
    for (const auto& e : events)
        if (e.controller >= 0)
        {
            const auto beat = beatAtTime (e.timeMs);
            if (recLoop_ && beat >= recLoopEnd_)
                continue;
            out.push_back ({ beat, e.controller, e.pitch });
        }
    return out;
}

void Session::previewNoteOn (int pitch, int velocity)
{
    pitch = juce::jlimit (0, 127, pitch);
    flashbackNote (pitch, juce::jlimit (1, 127, velocity), true);
    recordEventAt (juce::Time::getMillisecondCounterHiRes(), pitch, juce::jlimit (1, 127, velocity), true);
    if (auto* t = selectedTrack())
    {
        t->injectLiveMidiMessage (juce::MidiMessage::noteOn (1, pitch, (juce::uint8) juce::jlimit (1, 127, velocity)), previewSource_);
        heldPreviewNotes_.addIfNotAlreadyThere (pitch);
    }
}

void Session::previewNoteOff (int pitch)
{
    pitch = juce::jlimit (0, 127, pitch);
    flashbackNote (pitch, 0, false);
    recordEventAt (juce::Time::getMillisecondCounterHiRes(), pitch, 0, false);
    if (auto* t = selectedTrack())
        t->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, pitch), previewSource_);

    heldPreviewNotes_.removeFirstMatchingValue (pitch);
}

void Session::allPreviewNotesOff()
{
    if (edit_ == nullptr)
        return;

    if (auto* t = selectedTrack())
        for (auto pitch : heldPreviewNotes_)
            t->injectLiveMidiMessage (juce::MidiMessage::noteOff (1, pitch), previewSource_);

    heldPreviewNotes_.clear();
}

double Session::outputLatencyMs() const
{
    if (auto* device = engine_.getDeviceManager().deviceManager.getCurrentAudioDevice())
    {
        const auto sr = device->getCurrentSampleRate();
        if (sr > 0.0)
            return 1000.0 * (device->getCurrentBufferSizeSamples() + device->getOutputLatencyInSamples()) / sr;
    }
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

//==============================================================================
void Session::seedDemo()
{
    // 4마디, Am - Am - F - G. 뽕짝 옥타브 베이스 + 뒷박 건반 + 패드 + 리드.
    const int roots[] = { 45, 45, 41, 43 };
    const int chords[4][3] = { { 57, 60, 64 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };

    auto* bass = addInstrumentTrack (InstrumentPreset::bass);
    auto* keys = addInstrumentTrack (InstrumentPreset::keys);
    auto* pad = addInstrumentTrack (InstrumentPreset::pad);
    auto* lead = addInstrumentTrack (InstrumentPreset::lead);
    setVolumeDb (*pad, -4.0f, false);

    auto* bassClip = createClip (*bass, 0.0, 16.0);
    auto* keysClip = createClip (*keys, 0.0, 16.0);
    auto* padClip = createClip (*pad, 0.0, 16.0);
    auto* leadClip = createClip (*lead, 0.0, 16.0);

    for (int bar = 0; bar < 4; ++bar)
    {
        for (int i = 0; i < 8; ++i)
            bassClip->getSequence().addNote (roots[bar] + (i % 2 == 0 ? 0 : 12), beatPos (bar * 4.0 + i * 0.5), beatLen (0.25),
                                             i % 2 == 0 ? 112 : 90, 0, nullptr);

        for (int beat = 0; beat < 4; ++beat)
            for (auto pitch : chords[bar])
                keysClip->getSequence().addNote (pitch, beatPos (bar * 4.0 + beat + 0.5), beatLen (0.25), 84, 0, nullptr);

        for (auto pitch : chords[bar])
            padClip->getSequence().addNote (pitch, beatPos (bar * 4.0), beatLen (4.0), 70, 0, nullptr);
    }

    // A단조 펜타토닉 리드 (박, 길이, 음)
    const double melody[][3] = { { 0, 1.5, 76 }, { 1.5, 0.5, 74 }, { 2, 1, 72 }, { 3, 1, 69 },
                                 { 4, 1.5, 72 }, { 5.5, 0.5, 74 }, { 6, 2, 76 },
                                 { 8, 1, 77 }, { 9, 1, 76 }, { 10, 1, 74 }, { 11, 1, 72 },
                                 { 12, 1.5, 74 }, { 13.5, 0.5, 72 }, { 14, 2, 71 } };
    for (const auto& m : melody)
        leadClip->getSequence().addNote ((int) m[2], beatPos (m[0]), beatLen (m[1]), 100, 0, nullptr);

    select (bass, bassClip);
}

void Session::seedCanonDemo()
{
    // 파헬벨 캐논 D장조 (퍼블릭 도메인) 의 8화음 진행 · 베이스 · 첫 선율을 VitaRM 으로. 90 BPM 하프타임, 16마디.
    // 앞 8마디: 패드 · 서브 베이스 · 긴 선율 (하이햇과 킥만), 뒤 8마디: 플럭 아르페지오 · 8분음 선율 · 드럼 전부.
    setBpm (90.0);
    setKey (2, false);

    const int bassLine[8] = { 50, 45, 47, 42, 43, 38, 43, 45 }; // D A B F# G D G A
    const int chords[8][3] = { { 62, 66, 69 }, { 61, 64, 69 }, { 62, 66, 71 }, { 61, 66, 69 },
                               { 62, 67, 71 }, { 62, 66, 69 }, { 62, 67, 71 }, { 61, 64, 69 } };
    // VitaRM 기본 프리셋 번호: 1 Supersaw Lead · 2 Sub Bass · 3 Warm Pad · 4 Pluck
    const auto vital = [this] (const char* name, int program) -> te::AudioTrack*
    {
        auto* t = addBuiltInTrack ("vial", name);
        if (t != nullptr)
            if (auto* inst = instrumentOf (*t))
                setProgram (*inst, program);
        return t;
    };

    auto* drums = addBuiltInTrack ("drums", "Drums");
    auto* bass = vital ("Sub Bass", 2);
    auto* pad = vital ("Pad", 3);
    auto* pluck = vital ("Pluck", 4);
    auto* lead = vital ("Lead", 1);
    // 다 합쳐 꼭대기가 0 dBFS 에 붙지 않게 여유를 둔다 (전에는 -0.4 dB: 기기에서 소리마다 위상이 달라 넘치면 깨진다)
    if (drums != nullptr) setVolumeDb (*drums, -4.0f, false);
    if (bass != nullptr) setVolumeDb (*bass, -2.0f, false);
    if (pad != nullptr) setVolumeDb (*pad, -6.0f, false);
    if (pluck != nullptr) setVolumeDb (*pluck, -7.0f, false);
    if (lead != nullptr) setVolumeDb (*lead, -6.0f, false);

    const double bars = 16.0, len = bars * 4.0;
    auto* drumClip = drums != nullptr ? createClip (*drums, 0.0, len) : nullptr;
    auto* bassClip = bass != nullptr ? createClip (*bass, 0.0, len) : nullptr;
    auto* padClip = pad != nullptr ? createClip (*pad, 0.0, len) : nullptr;
    auto* pluckClip = pluck != nullptr ? createClip (*pluck, 32.0, 32.0) : nullptr;
    auto* leadClip = lead != nullptr ? createClip (*lead, 0.0, len) : nullptr;
    const auto note = [] (te::MidiClip* c, int pitch, double start, double length, int velocity)
    {
        if (c != nullptr)
            c->getSequence().addNote (pitch, beatPos (start - c->getStartBeat().inBeats()), beatLen (length), velocity, 0, nullptr);
    };

    for (int bar = 0; bar < 16; ++bar)
    {
        const int i = bar % 8;
        const double at = bar * 4.0;
        const bool full = bar >= 8;

        // 베이스: 마디 첫 박에 길게, 뒤 8마디는 셋째 박에 옥타브 위를 한 번 더
        note (bassClip, bassLine[i], at, full ? 2.0 : 3.5, 110);
        if (full)
            note (bassClip, bassLine[i] + 12, at + 2.5, 1.0, 96);

        for (auto pitch : chords[i])
            note (padClip, pitch, at, 4.0, 72);

        // 드럼 (36 킥 · 39 클랩 · 42 닫힌 하이햇 · 46 열린 하이햇 · 49 크래시)
        for (int e = 0; e < 8; ++e)
            note (drumClip, e == 7 && full ? 46 : 42, at + e * 0.5, 0.25, e % 2 == 0 ? 92 : 70);
        note (drumClip, 36, at, 0.5, 120);
        if (full || bar >= 4)
            note (drumClip, 39, at + 2.0, 0.5, 112);
        if (full)
            note (drumClip, 36, at + 1.5, 0.5, 100), note (drumClip, 36, at + 2.75, 0.25, 96);
        if (bar == 8)
            note (drumClip, 49, at, 1.0, 110);

        // 플럭: 화음음을 16분음으로 오르내린다 (뒤 8마디)
        if (full)
        {
            const int arp[8] = { chords[i][0] + 12, chords[i][1] + 12, chords[i][2] + 12, chords[i][1] + 24,
                                 chords[i][2] + 12, chords[i][1] + 12, chords[i][0] + 12, chords[i][1] + 12 };
            for (int s = 0; s < 16; ++s)
                note (pluckClip, arp[s % 8], at + s * 0.25, 0.22, s % 4 == 0 ? 100 : 78);
        }
    }

    // 선율: 앞 8마디는 캐논 첫 선율 (F# E D C# B A B C#, 마디마다 한 음), 뒤 8마디는 8분음으로 움직인다
    const int slow[8] = { 78, 76, 74, 73, 71, 69, 71, 73 };
    for (int bar = 0; bar < 8; ++bar)
        note (leadClip, slow[bar], bar * 4.0, 3.75, 96);
    const int fast[8][8] = { { 74, 78, 81, 79, 78, 74, 78, 76 }, { 74, 71, 74, 69, 67, 71, 69, 67 },
                             { 71, 74, 78, 74, 76, 74, 73, 71 }, { 73, 69, 73, 78, 76, 73, 69, 73 },
                             { 71, 74, 79, 78, 76, 74, 71, 74 }, { 74, 78, 81, 78, 76, 74, 73, 74 },
                             { 71, 74, 76, 79, 78, 76, 74, 71 }, { 73, 76, 81, 79, 76, 73, 69, 73 } };
    for (int bar = 0; bar < 8; ++bar)
        for (int e = 0; e < 8; ++e)
            note (leadClip, fast[bar][e], (8 + bar) * 4.0 + e * 0.5, 0.45, e % 2 == 0 ? 104 : 88);

    setLoopRange (0.0, len);
    if (lead != nullptr)
        select (lead, leadClip);
}

} // namespace pd
