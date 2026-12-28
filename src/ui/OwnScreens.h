#pragma once

#include "SynthParts.h"
#include "../plugins/OwnProcessor.h"
#include "../plugins/reverb/PulseReverb.h"
#include "../plugins/tune/PulseTune.h"

namespace pd
{

/** 우리가 만든 악기 · 이펙트의 손잡이 표(own::Knob)로 화면 조각을 만든다. */
class OwnControls
{
public:
    OwnControls (te::Plugin& plugin, own::Processor& processor) : plugin_ (plugin), processor_ (processor)
    {
        for (auto* p : plugin.getAutomatableParameters())
            byName_[p->getParameterName()] = p;
    }
    te::AutomatableParameter* parameter (int index) const
    {
        const auto it = byName_.find (juce::String::fromUTF8 (processor_.knobs()[(size_t) index].name));
        return it != byName_.end() ? it->second : nullptr;
    }
    /** 정규화한 값(0~1) → 화면에 보일 글자 */
    parts::Format format (int index) const
    {
        auto* inner = processor_.parameter (index);
        return [inner] (float v) { return inner->getText (v, 32); };
    }
    bool isBipolar (int index) const { return processor_.knobs()[(size_t) index].low < 0.0f; }

    std::unique_ptr<parts::Knob> knob (int index, const char* label = nullptr) const
    {
        return std::make_unique<parts::Knob> (parameter (index), juce::String::fromUTF8 (label != nullptr ? label : processor_.knobs()[(size_t) index].name), format (index), isBipolar (index));
    }
    /** 몇 개 중 하나 · 켜고 끄기: 톡 → 목록 */
    std::unique_ptr<parts::ChoiceCell> choice (int index, const char* label = nullptr) const
    {
        const auto& k = processor_.knobs()[(size_t) index];
        std::vector<std::pair<float, juce::String>> options;
        if (k.onOff)
            options = { { 0.0f, ui::u8 ("꺼짐") }, { 1.0f, ui::u8 ("켜짐") } };
        else
            for (size_t i = 0; i < k.choices.size(); ++i)
                options.push_back ({ (float) i, juce::String::fromUTF8 (k.choices[i]) });
        auto cell = std::make_unique<parts::ChoiceCell> (juce::String::fromUTF8 (label != nullptr ? label : k.name), options);
        cell->setValue (std::round (processor_.get (index)));
        cell->onChange = [this, index] (float v) { set (index, v); };
        return cell;
    }
    void set (int index, float value) const
    {
        if (auto* p = parameter (index))
        {
            const auto before = p->getCurrentNormalisedValue();
            p->setNormalisedParameter (processor_.parameter (index)->convertTo0to1 (value), juce::sendNotificationSync);
            if (knobTurnedHook())
                knobTurnedHook() (*p, before);
        }
    }
    own::Processor& processor() const { return processor_; }
    te::Plugin& plugin() const { return plugin_; }

private:
    te::Plugin& plugin_;
    own::Processor& processor_;
    std::map<juce::String, te::AutomatableParameter*> byName_;
};

/** 손가락으로 만지는 그림 칸 */
class TouchGraph : public parts::Graph
{
public:
    explicit TouchGraph (std::function<void (juce::Graphics&, juce::Rectangle<float>)> draw) : parts::Graph (std::move (draw))
    {
        setInterceptsMouseClicks (true, false);
        setViewportIgnoreDragFlag (true); // 그림을 끌 때 칸 줄이 같이 밀리지 않게
    }
    /** 그림 안의 자리 (0~1, 0~1: 왼쪽 위가 0,0). 끝나면 onUp */
    std::function<void (juce::Point<float>)> onDown, onDrag;
    std::function<void()> onUp, onDoubleTap;

