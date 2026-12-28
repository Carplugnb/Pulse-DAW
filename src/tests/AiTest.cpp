#include "AiTest.h"
#include "AiCaller.h"
#include "../ai/Endpoint.h"
#include "../ai/SongText.h"
#include "../ai/SoundBook.h"
#include "../plugins/BuiltIns.h"

namespace pd
{

namespace
{
    juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    /** 답의 첫머리 (시험 결과에 적는다) */
    juce::String head (const ai::Answer& a, int most = 160) { return "\"" + a.text.replaceCharacter ('\n', '/').substring (0, most) + "\""; }

    /** T1004 "이름" 에서 T1004 */
    juce::StringArray idsIn (const juce::String& text, juce::juce_wchar kind)
    {
        juce::StringArray out;
        for (int i = 0; i < text.length(); ++i)
            if (text[i] == kind && (i == 0 || ! juce::CharacterFunctions::isLetterOrDigit (text[i - 1])))
                if (const auto digits = text.substring (i + 1).initialSectionContainingOnly ("0123456789"); digits.length() >= 3)
                    out.addIfNotAlreadyThere (juce::String::charToString (kind) + digits);
        return out;
    }

    /** 트랙에 적힌 음: "박 음 길이 세기" */
    juce::StringArray notesOf (Session& s, te::AudioTrack& t)
    {
        struct N { double beat; int pitch; double length; int velocity; };
        std::vector<N> all;
        for (auto* c : t.getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (c))
                for (auto* n : midi->getSequence().getNotes())
                    if (const auto at = s.clipContentStart (*midi) + n->getStartBeat().inBeats(); at >= s.clipStartBeat (*c) - 1.0e-4 && at < s.clipStartBeat (*c) + s.clipLengthBeats (*c) - 1.0e-4)
                        all.push_back ({ at, n->getNoteNumber(), n->getLengthBeats().inBeats(), n->getVelocity() });
        std::sort (all.begin(), all.end(), [] (const N& a, const N& b) { return a.beat < b.beat - 1.0e-4 || (std::abs (a.beat - b.beat) <= 1.0e-4 && a.pitch < b.pitch); });
        juce::StringArray out;
        for (const auto& n : all)
            out.add (ai::text::number (n.beat, 2) + " " + juce::String (n.pitch) + " " + ai::text::number (n.length, 2) + " " + juce::String (n.velocity));
        return out;
    }

