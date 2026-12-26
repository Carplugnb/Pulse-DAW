#pragma once

#include "PluginControls.h"
#include "SoundPreview.h"

namespace pd
{

/** 순정 소리(Pulse Sounds)의 '간단히' 화면.
    위: 갈래 칩 (피아노 · 베이스 …). 왼쪽: 그 갈래의 소리 (톡 = 바꾸고 짧게 듣기). 오른쪽: 이름 · 주법 · 이 소리에 있는 손잡이만.
    아래: 건반 (잘 어울리는 음역이 밝다). 좁은 화면에서는 목록이 손잡이 위로 온다.
    자리가 모자라면 덜 필요한 것부터 뺀다: 건반(건반 화면이 따로 있다) → 이름(목록에 있다). 손잡이는 줄이지 않고 넘겨 본다.
    눕힌 폰의 낮은 칸에서는 갈래 칩 대신 모든 소리를 갈래 제목과 함께 한 목록에 둔다. */
class SoundsView : public juce::Component,
                   private juce::ListBoxModel,
                   private juce::MidiKeyboardState::Listener,
                   private juce::ChangeListener,
                   private juce::Timer
{
public:
    SoundsView (Session& s, te::Plugin& p) : session_ (s), plugin_ (&p), sound_ (soundsOf (&p)), preview_ (s)
    {
        setOpaque (true);
        for (const auto& c : sounds::PatchBank::get().categories())
        {
            auto* chip = chips_.add (new ui::Chip (c.name));
            chip->setClickingTogglesState (false);
            chip->onClick = [this, id = c.id] { haptics::tick(); showCategory (id); };
            chipsContent_.addAndMakeVisible (chip);
        }
        chipsView_.setViewedComponent (&chipsContent_, false);
        chipsView_.setScrollBarsShown (false, false, false, true);
        chipsView_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        addAndMakeVisible (chipsView_);

        list_.setModel (this);
        list_.setRowHeight (theme::density::pick (52, 46));
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);
        addAndMakeVisible (list_);

        keyboard_.setOctaveForMiddleC (3);
        keyboard_.setAvailableRange (21, 108);
        keyboard_.setScrollButtonsVisible (true);
        keyboard_.setScrollButtonWidth (28); // 손가락으로 (처음 값은 12)
        keyboard_.setWantsKeyboardFocus (false);
        addAndMakeVisible (keyboard_);
        state_.addListener (this);

        more_.onClick = [this]
        {
            ++page_;
            haptics::tick();
            resized();
        };
        addChildComponent (more_);

        if (sound_ != nullptr)
            sound_->addChangeListener (this);
        showPatch();
        startTimerHz (15);
    }

    ~SoundsView() override
    {
        // 플러그인이 먼저 사라졌을 수 있다 (트랙 삭제 · 되돌리기)
        if (sound_ != nullptr && soundsOf (plugin_.get()) == sound_)
            sound_->removeChangeListener (this);
        state_.removeListener (this);
        session_.allPreviewNotesOff();
    }

    /** 갈래 하나를 펼친다 (소리는 그대로) */
    void showCategory (const juce::String& id)
    {
        category_ = id;
        rows_.clear();
        const auto& all = sounds::PatchBank::get().patches();
        const auto& cats = sounds::PatchBank::get().categories();
        for (int c = 0; c < (int) cats.size(); ++c)
        {
            if (! oneList_ && cats[(size_t) c].id != id)
                continue;
            if (oneList_)
                rows_.push_back (-1 - c); // 갈래 제목
            for (int i = 0; i < (int) all.size(); ++i)
                if (all[(size_t) i].category == cats[(size_t) c].id)
                    rows_.push_back (i);
        }
        for (int i = 0; i < chips_.size(); ++i)
        {
            const auto on = cats[(size_t) i].id == id;
            chips_[i]->setToggleState (on, juce::dontSendNotification);
            if (on)
                revealChip (i);
        }
        layoutChips();
        list_.updateContent();
        selectCurrentRow();
        list_.repaint();
    }

    /** 목록의 줄을 누른 것과 같다 */
    void chooseRow (int row)
    {
        if (! juce::isPositiveAndBelow (row, (int) rows_.size()) || rows_[(size_t) row] < 0)
            return;
        session_.setProgram (*plugin_, rows_[(size_t) row]);
        showPatch();
        preview_.play();
    }

