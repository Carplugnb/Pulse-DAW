// AI 가 부른 도구를 차례대로 하나씩 한다. 인자를 살피고, 부품을 찾고, 고친 것을 되돌리기 한 번으로 묶는다.
#include "Hands.h"
#include "../plugins/BuiltIns.h"

namespace pd::ai
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

juce::String brief (const juce::String& s, int most) { return s.length() > most ? s.substring (0, most - 1) + u8 ("…") : s; }
juce::String db (double v) { return v <= -99.0 ? juce::String ("-inf dB") : (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB"; }

//==============================================================================
// 인자 살피기: 쓰는 만큼만의 JSON Schema

/** 두 이름이 얼마나 다른지 (고쳐야 할 글자 수) */
static int distance (const juce::String& a, const juce::String& b)
{
    std::vector<int> row ((size_t) b.length() + 1);
    for (size_t j = 0; j < row.size(); ++j)
        row[j] = (int) j;
    for (int i = 1; i <= a.length(); ++i)
    {
        auto diagonal = row[0];
        row[0] = i;
        for (int j = 1; j <= b.length(); ++j)
        {
            const auto above = row[(size_t) j];
            row[(size_t) j] = juce::jmin (above + 1, row[(size_t) j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1));
            diagonal = above;
        }
    }
    return row.back();
}

static juce::String closest (const juce::String& wanted, const juce::StringArray& names)
{
    juce::String best;
    auto least = 1000;
    for (const auto& n : names)
    {
        const auto w = wanted.toLowerCase(), m = n.toLowerCase();
        const auto d = m.contains (w) || w.contains (m) ? 1 : distance (w, m);
        if (d < least)
        {
            least = d;
            best = n;
        }
    }
    return least <= juce::jmax (2, wanted.length() / 2) ? best : juce::String();
}

juce::String check (const juce::var& schema, const juce::var& value, const juce::String& where)
{
    const auto type = schema["type"].toString();
    const auto here = where.isEmpty() ? juce::String ("The arguments") : where;
    if (type == "object")
    {
        const auto* o = value.getDynamicObject();
        if (o == nullptr)
            return where.isEmpty() && (value.isVoid() || value.isUndefined()) ? check (schema, juce::var (new juce::DynamicObject()), where) : here + " must be an object.";
        const auto* properties = schema["properties"].getDynamicObject();
        const auto closed = schema.hasProperty ("additionalProperties") && ! (bool) schema["additionalProperties"];
        for (const auto& [name, v] : o->getProperties())
        {
            if (v.isVoid() || v.isUndefined())
                continue; // null 은 적지 않은 것으로 본다
            const auto known = properties != nullptr && properties->hasProperty (name);
            if (! known && closed)
            {
                juce::StringArray names;
                if (properties != nullptr)
                    for (const auto& p : properties->getProperties())
                        names.add (p.name.toString());
                const auto near = closest (name.toString(), names);
                return (where.isEmpty() ? juce::String() : where + ": ") + "there is no \"" + name.toString() + "\"" + (near.isNotEmpty() ? ". Did you mean \"" + near + "\"?" : juce::String (".")) + " It takes: "
                       + (names.isEmpty() ? juce::String ("nothing") : names.joinIntoString (", ")) + ".";
            }
            if (known)
                if (const auto wrong = check (properties->getProperty (name), v, where.isEmpty() ? name.toString() : where + "." + name.toString()); wrong.isNotEmpty())
                    return wrong;
        }
        if (const auto* required = schema["required"].getArray())
            for (const auto& r : *required)
                if (const auto v = o->getProperty (r.toString()); v.isVoid() || v.isUndefined())
                    return (where.isEmpty() ? juce::String() : where + ": ") + "\"" + r.toString() + "\" is missing.";
        return {};
    }
    if (type == "array")
    {
        const auto* a = value.getArray();
        if (a == nullptr)
            return here + " must be a list.";
        if (schema.hasProperty ("minItems") && a->size() < (int) schema["minItems"])
            return here + " is empty.";
        if (schema.hasProperty ("maxItems") && a->size() > (int) schema["maxItems"])
            return here + " may hold at most " + schema["maxItems"].toString() + " items.";
        for (int i = 0; i < a->size(); ++i)
            if (const auto wrong = check (schema["items"], a->getReference (i), here + "[" + juce::String (i) + "]"); wrong.isNotEmpty())
                return wrong;
        return {};
    }
    if (type == "string")
    {
        if (value.isObject() || value.isArray() || value.isBool())
            return here + " must be text.";
        if (const auto* names = schema["enum"].getArray(); names != nullptr && ! names->contains (value))
        {
            juce::StringArray list;
            for (const auto& n : *names)
                list.add (n.toString());
            return here + " must be one of: " + list.joinIntoString (", ") + ".";
        }
        return {};
    }
    if (type == "number" || type == "integer")
    {
        // "-6" 처럼 글로 적은 수도 받는다
        const auto s = value.toString().trim();
        if (! (value.isInt() || value.isInt64() || value.isDouble()) && ! (value.isString() && s.isNotEmpty() && s.containsOnly ("+-.0123456789")))
            return here + " must be a number.";
        const auto v = value.isString() ? s.getDoubleValue() : (double) value;
        if (! std::isfinite (v))
            return here + " must be a number.";
        if (schema.hasProperty ("minimum") && v < (double) schema["minimum"])
            return here + " must be at least " + schema["minimum"].toString() + " (it is " + text::number (v) + ").";
        if (schema.hasProperty ("maximum") && v > (double) schema["maximum"])
            return here + " must be at most " + schema["maximum"].toString() + " (it is " + text::number (v) + ").";
        return {};
    }
    if (type == "boolean" && ! value.isBool() && ! (value.isInt() || value.toString() == "true" || value.toString() == "false"))
        return here + " must be true or false.";
    return {};
}

//==============================================================================
Tools::Tools (Session& s) : impl_ (std::make_unique<Impl> (s, *this)) {}

Tools::~Tools()
{
    *impl_->alive = false;
}

bool Tools::isWorking() const { return impl_->working; }

void Tools::call (const juce::String& name, const juce::var& arguments, bool mayChange, Done done)
{
    JUCE_ASSERT_MESSAGE_THREAD
    impl_->waiting.push_back ({ name, arguments, mayChange, std::move (done) });
    impl_->next();
}

void Tools::Impl::next()
{
    if (working || waiting.empty())
        return;
    auto job = std::move (waiting.front());
    waiting.pop_front();
    const auto refuse = [&] (const juce::String& why)
    {
        Answer a;
        a.failed = true;
        a.text = why;
        if (job.done)
            job.done (std::move (a));
        next();
    };

    const auto* tool = Tools::find (job.name);
    if (tool == nullptr)
        return refuse ("There is no tool called \"" + job.name + "\".");
    const auto changes = tool->kind == Kind::changes || tool->kind == Kind::removes;
    if (changes && ! job.mayChange)
        return refuse (u8 ("The person has allowed looking at the song but not changing it. They can allow changes in Pulse under Settings > AI 연결 (고치기까지)."));
    if (const auto wrong = check (tool->schema, job.arguments); wrong.isNotEmpty())
        return refuse (wrong);
    if (session.isExporting())
        return refuse ("Pulse is exporting a file right now. Try again in a moment.");
    if ((changes || tool->name == "listen" || tool->name == "play" || tool->name == "open_song") && (session.isRecording() || session.isPreparingRecording()))
        return refuse ("The person is recording right now. Wait until they have stopped.");

    if (changes && tools.screen.handsOn && tools.screen.handsOn() && ++held < 100)
    {
        waiting.push_front (std::move (job));
        juce::Timer::callAfterDelay (150, [this, still = alive] { if (*still) next(); });
        return;
    }
    held = 0;

    working = true;
    run (*tool, Args (job.arguments), [this, done = std::move (job.done), still = alive] (Answer a)
    {
        if (! *still)
            return;
        working = false;
        if (done)
            done (std::move (a));
        if (*still)
            next();
    });
}

void Tools::Impl::run (const Tool& tool, const Args& args, Done done)
{
    if (tool.name == "listen" || tool.name == "master") // 뒤에서 오래 하는 것
    {
        try { tool.name == "listen" ? listen (args, done) : master (args, done); }
        catch (const Problem& p)
        {
            Answer a;
            a.failed = true;
            a.text = p.text;
            done (std::move (a));
        }
        return;
    }

    if (tool.name == "look") // 방금 띄운 것이 다 열린 뒤에 (화면의 움직임은 길어야 0.24초)
    {
        juce::Timer::callAfterDelay (350, [this, done, still = alive]
        {
            if (! *still)
                return;
            Answer a;
            try { a = look(); }
            catch (const Problem& p)
            {
                a.failed = true;
                a.text = p.text;
            }
            done (std::move (a));
        });
        return;
    }

    using Act = Answer (Impl::*) (const Args&);
    static const std::map<juce::String, Act> acts {
        { "get_song", &Impl::getSong }, { "get_notes", &Impl::getNotes }, { "list_sounds", &Impl::listSounds }, { "list_effects", &Impl::listEffects },
        { "get_device", &Impl::getDevice }, { "show", &Impl::show }, { "play", &Impl::play }, { "set_song", &Impl::setSong },
        { "set_chords", &Impl::setChords }, { "add_tracks", &Impl::addTracks }, { "change_tracks", &Impl::changeTracks }, { "write_notes", &Impl::writeNotes },
        { "edit_notes", &Impl::editNotes }, { "edit_regions", &Impl::editRegions }, { "arrange_bars", &Impl::arrangeBars }, { "add_band_part", &Impl::addBandPart },
        { "add_effects", &Impl::addEffects }, { "set_device", &Impl::setDevice }, { "automate", &Impl::automate }, { "remove", &Impl::remove }, { "undo", &Impl::undo },
        { "new_song", &Impl::newSong }, { "open_song", &Impl::openSong } };

    Answer a;
    // 이 일이 사람에게 '되돌리기' 알림을 하나하나 띄우지 않게 한다: 끝나고 한 줄로 알린다 (Link.cpp)
    const juce::ScopedValueSetter<std::function<void (const juce::String&)>> quiet (session.onRemoved, nullptr);
    try
    {
        a = (this->*acts.at (tool.name)) (args);
    }
    catch (const Problem& p)
    {
        a = {};
        a.failed = true;
        a.text = p.text;
    }
    done (std::move (a));
}

void Tools::Impl::change (const juce::String& tool, const juce::Array<te::AudioTrack*>& touched, const std::function<void()>& fn)
{
    auto& um = session.undoManager();
    for (auto* t : touched)
        if (t != nullptr)
        {
            if (session.isFreezing (*t))
                session.cancelFreeze (*t);
            if (session.isTrackFrozen (*t))
                session.setTrackFrozen (*t, false);
        }
    std::optional<Problem> problem;
    session.batch (("AI: " + tool).toRawUTF8(), [&]
    {
        const Session::ScopedNotifyOnce once (session);
        try { fn(); }
        catch (const Problem& p) { problem = p; }
    });
    if (! problem.has_value())
        return;
    if (um.getNumActionsInCurrentTransaction() > 0)
        session.undo(); // 반쯤 고친 채로 두지 않는다
    throw Problem { problem->text + " Nothing was changed." };
}

//==============================================================================
double Tools::Impl::songEnd() const
{
    auto end = 0.0;
    for (auto* t : session.tracks())
        for (auto* c : t->getClips())
            end = juce::jmax (end, session.clipStartBeat (*c) + session.clipLengthBeats (*c));
    const auto chords = session.chordEvents();
    if (! chords.empty())
        end = juce::jmax (end, session.chordEndBeat (chords, (int) chords.size() - 1));
    return session.ceilToBar (end - 1.0e-6);
}

double Tools::Impl::position (const Args& a, const char* name, double fallback) const
{
    if (! a.has (name))
        return fallback;
    const auto p = text::readPosition (map(), a.text (name), songEnd());
    if (! p.has_value())
        throw Problem { text::positionHelp (a.text (name)) };
    return *p;
}

double Tools::Impl::barPosition (const Args& a, const char* name, double fallback) const
{
    const auto beat = position (a, name, fallback);
    if (std::abs (session.barMap().roundToBar (beat) - beat) > 1.0e-3)
        throw Problem { "\"" + juce::String (name) + "\" must be the start of a bar, not " + at (beat) + "." };
    return beat;
}

te::AudioTrack& Tools::Impl::track (const juce::String& ref, bool returnsToo) const
{
    const auto wanted = ref.trim();
    const auto all = session.tracks();
    const auto known = [&]
    {
        juce::StringArray names;
        for (auto* t : all)
            names.add (named (*t));
        return names.isEmpty() ? juce::String ("The song has no tracks.") : "Tracks: " + names.joinIntoString (", ") + ".";
    };
    if (wanted.isEmpty())
        throw Problem { "Which track? " + known() };

    juce::Array<te::AudioTrack*> returns;
    for (const auto& [which, bus] : session.busTracks())
    {
        juce::ignoreUnused (which);
        returns.add (bus);
    }

    if ((wanted.startsWithChar ('T') || wanted.startsWithChar ('t')) && wanted.substring (1).containsOnly ("0123456789") && wanted.length() > 1)
    {
        const auto number = wanted.substring (1);
        for (auto* list : { &all, &std::as_const (returns) })
            for (auto* t : *list)
                if (t->itemID.toString() == number)
                {
                    if (list == &returns && ! returnsToo)
                        throw Problem { named (*t) + " is an effect return, not a track. This works on tracks only. " + known() };
                    return *t;
                }
        throw Problem { "There is no track " + wanted + ". " + known() };
    }
    juce::Array<te::AudioTrack*> same, similar;
    for (auto* t : all)
    {
        if (t->getName().equalsIgnoreCase (wanted))
            same.add (t);
        else if (t->getName().containsIgnoreCase (wanted))
            similar.add (t);
    }
    if (same.isEmpty() && returnsToo)
        for (const auto& [which, bus] : session.busTracks())
            if (session.busName (which).equalsIgnoreCase (wanted) || (which == Session::Bus::reverb && wanted.containsIgnoreCase ("reverb")) || (which == Session::Bus::delay && wanted.containsIgnoreCase ("delay")))
                return *bus;
    if (same.isEmpty() && wanted.containsOnly ("0123456789") && juce::isPositiveAndBelow (wanted.getIntValue() - 1, all.size()))
        return *all[wanted.getIntValue() - 1]; // 몇 번째 트랙
    if (same.isEmpty())
        same = similar;
    if (same.size() == 1)
        return *same.getFirst();
    if (same.size() > 1)
    {
        juce::StringArray names;
        for (auto* t : same)
            names.add (named (*t));
        throw Problem { "More than one track fits \"" + wanted + "\": " + names.joinIntoString (", ") + ". Use the id." };
    }
    throw Problem { "There is no track \"" + wanted + "\". " + known() };
}

te::AudioTrack& Tools::Impl::noteTrack (const juce::String& ref) const
{
    auto& t = track (ref);
    if (session.isAudioTrack (t))
        throw Problem { named (t) + " holds audio recordings, not notes." };
    if (session.isStack (t))
        throw Problem { named (t) + " is a group of tracks and holds no notes itself." };
    return t;
}

te::Clip& Tools::Impl::region (const juce::String& ref) const
{
    const auto number = ref.trim().trimCharactersAtStart ("Rr");
    if (number.isNotEmpty() && number.containsOnly ("0123456789"))
        for (auto* t : session.tracks())
            for (auto* c : t->getClips())
                if (c->itemID.toString() == number)
                    return *c;
    throw Problem { "There is no region \"" + ref + "\". get_song lists the regions with their ids (R1010)." };
}

te::Plugin& Tools::Impl::device (te::AudioTrack& t, const juce::String& ref) const
{
    const auto wanted = ref.trim();
    if (wanted.isEmpty() || wanted.equalsIgnoreCase ("instrument"))
    {
        if (auto* inst = session.instrumentOf (t))
            return *inst;
        throw Problem { named (t) + " has no instrument." };
    }
    juce::StringArray names;
    te::Plugin* similar = nullptr;
    for (auto* p : session.effectsOf (t))
    {
        if (id (*p).equalsIgnoreCase (wanted) || p->getName().equalsIgnoreCase (wanted) || (builtInIdOf (*p).isNotEmpty() && builtInIdOf (*p).equalsIgnoreCase (wanted)))
            return *p;
        if (similar == nullptr && p->getName().containsIgnoreCase (wanted))
            similar = p;
        names.add (id (*p) + " " + p->getName());
    }
    if (similar != nullptr)
        return *similar;
    if (auto* inst = session.instrumentOf (t); inst != nullptr && (inst->getName().equalsIgnoreCase (wanted) || id (*inst).equalsIgnoreCase (wanted)))
        return *inst;
    throw Problem { named (t) + " has no effect \"" + wanted + "\". " + (names.isEmpty() ? juce::String ("It has no effects yet.") : "It has: " + names.joinIntoString (", ") + ".") };
}

te::Plugin& Tools::Impl::effect (const juce::String& ref) const
{
    const auto look = [&] (te::AudioTrack& t) -> te::Plugin*
    {
        for (auto* p : session.effectsOf (t))
            if (id (*p).equalsIgnoreCase (ref.trim()))
                return p;
        return nullptr;
    };
    for (auto* t : session.tracks())
        if (auto* p = look (*t))
            return *p;
    for (const auto& [which, bus] : session.busTracks())
    {
        juce::ignoreUnused (which);
        if (auto* p = look (*bus))
            return *p;
    }
    throw Problem { "There is no effect \"" + ref + "\". get_song lists the effects of each track with their ids (E1021)." };
}

bool Tools::Impl::isDrumTrack (te::AudioTrack& t) const { return session.drumKit (t).isNotEmpty(); }

double Tools::Impl::volumeOf (te::AudioTrack& t) const { return session.volumeDb (t); }

} // namespace pd::ai
