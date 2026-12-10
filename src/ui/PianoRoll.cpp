#include "PianoRoll.h"

namespace pd
{

namespace colours
{
    const juce::Colour background { 0xff141216 };
    const juce::Colour blackRow   { 0xff0f0e11 };
    const juce::Colour gridFine   { 0xff1d1a20 };
    const juce::Colour gridBeat   { 0xff2a262e };
    const juce::Colour gridBar    { 0xff4a4450 };
    const juce::Colour note       { 0xffe9e4e8 };
    const juce::Colour noteSel    { 0xfff4eef6 };
    const juce::Colour playhead   { 0xfff1055a };
    const juce::Colour keyWhite   { 0xffd9dce3 };
    const juce::Colour keyBlack   { 0xff2a2d35 };
}

static bool isBlackKey (int pitch)
{
    switch (pitch % 12)
    {
        case 1: case 3: case 6: case 8: case 10: return true;
        default: return false;
    }
}

static double startOf (const te::MidiNote& n)  { return n.getStartBeat().inBeats(); }
static double lengthOf (const te::MidiNote& n) { return n.getLengthBeats().inBeats(); }

PianoRoll::PianoRoll (Session& s) : session_ (s)
{
    setOpaque (true);
    setWantsKeyboardFocus (false);
    session_.addListener (this);
    startTimerHz (30);
    selectionChanged();
}

PianoRoll::~PianoRoll()
{
    session_.removeListener (this);
}

te::MidiList* PianoRoll::list() const
{
    auto* clip = session_.selectedClip();
    return clip != nullptr ? &clip->getSequence() : nullptr;
}

const juce::Array<te::MidiNote*>& PianoRoll::noteArray() const
{
    static const juce::Array<te::MidiNote*> none;
    auto* l = list();
    return l != nullptr ? l->getNotes() : none;
}

double PianoRoll::clipLength() const
{
    auto* clip = session_.selectedClip();
    return clip != nullptr ? session_.clipLengthBeats (*clip) : 16.0;
}

double PianoRoll::localPlayhead() const
{
    auto* clip = session_.selectedClip();
    return session_.positionBeats() - (clip != nullptr ? session_.clipStartBeat (*clip) : 0.0);
}

void PianoRoll::selectionChanged()
{
    auto* clip = session_.selectedClip();
    const auto id = clip != nullptr ? clip->itemID : te::EditItemID();

    if (id != shownClip_)
    {
        shownClip_ = id;
        stopPreview();
        selection_.clear();
        hovered_ = nullptr;
        mode_ = Mode::none;
        dragOriginal_.clear();
        dragNote_ = nullptr;
        scrollBeats_ = 0.0;
        scrollToNotes();
    }

    repaint();
}

/** 클립을 열 때 노트가 있는 음역이 화면 가운데 오게 한다. */
void PianoRoll::scrollToNotes()
{
    const auto& notes = noteArray();
    if (notes.isEmpty() || getHeight() <= 0)
    {
        topPitch_ = 74.0;
        clampView();
        return;
    }

    int lo = 127, hi = 0;
    for (auto* n : notes)
    {
        lo = juce::jmin (lo, n->getNoteNumber());
        hi = juce::jmax (hi, n->getNoteNumber());
    }

    const auto visibleRows = getHeight() / rowHeight_;
    topPitch_ = (lo + hi) * 0.5 + visibleRows * 0.5;
    clampView();
}

//==============================================================================
juce::Rectangle<float> PianoRoll::noteBounds (const te::MidiNote& n) const
{
    return { beatToX (startOf (n)), pitchToY (n.getNoteNumber()), (float) (lengthOf (n) * pixelsPerBeat_), (float) rowHeight_ };
}

te::MidiNote* PianoRoll::noteAt (juce::Point<float> p) const
{
    if (p.x < keyWidth)
        return nullptr;

    const auto& notes = noteArray();
    for (int i = notes.size(); --i >= 0;)
        if (noteBounds (*notes.getUnchecked (i)).contains (p))
            return notes.getUnchecked (i);

    return nullptr;
}

bool PianoRoll::exists (const te::MidiNote* note) const
{
    return note != nullptr && noteArray().contains (const_cast<te::MidiNote*> (note));
}

void PianoRoll::pruneSelection()
{
    for (auto it = selection_.begin(); it != selection_.end();)
        it = exists (*it) ? std::next (it) : selection_.erase (it);

    if (! exists (hovered_))
        hovered_ = nullptr;
}

void PianoRoll::clampView()
{
    pixelsPerBeat_ = juce::jlimit (12.0, 480.0, pixelsPerBeat_);
    rowHeight_ = juce::jlimit (8.0, 48.0, rowHeight_);

    const auto visibleBeats = (getWidth() - keyWidth) / pixelsPerBeat_;
    scrollBeats_ = juce::jlimit (0.0, juce::jmax (0.0, clipLength() + 4.0 - visibleBeats), scrollBeats_);

    const auto minTop = juce::jmin (127.0, getHeight() / rowHeight_ - 1.0);
    topPitch_ = juce::jlimit (minTop, 127.0, topPitch_);
}

void PianoRoll::resized()
{
    if (! sizedOnce_ && getHeight() > 0)
    {
        sizedOnce_ = true;
        scrollToNotes();
    }

    clampView();
}

void PianoRoll::setHovered (te::MidiNote* note)
{
    if (hovered_ != note)
    {
        hovered_ = note;
        repaint();
    }
}

void PianoRoll::startPreview (int pitch)
{
    if (pitch == previewPitch_)
        return;

    stopPreview();
    previewPitch_ = pitch;
    session_.previewNoteOn (pitch);
}

void PianoRoll::stopPreview()
{
    if (previewPitch_ >= 0)
        session_.previewNoteOff (previewPitch_);

    previewPitch_ = -1;
}

te::MidiNote* PianoRoll::addNote (int pitch, double start, double length)
{
    auto* l = list();
    if (l == nullptr)
        return nullptr;

    auto& um = session_.undoManager();
    um.beginNewTransaction ("Add note");

    auto* note = l->addNote (pitch, beatPos (juce::jmax (0.0, start)), beatLen (juce::jmax (grid_, length)),
                                           100, 0, &um);
    selection_.clear();
    if (note != nullptr)
        selection_.insert (note);

    repaint();
    return note;
}

void PianoRoll::deleteNotes (const std::set<te::MidiNote*>& toDelete)
{
    if (toDelete.empty())
        return;

    auto& um = session_.undoManager();
    um.beginNewTransaction ("Delete notes");

    for (auto* note : toDelete)
        if (auto* l = list(); l != nullptr && exists (note))
            l->removeNote (*note, &um);

    pruneSelection();
    repaint();
}

void PianoRoll::nudge (double beats, int semitones)
{
    pruneSelection();
    if (selection_.empty())
        return;

    auto& um = session_.undoManager();
    um.beginNewTransaction ("Nudge notes");

    for (auto* n : selection_)
    {
        n->setStartAndLength (beatPos (juce::jmax (0.0, startOf (*n) + beats)), n->getLengthBeats(), &um);
        n->setNoteNumber (juce::jlimit (0, 127, n->getNoteNumber() + semitones), &um);
    }

    repaint();
}

//==============================================================================
bool PianoRoll::perform (Action action)
{
    auto& um = session_.undoManager();

    switch (action)
    {
        case Action::undo:
        case Action::redo:
        {
            const auto ok = action == Action::undo ? um.undo() : um.redo();
            // 되돌리면 노트 객체가 새로 만들어질 수 있어서 선택은 비운다.
            selection_.clear();
            hovered_ = nullptr;
            repaint();
            return ok;
        }

        case Action::deleteSelection:
            deleteNotes (std::set<te::MidiNote*> (selection_));
            return true;

        case Action::duplicateSelection:
        {
            pruneSelection();
            if (selection_.empty())
                return true;

            double first = 1.0e9, last = 0.0;
            for (auto* n : selection_)
            {
                first = juce::jmin (first, startOf (*n));
                last = juce::jmax (last, startOf (*n) + lengthOf (*n));
            }

            // 박 단위로 올림해서 붙여야 반복 패턴이 어긋나지 않는다.
            const auto span = juce::jmax (grid_, std::ceil ((last - first) / grid_ - 1.0e-9) * grid_);
            um.beginNewTransaction ("Duplicate notes");

            std::set<te::MidiNote*> copies;
            for (auto* n : selection_)
                if (auto* copy = list()->addNote (n->getNoteNumber(), beatPos (startOf (*n) + span), n->getLengthBeats(),
                                                           n->getVelocity(), n->getColour(), &um))
                    copies.insert (copy);

            selection_ = copies;
            repaint();
            return true;
        }

        case Action::selectAll:
            selection_.clear();
            for (auto* n : noteArray())
                selection_.insert (n);
            repaint();
            return true;

        case Action::zoomIn:
        case Action::zoomOut:
            panZoom (getLocalBounds().toFloat().getCentre(), {}, action == Action::zoomIn ? 1.25f : 0.8f, 1.0f);
            return true;

        case Action::nudgeLeft:   nudge (-grid_, 0); return true;
        case Action::nudgeRight:  nudge (grid_, 0);  return true;
        case Action::nudgeUp:     nudge (0.0, 1);    return true;
        case Action::nudgeDown:   nudge (0.0, -1);   return true;
        case Action::octaveUp:    nudge (0.0, 12);   return true;
        case Action::octaveDown:  nudge (0.0, -12);  return true;

        default:
            break;
    }

    return false;
}

//==============================================================================
void PianoRoll::pointerDown (const PointerEvent& ev)
{
    downEvent_ = lastEvent_ = ev;
    movedBeyondSlop_ = false;
    dragEdited_ = false;
    dragOriginal_.clear();
    dragNote_ = nullptr;
    mode_ = Mode::none;
    pruneSelection();

    if (ev.pos.x >= keyWidth && list() == nullptr)
        return; // 열린 클립이 없으면 건반만 동작

    if (ev.pos.x < keyWidth)
    {
        mode_ = Mode::audition;
        startPreview (yToPitch (ev.pos.y));
        return;
    }

    auto* hit = noteAt (ev.pos);

    if (hit != nullptr)
    {
        if (ev.mods.isCommandDown() || ev.mods.isShiftDown())
        {
            if (selection_.erase (hit) == 0)
                selection_.insert (hit);
        }
        else if (selection_.count (hit) == 0)
        {
            selection_ = { hit };
        }

        repaint();

        if (selection_.count (hit) == 0)
            return;

        const auto bounds = noteBounds (*hit);
        const auto edge = juce::jmin (PointerInput::grabMargin (ev.kind), bounds.getWidth() * 0.4f);
        mode_ = ev.pos.x > bounds.getRight() - edge ? Mode::resize : Mode::move;
    }
    else if (ev.kind == PointerKind::touch)
    {
        // 터치는 탭인지 화면 이동인지 손가락이 움직이는 걸 보고 정한다.
        mode_ = Mode::touchPending;
        return;
    }
    else
    {
        // 마우스·펜: 누른 자리에 바로 그리고, 끌면 길이가 정해진다.
        hit = addNote (yToPitch (ev.pos.y), std::floor (xToBeat (ev.pos.x) / grid_) * grid_, lastLength_);
        if (hit == nullptr)
            return;

        dragEdited_ = true;
        mode_ = Mode::resize;
    }

    dragNote_ = hit;
    for (auto* n : selection_)
        dragOriginal_.push_back ({ n, n->getNoteNumber(), startOf (*n), lengthOf (*n) });

    startPreview (hit->getNoteNumber());
}

void PianoRoll::pointerDrag (const PointerEvent& ev)
{
    if (ev.pos.getDistanceFrom (downEvent_.pos) > 6.0f)
        movedBeyondSlop_ = true;

    switch (mode_)
    {
        case Mode::audition:
            startPreview (yToPitch (ev.pos.y));
            break;

        case Mode::touchPending:
            if (! movedBeyondSlop_)
                break;
            mode_ = Mode::touchPan;
            [[fallthrough]];

        case Mode::touchPan:
            panZoom (ev.pos, ev.pos - lastEvent_.pos, 1.0f, 1.0f);
            break;

        case Mode::move:
        case Mode::resize:
        {
            if (! movedBeyondSlop_ || dragOriginal_.empty())
                break;

            auto deltaBeats = snap ((ev.pos.x - downEvent_.pos.x) / pixelsPerBeat_);
            auto deltaPitch = yToPitch (ev.pos.y) - yToPitch (downEvent_.pos.y);
            const auto resizing = mode_ == Mode::resize;

            if (! resizing)
            {
                for (const auto& o : dragOriginal_)
                {
                    deltaBeats = juce::jmax (deltaBeats, -o.start);
                    deltaPitch = juce::jlimit (-o.pitch, 127 - o.pitch, deltaPitch);
                }
            }

            auto& um = session_.undoManager();
            if (! dragEdited_)
            {
                um.beginNewTransaction (resizing ? "Resize notes" : "Move notes");
                dragEdited_ = true;
            }

            for (const auto& o : dragOriginal_)
            {
                if (resizing)
                {
                    o.note->setStartAndLength (beatPos (o.start), beatLen (juce::jmax (grid_, o.length + deltaBeats)), &um);
                }
                else
                {
                    o.note->setStartAndLength (beatPos (o.start + deltaBeats), beatLen (o.length), &um);
                    o.note->setNoteNumber (o.pitch + deltaPitch, &um);
                }
            }

            if (! resizing && dragNote_ != nullptr)
                startPreview (dragNote_->getNoteNumber());

            repaint();
            break;
        }

        case Mode::none:
            break;
    }

    lastEvent_ = ev;
}

void PianoRoll::pointerUp (const PointerEvent& ev)
{
    if (mode_ == Mode::touchPending && list() != nullptr)
    {
        const auto pitch = yToPitch (ev.pos.y);
        addNote (pitch, std::floor (xToBeat (ev.pos.x) / grid_) * grid_, lastLength_);
        startPreview (pitch);

        juce::Component::SafePointer<PianoRoll> safe (this);
        juce::Timer::callAfterDelay (160, [safe]
        {
            if (safe != nullptr && safe->mode_ == Mode::none)
                safe->stopPreview();
        });
    }
    else
    {
        if (mode_ == Mode::resize && dragNote_ != nullptr)
            lastLength_ = lengthOf (*dragNote_);

        stopPreview();
    }

    dragOriginal_.clear();
    dragNote_ = nullptr;
    mode_ = Mode::none;
}

void PianoRoll::pointerCancel()
{
    // 두 번째 손가락이나 길게 누르기로 드래그가 취소되면 원래 자리로 돌려놓는다.
    if (dragEdited_ && (mode_ == Mode::move || mode_ == Mode::resize))
    {
        auto& um = session_.undoManager();
        for (const auto& o : dragOriginal_)
        {
            o.note->setStartAndLength (beatPos (o.start), beatLen (o.length), &um);
            o.note->setNoteNumber (o.pitch, &um);
        }
    }

    dragEdited_ = false;
    dragOriginal_.clear();
    dragNote_ = nullptr;
    stopPreview();
    mode_ = Mode::none;
    repaint();
}

void PianoRoll::pointerHover (const PointerEvent& ev)
{
    if (auto* n = noteAt (ev.pos))
    {
        const auto bounds = noteBounds (*n);
        const auto edge = juce::jmin (PointerInput::grabMargin (ev.kind), bounds.getWidth() * 0.4f);
        setMouseCursor (ev.pos.x > bounds.getRight() - edge ? juce::MouseCursor::LeftRightResizeCursor
                                                            : juce::MouseCursor::DraggingHandCursor);
        setHovered (n);
    }
    else
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        setHovered (nullptr);
    }
}

