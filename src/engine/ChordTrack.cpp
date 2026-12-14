#include "Session.h"
#include <juce_dsp/juce_dsp.h>

namespace pd
{

// 코드 트랙: 프로젝트 안의 우리 목록(PDCHORDS)에 박 자리로 적어 둔다.
static const juce::Identifier chordsId { "PDCHORDS" }, chordId { "CHORD" }, chordBeatId { "beat" }, chordRootId { "root" },
    chordQualityId { "quality" }, chordBassId { "bass" }, chordShownId { "shown" };

static std::vector<juce::ValueTree> storedChords (const juce::ValueTree& editState)
{
    std::vector<juce::ValueTree> items;
    for (const auto& c : editState.getChildWithName (chordsId))
        if (c.hasType (chordId))
            items.push_back (c);
    std::stable_sort (items.begin(), items.end(), [] (const juce::ValueTree& a, const juce::ValueTree& b)
    {
        return (double) a[chordBeatId] < (double) b[chordBeatId];
    });
    return items;
}

static Session::ChordEvent toEvent (const juce::ValueTree& v)
{
    Session::ChordEvent e;
    e.beat = juce::jmax (0.0, (double) v[chordBeatId]);
    e.chord.root = juce::jlimit (0, 11, (int) v[chordRootId]);
    e.chord.quality = chords::qualityFromId (v[chordQualityId].toString()).value_or (chords::Quality::major);
    e.chord.bass = v.hasProperty (chordBassId) ? juce::jlimit (-1, 11, (int) v[chordBassId]) : -1;
    return e;
}

static void writeChord (juce::ValueTree& item, const chords::Chord& c, juce::UndoManager* um)
{
    item.setProperty (chordRootId, ((c.root % 12) + 12) % 12, um);
    item.setProperty (chordQualityId, juce::String (chords::info (c.quality).id), um);
    if (c.bass >= 0 && c.bass % 12 != c.root % 12)
        item.setProperty (chordBassId, c.bass % 12, um);
    else
        item.removeProperty (chordBassId, um);
}

std::vector<Session::ChordEvent> Session::chordEvents() const
{
    std::vector<ChordEvent> out;
    for (const auto& item : storedChords (edit_->state))
        out.push_back (toEvent (item));
    return out;
}

int Session::chordIndexAt (double beat) const
{
    const auto all = chordEvents();
    for (int i = (int) all.size(); --i >= 0;)
        if (all[(size_t) i].beat <= beat + 1.0e-9)
            return beat < chordEndBeat (i) - 1.0e-9 ? i : -1;
    return -1;
}

double Session::chordEndBeat (int index) const
{
    const auto all = chordEvents();
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return 0.0;
    if (index + 1 < (int) all.size())
        return all[(size_t) index + 1].beat;
    const auto map = barMap();
    return map.barStart (map.barAt (all[(size_t) index].beat + 1.0e-6) + 1); // 마지막 코드는 그 마디 끝까지
}

static int indexOfBeat (const std::vector<Session::ChordEvent>& all, double beat)
{
    for (size_t i = 0; i < all.size(); ++i)
        if (std::abs (all[i].beat - beat) < 1.0e-6)
            return (int) i;
    return -1;
}

int Session::setChord (double beat, const chords::Chord& chord)
{
    beat = juce::jmax (0.0, beat);
    newTransaction ("Chord");
    auto list = edit_->state.getOrCreateChildWithName (chordsId, &undoManager());
    juce::ValueTree item;
    for (const auto& c : storedChords (edit_->state))
        if (std::abs ((double) c[chordBeatId] - beat) < 1.0e-6)
            item = c;
    if (! item.isValid())
    {
        item = juce::ValueTree (chordId);
        item.setProperty (chordBeatId, beat, nullptr);
        writeChord (item, chord, nullptr);
        list.addChild (item, -1, &undoManager());
    }
    else
        writeChord (item, chord, &undoManager());
    if (! (bool) list[chordShownId])
        list.setProperty (chordShownId, true, nullptr);
    for (auto* l : listeners_.getListeners()) l->selectionChanged(); // 화면이 코드 줄을 다시 그리도록
    return indexOfBeat (chordEvents(), beat);
}

int Session::moveChord (int index, double toBeat)
{
    auto items = storedChords (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) items.size()))
        return index;
    toBeat = juce::jmax (0.0, toBeat);
    auto item = items[(size_t) index];
    if (std::abs ((double) item[chordBeatId] - toBeat) < 1.0e-6)
        return index;
    newTransaction ("Move Chord");
    for (auto& other : items)
        if (other != item && std::abs ((double) other[chordBeatId] - toBeat) < 1.0e-6)
            other.getParent().removeChild (other, &undoManager()); // 그 자리의 코드는 덮는다
    item.setProperty (chordBeatId, toBeat, &undoManager());
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
    return indexOfBeat (chordEvents(), toBeat);
}

