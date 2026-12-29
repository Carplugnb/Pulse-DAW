#pragma once

#include "SongText.h"
#include "SoundBook.h"
#include "Tools.h"
#include <deque>

/** 도구의 속 (src/ai 안에서만 쓴다): 인자 읽기, 트랙 · 리전 · 손잡이 찾기, 되돌리기 한 번으로 묶어 고치기. */
namespace pd::ai
{

/** 할 수 없는 까닭. AI 가 읽고 고쳐서 다시 부를 수 있게 적는다. */
struct Problem { juce::String text; };

/** 도구에 넘어온 인자. 이름과 종류는 먼저 check() 가 살핀다. */
class Args
{
public:
    explicit Args (juce::var v) : v_ (std::move (v)) {}
    bool has (const char* name) const { const auto x = v_.getProperty (name, {}); return ! x.isVoid() && ! x.isUndefined(); }
    juce::String text (const char* name, const juce::String& fallback = {}) const { return has (name) ? v_.getProperty (name, {}).toString().trim() : fallback; }
    /** 앞뒤 빈칸과 줄바꿈까지 그대로 */
    juce::String raw (const char* name) const { return v_.getProperty (name, {}).toString(); }
    double number (const char* name, double fallback = 0.0) const { return has (name) ? (double) v_.getProperty (name, {}) : fallback; }
    int whole (const char* name, int fallback = 0) const { return has (name) ? juce::roundToInt ((double) v_.getProperty (name, {})) : fallback; }
    bool flag (const char* name, bool fallback = false) const { return has (name) ? (bool) v_.getProperty (name, {}) : fallback; }
    juce::StringArray texts (const char* name) const
    {
        juce::StringArray out;
        if (const auto* a = v_.getProperty (name, {}).getArray())
            for (const auto& x : *a)
                out.add (x.toString().trim());
        return out;
    }
    std::vector<Args> items (const char* name) const
    {
        std::vector<Args> out;
        if (const auto* a = v_.getProperty (name, {}).getArray())
            for (const auto& x : *a)
                out.emplace_back (x);
        return out;
    }
    juce::var value (const char* name) const { return v_.getProperty (name, {}); }

private:
    juce::var v_;
};

/** 인자가 도구의 schema 와 맞는지. 맞으면 빈 글자, 아니면 무엇이 틀렸는지 (모르는 이름이면 비슷한 이름도 알려 준다). */
juce::String check (const juce::var& schema, const juce::var& value, const juce::String& where = {});

struct Tools::Impl
{
    Impl (Session& s, Tools& t) : session (s), tools (t) {}

    Session& session;
    Tools& tools;

    struct Waiting { juce::String name; juce::var arguments; bool mayChange; Done done; };
    std::deque<Waiting> waiting;
    bool working = false;
    int held = 0; // 사람이 손을 떼기를 기다린 번 수
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    void next();
    /** 하나를 한다. 곧바로 끝나지 않는 것(listen · master)은 done 을 나중에 부른다 */
    void run (const Tool&, const Args&, Done);

    // ---- 부품 찾기 (없으면 Problem 을 던진다) ----
    BarMap map() const { return session.barMap(); }
    double songEnd() const;
    /** name 자리의 인자를 읽는다. 없으면 fallback */
    double position (const Args&, const char* name, double fallback) const;
    /** 마디 선으로 내린 자리 */
    double barPosition (const Args&, const char* name, double fallback) const;
    te::AudioTrack& track (const juce::String& ref, bool returnsToo = false) const;
    /** 음을 적을 수 있는 트랙 */
    te::AudioTrack& noteTrack (const juce::String& ref) const;
    te::Clip& region (const juce::String& ref) const;
    te::Plugin& device (te::AudioTrack&, const juce::String& ref) const;
    te::Plugin& effect (const juce::String& ref) const;
    /** 이름이 같거나 가장 비슷한 손잡이 */
    te::AutomatableParameter& knob (te::Plugin&, const juce::String& name) const;
    bool isDrumTrack (te::AudioTrack&) const;

    static juce::String id (const te::Track& t) { return "T" + t.itemID.toString(); }
    static juce::String id (const te::Clip& c) { return "R" + c.itemID.toString(); }
    static juce::String id (const te::Plugin& p) { return "E" + p.itemID.toString(); }
    /** `T1004 "드럼"` */
    static juce::String named (const te::Track& t) { return id (t) + " \"" + t.getName() + "\""; }
    juce::String at (double beat) const { return text::position (map(), beat); }
    juce::String range (double from, double to) const { return at (from) + " to " + at (to); }
    juce::String key() const { return chords::noteName (session.keyRoot(), chords::keyPrefersFlats (session.keyRoot(), session.keyIsMinor())) + (session.keyIsMinor() ? " minor" : " major"); }

