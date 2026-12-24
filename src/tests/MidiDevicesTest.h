#pragma once

#include "TestUtils.h"
#include "ClockedAudioDevice.h"

namespace pd::test
{

/** MIDI 장치를 꽂고 뺄 때의 재생과 녹음 (tools/patch_tracktion.sh 11번). 진짜 건반 대신 가상 장치로. PD_SELFTEST_ONLY=midi */
inline void selfTestMidiDevices (Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED && ! JUCE_ANDROID
    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    {
        // 예전 판은 목록을 훑는 데 오래 걸리면 자동 확인을 끄고 그것을 적어 두었다
        Session before (freshFolder ("mididevices-before"), false);
        before.engine().getPropertyStorage().setProperty (te::SettingID::midiScanIntervalSeconds, 0);
    }
    Session session (freshFolder ("mididevices"), false);
    auto& devices = session.engine().getDeviceManager();
    pump (400);
    check (devices.getNumMidiInDevices() > 0, "MIDI inputs are ready as soon as the app is up");
    session.newProject (true);
    session.setLoopEnabled (false);
    if (! check (useClockedAudio (session, 512), "a clocked output for the MIDI device test"))
        return;
    pump (300);
    const auto before = devices.getNumMidiInDevices();

    // 재생 중에 꽂고 뺀다
    session.togglePlay();
    pump (400);
    auto from = session.positionBeats();
    check (session.isPlaying() && from > 0.3, "the song plays");
    auto began = juce::Time::getMillisecondCounterHiRes();
    const auto name = juce::String ("Pulse test keys");
    check (devices.createVirtualMidiDevice (name).wasOk(), "a MIDI keyboard is plugged in");
    pump (500);
    check (devices.getNumMidiInDevices() == before + 1, "it is found within half a second");
    pump (1500);
    const auto lost = [&]
    {
        return (juce::Time::getMillisecondCounterHiRes() - began) / 1000.0 * session.bpm() / 60.0 - (session.positionBeats() - from);
    };
    check (session.isPlaying() && lost() < 0.6, "and the song goes on (" + juce::String (lost(), 2) + " beats lost)");

    const auto unplug = [&]
    {
        for (auto& d : devices.getMidiInDevices())
            if (d->getName() == name)
                if (auto* v = dynamic_cast<te::VirtualMidiInputDevice*> (d.get()))
                {
                    devices.deleteVirtualMidiDevice (*v);
                    return;
                }
    };
    from = session.positionBeats();
    began = juce::Time::getMillisecondCounterHiRes();
    unplug();
    pump (1500);
    check (devices.getNumMidiInDevices() == before && session.isPlaying() && lost() < 0.6, "the same when it is unplugged (" + juce::String (lost(), 2) + " beats lost)");
    session.stopAndRewind();

    // 녹음 중에는 그대로 두고, 끝나면 본다
    te::AudioTrack* midi = nullptr;
    for (auto* t : session.tracks())
        if (! session.isAudioTrack (*t) && midi == nullptr)
            midi = t;
    if (check (midi != nullptr, "a MIDI track"))
    {
        session.select (midi, nullptr);
        session.setCountInBars (0);
        check (session.startRecording() && session.isRecording(), "recording");
        pump (300);
        from = session.positionBeats();
        began = juce::Time::getMillisecondCounterHiRes();
        devices.createVirtualMidiDevice (name);
        pump (1200);
        check (session.isPlaying() && session.isRecording() && devices.getNumMidiInDevices() == before && lost() < 0.1,
               "a keyboard plugged in during a recording doesn't touch it (" + juce::String (lost(), 2) + " beats lost)");
        session.stopRecording();
        session.stopAndRewind();
        for (int i = 0; i < 60 && devices.getNumMidiInDevices() == before; ++i)
            pump (100);
        check (devices.getNumMidiInDevices() == before + 1, "it is found after the recording, even where an earlier version had stopped looking");
        unplug();
        pump (300);
    }
    session.engine().getPropertyStorage().removeProperty (te::SettingID::midiScanIntervalSeconds);
   #else
    juce::ignoreUnused (check);
   #endif
}

} // namespace pd::test