    // 시험용
    int numChips() const { return chips_.size(); }
    int numSoundsShown() const { return (int) std::count_if (rows_.begin(), rows_.end(), [] (int r) { return r >= 0; }); }
    int numKnobs() const { return knobs_.size(); }
    QuickKnob* knob (int i) const { return knobs_[i]; }
    int numSwitches() const { return switches_.size(); }
    juce::Component* articulations() const { return arts_.get(); }
    juce::Button& moreKnobs() { return more_; }
    juce::ListBox& soundList() { return list_; }
    const juce::String& category() const { return category_; }
    SoundPreview& preview() { return preview_; }
    juce::MidiKeyboardComponent& keyboard() { return keyboard_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        g.setColour (theme::separator);
        if (! chipsArea_.isEmpty())
            g.fillRect (chipsArea_.withTop (chipsArea_.getBottom() - 1));
        if (! stacked_)
            g.fillRect (listArea_.withLeft (listArea_.getRight() - 1));
        else
            g.fillRect (listArea_.withTop (listArea_.getBottom() - 1));

        const auto* p = sound_ != nullptr ? sound_->patch() : nullptr;
        if (p == nullptr)
            return;
        const auto error = sound_->lastError();
        if (! titleArea_.isEmpty())
        {
            auto r = titleArea_;
            g.setColour (theme::text);
            g.setFont (theme::font (stacked_ ? theme::type::body : theme::type::title, true));
            const auto nameWidth = juce::jmin (r.getWidth(), (int) std::ceil (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), p->name)) + 12);
            g.drawText (p->name, r.removeFromLeft (nameWidth), juce::Justification::centredLeft, true);
            g.setColour (error.isNotEmpty() ? theme::red : theme::textDim);
            g.setFont (theme::small (theme::type::caption));
            g.drawText (error.isNotEmpty() ? error : p->about, r, juce::Justification::centredLeft, true);
        }
        if (shownProgress_ < 1.0f && error.isEmpty() && ! progressArea_.isEmpty())
        {
            // 소리를 여는 동안: 이름 아래(이름이 없으면 손잡이 칸 맨 위)에 가는 막대
            const auto bar = progressArea_.toFloat();
            g.setColour (theme::raised);
            g.fillRoundedRectangle (bar, 1.5f);
            g.setColour (theme::primary);
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * shownProgress_)), 1.5f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        constexpr auto gap = theme::space::xs;
        const auto low = r.getHeight() < 200; // 눕힌 폰의 아래 칸
        const auto tight = r.getHeight() < 330;
        stacked_ = ! low && r.getWidth() < 560 && (r.getWidth() < 420 || r.getHeight() >= 300); // 눕힌 작은 폰을 다 쓸 때는 쌓을 높이가 없다
        if (oneList_ != low)
        {
            oneList_ = low;
            showCategory (category_);
        }
        list_.setRowHeight (tight ? 44 : theme::density::pick (52, 46));

        chipsArea_ = r.removeFromTop (low ? 0 : tight ? 40 : 48);
        chipsView_.setVisible (! low);
        chipsView_.setBounds (chipsArea_.reduced (theme::space::m, 0));
        layoutChips();

        // 꼭 있어야 하는 것(목록 · 주법 · 손잡이 한 줄)부터 자리를 주고, 남으면 건반, 그다음 이름
        const auto artsH = arts_ != nullptr ? (tight ? 34 : 40) + gap : 0;
        const auto listH = stacked_ ? list_.getRowHeight() * 2 : 0;
        auto spare = r.getHeight() - listH - artsH - knobMinH - gap * (low ? 1 : 2);
        const auto titleWanted = tight ? 24 : 34;
        auto keysH = spare >= 56 ? juce::jmin (juce::jlimit (56, 120, getHeight() / (stacked_ ? 5 : 4)), spare) : 0;
        if (keysH > 56 && spare - keysH < titleWanted)
            keysH = juce::jmax (56, spare - titleWanted);
        spare -= keysH;
        const auto titleH = spare >= 24 ? juce::jmin (titleWanted, spare) : 0;
        spare -= titleH;

        keyboard_.setVisible (keysH > 0);
        keyboard_.setBounds (r.removeFromBottom (keysH));
        keyboard_.setKeyWidth (juce::jlimit (26.0f, 44.0f, (float) getWidth() / 22.0f));

        // 세로로 쌓을 때 더 남으면 손잡이 두 줄까지, 그다음은 목록
        const auto knobsExtra = stacked_ ? juce::jmin (spare, 2 * 112 - knobMinH) : spare;
        listArea_ = stacked_ ? r.removeFromTop (listH + spare - knobsExtra)
                             : r.removeFromLeft (juce::jlimit (low ? 150 : 190, 340, getWidth() * 3 / 10));
        list_.setBounds (listArea_.withTrimmedRight (stacked_ ? 0 : 1).withTrimmedBottom (stacked_ ? 1 : 0));

        auto right = r.reduced (tight ? theme::space::m : theme::space::l, 0).withTrimmedTop (gap).withTrimmedBottom (low ? 0 : gap);
        titleArea_ = right.removeFromTop (titleH);
        progressArea_ = titleH > 0 ? titleArea_.withTop (titleArea_.getBottom() - 3) : right.withY (r.getY()).withHeight (3);
        if (arts_ != nullptr)
        {
            const auto w = juce::jmin (right.getWidth(), 120 * arts_->numOptions());
            arts_->setBounds (right.removeFromTop (artsH - gap).withWidth (w).reduced (0, tight ? 0 : 2));
            right.removeFromTop (gap);
        }
        layoutKnobs (right);
    }

