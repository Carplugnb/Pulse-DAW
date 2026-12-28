#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "AppSettings.h"
#include "Components.h"

namespace pd
{

/** 장치 이름을 읽기 쉽게. JUCE 는 "제품 이름 + 종류(영어)" 로 붙여 준다 ("Pixel Tablet built-in speaker"). */
inline juce::String friendlyDeviceName (const juce::String& name, bool input)
{
    using juce::String;
    if (name.isEmpty() || name.startsWith ("System Default"))
        return String::fromUTF8 (input ? "기기가 고르는 대로" : "기기가 고르는 대로 (스피커 · 이어폰)");
    static const std::pair<const char*, const char*> kinds[] = {
        { "built-in earphone speaker", "통화용 스피커" }, { "built-in speaker safe", "" }, { "built-in speaker", "기기 스피커" }, { "built-in microphone", "기기 마이크" },
        { "wired headset", "유선 헤드셋" }, { "wired headphones", "유선 이어폰" }, { "Bluetooth device typically used for telephony", "블루투스 통화" },
        { "Bluetooth device supporting the A2DP profile", "블루투스" }, { "BLE headset", "블루투스" }, { "BLE speaker", "블루투스 스피커" }, { "BLE broadcast", "" },
        { "USB device", "USB" }, { "USB accessory", "USB" }, { "USB headset", "USB 헤드셋" }, { "HDMI audio return channel", "HDMI" }, { "HDMI eARC", "HDMI" }, { "HDMI", "HDMI" },
        { "hearing aid", "보청기" }, { "line analog", "라인" }, { "line digital", "디지털 라인" }, { "DOCK", "독" },
        { "telephony", "" }, { "remote submix", "" }, { "echo reference", "" }, { "FM tuner", "" }, { "TV tuner", "" }, { "BUS", "" }, { "IP", "" }, { "FM", "" }, { "auxiliary line-level connectors", "" } };
    for (const auto& [kind, korean] : kinds)
        if (name.endsWith (kind))
        {
            const auto label = String::fromUTF8 (korean);
            if (label.isEmpty())
                return {}; // 고를 일이 없는 것 (통화 회선 · 안쪽 회선)
            // 기기 자체의 스피커 · 마이크는 제품 이름(기기 이름)을 떼고
            if (String (kind).startsWith ("built-in"))
                return label;
            const auto product = name.dropLastCharacters ((int) std::strlen (kind)).trim();
            return product.isNotEmpty() ? product + " (" + label + ")" : label;
        }
    return name;
}

/** 오디오 설정 (시트 안 내용): 소리가 나가는 곳 · 들어오는 곳 · 버퍼 · MIDI 건반. 고르면 바로 바뀐다. */
class AudioSettingsPage : public juce::Component, public ui::SheetContent, private juce::ChangeListener, private juce::Timer
{
public:
    explicit AudioSettingsPage (Session& s) : session_ (s)
    {
        for (auto* b : { &output_, &input_, &rate_, &buffer_, &bluetooth_ })
            ui::style (*b, ui::Variant::secondary);
        output_.onClick = [this] { chooseDevice (false); };
        input_.onClick = [this] { chooseDevice (true); };
        rate_.onClick = [this] { chooseRate(); };
        buffer_.onClick = [this] { chooseBuffer(); };
        automatic_.onClick = [this]
        {
            settings::setAutoBuffer (automatic_.getToggleState());
            session_.setAutoBuffer (automatic_.getToggleState());
            rebuild();
        };
        bluetooth_.setButtonText (ui::u8 ("블루투스 MIDI 기기 연결"));
        bluetooth_.onClick = []
        {
            if (juce::RuntimePermissions::isGranted (juce::RuntimePermissions::bluetoothMidi))
                juce::BluetoothMidiDevicePairingDialogue::open();
            else
                juce::RuntimePermissions::request (juce::RuntimePermissions::bluetoothMidi,
                                                   [] (bool ok) { if (ok) juce::BluetoothMidiDevicePairingDialogue::open(); });
        };
        latency_.setFont (theme::font (theme::type::body));
        latency_.setColour (juce::Label::textColourId, theme::text);
        latency_.setJustificationType (juce::Justification::centredRight);
        note_.setFont (theme::small (theme::type::caption));
        note_.setColour (juce::Label::textColourId, theme::textDim);
        note_.setJustificationType (juce::Justification::topLeft);
        note_.setBorderSize ({ theme::space::s, 0, 0, 0 });

        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);
        session_.deviceManager().addChangeListener (this);
        rebuild();
        startTimer (500);
    }

