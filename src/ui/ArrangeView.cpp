#include "ArrangeView.h"

namespace pd
{

static juce::String u8 (const char* text) { return juce::String::fromUTF8 (text); }

//==============================================================================
TrackHeader::TrackHeader (Session& s, te::AudioTrack& t) : session_ (s), id_ (t.itemID)
{
    addAndMakeVisible (name_);
    name_.setFont (theme::font (15.0f, true));
    name_.setColour (juce::Label::textColourId, theme::text);
    name_.setInterceptsMouseClicks (false, false);
    name_.setMinimumHorizontalScale (0.7f);
    name_.onTextChange = [this]
    {
        if (auto* tr = track())
            session_.setTrackName (*tr, name_.getText());
    };

    for (auto* b : { &mute_, &solo_ })
    {
        addAndMakeVisible (*b);
        b->setClickingTogglesState (false);
        b->setWantsKeyboardFocus (false);
    }

    mute_.setColour (juce::TextButton::buttonOnColourId, theme::mute);
    mute_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    solo_.setColour (juce::TextButton::buttonOnColourId, theme::solo);
    solo_.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    mute_.setTooltip ("Mute");
    solo_.setTooltip ("Solo");
    mute_.onClick = [this]
    {
        if (auto* tr = track())
            session_.setMute (*tr, ! tr->isMuted (false));
        refresh();
    };
    solo_.onClick = [this]
    {
        if (auto* tr = track())
            session_.setSolo (*tr, ! tr->isSolo (false));
        refresh();
    };

    addAndMakeVisible (volume_);
    volume_.setSliderStyle (juce::Slider::LinearHorizontal);
    volume_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volume_.setRange (-60.0, 6.0, 0.1);
    volume_.setSkewFactorFromMidPoint (-12.0);
    volume_.setDoubleClickReturnValue (true, 0.0);
    volume_.setWantsKeyboardFocus (false);
    volume_.setTextValueSuffix (" dB");
    volume_.setPopupDisplayEnabled (true, true, nullptr);

    auto firstChange = std::make_shared<bool> (true);
    volume_.onDragStart = [firstChange] { *firstChange = true; };
    volume_.onValueChange = [this, firstChange]
    {
        if (auto* tr = track())
            session_.setVolumeDb (*tr, (float) volume_.getValue(), std::exchange (*firstChange, false));
    };
    volume_.onDragEnd = [firstChange] { *firstChange = true; };

    refresh();
}

te::AudioTrack* TrackHeader::track() const
{
    return dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id_));
}

void TrackHeader::refresh()
{
    auto* tr = track();
    if (tr == nullptr)
        return;

    if (! name_.isBeingEdited())
        name_.setText (tr->getName(), juce::dontSendNotification);

    mute_.setToggleState (tr->isMuted (false), juce::dontSendNotification);
    solo_.setToggleState (tr->isSolo (false), juce::dontSendNotification);
    volume_.setColour (juce::Slider::trackColourId, tr->getColour());

    if (! volume_.isMouseButtonDown())
        volume_.setValue (session_.volumeDb (*tr), juce::dontSendNotification);

    repaint();
}

void TrackHeader::setCompact (bool c)
{
    if (c != compact_)
    {
        compact_ = c;
        resized();
    }
}

void TrackHeader::paint (juce::Graphics& g)
{
    auto* tr = track();
    if (tr == nullptr)
    {
        g.fillAll (theme::panel);
        return;
    }

    const auto selected = session_.selectedTrack() == tr;
    g.setColour (selected ? theme::raised : theme::panel);
    g.fillRect (getLocalBounds());

    g.setColour (tr->getColour());
    g.fillRect (0, 0, 5, getHeight());

    if (selected)
    {
        g.setColour (tr->getColour().withAlpha (0.12f));
        g.fillRect (getLocalBounds().withTrimmedLeft (5));
    }

    g.setColour (theme::line);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    if (! compact_ && getHeight() >= 56)
    {
        const auto preset = session_.presetOf (*tr);
        g.setColour (theme::textDim);
        g.setFont (theme::font (12.5f));
        g.drawText (preset ? presetName (*preset) : juce::String ("4OSC"), 14, getHeight() - 30, 52, 20, juce::Justification::centredLeft);
    }
}

