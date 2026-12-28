// AI 에게 보여 주는 도구의 이름 · 설명 · 인자. 여기 적은 글이 곧 AI 가 아는 전부라서, 짧고 틀림없게 적는다.
#include "Tools.h"
#include "SongText.h"

namespace pd::ai
{

juce::String Tools::instructions()
{
    return R"(Pulse is a music studio (DAW) on the person's Android phone or tablet. These tools work on the song that is open in it right now, and the person sees and hears each change at once.

Units
- Positions are bar:beat, counted from 1 like Pulse's own display: 5:1 is the start of bar 5, 5:3.5 is halfway through its third beat. In x/8 meters a beat is an eighth note. The end of a range is not included, so 5:1 to 9:1 is four bars.
- Lengths are in quarter notes: 1 is a quarter, 0.5 an eighth, 0.25 a sixteenth, 4 a whole 4/4 bar.
- C4 is middle C (MIDI 60). Pulse's screen labels that same key C3, so say which one you mean when you name a key to the person.
- Levels are in dB, pan runs from -100 (left) to 100 (right), sends from 0 to 100.
- Tracks, regions and effects have ids (T1004, R1010, E1021). A track's name works as well.

Working
- Look first: get_song, then get_notes for the parts you are about to touch. Fit what you add to the key, chords, register and groove that are already there.
- One call can carry many tracks or many bars. Each call that changes the song is one undo step, and undo takes it back.
- After building or mixing something sizeable, call listen and act on what it shows. It measures sound (loudness, balance, masking) and cannot judge whether the music is good, so leave that to the person's ears and tell them so.
- Leave alone what the person did not ask about, and say so before replacing something they made.
- Sound and preset names are in Korean because that is how the person sees them on screen. Use those names when talking to them.)";
}

static const char* const toolsJson = R"JSON([

{ "name": "get_song", "title": "곡 살펴보기", "kind": "reads",
  "description": "Read the open song: tempo, meter, key, sections, chords, and every track with its sound, level, sends, effects and regions. Call it before the first change, and again when the person has worked on the song themselves.",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Only this track (id or name), with every region and effect listed." }
  }, "additionalProperties": false } },

{ "name": "get_notes", "title": "음 읽기", "kind": "reads",
  "description": "Read the notes of a track, in the same notation write_notes accepts. Drums come back as a step grid when they sit on one, everything else as a list: position, pitch, length, velocity, and the lyric if there is one.",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Track id or name." },
    "from": { "type": "string", "description": "First position, bar:beat. Default: the start of the song." },
    "to": { "type": "string", "description": "Position to stop before. Default: the end of the song." },
    "as_list": { "type": "boolean", "description": "Give drums as a list too, with exact positions and velocities." }
  }, "required": ["track"], "additionalProperties": false } },

{ "name": "list_sounds", "title": "소리 찾기", "kind": "reads",
  "description": "Search the instruments, drum kits and singing voices Pulse has. Returns the ids add_tracks and change_tracks take, with what each one sounds like and its comfortable range. Without a search it lists everything in short form.",
  "inputSchema": { "type": "object", "properties": {
    "search": { "type": "string", "description": "Words in English or Korean: warm pad, 808, felt piano, city pop." },
    "kind": { "type": "string", "enum": ["instrument", "drums", "voice"] }
  }, "additionalProperties": false } },

{ "name": "list_effects", "title": "이펙트 찾기", "kind": "reads",
  "description": "List the effects add_effects takes, with their presets, and the ready-made chains for common jobs (lead vocal, kick, acoustic guitar, bass amp).",
  "inputSchema": { "type": "object", "properties": {
    "search": { "type": "string", "description": "Words in English or Korean. An effect id lists that effect's presets in full." }
  }, "additionalProperties": false } },

