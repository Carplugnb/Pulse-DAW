#!/usr/bin/env bash
# Tracktion Engine 고치기 (Loop Grid 의 편곡 ↔ 칸 바꿈):
#  1) 칸이 시작하는 블록에서 편곡의 MIDI 를 그 자리에서 끊고 노트를 끄는 처리가 오디오 채널이 있는 트랙에서만 돌았다.
#     MIDI 리전만 있는 악기 트랙은 편곡의 노트가 꺼지지 않고 칸의 루프와 겹쳐 울리다가 그대로 걸려 남았다.
#  2) 칸이 돌기 시작한 뒤 메시지 스레드의 타이머(10 Hz)가 playSlotClips 를 켤 때까지 편곡도 같이 돌아,
#     그 사이에 시작한 편곡 노트가 울리고 걸렸다. 칸이 도는 트랙은 그 블록부터 칸만 틀고, 남은 편곡 노트는 끈다.
# 쓰는 법: tools/patch_tracktion.sh <tracktion_engine 의 modules 폴더>   (여러 번 돌려도 된다)
set -euo pipefail
T="$1"
python3 - "$T/tracktion_engine/playback/graph/tracktion_ArrangerLauncherSwitchingNode.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseLauncherSwitch' not in s:
    a = '''    processLauncher (pc, slotStatus);

     if (playArranger)
        processArranger (pc, slotStatus);
}'''
    assert a in s, 'process()'
    s = s.replace(a, '''    processLauncher (pc, slotStatus);

    // pulseLauncherSwitch: once a launched clip is playing, the track plays only its launcher clips,
    // even before the message-thread timer latches playSlotClips. Arranger notes still held are released.
    if (playArranger && ! slotStatus.anyClipsPlaying)
        processArranger (pc, slotStatus);
    else if (arrangerActiveNoteList->areAnyNotesActive())
        MidiNodeHelpers::createNoteOffs (*arrangerActiveNoteList, pc.buffers.midi, midiSourceID, 0.0, getPlayHead().isPlaying());
}''')

    b = '''        // Arranger about to stop so only use some of the buffer and trigger fade out
        if (numSourceChannels > 0)
        {
            const auto endFrame = beatToSamplePosition (slotStatus.beatsUntilQueuedStartTrimmedToBlock,
                                                        editBeatRange.getLength(), numFrames);

            auto destSubView = destAudioView.getFirstChannels (numSourceChannels).getStart (endFrame);
            auto sourceSubView = sourceBuffers.audio.getStart (endFrame);
            arrangerSampleFader->trigger (10);

            if (sourceSubView.getNumFrames() > 0)
            {
                arrangerSampleFader->push (sourceSubView);

                choc::buffer::add (destSubView, sourceSubView);
                launcherSampleFader->applyAt (destAudioView,  endFrame, SampleFader::FadeType::fadeOut);
            }
'''
    assert b in s, 'processArranger()'
    s = s.replace(b, '''        // Arranger about to stop so only use some of the buffer and trigger fade out
        // (pulseLauncherSwitch: the MIDI below also runs for MIDI-only tracks, which have no audio channels)
        {
            const auto endFrame = beatToSamplePosition (slotStatus.beatsUntilQueuedStartTrimmedToBlock,
                                                        editBeatRange.getLength(), numFrames);

            if (numSourceChannels > 0)
            {
                auto destSubView = destAudioView.getFirstChannels (numSourceChannels).getStart (endFrame);
                auto sourceSubView = sourceBuffers.audio.getStart (endFrame);
                arrangerSampleFader->trigger (10);

                if (sourceSubView.getNumFrames() > 0)
                {
                    arrangerSampleFader->push (sourceSubView);

                    choc::buffer::add (destSubView, sourceSubView);
                    launcherSampleFader->applyAt (destAudioView,  endFrame, SampleFader::FadeType::fadeOut);
                }
            }
''')
    open(p, 'w').write(s)
PY
grep -q "pulseLauncherSwitch: once" "$T/tracktion_engine/playback/graph/tracktion_ArrangerLauncherSwitchingNode.cpp"
grep -q "pulseLauncherSwitch: the MIDI" "$T/tracktion_engine/playback/graph/tracktion_ArrangerLauncherSwitchingNode.cpp"

# 3) 저장(Edit::flushState)이 되돌리기 단계를 만들었다: 플러그인이 자기 상태를 트리에 쓸 때 편집의 UndoManager 를
#    써서 (4OSC 는 모듈레이션 표를 지웠다 다시 넣는다) 자동 저장 뒤 첫 되돌리기가 보이지 않는 "저장" 을 되돌렸다.
#    저장하는 동안은 플러그인에 UndoManager 를 주지 않는다. 표시: pulseFlushNoUndo
python3 - "$T/tracktion_engine/plugins/tracktion_Plugin.cpp" "$T/tracktion_engine/model/edit/tracktion_Edit.cpp" <<'PY'
import sys
plugin, edit = sys.argv[1], sys.argv[2]
s = open(plugin).read()
if 'pulseFlushNoUndo' not in s:
    a = """juce::UndoManager* Plugin::getUndoManager() const noexcept
{
    return &edit.getUndoManager();
}"""
    assert a in s, 'Plugin::getUndoManager'
    s = s.replace(a, """// pulseFlushNoUndo: while the Edit is being flushed for saving, plugins write their state without undo
std::atomic<int> pulseFlushNoUndoDepth { 0 };

juce::UndoManager* Plugin::getUndoManager() const noexcept
{
    if (pulseFlushNoUndoDepth.load() > 0 && juce::MessageManager::existsAndIsCurrentThread())
        return nullptr;
    return &edit.getUndoManager();
}""")
    open(plugin, 'w').write(s)
s = open(edit).read()
old_block = """    {
        // pulseFlushNoUndo: saving must not add undo steps
        extern std::atomic<int> pulseFlushNoUndoDepth;
        ++pulseFlushNoUndoDepth;
        for (auto p : getAllPlugins (*this, true))
            p->flushPluginStateToValueTree();

        for (auto m : getAllModifiers (*this))
            m->flushPluginStateToValueTree();
        --pulseFlushNoUndoDepth;
    }
"""
plain = """    for (auto p : getAllPlugins (*this, true))
        p->flushPluginStateToValueTree();

    for (auto m : getAllModifiers (*this))
        m->flushPluginStateToValueTree();
"""
if old_block in s: # 앞 판의 패치 (플러그인 줄만 감쌌다) 를 되돌린다
    s = s.replace(old_block, plain)
if 'pulseFlushNoUndoAll' not in s:
    a = """void Edit::flushState()
{
"""
    assert a in s, 'Edit::flushState'
    s = s.replace(a, """// pulseFlushNoUndo: saving must not add undo steps (plugins, tracks and modifiers all flush through here)
extern std::atomic<int> pulseFlushNoUndoDepth;

void Edit::flushState()
{
    // pulseFlushNoUndoAll
    ++pulseFlushNoUndoDepth;
    const juce::ScopeGuard pulseFlushDone { [] { --pulseFlushNoUndoDepth; } };
""", 1)
    open(edit, 'w').write(s)
PY
grep -q "pulseFlushNoUndo" "$T/tracktion_engine/plugins/tracktion_Plugin.cpp"
grep -q "pulseFlushNoUndoAll" "$T/tracktion_engine/model/edit/tracktion_Edit.cpp"
echo "Tracktion 되돌리기 · Loop Grid 패치 완료"

# 4) 안드로이드에서 소리를 만드는 스레드 (src/engine/AudioBoost.h 에 까닭과 함께 적어 두었다). 표시: pulseAudioThreads
#    - 일꾼 스레드가 시작할 때 앱을 부른다: 앱이 우선순위를 올린다 (엔진의 pthread_setschedparam 은 안드로이드 앱에게 거절된다).
#    - 블록마다 걸린 시간을 앱에 알린다. 엔진이 블록 시간의 80% 를 빈 일로 채우던 것(ScopedSteadyLoad)은 끈다.
python3 - "$T/tracktion_graph/tracktion_graph/tracktion_NodePlayerThreadPools.cpp" "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp" <<'PY'
import sys
pools, devices = sys.argv[1], sys.argv[2]
s = open(pools).read()
if 'pulseAudioThreads' not in s:
    a = """namespace tracktion::inline graph {
"""
    assert s.count(a) == 1, 'NodePlayerThreadPools: namespace'
    s = s.replace(a, a + """
// pulseAudioThreads: called on every worker thread as it starts, so that the host app can raise its priority
// (Android refuses SCHED_RR to apps, so the workers ran at normal priority while the audio thread waited for them).
std::atomic<void (*)()> pulseWorkerStarted { nullptr };
""")
    a = """        juce::WorkgroupToken token;
        workgroup.join (token);
"""
    assert s.count(a) == 5, 'NodePlayerThreadPools: runThread ' + str(s.count(a))
    s = s.replace(a, a + """
        if (auto* pulseStarted = pulseWorkerStarted.load())
            pulseStarted();
""")
    open(pools, 'w').write(s)

