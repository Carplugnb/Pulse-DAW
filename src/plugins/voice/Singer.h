#pragma once

#include "Robot.h"
#include <algorithm>
#include <functional>
#include <memory>

/** 악보(음 · 가사) → 노래. 음마다 부를 소리를 골라 시간 위에 놓은 계획(Plan)을 미리 만들어 두고,
    소리 스레드는 그 계획에서 지금 순간의 입 모양과 음높이를 읽어 울림을 놓는다. 그래서 어디서 틀어도, 구간을 돌려도, 내보내도 같다.
    JUCE 를 쓰지 않는다. */
namespace pd::voice
{

/** 악보의 음 하나. 시간은 곡의 처음부터 초 */
struct Note
{
    double start = 0, end = 0;
    float pitch = 60.0f;    // 미디 음 번호
    float velocity = 0.8f;  // 0 … 1
    std::string lyric;      // UTF-8. 비어 있으면 defaultLyric
};

/** 노래하는 버릇 (손잡이) */
struct Style
{
    float glide = 0.09f;       // 음에서 음으로 옮겨 가는 시간 (초)
    float vibrato = 0.35f;     // 떨림의 깊이 (반음)
    float vibratoRate = 5.6f;  // Hz
    float vibratoFrom = 0.35f; // 긴 음의 이만큼 지나서부터 (초)
    float turn = 0.0f;         // 꺾기 (반음): 음을 옮길 때 살짝 넘었다 돌아온다
    float scoop = 0.0f;        // 밀어 올리기 (반음): 소절의 첫 음을 아래에서
    float sway = 0.06f;        // 사람처럼 흔들리는 음높이 (반음)
    float energy = 6.0f;       // 세게 친 음과 여리게 친 음의 차이 (dB)
};

/** 어느 목소리로 부를지: 음절 하나에 맞는 소리를 준다. 아직 준비가 안 됐으면 nullptr */
class Voice
{
public:
    virtual ~Voice() = default;
    /** before: 바로 앞에 이어 부르던 모음 (소절의 처음이면 비어 있다), pitch: 미디 음 번호 */
    virtual std::shared_ptr<const Sound> find (const Syllable& s, const std::string& before, float pitch) = 0;
    /** 모음 뒤를 닫는 소리 (받침 · 소절의 끝). 없으면 nullptr */
    virtual std::shared_ptr<const Sound> ending (const std::string& vowel, const std::string& coda, float pitch) = 0;
};

/** 시간 위에 놓은 소리 하나 */
struct Unit
{
    std::shared_ptr<const Sound> sound;
    double start = 0, end = 0;  // 이 소리가 들리는 처음과 끝 (겹치는 데까지)
    double join = 0;            // 앞 소리와 겹치기가 끝나는 때
    double next = 0;            // 다음 소리가 겹쳐 오기 시작하는 때 (없으면 end)
    float speed = 1.0f;         // 늘이지 않는 부분을 읽는 빠르기 (짧은 음에서는 빨리)
    float gain = 0.0f;          // 자연로그 (소리마다 고르게)
    float velocity = 0.8f;
    bool attack = false;        // 소절의 처음 (0 에서 커진다)
    bool release = false;       // 소절의 끝 (0 으로 줄어든다)
    bool closing = false;       // 받침

