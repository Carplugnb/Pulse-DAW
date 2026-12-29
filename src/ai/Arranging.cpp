// 곡의 뼈대와 트랙 · 리전 · 마디: set_song · set_chords · add_tracks · change_tracks · edit_regions · arrange_bars · add_band_part · remove · undo · new_song · open_song
#include "Hands.h"
#include "../plugins/BuiltIns.h"

namespace pd::ai
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }
static constexpr double close = 1.0e-4;

//==============================================================================
void Tools::Impl::setKey (const juce::String& given)
{
    // "A minor" · "Am" · "F# major" · "Bb" · "가단조" 는 받지 않는다 (AI 가 적는 말만)
    auto s = given.trim();
    const auto lower = s.toLowerCase();
    const auto minor = lower.contains ("min") || (s.endsWithChar ('m') && ! lower.contains ("maj"));
    const auto root = s.initialSectionContainingOnly ("ABCDEFGabcdefg#b").trim();
    const auto pitch = root.isEmpty() ? std::nullopt : text::readPitch (root.substring (0, 1) + root.substring (1).initialSectionContainingOnly ("#b") + "4");
    if (! pitch.has_value())
        throw Problem { "Can't read the key \"" + given + "\". Write C major, A minor, F# minor, Bb major." };
    session.setKey (*pitch % 12, minor);
}

std::pair<int, int> Tools::Impl::readMeter (const juce::String& s) const
{
    const auto above = s.upToFirstOccurrenceOf ("/", false, false).trim().getIntValue(), below = s.fromFirstOccurrenceOf ("/", false, false).trim().getIntValue();
    if (! s.containsChar ('/') || above < 1 || above > 32 || ! (below == 2 || below == 4 || below == 8 || below == 16))
        throw Problem { "Can't use the meter \"" + s + "\". Write it like 4/4, 3/4, 6/8 or 7/8 (the lower number is 2, 4, 8 or 16)." };
    return { above, below };
}

Answer Tools::Impl::setSong (const Args& a)
{
    if (! a.has ("name") && ! a.has ("bpm") && ! a.has ("meter") && ! a.has ("key") && ! a.has ("sections"))
        throw Problem { "Say what to set: name, bpm, meter, key or sections." };
    if (a.has ("at") && ! a.has ("bpm") && ! a.has ("meter"))
        throw Problem { "\"at\" goes with bpm or meter." };
    const auto where = barPosition (a, "at", 0.0);
    juce::StringArray done;

    // 자리를 먼저 다 읽어 본다
    std::vector<Session::Marker> sections;
    for (const auto& line : a.texts ("sections"))
    {
        const auto place = line.upToFirstOccurrenceOf (" ", false, false), name = line.fromFirstOccurrenceOf (" ", false, false).trim();
        const auto beat = text::readPosition (map(), place, songEnd());
        if (! beat.has_value() || name.isEmpty())
            throw Problem { "Can't read the section \"" + line + "\". Write the bar and the name: \"9 Verse\"." };
        sections.push_back ({ *beat, name });
    }

    if (a.has ("bpm") || a.has ("meter") || a.has ("key") || a.has ("sections"))
        change ("set_song", a.has ("bpm") || a.has ("meter") ? session.tracks() : juce::Array<te::AudioTrack*>(), [&]
        {
            if (a.has ("meter"))
            {
                const auto [above, below] = readMeter (a.text ("meter"));
                if (where > close)
                    session.addTimeSignature (where, above, below);
                else
                    session.setTimeSignatureAt (0, above, below);
                done.add ("meter " + a.text ("meter") + (where > close ? " from bar " + juce::String (session.barIndexAt (where) + 1) : juce::String()));
            }
            if (a.has ("bpm"))
            {
                const auto bpm = a.number ("bpm");
                if (where > close)
                {
                    const auto index = session.addTempoPoint (where, bpm);
                    if (index > 0)
                        session.setTempoRamp (index - 1, a.flag ("gradual"));
                }
                else
                {
                    session.setBpm (bpm);
                }
                done.add (text::number (bpm, 2) + " BPM" + (where > close ? (a.flag ("gradual") ? " reached at " : " from ") + at (where) : juce::String()));
                if (where <= close && session.tempoPoints().size() > 1)
                    done.add ("later tempo changes stay as they were");
            }
            if (a.has ("key"))
            {
                setKey (a.text ("key"));
                done.add ("key " + key());
            }
            if (a.has ("sections"))
            {
                for (int i = (int) session.markers().size(); --i >= 0;)
                    session.removeMarker (i);
                for (const auto& m : sections)
                    session.addMarker (m.beat, m.name);
                done.add (juce::String ((int) sections.size()) + " sections");
            }
        });
    if (a.has ("name"))
    {
        if (! session.renameProject (session.currentFile(), a.text ("name")))
            throw Problem { "The song can't be called \"" + a.text ("name") + "\": another song has that name. " + (done.isEmpty() ? juce::String() : "The rest was set.") };
        done.add ("name \"" + session.projectName() + "\"");
    }
    Answer out;
    out.text = "Set: " + done.joinIntoString (", ") + ".";
    out.said = u8 ("곡 설정을 바꿨어요") + (a.has ("bpm") ? u8 (" · ") + text::number (a.number ("bpm"), 1) + " BPM" : juce::String());
    return out;
}

