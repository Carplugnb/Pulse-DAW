#pragma once
#include "../engine/PerfLog.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"
#include "AppSettings.h"
#include "Haptics.h"
#include "Widgets.h"
#include "Components.h"
#include "Icons.h"

namespace pd
{

/** 인스펙터: 선택한 트랙과 클립의 설정. */
class InspectorPanel : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    explicit InspectorPanel (Session& s) : session_ (s)
    {
        addAndMakeVisible (trackName_);
        trackName_.setFont (theme::font (15.0f, true));
        trackName_.setIndents (10, 6);
        trackName_.onReturnKey = [this] { commitName(); };
        trackName_.onFocusLost = [this] { commitName(); };

        for (int i = 0; i < 8; ++i)
        {
            auto* b = swatches_.add (new juce::TextButton());
            addAndMakeVisible (b);
            b->setColour (juce::TextButton::buttonColourId, trackPaletteColour (i));
            b->setWantsKeyboardFocus (false);
            b->onClick = [this, i]
            {
                if (auto* t = session_.selectedTrack())
                {
                    session_.undoManager().beginNewTransaction ("Track colour");
                    t->setColour (trackPaletteColour (i));
                }
            };
        }

        for (auto* sl : { &volume_, &pan_, &reverb_, &delay_ })
        {
            addAndMakeVisible (*sl);
            sl->setViewportIgnoreDragFlag (true); // 값을 끄는 동안 칸이 같이 밀리지 않게
            sl->setSliderStyle (juce::Slider::LinearHorizontal);
            sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
            sl->setWantsKeyboardFocus (false);
        }
        volume_.setRange (-60.0, 6.0, 0.1);
        volume_.setSkewFactorFromMidPoint (-12.0);
        volume_.setTextValueSuffix (" dB");
        volume_.setDoubleClickReturnValue (true, 0.0);
        pan_.setRange (-1.0, 1.0, 0.01);
        pan_.setDoubleClickReturnValue (true, 0.0);
        // 리버브 센드: 이 트랙 소리를 리버브 버스로 얼마나 보낼지 (0 = 안 보냄)
        reverb_.setRange (0.0, 100.0, 1.0);
        reverb_.setTextValueSuffix (" %");
        reverb_.setDoubleClickReturnValue (true, 0.0);
        reverb_.onDragStart = [this] { firstReverb_ = true; gesture (Target::reverb, true); };
        reverb_.onDragEnd = [this] { gesture (Target::reverb, false); };
        reverb_.onValueChange = [this]
        {
            if (auto* t = session_.selectedTrack())
                session_.setReverbSend (*t, (float) reverb_.getValue() / 100.0f, std::exchange (firstReverb_, false));
        };
        // 그 밖의 버스 (자유 버스): 시트에서
        ui::style (moreSends_, ui::Variant::secondary);
        moreSends_.onClick = [this] { if (onShowSends) onShowSends(); };
        addAndMakeVisible (moreSends_);

        // 딜레이 센드 (두 번째 버스)
        delay_.setRange (0.0, 100.0, 1.0);
        delay_.setTextValueSuffix (" %");
        delay_.setDoubleClickReturnValue (true, 0.0);
        delay_.onDragStart = [this] { firstDelay_ = true; gesture (Target::delay, true); };
        delay_.onDragEnd = [this] { gesture (Target::delay, false); };
        delay_.onValueChange = [this]
        {
            if (auto* t = session_.selectedTrack())
                session_.setBusSend (*t, Session::Bus::delay, (float) delay_.getValue() / 100.0f, std::exchange (firstDelay_, false));
        };
        volume_.onDragStart = [this] { firstVolume_ = true; gesture (Target::volume, true); };
        volume_.onDragEnd = [this] { gesture (Target::volume, false); };
        pan_.onDragStart = [this] { firstPan_ = true; gesture (Target::pan, true); };
        pan_.onDragEnd = [this] { gesture (Target::pan, false); };
        volume_.onValueChange = [this] { if (auto* t = session_.selectedTrack()) session_.setVolumeDb (*t, (float) volume_.getValue(), std::exchange (firstVolume_, false)); };
        pan_.onValueChange = [this] { if (auto* t = session_.selectedTrack()) session_.setPan (*t, (float) pan_.getValue(), std::exchange (firstPan_, false)); };