private:
    /** 켜고 끄는 손잡이 (오르간의 '스피커 빠르게' 같은) */
    struct Switch : public juce::Component
    {
        Switch (te::AutomatableParameter& p, const juce::String& l) : param (&p), label (l)
        {
            addAndMakeVisible (toggle);
            toggle.setTitle (l);
            refresh();
            toggle.onClick = [this]
            {
                if (paramGestureHook()) paramGestureHook() (*param, true);
                param->setNormalisedParameter (toggle.getToggleState() ? 1.0f : 0.0f, juce::sendNotificationSync);
                if (paramGestureHook()) paramGestureHook() (*param, false);
            };
        }
        void refresh() { toggle.setToggleState (param->getCurrentNormalisedValue() >= 0.5f, juce::dontSendNotification); }
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::text);
            g.setFont (theme::font (theme::type::label, true));
            g.drawFittedText (label, getLocalBounds().removeFromBottom (36).removeFromTop (18), juce::Justification::centred, 1, 0.7f);
        }
        void resized() override { toggle.setBounds (getLocalBounds().withTrimmedBottom (36).withSizeKeepingCentre (60, 44)); }

        ParamRef param;
        juce::String label;
        ui::Toggle toggle;
    };

    /** 이 소리에 어울리는 음역만 밝은 건반 */
    struct RangeKeyboard : public juce::MidiKeyboardComponent
    {
        using juce::MidiKeyboardComponent::MidiKeyboardComponent;
        int lo = 0, hi = 127;
        void drawWhiteNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over, juce::Colour line, juce::Colour text) override
        {
            juce::MidiKeyboardComponent::drawWhiteNote (note, g, area, down, over, line, text);
            shade (note, g, area);
        }
        void drawBlackNote (int note, juce::Graphics& g, juce::Rectangle<float> area, bool down, bool over, juce::Colour fill) override
        {
            juce::MidiKeyboardComponent::drawBlackNote (note, g, area, down, over, fill);
            shade (note, g, area);
        }
        void shade (int note, juce::Graphics& g, juce::Rectangle<float> area) const
        {
            if (note < lo || note > hi)
            {
                g.setColour (theme::background.withAlpha (0.5f));
                g.fillRect (area);
            }
        }
    };

    //==============================================================================
    /** 지금 소리를 화면에: 갈래 · 줄 · 주법 · 손잡이 · 음역 */
    void showPatch()
    {
        const auto* p = sound_ != nullptr ? sound_->patch() : nullptr;
        if (p == nullptr)
            return;
        if (p == shown_)
        {
            selectCurrentRow();
            repaint (titleArea_);
            return;
        }
        shown_ = p;
        page_ = 0;

        knobs_.clear();
        switches_.clear();
        order_.clear();
        int macro = 0;
        for (auto* param : plugin_->getAutomatableParameters())
        {
            if (! param->paramID.containsOnly ("0123456789") || macro >= (int) p->macros.size())
                continue;
            const auto& m = p->macros[(size_t) macro++];
            if (m.unit == "onoff")
            {
                auto* s = switches_.add (new Switch (*param, m.name));
                addAndMakeVisible (s);
                order_.add (s);
            }
            else
            {
                auto* k = knobs_.add (new QuickKnob (*param, m.name));
                k->slider().setDoubleClickReturnValue (true, m.start); // 두 번 톡 = 이 소리의 처음 자리
                addAndMakeVisible (k);
                order_.add (k);
            }
        }

        arts_.reset();
        if (const auto names = sound_->articulationNames(); names.size() > 1)
        {
            arts_ = std::make_unique<ui::Segmented> (names);
            arts_->setSelected (sound_->currentArticulation());
            arts_->onChange = [this] (int i) { if (sound_ != nullptr) sound_->setCurrentArticulation (i); };
            addAndMakeVisible (*arts_);
        }

        keyboard_.lo = p->lowest;
        keyboard_.hi = p->highest;
        // 소리 한가운데가 보이게
        keyboard_.setLowestVisibleKey (juce::jlimit (21, 84, (juce::jlimit (36, 84, (p->lowest + p->highest) / 2) - 12) / 12 * 12));
        keyboard_.repaint();

        if (category_ != p->category)
            showCategory (p->category);
        else
            selectCurrentRow();
        resized();
        repaint();
    }

    void selectCurrentRow()
    {
        const auto now = session_.currentProgram (*plugin_);
        for (int i = 0; i < (int) rows_.size(); ++i)
            if (rows_[(size_t) i] == now)
            {
                list_.selectRow (i, false, true);
                return;
            }
        list_.deselectAllRows();
    }

    void layoutChips()
    {
        int x = 0;
        const auto h = chipsView_.getHeight();
        for (auto* c : chips_)
        {
            const auto w = (int) std::ceil (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), c->getButtonText()))
                           + (c->getToggleState() ? 48 : 28);
            c->setBounds (x, 0, w, h);
            x += w + 8;
        }
        chipsContent_.setSize (juce::jmax (x - 8, 0), h);
    }

    void revealChip (int i)
    {
        layoutChips();
        const auto b = chips_[i]->getBounds();
        if (b.getX() < chipsView_.getViewPositionX() || b.getRight() > chipsView_.getViewPositionX() + chipsView_.getWidth())
            chipsView_.setViewPosition (juce::jmax (0, b.getCentreX() - chipsView_.getWidth() / 2), 0);
    }

    /** 손잡이 여덟 개까지: 들어가면 다 (넓으면 네 개씩 두 줄, 낮고 넓으면 한 줄), 아니면 한 줄에 놓고 ▸ 로 넘긴다.
        손가락에 잡히는 크기보다 작아지지 않게 한다. */
    void layoutKnobs (juce::Rectangle<int> r)
    {
        const auto n = order_.size();
        auto cols = r.getWidth() >= 4 * knobMinW ? 4 : juce::jmax (1, r.getWidth() / knobMinW);
        if (r.getHeight() < 2 * knobMinH && r.getWidth() >= n * knobMinW)
            cols = n;
        cols = juce::jmax (1, juce::jmin (cols, n));
        auto rows = (n + cols - 1) / cols;
        const auto paged = n > 0 && rows > 1 && r.getHeight() < rows * knobMinH;
        auto first = 0, shown = n;
        more_.setVisible (paged);
        if (paged)
        {
            more_.setBounds (r.removeFromRight (44).withSizeKeepingCentre (44, juce::jmin (44, r.getHeight())));
            cols = juce::jlimit (1, n, r.getWidth() / knobMinW);
            rows = 1;
            page_ %= (n + cols - 1) / cols;
            first = juce::jmin (page_ * cols, n - cols); // 마지막 쪽도 꽉 채운다
            shown = cols;
        }
        else
            page_ = 0;
        const auto cw = juce::jmin (r.getWidth() / cols, 190), ch = juce::jmin (r.getHeight() / juce::jmax (1, rows), cw + 36);
        for (int i = 0; i < n; ++i)
        {
            const auto k = i - first;
            order_[i]->setVisible (k >= 0 && k < shown);
            if (k >= 0 && k < shown)
                order_[i]->setBounds (r.getX() + (k % cols) * cw, r.getY() + (k / cols) * ch, cw, ch);
        }
    }

    //==============================================================================
    int getNumRows() override { return (int) rows_.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) rows_.size()))
            return;
        if (rows_[(size_t) row] < 0)
        {
            g.setColour (theme::primary);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (sounds::PatchBank::get().categories()[(size_t) (-1 - rows_[(size_t) row])].name,
                        juce::Rectangle<int> (width, height).reduced (theme::space::l, theme::space::s), juce::Justification::bottomLeft, true);
            return;
        }
        const auto& p = sounds::PatchBank::get().patches()[(size_t) rows_[(size_t) row]];
        auto r = juce::Rectangle<int> (width, height).reduced (theme::space::xs, theme::space::xxs);
        if (selected)
        {
            g.setColour (theme::secondaryContainer);
            g.fillRoundedRectangle (r.toFloat(), 12.0f);
        }
        r = r.reduced (theme::space::m, theme::space::xxs);
        g.setColour (selected ? theme::onSecondaryContainer : theme::text);
        g.setFont (theme::font (theme::type::label, true));
        g.drawText (p.name, r.removeFromTop (r.getHeight() / 2 + 1), juce::Justification::bottomLeft, true);
        g.setColour (selected ? theme::onSecondaryContainer.withAlpha (0.8f) : theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        g.drawText (p.about, r, juce::Justification::topLeft, true);
    }

    juce::String getNameForRow (int row) override
    {
        if (! juce::isPositiveAndBelow (row, (int) rows_.size()))
            return {};
        const auto r = rows_[(size_t) row];
        return r >= 0 ? sounds::PatchBank::get().patches()[(size_t) r].name : sounds::PatchBank::get().categories()[(size_t) (-1 - r)].name;
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        haptics::tick();
        chooseRow (row);
    }

    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity) override
    {
        preview_.stop();
        session_.previewNoteOn (note, juce::jlimit (1, 127, (int) (velocity * 127.0f)));
    }
    void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override { session_.previewNoteOff (note); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        showPatch();
        if (arts_ != nullptr && sound_ != nullptr)
            arts_->setSelected (sound_->currentArticulation());
    }

    void timerCallback() override
    {
        if (soundsOf (plugin_.get()) != sound_)
        {
            sound_ = nullptr; // 악기가 지워졌다: 이 화면도 곧 닫힌다
            stopTimer();
            return;
        }
        const auto now = sound_->isLoading() ? 0.0f : sound_->progress();
        if (now != shownProgress_)
        {
            shownProgress_ = now;
            repaint (titleArea_.getUnion (progressArea_));
        }
        for (auto* s : switches_)
            s->refresh();
        if (arts_ != nullptr)
            arts_->setSelected (sound_->currentArticulation());
    }

    Session& session_;
    te::Plugin::Ptr plugin_;
    sounds::PulseSoundsProcessor* sound_;
    SoundPreview preview_;
    const sounds::Patch* shown_ = nullptr;
    juce::String category_;
    std::vector<int> rows_; // 이 갈래의 소리 (목록 전체에서의 번호). 음수는 갈래 제목

    juce::Viewport chipsView_;
    juce::Component chipsContent_;
    juce::OwnedArray<ui::Chip> chips_;
    juce::ListBox list_;
    std::unique_ptr<ui::Segmented> arts_;
    juce::OwnedArray<QuickKnob> knobs_;
    juce::OwnedArray<Switch> switches_;
    juce::Array<juce::Component*> order_;
    juce::MidiKeyboardState state_;
    RangeKeyboard keyboard_ { state_, juce::MidiKeyboardComponent::horizontalKeyboard };
    IconButton more_ { "More knobs", icons::Kind::chevronRight };
    int page_ = 0; // 손잡이를 넘겨 볼 때
    static constexpr int knobMinW = 72, knobMinH = 88;
    juce::Rectangle<int> chipsArea_, listArea_, titleArea_, progressArea_;
    bool stacked_ = false, oneList_ = false;
    float shownProgress_ = -1.0f;
};

} // namespace pd
