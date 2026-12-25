#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** 코드 고르기 (코드 트랙): 근음 · 종류 · 베이스 음.
    누를 때마다 바로 코드 트랙에 적고 고른 트랙의 소리로 들려준다. 한 번 연 동안 바꾼 것은 되돌리기 한 번으로 돌아간다. */
class ChordPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    ChordPage (Session& s, double beat, int index, std::function<void()> close)
        : session_ (s), beat_ (beat), close_ (std::move (close))
    {
        const auto events = session_.chordEvents();
        existing_ = juce::isPositiveAndBelow (index, (int) events.size());
        if (existing_)
            chord_ = events[(size_t) index].chord;
        else if (const auto sounding = session_.chordIndexAt (beat); sounding >= 0)
            chord_ = events[(size_t) sounding].chord; // 그 자리에 울리던 코드에서 시작
        else
            chord_ = { session_.keyRoot(), session_.keyIsMinor() ? chords::Quality::minor : chords::Quality::major, -1 };

        const auto flats = session_.chordsUseFlats();
        for (int pc = 0; pc < 12; ++pc)
        {
            auto* root = roots_.add (new juce::TextButton (chords::noteName (pc, flats)));
            root->onClick = [this, pc]
            {
                chord_.root = pc;
                if (chord_.bass == pc)
                    chord_.bass = -1;
                apply();
            };
            addAndMakeVisible (root);

            auto* bass = basses_.add (new juce::TextButton ("/" + chords::noteName (pc, flats)));
            bass->onClick = [this, pc]
            {
                chord_.bass = pc == chord_.root ? -1 : pc;
                apply();
            };
            addAndMakeVisible (bass);
        }
        for (const auto& q : chords::qualities())
        {
            auto* b = kinds_.add (new juce::TextButton (juce::String (q.suffix).isEmpty() ? juce::String ("maj") : juce::String (q.suffix)));
            b->onClick = [this, quality = q.quality]
            {
                chord_.quality = quality;
                apply();
            };
            addAndMakeVisible (b);
        }
        rootBass_.setButtonText (ui::u8 ("근음"));
        rootBass_.onClick = [this] { chord_.bass = -1; apply(); };
        addAndMakeVisible (rootBass_);

        ui::style (listen_, ui::Variant::secondary);
        listen_.onClick = [this] { preview(); };
        addAndMakeVisible (listen_);
        ui::style (remove_, ui::Variant::destructive);
        remove_.onClick = [this]
        {
            const auto events = session_.chordEvents();
            for (int i = 0; i < (int) events.size(); ++i)
                if (std::abs (events[(size_t) i].beat - beat_) < 1.0e-6)
                    session_.removeChord (i);
            if (close_)
                close_();
        };
        addChildComponent (remove_);
        remove_.setVisible (existing_);
        ui::style (done_, ui::Variant::primary);
        done_.onClick = [this]
        {
            if (! applied_ && ! existing_)
                apply (false); // 아무것도 안 누르고 완료 = 보이는 코드를 넣는다
            if (close_)
                close_();
        };
        addAndMakeVisible (done_);
        refresh();
    }

    ~ChordPage() override
    {
        stopTimer();
        notesOff();
    }

    int preferredHeight (int width) override
    {
        const auto l = layoutFor (width);
        return l.total;
    }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void resized() override
    {
        const auto l = layoutFor (getWidth());
        const auto place = [] (juce::OwnedArray<juce::TextButton>& buttons, juce::Component* first, juce::Rectangle<int> area, int perRow, int rowH)
        {
            std::vector<juce::Component*> all;
            if (first != nullptr)
                all.push_back (first);
            for (auto* b : buttons)
                all.push_back (b);
            const auto gap = 6;
            const auto w = (area.getWidth() - gap * (perRow - 1)) / perRow;
            for (size_t i = 0; i < all.size(); ++i)
            {
                const auto row = (int) i / perRow, col = (int) i % perRow;
                all[i]->setBounds (area.getX() + col * (w + gap), area.getY() + row * (rowH + gap), w, rowH);
            }
        };
        place (roots_, nullptr, l.roots, l.rootsPerRow, l.rowH);
        place (kinds_, nullptr, l.kinds, l.kindsPerRow, l.rowH);
        place (basses_, &rootBass_, l.basses, l.bassPerRow, l.rowH);
        auto bottom = l.bottom;
        done_.setBounds (bottom.removeFromRight (juce::jmin (160, bottom.getWidth() / 3)));
        bottom.removeFromRight (8);
        listen_.setBounds (bottom.removeFromRight (juce::jmin (140, bottom.getWidth() / 2)));
        if (existing_)
            remove_.setBounds (bottom.removeFromLeft (juce::jmin (120, bottom.getWidth())));
    }

    void paint (juce::Graphics& g) override
    {
        const auto l = layoutFor (getWidth());
        g.setColour (theme::text);
        g.setFont (theme::font (30.0f, true));
        g.drawText (session_.chordName (chord_), l.name.withTrimmedRight (l.name.getWidth() / 2), juce::Justification::centredLeft, true);
        g.setColour (theme::textDim);
        g.setFont (theme::small (13.0f));
        g.drawText (ui::u8 ("마디 ") + session_.positionText (beat_).upToLastOccurrenceOf (".", false, false), l.name, juce::Justification::centredRight, true);
        g.setFont (theme::small (12.0f, true));
        g.drawText (ui::u8 ("근음"), l.rootsLabel, juce::Justification::bottomLeft, false);
        g.drawText (ui::u8 ("종류"), l.kindsLabel, juce::Justification::bottomLeft, false);
        g.drawText (ui::u8 ("베이스 (슬래시 코드)"), l.bassLabel, juce::Justification::bottomLeft, false);
    }

    // 시험용
    juce::TextButton& rootButton (int pc) { return *roots_[pc]; }
    juce::TextButton& kindButton (chords::Quality q)
    {
        const auto& all = chords::qualities();
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].quality == q)
                return *kinds_[(int) i];
        return *kinds_[0];
    }
    juce::TextButton& bassButton (int pc) { return *basses_[pc]; }
    juce::TextButton& rootBassButton() { return rootBass_; }
    juce::TextButton& doneButton() { return done_; }
    juce::TextButton& removeButton() { return remove_; }
    const chords::Chord& chord() const { return chord_; }
    int soundingNotesForTest() const { return (int) held_.size(); }

