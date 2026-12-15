#pragma once

#include "../engine/Session.h"
#include "AppSettings.h"
#include "Components.h"
#include "Haptics.h"

namespace pd
{

/** 소리 잡기 줄: 악기 화면(크게 보기 포함) 아래에서 곡을 루프로 들으며 건반으로 소리를 확인한다.
    작곡가가 신스 소리를 잡을 때처럼 "루프 틀어 놓고 → 노브 돌리고 → 건반 쳐 보기"를 한 화면에서.
    ⌄로 접으면 얇은 띠만 남는다 (접기 규칙). */
class AuditionBar : public juce::Component, private juce::MidiKeyboardState::Listener, private juce::Timer
{
public:
    explicit AuditionBar (Session& s) : session_ (s)
    {
        addAndMakeVisible (loopPlay_);
        loopPlay_.setTooltip (juce::String::fromUTF8 ("루프로 듣기 / 멈추기"));
        loopPlay_.onClick = [this] { haptics::click(); toggleLoopPlay(); };

        addAndMakeVisible (range_);
        ui::style (range_, ui::Variant::secondary);
        range_.setTooltip (juce::String::fromUTF8 ("루프 구간"));
        range_.onClick = [this] { showRangeMenu(); };

        for (auto* b : { &octDown_, &octUp_ })
        {
            addAndMakeVisible (*b);
            ui::style (*b, ui::Variant::secondary);
        }
        octDown_.onClick = [this] { shiftOctave (-1); };
        octUp_.onClick = [this] { shiftOctave (1); };

        addAndMakeVisible (keyboard_);
        keyboard_.setKeyWidth (34.0f);
        keyboard_.setScrollButtonsVisible (false);
        keyboard_.setWantsKeyboardFocus (false);
        keyboard_.setAvailableRange (0, 127);
        state_.addListener (this);

        addAndMakeVisible (fold_);
        fold_.setTooltip (juce::String::fromUTF8 ("소리 잡기 줄 접기"));
        fold_.onClick = [this] { setFolded (true); };
        addChildComponent (strip_);
        strip_.onOpen = [this] { setFolded (false); };
        folded_ = settings::folded ("audition");

        refresh();
        startTimerHz (8);
    }

    ~AuditionBar() override
    {
        state_.removeListener (this);
        for (int n = 0; n < 128; ++n)
            if (state_.isNoteOn (1, n))
                session_.previewNoteOff (n);
    }

    /** 펼쳤을 때·접었을 때 높이. */
    int preferredHeight() const { return folded_ || forced_ ? ui::FoldStrip::thickness : 96; }
    /** 화면이 낮으면(폰 가로) 저절로 띠로 둔다 (설정은 그대로). */
    void setForcedFold (bool f)
    {
        f = f && ! userOpened_; // 띠를 눌러 직접 편 뒤로는 그대로 둔다
        if (f != forced_)
        {
            forced_ = f;
            resized();
        }
    }
    std::function<void()> onHeightChanged;

    void setFolded (bool f)
    {
        haptics::tick();
        folded_ = f;
        forced_ = false;
        userOpened_ = ! f;
        settings::setFolded ("audition", f);
        resized();
        if (onHeightChanged)
            onHeightChanged();
    }
    bool isFolded() const { return folded_; }

    juce::Button& loopPlayButton() { return loopPlay_; }
    juce::MidiKeyboardState& keyboardState() { return state_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        g.setColour (theme::outlineVariant.withAlpha (0.5f));
        g.fillRect (0, 0, getWidth(), 1);
    }

    void resized() override
    {
        const auto folded = folded_ || forced_;
        strip_.setVisible (folded);
        for (juce::Component* c : { (juce::Component*) &loopPlay_, (juce::Component*) &range_, (juce::Component*) &octDown_,
                                    (juce::Component*) &octUp_, (juce::Component*) &keyboard_, (juce::Component*) &fold_ })
            c->setVisible (! folded);
        if (folded)
        {
            strip_.setBounds (getLocalBounds());
            return;
        }

        auto r = getLocalBounds().reduced (theme::space::s).withTrimmedTop (1);
        // 왼쪽: 루프 재생(큰 단추) + 구간 / 옥타브 · 오른쪽 끝: 접기
        auto left = r.removeFromLeft (juce::jmin (150, r.getWidth() / 3));
        auto top = left.removeFromTop (left.getHeight() / 2 - 2);
        loopPlay_.setBounds (top.removeFromLeft (top.getHeight() + 8));
        top.removeFromLeft (4);
        range_.setBounds (top);
        left.removeFromTop (4);
        octDown_.setBounds (left.removeFromLeft (left.getWidth() / 2 - 2));
        left.removeFromLeft (4);
        octUp_.setBounds (left);

        fold_.setBounds (r.removeFromRight (theme::size::control).withSizeKeepingCentre (theme::size::control, theme::size::control));
        r.removeFromRight (theme::space::xs);
        r.removeFromLeft (theme::space::s);
        keyboard_.setBounds (r);
        keyboard_.setKeyWidth (juce::jlimit (22.0f, 40.0f, (float) r.getWidth() / 21.0f)); // 세 옥타브쯤
        keyboard_.setAvailableRange (lowest_, 127); // 스크롤 버튼을 숨기면 JUCE 가 항상 범위의 첫 건반부터 그린다. 그래서 범위 자체를 옮긴다
        keyboard_.setLowestVisibleKey (lowest_); // 크기가 정해진 뒤에 (크기 0일 때는 잘린다)
    }

private:
    void toggleLoopPlay()
    {
        if (session_.isPlaying())
        {
            session_.togglePlay();
            refresh();
            return;
        }
        // 루프가 비었거나 너무 짧으면 지금 위치에서 2마디
        if (session_.loopEndBeat() - session_.loopStartBeat() < 1.0)
        {
            const auto bars = session_.barMap();
            const auto bar = bars.barAt (session_.positionBeats());
            session_.setLoopRange (bars.barStart (bar), bars.barStart (bar + 2));
        }
        session_.setLoopEnabled (true);
        session_.seek (session_.loopStartBeat());
        session_.togglePlay();
        refresh();
    }