//==============================================================================
Answer Tools::Impl::setChords (const Args& a)
{
    if (a.has ("chords") == a.has ("detect"))
        throw Problem { "Give either chords or detect." };
    auto from = 0.0, to = 0.0;
    std::vector<std::pair<double, chords::Chord>> wanted;
    te::Clip* source = nullptr;
    if (a.has ("detect"))
    {
        source = &region (a.text ("detect"));
        from = session.clipStartBeat (*source);
        to = from + session.clipLengthBeats (*source);
    }
    else
    {
        const auto bars = map();
        from = barPosition (a, "from", 0.0);
        auto lines = juce::StringArray::fromTokens (a.text ("chords").replaceCharacters ("\r\n", "||"), "|", {});
        // 앞뒤의 | 와 줄바꿈에서 생긴 빈칸은 마디가 아니다
        while (! lines.isEmpty() && lines[0].trim().isEmpty())
            lines.remove (0);
        while (! lines.isEmpty() && lines[lines.size() - 1].trim().isEmpty())
            lines.remove (lines.size() - 1);
        if (lines.isEmpty())
            throw Problem { "The chords are empty." };
        const auto times = a.whole ("times", 1);
        const auto first = bars.barAt (from + close);
        for (int bar = 0; bar < lines.size() * times; ++bar)
        {
            auto names = juce::StringArray::fromTokens (lines[bar % lines.size()], " \t,", {});
            names.removeEmptyStrings();
            const auto start = bars.barStart (first + bar), length = bars.barStart (first + bar + 1) - start, unit = bars.unitAt (start);
            if (names.isEmpty())
                continue; // 빈 마디는 앞의 코드를 잇는다
            const auto each = length / names.size();
            if (std::abs (each / unit - std::round (each / unit)) > 1.0e-6 && std::abs (each * 2.0 / unit - std::round (each * 2.0 / unit)) > 1.0e-6)
                throw Problem { juce::String (names.size()) + " chords don't divide bar " + juce::String (first + bar + 1) + " evenly (" + lines[bar % lines.size()].trim() + "). Hold a chord with -: \"C - G Am\"." };
            for (int i = 0; i < names.size(); ++i)
            {
                if (names[i] == "-" || names[i] == "%" || names[i] == "/")
                    continue;
                const auto chord = chords::parse (names[i]);
                if (! chord.has_value())
                    throw Problem { "Can't read the chord \"" + names[i] + "\". Pulse knows C, Cm, C7, Cmaj7, Cm7, C6, Cm6, Csus2, Csus4, C7sus4, Cdim, Cdim7, Cm7b5, Caug, Cadd9, C9, Cmaj9, Cm9, CmM7 and slash chords (C/E)." };
                if (wanted.empty() || wanted.back().second != *chord)
                    wanted.push_back ({ start + i * each, *chord });
            }
        }
        to = bars.barStart (first + lines.size() * times);
        if (wanted.empty())
            throw Problem { "There is no chord in \"" + a.text ("chords") + "\"." };
    }

    int found = 0;
    juce::StringArray replayed;
    juce::Array<te::AudioTrack*> playing; // 코드를 따라 다시 연주할 트랙
    for (auto* t : session.tracks())
        for (auto* c : t->getClips())
            if (session.isSessionPlayer (*c))
                playing.addIfNotAlreadyThere (t);
    change ("set_chords", playing, [&]
    {
        if (source != nullptr)
        {
            found = session.detectChords (*source);
            if (found == 0)
                throw Problem { "Pulse can't make out chords in " + id (*source) + "." };
        }
        else
        {
            session.clearChords (from, to);
            for (const auto& [beat, chord] : wanted)
                session.setChord (beat, chord);
        }
        // 코드를 따라 치는 베이스와 건반은 새 코드로 다시 연주한다
        for (auto* t : session.tracks())
            for (auto* c : t->getClips())
                if (auto* midi = dynamic_cast<te::MidiClip*> (c))
                    if (const auto player = session.playerSettings (*midi); player && player->kind != Session::PlayerKind::drums
                        && session.clipStartBeat (*c) < to - close && session.clipStartBeat (*c) + session.clipLengthBeats (*c) > from + close)
                    {
                        session.regeneratePlayer (*midi);
                        replayed.add (id (*c));
                    }
    });
    juce::StringArray now;
    for (const auto& c : session.chordEvents())
        if (c.beat >= from - close && c.beat < to - close)
            now.add (at (c.beat) + " " + session.chordName (c.chord));
    Answer out;
    out.text = "Chords, " + range (from, to) + ": " + now.joinIntoString (", ") + "." + (replayed.isEmpty() ? juce::String() : " Pulse's band parts follow them: " + replayed.joinIntoString (", ") + ".");
    out.said = u8 ("코드 ") + juce::String (now.size()) + u8 ("개를 적었어요");
    return out;
}

//==============================================================================
Answer Tools::Impl::addTracks (const Args& a)
{
    const auto wanted = a.items ("tracks");
    std::vector<std::optional<sounds_::Sound>> sounds; // 비어 있으면 오디오 트랙
    for (const auto& w : wanted)
    {
        const auto words = w.text ("sound");
        if (words.equalsIgnoreCase ("audio"))
        {
            sounds.push_back (std::nullopt);
            continue;
        }
        const auto s = sounds_::pick (words);
        if (! s.has_value())
            throw Problem { "No sound fits \"" + words + "\". list_sounds finds sounds by word. Nothing was added." };
        sounds.push_back (s);
    }
    if (session.tracks().size() + (int) wanted.size() > 96)
        throw Problem { "That would make more than 96 tracks." };

    juce::StringArray lines, names;
    change ("add_tracks", {}, [&]
    {
        for (size_t i = 0; i < wanted.size(); ++i)
        {
            const auto& w = wanted[i];
            auto* t = sounds[i].has_value() ? sounds_::addTrack (session, *sounds[i], w.text ("name")) : session.addAudioTrack (w.text ("name"));
            if (t == nullptr)
                throw Problem { "Couldn't make a track for \"" + w.text ("sound") + "\"." };
            if (w.has ("volume_db"))
                session.setVolumeDb (*t, (float) w.number ("volume_db"), false);
            if (w.has ("pan"))
                session.setPan (*t, (float) (w.number ("pan") / 100.0), false);
            if (w.has ("reverb"))
                session.setBusSend (*t, Session::Bus::reverb, (float) (w.number ("reverb") / 100.0), false);
            if (w.has ("delay"))
                session.setBusSend (*t, Session::Bus::delay, (float) (w.number ("delay") / 100.0), false);
            names.add (t->getName());
            juce::String line = named (*t) + ": ";
            if (sounds[i].has_value())
            {
                const auto& s = *sounds[i];
                line << s.id << " (" << s.name << (s.about.isNotEmpty() ? ", " + s.about : juce::String()) << ")";
                if (s.kind == sounds_::Sound::Kind::instrument && (s.lowest > 0 || s.highest < 127))
                    line << ", range " << text::pitchName (s.lowest) << " to " << text::pitchName (s.highest);
            }
            else
                line << "empty audio track";
            lines.add (line);
        }
    });
    Answer out;
    out.text = "Added " + juce::String (lines.size()) + (lines.size() == 1 ? " track:\n- " : " tracks:\n- ") + lines.joinIntoString ("\n- ");
    out.said = lines.size() == 1 ? u8 ("'") + brief (names[0]) + u8 ("' 트랙을 만들었어요") : u8 ("트랙 ") + juce::String (lines.size()) + u8 ("개를 만들었어요");
    return out;
}