    ~AudioSettingsPage() override { session_.deviceManager().removeChangeListener (this); }

    int preferredHeight (int width) override { return form_->heightFor (width); }

    /** 지금 지연 한 줄 */
    juce::String latencyText() const { return latency_.getText(); }
    juce::Button& outputButton() { return output_; }
    juce::Button& bufferButton() { return buffer_; }
    int numMidiInputs() const { return midi_.size(); }

    void resized() override
    {
        view_.setBounds (getLocalBounds());
        const auto w = getWidth() - (form_->heightFor (getWidth()) > getHeight() ? 6 : 0);
        form_->setBounds (0, 0, w, form_->heightFor (w));
    }

private:
    /** 줄을 다시 쌓는다 (장치 · MIDI 건반이 바뀌었거나, 버퍼를 손으로 고르게 했을 때) */
    void rebuild()
    {
        const auto u8 = ui::u8;
        const auto at = view_.getViewPosition();
        auto form = std::make_unique<ui::FormList>();
        auto* device = session_.deviceManager().getCurrentAudioDevice();
        const auto setup = session_.deviceManager().getAudioDeviceSetup();
        const auto adjustable = session_.audioStream().adjustable;
        const auto automatic = adjustable && session_.autoBuffer();

        form->addSection (u8 ("소리가 나가는 곳"));
        output_.setButtonText (device != nullptr ? friendlyDeviceName (setup.outputDeviceName, false) : u8 ("열려 있지 않아요"));
        form->addRow (u8 ("출력"), output_, 0, u8 ("오디오 인터페이스를 꽂으면 저절로 그쪽으로 바뀌어요"));
        form->addRow (u8 ("소리가 나기까지"), latency_, 0);
        if (adjustable)
        {
            automatic_.setToggleState (automatic, juce::dontSendNotification);
            form->addRow (u8 ("버퍼 저절로 고르기"), automatic_, 60, u8 ("칠 때는 빠르게, 틀기만 할 때는 넉넉하게. 끊기면 스스로 늘려요"));
        }
        if (! automatic)
        {
            buffer_.setButtonText (device != nullptr ? bufferText (device->getCurrentBufferSizeSamples()) : juce::String ("-"));
            form->addRow (u8 ("버퍼"), buffer_, 0, u8 ("작으면 빨리 들리고, 크면 덜 끊겨요"));
        }
        rate_.setButtonText (device != nullptr ? rateText (device->getCurrentSampleRate()) : juce::String ("-"));
        form->addRow (u8 ("샘플레이트"), rate_, 0);

        form->addSection (u8 ("소리가 들어오는 곳"));
        input_.setButtonText (friendlyDeviceName (session_.audioInputDevice(), true));
        form->addRow (u8 ("입력"), input_, 0, u8 ("채널은 트랙의 입력 단추에서 골라요"));

        form->addSection (u8 ("MIDI 건반 · 컨트롤러"));
        midi_.clear();
        midiShown_ = juce::MidiInput::getAvailableDevices();
        for (const auto& d : midiShown_)
        {
            auto* t = midi_.add (new ui::Toggle());
            t->setToggleState (session_.midiInputEnabled (d), juce::dontSendNotification);
            t->onClick = [this, d, t]
            {
                session_.setMidiInputEnabled (d, t->getToggleState());
                settings::setMutedMidi (session_.mutedMidiInputs());
            };
            form->addRow (d.name, *t, 60);
        }
        note_.setText (midiShown_.isEmpty() ? u8 ("연결된 건반이 없어요. USB 로 꽂거나 블루투스로 연결하면 저절로 여기에 떠요.") : juce::String(), juce::dontSendNotification);
        if (midiShown_.isEmpty())
            form->addTall (note_, 36);
        if (juce::BluetoothMidiDevicePairingDialogue::isAvailable())
            form->addWide (bluetooth_);

        view_.setViewedComponent (form.get(), false);
        form_ = std::move (form);
        resized();
        view_.setViewPosition (at);
        refreshLatency();
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { rebuild(); }

    void timerCallback() override
    {
        refreshLatency();
        if (juce::MidiInput::getAvailableDevices() != midiShown_)
            rebuild();
    }

    void refreshLatency()
    {
        auto* device = session_.deviceManager().getCurrentAudioDevice();
        juce::String t;
        if (device != nullptr && device->getCurrentSampleRate() > 0.0)
            t << juce::String (juce::roundToInt (session_.outputLatencyMs())) << " ms" << ui::u8 ("  (버퍼 ")
              << juce::String (1000.0 * session_.audioStream().buffer / device->getCurrentSampleRate(), 1) << " ms)";
        else
            t = ui::u8 ("오디오 장치가 열려 있지 않아요");
        latency_.setText (t, juce::dontSendNotification);
    }

    juce::String bufferText (int samples) const
    {
        auto* device = session_.deviceManager().getCurrentAudioDevice();
        const auto rate = device != nullptr ? device->getCurrentSampleRate() : 0.0;
        return (rate > 0.0 ? juce::String (1000.0 * samples / rate, 1) + " ms  ·  " : juce::String()) + juce::String (samples) + ui::u8 (" 샘플");
    }
    static juce::String rateText (double rate) { return juce::String (rate / 1000.0, juce::approximatelyEqual (rate, std::round (rate / 1000.0) * 1000.0) ? 0 : 1) + " kHz"; }

    void chooseDevice (bool input)
    {
        auto* type = session_.deviceManager().getCurrentDeviceTypeObject();
        if (type == nullptr)
            return;
        type->scanForDevices();
        const auto now = input ? session_.audioInputDevice() : session_.deviceManager().getAudioDeviceSetup().outputDeviceName;
        juce::PopupMenu m;
        juce::StringArray shown; // 같은 이름(기기 마이크가 둘인 태블릿 등)은 한 번만
        const auto names = type->getDeviceNames (input);
        if (input && ! names.isEmpty() && ! names[0].startsWith ("System Default"))
            m.addItem (friendlyDeviceName ({}, true), true, now.isEmpty(), [this] { useInput ({}); });
        for (const auto& n : names)
        {
            const auto label = friendlyDeviceName (n, input);
            if (label.isEmpty() || shown.contains (label))
                continue;
            shown.add (label);
            const auto standard = input && n.startsWith ("System Default");
            m.addItem (label, true, standard ? now.isEmpty() || now == n : now == n, [this, n, input, standard]
            {
                if (input)
                    useInput (standard ? juce::String() : n);
                else
                    apply ([&n] (auto& s) { s.outputDeviceName = n; s.useDefaultOutputChannels = true; });
            });
        }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (input ? input_ : output_));
    }