        const std::pair<juce::TextButton*, int> transpose[] = { { &octDown_, -12 }, { &semiDown_, -1 }, { &semiUp_, 1 }, { &octUp_, 12 } };
        for (auto [b, st] : transpose)
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
            b->onClick = [this, st = st] { transposeClip (st); };
        }

        for (auto* b : { &shorter_, &longer_, &extraA_, &extraB_, &extraC_, &extraD_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }
        // 리전별 편집: MIDI = 퀀타이즈·스윙·세기, 오디오 = 피치·뒤집기
        extraA_.onClick = [this] { if (isAudioClip()) pitchAudio (-1); else quantizeClip(); };
        extraB_.onClick = [this] { if (isAudioClip()) pitchAudio (1); else cycleSwing(); };
        extraC_.onClick = [this] { if (isAudioClip()) reverseAudio(); else velocityClip (-10); };
        extraD_.onClick = [this] { if (isAudioClip()) cycleGainAudio(); else velocityClip (10); };
        shorter_.onClick = [this] { resizeClip (-1); };
        longer_.onClick = [this] { resizeClip (1); };

        session_.addListener (this);
        refresh();
        startTimerHz (5);
    }

    ~InspectorPanel() override { session_.removeListener (this); }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("inspector.paint");
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());

        g.setColour (theme::text);
        g.setFont (theme::font (17.0f, true));
        g.drawText (juce::String::fromUTF8 ("인스펙터"), getLocalBounds().reduced (14, 0).removeFromTop (42), juce::Justification::centredLeft);

        // 섹션 제목: 톡 하면 그 섹션을 접는다 (오른쪽 ⌄ / ›)
        const auto label = [&] (juce::Rectangle<int> r, const char* text, bool folded)
        {
            icons::drawFoldChevron (g, r.removeFromRight (22).toFloat().withSizeKeepingCentre (18.0f, 18.0f).translated (0.0f, 2.0f), folded);
            g.setColour (theme::primary);
            g.setFont (theme::font (12.0f, true));
            g.drawText (juce::String::fromUTF8 (text), r, juce::Justification::bottomLeft);
        };

        label (trackLabel_, "트랙", trackFolded_);
        label (clipLabel_, "클립", clipFolded_);
        if (clipFolded_)
            return;

        g.setColour (theme::text);
        g.setFont (theme::font (13.0f));
        if (! trackFolded_)
        {
            g.drawText (juce::String::fromUTF8 ("볼륨"), volume_.getBounds().withWidth (40).translated (-44, 0), juce::Justification::centredLeft);
            g.drawText (juce::String::fromUTF8 ("팬"), pan_.getBounds().withWidth (40).translated (-44, 0), juce::Justification::centredLeft);
            if (reverb_.isVisible())
            {
                g.drawText (juce::String::fromUTF8 ("리버브"), reverb_.getBounds().withWidth (44).translated (-44, 0), juce::Justification::centredLeft);
                g.drawText (juce::String::fromUTF8 ("딜레이"), delay_.getBounds().withWidth (44).translated (-44, 0), juce::Justification::centredLeft);
            }
        }

        auto* clip = session_.selectedAnyClip();
        auto info = clipInfo_;
        g.setFont (theme::font (14.0f, true));
        if (clip != nullptr)
        {
            g.drawText (clip->getName(), info.removeFromTop (22), juce::Justification::centredLeft, true);
            g.setFont (theme::small (11.0f));
            g.setColour (theme::textDim);
            // 마디 번호는 곡의 박자 변화를 따른다. 길이는 그 리전이 시작하는 자리의 마디 길이로 센다
            const auto bars = session_.barMap();
            const auto start = session_.clipStartBeat (*clip);
            const auto bar = bars.barAt (start + 1.0e-6);
            const auto perBar = bars.perBarAt (start);
            juce::String detail = "BAR " + juce::String (bar + 1.0 + (start - bars.barStart (bar)) / perBar, 2) + "  LEN "
                                  + juce::String (session_.clipLengthBeats (*clip) / perBar, 2) + " BAR  ";
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                detail << "NOTES " << midi->getSequence().getNumNotes();
            else if (auto* audio = dynamic_cast<te::AudioClipBase*> (clip))
                detail << "AUDIO  " << juce::String (audio->getGainDB(), 1) << " dB";
            g.drawText (detail, info, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (13.0f));
            g.drawText (juce::String::fromUTF8 ("클립을 고르면 여기서 바꿀 수 있어요."), clipInfo_, juce::Justification::centredLeft, true);
        }
        g.setColour (theme::text);
        g.setFont (theme::font (12.5f));
        g.drawText (isAudioClip() ? juce::String::fromUTF8 ("게인 (dB)") : juce::String::fromUTF8 ("음 옮기기"), transposeLabel_, juce::Justification::centredLeft);
        g.drawText (juce::String::fromUTF8 ("길이"), lengthLabel_, juce::Justification::centredLeft);
        g.drawText (isAudioClip() ? juce::String::fromUTF8 ("피치 (반음) · 뒤집기") : juce::String::fromUTF8 ("퀀타이즈 · 스윙 · 세기"), extraLabel_, juce::Justification::centredLeft);
    }

    /** 스크롤하는 칸에 맞춘다: 적어도 그 칸만큼, 다 안 들어가면 내용만큼 길게 (낮은 휴대폰에서는 아래 단추가 눌려 없어졌다) */
    void fit (juce::Viewport& view)
    {
        layout (view.getWidth());
        const auto scrolls = contentHeight_ > view.getHeight();
        setSize (view.getWidth() - (scrolls ? view.getScrollBarThickness() : 0), juce::jmax (contentHeight_, view.getHeight()));
        layout (getWidth());
    }

    void resized() override { layout (getWidth()); }

