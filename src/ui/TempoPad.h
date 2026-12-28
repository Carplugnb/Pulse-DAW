#pragma once

#include "../engine/Session.h"
#include "Components.h"
#include <deque>

namespace pd
{

/** 빠르기를 숫자로: 128 · 91.5 · 127.96 (필요한 자리까지만) */
inline juce::String tempoNumber (double bpm)
{
    auto text = juce::String (bpm, 2);
    return text.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
}

/** 두드린 때들로 빠르기를 잰다. 한 번 늦게 친 것에 흔들리지 않게 최근 여덟 번에 직선을 맞추고, 2초 넘게 쉬면 새로 센다. */
class TapTempo
{
public:
    /** 두드렸다 (ms). 잰 빠르기 (BPM, 정수), 아직 모르면 0 */
    double tap (double ms)
    {
        if (! times_.empty() && (ms - times_.back() > 2000.0 || ms <= times_.back()))
            times_.clear();
        times_.push_back (ms);
        if (times_.size() > 8)
            times_.pop_front();
        ++count_;
        if (times_.size() == 1)
            count_ = 1;
        if (times_.size() < 3)
            return 0.0;
        // 몇 번째인지(가로)와 때(세로)의 최소제곱 기울기 = 한 박의 길이
        const auto n = (double) times_.size();
        const auto middle = (n - 1.0) / 2.0;
        double up = 0.0, down = 0.0;
        for (size_t i = 0; i < times_.size(); ++i)
        {
            up += ((double) i - middle) * (times_[i] - times_.front());
            down += ((double) i - middle) * ((double) i - middle);
        }
        return juce::jlimit (20.0, 400.0, std::round (60000.0 * down / juce::jmax (1.0, up)));
    }
    /** 이번에 이어서 두드린 수 */
    int count() const { return count_; }

private:
    std::deque<double> times_;
    int count_ = 0;
};

/** 빠르기 창: 숫자를 눌러 적거나, 하나씩 올리고 내리거나, 박자에 맞춰 두드려 잰다. LCD 의 빠르기를 톡 하면 뜬다.
    곡 중간에 빠르기가 바뀌는 곡이면 재생 위치에 걸린 빠르기를 바꾼다. */
class TempoPad : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    explicit TempoPad (Session& s) : session_ (s)
    {
        using ui::u8;
        for (auto* b : { &minus_, &plus_, &half_, &twice_, &more_ })
        {
            ui::style (*b, b == &more_ ? ui::Variant::ghost : ui::Variant::secondary);
            addAndMakeVisible (*b);
        }
        for (auto* b : { &minus_, &plus_ })
            b->setRepeatSpeed (400, 80);
        minus_.setTitle (u8 ("빠르기 1 줄이기"));
        plus_.setTitle (u8 ("빠르기 1 올리기"));
        half_.setTitle (u8 ("절반 빠르기로"));
        twice_.setTitle (u8 ("두 배 빠르기로"));
        // 91.5 에서 누르면 91 · 92 로
        minus_.onClick = [this] { change (std::ceil (now() - 1.0 - 1.0e-6), "Tempo step"); };
        plus_.onClick = [this] { change (std::floor (now() + 1.0 + 1.0e-6), "Tempo step"); };
        half_.onClick = [this] { change (now() / 2.0, {}); };
        twice_.onClick = [this] { change (now() * 2.0, {}); };
        more_.onClick = [this] { if (onTempoTrack != nullptr) onTempoTrack(); };

        number_.setFont (theme::display (40.0f));
        number_.setColour (juce::Label::textColourId, theme::text);
        number_.setJustificationType (juce::Justification::centred);
        number_.setEditable (true, true, true);
        number_.setKeyboardType (juce::TextInputTarget::decimalKeyboard);
        number_.setTitle (u8 ("빠르기 (BPM), 눌러서 적기"));
        number_.onEditorShow = [this]
        {
            if (auto* e = number_.getCurrentTextEditor())
            {
                e->setJustification (juce::Justification::centred);
                e->setInputRestrictions (6, "0123456789.,");
                e->selectAll();
            }
        };
        number_.onTextChange = [this]
        {
            const auto typed = number_.getText().replaceCharacter (',', '.').getDoubleValue();
            if (typed > 0.0)
                change (typed, {});
            refresh();
        };
        addAndMakeVisible (number_);

        ui::style (tap_, ui::Variant::primary);
        tap_.setButtonText (u8 ("탭해서 재기 · 박자에 맞춰 톡톡 두드려요"));
        tap_.setTitle (u8 ("박자에 맞춰 두드려 빠르기 재기"));
        tap_.onTap = [this] (double ms) { tapped (ms); };
        addAndMakeVisible (tap_);
        refresh();
        startTimer (200);
    }

