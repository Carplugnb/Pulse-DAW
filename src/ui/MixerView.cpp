#include "../engine/PerfLog.h"
#include "MixerView.h"
#include "Components.h"
#include "AppSettings.h"
#include "Haptics.h"
#include "../input/PointerInput.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/mix/PulseComp.h"
#include "../plugins/mix/PulseEq.h"

namespace pd
{

//==============================================================================
void EqTile::refresh (te::AudioTrack* track)
{
    mix::PulseEqProcessor* eq = nullptr;
    auto enabled = false;
    auto others = 0;
    if (track != nullptr)
        for (auto* p : track->pluginList.getPlugins())
        {
            if (auto* e = innerOf<mix::PulseEqProcessor> (p); e != nullptr && eq == nullptr)
            {
                eq = e;
                enabled = p->isEnabled();
            }
            else if (dynamic_cast<te::ExternalPlugin*> (p) != nullptr && ! p->isSynth())
                ++others;
        }
    std::vector<float> now { eq != nullptr ? 1.0f : 0.0f, enabled ? 1.0f : 0.0f, (float) others };
    if (eq != nullptr)
        for (int i = 0; i < mix::PulseEqProcessor::output; ++i)
            now.push_back (eq->get (i));
    if (now == seen_)
        return;
    seen_ = std::move (now);
    has_ = eq != nullptr;
    on_ = enabled;
    others_ = others;
    curve_.fill (0.0f);
    if (eq != nullptr)
        for (int b = 0; b < mix::PulseEqProcessor::bands; ++b)
            if (const auto s = eq->band (b); s.on && ! s.flat())
                for (int i = 0; i < points; ++i)
                    curve_[(size_t) i] += mix::responseDb (s, s.gain, 20.0f * std::pow (1000.0f, (float) i / (points - 1)), eq->rate());
    repaint();
}

void EqTile::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (isMouseButtonDown() ? theme::raisedHi : theme::surfaceLowest);
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (theme::lineStrong);
    g.drawRoundedRectangle (r, 7.0f, 1.0f);
    if (! has_)
    {
        g.setColour (theme::textDim);
        g.setFont (theme::font (11.0f, true));
        g.drawText ("EQ", r, juce::Justification::centred);
        return;
    }
    juce::Path p;
    const auto in = r.reduced (3.0f, 4.0f);
    for (int i = 0; i < points; ++i)
    {
        const juce::Point<float> pt (in.getX() + in.getWidth() * (float) i / (points - 1), in.getCentreY() - in.getHeight() * 0.5f * juce::jlimit (-1.0f, 1.0f, curve_[(size_t) i] / 12.0f));
        if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
    }
    auto fill = p;
    fill.lineTo (in.getRight(), in.getCentreY());
    fill.lineTo (in.getX(), in.getCentreY());
    fill.closeSubPath();
    const auto c = on_ ? theme::primary : theme::textDim;
    g.setColour (c.withAlpha (0.25f));
    g.fillPath (fill);
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void EqTile::mouseDown (const juce::MouseEvent& e)
{
    held_ = false;
    repaint();
    if (e.mods.isPopupMenu())
    {
        held_ = true;
        if (onHold)
            onHold();
        return;
    }
    startTimer (PointerInput::longPressMs);
}
void EqTile::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() > 10)
        stopTimer();
}
void EqTile::mouseUp (const juce::MouseEvent& e)
{
    const auto waiting = isTimerRunning();
    stopTimer();
    repaint();
    if (waiting && ! held_ && getLocalBounds().contains (e.getPosition()) && onTap)
    {
        haptics::tick();
        onTap();
    }
}
void EqTile::timerCallback()
{
    stopTimer();
    held_ = true;
    haptics::heavy();
    if (onHold)
        onHold();
}