private:
    void layout (int width)
    {
        auto r = juce::Rectangle<int> (width, 4000).withTrimmedRight (2).reduced (14, 0);
        r.removeFromTop (42);
        trackLabel_ = r.removeFromTop (30).withTrimmedBottom (4);
        for (juce::Component* c : { (juce::Component*) &trackName_, (juce::Component*) &volume_, (juce::Component*) &pan_ })
            c->setVisible (! trackFolded_);
        {
            auto* t = session_.selectedTrack();
            const auto showSends = ! trackFolded_ && ! (t != nullptr && session_.busOfTrack (*t).has_value());
            for (juce::Component* c : { (juce::Component*) &reverb_, (juce::Component*) &delay_, (juce::Component*) &moreSends_ })
                c->setVisible (showSends);
        }
        for (auto* s : swatches_)
            s->setVisible (! trackFolded_);
        for (juce::Component* c : { (juce::Component*) &octDown_, (juce::Component*) &semiDown_, (juce::Component*) &semiUp_,
                                    (juce::Component*) &octUp_, (juce::Component*) &shorter_, (juce::Component*) &longer_,
                                    (juce::Component*) &extraA_, (juce::Component*) &extraB_, (juce::Component*) &extraC_, (juce::Component*) &extraD_ })
            c->setVisible (! clipFolded_);
        if (trackFolded_)
        {
            r.removeFromTop (6);
            clipLabel_ = r.removeFromTop (30).withTrimmedBottom (4);
            if (! clipFolded_)
                layoutClip (r);
            contentHeight_ = r.getY() + theme::space::l;
            return;
        }
        trackName_.setBounds (r.removeFromTop (40));
        r.removeFromTop (8);
        // 색 견본: 손가락으로 누르기 좋게 36px. 한 줄에 안 들어가면 두 줄로.
        const auto perRow = r.getWidth() >= 8 * 36 + 7 * 4 ? 8 : 4;
        const auto swW = juce::jmin (44, (r.getWidth() - (perRow - 1) * 4) / perRow);
        for (int i = 0; i < swatches_.size(); i += perRow)
        {
            auto sw = r.removeFromTop (36);
            for (int j = i; j < juce::jmin (i + perRow, swatches_.size()); ++j)
            {
                swatches_[j]->setBounds (sw.removeFromLeft (swW));
                sw.removeFromLeft (4);
            }
            if (i + perRow < swatches_.size())
                r.removeFromTop (4);
        }
        r.removeFromTop (10);
        volume_.setBounds (r.removeFromTop (34).withTrimmedLeft (44));
        pan_.setBounds (r.removeFromTop (34).withTrimmedLeft (44));
        reverb_.setBounds (r.removeFromTop (34).withTrimmedLeft (44));
        delay_.setBounds (r.removeFromTop (34).withTrimmedLeft (44));
        r.removeFromTop (4);
        moreSends_.setBounds (r.removeFromTop (36).withTrimmedLeft (44));

        r.removeFromTop (14);
        clipLabel_ = r.removeFromTop (30).withTrimmedBottom (4);
        if (! clipFolded_)
            layoutClip (r);
        contentHeight_ = r.getY() + theme::space::l;
    }