{ "name": "get_device", "title": "손잡이 읽기", "kind": "reads",
  "description": "Read the presets and knobs of a track's instrument or of one of its effects: each knob's name, value and range, as set_device takes them.",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Track id or name." },
    "device": { "type": "string", "description": "\"instrument\" (default), or an effect's id or name." },
    "search": { "type": "string", "description": "Only knobs or presets with these words. Useful for synths with many knobs." }
  }, "required": ["track"], "additionalProperties": false } },

{ "name": "listen", "title": "듣고 재 보기", "kind": "reads",
  "description": "Render part of the song and measure it: loudness, peaks, balance across the spectrum next to an average pop mix, stereo width, loudness by section, and with by_track the level of each track and which tracks crowd each other. Returns numbers and a picture (spectrum over time), not sound. Playback stops while it works. Eight to thirty-two bars are usually enough and much quicker than the whole song.",
  "inputSchema": { "type": "object", "properties": {
    "from": { "type": "string", "description": "First position, bar:beat. Default: the start of the song." },
    "to": { "type": "string", "description": "Position to stop before. Default: the end of the song." },
    "by_track": { "type": "boolean", "description": "Also measure every track on its own. Takes longer." },
    "picture": { "type": "boolean", "description": "Include the picture. Default true." }
  }, "additionalProperties": false } },

{ "name": "look", "title": "화면 보기", "kind": "reads",
  "description": "See Pulse's screen the way the person sees it now. Useful to point them to a button, or to check what they are describing.",
  "inputSchema": { "type": "object", "properties": {}, "additionalProperties": false } },

{ "name": "show", "title": "화면에 띄우기", "kind": "plays",
  "description": "Bring something onto the person's screen so they can see what you are talking about. Changes nothing in the song.",
  "inputSchema": { "type": "object", "properties": {
    "what": { "type": "string", "enum": ["tracks", "piano_roll", "mixer", "devices"], "description": "tracks: the arrangement. piano_roll: the notes of a region. mixer: the faders. devices: the track's instrument and effects." },
    "track": { "type": "string", "description": "Track id or name to select." },
    "region": { "type": "string", "description": "Region id to select and open." },
    "at": { "type": "string", "description": "Move the playhead here, bar:beat." }
  }, "required": ["what"], "additionalProperties": false } },

{ "name": "play", "title": "틀기 · 멈추기", "kind": "plays",
  "description": "Play or stop the song on the person's device. With a cycle it loops that range until stopped.",
  "inputSchema": { "type": "object", "properties": {
    "action": { "type": "string", "enum": ["play", "stop"] },
    "from": { "type": "string", "description": "Where to start, bar:beat. Default: the start of the cycle, or where the playhead is." },
    "cycle_from": { "type": "string", "description": "Start of a range to loop, bar:beat." },
    "cycle_to": { "type": "string", "description": "End of that range." },
    "cycle_off": { "type": "boolean", "description": "Stop looping." }
  }, "required": ["action"], "additionalProperties": false } },

{ "name": "open_song", "title": "곡 열기", "kind": "plays",
  "description": "Without a name: list the person's songs, newest first. With a name: save the open song and open that one. Do this only when they ask for another song.",
  "inputSchema": { "type": "object", "properties": {
    "name": { "type": "string", "description": "Name of the song, or part of it." }
  }, "additionalProperties": false } },

{ "name": "set_song", "title": "곡 설정", "kind": "changes",
  "description": "Set the song's name, tempo, meter, key and sections. With at, the tempo or meter changes from that bar on instead of for the whole song.",
  "inputSchema": { "type": "object", "properties": {
    "name": { "type": "string", "description": "New name of the song." },
    "bpm": { "type": "number", "minimum": 20, "maximum": 300, "description": "Quarter notes per minute." },
    "gradual": { "type": "boolean", "description": "With at: glide from the previous tempo to this one instead of jumping." },
    "meter": { "type": "string", "description": "4/4, 3/4, 6/8, 7/8 ..." },
    "at": { "type": "string", "description": "Bar where the new tempo or meter starts, for example 17." },
    "key": { "type": "string", "description": "C major, A minor, F# minor, Bb major ..." },
    "sections": { "type": "array", "items": { "type": "string" }, "description": "All section names with the bar each starts on, replacing the old ones: [\"1 Intro\", \"9 Verse\", \"17 Chorus\"]." }
  }, "additionalProperties": false } },

