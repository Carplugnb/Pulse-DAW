#include "MixerView.h"

namespace pd
{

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

    fader_.onDragStart = [f = faderFirst_] { *f = true; };
    fader_.onDragEnd = [f = faderFirst_] { *f = true; };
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
    pan_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    pan_.setRange (-1.0, 1.0, 0.01);
    pan_.setDoubleClickReturnValue (true, 0.0);
    pan_.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    pan_.setWantsKeyboardFocus (false);
    pan_.setPopupDisplayEnabled (true, true, nullptr);
    pan_.onDragStart = [f = panFirst_] { *f = true; };
    pan_.onDragEnd = [f = panFirst_] { *f = true; };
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

    if (! master_)
    {
        for (auto* b : { &mute_, &solo_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }

        mute_.setColour (juce::TextButton::buttonOnColourId, theme::muteOn);
        mute_.setColour (juce::TextButton::textColourOnId, theme::ink);
        solo_.setColour (juce::TextButton::buttonOnColourId, theme::soloOn);
        solo_.setColour (juce::TextButton::textColourOnId, theme::ink);
        mute_.onClick = [this] { if (auto* tr = track()) session_.setMute (*tr, ! tr->isMuted (false)); refresh(); };
        solo_.onClick = [this] { if (auto* tr = track()) session_.setSolo (*tr, ! tr->isSolo (false)); refresh(); };
    }

    addAndMakeVisible (meter_);
    refresh();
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
        fader_.setColour (juce::Slider::trackColourId, tr->getColour());
    }
    else
    {
        return;
    }

    if (! fader_.isMouseButtonDown())
        fader_.setValue (db, juce::dontSendNotification);
    if (! pan_.isMouseButtonDown())
        pan_.setValue (p, juce::dontSendNotification);

    repaint();
}

void ChannelStrip::updateMeter()
{
    if (master_)
        meter_.setLevel (session_.takePeakDb (nullptr));
    else if (auto* tr = track())
        meter_.setLevel (session_.takePeakDb (tr));
}

void ChannelStrip::paint (juce::Graphics& g)
{
    auto* tr = track();
    const auto selected = tr != nullptr && session_.selectedTrack() == tr;

    // 홈페이지 카드: 흰 바탕 + 검은 테두리 + 딱딱한 그림자 (선택되면 분홍 그림자)
    auto card = getLocalBounds().toFloat().reduced (4.0f).withTrimmedRight (4.0f).withTrimmedBottom (4.0f);
    theme::drawCard (g, card, master_ ? theme::blush : theme::white, 12.0f, { 4.0f, 4.0f }, selected ? theme::pink : theme::ink);

    const auto colour = master_ ? theme::ink : (tr != nullptr ? tr->getColour() : theme::lineMid);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (card.reduced (theme::border).toNearestInt());
        g.setColour (colour);
        g.fillRect (card.withHeight (8.0f));
    }
    g.setColour (theme::ink);
    g.fillRect (card.getX(), card.getY() + 8.0f, card.getWidth(), 2.0f);

    g.setColour (theme::ink);
    g.setFont (theme::font (13.0f, true));
    const auto name = master_ ? juce::String ("Master") : (tr != nullptr ? tr->getName() : juce::String());
    g.drawFittedText (name, card.toNearestInt().reduced (6, 0).withTop ((int) card.getBottom() - 26), juce::Justification::centred, 1, 0.7f);
}

void ChannelStrip::resized()
{
    auto r = getLocalBounds().reduced (4).withTrimmedRight (4).withTrimmedBottom (4).reduced (6).withTrimmedTop (10).withTrimmedBottom (24);

    pan_.setBounds (r.removeFromTop (44).withSizeKeepingCentre (44, 44));
    r.removeFromTop (4);

    if (! master_)
    {
        auto buttons = r.removeFromTop (28);
        mute_.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (2, 0));
        solo_.setBounds (buttons.reduced (2, 0));
        r.removeFromTop (6);
    }

    meter_.setBounds (r.removeFromRight (8).withTrimmedBottom (24));
    r.removeFromRight (2);
    fader_.setBounds (r);
}

void ChannelStrip::mouseUp (const juce::MouseEvent&)
{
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
    rebuild();
    startTimerHz (30);
}

MixerView::~MixerView()
{
    session_.removeListener (this);
}

void MixerView::rebuild()
{
    strips_.clear();
    ids_.clear();
    master_.reset();

    for (auto* t : session_.tracks())
    {
        auto* strip = strips_.add (new ChannelStrip (session_, t));
        content_.addAndMakeVisible (strip);
        ids_.add (t->itemID);
    }

    master_ = std::make_unique<ChannelStrip> (session_, nullptr);
    addAndMakeVisible (*master_);
    resized();
}

void MixerView::timerCallback()
{
    juce::Array<te::EditItemID> ids;
    for (auto* t : session_.tracks())
        ids.add (t->itemID);

    if (ids != ids_)
        rebuild();

    if (! isShowing())
        return;

    if (++tick_ % 6 == 0)
    {
        for (auto* s : strips_)
            s->refresh();
        master_->refresh();
    }

    for (auto* s : strips_)
        s->updateMeter();
    master_->updateMeter();
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (theme::blush);
    g.setColour (theme::ink);
    g.fillRect (getWidth() - stripWidth - 10, 10, 2, getHeight() - 20);
}

void MixerView::resized()
{
    auto r = getLocalBounds().reduced (4);
    if (master_ != nullptr)
        master_->setBounds (r.removeFromRight (stripWidth));
    r.removeFromRight (10);

    viewport_.setBounds (r);
    const auto h = juce::jmax (180, r.getHeight() - (viewport_.getScrollBarThickness()));
    content_.setSize (juce::jmax (r.getWidth(), strips_.size() * stripWidth), h);

    for (int i = 0; i < strips_.size(); ++i)
        strips_[i]->setBounds (i * stripWidth, 0, stripWidth, h);
}

} // namespace pd