    juce::Rectangle<float> inner() const { return getLocalBounds().toFloat().reduced (8.0f, 6.0f); }
    void mouseDown (const juce::MouseEvent& e) override { if (onDown) onDown (place (e)); }
    void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (place (e)); }
    void mouseUp (const juce::MouseEvent&) override { if (onUp) onUp(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onDoubleTap) onDoubleTap(); }

private:
    juce::Point<float> place (const juce::MouseEvent& e) const
    {
        const auto r = inner();
        return { juce::jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / juce::jmax (1.0f, r.getWidth())),
                 juce::jlimit (0.0f, 1.0f, (e.position.y - r.getY()) / juce::jmax (1.0f, r.getHeight())) };
    }
};

//==============================================================================
/** Pulse Reverb 의 화면: 소리가 사라지는 모양을 그리고, 그 그림을 끌어 길이와 크기를 바꾼다. */
class ReverbScreen : public SectionScreen, private juce::Timer
{
public:
    ReverbScreen (te::Plugin& plugin, reverb::PulseReverbProcessor& p)
        : SectionScreen ({ ui::u8 ("공간"), ui::u8 ("소리 · 움직임") }, page()), controls_ (plugin, p), reverb_ (p)
    {
        using P = reverb::PulseReverbProcessor;
        using ui::u8;
        {
            auto s = std::make_unique<parts::Section> (u8 ("공간"), 3);
            s->setMinWidth (300);
            choices_.push_back ({ P::kind, &s->add (controls_.choice (P::kind)) });
            s->add (controls_.knob (P::size));
            s->add (controls_.knob (P::decay));
            s->add (controls_.knob (P::preDelay));
            choices_.push_back ({ P::preSync, &s->add (controls_.choice (P::preSync)) });
            s->add (controls_.knob (P::early));
            s->add (controls_.knob (P::mix));
            auto g = std::make_unique<TouchGraph> ([this] (juce::Graphics& gr, juce::Rectangle<float> r) { drawTail (gr, r); });
            g->onDown = [this] (juce::Point<float> at) { from_ = at; decay0_ = reverb_.get (P::decay); size0_ = reverb_.get (P::size); grab (true); };
            g->onDrag = [this] (juce::Point<float> at)
            {
                controls_.set (P::decay, juce::jlimit (0.1f, 20.0f, decay0_ * std::exp2 ((at.x - from_.x) * 4.0f)));
                controls_.set (P::size, juce::jlimit (0.0f, 1.0f, size0_ + (from_.y - at.y)));
            };
            g->onUp = [this] { grab (false); };
            s->setGraph (std::move (g));
            add (std::move (s), 0);
        }
        {
            auto s = std::make_unique<parts::Section> (u8 ("소리"), 3);
            s->setMinWidth (260);
            for (auto i : { P::density, P::lowDecay, P::highDecay, P::lowCut, P::highCut, P::width })
                s->add (controls_.knob (i));
            add (std::move (s), 1);
        }
        {
            auto s = std::make_unique<parts::Section> (u8 ("움직임"), 2);
            s->setMinWidth (200);
            for (auto i : { P::motion, P::duck, P::shimmer })
                s->add (controls_.knob (i));
            choices_.push_back ({ P::freeze, &s->add (controls_.choice (P::freeze)) });
            add (std::move (s), 1);
        }
        startTimerHz (20);
    }

private:
    static int& page() { static int p = 0; return p; }
    void grab (bool on)
    {
        if (paramGestureHook())
            for (auto i : { reverb::PulseReverbProcessor::decay, reverb::PulseReverbProcessor::size })
                if (auto* p = controls_.parameter (i))
                    paramGestureHook() (*p, on);
    }