{ "name": "set_chords", "title": "코드 적기", "kind": "changes",
  "description": "Write the chord track, which add_band_part follows and the person sees above the tracks. It makes no sound by itself. Write bars between |, and chords that share a bar side by side: \"Am | F | C G | E7/G#\". Or let Pulse find the chords in a region you name in detect.",
  "inputSchema": { "type": "object", "properties": {
    "chords": { "type": "string", "description": "Chord symbols: C, Am, F#m7, Bbmaj7, Dsus4, G7, Bm7b5, C/E. A - keeps the chord before it." },
    "from": { "type": "string", "description": "Bar to start on. Default 1." },
    "times": { "type": "integer", "minimum": 1, "maximum": 64, "description": "Write it this many times in a row." },
    "detect": { "type": "string", "description": "Region id: find the chords of this region instead." }
  }, "additionalProperties": false } },

{ "name": "add_tracks", "title": "트랙 만들기", "kind": "changes",
  "description": "Add tracks, each with a sound. Give an id from list_sounds, or plain words such as \"warm pad\", \"808\" or \"studio drums\": the closest sound is used, and the answer names it.",
  "inputSchema": { "type": "object", "properties": {
    "tracks": { "type": "array", "minItems": 1, "maxItems": 24, "items": { "type": "object", "properties": {
      "sound": { "type": "string", "description": "Sound id or words. \"audio\" makes an empty track for recordings." },
      "name": { "type": "string" },
      "volume_db": { "type": "number", "minimum": -60, "maximum": 6 },
      "pan": { "type": "number", "minimum": -100, "maximum": 100 },
      "reverb": { "type": "number", "minimum": 0, "maximum": 100, "description": "Send to the shared reverb." },
      "delay": { "type": "number", "minimum": 0, "maximum": 100, "description": "Send to the shared delay." }
    }, "required": ["sound"], "additionalProperties": false } }
  }, "required": ["tracks"], "additionalProperties": false } },

{ "name": "change_tracks", "title": "트랙 고치기", "kind": "changes",
  "description": "Change tracks: name, sound, level, pan, sends, mute, solo, order. It takes many tracks at once, so a whole balance is one call and one undo. \"master\" is the main fader; the reverb and delay returns listed by get_song take volume_db.",
  "inputSchema": { "type": "object", "properties": {
    "tracks": { "type": "array", "minItems": 1, "maxItems": 64, "items": { "type": "object", "properties": {
      "track": { "type": "string", "description": "Track id or name, or master." },
      "name": { "type": "string" },
      "sound": { "type": "string", "description": "Sound id or words. The notes stay." },
      "volume_db": { "type": "number", "minimum": -100, "maximum": 6 },
      "change_db": { "type": "number", "minimum": -60, "maximum": 60, "description": "Move the level by this much instead of setting it." },
      "pan": { "type": "number", "minimum": -100, "maximum": 100 },
      "reverb": { "type": "number", "minimum": 0, "maximum": 100 },
      "delay": { "type": "number", "minimum": 0, "maximum": 100 },
      "mute": { "type": "boolean" },
      "solo": { "type": "boolean" },
      "transpose": { "type": "integer", "minimum": -36, "maximum": 36, "description": "Semitones, while playing. The written notes stay." },
      "place": { "type": "integer", "minimum": 1, "description": "Move the track to this place in the list, 1 is the top." }
    }, "required": ["track"], "additionalProperties": false } }
  }, "required": ["tracks"], "additionalProperties": false } },

