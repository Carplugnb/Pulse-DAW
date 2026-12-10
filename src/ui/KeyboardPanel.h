#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "Theme.h"

namespace pd
{

/** 화면 건반. 누르면 선택된 트랙의 악기로 소리가 난다 (멀티 터치 가능). */
class KeyboardPanel : public juce::Component, private juce::MidiKeyboardState::Listener
{
public:
    explicit KeyboardPanel (Session& s) : session_ (s)
    {
        state_.addListener (this);
        addAndMakeVisible (keyboard_);
        keyboard_.setKeyWidth (40.0f);
        keyboard_.setScrollButtonsVisible (false);
        keyboard_.setOctaveForMiddleC (3); // 피아노롤과 같은 표기 (60 = C3)
        keyboard_.setWantsKeyboardFocus (false);
        keyboard_.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffe9e4ec));
        keyboard_.setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff1c1a20));
        keyboard_.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, theme::lineStrong);
        keyboard_.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);

        for (auto* b : { &down_, &up_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }
        down_.onClick = [this] { shift (-12); };
        up_.onClick = [this] { shift (12); };
    }

    ~KeyboardPanel() override
    {
        state_.removeListener (this);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        g.setColour (theme::textDim);
        g.setFont (theme::font (13.0f, true));
        g.drawText (juce::MidiMessage::getMidiNoteName (lowestKey_, true, true, 3),
                    labelArea_, juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto side = r.removeFromLeft (56);
        down_.setBounds (side.removeFromBottom (44));
        side.removeFromBottom (6);
        up_.setBounds (side.removeFromBottom (44));
        labelArea_ = side.removeFromBottom (24);
        r.removeFromLeft (8);

        // 화면이 작으면 건반을 조금 좁혀서 한 옥타브 이상은 보이게 한다.
        keyboard_.setKeyWidth (juce::jlimit (28.0f, 48.0f, (float) r.getWidth() / 15.0f));
        keyboard_.setBounds (r);
        keyboard_.setLowestVisibleKey (lowestKey_); // 크기가 정해진 뒤에 맞춰야 적용된다
    }

    juce::MidiKeyboardState& state() { return state_; }

private:
    void shift (int semitones)
    {
        state_.allNotesOff (1);
        lowestKey_ = juce::jlimit (12, 96, lowestKey_ + semitones);
        keyboard_.setLowestVisibleKey (lowestKey_);
        repaint();
    }

    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity) override
    {
        session_.previewNoteOn (note, juce::jlimit (1, 127, (int) (velocity * 127.0f)));
    }

    void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override
    {
        session_.previewNoteOff (note);
    }

    Session& session_;
    juce::MidiKeyboardState state_;
    juce::MidiKeyboardComponent keyboard_ { state_, juce::MidiKeyboardComponent::horizontalKeyboard };
    juce::TextButton down_ { "-Oct" }, up_ { "+Oct" };
    juce::Rectangle<int> labelArea_;
    int lowestKey_ = 48; // C2
};

} // namespace pd