//==============================================================================
ChannelStrip::ChannelStrip (Session& s, te::AudioTrack* t)
    : session_ (s), id_ (t != nullptr ? t->itemID : te::EditItemID()), master_ (t == nullptr)
{
    addAndMakeVisible (fader_);
    fader_.setSliderStyle (juce::Slider::LinearVertical);
    fader_.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 20);
    fader_.setRange (-60.0, 6.0, 0.1);
    fader_.setSkewFactorFromMidPoint (-12.0);
    fader_.setDoubleClickReturnValue (true, 0.0);
    fader_.setTextValueSuffix (" dB");
    fader_.setNumDecimalPlacesToDisplay (1);
    fader_.setWantsKeyboardFocus (false);
    fader_.setViewportIgnoreDragFlag (true);
    fader_.setSliderSnapsToMousePosition (false); // 페이더를 끌 때 믹서가 옆으로 밀리지 않게

    // 끌기 시작·끝을 Session 에 알린다 (오토메이션 쓰기 모드에서 재생 중이면 그동안의 움직임이 기록된다)
    fader_.onDragStart = [this] { *faderFirst_ = true; session_.beginParamGesture (volumeParam()); };
    fader_.onDragEnd = [this] { *faderFirst_ = true; session_.endParamGesture (volumeParam()); };
    fader_.onValueChange = [this]
    {
        const auto db = (float) fader_.getValue();
        if (master_)
        {
            if (std::exchange (*faderFirst_, false))
                session_.undoManager().beginNewTransaction ("Master volume");
            if (auto vp = session_.edit().getMasterVolumePlugin())
                vp->setVolumeDb (db);
        }
        else if (auto* tr = track())
        {
            session_.setVolumeDb (*tr, db, std::exchange (*faderFirst_, false));
        }
    };

    addAndMakeVisible (pan_);
    pan_.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    pan_.setViewportIgnoreDragFlag (true);
    pan_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pan_.setRange (-1.0, 1.0, 0.01);
    pan_.setDoubleClickReturnValue (true, 0.0);
    pan_.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    pan_.setWantsKeyboardFocus (false);
    pan_.setPopupDisplayEnabled (true, true, nullptr);
    pan_.onDragStart = [this] { *panFirst_ = true; session_.beginParamGesture (panParam()); };
    pan_.onDragEnd = [this] { *panFirst_ = true; session_.endParamGesture (panParam()); };
    pan_.onValueChange = [this]
    {
        const auto p = (float) pan_.getValue();
        if (master_)
        {
            if (std::exchange (*panFirst_, false))
                session_.undoManager().beginNewTransaction ("Master pan");
            if (auto vp = session_.edit().getMasterVolumePlugin())
                vp->setPan (p);
        }
        else if (auto* tr = track())
        {
            session_.setPan (*tr, p, std::exchange (*panFirst_, false));
        }
    };

    if (master_)
    {
        // 마스터링 도우미: M·S 자리에
        addAndMakeVisible (mastering_);
        mastering_.setWantsKeyboardFocus (false);
        ui::style (mastering_, ui::Variant::secondary);
        mastering_.onClick = [this] { if (onMastering) onMastering(); };
    }
    if (! master_)
    {
        for (auto* b : { &mute_, &solo_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }

        mute_.setColour (juce::TextButton::buttonOnColourId, theme::muteOn);
        mute_.setColour (juce::TextButton::textColourOnId, theme::onMute);
        solo_.setColour (juce::TextButton::buttonOnColourId, theme::soloOn);
        solo_.setColour (juce::TextButton::textColourOnId, theme::onSelected);
        mute_.onClick = [this] { if (auto* tr = track()) session_.setMute (*tr, ! tr->isMuted (false)); refresh(); };
        solo_.onClick = [this] { if (auto* tr = track()) session_.setSolo (*tr, ! tr->isSolo (false)); refresh(); };
    }

    // 센드 (버스 트랙 자신과 마스터에는 없다)
    hasSends_ = ! master_ && t != nullptr && ! t->state.hasProperty ("pdBus");
    if (hasSends_)
        for (int i = 0; i < 2; ++i)
        {
            auto& sl = sends_[i];
            addChildComponent (sl);
            sl.setSliderStyle (juce::Slider::LinearBar);
            sl.setRange (0.0, 100.0, 1.0);
            sl.setWantsKeyboardFocus (false);
            sl.setViewportIgnoreDragFlag (true);
            sl.setSliderSnapsToMousePosition (false);
            sl.setDoubleClickReturnValue (true, 0.0);
            sl.textFromValueFunction = [i] (double v) { return juce::String (i == 0 ? "Rev " : "Dly ") + juce::String (juce::roundToInt (v)); };
            sl.setColour (juce::Slider::trackColourId, (i == 0 ? theme::accent : theme::primary).withAlpha (0.55f));
            sl.setTooltip (juce::String::fromUTF8 (i == 0 ? "리버브로 보내기" : "딜레이로 보내기"));
            sl.onDragStart = [this, i]
            {
                *sendFirst_[i] = true;
                if (auto* tr = track())
                    session_.beginParamGesture (session_.busSendParam (*tr, i == 0 ? Session::Bus::reverb : Session::Bus::delay));
            };
            sl.onDragEnd = [this, i]
            {
                *sendFirst_[i] = true;
                if (auto* tr = track())
                    session_.endParamGesture (session_.busSendParam (*tr, i == 0 ? Session::Bus::reverb : Session::Bus::delay));
            };
            sl.onValueChange = [this, i]
            {
                if (auto* tr = track())
                    session_.setBusSend (*tr, i == 0 ? Session::Bus::reverb : Session::Bus::delay, (float) sends_[i].getValue() / 100.0f,
                                         std::exchange (*sendFirst_[i], false));
            };
        }

    if (! master_)
    {
        addAndMakeVisible (eq_);
        eq_.onTap = [this] { if (auto* tr = track(); tr != nullptr && onOpenEffect) onOpenEffect (*tr, "pulse-eq"); };
        eq_.onHold = [this] { if (auto* tr = track(); tr != nullptr && onEffectMenu) onEffectMenu (*tr, eq_); };
    }
    addAndMakeVisible (meter_);
    refresh();
}

