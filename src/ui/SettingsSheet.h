#pragma once

#include "../engine/Session.h"
#include "AppSettings.h"
#include "AudioSettingsSheet.h"
#include "Components.h"

namespace pd
{

inline constexpr const char* appVersion = "0.10.0";

/** 오픈소스 고지 페이지. */
class LicensesPage : public juce::Component, public ui::SheetContent
{
public:
    LicensesPage()
    {
        text_.setMultiLine (true);
        text_.setReadOnly (true);
        text_.setScrollbarsShown (true);
        text_.setCaretVisible (false);
        text_.setFont (theme::font (theme::type::label));
        text_.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        text_.setText (ui::u8 (
            "PocketDAW — GPL-3.0-or-later\n\n"
            "Tracktion Engine (GPLv3), JUCE (AGPLv3)\n"
            "Dexed (GPLv3), OB-Xf (GPLv3, Surge Synth Team), Vial — Vital 소스 기반 (GPLv3)\n"
            "Airwindows 이펙트 (MIT, Chris Johnson)\n"
            "글꼴: Pretendard, Space Grotesk, Space Mono, Doto (SIL OFL 1.1)\n\n"
            "Vital은 Matt Tytel의 상표이며 Vial은 Vital 소스로 만든 별도 빌드예요. "
            "각 구성 요소의 라이선스 전문은 소스 저장소의 LICENSE 파일에 있어요."));
        addAndMakeVisible (text_);
    }

    int preferredHeight (int) override { return 320; }
    void resized() override { text_.setBounds (getLocalBounds().reduced (theme::space::l, theme::space::m)); }

private:
    juce::TextEditor text_;
};

/** 앱 설정 (톱니). 항목은 바로 반영된다. 아직 안 만든 기능의 설정은 넣지 않는다. */
class SettingsPage : public ui::FormList
{
public:
    SettingsPage (Session& s, ui::Sheet& sheet, std::function<void (theme::Style)> restyle)
        : session_ (s), sheet_ (sheet), restyle_ (std::move (restyle))
    {
        addSection (ui::u8 ("오디오"));
        ui::style (audio_, ui::Variant::secondary);
        audio_.onClick = [this] { sheet_.push (ui::u8 ("오디오"), std::make_unique<AudioSettingsPage> (session_)); };
        addRow (ui::u8 ("장치·버퍼·MIDI 입력"), audio_, 0, currentAudioText());

        addSection (ui::u8 ("재생"));
        metronome_.setToggleState (session_.metronomeEnabled(), juce::dontSendNotification);
        metronome_.onClick = [this] { session_.setMetronomeEnabled (metronome_.getToggleState()); };
        addRow (ui::u8 ("메트로놈"), metronome_, 60);
        const auto side = settings::thumbSide();
        thumb_.setSelected (side == "right" ? 1 : side == "off" ? 2 : 0);
        thumb_.onChange = [this] (int i)
        {
            settings::setThumbSide (i == 1 ? "right" : i == 2 ? "off" : "left");
            if (onLayoutChanged)
                onLayoutChanged();
        };
        addRow (ui::u8 ("엄지 버튼"), thumb_, 260, ui::u8 ("쥔 손 엄지로 재생·녹음 (태블릿·가로 화면)"));

        addSection (ui::u8 ("화면"));
        style_.setSelected (theme::style() == theme::Style::nothing ? 1 : 0);
        style_.onChange = [this] (int i)
        {
            const auto st = i == 1 ? theme::Style::nothing : theme::Style::logic;
            settings::setThemeName (st == theme::Style::nothing ? "nothing" : "logic");
            // 이 시트도 다시 만들어지므로 지금 콜백이 끝난 다음에 한다.
            if (restyle_)
                juce::MessageManager::callAsync ([fn = restyle_, st] { fn (st); });
        };
        addRow (ui::u8 ("스타일"), style_, 260);
       #if JUCE_ANDROID
        gpu_.setToggleState (settings::gpuRendering(), juce::dontSendNotification);
        gpu_.onClick = [this] { settings::setGpuRendering (gpu_.getToggleState()); if (onRendererChanged) onRendererChanged(); };
        addRow (ui::u8 ("빠른 화면 그리기 (GPU)"), gpu_, 60, ui::u8 ("끄면 소프트웨어로 그려요. 화면이 깨질 때만 끄세요."));
       #endif

        addSection (ui::u8 ("문제 찾기"));
        diag_.setToggleState (settings::touchDiagnostics(), juce::dontSendNotification);
        diag_.onClick = [this] { settings::setTouchDiagnostics (diag_.getToggleState()); if (onDiagnosticsChanged) onDiagnosticsChanged(); };
        addRow (ui::u8 ("터치 진단 표시"), diag_, 60, ui::u8 ("손가락이 어느 부품에 닿았는지 화면 위에 적어요"));

        addSection (ui::u8 ("정보"));
        version_.setText (juce::String ("PocketDAW ") + appVersion, juce::dontSendNotification);
        version_.setFont (theme::small (theme::type::label));
        version_.setColour (juce::Label::textColourId, theme::textDim);
        version_.setJustificationType (juce::Justification::centredRight);
        addRow (ui::u8 ("버전"), version_);
        ui::style (licenses_, ui::Variant::secondary);
        licenses_.onClick = [this] { sheet_.push (ui::u8 ("오픈소스 라이선스"), std::make_unique<LicensesPage>()); };
        addRow (ui::u8 ("오픈소스 라이선스"), licenses_, 120);
    }

    std::function<void()> onRendererChanged;
    std::function<void()> onLayoutChanged, onDiagnosticsChanged;
    ui::Segmented& thumbControl() { return thumb_; }

    juce::TextButton& audioButton() { return audio_; }
    ui::Segmented& styleControl() { return style_; }

private:
    juce::String currentAudioText() const
    {
        if (auto* d = session_.deviceManager().getCurrentAudioDevice())
        {
            const auto rate = d->getCurrentSampleRate();
            return juce::String (rate / 1000.0, 1) + " kHz  ·  " + juce::String (1000.0 * d->getCurrentBufferSizeSamples() / juce::jmax (1.0, rate), 1) + " ms";
        }
        return ui::u8 ("장치 없음");
    }

    Session& session_;
    ui::Sheet& sheet_;
    std::function<void (theme::Style)> restyle_;
    juce::TextButton audio_ { ui::u8 ("열기") }, licenses_ { ui::u8 ("보기") };
    ui::Toggle metronome_, gpu_, diag_;
    ui::Segmented style_ { juce::StringArray { "Logic", "Nothing" } };
    ui::Segmented thumb_ { juce::StringArray { juce::String::fromUTF8 ("왼쪽"), juce::String::fromUTF8 ("오른쪽"), juce::String::fromUTF8 ("끄기") } };
    juce::Label version_;
};

} // namespace pd
