#pragma once
#include "Theme.h"
#include "Haptics.h"
#include "../engine/Session.h"

namespace pd
{

/** 표현 덧입히기 슬라이더: 화면 오른쪽 가장자리의 세로 막대 (오른손 엄지 · 손가락).
    엄지 막대의 녹음 단추를 누르고 있는 동안 재생되고, 여기서 올리고 내린 값이 고른 트랙 MIDI 리전의 CC 로 다시 쓰인다.
    위의 칩으로 무엇을 쓸지 (익스프레션 CC11 · 모듈레이션 CC1 · 브레스 CC2 · 볼륨 CC7 · 컷오프 CC74 · 피치 벤드) 고른다. */
class ExpressionStrip : public juce::Component, private juce::Timer
{
public:
    static constexpr int width = 76;

    struct Target { int type; const char* name; const char* shortName; float initial; };
    static const std::vector<Target>& targets()
    {
        static const std::vector<Target> t {
            { 11, "익스프레션 (CC11)", "CC11", 1.0f },
            { 1, "모듈레이션 (CC1)", "CC1", 0.0f },
            { 2, "브레스 (CC2)", "CC2", 0.0f },
            { 7, "볼륨 (CC7)", "CC7", 100.0f / 127.0f },
            { 74, "컷오프 (CC74)", "CC74", 0.5f },
            { te::MidiControllerEvent::pitchWheelType, "피치 벤드", "PB", 0.5f },
        };
        return t;
    }

    ExpressionStrip()
    {
        setName ("ExpressionStrip");
        setTitle (juce::String::fromUTF8 ("표현 덧입히기 슬라이더"));
        value_ = targets()[0].initial;
    }

    std::function<void (float)> onValue;

    int controller() const { return targets()[(size_t) target_].type; }
    float value() const { return value_; }
    void setTarget (int index)
    {
        target_ = juce::jlimit (0, (int) targets().size() - 1, index);
        value_ = targets()[(size_t) target_].initial;
        repaint();
    }
    int targetIndex() const { return target_; }

    void setWriting (bool w)
    {
        writing_ = w;
        if (w)
            startTimerHz (30);
        else
            stopTimer();
        repaint();
    }
    bool isWriting() const { return writing_; }

    /** 시험용: 슬라이더를 그 값으로 끈 것처럼. */
    void setValueForTest (float v) { setValueFromUser (v); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (0, 0, 1, getHeight());

        // 위: 무엇을 쓰는지 (톡 = 바꾸기)
        auto chip = chipArea().toFloat();
        g.setColour (theme::raised);
        g.fillRoundedRectangle (chip, theme::corner::chip);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label, true));
        g.drawText (juce::String::fromUTF8 (targets()[(size_t) target_].shortName), chip, juce::Justification::centred);

        // 막대
        const auto track = trackArea().toFloat();
        g.setColour (theme::lcd);
        g.fillRoundedRectangle (track, theme::corner::card);
        const auto filled = track.withTop (track.getBottom() - track.getHeight() * value_);
        g.setColour ((writing_ ? theme::red : theme::primary).withAlpha (writing_ ? 0.85f : 0.55f));
        g.fillRoundedRectangle (filled, theme::corner::card);
        if (isCentred())
        {
            g.setColour (theme::lineStrong);
            g.fillRect (track.getX() + 6.0f, track.getCentreY() - 0.5f, track.getWidth() - 12.0f, 1.0f);
        }
        // 손잡이 선
        g.setColour (theme::text);
        g.fillRoundedRectangle (track.getX() + 8.0f, filled.getY() - 2.0f, track.getWidth() - 16.0f, 4.0f, 2.0f);

        // 아래: 값과 상태
        auto foot = footArea();
        g.setFont (theme::font (theme::type::label, false));
        g.setColour (writing_ ? theme::red : theme::textDim);
        const auto number = controller() == te::MidiControllerEvent::pitchWheelType ? juce::String (juce::roundToInt ((value_ - 0.5f) * 200.0f)) + "%"
                                                                                       : juce::String (juce::roundToInt (value_ * 127.0f));
        g.drawText (writing_ ? juce::String::fromUTF8 ("● ") + number : number, foot, juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging_ = false;
        if (chipArea().expanded (4).contains (e.getPosition()))
        {
            showTargetMenu();
            return;
        }
        dragging_ = true;
        grabValue_ = value_;
        grabY_ = e.position.y;
        // 막대를 톡 한 자리로 바로 가지 않고 (실수로 값이 튀지 않게) 잡은 자리에서 상대로 움직인다
        haptics::tick();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging_)
            return;
        const auto h = juce::jmax (40.0f, (float) trackArea().getHeight());
        setValueFromUser (grabValue_ + (grabY_ - e.position.y) / h);
    }

    void mouseUp (const juce::MouseEvent&) override { dragging_ = false; }

private:
    bool isCentred() const { return controller() == te::MidiControllerEvent::pitchWheelType || controller() == 74; }

    juce::Rectangle<int> chipArea() const { return { 8, 10, getWidth() - 16, 36 }; }
    juce::Rectangle<int> footArea() const { return getLocalBounds().removeFromBottom (34); }
    juce::Rectangle<int> trackArea() const
    {
        return getLocalBounds().withTrimmedTop (chipArea().getBottom() + 10).withTrimmedBottom (footArea().getHeight() + 4).reduced (12, 0);
    }

    void setValueFromUser (float v)
    {
        v = juce::jlimit (0.0f, 1.0f, v);
        if (isCentred() && std::abs (v - 0.5f) < 0.03f)
            v = 0.5f; // 가운데에 붙는다 (벤드를 원위치로)
        if (juce::approximatelyEqual (v, value_))
            return;
        value_ = v;
        if (onValue)
            onValue (value_);
        repaint();
    }

    void timerCallback() override
    {
        // 손가락을 가만히 두어도 지나간 구간이 그 값으로 이어지게
        if (onValue)
            onValue (value_);
    }

    void showTargetMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("덧입힐 것"));
        for (int i = 0; i < (int) targets().size(); ++i)
            m.addItem (juce::String::fromUTF8 (targets()[(size_t) i].name), ! writing_, i == target_, [safe = juce::Component::SafePointer<ExpressionStrip> (this), i]
            {
                if (safe != nullptr)
                    safe->setTarget (i);
            });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (44));
    }

    int target_ = 0;
    float value_ = 1.0f, grabValue_ = 0.0f, grabY_ = 0.0f;
    bool writing_ = false, dragging_ = false;
};

} // namespace pd