    juce::String chordsOf (Session& s)
    {
        juce::StringArray out;
        for (const auto& c : s.chordEvents())
            out.add (ai::text::number (c.beat, 2) + ":" + s.chordName (c.chord));
        return out.joinIntoString (" ");
    }
    juce::String sectionsOf (Session& s)
    {
        juce::StringArray out;
        for (const auto& m : s.markers())
            out.add (ai::text::number (m.beat, 2) + ":" + m.name);
        return out.joinIntoString (" ");
    }
}

//==============================================================================
void selfTestAiText (test::Checker& check)
{
    using namespace ai::text;
    const BarMap four;                                                     // 4/4
    const BarMap mixed ({ { 0, 4, 4 }, { 4, 6, 8 }, { 6, 7, 8 }, { 8, 3, 4 } }); // 마디 5 부터 6/8, 7 부터 7/8, 9 부터 3/4

    // 자리
    const auto reads = [&] (const BarMap& m, const char* text, double wanted, double end = -1.0)
    {
        const auto got = readPosition (m, text, end);
        return got.has_value() && std::abs (*got - wanted) < 1.0e-6;
    };
    check (reads (four, "1:1", 0.0) && reads (four, "5:1", 16.0) && reads (four, "5", 16.0) && reads (four, "5:3.5", 18.5) && reads (four, "5.3.2", 18.25) && reads (four, " 2:4 ", 7.0)
               && reads (four, "start", 0.0) && reads (four, "END", 32.0, 32.0),
           "positions are read: bar:beat, a bar alone, Pulse's own 5.3.2, start and end");
    check (reads (mixed, "5:1", 16.0) && reads (mixed, "5:4", 17.5) && reads (mixed, "6:1", 19.0) && reads (mixed, "7:1", 22.0) && reads (mixed, "7:7", 25.0) && reads (mixed, "9:3", 31.0),
           "and in 6/8 and 7/8 a beat is an eighth, as on screen");
    check (! readPosition (four, "").has_value() && ! readPosition (four, "0:1").has_value() && ! readPosition (four, "5:0").has_value() && ! readPosition (four, "5.5").has_value()
               && ! readPosition (four, "-3").has_value() && ! readPosition (four, "bar 5").has_value() && ! readPosition (four, "5:1:2").has_value() && ! readPosition (four, "end").has_value()
               && ! readPosition (four, "9999999").has_value(),
           "what can't be read is refused, not guessed");
    int odd = 0;
    for (const auto& m : { four, mixed })
        for (double beat = 0.0; beat < 60.0; beat += 1.0 / 12.0)
            if (const auto back = readPosition (m, position (m, beat)); ! back.has_value() || std::abs (*back - beat) > 0.002)
                ++odd;
    check (odd == 0, "a position written out reads back as the same place, triplets too (" + juce::String (odd) + " don't)");
    check (position (four, 18.5) == "5:3.5" && position (mixed, 17.5) == "5:4" && position (four, 0.0) == "1:1" && position (four, 16.0 - 1.0e-9) == "5:1", "positions are written the short way");

    // 음 이름
    check (readPitch ("C4") == 60 && readPitch ("c4") == 60 && readPitch ("F#3") == 54 && readPitch ("Bb2") == 46 && readPitch ("B#3") == 60 && readPitch ("Cb4") == 59 && readPitch ("C-1") == 0 && readPitch ("G9") == 127
               && readPitch ("60") == 60 && readPitch ("kick") == 36 && readPitch ("Closed Hat") == 42 && readPitch ("open_hat") == 46 && readPitch ("BD") == 36,
           "pitches are read by name, number and drum");
    check (! readPitch ("H4").has_value() && ! readPitch ("C").has_value() && ! readPitch ("C12").has_value() && ! readPitch ("200").has_value() && ! readPitch ("boom").has_value() && ! readPitch ("").has_value(), "and nonsense is not");
    int wrong = 0;
    for (int p = 0; p < 128; ++p)
        for (const auto flats : { false, true })
            wrong += readPitch (pitchName (p, flats)) == p ? 0 : 1;
    for (int p = 0; p < 128; ++p)
        if (drumName (p).isNotEmpty())
            wrong += readPitch (drumName (p)) == p ? 0 : 1;
    check (wrong == 0, "every pitch and drum name reads back as itself");

    // 이어 쓰기
    {
        const auto p = readPhrase (four, 0.0, "A2/1.5 A2/0.5 C3/1 r/1 | F2/2 G2+B2+D3@110 |");
        check (p.ok() && p.notes.size() == 7 && std::abs (p.end - 8.0) < 1.0e-9 && p.notes[3].velocity == 100 && p.notes[4].velocity == 110 && p.notes[4].pitch == 43 && p.notes[6].pitch == 50, "chords and velocities in a phrase");
        const auto off = readPhrase (four, 0.0, "C4/1 D4 E4 | F4");
        check (! off.ok() && off.error.contains ("1:4") && off.error.contains ("4 quarter") && off.error.contains ("3 are written"), "a bar line in the wrong place is caught, with the count: " + off.error);
        const auto late = readPhrase (four, 18.0, "C4/1 D4 | E4/4 |");
        check (late.ok(), "a phrase that starts in the middle of a bar fills the rest of it");
        const auto tie = readPhrase (four, 0.0, "C4/4 | ~/2 D4/2 |");
        check (tie.ok() && tie.notes.size() == 2 && std::abs (tie.notes[0].length - 6.0) < 1.0e-9 && std::abs (tie.notes[1].beat - 6.0) < 1.0e-9, "~ ties over the bar line");
        const auto triplets = readPhrase (four, 0.0, "C4/0.333 D4 E4 F4/0.67 G4/0.33 A4/2 |");
        check (triplets.ok() && std::abs (triplets.end - 4.0) < 1.0e-6, "triplets written as 0.333 and 0.67 add up to whole bars (" + number (triplets.end, 5) + ")" + triplets.error);
        const auto bad = readPhrase (four, 0.0, "C4/1 Q9 D4");
        check (! bad.ok() && bad.error.contains ("Item 2") && bad.error.contains ("Q9"), "an unreadable note is named: " + bad.error.substring (0, 60));
        check (! readPhrase (four, 0.0, "r/4").ok() && ! readPhrase (four, 0.0, "C4/0").ok() && ! readPhrase (four, 0.0, "C4@200").ok() && ! readPhrase (four, 0.0, "").ok(), "empty phrases, zero lengths and impossible velocities are refused");
    }

    // 칸
    {
        const auto g = readGrid (four, 16.0, 0.25, "kick: x...x...x...x...\nclap: ....x.......x...\nhat: ..x.\nopenhat: ..............X-");
        check (g.ok() && g.notes.size() == 4 + 2 + 4 + 1 && std::abs (g.end - 20.0) < 1.0e-9, "a grid: short lines repeat (" + juce::String ((int) g.notes.size()) + " hits)" + g.error);
        const auto open = std::find_if (g.notes.begin(), g.notes.end(), [] (const Note& n) { return n.pitch == 46; });
        check (open != g.notes.end() && std::abs (open->length - 0.5) < 1.0e-9 && open->velocity == 120 && std::abs (open->beat - 19.5) < 1.0e-9, "- holds a hit, X is an accent");
        const auto bars = readGrid (four, 0.0, 0.25, "kick: x...x...x...x... | x...x...x.x.x... |\nsnare: ....x.......x... | ....x.......x..o |");
        check (bars.ok() && std::abs (bars.end - 8.0) < 1.0e-9, "bar lines in a grid" + bars.error);
        const auto wrongBar = readGrid (four, 0.0, 0.25, "kick: x...x...x...x.. | x...");
        check (! wrongBar.ok() && wrongBar.error.contains ("Line 1"), "and one that is a step short is caught: " + wrongBar.error.substring (0, 110));
        const auto uneven = readGrid (four, 0.0, 0.25, "kick: x...x...x...x...\nhat: x.x.x.");
        check (! uneven.ok() && uneven.error.contains ("6 steps"), "lines that don't fit each other are refused: " + uneven.error.substring (0, 90));
        check (! readGrid (four, 0.0, 0.25, "kick x...").ok() && ! readGrid (four, 0.0, 0.25, "kick: x..q").ok() && ! readGrid (four, 0.0, 0.25, "boom: x...").ok() && ! readGrid (four, 0.0, 0.25, "kick: ....").ok(), "a missing colon, a strange step, an unknown drum and an empty grid too");
        // 칸으로 적었다가 다시 읽으면 같은 음
        const auto text = writeGrid (four, g.notes, 16.0, 20.0);
        const auto again = readGrid (four, 16.0, 0.25, text.fromFirstOccurrenceOf ("\n", false, false));
        auto same = again.ok() && again.notes.size() == g.notes.size();
        for (const auto& n : g.notes)
            same = same && std::any_of (again.notes.begin(), again.notes.end(), [&] (const Note& m) { return m.pitch == n.pitch && std::abs (m.beat - n.beat) < 1.0e-6 && m.velocity == n.velocity; });
        check (same, "a grid written out reads back the same:/" + text.replaceCharacter ('\n', '/'));
        check (writeGrid (four, { { 0.1, 0.25, 36, 100, {} } }, 0.0, 4.0).isEmpty(), "hits off the grid are not forced onto it");
        check (writeGrid (four, readGrid (four, 0.0, 0.25, "kick: x...x...x...x...x...x...x...x...").notes, 0.0, 8.0).startsWith ("Bars 1, 2\n"), "equal bars are written once");
    }

    // 목록
    {
        const auto e = readEvents (mixed, u8 ("5:1 C4 1 90 \"사\"\n5:4 E4+G4 0.5 80\n\n7:1 kick 0.25"));
        check (e.ok() && e.notes.size() == 4 && std::abs (e.notes[1].beat - 17.5) < 1.0e-9 && e.notes[0].lyric == u8 ("사") && e.notes[3].pitch == 36 && e.notes[3].velocity == 100 && std::abs (e.from - 16.0) < 1.0e-9 && std::abs (e.end - 22.25) < 1.0e-9,
               "a list of notes with chords, lyrics and drums" + e.error);
        const auto back = readEvents (mixed, writeEvents (mixed, e.notes, false, false));
        check (back.ok() && back.notes.size() == 4 && back.notes[0].lyric == u8 ("사") && std::abs (back.notes[2].length - 0.5) < 1.0e-9, "written out and read back:/" + writeEvents (mixed, e.notes, true, false).replaceCharacter ('\n', '/'));
        const auto bad = readEvents (four, "1:1 C4 1\n1:2 D4 one");
        check (! bad.ok() && bad.error.startsWith ("Line 2"), "the wrong line is named: " + bad.error.substring (0, 70));
        check (singableOrder ({ { 0.0, 1.0, 60, 90, {} }, { 0.0, 1.0, 67, 90, {} }, { 1.0, 1.0, 62, 90, {} } }) == std::vector<size_t> ({ 1, 2 }), "in a chord the top note sings");
    }
}

//==============================================================================
void selfTestAiTools (test::Checker& check)
{
    // 도구 목록: AI 앱들이 받아들이는 모양인지
    {
        juce::StringArray names, bad;
        const std::function<void (const juce::String&, const juce::var&)> walk = [&] (const juce::String& where, const juce::var& schema)
        {
            const auto type = schema["type"].toString();
            if (! juce::StringArray ("object", "array", "string", "number", "integer", "boolean").contains (type))
                bad.add (where + " has no type");
            if (type == "array")
                walk (where + "[]", schema["items"]);
            if (const auto* p = schema["properties"].getDynamicObject())
                for (const auto& [name, v] : p->getProperties())
                    walk (where + "." + name.toString(), v);
            if (const auto* r = schema["required"].getArray())
                for (const auto& name : *r)
                    if (! schema["properties"].hasProperty (name.toString()))
                        bad.add (where + " requires " + name.toString() + ", which it doesn't have");
        };
        for (const auto& t : ai::Tools::list())
        {
            if (t.name.length() > 64 || ! t.name.containsOnly ("abcdefghijklmnopqrstuvwxyz_") || names.contains (t.name) || t.title.isEmpty() || t.description.length() < 40)
                bad.add (t.name + " has a bad name, title or description");
            if (t.schema["type"].toString() != "object" || ! t.schema.hasProperty ("properties"))
                bad.add (t.name + " has no object schema");
            walk (t.name, t.schema);
            names.add (t.name);
        }
        const auto size = ai::Endpoint::json (ai::Endpoint::tools()).length();
        check (names.size() == 26 && bad.isEmpty(), "26 tools with proper names and schemas (" + juce::String (names.size()) + ", " + juce::String (size / 1024) + " KB in all)" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString ("; ")));
        check (ai::Tools::instructions().length() < 4000, "the instructions are short (" + juce::String (ai::Tools::instructions().length()) + " characters)");
    }