void PianoRoll::contextRequested (const PointerEvent& ev)
{
    // 지금은 PC DAW 관례대로 바로 삭제. 나중에 여기서 컨텍스트 메뉴를 띄운다.
    if (auto* n = noteAt (ev.pos))
        deleteNotes ({ n });
}

void PianoRoll::panZoom (juce::Point<float> centre, juce::Point<float> deltaPx, float scaleX, float scaleY)
{
    if (! juce::approximatelyEqual (scaleX, 1.0f))
    {
        const auto anchor = xToBeat (centre.x);
        pixelsPerBeat_ = juce::jlimit (12.0, 480.0, pixelsPerBeat_ * scaleX);
        scrollBeats_ = anchor - (centre.x - keyWidth) / pixelsPerBeat_;
    }

    if (! juce::approximatelyEqual (scaleY, 1.0f))
    {
        const auto anchor = topPitch_ - centre.y / rowHeight_;
        rowHeight_ = juce::jlimit (8.0, 48.0, rowHeight_ * scaleY);
        topPitch_ = anchor + centre.y / rowHeight_;
    }

    scrollBeats_ -= deltaPx.x / pixelsPerBeat_;
    topPitch_ += deltaPx.y / rowHeight_;
    clampView();
    repaint();
}

void PianoRoll::timerCallback()
{
    const auto pos = localPlayhead();
    if (! juce::approximatelyEqual (pos, lastPlayhead_))
    {
        lastPlayhead_ = pos;
        repaint();
    }
}