void Session::removeChord (int index)
{
    auto items = storedChords (edit_->state);
    if (! juce::isPositiveAndBelow (index, (int) items.size()))
        return;
    newTransaction ("Delete Chord");
    auto item = items[(size_t) index];
    item.getParent().removeChild (item, &undoManager());
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
}

int Session::clearChords (double from, double to)
{
    int removed = 0;
    for (auto& item : storedChords (edit_->state))
    {
        const auto beat = (double) item[chordBeatId];
        if (beat >= from - 1.0e-6 && beat < to - 1.0e-6)
        {
            if (removed == 0)
                newTransaction ("Delete Chords");
            item.getParent().removeChild (item, &undoManager());
            ++removed;
        }
    }
    if (removed > 0)
        for (auto* l : listeners_.getListeners()) l->selectionChanged();
    return removed;
}

int Session::addChordsPerBar (double startBeat, const std::vector<chords::Chord>& list)
{
    if (list.empty())
        return 0;
    const auto map = barMap();
    const auto first = map.barAt (juce::jmax (0.0, startBeat) + 1.0e-6);
    batch ("Chord progression", [&]
    {
        clearChords (map.barStart (first), map.barStart (first + (int) list.size()));
        for (size_t i = 0; i < list.size(); ++i)
            setChord (map.barStart (first + (int) i), list[i]);
    });
    return (int) list.size();
}

bool Session::chordTrackShown() const { return (bool) edit_->state.getChildWithName (chordsId)[chordShownId]; }

void Session::setChordTrackShown (bool shown)
{
    if (shown == chordTrackShown())
        return;
    edit_->state.getOrCreateChildWithName (chordsId, nullptr).setProperty (chordShownId, shown, nullptr); // 보기 설정이라 되돌리기에 넣지 않는다
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
}

bool Session::chordsUseFlats() const { return chords::keyPrefersFlats (keyRoot(), keyIsMinor()); }

//==============================================================================
// Chord Finder

std::pair<std::array<double, 12>, int> Session::chromaOf (const float* samples, int numSamples, double sampleRate)
{
    std::array<double, 12> chroma {};
    std::array<double, 12> low {};
    constexpr int order = 13, size = 1 << order; // 8192 점: 44.1 kHz 에서 5.4 Hz 간격 (낮은 음도 가른다)
    juce::dsp::FFT fft (order);
    std::vector<float> window ((size_t) size), buffer ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (size - 1));

    const auto hop = size / 2;
    const auto frames = numSamples >= size ? 1 + (numSamples - size) / hop : (numSamples > size / 4 ? 1 : 0);
    for (int f = 0; f < frames; ++f)
    {
        std::fill (buffer.begin(), buffer.end(), 0.0f);
        const auto start = f * hop;
        for (int i = 0; i < size && start + i < numSamples; ++i)
            buffer[(size_t) i] = samples[start + i] * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (buffer.data());
        for (int bin = 1; bin < size / 2; ++bin)
        {
            const auto hz = (double) bin * sampleRate / (double) size;
            if (hz < 50.0 || hz > 2500.0)
                continue;
            const auto midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
            const auto nearest = std::round (midi);
            if (std::abs (midi - nearest) > 0.35)
                continue; // 반음 사이에 걸친 칸은 버린다
            const auto magnitude = (double) buffer[(size_t) bin];
            const auto pc = ((int) nearest % 12 + 12) % 12;
            chroma[(size_t) pc] += magnitude;
            if (hz < 200.0)
                low[(size_t) pc] += magnitude * (1.0 - 0.003 * (hz - 50.0));
        }
    }
    int lowest = -1;
    double best = 0.0;
    const auto loudest = *std::max_element (chroma.begin(), chroma.end());
    for (int pc = 0; pc < 12; ++pc)
        if (low[(size_t) pc] > best && low[(size_t) pc] > loudest * 0.05)
        {
            best = low[(size_t) pc];
            lowest = pc;
        }
    return { chroma, lowest };
}