void TrackHeader::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (12).reduced (0, 6).withTrimmedRight (8);
    const auto twoRows = getHeight() >= 56;
    const auto buttonSize = juce::jlimit (24, 32, getHeight() / 2 - 6);

    if (twoRows)
    {
        auto top = r.removeFromTop (buttonSize);
        solo_.setBounds (top.removeFromRight (buttonSize));
        top.removeFromRight (4);
        mute_.setBounds (top.removeFromRight (buttonSize));
        top.removeFromRight (4);
        name_.setBounds (top);

        auto bottom = r.removeFromBottom (juce::jmin (24, r.getHeight()));
        volume_.setVisible (! compact_);
        if (! compact_)
            volume_.setBounds (bottom.withTrimmedLeft (56));
    }
    else
    {
        auto row = r.withSizeKeepingCentre (r.getWidth(), buttonSize);
        solo_.setBounds (row.removeFromRight (buttonSize));
        row.removeFromRight (4);
        mute_.setBounds (row.removeFromRight (buttonSize));
        row.removeFromRight (4);
        name_.setBounds (row);
        volume_.setVisible (false);
    }
}

void TrackHeader::pointerUp (const PointerEvent& ev)
{
    auto* tr = track();
    if (tr == nullptr)
        return;

    auto* clip = session_.selectedClip();
    session_.select (tr, clip != nullptr && clip->getTrack() == tr ? clip : nullptr);

    if (ev.clicks >= 2)
        name_.showEditor();
}

void TrackHeader::showMenu()
{
    auto* tr = track();
    if (tr == nullptr)
        return;

    juce::PopupMenu presets;
    const auto current = session_.presetOf (*tr);
    for (int i = 0; i < numPresets; ++i)
    {
        const auto p = (InstrumentPreset) i;
        presets.addItem (presetName (p), true, current && *current == p, [this, p]
        {
            if (auto* t = track())
            {
                session_.undoManager().beginNewTransaction ("Change instrument");
                session_.applyPreset (*t, p);
                refresh();
            }
        });
    }

    juce::PopupMenu m;
    m.addSectionHeader (tr->getName());
    m.addItem (u8 ("이름 바꾸기"), [this] { name_.showEditor(); });
    m.addSubMenu (u8 ("악기 프리셋"), presets);
    m.addSeparator();

    // 삭제하면 이 헤더도 곧 없어지므로 필요한 것만 복사해서 넘긴다.
    m.addItem (u8 ("트랙 삭제"), [&session = session_, id = id_]
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
            session.deleteTrack (*t);
    });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

//==============================================================================
ArrangeView::ArrangeView (Session& s) : session_ (s)
{
    setOpaque (true);
    addAndMakeVisible (addTrack_);
    addTrack_.onClick = [this] { showAddTrackMenu(); };
    addTrack_.setTooltip (u8 ("트랙 추가"));

    session_.addListener (this);
    rebuildHeaders();
    startTimerHz (30);
}

ArrangeView::~ArrangeView()
{
    session_.removeListener (this);
}

void ArrangeView::editReplaced()
{
    scrollBeats_ = 0.0;
    scrollY_ = 0.0;
    mode_ = Mode::none;
    rebuildHeaders();
    repaint();
}

void ArrangeView::rebuildHeaders()
{
    headers_.clear();
    headerIds_.clear();

    for (auto* t : session_.tracks())
    {
        auto* h = headers_.add (new TrackHeader (session_, *t));
        addAndMakeVisible (h);
        headerIds_.add (t->itemID);
    }

    addTrack_.toFront (false);
    layoutHeaders();
}