{ "name": "write_notes", "title": "음 적기", "kind": "changes",
  "description": "Write notes on an instrument track. Regions are made as needed. A grid or phrase replaces what was in exactly the stretch it covers; notes replaces the whole bars it touches. With keep nothing is replaced. Use exactly one notation:\n- grid, best for drums: one line per drum, one character per sixteenth. \"kick: x...x...x...x...\\nclap: ....x.......x...\\nhat: ..x...x...x...x.\" X accent, x hit, o soft, , ghost, 1-9 velocity, - hold, . rest. A shorter line repeats. | may mark bar lines and is checked.\n- phrase, best for bass lines, melodies and chords: pitch/length one after another. \"A2/1.5 A2/0.5 C3/1 r/1 | F2/2 G2/2@110 |\". + makes a chord (A3+C4+E4/4), r is a rest, @ sets the velocity. Length and velocity carry on until changed. | must fall on a bar line, which catches counting mistakes.\n- notes, for anything placed freely: one per line, position pitch length velocity. \"5:1 C4 1 90\".",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Track id or name." },
    "grid": { "type": "string" },
    "phrase": { "type": "string" },
    "notes": { "type": "string" },
    "from": { "type": "string", "description": "Where a grid or phrase starts, bar:beat. Default 1:1." },
    "step": { "type": "number", "minimum": 0.0625, "maximum": 4, "description": "Length of one grid character in quarter notes. Default 0.25; 0.3333 gives triplets." },
    "times": { "type": "integer", "minimum": 1, "maximum": 64, "description": "Write it this many times in a row." },
    "keep": { "type": "boolean", "description": "Add to the notes already there instead of replacing them." },
    "lyrics": { "type": "string", "description": "For a singing voice: words to spread over the notes, one syllable each. Korean, Japanese kana or romaji." },
    "swing": { "type": "number", "minimum": 0, "maximum": 100, "description": "Delay every second sixteenth (or eighth, if nothing is shorter). 100 is a full triplet feel." },
    "humanize": { "type": "number", "minimum": 0, "maximum": 100, "description": "Loosen timing and velocity a little, as a player would. 20 to 40 is subtle." }
  }, "required": ["track"], "additionalProperties": false } },

{ "name": "edit_notes", "title": "음 다듬기", "kind": "changes",
  "description": "Change notes that are already there, without rewriting them: transpose, quantize, loosen, louder or softer, longer or shorter, move. Everything you give is applied to the notes in the range.",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Track id or name." },
    "from": { "type": "string", "description": "First position, bar:beat. Default: the start of the song." },
    "to": { "type": "string", "description": "Position to stop before. Default: the end of the song." },
    "pitches": { "type": "string", "description": "Only these: names or drum names (\"hat, openhat\"), or a range (\"C2-B2\")." },
    "transpose": { "type": "integer", "minimum": -60, "maximum": 60, "description": "Semitones." },
    "in_key": { "type": "boolean", "description": "With transpose: count scale steps of the song's key instead of semitones, so harmonies stay in key (2 is a third up)." },
    "quantize": { "type": "number", "description": "Pull starts to this grid, in quarter notes: 0.25 sixteenths, 0.5 eighths, 0.3333 triplets." },
    "strength": { "type": "number", "minimum": 0, "maximum": 100, "description": "How far quantize pulls. Default 100." },
    "swing": { "type": "number", "minimum": 0, "maximum": 100 },
    "humanize": { "type": "number", "minimum": 0, "maximum": 100 },
    "velocity": { "type": "integer", "minimum": 1, "maximum": 127, "description": "Set every velocity." },
    "velocity_change": { "type": "integer", "minimum": -126, "maximum": 126, "description": "Add to every velocity." },
    "length": { "type": "number", "minimum": 0.03125, "description": "Set every length, in quarter notes." },
    "length_scale": { "type": "number", "minimum": 0.05, "maximum": 20, "description": "Multiply every length. 0.5 is staccato." },
    "legato": { "type": "boolean", "description": "Stretch each note to the start of the next." },
    "move": { "type": "number", "description": "Shift in quarter notes. Negative is earlier." },
    "lyrics": { "type": "string", "description": "New words for a singing voice, spread over the notes." }
  }, "required": ["track"], "additionalProperties": false } },