te::AutomatableParameter* ChannelStrip::volumeParam() const
{
    if (master_)
    {
        auto vp = session_.edit().getMasterVolumePlugin();
        return vp != nullptr ? vp->volParam.get() : nullptr;
    }
    auto* tr = track();
    return tr != nullptr ? session_.volumeOrPanParam (*tr, Session::AutoParam::volume) : nullptr;
}

te::AutomatableParameter* ChannelStrip::panParam() const
{
    if (master_)
    {
        auto vp = session_.edit().getMasterVolumePlugin();
        return vp != nullptr ? vp->panParam.get() : nullptr;
    }
    auto* tr = track();
    return tr != nullptr ? session_.volumeOrPanParam (*tr, Session::AutoParam::pan) : nullptr;
}

te::AudioTrack* ChannelStrip::track() const
{
    if (master_)
        return nullptr;

    return dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id_));
}

void ChannelStrip::refresh()
{
    float db = 0.0f, p = 0.0f;
    {
        // TalkBack 이 읽는 이름: "Keys 볼륨" · "Stereo Out 팬"
        const auto name = master_ ? juce::String ("Stereo Out") : (track() != nullptr ? track()->getName() : juce::String());
        if (fader_.getTitle() != name + juce::String::fromUTF8 (" 볼륨"))
        {
            fader_.setTitle (name + juce::String::fromUTF8 (" 볼륨"));
            pan_.setTitle (name + juce::String::fromUTF8 (" 팬"));
            mute_.setTitle (name + juce::String::fromUTF8 (" 음소거"));
            solo_.setTitle (name + juce::String::fromUTF8 (" 솔로"));
            sends_[0].setTitle (name + juce::String::fromUTF8 (" 리버브 보내기"));
            sends_[1].setTitle (name + juce::String::fromUTF8 (" 딜레이 보내기"));
            eq_.setTitle (name + " EQ");
            mastering_.setTitle (juce::String::fromUTF8 ("마스터링 도우미"));
        }
    }

    if (master_)
    {
        if (auto vp = session_.edit().getMasterVolumePlugin())
        {
            db = vp->getVolumeDb();
            p = vp->getPan();
        }
    }
    else if (auto* tr = track())
    {
        db = session_.volumeDb (*tr);
        p = session_.pan (*tr);
        mute_.setToggleState (tr->isMuted (false), juce::dontSendNotification);
        solo_.setToggleState (tr->isSolo (false), juce::dontSendNotification);
        if (fader_.findColour (juce::Slider::trackColourId) != theme::textDim)
            fader_.setColour (juce::Slider::trackColourId, theme::textDim);
    }
    else
    {
        return;
    }

    if (! master_)
        eq_.refresh (track());

    if (hasSends_)
        if (auto* tr = track())
            for (int i = 0; i < 2; ++i)
            {
                const auto v = std::round (session_.busSend (*tr, i == 0 ? Session::Bus::reverb : Session::Bus::delay) * 100.0f);
                if (! sends_[i].isMouseButtonDown() && std::abs (sends_[i].getValue() - v) > 0.5)
                    sends_[i].setValue (v, juce::dontSendNotification);
            }

    // 값이 바뀐 것만 고친다. 그대로면 아무것도 다시 그리지 않는다 (주기적으로 불리므로).
    if (! fader_.isMouseButtonDown() && std::abs (fader_.getValue() - db) > 1.0e-3)
        fader_.setValue (db, juce::dontSendNotification);
    if (! pan_.isMouseButtonDown() && std::abs (pan_.getValue() - p) > 1.0e-4)
        pan_.setValue (p, juce::dontSendNotification);

    auto* t = track();
    const auto state = juce::String (t != nullptr ? t->getName() : juce::String()) + juce::String ((int) (t != nullptr && session_.selectedTrack() == t))
                       + (t != nullptr ? t->getColour().toString() : juce::String());
    if (state != lastState_)
    {
        lastState_ = state;
        // 고른 채널은 바탕이 단추 색(raised)과 같아져 M·S 가 안 보인다: 트랙 헤더처럼 한 단계 밝게
        const auto chosen = t != nullptr && session_.selectedTrack() == t;
        for (auto* b : { &mute_, &solo_ })
            b->setColour (juce::TextButton::buttonColourId, chosen ? theme::raisedHi : theme::raised);
        repaint();
    }
}