Answer Tools::Impl::changeTracks (const Args& a)
{
    const auto wanted = a.items ("tracks");
    juce::StringArray lines;
    juce::String only;
    juce::Array<te::AudioTrack*> touched;
    for (const auto& w : wanted)
        if ((w.has ("sound") || w.has ("transpose")) && ! w.text ("track").equalsIgnoreCase ("master"))
            touched.addIfNotAlreadyThere (&track (w.text ("track"), true));
    change ("change_tracks", touched, [&]
    {
        for (const auto& w : wanted)
        {
            juce::StringArray done;
            const auto ref = w.text ("track");
            const auto level = [&] (double now) { return juce::jlimit (-100.0, 6.0, w.has ("volume_db") ? w.number ("volume_db") : now + w.number ("change_db")); };
            const auto moves = w.has ("volume_db") || w.has ("change_db");
            if (ref.equalsIgnoreCase ("master"))
            {
                auto vp = session.edit().getMasterVolumePlugin();
                if (vp == nullptr)
                    throw Problem { "There is no master fader." };
                for (const auto* no : { "name", "sound", "reverb", "delay", "mute", "solo", "transpose", "place" })
                    if (w.has (no))
                        throw Problem { "The master takes volume_db, change_db and pan only, not " + juce::String (no) + "." };
                if (moves)
                    vp->setVolumeDb ((float) level (vp->getVolumeDb()));
                if (w.has ("pan"))
                    vp->setPan ((float) (w.number ("pan") / 100.0));
                lines.add ("Master: " + db (vp->getVolumeDb()));
                only = u8 ("마스터");
                continue;
            }
            auto& t = track (ref, true);
            only = t.getName();
            if (const auto bus = session.busOfTrack (t))
            {
                for (const auto* no : { "sound", "pan", "reverb", "delay", "mute", "solo", "transpose", "place" })
                    if (w.has (no))
                        throw Problem { named (t) + " is an effect return and takes volume_db, change_db and name only." };
                if (moves)
                    session.setBusReturnDb (*bus, (float) level (session.busReturnDb (*bus)), false);
                if (w.has ("name"))
                    session.setBusName (*bus, w.text ("name"));
                lines.add (id (t) + " \"" + session.busName (*bus) + "\": " + db (session.busReturnDb (*bus)));
                continue;
            }
            if (w.has ("sound"))
            {
                if (session.isAudioTrack (t) || session.isStack (t))
                    throw Problem { named (t) + " has no instrument to change." };
                const auto s = sounds_::pick (w.text ("sound"));
                if (! s.has_value())
                    throw Problem { "No sound fits \"" + w.text ("sound") + "\". list_sounds finds sounds by word." };
                if (! sounds_::use (session, t, *s))
                    throw Problem { "Couldn't load " + s->id + " on " + named (t) + "." };
                done.add ("now " + s->id + " (" + s->name + ")");
            }
            if (w.has ("name"))
            {
                session.setTrackName (t, w.text ("name"));
                done.add ("renamed");
            }
            if (moves)
            {
                session.setVolumeDb (t, (float) level (session.volumeDb (t)), false);
                done.add (db (session.volumeDb (t)));
                if (! session.automation (t, Session::AutoParam::volume).empty())
                    done.add ("but its volume is drawn over time, which wins while playing (automate can clear it)");
            }
            if (w.has ("pan"))
            {
                session.setPan (t, (float) (w.number ("pan") / 100.0), false);
                done.add ("pan " + text::number (w.number ("pan"), 0));
            }
            for (const auto& [bus, name] : { std::pair (Session::Bus::reverb, "reverb"), std::pair (Session::Bus::delay, "delay") })
                if (w.has (name))
                {
                    session.setBusSend (t, bus, (float) (w.number (name) / 100.0), false);
                    done.add (juce::String (name) + " " + text::number (w.number (name), 0));
                }
            // 엔진의 음소거 · 솔로는 되돌리기에 들지 않는다. AI 가 한 것은 한 번에 돌아와야 하므로 되돌릴 수 있게 적는다
            for (const auto& [name, property, on, off] : { std::tuple ("mute", te::IDs::mute, "muted", "unmuted"), std::tuple ("solo", te::IDs::solo, "solo", "solo off") })
                if (w.has (name))
                {
                    t.state.setProperty (property, w.flag (name), &session.undoManager());
                    done.add (w.flag (name) ? on : off);
                }
            if (w.has ("transpose"))
            {
                auto p = session.trackPlayParams (t);
                p.transpose = w.whole ("transpose");
                session.setTrackPlayParams (t, p);
                done.add ("plays " + juce::String (p.transpose) + " semitones");
            }
            if (w.has ("place"))
            {
                for (int guard = 0; guard < 200; ++guard)
                {
                    const auto all = session.tracks();
                    const auto now = all.indexOf (&t), goal = juce::jlimit (0, all.size() - 1, w.whole ("place") - 1);
                    if (now == goal)
                        break;
                    session.moveTrack (t, goal > now ? 1 : -1);
                    if (session.tracks().indexOf (&t) == now)
                        break;
                }
                done.add ("place " + juce::String (session.tracks().indexOf (&t) + 1));
            }
            if (done.isEmpty())
                throw Problem { "Say what to change on " + named (t) + "." };
            lines.add (named (t) + ": " + done.joinIntoString (", "));
        }
    });
    Answer out;
    out.text = "Changed:\n- " + lines.joinIntoString ("\n- ");
    out.said = lines.size() == 1 ? u8 ("'") + brief (only) + u8 ("' 트랙을 고쳤어요") : u8 ("트랙 ") + juce::String (lines.size()) + u8 ("개를 고쳤어요");
    return out;
}