s = open(devices).read()
if 'pulseAudioThreads' not in s:
    a = """namespace tracktion::inline engine {
"""
    assert s.count(a) == 1, 'DeviceManager: namespace'
    s = s.replace(a, a + """
// pulseAudioThreads: tells the host app how long every block took (start and end in high-resolution ticks, samples,
// sample rate), on the audio thread. pulseSteadyLoad brings back the idle spinning that filled 80% of every block on Android.
std::atomic<void (*) (juce::int64, juce::int64, int, double)> pulseBlockDone { nullptr };
std::atomic<bool> pulseSteadyLoad { false };

struct PulseBlockTimer
{
    PulseBlockTimer (int n, double r) noexcept : samples (n), rate (r) {}
    ~PulseBlockTimer()
    {
        if (auto* done = pulseBlockDone.load (std::memory_order_relaxed))
            done (start, juce::Time::getHighResolutionTicks(), samples, rate);
    }
    const juce::int64 start = juce::Time::getHighResolutionTicks();
    const int samples;
    const double rate;
};
""")
    a = """   #if JUCE_ANDROID
    const ScopedSteadyLoad load (steadyLoadContext, numSamples);
   #endif
"""
    assert s.count(a) == 1, 'DeviceManager: ScopedSteadyLoad'
    s = s.replace(a, """   #if JUCE_ANDROID
    std::optional<ScopedSteadyLoad> load;
    if (pulseSteadyLoad.load (std::memory_order_relaxed))
        load.emplace (steadyLoadContext, numSamples);
   #endif
    const PulseBlockTimer pulseTimer (numSamples, currentSampleRate);
""")
    open(devices, 'w').write(s)
PY
grep -q "pulseStarted" "$T/tracktion_graph/tracktion_graph/tracktion_NodePlayerThreadPools.cpp"
grep -q "pulseTimer (numSamples" "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp"
echo "Tracktion 오디오 스레드 패치 완료"

# 5) 재생 그래프를 만드는 데 걸린 시간을 앱의 기록(PerfLog)에 남긴다: 새 트랙 · 새 곡에서 화면이 굳는 까닭을 실기기에서 알아보려고.
#    표시: pulseGraphTime
python3 - "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseGraphTime' not in s:
    a = """void EditPlaybackContext::createNode()
{
    CRASH_TRACER
"""
    assert s.count(a) == 1, 'EditPlaybackContext::createNode'
    s = s.replace(a, """// pulseGraphTime: tells the host app how long building the playback graph took (message thread, milliseconds)
std::atomic<void (*) (double)> pulseGraphBuilt { nullptr };

void EditPlaybackContext::createNode()
{
    CRASH_TRACER
    const juce::ScopeGuard pulseTimer { [start = juce::Time::getMillisecondCounterHiRes()]
    {
        if (auto* done = pulseGraphBuilt.load())
            done (juce::Time::getMillisecondCounterHiRes() - start);
    } };
""")
    open(p, 'w').write(s)
PY
grep -q "pulseGraphTime" "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp"
echo "Tracktion 그래프 시간 패치 완료"

# 6) 늘인(템포를 따라가는 · 음높이를 바꾼) 오디오는 렌더해 둔 사본으로 튼다. 사본은 타이머와 뒤의 작업이 만들고, 렌더는 그것을
#    기다린다. 그래서 화면 스레드에서 하는 렌더(여기서 오디오로 만들기 · 마스터링 듣기)는, 사본이 아직 없으면 영영 끝나지 않았다
#    (다른 DAW 의 곡을 막 연 뒤, 또는 안드로이드가 캐시를 비운 뒤). 그 자리에서 만드는 함수를 둔다. 표시: pulseProxyNow
python3 - "$T/tracktion_engine/model/clips/tracktion_AudioClipBase.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseProxyNow' not in s:
    a = """void AudioClipBase::cancelCurrentRender()
{"""
    assert s.count(a) == 1, 'AudioClipBase::cancelCurrentRender'
    s = s.replace(a, """// pulseProxyNow: makes the stretched copy of a clip on the calling (message) thread, if it isn't there yet. A render that
// runs on the message thread waits for that copy, but the timer that starts making it needs the same thread.
bool pulseMakeProxyNow (AudioClipBase& clip)
{
    if (! clip.canUseProxy())
        return true;

    const AudioFile original (clip.getAudioFile()), proxy (clip.getPlaybackFile());

    if (proxy.isNull() || proxy == original || ! original.isValid() || ! clip.isGeneratingPlaybackFile())
        return true;

    auto& manager = clip.edit.engine.getAudioFileManager();

    if (! proxy.getFile().existsAsFile() || manager.proxyGenerator.isProxyBeingGenerated (proxy))
    {
        // A background job for the same file is stopped, not waited for: it may be queued behind one that waits for this thread
        manager.proxyGenerator.deleteProxy (proxy);
        ProxyGeneratorJob job (original, proxy, clip, clip.usesTimeStretchedProxy());
        job.runJob();
    }

    manager.checkFileForChanges (proxy);
    return proxy.isValid();
}

""" + a)
    open(p, 'w').write(s)
PY
grep -q "pulseProxyNow" "$T/tracktion_engine/model/clips/tracktion_AudioClipBase.cpp"
echo "Tracktion 늘인 오디오 패치 완료"

# 7) 새 재생 준비(EditPlaybackContext)는 오디오가 한 블록 지나가기를 화면 스레드에서 기다린다 (1 ms 씩 200번까지). 그런데 장치를
#    막 열었을 때는 화면 스레드가 준비를 마쳐야 오디오가 흐르므로, 기다려도 절대 지나가지 않는다: 앱을 켤 때마다, 백그라운드에서
#    돌아와 곡을 열 때마다 0.2~0.27초를 그냥 쉬었다. 소리가 멈춰 있으면 기다리지 않는다. 표시: pulseNoIdleWait
python3 - "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseNoIdleWait' not in s:
    a = """    for (int i = 200; --i >= 0;)
    {
        juce::Thread::sleep (1);
        if (lastStreamTime != streamTime)
            break;
    }
"""
    assert s.count(a) == 1, 'DeviceManager::addContext'
    s = s.replace(a, """    // pulseNoIdleWait: while the callbacks are suspended (no device, or prepareToStart() is still to come, on this very
    // thread) the stream time can't move, so there is nothing to wait for
    if (isSuspended)
        return;

""" + a)
    open(p, 'w').write(s)
PY
grep -q "pulseNoIdleWait" "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp"
echo "Tracktion 재생 준비 패치 완료"

# 8) 렌더(파일로 내보내기 · 스템 하나하나 · 여기서 오디오로 · 얼리기)는 시작 전에 0.5초를 실제 시간으로 흘려보낸다: 플러그인이 뒤에서
#    샘플을 읽을 틈을 주려는 것이다. Pulse 의 악기 · 효과는 렌더할 때 소리를 다 읽고 나서 연주하므로 필요 없다 (스템 16개면 8초였다).
#    밖의 플러그인(Windows · PC · VST3)이 하나라도 있으면 전처럼 기다린다. 표시: pulseWarmUp
python3 - "$T/tracktion_engine/playback/graph/tracktion_NodeRenderContext.cpp" "$T/tracktion_engine/playback/graph/tracktion_NodeRenderContext.h" <<'PY'
import sys
p, h = sys.argv[1:3]
s = open(p).read()
if 'pulseWarmUp' not in s:
    a = """//==============================================================================
NodeRenderContext::NodeRenderContext (Renderer::RenderTask& owner_, Renderer::Parameters& p,"""
    assert s.count(a) == 1, 'NodeRenderContext::NodeRenderContext'
    s = s.replace(a, """// pulseWarmUp: the blocks before a render are run in real time so that plug-ins can load things in the background. The host app
// knows which hosted plug-ins don't need that (its own ones load everything before they render), and says so here
std::atomic<bool (*) (const juce::PluginDescription&)> pulseReadyToRender { nullptr };

static bool pulseNeedsWarmUp (const Plugin::Array& plugins)
{
    auto* ready = pulseReadyToRender.load();

    for (auto plugin : plugins)
        if (auto external = dynamic_cast<ExternalPlugin*> (plugin))
            if (ready == nullptr || ! ready (external->desc))
                return true;

    return false;
}

""" + a)
    a = """    // Set the realtime property before preparing to play
    Renderer::RenderTask::setAllPluginsRealtime (plugins, r.realTimeRender);
"""
    assert s.count(a) == 1, 'setAllPluginsRealtime'
    s = s.replace(a, "    pulseWarmUpInRealTime = pulseNeedsWarmUp (plugins); // pulseWarmUp\n\n" + a)
    a = """        // for the pre-count blocks, sleep to give things a chance to get going
        juce::Thread::sleep ((int) (blockLength.inSeconds() * 1000));
"""
    assert s.count(a) == 1, 'pre-count sleep'
    s = s.replace(a, """        // for the pre-count blocks, sleep to give things a chance to get going
        if (pulseWarmUpInRealTime)
            juce::Thread::sleep ((int) (blockLength.inSeconds() * 1000));
""")
    open(p, 'w').write(s)