{ "name": "edit_regions", "title": "리전 고치기", "kind": "changes",
  "description": "Change regions (blocks of notes or audio on the tracks): move, copy, repeat, trim, split, rename, mute. Fades, gain, pitch, speed and reverse are for audio regions.",
  "inputSchema": { "type": "object", "properties": {
    "regions": { "type": "array", "minItems": 1, "maxItems": 64, "items": { "type": "string" }, "description": "Region ids." },
    "move_to": { "type": "string", "description": "New start of the first region, bar:beat. The others keep their distance to it." },
    "to_track": { "type": "string", "description": "Move or copy onto this track." },
    "copy": { "type": "boolean", "description": "With move_to or to_track: leave the originals and move copies." },
    "repeat": { "type": "integer", "minimum": 1, "maximum": 64, "description": "Repeat each region this many more times, right after itself." },
    "start": { "type": "string", "description": "Trim or extend the front edge to here." },
    "end": { "type": "string", "description": "Trim or extend the back edge to here." },
    "split_at": { "type": "string", "description": "Cut in two here." },
    "name": { "type": "string" },
    "mute": { "type": "boolean" },
    "gain_db": { "type": "number", "minimum": -60, "maximum": 24, "description": "Audio only." },
    "fade_in": { "type": "number", "minimum": 0, "description": "Audio only, in quarter notes." },
    "fade_out": { "type": "number", "minimum": 0, "description": "Audio only, in quarter notes." },
    "pitch": { "type": "number", "minimum": -24, "maximum": 24, "description": "Audio only: semitones, length unchanged." },
    "speed": { "type": "number", "minimum": 0.25, "maximum": 4, "description": "Audio only: 2 is twice as fast, pitch unchanged." },
    "reverse": { "type": "boolean", "description": "Audio only." }
  }, "required": ["regions"], "additionalProperties": false } },

{ "name": "arrange_bars", "title": "마디 옮겨 짜기", "kind": "changes",
  "description": "Work on whole bars across the song. copy: repeat a range somewhere else (a chorus again at the end). insert: put empty bars in and push everything after them later. Copying every track also copies the chords and section names.",
  "inputSchema": { "type": "object", "properties": {
    "action": { "type": "string", "enum": ["copy", "insert"] },
    "from": { "type": "string", "description": "copy: first bar of the range." },
    "to": { "type": "string", "description": "copy: bar to stop before." },
    "at": { "type": "string", "description": "Bar to copy to, or to insert at." },
    "bars": { "type": "integer", "minimum": 1, "maximum": 256, "description": "insert: how many empty bars." },
    "times": { "type": "integer", "minimum": 1, "maximum": 32, "description": "copy: this many copies in a row." },
    "push": { "type": "boolean", "description": "copy: push what is there later instead of replacing it." },
    "tracks": { "type": "array", "items": { "type": "string" }, "description": "copy: only these tracks." }
  }, "required": ["action", "at"], "additionalProperties": false } },