void ArrangeView::layoutHeaders()
{
    const auto compact = getWidth() < 640;
    headerWidth_ = compact ? 132 : 190;

    for (int i = 0; i < headers_.size(); ++i)
    {
        auto* h = headers_[i];
        h->setCompact (compact);
        const auto top = (int) std::round (trackTop (i));
        h->setBounds (0, top, headerWidth_, (int) trackHeight_);
        h->setVisible (top + (int) trackHeight_ > (int) rulerHeight && top < getHeight());
    }

    // 헤더가 눈금자 위로 올라가지 않게 잘라 낸다.
    for (auto* h : headers_)
        if (h->getY() < (int) rulerHeight)
            h->setBounds (h->getBounds().withTrimmedTop ((int) rulerHeight - h->getY()));

    const auto addTop = (int) trackTop (headers_.size()) + 8;
    addTrack_.setBounds (12, juce::jmax ((int) rulerHeight + 4, addTop), theme::touchTarget, theme::touchTarget);
    addTrack_.setVisible (addTop < getHeight());
}

void ArrangeView::resized()
{
    clampView();
    layoutHeaders();
}

void ArrangeView::clampView()
{
    pixelsPerBeat_ = juce::jlimit (3.0, 200.0, pixelsPerBeat_);
    trackHeight_ = juce::jlimit (40.0, 160.0, trackHeight_);

    const auto visibleBeats = (getWidth() - headerWidth_) / pixelsPerBeat_;
    scrollBeats_ = juce::jlimit (0.0, juce::jmax (0.0, session_.songLengthBeats() + 32.0 - visibleBeats), scrollBeats_);

    const auto contentHeight = headers_.size() * trackHeight_ + 70.0;
    scrollY_ = juce::jlimit (0.0, juce::jmax (0.0, contentHeight - (getHeight() - rulerHeight)), scrollY_);
}

juce::Point<float> ArrangeView::pointFor (double beat, int trackIndex) const
{
    return { beatToX (beat), trackTop (trackIndex) + (float) trackHeight_ * 0.5f };
}

juce::Rectangle<float> ArrangeView::clipBounds (const te::Clip& c, int trackIndex) const
{
    const auto start = session_.clipStartBeat (c);
    const auto len = session_.clipLengthBeats (c);
    return { beatToX (start), trackTop (trackIndex) + 3.0f, (float) (len * pixelsPerBeat_), (float) trackHeight_ - 6.0f };
}

ArrangeView::Hit ArrangeView::hitTest (juce::Point<float> p, PointerKind kind) const
{
    Hit hit;
    if (p.x < lanesLeft() || p.y < rulerHeight)
        return hit;

    const auto allTracks = session_.tracks();
    const auto index = trackIndexAt (p.y);
    if (! juce::isPositiveAndBelow (index, allTracks.size()))
        return hit;

    hit.trackIndex = index;
    hit.track = allTracks[index];

    const auto& clips = hit.track->getClips();
    for (int i = clips.size(); --i >= 0;)
    {
        const auto b = clipBounds (*clips[i], index);
        if (b.contains (p))
        {
            hit.clip = clips[i];
            const auto edge = juce::jmin (PointerInput::grabMargin (kind) + 4.0f, b.getWidth() * 0.3f);
            hit.onRightEdge = p.x > b.getRight() - edge;
            break;
        }
    }

    return hit;
}