    const auto folder = test::freshFolder ("ai-tools");
    {
        Session session (folder, false);
        session.newProject (true);
        test::AiCaller call (session);
        juce::Array<juce::String> spoken;

        // 말로 고른 소리
        {
            using K = ai::sounds_::Sound::Kind;
            struct Wish { const char* words; K kind; const char* fits; };
            const Wish wishes[] = {
                { "studio drums", K::drums, "kit:studio" }, { "808 kit", K::drums, "kit:tr808" }, { "lofi drums", K::drums, "kit:lofi" }, { "jazz brushes drum kit", K::drums, "kit:jazz" }, { "drums", K::drums, "kit:" }, { "house drums", K::drums, "kit:house" },
                { "trap drums", K::drums, "kit:trap" }, { "acoustic piano", K::instrument, "grand" }, { "grand piano", K::instrument, "grand" }, { "piano", K::instrument, "grand" }, { "upright piano", K::instrument, "upright" }, { "felt piano", K::instrument, "grand-soft" },
                { "electric piano", K::instrument, "tine" }, { "rhodes", K::instrument, "tine" }, { "wurlitzer", K::instrument, "reed" }, { "warm pad", K::instrument, "warmpad" }, { "sub bass", K::instrument, "sub" }, { "808 bass", K::instrument, "bass808" },
                { "electric bass", K::instrument, "finger" }, { "synth bass", K::instrument, "" }, { "supersaw lead", K::instrument, "supersaw" }, { "strings", K::instrument, "strings" }, { "string section", K::instrument, "strings" }, { "acoustic guitar", K::instrument, "" },
                { "clean electric guitar", K::instrument, "clean" }, { "distorted guitar", K::instrument, "" }, { "finger bass", K::instrument, "finger" }, { "violin", K::instrument, "violin" }, { "brass section", K::instrument, "brass" }, { "saxophone", K::instrument, "sax" },
                { "flute", K::instrument, "flute" }, { "bell", K::instrument, "" }, { "chiptune lead", K::instrument, "" }, { "pluck", K::instrument, "pluck" }, { "organ", K::instrument, "" }, { "choir", K::instrument, "" }, { "synth lead", K::instrument, "" },
                { "female vocaloid singer", K::voice, "voice:" }, { "singing voice", K::voice, "voice:" }, { "따뜻한 패드", K::instrument, "warmpad" }, { "그랜드 피아노", K::instrument, "grand" }, { "노래하는 목소리", K::voice, "voice:" }, { "드럼", K::drums, "kit:" } };
            juce::StringArray picked, bad;
            for (const auto& w : wishes)
            {
                const auto s = ai::sounds_::pick (u8 (w.words));
                picked.add (u8 (w.words) + " -> " + (s.has_value() ? s->id + " " + s->name : juce::String ("nothing")));
                if (! s.has_value() || s->kind != w.kind || ! s->id.startsWith (w.fits))
                    bad.add (picked[picked.size() - 1]);
            }
            check.note (picked.joinIntoString ("; "));
            check (bad.isEmpty(), "sounds asked for in words are found" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString ("; ")));
            check (! ai::sounds_::pick ("xyzzy").has_value(), "and a word that means nothing finds nothing");
        }

        // 허락이 없으면 보기만
        {
            const auto before = session.undoManager().getUndoDescriptions().size();
            const auto no = call ("set_song", R"({"bpm": 90})", false);
            const auto yes = call ("get_song", "{}", false);
            check (no.failed && std::abs (session.bpm() - 90.0) > 0.1 && session.undoManager().getUndoDescriptions().size() == before && ! yes.failed && yes.text.contains ("BPM"), "with looking only, reading works and changing is refused: " + head (no));
        }

        // 새 곡
        const auto fresh = call ("new_song", R"({"name": "AI 시험곡", "bpm": 124, "key": "A minor"})");
        check (! fresh.failed && session.projectName() == u8 ("AI 시험곡") && std::abs (session.bpm() - 124.0) < 1.0e-6 && session.keyIsMinor() && session.keyRoot() == 9 && session.tracks().isEmpty() && ! session.undoManager().canUndo(),
               "new_song: " + head (fresh));

        // 잘못 부르면 무엇이 틀렸는지
        {
            const auto typo = call ("set_song", R"({"tempo": 90})");
            const auto near = call ("add_tracks", R"({"tracks": [{"sound": "warm pad", "volme_db": -3}]})");
            const auto missing = call ("add_tracks", R"({"tracks": [{"name": "x"}]})");
            const auto range = call ("set_song", R"({"bpm": 900})");
            const auto kind = call ("set_song", R"({"bpm": "fast"})");
            check (typo.failed && typo.text.contains ("bpm") && near.failed && near.text.contains ("Did you mean \"volume_db\"") && near.text.contains ("tracks[0]") && missing.failed && missing.text.contains ("sound") && range.failed && range.text.contains ("300")
                       && kind.failed && ! session.undoManager().canUndo() && session.tracks().isEmpty(),
                   "wrong arguments are explained: " + head (near));
            check (call ("no_such_tool").failed, "an unknown tool is refused");
        }

