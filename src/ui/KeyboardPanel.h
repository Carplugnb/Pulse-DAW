#pragma once
#include "../engine/PerfLog.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include <vector>
#include <algorithm>
#include "../engine/Session.h"
#include "../engine/Chords.h"
#include <array>
#include <optional>
#include "../plugins/BuiltIns.h"
#include "../plugins/drums/DrumNames.h"
#include "Theme.h"

namespace pd
{

/** 드럼 패드 4×4: 왼쪽 아래가 가장 낮은 음(기본 C1 = 킥)이고 오른쪽·위로 올라간다.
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

    /** 드럼 이름 (B0 … C6). 그 밖의 음역은 음 이름. */
    juce::String padName (int index) const
    {
        const auto name = drums::noteName (base_ + index);
        return name.isNotEmpty() ? name : juce::MidiMessage::getMidiNoteName (base_ + index, true, true, 3);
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

/** 코드 스트립: 고른 조의 일곱 화음이 세로 띠로 놓인다.
    띠의 위쪽 세 칸은 화음(아래에서 위로 기본형 · 첫째 자리바꿈 · 둘째 자리바꿈, 위로 갈수록 높다),
    맨 아래 칸은 베이스 음 하나. 코드를 몰라도 조에 맞는 화음만 나온다. */
class ChordStrips : public juce::Component
{
public:
    std::function<void (int note, int velocity)> onNoteOn;
    std::function<void (int note)> onNoteOff;
    static constexpr int strips = 7, zones = 4;

    ChordStrips() { setWantsKeyboardFocus (false); }
    ~ChordStrips() override { allOff(); }

    /** tonic: 0 = C … 11 = B */
    void setKey (int tonic, bool minor)
    {
        allOff();
        tonic_ = ((tonic % 12) + 12) % 12;
        minor_ = minor;
        repaint();
    }
    int tonic() const { return tonic_; }
    bool isMinor() const { return minor_; }
    juce::String keyName() const
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        return juce::String (names[tonic_]) + (minor_ ? "m" : "");
    }

    // ---- 코드 묶음: 띠마다 원하는 코드로 바꿀 수 있다 (없으면 조의 화음) ----
    void setCustomChord (int strip, std::optional<chords::Chord> c)
    {
        if (! juce::isPositiveAndBelow (strip, strips))
            return;
        allOff();
        custom_[(size_t) strip] = c;
        repaint();
    }
    std::optional<chords::Chord> customChord (int strip) const { return juce::isPositiveAndBelow (strip, strips) ? custom_[(size_t) strip] : std::nullopt; }
    bool hasCustomChords() const { return std::any_of (custom_.begin(), custom_.end(), [] (const auto& c) { return c.has_value(); }); }
    /** 저장용: 띠마다 코드 이름 (조 화음이면 빈칸), | 로 잇는다 */
    juce::String customChordsText() const
    {
        juce::StringArray parts;
        for (const auto& c : custom_)
            parts.add (c ? chords::name (*c) : juce::String());
        return hasCustomChords() ? parts.joinIntoString ("|") : juce::String();
    }
    void setCustomChordsText (const juce::String& text)
    {
        allOff();
        const auto parts = juce::StringArray::fromTokens (text, "|", {});
        for (int i = 0; i < strips; ++i)
            custom_[(size_t) i] = i < parts.size() && parts[i].isNotEmpty() ? chords::parse (parts[i]) : std::nullopt;
        repaint();
    }
    /** 띠 바꾸기 모드: 켜면 띠를 톡 = 연주 대신 그 띠의 코드 고르기 */
    std::function<void (int strip)> onEditStrip;
    void setEditMode (bool on) { allOff(); editMode_ = on; repaint(); }
    bool editMode() const { return editMode_; }

    /** 그 띠의 화음 이름 ("C", "Dm", "Bdim") */
    juce::String chordName (int strip) const
    {
        if (custom_[(size_t) strip])
            return chords::name (*custom_[(size_t) strip], chords::keyPrefersFlats (tonic_, minor_));
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        const auto root = (tonic_ + scale()[strip]) % 12;
        const auto third = (scale()[(strip + 2) % 7] - scale()[strip] + 12) % 12;
        const auto fifth = (scale()[(strip + 4) % 7] - scale()[strip] + 12) % 12;
        return juce::String (names[root]) + (fifth == 6 ? "dim" : third == 3 ? "m" : "");
    }

    /** 그 칸이 내는 음들. zone 0 = 베이스, 1..3 = 화음 (자리바꿈 0..2) */
    std::vector<int> notesFor (int strip, int zone) const
    {
        if (const auto& c = custom_[(size_t) strip])
        {
            // 바꾼 코드: 근음을 C2~B2 에 두고 같은 방식으로 자리바꿈
            const auto root = 48 + c->root;
            if (zone <= 0)
                return { 36 + c->effectiveBass() };
            std::vector<int> chord;
            for (auto iv : chords::info (c->quality).intervals)
                chord.push_back (root + iv);
            for (int i = 0; i < zone - 1; ++i)
            {
                chord.push_back (chord.front() + 12);
                chord.erase (chord.begin());
            }
            return chord;
        }
        const auto degree = [this] (int d) { return scale()[d % 7] + 12 * (d / 7); };
        const auto root = 48 + tonic_ + degree (strip); // C2 옥타브에서 시작
        if (zone <= 0)
            return { root - 12 };
        std::vector<int> triad { root, 48 + tonic_ + degree (strip + 2), 48 + tonic_ + degree (strip + 4) };
        // 자리바꿈: 아래 음을 한 옥타브 위로 올린다
        for (int i = 0; i < zone - 1; ++i)
        {
            triad.push_back (triad.front() + 12);
            triad.erase (triad.begin());
        }
        return triad;
    }

    juce::Rectangle<float> zoneBounds (int strip, int zone) const
    {
        const auto area = getLocalBounds().toFloat();
        const auto gap = 5.0f;
        const auto w = (area.getWidth() - gap * (float) (strips - 1)) / (float) strips;
        const auto bassH = juce::jmin (46.0f, area.getHeight() * 0.22f);
        const auto x = area.getX() + (float) strip * (w + gap);
        if (zone <= 0)
            return { x, area.getBottom() - bassH, w, bassH };
        const auto h = (area.getHeight() - bassH - 4.0f) / 3.0f;
        return { x, area.getY() + (float) (3 - zone) * h, w, h };
    }

    std::pair<int, int> zoneAt (juce::Point<float> p) const
    {
        for (int s = 0; s < strips; ++s)
            for (int z = 0; z < zones; ++z)
                if (zoneBounds (s, z).contains (p))
                    return { s, z };
        return { -1, -1 };
    }

    void paint (juce::Graphics& g) override
    {
        for (int s = 0; s < strips; ++s)
        {
            const auto colour = theme::accent.withRotatedHue ((float) s * 0.035f);
            for (int z = 0; z < zones; ++z)
            {
                const auto r = zoneBounds (s, z);
                const auto down = isDown (s, z);
                g.setColour (down ? colour.brighter (0.25f) : (z == 0 ? theme::surfaceHigh.withMultipliedBrightness (0.7f) : theme::surfaceHigh.withMultipliedBrightness (0.9f + 0.06f * (float) z)));
                g.fillRoundedRectangle (r.reduced (0.0f, 1.0f), z == 0 ? 8.0f : 6.0f);
            }
            // 바꾼 띠 · 바꾸기 모드는 테두리로
            if (custom_[(size_t) s] || editMode_)
            {
                auto whole = zoneBounds (s, 3).getUnion (zoneBounds (s, 0));
                g.setColour (editMode_ ? theme::primary : theme::outline);
                g.drawRoundedRectangle (whole.reduced (0.5f), 8.0f, editMode_ ? 2.0f : 1.0f);
            }
            // 화음 이름은 맨 위 칸에, 베이스는 아래 칸에 작게
            const auto top = zoneBounds (s, 3);
            g.setColour (isDown (s, 3) ? theme::background : theme::text);
            g.setFont (theme::font (juce::jmin (17.0f, top.getWidth() * 0.3f), true));
            g.drawText (chordName (s), top.reduced (4.0f), juce::Justification::centred, true);
            g.setColour (theme::textDim);
            g.setFont (theme::small (10.5f, true));
            g.drawText ("BASS", zoneBounds (s, 0), juce::Justification::centred, false);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override { press (e.source.getIndex(), e.position); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto z = zoneAt (e.position);
        const auto it = held_.find (e.source.getIndex());
        if (it != held_.end() && z.first >= 0 && z != it->second.zone)
            press (e.source.getIndex(), e.position);
    }
    void mouseUp (const juce::MouseEvent& e) override { release (e.source.getIndex()); }

    void press (int finger, juce::Point<float> pos)
    {
        const auto z = zoneAt (pos);
        if (z.first < 0)
            return;
        if (editMode_)
        {
            if (onEditStrip)
                onEditStrip (z.first);
            return;
        }
        release (finger);
        Held h { z, notesFor (z.first, z.second) };
        for (auto n : h.notes)
            if (onNoteOn)
                onNoteOn (n, z.second == 0 ? 105 : 92);
        held_[finger] = std::move (h);
        repaint();
    }

    void release (int finger)
    {
        const auto it = held_.find (finger);
        if (it == held_.end())
            return;
        const auto notes = it->second.notes;
        held_.erase (it);
        for (auto n : notes)
            if (! isSounding (n) && onNoteOff)
                onNoteOff (n);
        repaint();
    }

    void allOff()
    {
        while (! held_.empty())
            release (held_.begin()->first);
    }

private:
    struct Held { std::pair<int, int> zone; std::vector<int> notes; };

    const int* scale() const
    {
        static const int major[] = { 0, 2, 4, 5, 7, 9, 11 }, minor[] = { 0, 2, 3, 5, 7, 8, 10 };
        return minor_ ? minor : major;
    }
    bool isDown (int s, int z) const
    {
        for (auto& h : held_)
            if (h.second.zone == std::make_pair (s, z))
                return true;
        return false;
    }
    bool isSounding (int note) const
    {
        for (auto& h : held_)
            if (std::find (h.second.notes.begin(), h.second.notes.end(), note) != h.second.notes.end())
                return true;
        return false;
    }

    std::map<int, Held> held_;
    int tonic_ = 0;
    bool minor_ = false, editMode_ = false;
    std::array<std::optional<chords::Chord>, strips> custom_ {};
};

/** 화면 건반·드럼 패드. 누르면 선택된 트랙의 악기로 소리가 난다 (멀티 터치 가능). */
/** Play Panel 옆 손잡이: 위아래로 쓸어 값을 바꾸는 세로 막대. 피치벤드는 손을 떼면 가운데로 돌아간다. */
class TouchStrip : public juce::Component
{
public:
    TouchStrip (const juce::String& name, bool springBack) : name_ (name), spring_ (springBack), value_ (springBack ? 0.5f : 0.0f)
    {
        setTitle (name);
    }
    std::function<void (float)> onChange;
    float value() const { return value_; }
    void setValue (float v, bool notify)
    {
        v = juce::jlimit (0.0f, 1.0f, v);
        if (juce::approximatelyEqual (v, value_))
            return;
        value_ = v;
        repaint();
        if (notify && onChange)
            onChange (value_);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (theme::lcd);
        g.fillRoundedRectangle (r, 10.0f);
        const auto y = r.getBottom() - r.getHeight() * value_;
        g.setColour (theme::primary.withAlpha (0.5f));
        if (spring_)
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (r.getX() + 3.0f, juce::jmin (y, r.getCentreY()), r.getRight() - 3.0f, juce::jmax (y, r.getCentreY())));
        else
            g.fillRoundedRectangle (r.withTop (y), 10.0f);
        if (spring_)
        {
            g.setColour (theme::lineStrong);
            g.fillRect (r.getX() + 6.0f, r.getCentreY() - 0.5f, r.getWidth() - 12.0f, 1.0f);
        }
        g.setColour (theme::text);
        g.fillRoundedRectangle (r.getX() + 5.0f, y - 2.0f, r.getWidth() - 10.0f, 4.0f, 2.0f);
        g.setColour (theme::textDim);
        g.setFont (theme::small (11.0f, true));
        g.drawText (name_, r.removeFromTop (20.0f), juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override { grabY_ = e.position.y; grabValue_ = value_; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        setValue (grabValue_ + (grabY_ - e.position.y) / juce::jmax (40.0f, (float) getHeight() - 4.0f), true);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (spring_)
            setValue (0.5f, true);
    }

private:
    juce::String name_;
    bool spring_;
    float value_, grabValue_ = 0.0f, grabY_ = 0.0f;
};

class KeyboardPanel : public juce::Component, private juce::MidiKeyboardState::Listener, private juce::Timer
{
public:
    /** 시험용: 화면 건반 (손가락으로 누를 자리를 찾으려고) */
    juce::MidiKeyboardComponent& keysForTesting() { return keyboard_; }
    juce::MidiKeyboardState& keyStateForTesting() { return state_; }

    explicit KeyboardPanel (Session& s) : session_ (s)
    {
        state_.addListener (this);
        addAndMakeVisible (keyboard_);
        keyboard_.setKeyWidth (40.0f);
        keyboard_.setScrollButtonsVisible (false);
        keyboard_.setOctaveForMiddleC (3); // 피아노롤과 같은 표기 (60 = C3)
        keyboard_.setWantsKeyboardFocus (false);

        addChildComponent (pads_);
        pads_.onNoteOn = [this] (int note, int velocity) { playNoteOn (note, velocity); };
        pads_.onNoteOff = [this] (int note) { playNoteOff (note); };
        mode_.setTooltip (juce::String::fromUTF8 ("건반 ↔ 드럼 패드"));
        mode_.onClick = [this] { setSurface (surface_ == Surface::keys ? Surface::pads : surface_ == Surface::pads ? Surface::chords : Surface::keys); };

        addChildComponent (chords_);
        chords_.onNoteOn = [this] (int note, int velocity) { playNoteOn (note, velocity); };
        chords_.onNoteOff = [this] (int note) { playNoteOff (note); };
        chords_.onEditStrip = [this] (int strip) { showStripChordMenu (strip); };

        // 아르페지오: 누르고 있는 음들을 템포에 맞춰 16분음표로 차례로 (건반·코드 스트립, 녹음도 된다)
        addAndMakeVisible (arp_);
        arp_.setWantsKeyboardFocus (false);
        arp_.setClickingTogglesState (true);
        arp_.setTooltip (juce::String::fromUTF8 ("아르페지오: 누른 음을 차례로 연주해요 (16분음표, 위로)"));
        arp_.onClick = [this] { setArpeggio (arp_.getToggleState()); };
        addChildComponent (key_);
        key_.setWantsKeyboardFocus (false);
        key_.setTooltip (juce::String::fromUTF8 ("코드 스트립의 조"));
        key_.onClick = [this] { showKeyMenu(); };

        for (auto* b : { &down_, &up_, &mode_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }
        down_.onClick = [this] { shift (-12); };
        up_.onClick = [this] { shift (12); };

        // 사이드 컨트롤: 피치벤드 · 모드휠 막대, 서스테인 · 노트 리피트 · 세기 단추
        addAndMakeVisible (bend_);
        addAndMakeVisible (mod_);
        bend_.onChange = [this] (float v) { session_.previewController (te::MidiControllerEvent::pitchWheelType, juce::roundToInt (v * 16383.0f)); };
        mod_.onChange = [this] (float v) { session_.previewController (1, juce::roundToInt (v * 127.0f)); };
        for (auto* b : { &sustain_, &repeat_, &velocity_, &capture_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }
        sustain_.setTooltip (juce::String::fromUTF8 ("서스테인: 누르고 있는 동안. 두 번 톡 = 켜 둔 채로"));
        sustain_.addMouseListener (this, false);
        repeat_.setClickingTogglesState (true);
        repeat_.setTooltip (juce::String::fromUTF8 ("노트 리피트: 누르고 있는 음을 박에 맞춰 되풀이 (길게 = 빠르기)"));
        repeat_.onClick = [this] { setRepeat (repeat_.getToggleState()); };
        repeat_.addMouseListener (this, false);
        velocity_.setTooltip (juce::String::fromUTF8 ("세기: 누른 위치에 따라 · 고정 64 · 고정 100 · 고정 127"));
        velocity_.onClick = [this] { setVelocityMode ((velocityMode_ + 1) % 4); };
        setVelocityMode (0);
        capture_.setTooltip (juce::String::fromUTF8 ("방금 연주 넣기: 녹음 안 하고 친 것을 리전으로 (Shift+R)"));
        capture_.onClick = [this] { if (onCapture) onCapture(); };
    }

    // ---- 사이드 컨트롤 ----
    /** 0 = 누른 위치(건반 아래쪽일수록 세게), 1·2·3 = 고정 64 · 100 · 127 */
    void setVelocityMode (int m)
    {
        velocityMode_ = juce::jlimit (0, 3, m);
        static const int fixed[] = { 0, 64, 100, 127 };
        fixedVelocity_ = fixed[velocityMode_];
        keyboard_.setVelocity (velocityMode_ == 0 ? 1.0f : (float) fixedVelocity_ / 127.0f, velocityMode_ == 0);
        velocity_.setButtonText (velocityMode_ == 0 ? juce::String::fromUTF8 ("세기 ↕") : juce::String::fromUTF8 ("세기 ") + juce::String (fixedVelocity_));
    }
    int velocityMode() const { return velocityMode_; }

    static juce::StringArray repeatRateNames() { return { "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T" }; }
    void setRepeatRate (int i)
    {
        repeatRate_ = juce::jlimit (0, repeatRateNames().size() - 1, i);
        repeat_.setButtonText (juce::String::fromUTF8 ("반복 ") + repeatRateNames()[repeatRate_]);
    }
    void setRepeat (bool on)
    {
        if (arpOn_ && on)
            setArpeggio (false);
        for (const auto& [note, vel] : repeatHeld_)
            session_.previewNoteOff (note);
        repeatHeld_.clear();
        repeatOn_ = on;
        repeat_.setToggleState (on, juce::dontSendNotification);
        if (! on && ! arpOn_)
            stopTimer();
    }
    bool repeatOn() const { return repeatOn_; }
    int repeatsPlayed() const { return repeatsPlayed_; }
    /** 시험용: 다음 되풀이 */
    void repeatAdvanceForTesting() { repeatStep(); }
    void setSustain (bool on)
    {
        sustainOn_ = on;
        sustain_.setToggleState (on, juce::dontSendNotification);
        session_.previewController (64, on ? 127 : 0);
    }
    bool sustainOn() const { return sustainOn_; }
    TouchStrip& bendStrip() { return bend_; }
    TouchStrip& modStrip() { return mod_; }
    juce::Button& sustainButton() { return sustain_; }
    juce::Button& captureButton() { return capture_; }
    /** '방금 연주 넣기' 단추 */
    std::function<void()> onCapture;
    juce::Button& repeatButton() { return repeat_; }
    juce::Button& velocityButton() { return velocity_; }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &sustain_)
        {
            if (e.getNumberOfClicks() >= 2)
                sustainLocked_ = ! sustainLocked_;
            setSustain (true);
            return;
        }
        if (e.eventComponent == &repeat_)
            repeatDownMs_ = juce::Time::getMillisecondCounterHiRes();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &sustain_)
        {
            if (! sustainLocked_)
                setSustain (false);
            return;
        }
        if (e.eventComponent == &repeat_ && juce::Time::getMillisecondCounterHiRes() - repeatDownMs_ > 450.0)
        {
            // 길게 누르면 빠르기를 바꾼다 (켜고 끄는 것은 되돌린다)
            repeat_.setToggleState (repeatOn_, juce::dontSendNotification);
            setRepeatRate ((repeatRate_ + 1) % repeatRateNames().size());
        }
    }

    ~KeyboardPanel() override
    {
        arpStop();
        state_.removeListener (this);
    }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("keys.paint");
        g.fillAll (theme::surface);
        g.setColour (theme::text);
        g.setFont (theme::small (13.0f, true));
        if (surface_ != Surface::chords) // 코드 스트립에서는 그 자리에 조 버튼이 있다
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
        side.removeFromTop (4);
        arp_.setVisible (surface_ != Surface::pads && side.getHeight() >= 26);
        if (arp_.isVisible())
            arp_.setBounds (side.removeFromTop (juce::jmin (bh, side.getHeight())));
        r.removeFromLeft (8);

        // 사이드 컨트롤 (넓은 화면): [서스테인 · 반복 · 세기] [벤드 · 모드] 다음에 건반
        const auto showSide = getWidth() >= 640;
        for (juce::Component* c : { (juce::Component*) &bend_, (juce::Component*) &mod_, (juce::Component*) &sustain_,
                                    (juce::Component*) &repeat_, (juce::Component*) &velocity_, (juce::Component*) &capture_ })
            c->setVisible (showSide);
        if (! showSide && side.getHeight() >= 34) // 좁은 화면(휴대폰 세로)에서도 방금 친 것은 담을 수 있게 왼쪽 줄에
        {
            capture_.setVisible (true);
            side.removeFromTop (4);
            capture_.setBounds (side.removeFromTop (juce::jmin (bh, side.getHeight())));
        }
        if (showSide)
        {
            auto buttons = r.removeFromLeft (64);
            const auto h3 = juce::jlimit (28, 56, (buttons.getHeight() - 18) / 4);
            sustain_.setBounds (buttons.removeFromTop (h3));
            buttons.removeFromTop (6);
            repeat_.setBounds (buttons.removeFromTop (h3));
            buttons.removeFromTop (6);
            velocity_.setBounds (buttons.removeFromTop (h3));
            buttons.removeFromTop (6);
            capture_.setBounds (buttons.removeFromTop (h3));
            r.removeFromLeft (6);
            bend_.setBounds (r.removeFromLeft (40));
            r.removeFromLeft (4);
            mod_.setBounds (r.removeFromLeft (40));
            r.removeFromLeft (8);
        }

        // 패드는 정사각형에 가깝게, 가운데에 (너무 넓게 퍼지면 손이 멀다)
        pads_.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), juce::roundToInt ((float) r.getHeight() * (r.getHeight() < 220 ? 4.5f : 2.2f))), r.getHeight())); // 낮은 화면에서는 옆으로 넓게
        chords_.setBounds (r);
        key_.setBounds (labelArea_.expanded (0, 4));

        // 화면이 작으면 건반을 조금 좁혀서 한 옥타브 이상은 보이게 한다.
        keyboard_.setKeyWidth (juce::jlimit (28.0f, 48.0f, (float) r.getWidth() / 15.0f));
        keyboard_.setBounds (r);
        keyboard_.setAvailableRange (lowestKey_, 127); // 스크롤 버튼을 숨기면 JUCE 가 항상 범위의 첫 건반부터 그린다. 그래서 범위 자체를 옮긴다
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

    /** 아르페지오 켜기·끄기 */
    void setArpeggio (bool on)
    {
        if (on && repeatOn_)
            setRepeat (false);
        state_.allNotesOff (1);
        chords_.allOff();
        arpHeld_.clear();
        arpStop();
        arpOn_ = on;
        arp_.setToggleState (on, juce::dontSendNotification);
    }
    bool arpeggio() const { return arpOn_; }
    juce::Button& arpButton() { return arp_; }
    int arpNotesPlayed() const { return arpNotesPlayed_; }
    /** 시험용: 시간을 기다리지 않고 다음 음으로 */
    void arpAdvanceForTesting() { arpStep(); }

    enum class Surface { keys, pads, chords };
    Surface surface() const { return surface_; }
    ChordStrips& chords() { return chords_; }
    juce::Button& keyButton() { return key_; }

    /** 건반 → 드럼 패드 → 코드 스트립. */
    void setSurface (Surface sf)
    {
        state_.allNotesOff (1);
        pads_.allOff();
        chords_.allOff();
        surface_ = sf;
        padsShown_ = sf == Surface::pads;
        pads_.setVisible (sf == Surface::pads);
        chords_.setVisible (sf == Surface::chords);
        keyboard_.setVisible (sf == Surface::keys);
        // 버튼에는 다음에 올 것을 적는다
        mode_.setButtonText (juce::String::fromUTF8 (sf == Surface::keys ? "패드" : sf == Surface::pads ? "코드" : "건반"));
        up_.setButtonText (sf == Surface::pads ? "+16" : "+Oct");
        down_.setButtonText (sf == Surface::pads ? "-16" : "-Oct");
        up_.setVisible (sf != Surface::chords);
        down_.setVisible (sf != Surface::chords);
        key_.setVisible (sf == Surface::chords);
        key_.setButtonText (chords_.keyName());
        if (sf == Surface::chords)
            loadStripChords();
        else
            chords_.setEditMode (false);
        arpHeld_.clear();
        arpStop();
        resized();
        repaint();
    }
    void setPadsShown (bool on) { setSurface (on ? Surface::pads : Surface::keys); }

    void showKeyMenu()
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        juce::PopupMenu major, minor, m;
        for (int i = 0; i < 12; ++i)
        {
            major.addItem (juce::String (names[i]), true, ! chords_.isMinor() && chords_.tonic() == i, [this, i] { chords_.setKey (i, false); key_.setButtonText (chords_.keyName()); });
            minor.addItem (juce::String (names[i]) + "m", true, chords_.isMinor() && chords_.tonic() == i, [this, i] { chords_.setKey (i, true); key_.setButtonText (chords_.keyName()); });
        }
        m.addSubMenu (juce::String::fromUTF8 ("장조"), major);
        m.addSubMenu (juce::String::fromUTF8 ("단조"), minor);
        m.addSeparator();
        m.addItem (juce::String::fromUTF8 ("띠 코드 바꾸기 (띠를 톡 = 코드 고르기)"), true, chords_.editMode(), [this] { chords_.setEditMode (! chords_.editMode()); });
        m.addItem (juce::String::fromUTF8 ("코드 트랙의 코드로 채우기"), ! session_.chordEvents().empty(), false, [this] { fillStripsFromChordTrack(); });
        m.addItem (juce::String::fromUTF8 ("조 화음으로 되돌리기"), chords_.hasCustomChords(), false, [this]
        {
            for (int i = 0; i < ChordStrips::strips; ++i)
                chords_.setCustomChord (i, std::nullopt);
            saveStripChords();
        });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (key_).withStandardItemHeight (40));
    }

    /** 코드 트랙에 나오는 코드를 처음 나온 차례로 띠에 (7개까지, 모자라면 나머지는 조 화음) */
    int fillStripsFromChordTrack()
    {
        std::vector<chords::Chord> found;
        for (const auto& e : session_.chordEvents())
            if (std::find (found.begin(), found.end(), e.chord) == found.end() && (int) found.size() < ChordStrips::strips)
                found.push_back (e.chord);
        for (int i = 0; i < ChordStrips::strips; ++i)
            chords_.setCustomChord (i, i < (int) found.size() ? std::optional<chords::Chord> (found[(size_t) i]) : std::nullopt);
        saveStripChords();
        return (int) found.size();
    }

    /** 띠 하나의 코드 고르기: 근음 → 종류. 맨 위 = 조 화음으로 */
    void showStripChordMenu (int strip)
    {
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("띠 ") + juce::String (strip + 1) + " - " + chords_.chordName (strip));
        m.addItem (juce::String::fromUTF8 ("조 화음으로"), chords_.customChord (strip).has_value(), false, [this, strip]
        {
            chords_.setCustomChord (strip, std::nullopt);
            saveStripChords();
        });
        const auto flats = chords::keyPrefersFlats (chords_.tonic(), chords_.isMinor());
        for (int root = 0; root < 12; ++root)
        {
            juce::PopupMenu kinds;
            for (const auto& q : chords::qualities())
            {
                chords::Chord c { root, q.quality, -1 };
                kinds.addItem (chords::name (c, flats), [this, strip, c]
                {
                    chords_.setCustomChord (strip, c);
                    saveStripChords();
                    // 고른 코드를 바로 들려준다
                    for (auto n : chords_.notesFor (strip, 1))
                        session_.previewNoteOn (n, 90);
                    juce::Timer::callAfterDelay (450, [safe = juce::Component::SafePointer<KeyboardPanel> (this), notes = chords_.notesFor (strip, 1)]
                    {
                        if (safe != nullptr)
                            for (auto n : notes)
                                safe->session_.previewNoteOff (n);
                    });
                });
            }
            m.addSubMenu (chords::noteName (root, flats), kinds);
        }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (chords_).withStandardItemHeight (40));
    }

    /** 띠 코드는 프로젝트에 (다시 열어도 그대로) */
    void saveStripChords() { session_.setChordStripChords (chords_.customChordsText()); }
    void loadStripChords() { chords_.setCustomChordsText (session_.chordStripChords()); }