private:
    struct Layout
    {
        juce::Rectangle<int> name, rootsLabel, roots, kindsLabel, kinds, bassLabel, basses, bottom;
        int rootsPerRow = 12, kindsPerRow = 7, bassPerRow = 13, rowH = 44, total = 0;
    };

    static int rowsFor (int count, int perRow) { return (count + perRow - 1) / perRow; }

    Layout layoutFor (int width) const
    {
        Layout l;
        const auto pad = 16, gap = 6, labelH = 26;
        const auto w = juce::jmax (200, width - pad * 2);
        l.rowH = theme::density::pick (46, 40);
        l.rootsPerRow = w / 12 >= 50 ? 12 : 6;
        l.kindsPerRow = juce::jlimit (4, 10, w / 84);
        l.bassPerRow = w / 13 >= 50 ? 13 : 7;
        const auto block = [&] (int count, int perRow) { return rowsFor (count, perRow) * (l.rowH + gap) - gap; };
        auto y = 8;
        l.name = { pad, y, w, 48 };
        y += 48;
        l.rootsLabel = { pad, y, w, labelH };
        y += labelH + 4;
        l.roots = { pad, y, w, block (12, l.rootsPerRow) };
        y += l.roots.getHeight();
        l.kindsLabel = { pad, y, w, labelH };
        y += labelH + 4;
        l.kinds = { pad, y, w, block ((int) chords::qualities().size(), l.kindsPerRow) };
        y += l.kinds.getHeight();
        l.bassLabel = { pad, y, w, labelH };
        y += labelH + 4;
        l.basses = { pad, y, w, block (13, l.bassPerRow) };
        y += l.basses.getHeight() + 18;
        l.bottom = { pad, y, w, 48 };
        l.total = y + 48 + 14;
        return l;
    }

    void apply (bool sound = true)
    {
        if (! applied_)
        {
            session_.setChord (beat_, chord_); // 첫 번째: 새 되돌리기 단계
            applied_ = true;
        }
        else
        {
            Session::ScopedSameTransaction same (session_); // 그다음부터는 같은 단계에 합친다
            session_.setChord (beat_, chord_);
        }
        haptics::tick();
        refresh();
        if (sound)
            preview();
    }

    void refresh()
    {
        const auto mark = [] (juce::TextButton& b, bool on)
        {
            // 고른 것은 채운 칩, 나머지는 옅은 칩 (M3 필터 칩처럼)
            b.setColour (juce::TextButton::buttonColourId, on ? theme::primary : theme::surfaceHighest);
            b.setColour (juce::TextButton::buttonOnColourId, on ? theme::primary : theme::surfaceHighest);
            b.setColour (juce::TextButton::textColourOffId, on ? theme::onPrimary : theme::text);
            b.setColour (juce::TextButton::textColourOnId, on ? theme::onPrimary : theme::text);
            b.setToggleState (on, juce::dontSendNotification);
            b.setWantsKeyboardFocus (false);
        };
        for (int pc = 0; pc < 12; ++pc)
        {
            mark (*roots_[pc], chord_.root == pc);
            mark (*basses_[pc], chord_.bass == pc);
        }
        mark (rootBass_, chord_.bass < 0);
        const auto& all = chords::qualities();
        for (size_t i = 0; i < all.size(); ++i)
            mark (*kinds_[(int) i], all[i].quality == chord_.quality);
        repaint();
    }

    void preview()
    {
        notesOff();
        auto notes = chords::voicing (chord_, 60);
        notes.insert (notes.begin(), chords::bassNote (chord_, 36));
        for (auto n : notes)
        {
            session_.previewNoteOn (n, 92);
            held_.push_back (n);
        }
        startTimer (900);
    }

    void notesOff()
    {
        for (auto n : held_)
            session_.previewNoteOff (n);
        held_.clear();
    }

    void timerCallback() override
    {
        stopTimer();
        notesOff();
    }

    Session& session_;
    const double beat_;
    std::function<void()> close_;
    chords::Chord chord_;
    bool existing_ = false, applied_ = false;
    juce::OwnedArray<juce::TextButton> roots_, kinds_, basses_;
    juce::TextButton rootBass_, listen_ { ui::u8 ("들어보기") }, remove_ { ui::u8 ("지우기") }, done_ { ui::u8 ("완료") };
    std::vector<int> held_;
};

} // namespace pd
