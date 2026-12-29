#include "Session.h"

namespace pd
{

// Pulse Band: 규칙과 씨앗(seed) 있는 난수로 사람처럼 연주하는 MIDI 를 만든다 (기계 학습 없이, 늘 같은 설정이면 같은 연주).
// 설정은 리전 상태에 적어 두고, 바꾸면 리전의 노트를 지우고 다시 만든다.

static const juce::Identifier pKind { "pdPlayerKind" }, pStyle { "pdPlayerStyle" }, pComplexity { "pdPlayerComplexity" },
    pIntensity { "pdPlayerIntensity" }, pSwing { "pdPlayerSwing" }, pFills { "pdPlayerFills" }, pSeed { "pdPlayerSeed" },
    pHalfTime { "pdPlayerHalfTime" }, pSimpleKit { "pdPlayerSimpleKit" }, pOctave { "pdPlayerOctave" };

juce::StringArray Session::playerStyles (PlayerKind kind)
{
    switch (kind)
    {
        case PlayerKind::drums: return { "Pop", "Rock", "Hip-Hop", "Funk", "House", "Ballad" };
        case PlayerKind::bass:  return { "Pop", "Rock", "Funk", "Ballad", "Walking", "Synth Pulse" };
        case PlayerKind::keys:  return { "Pop Comp", "Ballad", "Pad", "Funk Stabs", "Arpeggio" };
    }
    return {};
}

bool Session::isSessionPlayer (const te::Clip& c) const { return c.state.hasProperty (pKind); }

std::optional<Session::PlayerSettings> Session::playerSettings (const te::Clip& c) const
{
    if (! isSessionPlayer (c))
        return std::nullopt;
    PlayerSettings s;
    s.kind = (PlayerKind) juce::jlimit (0, 2, (int) c.state[pKind]);
    s.style = juce::jmax (0, (int) c.state[pStyle]);
    s.complexity = juce::jlimit (0.0f, 1.0f, (float) (double) c.state[pComplexity]);
    s.intensity = juce::jlimit (0.0f, 1.0f, (float) (double) c.state[pIntensity]);
    s.swing = juce::jlimit (0.0f, 1.0f, (float) (double) c.state[pSwing]);
    s.fills = (bool) c.state[pFills];
    s.seed = (int) c.state[pSeed];
    s.halfTime = (bool) c.state[pHalfTime];
    s.simpleKit = (bool) c.state[pSimpleKit];
    s.octave = juce::jlimit (-1, 1, (int) c.state[pOctave]);
    return s;
}

namespace
{
struct Note { int pitch; double beat, length; int velocity; };

/** 연주 재료: 마디 지도, 코드 (구간마다), 씨앗 난수. */
struct Context
{
    BarMap map;
    double from = 0.0, to = 0.0;
    std::vector<std::pair<double, chords::Chord>> chords; // (시작 박, 코드), 박 순서
    Session::PlayerSettings s;
    juce::Random random;