void ChannelStrip::updateMeter (te::AudioTrack* known)
{
    if (master_)
        meter_.setLevel (session_.takePeakDb (nullptr));
    else if (auto* tr = known != nullptr && known->itemID == id_ ? known : track())
    {
        meter_.setLevel (session_.takePeakDb (tr));
        // 컴프가 줄이는 양: 미터 옆에 위에서 내려오는 노란 줄
        auto down = 0.0f;
        for (auto* p : tr->pluginList.getPlugins())
            if (auto* c = innerOf<mix::PulseCompProcessor> (p); c != nullptr && p->isEnabled() && c->drawn() > 0)
                down += c->reducedAt (c->drawn() - 1);
        down = down < reduced_ ? down : reduced_ + (down - reduced_) * 0.25f;
        if (std::abs (down - reduced_) > 0.05f)
        {
            reduced_ = std::abs (down) < 0.06f ? 0.0f : down;
            repaint (reductionArea_.expanded (1));
        }
    }
}

void ChannelStrip::setHorizontal (bool h)
{
    if (horizontal_ == h)
        return;
    horizontal_ = h;
    fader_.setSliderStyle (h ? juce::Slider::LinearHorizontal : juce::Slider::LinearVertical);
    fader_.setTextBoxStyle (h ? juce::Slider::TextBoxRight : juce::Slider::TextBoxBelow, false, h ? 64 : 70, 20);
    meter_.setHorizontal (h);
    resized();
    repaint();
}