    /** 곡을 고친다: 되돌리기 한 번으로 묶고, 하다가 Problem 이 나면 하던 것을 되돌린 뒤 다시 던진다.
        touched: 소리가 달라질 트랙. 얼려 두었으면 먼저 녹인다 (얼린 트랙은 고쳐도 얼릴 때의 소리가 난다) */
    void change (const juce::String& tool, const juce::Array<te::AudioTrack*>& touched, const std::function<void()>&);

    // ---- 음 (Notes.cpp) ----
    struct Found { te::MidiClip* clip = nullptr; te::MidiNote* note = nullptr; double beat = 0.0; };
    /** [from, to) 에서 시작하는 음들 (곡의 자리로). 앞이 잘려 가려진 음은 빼고 */
    std::vector<Found> notesIn (te::AudioTrack&, double from, double to) const;
    static std::vector<text::Note> asText (const std::vector<Found>&);
    /** [from, to) 를 빈틈없이 덮는 음 리전들. 없는 데는 만들고, 밴드 연주 리전은 평범한 리전으로 바꾼다. */
    std::vector<te::MidiClip*> regionsOver (te::AudioTrack&, double from, double to);
    /** 음을 적는다 (리전은 있어야 한다). 적은 수 */
    int put (te::AudioTrack&, const std::vector<text::Note>&, const std::vector<te::MidiClip*>&);
    /** [from, to) 에서 시작하는 음을 지우고, 그 앞에서 시작해 걸쳐 있는 음은 from 에서 끊는다. 지운 수 */
    int clearNotes (te::AudioTrack&, double from, double to);
    /** "hat, openhat" · "C2-B2" */
    std::function<bool (int)> pitchFilter (const juce::String&) const;

    // ---- 도구 하나하나 ----
    Answer getSong (const Args&);
    Answer getNotes (const Args&);
    Answer listSounds (const Args&);
    Answer listEffects (const Args&);
    Answer getDevice (const Args&);
    Answer look();
    Answer show (const Args&);
    Answer play (const Args&);
    Answer setSong (const Args&);
    Answer setChords (const Args&);
    Answer addTracks (const Args&);
    Answer changeTracks (const Args&);
    Answer writeNotes (const Args&);
    Answer editNotes (const Args&);
    Answer editRegions (const Args&);
    Answer arrangeBars (const Args&);
    Answer addBandPart (const Args&);
    Answer addEffects (const Args&);
    Answer setDevice (const Args&);
    Answer automate (const Args&);
    Answer remove (const Args&);
    Answer undo (const Args&);
    Answer newSong (const Args&);
    Answer openSong (const Args&);
    void listen (const Args&, Done);
    void master (const Args&, Done);

    // ---- 함께 쓰는 것 ----
    /** 손잡이 값을 정한다: 숫자는 그 손잡이의 단위로, 고르는 것은 이름으로. 정한 뒤의 값을 글로 */
    juce::String turn (te::Plugin&, const juce::String& name, const juce::var& value);
    juce::String choosePreset (te::Plugin&, const juce::String& name);
    te::Plugin& putEffect (te::AudioTrack&, const Args&);
    juce::String here() const;
    juce::String describeTrack (te::AudioTrack&, bool everything) const;
    juce::String describeRegion (te::Clip&) const;
    juce::String describeEffect (te::Plugin&) const;
    void setKey (const juce::String&);
    std::pair<int, int> readMeter (const juce::String&) const;
    /** 마디를 끼우거나 잘라낸다: 리전 · 오토메이션 · 템포 · 코드 · 마커 · 박자표까지 */
    void insertBars (double atBeat, double beats);
    void cutBars (double from, double to);
    /** 트랙의 [from, to) 에 걸친 리전을 잘라 안쪽을 지운다 */
    void clearRegions (te::AudioTrack&, double from, double to);
    double volumeOf (te::AudioTrack&) const;
};

/** 한 줄 요약에 쓰는 이름 (너무 길면 줄인다) */
juce::String brief (const juce::String&, int most = 24);
juce::String db (double);

} // namespace pd::ai
