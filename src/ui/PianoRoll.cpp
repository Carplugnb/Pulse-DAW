#include "../engine/PerfLog.h"
#include "PianoRoll.h"
#include "Haptics.h"
#include "AppSettings.h"
#include "Theme.h"
#include "../engine/Articulations.h"
#include "../engine/VoiceScore.h"
#include "../plugins/drums/DrumNames.h"

namespace pd
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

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

//==============================================================================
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

double PianoRoll::contentStart() const
{
    auto* clip = session_.selectedClip();
    if (clip == nullptr)
        return 0.0;
    return clip->getClipSlot() != nullptr ? session_.clipStartBeat (*clip) : session_.clipContentStart (*clip);
}

double PianoRoll::clipFrom() const
{
    auto* clip = session_.selectedClip();
    return clip != nullptr ? juce::jmax (0.0, session_.clipStartBeat (*clip) - contentStart()) : 0.0;
}

double PianoRoll::localPlayhead() const
{
    // Loop Grid 칸의 루프는 편곡의 재생 위치와 따로 돈다: 도는 동안 루프 안의 위치, 아니면 루프 맨 앞
    if (auto* clip = session_.selectedClip(); clip != nullptr && clip->getClipSlot() != nullptr)
    {
        const auto at = session_.cellPlayheadBeats (*clip);
        return at >= 0.0 ? at : clip->getLoopStartBeats().inBeats();
    }
    return session_.positionBeats() - contentStart();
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
        drag_ = Drag::none;
        originals_.clear();
        dragNote_ = nullptr;
        placeClip();
    }

    repaint();
}

/** 클립을 처음 보일 자리: 길이는 너비에, 음역은 높이에 맞춘다. 사람이 옮기거나 확대하기 전까지는 화면 크기가 바뀔 때마다 다시 맞춘다 */
void PianoRoll::placeClip()
{
    scrollBeats_ = clipFrom();
    fitClipWidth();
    scrollToNotes();
    placed_ = view();
}

/** 클립을 열면 클립 길이가 화면 너비에 맞게 자동 확대된다. */
void PianoRoll::fitClipWidth()
{
    if (getWidth() <= (int) keyWidth + 40 || session_.selectedClip() == nullptr)
        return;

    pixelsPerBeat_ = juce::jlimit (16.0, 160.0, (getWidth() - keyWidth - 12.0) / juce::jmax (1.0, clipLength()));
}

/** 노트가 있는 음역이 화면 가운데 오게 한다. 낮은 화면에 다 들어가지 않으면 줄을 조금 낮추고, 그래도 넘치면 노트가 가장 많이 보이는 자리로. */
void PianoRoll::scrollToNotes()
{
    const auto& notes = noteArray();
    const auto height = (double) getHeight() - rulerHeight;
    rowHeight_ = wantedRowHeight_;

    if (notes.isEmpty() || height <= 0.0)
    {
        topPitch_ = 72.0 + height / rowHeight_ * 0.5;
        clampView();
        return;
    }

    int lo = 127, hi = 0;
    std::array<int, 128> count {};
    for (auto* n : notes)
    {
        const auto pitch = juce::jlimit (0, 127, n->getNoteNumber());
        ++count[(size_t) pitch];
        lo = juce::jmin (lo, pitch);
        hi = juce::jmax (hi, pitch);
    }

    rowHeight_ = juce::jlimit (juce::jmin (14.0, wantedRowHeight_), wantedRowHeight_, height / (hi - lo + 1));
    const auto rows = height / rowHeight_;
    topPitch_ = (lo + hi) * 0.5 - 0.5 + rows * 0.5;
    if (const auto whole = juce::jmax (1, (int) rows); hi - lo + 1 > whole)
    {
        auto best = -1;
        for (int top = hi; top - whole + 1 >= lo; --top)
        {
            auto seen = 0;
            for (int p = top; p > top - whole; --p)
                seen += count[(size_t) p];
            if (seen > best)
            {
                best = seen;
                topPitch_ = top;
            }
        }
    }
    clampView();
}

juce::Rectangle<float> PianoRoll::noteBounds (const te::MidiNote& n) const
{
    return { beatToX (startOf (n)), pitchToY (n.getNoteNumber()), (float) (lengthOf (n) * pixelsPerBeat_), (float) rowHeight_ };
}

te::MidiNote* PianoRoll::noteAt (juce::Point<float> p) const
{
    if (p.x < keyWidth || p.y < rulerHeight)
        return nullptr;

    const auto& notes = noteArray();
    for (int i = notes.size(); --i >= 0;)
        if (noteBounds (*notes.getUnchecked (i)).contains (p))
            return notes.getUnchecked (i);

    return nullptr;
}

PianoRoll::Edge PianoRoll::edgeAt (const te::MidiNote& n, juce::Point<float> p, PointerKind kind) const
{
    const auto b = noteBounds (n);
    const auto edge = juce::jmin (PointerInput::grabMargin (kind), b.getWidth() * 0.3f);

    if (p.x > b.getRight() - edge)
        return Edge::end;
    // 앞쪽 끝은 노트가 충분히 길 때만 (짧은 노트를 잡으면 대부분 '이동'이어야 한다)
    if (p.x < b.getX() + edge * 0.7f && b.getWidth() >= 40.0f)
        return Edge::start;

    return Edge::none;
}

std::vector<te::MidiNote*> PianoRoll::notesWithHandles() const
{
    constexpr size_t most = 12;
    std::vector<te::MidiNote*> notes;
    if (mode_ != Mode::trim || selectMod_ || copyMod_)
        return notes;
    // 되돌리기로 없어진 노트가 고른 목록에 잠깐 남아 있을 수 있다: 있는 것만
    if (selection_.size() <= most)
        std::copy_if (selection_.begin(), selection_.end(), std::back_inserter (notes), [this] (auto* n) { return exists (n); });
    else if (selection_.count (lastTouched_) > 0 && exists (lastTouched_))
        notes.push_back (lastTouched_);
    return notes;
}

static juce::Rectangle<float> noteHandleIn (juce::Rectangle<float> note, trimhandle::End end)
{
    const auto size = trimhandle::sizeFor (note, theme::density::pick (22.0f, 16.0f), 40.0f);
    return trimhandle::boundsFor (note, end, size.x, size.y, 24.0f);
}

juce::Rectangle<float> PianoRoll::noteHandle (const te::MidiNote& n, trimhandle::End end) const
{
    const auto b = noteBounds (n);
    // 앞쪽 끝은 노트가 충분히 길 때만 잡힌다 (edgeAt 과 같다)
    if (end == trimhandle::End::start && b.getWidth() < 40.0f)
        return {};
    const auto edge = end == trimhandle::End::start ? b.getX() : b.getRight();
    if (edge < keyWidth - 1.0f || edge > (float) getWidth() || b.getBottom() < rulerHeight || b.getY() > (float) getHeight())
        return {};
    return noteHandleIn (b, end);
}

te::MidiNote* PianoRoll::noteHandleAt (juce::Point<float> p, PointerKind kind, Edge& edge) const
{
    if (p.x < keyWidth || p.y < rulerHeight)
        return nullptr;
    const auto touch = kind == PointerKind::touch;
    te::MidiNote* best = nullptr;
    auto bestDistance = 1.0e6f;
    for (auto* n : notesWithHandles())
        for (const auto end : { trimhandle::End::end, trimhandle::End::start })
        {
            const auto r = noteHandle (*n, end);
            if (r.isEmpty() || ! trimhandle::grip (r, theme::density::pick (16.0f, 11.0f), 14.0f).expanded (touch ? 8.0f : 2.0f, touch ? 5.0f : 0.0f).contains (p))
                continue;
            if (const auto d = p.getDistanceFrom (r.getCentre()); d < bestDistance)
            {
                bestDistance = d;
                best = n;
                edge = end == trimhandle::End::end ? Edge::end : Edge::start;
            }
        }
    return best;
}

