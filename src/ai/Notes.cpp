// 음을 적고 다듬는 도구: write_notes · edit_notes
#include "Hands.h"
#include "../engine/VoiceScore.h"
#include "../plugins/drums/DrumKit.h"
#include "../plugins/voice/Lyrics.h"

namespace pd::ai
{

namespace
{
    constexpr double close = 1.0e-4;

    juce::String notesText (int n) { return juce::String (n) + (n == 1 ? " note" : " notes"); }

    /** 스윙: 짝마다 둘째 칸을 늦춘다. 100 이면 셋잇단 느낌 (칸의 3분의 1). 칸은 16분음이 하나라도 엇박에 있으면 16분음, 아니면 8분음 */
    struct Swing
    {
        Swing (const BarMap& m, const std::vector<double>& beats, double amount) : map (m), push (amount / 100.0)
        {
            for (const auto b : beats)
                if (std::abs (inPair (b, 0.25) - 0.25) < 0.02)
                    step = 0.25;
        }
        double inPair (double beat, double size) const { return std::fmod (beat - map.floorToBar (beat + close) + close, size * 2.0) - close; }
        double operator() (double beat) const { return push > 0.0 && std::abs (inPair (beat, step) - step) < 0.02 ? beat + push * step / 3.0 : beat; }

        const BarMap& map;
        const double push;
        double step = 0.5;
    };

    /** 사람이 친 듯 살짝 어긋나게. 같은 자리의 같은 음은 언제나 같은 만큼 (다시 불러도 결과가 같다) */
    struct Human
    {
        Human (double beat, int pitch, double amount, double bpm) : amount01 (amount / 100.0), beatsPerSecond (bpm / 60.0), random ((juce::int64) std::llround (beat * 960.0) * 7919 + pitch * 131)
        {
            random.nextInt();
        }
        double shift() { return amount01 * 0.02 * beatsPerSecond * (random.nextDouble() + random.nextDouble() - 1.0); }
        int velocity() { return juce::roundToInt (amount01 * 24.0 * (random.nextDouble() + random.nextDouble() - 1.0)); }
        const double amount01, beatsPerSecond;
        juce::Random random;
    };

    int floorDiv (int a, int b) { return (a >= 0 ? a : a - b + 1) / b; }