//==============================================================================
void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    const auto w = (float) getWidth();
    const auto h = (float) getHeight();
    const auto rowH = (float) rowHeight_;
    const auto lowPitch = yToPitch (h);
    const auto highPitch = yToPitch (0.0f);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (juce::Rectangle<float> (keyWidth, 0.0f, w - keyWidth, h).toNearestInt());

        for (int p = lowPitch; p <= highPitch; ++p)
        {
            const auto y = pitchToY (p);
            if (isBlackKey (p))
            {
                g.setColour (colours::blackRow);
                g.fillRect (keyWidth, y, w - keyWidth, rowH);
            }
            if (p % 12 == 0)
            {
                g.setColour (colours::gridBeat);
                g.fillRect (keyWidth, y + rowH - 1.0f, w - keyWidth, 1.0f);
            }
        }

        const auto showFine = pixelsPerBeat_ * grid_ >= 10.0;
        const auto step = showFine ? grid_ : 1.0;
        for (auto beat = std::floor (scrollBeats_); beatToX (beat) < w; beat += step)
        {
            const auto isBeat = std::abs (beat - std::round (beat)) < 1.0e-6;
            const auto isBar = isBeat && ((int) std::round (beat)) % 4 == 0;
            g.setColour (isBar ? colours::gridBar : isBeat ? colours::gridBeat : colours::gridFine);
            g.fillRect (beatToX (beat), 0.0f, 1.0f, h);
        }

        // 마디 번호
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        for (int bar = (int) std::floor (scrollBeats_ / 4.0); beatToX (bar * 4.0) < w; ++bar)
        {
            if (pixelsPerBeat_ * 4.0 < 36.0 && bar % 2 != 0)
                continue;
            g.setColour (colours::gridBar.brighter (0.4f));
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (beatToX (bar * 4.0) + 4.0f, 2.0f, 40.0f, 16.0f),
                        juce::Justification::centredLeft);
        }

        // 루프 바깥은 어둡게
        const auto loopEndX = beatToX (clipLength());
        if (loopEndX < w)
        {
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRect (loopEndX, 0.0f, w - loopEndX, h);
        }

        auto noteColour = colours::note;
        if (auto* clip = session_.selectedClip())
            if (auto* t = clip->getTrack())
                noteColour = t->getColour();

        for (auto* n : noteArray())
        {
            const auto b = noteBounds (*n).reduced (0.5f);
            if (b.getRight() < keyWidth || b.getX() > w || b.getBottom() < 0.0f || b.getY() > h)
                continue;

            auto c = selection_.count (n) > 0 ? colours::noteSel : noteColour;
            c = c.withMultipliedBrightness (0.6f + 0.4f * (float) n->getVelocity() / 127.0f);
            if (n == hovered_)
                c = c.brighter (0.25f);

            g.setColour (c);
            g.fillRoundedRectangle (b, 3.0f);
            g.setColour (c.darker (0.6f));
            g.drawRoundedRectangle (b, 3.0f, 1.0f);
        }

        g.setColour (colours::playhead);
        g.fillRect (beatToX (localPlayhead()) - 1.0f, 0.0f, 2.0f, h);
    }

    // 왼쪽 건반
    g.setColour (colours::keyWhite);
    g.fillRect (0.0f, 0.0f, keyWidth, h);
    g.setFont (juce::FontOptions (juce::jmin (13.0f, rowH - 2.0f)));

    for (int p = lowPitch; p <= highPitch; ++p)
    {
        const auto y = pitchToY (p);
        if (isBlackKey (p))
        {
            g.setColour (colours::keyBlack);
            g.fillRect (0.0f, y, keyWidth * 0.62f, rowH);
        }
        else
        {
            g.setColour (colours::keyBlack.withAlpha (0.25f));
            g.fillRect (0.0f, y + rowH - 1.0f, keyWidth, 1.0f);
        }

        if (p == previewPitch_)
        {
            g.setColour (colours::note.withAlpha (0.6f));
            g.fillRect (0.0f, y, keyWidth, rowH);
        }

        if (p % 12 == 0 && rowH >= 11.0f)
        {
            g.setColour (colours::keyBlack);
            g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 3),
                        juce::Rectangle<float> (0.0f, y, keyWidth - 4.0f, rowH), juce::Justification::centredRight);
        }
    }

    g.setColour (colours::gridBar);
    g.fillRect (keyWidth - 1.0f, 0.0f, 1.0f, h);

    if (list() == nullptr)
    {
        g.setColour (juce::Colour (0xff948b9b));
        g.setFont (juce::FontOptions (15.0f));
        g.drawFittedText (juce::String::fromUTF8 ("트랙의 클립을 누르면 여기서 편집할 수 있어요.\n빈 곳을 두 번 누르면 새 클립이 생겨요."),
                          getLocalBounds().withTrimmedLeft ((int) keyWidth).reduced (20), juce::Justification::centred, 3);
    }
}

} // namespace pd
