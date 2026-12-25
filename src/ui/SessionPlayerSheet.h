#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** Pulse Band 설정 (드럼 · 베이스 · 건반 연주자 편집기).
    스타일 · 복잡도 · 세기 · 스윙 · 필인을 바꾸면 그 자리에서 리전을 다시 연주한다.
    슬라이더 한 번 끌기 = 되돌리기 한 번. 위에는 리전의 실제 음을 앞 네 마디만 그려 보인다. */
class SessionPlayerPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    SessionPlayerPage (Session& s, te::MidiClip& clip)
        : session_ (s), clipId_ (clip.itemID),
          kind_ (s.playerSettings (clip) ? s.playerSettings (clip)->kind : Session::PlayerKind::drums),
          styles_ (Session::playerStyles (kind_))
    {
        if (auto now = session_.playerSettings (clip))
            settings_ = *now;

        styles_.setSelected (settings_.style);
        styles_.onChange = [this] (int i)
        {
            haptics::tick();
            auto s2 = settings_;
            s2.style = i;
            apply (s2, false);
        };
        addAndMakeVisible (styles_);

        setUpSlider (complexity_, u8 ("단순"), u8 ("복잡"), [] (Session::PlayerSettings& p) -> float& { return p.complexity; });
        setUpSlider (intensity_, u8 ("부드럽게"), u8 ("세게"), [] (Session::PlayerSettings& p) -> float& { return p.intensity; });
        setUpSlider (swing_, u8 ("곧게"), u8 ("셔플"), [] (Session::PlayerSettings& p) -> float& { return p.swing; });

        fills_.setToggleState (settings_.fills, juce::dontSendNotification);
        fills_.onClick = [this]
        {
            haptics::tick();
            auto s2 = settings_;
            s2.fills = fills_.getToggleState();
            apply (s2, false);
        };
        addAndMakeVisible (fills_);
        fills_.setVisible (kind_ == Session::PlayerKind::drums);

        // 드럼: 하프타임 · 간단한 킷, 베이스 · 건반: 음역
        const auto drums = kind_ == Session::PlayerKind::drums;
        for (auto* t : { &halfTime_, &simpleKit_ })
        {
            addChildComponent (*t);
            t->setVisible (drums);
        }
        halfTime_.setToggleState (settings_.halfTime, juce::dontSendNotification);
        halfTime_.onClick = [this] { haptics::tick(); auto s2 = settings_; s2.halfTime = halfTime_.getToggleState(); apply (s2, false); };
        simpleKit_.setToggleState (settings_.simpleKit, juce::dontSendNotification);
        simpleKit_.onClick = [this] { haptics::tick(); auto s2 = settings_; s2.simpleKit = simpleKit_.getToggleState(); apply (s2, false); };
        addChildComponent (octave_);
        octave_.setVisible (! drums);
        octave_.setSelected (settings_.octave + 1);
        octave_.onChange = [this] (int i) { haptics::tick(); auto s2 = settings_; s2.octave = i - 1; apply (s2, false); };

        ui::style (again_, ui::Variant::primary);
        again_.onClick = [this]
        {
            haptics::click();
            auto s2 = settings_;
            s2.seed = settings_.seed % 9973 + 1;
            apply (s2, false);
        };
        addAndMakeVisible (again_);
        ui::style (refit_, ui::Variant::secondary);
        refit_.onClick = [this]
        {
            if (auto* c = this->clip())
            {
                haptics::click();
                session_.batch ("Pulse Band", [&] { session_.regeneratePlayer (*c); });
                repaint();
            }
        };
        addAndMakeVisible (refit_);
        startTimerHz (4);
    }

    int preferredHeight (int) override { return kind_ == Session::PlayerKind::drums ? 570 : 480; }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        preview_ = r.removeFromTop (96);
        r.removeFromTop (14);
        styles_.setBounds (r.removeFromTop (44));
        r.removeFromTop (10);
        for (auto* row : { &complexity_, &intensity_, &swing_ })
        {
            auto line = r.removeFromTop (56);
            row->labels = line.removeFromTop (18);
            row->slider.setBounds (line);
        }
        r.removeFromTop (6);
        if (kind_ == Session::PlayerKind::drums)
        {
            for (auto [toggle, label] : { std::pair { &fills_, &fillsLabel_ }, std::pair { &halfTime_, &halfTimeLabel_ }, std::pair { &simpleKit_, &simpleKitLabel_ } })
            {
                auto line = r.removeFromTop (44);
                *label = line;
                toggle->setBounds (line.removeFromRight (60));
            }
        }
        else
        {
            auto line = r.removeFromTop (44);
            octaveLabel_ = line.removeFromLeft (70);
            octave_.setBounds (line);
        }
        r.removeFromTop (12);
        auto buttons = r.removeFromTop (44);
        again_.setBounds (buttons.removeFromLeft (juce::jmin (180, buttons.getWidth() / 2 - 4)));
        buttons.removeFromLeft (8);
        refit_.setBounds (buttons.removeFromLeft (juce::jmin (200, buttons.getWidth())));
    }

    void paint (juce::Graphics& g) override
    {
        auto* c = clip();
        // 미리보기: 리전의 실제 음, 앞 네 마디
        g.setColour (theme::surfaceHigh);
        g.fillRoundedRectangle (preview_.toFloat(), 12.0f);
        if (c != nullptr)
        {
            const auto beats = juce::jmin (16.0, session_.clipLengthBeats (*c));
            auto box = preview_.toFloat().reduced (10.0f, 8.0f).withTrimmedTop (16.0f); // 위 16px 는 글자 자리
            g.setColour (theme::lineMid);
            for (int b = 0; b <= (int) beats; b += 4)
                g.fillRect (box.getX() + box.getWidth() * (float) (b / beats), box.getY(), 1.0f, box.getHeight());
            int lo = 127, hi = 0;
            auto& seq = c->getSequence();
            for (auto* n : seq.getNotes())
                lo = juce::jmin (lo, n->getNoteNumber()), hi = juce::jmax (hi, n->getNoteNumber());
            const auto range = (float) juce::jmax (12, hi - lo + 1);
            const auto offset = c->getOffsetInBeats().inBeats();
            const auto colour = c->getTrack() != nullptr ? c->getTrack()->getColour() : theme::primary;
            for (auto* n : seq.getNotes())
            {
                const auto start = n->getStartBeat().inBeats() - offset;
                if (start < 0.0 || start >= beats)
                    continue;
                const auto x = box.getX() + box.getWidth() * (float) (start / beats);
                const auto w = juce::jmax (2.0f, box.getWidth() * (float) (n->getLengthBeats().inBeats() / beats) - 1.0f);
                const auto y = box.getBottom() - box.getHeight() * ((float) (n->getNoteNumber() - lo) + 1.0f) / range;
                g.setColour (colour.withAlpha (0.35f + 0.65f * (float) n->getVelocity() / 127.0f));
                g.fillRoundedRectangle (x, y, w, juce::jmax (3.0f, box.getHeight() / range - 1.0f), 1.5f);
            }
            g.setColour (theme::textDim);
            g.setFont (theme::font (12.0f));
            g.drawText (juce::String (seq.getNumNotes()) + u8 ("음 · 앞 4마디"), preview_.reduced (12, 4).removeFromTop (18), juce::Justification::centredRight);
        }
        else
        {
            g.setColour (theme::textDim);
            g.drawText (u8 ("리전이 없어졌어요"), preview_, juce::Justification::centred);
        }

        g.setFont (theme::font (13.0f, true));
        for (auto* row : { &complexity_, &intensity_, &swing_ })
        {
            g.setColour (theme::textDim);
            g.drawText (row->left, row->labels, juce::Justification::centredLeft);
            g.drawText (row->right, row->labels, juce::Justification::centredRight);
            g.setColour (theme::text);
            g.drawText (row->title, row->labels, juce::Justification::centred);
        }
        if (fills_.isVisible())
        {
            g.setColour (theme::text);
            g.setFont (theme::font (14.0f, true));
            g.drawText (u8 ("필인 - 4마디마다 탐 · 스네어로 넘어가기"), fillsLabel_.withTrimmedRight (70), juce::Justification::centredLeft, true);
            g.drawText (u8 ("하프타임 - 스네어가 3박에, 반 빠르기 느낌"), halfTimeLabel_.withTrimmedRight (70), juce::Justification::centredLeft, true);
            g.drawText (u8 ("킥 · 스네어 · 하이햇만"), simpleKitLabel_.withTrimmedRight (70), juce::Justification::centredLeft, true);
        }
        if (octave_.isVisible())
        {
            g.setColour (theme::text);
            g.setFont (theme::font (14.0f, true));
            g.drawText (u8 ("음역"), octaveLabel_, juce::Justification::centredLeft, true);
        }
    }

    // 시험용
    ui::Segmented& styleControl() { return styles_; }
    juce::Slider& complexitySlider() { return complexity_.slider; }
    juce::Slider& intensitySlider() { return intensity_.slider; }
    ui::Toggle& fillsToggle() { return fills_; }
    ui::Toggle& halfTimeToggle() { return halfTime_; }
    ui::Segmented& octaveControl() { return octave_; }
    juce::TextButton& againButton() { return again_; }