    /** t 에 읽을 자리 (초, 소리의 처음부터) */
    float place (double t) const
    {
        const auto fixed = sound->fixed / speed;
        const auto x = (float) (t - start);
        if (x <= fixed)
            return x * speed;
        const auto have = std::max (frameSeconds, sound->length() - sound->fixed - frameSeconds), need = (float) (end - start) - fixed;
        const auto beyond = x - fixed;
        return sound->fixed + (need <= have ? beyond : beyond * have / need);
    }
};

struct Plan
{
    /** 음높이의 길: 음마다 하나 */
    struct Step { double at, end; float pitch, from; bool attack; };
    std::vector<Unit> units;   // 시작 차례
    std::vector<Step> steps;   // 시작 차례
    double length = 0;
};

inline const std::string& defaultLyric() { static const std::string s = "ら"; return s; }

/** 악보를 계획으로. 준비가 안 된 소리의 수를 missing 에 (다 준비되면 다시 만든다) */
inline std::shared_ptr<Plan> makePlan (std::vector<Note> notes, Voice& voice, int* missing = nullptr)
{
    auto plan = std::make_shared<Plan>();
    std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    struct Event { Syllable s; double start, end; float pitch, velocity; };
    std::vector<Event> events;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        auto n = notes[i];
        if (i + 1 < notes.size()) // 한 목소리다: 겹친 음은 다음 음에서 끝난다
            n.end = std::min (n.end, notes[i + 1].start);
        if (n.end - n.start < 0.02)
            continue;
        auto syllables = lyrics::split (n.lyric.empty() ? defaultLyric() : n.lyric);
        if (syllables.empty())
            syllables = lyrics::split (defaultLyric());
        const auto each = (n.end - n.start) / (double) syllables.size();
        for (size_t k = 0; k < syllables.size(); ++k)
            events.push_back ({ syllables[k], n.start + each * (double) k, n.start + each * (double) (k + 1), n.pitch, n.velocity });
    }

    constexpr auto together = 0.035; // 이보다 짧은 틈은 이어 부른다
    // 이어 부르는 한글은 소리 나는 대로 (음악 → 으막)
    for (size_t i = 0; i < events.size();)
    {
        std::vector<Syllable*> row;
        auto k = i;
        for (; k < events.size() && (k == i || events[k].start - events[k - 1].end < together); ++k)
            if (! events[k].s.hold)
                row.push_back (&events[k].s);
        lyrics::pronounce (row);
        i = k;
    }
    std::string vowel; // 지금 이어지고 있는 모음
    std::string coda;  // 앞 음절의 받침
    auto lastEnd = -10.0;
    auto lastPitch = 0.0f;
    const auto finish = [&] (double at, bool phraseEnds)
    {
        // 앞 소리를 여기서 맺는다: 받침이 있으면 그 자리에 놓는다
        if (plan->units.empty())
            return;
        auto& u = plan->units.back();
        u.next = u.end = at;
        if (! coda.empty())
            if (auto c = voice.ending (vowel, coda, lastPitch))
            {
                const auto room = at - (u.start + u.sound->before / u.speed);
                const auto length = std::min ((double) c->length(), room * 0.5);
                Unit k;
                k.sound = c;
                k.speed = (float) (c->length() / std::max (0.02, length));
                k.start = at - length;
                k.end = k.next = at;
                k.join = k.start + std::min (length * 0.4, (double) c->overlap);
                k.gain = u.gain;
                k.velocity = u.velocity;
                k.closing = true;
                u.next = k.start;
                u.end = k.join;
                plan->units.push_back (k);
            }
        if (phraseEnds)
        {
            auto& last = plan->units.back();
            last.release = true;
            last.end = last.next = at + 0.07;
        }
        coda.clear();
    };