s = open(h).read()
if 'pulseWarmUp' not in s:
    a = "    int numPreRenderBlocks = 0;\n"
    assert s.count(a) == 1, 'numPreRenderBlocks'
    s = s.replace(a, a + "    bool pulseWarmUpInRealTime = true;\n")
    open(h, 'w').write(s)
PY
grep -q "pulseWarmUpInRealTime" "$T/tracktion_engine/playback/graph/tracktion_NodeRenderContext.cpp"
grep -q "pulseWarmUpInRealTime" "$T/tracktion_engine/playback/graph/tracktion_NodeRenderContext.h"
echo "Tracktion 렌더 준비 패치 완료"

# 9) 기본 신스(4OSC)의 파형 표를 만드는 데 0.3초가 들었다: 표 42장마다 배음을 처음부터 sin() 으로 더해서, 4OSC 트랙을 처음 만들 때
#    화면이 그만큼 굳었다. 배음이 가장 적은 표부터 하나씩 더해 가며 만들고, sin 은 한 바퀴를 재어 둔 값을 읽는다 (0.01초).
#    소리는 그대로다 (예전 표와의 차이는 -80 dB 아래). 표시: pulseWaveTables
python3 - "$T/tracktion_engine/utilities/tracktion_Oscillators.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseWaveTables' not in s:
    a = s[s.index("    for (float note = float (tablePerNumNotes) + 0.5f; note < 127; note += float (tablePerNumNotes))\n"):s.index("    auto elapsed = (juce::Time::getCurrentTime() - start);")]
    assert a.count('new juce::dsp::LookupTableTransform<float>') == 3, 'BandlimitedWaveLookupTables'
    s = s.replace(a, """    // pulseWaveTables: every table is the one above it plus some harmonics, so they are made from the highest note down, adding
    // each harmonic once. sin (k * x) is read from one cycle of a sine: the points of a table are at i / (tableSize - 1).
    std::vector<float> notes;

    for (float note = float (tablePerNumNotes) + 0.5f; note < 127; note += float (tablePerNumNotes))
        notes.push_back (note);

    const int cycle = tableSize - 1;
    std::vector<double> sineCycle ((size_t) cycle), sawSum ((size_t) tableSize), triangleSum ((size_t) tableSize);

    for (int i = 0; i < cycle; ++i)
        sineCycle[(size_t) i] = std::sin (juce::MathConstants<double>::twoPi * i / cycle);

    auto makeTable = [tableSize] (const std::vector<double>& sum, double gain)
    {
        return std::make_unique<juce::dsp::LookupTableTransform<float>> ([&sum, gain, tableSize] (float value)
               {
                   return float (gain * sum[(size_t) juce::jlimit (0, tableSize - 1, juce::roundToInt (value * float (tableSize - 1)))]);
               }, 0.0f, 1.0f, (size_t) tableSize);
    };

    constexpr double pi = juce::MathConstants<double>::pi;
    int k = 1;

    for (size_t n = notes.size(); n-- > 0;)
    {
        for (const float freq = getMidiNoteInHertz (notes[n]); freq * float (k) < sr / 2; ++k)
        {
            const double sawGain = double (oddEven (k)) / k;
            const double triangleGain = k % 2 == 0 ? 0.0 : (k % 4 == 1 ? 1.0 : -1.0) / (double (k) * k);
            const int step = k % cycle;

            for (int i = 0, at = 0; i < tableSize; ++i)
            {
                const double value = sineCycle[(size_t) at];
                sawSum[(size_t) i] += sawGain * value;
                triangleSum[(size_t) i] += triangleGain * value;

                if ((at += step) >= cycle)
                    at -= cycle;
            }
        }

        triangleFunctions.insert (0, makeTable (triangleSum, 8.0 / (pi * pi)).release());
        sawUpFunctions.insert (0, makeTable (sawSum, -2.0 / pi).release());
        sawDownFunctions.insert (0, makeTable (sawSum, 2.0 / pi).release());
    }

""")
    for f in ('triangle', 'sawUp', 'sawDown'): # 이제 표를 만드는 데 쓰지 않는다
        assert s.count('static float %s (float phase, float freq, double sampleRate)' % f) == 1, f
        s = s.replace('static float %s (float phase, float freq, double sampleRate)' % f,
                      '[[maybe_unused]] static float %s (float phase, float freq, double sampleRate)' % f)
    open(p, 'w').write(s)
PY
grep -q "pulseWaveTables" "$T/tracktion_engine/utilities/tracktion_Oscillators.cpp"
echo "Tracktion 파형 표 패치 완료"

# 10) 다른 기기와 함께 시작하고 함께 가기 (Ableton Link, src/engine/LinkSync.cpp). 엔진에도 Link 를 쓰는 코드가 있지만, 시작할 때 자리를
#     초와 박을 섞어 계산해서 어긋나고, 그 어긋남을 재생 빠르기를 50% 까지 바꿔 가며 따라잡는다 (오디오의 음이 흔들린다). 그래서 그 코드는
#     꺼 두고 문만 낸다. 표시: pulseSync
#     - 시작을 붙잡아 두기: 자리와 루프를 정해 놓고 (cue), 앱이 "지금" 이라고 할 때 그 블록에서 정확히 그 자리부터 튼다
#     - 블록마다 그 블록이 시작하는 자리를 앱에 알린다: 앱이 아주 조금씩 (setTempoAdjustment) 맞춘다
python3 - "$T/tracktion_graph/tracktion_graph/tracktion_PlayHead.h" "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.h" "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp" "$T/tracktion_engine/playback/tracktion_TransportControl.cpp" "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp" <<'PY'
import sys
head, ctxh, ctx, transport, devices = sys.argv[1:6]

def edit(p, pairs):
    s = open(p).read()
    if 'pulseSync' in s:
        return
    for a, b in pairs:
        assert s.count(a) == 1, (p, s.count(a), a)
        s = s.replace(a, b)
    open(p, 'w').write(s)

edit(head, [("""    /** Starts playback from the last position. */
    void play();
""", """    /** Starts playback from the last position. */
    void play();

    /** pulseSync: the same as play (range, looped), but waits at the start of the range until play() is called. */
    void pulseCue (juce::Range<int64_t> rangeToPlay, bool looped);
"""), ("""inline void PlayHead::play()
{
""", """inline void PlayHead::pulseCue (juce::Range<int64_t> rangeToPlay, bool looped)
{
    speed = 0;
    timelinePlayRange.store (rangeToPlay);
    looping = looped && (rangeToPlay.getLength() > 50);
    setPosition (rangeToPlay.getStart());
}

inline void PlayHead::play()
{
""")])

edit(ctxh, [("""    bool isPlayPending() const;
""", """    bool isPlayPending() const;

    void pulseCancelPlay();     // pulseSync: forgets a postPlay() that hasn't been dispatched yet
""")])

edit(ctx, [("""namespace tracktion::inline engine {
""", """namespace tracktion::inline engine {

// pulseSync: called on the audio thread at the start of every block of an edit that is playing, or whose start has been posted,
// with the time in the edit at which the block starts. A posted start is held until this returns true. (The host app keeps the
// edit in step with other devices here.)
std::atomic<bool (*) (EditPlaybackContext&, double blockStartsAt, bool startIsPosted)> pulseBlockStarting { nullptr };
"""), ("""        // Dispatch pending play
        if (playPending.exchange (false, std::memory_order_acquire))
            playHead.play();
""", """        // pulseSync
        if (auto* starting = pulseBlockStarting.load (std::memory_order_relaxed))
        {
            const bool posted = playPending.load (std::memory_order_acquire);

            if (posted || playHead.isPlaying())
            {
                auto startsAt = tracktion::graph::sampleToTime (playHead.referenceSamplePositionToTimelinePosition (playHead.getReferenceSampleRange().getEnd()),
                                                                getSampleRate());

                if (positionUpdatePending.load (std::memory_order_acquire) && ! pendingPositionJumpTimeValid.load (std::memory_order_relaxed))
                    startsAt = pendingPosition.load (std::memory_order_acquire);

                if (! starting (editPlaybackContext, startsAt, posted) && posted)
                    return;
            }
        }

        // Dispatch pending play
        if (playPending.exchange (false, std::memory_order_acquire))
            playHead.play();
"""), ("""    bool isPlayPending() const
    {
        return playPending.load (std::memory_order_acquire);
    }
""", """    bool isPlayPending() const
    {
        return playPending.load (std::memory_order_acquire);
    }

    void pulseCancelPlay()
    {
        playPending.store (false, std::memory_order_release);
    }
"""), ("""bool EditPlaybackContext::isPlayPending() const
{
""", """void EditPlaybackContext::pulseCancelPlay()
{
    if (nodePlaybackContext)
        nodePlaybackContext->pulseCancelPlay();
}

bool EditPlaybackContext::isPlayPending() const
{
""")])