//==============================================================================
bool ArrangeView::perform (Action action)
{
    auto* clip = session_.selectedClip();
    const auto allTracks = session_.tracks();

    switch (action)
    {
        case Action::deleteSelection:
            if (clip != nullptr)
                session_.deleteClip (*clip);
            return clip != nullptr;

        case Action::duplicateSelection:
            if (clip != nullptr)
                session_.duplicateClip (*clip);
            return clip != nullptr;

        case Action::nudgeLeft:
        case Action::nudgeRight:
            if (clip != nullptr)
                session_.moveClip (*clip, session_.clipStartBeat (*clip) + (action == Action::nudgeLeft ? -1.0 : 1.0), nullptr);
            return clip != nullptr;

        case Action::nudgeUp:
        case Action::nudgeDown:
        {
            if (clip == nullptr)
                return false;

            const auto index = allTracks.indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            const auto target = index + (action == Action::nudgeUp ? -1 : 1);
            if (juce::isPositiveAndBelow (target, allTracks.size()))
                session_.moveClip (*clip, session_.clipStartBeat (*clip), allTracks[target]);
            return true;
        }

        case Action::zoomIn:
        case Action::zoomOut:
            panZoom ({ lanesLeft() + 40.0f, rulerHeight }, {}, action == Action::zoomIn ? 1.25f : 0.8f, 1.0f);
            return true;

        default:
            return false;
    }
}

//==============================================================================
void ArrangeView::pointerDown (const PointerEvent& ev)
{
    downEvent_ = lastEvent_ = ev;
    moved_ = false;
    mode_ = Mode::none;
    dragClipId_ = {};

    if (ev.pos.x < lanesLeft())
        return;

    if (ev.pos.y < rulerHeight)
    {
        mode_ = Mode::ruler;
        return;
    }

    const auto hit = hitTest (ev.pos, ev.kind);

    if (hit.clip != nullptr)
    {
        session_.select (hit.track, dynamic_cast<te::MidiClip*> (hit.clip));

        if (ev.clicks >= 2)
        {
            mode_ = Mode::done; // 떼는 순간 선택이 풀리지 않게
            if (onOpenEditor != nullptr)
                onOpenEditor();
            return;
        }

        mode_ = hit.onRightEdge ? Mode::resize : Mode::move;
        dragClipId_ = hit.clip->itemID;
        dragOrigStart_ = ghostStart_ = session_.clipStartBeat (*hit.clip);
        dragOrigLength_ = ghostLength_ = session_.clipLengthBeats (*hit.clip);
        dragOrigTrack_ = ghostTrack_ = hit.trackIndex;
        return;
    }

    if (hit.track != nullptr && ev.clicks >= 2)
    {
        const auto start = std::floor (xToBeat (ev.pos.x) / 4.0) * 4.0;
        session_.createClip (*hit.track, start, 4.0);
        mode_ = Mode::done;
        return;
    }

    if (ev.kind == PointerKind::touch)
        mode_ = Mode::touchPending;
}

void ArrangeView::pointerDrag (const PointerEvent& ev)
{
    if (ev.pos.getDistanceFrom (downEvent_.pos) > 6.0f)
        moved_ = true;

    const auto dxBeats = (ev.pos.x - downEvent_.pos.x) / pixelsPerBeat_;
    const auto grid = snapGrid();

    switch (mode_)
    {
        case Mode::ruler:
            repaint();
            break;

        case Mode::touchPending:
            if (! moved_)
                break;
            mode_ = Mode::touchPan;
            [[fallthrough]];

        case Mode::touchPan:
            panZoom (ev.pos, ev.pos - lastEvent_.pos, 1.0f, 1.0f);
            break;

        case Mode::move:
            if (moved_)
            {
                ghostStart_ = juce::jmax (0.0, std::round ((dragOrigStart_ + dxBeats) / grid) * grid);
                ghostTrack_ = juce::jlimit (0, juce::jmax (0, session_.tracks().size() - 1), trackIndexAt (ev.pos.y));
                repaint();
            }
            break;

        case Mode::resize:
            if (moved_)
            {
                ghostLength_ = juce::jmax (1.0, std::round ((dragOrigLength_ + dxBeats) / grid) * grid);
                repaint();
            }
            break;

        case Mode::none:
        case Mode::done:
            break;
    }

    lastEvent_ = ev;
}

