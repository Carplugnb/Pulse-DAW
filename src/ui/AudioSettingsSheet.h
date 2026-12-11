#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "PluginsArea.h"
#include "Theme.h"

namespace pd
{

/** 오디오 설정 시트. 화면을 어둡게 덮고 가운데 카드로 띄운다.
    (안드로이드에서 DialogWindow는 제목줄 없이 화면 구석에 붙고 닫을 방법이 없어서 앱 안에서 그린다) */
class AudioSettingsSheet : public OverlayBase, private juce::ChangeListener
{
public:
    explicit AudioSettingsSheet (Session& s)
        : session_ (s),
          selector_ (s.deviceManager(), 0, 2, 2, 2, true, false, true, false)
    {
        title_.setText (juce::String::fromUTF8 ("오디오 설정"), juce::dontSendNotification);
        title_.setFont (theme::font (19.0f, true));
        addAndMakeVisible (title_);

        latency_.setFont (theme::small (13.0f));
        latency_.setColour (juce::Label::textColourId, theme::textDim);
        addAndMakeVisible (latency_);

        done_.setButtonText (juce::String::fromUTF8 ("완료"));
        done_.setColour (juce::TextButton::buttonColourId, theme::selected);
        done_.setColour (juce::TextButton::textColourOffId, theme::onSelected);
        done_.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (done_);

        lowLatency_.setButtonText (juce::String::fromUTF8 ("저지연 값으로 맞추기"));
        lowLatency_.onClick = [this] { session_.applyLowLatencyDefaults(); };
        addAndMakeVisible (lowLatency_);

        selector_.setItemHeight (40);
        addAndMakeVisible (selector_);

        session_.deviceManager().addChangeListener (this);
        updateLatency();
    }

    ~AudioSettingsSheet() override { session_.deviceManager().removeChangeListener (this); }

    juce::Rectangle<int> cardBounds() const
    {
        const auto w = juce::jmin (getWidth() - 16, 600);
        const auto h = juce::jmin (getHeight() - 16, 640);
        return getLocalBounds().withSizeKeepingCentre (w, h);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.55f));
        theme::drawCard (g, cardBounds().toFloat(), theme::surface, 14.0f, theme::lineStrong);
    }

    void resized() override
    {
        auto r = cardBounds().reduced (16, 12);
        auto top = r.removeFromTop (44);
        done_.setBounds (top.removeFromRight (88).reduced (0, 2));
        title_.setBounds (top);
        latency_.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        lowLatency_.setBounds (r.removeFromBottom (44).reduced (0, 2));
        r.removeFromBottom (6);
        selector_.setBounds (r);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // 카드 바깥을 누르면 닫는다
        if (! cardBounds().contains (e.getPosition()) && onClose)
            onClose();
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
                 << juce::String::fromUTF8 (" 샘플  ·  버퍼 지연 약 ") << juce::String (ms, 1) << " ms";
        }
        latency_.setText (text, juce::dontSendNotification);
    }

    Session& session_;
    juce::Label title_, latency_;
    juce::TextButton done_, lowLatency_;
    juce::AudioDeviceSelectorComponent selector_;
};

} // namespace pd