    /** 조의 음계를 따라 steps 칸 옮긴 음. 음계 밖의 음은 같은 만큼 비껴 있는 채로 */
    int alongScale (int pitch, int steps, int root, bool minor)
    {
        static const int majorScale[] = { 0, 2, 4, 5, 7, 9, 11 }, minorScale[] = { 0, 2, 3, 5, 7, 8, 10 };
        const auto* scale = minor ? minorScale : majorScale;
        const auto octave = floorDiv (pitch - root, 12), within = pitch - root - octave * 12;
        int degree = 0;
        for (int i = 0; i < 7; ++i)
            if (scale[i] <= within)
                degree = i;
        const auto target = degree + steps, up = floorDiv (target, 7);
        return root + (octave + up) * 12 + scale[target - up * 7] + (within - scale[degree]);
    }
}

//==============================================================================
std::vector<Tools::Impl::Found> Tools::Impl::notesIn (te::AudioTrack& t, double from, double to) const
{
    std::vector<Found> out;
    for (auto* c : t.getClips())
        if (auto* midi = dynamic_cast<te::MidiClip*> (c))
        {
            const auto start = session.clipStartBeat (*midi), end = start + session.clipLengthBeats (*midi), content = session.clipContentStart (*midi);
            if (end <= from + close || start >= to - close)
                continue;
            for (auto* n : midi->getSequence().getNotes())
            {
                const auto at = content + n->getStartBeat().inBeats();
                if (at >= start - close && at < end - close && at >= from - close && at < to - close)
                    out.push_back ({ midi, n, at });
            }
        }
    std::stable_sort (out.begin(), out.end(), [] (const Found& a, const Found& b) { return a.beat < b.beat - close || (std::abs (a.beat - b.beat) <= close && a.note->getNoteNumber() < b.note->getNoteNumber()); });
    return out;
}

std::vector<text::Note> Tools::Impl::asText (const std::vector<Found>& found)
{
    std::vector<text::Note> out;
    for (const auto& f : found)
        out.push_back ({ f.beat, f.note->getLengthBeats().inBeats(), f.note->getNoteNumber(), f.note->getVelocity(), voicescore::get (*f.note) });
    return out;
}

std::vector<te::MidiClip*> Tools::Impl::regionsOver (te::AudioTrack& t, double from, double to)
{
    std::vector<te::MidiClip*> here;
    for (auto* c : t.getClips())
        if (auto* midi = dynamic_cast<te::MidiClip*> (c))
            if (session.clipStartBeat (*midi) < to - close && session.clipStartBeat (*midi) + session.clipLengthBeats (*midi) > from + close)
                here.push_back (midi);
    const auto byStart = [this] (te::MidiClip* a, te::MidiClip* b) { return session.clipStartBeat (*a) < session.clipStartBeat (*b); };
    std::sort (here.begin(), here.end(), byStart);

    std::vector<te::MidiClip*> out;
    auto cursor = from;
    const auto fill = [&] (double until)
    {
        if (until - cursor < close)
            return;
        // 비어 있는 리전이 바로 앞에 있으면 (새 곡의 빈 리전) 하나 더 만들지 않고 그것을 늘인다
        if (! out.empty() && out.back()->getSequence().getNumNotes() == 0 && std::abs (session.clipStartBeat (*out.back()) + session.clipLengthBeats (*out.back()) - cursor) < close)
            session.resizeClip (*out.back(), until - session.clipStartBeat (*out.back()));
        else if (auto* made = session.createClip (t, cursor, until - cursor))
            out.push_back (made);
        else
            throw Problem { "Couldn't make a region on " + named (t) + "." };
        cursor = until;
    };
    for (auto* c : here)
    {
        if (session.isSessionPlayer (*c))
            session.forgetPlayer (*c); // 고친 음이 다시 연주하면서 사라지지 않게
        fill (session.clipStartBeat (*c));
        out.push_back (c);
        cursor = juce::jmax (cursor, session.clipStartBeat (*c) + session.clipLengthBeats (*c));
    }
    fill (to);
    return out;
}

int Tools::Impl::put (te::AudioTrack& t, const std::vector<text::Note>& notes, const std::vector<te::MidiClip*>& clips)
{
    juce::ignoreUnused (t);
    auto* um = &session.undoManager();
    int count = 0;
    for (const auto& n : notes)
        for (auto* c : clips)
        {
            const auto start = session.clipStartBeat (*c), end = start + session.clipLengthBeats (*c);
            if (n.beat < start - close || n.beat >= end - close)
                continue;
            if (auto* made = c->getSequence().addNote (juce::jlimit (0, 127, n.pitch), beatPos (juce::jmax (0.0, n.beat - session.clipContentStart (*c))), beatLen (juce::jmax (1.0 / 64.0, n.length)),
                                                       juce::jlimit (1, 127, n.velocity), 0, um))
            {
                if (n.lyric.isNotEmpty())
                    voicescore::set (*made, n.lyric, um);
                ++count;
            }
            break;
        }
    return count;
}

int Tools::Impl::clearNotes (te::AudioTrack& t, double from, double to)
{
    auto* um = &session.undoManager();
    // 앞에서 시작해 걸쳐 있는 음은 여기서 끊는다 (길게 깔아 둔 화음이 새로 적은 음과 겹치지 않게)
    for (const auto& f : notesIn (t, 0.0, from))
        if (f.beat + f.note->getLengthBeats().inBeats() > from + close)
            f.note->setStartAndLength (f.note->getStartBeat(), beatLen (from - f.beat), um);
    const auto old = notesIn (t, from, to);
    for (const auto& f : old)
        f.clip->getSequence().removeNote (*f.note, um);
    return (int) old.size();
}

std::function<bool (int)> Tools::Impl::pitchFilter (const juce::String& given) const
{
    if (given.trim().isEmpty())
        return [] (int) { return true; };
    std::vector<std::pair<int, int>> ranges;
    for (const auto& raw : juce::StringArray::fromTokens (given, ",;", {}))
    {
        const auto part = raw.trim();
        if (part.isEmpty())
            continue;
        if (const auto one = text::readPitch (part); one.has_value())
        {
            ranges.push_back ({ *one, *one });
            continue;
        }
        bool ok = false;
        for (int i = 1; i < part.length() - 1 && ! ok; ++i)
            if (part[i] == '-' || part[i] == '~')
            {
                const auto low = text::readPitch (part.substring (0, i)), high = text::readPitch (part.substring (i + 1));
                if (low.has_value() && high.has_value())
                {
                    ranges.push_back ({ juce::jmin (*low, *high), juce::jmax (*low, *high) });
                    ok = true;
                }
            }
        if (! ok)
            throw Problem { "Can't read \"" + part + "\" in pitches. Write names (C3, hat) separated by commas, or a range (C2-B2)." };
    }
    return [ranges] (int pitch) { return std::any_of (ranges.begin(), ranges.end(), [pitch] (const auto& r) { return pitch >= r.first && pitch <= r.second; }); };
}

//==============================================================================
Answer Tools::Impl::writeNotes (const Args& a)
{
    auto& t = noteTrack (a.text ("track"));
    const auto given = (a.has ("grid") ? 1 : 0) + (a.has ("phrase") ? 1 : 0) + (a.has ("notes") ? 1 : 0);
    if (given != 1)
        throw Problem { given == 0 ? "Give the notes as grid, phrase or notes." : "Use only one of grid, phrase and notes in a call." };

    const auto bars = map();
    const auto from = position (a, "from", 0.0);
    auto parsed = a.has ("grid") ? text::readGrid (bars, from, a.has ("step") ? (std::abs (a.number ("step") - 1.0 / 3.0) < 0.004 ? 1.0 / 3.0 : a.number ("step")) : 0.25, a.raw ("grid"))
                : a.has ("phrase") ? text::readPhrase (bars, from, a.raw ("phrase"))
                                   : text::readEvents (bars, a.raw ("notes"));
    if (! parsed.ok())
        throw Problem { parsed.error };

    const auto free = a.has ("notes"); // 하나하나 적은 음은 닿은 마디를 통째로 바꾼다
    const auto start = free ? bars.floorToBar (parsed.from + close) : parsed.from;
    const auto block = (free ? bars.ceilToBar (parsed.end - close) : parsed.end) - start;
    const auto times = a.whole ("times", 1);
    auto notes = parsed.notes;
    for (int i = 1; i < times; ++i)
        for (auto n : parsed.notes)
        {
            n.beat += block * i;
            notes.push_back (n);
        }
    if (notes.size() > 6000)
        throw Problem { "That is " + juce::String ((int) notes.size()) + " notes in one call. Write at most 6000 at a time." };
    const auto end = start + block * times;
    if (bars.barAt (end) > 2000)
        throw Problem { "That reaches past bar 2000. Check the positions." };

    if (a.number ("swing") > 0.0)
    {
        std::vector<double> beats;
        for (const auto& n : notes)
            beats.push_back (n.beat);
        const Swing swing (bars, beats, a.number ("swing"));
        for (auto& n : notes)
            n.beat = swing (n.beat);
    }
    if (a.number ("humanize") > 0.0)
        for (auto& n : notes)
        {
            Human human (n.beat, n.pitch, a.number ("humanize"), session.bpmAt (n.beat));
            n.beat = juce::jlimit (start, end - 1.0 / 64.0, n.beat + human.shift());
            n.velocity = juce::jlimit (1, 127, n.velocity + human.velocity());
        }

    int written = 0, replaced = 0, sung = 0;
    std::vector<te::MidiClip*> clips;
    change ("write_notes", { &t }, [&]
    {
        clips = regionsOver (t, bars.floorToBar (start + close), bars.ceilToBar (end - close));
        if (! a.flag ("keep"))
            replaced = clearNotes (t, start, end);
        written = put (t, notes, clips);
        if (written < (int) notes.size())
            throw Problem { "Only " + juce::String (written) + " of " + juce::String ((int) notes.size()) + " notes fit on the track." };
        if (a.has ("lyrics"))
        {
            // 화음이면 맨 위 음이 부른다
            const auto found = notesIn (t, start, end);
            std::vector<te::MidiNote*> singing;
            for (const auto i : text::singableOrder (asText (found)))
                singing.push_back (found[i].note);
            sung = voicescore::spread (singing, a.text ("lyrics"), &session.undoManager());
        }
    });
    session.select (&t, clips.empty() ? nullptr : clips.front());

    Answer out;
    juce::StringArray ids;
    for (auto* c : clips)
        ids.add (id (*c));
    juce::String s;
    s << "Wrote " << notesText (written) << " on " << named (t) << ", " << range (start, end) << " (" << (ids.size() == 1 ? "region " : "regions ") << ids.joinIntoString (", ") << ").";
    if (replaced > 0)
        s << " Replaced " << notesText (replaced) << ".";

    const auto sound = sounds_::of (session, t);
    if (sound.kind == sounds_::Sound::Kind::voice || voicescore::voiceOf (session, t) != nullptr)
    {
        if (a.has ("lyrics"))
        {
            const auto syllables = (int) voice::lyrics::split (a.text ("lyrics").toStdString()).size();
            const auto places = (int) text::singableOrder (notes).size();
            if (syllables > places)
                s << " The words have " << syllables << " syllables but there are only " << places << " notes, so the last " << (syllables - sung) << " are left out.";
            else if (syllables < places)
                s << " The words end after " << syllables << " of " << places << " notes; the rest hold the last vowel.";
        }
        else
            s << " It sings \"la\" until the notes have lyrics.";
    }
    else if (isDrumTrack (t))
    {
        if (const auto kit = drums::DrumKit::get (session.drumKit (t)))
        {
            juce::StringArray silent;
            for (const auto& n : parsed.notes)
                if (kit->padOf[(size_t) juce::jlimit (0, 127, n.pitch)] < 0)
                    silent.addIfNotAlreadyThere (text::drumName (n.pitch).isNotEmpty() ? text::drumName (n.pitch) : text::pitchName (n.pitch));
            if (! silent.isEmpty())
                s << " This kit makes no sound on: " << silent.joinIntoString (", ") << ".";
        }
    }
    else if (sound.lowest > 0 || sound.highest < 127)
    {
        int below = 0, above = 0;
        for (const auto& n : notes)
        {
            below += n.pitch < sound.lowest ? 1 : 0;
            above += n.pitch > sound.highest ? 1 : 0;
        }
        if (below + above > 0)
            s << " " << notesText (below + above) << (below + above == 1 ? " lies" : " lie") << " outside the comfortable range of " << sound.name << " (" << text::pitchName (sound.lowest) << " to " << text::pitchName (sound.highest) << ").";
    }
    out.text = s;
    out.said = juce::String::fromUTF8 ("'") + brief (t.getName()) + juce::String::fromUTF8 ("' 에 음 ") + juce::String (written) + juce::String::fromUTF8 ("개를 적었어요");
    return out;
}

//==============================================================================
Answer Tools::Impl::editNotes (const Args& a)
{
    auto& t = noteTrack (a.text ("track"));
    const auto from = position (a, "from", 0.0), to = position (a, "to", juce::jmax (songEnd(), from + 1.0));
    if (to <= from)
        throw Problem { "\"to\" (" + at (to) + ") must come after \"from\" (" + at (from) + ")." };
    static const char* const what[] = { "transpose", "quantize", "swing", "humanize", "velocity", "velocity_change", "length", "length_scale", "legato", "move", "lyrics" };
    if (std::none_of (std::begin (what), std::end (what), [&] (const char* w) { return a.has (w); }))
        throw Problem { "Say what to change: transpose, quantize, swing, humanize, velocity, velocity_change, length, length_scale, legato, move or lyrics." };
    const auto grid = std::abs (a.number ("quantize") - 1.0 / 3.0) < 0.004 ? 1.0 / 3.0 : std::abs (a.number ("quantize") - 1.0 / 6.0) < 0.004 ? 1.0 / 6.0 : a.number ("quantize");
    if (a.has ("quantize") && (grid < 1.0 / 32.0 || grid > 8.0))
        throw Problem { "quantize is a grid in quarter notes: 0.25 for sixteenths, 0.5 for eighths, 0.3333 for triplets." };

    const auto wanted = pitchFilter (a.text ("pitches"));
    const auto bars = map();
    int touched = 0;
    double latest = 0.0;
    change ("edit_notes", { &t }, [&]
    {
        auto found = notesIn (t, from, to);
        std::erase_if (found, [&] (const Found& f) { return ! wanted (f.note->getNoteNumber()); });
        if (found.empty())
            throw Problem { named (t) + " has no such notes from " + range (from, to) + "." };
        touched = (int) found.size();
        for (auto& f : found)
            if (session.isSessionPlayer (*f.clip))
                session.forgetPlayer (*f.clip);

        auto notes = asText (found);
        const auto sixteenths = [&]
        {
            std::vector<double> beats;
            for (const auto& n : notes)
                beats.push_back (n.beat);
            return beats;
        };
        for (auto& n : notes)
        {
            if (a.has ("move"))
                n.beat = juce::jmax (0.0, n.beat + a.number ("move"));
            if (a.has ("transpose"))
            {
                const auto moved = a.flag ("in_key") ? alongScale (n.pitch, a.whole ("transpose"), session.keyRoot(), session.keyIsMinor()) : n.pitch + a.whole ("transpose");
                if (moved < 0 || moved > 127)
                    throw Problem { "Transposing by " + juce::String (a.whole ("transpose")) + " takes " + text::pitchName (n.pitch) + " out of the MIDI range." };
                n.pitch = moved;
            }
            if (a.has ("quantize"))
            {
                const auto bar = bars.floorToBar (n.beat + close);
                n.beat += (bar + std::round ((n.beat - bar) / grid) * grid - n.beat) * a.number ("strength", 100.0) / 100.0;
            }
        }
        if (a.number ("swing") > 0.0)
        {
            const Swing swing (bars, sixteenths(), a.number ("swing"));
            for (auto& n : notes)
                n.beat = swing (n.beat);
        }
        for (auto& n : notes)
        {
            if (a.has ("velocity"))
                n.velocity = a.whole ("velocity");
            n.velocity = juce::jlimit (1, 127, n.velocity + a.whole ("velocity_change"));
            if (a.has ("length"))
                n.length = a.number ("length");
            n.length = juce::jmax (1.0 / 64.0, n.length * a.number ("length_scale", 1.0));
            if (a.number ("humanize") > 0.0)
            {
                Human human (n.beat, n.pitch, a.number ("humanize"), session.bpmAt (n.beat));
                n.beat = juce::jmax (0.0, n.beat + human.shift());
                n.velocity = juce::jlimit (1, 127, n.velocity + human.velocity());
            }
        }
        if (a.flag ("legato"))
            for (auto& n : notes)
            {
                auto next = 1.0e9;
                for (const auto& m : notes)
                    if (m.beat > n.beat + 0.05)
                        next = juce::jmin (next, m.beat);
                if (next < 1.0e9)
                    n.length = next - n.beat;
            }

        // 제 리전 안에 남는 음은 그 자리에서 고치고 (주법 · 가사 · 확률이 그대로 남는다), 밖으로 나가는 음은 옮겨 적는다
        auto* um = &session.undoManager();
        std::vector<std::pair<juce::ValueTree, double>> leaving;
        for (size_t i = 0; i < found.size(); ++i)
        {
            auto& f = found[i];
            const auto& n = notes[i];
            latest = juce::jmax (latest, n.beat + n.length);
            const auto start = session.clipStartBeat (*f.clip), end = start + session.clipLengthBeats (*f.clip);
            if (f.note->getNoteNumber() != n.pitch)
                f.note->setNoteNumber (n.pitch, um);
            if (f.note->getVelocity() != n.velocity)
                f.note->setVelocity (n.velocity, um);
            const auto inside = juce::jlimit (start, juce::jmax (start, end - 1.0 / 64.0), n.beat);
            if (std::abs (inside - n.beat) < 0.06) // 다듬다가 리전 끝을 살짝 넘은 것은 안에 붙잡아 둔다
                f.note->setStartAndLength (beatPos (juce::jmax (0.0, inside - session.clipContentStart (*f.clip))), beatLen (n.length), um);
            else
            {
                f.note->setStartAndLength (f.note->getStartBeat(), beatLen (n.length), um);
                leaving.push_back ({ f.note->state.createCopy(), n.beat });
                f.clip->getSequence().removeNote (*f.note, um);
            }
        }
        if (! leaving.empty())
        {
            auto first = 1.0e9, last = 0.0;
            for (const auto& [state, beat] : leaving)
            {
                juce::ignoreUnused (state);
                first = juce::jmin (first, beat);
                last = juce::jmax (last, beat);
            }
            const auto clips = regionsOver (t, bars.floorToBar (first + close), bars.ceilToBar (last + 1.0 / 64.0));
            for (auto& [state, beat] : leaving)
                for (auto* c : clips)
                    if (beat >= session.clipStartBeat (*c) - close && beat < session.clipStartBeat (*c) + session.clipLengthBeats (*c) - close)
                    {
                        te::MidiNote moved (state);
                        moved.setStartAndLength (beatPos (juce::jmax (0.0, beat - session.clipContentStart (*c))), moved.getLengthBeats(), nullptr);
                        c->getSequence().addNote (moved, um);
                        break;
                    }
        }
        if (a.has ("lyrics"))
        {
            auto after = notesIn (t, a.has ("move") ? juce::jmax (0.0, from + a.number ("move")) : from, juce::jmax (to, latest + 1.0));
            std::erase_if (after, [&] (const Found& f) { return ! a.has ("transpose") && ! wanted (f.note->getNoteNumber()); });
            if ((int) after.size() > touched)
                after.resize ((size_t) touched);
            std::vector<te::MidiNote*> singing;
            for (const auto i : text::singableOrder (asText (after)))
                singing.push_back (after[i].note);
            voicescore::spread (singing, a.text ("lyrics"), um);
        }
    });

    Answer out;
    out.text = "Changed " + notesText (touched) + " on " + named (t) + ".";
    out.said = juce::String::fromUTF8 ("'") + brief (t.getName()) + juce::String::fromUTF8 ("' 의 음 ") + juce::String (touched) + juce::String::fromUTF8 ("개를 다듬었어요");
    return out;
}

} // namespace pd::ai