    for (const auto& e : events)
    {
        const auto joined = e.start - lastEnd < together && ! plan->units.empty();
        if (! joined)
            finish (lastEnd, true);
        plan->steps.push_back ({ e.start, e.end, e.pitch, joined ? lastPitch : e.pitch, ! joined });
        if (e.s.silent())
        {
            // っ: 앞 소리를 짧게 끊고 쉰다
            finish (e.start, true);
            lastEnd = e.start;
            lastPitch = e.pitch;
            vowel.clear();
            continue;
        }
        if (e.s.hold && joined && ! vowel.empty())
        {
            // 앞 모음을 그대로 이어 간다: 음높이만 옮긴다
            lastEnd = e.end;
            lastPitch = e.pitch;
            continue;
        }
        auto s = e.s;
        if (s.hold)
            s = lyrics::split (defaultLyric()).front();
        const auto sound = voice.find (s, joined ? (coda.empty() ? vowel : coda) : std::string(), e.pitch);
        if (sound == nullptr || sound->frames.empty())
        {
            if (missing != nullptr)
                ++*missing;
            finish (joined ? e.start : lastEnd, true);
            lastEnd = -10.0;
            vowel.clear();
            continue;
        }
        Unit u;
        u.sound = sound;
        // 첫소리는 박보다 먼저 시작한다. 앞 음이 짧으면 그만큼 빨리 읽는다
        auto lead = (double) sound->before;
        if (joined)
        {
            const auto room = (e.start - plan->units.back().start) * 0.6;
            if (lead > room && lead > 0.0)
                u.speed = (float) dsp::clamp ((float) (lead / std::max (0.02, room)), 1.0f, 3.0f);
        }
        lead /= u.speed;
        u.start = std::max (0.0, e.start - lead);
        u.gain = std::log (0.12f) - sound->loudness; // 보통 -18 dB 쯤
        u.velocity = e.velocity;
        u.attack = ! joined;
        const auto overlap = std::min ((double) std::max (0.012f, sound->overlap / u.speed), std::max (0.012, (e.end - u.start) * 0.4));
        if (joined)
            finish (u.start, false);
        else
            coda.clear();
        u.join = u.start + (joined ? overlap : 0.006);
        if (joined && ! plan->units.empty())
        {
            auto& before = plan->units.back();
            before.next = u.start;
            before.end = u.join;
        }
        u.end = u.next = e.end;
        plan->units.push_back (u);
        vowel = s.vowel;
        coda = s.coda;
        lastEnd = e.end;
        lastPitch = e.pitch;
    }
    if (! plan->units.empty() && lastEnd > 0.0)
        finish (lastEnd, true);
    for (const auto& u : plan->units)
        plan->length = std::max (plan->length, u.end);
    return plan;
}

//==============================================================================
/** 계획을 읽는 쪽 (소리 스레드) */
class Reader
{
public:
    void seek() { unit_ = step_ = 0; }

    /** t 초의 목소리. 조용하면 false */
    bool at (const Plan& plan, double t, const Style& style, Moment& out, float& hz)
    {
        // 차례로 나아간다. 뒤로 갔으면 처음부터 다시
        if (unit_ >= plan.units.size() || (unit_ > 0 && plan.units[unit_ - 1].end > t && plan.units[unit_].start > t) || (unit_ < plan.units.size() && plan.units[unit_].start > t + 1.0))
            unit_ = 0;
        while (unit_ < plan.units.size() && plan.units[unit_].end <= t)
            ++unit_;
        if (unit_ >= plan.units.size() || plan.units[unit_].start > t)
            return false;
        auto any = false;
        for (auto i = unit_; i < plan.units.size() && plan.units[i].start <= t; ++i)
        {
            const auto& u = plan.units[i];
            if (u.end <= t)
                continue;
            auto w = 1.0f;
            if (! u.attack && t < u.join)
                w = robot::ease ((float) ((t - u.start) / std::max (1.0e-4, u.join - u.start)));
            if (t > u.next && ! u.release)
                w *= 1.0f - robot::ease ((float) ((t - u.next) / std::max (1.0e-4, u.end - u.next)));
            if (w <= 0.0005f)
                continue;
            add (u, t, w, style, out);
            any = true;
        }
        if (! any)
            return false;
        hz = 440.0f * std::exp2 ((pitch (plan, t, style) - 69.0f) / 12.0f);
        return true;
    }