public:
    /** 섹션 머리 톡 = 접기 ↔ 펴기. */
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown())
            return;
        if (trackLabel_.contains (e.getPosition()))
            setFolded (true, ! trackFolded_);
        else if (clipLabel_.contains (e.getPosition()))
            setFolded (false, ! clipFolded_);
    }

    void setFolded (bool trackSection, bool folded)
    {
        (trackSection ? trackFolded_ : clipFolded_) = folded;
        settings::setFolded (trackSection ? "inspector.track" : "inspector.clip", folded);
        haptics::tick();
        if (auto* view = findParentComponentOfClass<juce::Viewport>())
            fit (*view);
        resized();
        repaint();
    }
    bool sectionFolded (bool trackSection) const { return trackSection ? trackFolded_ : clipFolded_; }

private:
    int contentHeight_ = 0;

    void layoutClip (juce::Rectangle<int>& r)
    {
        clipInfo_ = r.removeFromTop (44);
        transposeLabel_ = r.removeFromTop (22);
        auto row = r.removeFromTop (40);
        const auto bw = (row.getWidth() - 3 * 6) / 4;
        for (auto* b : { &octDown_, &semiDown_, &semiUp_, &octUp_ })
        {
            b->setBounds (row.removeFromLeft (bw));
            row.removeFromLeft (6);
        }
        r.removeFromTop (6);
        extraLabel_ = r.removeFromTop (22);
        auto erow = r.removeFromTop (40);
        for (auto* b : { &extraA_, &extraB_, &extraC_, &extraD_ })
        {
            b->setBounds (erow.removeFromLeft (bw));
            erow.removeFromLeft (6);
        }
        r.removeFromTop (6);
        lengthLabel_ = r.removeFromTop (22);
        auto lrow = r.removeFromTop (40);
        shorter_.setBounds (lrow.removeFromLeft (lrow.getWidth() / 2 - 3));
        lrow.removeFromLeft (6);
        longer_.setBounds (lrow);
    }

    bool trackFolded_ = settings::folded ("inspector.track"), clipFolded_ = settings::folded ("inspector.clip");