{ "name": "add_band_part", "title": "밴드 연주 넣기", "kind": "changes",
  "description": "Let Pulse's own band play a part: drums, or a bass or keys part that follows the chord track. It stays adjustable, so calling it again on the same bars with other settings plays them anew. Quick way to a natural groove; use write_notes when the notes matter.",
  "inputSchema": { "type": "object", "properties": {
    "part": { "type": "string", "enum": ["drums", "bass", "keys"] },
    "style": { "type": "string", "description": "drums: Pop, Rock, Hip-Hop, Funk, House, Ballad. bass: Pop, Rock, Funk, Ballad, Walking, Synth Pulse. keys: Pop Comp, Ballad, Pad, Funk Stabs, Arpeggio." },
    "track": { "type": "string", "description": "Track to play on. Default: a new one." },
    "from": { "type": "string", "description": "First bar. Default 1." },
    "to": { "type": "string", "description": "Bar to stop before. Default: the end of the chords, or eight bars." },
    "complexity": { "type": "number", "minimum": 0, "maximum": 100 },
    "intensity": { "type": "number", "minimum": 0, "maximum": 100 },
    "swing": { "type": "number", "minimum": 0, "maximum": 100 },
    "fills": { "type": "boolean", "description": "drums: a fill every four bars. Default true." },
    "half_time": { "type": "boolean", "description": "drums." },
    "octave": { "type": "integer", "minimum": -1, "maximum": 1, "description": "bass and keys: register." },
    "take": { "type": "integer", "minimum": 1, "maximum": 9999, "description": "Another number is another performance with the same settings." }
  }, "required": ["part"], "additionalProperties": false } },

{ "name": "add_effects", "title": "이펙트 넣기", "kind": "changes",
  "description": "Put effects on a track, in order, each with a preset and any knobs that should differ from it. Or load a ready-made chain from list_effects, which replaces the track's effects and sets its sends.",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Track id or name, or a reverb or delay return." },
    "effects": { "type": "array", "maxItems": 12, "items": { "type": "object", "properties": {
      "effect": { "type": "string", "description": "Effect id or name, such as pulse-eq." },
      "preset": { "type": "string" },
      "knobs": { "type": "object", "description": "Knob name to value, as get_device shows them: {\"threshold\": -20, \"mix\": \"40%\"}." }
    }, "required": ["effect"], "additionalProperties": false } },
    "chain": { "type": "string", "description": "Name of a ready-made chain." },
    "place": { "type": "integer", "minimum": 1, "description": "Put the first one at this place in the chain, 1 is first. Default: at the end." }
  }, "required": ["track"], "additionalProperties": false } },

{ "name": "set_device", "title": "손잡이 돌리기", "kind": "changes",
  "description": "Set the preset or knobs of a track's instrument or of one of its effects, switch an effect on or off, move it in the chain, or let another track drive it (sidechain).",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Track id or name, or a reverb or delay return." },
    "device": { "type": "string", "description": "\"instrument\" (default), or an effect's id or name." },
    "preset": { "type": "string", "description": "Preset name, applied before the knobs." },
    "knobs": { "type": "object", "description": "Knob name to value, as get_device shows them. Numbers are in the knob's own unit (Hz, dB, ms); a choice takes its name." },
    "on": { "type": "boolean", "description": "Effects only." },
    "sidechain": { "type": "string", "description": "Track that drives this effect, or none." },
    "place": { "type": "integer", "minimum": 1, "description": "Effects only: new place in the chain, 1 is first." }
  }, "required": ["track"], "additionalProperties": false } },

{ "name": "automate", "title": "움직임 그리기", "kind": "changes",
  "description": "Draw how a control moves over the song: volume fades, pan sweeps, a filter opening before the drop. Points are \"position value\" and replace whatever was drawn between the first and the last of them.",
  "inputSchema": { "type": "object", "properties": {
    "track": { "type": "string", "description": "Track id or name." },
    "control": { "type": "string", "description": "volume, pan, reverb, delay, or a knob of the device." },
    "device": { "type": "string", "description": "Whose knob: \"instrument\" or an effect's id or name." },
    "points": { "type": "array", "minItems": 1, "maxItems": 512, "items": { "type": "string" }, "description": "[\"9:1 -30\", \"13:1 0\"]. Values are in the control's own unit: dB, pan -100 to 100, sends 0 to 100." },
    "shape": { "type": "string", "enum": ["line", "step"], "description": "line (default) moves evenly between points, step holds each value." },
    "clear": { "type": "boolean", "description": "Remove all movement of this control instead." }
  }, "required": ["track", "control"], "additionalProperties": false } },

