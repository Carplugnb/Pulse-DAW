// 녹음: MIDI · 오디오 · 카운트인 · 펀치 · 입력 듣기, 그리고 화면 건반으로 바로 연주하기
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "AudioBoost.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "Metronome.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace tracktion::inline engine
{
extern std::atomic<int> pulseKeepMidiDevices; // tools/patch_tracktion.sh 11번
}

namespace pd
{

Session::RecordingFlag& Session::RecordingFlag::operator= (bool now)
{
    if (now != on)
        te::pulseKeepMidiDevices += now ? 1 : -1;
    on = now;
    return *this;
}

/** 입력 전용 장치를 연다: 고른 장치가 있으면 그것, 없거나 안 열리면 기기가 고르는 것. 두 채널부터 해 보고, 안 되면 한 채널. 틀리면 까닭. */
static juce::String openInputOn (juce::AudioDeviceManager& m, const juce::String& wanted)
{
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.inputDeviceName = wanted;
    juce::String error;
    for (const auto channels : { 2, 1 })
    {
        error = m.initialise (channels, 0, nullptr, true, {}, wanted.isNotEmpty() ? &setup : nullptr);
        if (error.isEmpty() && m.getCurrentAudioDevice() != nullptr)
            return {};
    }
    return error.isNotEmpty() ? error : juce::String ("no input");
}

/** 입력 장치를 닫는 데 안드로이드에서 0.2~0.3초 걸린다 (S24 에서 녹음을 멈출 때마다 화면이 260ms 굳었다): 뒤에서 닫고, 관리자는 화면 스레드에서 지운다 */
static void closeLater (std::unique_ptr<juce::AudioDeviceManager> manager)
{
    juce::Thread::launch ([closing = std::shared_ptr<juce::AudioDeviceManager> (std::move (manager))]() mutable
    {
        closing->closeAudioDevice();
        juce::MessageManager::callAsync ([closing = std::move (closing)] {});
    });
}

bool Session::isCountingIn() const
{
    return recording_ && juce::Time::getMillisecondCounterHiRes() < recStartMs_;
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
            callLater ((int) (recPunchOutMs_ - juce::Time::getMillisecondCounterHiRes()) + 40, [this, generation]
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
    {
        prepareDrumKits();
        audioboost::expectLoad();
        edit_->getTransport().play (false);
    }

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
    callLater ((int) ms + 30, [this, generation]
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
        // 관리자는 화면 스레드에서 만들고 지운다 (JUCE 의 MIDI 장치 목록이 화면 스레드만 받는다). 오래 걸리는 장치 열기만 뒤에서
        auto made = std::make_shared<std::unique_ptr<juce::AudioDeviceManager>> (std::make_unique<juce::AudioDeviceManager>());
        juce::Thread::launch ([this, generation, id, alive = alive_, wanted = inputDeviceToOpen(), manager = std::move (made)]() mutable
        {
            const auto error = openInputOn (**manager, wanted);
            juce::MessageManager::callAsync ([this, generation, id, alive, manager = std::move (manager), error]
            {
                if (! *alive)
                    return;
                if (generation != inputOpenGeneration_)
                {
                    closeLater (std::move (*manager)); // 그 사이 취소했다
                    return;
                }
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
                else
                    closeLater (std::move (*manager)); // 그 사이 입력 모니터링이 열었다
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
            callLater ((int) prerollMs, [this, generation]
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
            callLater ((int) (recPunchOutMs_ - juce::Time::getMillisecondCounterHiRes()) + 40, [this, generation]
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
    {
        prepareDrumKits();
        audioboost::expectLoad();
        edit_->getTransport().play (false);
    }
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
    if (const auto error = openInputOn (*manager, inputDeviceToOpen()); error.isNotEmpty())
    {
        lastRecordError_ = juce::String::fromUTF8 ("오디오 입력을 열 수 없어요") + " (" + error + ")";
        return false;
    }
    recDeviceManager_ = std::move (manager);
    return true;
}

juce::StringArray Session::audioInputDevices()
{
    auto* type = deviceManager().getCurrentDeviceTypeObject();
    return type != nullptr ? type->getDeviceNames (true) : juce::StringArray();
}

juce::String Session::inputDeviceToOpen()
{
    const auto names = audioInputDevices();
    if (names.contains (inputDevice_))
        return inputDevice_;
   #if JUCE_ANDROID
    // 꽂은 오디오 인터페이스는 이름으로 열어야 입력이 둘 다 보인다 ("기기가 고르는 대로" 는 한 채널이다)
    for (const auto& n : names)
        if (tuning::looksExternal (n))
            return n;
   #endif
    return {};
}

void Session::setAudioInputDevice (const juce::String& name)
{
    if (name == inputDevice_)
        return;
    inputDevice_ = name;
    if (recording_ || recDeviceManager_ == nullptr)
        return; // 다음에 열 때부터
    // 듣고 있던 입력이면 새 장치로 바로 옮긴다
    auto& bus = InputMonitorBus::shared();
    recDeviceManager_->removeAudioCallback (&bus);
    recDeviceManager_->closeAudioDevice();
    recDeviceManager_.reset();
    if (bus.activeId() != 0 && openInputDevice() && recDeviceManager_ != nullptr)
        recDeviceManager_->addAudioCallback (&bus);
    notifySelection();
}

void Session::closeInputDeviceIfUnused()
{
    if (recDeviceManager_ == nullptr || recAudio_ || InputMonitorBus::shared().activeId() != 0)
        return;
    closeLater (std::move (recDeviceManager_));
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
            inputLatencyMs = 1000.0 * audiostream::inputDelay (*d);
        recDeviceManager_->removeAudioCallback (recorder_.get());
    }

    double outputLatencyMs = 0.0;
    if (auto* d = deviceManager().getCurrentAudioDevice())
        outputLatencyMs = 1000.0 * audiostream::outputDelay (*d);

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
    noteLivePlaying();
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

} // namespace pd
