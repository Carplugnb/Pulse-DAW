#pragma once
#include "Session.h"

// MIDI 배우기의 속 부품 (Session.cpp 와 MidiLearn.cpp 가 함께 쓴다)
namespace pd
{

/** 엔진이 알려 주는 파라미터 바뀜: 배우는 중이면 사람이 움직인 조절기를 기억한다. */
struct Session::LearnWatcher : public te::ParameterChangeHandler::Listener
{
    explicit LearnWatcher (Session& s) : session (s) {}
    void pluginParameterChanged (te::AutomatableParameter& p, bool isFollowingAutomation) override
    {
        if (! session.midiLearn_ || isFollowingAutomation)
            return;
        // 화면의 조절기는 메시지 스레드에서 움직인다 (오디오 스레드에서 오는 바뀜은 사람이 움직인 것이 아니다)
        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            session.learnTarget_ = &p;
    }
    Session& session;
};

/** MIDI 입력 장치에서 CC 를 엿듣는다 (MIDI 스레드) → 메시지 스레드로 넘긴다. */
struct Session::MidiTap : public te::PhysicalMidiInputDevice::Listener, private juce::AsyncUpdater
{
    explicit MidiTap (Session& s) : session (s) {}
    ~MidiTap() override { cancelPendingUpdate(); }

    void handleIncomingMidiMessage (const juce::MidiMessage& m) override
    {
        if (! m.isController())
            return;
        const auto scope = fifo.write (1);
        if (scope.blockSize1 > 0)
            items[(size_t) scope.startIndex1] = { m.getChannel(), m.getControllerNumber(), m.getControllerValue() };
        else if (scope.blockSize2 > 0)
            items[(size_t) scope.startIndex2] = { m.getChannel(), m.getControllerNumber(), m.getControllerValue() };
        triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        const auto ready = fifo.getNumReady();
        const auto scope = fifo.read (ready);
        const auto take = [this] (int start, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                const auto& e = items[(size_t) (start + i)];
                session.handleControllerMessage (juce::MidiMessage::controllerEvent (e.channel, e.cc, e.value));
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);
    }

    struct Item { int channel = 1, cc = 0, value = 0; };
    Session& session;
    juce::AbstractFifo fifo { 512 };
    std::array<Item, 512> items {};
    std::vector<std::weak_ptr<te::MidiInputDevice>> attached;
};

} // namespace pd