public:
    juce::TextEditor& trackNameEditor() { return trackName_; }
    void transposeClip (int semitones)
    {
        // 오디오 클립이면 같은 단추가 게인(-6, -1, +1, +6 dB)
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()))
        {
            const auto delta = semitones == 12 ? 6.0f : semitones == -12 ? -6.0f : (float) semitones;
            session_.undoManager().beginNewTransaction ("Clip gain");
            audio->setGainDB (juce::jlimit (-60.0f, 24.0f, audio->getGainDB() + delta));
            repaint();
            return;
        }

        auto* clip = session_.selectedClip();
        if (clip == nullptr)
            return;

        auto& um = session_.undoManager();
        um.beginNewTransaction ("Transpose");
        for (auto* n : clip->getSequence().getNotes())
            n->setNoteNumber (juce::jlimit (0, 127, n->getNoteNumber() + semitones), &um);
        repaint();
    }

    /** 고른 MIDI 리전의 노트를 격자(1/16)에 맞춘다. 스윙이 50%보다 크면 뒷박을 그만큼 늦춘다 (66% = 셋잇단 느낌). */
    void quantizeClip (double grid = 0.25)
    {
        auto* clip = session_.selectedClip();
        if (clip == nullptr)
            return;
        auto& um = session_.undoManager();
        um.beginNewTransaction ("Quantize region");
        const auto offset = (swing_ - 50) / 50.0 * grid;
        for (auto* n : clip->getSequence().getNotes())
        {
            const auto index = (int) std::round (n->getStartBeat().inBeats() / grid);
            const auto start = index * grid + ((index & 1) != 0 ? offset : 0.0);
            n->setStartAndLength (te::BeatPosition::fromBeats (juce::jmax (0.0, start)), n->getLengthBeats(), &um);
        }
        repaint();
    }
    void cycleSwing()
    {
        const int steps[] = { 50, 54, 58, 62, 66, 70 };
        int i = 0;
        while (i < 5 && steps[i] != swing_)
            ++i;
        swing_ = steps[(i + 1) % 6];
        refreshExtraButtons();
        quantizeClip(); // 바꾼 스윙으로 바로 다시 맞춘다
    }
    int swing() const { return swing_; }
    void velocityClip (int delta)
    {
        auto* clip = session_.selectedClip();
        if (clip == nullptr)
            return;
        auto& um = session_.undoManager();
        um.beginNewTransaction ("Region velocity");
        for (auto* n : clip->getSequence().getNotes())
            n->setVelocity (juce::jlimit (1, 127, n->getVelocity() + delta), &um);
        repaint();
    }
    void pitchAudio (int semitones)
    {
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()))
        {
            session_.setClipPitch (*audio, audio->getPitchChange() + (float) semitones);
            refreshExtraButtons();
        }
    }
    /** 리전 게인: 0 → +3 → +6 → -6 → -3 → 0 dB (리전 하나만 크게·작게, 트랙 페이더와 별개) */
    void cycleGainAudio()
    {
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()))
        {
            session_.undoManager().beginNewTransaction ("Region gain");
            const auto now = juce::roundToInt (audio->getGainDB());
            audio->setGainDB (now == 0 ? 3.0f : now == 3 ? 6.0f : now == 6 ? -6.0f : now == -6 ? -3.0f : 0.0f);
            refreshExtraButtons();
        }
    }
    void reverseAudio()
    {
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()))
        {
            session_.setClipReversed (*audio, ! audio->getIsReversed());
            refreshExtraButtons();
        }
    }
    juce::TextButton& extraButton (int i) { juce::TextButton* b[] = { &extraA_, &extraB_, &extraC_, &extraD_ }; return *b[juce::jlimit (0, 3, i)]; }