    void drawTail (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto s = reverb_.settings (120.0);
        // 가로는 6초까지 (짧은 울림도 보이게 제곱근 눈금), 세로는 0 … -60 dB
        const auto x = [&r] (float seconds) { return r.getX() + r.getWidth() * std::sqrt (juce::jlimit (0.0f, 1.0f, seconds / 8.0f)); };
        const auto y = [&r] (float db) { return r.getY() + r.getHeight() * juce::jlimit (0.0f, 1.0f, -db / 60.0f); };
        g.setColour (theme::lineStrong);
        g.setFont (theme::small (10.0f));
        for (const auto sec : { 0.1f, 0.5f, 1.0f, 2.0f, 4.0f })
        {
            g.drawVerticalLine ((int) x (sec), r.getY(), r.getBottom());
            g.setColour (theme::textDim);
            g.drawText (juce::String (sec, sec < 1.0f ? 1 : 0) + ui::u8 ("초"), juce::Rectangle<float> (x (sec) + 3.0f, r.getBottom() - 13.0f, 40.0f, 12.0f), juce::Justification::left);
            g.setColour (theme::lineStrong);
        }
        const auto scale = 0.45f * std::pow (3.6f, s.size);
        const auto start = s.preDelay;
        // 대역마다 사라지는 선: 저음 · 가운데 · 고음
        const auto tail = [&] (float seconds, juce::Colour c, bool fill)
        {
            juce::Path p;
            const auto rise = start + 0.05f * scale;
            p.startNewSubPath (x (start), r.getBottom());
            p.lineTo (x (rise), y (-6.0f));
            for (int i = 1; i <= 40; ++i)
            {
                const auto t = rise + (float) i / 40.0f * seconds;
                p.lineTo (x (t), y (-6.0f - 60.0f * (float) i / 40.0f));
            }
            if (fill)
            {
                auto f = p;
                f.lineTo (x (start), r.getBottom());
                f.closeSubPath();
                g.setColour (c.withAlpha (0.18f));
                g.fillPath (f);
            }
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (fill ? 2.0f : 1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        if (s.kind != 5)
        {
            const auto decay = s.freeze ? 40.0f : s.kind == 6 ? juce::jmin (s.decay, 8.0f) * 0.9f : s.decay;
            tail (decay * s.lowDecay, theme::yellow.withAlpha (0.8f), false);
            tail (decay * s.highDecay, theme::green.withAlpha (0.8f), false);
            tail (decay, theme::primary, true);
        }
        // 앞선 반사
        g.setColour (theme::text.withAlpha (0.35f + 0.5f * (1.0f - s.early)));
        for (int i = 0; i < 12; ++i)
        {
            const auto t = start + (0.004f + 0.07f * (float) (i * i) / 121.0f) * scale;
            g.drawVerticalLine ((int) x (t), y (-2.0f - (float) i * 1.6f), r.getBottom());
        }
        // 지금 울리는 크기
        const auto level = juce::Decibels::gainToDecibels (reverb_.level(), -60.0f);
        g.setColour (theme::text.withAlpha (0.85f));
        g.fillRoundedRectangle (juce::Rectangle<float> (r.getRight() - 4.0f, y (level), 4.0f, r.getBottom() - y (level)), 2.0f);
        g.setColour (theme::textDim);
        g.drawText (ui::u8 ("끌어서: 가로 길이 · 세로 크기"), r, juce::Justification::topRight);
    }

    void timerCallback() override
    {
        refreshSections();
        for (auto& [index, cell] : choices_)
            cell->setValue (std::round (reverb_.get (index)));
        if (auto* g = section (0).graph(); g != nullptr && g->isShowing())
            g->repaint();
    }

    OwnControls controls_;
    reverb::PulseReverbProcessor& reverb_;
    std::vector<std::pair<int, parts::ChoiceCell*>> choices_;
    juce::Point<float> from_;
    float decay0_ = 0, size0_ = 0;
};

//==============================================================================
/** Pulse Tune 의 화면: 들은 음과 고친 음이 흘러가는 그림, 쓸 음을 고르는 건반, 손잡이. */
class TuneScreen : public SectionScreen, private juce::Timer
{
public:
    TuneScreen (Session& session, te::Plugin& plugin, tune::PulseTuneProcessor& p)
        : SectionScreen ({ ui::u8 ("음정"), ui::u8 ("목소리") }, page()), session_ (session), controls_ (plugin, p), tune_ (p)
    {
        using P = tune::PulseTuneProcessor;
        using ui::u8;
        {
            auto s = std::make_unique<parts::Section> (u8 ("음정"), 3);
            s->setMinWidth (320);
            choices_.push_back ({ P::root, &s->add (controls_.choice (P::root)) });
            choices_.push_back ({ P::scale, &s->add (controls_.choice (P::scale)) });
            for (auto i : { P::speed, P::amount, P::hold, P::vibrato })
                s->add (controls_.knob (i));
            for (int n = 0; n < 12; ++n)
            {
                auto* key = keys_.add (new NoteKey (n));
                key->onPress = [this, n] { toggleNote (n); };
                keyRow_.addAndMakeVisible (key);
            }
            ui::style (songKey_, ui::Variant::secondary);
            songKey_.setButtonText (u8 ("곡의 조로"));
            songKey_.onClick = [this] { useSongKey(); };
            keyRow_.addAndMakeVisible (songKey_);
            keyRow_.onResize = [this]
            {
                auto r = keyRow_.getLocalBounds();
                songKey_.setBounds (r.removeFromRight (92));
                r.removeFromRight (6);
                for (int n = 0; n < 12; ++n)
                    keys_[n]->setBounds (r.getX() + r.getWidth() * n / 12, r.getY(), r.getWidth() * (n + 1) / 12 - r.getWidth() * n / 12, r.getHeight());
            };
            s->setControls (&keyRow_, 44);
            s->setGraph (std::make_unique<parts::Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r) { drawTrace (g, r); }));
            add (std::move (s), 0);
        }
        {
            auto s = std::make_unique<parts::Section> (u8 ("목소리"), 3);
            s->setMinWidth (260);
            for (auto i : { P::shift, P::formant, P::offset, P::reference, P::mix })
                s->add (controls_.knob (i));
            choices_.push_back ({ P::live, &s->add (controls_.choice (P::live, "연주용")) });
            add (std::move (s), 1);
        }
        startTimerHz (30);
    }