//==============================================================================
Answer Tools::Impl::editRegions (const Args& a)
{
    std::vector<te::Clip*> clips;
    for (const auto& ref : a.texts ("regions"))
        if (auto* c = &region (ref); std::find (clips.begin(), clips.end(), c) == clips.end())
            clips.push_back (c);
    const auto needsAudio = [&] (const char* what)
    {
        for (auto* c : clips)
            if (dynamic_cast<te::AudioClipBase*> (c) == nullptr)
                throw Problem { juce::String (what) + " works on audio regions; " + id (*c) + " holds notes. edit_notes changes notes." };
    };
    for (const auto* what : { "gain_db", "fade_in", "fade_out", "pitch", "speed", "reverse" })
        if (a.has (what))
            needsAudio (what);
    auto* target = a.has ("to_track") ? &track (a.text ("to_track")) : nullptr;
    if (target != nullptr)
        for (auto* c : clips)
            if (dynamic_cast<te::AudioClipBase*> (c) != nullptr ? ! session.isAudioTrack (*target) : (session.isAudioTrack (*target) || session.isStack (*target)))
                throw Problem { id (*c) + " can't go on " + named (*target) + ": " + (session.isAudioTrack (*target) ? "that is an audio track." : "that track can't hold it.") };

    juce::StringArray made, done;
    juce::Array<te::AudioTrack*> touched { target };
    for (auto* c : clips)
        touched.addIfNotAlreadyThere (dynamic_cast<te::AudioTrack*> (c->getTrack()));
    change ("edit_regions", touched, [&]
    {
        if (a.has ("move_to") || target != nullptr)
        {
            auto first = 1.0e12;
            for (auto* c : clips)
                first = juce::jmin (first, session.clipStartBeat (*c));
            const auto shift = position (a, "move_to", first) - first;
            for (auto*& c : clips)
            {
                if (a.flag ("copy"))
                {
                    auto copy = te::duplicateClip (*c);
                    if (copy == nullptr)
                        throw Problem { "Couldn't copy " + id (*c) + "." };
                    c = copy.get();
                    made.add (id (*c));
                }
                session.moveClip (*c, session.clipStartBeat (*c) + shift, target);
            }
            done.add (a.flag ("copy") ? "copied" : "moved");
        }
        for (auto* c : clips)
        {
            if (a.has ("start"))
            {
                const auto beat = position (a, "start", 0.0);
                if (beat > session.clipStartBeat (*c) + session.clipLengthBeats (*c) - 1.0 + close)
                    throw Problem { "The front edge of " + id (*c) + " can't pass its end." };
                session.trimClipStart (*c, beat);
            }
            if (a.has ("end"))
            {
                const auto beat = position (a, "end", 0.0);
                if (beat < session.clipStartBeat (*c) + 1.0 - close)
                    throw Problem { "The end of " + id (*c) + " must be at least a quarter note after its start (" + at (session.clipStartBeat (*c)) + ")." };
                session.resizeClip (*c, beat - session.clipStartBeat (*c));
            }
            if (a.has ("name"))
                session.setClipName (*c, a.text ("name"));
            if (a.has ("mute"))
                session.setClipMuted (*c, a.flag ("mute"));
            if (auto* audio = dynamic_cast<te::AudioClipBase*> (c))
            {
                if (a.has ("speed"))
                    session.setClipSpeed (*audio, a.number ("speed"));
                if (a.has ("pitch"))
                    session.setClipPitch (*audio, (float) a.number ("pitch"));
                if (a.has ("reverse"))
                    session.setClipReversed (*audio, a.flag ("reverse"));
                if (a.has ("gain_db"))
                    audio->setGainDB ((float) a.number ("gain_db"));
                if (a.has ("fade_in") || a.has ("fade_out"))
                    session.setClipFades (*c, a.number ("fade_in", -1.0), a.number ("fade_out", -1.0), false);
            }
            if (a.has ("split_at"))
            {
                const auto beat = position (a, "split_at", 0.0);
                auto* second = session.splitClip (*c, beat);
                if (second == nullptr)
                    throw Problem { at (beat) + " is not inside " + id (*c) + "." };
                made.add (id (*second));
            }
            if (a.has ("repeat"))
            {
                std::vector<te::EditItemID> before;
                for (auto* x : dynamic_cast<te::ClipTrack*> (c->getTrack())->getClips())
                    before.push_back (x->itemID);
                session.repeatClip (*c, a.whole ("repeat"));
                for (auto* x : dynamic_cast<te::ClipTrack*> (c->getTrack())->getClips())
                    if (std::find (before.begin(), before.end(), x->itemID) == before.end())
                        made.add (id (*x));
            }
        }
    });
    juce::StringArray now;
    for (auto* c : clips)
        now.add (describeRegion (*c) + (c->getTrack() != nullptr ? " on " + id (*c->getTrack()) : juce::String()));
    Answer out;
    out.text = "Now:\n- " + now.joinIntoString ("\n- ") + (made.isEmpty() || a.flag ("copy") ? juce::String() : "\nNew regions: " + made.joinIntoString (", ") + ".");
    out.said = u8 ("리전 ") + juce::String ((int) clips.size()) + u8 ("개를 고쳤어요");
    return out;
}

//==============================================================================
void Tools::Impl::clearRegions (te::AudioTrack& t, double from, double to)
{
    for (const auto edge : { from, to })
        for (int guard = 0; guard < 64; ++guard)
        {
            te::Clip* across = nullptr;
            for (auto* c : t.getClips())
                if (edge > session.clipStartBeat (*c) + close && edge < session.clipStartBeat (*c) + session.clipLengthBeats (*c) - close)
                    across = c;
            if (across == nullptr)
                break;
            if (auto* midi = dynamic_cast<te::MidiClip*> (across); midi != nullptr && session.isSessionPlayer (*midi))
                session.forgetPlayer (*midi);
            if (session.splitClip (*across, edge) == nullptr)
                break;
        }
    juce::Array<te::Clip*> inside;
    for (auto* c : t.getClips())
        if (session.clipStartBeat (*c) >= from - close && session.clipStartBeat (*c) + session.clipLengthBeats (*c) <= to + close)
            inside.add (c);
    for (auto* c : inside)
        session.deleteClip (*c);
}