    chords::Chord chordAt (double beat) const
    {
        chords::Chord c = chords.empty() ? chords::Chord {} : chords.front().second;
        for (const auto& [b, ch] : chords)
            if (b <= beat + 1.0e-6)
                c = ch;
        return c;
    }
    /** 다음 코드가 바뀌는 박 (없으면 to). */
    double nextChange (double beat) const
    {
        for (const auto& [b, ch] : chords)
            if (b > beat + 1.0e-6)
                return b;
        return to;
    }
    float chance() { return random.nextFloat(); }
    /** 사람 손처럼: 세기 ±, 시각 ± (박 단위) */
    int vel (int base) { return juce::jlimit (1, 127, base + juce::roundToInt ((random.nextFloat() - 0.5f) * 14.0f)); }
    double humanise (double beat) { return beat + (random.nextFloat() - 0.5) * 0.012; }
    /** 스윙: 박 안의 짝수 아닌 16분(또는 8분)을 늦춘다 */
    double swing (double beat, double grid) const
    {
        const auto pos = std::fmod (beat, grid * 2.0);
        return std::abs (pos - grid) < 1.0e-6 ? beat + grid * 0.33 * s.swing : beat;
    }
};

void addNote (std::vector<Note>& out, const Context& ctx, int pitch, double beat, double length, int velocity)
{
    // 사람처럼 흔든 첫 박이 리전 앞으로 빠지면 버리지 말고 시작에 붙인다
    if (beat < ctx.from && beat > ctx.from - 0.05)
        beat = ctx.from;
    if (beat < ctx.from - 1.0e-6 || beat >= ctx.to - 1.0e-6)
        return;
    out.push_back ({ juce::jlimit (0, 127, pitch), beat, juce::jmax (0.05, juce::jmin (length, ctx.to - beat)), velocity });
}

// ---- 드럼 (Pulse Drums · GM 자리) ----
enum Drum { kick = 36, rim = 37, snare = 38, clap = 39, tomLow = 41, hat = 42, pedal = 44, tomMid = 45, openHat = 46, tomHigh = 48, crash = 49, ride = 51 };

void playDrums (std::vector<Note>& out, Context& ctx)
{
    const auto& s = ctx.s;
    const auto style = s.style;
    const auto loud = 0.55f + 0.45f * s.intensity;
    for (int bar = ctx.map.barAt (ctx.from + 1.0e-6); ctx.map.barStart (bar) < ctx.to - 1.0e-6; ++bar)
    {
        const auto b0 = ctx.map.barStart (bar), b1 = ctx.map.barStart (bar + 1);
        const auto beatsInBar = b1 - b0;
        const auto barInPhrase = (bar - ctx.map.barAt (ctx.from + 1.0e-6)) % 4;
        const auto fillBar = s.fills && barInPhrase == 3 && b1 <= ctx.to + 1.0e-6;
        const auto grid = 0.25;

        // 심벌: 프레이즈 첫 마디 첫 박에 크래시 (세기가 있으면)
        if (barInPhrase == 0 && s.intensity > 0.3f)
            addNote (out, ctx, crash, b0, 1.0, ctx.vel ((int) (100 * loud)));

        for (auto t = 0.0; t < beatsInBar - 1.0e-6; t += grid)
        {
            const auto beat = b0 + t;
            const auto inBeat = std::fmod (t, 1.0);
            const auto onBeat = inBeat < 1.0e-6;
            const auto eighth = std::abs (inBeat - 0.5) < 1.0e-6;
            const auto sixteenth = ! onBeat && ! eighth;
            const auto beatIndex = (int) std::floor (t + 1.0e-6);
            const auto played = ctx.swing (beat, grid);
            if (fillBar && t >= beatsInBar - 1.0 - 1.0e-6)
                break; // 마지막 박은 필인

            // 하이햇 (House 는 열린 햇을 뒷박에, Ballad 는 라이드)
            const auto hatEvery = s.complexity > 0.6f || style == 3 ? 0.25 : 0.5;
            if (std::fmod (t + 1.0e-6, hatEvery) < 2.0e-6)
            {
                auto pitch = style == 5 ? (int) ride : (int) hat;
                if (style == 4 && eighth)
                    pitch = openHat;
                if (style == 4 && ! eighth)
                    pitch = -1;
                if (pitch > 0)
                    addNote (out, ctx, pitch, ctx.humanise (played), 0.2, ctx.vel ((int) ((onBeat ? 92 : eighth ? 74 : 60) * loud)));
            }

            // 킥
            bool k = false;
            switch (style)
            {
                case 0: k = onBeat && (beatIndex % 2 == 0); break;                                   // Pop: 1 · 3
                case 1: k = onBeat && (beatIndex % 2 == 0); break;                                   // Rock
                case 2: k = (onBeat && beatIndex == 0) || (std::abs (t - 1.75) < 1.0e-6) || (std::abs (t - 2.5) < 1.0e-6); break; // Hip-Hop
                case 3: k = (onBeat && beatIndex == 0) || (std::abs (t - 0.75) < 1.0e-6) || (std::abs (t - 2.5) < 1.0e-6); break; // Funk
                case 4: k = onBeat; break;                                                           // House: 4 on the floor
                case 5: k = onBeat && beatIndex == 0; break;                                         // Ballad
                default: break;
            }
            // 복잡도: 8분·16분 자리에 킥을 더 (당김음)
            if (! k && style != 4 && (eighth || sixteenth) && ctx.chance() < s.complexity * (sixteenth ? 0.12f : 0.22f))
                k = true;
            if (k)
                addNote (out, ctx, kick, ctx.humanise (played), 0.25, ctx.vel ((int) (112 * loud)));

            // 스네어: 2 · 4 (House 는 클랩, Ballad 는 3박에 림)
            if (onBeat && beatIndex % 2 == 1 && style != 5)
                addNote (out, ctx, style == 4 ? (int) clap : (int) snare, ctx.humanise (played), 0.25, ctx.vel ((int) (108 * loud)));
            if (onBeat && beatIndex == 2 && style == 5)
                addNote (out, ctx, rim, ctx.humanise (played), 0.25, ctx.vel ((int) (80 * loud)));
            // 고스트 노트 (복잡도)
            if (sixteenth && style != 4 && ctx.chance() < s.complexity * 0.25f)
                addNote (out, ctx, snare, ctx.humanise (played), 0.1, ctx.vel (34));
        }

        // 필인: 마지막 한 박을 16분 탐·스네어로 내려온다
        if (fillBar)
        {
            const int toms[] = { (int) snare, (int) tomHigh, (int) tomMid, (int) tomLow };
            const auto start = b1 - 1.0;
            const auto density = s.complexity > 0.4f ? 0.25 : 0.5;
            int i = 0;
            for (auto t = start; t < b1 - 1.0e-6; t += density, ++i)
                addNote (out, ctx, toms[juce::jmin (3, i * 4 / juce::jmax (1, (int) std::round (1.0 / density)))], ctx.humanise (t), 0.2,
                         ctx.vel ((int) ((86 + i * 6) * loud)));
            addNote (out, ctx, kick, start, 0.25, ctx.vel ((int) (100 * loud)));
        }
    }
}

// ---- 베이스 ----
void playBass (std::vector<Note>& out, Context& ctx)
{
    const auto& s = ctx.s;
    const auto loud = 0.6f + 0.4f * s.intensity;
    for (auto beat = ctx.from; beat < ctx.to - 1.0e-6;)
    {
        const auto chord = ctx.chordAt (beat);
        const auto end = juce::jmin (ctx.to, ctx.nextChange (beat));
        const auto root = chords::bassNote (chord, s.style == 5 ? 36 : 33); // A1 부터 (Synth Pulse 는 C2)
        const auto rootOnly = chords::bassNote ({ chord.root, chord.quality, -1 }, 33);
        int fifth = 7, third = 4;
        for (auto i : chords::info (chord.quality).intervals)
        {
            if (i == 6 || i == 7 || i == 8) fifth = i;
            if (i == 3 || i == 4) third = i;
        }
        const auto next = ctx.chordAt (end + 1.0e-6);
        const auto nextRoot = chords::bassNote (next, 33);

        switch (s.style)
        {
            case 0: // Pop: 8분 근음, 복잡도면 옥타브·5도
            case 1: // Rock: 8분 근음 고르게
            case 5: // Synth Pulse: 16분 근음
            {
                const auto step = s.style == 5 ? 0.25 : 0.5;
                int i = 0;
                for (auto t = beat; t < end - 1.0e-6; t += step, ++i)
                {
                    auto pitch = root;
                    if (s.style == 0 && i % 4 == 3 && ctx.chance() < s.complexity)
                        pitch = rootOnly + (ctx.chance() < 0.5f ? 12 : fifth);
                    // 다음 코드로 반음 다가가기 (마지막 8분)
                    if (s.style != 5 && t + step >= end - 1.0e-6 && next.root != chord.root && ctx.chance() < s.complexity)
                        pitch = nextRoot + (nextRoot > root ? -1 : 1);
                    const auto accent = std::fmod (t - beat, 1.0) < 1.0e-6;
                    addNote (out, ctx, pitch, ctx.humanise (ctx.swing (t, step)), step * (s.style == 1 ? 0.9 : 0.75),
                             ctx.vel ((int) ((accent ? 104 : 88) * loud)));
                }
                break;
            }
            case 2: // Funk: 16분 당김음, 옥타브 튕기기
            {
                const double pattern[] = { 0.0, 0.75, 1.5, 2.0, 2.75, 3.25 };
                for (auto barStart = beat; barStart < end - 1.0e-6; barStart += 4.0)
                    for (auto p : pattern)
                    {
                        const auto t = barStart + p;
                        if (t >= end - 1.0e-6)
                            continue;
                        if (p > 0.0 && ctx.chance() > 0.45f + s.complexity * 0.55f)
                            continue;
                        const auto octave = std::fmod (p, 1.0) > 0.5 && ctx.chance() < 0.5f;
                        addNote (out, ctx, octave ? rootOnly + 12 : root, ctx.humanise (ctx.swing (t, 0.25)), 0.2, ctx.vel ((int) ((p == 0.0 ? 110 : 92) * loud)));
                    }
                break;
            }
            case 3: // Ballad: 긴 근음, 복잡도면 5도로 이어 주기
            {
                addNote (out, ctx, root, beat, juce::jmin (2.0, end - beat) - 0.05, ctx.vel ((int) (90 * loud)));
                if (end - beat > 2.0 + 1.0e-6)
                    addNote (out, ctx, s.complexity > 0.4f ? rootOnly + fifth : root, beat + 2.0, end - beat - 2.05, ctx.vel ((int) (80 * loud)));
                break;
            }
            case 4: // Walking: 4분, 근음 · 3도 · 5도 · 다가가는 음
            {
                int i = 0;
                for (auto t = beat; t < end - 1.0e-6; t += 1.0, ++i)
                {
                    int pitch = root;
                    const auto last = t + 1.0 >= end - 1.0e-6;
                    if (last && next.root != chord.root)
                        pitch = nextRoot + (ctx.chance() < 0.5f ? -1 : 1);
                    else
                        switch (i % 4)
                        {
                            case 1: pitch = rootOnly + third; break;
                            case 2: pitch = rootOnly + fifth; break;
                            case 3: pitch = rootOnly + (s.complexity > 0.5f ? 9 : fifth); break;
                            default: break;
                        }
                    addNote (out, ctx, pitch, ctx.humanise (t), 0.92, ctx.vel ((int) ((i % 2 == 0 ? 96 : 86) * loud)));
                }
                break;
            }
            default: break;
        }
        beat = end;
    }
}

// ---- 건반 ----
void playKeys (std::vector<Note>& out, Context& ctx)
{
    const auto& s = ctx.s;
    const auto loud = 0.55f + 0.45f * s.intensity;
    const auto centre = 58 + juce::roundToInt (s.intensity * 8.0f); // 세게 칠수록 조금 높게
    std::vector<int> previous;
    for (auto beat = ctx.from; beat < ctx.to - 1.0e-6;)
    {
        const auto chord = ctx.chordAt (beat);
        const auto end = juce::jmin (ctx.to, ctx.nextChange (beat));
        auto hand = chords::voicing (chord, centre, previous);
        previous = hand;
        const auto bass = chords::bassNote (chord, 48);
        const auto playChord = [&] (double t, double length, int velocity)
        {
            for (auto p : hand)
                addNote (out, ctx, p, ctx.humanise (t), length, ctx.vel (velocity));
        };

        switch (s.style)
        {
            case 0: // Pop Comp: 1박 · 2박 뒤 · 3박 · (복잡도) 4박 뒤
            {
                for (auto barStart = beat; barStart < end - 1.0e-6; barStart += 4.0)
                {
                    const double hits[] = { 0.0, 1.5, 2.0, 3.5 };
                    for (int i = 0; i < 4; ++i)
                    {
                        const auto t = barStart + hits[i];
                        if (t >= end - 1.0e-6 || (i == 3 && ctx.chance() > s.complexity) || (i == 1 && ctx.chance() > 0.4f + s.complexity * 0.6f))
                            continue;
                        playChord (ctx.swing (t, 0.5), i == 0 ? 1.4 : 0.45, (int) ((i == 0 ? 96 : 80) * loud));
                    }
                }
                break;
            }
            case 1: // Ballad: 왼손 근음 + 오른손 8분 펼침
            {
                addNote (out, ctx, bass, beat, end - beat - 0.05, ctx.vel ((int) (84 * loud)));
                auto notes = hand;
                notes.push_back (hand.front() + 12);
                int i = 0;
                for (auto t = beat; t < end - 1.0e-6; t += s.complexity > 0.6f ? 0.25 : 0.5, ++i)
                    addNote (out, ctx, notes[(size_t) (i % (int) notes.size())], ctx.humanise (ctx.swing (t, 0.5)), 0.9, ctx.vel ((int) ((i % 4 == 0 ? 82 : 66) * loud)));
                break;
            }
            case 2: // Pad: 코드 길게 (복잡도면 9도를 더한다)
            {
                if (s.complexity > 0.5f)
                {
                    // 9도를 맨 위 가까이에 더한다
                    auto nine = 12 * (hand.back() / 12) + (chord.root + 2) % 12;
                    while (nine <= hand.back())
                        nine += 12;
                    if (nine - hand.back() <= 9)
                        hand.push_back (nine);
                }
                playChord (beat, end - beat - 0.02, (int) (78 * loud));
                break;
            }
            case 3: // Funk Stabs: 16분 짧게, 당김음
            {
                for (auto t = beat; t < end - 1.0e-6; t += 0.25)
                {
                    const auto inBeat = std::fmod (t - beat, 1.0);
                    const auto off = std::abs (inBeat - 0.25) < 1.0e-6 || std::abs (inBeat - 0.75) < 1.0e-6;
                    if ((off && ctx.chance() < 0.25f + s.complexity * 0.45f) || (std::abs (std::fmod (t - beat, 4.0) - 1.5) < 1.0e-6))
                        playChord (ctx.swing (t, 0.25), 0.12, (int) (100 * loud));
                }
                break;
            }
            case 4: // Arpeggio: 16분 위아래
            {
                auto notes = hand;
                notes.push_back (hand.front() + 12);
                for (int i = (int) hand.size() - 1; i > 0; --i)
                    notes.push_back (hand[(size_t) i]);
                int i = 0;
                const auto step = s.complexity > 0.4f ? 0.25 : 0.5;
                for (auto t = beat; t < end - 1.0e-6; t += step, ++i)
                    addNote (out, ctx, notes[(size_t) (i % (int) notes.size())], ctx.humanise (ctx.swing (t, step)), step * 0.9,
                             ctx.vel ((int) ((std::fmod (t - beat, 1.0) < 1.0e-6 ? 90 : 70) * loud)));
                break;
            }
            default: break;
        }
        beat = end;
    }
}
} // namespace

static void writePlayer (te::MidiClip& clip, const Session::PlayerSettings& s, juce::UndoManager* um)
{
    clip.state.setProperty (pKind, (int) s.kind, um);
    clip.state.setProperty (pStyle, s.style, um);
    clip.state.setProperty (pComplexity, (double) s.complexity, um);
    clip.state.setProperty (pIntensity, (double) s.intensity, um);
    clip.state.setProperty (pSwing, (double) s.swing, um);
    clip.state.setProperty (pFills, s.fills, um);
    clip.state.setProperty (pSeed, s.seed, um);
    const auto setOrRemove = [&] (const juce::Identifier& id, const juce::var& v, bool isDefault)
    {
        if (isDefault)
            clip.state.removeProperty (id, um);
        else
            clip.state.setProperty (id, v, um);
    };
    setOrRemove (pHalfTime, s.halfTime, ! s.halfTime);
    setOrRemove (pSimpleKit, s.simpleKit, ! s.simpleKit);
    setOrRemove (pOctave, s.octave, s.octave == 0);
}

void Session::regeneratePlayer (te::MidiClip& clip)
{
    const auto settings = playerSettings (clip);
    if (! settings)
        return;
    Context ctx;
    ctx.map = barMap();
    ctx.from = clipStartBeat (clip);
    ctx.to = ctx.from + clipLengthBeats (clip);
    ctx.s = *settings;
    ctx.random = juce::Random ((juce::int64) settings->seed * 7919 + (int) settings->kind * 104729 + settings->style);
    for (const auto& e : chordEvents())
        ctx.chords.push_back ({ e.beat, e.chord });
    if (ctx.chords.empty() || ctx.chords.front().first > ctx.from + 1.0e-6)
        ctx.chords.insert (ctx.chords.begin(), { ctx.from - 1.0e6, chords::Chord { keyRoot(), keyIsMinor() ? chords::Quality::minor : chords::Quality::major, -1 } });

    std::vector<Note> notes;
    const auto halfTime = settings->kind == PlayerKind::drums && settings->halfTime;
    const auto fullTo = ctx.to;
    if (halfTime)
        ctx.to = ctx.from + (fullTo - ctx.from) * 0.5; // 반 길이로 연주하고 두 배로 늘린다 (2·4박 스네어가 3박으로)
    switch (settings->kind)
    {
        case PlayerKind::drums: playDrums (notes, ctx); break;
        case PlayerKind::bass:  playBass (notes, ctx); break;
        case PlayerKind::keys:  playKeys (notes, ctx); break;
    }
    if (halfTime)
    {
        for (auto& n : notes)
        {
            n.beat = ctx.from + (n.beat - ctx.from) * 2.0;
            n.length *= 2.0;
        }
        ctx.to = fullTo;
    }
    if (settings->kind == PlayerKind::drums && settings->simpleKit)
        notes.erase (std::remove_if (notes.begin(), notes.end(), [] (const Note& n)
        {
            return n.pitch != kick && n.pitch != snare && n.pitch != rim && n.pitch != clap && n.pitch != 40
                   && n.pitch != hat && n.pitch != pedal && n.pitch != openHat;
        }), notes.end());
    if (settings->kind != PlayerKind::drums && settings->octave != 0)
        for (auto& n : notes)
            n.pitch = juce::jlimit (0, 127, n.pitch + 12 * settings->octave);

    auto& seq = clip.getSequence();
    auto* um = &undoManager();
    for (int i = seq.getNumNotes(); --i >= 0;)
        seq.removeNote (*seq.getNote (i), um);
    const auto offset = clip.getOffsetInBeats().inBeats();
    for (const auto& n : notes)
        seq.addNote (n.pitch, te::BeatPosition::fromBeats (juce::jmax (0.0, n.beat - ctx.from + offset)), te::BeatDuration::fromBeats (n.length),
                     n.velocity, 0, um);
}

te::MidiClip* Session::createSessionPlayer (te::AudioTrack& track, const PlayerSettings& settings)
{
    if (isStack (track) || isAudioTrack (track))
        return nullptr;
    auto from = floorToBar (juce::jmax (0.0, positionBeats()));
    auto to = barStartBeat (barIndexAt (from + 1.0e-6) + 8);
    const auto events = chordEvents();
    if (! events.empty())
    {
        from = floorToBar (events.front().beat);
        to = chordEndBeat (events, (int) events.size() - 1);
    }
    if (loopEnabled() && loopEndBeat() > loopStartBeat() + 0.5)
    {
        from = loopStartBeat();
        to = loopEndBeat();
    }
    te::MidiClip* clip = nullptr;
    static const char* kindNames[] = { "Band Drums", "Band Bass", "Band Keys" };
    batch ("Pulse Band", [&]
    {
        clip = createClip (track, from, to - from);
        if (clip == nullptr)
            return;
        clip->setName (juce::String (kindNames[(int) settings.kind]) + " · " + playerStyles (settings.kind)[settings.style]);
        writePlayer (*clip, settings, &undoManager());
        regeneratePlayer (*clip);
        // 막 만든 드럼 트랙이면 스타일에 어울리는 킷으로 (사용자가 고른 킷은 건드리지 않는다)
        if (settings.kind == PlayerKind::drums && track.getClips().size() == 1 && drumKit (track) == "studio")
            setDrumKit (track, drumKitForStyle (settings.style));
    });
    if (clip != nullptr)
        select (&track, clip);
    return clip;
}

void Session::forgetPlayer (te::MidiClip& clip)
{
    if (! isSessionPlayer (clip))
        return;
    newTransaction ("Pulse Band");
    for (const auto& id : { pKind, pStyle, pComplexity, pIntensity, pSwing, pFills, pSeed, pHalfTime, pSimpleKit, pOctave })
        clip.state.removeProperty (id, &undoManager());
}

void Session::setPlayerSettings (te::MidiClip& clip, const PlayerSettings& settings)
{
    const auto now = playerSettings (clip);
    if (now && *now == settings)
        return;
    batch ("Pulse Band", [&]
    {
        // 스타일을 바꾸면 킷도 따라간다: 지금 킷이 앞 스타일에 맞춰 고른 그대로일 때만
        if (auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
            track != nullptr && now && settings.kind == PlayerKind::drums && now->style != settings.style
            && drumKit (*track) == drumKitForStyle (now->style))
            setDrumKit (*track, drumKitForStyle (settings.style));
        writePlayer (clip, settings, &undoManager());
        clip.setName (juce::String (settings.kind == PlayerKind::drums ? "Band Drums" : settings.kind == PlayerKind::bass ? "Band Bass" : "Band Keys")
                      + " · " + playerStyles (settings.kind)[juce::jlimit (0, playerStyles (settings.kind).size() - 1, settings.style)]);
        regeneratePlayer (clip);
    });
}

} // namespace pd
