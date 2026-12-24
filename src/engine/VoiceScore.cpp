#include "VoiceScore.h"
#include "../plugins/BuiltIns.h"

namespace pd::voicescore
{
juce::String get (const te::MidiNote& n) { return n.state.getProperty (lyricProperty).toString(); }

void set (te::MidiNote& n, const juce::String& text, juce::UndoManager* um)
{
    if (const auto t = text.trim(); t.isEmpty())
        n.state.removeProperty (lyricProperty, um);
    else
        n.state.setProperty (lyricProperty, t, um);
}

voice::PulseVoiceProcessor* voiceOf (Session& session, te::AudioTrack& track) { return innerOf<voice::PulseVoiceProcessor> (session.instrumentOf (track)); }

static void inOrder (std::vector<te::MidiNote*>& notes)
{
    std::stable_sort (notes.begin(), notes.end(), [] (const te::MidiNote* a, const te::MidiNote* b) { return a->getStartBeat() < b->getStartBeat(); });
}

int spread (std::vector<te::MidiNote*> notes, const juce::String& text, juce::UndoManager* um)
{
    inOrder (notes);
    const auto syllables = voice::lyrics::split (text.toStdString());
    size_t used = 0;
    for (auto* n : notes)
    {
        if (used < syllables.size())
            set (*n, juce::String::fromUTF8 (voice::lyrics::encode (syllables[used++].text).c_str()), um);
        else
            set (*n, syllables.empty() ? juce::String() : juce::String::fromUTF8 ("ー"), um);
    }
    return (int) used;
}

juce::String join (std::vector<te::MidiNote*> notes)
{
    inOrder (notes);
    juce::StringArray all;
    for (auto* n : notes)
        if (const auto t = get (*n); t.isNotEmpty())
            all.add (t);
    return all.joinIntoString (" ");
}

std::vector<voice::Note> collect (te::AudioTrack& track)
{
    std::vector<voice::Note> out;
    auto& tempo = track.edit.tempoSequence;
    const auto trackTranspose = (int) track.state.getProperty (Session::idTrackTranspose, 0), trackVelocity = (int) track.state.getProperty (Session::idTrackVelocity, 0);
    const auto low = (int) track.state.getProperty (Session::idKeyLow, 0), high = (int) track.state.getProperty (Session::idKeyHigh, 127);
    for (auto* c : track.getClips())
    {
        auto* clip = dynamic_cast<te::MidiClip*> (c);
        if (clip == nullptr || clip->isMuted())
            continue;
        const auto transpose = trackTranspose + (int) clip->state.getProperty (Session::idPlayTranspose, 0);
        const auto velocity = trackVelocity + (int) clip->state.getProperty (Session::idVelocityOffset, 0);
        const auto delay = (double) clip->state.getProperty (Session::idDelayMs, 0.0) * 0.001;
        const auto from = clip->getPosition().getStart().inSeconds(), to = clip->getPosition().getEnd().inSeconds();
        const auto offset = clip->getOffsetInBeats().inBeats(), startBeat = clip->getStartBeat().inBeats();
        for (auto* n : clip->getSequenceLooped().getNotes())
        {
            if (n->isMute())
                continue;
            const auto pitch = n->getNoteNumber() + transpose;
            if (pitch < juce::jmax (0, low) || pitch > juce::jmin (127, high))
                continue;
            const auto b = startBeat - offset + n->getStartBeat().inBeats();
            voice::Note v;
            v.start = juce::jmax (from, tempo.toTime (te::BeatPosition::fromBeats (b)).inSeconds());
            v.end = juce::jmin (to, tempo.toTime (te::BeatPosition::fromBeats (b + n->getLengthBeats().inBeats())).inSeconds());
            if (v.end - v.start < 0.01 || v.start >= to)
                continue;
            v.start = juce::jmax (0.0, v.start + delay);
            v.end += delay;
            v.pitch = (float) pitch;
            v.velocity = (float) juce::jlimit (1, 127, n->getVelocity() + velocity) / 127.0f;
            v.lyric = get (*n).toStdString();
            out.push_back (std::move (v));
        }
    }
    return out;
}

//==============================================================================
Feeder::Feeder (Session& s) : session_ (s)
{
    session_.addListener (this);
    attach();
}

Feeder::~Feeder()
{
    session_.removeListener (this);
    watched_.removeListener (this);
}

void Feeder::attach()
{
    watched_.removeListener (this);
    watched_ = session_.edit().state;
    watched_.addListener (this);
    changed();
}

void Feeder::flush()
{
    stopTimer();
    for (auto* t : te::getAudioTracks (session_.edit()))
        if (auto* v = voiceOf (session_, *t))
            v->setScore (collect (*t));
}
} // namespace pd::voicescore