    void showRangeMenu()
    {
        juce::PopupMenu m;
        const auto bars = session_.barMap();
        const auto bar = bars.barAt (session_.positionBeats());
        const auto here = bars.barStart (bar);
        m.addItem (juce::String::fromUTF8 ("지금 마디부터 1마디"), [this, here, end = bars.barStart (bar + 1)] { setRange (here, end); });
        m.addItem (juce::String::fromUTF8 ("지금 마디부터 2마디"), [this, here, end = bars.barStart (bar + 2)] { setRange (here, end); });
        m.addItem (juce::String::fromUTF8 ("지금 마디부터 4마디"), [this, here, end = bars.barStart (bar + 4)] { setRange (here, end); });
        if (auto* clip = session_.selectedAnyClip())
        {
            const auto a = session_.clipStartBeat (*clip), b = a + session_.clipLengthBeats (*clip);
            m.addItem (juce::String::fromUTF8 ("고른 클립"), [this, a, b] { setRange (a, b); });
        }
        m.addItem (juce::String::fromUTF8 ("곡 전체"), [this] { setRange (0.0, session_.songLengthBeats()); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&range_));
    }

    void setRange (double a, double b)
    {
        session_.setLoopRange (a, b);
        session_.setLoopEnabled (true);
        refresh();
    }

public:
    /** 검사용: 건반 맨 왼쪽에 실제로 보이는 음. */
    int firstShownKeyForTest() const { return (int) keyboard_.getLowestVisibleKey(); }
    void shiftOctaveForTest (int dir) { shiftOctave (dir); }

private:
    void shiftOctave (int dir)
    {
        haptics::tick();
        lowest_ = juce::jlimit (0, 96, lowest_ + dir * 12);
        keyboard_.setAvailableRange (lowest_, 127); // 스크롤 버튼을 숨기면 JUCE 가 항상 범위의 첫 건반부터 그린다. 그래서 범위 자체를 옮긴다
        keyboard_.setLowestVisibleKey (lowest_);
    }

    void refresh()
    {
        loopPlay_.setIcon (session_.isPlaying() ? icons::Kind::pause : icons::Kind::play);
        loopPlay_.setToggleState (session_.isPlaying(), juce::dontSendNotification);
        const auto bars = session_.barMap();
        const auto a = bars.barAt (session_.loopStartBeat() + 1.0e-6) + 1;
        const auto b = bars.barAt (session_.loopEndBeat() - 1.0e-6) + 1; // 구간의 마지막 마디
        const auto text = (session_.loopEnabled() ? juce::String::fromUTF8 ("루프 ") : juce::String::fromUTF8 ("(꺼짐) "))
                          + juce::String (a) + (b > a ? juce::String::fromUTF8 ("–") + juce::String (b) : juce::String()) + juce::String::fromUTF8 ("마디");
        if (range_.getButtonText() != text)
            range_.setButtonText (text);
        octDown_.setButtonText ("C" + juce::String (lowest_ / 12 - 2) + " " + juce::String::fromUTF8 ("▼"));
        octUp_.setButtonText (juce::String::fromUTF8 ("▲"));
    }

    void timerCallback() override { refresh(); }

    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity) override
    {
        session_.previewNoteOn (note, juce::jlimit (1, 127, (int) (velocity * 127.0f)));
    }
    void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override { session_.previewNoteOff (note); }

    Session& session_;
    IconButton loopPlay_ { "Loop play", icons::Kind::play, false };
    juce::TextButton range_, octDown_, octUp_;
    juce::MidiKeyboardState state_;
    juce::MidiKeyboardComponent keyboard_ { state_, juce::MidiKeyboardComponent::horizontalKeyboard };
    IconButton fold_ { "Fold audition", icons::Kind::chevronDown };
    ui::FoldStrip strip_ { juce::String::fromUTF8 ("소리 잡기 (루프·건반)"), icons::Kind::chevronUp };
    bool folded_ = false, forced_ = false, userOpened_ = false;
    int lowest_ = 48; // C2 (JUCE 기본 표기에서 가운데 C = C3)
};

} // namespace pd