edit(transport, [("""struct TransportControl::PlayHeadWrapper
{
""", """// pulseSync: asked on the message thread when an edit is about to play from a position (seconds). If it returns true, the start is
// posted, and pulseBlockStarting (tracktion_EditPlaybackContext.cpp) decides when it happens.
std::atomic<bool (*) (Edit&, double startsAt)> pulseHoldStart { nullptr };

struct TransportControl::PlayHeadWrapper
{
    void pulseCue (TimeRange timeRange, bool looped)
    {
        if (auto ph = getNodePlayHead())
            ph->pulseCue (tracktion::toSamples (timeRange, getSampleRate()), looped);
    }

"""), ("""    void stop()
    {
        if (auto ph = getNodePlayHead())
            ph->stop();
    }
""", """    void stop()
    {
        if (transport.playbackContext)
            transport.playbackContext->pulseCancelPlay(); // pulseSync

        if (auto ph = getNodePlayHead())
            ph->stop();
    }
"""), ("""            playHeadWrapper->play ({ transportState->startTime, transportState->endTime }, looping);

            // Post the position change to be dispatched otherwise what we're effectively doing is setting
            // the position for "this" block and it will get incremented the next block, actually starting
            // playback 1 block from the start
            playHeadWrapper->setPosition (position);
""", """            // pulseSync
            auto* hold = pulseHoldStart.load();
            const bool held = hold != nullptr && hold (edit, position.get().inSeconds());

            if (held)
                playHeadWrapper->pulseCue ({ transportState->startTime, transportState->endTime }, looping);
            else
                playHeadWrapper->play ({ transportState->startTime, transportState->endTime }, looping);

            // Post the position change to be dispatched otherwise what we're effectively doing is setting
            // the position for "this" block and it will get incremented the next block, actually starting
            // playback 1 block from the start
            playHeadWrapper->setPosition (position);

            if (held)
                playHeadWrapper->postPlay();
""")])

edit(devices, [("""struct PulseBlockTimer
{
    PulseBlockTimer (int n, double r) noexcept : samples (n), rate (r) {}
""", """// pulseSync: called at the start of every block of the audio device, before any edit is played
std::atomic<void (*) (int numSamples, double sampleRate)> pulseBlockBegins { nullptr };

struct PulseBlockTimer
{
    PulseBlockTimer (int n, double r) noexcept : samples (n), rate (r)
    {
        if (auto* begins = pulseBlockBegins.load (std::memory_order_relaxed))
            begins (n, r);
    }

""")])
PY
for f in tracktion_graph/tracktion_graph/tracktion_PlayHead.h tracktion_engine/playback/tracktion_EditPlaybackContext.h tracktion_engine/playback/tracktion_EditPlaybackContext.cpp \
         tracktion_engine/playback/tracktion_TransportControl.cpp tracktion_engine/playback/tracktion_DeviceManager.cpp; do
    grep -q "pulseSync" "$T/$f"
done
echo "Tracktion 함께 시작 패치 완료"

# 11) MIDI 장치 목록. (1) 켠 뒤 첫 목록을 5ms 뒤에 만들려고 했다가, 곧바로 4초짜리 확인 타이머가 덮어썼다: 꽂아 둔 건반이 4초 동안 안 됐고,
#     그 4초가 되면 목록이 "바뀌어서" 재생 중이던 곡이 멈췄다 (앱을 켜자마자 재생을 누르면 2~4초 만에 꺼졌다). 곡을 열기 전에, 켜는 자리에서
#     바로 만든다 (나중에 만들면 그때 재생 그래프를 한 번 더 만들게 된다). (2) 재생 중에 건반을 꽂거나
#     빼도 (블루투스 건반이 저절로 꺼져도) 곡이 멈췄다. 그래프를 새로 만드는 사이만 소리가 비고 그대로 간다. (3) 녹음 중에는 목록을 건드리지
#     않는다 (끝나면 본다). 표시: pulseMidiList
python3 - "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseMidiList' not in s:
    for a, b in [("""void DeviceManager::initialise (int defaultNumInputs, int defaultNumOutputs)
{
""", """// pulseMidiList: while this is above 0 (the host app is recording), changes of the MIDI devices are left for later
std::atomic<int> pulseKeepMidiDevices { 0 };

void DeviceManager::initialise (int defaultNumInputs, int defaultNumOutputs)
{
"""), ("""    finishedInitialising = true;
    rescanMidiDeviceList();
    rescanWaveDeviceList();
""", """    finishedInitialising = true;
    rescanWaveDeviceList();
"""), ("""    midiRescanIntervalSeconds = engine.getPropertyStorage().getProperty (SettingID::midiScanIntervalSeconds, 4);
    restartMidiCheckTimer();
}
""", """    midiRescanIntervalSeconds = engine.getPropertyStorage().getProperty (SettingID::midiScanIntervalSeconds, 4);
    // pulseMidiList: the first list is made here, before any edit is opened. rescanMidiDeviceList() put it on a timer, which was
    // then restarted for the regular checks: the keyboards were found 4 seconds later, and that stopped what was playing by then.
    onlyRescanMidiOnHardwareChange = false;
    applyNewMidiDeviceList();
}
"""), ("""         && ! newList->hasHardwareChanged (*lastMIDIDeviceList))
        return;

    onlyRescanMidiOnHardwareChange = true;
""", """         && ! newList->hasHardwareChanged (*lastMIDIDeviceList))
        return;

    if (pulseKeepMidiDevices.load() > 0) // pulseMidiList: the next check will find the change again
        return;

    onlyRescanMidiOnHardwareChange = true;
"""), ("""    clearAllContextDevices();

    {
        const std::unique_lock sl (midiInputsMutex);

        std::swap (newMidiIns, midiInputs);
        std::swap (newMidiOuts, midiOutputs);
    }

    reloadAllContextDevices();
""", """    // pulseMidiList: rebuilding the device lists stops the playheads; those that were playing go on from where they were
    std::vector<EditPlaybackContext*> pulsePlaying;

    {
        const std::shared_lock sl (contextLock);

        for (auto c : activeContexts)
            if (c->isPlaying())
                pulsePlaying.push_back (c);
    }

    clearAllContextDevices();

    {
        const std::unique_lock sl (midiInputsMutex);

        std::swap (newMidiIns, midiInputs);
        std::swap (newMidiOuts, midiOutputs);
    }

    reloadAllContextDevices();

    for (auto c : pulsePlaying)
        c->postPlay();
""")]:
        assert s.count(a) == 1, (s.count(a), a)
        s = s.replace(a, b)
    open(p, 'w').write(s)
PY
grep -q "pulsePlaying.push_back" "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp"
echo "Tracktion MIDI 장치 목록 패치 완료"

#     (4) 목록을 한 번 훑는 데 0.2초가 넘으면 엔진이 자동 확인을 끄고 그것을 설정에 적었다: 그 뒤로는 건반을 꽂아도 영영 모른다. 켜는 중에는
#     무엇이든 느리므로 (이제 첫 목록을 켤 때 만든다) 끄지 않는다. 예전에 꺼진 채로 적힌 기기도 다시 켠다. 표시: pulseMidiScanOn
python3 - "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseMidiScanOn' not in s:
    for way in ("input", "output"):
        a = """                TRACKTION_LOG ("MIDI %s scan took " + juce::String (scanTime) + " seconds. Disabling auto-scanning");
                e.getDeviceManager().setMidiDeviceScanIntervalSeconds (0);
""" % way
        assert s.count(a) == 1, way
        s = s.replace(a, """                TRACKTION_LOG ("MIDI %s scan took " + juce::String (scanTime) + " seconds"); // pulseMidiScanOn: goes on scanning
""" % way)
    a = """    midiRescanIntervalSeconds = engine.getPropertyStorage().getProperty (SettingID::midiScanIntervalSeconds, 4);
"""
    assert s.count(a) == 1, 'interval'
    s = s.replace(a, """    // pulseMidiScanOn: a slow scan in an earlier version may have stored 0 here
    midiRescanIntervalSeconds = std::max (4, static_cast<int> (engine.getPropertyStorage().getProperty (SettingID::midiScanIntervalSeconds, 4)));
""")
    open(p, 'w').write(s)
PY
grep -q "pulseMidiScanOn" "$T/tracktion_engine/playback/tracktion_DeviceManager.cpp"