{ "name": "remove", "title": "지우기", "kind": "removes",
  "description": "Remove tracks, regions, effects, notes, chords, or whole bars (what follows moves up). undo brings them back.",
  "inputSchema": { "type": "object", "properties": {
    "tracks": { "type": "array", "items": { "type": "string" }, "description": "Track ids or names." },
    "regions": { "type": "array", "items": { "type": "string" }, "description": "Region ids." },
    "effects": { "type": "array", "items": { "type": "string" }, "description": "Effect ids." },
    "notes_of": { "type": "string", "description": "Track whose notes between from and to are removed." },
    "pitches": { "type": "string", "description": "With notes_of: only these, as in edit_notes." },
    "chords": { "type": "boolean", "description": "Remove the chords between from and to." },
    "bars": { "type": "boolean", "description": "Cut the bars between from and to out of the whole song and close the gap." },
    "from": { "type": "string", "description": "First position, bar:beat." },
    "to": { "type": "string", "description": "Position to stop before." }
  }, "additionalProperties": false } },

{ "name": "master", "title": "마스터링", "kind": "changes",
  "description": "Run Pulse's mastering assistant: it renders the song, then sets tone, glue, width and limiting on the master to reach a loudness. Do it last, when the balance is right. Returns loudness before and after.",
  "inputSchema": { "type": "object", "properties": {
    "loudness": { "type": "number", "minimum": -24, "maximum": -6, "description": "Target in LUFS. Default -14 (streaming); -9 is loud." },
    "ceiling": { "type": "number", "minimum": -6, "maximum": 0, "description": "True peak ceiling in dB. Default -1." }
  }, "additionalProperties": false } },

{ "name": "undo", "title": "되돌리기", "kind": "changes",
  "description": "Take back the latest changes, or redo them. Steps made by you and by the person are in one list, newest first, and the answer says what was taken back. It stops before a step the person made unless theirs_too is true.",
  "inputSchema": { "type": "object", "properties": {
    "steps": { "type": "integer", "minimum": 1, "maximum": 50, "description": "Default 1." },
    "redo": { "type": "boolean" },
    "theirs_too": { "type": "boolean", "description": "Also take back the person's own steps. Only when they ask for it." }
  }, "additionalProperties": false } },

{ "name": "new_song", "title": "새 곡", "kind": "changes",
  "description": "Save the open song and start an empty one. The old song stays in the person's list, and open_song goes back to it. Do this only when they want a new song.",
  "inputSchema": { "type": "object", "properties": {
    "name": { "type": "string" },
    "bpm": { "type": "number", "minimum": 20, "maximum": 300 },
    "meter": { "type": "string" },
    "key": { "type": "string", "description": "A minor, C major ..." }
  }, "additionalProperties": false } }

])JSON";

const std::vector<Tool>& Tools::list()
{
    static const std::vector<Tool> all = []
    {
        std::vector<Tool> out;
        const auto parsed = juce::JSON::parse (juce::String::fromUTF8 (toolsJson));
        jassert (parsed.isArray());
        if (const auto* items = parsed.getArray())
            for (const auto& t : *items)
            {
                const auto kind = t["kind"].toString();
                out.push_back ({ t["name"].toString(), t["title"].toString(), t["description"].toString(), t["inputSchema"],
                                 kind == "reads" ? Kind::reads : kind == "plays" ? Kind::plays : kind == "removes" ? Kind::removes : Kind::changes });
            }
        return out;
    }();
    return all;
}

const Tool* Tools::find (const juce::String& name)
{
    for (const auto& t : list())
        if (t.name == name)
            return &t;
    return nullptr;
}

} // namespace pd::ai