    /** 음높이 (미디 음 번호, 소수). 화면도 이것으로 그린다 */
    float pitch (const Plan& plan, double t, const Style& style)
    {
        if (plan.steps.empty())
            return 60.0f;
        if (step_ >= plan.steps.size() || plan.steps[step_].at > t + 0.2)
            step_ = 0;
        while (step_ + 1 < plan.steps.size() && plan.steps[step_ + 1].at - (double) lead (plan.steps[step_ + 1], style) <= t)
            ++step_;
        const auto& s = plan.steps[step_];
        const auto since = (float) (t - s.at);
        const auto l = lead (s, style);
        auto p = s.pitch;
        if (! s.attack && std::abs (s.pitch - s.from) > 0.01f)
        {
            // 앞 음에서 옮겨 온다: 박에 닿을 때 거의 다 와 있다
            const auto x = (since + l) / std::max (0.004f, style.glide);
            p = s.from + (s.pitch - s.from) * robot::ease (x);
            if (style.turn > 0.0f)
            {
                // 꺾기: 다 온 다음 조금 넘었다가 돌아온다
                const auto y = (since + l - style.glide * 0.7f) / 0.11f;
                if (y > 0.0f && y < 1.0f)
                    p += (s.pitch >= s.from ? 1.0f : -1.0f) * style.turn * std::sin (3.14159265f * y);
            }
        }
        if (s.attack && style.scoop > 0.0f)
            p -= style.scoop * (1.0f - robot::ease ((since + 0.02f) / 0.13f));
        const auto length = (float) (s.end - s.at);
        if (style.vibrato > 0.0f && length > style.vibratoFrom + 0.15f && since > style.vibratoFrom)
        {
            const auto x = since - style.vibratoFrom;
            const auto depth = std::min (1.0f, x / 0.25f) * std::min (1.0f, std::max (0.0f, (length - since) / 0.08f));
            p += style.vibrato * depth * std::sin (dsp::twoPi * style.vibratoRate * x);
        }
        // 사람의 음은 늘 조금 흔들린다 (자리마다 정해져 있어 몇 번 틀어도 같다)
        p += style.sway * (0.6f * wander (t * 1.7) + 0.4f * wander (t * 5.3 + 40.0));
        return p;
    }

private:
    static float lead (const Plan::Step& s, const Style& style) { return s.attack ? 0.0f : std::min (style.glide * 0.6f, (float) (s.end - s.at) * 0.5f); }

    static float wander (double x)
    {
        const auto i = std::floor (x);
        const auto a = wave::recipe::dice ((int) i, 17) * 2.0f - 1.0f, b = wave::recipe::dice ((int) i + 1, 17) * 2.0f - 1.0f;
        return a + (b - a) * robot::ease ((float) (x - i));
    }

    static void add (const Unit& u, double t, float weight, const Style& style, Moment& out)
    {
        const auto place = std::max (0.0f, u.place (t)) / frameSeconds;
        const auto& frames = u.sound->frames;
        const auto last = frames.size() - 1;
        const auto i = std::min (last, (size_t) place);
        const auto x = std::min (1.0f, place - (float) i);
        const auto& a = frames[i];
        const auto& b = frames[std::min (last, i + 1)];
        auto gain = u.gain + (u.velocity - 0.8f) * style.energy * 0.2303f;
        if (u.attack)
            gain += 4.6f * std::min (0.0f, (float) ((t - u.start) / 0.012) - 1.0f);
        if (u.release)
            gain += -5.0f * robot::ease ((float) ((t - (u.end - 0.09)) / 0.09));
        out.add (a, weight * (1.0f - x));
        out.add (b, weight * x);
        out.shape[0] += gain * weight;
    }

    size_t unit_ = 0, step_ = 0;
};

/** 앱에 든 목소리: 음절마다 한 번 만들어 두고 다시 쓴다 */
class RobotVoice final : public Voice
{
public:
    std::shared_ptr<const Sound> find (const Syllable& s, const std::string& before, float) override
    {
        const auto& from = before;
        auto& kept = made_[s.onset + (s.glide ? "y" : "") + (s.round ? "w" : "") + "|" + s.vowel + "|" + from];
        if (kept == nullptr)
            kept = robot::make (s, from);
        return kept;
    }
    std::shared_ptr<const Sound> ending (const std::string& vowel, const std::string& coda, float) override
    {
        if (coda.empty())
            return {};
        auto& kept = made_["end|" + vowel + "|" + coda];
        if (kept == nullptr)
        {
            auto c = robot::close (vowel, coda);
            c->loudness = 0.0f;
            kept = c;
        }
        return kept;
    }

private:
    std::unordered_map<std::string, std::shared_ptr<const Sound>> made_;
};

} // namespace pd::voice