# 12) SoundTouch (LGPL-2.1) 를 빼 놓는다. 템포 세기(TempoDetect) 하나 때문에 늘 함께 컴파일됐는데, 앱은 그 자리를 쓰지 않는다
#     (템포는 src/engine/TempoDetect 가 센다, 늘이고 줄이기는 Signalsmith Stretch). 소스를 닫고 파는 판에 LGPL 코드가
#     섞이지 않게 두 판 모두에서 뺀다 (tools/parts.py 가 본다). 표시: pulseNoSoundTouch
python3 - "$T/tracktion_engine/timestretch/tracktion_TempoDetect.h" "$T/tracktion_engine/tracktion_engine_timestretch.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseNoSoundTouch' not in s:
    for a, b in [
        ('#include "../3rd_party/soundtouch/include/BPMDetect.h"\n', '// pulseNoSoundTouch: SoundTouch (LGPL) is not compiled in. Nothing in Pulse calls this class; the app has its own detector\n'),
        ("    Uses the SoundTouch BPMDetect class to guess the tempo of some audio.\n", "    Kept so that the engine compiles: it never finds a tempo (see pulseNoSoundTouch above).\n"),
        ("""        : numChannels (numChannels_),
          bpmDetect (numChannels, (int) sampleRate)
    {
""", """        : numChannels (numChannels_)
    {
        juce::ignoreUnused (sampleRate);
"""),
        ("        return bpm = bpmDetect.getBpm();\n    }\n\n    /** Returns the last BPM", "        return bpm;\n    }\n\n    /** Returns the last BPM"),
        ("        return bpm = bpmDetect.getBpm();\n", "        return bpm;\n"),
        ("        bpmDetect.inputSamples (interleaved, numSamples);\n", ""),
        ("    soundtouch::BPMDetect bpmDetect;\n", "")]:
        assert s.count(a) == 1, (s.count(a), a)
        s = s.replace(a, b)
    open(p, 'w').write(s)
p = sys.argv[2]
s = open(p).read()
if 'pulseNoSoundTouch' not in s:
    a = '''    #include "3rd_party/soundtouch/source/SoundTouch/BPMDetect.cpp"
    #undef max
    #include "3rd_party/soundtouch/source/SoundTouch/PeakFinder.cpp"
    #undef max
    #include "3rd_party/soundtouch/source/SoundTouch/FIFOSampleBuffer.cpp"

   #if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH
'''
    assert s.count(a) == 1
    s = s.replace(a, '''   #if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH // pulseNoSoundTouch
    #include "3rd_party/soundtouch/source/SoundTouch/BPMDetect.cpp"
    #undef max
    #include "3rd_party/soundtouch/source/SoundTouch/PeakFinder.cpp"
    #undef max
    #include "3rd_party/soundtouch/source/SoundTouch/FIFOSampleBuffer.cpp"
''')
    open(p, 'w').write(s)
PY
grep -q "pulseNoSoundTouch" "$T/tracktion_engine/timestretch/tracktion_TempoDetect.h"
grep -q "pulseNoSoundTouch" "$T/tracktion_engine/tracktion_engine_timestretch.cpp"
echo "SoundTouch 빼기 완료"

# 13) 소리를 만드는 스레드들이 서로를 굶기지 않게, 그리고 가벼울 때는 일꾼을 깨우지 않게 한다 (src/engine/AudioBoost.h 에 까닭).
#     - 오디오 스레드는 일꾼이 맡은 노드를 기다릴 때 계속 돌며 기다렸다. 안드로이드에서 오디오 스레드는 실시간이고 일꾼은 아니라서,
#       오디오 스레드가 일꾼을 밀어낸 바로 그 코어에서 돌며 기다리면 일꾼은 영영 끝내지 못한다. 커널이 1초쯤 뒤에 끼어들 때까지
#       소리가 멈췄다 (갤럭시 S24 · 탭 S10+ 에서 16트랙이 넘는 곡을 틀 때 4초에 한 번꼴). → 잠깐만 돌고, 그 뒤로는 잔다.
#       노드를 끝낸 쪽이 깨운다. 표시: pulseNoStarve
#     - 블록마다 (1초에 500번) 일꾼을 다섯씩 깨웠다. 가벼운 곡에서는 깨우는 값이 나눠 준 일보다 훨씬 커서, 멈춰 있어도 코어
#       하나의 절반을 썼다. → 트는 동안에는 요즘 블록에 든 일의 양만큼만 깨운다. 가벼우면 하나도 깨우지 않고, 예상보다 오래
#       걸리면 그 블록 안에서 모두 깨운다. 렌더(내보내기)는 전처럼 처음부터 모두 쓴다. 표시: pulseLazyWorkers
python3 - "$T/tracktion_graph/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.h" "$T/tracktion_graph/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.cpp" "$T/tracktion_engine/playback/graph/tracktion_TracktionNodePlayer.h" "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp" <<'PY'
import sys
def edit(p, marker, pairs):
    s = open(p).read()
    if marker in s:
        return
    for a, b in pairs:
        assert s.count(a) == 1, (p, s.count(a), a)
        s = s.replace(a, b)
    open(p, 'w').write(s)

header, source, engine, context = sys.argv[1:5]

edit(header, 'pulseLazyWorkers', [
("""    /// Enables or disables latency compensation - it is enabled by default.
    void setLatencyCompensationEnabled (bool);

private:
""", """    /// Enables or disables latency compensation - it is enabled by default.
    void setLatencyCompensationEnabled (bool);

    /** pulseLazyWorkers: for a player that is driven by an audio device. Only as many worker threads are woken as the
        blocks of the last moment needed, none at all for light ones; all of them when a block takes longer than expected.
    */
    void pulseSetLive (bool isLive)     { pulseLive = isLive; }

private:
"""),
("""    std::atomic<size_t> numNodesQueued { 0 };

""", """    std::atomic<size_t> numNodesQueued { 0 };

    // pulseLazyWorkers: how much work the last blocks were (time spent in all Nodes / block length, falling slowly)
    std::atomic<bool> pulseLive { false };
    std::atomic<int64_t> pulseNodeTime { 0 };
    double pulseShare = 0.0;

    // pulseNoStarve: 1 while the thread that calls process() sleeps until a worker finishes something
    std::atomic<int> pulseCallerSleeps { 0 };
    void pulseWaitForWorkers (PreparedNode&);
    void pulseWakeCaller();

"""),
("""    void resetProcessQueue (PreparedNode&);
""", """    void resetProcessQueue (PreparedNode&, int maxThreadsToSignal);
"""),
])