void ArrangeView::pointerUp (const PointerEvent& ev)
{
    const auto allTracks = session_.tracks();
    auto* clip = te::findClipForID (session_.edit(), dragClipId_);

    switch (mode_)
    {
        case Mode::ruler:
        {
            const auto a = xToBeat (downEvent_.pos.x);
            const auto b = xToBeat (ev.pos.x);
            if (moved_)
            {
                const auto start = std::floor (juce::jmin (a, b) / 4.0) * 4.0;
                const auto end = juce::jmax (start + 4.0, std::ceil (juce::jmax (a, b) / 4.0) * 4.0);
                session_.setLoopRange (start, end);
                session_.setLoopEnabled (true);
            }
            else
            {
                session_.seek (juce::jmax (0.0, std::round (b)));
            }
            break;
        }

        case Mode::move:
            if (clip != nullptr && moved_ && (ghostStart_ != dragOrigStart_ || ghostTrack_ != dragOrigTrack_))
                session_.moveClip (*clip, ghostStart_, allTracks[ghostTrack_]);
            break;

        case Mode::resize:
            if (clip != nullptr && moved_ && ghostLength_ != dragOrigLength_)
                session_.resizeClip (*clip, ghostLength_);
            break;

        case Mode::touchPending:
        case Mode::none:
        {
            const auto index = trackIndexAt (ev.pos.y);
            if (! moved_ && ev.pos.x >= lanesLeft() && ev.pos.y >= rulerHeight && juce::isPositiveAndBelow (index, allTracks.size()))
                session_.select (allTracks[index], nullptr);
            break;
        }

        case Mode::touchPan:
        case Mode::done:
            break;
    }

    mode_ = Mode::none;
    dragClipId_ = {};
    repaint();
}

void ArrangeView::pointerCancel()
{
    mode_ = Mode::none;
    dragClipId_ = {};
    repaint();
}

void ArrangeView::pointerHover (const PointerEvent& ev)
{
    const auto hit = hitTest (ev.pos, ev.kind);
    setMouseCursor (hit.clip == nullptr ? juce::MouseCursor::NormalCursor
                    : hit.onRightEdge   ? juce::MouseCursor::LeftRightResizeCursor
                                        : juce::MouseCursor::DraggingHandCursor);
}

void ArrangeView::contextRequested (const PointerEvent& ev)
{
    const auto hit = hitTest (ev.pos, ev.kind);
    juce::PopupMenu m;

    if (hit.clip != nullptr)
    {
        auto* midi = dynamic_cast<te::MidiClip*> (hit.clip);
        session_.select (hit.track, midi);
        const auto id = hit.clip->itemID;

        m.addItem (u8 ("에디터에서 열기"), [this] { if (onOpenEditor) onOpenEditor(); });
        m.addItem (u8 ("복제"), [this, id]
        {
            if (auto* c = dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), id)))
                session_.duplicateClip (*c);
        });
        m.addSeparator();
        m.addItem (u8 ("삭제"), [this, id]
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.deleteClip (*c);
        });
    }
    else if (hit.track != nullptr)
    {
        const auto trackId = hit.track->itemID;
        const auto start = std::floor (xToBeat (ev.pos.x) / 4.0) * 4.0;
        session_.select (hit.track, nullptr);

        m.addItem (u8 ("여기에 새 클립"), [this, trackId, start]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId)))
                session_.createClip (*t, start, 4.0);
        });
        m.addItem (u8 ("트랙 메뉴…"), [this, index = hit.trackIndex]
        {
            if (auto* h = headers_[index])
                h->showMenu();
        });
    }
    else
    {
        showAddTrackMenu();
        return;
    }

    m.showMenuAsync (juce::PopupMenu::Options()
                         .withTargetComponent (this)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (ev.pos.toInt()))));
}