int Session::detectChords (te::Clip& clip, double unitBeats)
{
    if (clip.getClipSlot() != nullptr)
        return 0; // Loop Grid 칸은 곡 위의 자리가 없다
    const auto start = clipStartBeat (clip), end = start + clipLengthBeats (clip);
    if (end - start < 0.25)
        return 0;

    // 1) 살펴볼 구간: 마디 격자에 맞춰 (0 = 반 마디, 박이 홀수인 마디는 통째로)
    const auto map = barMap();
    std::vector<std::pair<double, double>> segments;
    for (int bar = map.barAt (start + 1.0e-6); map.barStart (bar) < end - 1.0e-6; ++bar)
    {
        const auto b0 = map.barStart (bar), b1 = map.barStart (bar + 1);
        std::vector<double> cuts { b0 };
        if (unitBeats > 0.0)
            for (auto c = b0 + unitBeats; c < b1 - 1.0e-6; c += unitBeats)
                cuts.push_back (c);
        else if (std::abs (std::fmod (b1 - b0, 2.0)) < 1.0e-6)
            cuts.push_back (b0 + (b1 - b0) * 0.5);
        cuts.push_back (b1);
        for (size_t i = 0; i + 1 < cuts.size(); ++i)
        {
            const auto a = juce::jmax (start, cuts[i]), b = juce::jmin (end, cuts[i + 1]);
            if (b - a > 0.2)
                segments.push_back ({ a, b });
        }
    }

    // 2) 구간마다 음높이 무게
    std::vector<std::optional<chords::Chord>> found (segments.size());
    if (auto* midi = dynamic_cast<te::MidiClip*> (&clip))
    {
        const auto offset = midi->getOffsetInBeats().inBeats();
        auto& sequence = midi->getSequenceLooped();
        for (size_t s = 0; s < segments.size(); ++s)
        {
            const auto [a, b] = segments[s];
            std::array<double, 12> weights {};
            int lowestPitch = 128;
            for (auto* n : sequence.getNotes())
            {
                if (n->isMute())
                    continue;
                const auto n0 = start + n->getStartBeat().inBeats() - offset;
                const auto n1 = n0 + n->getLengthBeats().inBeats();
                const auto overlap = juce::jmin (b, n1) - juce::jmax (a, n0);
                if (overlap <= 1.0e-6)
                    continue;
                weights[(size_t) (n->getNoteNumber() % 12)] += overlap * (0.4 + 0.6 * n->getVelocity() / 127.0);
                if (overlap >= (b - a) * 0.25 && n->getNoteNumber() < lowestPitch)
                    lowestPitch = n->getNoteNumber();
            }
            found[s] = chords::detect (weights, lowestPitch < 128 ? lowestPitch % 12 : -1);
        }
    }
    else if (dynamic_cast<te::AudioClipBase*> (&clip) != nullptr)
    {
        // 리전의 소리 그대로 (늘이기·음높이·뒤집기 포함, 이펙트는 빼고)
        const auto file = renderClipToTempFile (clip, false, 0.0);
        std::unique_ptr<juce::AudioFormatReader> reader;
        if (auto in = std::make_unique<juce::FileInputStream> (file); in->openedOk())
            reader.reset (engine_.getAudioFileFormatManager().getWavFormat()->createReaderFor (in.release(), true));
        if (reader != nullptr)
        {
            const auto rate = reader->sampleRate;
            const auto clipStartSeconds = beatsToSeconds (start);
            for (size_t s = 0; s < segments.size(); ++s)
            {
                const auto [a, b] = segments[s];
                const auto from = (juce::int64) ((beatsToSeconds (a) - clipStartSeconds) * rate);
                const auto count = (int) juce::jmax ((juce::int64) 0, (juce::int64) ((beatsToSeconds (b) - clipStartSeconds) * rate) - from);
                if (count < 1024)
                    continue;
                juce::AudioBuffer<float> buffer ((int) reader->numChannels, count);
                reader->read (&buffer, 0, count, from, true, true);
                for (int ch = 1; ch < buffer.getNumChannels(); ++ch)
                    buffer.addFrom (0, 0, buffer, ch, 0, count);
                const auto [weights, lowest] = chromaOf (buffer.getReadPointer (0), count, rate);
                found[s] = chords::detect (weights, lowest);
            }
        }
        reader.reset();
        file.deleteFile();
    }

    // 3) 같은 코드가 이어지면 합치고, 못 찾은 구간은 앞 코드가 이어진다
    std::vector<ChordEvent> events;
    for (size_t s = 0; s < segments.size(); ++s)
        if (found[s] && (events.empty() || events.back().chord != *found[s]))
            events.push_back ({ segments[s].first, *found[s] });
    if (events.empty())
        return 0;

    batch ("Chord Finder", [&]
    {
        clearChords (start, end);
        for (const auto& e : events)
            setChord (e.beat, e.chord);
    });
    setChordTrackShown (true);
    return (int) events.size();
}

//==============================================================================
// 코드 트랙으로 리전 만들기