void Tools::Impl::insertBars (double where, double beats)
{
    // 넣을 자리에 걸친 리전은 먼저 나눈다 (연주자 리전은 다시 연주하면 이음새가 달라지므로 평범한 리전으로)
    for (auto* t : session.tracks())
        for (int guard = 0; guard < 64; ++guard)
        {
            te::Clip* across = nullptr;
            for (auto* c : t->getClips())
                if (where > session.clipStartBeat (*c) + close && where < session.clipStartBeat (*c) + session.clipLengthBeats (*c) - close)
                    across = c;
            if (across == nullptr)
                break;
            if (auto* midi = dynamic_cast<te::MidiClip*> (across); midi != nullptr && session.isSessionPlayer (*midi))
                session.forgetPlayer (*midi);
            if (session.splitClip (*across, where) == nullptr)
                break;
        }
    const auto before = map();
    const auto bar = before.barAt (where + close);
    // 우리 목록에 적어 둔 것들: 코드 · 마커 · 박자표. 뒤의 것부터 옮겨야 서로 덮지 않는다
    const auto sigs = session.timeSignatures();
    const auto count = juce::roundToInt (beats / before.perBarAt (where));
    te::insertSpaceIntoEditFromBeatRange (session.edit(), { beatPos (where), beatLen (beats) });
    for (int i = (int) sigs.size(); --i > 0;)
        if (sigs[(size_t) i].bar >= bar && sigs[(size_t) i].bar > 0)
            session.moveTimeSignature (i, sigs[(size_t) i].bar + count);
    for (int i = (int) session.chordEvents().size(); --i >= 0;)
        if (const auto beat = session.chordEvents()[(size_t) i].beat; beat >= where - close)
            session.moveChord (i, beat + beats);
    for (int i = (int) session.markers().size(); --i >= 0;)
        if (const auto beat = session.markers()[(size_t) i].beat; beat >= where - close)
            session.moveMarker (i, beat + beats);
}

void Tools::Impl::cutBars (double from, double to)
{
    for (auto* t : session.tracks())
        clearRegions (*t, from, to);
    const auto before = map();
    const auto firstBar = before.barAt (from + close), lastBar = before.barAt (to + close);
    const auto sigs = session.timeSignatures();
    const auto length = to - from;
    te::deleteRegionOfTracks (session.edit(), { te::TimePosition::fromSeconds (session.beatsToSeconds (from)), te::TimePosition::fromSeconds (session.beatsToSeconds (to)) }, false, te::CloseGap::yes, nullptr);
    session.clearChords (from, to);
    for (int i = 0; i < (int) session.chordEvents().size(); ++i)
        if (const auto beat = session.chordEvents()[(size_t) i].beat; beat >= to - close)
            session.moveChord (i, beat - length);
    for (int i = (int) session.markers().size(); --i >= 0;)
        if (const auto beat = session.markers()[(size_t) i].beat; beat >= from - close && beat < to - close)
            session.removeMarker (i);
    for (int i = 0; i < (int) session.markers().size(); ++i)
        if (const auto beat = session.markers()[(size_t) i].beat; beat >= to - close)
            session.moveMarker (i, beat - length);
    // 박자표: 잘라 낸 마디에서 바뀌던 것은 지우고, 그 뒤의 마디에 걸려 있던 박자는 이어 붙인 자리에서 시작한다
    const auto after = before.segmentForBar (lastBar);
    const auto was = before.segmentForBar (juce::jmax (0, firstBar - 1));
    for (int i = (int) sigs.size(); --i > 0;)
        if (sigs[(size_t) i].bar >= firstBar && sigs[(size_t) i].bar < lastBar)
            session.removeTimeSignature (i);
    const auto left = session.timeSignatures();
    for (int i = 1; i < (int) left.size(); ++i)
        if (left[(size_t) i].bar >= lastBar)
            session.moveTimeSignature (i, left[(size_t) i].bar - (lastBar - firstBar));
    if (after.numerator != was.numerator || after.denominator != was.denominator || firstBar == 0)
        session.addTimeSignature (session.barStartBeat (firstBar), after.numerator, after.denominator);
}