    juce::Button& songKeyButton() { return songKey_; }
    juce::Component& noteKey (int n) { return *keys_[n]; }
    /** 곡의 조 · 장단조에 맞춘다 */
    void useSongKey()
    {
        haptics::tick();
        controls_.set (tune::PulseTuneProcessor::root, (float) session_.keyRoot());
        controls_.set (tune::PulseTuneProcessor::scale, session_.keyIsMinor() ? 2.0f : 1.0f);
    }
    /** 건반을 누르면 '직접 고르기' 가 되고 그 음을 켜고 끈다 */
    void toggleNote (int n)
    {
        haptics::tick();
        const auto mask = tune_.notes() ^ (1 << n);
        session_.changePlugin (controls_.plugin(), "Choose the notes", [&]
        {
            tune_.setOwnMask (mask == 0 ? 1 << n : mask);
            controls_.set (tune::PulseTuneProcessor::scale, (float) tune::PulseTuneProcessor::ownNotes);
        });
        session_.edit().markAsChanged();
    }

private:
    static int& page() { static int p = 0; return p; }

    struct NoteKey : public juce::Component
    {
        explicit NoteKey (int n) : note (n) { setTitle (juce::MidiMessage::getMidiNoteName (60 + n, true, false, 3)); }
        void paint (juce::Graphics& g) override
        {
            const auto black = juce::MidiMessage::isMidiNoteBlack (note);
            auto r = getLocalBounds().toFloat().reduced (1.5f, 4.0f);
            g.setColour (sung ? theme::primary : used ? (black ? theme::secondaryContainer : theme::secondaryContainer.brighter (0.25f)) : black ? theme::surfaceLowest : theme::surfaceHighest);
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (sung ? theme::onPrimary : used ? theme::onSecondaryContainer : theme::textDim);
            g.setFont (theme::font (11.0f, used));
            g.drawFittedText (getTitle(), r.toNearestInt(), juce::Justification::centred, 1, 0.5f);
        }
        void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition()) && ! ui::ScrollGuard::scrolling (e) && onPress) onPress(); }
        std::function<void()> onPress;
        const int note;
        bool used = false, sung = false;
    };

    void drawTrace (juce::Graphics& g, juce::Rectangle<float> r)
    {
        // 최근 음 언저리 다섯 옥타브 중 한 옥타브 반을 보인다
        const auto top = centre_ + 9.0f, bottom = centre_ - 9.0f;
        const auto y = [&] (float note) { return r.getY() + r.getHeight() * (top - note) / (top - bottom); };
        const auto mask = tune_.notes();
        g.setFont (theme::small (10.0f));
        auto named = r.getBottom() + 12.0f; // 마지막으로 이름을 적은 높이 (겹치지 않게)
        for (int n = (int) std::ceil (bottom); n <= (int) top; ++n)
        {
            const auto on = (mask & (1 << (((n % 12) + 12) % 12))) != 0;
            g.setColour (on ? theme::lineStrong : theme::line);
            g.drawHorizontalLine ((int) y ((float) n), r.getX(), r.getRight());
            if (on && named - y ((float) n) >= 12.0f)
            {
                named = y ((float) n);
                g.setColour (theme::textDim);
                g.drawText (juce::MidiMessage::getMidiNoteName (n, true, true, 3), juce::Rectangle<float> (r.getX(), y ((float) n) - 6.0f, 30.0f, 12.0f), juce::Justification::centredLeft);
            }
        }
        const auto line = [&] (bool target, juce::Colour c, float width)
        {
            juce::Path p;
            bool open = false;
            for (int i = 0; i < history; ++i)
            {
                const auto& h = trace_[(size_t) ((at_ + i) % history)];
                const auto v = target ? h.second : h.first;
                if (v <= 0.0f)
                {
                    open = false;
                    continue;
                }
                const juce::Point<float> pt (r.getX() + r.getWidth() * (float) i / (float) (history - 1), y (v));
                if (open) p.lineTo (pt); else p.startNewSubPath (pt);
                open = true;
            }
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        line (false, theme::textDim, 1.6f);
        line (true, theme::primary, 2.4f);
        const auto note = tune_.shown().note.load();
        const auto text = note < 0 ? ui::u8 ("노래를 틀면 음이 그려져요 (가는 선 = 들은 음, 굵은 선 = 고친 음)")
                                   : juce::MidiMessage::getMidiNoteName (note, true, true, 3) + "  " + own::text (own::Knob::Unit::cents, tune_.shown().cents.load());
        // 줄 위에 겹쳐 적히지 않게 바탕을 깔고
        const auto box = r.withLeft (r.getRight() - juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 10.0f)).withHeight (16.0f);
        g.setColour (theme::editorBack);
        g.fillRect (box);
        g.setColour (theme::textDim);
        g.drawFittedText (text, box.toNearestInt(), juce::Justification::centredRight, 1, 0.7f);
    }

    void timerCallback() override
    {
        refreshSections();
        for (auto& [index, cell] : choices_)
            cell->setValue (std::round (tune_.get (index)));
        const auto note = tune_.shown().note.load();
        const auto mask = tune_.notes();
        for (int n = 0; n < 12; ++n)
        {
            const auto used = (mask & (1 << n)) != 0, sung = note >= 0 && note % 12 == n;
            if (keys_[n]->used != used || keys_[n]->sung != sung)
            {
                keys_[n]->used = used;
                keys_[n]->sung = sung;
                keys_[n]->repaint();
            }
        }
        const auto heard = note >= 0 ? tune_.shown().pitch.load() : 0.0f;
        trace_[(size_t) at_] = { heard, note >= 0 ? tune_.shown().target.load() : 0.0f };
        at_ = (at_ + 1) % history;
        if (heard > 0.0f && std::abs (heard - centre_) > 5.0f)
            centre_ += (heard - centre_) * 0.2f;
        if (auto* g = section (0).graph(); g != nullptr && g->isShowing())
            g->repaint();
    }

    static constexpr int history = 150; // 5초
    Session& session_;
    OwnControls controls_;
    tune::PulseTuneProcessor& tune_;
    std::vector<std::pair<int, parts::ChoiceCell*>> choices_;
    juce::OwnedArray<NoteKey> keys_;
    ResizeRow keyRow_;
    juce::TextButton songKey_;
    std::array<std::pair<float, float>, history> trace_ {};
    int at_ = 0;
    float centre_ = 62.0f;
};

} // namespace pd