private:
    void shift (int semitones)
    {
        if (padsShown_)
        {
            // 패드는 16개씩 넘긴다 (한 판)
            pads_.setBaseNote (juce::jlimit (4, 100, pads_.baseNote() + (semitones > 0 ? 16 : -16)));
            if (auto* track = session_.selectedTrack())
                session_.prepareDrumPads (*track, pads_.baseNote());
            repaint();
            return;
        }
        state_.allNotesOff (1);
        lowestKey_ = juce::jlimit (12, 96, lowestKey_ + semitones);
        keyboard_.setAvailableRange (lowestKey_, 127); // 스크롤 버튼을 숨기면 JUCE 가 항상 범위의 첫 건반부터 그린다. 그래서 범위 자체를 옮긴다
        keyboard_.setLowestVisibleKey (lowestKey_);
        repaint();
    }

    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity) override
    {
        playNoteOn (note, juce::jlimit (1, 127, (int) (velocity * 127.0f)));
    }

    void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override
    {
        playNoteOff (note);
    }

    // 건반·코드 스트립에서 온 음: 아르페지오가 켜져 있으면 모아 두고 차례로, 아니면 바로 낸다
    void playNoteOn (int note, int velocity)
    {
        if (velocityMode_ > 0)
            velocity = fixedVelocity_;
        if (repeatOn_)
        {
            repeatHeld_[note] = velocity;
            session_.previewNoteOn (note, velocity);
            ++repeatsPlayed_;
            if (! isTimerRunning())
            {
                repeatNextMs_ = juce::Time::getMillisecondCounterHiRes() + repeatIntervalMs();
                repeatOffMs_ = juce::Time::getMillisecondCounterHiRes() + repeatIntervalMs() * 0.5;
                startTimer (4);
            }
            return;
        }
        if (! arpOn_ || surface_ == Surface::pads)
        {
            session_.previewNoteOn (note, velocity);
            return;
        }
        arpHeld_[note] = velocity;
        if (! isTimerRunning())
        {
            arpIndex_ = 0;
            arpNextMs_ = juce::Time::getMillisecondCounterHiRes();
            arpStep();
            startTimer (5);
        }
    }

    void playNoteOff (int note)
    {
        if (repeatOn_)
        {
            if (repeatHeld_.erase (note) > 0)
                session_.previewNoteOff (note);
            if (repeatHeld_.empty() && ! arpOn_)
                stopTimer();
            return;
        }
        if (! arpOn_ || surface_ == Surface::pads)
        {
            session_.previewNoteOff (note);
            return;
        }
        arpHeld_.erase (note);
        if (arpHeld_.empty())
            arpStop();
    }

    void arpStop()
    {
        stopTimer();
        if (arpSounding_ >= 0)
            session_.previewNoteOff (arpSounding_);
        arpSounding_ = -1;
    }

    /** 다음 음 하나 (누르고 있는 음을 낮은 것부터 돌아가며) */
    void arpStep()
    {
        if (arpSounding_ >= 0)
            session_.previewNoteOff (arpSounding_);
        arpSounding_ = -1;
        if (arpHeld_.empty())
            return;
        auto it = arpHeld_.begin();
        std::advance (it, arpIndex_ % (int) arpHeld_.size());
        arpIndex_ = (arpIndex_ + 1) % (int) arpHeld_.size();
        arpSounding_ = it->first;
        session_.previewNoteOn (it->first, it->second);
        ++arpNotesPlayed_;
        arpNextMs_ += 60000.0 / juce::jmax (20.0, session_.bpm()) / 4.0; // 16분음표. 늦게 불려도 밀리지 않게 시각을 더해 간다
    }

    double repeatIntervalMs() const
    {
        static const double beats[] = { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
        return 60000.0 / juce::jmax (20.0, session_.bpm()) * beats[repeatRate_];
    }

    /** 노트 리피트: 누르고 있는 음을 모두 다시 친다 (반 박자 길이로 떼고) */
    void repeatStep()
    {
        for (const auto& [note, vel] : repeatHeld_)
        {
            session_.previewNoteOff (note);
            session_.previewNoteOn (note, vel);
            ++repeatsPlayed_;
        }
        repeatOffMs_ = repeatNextMs_ + repeatIntervalMs() * 0.5;
        repeatNextMs_ += repeatIntervalMs();
    }

    void timerCallback() override
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (repeatOn_)
        {
            if (now >= repeatOffMs_ && repeatOffMs_ > 0.0)
            {
                for (const auto& [note, vel] : repeatHeld_)
                    session_.previewNoteOff (note);
                repeatOffMs_ = 0.0;
            }
            if (now >= repeatNextMs_)
                repeatStep();
            return;
        }
        if (now >= arpNextMs_)
            arpStep();
    }

    Session& session_;
    juce::MidiKeyboardState state_;
    juce::MidiKeyboardComponent keyboard_ { state_, juce::MidiKeyboardComponent::horizontalKeyboard };
    juce::TextButton down_ { "-Oct" }, up_ { "+Oct" }, mode_ { juce::String::fromUTF8 ("패드") };
    DrumPads pads_;
    ChordStrips chords_;
    juce::TextButton key_ { "C" }, arp_ { "Arp" };
    TouchStrip bend_ { "Bend", true }, mod_ { "Mod", false };
    juce::TextButton sustain_ { "Sus" }, repeat_ { juce::String::fromUTF8 ("반복 1/16") }, velocity_ { juce::String::fromUTF8 ("세기") },
        capture_ { juce::String::fromUTF8 ("방금 넣기") };
    int velocityMode_ = 0, fixedVelocity_ = 100, repeatRate_ = 2, repeatsPlayed_ = 0;
    bool repeatOn_ = false, sustainOn_ = false, sustainLocked_ = false;
    std::map<int, int> repeatHeld_;
    double repeatNextMs_ = 0.0, repeatOffMs_ = 0.0, repeatDownMs_ = 0.0;
    std::map<int, int> arpHeld_; // 음 → 세기 (낮은 음부터)
    bool arpOn_ = false;
    int arpIndex_ = 0, arpSounding_ = -1, arpNotesPlayed_ = 0;
    double arpNextMs_ = 0.0;
    Surface surface_ = Surface::keys;
    bool padsShown_ = false;
    te::EditItemID autoModeTrack_;
    juce::Rectangle<int> labelArea_;
    int lowestKey_ = 48; // C2
};

} // namespace pd