juce::Rectangle<float> PianoRoll::clipEndHandle() const
{
    auto* clip = session_.selectedClip();
    if (clip == nullptr || clip->getClipSlot() != nullptr || session_.isRecording())
        return {};
    const auto x = beatToX (drag_ == Drag::clipEnd && moved_ ? ghostClipEnd_ : clipEndBeats());
    if (x < keyWidth || x > (float) getWidth())
        return {};
    const auto w = theme::density::pick (20.0f, 14.0f);
    return { juce::jmin (x - w * 0.5f, (float) getWidth() - w - 1.0f), 3.0f, w, rulerHeight - 7.0f };
}

/** 고른 노트의 양 끝 손잡이. 끄는 동안에는 잡은 쪽만 강조색으로, 새 길이와 함께. */
void PianoRoll::paintHandles (juce::Graphics& g)
{
    const auto trimming = moved_ && (drag_ == Drag::trimEnd || drag_ == Drag::trimStart) && dragNote_ != nullptr && exists (dragNote_);
    if (trimming)
    {
        const auto end = drag_ == Drag::trimEnd ? trimhandle::End::end : trimhandle::End::start;
        const auto b = noteBounds (*dragNote_);
        auto r = noteHandleIn (b, end);
        trimhandle::draw (g, r, true);
        trimhandle::drawReadout (g, r, trimhandle::lengthText (lengthOf (*dragNote_), 0.0),
                                 { keyWidth, rulerHeight + 2.0f, (float) getWidth() - keyWidth, (float) getHeight() - rulerHeight - 4.0f });
        return;
    }
    if (moved_ && drag_ == Drag::move)
        return;
    for (auto* n : notesWithHandles())
        for (const auto end : { trimhandle::End::start, trimhandle::End::end })
            if (const auto r = noteHandle (*n, end); ! r.isEmpty())
                trimhandle::draw (g, r, dragNote_ == n && drag_ == (end == trimhandle::End::end ? Drag::trimEnd : Drag::trimStart));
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
    if (! exists (lastTouched_))
        lastTouched_ = nullptr;
}

void PianoRoll::clampView()
{
    pixelsPerBeat_ = juce::jlimit (12.0, 480.0, pixelsPerBeat_);
    rowHeight_ = juce::jlimit (8.0, 48.0, rowHeight_);

    const auto visibleBeats = (getWidth() - keyWidth) / pixelsPerBeat_;
    scrollBeats_ = juce::jlimit (0.0, juce::jmax (0.0, clipEndBeats() + 4.0 - visibleBeats), scrollBeats_);

    const auto minTop = juce::jmin (127.0, (getHeight() - rulerHeight) / rowHeight_ - 1.0);
    topPitch_ = juce::jlimit (minTop, 127.0, topPitch_);
}

void PianoRoll::resized()
{
    rulerHeight = theme::density::pick (36.0f, 28.0f);
    if (getHeight() > 0 && getWidth() > 0 && placed_ == view())
        placeClip();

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
    repaint ((int) 0, 0, (int) keyWidth, getHeight());
}

void PianoRoll::stopPreview()
{
    if (previewPitch_ >= 0)
    {
        session_.previewNoteOff (previewPitch_);
        repaint ((int) 0, 0, (int) keyWidth, getHeight());
    }

    previewPitch_ = -1;
}

void PianoRoll::beginEdit (const char* name)
{
    if (! transactionOpen_)
    {
        session_.undoManager().beginNewTransaction (name);
        transactionOpen_ = true;
        ++editCount_;
    }
}

te::MidiNote* PianoRoll::addNote (int pitch, double start, double length, int velocity)
{
    auto* l = list();
    if (l == nullptr)
        return nullptr;

    beginEdit ("Add note");
    auto* note = l->addNote (juce::jlimit (0, 127, pitch), beatPos (juce::jmax (0.0, start)),
                             beatLen (juce::jmax (minLength(), length)), velocity, 0, &session_.undoManager());
    // 주법을 고를 수 있는 악기면 지금 고른 주법을 새 노트에 붙인다
    if (note != nullptr)
        if (auto* source = articulationSource(); source != nullptr && ! source->articulationNames().isEmpty())
            articulations::set (*note, source->currentArticulation() + 1, &session_.undoManager());
    repaint();
    return note;
}

void PianoRoll::deleteNotes (const std::set<te::MidiNote*>& toDelete)
{
    auto* l = list();
    if (toDelete.empty() || l == nullptr)
        return;

    session_.undoManager().beginNewTransaction ("Delete notes");
    ++editCount_;

    for (auto* note : toDelete)
        if (exists (note))
            l->removeNote (*note, &session_.undoManager());

    pruneSelection();
    repaint();
}

void PianoRoll::duplicateSelection()
{
    pruneSelection();
    auto* l = list();
    if (selection_.empty() || l == nullptr)
        return;

    double first = 1.0e9, last = 0.0;
    for (auto* n : selection_)
    {
        first = juce::jmin (first, startOf (*n));
        last = juce::jmax (last, startOf (*n) + lengthOf (*n));
    }

    // 박 단위로 올림해서 붙여야 반복 패턴이 어긋나지 않는다.
    const auto unit = minLength();
    const auto span = juce::jmax (unit, std::ceil ((last - first) / unit - 1.0e-9) * unit);
    session_.undoManager().beginNewTransaction ("Duplicate notes");
    ++editCount_;

    std::set<te::MidiNote*> copies;
    for (auto* n : selection_)
        if (auto* copy = l->addNote (n->getNoteNumber(), beatPos (startOf (*n) + span), n->getLengthBeats(),
                                     n->getVelocity(), n->getColour(), &session_.undoManager()))
        {
            copyExtras (*n, *copy, &session_.undoManager());
            copies.insert (copy);
        }

    selection_ = copies;
    repaint();
}

void PianoRoll::nudge (double beats, int semitones)
{
    pruneSelection();
    if (selection_.empty())
        return;

    auto& um = session_.undoManager();
    um.beginNewTransaction ("Nudge notes");
    ++editCount_;

    for (auto* n : selection_)
    {
        n->setStartAndLength (beatPos (juce::jmax (0.0, startOf (*n) + beats)), n->getLengthBeats(), &um);
        n->setNoteNumber (juce::jlimit (0, 127, n->getNoteNumber() + semitones), &um);
    }

    repaint();
}

void PianoRoll::octave (int direction)
{
    pruneSelection();
    if (! selection_.empty())
    {
        nudge (0.0, 12 * direction);
        return;
    }
    topPitch_ += 12.0 * direction;
    clampView();
    repaint();
}

void PianoRoll::quantizeSelection()
{
    pruneSelection();
    const auto unit = grid_ > 0.0 ? grid_ : 0.25;
    const auto targets = selection_.empty() ? std::set<te::MidiNote*> (noteArray().begin(), noteArray().end()) : selection_;
    if (targets.empty())
        return;

    auto& um = session_.undoManager();
    um.beginNewTransaction ("Quantize");
    ++editCount_;

    for (auto* n : targets)
        n->setStartAndLength (beatPos (std::round (startOf (*n) / unit) * unit), n->getLengthBeats(), &um);

    repaint();
}

/** 노트를 베낄 때 함께 가는 것: 주법 · 가사 · 스텝 확률 (음높이 · 자리 · 길이 · 세기는 addNote 가 적었다) */
void PianoRoll::copyExtras (const te::MidiNote& from, te::MidiNote& to, juce::UndoManager* um)
{
    for (int i = 0; i < from.state.getNumProperties(); ++i)
        if (const auto name = from.state.getPropertyName (i); name.toString().startsWith ("pd"))
            to.state.setProperty (name, from.state[name], um);
}

