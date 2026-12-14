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
echo "Tracktion 패치 완료"
