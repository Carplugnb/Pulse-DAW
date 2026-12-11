#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "Components.h"

namespace pd
{

/** 오디오 설정 페이지 (시트 안 내용). 장치·샘플레이트·버퍼·MIDI 입력과 지금 지연. */
class AudioSettingsPage : public juce::Component, public ui::SheetContent, private juce::ChangeListener
{
public:
    explicit AudioSettingsPage (Session& s)
        : session_ (s),
          selector_ (s.deviceManager(), 0, 2, 2, 2, true, false, true, false)
    {
        latency_.setFont (theme::small (theme::type::label));
        latency_.setColour (juce::Label::textColourId, theme::textDim);
        addAndMakeVisible (latency_);

        lowLatency_.setButtonText (ui::u8 ("저지연 값으로 맞추기"));
        ui::style (lowLatency_, ui::Variant::secondary);
        lowLatency_.onClick = [this] { session_.applyLowLatencyDefaults(); };
        addAndMakeVisible (lowLatency_);

        selector_.setItemHeight (theme::size::control);
        addAndMakeVisible (selector_);

        session_.deviceManager().addChangeListener (this);
        updateLatency();
    }

    ~AudioSettingsPage() override { session_.deviceManager().removeChangeListener (this); }

    int preferredHeight (int) override { return 560; }

    juce::String latencyText() const { return latency_.getText(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::l, theme::space::m);
        latency_.setBounds (r.removeFromTop (theme::space::xl));
        r.removeFromTop (theme::space::s);
        lowLatency_.setBounds (r.removeFromBottom (theme::size::control));
        r.removeFromBottom (theme::space::m);
        selector_.setBounds (r);
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { updateLatency(); }

    void updateLatency()
    {
        juce::String text;
        if (auto* d = session_.deviceManager().getCurrentAudioDevice())
        {
            const auto rate = d->getCurrentSampleRate();
            const auto ms = rate > 0.0 ? 1000.0 * d->getCurrentBufferSizeSamples() / rate : 0.0;
            text << juce::String (rate / 1000.0, 1) << " kHz  ·  " << d->getCurrentBufferSizeSamples()
                 << ui::u8 (" 샘플  ·  버퍼 지연 약 ") << juce::String (ms, 1) << " ms";
        }
        else
            text = ui::u8 ("오디오 장치가 열려 있지 않아요");
        latency_.setText (text, juce::dontSendNotification);
    }

    Session& session_;
    juce::Label latency_;
    juce::TextButton lowLatency_;
    juce::AudioDeviceSelectorComponent selector_;
};

} // namespace pd
