#pragma once
#include "../engine/PerfLog.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "Theme.h"

namespace pd
{

/** 드럼 패드 4×4 (Logic 의 Drum Pads 처럼): 왼쪽 아래가 가장 낮은 음(기본 C1 = 킥)이고 오른쪽·위로 올라간다.
    여러 손가락으로 동시에 칠 수 있고, 패드의 위쪽을 칠수록 세게 난다. */
class DrumPads : public juce::Component
{
public:
    std::function<void (int note, int velocity)> onNoteOn;
    std::function<void (int note)> onNoteOff;

    DrumPads() { setWantsKeyboardFocus (false); }
    ~DrumPads() override { allOff(); }

    void setBaseNote (int n)
    {
        allOff();
        base_ = juce::jlimit (0, 112, n);
        repaint();
    }
    int baseNote() const { return base_; }

    juce::Rectangle<float> padBounds (int index) const
    {
        const auto area = getLocalBounds().toFloat();
        const auto gap = 6.0f;
        const auto w = (area.getWidth() - gap * 3.0f) / 4.0f, h = (area.getHeight() - gap * 3.0f) / 4.0f;
        const auto col = index % 4, row = 3 - index / 4; // 아래 줄이 낮은 음
        return { area.getX() + (float) col * (w + gap), area.getY() + (float) row * (h + gap), w, h };
    }

    int padAt (juce::Point<float> p) const
    {
        for (int i = 0; i < 16; ++i)
            if (padBounds (i).expanded (3.0f).contains (p))
                return i;
        return -1;
    }