edit(source, 'pulseLazyWorkers', [
("""#define RETURN_MID_NODES_OPTIMISATION 1

namespace tracktion::inline graph {
""", """#if JUCE_ANDROID || JUCE_LINUX
 #include <linux/futex.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

#define RETURN_MID_NODES_OPTIMISATION 1

namespace tracktion::inline graph {

//==============================================================================
namespace
{
    inline int64_t pulseNanoseconds() noexcept
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // pulseLazyWorkers: a thread should not need more than this much of the block length
    constexpr double pulseShareOfOneThread = 0.35;
    // pulseNoStarve: how long the calling thread spins before it sleeps
    constexpr int64_t pulseSpinNanoseconds = 40'000;
}

/*  pulseNoStarve: the thread that calls process() must not spin for long while a worker finishes the last Nodes. On Android
    it is a real-time thread and the workers are not: when it had pushed a worker off the core on which it then waited, that
    worker could not run at all, and both stood still until the kernel limited the real-time thread (about a second of
    silence). Now it spins for a moment and then sleeps; whoever finishes a Node or queues one wakes it.
*/
void LockFreeMultiThreadedNodePlayer::pulseWaitForWorkers ([[maybe_unused]] PreparedNode& preparedNode)
{
   #if JUCE_ANDROID || JUCE_LINUX
    static_assert (sizeof (std::atomic<int>) == sizeof (int) && std::atomic<int>::is_always_lock_free);
    pulseCallerSleeps.store (1);
    std::atomic_thread_fence (std::memory_order_seq_cst);

    if (! preparedNode.graph->rootNode->hasProcessed() && numNodesQueued.load() == 0)
    {
        const timespec limit { 0, 500'000 }; // only a safety net
        syscall (SYS_futex, reinterpret_cast<int*> (&pulseCallerSleeps), FUTEX_WAIT_PRIVATE, 1, &limit, nullptr, 0);
    }

    pulseCallerSleeps.store (0);
   #endif
}

void LockFreeMultiThreadedNodePlayer::pulseWakeCaller()
{
   #if JUCE_ANDROID || JUCE_LINUX
    std::atomic_thread_fence (std::memory_order_seq_cst);

    if (pulseCallerSleeps.load (std::memory_order_relaxed) != 0 && pulseCallerSleeps.exchange (0) != 0)
        syscall (SYS_futex, reinterpret_cast<int*> (&pulseCallerSleeps), FUTEX_WAKE_PRIVATE, 1, nullptr, nullptr, 0);
   #endif
}
"""),
("""        resetProcessQueue (*preparedNode);

        // Try to process Nodes until the root is ready
        for (;;)
        {
            if (preparedNode->graph->rootNode->hasProcessed())
                break;

            if (! processNextFreeNode (*preparedNode))
                threadPool->waitForFinalNode();
        }
    }
""", """
        // pulseLazyWorkers: wake as many workers as the last blocks needed (all of them when this isn't live playback)
        const auto live = pulseLive.load (std::memory_order_relaxed);
        const auto started = pulseNanoseconds();
        const auto blockLength = std::max (1.0, 1.0e9 * (double) numSamplesToProcess / std::max (1.0, getSampleRate()));
        const auto workersWanted = live ? (int) std::ceil (pulseShare / pulseShareOfOneThread) - 1 : std::numeric_limits<int>::max();
        auto allWorkersCalled = ! live;
        pulseNodeTime.store (0, std::memory_order_relaxed);
        resetProcessQueue (*preparedNode, workersWanted);

        // Try to process Nodes until the root is ready
        for (int64_t idleSince = 0;;)
        {
            if (preparedNode->graph->rootNode->hasProcessed())
                break;

            if (processNextFreeNode (*preparedNode))
            {
                idleSince = 0;

                if (! allWorkersCalled && (double) (pulseNanoseconds() - started) > pulseShareOfOneThread * blockLength)
                    if (const auto numQueued = (int) numNodesQueued.load(); numQueued > 0)
                    {
                        // This block takes longer than expected
                        allWorkersCalled = true;
                        threadPool->signal (numQueued);
                    }

                continue;
            }

            threadPool->waitForFinalNode();

            if (const auto now = pulseNanoseconds(); idleSince == 0)
                idleSince = now;
            else if (now - idleSince > pulseSpinNanoseconds)
                pulseWaitForWorkers (*preparedNode);
        }

        if (live)
            pulseShare = std::max ((double) pulseNodeTime.load (std::memory_order_relaxed) / blockLength,
                                   pulseShare * std::exp2 (blockLength / -100.0e6)); // halves in 0.1 s
    }
"""),
("""void LockFreeMultiThreadedNodePlayer::resetProcessQueue (PreparedNode& preparedNode)
{
""", """void LockFreeMultiThreadedNodePlayer::resetProcessQueue (PreparedNode& preparedNode, int maxThreadsToSignal)
{
"""),
("""    if (int numThreadsToSignal = (int) numNodesQueued.load(); numThreadsToSignal > 1)
        threadPool->signal (numThreadsToSignal);
""", """    if (int numThreadsToSignal = std::min ((int) numNodesQueued.load(), maxThreadsToSignal); numThreadsToSignal > 0 && numNodesQueued.load() > 1)
        threadPool->signal (numThreadsToSignal);
"""),
("""                preparedNode.nodesReadyToBeProcessed->try_enqueue (&outputPlaybackNode->node);
                numNodesQueued.fetch_add (1, std::memory_order_acq_rel);
""", """                preparedNode.nodesReadyToBeProcessed->try_enqueue (&outputPlaybackNode->node);
                numNodesQueued.fetch_add (1, std::memory_order_acq_rel);
                pulseWakeCaller();
"""),
("""    auto* nodeToProcess = &node;

""", """    auto* nodeToProcess = &node;
    const auto pulseStarted = pulseLive.load (std::memory_order_relaxed) ? pulseNanoseconds() : 0;

"""),
("""        if (! nodeToProcess)
            break;
    }
}
""", """        if (! nodeToProcess)
            break;
    }

    if (pulseStarted != 0)
        pulseNodeTime.fetch_add (pulseNanoseconds() - pulseStarted, std::memory_order_relaxed);

    pulseWakeCaller();
}
"""),
])

edit(engine, 'pulseSetLive', [
("""    void enableNodeMemorySharing (bool enableNodeMemorySharing)
""", """    void pulseSetLive (bool isLive)
    {
        nodePlayer.pulseSetLive (isLive);
    }

    void enableNodeMemorySharing (bool enableNodeMemorySharing)
"""),
])

edit(context, 'pulseSetLive', [
("""        setNumThreads (numThreads);
        player.enablePooledMemoryAllocations (EditPlaybackContextInternal::getPooledMemoryFlag());
""", """        player.pulseSetLive (true); // pulseLazyWorkers
        setNumThreads (numThreads);
        player.enablePooledMemoryAllocations (EditPlaybackContextInternal::getPooledMemoryFlag());
"""),
])
PY
grep -q "pulseWaitForWorkers (\*preparedNode)" "$T/tracktion_graph/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.cpp"
grep -q "pulseSetLive (true)" "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp"
echo "Tracktion 일꾼 깨우기 패치 완료"

# 14) 서로 다른 코어를 다 쓴다 (src/engine/Cores.h 에 까닭과 자리 정하기). 표시: pulseCores
#     - 트랙(악기 + 이펙트)을 그래프에 놓인 차례대로 나눠 주어서, 무거운 트랙이 맨 뒤에 있으면 모두가 그 하나를 기다렸다.
#       → 트랙마다 걸리는 시간을 재서 무거운 것부터 준다.
#     - 휴대폰의 느린 코어는 놀았다. 가장 흔한 2 + 6 구성에서는 칩이 할 수 있는 일의 절반쯤이다. → 느린 코어에도 일꾼을 앉히고,
#       가벼운 트랙부터, 다른 코어들이 나머지를 끝내기 전에 마칠 수 있는 것만 준다. 버스와 마스터처럼 모두가 기다리는 것은 주지 않는다.
#     - 빠른 코어가 셋이 넘으면 느린 코어는 그들이 벅찰 때만 부른다. 느린 코어가 다른 일로 바쁘면 (뒤에서 앱을 설치한다) 쉬게 하고,
#       아무도 기다리지 않는 일로 시험해 본 뒤에 다시 부른다 (PulseSlowCores).
#     - 일꾼을 빠른 쪽 · 느린 쪽 두 무리로 재우고, 필요한 수만큼 한 번에 깨운다 (PulsePool).
if ! grep -q "pulseCores" "$T/tracktion_graph/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.h"; then
  patch -s -d "$T" -p1 < "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/patches/tracktion-cores.patch"
fi
grep -q "struct PulseSlowCores" "$T/tracktion_graph/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.h" \
  || { echo "옛 판의 코어 패치가 붙어 있다: 엔진 소스를 지우고 다시 받는다 ($T)"; exit 1; }
python3 - "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseCores' not in s:
    a = """                                                                     edit.engine.getEngineBehaviour().getNumberOfCPUsToUseForAudio(),
"""
    assert s.count(a) == 1, 'numThreads'
    s = s.replace(a, """                                                                     (size_t) std::max (0, edit.engine.getEngineBehaviour().getNumberOfCPUsToUseForAudio() - 1), // pulseCores: like updateNumCPUs()
""")
    open(p, 'w').write(s)
PY
grep -q "struct PulsePool" "$T/tracktion_graph/tracktion_graph/tracktion_NodePlayerThreadPools.cpp"
grep -q "pulseTakeChain" "$T/tracktion_graph/tracktion_graph/tracktion_LockFreeMultiThreadedNodePlayer.cpp"
grep -q "pulseCores: like updateNumCPUs" "$T/tracktion_engine/playback/tracktion_EditPlaybackContext.cpp"
echo "Tracktion 코어 나눠 쓰기 패치 완료"

# 트랙을 골라 렌더할 때 (트랙별 내보내기 · 리전을 오디오로). 표시: pulseStemSources
#  - 다른 트랙으로 나가는 트랙(묶음의 구성원)은 고르지 않은 것까지 모두 딸려 나왔다. 구성원 가운데 고른 것이 있으면 그것만 넣는다.
#  - 소리에 영향만 주는 트랙(사이드체인으로 듣는 트랙, 버스로 보내는 트랙)은 엔진이 곡의 뮤트를 켰다 끄며 가렸다.
#    그동안 저장되면 뮤트된 곡이 남으므로, 그래프에서 소리만 버린다 (tracksToProcessWhileMuted 에 든 트랙).
python3 - "$T/tracktion_engine/playback/graph/tracktion_EditNodeBuilder.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseStemSources' not in s:
    a = """        for (auto inputTrack : inputTracks)
            if (auto n = createNodeForTrack (*inputTrack, params))
                sumNode->addInput (std::move (n));
"""
    assert s.count(a) == 1, 'input tracks'
    s = s.replace(a, """        // pulseStemSources: when some of the tracks feeding this one are picked for a render, only those are heard through it
        const auto isPicked = [&params] (Track* t) { return params.allowedTracks != nullptr && params.allowedTracks->contains (t); };
        const auto onlyPicked = std::any_of (inputTracks.begin(), inputTracks.end(), isPicked);

        for (auto inputTrack : inputTracks)
            if (! onlyPicked || isPicked (inputTrack))
                if (auto n = createNodeForTrack (*inputTrack, params))
                    sumNode->addInput (std::move (n));
""")
    b = """    node = createPluginNodeForTrack (at, *trackMuteState, std::move (node), playHeadState, params);

    if (isSidechainSource (at))
        node = makeNode<SendNode> (std::move (node), getSidechainBusID (at.itemID));

    node = makeNode<TrackMutingNode> (std::move (trackMuteState), std::move (node), false);

"""
    assert s.count(b) == 1, 'end of the track'
    s = s.replace(b, b + """    // pulseStemSources: only here to feed the rendered tracks (sidechains, aux sends), so not heard itself
    if (params.forRendering && params.tracksToProcessWhileMuted.contains (at.itemID))
        return makeNode<SinkNode> (std::move (node));

""")
    open(p, 'w').write(s)