private:
    void refreshExtraButtons()
    {
        const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
        auto* audio = dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip());
        const auto set = [] (juce::TextButton& b, const juce::String& t) { if (b.getButtonText() != t) b.setButtonText (t); };
        if (audio != nullptr)
        {
            const auto p = juce::roundToInt (audio->getPitchChange());
            set (extraA_, u8 ("피치 -1"));
            set (extraB_, u8 ("피치 +1") + (p != 0 ? " (" + juce::String (p > 0 ? "+" : "") + juce::String (p) + ")" : juce::String()));
            set (extraC_, audio->getIsReversed() ? u8 ("뒤집힘 ✓") : u8 ("뒤집기"));
            const auto gain = juce::roundToInt (audio->getGainDB());
            set (extraD_, u8 ("게인 ") + (gain > 0 ? "+" : "") + juce::String (gain) + " dB");
        }
        else
        {
            set (extraA_, u8 ("Q 1/16"));
            set (extraB_, u8 ("스윙 ") + juce::String (swing_) + "%");
            set (extraC_, u8 ("세기 -"));
            set (extraD_, u8 ("세기 +"));
        }
        extraD_.setEnabled (true);
    }
    int swing_ = 50;
    juce::TextButton extraA_, extraB_, extraC_, extraD_;
    juce::Rectangle<int> extraLabel_;

    void commitName()
    {
        if (auto* t = session_.selectedTrack())
            session_.setTrackName (*t, trackName_.getText());
    }

    bool isAudioClip() const { return dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()) != nullptr; }

    /** 리전을 한 마디 늘이거나(+1) 줄인다(-1). 마디 길이는 리전 끝이 있는 자리의 박자를 따르고, 적어도 한 마디는 남긴다. */
    void resizeClip (int bars)
    {
        if (auto* clip = session_.selectedAnyClip())
        {
            const auto map = session_.barMap();
            const auto start = session_.clipStartBeat (*clip);
            const auto length = session_.clipLengthBeats (*clip);
            const auto step = map.perBarAt (start + length + (bars > 0 ? 1.0e-6 : -1.0e-6));
            session_.resizeClip (*clip, juce::jmax (map.perBarAt (start), length + bars * step));
        }
        repaint();
    }

    void refresh()
    {
        refreshExtraButtons();
        auto* t = session_.selectedTrack();
        // 버스 트랙을 고르면 센드는 숨긴다 (버스에서 버스로는 보내지 않는다)
        const auto showSends = ! trackFolded_ && t != nullptr && ! session_.busOfTrack (*t).has_value();
        if (showSends != moreSends_.isVisible())
        {
            for (juce::Component* c : { (juce::Component*) &reverb_, (juce::Component*) &delay_, (juce::Component*) &moreSends_ })
                c->setVisible (showSends);
            repaint();
        }
        if (t != nullptr && ! trackName_.hasKeyboardFocus (true))
            trackName_.setText (t->getName(), false);

        if (t != nullptr)
        {
            if (! volume_.isMouseButtonDown())
                volume_.setValue (session_.volumeDb (*t), juce::dontSendNotification);
            if (! pan_.isMouseButtonDown())
                pan_.setValue (session_.pan (*t), juce::dontSendNotification);
            if (! reverb_.isMouseButtonDown())
                reverb_.setValue (std::round (session_.reverbSend (*t) * 100.0f), juce::dontSendNotification);
            if (! delay_.isMouseButtonDown())
                delay_.setValue (std::round (session_.busSend (*t, Session::Bus::delay) * 100.0f), juce::dontSendNotification);
            if (volume_.findColour (juce::Slider::trackColourId) != t->getColour())
                volume_.setColour (juce::Slider::trackColourId, t->getColour());
        }

        auto* clip = session_.selectedAnyClip();
        const auto hasClip = clip != nullptr;
        for (auto* b : { &octDown_, &semiDown_, &semiUp_, &octUp_, &shorter_, &longer_ })
            b->setEnabled (hasClip);

        const auto audio = isAudioClip();
        const char* labels[] = { "-12", "-1", "+1", "+12" };
        const char* gains[] = { "-6", "-1", "+1", "+6" };
        int i = 0;
        for (auto* b : { &octDown_, &semiDown_, &semiUp_, &octUp_ })
        {
            const juce::String text (audio ? gains[i] : labels[i]);
            if (b->getButtonText() != text)
                b->setButtonText (text);
            ++i;
        }

        // 주기적으로 불리므로 보이는 내용이 바뀐 때만 다시 그린다
        juce::String state;
        if (clip != nullptr)
        {
            state << clip->getName() << session_.clipStartBeat (*clip) << session_.clipLengthBeats (*clip);
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                state << midi->getSequence().getNumNotes();
            else if (auto* a = dynamic_cast<te::AudioClipBase*> (clip))
                state << a->getGainDB();
        }
        if (state != lastState_)
        {
            lastState_ = state;
            repaint();
        }
    }

    // 안 보이는 동안에는 고치지 않는다. 보이게 되면 그때 맞춘다
    void refreshIfVisible() { if (ui::isVisibleInTree (*this)) refresh(); }
    void visibilityChanged() override { refreshIfVisible(); }
    void selectionChanged() override { refreshIfVisible(); }
    void editReplaced() override { refreshIfVisible(); }
    void timerCallback() override { refreshIfVisible(); }

    Session& session_;
    juce::TextEditor trackName_;
    juce::OwnedArray<juce::TextButton> swatches_;
    juce::Slider volume_, pan_, reverb_, delay_;
    juce::TextButton moreSends_ { juce::String::fromUTF8 ("버스 센드 · 새 버스…") };