    int preferredWidth() override { return 400; }
    int preferredHeight (int) override { return 64 + gap + 72 + gap + theme::size::control + theme::space::l + theme::space::s; }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        g.drawText ("BPM", number_.getBounds().withTop (number_.getBottom() - 16), juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::l, 0).withTrimmedBottom (theme::space::s);
        auto top = r.removeFromTop (64);
        const auto round = theme::size::touch;
        minus_.setBounds (top.removeFromLeft (round).withSizeKeepingCentre (round, round));
        plus_.setBounds (top.removeFromRight (round).withSizeKeepingCentre (round, round));
        number_.setBounds (top.reduced (theme::space::s, 0));
        r.removeFromTop (gap);
        tap_.setBounds (r.removeFromTop (72));
        r.removeFromTop (gap);
        auto bottom = r.removeFromTop (theme::size::control);
        half_.setBounds (bottom.removeFromLeft (64));
        bottom.removeFromLeft (theme::space::s);
        twice_.setBounds (bottom.removeFromLeft (64));
        bottom.removeFromLeft (theme::space::s);
        more_.setBounds (bottom);
    }

    /** "템포 변화 · 박자 · 조" */
    std::function<void()> onTempoTrack;

    juce::Label& number() { return number_; }
    juce::Button& plusButton() { return plus_; }
    juce::Button& twiceButton() { return twice_; }
    juce::Button& halfButton() { return half_; }
    juce::Button& tapButton() { return tap_; }
    /** 이때 두드린 것으로 친다 (ms) */
    void tapped (double ms)
    {
        const auto bpm = taps_.tap (ms);
        tap_.setButtonText (taps_.count() < 3 ? ui::u8 ("계속 두드려요") : ui::u8 ("박자에 맞춰 계속 두드려요 · ") + juce::String (taps_.count()) + ui::u8 ("번"));
        if (bpm > 0.0)
            change (bpm, "Tempo tap");
    }

private:
    /** 누르는 순간에 잰다 (떼는 때는 사람마다 다르다) */
    struct TapButton : juce::TextButton
    {
        std::function<void (double)> onTap;
        void mouseDown (const juce::MouseEvent& e) override
        {
            juce::TextButton::mouseDown (e);
            if (isEnabled() && onTap != nullptr)
                onTap ((double) e.eventTime.toMilliseconds());
        }
    };

    double now() const { return session_.bpmAt (session_.positionBeats()); }

    /** 이어서 누르고 두드린 것(step 이 같다)은 되돌리기 한 번으로 묶는다 */
    void change (double bpm, const juce::String& step)
    {
        auto& um = session_.undoManager();
        const auto name = step.isEmpty() ? juce::String ("Tempo") : step;
        if (step.isEmpty() || step != lastStep_ || um.getCurrentTransactionName() != name)
            um.beginNewTransaction (name);
        lastStep_ = step;
        session_.setBpmHere (juce::jlimit (20.0, 400.0, bpm));
        refresh();
    }

    void timerCallback() override { refresh(); }
    void refresh()
    {
        if (number_.isBeingEdited())
            return;
        if (const auto text = tempoNumber (now()); text != number_.getText())
            number_.setText (text, juce::dontSendNotification);
    }

    static constexpr int gap = theme::space::m;
    Session& session_;
    TapTempo taps_;
    juce::TextButton minus_ { juce::String::fromUTF8 ("−") }, plus_ { "+" }, half_ { juce::String::fromUTF8 ("÷ 2") }, twice_ { juce::String::fromUTF8 ("× 2") },
                     more_ { juce::String::fromUTF8 ("템포 변화 · 박자 · 조") };
    TapButton tap_;
    juce::Label number_;
    juce::String lastStep_;
};

/** LCD 의 빠르기 칸: 좌우로 끌면 지금 값에서 하나씩 오르내리고, 톡 하면 빠르기 창을 연다. */
class TempoField : public juce::Slider
{
public:
    TempoField()
    {
        setSliderStyle (juce::Slider::LinearBar);
        setRange (20.0, 400.0, 0.01);
        setTextValueSuffix (" BPM");
        setTextBoxIsEditable (false);
        setTitle (juce::String::fromUTF8 ("템포"));
        setWantsKeyboardFocus (false);
        setVelocityBasedMode (false);
        setSliderSnapsToMousePosition (false); // 손가락 자리의 값으로 튀지 않게
        setMouseDragSensitivity (760);         // 2dp 에 1 BPM
        setScrollWheelEnabled (false);
        textFromValueFunction = [] (double v) { return tempoNumber (v); };
    }

    std::function<void()> onTap;

    void mouseDown (const juce::MouseEvent& e) override
    {
        from_ = getValue();
        slip_ = 0.0f;
        juce::Slider::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        // 손가락은 톡 할 때도 조금 미끄러진다: 8dp 를 넘어야 끈 것이고, 거기서부터 센다
        const auto moved = e.position.x - e.mouseDownPosition.x;
        if (juce::approximatelyEqual (slip_, 0.0f))
        {
            if (std::abs (moved) < 8.0f)
                return;
            slip_ = moved > 0.0f ? 8.0f : -8.0f;
        }
        juce::Slider::mouseDrag (e.withNewPosition (e.position.translated (-slip_, 0.0f)));
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::Slider::mouseUp (e);
        if (isEnabled() && juce::approximatelyEqual (slip_, 0.0f) && getLocalBounds().expanded (12).contains (e.getPosition()) && onTap != nullptr)
            onTap();
    }
    double snapValue (double v, DragMode mode) override
    {
        if (mode == notDragging)
            return v;
        return std::abs (v - from_) < 0.5 ? from_ : std::round (v);
    }

private:
    double from_ = 120.0;
    float slip_ = 0.0f; // 끌기로 치기 시작한 만큼 (0 = 아직 톡)
};

} // namespace pd