PY
grep -q "pulseStemSources: only here" "$T/tracktion_engine/playback/graph/tracktion_EditNodeBuilder.cpp"
echo "Tracktion 골라 렌더하기 패치 완료"

# 트랙에서 트랙으로 나가는 출력(묶음의 구성원 → 묶음). 표시: pulseOutputByID
#  - 엔진은 받는 트랙을 "track 5" 처럼 몇 번째인지로만 적는다. 되돌리기가 트랙의 차례와 이 이름을 따로따로 되돌리는 사이에 엉뚱한
#    트랙을 가리켜서, 묶음의 구성원이 드럼 트랙으로 나가기도 했다. → 받는 트랙의 ID 를 함께 적고, 있으면 그것을 믿는다.
#  - 저장할 때(flushState) 이 이름을 되돌리기 기록에 남기며 고쳤다: 자동 저장 뒤 첫 되돌리기가 보이지 않는 것을 되돌리고,
#    되돌린 뒤의 자동 저장이 다시 하기를 지웠다. → 기록에 남기지 않고 적는다.
python3 - "$T/tracktion_engine/model/tracks/tracktion_TrackOutput.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseOutputByID' not in s:
    def swap(a, b):
        global s
        assert s.count(a) == 1, a[:60]
        s = s.replace(a, b)
    swap("""namespace tracktion::inline engine {

TrackOutput::TrackOutput (Track& t)
""", """namespace tracktion::inline engine {

// pulseOutputByID: the ID of the track this one outputs to, kept beside its number ("track 5"). The number changes whenever tracks are
// moved and undo restores the order and the number one after the other, so on its own it can end up pointing at the wrong track.
static const juce::Identifier pulseDestID ("pulseDest");

TrackOutput::TrackOutput (Track& t)
""")
    swap("""    if (auto at = findAudioTrackForID (owner.edit, destTrackID))
        setOutputToTrack (at);
}
""", """    if (auto at = findAudioTrackForID (owner.edit, destTrackID))
    {
        // pulseOutputByID: saving must not add undo steps
        auto device = state.getChildWithName (IDs::DEVICE);
        device.setProperty (pulseDestID, at->itemID.toVar(), nullptr);
        device.setProperty (IDs::name, juce::String ("track") + " " + juce::String (at->getAudioTrackNumber()), nullptr);
    }
}
""")
    swap("""        auto trackNum = outputDevice.get().upToFirstOccurrenceOf ("(", false, false).trim().getTrailingIntValue();

        for (auto at : getAudioTracks (owner.edit))
        {
            if (at->getAudioTrackNumber() == trackNum)
            {
                if (! at->getOutput().feedsInto (&owner))  // check for recursion
                    destTrackID = at->itemID;

                break;
            }
        }
""", """        // pulseOutputByID: the track may not be there yet, while an undo is still bringing the tracks back
        if (auto wanted = EditItemID::fromVar (state.getChildWithName (IDs::DEVICE)[pulseDestID]); wanted.isValid())
        {
            if (auto at = findAudioTrackForID (owner.edit, wanted); at == nullptr || ! at->getOutput().feedsInto (&owner))
                destTrackID = wanted;
        }
        else
        {
            auto trackNum = outputDevice.get().upToFirstOccurrenceOf ("(", false, false).trim().getTrailingIntValue();

            for (auto at : getAudioTracks (owner.edit))
            {
                if (at->getAudioTrackNumber() == trackNum)
                {
                    if (! at->getOutput().feedsInto (&owner))  // check for recursion
                        destTrackID = at->itemID;

                    break;
                }
            }
        }
""")
    swap("""void TrackOutput::setOutputToTrack (AudioTrack* track)
{
""", """void TrackOutput::setOutputToTrack (AudioTrack* track)
{
    if (auto device = state.getChildWithName (IDs::DEVICE); track != nullptr) // pulseOutputByID
        device.setProperty (pulseDestID, track->itemID.toVar(), &owner.edit.getUndoManager());
    else
        device.removeProperty (pulseDestID, &owner.edit.getUndoManager());

""")
    swap("""    if (v.hasType (IDs::DEVICE) && ident == IDs::name)
""", """    if (v.hasType (IDs::DEVICE) && (ident == IDs::name || ident == pulseDestID)) // pulseOutputByID
""")
    open(p, 'w').write(s)
PY
grep -q "pulseOutputByID: saving" "$T/tracktion_engine/model/tracks/tracktion_TrackOutput.cpp"
echo "Tracktion 트랙 출력 패치 완료"

# 되돌리기 단위를 끊는 시계. 표시: pulseUndoTimer
#   엔진은 마지막으로 바꾼 뒤 0.35초가 지나면 되돌리기 단위를 새로 끊는다. 그런데 0.35초보다 오래 걸리는 일(오디오로 만들기 · 가져오기)을
#   마친 바로 뒤에 시계가 먼저 울리면, 이어서 리전과 트랙을 차례대로 놓는 것(정렬)이 새 단위가 되었다: 되돌리기를 눌러도 처음 한 번은
#   보이는 것이 없었다. → 아직 알리지 않은 바뀜이 있으면 시계를 다시 돌린다.
python3 - "$T/tracktion_engine/model/edit/tracktion_Edit.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseUndoTimer' not in s:
    a = """        if (! juce::Component::isMouseButtonDownAnywhere())
        {
            stopTimer();
            edit.getUndoManager().beginNewTransaction();
        }
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        edit.markAsChanged();
        startTimer (350);
    }
"""
    assert s.count(a) == 1, 'UndoTransactionTimer'
    s = s.replace(a, """        if (! juce::Component::isMouseButtonDownAnywhere())
        {
            // pulseUndoTimer: an edit that has just been made but not announced yet is still settling (clips and tracks are put
            // in order asynchronously), so it isn't time for a new transaction: announcing it starts this timer again
            stopTimer();
            edit.getUndoManager().dispatchPendingMessages();

            if (! isTimerRunning())
                edit.getUndoManager().beginNewTransaction();
        }
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        edit.markAsChanged();
        startTimer (350);
    }
""")
    open(p, 'w').write(s)
PY
grep -q "pulseUndoTimer: an edit" "$T/tracktion_engine/model/edit/tracktion_Edit.cpp"
echo "Tracktion 되돌리기 시계 패치 완료"

# 저장할 때 되돌리기 기록을 건드리지 않는다 (위의 pulseFlushNoUndo 가 놓친 것). 표시: pulseQuietParameters
#   자동화가 쥐고 있는 손잡이의 원래 값은 저장할 때마다 플러그인의 parameters 에 적히는데, 되돌릴 수 있는 일로 적혔다: 오토메이션이 있는
#   곡에서 되돌리기를 누른 뒤 자동 저장이 되면 '다시 하기' 가 사라지고, 다음 되돌리기 한 번은 아무 일도 하지 않았다.
python3 - "$T/tracktion_engine/model/automation/tracktion_AutomatableEditItem.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseQuietParameters' not in s:
    a = """    stream.flush();
    auto um = &edit.getUndoManager();
"""
    assert s.count(a) == 1, 'saveChangedParametersToState'
    s = s.replace(a, """    stream.flush();
    juce::UndoManager* um = nullptr; // pulseQuietParameters: a snapshot rewritten by every save, not something the user did
""")
    open(p, 'w').write(s)
PY
grep -q "pulseQuietParameters" "$T/tracktion_engine/model/automation/tracktion_AutomatableEditItem.cpp"
echo "Tracktion 저장할 때 적는 손잡이 패치 완료"

# 렌더를 시작하기 전에 플러그인을 비우고 나서 한 번 더 처음으로. 표시: pulseFreshStart
#   엔진은 reset() 한 다음 꼬리가 사라질 때까지 조용한 블록을 돌린다. 그 블록은 아직 앞서 튼 자리의 빠르기로 돌아서, 빠르기가 바뀌는
#   곡을 통째로 내보낸 뒤 처음 몇 마디를 뽑으면 박자에 맞춘 메아리가 옛 빠르기에서 미끄러져 왔고, 꼬리가 길수록 물결의 자리도 달라졌다.
python3 - "$T/tracktion_engine/model/export/tracktion_Renderer.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseFreshStart' not in s:
    a = """                    if (isAudioDataAlmostSilent (buffer.getReadPointer (0), samplesPerBlock))
                        break;
                }
"""
    assert s.count(a) == 1, 'flushAllPlugins'
    s = s.replace(a, a + """
                ep->reset(); // pulseFreshStart: the silent blocks above ran at the previous position's tempo
""")
    open(p, 'w').write(s)