void PianoRoll::repeatSelection (int times)
{
    pruneSelection();
    auto* l = list();
    if (l == nullptr || selection_.empty() || times < 1)
        return;
    // 고른 노트 묶음(첫 시작 ~ 마지막 끝, 격자에 올림)을 바로 뒤에 times 번 이어 붙인다
    double lo = 1.0e12, hi = 0.0;
    for (auto* n : selection_)
    {
        lo = std::min (lo, startOf (*n));
        hi = std::max (hi, startOf (*n) + n->getLengthBeats().inBeats());
    }
    const auto grid = juce::jmax (1.0e-3, grid_);
    // 한 박 넘게 걸치면 박 단위로 올림 (3.5박 패턴 → 4박마다), 짧으면 격자 단위로
    const auto unit = hi - lo >= 1.0 ? 1.0 : grid;
    const auto span = juce::jmax (unit, std::ceil ((hi - lo) / unit - 1.0e-6) * unit);
    auto& um = session_.undoManager();
    um.beginNewTransaction ("Repeat notes");
    ++editCount_;
    std::vector<te::MidiNote*> originals (selection_.begin(), selection_.end());
    std::set<te::MidiNote*> made;
    for (int r = 1; r <= times; ++r)
        for (auto* n : originals)
            if (auto* copy = l->addNote (n->getNoteNumber(), te::BeatPosition::fromBeats (startOf (*n) + span * r), n->getLengthBeats(),
                                         n->getVelocity(), n->getColour(), &um))
            {
                copyExtras (*n, *copy, &um);
                made.insert (copy);
            }
    selection_ = made;
    repaint();
}

/** 스케일: 반음 단위 음계 (근음 0 기준) */
static const std::vector<std::pair<const char*, std::vector<int>>>& scaleList()
{
    static const std::vector<std::pair<const char*, std::vector<int>>> s {
        { "장조", { 0, 2, 4, 5, 7, 9, 11 } },
        { "단조 (자연)", { 0, 2, 3, 5, 7, 8, 10 } },
        { "화성 단조", { 0, 2, 3, 5, 7, 8, 11 } },
        { "가락 단조", { 0, 2, 3, 5, 7, 9, 11 } },
        { "도리안", { 0, 2, 3, 5, 7, 9, 10 } },
        { "프리지안", { 0, 1, 3, 5, 7, 8, 10 } },
        { "리디안", { 0, 2, 4, 6, 7, 9, 11 } },
        { "믹솔리디안", { 0, 2, 4, 5, 7, 9, 10 } },
        { "장조 펜타토닉", { 0, 2, 4, 7, 9 } },
        { "단조 펜타토닉", { 0, 3, 5, 7, 10 } },
        { "블루스", { 0, 3, 5, 6, 7, 10 } },
    };
    return s;
}

int PianoRoll::scaleQuantize (int root, int scaleIndex)
{
    pruneSelection();
    if (! juce::isPositiveAndBelow (scaleIndex, (int) scaleList().size()))
        return 0;
    const auto& degrees = scaleList()[(size_t) scaleIndex].second;
    auto targets = selection_.empty() ? std::set<te::MidiNote*> (noteArray().begin(), noteArray().end()) : selection_;
    const auto inScale = [&] (int pitch) { return std::find (degrees.begin(), degrees.end(), ((pitch - root) % 12 + 12) % 12) != degrees.end(); };
    auto& um = session_.undoManager();
    int moved = 0;
    for (auto* n : targets)
    {
        const auto p = n->getNoteNumber();
        if (inScale (p))
            continue;
        // 가장 가까운 음계 음 (같은 거리면 위로)
        int best = p;
        for (int d = 1; d <= 6; ++d)
        {
            if (p + d <= 127 && inScale (p + d)) { best = p + d; break; }
            if (p - d >= 0 && inScale (p - d)) { best = p - d; break; }
        }
        if (best != p)
        {
            if (moved == 0)
            {
                um.beginNewTransaction ("Scale quantize");
                ++editCount_;
            }
            n->setNoteNumber (best, &um);
            ++moved;
        }
    }
    repaint();
    return moved;
}

void PianoRoll::legatoSelection()
{
    pruneSelection();
    auto targets = selection_.empty() ? std::set<te::MidiNote*> (noteArray().begin(), noteArray().end()) : selection_;
    if (targets.size() < 2)
        return;

    // 시작이 다른 노트들 중 바로 다음에 시작하는 노트까지 (화음은 함께 늘어난다)
    std::vector<double> starts;
    for (auto* n : targets)
        starts.push_back (startOf (*n));
    std::sort (starts.begin(), starts.end());

    auto& um = session_.undoManager();
    um.beginNewTransaction ("Force legato");
    ++editCount_;
    for (auto* n : targets)
    {
        const auto next = std::upper_bound (starts.begin(), starts.end(), startOf (*n) + 1.0e-6);
        if (next != starts.end())
            n->setStartAndLength (n->getStartBeat(), beatLen (*next - startOf (*n)), &um);
    }
    repaint();
}

void PianoRoll::trimOverlaps()
{
    pruneSelection();
    const auto targets = selection_.empty() ? std::set<te::MidiNote*> (noteArray().begin(), noteArray().end()) : selection_;
    auto& um = session_.undoManager();
    bool opened = false;
    for (auto* n : targets)
    {
        auto end = startOf (*n) + lengthOf (*n);
        for (auto* other : noteArray())
            if (other != n && other->getNoteNumber() == n->getNoteNumber() && startOf (*other) > startOf (*n) + 1.0e-6 && startOf (*other) < end - 1.0e-6)
                end = startOf (*other);
        if (end < startOf (*n) + lengthOf (*n) - 1.0e-6)
        {
            if (! opened)
            {
                um.beginNewTransaction ("Trim overlaps");
                ++editCount_;
                opened = true;
            }
            n->setStartAndLength (n->getStartBeat(), beatLen (end - startOf (*n)), &um);
        }
    }
    repaint();
}

void PianoRoll::toggleMuteSelection()
{
    pruneSelection();
    if (selection_.empty())
        return;
    bool anyAudible = false;
    for (auto* n : selection_)
        anyAudible = anyAudible || ! n->isMute();
    auto& um = session_.undoManager();
    um.beginNewTransaction (anyAudible ? "Mute notes" : "Unmute notes");
    ++editCount_;
    for (auto* n : selection_)
        n->setMute (anyAudible, &um);
    repaint();
}

void PianoRoll::rememberOriginals()
{
    originals_.clear();
    for (auto* n : selection_)
        originals_.push_back ({ n, n->getNoteNumber(), n->getVelocity(), startOf (*n), lengthOf (*n) });
}