void ChannelStrip::paint (juce::Graphics& g)
{
    auto* tr = track();
    const auto selected = tr != nullptr && session_.selectedTrack() == tr;

    if (horizontal_)
    {
        // 가로 줄: 왼쪽에 트랙 색 이름표
        auto card = getLocalBounds().toFloat().reduced (4.0f, 3.0f);
        theme::drawCard (g, card, selected ? theme::raised : theme::surface, 5.0f);
        const auto colour = master_ ? theme::textDim : (tr != nullptr ? tr->getColour() : theme::lineMid);
        const auto nameArea = nameArea_.toFloat();
        theme::drawCard (g, nameArea, colour, 3.0f);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.setFont (theme::font (12.5f, true));
        const auto name = master_ ? juce::String ("Stereo Out") : (tr != nullptr ? tr->getName() : juce::String());
        g.drawFittedText (name, nameArea.toNearestInt().reduced (8, 0), juce::Justification::centredLeft, 1, 0.7f);
        if (tr != nullptr && ! master_)
        {
            auto* owner = session_.stackOf (*tr);
            if (owner != nullptr || session_.isStack (*tr))
            {
                g.setColour ((owner != nullptr ? owner : tr)->getColour());
                g.fillRoundedRectangle (card.withWidth (3.0f), 1.5f);
            }
        }
        return;
    }

    // 채널 스트립: 짙은 회색 띠, 아래에 트랙 색 이름표 (선택되면 밝게)
    auto card = getLocalBounds().toFloat().reduced (4.0f).withTrimmedRight (4.0f).withTrimmedBottom (4.0f);
    theme::drawCard (g, card, selected ? theme::raised : theme::surface, 5.0f);
    if (reduced_ < 0.0f && ! reductionArea_.isEmpty())
    {
        g.setColour (theme::yellow);
        g.fillRoundedRectangle (reductionArea_.toFloat().withHeight ((float) reductionArea_.getHeight() * juce::jlimit (0.03f, 1.0f, -reduced_ / 24.0f)), 1.5f);
    }

    const auto colour = master_ ? theme::textDim : (tr != nullptr ? tr->getColour() : theme::lineMid);
    const auto nameArea = card.withTop (card.getBottom() - 24.0f).reduced (3.0f, 2.0f);
    theme::drawCard (g, nameArea, colour, 3.0f);

    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.setFont (theme::font (12.5f, true));
    const auto name = master_ ? juce::String ("Stereo Out") : (tr != nullptr ? tr->getName() : juce::String());
    g.drawFittedText (name, nameArea.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 0.7f);

    // 묶음(트랙 스택): 묶음 트랙과 그 안의 트랙들은 위쪽에 같은 색 띠를 둘러 한 무리로 보인다
    if (tr != nullptr && ! master_)
    {
        auto* owner = session_.stackOf (*tr);
        if (owner != nullptr || session_.isStack (*tr))
        {
            g.setColour ((owner != nullptr ? owner : tr)->getColour());
            g.fillRoundedRectangle (card.withHeight (3.0f), 1.5f);
        }
    }
}

void ChannelStrip::layOutLow()
{
    // 이름표 위: 왼쪽에 팬 · M · S (높으면 EQ 도), 오른쪽에 위에서 아래까지 페이더와 미터, 맨 아래에 값
    auto r = getLocalBounds().reduced (4).withTrimmedRight (4).withTrimmedBottom (4).reduced (6, 5).withTrimmedBottom (23);
    if (master_)
    {
        mastering_.setBounds (r.removeFromTop (34));
        r.removeFromTop (4);
    }
    for (auto& sl : sends_)
        sl.setVisible (false);

    auto above = r.withTrimmedBottom (fader_.getTextBoxHeight());
    auto left = above.removeFromLeft (juce::jlimit (32, 44, r.getWidth() / 2 - 4));
    const auto gutterLeft = left.getWidth() + 2;
    constexpr int gap = 3;
    eq_.setVisible (! master_ && left.getHeight() >= 4 * 36 + 3 * gap);
    // 아주 높아도 단추는 손가락만큼만 (한 칸 44 까지)
    const auto rows = eq_.isVisible() ? 4 : 3;
    const auto each = juce::jmin (44, (left.getHeight() - (rows - 1) * gap) / rows);
    const auto next = [&left, each] { auto row = left.removeFromTop (each); left.removeFromTop (gap); return row; };
    if (master_)
    {
        const auto knob = juce::jmin (44, left.getWidth(), left.getHeight());
        pan_.setBounds (left.withSizeKeepingCentre (knob, knob));
    }
    else
    {
        const auto knob = juce::jmin (left.getWidth(), each);
        pan_.setBounds (next().withSizeKeepingCentre (knob, knob));
        if (eq_.isVisible())
            eq_.setBounds (next());
        mute_.setBounds (next());
        solo_.setBounds (left.withHeight (juce::jmin (each, left.getHeight())));
    }

    meter_.setBounds (above.removeFromRight (8));
    above.removeFromRight (2);
    reductionArea_ = above.removeFromRight (3);
    fader_.setBounds (r);
    fader_.setGutters (gutterLeft, r.getRight() - reductionArea_.getX());
}