Answer Tools::Impl::arrangeBars (const Args& a)
{
    Answer out;
    const auto where = barPosition (a, "at", 0.0);
    const auto bars = map();
    if (a.text ("action") == "insert")
    {
        const auto count = a.whole ("bars", 0);
        if (count < 1)
            throw Problem { "Say how many bars to insert (bars)." };
        const auto beats = bars.perBarAt (where) * count;
        change ("arrange_bars", session.tracks(), [&] { insertBars (where, beats); });
        out.text = "Inserted " + juce::String (count) + (count == 1 ? " empty bar at " : " empty bars at ") + at (where) + ". Everything after moved later.";
        out.said = juce::String (count) + u8 ("마디를 끼워 넣었어요");
        return out;
    }

    if (! a.has ("from") || ! a.has ("to"))
        throw Problem { "copy needs from and to." };
    auto from = barPosition (a, "from", 0.0), to = barPosition (a, "to", 0.0);
    if (to <= from + close)
        throw Problem { "\"to\" must come after \"from\"." };
    const auto length = to - from;
    const auto times = a.whole ("times", 1);
    auto put = where;
    if (put > from + close && put < to - close)
        throw Problem { at (put) + " lies inside the bars being copied." };
    if (! a.flag ("push") && put < to - close && put + length * times > from + close)
        throw Problem { "The copies would cover the bars they are taken from. Use push: true, or another place." };
    std::vector<te::AudioTrack*> chosen;
    for (const auto& ref : a.texts ("tracks"))
        chosen.push_back (&track (ref));
    const auto everything = chosen.empty();
    if (everything)
        for (auto* t : session.tracks())
            chosen.push_back (t);

    int copied = 0;
    change ("arrange_bars", a.flag ("push") ? session.tracks() : juce::Array<te::AudioTrack*> (chosen.data(), (int) chosen.size()), [&]
    {
        if (a.flag ("push"))
        {
            insertBars (put, length * times);
            if (put <= from + close) // 베낄 마디가 뒤로 밀렸다
            {
                from += length * times;
                to += length * times;
            }
        }
        for (auto* t : chosen)
        {
            if (session.isStack (*t))
                continue;
            std::vector<te::Clip*> source;
            for (auto* c : t->getClips())
                if (session.clipStartBeat (*c) < to - close && session.clipStartBeat (*c) + session.clipLengthBeats (*c) > from + close)
                    source.push_back (c);
            // 움직임(오토메이션)도 함께
            struct Path { te::AutomatableParameter* param; std::vector<Session::AutoPoint> points; float first, last; };
            std::vector<Path> paths;
            for (const auto& target : session.automationTargets (*t))
                if (target.param != nullptr)
                    if (const auto all = session.automationFor (target.param); ! all.empty())
                    {
                        Path p { target.param, {}, session.automationValueAtFor (target.param, from), session.automationValueAtFor (target.param, to) };
                        for (const auto& point : all)
                            if (point.beat > from + 0.01 && point.beat < to - 0.01)
                                p.points.push_back (point);
                        paths.push_back (std::move (p));
                    }

            for (int n = 0; n < times; ++n)
            {
                const auto goal = put + length * n;
                if (! a.flag ("push"))
                    clearRegions (*t, goal, goal + length);
                for (auto* c : source)
                {
                    auto copy = te::duplicateClip (*c);
                    if (copy == nullptr)
                        continue;
                    if (auto* midi = dynamic_cast<te::MidiClip*> (copy.get()); midi != nullptr && session.isSessionPlayer (*midi)
                        && (session.clipStartBeat (*c) < from - close || session.clipStartBeat (*c) + session.clipLengthBeats (*c) > to + close))
                        session.forgetPlayer (*midi); // 일부만 베낀 연주는 그 음 그대로
                    if (session.clipStartBeat (*copy) + session.clipLengthBeats (*copy) > to + close)
                        copy->setEnd (te::TimePosition::fromSeconds (session.beatsToSeconds (to)), true);
                    if (session.clipStartBeat (*copy) < from - close)
                    {
                        if (session.splitClip (*copy, from) == nullptr)
                            continue;
                        // 나눈 앞쪽을 버리고 뒤쪽을 쓴다
                        te::Clip* tail = nullptr;
                        for (auto* x : t->getClips())
                            if (x != c && std::abs (session.clipStartBeat (*x) - from) < close && std::find (source.begin(), source.end(), x) == source.end())
                                tail = x;
                        session.deleteClip (*copy);
                        if (tail == nullptr)
                            continue;
                        session.moveClip (*tail, goal, nullptr);
                    }
                    else
                        session.moveClip (*copy, goal + session.clipStartBeat (*copy) - from, nullptr);
                    ++copied;
                }
                for (const auto& p : paths)
                {
                    std::vector<Session::AutoPoint> moved { { goal, p.first, 0.0f } };
                    for (auto point : p.points)
                    {
                        point.beat += goal - from;
                        moved.push_back (point);
                    }
                    moved.push_back ({ goal + length - 0.001, p.last, 0.0f });
                    session.writeAutomationRangeFor (p.param, goal, goal + length - 0.001, moved, false);
                }
            }
        }
        if (everything)
        {
            const auto chords = session.chordEvents();
            std::vector<Session::ChordEvent> chordsHere;
            if (const auto held = session.chordIndexAt (from); held >= 0 && chords[(size_t) held].beat < from - close)
                chordsHere.push_back ({ from, chords[(size_t) held].chord }); // 앞 마디에서 이어지던 코드
            for (const auto& c : chords)
                if (c.beat >= from - close && c.beat < to - close)
                    chordsHere.push_back (c);
            std::vector<Session::Marker> sections;
            for (const auto& m : session.markers())
                if (m.beat >= from - close && m.beat < to - close)
                    sections.push_back (m);
            for (int n = 0; n < times; ++n)
            {
                const auto goal = put + length * n;
                if (! chordsHere.empty())
                    session.clearChords (goal, goal + length);
                for (const auto& c : chordsHere)
                    session.setChord (goal + c.beat - from, c.chord);
                for (int i = (int) session.markers().size(); --i >= 0 && ! sections.empty();)
                    if (const auto beat = session.markers()[(size_t) i].beat; beat >= goal - close && beat < goal + length - close)
                        session.removeMarker (i);
                for (const auto& m : sections)
                    session.addMarker (goal + m.beat - from, m.name);
            }
        }
    });
    out.text = "Copied " + range (from, to) + " to " + at (put) + (times > 1 ? ", " + juce::String (times) + " times in a row" : juce::String()) + ": " + juce::String (copied) + " regions"
             + (everything ? ", with chords and section names." : ".") + (a.flag ("push") ? " What was there moved later." : "");
    out.said = juce::String (juce::roundToInt (length / bars.perBarAt (from))) + u8 ("마디를 베껴 놓았어요");
    return out;
}

//==============================================================================
Answer Tools::Impl::addBandPart (const Args& a)
{
    const auto part = a.text ("part");
    const auto kind = part == "drums" ? Session::PlayerKind::drums : part == "bass" ? Session::PlayerKind::bass : Session::PlayerKind::keys;
    const auto styles = Session::playerStyles (kind);
    const auto chords = session.chordEvents();
    const auto bars = map();
    const auto from = barPosition (a, "from", 0.0);
    const auto to = barPosition (a, "to", ! chords.empty() && session.chordEndBeat (chords, (int) chords.size() - 1) > from + close ? bars.ceilToBar (session.chordEndBeat (chords, (int) chords.size() - 1) - close)
                                                                                                                              : bars.barStart (bars.barAt (from + close) + 8));
    if (to <= from + close)
        throw Problem { "\"to\" must come after \"from\"." };
    auto style = 0;
    if (a.has ("style"))
    {
        style = -1;
        for (int i = 0; i < styles.size(); ++i)
            if (styles[i].equalsIgnoreCase (a.text ("style")) || (style < 0 && styles[i].containsIgnoreCase (a.text ("style"))))
                style = i;
        if (style < 0)
            throw Problem { part + " styles are: " + styles.joinIntoString (", ") + "." };
    }
    auto* t = a.has ("track") ? &noteTrack (a.text ("track")) : nullptr;

    // 같은 자리에 이 연주자의 리전이 이미 있으면 그 설정을 바꾼다
    te::MidiClip* same = nullptr;
    if (t != nullptr)
        for (auto* c : t->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (c); midi != nullptr && session.isSessionPlayer (*c) && session.playerSettings (*c)->kind == kind
                && std::abs (session.clipStartBeat (*c) - from) < close && (! a.has ("to") || std::abs (session.clipStartBeat (*c) + session.clipLengthBeats (*c) - to) < close))
                same = midi;
    auto settings = same != nullptr ? *session.playerSettings (*same) : Session::PlayerSettings();
    settings.kind = kind;
    if (same == nullptr || a.has ("style"))
        settings.style = style;
    settings.complexity = (float) (a.number ("complexity", settings.complexity * 100.0) / 100.0);
    settings.intensity = (float) (a.number ("intensity", settings.intensity * 100.0) / 100.0);
    settings.swing = (float) (a.number ("swing", settings.swing * 100.0) / 100.0);
    settings.fills = a.flag ("fills", settings.fills);
    settings.halfTime = a.flag ("half_time", settings.halfTime);
    settings.octave = a.whole ("octave", settings.octave);
    settings.seed = a.whole ("take", settings.seed);

    te::MidiClip* clip = same;
    const auto fresh = t == nullptr;
    change ("add_band_part", { t }, [&]
    {
        if (same != nullptr)
        {
            session.setPlayerSettings (*same, settings);
            return;
        }
        if (t == nullptr)
            t = kind == Session::PlayerKind::drums ? session.addBuiltInTrack ("drums", u8 ("드럼"))
              : session.addSoundTrack (kind == Session::PlayerKind::bass ? "finger" : settings.style == 2 ? "warmpad" : "tine", u8 (kind == Session::PlayerKind::bass ? "베이스" : "건반"));
        if (t == nullptr)
            throw Problem { "Couldn't make a track." };
        clearRegions (*t, from, to);
        // 연주자는 사이클 구간에 친다: 잠깐 그 자리로 옮겨 둔다
        const auto loopWas = session.loopEnabled();
        const auto loopFrom = session.loopStartBeat(), loopTo = session.loopEndBeat();
        session.setLoopRange (from, to);
        session.setLoopEnabled (true);
        clip = session.createSessionPlayer (*t, settings);
        session.setLoopRange (loopFrom, loopTo);
        session.setLoopEnabled (loopWas);
        if (clip == nullptr)
            throw Problem { "Pulse's band can't play on " + named (*t) + "." };
    });
    session.select (t, clip);

    Answer out;
    out.text = juce::String (same != nullptr ? "Played anew: " : "Pulse's band plays ") + describeRegion (*clip) + " on " + named (*t) + "."
             + (fresh ? " Sound: " + sounds_::of (session, *t).name + "." : juce::String())
             + (kind != Session::PlayerKind::drums && chords.empty() ? " There are no chords yet, so it stays on the home chord. Write them with set_chords and it follows." : "");
    out.said = u8 (kind == Session::PlayerKind::drums ? "밴드 드럼이" : kind == Session::PlayerKind::bass ? "밴드 베이스가" : "밴드 건반이") + u8 (" 연주해요 · ") + styles[settings.style];
    return out;
}