void ArrangeView::showAddTrackMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader (u8 ("새 악기 트랙"));
    for (int i = 0; i < numPresets; ++i)
    {
        const auto p = (InstrumentPreset) i;
        m.addItem (presetName (p), [this, p]
        {
            session_.addInstrumentTrack (p);
            rebuildHeaders();
            scrollY_ = 1.0e9; // 새 트랙이 보이게 맨 아래로
            clampView();
            layoutHeaders();
            repaint();
        });
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addTrack_));
}

void ArrangeView::panZoom (juce::Point<float> centre, juce::Point<float> deltaPx, float scaleX, float scaleY)
{
    if (! juce::approximatelyEqual (scaleX, 1.0f))
    {
        const auto anchor = xToBeat (centre.x);
        pixelsPerBeat_ = juce::jlimit (3.0, 200.0, pixelsPerBeat_ * scaleX);
        scrollBeats_ = anchor - (centre.x - lanesLeft()) / pixelsPerBeat_;
    }

    if (! juce::approximatelyEqual (scaleY, 1.0f))
    {
        const auto anchor = (centre.y - rulerHeight + scrollY_) / trackHeight_;
        trackHeight_ = juce::jlimit (40.0, 160.0, trackHeight_ * scaleY);
        scrollY_ = anchor * trackHeight_ - (centre.y - rulerHeight);
    }

    scrollBeats_ -= deltaPx.x / pixelsPerBeat_;
    scrollY_ -= deltaPx.y;
    clampView();
    layoutHeaders();
    repaint();
}

void ArrangeView::timerCallback()
{
    juce::Array<te::EditItemID> ids;
    for (auto* t : session_.tracks())
        ids.add (t->itemID);

    if (ids != headerIds_)
    {
        rebuildHeaders();
        clampView();
        repaint();
    }

    static int tick = 0;
    if (++tick % 4 == 0)
        for (auto* h : headers_)
            h->refresh();

    const auto pos = session_.positionBeats();
    if (! juce::approximatelyEqual (pos, lastPlayhead_))
    {
        lastPlayhead_ = pos;

        // 재생 중에 재생 위치가 화면 밖으로 나가면 한 페이지 넘긴다.
        if (session_.isPlaying() && mode_ == Mode::none)
        {
            const auto x = beatToX (pos);
            if (x > getWidth() - 24.0f || x < lanesLeft())
            {
                scrollBeats_ = juce::jmax (0.0, pos - 2.0);
                clampView();
            }
        }

        repaint();
    }
}

//==============================================================================
void ArrangeView::drawClip (juce::Graphics& g, const te::Clip& c, juce::Rectangle<float> b, juce::Colour colour, bool selected) const
{
    if (b.getRight() < lanesLeft() || b.getX() > (float) getWidth())
        return;

    g.setColour (colour.withAlpha (0.22f));
    g.fillRoundedRectangle (b, 6.0f);

    const auto titleHeight = juce::jmin (18.0f, b.getHeight() * 0.35f);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (b.toNearestInt());
        g.setColour (colour.withAlpha (0.85f));
        g.fillRoundedRectangle (b.withHeight (titleHeight + 6.0f), 6.0f);
        g.fillRect (b.withTop (b.getY() + titleHeight).withHeight (0.0f));

        if (b.getWidth() > 30.0f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.85f));
            g.setFont (theme::font (juce::jmin (12.5f, titleHeight - 3.0f), true));
            g.drawText (c.getName(), b.withHeight (titleHeight).reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
        }

        // 노트 미리보기
        if (auto* midi = dynamic_cast<const te::MidiClip*> (&c))
        {
            const auto& notes = const_cast<te::MidiClip*> (midi)->getSequence().getNotes();
            if (! notes.isEmpty())
            {
                int lo = 127, hi = 0;
                for (auto* n : notes)
                {
                    lo = juce::jmin (lo, n->getNoteNumber());
                    hi = juce::jmax (hi, n->getNoteNumber());
                }

                const auto area = b.withTrimmedTop (titleHeight + 3.0f).reduced (2.0f, 3.0f);
                const auto range = (float) juce::jmax (8, hi - lo + 1);
                const auto rowH = juce::jmax (1.5f, area.getHeight() / range);
                const auto ppb = (float) pixelsPerBeat_;
                g.setColour (colour.brighter (0.4f));

                for (auto* n : notes)
                {
                    const auto x = b.getX() + (float) n->getStartBeat().inBeats() * ppb;
                    const auto w = juce::jmax (1.5f, (float) n->getLengthBeats().inBeats() * ppb - 1.0f);
                    const auto y = area.getBottom() - ((float) (n->getNoteNumber() - lo) + 1.0f) * (area.getHeight() / range);
                    g.fillRect (x, y, w, juce::jmin (rowH, 3.0f));
                }
            }
        }
    }

    g.setColour (selected ? theme::text : colour.withAlpha (0.9f));
    g.drawRoundedRectangle (b.reduced (selected ? 1.0f : 0.5f), 6.0f, selected ? 2.0f : 1.0f);
}