void ChannelStrip::resized()
{
    if (horizontal_)
    {
        // 두 줄: [이름표 ……… M S 팬] / [가로 페이더 (폭 전체) 값] + 얇은 미터
        auto r = getLocalBounds().reduced (4, 3).reduced (6, 5);
        auto top = r.removeFromTop (36);
        const auto s = 36;
        pan_.setBounds (top.removeFromRight (s).withSizeKeepingCentre (s, s));
        top.removeFromRight (8);
        if (! master_)
        {
            solo_.setBounds (top.removeFromRight (s));
            top.removeFromRight (8);
            mute_.setBounds (top.removeFromRight (s));
            top.removeFromRight (8);
            eq_.setBounds (top.removeFromRight (s + 8));
            top.removeFromRight (8);
        }
        else
        {
            mastering_.setBounds (top.removeFromRight (96));
            top.removeFromRight (8);
        }
        nameArea_ = top;
        r.removeFromTop (2);
        fader_.setGutters (0, 0);
        meter_.setBounds (r.removeFromBottom (4).withTrimmedRight (64));
        fader_.setBounds (r);
        return;
    }

    {
        // 아래쪽 이름표 (paint 와 같은 자리): 길게 누르면 트랙 메뉴
        const auto card = getLocalBounds().toFloat().reduced (4.0f).withTrimmedRight (4.0f).withTrimmedBottom (4.0f);
        nameArea_ = card.withTop (card.getBottom() - 30.0f).toNearestInt();
    }
    if (isLow())
        return layOutLow();
    fader_.setGutters (0, 0);
    auto r = getLocalBounds().reduced (4).withTrimmedRight (4).withTrimmedBottom (4).reduced (6).withTrimmedTop (10).withTrimmedBottom (24);

    {
        // 팬 옆에 EQ (좁은 채널에는 팬만)
        auto top = r.removeFromTop (44);
        eq_.setVisible (! master_ && getWidth() >= 80);
        if (eq_.isVisible())
        {
            top = top.expanded (3, 0);
            const auto half = (top.getWidth() - 2) / 2;
            eq_.setBounds (top.removeFromRight (half).withSizeKeepingCentre (juce::jmin (48, half), 38));
            top.removeFromRight (2);
        }
        const auto size = juce::jmin (44, top.getWidth());
        pan_.setBounds (top.withSizeKeepingCentre (size, size));
    }
    r.removeFromTop (4);

    // 센드 두 줄: 스트립이 높고 넓을 때만 (좁은 채널·낮은 패널에서는 인스펙터의 센드를 쓴다)
    const auto showSends = hasSends_ && getHeight() >= 330 && getWidth() >= 80;
    for (auto& sl : sends_)
        sl.setVisible (showSends);
    if (showSends)
    {
        for (auto& sl : sends_)
        {
            sl.setBounds (r.removeFromTop (26).reduced (1, 2));
        }
        r.removeFromTop (4);
    }

    if (! master_)
    {
        if (getWidth() < 80)
        {
            // 좁은 채널: M·S를 세로로 쌓는다 (누르기 좋은 크기는 그대로)
            mute_.setBounds (r.removeFromTop (36).reduced (1, 0));
            r.removeFromTop (4);
            solo_.setBounds (r.removeFromTop (36).reduced (1, 0));
        }
        else
        {
            auto buttons = r.removeFromTop (36);
            mute_.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (1, 0));
            solo_.setBounds (buttons.reduced (1, 0));
        }
        r.removeFromTop (6);
    }
    else
    {
        mastering_.setBounds (r.removeFromTop (36).reduced (1, 0));
        r.removeFromTop (6);
    }

    meter_.setBounds (r.removeFromRight (8).withTrimmedBottom (24));
    r.removeFromRight (2);
    reductionArea_ = r.removeFromRight (3).withTrimmedBottom (24);
    fader_.setBounds (r);
}

void ChannelStrip::mouseDown (const juce::MouseEvent& e)
{
    menuShown_ = false;
    downAt_ = e.position;
    if (track() == nullptr || ! nameArea_.contains (e.getPosition()))
        return;
    if (e.mods.isPopupMenu())
    {
        menuShown_ = true;
        if (onTrackMenu)
            onTrackMenu (*track(), *this);
        return;
    }
    startTimer (PointerInput::longPressMs);
}

void ChannelStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (e.position.getDistanceFrom (downAt_) > 10.0f)
        stopTimer();
}