//==============================================================================
bool PianoRoll::perform (Action action)
{
    switch (action)
    {
        case Action::undo:
        case Action::redo:
        {
            const auto ok = action == Action::undo ? session_.undo() : session_.redo();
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
            duplicateSelection();
            return true;

        case Action::selectAll:
            selection_.clear();
            for (auto* n : noteArray())
                selection_.insert (n);
            repaint();
            return true;

        case Action::quantize:
            quantizeSelection();
            return true;

        case Action::zoomIn:
        case Action::zoomOut:
            panZoom (getLocalBounds().toFloat().getCentre(), {}, action == Action::zoomIn ? 1.25f : 0.8f, 1.0f);
            return true;

        case Action::nudgeLeft:   nudge (-minLength(), 0); return true;
        case Action::nudgeRight:  nudge (minLength(), 0);  return true;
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
    hapticBeats_ = 0;
    hapticPitch_ = 0;
    downEvent_ = lastEvent_ = ev;
    moved_ = false;
    drag_ = Drag::none;
    transactionOpen_ = false;
    copyOnDrag_ = copiesMade_ = pendingDelete_ = tapOnSelected_ = false;
    originals_.clear();
    dragNote_ = nullptr;
    holdingHandle_ = false;
    pruneSelection();

    // 눈금자: 톡 = 이동(뗄 때), 두 번 = 거기서 재생 / 정지
    if (ev.pos.y < rulerHeight && ev.pos.x >= keyWidth)
    {
        if (ev.clicks >= 2)
        {
            if (session_.isPlaying())
                session_.togglePlay();
            else
            {
                session_.seek (juce::jmax (0.0, contentStart() + juce::jmax (0.0, snapDown (xToBeat (ev.pos.x)))));
                session_.togglePlay();
            }
            drag_ = Drag::done;
            return;
        }

        const auto headX = beatToX (localPlayhead());
        // 리전 끝 손잡이 (재생헤드가 더 가까우면 그쪽. 재생헤드는 눈금자 어디를 눌러도 옮길 수 있다)
        if (const auto r = clipEndHandle(); ! r.isEmpty())
        {
            const auto reach = ev.kind == PointerKind::touch ? 10.0f : 3.0f;
            if (r.expanded (reach, 10.0f).contains (ev.pos) && std::abs (ev.pos.x - r.getCentreX()) <= std::abs (ev.pos.x - headX))
            {
                drag_ = Drag::clipEnd;
                ghostClipEnd_ = clipEndBeats();
                if (ev.kind == PointerKind::touch)
                    haptics::tick();
                repaint();
                return;
            }
        }

        // 재생헤드 근처를 누르면 헤드를 잡고 바로 따라오게 (튀지 않게 잡은 거리를 기억)
        rulerGrabbedHead_ = std::abs (ev.pos.x - headX) <= (ev.kind == PointerKind::touch ? 28.0f : 10.0f);
        rulerOffset_ = rulerGrabbedHead_ ? headX - ev.pos.x : 0.0f;
        if (rulerGrabbedHead_)
            haptics::tick();
        drag_ = Drag::ruler;
        return;
    }

    if (ev.pos.x < keyWidth)
    {
        drag_ = Drag::audition;
        startPreview (yToPitch (ev.pos.y));
        return;
    }

    if (list() == nullptr)
    {
        drag_ = Drag::openClip; // 열린 클립이 없으면 건반만 동작. 빈 자리를 톡 누르면 고른 트랙의 클립을 연다
        return;
    }

    auto* hit = noteAt (ev.pos);
    const auto selectMode = selectMod_ || ev.mods.isShiftDown();
    copyOnDrag_ = copyMod_ || ev.mods.isAltDown();

    // 고른 노트의 손잡이가 먼저다 (노트 밖으로 나온 부분까지). 두 번 톡은 그 자리를 톡 한 것이다 (노트 넣기)
    auto grabbed = Edge::none;
    if (! selectMode && ! ev.mods.isCommandDown() && ev.clicks < 2)
        if (auto* note = noteHandleAt (ev.pos, ev.kind, grabbed))
        {
            holdingHandle_ = true;
            hit = note;
        }

    // Select 보조 버튼: 노트는 골랐다 풀었다, 빈 곳은 사각형 선택
    if (selectMode)
    {
        if (hit != nullptr)
        {
            if (selection_.erase (hit) == 0)
                selection_.insert (hit);
            drag_ = Drag::done;
        }
        else
        {
            marqueeBase_ = selection_;
            drag_ = Drag::marquee;
        }
        repaint();
        return;
    }

    const auto addAndStretch = [&]
    {
        const auto pitch = yToPitch (ev.pos.y);
        if (auto* note = addNote (pitch, snapDown (xToBeat (ev.pos.x)), lastLength_))
        {
            selection_ = { note };
            dragNote_ = note;
            rememberOriginals();
            drag_ = Drag::trimEnd;
            startPreview (pitch);
        }
    };

    if (hit != nullptr)
    {
        tapOnSelected_ = selection_.count (hit) > 0;

        if (ev.mods.isCommandDown())
        {
            if (selection_.erase (hit) == 0)
                selection_.insert (hit);
        }
        else if (! tapOnSelected_)
        {
            selection_ = { hit };
        }

        dragNote_ = hit;
        rememberOriginals();
        startPreview (hit->getNoteNumber());

        lastTouched_ = hit;
        const auto edge = grabbed != Edge::none ? grabbed : edgeAt (*hit, ev.pos, ev.kind);
        if (holdingHandle_ && ev.kind == PointerKind::touch)
            haptics::tick(); // 잡혔다는 느낌
        switch (mode_)
        {
            case Mode::velocity:
                drag_ = Drag::velocity;
                break;

            case Mode::pencil:
                drag_ = edge == Edge::end ? Drag::trimEnd : edge == Edge::start ? Drag::trimStart : Drag::move;
                pendingDelete_ = edge == Edge::none; // 움직이지 않고 떼면 삭제
                break;

            case Mode::trim:
            case Mode::brush:
                drag_ = edge == Edge::end ? Drag::trimEnd : edge == Edge::start ? Drag::trimStart : Drag::move;
                break;
        }

        repaint();
        return;
    }

    // 빈 곳
    switch (mode_)
    {
        case Mode::pencil:
            selection_.clear();
            addAndStretch();
            return;

        case Mode::brush:
        {
            selection_.clear();
            const auto cell = snapDown (xToBeat (ev.pos.x));
            if (auto* note = addNote (yToPitch (ev.pos.y), cell, minLength()))
                selection_.insert (note);
            lastBrushCell_ = cell;
            drag_ = Drag::brush;
            startPreview (yToPitch (ev.pos.y));
            return;
        }

        case Mode::trim:
        case Mode::velocity:
            // 빈 곳 더블클릭·두 번 톡 = 음 넣기 (손가락도 같음)
            if (ev.clicks >= 2 || (ev.kind != PointerKind::touch && ev.mods.isCommandDown()))
            {
                selection_.clear();
                addAndStretch();
                return;
            }

            if (ev.kind == PointerKind::touch)
            {
                drag_ = Drag::touchPending;
            }
            else
            {
                selection_.clear();
                marqueeBase_.clear();
                drag_ = Drag::marquee;
            }
            repaint();
            return;
    }
}

void PianoRoll::pointerDrag (const PointerEvent& ev)
{
    if (ev.pos.getDistanceFrom (downEvent_.pos) > 6.0f)
        moved_ = true;

    const auto deltaBeats = snap ((ev.pos.x - downEvent_.pos.x) / pixelsPerBeat_);
    auto& um = session_.undoManager();

    switch (drag_)
    {
        case Drag::ruler:
            if (rulerGrabbedHead_)
                session_.seek (juce::jmax (0.0, contentStart() + xToBeat (ev.pos.x + rulerOffset_)));
            else if (moved_)
                session_.seek (juce::jmax (0.0, contentStart() + juce::jmax (0.0, snap (xToBeat (ev.pos.x)))));
            repaint();
            break;

        case Drag::clipEnd:
            if (moved_)
            {
                // 트랙 화면에서 리전 끝을 끌 때와 같이 박에 맞춘다 (짧아도 1박)
                const auto wanted = clipEndBeats() + (ev.pos.x - downEvent_.pos.x) / pixelsPerBeat_;
                const auto length = juce::jmax (1.0, wanted - clipFrom());
                const auto end = clipFrom() + (snapOn_ ? juce::jmax (1.0, std::round (length)) : length);
                if (snapOn_ && std::abs (end - ghostClipEnd_) > 1.0e-6)
                    haptics::tick();
                ghostClipEnd_ = end;
                repaint();
            }
            break;

        case Drag::audition:
            startPreview (yToPitch (ev.pos.y));
            break;

        case Drag::touchPending:
            if (! moved_)
                break;
            drag_ = Drag::touchPan;
            [[fallthrough]];

        case Drag::touchPan:
            panZoom (ev.pos, ev.pos - lastEvent_.pos, 1.0f, 1.0f);
            break;

        case Drag::marquee:
        {
            marquee_ = juce::Rectangle<float> (downEvent_.pos, ev.pos);
            selection_ = marqueeBase_;
            for (auto* n : noteArray())
                if (noteBounds (*n).intersects (marquee_))
                    selection_.insert (n);
            repaint();
            break;
        }

        case Drag::move:
        {
            if (! moved_ || originals_.empty())
                break;

            pendingDelete_ = false;
            auto db = deltaBeats;
            auto dp = yToPitch (ev.pos.y) - yToPitch (downEvent_.pos.y);
            for (const auto& o : originals_)
            {
                db = juce::jmax (db, -o.start);
                dp = juce::jlimit (-o.pitch, 127 - o.pitch, dp);
            }

            if (snapOn_ && grid_ > 0.0 && (db != hapticBeats_ || dp != hapticPitch_))
                haptics::tick();
            hapticBeats_ = db;
            hapticPitch_ = dp;

            beginEdit (copyOnDrag_ ? "Copy notes" : "Move notes");

            // Copy: 처음 움직일 때 원래 자리에 복사본을 남기고, 원본을 끌고 간다.
            if (copyOnDrag_ && ! copiesMade_)
            {
                copiesMade_ = true;
                for (const auto& o : originals_)
                    if (auto* copy = list()->addNote (o.pitch, beatPos (o.start), beatLen (o.length), o.velocity, 0, &um))
                        copyExtras (*o.note, *copy, &um);
            }

            for (const auto& o : originals_)
            {
                o.note->setStartAndLength (beatPos (o.start + db), beatLen (o.length), &um);
                o.note->setNoteNumber (o.pitch + dp, &um);
            }

            if (dragNote_ != nullptr)
                startPreview (dragNote_->getNoteNumber());
            repaint();
            break;
        }

        case Drag::trimEnd:
        case Drag::trimStart:
        {
            if (originals_.empty() || (! moved_ && drag_ == Drag::trimStart))
                break;

            pendingDelete_ = false;
            beginEdit ("Trim notes");

            for (const auto& o : originals_)
            {
                if (drag_ == Drag::trimEnd)
                {
                    o.note->setStartAndLength (beatPos (o.start), beatLen (juce::jmax (minLength(), o.length + deltaBeats)), &um);
                }
                else
                {
                    const auto end = o.start + o.length;
                    const auto start = juce::jlimit (0.0, end - minLength(), o.start + deltaBeats);
                    o.note->setStartAndLength (beatPos (start), beatLen (end - start), &um);
                }
            }
            repaint();
            break;
        }

        case Drag::velocity:
        {
            if (! moved_)
                break;

            const auto dv = (int) std::round ((downEvent_.pos.y - ev.pos.y) * 0.6f);
            beginEdit ("Velocity");
            for (const auto& o : originals_)
                o.note->setVelocity (juce::jlimit (1, 127, o.velocity + dv), &um);
            repaint();
            break;
        }

        case Drag::brush:
        {
            const auto cell = snapDown (xToBeat (ev.pos.x));
            if (cell != lastBrushCell_ && cell >= 0.0)
            {
                lastBrushCell_ = cell;
                const auto pitch = yToPitch (ev.pos.y);
                bool occupied = false;
                for (auto* n : noteArray())
                    occupied = occupied || (n->getNoteNumber() == pitch && std::abs (startOf (*n) - cell) < 1.0e-6);

                if (! occupied)
                    if (auto* note = addNote (pitch, cell, minLength()))
                        selection_.insert (note);

                startPreview (pitch);
            }
            break;
        }

        case Drag::none:
        case Drag::done:
            break;
    }

    lastEvent_ = ev;
}

void PianoRoll::pointerUp (const PointerEvent& ev)
{
    switch (drag_)
    {
        case Drag::ruler:
            if (! moved_ && ! rulerGrabbedHead_)
                session_.seek (juce::jmax (0.0, contentStart() + juce::jmax (0.0, snap (xToBeat (ev.pos.x)))));
            break;

        case Drag::openClip:
            if (! moved_ && list() == nullptr)
                if (auto* clip = session_.clipToOpen())
                    session_.select (nullptr, clip);
            break;

        case Drag::touchPending:
            // 빈 곳을 톡: 선택 풀기. 두 번 톡: 노트 추가 (Trim·Velocity 모드에서도 빠르게 넣을 수 있게)
            if (ev.clicks >= 2 && list() != nullptr)
            {
                transactionOpen_ = false;
                if (auto* note = addNote (yToPitch (ev.pos.y), snapDown (xToBeat (ev.pos.x)), lastLength_))
                    selection_ = { note };
            }
            else
            {
                selection_.clear();
            }
            break;

        case Drag::move:
            if (! moved_)
            {
                if (pendingDelete_ && dragNote_ != nullptr)
                {
                    deleteNotes ({ dragNote_ });
                }
                else if (tapOnSelected_ && ev.kind == PointerKind::touch && dragNote_ != nullptr && exists (dragNote_))
                {
                    showNoteMenu (ev.pos, dragNote_); // 선택된 노트를 다시 톡 = 바로가기 메뉴
                }
            }
            break;

        case Drag::trimEnd:
        case Drag::trimStart:
            if (! moved_ && holdingHandle_)
            {
                // 당기지 않고 톡: 손잡이 아래 있던 것을 톡 한 것으로 (옆 노트 고르기, 빈 곳이면 선택 풀기)
                if (auto* under = noteAt (ev.pos); under != dragNote_)
                {
                    selection_.clear();
                    if (under != nullptr)
                        selection_.insert (lastTouched_ = under);
                }
            }
            else if (drag_ == Drag::trimEnd && dragNote_ != nullptr && exists (dragNote_))
                lastLength_ = lengthOf (*dragNote_);
            break;

        case Drag::clipEnd:
            if (auto* clip = session_.selectedClip(); clip != nullptr && moved_ && std::abs (ghostClipEnd_ - clipEndBeats()) > 1.0e-6)
            {
                session_.resizeClip (*clip, ghostClipEnd_ - clipFrom());
                ++editCount_;
            }
            break;

        case Drag::marquee:
            marquee_ = {};
            break;

        default:
            break;
    }

    drag_ = Drag::none;
    transactionOpen_ = false;
    originals_.clear();
    dragNote_ = nullptr;
    stopPreview();
    repaint();
}

void PianoRoll::pointerCancel()
{
    // 두 번째 손가락이나 길게 누르기로 드래그가 취소되면 이번 편집을 통째로 되돌린다.
    if (transactionOpen_)
    {
        session_.undoManager().undoCurrentTransactionOnly();
        --editCount_;
        pruneSelection();
    }

    transactionOpen_ = false;
    drag_ = Drag::none;
    holdingHandle_ = false;
    originals_.clear();
    dragNote_ = nullptr;
    marquee_ = {};
    repaint();
}

void PianoRoll::pointerHover (const PointerEvent& ev)
{
    if (auto handleEdge = Edge::none; noteHandleAt (ev.pos, ev.kind, handleEdge) != nullptr || clipEndHandle().contains (ev.pos))
    {
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        return;
    }
    if (auto* n = noteAt (ev.pos))
    {
        const auto edge = mode_ == Mode::velocity ? Edge::none : edgeAt (*n, ev.pos, ev.kind);
        setMouseCursor (edge != Edge::none ? juce::MouseCursor::LeftRightResizeCursor
                        : mode_ == Mode::velocity ? juce::MouseCursor::UpDownResizeCursor
                                                  : juce::MouseCursor::DraggingHandCursor);
        setHovered (n);
    }
    else
    {
        setMouseCursor (mode_ == Mode::pencil || mode_ == Mode::brush ? juce::MouseCursor::CrosshairCursor
                                                                      : juce::MouseCursor::NormalCursor);
        setHovered (nullptr);
    }
}

void PianoRoll::contextRequested (const PointerEvent& ev)
{
    if (ev.pos.y < rulerHeight || ev.pos.x < keyWidth || list() == nullptr)
        return;

    auto* hit = noteAt (ev.pos);

    if (ev.kind == PointerKind::touch && hit != nullptr && (mode_ == Mode::pencil || mode_ == Mode::brush))
    {
        deleteNotes ({ hit }); // Pencil·Brush: 길게 누르면 삭제
        return;
    }

    stopPreview();
    showNoteMenu (ev.pos, hit);
}

/** Trim·Velocity 에서 노트를 길게: 누르고 있는 동안 소리를 듣고, 그대로 떼면 노트 메뉴 (삭제·복제·퀀타이즈…), 이어서 끌면 그냥 옮기기. */
bool PianoRoll::longPressBegan (const PointerEvent& ev)
{
    if (holdingHandle_ || drag_ == Drag::clipEnd)
        return true; // 손잡이를 잡은 채 잠시 있다 당긴다: 메뉴로 바뀌지 않는다
    if (ev.kind != PointerKind::touch || mode_ == Mode::pencil || mode_ == Mode::brush
        || ev.pos.y < rulerHeight || ev.pos.x < keyWidth || list() == nullptr)
        return false;
    auto* hit = noteAt (ev.pos);
    if (hit == nullptr)
        return false;
    startPreview (hit->getNoteNumber());
    return true;
}

void PianoRoll::showNoteMenu (juce::Point<float> pos, te::MidiNote* hit)
{
    if (hit != nullptr && selection_.count (hit) == 0)
        selection_ = { hit };
    repaint();

    const auto pitch = yToPitch (pos.y);
    const auto beat = snapDown (xToBeat (pos.x));
    const auto hasSelection = ! selection_.empty();

    juce::PopupMenu m;
    if (hasSelection)
    {
        // 메뉴가 떠 있는 동안 손가락을 떼는 동작이 선택을 바꿀 수 있으므로, 메뉴를 연 순간의 선택으로 실행한다.
        const auto chosen = selection_;
        const auto withChosen = [this, chosen] (std::function<void()> fn)
        {
            return [this, chosen, fn]
            {
                selection_ = chosen;
                pruneSelection();
                fn();
            };
        };
        m.addItem (u8 ("삭제"), withChosen ([this] { perform (Action::deleteSelection); }));
        m.addItem (u8 ("복제"), withChosen ([this] { perform (Action::duplicateSelection); }));
        m.addItem (u8 ("퀀타이즈"), withChosen ([this] { quantizeSelection(); }));
        m.addItem (u8 ("음소거 켜기/끄기"), withChosen ([this] { toggleMuteSelection(); }));
        m.addItem (u8 ("레가토 (다음 노트까지 늘이기)"), withChosen ([this] { legatoSelection(); }));
        m.addItem (u8 ("겹침 줄이기"), withChosen ([this] { trimOverlaps(); }));
        {
            juce::PopupMenu repeat;
            for (const auto n : { 1, 2, 3, 4, 8 })
                repeat.addItem (juce::String (n) + u8 ("번"), withChosen ([this, n] { repeatSelection (n); }));
            m.addSubMenu (u8 ("뒤에 이어 반복"), repeat);
        }
        m.addItem (u8 ("한 옥타브 위로"), withChosen ([this] { nudge (0.0, 12); }));
        m.addItem (u8 ("한 옥타브 아래로"), withChosen ([this] { nudge (0.0, -12); }));
        m.addItem (u8 ("반음 위로"), withChosen ([this] { nudge (0.0, 1); }));
        m.addItem (u8 ("반음 아래로"), withChosen ([this] { nudge (0.0, -1); }));
        if (auto* source = articulationSource(); source != nullptr && ! source->articulationNames().isEmpty())
        {
            juce::PopupMenu arts;
            const auto names = source->articulationNames();
            const auto common = commonArticulation (chosen);
            arts.addItem (u8 ("정하지 않음 (악기의 현재 주법)"), true, common == 0, withChosen ([this] { setSelectionArticulation (0); }));
            for (int i = 0; i < names.size(); ++i)
                arts.addItem (names[i], true, common == i + 1, withChosen ([this, i] { setSelectionArticulation (i + 1); }));
            m.addSubMenu (u8 ("주법"), arts);
        }
        if (isSinging())
            m.addItem (u8 ("가사 쓰기…"), withChosen ([this] { editLyrics(); }));
        m.addSeparator();
    }
    else
    {
        m.addItem (u8 ("여기에 노트 추가"), [this, pitch, beat]
        {
            transactionOpen_ = false;
            if (auto* note = addNote (pitch, beat, lastLength_))
                selection_ = { note };
            transactionOpen_ = false;
        });
    }
    {
        // 스케일에 맞추기: 프로젝트 조의 근음으로 (고른 노트, 없으면 전부)
        juce::PopupMenu scales;
        const auto root = session_.keyRoot();
        static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
        for (int i = 0; i < (int) scaleList().size(); ++i)
        {
            const auto chosen = selection_;
            scales.addItem (juce::String (names[root]) + " " + u8 (scaleList()[(size_t) i].first), [this, chosen, root, i]
            {
                selection_ = chosen;
                scaleQuantize (root, i);
            });
        }
        m.addSubMenu (hasSelection ? u8 ("고른 노트를 스케일에 맞추기") : u8 ("모든 노트를 스케일에 맞추기"), scales);
    }
    m.addItem (u8 ("모두 선택"), [this] { perform (Action::selectAll); });
    m.addItem (u8 ("모두 퀀타이즈"), [this] { selection_.clear(); quantizeSelection(); });
    m.addItem (u8 ("모두 레가토"), [this] { selection_.clear(); legatoSelection(); });
    m.addItem (u8 ("모든 겹침 줄이기"), [this] { selection_.clear(); trimOverlaps(); });

    ui::showMenu (m, juce::PopupMenu::Options()
                         .withTargetComponent (this)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (pos.toInt()))));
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
        const auto anchor = topPitch_ - (centre.y - rulerHeight) / rowHeight_;
        rowHeight_ = wantedRowHeight_ = juce::jlimit (8.0, 48.0, rowHeight_ * scaleY);
        topPitch_ = anchor + (centre.y - rulerHeight) / rowHeight_;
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
        // 재생 위치 따라가기: 재생 중 화면 밖으로 나가면 한 쪽 넘긴다 (손으로 만지는 중이면 두지 않는다)
        if (session_.isPlaying() && settings::catchPlayhead() && drag_ == Drag::none && ! pointer_.held() && pos >= clipFrom() && pos <= clipEndBeats() + 1.0e-6)
        {
            const auto x = beatToX (pos);
            if (x > (float) getWidth() - 24.0f || x < (float) keyWidth)
            {
                scrollBeats_ = juce::jmax (0.0, pos - juce::jmin (1.0, (getWidth() - keyWidth) / pixelsPerBeat_ * 0.1));
                clampView();
                lastPlayhead_ = pos;
                repaint();
                return;
            }
        }
        // 재생 위치 줄만 다시 그린다 (전체를 다시 그리면 안드로이드에서 터치가 굼떠진다).
        const auto strip = [this] (double beat)
        {
            return juce::Rectangle<float> (beatToX (beat) - 8.0f, 0.0f, 16.0f, (float) getHeight()).getSmallestIntegerContainer();
        };
        const auto a = strip (lastPlayhead_), b = strip (pos);
        lastPlayhead_ = pos;
        if (a.intersects (b) || a.getUnion (b).getWidth() < 80)
            repaint (a.getUnion (b));
        else
        {
            repaint (a);
            repaint (b);
        }
    }
}