void ArrangeView::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    const auto w = (float) getWidth();
    const auto h = (float) getHeight();
    const auto left = lanesLeft();
    const auto allTracks = session_.tracks();
    auto* selTrack = session_.selectedTrack();
    auto* selClip = session_.selectedClip();

    // 레인
    for (int i = 0; i < allTracks.size(); ++i)
    {
        const auto top = trackTop (i);
        if (top > h || top + trackHeight_ < rulerHeight)
            continue;

        g.setColour (allTracks[i] == selTrack ? theme::raised.withAlpha (0.55f) : (i % 2 == 0 ? theme::background : theme::panel.withAlpha (0.5f)));
        g.fillRect (left, top, w - left, (float) trackHeight_);
        g.setColour (theme::line.withAlpha (0.6f));
        g.fillRect (left, top + (float) trackHeight_ - 1.0f, w - left, 1.0f);
    }

    // 격자
    const auto beatsVisible = pixelsPerBeat_ >= 10.0;
    const auto barStep = pixelsPerBeat_ * 4.0 >= 40.0 ? 1 : (pixelsPerBeat_ * 4.0 >= 20.0 ? 2 : 4);
    for (auto beat = std::floor (scrollBeats_); beatToX (beat) < w; beat += 1.0)
    {
        const auto x = beatToX (beat);
        if (x < left)
            continue;

        const auto isBar = ((int) beat) % 4 == 0;
        if (! isBar && ! beatsVisible)
            continue;

        g.setColour (isBar ? theme::line : theme::line.withAlpha (0.35f));
        g.fillRect (x, rulerHeight, 1.0f, h - rulerHeight);
    }

    // 루프 구간 (레인 위로 은은하게)
    const auto loopX1 = beatToX (session_.loopStartBeat());
    const auto loopX2 = beatToX (session_.loopEndBeat());
    if (session_.loopEnabled())
    {
        g.setColour (theme::accent.withAlpha (0.05f));
        g.fillRect (juce::jmax (left, loopX1), rulerHeight, juce::jmax (0.0f, loopX2 - juce::jmax (left, loopX1)), h - rulerHeight);
    }

    // 클립
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (juce::Rectangle<float> (left, rulerHeight, w - left, h - rulerHeight).toNearestInt());

        for (int i = 0; i < allTracks.size(); ++i)
        {
            const auto top = trackTop (i);
            if (top > h || top + trackHeight_ < rulerHeight)
                continue;

            for (auto* c : allTracks[i]->getClips())
            {
                const auto dragging = c->itemID == dragClipId_ && moved_ && (mode_ == Mode::move || mode_ == Mode::resize);
                auto b = clipBounds (*c, i);
                drawClip (g, *c, b, allTracks[i]->getColour().withMultipliedAlpha (dragging ? 0.35f : 1.0f), c == selClip && ! dragging);
            }
        }

        // 끌고 있는 클립의 새 자리
        if (auto* c = te::findClipForID (session_.edit(), dragClipId_); c != nullptr && moved_ && (mode_ == Mode::move || mode_ == Mode::resize))
        {
            const auto trackIndex = mode_ == Mode::move ? ghostTrack_ : dragOrigTrack_;
            const auto start = mode_ == Mode::move ? ghostStart_ : dragOrigStart_;
            const auto len = mode_ == Mode::resize ? ghostLength_ : dragOrigLength_;
            const juce::Rectangle<float> b (beatToX (start), trackTop (trackIndex) + 3.0f, (float) (len * pixelsPerBeat_), (float) trackHeight_ - 6.0f);
            auto* t = allTracks[trackIndex];
            drawClip (g, *c, b, t != nullptr ? t->getColour() : theme::accent, true);
        }
    }

    // 눈금자
    g.setColour (theme::panel);
    g.fillRect (0.0f, 0.0f, w, rulerHeight);

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (juce::Rectangle<float> (left, 0.0f, w - left, rulerHeight).toNearestInt());

        auto loopA = loopX1, loopB = loopX2;
        if (mode_ == Mode::ruler && moved_)
        {
            const auto a = xToBeat (downEvent_.pos.x), b = xToBeat (lastEvent_.pos.x);
            const auto start = std::floor (juce::jmin (a, b) / 4.0) * 4.0;
            loopA = beatToX (start);
            loopB = beatToX (juce::jmax (start + 4.0, std::ceil (juce::jmax (a, b) / 4.0) * 4.0));
        }

        g.setColour (session_.loopEnabled() || mode_ == Mode::ruler ? theme::accent.withAlpha (0.8f) : theme::lineStrong);
        g.fillRoundedRectangle (juce::Rectangle<float> (loopA, 3.0f, loopB - loopA, 8.0f), 3.0f);

        g.setFont (theme::font (12.0f, true));
        for (int bar = (int) std::floor (scrollBeats_ / 4.0); beatToX (bar * 4.0) < w; ++bar)
        {
            if (bar % barStep != 0)
                continue;

            const auto x = beatToX (bar * 4.0);
            g.setColour (theme::lineStrong);
            g.fillRect (x, rulerHeight - 10.0f, 1.0f, 10.0f);
            g.setColour (theme::textDim);
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, 12.0f, 40.0f, rulerHeight - 12.0f), juce::Justification::centredLeft);
        }

        // 재생 위치
        const auto px = beatToX (session_.positionBeats());
        juce::Path tri;
        tri.addTriangle (px - 6.0f, rulerHeight - 10.0f, px + 6.0f, rulerHeight - 10.0f, px, rulerHeight);
        g.setColour (theme::text);
        g.fillPath (tri);
    }

    g.setColour (theme::line);
    g.fillRect (0.0f, rulerHeight - 1.0f, w, 1.0f);

    const auto px = beatToX (session_.positionBeats());
    if (px >= left)
    {
        g.setColour (theme::text.withAlpha (0.85f));
        g.fillRect (px - 0.5f, rulerHeight, 1.5f, h - rulerHeight);
    }

    // 헤더 칸 바탕 (트랙 아래 빈 곳)
    const auto headersBottom = juce::jmax (rulerHeight, trackTop (allTracks.size()));
    g.setColour (theme::panel);
    g.fillRect (0.0f, headersBottom, left, h - headersBottom);
    g.setColour (theme::line);
    g.fillRect (left - 1.0f, 0.0f, 1.0f, h);

    // 왼쪽 위 칸: 프로젝트 이름
    g.setColour (theme::textDim);
    g.setFont (theme::font (12.5f, true));
    g.drawText (session_.projectName(), juce::Rectangle<float> (12.0f, 0.0f, left - 20.0f, rulerHeight), juce::Justification::centredLeft, true);
}

} // namespace pd