void ChannelStrip::timerCallback()
{
    stopTimer();
    if (auto* tr = track(); tr != nullptr && onTrackMenu != nullptr)
    {
        menuShown_ = true;
        haptics::heavy();
        onTrackMenu (*tr, *this);
    }
}

void ChannelStrip::mouseUp (const juce::MouseEvent&)
{
    stopTimer();
    if (menuShown_)
        return;
    if (auto* tr = track())
    {
        auto* clip = session_.selectedClip();
        session_.select (tr, clip != nullptr && clip->getTrack() == tr ? clip : nullptr);
    }
}

//==============================================================================
MixerView::MixerView (Session& s) : session_ (s)
{
    setOpaque (true);
    addAndMakeVisible (viewport_);
    viewport_.setViewedComponent (&content_, false);
    viewport_.setScrollBarsShown (false, true, false, true);
    viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
    session_.addListener (this);
    narrow_ = settings::folded ("mixerNarrow");
    addAndMakeVisible (narrowButton_);
    narrowButton_.setTooltip (juce::String::fromUTF8 ("채널 좁게 / 넓게"));
    narrowButton_.onClick = [this] { setNarrow (! narrow_); };
    rebuild();
    startTimerHz (30);
}

void MixerView::setNarrow (bool n)
{
    haptics::tick();
    narrow_ = n;
    settings::setFolded ("mixerNarrow", n);
    resized();
    repaint();
}

MixerView::~MixerView()
{
    session_.removeListener (this);
}

juce::Array<te::EditItemID> MixerView::currentBusIds() const
{
    juce::Array<te::EditItemID> ids;
    for (const auto& [which, track] : session_.busTracks())
        ids.add (track->itemID);
    return ids;
}