    void useInput (const juce::String& name)
    {
        settings::setAudioInput (name);
        session_.setAudioInputDevice (name);
        rebuild();
    }

    void chooseRate()
    {
        auto* device = session_.deviceManager().getCurrentAudioDevice();
        if (device == nullptr)
            return;
        juce::PopupMenu m;
        for (const auto r : device->getAvailableSampleRates())
            if (r >= 44100.0)
                m.addItem (rateText (r), true, juce::approximatelyEqual (r, device->getCurrentSampleRate()), [this, r] { apply ([r] (auto& s) { s.sampleRate = r; }); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (rate_));
    }

    void chooseBuffer()
    {
        auto* device = session_.deviceManager().getCurrentAudioDevice();
        if (device == nullptr)
            return;
        juce::PopupMenu m;
        // 너무 촘촘하면 고르기 어렵다: 다음 것이 앞 것보다 1.3배쯤 커질 때만
        int last = 0;
        const auto now = device->getCurrentBufferSizeSamples();
        for (const auto b : device->getAvailableBufferSizes())
            if (b == now || last == 0 || b >= last * 13 / 10)
            {
                m.addItem (bufferText (b), true, b == now, [this, b] { apply ([b] (auto& s) { s.bufferSize = b; }); });
                last = b;
            }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (buffer_));
    }

    template <typename Change>
    void apply (Change change)
    {
        auto setup = session_.deviceManager().getAudioDeviceSetup();
        change (setup);
        const auto error = session_.deviceManager().setAudioDeviceSetup (setup, true);
        if (error.isNotEmpty() && session_.onAudioNotice != nullptr)
            session_.onAudioNotice (ui::u8 ("오디오 장치를 열지 못했어요: ") + error);
        rebuild();
    }

    Session& session_;
    juce::Viewport view_;
    juce::TextButton output_, input_, rate_, buffer_, bluetooth_;
    ui::Toggle automatic_;
    juce::Label latency_, note_;
    juce::OwnedArray<ui::Toggle> midi_;
    juce::Array<juce::MidiDeviceInfo> midiShown_;
    std::unique_ptr<ui::FormList> form_; // 위의 것들을 자식으로 두므로 먼저 지워진다
};

} // namespace pd