te::MidiClip* Session::createClipFromChords (te::AudioTrack& track, ChordStyle style)
{
    const auto all = chordEvents();
    if (all.empty() || isStack (track))
        return nullptr;

    auto from = floorToBar (all.front().beat);
    auto to = chordEndBeat ((int) all.size() - 1);
    if (loopEnabled() && loopEndBeat() > from + 1.0e-6 && loopStartBeat() < to - 1.0e-6)
    {
        from = loopStartBeat();
        to = loopEndBeat();
    }
    if (to - from < 0.5)
        return nullptr;

    static const char* names[] = { "Pad", "Rhythm", "Arpeggio", "Bass", "Bass 5th" };
    te::MidiClip* clip = nullptr;
    batch ("Chords to region", [&]
    {
        clip = createClip (track, from, to - from);
        if (clip == nullptr)
            return;
        clip->setName (juce::String::fromUTF8 ("코드 ") + names[(int) style]);
        auto& seq = clip->getSequence();
        const auto map = barMap();
        const auto add = [&] (int pitch, double beat, double length, int velocity)
        {
            if (beat < from - 1.0e-9 || beat >= to - 1.0e-9)
                return;
            length = juce::jmin (length, to - beat);
            if (length > 0.01)
                seq.addNote (juce::jlimit (0, 127, pitch), te::BeatPosition::fromBeats (beat - from), te::BeatDuration::fromBeats (length),
                             velocity, 0, &undoManager());
        };

        std::vector<int> previous;
        for (int i = 0; i < (int) all.size(); ++i)
        {
            const auto a = juce::jmax (from, all[(size_t) i].beat), b = juce::jmin (to, chordEndBeat (i));
            if (b - a < 1.0e-6)
                continue;
            const auto& chord = all[(size_t) i].chord;
            const auto hand = chords::voicing (chord, style == ChordStyle::arpeggio ? 64 : 62, previous);
            previous = hand;
            const auto bass = chords::bassNote (chord, 36);

            // 구간 안의 박 격자 (마디 처음부터 센다)
            const auto grid = [&] (double step, const std::function<void (double beat, double inBar)>& fn)
            {
                for (int bar = map.barAt (a + 1.0e-6); map.barStart (bar) < b - 1.0e-6; ++bar)
                {
                    const auto barStart = map.barStart (bar), barEnd = map.barStart (bar + 1);
                    for (auto t = barStart; t < barEnd - 1.0e-6; t += step)
                        if (t >= a - 1.0e-6 && t < b - 1.0e-6)
                            fn (t, t - barStart);
                }
            };

            switch (style)
            {
                case ChordStyle::pad:
                    for (auto pitch : hand)
                        add (pitch, a, b - a - 0.02, 88);
                    break;
                case ChordStyle::rhythm:
                    grid (0.5, [&] (double t, double inBar)
                    {
                        const auto onBeat = std::abs (inBar - std::round (inBar)) < 1.0e-6;
                        for (auto pitch : hand)
                            add (pitch, t, 0.34, onBeat ? (inBar < 1.0e-6 ? 104 : 94) : 78);
                    });
                    break;
                case ChordStyle::arpeggio:
                {
                    auto notes = hand;
                    notes.push_back (hand.front() + 12);
                    int step = 0;
                    grid (0.25, [&] (double t, double inBar)
                    {
                        const auto onBeat = std::abs (inBar - std::round (inBar)) < 1.0e-6;
                        add (notes[(size_t) (step++ % (int) notes.size())], t, 0.23, onBeat ? 96 : 76);
                    });
                    break;
                }
                case ChordStyle::bass:
                    grid (1.0, [&] (double t, double) { add (bass, t, 0.9, 104); });
                    break;
                case ChordStyle::bassFifth:
                {
                    int fifth = 7;
                    for (auto interval : chords::info (chord.quality).intervals)
                        if (interval == 6 || interval == 7 || interval == 8)
                            fifth = interval;
                    const auto rootBass = chords::bassNote ({ chord.root, chord.quality, -1 }, 36);
                    // 코드가 바뀐 자리부터 네 박 꼴: 베이스 음 · (2박 뒤) 근음 · 5도 · 옥타브
                    for (auto t = a; t < b - 1.0e-6; t += 0.5)
                    {
                        const auto at = std::fmod (t - a, 4.0);
                        if (at < 1.0e-6)
                            add (bass, t, 0.9, 108);
                        else if (std::abs (at - 1.5) < 1.0e-6)
                            add (rootBass, t, 0.4, 88);
                        else if (std::abs (at - 2.0) < 1.0e-6)
                            add (rootBass + fifth, t, 0.9, 100);
                        else if (std::abs (at - 3.0) < 1.0e-6)
                            add (rootBass + 12, t, 0.9, 96);
                    }
                    break;
                }
            }
        }
    });
    if (clip != nullptr)
        select (&track, clip);
    return clip;
}

} // namespace pd
