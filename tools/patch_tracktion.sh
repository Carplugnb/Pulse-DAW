#!/usr/bin/env bash
# Tracktion Engine 고치기 (Live Loops 의 편곡 ↔ 칸 바꿈):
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
echo "Tracktion 패치 완료"