//==============================================================================
Answer Tools::Impl::remove (const Args& a)
{
    std::vector<te::AudioTrack*> tracks;
    std::vector<te::Clip*> clips;
    std::vector<te::Plugin*> effects;
    for (const auto& ref : a.texts ("tracks"))
        if (auto* t = &track (ref); std::find (tracks.begin(), tracks.end(), t) == tracks.end())
            tracks.push_back (t);
    for (const auto& ref : a.texts ("regions"))
        if (auto* c = &region (ref); std::find (clips.begin(), clips.end(), c) == clips.end())
            clips.push_back (c);
    for (const auto& ref : a.texts ("effects"))
        if (auto* p = &effect (ref); std::find (effects.begin(), effects.end(), p) == effects.end())
            effects.push_back (p);
    auto* notesOf = a.has ("notes_of") ? &noteTrack (a.text ("notes_of")) : nullptr;
    const auto needsRange = notesOf != nullptr || a.flag ("chords") || a.flag ("bars");
    if (needsRange && (! a.has ("from") || ! a.has ("to")))
        throw Problem { "Removing notes, chords or bars needs from and to." };
    if (tracks.empty() && clips.empty() && effects.empty() && ! needsRange)
        throw Problem { "Say what to remove: tracks, regions, effects, notes_of, chords or bars." };
    const auto from = position (a, "from", 0.0), to = position (a, "to", 0.0);
    if (needsRange && to <= from + close)
        throw Problem { "\"to\" must come after \"from\"." };
    if (a.flag ("bars") && (std::abs (map().roundToBar (from) - from) > 1.0e-3 || std::abs (map().roundToBar (to) - to) > 1.0e-3))
        throw Problem { "bars cuts whole bars: from and to must be starts of bars." };
    const auto wanted = pitchFilter (a.text ("pitches"));

    juce::StringArray done, said;
    auto touched = a.flag ("bars") ? session.tracks() : juce::Array<te::AudioTrack*> { notesOf };
    for (auto* c : clips)
        touched.addIfNotAlreadyThere (dynamic_cast<te::AudioTrack*> (c->getTrack()));
    for (auto* p : effects)
        touched.addIfNotAlreadyThere (dynamic_cast<te::AudioTrack*> (p->getOwnerTrack()));
    change ("remove", touched, [&]
    {
        if (notesOf != nullptr)
        {
            int count = 0;
            for (const auto& f : notesIn (*notesOf, from, to))
                if (wanted (f.note->getNoteNumber()))
                {
                    if (session.isSessionPlayer (*f.clip))
                        session.forgetPlayer (*f.clip);
                    f.clip->getSequence().removeNote (*f.note, &session.undoManager());
                    ++count;
                }
            if (count == 0)
                throw Problem { named (*notesOf) + " has no such notes from " + range (from, to) + "." };
            done.add (juce::String (count) + (count == 1 ? " note of " : " notes of ") + named (*notesOf));
            said.add (u8 ("음 ") + juce::String (count) + u8 ("개"));
        }
        for (auto* p : effects)
        {
            done.add (id (*p) + " " + p->getName());
            session.removePlugin (*p);
        }
        for (auto* c : clips)
        {
            done.add (id (*c));
            session.deleteClip (*c);
        }
        for (auto* t : tracks)
        {
            done.add (named (*t));
            session.deleteTrack (*t);
        }
        if (! effects.empty()) said.add (u8 ("이펙트 ") + juce::String ((int) effects.size()) + u8 ("개"));
        if (! clips.empty())   said.add (u8 ("리전 ") + juce::String ((int) clips.size()) + u8 ("개"));
        if (! tracks.empty())  said.add (u8 ("트랙 ") + juce::String ((int) tracks.size()) + u8 ("개"));
        if (a.flag ("chords") && ! a.flag ("bars"))
        {
            const auto count = session.clearChords (from, to);
            done.add (juce::String (count) + " chords");
            said.add (u8 ("코드 ") + juce::String (count) + u8 ("개"));
        }
        if (a.flag ("bars"))
        {
            const auto label = range (from, to);
            const auto count = map().barAt (to + close) - map().barAt (from + close);
            cutBars (from, to);
            done.add ("the bars " + label + " (what followed moved up)");
            said.add (juce::String (count) + u8 ("마디"));
        }
    });
    Answer out;
    out.text = "Removed " + done.joinIntoString (", ") + ". undo brings it back.";
    out.said = said.joinIntoString (u8 (" · ")) + u8 ("를 지웠어요");
    return out;
}

