#pragma once
#include "../engine/Tuner.h"
#include "Components.h"
#include "Theme.h"

namespace pd
{
/** 튜너 화면: 큰 음 이름, 좌우로 움직이는 바늘(센트), 입력 크기.
    바늘은 값이 튈 때 뚝뚝 끊기지 않게 부드럽게 따라간다. 맞으면(±5센트) 초록으로 바뀐다. */
class TunerPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    TunerPage()
    {
        juce::Component::SafePointer<TunerPage> safe (this);
        juce::RuntimePermissions::request (juce::RuntimePermissions::recordAudio, [safe] (bool granted)
        {
            if (safe == nullptr)
                return;
            if (! granted)
                safe->error_ = juce::String::fromUTF8 ("마이크 권한이 필요해요. 설정에서 허용해 주세요.");
            else if (const auto e = safe->tuner_.start(); e.isNotEmpty())
                safe->error_ = juce::String::fromUTF8 ("입력 장치를 열지 못했어요: ") + e;
            safe->repaint();
        });
        startTimerHz (30);
    }

    ~TunerPage() override { tuner_.stop(); }

    int preferredHeight (int) override { return 300; }
    int preferredWidth() override { return 480; }
    Tuner& tuner() { return tuner_; }
    /** 검사용: 지금 보여 주는 음 이름과 바늘 위치(센트). */
    juce::String shownNote() const { return note_; }
    double shownCents() const { return needle_; }
    void tickForTest() { timerCallback(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().reduced (24, 12);
        if (error_.isNotEmpty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::body));
            g.drawFittedText (error_, r, juce::Justification::centred, 3);
            return;
        }

        const auto inTune = active_ && std::abs (needle_) <= 5.0;
        const auto colour = ! active_ ? theme::textDim : (inTune ? juce::Colour (0xff4fc36b) : theme::text);

        // 음 이름
        auto top = r.removeFromTop (r.getHeight() / 2);
        g.setColour (colour);
        g.setFont (theme::display ((float) juce::jmin (96, top.getHeight())));
        g.drawText (active_ ? note_ : juce::String ("--"), top, juce::Justification::centred);

        // 눈금: -50 … 0 … +50 센트
        auto scale = r.removeFromTop (70).toFloat().reduced (8.0f, 0.0f);
        const auto midX = scale.getCentreX();
        const auto half = scale.getWidth() * 0.5f;
        g.setColour (theme::separator);
        g.fillRoundedRectangle (scale.getX(), scale.getCentreY() - 1.5f, scale.getWidth(), 3.0f, 1.5f);
        for (int c = -50; c <= 50; c += 10)
        {
            const auto x = midX + half * (float) c / 50.0f;
            const auto h = c == 0 ? 34.0f : (c % 50 == 0 ? 22.0f : 12.0f);
            g.setColour (c == 0 ? theme::text : theme::textDim);
            g.fillRect (x - 1.0f, scale.getCentreY() - h * 0.5f, 2.0f, h);
        }
        // 맞는 구간 표시
        g.setColour (juce::Colour (0xff4fc36b).withAlpha (0.18f));
        g.fillRoundedRectangle (midX - half * 0.1f, scale.getCentreY() - 20.0f, half * 0.2f, 40.0f, 6.0f);
        // 바늘
        if (active_)
        {
            const auto x = midX + half * (float) juce::jlimit (-50.0, 50.0, needle_) / 50.0f;
            g.setColour (colour);
            g.fillRoundedRectangle (x - 3.0f, scale.getCentreY() - 28.0f, 6.0f, 56.0f, 3.0f);
        }

        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::label));
        const auto text = active_ ? juce::String (hz_, 1) + " Hz   " + (needle_ >= 0.0 ? "+" : "") + juce::String (juce::roundToInt (needle_)) + juce::String::fromUTF8 (" 센트")
                                  : juce::String::fromUTF8 ("소리를 내면 음높이를 재요");
        g.drawText (text, r.removeFromTop (24), juce::Justification::centred);

        // 입력 크기
        auto meter = r.removeFromTop (14).toFloat().withSizeKeepingCentre (juce::jmin (260.0f, (float) r.getWidth()), 6.0f);
        g.setColour (theme::separator);
        g.fillRoundedRectangle (meter, 3.0f);
        g.setColour (theme::primary);
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * level_), 3.0f);
    }

private:
    void timerCallback() override
    {
        const auto r = tuner_.read();
        level_ += (r.level - level_) * 0.4f;
        if (r.valid)
        {
            // 같은 음이면 바늘이 부드럽게 따라가고, 음이 바뀌면 바로 옮긴다
            const auto name = Tuner::noteName (r.midiNote);
            needle_ = (active_ && name == note_) ? needle_ + (r.cents - needle_) * 0.35 : r.cents;
            note_ = name;
            hz_ = r.hz;
            active_ = true;
            silentTicks_ = 0;
        }
        else if (++silentTicks_ > 20)
        {
            active_ = false; // 소리가 끊기고 조금 지나면 지운다
        }
        repaint();
    }

    Tuner tuner_;
    juce::String note_, error_;
    double needle_ = 0.0, hz_ = 0.0;
    float level_ = 0.0f;
    bool active_ = false;
    int silentTicks_ = 0;
};
} // namespace pd
