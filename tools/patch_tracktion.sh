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
grep -q "pulseStarted();" "$T/tracktion_graph/tracktion_graph/tracktion_NodePlayerThreadPools.cpp"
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
