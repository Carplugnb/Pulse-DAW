#pragma once

#include "../engine/LinkSync.h"
#include "../engine/Session.h"
#include "Components.h"
#include "TempoPad.h"

namespace pd
{

/** Ableton Link 의 지금 상태를 한 줄로 */
inline juce::String linkStatusText (Session& session)
{
    auto& link = session.link();
    if (! link.isEnabled())
        return ui::u8 ("꺼짐");
    return link.numPeers() == 0 ? ui::u8 ("찾는 중이에요")
                                : juce::String (link.numPeers()) + ui::u8 ("개 앱과 연결됨 · ") + tempoNumber (session.bpm()) + " BPM";
}

/** 다른 기기와 맞추기 (시트 안 내용): Ableton Link 켜고 끄기 · 연결 상태 · 재생과 정지도 함께 · 미세 조절. */
class SyncPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    explicit SyncPage (Session& s) : session_ (s)
    {
        using ui::u8;
        auto& link = session_.link();
        on_.setToggleState (link.isEnabled(), juce::dontSendNotification);
        on_.onClick = [this]
        {
            session_.link().setEnabled (on_.getToggleState());
            refresh();
        };
        together_.setToggleState (link.startStopSync(), juce::dontSendNotification);
        together_.onClick = [this] { session_.link().setStartStopSync (together_.getToggleState()); };
        nudge_.setValue (link.nudgeMs() / 5);
        nudge_.onChange = [this] (int v) { session_.link().setNudgeMs (v * 5); };
        status_.setFont (theme::font (theme::type::body));
        status_.setColour (juce::Label::textColourId, theme::text);
        status_.setJustificationType (juce::Justification::centredRight);
        note_.setFont (theme::small (theme::type::caption));
        note_.setColour (juce::Label::textColourId, theme::textDim);
        note_.setJustificationType (juce::Justification::topLeft);
        note_.setBorderSize ({ theme::space::s, 0, 0, 0 });
        note_.setText (u8 ("1. 휴대폰 · 태블릿 · 컴퓨터를 같은 Wi-Fi 에 연결해요.\n"
                           "2. 상대 앱에서도 Link 를 켜요 (로직, 에이블턴 라이브, 그 밖의 Link 지원 앱).\n"
                           "3. 재생을 누르면 다 같이 다음 마디부터 시작해요."), juce::dontSendNotification);

        auto form = std::make_unique<ui::FormList>();
        form->addSection ("Ableton Link");
        form->addRow (u8 ("Link 켜기"), on_, 60, u8 ("같은 Wi-Fi 의 다른 앱과 빠르기와 박자를 맞춰요"));
        form->addRow (u8 ("상태"), status_, 0);
        form->addTall (note_, 76);
        form->addRow (u8 ("재생 · 정지도 함께"), together_, 60, u8 ("한쪽에서 틀면 다 같이 시작하고, 멈추면 다 같이 멈춰요. 상대 앱에서도 켜야 해요"));
        form->addRow (u8 ("미세 조절"), nudge_, 160, u8 ("블루투스 스피커처럼 소리가 늦게 나는 기기에서, 이 기기의 소리를 더 일찍 내요"));
        form_ = std::move (form);
        view_.setViewedComponent (form_.get(), false);
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);
        refresh();
        startTimer (300);
    }

    int preferredHeight (int width) override { return form_->heightFor (width); }

    void resized() override
    {
        view_.setBounds (getLocalBounds());
        const auto w = getWidth() - (form_->heightFor (getWidth()) > getHeight() ? 6 : 0);
        form_->setBounds (0, 0, w, form_->heightFor (w));
    }

    ui::Toggle& onSwitch() { return on_; }
    juce::String statusText() const { return status_.getText(); }

private:
    void timerCallback() override { refresh(); }

    void refresh()
    {
        const auto enabled = session_.link().isEnabled();
        on_.setToggleState (enabled, juce::dontSendNotification);
        together_.setEnabled (enabled);
        nudge_.setEnabled (enabled);
        status_.setText (linkStatusText (session_), juce::dontSendNotification);
        status_.setColour (juce::Label::textColourId, session_.link().isFollowing() ? theme::primary : theme::text);
    }

    Session& session_;
    ui::Toggle on_, together_;
    ui::Stepper nudge_ { -60, 60, [] (int v) { return v == 0 ? juce::String::fromUTF8 ("그대로") : (v > 0 ? "+" : "") + juce::String (v * 5) + " ms"; } };
    juce::Label status_, note_;
    std::unique_ptr<ui::FormList> form_; // 위의 것들을 자식으로 두므로 먼저 지워진다
    juce::Viewport view_;
};

} // namespace pd