//==============================================================================
juce::Colour velocityColour (int velocity)
{
    static const juce::Colour stops[] = { juce::Colour (0xff7d5cf0), juce::Colour (0xff3a9cff), juce::Colour (0xff3fd068),
                                          juce::Colour (0xfff4c430), juce::Colour (0xffff8a2a), juce::Colour (0xffff453a) };
    const auto t = juce::jlimit (0.0f, 1.0f, (float) velocity / 127.0f) * (float) (std::size (stops) - 1);
    const auto i = juce::jmin ((int) t, (int) std::size (stops) - 2);
    return stops[i].interpolatedWith (stops[i + 1], t - (float) i);
}

void PianoRoll::paint (juce::Graphics& g)
{
    PD_PERF ("pianoroll.paint");
    g.fillAll (theme::background);

    const auto w = (float) getWidth();
    const auto h = (float) getHeight();
    const auto rowH = (float) rowHeight_;
    const auto lowPitch = yToPitch (h);
    const auto highPitch = yToPitch (rulerHeight);
    const auto gridArea = juce::Rectangle<float> (keyWidth, rulerHeight, w - keyWidth, h - rulerHeight);
    // 다시 그릴 칸 (재생 중에는 재생 위치의 좁은 줄뿐): 안 걸치는 격자선 · 노트 · 글자 · 건반은 건너뛴다
    const auto dirty = g.getClipBounds().toFloat();
    const auto touchesX = [&dirty] (float x0, float x1) { return x1 >= dirty.getX() - 1.0f && x0 <= dirty.getRight() + 1.0f; };
    const auto whiteRow = theme::rollWhite;
    const auto blackRow = theme::rollBlack;

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (gridArea.toNearestInt());

        for (int p = lowPitch; p <= highPitch; ++p)
        {
            const auto y = pitchToY (p);
            g.setColour (isBlackKey (p) ? blackRow : whiteRow);
            g.fillRect (keyWidth, y, w - keyWidth, rowH);
            g.setColour (p % 12 == 0 ? theme::lineStrong : theme::separator);
            g.fillRect (keyWidth, y + rowH - 1.0f, w - keyWidth, 1.0f);
        }

        // 격자: 칸(스냅) 선은 옅게, 박자 단위 선은 조금 진하게, 마디 선은 가장 진하게. 마디는 곡의 박자 변화를 따른다
        const auto unit = grid_ > 0.0 ? grid_ : 0.25;
        const auto showFine = pixelsPerBeat_ * unit >= 10.0;
        const auto bars = session_.barMap();
        const auto viewEnd = scrollBeats_ + (w - keyWidth) / pixelsPerBeat_;
        if (showFine)
            for (auto beat = std::floor (scrollBeats_ / unit) * unit; beat < viewEnd; beat += unit)
                if (const auto x = (float) beatToX (beat); touchesX (x, x))
                    theme::gridLine (g, x, (float) rulerHeight, h, theme::line);
        bars.forEachLine (contentStart() + scrollBeats_, contentStart() + viewEnd, true, [&] (double absolute, bool isBar, int)
        {
            if (const auto x = (float) beatToX (absolute - contentStart()); touchesX (x, x))
                theme::gridLine (g, x, (float) rulerHeight, h, isBar ? theme::lineStrong : theme::lineMid);
        });

        // 클립 바깥(잘라 낸 앞쪽 · 끝난 뒤)은 어둡게
        if (const auto startX = beatToX (clipFrom()); clipFrom() > 1.0e-6 && startX > keyWidth)
        {
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRect (keyWidth, rulerHeight, startX - keyWidth, h);
            g.setColour (theme::textDim);
            g.fillRect (startX - 0.5f, rulerHeight, 1.0f, h);
        }
        const auto endX = beatToX (drag_ == Drag::clipEnd && moved_ ? ghostClipEnd_ : clipEndBeats());
        if (endX < w)
        {
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRect (endX, rulerHeight, w - endX, h);
            g.setColour (theme::textDim);
            g.fillRect (endX - 0.5f, rulerHeight, 1.0f, h);
        }

        juce::StringArray artShort;
        if (auto* source = articulationSource())
            artShort = source->articulationShortNames();
        const auto singing = isSinging();

        for (auto* n : noteArray())
        {
            auto b = noteBounds (*n).reduced (0.5f, 1.0f);
            if (b.getRight() < keyWidth || b.getX() > w || b.getBottom() < rulerHeight || b.getY() > h
                || ! dirty.intersects (b.expanded (1.5f)))
                continue;

            const auto selected = selection_.count (n) > 0;
            const auto velocity = (float) n->getVelocity() / 127.0f;
            auto c = n->isMute() ? theme::textDim.withAlpha (0.45f) : velocityColour (n->getVelocity()); // 음소거한 노트는 회색
            if (selected)
                c = c.interpolatedWith (juce::Colours::white, 0.55f);
            else if (n == hovered_)
                c = c.brighter (0.25f);

            const auto corner = juce::jmin (3.0f, b.getHeight() * 0.3f);
            g.setColour (c);
            g.fillRoundedRectangle (b, corner);

            // Velocity 모드: 노트 안에 세기 막대
            if (mode_ == Mode::velocity && b.getWidth() > 6.0f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.7f));
                g.fillRect (b.getX() + 3.0f, b.getBottom() - 4.0f, (b.getWidth() - 6.0f) * velocity, 2.0f);
            }

            g.setColour (selected ? juce::Colours::white : juce::Colours::black.withAlpha (0.55f));
            g.drawRoundedRectangle (b, corner, selected ? 1.5f : 1.0f);

            // 주법 짧은 이름 (노트가 넉넉할 때만)
            if (const auto art = articulations::get (*n); art > 0 && juce::isPositiveAndBelow (art - 1, artShort.size())
                                                            && b.getWidth() > 26.0f && b.getHeight() >= 9.0f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.78f));
                g.setFont (theme::small (juce::jmin (11.0f, b.getHeight()), true));
                g.drawText (artShort[art - 1], b.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
            }

            // 가사: 음 안에, 음이 납작하면 바로 위에
            if (singing)
                if (const auto lyric = voicescore::get (*n); lyric.isNotEmpty())
                {
                    const auto inside = b.getHeight() >= 11.0f;
                    g.setColour (inside ? juce::Colours::black.withAlpha (0.85f) : theme::text);
                    g.setFont (theme::font (inside ? juce::jmin (14.0f, b.getHeight()) : 11.0f, true));
                    const auto box = inside ? b.withTrimmedLeft (3.0f) : b.withY (b.getY() - 13.0f).withHeight (13.0f);
                    g.drawText (lyric, box.withWidth (juce::jmax (box.getWidth(), 13.0f)), juce::Justification::centredLeft, false);
                }
        }

        if (drag_ == Drag::velocity && moved_ && dragNote_ != nullptr && exists (dragNote_))
        {
            const auto b = noteBounds (*dragNote_);
            const auto label = juce::Rectangle<float> (b.getX(), b.getY() - 22.0f, 44.0f, 18.0f);
            theme::drawCard (g, label, theme::raised, 5.0f);
            g.setColour (theme::text);
            g.setFont (theme::small (11.0f, true));
            g.drawText (juce::String (dragNote_->getVelocity()), label, juce::Justification::centred);
        }

        paintHandles (g);

        if (! marquee_.isEmpty())
        {
            g.setColour (theme::blue.withAlpha (0.18f));
            g.fillRect (marquee_);
            g.setColour (theme::blue);
            g.drawRect (marquee_, 1.0f);
        }

        g.setColour (theme::playhead);
        g.fillRect (beatToX (localPlayhead()) - 0.5f, rulerHeight, 1.0f, h);
    }

    // 눈금자 (Tracks 화면과 같은 사이클 구간·재생 위치)
    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (juce::Rectangle<float> (keyWidth, 0.0f, w - keyWidth, rulerHeight).toNearestInt());
        g.setColour (theme::surface);
        g.fillRect (keyWidth, 0.0f, w - keyWidth, rulerHeight);

        if (session_.loopEnabled())
        {
            const auto a = beatToX (session_.loopStartBeat() - contentStart());
            const auto b = beatToX (session_.loopEndBeat() - contentStart());
            g.setColour (theme::yellow);
            g.fillRoundedRectangle (juce::Rectangle<float> (a, 2.0f, b - a, 7.0f), 2.0f);
        }

        g.setFont (theme::small (11.0f, true));
        const auto rulerBars = session_.barMap();
        const auto perBar = rulerBars.perBarAt (contentStart() + scrollBeats_);
        const auto rulerEnd = contentStart() + scrollBeats_ + (w - keyWidth) / pixelsPerBeat_;
        for (int bar = rulerBars.barAt (contentStart() + scrollBeats_); rulerBars.barStart (bar) < rulerEnd; ++bar)
        {
            if (pixelsPerBeat_ * perBar < 36.0 && bar % 2 != 0)
                continue;
            const auto x = beatToX (rulerBars.barStart (bar) - contentStart());
            if (! touchesX ((float) x, (float) x + 46.0f))
                continue;
            const auto absoluteBar = bar + 1;
            g.setColour (theme::textDim);
            g.fillRect (x, rulerHeight - 7.0f, 1.0f, 7.0f);
            g.drawText (juce::String (absoluteBar), juce::Rectangle<float> (x + 4.0f, 9.0f, 40.0f, rulerHeight - 11.0f),
                        juce::Justification::centredLeft);
        }

        const auto px = beatToX (localPlayhead());
        juce::Path tri;
        tri.addTriangle (px - 6.0f, rulerHeight - 11.0f, px + 6.0f, rulerHeight - 11.0f, px, rulerHeight - 1.0f);
        g.setColour (theme::playhead);
        g.fillPath (tri);

        // 리전 끝 손잡이: 여기를 잡고 당기면 리전이 길어진다 (트랙 화면으로 나가지 않아도 되게)
        if (const auto r = clipEndHandle(); ! r.isEmpty())
            trimhandle::draw (g, r, drag_ == Drag::clipEnd);
    }

    g.setColour (theme::separator);
    g.fillRect (0.0f, rulerHeight - 1.0f, w, 1.0f);
    if (drag_ == Drag::clipEnd && moved_)
        trimhandle::drawReadout (g, clipEndHandle(), trimhandle::lengthText (ghostClipEnd_ - clipFrom(), session_.beatsPerBarAt (contentStart() + clipFrom())),
                                 { keyWidth, rulerHeight + 2.0f, w - keyWidth, h - rulerHeight - 4.0f });

    // 왼쪽 건반
    if (dirty.getX() < keyWidth)
    {
        g.setColour (juce::Colour (0xffdcdce0));
        g.fillRect (0.0f, rulerHeight, keyWidth, h - rulerHeight);
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (juce::Rectangle<float> (0.0f, rulerHeight, keyWidth, h - rulerHeight).toNearestInt());
        g.setFont (theme::small (juce::jmin (10.5f, rowH - 2.0f), true));
        const auto drumTrack = isDrumTrack();

        for (int p = lowPitch; p <= highPitch; ++p)
        {
            const auto y = pitchToY (p);

            if (p == previewPitch_)
            {
                g.setColour (theme::blue);
                g.fillRect (0.0f, y, keyWidth, rowH);
            }

            // 드럼 트랙: 건반 대신 드럼 이름
            if (const auto name = drumTrack ? drums::noteName (p) : juce::String(); name.isNotEmpty())
            {
                g.setColour (juce::Colour (0xff8a8a90).withAlpha (0.45f));
                g.fillRect (0.0f, y + rowH - 1.0f, keyWidth, 1.0f);
                if (rowH >= 9.0f)
                {
                    g.setColour (p == previewPitch_ ? juce::Colours::white : juce::Colour (0xff3a3a3e));
                    g.drawText (name, juce::Rectangle<float> (3.0f, y, keyWidth - 5.0f, rowH), juce::Justification::centredLeft, true);
                }
                continue;
            }

            if (isBlackKey (p))
            {
                g.setColour (p == previewPitch_ ? theme::blue.darker (0.4f) : juce::Colour (0xff1a1a1c));
                g.fillRoundedRectangle (juce::Rectangle<float> (0.0f, y + 1.0f, keyWidth * 0.6f, rowH - 2.0f), 2.0f);
            }
            else if ((p % 12) == 4 || (p % 12) == 11 || (p % 12) == 0)
            {
                g.setColour (juce::Colour (0xff8a8a90));
                g.fillRect (0.0f, y + (p % 12 == 0 ? rowH - 1.0f : 0.0f), keyWidth, 1.0f);
            }

            if (p % 12 == 0 && rowH >= 10.0f)
            {
                g.setColour (juce::Colour (0xff3a3a3e));
                g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 3),
                            juce::Rectangle<float> (0.0f, y, keyWidth - 5.0f, rowH), juce::Justification::centredRight);
            }
        }
    }

    g.setColour (theme::surface);
    g.fillRect (0.0f, 0.0f, keyWidth - 1.0f, rulerHeight - 1.0f);
    g.setColour (theme::separator);
    g.fillRect (keyWidth - 1.0f, 0.0f, 1.0f, h);

    if (list() == nullptr)
    {
        g.setColour (theme::textDim);
        g.setFont (theme::font (15.0f));
        auto* track = session_.selectedTrack();
        const auto hint = session_.clipToOpen() != nullptr
                              ? u8 ("여기를 누르면 “") + track->getName() + u8 ("” 트랙의 클립이 열려요.")
                              : u8 ("위쪽 트랙의 빈 곳을 두 번 누르면 새 클립이 생겨요.");
        g.drawFittedText (hint,
                          getLocalBounds().withTrimmedLeft ((int) keyWidth).withTrimmedTop ((int) rulerHeight).reduced (20),
                          juce::Justification::centred, 3);
    }
}

} // namespace pd