//==============================================================================
Answer Tools::Impl::undo (const Args& a)
{
    auto& um = session.undoManager();
    const auto redo = a.flag ("redo");
    juce::StringArray done;
    juce::String stopped;
    for (int i = 0; i < a.whole ("steps", 1); ++i)
    {
        if (redo ? ! um.canRedo() : ! um.canUndo())
        {
            stopped = done.isEmpty() ? juce::String (redo ? "There is nothing to redo." : "There is nothing to undo.") : juce::String ("That was the last one.");
            break;
        }
        auto name = redo ? um.getRedoDescription() : um.getUndoDescription();
        const auto mine = name.startsWith ("AI: ");
        if (! mine && ! a.flag ("theirs_too"))
        {
            stopped = "The next step (\"" + (name.isNotEmpty() ? name : juce::String ("a change")) + "\") was made by the person, so it was left alone. theirs_too: true would take it back as well.";
            break;
        }
        if (! (redo ? session.redo() : session.undo()))
            break;
        done.add (mine ? name.substring (4) : (name.isNotEmpty() ? name : juce::String ("a change")) + " (the person's)");
    }
    Answer out;
    out.failed = done.isEmpty();
    out.text = (done.isEmpty() ? juce::String() : (redo ? "Redid: " : "Took back: ") + done.joinIntoString (", ") + ".") + (stopped.isNotEmpty() ? (done.isEmpty() ? "" : " ") + stopped : juce::String());
    if (! done.isEmpty())
        out.said = juce::String (done.size()) + u8 (redo ? "가지를 다시 했어요" : "가지를 되돌렸어요");
    return out;
}

Answer Tools::Impl::newSong (const Args& a)
{
    // 새 곡을 열기 전에 인자를 다 읽어 본다 (연 뒤에 틀렸다고 하면 되돌아갈 수 없다)
    const auto meter = a.has ("meter") ? readMeter (a.text ("meter")) : std::pair (4, 4);
    if (a.has ("key") && ! text::readPitch (a.text ("key").substring (0, 1) + "4").has_value())
        throw Problem { "Can't read the key \"" + a.text ("key") + "\". Write C major, A minor, F# minor, Bb major." };
    if (session.isPlaying())
        session.togglePlay();
    const auto before = session.projectName();
    if (session.hasUnsavedChanges() && ! session.save())
        throw Problem { "The open song couldn't be saved, so no new one was started." };
    session.newProject (Session::ProjectTemplate::empty);
    // 틀에 든 건반 트랙은 비워 둔다: AI 는 쓸 트랙을 스스로 만든다
    for (auto* t : session.tracks())
        session.deleteTrack (*t);
    session.setBpm (a.number ("bpm", 120.0));
    session.setTimeSignatureAt (0, meter.first, meter.second);
    if (a.has ("key"))
        setKey (a.text ("key"));
    if (a.has ("name"))
        for (int i = 1; i < 100; ++i)
            if (session.renameProject (session.currentFile(), a.text ("name") + (i > 1 ? " " + juce::String (i) : juce::String())))
                break;
    session.undoManager().clearUndoHistory(); // 여기가 이 곡의 처음이다
    session.save();
    if (tools.screen.songOpened)
        tools.screen.songOpened();
    Answer out;
    out.text = "Started \"" + session.projectName() + "\", " + text::number (session.bpm(), 2) + " BPM, " + juce::String (meter.first) + "/" + juce::String (meter.second) + ", " + key()
             + ". It has no tracks yet. \"" + before + "\" is saved in the person's list.";
    out.said = u8 ("새 곡 '") + brief (session.projectName()) + u8 ("' 을 열었어요");
    return out;
}

Answer Tools::Impl::openSong (const Args& a)
{
    const auto songs = session.listProjects();
    const auto now = session.currentFile();
    Answer out;
    if (! a.has ("name"))
    {
        juce::String s = juce::String (songs.size()) + (songs.size() == 1 ? " song" : " songs") + ", newest first:";
        constexpr int most = 80;
        for (int i = 0; i < juce::jmin (most, songs.size()); ++i)
            s << "\n- \"" << songs[i].getFileNameWithoutExtension() << "\", " << songs[i].getLastModificationTime().formatted ("%Y-%m-%d %H:%M") << (songs[i] == now ? ", open now" : "");
        if (songs.size() > most)
            s << "\nand " << (songs.size() - most) << " older ones.";
        out.text = s;
        return out;
    }
    const auto wanted = a.text ("name");
    juce::Array<juce::File> same, similar;
    for (const auto& f : songs)
    {
        if (f.getFileNameWithoutExtension().equalsIgnoreCase (wanted))
            same.add (f);
        else if (f.getFileNameWithoutExtension().containsIgnoreCase (wanted))
            similar.add (f);
    }
    if (same.isEmpty())
        same = similar;
    if (same.size() != 1)
    {
        juce::StringArray names;
        for (const auto& f : same)
            if (names.size() < 12)
                names.add ("\"" + f.getFileNameWithoutExtension() + "\"");
        throw Problem { same.isEmpty() ? "There is no song \"" + wanted + "\". open_song without a name lists them." : "More than one song fits \"" + wanted + "\": " + names.joinIntoString (", ") + "." };
    }
    if (same.getFirst() == now)
        out.text = "\"" + session.projectName() + "\" is open already.";
    else
    {
        if (session.isPlaying())
            session.togglePlay();
        if (session.hasUnsavedChanges() && ! session.save())
            throw Problem { "The open song couldn't be saved, so it was left open." };
        if (! session.open (same.getFirst()))
            throw Problem { "\"" + same.getFirst().getFileNameWithoutExtension() + "\" couldn't be opened." };
        out.text = "Opened \"" + session.projectName() + "\". get_song shows what is in it.";
        out.said = u8 ("'") + brief (session.projectName()) + u8 ("' 을 열었어요");
    }
    if (tools.screen.songOpened)
        tools.screen.songOpened();
    return out;
}

} // namespace pd::ai