void MixerView::rebuild()
{
    strips_.clear();
    ids_.clear();
    master_.reset();

    for (auto* t : session_.tracks())
    {
        auto* strip = strips_.add (new ChannelStrip (session_, t));
        strip->onTrackMenu = [this] (te::AudioTrack& tr, juce::Component& target) { if (onTrackMenu) onTrackMenu (tr, target); };
        strip->onOpenEffect = [this] (te::AudioTrack& tr, const juce::String& id) { if (onOpenEffect) onOpenEffect (tr, id); };
        strip->onEffectMenu = [this] (te::AudioTrack& tr, juce::Component& target) { if (onEffectMenu) onEffectMenu (tr, target); };
        content_.addAndMakeVisible (strip);
        ids_.add (t->itemID);
    }

    // 리버브 버스: 리턴 음량을 여기서 만지고, 누르면 플러그인 화면에 버스의 리버브가 뜬다
    buses_.clear();
    busIds_ = currentBusIds();
    for (auto id : busIds_)
        if (auto* b = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
        {
            // 버스 스트립은 트랙 스트립 뒤에 이어서 (버스가 많아도 함께 넘겨 본다), 마스터만 오른쪽에 고정
            auto* strip = buses_.add (new ChannelStrip (session_, b));
            strip->onTrackMenu = [this] (te::AudioTrack& tr, juce::Component& target) { if (onTrackMenu) onTrackMenu (tr, target); };
        strip->onOpenEffect = [this] (te::AudioTrack& tr, const juce::String& id) { if (onOpenEffect) onOpenEffect (tr, id); };
        strip->onEffectMenu = [this] (te::AudioTrack& tr, juce::Component& target) { if (onEffectMenu) onEffectMenu (tr, target); };
            content_.addAndMakeVisible (strip);
        }

    master_ = std::make_unique<ChannelStrip> (session_, nullptr);
    master_->onMastering = [this] { if (onMastering) onMastering(); };
    addAndMakeVisible (*master_);
    resized();
}

void MixerView::syncStrips()
{
    if (! ui::isVisibleInTree (*this))
        return;
    juce::Array<te::EditItemID> ids;
    for (auto* t : session_.tracks())
        ids.add (t->itemID);

    if (ids != ids_ || currentBusIds() != busIds_)
        rebuild();
}

void MixerView::refreshStrips()
{
    if (! ui::isVisibleInTree (*this))
        return;
    for (auto* s : strips_)
        s->refresh();
    master_->refresh();
    for (auto* b : buses_)
        b->refresh();
}

void MixerView::timerCallback()
{
    if (! ui::isVisibleInTree (*this))
        return;
    if (tick_ % 3 == 0) // 초마다 10번이면 충분하다
        syncStrips();
    if (! isShowing())
        return;

    if (++tick_ % 6 == 0)
        refreshStrips();

    // 트랙 포인터를 한 번에 받아 넘긴다 (채널마다 ID 로 곡 전체를 뒤지지 않게)
    const auto tracks = session_.tracks();
    for (int i = 0; i < strips_.size(); ++i)
        strips_[i]->updateMeter (tracks[i]);
    master_->updateMeter();
    for (auto* b : buses_)
        b->updateMeter();
}

void MixerView::paint (juce::Graphics& g)
{
    PD_PERF ("mixer.paint");
    g.fillAll (theme::background);
    if (rows_)
        return;
    g.setColour (theme::separator);
    g.fillRect (getWidth() - (master_ != nullptr ? master_->getWidth() : stripWidth()) - 4 - gapWidth / 2, narrowButton_.getBottom() + 6, 1, getHeight() - narrowButton_.getBottom() - 12);
}

void MixerView::resized()
{
    auto r = getLocalBounds().reduced (4);

    // 폰 세로처럼 좁으면: 채널을 가로 줄로 위에서 아래로, 마스터는 맨 아래에 고정.
    // 눕힌 작은 폰처럼 낮기까지 하면 줄은 하나밖에 안 보인다: 그때는 낮은 채널을 옆으로 세운다 (네 개쯤 보인다)
    rows_ = getWidth() < (r.getHeight() < ChannelStrip::lowBelow ? 440 : 600);
    for (auto* s : strips_)
        s->setHorizontal (rows_);
    if (master_ != nullptr)
        master_->setHorizontal (rows_);
    for (auto* b : buses_)
        b->setHorizontal (rows_);
    narrowButton_.setVisible (! rows_);
    if (rows_)
    {
        viewport_.setScrollBarsShown (true, false, true, false);
        const auto rh = ChannelStrip::rowHeight();
        if (master_ != nullptr)
            master_->setBounds (r.removeFromBottom (rh));
        viewport_.setBounds (r);
        const auto count = strips_.size() + buses_.size();
        content_.setSize (r.getWidth() - (count * rh > r.getHeight() ? viewport_.getScrollBarThickness() : 0),
                          juce::jmax (r.getHeight(), count * rh));
        for (int i = 0; i < strips_.size(); ++i)
            strips_[i]->setBounds (0, i * rh, content_.getWidth(), rh);
        for (int i = 0; i < buses_.size(); ++i)
            buses_[i]->setBounds (0, (strips_.size() + i) * rh, content_.getWidth(), rh);
        return;
    }
    viewport_.setScrollBarsShown (false, true, false, true);
    const auto h = juce::jmax (150, r.getHeight() - viewport_.getScrollBarThickness());
    const auto low = h < ChannelStrip::lowBelow;
    const auto wide = low ? ChannelStrip::lowWidth (false) : stripWidth(), cw = low ? ChannelStrip::lowWidth (narrow_) : channelWidth();
    if (master_ != nullptr)
        master_->setBounds (r.removeFromRight (wide));
    // 채널과 마스터 사이: 맨 위에 좁게·넓게 꺾쇠
    auto gap = r.removeFromRight (gapWidth);
    narrowButton_.setIcon (narrow_ ? icons::Kind::chevronRight : icons::Kind::chevronLeft);
    narrowButton_.setBounds (gap.removeFromTop (gapWidth).reduced (1));

    viewport_.setBounds (r);
    const auto busGap = buses_.isEmpty() ? 0 : 10; // 트랙과 버스 사이 틈
    content_.setSize (juce::jmax (r.getWidth(), strips_.size() * cw + busGap + buses_.size() * wide), h);

    for (int i = 0; i < strips_.size(); ++i)
        strips_[i]->setBounds (i * cw, 0, cw, h);
    for (int i = 0; i < buses_.size(); ++i)
        buses_[i]->setBounds (strips_.size() * cw + busGap + i * wide, 0, wide, h);
}

} // namespace pd