        // 트랙
        const auto added = call ("add_tracks", R"({"tracks": [
            {"sound": "studio drums", "name": "드럼", "volume_db": -4},
            {"sound": "finger", "name": "베이스", "pan": -10},
            {"sound": "electric piano", "name": "건반", "volume_db": -8, "pan": 25, "reverb": 30},
            {"sound": "wave:통통 베이스", "name": "신스"},
            {"sound": "singing voice", "name": "노래", "delay": 20}]})");
        const auto ids = idsIn (added.text, 'T');
        auto all = session.tracks();
        if (! check (! added.failed && all.size() == 5 && ids.size() == 5 && session.drumKit (*all[0]).isNotEmpty() && std::abs (session.volumeDb (*all[0]) + 4.0f) < 0.1f && std::abs (session.pan (*all[2]) - 0.25f) < 0.01f
                         && std::abs (session.busSend (*all[2], Session::Bus::reverb) - 0.3f) < 0.02f && std::abs (session.busSend (*all[4], Session::Bus::delay) - 0.2f) < 0.02f && all[1]->getName() == u8 ("베이스"),
                     "add_tracks makes five at once: " + head (added, 700)))
            return;
        check (session.undoManager().getUndoDescription() == "AI: add_tracks" && session.undoManager().getUndoDescriptions().size() == 1, "and that is one undo step");
        {
            const auto no = call ("add_tracks", R"({"tracks": [{"sound": "warm pad"}, {"sound": "xyzzy"}]})");
            check (no.failed && session.tracks().size() == 5, "one sound that can't be found stops the whole call: " + head (no));
        }

        // 코드
        const auto chords = call ("set_chords", R"({"chords": "Am | F | C G | E7/G#", "times": 2})");
        check (! chords.failed && chordsOf (session) == "0:Am 4:F 8:C 10:G 12:E7/G# 16:Am 20:F 24:C 26:G 28:E7/G#", "set_chords: " + chordsOf (session) + (chords.failed ? " " + head (chords) : juce::String()));
        {
            const auto bad = call ("set_chords", R"({"chords": "Am | Xq7", "from": "17"})");
            check (bad.failed && bad.text.contains ("Xq7") && session.chordEvents().size() == 10, "a chord that can't be read changes nothing: " + head (bad));
            const auto half = call ("set_chords", R"({"chords": "Dm - G C", "from": "9"})");
            check (! half.failed && chordsOf (session).endsWith ("32:Dm 34:G 35:C"), "- holds a chord: " + chordsOf (session).fromFirstOccurrenceOf ("32:", true, false));
            check (! call ("undo").failed && session.chordEvents().size() == 10, "undo takes it back");
        }

        // 음: 칸
        const auto beat = call ("write_notes", R"({"track": "드럼", "grid": "kick: x...x...x...x...\nclap: ....x.......x...\nhat: ..x...x...x...x.", "times": 8})");
        auto& drums = *session.tracks()[0];
        check (! beat.failed && notesOf (session, drums).size() == 10 * 8 && drums.getClips().size() == 1 && std::abs (session.clipLengthBeats (*drums.getClips().getFirst()) - 32.0) < 1.0e-6, "write_notes with a grid: " + head (beat));
        const auto readBack = call ("get_notes", R"({"track": "드럼", "from": "1", "to": "3"})");
        check (! readBack.failed && readBack.text.contains ("Bars 1, 2") && readBack.text.contains ("kick: x...x...x...x...") && readBack.text.contains ("clap: ....x.......x..."), "get_notes gives the grid back: " + head (readBack, 260));
        {
            const auto fill = call ("write_notes", R"({"track": "드럼", "from": "8:3", "grid": "snare: x.xxx.xX"})");
            const auto bars = notesOf (session, drums);
            check (! fill.failed && fill.text.contains ("Replaced 5 notes") && bars.size() == 80 - 5 + 6, "a fill replaces exactly its own half bar: " + head (fill));
            const auto more = call ("write_notes", R"({"track": "드럼", "from": "1", "grid": "crash: X...............", "keep": true})");
            check (! more.failed && notesOf (session, drums).size() == 82 && ! more.text.contains ("Replaced"), "keep adds without replacing: " + head (more));
            const auto silent = call ("write_notes", R"({"track": "드럼", "from": "20", "notes": "20:1 C7 1"})");
            check (! silent.failed && silent.text.contains ("no sound on"), "notes the kit can't play are pointed out: " + head (silent));
            call ("undo");
        }

        // 음: 이어 쓰기와 목록
        auto& bass = *session.tracks()[1];
        const auto line = call ("write_notes", R"({"track": "베이스", "phrase": "A1/1.5 A1/0.5 C2/1 E2/1 | F1/1.5 F1/0.5 A1/1 C2/1 | C2/2 G1/2 | E1/1 G#1/1 B1/1 E2/1@110 |", "times": 2})");
        check (! line.failed && notesOf (session, bass).size() == 28 && notesOf (session, bass)[0] == "0 33 1.5 100" && notesOf (session, bass)[13] == "15 40 1 110", "write_notes with a phrase: " + head (line));
        {
            const auto before = notesOf (session, bass);
            const auto bad = call ("write_notes", R"({"track": "베이스", "phrase": "A1/1 A1 A1 | C2/4"})");
            check (bad.failed && notesOf (session, bass) == before, "a miscounted bar writes nothing: " + head (bad));
            const auto both = call ("write_notes", R"({"track": "베이스", "phrase": "A1/4", "grid": "kick: x"})");
            check (both.failed && notesOf (session, bass) == before, "and two notations at once are refused");
            const auto low = call ("write_notes", R"({"track": "베이스", "phrase": "C0/4", "from": "9"})");
            check (! low.failed && low.text.contains ("outside the comfortable range"), "notes below the instrument are pointed out: " + head (low, 300));
            call ("undo");
            check (notesOf (session, bass) == before, "undo brings the bass line back");
        }
        const auto song = call ("write_notes", R"({"track": "노래", "phrase": "A4/1 C5 B4 A4 | G4/2 E4 |", "lyrics": "안녕하세요 나"})");
        check (! song.failed && notesOf (session, *session.tracks()[4]).size() == 6 && ! song.text.contains ("left out"), "a sung line takes its words: " + head (song));
        const auto sung = call ("get_notes", R"({"track": "노래"})");
        check (sung.text.contains (u8 ("\"안\"")) && sung.text.contains (u8 ("\"요\"")), "and get_notes shows them: " + head (sung, 260));
        const auto keys = call ("write_notes", R"({"track": "건반", "notes": "1:1 A3+C4+E4 4 80\n2:1 A3+C4+F4 4 80\n3:1 G3+C4+E4 2 80\n3:3 G3+B3+D4 2 80\n4:1 G#3+B3+D4+E4 4 80"})");
        check (! keys.failed && notesOf (session, *session.tracks()[2]).size() == 16, "write_notes with a list: " + head (keys));

        // 다듬기
        auto& piano = *session.tracks()[2];
        {
            const auto up = call ("edit_notes", R"({"track": "건반", "from": "1", "to": "2", "transpose": 2, "in_key": true})");
            check (! up.failed && notesOf (session, piano)[0] == "0 60 4 80" && notesOf (session, piano)[1] == "0 64 4 80" && notesOf (session, piano)[2] == "0 67 4 80", "a third up in the key: " + notesOf (session, piano).joinIntoString (", ", 0, 3));
            call ("undo");
            const auto shorter = call ("edit_notes", R"({"track": "건반", "length_scale": 0.5, "velocity_change": 10, "pitches": "A3-C4"})");
            check (! shorter.failed && notesOf (session, piano)[0] == "0 57 2 90" && notesOf (session, piano)[2] == "0 64 4 80", "only the named pitches change: " + head (shorter));
            call ("undo");
            const auto away = call ("edit_notes", R"({"track": "건반", "from": "4", "to": "5", "move": 8})");
            check (! away.failed && notesOf (session, piano).size() == 16 && notesOf (session, piano)[12].startsWith ("20 "), "notes moved past their region get a new one: " + notesOf (session, piano).joinIntoString (", ", 12));
            call ("undo");
            const auto loose = call ("edit_notes", R"({"track": "베이스", "humanize": 40})");
            const auto shaken = notesOf (session, bass);
            const auto tight = call ("edit_notes", R"({"track": "베이스", "quantize": 0.5})");
            auto onGrid = 0;
            for (const auto& n : notesOf (session, bass))
                onGrid += std::abs (std::fmod (n.getDoubleValue() + 0.01, 0.5) - 0.01) < 0.006 ? 1 : 0;
            auto moved = 0;
            for (const auto& n : shaken)
                moved += n.endsWith (" 100") || n.endsWith (" 110") ? 0 : 1;
            check (! loose.failed && ! tight.failed && shaken.size() == 28 && moved > 20 && onGrid == 28, "humanize loosens and quantize pulls back (" + juce::String (moved) + " of 28 struck differently; " + juce::String (onGrid) + " on the grid after)");
            call ("undo", R"({"steps": 2})");
            const auto held = call ("edit_notes", R"({"track": "베이스", "from": "3", "to": "4", "legato": true, "velocity": 70})");
            check (! held.failed && notesOf (session, bass)[8].endsWith (" 70"), "legato and a set velocity");
            call ("undo");
            const auto none = call ("edit_notes", R"({"track": "베이스", "from": "40", "to": "44", "transpose": 1})");
            const auto empty = call ("edit_notes", R"({"track": "베이스"})");
            check (none.failed && empty.failed && empty.text.contains ("Say what to change"), "nothing to change is said: " + head (none));
        }

        // 리전
        {
            const auto id = idsIn (line.text, 'R')[0];
            const auto copy = call ("edit_regions", "{\"regions\": [\"" + id + "\"], \"move_to\": \"9\", \"copy\": true}");
            check (! copy.failed && bass.getClips().size() == 2 && notesOf (session, bass).size() == 56 && notesOf (session, bass)[28] == "32 33 1.5 100", "copy a region to bar 9: " + head (copy));
            const auto split = call ("edit_regions", "{\"regions\": [\"" + id + "\"], \"split_at\": \"5\"}");
            check (! split.failed && bass.getClips().size() == 3 && split.text.contains ("New regions"), "split it at bar 5: " + head (split));
            const auto wrongSplit = call ("edit_regions", "{\"regions\": [\"" + id + "\"], \"split_at\": \"30\"}");
            check (wrongSplit.failed && bass.getClips().size() == 3, "a cut outside the region is refused: " + head (wrongSplit));
            call ("undo", R"({"steps": 2})");
            const auto loop = call ("edit_regions", "{\"regions\": [\"" + idsIn (song.text, 'R')[0] + "\"], \"repeat\": 3}");
            check (! loop.failed && session.tracks()[4]->getClips().size() == 4 && notesOf (session, *session.tracks()[4]).size() == 24, "repeat it three times: " + head (loop));
            const auto audioOnly = call ("edit_regions", "{\"regions\": [\"" + id + "\"], \"pitch\": 2}");
            check (audioOnly.failed && audioOnly.text.contains ("audio"), "audio settings on notes are explained: " + head (audioOnly));
            check (call ("edit_regions", R"({"regions": ["R99999"], "mute": true})").failed, "an unknown region is refused");
        }

        // 구간 · 마디
        {
            const auto sections = call ("set_song", R"({"sections": ["1 Intro", "5 Verse", "9 End"]})");
            check (! sections.failed && sectionsOf (session) == "0:Intro 16:Verse 32:End", "sections: " + sectionsOf (session));
            const auto before = notesOf (session, bass);
            const auto insert = call ("arrange_bars", R"({"action": "insert", "at": "5", "bars": 2})");
            const auto after = notesOf (session, bass);
            check (! insert.failed && after.size() == 28 && after[13] == before[13] && after[14] == "24 33 1.5 100" && sectionsOf (session) == "0:Intro 24:Verse 40:End" && chordsOf (session).contains ("12:E7/G# 24:Am"),
                   "two empty bars go in: " + sectionsOf (session) + " " + chordsOf (session) + (insert.failed ? head (insert) : juce::String()));
            const auto cut = call ("remove", R"({"bars": true, "from": "5", "to": "7"})");
            check (! cut.failed && notesOf (session, bass) == before && sectionsOf (session) == "0:Intro 16:Verse 32:End" && chordsOf (session).contains ("12:E7/G# 16:Am"), "and come out again: " + sectionsOf (session) + " " + chordsOf (session) + (cut.failed ? head (cut) : juce::String()));
            const auto twice = call ("arrange_bars", R"({"action": "copy", "from": "5", "to": "9", "at": "9"})");
            check (! twice.failed && notesOf (session, bass).size() == 28 + 14 && notesOf (session, drums).size() > 100 && sectionsOf (session) == "0:Intro 16:Verse 32:Verse" && chordsOf (session).endsWith ("32:Am 36:F 40:C 42:G 44:E7/G#"),
                   "a verse is copied with its chords and name: " + sectionsOf (session) + " " + chordsOf (session));
            const auto pushed = call ("arrange_bars", R"({"action": "copy", "from": "1", "to": "3", "at": "5", "push": true, "tracks": ["베이스"]})");
            check (! pushed.failed && notesOf (session, bass)[14] == "16 33 1.5 100" && notesOf (session, bass).size() == 42 + 8 && sectionsOf (session) == "0:Intro 24:Verse 40:Verse", "copied in between, pushing the rest: " + sectionsOf (session) + " " + head (pushed));
            call ("undo", R"({"steps": 4})");
            check (notesOf (session, bass) == before && sectionsOf (session) == "0:Intro 16:Verse 32:End", "four undos bring it all back");
            check (call ("arrange_bars", R"({"action": "copy", "from": "1", "to": "5", "at": "3"})").failed && call ("arrange_bars", R"({"action": "insert", "at": "5:2", "bars": 1})").failed, "copying into itself and cutting mid-bar are refused");
        }

        // 빠르기와 박자가 바뀌는 곡에서도 마디 넣고 빼기가 맞는지
        {
            call ("set_song", R"({"bpm": 90, "at": "7"})");
            call ("set_song", R"({"meter": "3/4", "at": "8"})");
            const auto before = notesOf (session, bass), sigs = juce::StringArray (juce::String (session.timeSignatures().size()), juce::String (session.bpmAt (30.0), 1));
            const auto tempoBar = [&] { return session.barIndexAt (session.tempoPoints().back().beat) + 1; };
            const auto in = call ("arrange_bars", R"({"action": "insert", "at": "3", "bars": 1})");
            const auto shifted = notesOf (session, bass);
            const auto meterBar = session.timeSignatures().back().bar + 1;
            check (! in.failed && shifted.size() == before.size() && shifted[8].startsWith ("12 ") && tempoBar() == 8 && meterBar == 9, "with a tempo and a meter change later on, both move along (tempo at bar " + juce::String (tempoBar()) + ", meter at bar " + juce::String (meterBar) + ")");
            const auto out = call ("remove", R"({"bars": true, "from": "3", "to": "4"})");
            check (! out.failed && notesOf (session, bass) == before && tempoBar() == 7 && session.timeSignatures().back().bar + 1 == 8, "and back (" + juce::String (tempoBar()) + ", " + juce::String (session.timeSignatures().back().bar + 1) + ")" + (out.failed ? head (out) : juce::String()));
            call ("undo", R"({"steps": 4})");
            check (session.tempoPoints().size() == 1 && session.timeSignatures().size() <= 1 && notesOf (session, bass) == before, "undone");
        }

        // 밴드
        {
            const auto band = call ("add_band_part", R"({"part": "keys", "style": "Pop Comp", "from": "1", "to": "9", "complexity": 30})");
            check (! band.failed && session.tracks().size() == 6 && idsIn (band.text, 'R').size() >= 1, "Pulse's band plays keys: " + head (band, 220));
            const auto anew = call ("add_band_part", "{\"part\": \"keys\", \"track\": \"" + idsIn (band.text, 'T')[0] + "\", \"from\": \"1\", \"complexity\": 90}");
            check (! anew.failed && session.tracks().size() == 6 && session.tracks()[5]->getClips().size() == 1 && anew.text.contains ("complexity 90"), "the same bars again plays them anew, on the same region: " + head (anew));
            check (call ("add_band_part", R"({"part": "bass", "style": "Zydeco"})").failed, "an unknown style is refused");
            const auto replay = call ("set_chords", R"({"chords": "Dm", "from": "1"})");
            check (! replay.failed && replay.text.contains ("follow them"), "new chords make it play along: " + head (replay));
            call ("undo", R"({"steps": 3})");
            check (session.tracks().size() == 5, "undone");
        }

        // 이펙트 · 손잡이
        {
            const auto fx = call ("add_effects", R"({"track": "베이스", "effects": [{"effect": "pulse-comp", "knobs": {"threshold": -24, "mix": "80%"}}, {"effect": "eq"}]})");
            const auto effects = session.effectsOf (bass);
            check (! fx.failed && effects.size() == 2 && builtInIdOf (*effects[0]) == "pulse-comp" && builtInIdOf (*effects[1]) == "pulse-eq", "add_effects: " + head (fx));
            const auto knobs = call ("get_device", "{\"track\": \"베이스\", \"device\": \"pulse-comp\"}");
            check (! knobs.failed && knobs.text.contains ("threshold") && knobs.text.contains ("-24 dB") && knobs.text.contains ("80 %"), "get_device reads what was set: " + head (knobs, 420));
            const auto set = call ("set_device", R"({"track": "베이스", "device": "pulse-comp", "knobs": {"threshold": -12}, "sidechain": "드럼", "place": 2})");
            check (! set.failed && builtInIdOf (*session.effectsOf (bass)[1]) == "pulse-comp" && session.sidechainSource (*session.effectsOf (bass)[1]) == &drums, "set_device turns a knob, moves it and lets the drums drive it: " + head (set));
            const auto noKnob = call ("set_device", R"({"track": "베이스", "device": "pulse-comp", "knobs": {"sparkle": 3}})");
            const auto far = call ("set_device", R"({"track": "베이스", "device": "pulse-comp", "knobs": {"threshold": 300}})");
            check (noKnob.failed && noKnob.text.contains ("threshold") && far.failed && far.text.contains ("dB"), "a knob that isn't there, and a value out of range: " + head (far));
            const auto chain = call ("list_effects", R"({"search": "vocal"})");
            check (! chain.failed && chain.text.isNotEmpty(), "list_effects finds by word: " + head (chain, 200));
            const auto everything = call ("list_effects");
            if (juce::SystemStats::getEnvironmentVariable ("PD_SHOW", {}) == "ai")
                check.note (everything.text);
            check (! everything.failed && everything.text.contains ("pulse-eq") && everything.text.contains ("Ready-made chains"), "list_effects lists them all (" + juce::String (everything.text.length()) + " characters)");
            const auto draw = call ("automate", R"({"track": "베이스", "control": "volume", "points": ["1:1 -30", "3:1 0", "5:1 -6"]})");
            const auto points = session.automation (bass, Session::AutoParam::volume);
            check (! draw.failed && points.size() >= 3 && std::abs (te::volumeFaderPositionToDB (points.front().value) + 30.0f) < 0.3f, "automate draws a fade (" + juce::String ((int) points.size()) + " points): " + head (draw));
            const auto filter = call ("automate", R"({"track": "베이스", "device": "pulse-comp", "control": "mix", "points": ["1:1 0", "2:1 100"], "shape": "step"})");
            check (! filter.failed, "and a knob of an effect: " + head (filter));
            const auto told = call ("get_song", R"({"track": "베이스"})");
            check (told.text.contains ("moves over time") && told.text.contains ("driven by"), "get_song tells about both: " + head (told, 420));
            const auto clear = call ("automate", R"({"track": "베이스", "control": "volume", "clear": true})");
            check (! clear.failed && session.automation (bass, Session::AutoParam::volume).empty(), "and it can be cleared");
            check (call ("automate", R"({"track": "베이스", "control": "volume", "points": ["3:1 0", "1:1 -6"]})").failed && call ("automate", R"({"track": "베이스", "control": "volume", "points": ["1:1 40"]})").failed, "points out of order or out of range are refused");
        }

        // 얼린 트랙은 고치면 녹는다 (그러지 않으면 고쳐도 예전 소리가 난다)
        {
            const auto frozen = session.setTrackFrozen (bass, true).wasOk() && session.isTrackFrozen (bass);
            const auto told = call ("get_song", R"({"track": "베이스"})");
            const auto level = call ("change_tracks", R"({"tracks": [{"track": "베이스", "volume_db": -5}]})");
            const auto still = session.isTrackFrozen (bass);
            const auto edited = call ("edit_notes", R"({"track": "베이스", "transpose": 1})");
            check (frozen && told.text.contains ("frozen") && ! level.failed && still && ! edited.failed && ! session.isTrackFrozen (bass), "a frozen track stays frozen for a level change and thaws for new notes");
            call ("undo", R"({"steps": 2})");
        }

        // 트랙 고치기 · 지우기
        {
            const auto mix = call ("change_tracks", R"({"tracks": [{"track": "드럼", "change_db": -2}, {"track": "베이스", "volume_db": -7, "mute": true}, {"track": "신스", "sound": "warm pad", "name": "패드", "place": 1}, {"track": "master", "volume_db": -1.5}]})");
            check (! mix.failed && std::abs (session.volumeDb (drums) + 6.0f) < 0.1f && bass.isMuted (false) && session.tracks()[0]->getName() == u8 ("패드") && std::abs (session.edit().getMasterVolumePlugin()->getVolumeDb() + 1.5f) < 0.1f, "change_tracks: " + head (mix, 300));
            const auto undone = call ("undo");
            juce::StringArray order;
            for (auto* t : session.tracks())
                order.add (t->getName());
            check (! undone.failed && std::abs (session.volumeDb (drums) + 4.0f) < 0.1f && ! bass.isMuted (false) && order.joinIntoString (" ") == u8 ("드럼 베이스 건반 신스 노래"),
                   "one undo for all of it: " + head (undone) + " " + order.joinIntoString (" ") + ", " + juce::String (session.volumeDb (drums), 1) + " dB" + (bass.isMuted (false) ? ", still muted" : ""));
            const auto redone = call ("undo", R"({"redo": true})");
            check (! redone.failed && session.tracks()[0]->getName() == u8 ("패드"), "and redo: " + head (redone));
            const auto partly = call ("change_tracks", R"({"tracks": [{"track": "드럼", "volume_db": -20}, {"track": "없는 트랙", "mute": true}]})");
            check (partly.failed && std::abs (session.volumeDb (drums) + 6.0f) < 0.1f && partly.text.contains ("Nothing was changed"), "a call that fails half way leaves nothing behind: " + head (partly));
            const auto gone = call ("remove", R"({"tracks": ["패드"]})");
            check (! gone.failed && session.tracks().size() == 4 && ! call ("undo").failed && session.tracks().size() == 5, "remove and undo: " + head (gone));
        }

        // 사람이 한 일은 함부로 되돌리지 않는다
        {
            session.setTrackName (drums, u8 ("내 드럼"));
            const auto no = call ("undo");
            check (no.failed && drums.getName() == u8 ("내 드럼") && no.text.contains ("the person"), "the person's own step is left alone: " + head (no));
            const auto yes = call ("undo", R"({"theirs_too": true})");
            check (! yes.failed && drums.getName() == u8 ("드럼"), "unless they ask: " + head (yes));
        }

        // 사람이 무언가를 끌고 있으면 손을 뗄 때까지 기다린다. 읽는 것은 기다리지 않는다
        {
            auto holding = true;
            call.tools.screen.handsOn = [&] { return holding; };
            auto done = false;
            call.tools.call ("set_song", juce::JSON::parse (R"({"bpm": 88})"), true, [&] (ai::Answer) { done = true; });
            test::pumpMessages (500);
            const auto waited = ! done && std::abs (session.bpm() - 88.0) > 0.1;
            holding = false;
            test::pumpMessages (400);
            check (waited && done && std::abs (session.bpm() - 88.0) < 1.0e-6, "a change waits until the person lets go of what they hold");
            call.tools.screen.handsOn = nullptr;
            call ("undo");
        }

        // 소리 바꾸기: 모든 소리를 한 번씩 (이름만 맞고 불러오지 못하는 것이 없는지)
        {
            auto* t = session.tracks()[3];
            juce::StringArray bad;
            const auto sounds = ai::sounds_::all();
            for (const auto& s : sounds)
            {
                if (s.kind == ai::sounds_::Sound::Kind::drums)
                    continue;
                if (! ai::sounds_::use (session, *t, s) || ai::sounds_::of (session, *t).id != s.id)
                    bad.add (s.id + " became " + ai::sounds_::of (session, *t).id);
            }
            check (bad.isEmpty() && sounds.size() > 150, "every sound in the list loads and is recognised again (" + juce::String ((int) sounds.size()) + ")" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString ("; ").substring (0, 600)));
            juce::StringArray listed;
            const auto text = call ("list_sounds");
            if (juce::SystemStats::getEnvironmentVariable ("PD_SHOW", {}) == "ai")
                check.note (text.text);
            check (! text.failed && text.text.contains ("kit:studio") && text.text.contains ("grand"), "list_sounds (" + juce::String (text.text.length()) + " characters)");
            const auto some = call ("list_sounds", R"({"search": "warm pad"})");
            check (! some.failed && some.text.containsIgnoreCase (u8 ("패드")), "and by word: " + head (some, 220));
        }

        // 틀기 · 화면
        {
            const auto play = call ("play", R"({"action": "play", "cycle_from": "1", "cycle_to": "3"})");
            check (! play.failed && session.isPlaying() && session.loopEnabled() && std::abs (session.loopEndBeat() - 8.0) < 1.0e-6, "play with a cycle: " + head (play));
            const auto stop = call ("play", R"({"action": "stop", "cycle_off": true})");
            check (! stop.failed && ! session.isPlaying() && ! session.loopEnabled(), "and stop: " + head (stop));
            check (call ("look").failed, "look says so when there is no screen");
            call.tools.screen.picture = []
            {
                juce::Image i (juce::Image::ARGB, 2000, 1200, true);
                juce::Graphics g (i);
                g.fillAll (juce::Colours::orange);
                return i;
            };
            const auto seen = call ("look");
            check (! seen.failed && seen.pictureType == "image/jpeg" && seen.picture.getSize() > 1000 && (juce::uint8) seen.picture[0] == 0xff && (juce::uint8) seen.picture[1] == 0xd8, "look sends the screen (" + juce::String ((int) seen.picture.getSize() / 1024) + " KB)");
        }

        // 다른 곡 열기 (열어 둔 곡은 저장된다)
        {
            const auto before = session.tracks().size();
            const auto list = call ("open_song");
            check (! list.failed && list.text.contains (u8 ("\"AI 시험곡\"")) && list.text.contains ("open now"), "open_song lists the songs: " + head (list, 200));
            const auto other = call ("new_song", R"({"name": "둘째 곡"})");
            const auto back = call ("open_song", R"({"name": "시험곡"})");
            check (! other.failed && ! back.failed && session.projectName() == u8 ("AI 시험곡") && session.tracks().size() == before, "and opens one by part of its name, as it was left: " + head (back));
            check (call ("open_song", R"({"name": "없는 곡"})").failed && ! call ("open_song", R"({"name": "AI 시험곡"})").failed, "a song that isn't there is refused, the open one stays open");
        }

        const auto whole = call ("get_song");
        check (! whole.failed && whole.text.contains ("Sections: 1:1 Intro") && whole.text.contains ("Chords: 1:1 Am") && whole.text.contains (u8 ("드럼")), "get_song tells the whole song (" + juce::String (whole.text.length()) + " characters)");
        if (juce::SystemStats::getEnvironmentVariable ("PD_SHOW", {}) == "ai")
            check.note (whole.text);
        check (session.save(), "and it saves");
    }
    folder.deleteRecursively();
}