PY
grep -q "pulseFreshStart" "$T/tracktion_engine/model/export/tracktion_Renderer.cpp"
echo "Tracktion 렌더 시작 패치 완료"

# 15) 소리 스레드가 자물쇠를 돌며 기다리다가 쥔 스레드를 영영 굶기지 않게. 표시: pulseSpinRest · pulseNoCrashTracer
#     - 13) 과 같은 일이 자물쇠에서도 났다. 안드로이드에서 오디오 콜백은 실시간이고 나머지는 아니다. 자물쇠를 쥔 일꾼을 콜백이 밀어내고
#       그 코어에서 돌며 기다리면 (sched_yield 는 실시간끼리만 비켜 준다) 일꾼은 커널이 끼어들 때까지 1~3초 동안 놓지 못한다. 일꾼을 저마다
#       제 코어에 앉힌 뒤로는 다른 코어로 옮겨 갈 수도 없다. 갤럭시 S24 에서 소리와 화면이 2.0초 · 2.3초 멈췄고(2026-12-26), 리눅스에서
#       실시간 스레드로 흉내 내면 3초까지 걸린다. → 몇 μs 만 돌고, 그 뒤로는 50 μs 씩 잔다. RealTimeSpinLock · crill 의 자물쇠와 seqlock ·
#       파일 캐시를 기다리는 곳. JUCE 의 SpinLock 은 tools/patch_juce_caches.sh, sfizz 의 것은 third_party/sfizz 에서 같은 까닭으로 고쳤다.
#     - 가장 자주 걸리던 것은 CRASH_TRACER 다: 앱이 죽으면 어디였는지 적으려고, 플러그인마다 · 블록마다 모든 스레드가 자물쇠 하나를 다툰다.
#       Pulse 는 그 기록을 쓰지 않는다. → 아무것도 하지 않게 한다.
cat > "$T/tracktion_core/utilities/tracktion_PulseRest.h.new" <<'H'
#pragma once

#include <chrono>
#include <thread>

/*  pulseSpinRest: spinning on a lock is only safe while its owner can run. On Android the audio callback is a real-time
    thread and nobody else is: if it wakes up on the core of the thread that holds the lock and spins there (sched_yield()
    only lets other real-time threads in), the owner never gets to release it until the kernel steps in, a second or
    more later. A few microseconds are plenty for an owner on another core. After that: sleep, so an owner on this core
    can finish.
*/
namespace pulse
{
    inline void restFromSpinning (int attempt) noexcept
    {
        if (attempt >= 200)
        {
            std::this_thread::sleep_for (std::chrono::microseconds (50));
            return;
        }

       #if defined (__aarch64__)
        __asm__ __volatile__ ("yield");
       #elif defined (__x86_64__) || defined (__i386__)
        __builtin_ia32_pause();
       #endif
    }
}
H
if cmp -s "$T/tracktion_core/utilities/tracktion_PulseRest.h.new" "$T/tracktion_core/utilities/tracktion_PulseRest.h"; then
  rm -f "$T/tracktion_core/utilities/tracktion_PulseRest.h.new"
else
  mv "$T/tracktion_core/utilities/tracktion_PulseRest.h.new" "$T/tracktion_core/utilities/tracktion_PulseRest.h"
fi
python3 - "$T" <<'PY'
import sys
root = sys.argv[1]

def patch(path, marker, pairs):
    p = root + '/' + path
    s = open(p, encoding='utf-8').read()
    if marker in s:
        return
    for a, b in pairs:
        assert s.count(a) == 1, (path, s.count(a), a[:80])
        s = s.replace(a, b)
    assert marker in s, path
    open(p, 'w', encoding='utf-8').write(s)

patch('tracktion_graph/utilities/tracktion_RealTimeSpinLock.h', 'restFromSpinning', [
    ("""#include "../../tracktion_core/utilities/tracktion_CPU.h"
""", """#include "../../tracktion_core/utilities/tracktion_CPU.h"
#include "../../tracktion_core/utilities/tracktion_PulseRest.h"
"""),
    ("""        for (;;)
        {
            for (int i = 0; i < 5; ++i)
                if (try_lock())
                    return;

            for (int i = 0; i < 10; ++i)
            {
                tracktion::core::pause();

                if (try_lock())
                    return;
            }
        }
""", """        for (int attempt = 0; ! try_lock(); ++attempt)
            pulse::restFromSpinning (attempt);
"""),
])
patch('3rd_party/crill/seqlock_object.h', 'restFromSpinning', [
    ("""#define CRILL_SEQLOCK_OBJECT_H
""", """#define CRILL_SEQLOCK_OBJECT_H

#include "../../tracktion_core/utilities/tracktion_PulseRest.h"
"""),
    ("""        while (!try_load(t)) /* keep trying */;
""", """        for (int attempt = 0; !try_load(t); ++attempt)
            pulse::restFromSpinning(attempt);
"""),
])
patch('3rd_party/crill/progressive_backoff_wait.h', 'restFromSpinning', [
    ("""#include "impl/progressive_backoff_wait_impl.h"
""", """#include "impl/progressive_backoff_wait_impl.h"
#include "../../tracktion_core/utilities/tracktion_PulseRest.h"
"""),
    ("""void progressive_backoff_wait(Predicate&& pred)
{
""", """void progressive_backoff_wait(Predicate&& pred)
{
    for (int attempt = 0; !pred(); ++attempt)
        pulse::restFromSpinning(attempt);
}

template <typename Predicate>
void original_progressive_backoff_wait(Predicate&& pred)
{
"""),
])
patch('tracktion_engine/audio_files/tracktion_AudioFileCache.cpp', 'pulseSpinRest', [
    ("""                if (elapsed > 0)
                    juce::Thread::yield();
""", """                if (elapsed > 0)
                    std::this_thread::sleep_for (std::chrono::microseconds (100)); // pulseSpinRest: the thread that maps the file may be waiting for this core
"""),
])
patch('tracktion_engine/audio_files/tracktion_BufferedFileReader.cpp', 'pulseSpinRest', [
    ("""            // Otherwise wait and try again
            juce::Thread::yield();
""", """            // Otherwise wait and try again
            std::this_thread::sleep_for (std::chrono::microseconds (100)); // pulseSpinRest: the thread that reads the file may be waiting for this core
"""),
])
patch('tracktion_engine/utilities/tracktion_CrashTracer.h', 'pulseNoCrashTracer', [
    ("""#define CRASH_TRACER            const CrashStackTracer JUCE_JOIN_MACRO (__crashTrace, __LINE__) (__FILE__, __FUNCTION__, __LINE__, nullptr);
""", """#define CRASH_TRACER            // pulseNoCrashTracer: every audio thread fought over one lock for this, once per plugin per block
"""),
    ("""#define CRASH_TRACER_PLUGIN(p)  const CrashStackTracer JUCE_JOIN_MACRO (__crashTrace, __LINE__) (__FILE__, __FUNCTION__, __LINE__, p);
""", """#define CRASH_TRACER_PLUGIN(p)
"""),
])
PY
grep -q "restFromSpinning" "$T/tracktion_graph/utilities/tracktion_RealTimeSpinLock.h"
grep -q "restFromSpinning" "$T/3rd_party/crill/seqlock_object.h"
grep -q "restFromSpinning" "$T/3rd_party/crill/progressive_backoff_wait.h"
grep -q "pulseNoCrashTracer" "$T/tracktion_engine/utilities/tracktion_CrashTracer.h"
echo "Tracktion 자물쇠 기다리기 패치 완료"

# 16) 뒤에서 하는 일(거꾸로 · 타이밍을 고친 리전의 사본, 박자 찾기)을 그만두거나 막 끝냈을 때, 화면 스레드가 그 일이 "돌고 있지 않다" 만 보고
#     지웠다. 차례를 기다리던 일은 줄(ThreadPool)에 남은 채 지워져서 다음 차례에 없는 것을 부르게 되고, 방금 끝난 일은 줄에서 빼던 스레드가
#     아직 만지는 사이에 지워질 수 있었다. → 줄에서 빠진 다음에 지운다 (50 ms 마다 다시 본다). 표시: pulseJobLeavesPool
python3 - "$T/tracktion_engine/model/export/tracktion_RenderManager.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p, encoding='utf-8').read()
if 'pulseJobLeavesPool' not in s:
    a = """            if (isRunning())
            {
                const juce::ScopedLock sl (messageLock);
"""
    assert s.count(a) == 1, 'handleMessage'
    s = s.replace(a, """            // pulseJobLeavesPool: a job that isn't running can still be waiting in the pool's queue, or be on its way out of it
            if (isRunning() || engine.getBackgroundJobs().getPool().contains (this))
            {
                const juce::ScopedLock sl (messageLock);
""")
    open(p, 'w', encoding='utf-8').write(s)
PY
grep -q "pulseJobLeavesPool" "$T/tracktion_engine/model/export/tracktion_RenderManager.cpp"
echo "Tracktion 뒤에서 하는 일 패치 완료"