    /** GM 드럼 이름 (C1부터 16개). 그 밖의 음역은 음 이름. */
    juce::String padName (int index) const
    {
        static const char* gm[] = { "Kick", "Rim", "Snare", "Clap", "Snare 2", "Tom L", "HH", "Tom L2",
                                    "HH Pedal", "Tom M", "HH Open", "Tom M2", "Tom H", "Crash", "Tom H2", "Ride" };
        return base_ == 36 ? juce::String (gm[index]) : juce::MidiMessage::getMidiNoteName (base_ + index, true, true, 3);
    }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < 16; ++i)
        {
            const auto r = padBounds (i);
            const auto down = isDown (i);
            // 줄마다 색조를 조금씩 달리해 손이 자리를 기억하게
            const auto base = theme::accent.withRotatedHue ((float) (i / 4) * 0.07f);
            g.setColour (down ? base.brighter (0.2f) : theme::surfaceHigh);
            g.fillRoundedRectangle (r, 12.0f);
            g.setColour (down ? base.brighter (0.5f) : base.withAlpha (0.55f));
            g.fillRoundedRectangle (r.withHeight (4.0f).reduced (12.0f, 0.0f).translated (0.0f, 6.0f), 2.0f);
            g.setColour (down ? theme::background : theme::text);
            g.setFont (theme::small (r.getHeight() < 44.0f ? 11.0f : 13.0f, true));
            g.drawText (padName (i), r.reduced (8.0f, 4.0f), juce::Justification::centredBottom, true);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override { press (e.source.getIndex(), e.position); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        // 손가락을 미끄러뜨려 옆 패드로 넘어가면 그 패드가 난다
        const auto pad = padAt (e.position);
        const auto it = held_.find (e.source.getIndex());
        if (it != held_.end() && pad >= 0 && pad != it->second)
        {
            release (e.source.getIndex());
            press (e.source.getIndex(), e.position);
        }
    }
    void mouseUp (const juce::MouseEvent& e) override { release (e.source.getIndex()); }

    /** 시험용: 손가락 번호로 누르고 떼기 */
    void press (int finger, juce::Point<float> pos)
    {
        const auto pad = padAt (pos);
        if (pad < 0)
            return;
        release (finger);
        const auto r = padBounds (pad);
        const auto up = juce::jlimit (0.0f, 1.0f, (r.getBottom() - pos.y) / juce::jmax (1.0f, r.getHeight()));
        held_[finger] = pad;
        if (onNoteOn)
            onNoteOn (base_ + pad, juce::jlimit (1, 127, juce::roundToInt (70.0f + up * 57.0f)));
        repaint (r.getSmallestIntegerContainer());
    }

    void release (int finger)
    {
        const auto it = held_.find (finger);
        if (it == held_.end())
            return;
        const auto pad = it->second;
        held_.erase (it);
        if (! isDown (pad) && onNoteOff)
            onNoteOff (base_ + pad);
        repaint (padBounds (pad).getSmallestIntegerContainer());
    }

    void allOff()
    {
        while (! held_.empty())
            release (held_.begin()->first);
    }

private:
    bool isDown (int pad) const
    {
        for (auto& h : held_)
            if (h.second == pad)
                return true;
        return false;
    }

    std::map<int, int> held_; // 손가락 → 패드
    int base_ = 36;           // C1 (GM 킥)
};

/** 화면 건반·드럼 패드. 누르면 선택된 트랙의 악기로 소리가 난다 (멀티 터치 가능). */
class KeyboardPanel : public juce::Component, private juce::MidiKeyboardState::Listener
{
public:
    explicit KeyboardPanel (Session& s) : session_ (s)
    {
        state_.addListener (this);
        addAndMakeVisible (keyboard_);
        keyboard_.setKeyWidth (40.0f);
        keyboard_.setScrollButtonsVisible (false);
        keyboard_.setOctaveForMiddleC (3); // 피아노롤과 같은 표기 (60 = C3)
        keyboard_.setWantsKeyboardFocus (false);

        addChildComponent (pads_);
        pads_.onNoteOn = [this] (int note, int velocity) { session_.previewNoteOn (note, velocity); };
        pads_.onNoteOff = [this] (int note) { session_.previewNoteOff (note); };
        mode_.setTooltip (juce::String::fromUTF8 ("건반 ↔ 드럼 패드"));
        mode_.onClick = [this] { setPadsShown (! padsShown_); };

        for (auto* b : { &down_, &up_, &mode_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }
        down_.onClick = [this] { shift (-12); };
        up_.onClick = [this] { shift (12); };
    }

    ~KeyboardPanel() override
    {
        state_.removeListener (this);
    }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("keys.paint");
        g.fillAll (theme::surface);
        g.setColour (theme::text);
        g.setFont (theme::small (13.0f, true));
        g.drawText (juce::MidiMessage::getMidiNoteName (padsShown_ ? pads_.baseNote() : lowestKey_, true, true, 3),
                    labelArea_, juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        auto side = r.removeFromLeft (56);
        // 낮은 화면(폰 가로)에서는 버튼을 낮춰 셋이 다 들어가게
        const auto bh = juce::jlimit (28, 44, (side.getHeight() - 24 - 12) / 3);
        down_.setBounds (side.removeFromBottom (bh));
        side.removeFromBottom (6);
        up_.setBounds (side.removeFromBottom (bh));
        labelArea_ = side.removeFromBottom (24);
        mode_.setBounds (side.removeFromTop (bh));
        r.removeFromLeft (8);

        // 패드는 정사각형에 가깝게, 가운데에 (너무 넓게 퍼지면 손이 멀다)
        pads_.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), juce::roundToInt ((float) r.getHeight() * 2.2f)), r.getHeight()));

        // 화면이 작으면 건반을 조금 좁혀서 한 옥타브 이상은 보이게 한다.
        keyboard_.setKeyWidth (juce::jlimit (28.0f, 48.0f, (float) r.getWidth() / 15.0f));
        keyboard_.setBounds (r);
        keyboard_.setLowestVisibleKey (lowestKey_); // 크기가 정해진 뒤에 맞춰야 적용된다
    }

    juce::MidiKeyboardState& state() { return state_; }
    DrumPads& pads() { return pads_; }
    juce::Button& modeButton() { return mode_; }
    bool padsShown() const { return padsShown_; }

    /** 패널이 보일 때: 고른 트랙이 드럼 킷이면 패드를, 아니면 건반을 먼저 보여 준다.
        (같은 트랙에서 사용자가 직접 바꿨으면 그대로 둔다.) */
    void visibilityChanged() override
    {
        if (! isVisible())
            return;
        auto* track = session_.selectedTrack();
        const auto id = track != nullptr ? track->itemID : te::EditItemID();
        if (id == autoModeTrack_)
            return;
        autoModeTrack_ = id;
        auto* inst = track != nullptr ? session_.instrumentOf (*track) : nullptr;
        setPadsShown (inst != nullptr && builtInIdOf (*inst) == "drums");
    }

    /** 건반 ↔ 드럼 패드. */
    void setPadsShown (bool on)
    {
        state_.allNotesOff (1);
        pads_.allOff();
        padsShown_ = on;
        pads_.setVisible (on);
        keyboard_.setVisible (! on);
        mode_.setButtonText (juce::String::fromUTF8 (on ? "건반" : "패드"));
        up_.setButtonText (on ? "+16" : "+Oct");
        down_.setButtonText (on ? "-16" : "-Oct");
        repaint();
    }

private:
    void shift (int semitones)
    {
        if (padsShown_)
        {
            // 패드는 16개씩 넘긴다 (한 판)
            pads_.setBaseNote (juce::jlimit (4, 100, pads_.baseNote() + (semitones > 0 ? 16 : -16)));
            repaint();
            return;
        }
        state_.allNotesOff (1);
        lowestKey_ = juce::jlimit (12, 96, lowestKey_ + semitones);
        keyboard_.setLowestVisibleKey (lowestKey_);
        repaint();
    }

    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity) override
    {
        session_.previewNoteOn (note, juce::jlimit (1, 127, (int) (velocity * 127.0f)));
    }

    void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override
    {
        session_.previewNoteOff (note);
    }

    Session& session_;
    juce::MidiKeyboardState state_;
    juce::MidiKeyboardComponent keyboard_ { state_, juce::MidiKeyboardComponent::horizontalKeyboard };
    juce::TextButton down_ { "-Oct" }, up_ { "+Oct" }, mode_ { juce::String::fromUTF8 ("패드") };
    DrumPads pads_;
    bool padsShown_ = false;
    te::EditItemID autoModeTrack_;
    juce::Rectangle<int> labelArea_;
    int lowestKey_ = 48; // C2
};

} // namespace pd
