// 곡을 읽는 도구: get_song · get_notes · list_sounds, 그리고 화면을 보고 띄우고 트는 것
#include "Hands.h"
#include "../engine/VoiceScore.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/drums/DrumKit.h"

namespace pd::ai
{

static juce::String minutes (double seconds)
{
    const auto s = juce::roundToInt (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

static juce::String panText (float pan)
{
    const auto p = juce::roundToInt (pan * 100.0f);
    return p == 0 ? juce::String ("centre") : (p > 0 ? "+" : "") + juce::String (p);
}

//==============================================================================
juce::String Tools::Impl::describeEffect (te::Plugin& p) const
{
    juce::String s = id (p) + " " + p.getName();
    if (builtInIdOf (p).isNotEmpty())
        s << " (" << builtInIdOf (p) << ")";
    if (! p.isEnabled())
        s << ", off";
    if (auto* source = session.sidechainSource (p))
        s << ", driven by " << named (*source);
    return s;
}

juce::String Tools::Impl::describeRegion (te::Clip& c) const
{
    const auto start = session.clipStartBeat (c), end = start + session.clipLengthBeats (c);
    juce::String s = id (c) + " " + range (start, end);
    if (auto* t = c.getTrack(); t == nullptr || c.getName() != t->getName())
        s << " \"" << brief (c.getName(), 40) << "\"";
    if (auto* midi = dynamic_cast<te::MidiClip*> (&c))
    {
        const auto content = session.clipContentStart (c);
        int count = 0, low = 127, high = 0;
        for (auto* n : midi->getSequence().getNotes())
            if (const auto at = content + n->getStartBeat().inBeats(); at >= start - 1.0e-4 && at < end - 1.0e-4)
            {
                ++count;
                low = juce::jmin (low, n->getNoteNumber());
                high = juce::jmax (high, n->getNoteNumber());
            }
        s << ", " << (count == 0 ? juce::String ("empty") : juce::String (count) + (count == 1 ? " note" : " notes"));
        if (auto* t = dynamic_cast<te::AudioTrack*> (c.getTrack()); count > 0 && t != nullptr && ! isDrumTrack (*t))
            s << " " << text::pitchName (low, session.chordsUseFlats()) << (high > low ? " to " + text::pitchName (high, session.chordsUseFlats()) : juce::String());
        if (const auto player = session.playerSettings (c))
            s << ", played by Pulse's band (" << Session::playerStyles (player->kind)[player->style] << ", complexity " << juce::roundToInt (player->complexity * 100.0f)
              << ", intensity " << juce::roundToInt (player->intensity * 100.0f) << ", take " << player->seed << ")";
        const auto p = session.clipPlayParams (c);
        if (p.transpose != 0)
            s << ", sounds " << (p.transpose > 0 ? "+" : "") << p.transpose << " semitones";
        if (p.velocity != 0)
            s << ", velocity " << (p.velocity > 0 ? "+" : "") << p.velocity;
        if (p.quantize > 0)
            s << ", quantized while playing";
    }
    else if (auto* audio = dynamic_cast<te::AudioClipBase*> (&c))
    {
        s << ", audio";
        if (std::abs (audio->getGainDB()) > 0.05f)
            s << ", gain " << db (audio->getGainDB());
        if (std::abs (audio->getPitchChange()) > 0.01f)
            s << ", pitch " << text::number (audio->getPitchChange(), 2);
        if (const auto speed = session.clipSpeed (*audio); std::abs (speed - 1.0) > 0.005)
            s << ", speed " << text::number (speed, 2);
        if (audio->getIsReversed())
            s << ", reversed";
        if (const auto in = session.clipFadeInBeats (c), out = session.clipFadeOutBeats (c); in > 0.05 || out > 0.05)
            s << ", fades " << text::number (in, 2) << "/" << text::number (out, 2);
        if (session.clipFollowsTempo (*audio))
            s << ", follows the tempo";
    }
    if (session.isClipMuted (c))
        s << ", muted";
    return s;
}

juce::String Tools::Impl::describeTrack (te::AudioTrack& t, bool everything) const
{
    juce::String s = named (t);
    if (session.isStack (t))
    {
        juce::StringArray members;
        for (auto* m : session.stackMembers (t))
            members.add (id (*m));
        s << ": group of " << members.joinIntoString (", ");
    }
    else if (session.isAudioTrack (t))
        s << ": audio";
    else
    {
        const auto sound = sounds_::of (session, t);
        s << ": " << (sound.id.isNotEmpty() ? sound.id + " (" + sound.name + ")" : sound.name.isNotEmpty() ? sound.name : juce::String ("no instrument"));
    }
    s << ", " << db (session.volumeDb (t));
    if (std::abs (session.pan (t)) > 0.005f)
        s << ", pan " << panText (session.pan (t));
    for (const auto& [bus, name] : { std::pair (Session::Bus::reverb, "reverb"), std::pair (Session::Bus::delay, "delay") })
        if (const auto amount = session.busSend (t, bus); amount > 0.004f)
            s << ", " << name << " " << juce::roundToInt (amount * 100.0f);
    if (t.isMuted (false))
        s << ", MUTED";
    if (t.isSolo (false))
        s << ", SOLO";
    if (const auto p = session.trackPlayParams (t); p.transpose != 0)
        s << ", plays " << (p.transpose > 0 ? "+" : "") << p.transpose << " semitones";
    if (auto* stack = session.stackOf (t))
        s << ", in group " << id (*stack);
    if (session.isTrackFrozen (t))
        s << ", frozen";
    juce::StringArray moving;
    for (const auto& target : session.automationTargets (t))
        if (target.param != nullptr && ! session.automationFor (target.param).empty())
            moving.add (target.name);
    if (! moving.isEmpty())
        s << "\n    moves over time: " << moving.joinIntoString (", ");

    juce::StringArray effects;
    for (auto* p : session.effectsOf (t))
        effects.add (describeEffect (*p));
    if (! effects.isEmpty())
        s << "\n    effects: " << effects.joinIntoString ("; ");

    std::vector<te::Clip*> clips;
    for (auto* c : t.getClips())
        clips.push_back (c);
    std::sort (clips.begin(), clips.end(), [this] (auto* a, auto* b) { return session.clipStartBeat (*a) < session.clipStartBeat (*b); });
    const auto most = everything ? (size_t) 400 : (size_t) 24;
    for (size_t i = 0; i < clips.size() && i < most; ++i)
        s << "\n    " << describeRegion (*clips[i]);
    if (clips.size() > most)
        s << "\n    and " << (int) (clips.size() - most) << " more regions (get_song with track " << id (t) << " lists them all)";
    return s;
}

/** 첫머리: 무슨 곡이고, 지금 어디에 있고, 사람이 무엇을 골라 두었는지 */
juce::String Tools::Impl::here() const
{
    const auto bars = map();
    const auto end = songEnd();
    juce::String s;
    s << "\"" << session.projectName() << "\", " << text::number (session.tempoPoints().front().bpm, 2) << " BPM, " << bars.segments.front().numerator << "/" << bars.segments.front().denominator
      << ", " << key() << ", "
      << (end > 0.0 ? juce::String (bars.barAt (end - 1.0e-6) + 1) + " bars (" + minutes (session.beatsToSeconds (end)) + ")" : juce::String ("empty")) << "\n";
    if (tools.screen.songHidden && tools.screen.songHidden())
        s << "The person is on Pulse's start screen. This is the song they had open last.\n";
    s << (session.isPlaying() ? "Playing at " : "Stopped at ") << at (session.positionBeats());
    if (session.loopEnabled())
        s << ", looping " << range (session.loopStartBeat(), session.loopEndBeat());
    if (auto* t = session.selectedTrack())
    {
        s << ". The person has " << named (*t) << " selected";
        if (auto* c = session.selectedAnyClip())
            s << ", region " << id (*c);
    }
    return s + ".\n";
}

juce::String Tools::here (bool wholeSong) const
{
    if (wholeSong)
        if (const auto all = impl_->getSong (Args ({})).text; all.length() < 5000)
            return all;
    return impl_->here();
}

int Tools::undoable() const
{
    const auto names = impl_->session.undoManager().getUndoDescriptions(); // 새것부터
    int n = 0;
    while (n < names.size() && names[n].startsWith ("AI: "))
        ++n;
    return n;
}

Answer Tools::Impl::getSong (const Args& a)
{
    Answer out;
    if (a.has ("track"))
    {
        out.text = describeTrack (track (a.text ("track"), true), true);
        return out;
    }
    const auto bars = map();
    auto s = here();

    if (const auto tempos = session.tempoPoints(); tempos.size() > 1)
    {
        juce::StringArray list;
        for (const auto& p : tempos)
            list.add (at (p.beat) + " " + text::number (p.bpm, 2) + (p.curve < 0.5f ? " (glides to the next)" : ""));
        s << "Tempo: " << list.joinIntoString (", ") << "\n";
    }
    if (bars.segments.size() > 1)
    {
        juce::StringArray list;
        for (const auto& g : bars.segments)
            list.add (juce::String (g.bar + 1) + ":1 " + juce::String (g.numerator) + "/" + juce::String (g.denominator));
        s << "Meter: " << list.joinIntoString (", ") << "\n";
    }
    if (const auto marks = session.markers(); ! marks.empty())
    {
        juce::StringArray list;
        for (const auto& m : marks)
            list.add (at (m.beat) + " " + m.name);
        s << "Sections: " << list.joinIntoString (", ") << "\n";
    }
    if (const auto chords = session.chordEvents(); ! chords.empty())
    {
        juce::StringArray list;
        for (const auto& c : chords)
            list.add (at (c.beat) + " " + session.chordName (c.chord));
        s << "Chords: " << list.joinIntoString (", ") << "\n";
    }

    const auto tracks = session.tracks();
    s << (tracks.isEmpty() ? "No tracks yet." : "Tracks, top to bottom:");
    for (auto* t : tracks)
        s << "\n- " << describeTrack (*t, false);
    if (const auto returns = session.busTracks(); ! returns.empty())
    {
        s << "\nEffect returns:";
        for (const auto& [bus, t] : returns)
        {
            s << "\n- " << id (*t) << " \"" << session.busName (bus) << "\", " << db (session.busReturnDb (bus));
            juce::StringArray effects;
            for (auto* p : session.effectsOf (*t))
                effects.add (describeEffect (*p));
            if (! effects.isEmpty())
                s << ", " << effects.joinIntoString ("; ");
        }
    }
    if (auto vp = session.edit().getMasterVolumePlugin())
        s << "\nMaster: " << db (vp->getVolumeDb()) << (session.masterChainPlugin() != nullptr ? ", mastering is on" : "");
    out.text = s;
    return out;
}

//==============================================================================
Answer Tools::Impl::getNotes (const Args& a)
{
    auto& t = noteTrack (a.text ("track"));
    const auto from = position (a, "from", 0.0), to = position (a, "to", juce::jmax (songEnd(), from + 1.0));
    if (to <= from)
        throw Problem { "\"to\" (" + at (to) + ") must come after \"from\" (" + at (from) + ")." };
    const auto found = asText (notesIn (t, from, to));
    const auto drums = isDrumTrack (t);

    Answer out;
    if (found.empty())
    {
        out.text = named (t) + " has no notes from " + range (from, to) + ".";
        return out;
    }
    constexpr size_t most = 1500;
    const auto bars = map();
    juce::String s = named (t) + ", " + range (from, to) + ", " + juce::String ((int) found.size()) + (found.size() == 1 ? " note" : " notes");
    if (const auto p = session.trackPlayParams (t); p.transpose != 0)
        s << " (written pitches; the track plays them " << (p.transpose > 0 ? "+" : "") << p.transpose << " semitones)";
    auto grid = drums && ! a.flag ("as_list") ? text::writeGrid (bars, found, from, to) : juce::String();
    if (grid.isNotEmpty())
        s << ". One character is a sixteenth: X accent, x hit, o soft, , ghost.\n" << grid;
    else
    {
        auto part = found;
        juce::String more;
        if (part.size() > most)
        {
            // 한 자리의 화음을 가르지 않게
            auto cut = most;
            while (cut > 1 && std::abs (part[cut].beat - part[cut - 1].beat) < 1.0e-4)
                --cut;
            more = "\nThat is the first " + juce::String ((int) cut) + " notes. Read on with from = " + at (part[cut].beat) + ".";
            part.resize (cut);
        }
        s << ". Position, pitch, length, velocity:\n" << text::writeEvents (bars, part, drums, session.chordsUseFlats()) << more;
    }
    out.text = s;
    return out;
}

//==============================================================================
Answer Tools::Impl::listSounds (const Args& a)
{
    using Sound = sounds_::Sound;
    std::optional<Sound::Kind> kind;
    if (const auto k = a.text ("kind"); k.isNotEmpty())
        kind = k == "drums" ? Sound::Kind::drums : k == "voice" ? Sound::Kind::voice : Sound::Kind::instrument;
    const auto words = a.text ("search");
    const auto found = sounds_::search (words, kind);

    Answer out;
    if (found.empty())
    {
        out.text = "Nothing matches \"" + words + "\". Try one plain word (piano, bass, pad, strings), or call list_sounds without a search.";
        return out;
    }
    juce::String s;
    if (words.isNotEmpty())
    {
        const auto n = juce::jmin ((size_t) 24, found.size());
        for (size_t i = 0; i < n; ++i)
        {
            const auto& f = found[i];
            s << f.id << ": " << f.name << " (" << f.group << ")" << (f.about.isNotEmpty() ? ", " + f.about : juce::String());
            if (f.lowest > 0 || f.highest < 127)
                if (f.kind == Sound::Kind::instrument)
                    s << ", " << text::pitchName (f.lowest) << " to " << text::pitchName (f.highest);
            s << "\n";
        }
        if (found.size() > n)
            s << "and " << (int) (found.size() - n) << " less close ones.";
        out.text = s.trimEnd();
        return out;
    }
    juce::String group;
    for (const auto& f : found)
    {
        if (f.group != group)
        {
            s << (group.isEmpty() ? "" : "\n") << f.group << ": ";
            group = f.group;
        }
        else
            s << ", ";
        s << f.id;
        if (! f.id.startsWith ("wave:"))
            s << " (" << f.name << ")";
    }
    s << "\nSearch for a word to see what a sound is like and its range.";
    out.text = s;
    return out;
}

//==============================================================================
Answer Tools::Impl::look()
{
    Answer out;
    const auto image = tools.screen.picture ? tools.screen.picture() : juce::Image();
    if (! image.isValid())
        throw Problem { "There is no screen to look at right now." };
    // 글자를 읽을 수 있으면서 대화에 담을 만한 크기로
    const auto scale = juce::jmin (1.0f, 1400.0f / (float) juce::jmax (image.getWidth(), image.getHeight()));
    const auto shown = scale < 1.0f ? image.rescaled (juce::roundToInt (image.getWidth() * scale), juce::roundToInt (image.getHeight() * scale), juce::Graphics::highResamplingQuality) : image;
    for (const auto quality : { 0.8f, 0.6f, 0.45f, 0.3f })
    {
        juce::MemoryOutputStream stream;
        juce::JPEGImageFormat jpeg;
        jpeg.setQuality (quality);
        jpeg.writeImageToStream (shown.convertedToFormat (juce::Image::RGB), stream);
        out.picture = stream.getMemoryBlock();
        if (out.picture.getSize() < 100 * 1024)
            break;
    }
    out.pictureType = "image/jpeg";
    out.text = "Pulse's screen now, " + juce::String (image.getWidth()) + " by " + juce::String (image.getHeight()) + (image.getHeight() > image.getWidth() ? " (upright)." : " (sideways).");
    return out;
}

Answer Tools::Impl::show (const Args& a)
{
    te::AudioTrack* t = nullptr;
    te::Clip* c = nullptr;
    if (a.has ("region"))
    {
        c = &region (a.text ("region"));
        t = dynamic_cast<te::AudioTrack*> (c->getTrack());
    }
    if (a.has ("track"))
        t = &track (a.text ("track"));
    auto beat = -1.0; // 이 자리가 보이게 (-1: 옆으로는 그대로)
    if (a.has ("at"))
        session.seek (beat = position (a, "at", 0.0));
    else if (c != nullptr)
        beat = session.clipStartBeat (*c);
    if (t != nullptr)
    {
        // 음을 보여 달라는데 리전을 짚지 않았으면 재생 자리에서 가장 가까운 리전으로
        if (c == nullptr)
            for (auto* clip : t->getClips())
            {
                const auto away = [this] (te::Clip& x) { return std::abs (session.clipStartBeat (x) + session.clipLengthBeats (x) * 0.5 - session.positionBeats()); };
                if (c == nullptr || away (*clip) < away (*c))
                    c = clip;
            }
        session.select (t, c);
    }
    Answer out;
    const auto what = a.text ("what");
    if (tools.screen.show && ! tools.screen.show (what, t, c, beat))
        throw Problem { "Pulse can't show that right now." };
    out.text = "Now on the person's screen: " + what.replaceCharacter ('_', ' ') + (t != nullptr ? " of " + named (*t) : juce::String()) + (beat >= 0.0 ? ", at " + at (beat) : juce::String()) + ".";
    return out;
}

Answer Tools::Impl::play (const Args& a)
{
    Answer out;
    if (a.text ("action") == "stop")
    {
        if (a.flag ("cycle_off"))
            session.setLoopEnabled (false);
        if (session.isPlaying())
            session.togglePlay();
        out.text = "Stopped at " + at (session.positionBeats()) + ".";
        return out;
    }
    if (a.has ("cycle_from") != a.has ("cycle_to"))
        throw Problem { "A cycle needs both cycle_from and cycle_to." };
    if (a.has ("cycle_from"))
    {
        const auto from = position (a, "cycle_from", 0.0), to = position (a, "cycle_to", 0.0);
        if (to < from + 0.5)
            throw Problem { "cycle_to must come after cycle_from." };
        session.setLoopRange (from, to);
        session.setLoopEnabled (true);
        if (! a.has ("from"))
            session.seek (from);
    }
    else if (a.flag ("cycle_off"))
        session.setLoopEnabled (false);
    juce::String said;
    if (a.has ("from"))
    {
        const auto from = position (a, "from", 0.0);
        // 돌리는 구간 밖에서 틀라고 하면 그 구간은 끈다: 켜 두면 엔진이 구간의 처음으로 데려간다
        if (session.loopEnabled() && (from < session.loopStartBeat() - 1.0e-3 || from >= session.loopEndBeat() - 1.0e-3))
        {
            said = " The cycle " + range (session.loopStartBeat(), session.loopEndBeat()) + " is off now, because this starts outside it.";
            session.setLoopEnabled (false);
        }
        session.seek (from);
    }
    if (! session.isPlaying())
        session.togglePlay();
    out.text = "Playing from " + at (a.has ("from") ? position (a, "from", 0.0) : session.positionBeats()) + (session.loopEnabled() ? ", looping " + range (session.loopStartBeat(), session.loopEndBeat()) : juce::String()) + "." + said;
    return out;
}

} // namespace pd::ai