private:
    struct Row
    {
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::String title, left, right;
        juce::Rectangle<int> labels;
        bool dragging = false, firstInDrag = true;
    };

    te::MidiClip* clip() const { return dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), clipId_)); }

    void setUpSlider (Row& row, const juce::String& left, const juce::String& right, std::function<float& (Session::PlayerSettings&)> field)
    {
        row.left = left;
        row.right = right;
        row.title = &row == &complexity_ ? u8 ("복잡도") : &row == &intensity_ ? u8 ("세기") : u8 ("스윙");
        auto& sl = row.slider;
        sl.setRange (0.0, 1.0, 0.01);
        sl.setValue (field (settings_), juce::dontSendNotification);
        sl.setDoubleClickReturnValue (true, &row == &swing_ ? 0.0 : 0.5);
        sl.setWantsKeyboardFocus (false);
        sl.onDragStart = [&row] { row.dragging = true; row.firstInDrag = true; };
        sl.onDragEnd = [&row] { row.dragging = false; };
        sl.onValueChange = [this, &row, field]
        {
            auto s2 = settings_;
            field (s2) = (float) row.slider.getValue();
            // 한 번 끄는 동안의 변화는 되돌리기 한 번으로 묶는다
            apply (s2, row.dragging && ! row.firstInDrag);
            row.firstInDrag = false;
        };
        addAndMakeVisible (sl);
    }

    void apply (const Session::PlayerSettings& next, bool mergeWithPrevious)
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        settings_ = next;
        if (mergeWithPrevious)
        {
            Session::ScopedSameTransaction same (session_);
            session_.setPlayerSettings (*c, next);
        }
        else
        {
            session_.setPlayerSettings (*c, next);
        }
        repaint();
    }

    // 되돌리기 등으로 리전 설정이 바뀌면 화면을 맞춘다
    void timerCallback() override
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        auto now = session_.playerSettings (*c);
        if (! now || *now == settings_)
            return;
        settings_ = *now;
        styles_.setSelected (settings_.style);
        complexity_.slider.setValue (settings_.complexity, juce::dontSendNotification);
        intensity_.slider.setValue (settings_.intensity, juce::dontSendNotification);
        swing_.slider.setValue (settings_.swing, juce::dontSendNotification);
        fills_.setToggleState (settings_.fills, juce::dontSendNotification);
        halfTime_.setToggleState (settings_.halfTime, juce::dontSendNotification);
        simpleKit_.setToggleState (settings_.simpleKit, juce::dontSendNotification);
        octave_.setSelected (settings_.octave + 1);
        repaint();
    }

    static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    Session& session_;
    te::EditItemID clipId_;
    Session::PlayerKind kind_;
    Session::PlayerSettings settings_;
    ui::Segmented styles_;
    Row complexity_, intensity_, swing_;
    ui::Toggle fills_, halfTime_, simpleKit_;
    ui::Segmented octave_ { juce::StringArray { juce::String::fromUTF8 ("낮게"), juce::String::fromUTF8 ("보통"), juce::String::fromUTF8 ("높게") } };
    juce::TextButton again_ { juce::String::fromUTF8 ("다르게 연주") }, refit_ { juce::String::fromUTF8 ("코드에 맞춰 다시 연주") };
    juce::Rectangle<int> preview_, fillsLabel_, halfTimeLabel_, simpleKitLabel_, octaveLabel_;
};

} // namespace pd