public:
    /** "버스 센드" 를 눌렀을 때 (화면이 센드 시트를 연다). */
    std::function<void()> onShowSends;
    juce::TextButton& moreSendsButton() { return moreSends_; }
private:
    bool firstVolume_ = true, firstPan_ = true, firstReverb_ = true, firstDelay_ = true;

    /** 슬라이더를 잡았다·놓았다를 Session 에 알린다 (오토메이션 쓰기용). 잡을 때의 트랙을 기억해 두고 그 트랙으로 놓는다. */
    enum class Target { volume, pan, reverb, delay };
    ParamRef gestureParams_[4];
    void gesture (Target which, bool begin)
    {
        auto& held = gestureParams_[(int) which];
        if (begin)
        {
            held = nullptr;
            if (auto* t = session_.selectedTrack())
            {
                switch (which)
                {
                    case Target::volume: held = session_.volumeOrPanParam (*t, Session::AutoParam::volume); break;
                    case Target::pan:    held = session_.volumeOrPanParam (*t, Session::AutoParam::pan); break;
                    case Target::reverb: held = session_.busSendParam (*t, Session::Bus::reverb); break;
                    case Target::delay:  held = session_.busSendParam (*t, Session::Bus::delay); break;
                }
            }
            session_.beginParamGesture (held.get());
        }
        else
        {
            session_.endParamGesture (held.get());
            held = nullptr;
        }
    }
public:
    juce::Slider& reverbSlider() { return reverb_; }
    juce::Slider& delaySlider() { return delay_; }
private:
    juce::TextButton octDown_ { "-12" }, semiDown_ { "-1" }, semiUp_ { "+1" }, octUp_ { "+12" };
    juce::TextButton shorter_ { juce::String::fromUTF8 ("- 1마디") }, longer_ { juce::String::fromUTF8 ("+ 1마디") };
    juce::Rectangle<int> trackLabel_, clipLabel_, clipInfo_, transposeLabel_, lengthLabel_;
    juce::String lastState_ = "-";
};

/** 인스펙터를 담는 칸: 낮은 화면(휴대폰)에서는 위아래로 민다 */
class InspectorView : public juce::Viewport
{
public:
    explicit InspectorView (InspectorPanel& p) : panel_ (p)
    {
        setViewedComponent (&panel_, false);
        setScrollBarsShown (true, false);
        setScrollBarThickness (6);
        setScrollOnDragMode (ScrollOnDragMode::all);
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::surface); }
    void resized() override
    {
        panel_.fit (*this);
        juce::Viewport::resized();
    }

private:
    InspectorPanel& panel_;
};

} // namespace pd