//==============================================================================
void selfTestAiListening (test::Checker& check)
{
   #if JUCE_MODAL_LOOPS_PERMITTED
    const auto folder = test::freshFolder ("ai-listen");
    {
        Session session (folder, false);
        session.newProject (true);
        test::AiCaller call (session);
        bool covered = false, uncovered = false;
        call.tools.screen.busy = [&] (bool on) { (on ? covered : uncovered) = true; };
        call ("new_song", R"({"name": "듣기 시험", "bpm": 120})");
        const auto nothing = call ("listen");
        check (nothing.failed && nothing.text.contains ("empty"), "an empty song has nothing to listen to: " + head (nothing));

        call ("add_tracks", R"({"tracks": [{"sound": "studio drums", "name": "드럼"}, {"sound": "pick", "name": "저음"}, {"sound": "finger", "name": "베이스"}, {"sound": "grand", "name": "피아노", "volume_db": -6}]})");
        call ("write_notes", R"({"track": "드럼", "grid": "kick: x...x...x...x...\nsnare: ....x.......x...\nhat: x.x.x.x.x.x.x.x.", "times": 8})");
        call ("write_notes", R"({"track": "저음", "phrase": "A1/4 | F1/4 |", "times": 2})");
        call ("write_notes", R"({"track": "베이스", "phrase": "A1/4 | F1/4 |", "times": 2})");
        call ("write_notes", R"({"track": "피아노", "phrase": "A3+C4+E4/4 | F3+A3+C4/4 |", "times": 2})");
        call ("set_song", R"({"sections": ["1 A", "5 B"]})");

        const auto heard = call ("listen", R"({"from": "1", "to": "9"})");
        check (! heard.failed && heard.text.contains ("LUFS") && heard.text.contains ("By section (LUFS): A") && heard.pictureType == "image/jpeg" && heard.picture.getSize() > 4000 && heard.picture.getSize() < 110 * 1024,
               "listen measures eight bars (" + juce::String ((int) heard.picture.getSize() / 1024) + " KB picture): " + head (heard, 900));
        check (covered && uncovered, "the song is covered while it listens, and uncovered after");
        const auto tracks = call ("listen", R"({"from": "1", "to": "5", "by_track": true})");
        check (! tracks.failed && tracks.text.contains (u8 ("\"드럼\": ")) && tracks.text.contains (u8 ("\"피아노\": ")) && tracks.text.contains ("may hide each other") && tracks.text.fromFirstOccurrenceOf ("may hide", false, false).contains (u8 ("저음"))
                   && tracks.text.fromFirstOccurrenceOf ("may hide", false, false).contains (u8 ("베이스")),
               "by_track measures each one, and the two basses are found to crowd each other: " + head (tracks, 1600));
        if (const auto keep = juce::SystemStats::getEnvironmentVariable ("PD_KEEP", {}); keep.isNotEmpty())
        {
            juce::File (keep).createDirectory();
            juce::File (keep).getChildFile ("listen.jpg").replaceWithData (heard.picture.getData(), heard.picture.getSize());
            juce::File (keep).getChildFile ("tracks.jpg").replaceWithData (tracks.picture.getData(), tracks.picture.getSize());
        }
        call ("change_tracks", R"({"tracks": [{"track": "피아노", "mute": true}]})");
        const auto muted = call ("listen", R"({"from": "1", "to": "3", "by_track": true, "picture": false})");
        check (! muted.failed && muted.picture.getSize() == 0 && ! muted.text.contains (u8 ("\"피아노\": -")), "muted tracks are left out, and the picture too when it isn't wanted");
        call ("change_tracks", R"({"tracks": [{"track": "master", "volume_db": 6}, {"track": "드럼", "volume_db": 6}, {"track": "저음", "volume_db": 6}]})");
        const auto loud = call ("listen", R"({"from": "1", "to": "3", "picture": false})");
        check (! loud.failed && loud.text.contains ("CLIPPING"), "too loud is said plainly: " + head (loud, 200));
        const auto silent = call ("listen", R"({"from": "1", "to": "1:1.2"})");
        check (silent.failed, "a range too short to measure is refused: " + head (silent));

        // 여럿을 한꺼번에 부르면 부른 차례대로
        juce::StringArray order;
        const auto ask = [&] (const char* name, const juce::String& args) { call.tools.call (name, juce::JSON::parse (args), true, [&order, name] (ai::Answer a) { order.add (juce::String (name) + (a.failed ? "!" : "")); }); };
        ask ("listen", R"({"from": "1", "to": "3", "picture": false})");
        ask ("set_song", R"({"bpm": 100})");
        ask ("get_song", "{}");
        check (call.tools.isWorking() && std::abs (session.bpm() - 120.0) < 1.0e-6, "while it listens, the next call waits");
        for (int i = 0; i < 6000 && order.size() < 3; ++i)
            test::pumpMessages (10);
        check (order.joinIntoString (" ") == "listen set_song get_song" && std::abs (session.bpm() - 100.0) < 1.0e-6, "and they finish in order: " + order.joinIntoString (" "));

        call ("change_tracks", R"({"tracks": [{"track": "master", "volume_db": 0}, {"track": "드럼", "volume_db": -6}, {"track": "저음", "volume_db": -10}, {"track": "피아노", "mute": false}]})");
        const auto steps = session.undoManager().getUndoDescriptions().size();
        const auto mastered = call ("master", R"({"loudness": -12})");
        check (! mastered.failed && session.masterChainPlugin() != nullptr && session.undoManager().getUndoDescription() == "AI: master" && session.undoManager().getUndoDescriptions().size() == steps + 1,
               "master: " + head (mastered, 300) + " (" + session.undoManager().getUndoDescriptions().joinIntoString (" | ", 0, 3) + "; " + juce::String (steps) + ", now " + juce::String (session.undoManager().getUndoDescriptions().size()) + ")");
        const auto after = call ("listen", R"({"picture": false})");
        const auto lufs = after.text.fromFirstOccurrenceOf ("Loudness: ", false, false).getFloatValue();
        check (std::abs (lufs + 12.0f) < 1.6f, "the song is as loud as asked (" + juce::String (lufs, 1) + " LUFS)");
        check (! call ("undo").failed && session.masterChainPlugin() == nullptr, "and undo takes the mastering off again");
    }
    folder.deleteRecursively();
   #else
    juce::ignoreUnused (check);
   #endif
}