namespace pd
{

bool PianoRoll::isDrumTrack() const
{
    auto* clip = session_.selectedClip();
    auto* track = clip != nullptr ? dynamic_cast<te::AudioTrack*> (clip->getTrack()) : session_.selectedTrack();
    return track != nullptr && session_.drumKit (*track).isNotEmpty();
}

bool PianoRoll::isSinging() const
{
    auto* clip = session_.selectedClip();
    auto* track = clip != nullptr ? clip->getAudioTrack() : nullptr;
    return track != nullptr && voicescore::voiceOf (session_, *track) != nullptr;
}

void PianoRoll::editLyrics()
{
    pruneSelection();
    if (auto* clip = session_.selectedClip(); clip != nullptr && onLyrics)
        onLyrics (*clip, { selection_.begin(), selection_.end() });
}

ArticulationSource* PianoRoll::articulationSource() const
{
    if (auto* clip = session_.selectedClip())
        if (auto* track = clip->getAudioTrack())
            return articulations::sourceFor (session_, *track);
    return nullptr;
}

int PianoRoll::commonArticulation (const std::set<te::MidiNote*>& notes) const
{
    int common = -1;
    for (auto* n : notes)
    {
        if (! exists (n))
            continue;
        const auto a = articulations::get (*n);
        if (common == -1)
            common = a;
        else if (common != a)
            return -1;
    }
    return common;
}

void PianoRoll::setSelectionArticulation (int articulation)
{
    pruneSelection();
    if (selection_.empty())
        return;
    auto& um = session_.undoManager();
    um.beginNewTransaction ("Set articulation");
    ++editCount_;
    for (auto* n : selection_)
        articulations::set (*n, articulation, &um);
    repaint();
}

} // namespace pd
