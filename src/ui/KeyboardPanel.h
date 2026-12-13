#pragma once
#include "../engine/PerfLog.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include <vector>
#include <algorithm>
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

/** 코드 스트립 (Logic 의 Chord Strips 처럼): 고른 조의 일곱 화음이 세로 띠로 놓인다.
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

    /** 그 띠의 화음 이름 ("C", "Dm", "Bdim") */
    juce::String chordName (int strip) const
    {
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        const auto root = (tonic_ + scale()[strip]) % 12;
        const auto third = (scale()[(strip + 2) % 7] - scale()[strip] + 12) % 12;
        const auto fifth = (scale()[(strip + 4) % 7] - scale()[strip] + 12) % 12;
        return juce::String (names[root]) + (fifth == 6 ? "dim" : third == 3 ? "m" : "");
    }

    /** 그 칸이 내는 음들. zone 0 = 베이스, 1..3 = 화음 (자리바꿈 0..2) */
    std::vector<int> notesFor (int strip, int zone) const
    {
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
    bool minor_ = false;
};

/** 화면 건반·드럼 패드. 누르면 선택된 트랙의 악기로 소리가 난다 (멀티 터치 가능). */
class KeyboardPanel : public juce::Component, private juce::MidiKeyboardState::Listener, private juce::Timer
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
        mode_.onClick = [this] { setSurface (surface_ == Surface::keys ? Surface::pads : surface_ == Surface::pads ? Surface::chords : Surface::keys); };

        addChildComponent (chords_);
        chords_.onNoteOn = [this] (int note, int velocity) { playNoteOn (note, velocity); };
        chords_.onNoteOff = [this] (int note) { playNoteOff (note); };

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
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (key_).withStandardItemHeight (40));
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
        if (! arpOn_)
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
        if (! arpOn_)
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

    void timerCallback() override
    {
        if (juce::Time::getMillisecondCounterHiRes() >= arpNextMs_)
            arpStep();
    }

    Session& session_;
    juce::MidiKeyboardState state_;
    juce::MidiKeyboardComponent keyboard_ { state_, juce::MidiKeyboardComponent::horizontalKeyboard };
    juce::TextButton down_ { "-Oct" }, up_ { "+Oct" }, mode_ { juce::String::fromUTF8 ("패드") };
    DrumPads pads_;
    ChordStrips chords_;
    juce::TextButton key_ { "C" }, arp_ { "Arp" };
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