//==============================================================================
void selfTestAiEndpoint (test::Checker& check)
{
    const auto folder = test::freshFolder ("ai-endpoint");
    {
        Session session (folder, false);
        session.newProject (true);
        ai::Tools tools (session);
        auto level = ai::Level::change;
        ai::Endpoint endpoint (tools, [&] { return level; });
        juce::StringArray called, hello;
        endpoint.onCalled = [&] (const ai::Tool& t, const ai::Answer& a, const juce::String& client) { called.add (client + " " + t.name + (a.failed ? "!" : "") + (a.said.isNotEmpty() ? " " + a.said : juce::String())); };
        endpoint.onHello = [&] (const juce::String& client) { hello.add (client); };

        using Headers = std::map<juce::String, juce::String>;
        const auto send = [&] (const juce::String& body, Headers headers = {}, const char* method = "POST")
        {
            auto got = std::make_shared<std::optional<ai::HttpReply>>();
            endpoint.handle ({ method, std::move (headers), body }, [got] (ai::HttpReply r) { *got = std::move (r); });
            for (int i = 0; i < 2000 && ! got->has_value(); ++i)
                test::pumpMessages (5);
            return got->has_value() ? **got : ai::HttpReply { -1, {}, {} };
        };
        const auto answer = [] (const ai::HttpReply& r) { return juce::JSON::parse (r.body); };
        const auto result = [&] (const ai::HttpReply& r) { return answer (r)["result"]; };
        const auto code = [&] (const ai::HttpReply& r) { return (int) answer (r)["error"]["code"]; };

        // 예전 방식 (initialize 로 인사)
        {
            const auto hi = send (R"({"jsonrpc":"2.0","id":0,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"claude-ai","version":"0.1.0"}}})");
            const auto r = result (hi);
            check (hi.status == 200 && r["protocolVersion"].toString() == "2025-06-18" && r["serverInfo"]["name"].toString() == "pulse" && r["capabilities"].hasProperty ("tools") && r["instructions"].toString().contains ("Pulse") && ! r.hasProperty ("resultType"),
                   "initialize answers in the version asked for");
            const auto future = send (R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2099-01-01","capabilities":{},"clientInfo":{"name":"x","version":"1"}}})");
            check (result (future)["protocolVersion"].toString() == "2025-11-25", "and in the newest it knows for one it doesn't");
            const auto note = send (R"({"jsonrpc":"2.0","method":"notifications/initialized"})", { { "mcp-protocol-version", "2025-06-18" } });
            check (note.status == 202 && note.body.isEmpty(), "a notification is taken without an answer");
            check (send (R"({"jsonrpc":"2.0","id":2,"method":"ping"})").status == 200, "ping");
            const auto list = result (send (R"({"jsonrpc":"2.0","id":"abc","method":"tools/list"})", { { "mcp-protocol-version", "2025-06-18" } }));
            const auto* all = list["tools"].getArray();
            check (all != nullptr && all->size() == 26 && ! list.hasProperty ("ttlMs"), "tools/list gives 26 tools");
            if (all != nullptr)
            {
                juce::StringArray reads, removes;
                for (const auto& t : *all)
                {
                    if ((bool) t["annotations"]["readOnlyHint"])
                        reads.add (t["name"].toString());
                    if ((bool) t["annotations"]["destructiveHint"])
                        removes.add (t["name"].toString());
                }
                check (reads.joinIntoString (" ") == "get_song get_notes list_sounds list_effects get_device listen look" && removes.joinIntoString (" ") == "remove", "which of them only read, and which remove: " + reads.joinIntoString (" ") + " / " + removes.joinIntoString (" "));
            }
            const auto song = send (R"({"jsonrpc":"2.0","id":"abc","method":"tools/call","params":{"name":"get_song","arguments":{}}})", { { "mcp-protocol-version", "2025-06-18" } });
            check (song.status == 200 && answer (song)["id"].toString() == "abc" && result (song)["content"][0]["type"].toString() == "text" && result (song)["content"][0]["text"].toString().contains ("BPM") && ! (bool) result (song)["isError"], "tools/call get_song");
            const auto noArgs = send (R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"get_song"}})");
            check (noArgs.status == 200 && ! (bool) result (noArgs)["isError"], "arguments may be left out");
            const auto wrong = send (R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"set_song","arguments":{"tempo":3}}})");
            check (wrong.status == 200 && (bool) result (wrong)["isError"], "a tool that can't is an answer with isError, not a protocol error");
            check (code (send (R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"nope"}})")) == -32602, "an unknown tool is -32602");
            check (code (send (R"({"jsonrpc":"2.0","id":7,"method":"sampling/createMessage"})")) == -32601, "an unknown method is -32601");
            check (send (R"({"jsonrpc":"2.0","id":8,"method":"tools/list"})", { { "mcp-protocol-version", "1999-01-01" } }).status == 400, "an unknown version in the header is 400");
        }

        // 지금 방식 (요청마다 판 번호)
        {
            const auto body = [] (const juce::String& method, const juce::String& params = {}, const juce::String& version = "2026-07-28")
            {
                return "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"" + method + "\",\"params\":{" + params + (params.isEmpty() ? "" : ",")
                       + "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"" + version + "\",\"io.modelcontextprotocol/clientCapabilities\":{},\"io.modelcontextprotocol/clientInfo\":{\"name\":\"claude-code\",\"version\":\"3\"}}}}";
            };
            const auto headers = [] (const juce::String& method, const juce::String& name = {}, const juce::String& version = "2026-07-28")
            {
                Headers h { { "mcp-protocol-version", version }, { "mcp-method", method } };
                if (name.isNotEmpty())
                    h["mcp-name"] = name;
                return h;
            };
            const auto found = send (body ("server/discover"), headers ("server/discover"));
            check (found.status == 200 && result (found)["supportedVersions"][0].toString() == "2026-07-28" && result (found)["resultType"].toString() == "complete" && (int) result (found)["ttlMs"] > 0
                       && result (found)["_meta"]["io.modelcontextprotocol/serverInfo"]["name"].toString() == "pulse" && result (found)["instructions"].toString().isNotEmpty(),
                   "server/discover");
            const auto list = send (body ("tools/list"), headers ("tools/list"));
            check (result (list)["tools"].size() == 26 && result (list)["cacheScope"].toString() == "private" && result (list)["resultType"].toString() == "complete", "tools/list says how long it holds");
            const auto done = send (body ("tools/call", "\"name\":\"set_song\",\"arguments\":{\"bpm\":101}"), headers ("tools/call", "set_song"));
            check (done.status == 200 && std::abs (session.bpm() - 101.0) < 1.0e-6 && result (done)["resultType"].toString() == "complete" && called[called.size() - 1].startsWith ("claude-code set_song"), "tools/call set_song (" + called[called.size() - 1] + ")");
            const auto wrapped = send (body ("tools/call", "\"name\":\"get_song\",\"arguments\":{}"), headers ("tools/call", "=?base64?" + juce::Base64::toBase64 ("get_song", 8) + "?="));
            check (wrapped.status == 200, "a name wrapped in base64 is read");
            const auto mismatch = send (body ("tools/call", "\"name\":\"set_song\",\"arguments\":{\"bpm\":55}"), headers ("tools/call", "get_song"));
            check (mismatch.status == 400 && code (mismatch) == -32020 && std::abs (session.bpm() - 101.0) < 1.0e-6, "a header that says something else than the body is refused, and nothing is done");
            check (send (body ("tools/list"), { { "mcp-protocol-version", "2026-07-28" } }).status == 400 && code (send (body ("tools/list"), headers ("tools/call"))) == -32020, "a missing or wrong Mcp-Method too");
            const auto newer = send (body ("tools/list", {}, "2027-05-01"), headers ("tools/list", {}, "2027-05-01"));
            check (newer.status == 400 && code (newer) == -32022 && answer (newer)["error"]["data"]["supported"][0].toString() == "2026-07-28" && answer (newer)["error"]["data"]["requested"].toString() == "2027-05-01", "a version it doesn't know is answered with the ones it does");
            const auto bare = send (R"({"jsonrpc":"2.0","id":1,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28"}}})", headers ("tools/list"));
            check (bare.status == 400 && code (bare) == -32602, "without the client's capabilities it is a bad request");
            const auto unknown = send (body ("tasks/get"), headers ("tasks/get"));
            check (unknown.status == 404 && code (unknown) == -32601, "an unknown method is 404");
            check (send (body ("initialize"), headers ("initialize")).status == 404, "there is no initialize any more");
        }

        // 그 밖
        check (send ({}, {}, "GET").status == 405 && send ({}, {}, "DELETE").status == 405, "GET and DELETE are 405");
        check (send ("not json").status == 400 && code (send ("not json")) == -32700, "a broken body is 400");
        check (send (R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])").status == 400, "several messages at once are refused");
        level = ai::Level::look;
        check (result (send (R"({"jsonrpc":"2.0","id":3,"method":"tools/list"})"))["tools"].size() == 26, "with looking only, the list stays the same (apps remember it)");
        const auto refused = send (R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"set_song","arguments":{"bpm":70}}})");
        check ((bool) result (refused)["isError"] && std::abs (session.bpm() - 101.0) < 1.0e-6, "but changing is refused when called");
        check (hello.contains ("claude-ai"), "the app that says hello is known by name");
    }
    folder.deleteRecursively();
}

} // namespace pd
