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
          // 출력은 32채널까지 (여러 출력이 있는 오디오 인터페이스에서 쌍 고르기). 입력은 오디오 녹음(#8)과 함께 연다.
          selector_ (s.deviceManager(), 0, 0, 2, 32, true, false, true, false)
    {
        latency_.setFont (theme::small (theme::type::label));
        latency_.setColour (juce::Label::textColourId, theme::textDim);
        addAndMakeVisible (latency_);

        lowLatency_.setButtonText (ui::u8 ("저지연 값으로 맞추기"));
        ui::style (lowLatency_, ui::Variant::secondary);
        lowLatency_.onClick = [this] { session_.applyLowLatencyDefaults(); };
        addAndMakeVisible (lowLatency_);

        hint_.setText (ui::u8 ("USB 오디오 인터페이스를 꽂으면 저절로 그쪽으로 바뀌고, 빼면 기기 스피커로 돌아와요. "
                               "인터페이스는 '클래스 컴플라이언트(UAC)'여야 안드로이드가 알아봐요."),
                       juce::dontSendNotification);
        hint_.setFont (theme::small (theme::type::caption));
        hint_.setColour (juce::Label::textColourId, theme::textDim);
        hint_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (hint_);

        selector_.setItemHeight (theme::size::control);
        addAndMakeVisible (selector_);

        session_.deviceManager().addChangeListener (this);
        updateLatency();
    }

    ~AudioSettingsPage() override { session_.deviceManager().removeChangeListener (this); }

    int preferredHeight (int) override { return 620; }

    juce::String latencyText() const { return latency_.getText(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::l, theme::space::m);
        latency_.setBounds (r.removeFromTop (theme::space::xl));
        r.removeFromTop (theme::space::s);
        lowLatency_.setBounds (r.removeFromBottom (theme::size::control));
        r.removeFromBottom (theme::space::s);
        hint_.setBounds (r.removeFromBottom (36));
        r.removeFromBottom (theme::space::s);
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
            text << juce::String (rate / 1000.0, 1) << juce::String::fromUTF8 (" kHz  ·  ") << d->getCurrentBufferSizeSamples()
                 << ui::u8 (" 샘플  ·  버퍼 ") << juce::String (ms, 1) << ui::u8 (" ms  ·  왕복 약 ")
                 << juce::String (session_.roundTripLatencyMs(), 0) << " ms";
        }
        else
            text = ui::u8 ("오디오 장치가 열려 있지 않아요");
        latency_.setText (text, juce::dontSendNotification);
    }

    Session& session_;
    juce::Label latency_, hint_;
    juce::TextButton lowLatency_;
    juce::AudioDeviceSelectorComponent selector_;
};

} // namespace pd
