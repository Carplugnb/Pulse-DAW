#pragma once

#include "Effects.h"
#include <atomic>

namespace pd::wave
{

/** 웨이브테이블 신스의 소리: 음마다 오실레이터 둘 · 서브 · 노이즈 → 필터 둘 → 크기, 그 뒤에 함께 쓰는 이펙트. */
class Engine
{
public:
    static constexpr int most = 32;

    void prepare (double rate)
    {
        rate_ = (float) rate;
        for (auto& v : voices_)
        {
            v.filter[0].prepare (rate_);
            v.filter[1].prepare (rate_);
        }
        effects_.prepare (rate);
        reset();
    }
    void reset()
    {
        for (auto& v : voices_)
        {
            v.on = false;
            v.filter[0].wipe();
            v.filter[1].wipe();
        }
        held_.clear();
        held_.reserve (128);
        sustain_ = false;
        bend_ = bendGoal_ = wheel_ = pressure_ = 0.0f;
        last_ = -1.0f;
        dice_ = {}; // 처음부터 다시: 같은 곡은 언제 뽑아도 같은 소리
        for (auto& l : shared_) l.start (dice_);
        effects_.clear();
        quiet_ = 0;
    }
    /** 켜진 목소리도 이펙트의 꼬리도 없어서 쉬는 중인지. 메아리가 다시 나오기까지의 가장 긴 틈(2.5초)보다 오래 조용해야 끝난 것이다 */
    bool resting() const { return quiet_ > (int) (3.0f * rate_); }

    void noteOn (int note, float velocity, const Patch& p)
    {
        const auto mode = (int) p.v[voiceMode];
        Voice* v = nullptr;
        bool tied = false;
        if (mode > 0)
        {
            held_.erase (std::remove (held_.begin(), held_.end(), note), held_.end());
            held_.push_back (note);
            for (auto& o : voices_)
                if (o.on && ! o.dying)
                {
                    tied = o.gate && mode == 2;
                    v = &o;
                }
        }
        else
        {
            for (auto& o : voices_)
                if (o.on && o.note == note && ! o.dying)
                    fade (o);
            v = &freeVoice (std::clamp ((int) std::lround (p.v[voiceCount]), 1, most));
        }
        if (v == nullptr)
            v = &freeVoice (1);

        const auto fresh = ! v->on;
        const auto glides = p.v[glide] > 0.001f && last_ >= 0.0f && (p.v[glideAlways] > 0.5f || (mode > 0 && held_.size() > 1));
        const auto from = glides ? (fresh ? last_ : v->pitch + v->slide) : (float) note;
        if (fresh)
        {
            v->filter[0].wipe();
            v->filter[1].wipe();
            v->last = 0.0f;
            for (auto& e : v->env) e = {};
            v->subPhase = 0;
            std::fill (std::begin (v->mono[0]), std::end (v->mono[0]), 0.0f);
            std::fill (std::begin (v->mono[1]), std::end (v->mono[1]), 0.0f);
            v->crackle = 0.0f;
            v->pink[0] = v->pink[1] = v->brown[0] = v->brown[1] = 0.0f;
            v->tone[0] = v->tone[1] = 0.0f;
        }
        v->on = v->gate = true;
        v->dying = v->pedalled = false;
        v->killed = 1.0f;
        v->note = note;
        v->pitch = (float) note;
        v->slide = from - (float) note;
        v->velocity = velocity;
        v->order = ++clock_;
        if (! tied)
        {
            v->random = dice_.bi();
            v->wobble = dice_.bi();
            for (auto& e : v->env) e.start (! fresh);
            for (int l = 0; l < 4; ++l) v->lfo[l].start (dice_);
            for (int o = 0; o < 2; ++o)
                v->osc[o].start (p.v.data() + o * oscSize, dice_, ! fresh);
            v->pressure = 0.0f;
        }
        last_ = (float) note;
    }

    void noteOff (int note, const Patch& p)
    {
        if ((int) p.v[voiceMode] > 0)
        {
            held_.erase (std::remove (held_.begin(), held_.end(), note), held_.end());
            for (auto& v : voices_)
                if (v.on && v.gate && v.note == note && ! v.dying)
                {
                    if (! held_.empty()) // 아직 누르고 있는 앞 음으로 돌아간다
                    {
                        const auto back = held_.back();
                        v.slide = p.v[glide] > 0.001f ? v.pitch + v.slide - (float) back : 0.0f;
                        v.note = back;
                        v.pitch = last_ = (float) back;
                    }
                    else if (sustain_)
                        v.pedalled = true;
                    else
                        lift (v);
                }
            return;
        }
        for (auto& v : voices_)
            if (v.on && v.gate && v.note == note)
            {
                if (sustain_)
                    v.pedalled = true;
                else
                    lift (v);
            }
    }
    void setSustain (bool down)
    {
        sustain_ = down;
        if (! down)
            for (auto& v : voices_)
                if (v.on && v.pedalled)
                    lift (v);
    }
    void releaseAll()
    {
        sustain_ = false;
        held_.clear();
        for (auto& v : voices_)
            if (v.on)
                lift (v);
    }
    void stopAll()
    {
        releaseAll();
        for (auto& v : voices_)
            if (v.on)
                fade (v);
    }
    void setBend (float b) { bendGoal_ = b; }
    void setWheel (float w) { wheel_ = w; }
    void setPressure (float x) { pressure_ = x; }
    void setNotePressure (int note, float x)
    {
        for (auto& v : voices_)
            if (v.on && v.note == note)
                v.pressure = x;
    }
    int sounding() const
    {
        int n = 0;
        for (const auto& v : voices_)
            n += v.on ? 1 : 0;
        return n;
    }

    /** 화면용: 마지막에 친 음의 움직이는 값들 */
    struct Shown
    {
        std::atomic<float> source[numSources] {}, position[2] {}, cut[2] {}, peak { 0.0f };
        std::atomic<int> voices { 0 };
    } shown;

    /** offset: 이 덩어리가 p.beat 자리에서 몇 표본 뒤인지 */
    void render (float* left, float* right, int n, const Patch& p, int offset = 0)
    {
        std::fill (left, left + n, 0.0f);
        std::fill (right, right + n, 0.0f);
        for (int at = 0; at < n; at += chunk)
        {
            const auto m = std::min (chunk, n - at);
            const auto seconds = (float) m / rate_;
            bend_ += (bendGoal_ - bend_) * std::min (1.0f, seconds * 260.0f);
            // 모두 함께 쓰는 LFO (계속 돌기 · 이펙트용)
            float global[numSources] {};
            for (int l = 0; l < 4; ++l)
            {
                const auto* q = p.v.data() + l1Rate + l * lfoSize;
                if (p.beat >= 0.0 && (int) q[1] > 0)
                    shared_[l].follow (p.beat + (double) (offset + at) / rate_ * p.bpm / 60.0, (int) q[1], l);
                global[lfo1 + l] = shared_[l].step (q, seconds, p.bpm, p.drawn[l], dice_);
            }
            global[wheel] = wheel_;
            global[pressure] = pressure_;
            for (int i = 0; i < 4; ++i)
                global[macroA + i] = p.v[(size_t) (macro1 + i)];
            Voice* newest = nullptr;
            for (auto& v : voices_)
                if (v.on)
                {
                    render (v, left + at, right + at, m, p, global, seconds);
                    if (newest == nullptr || v.order > newest->order)
                        newest = &v;
                }
            // 이펙트
            if (newest != nullptr)
                quiet_ = 0;
            else if (resting())
            {
                shown.voices.store (0, std::memory_order_relaxed);
                continue;
            }
            effect_ = p.v;
            for (int k = 0; k < p.numLinks; ++k)
            {
                const auto& link = p.links[(size_t) k];
                if (isGlobal (link.target) && link.source != off && (link.source >= lfo1 && link.source <= lfo4 ? true : link.source == wheel || link.source == pressure || link.source >= macroA))
                    effect_[(size_t) link.target] = moved (p.range[(size_t) link.target], effect_[(size_t) link.target], link.amount * global[link.source]);
            }
            effects_.process (left + at, right + at, m, effect_, p.bpm);
            if (newest == nullptr)
            {
                auto peak = 0.0f;
                for (int i = at; i < at + m; ++i)
                    peak = std::max (peak, std::max (std::abs (left[i]), std::abs (right[i])));
                quiet_ = peak < 1.0e-6f ? quiet_ + m : 0;
            }
            else
            {
                for (int s = 0; s < numSources; ++s)
                    shown.source[s].store (newest->source[s], std::memory_order_relaxed);
                for (int o = 0; o < 2; ++o)
                {
                    shown.position[o].store (newest->shownPosition[o], std::memory_order_relaxed);
                    shown.cut[o].store (newest->shownCut[o], std::memory_order_relaxed);
                }
            }
            shown.voices.store (sounding(), std::memory_order_relaxed);
        }
    }

private:
    struct Voice
    {
        bool on = false, gate = false, pedalled = false, dying = false;
        int note = 60;
        std::uint32_t order = 0, subPhase = 0;
        float pitch = 60, slide = 0, velocity = 1, random = 0, wobble = 0, pressure = 0, last = 0, killed = 1;
        Envelope env[3];
        Lfo lfo[4];
        Oscillator osc[2];
        Filter filter[2];
        float mono[2][chunk + 4] {}; // 네 표본씩 읽으므로 조금 더
        float pink[2] {}, brown[2] {}, tone[2] {}, crackle = 0, stepHeld[2] {}, stepCount = 0;
        float source[numSources] {}, shownPosition[2] {}, shownCut[2] {};
    };

    void lift (Voice& v) { v.gate = v.pedalled = false; for (auto& e : v.env) e.let(); }
    void fade (Voice& v) { v.dying = true; v.gate = false; }
    Voice& freeVoice (int allowed)
    {
        int busy = 0;
        Voice *best = nullptr, *empty = nullptr;
        float least = 1.0e9f;
        for (auto& v : voices_)
        {
            if (! v.on)
            {
                if (empty == nullptr) empty = &v;
                continue;
            }
            if (! v.dying) ++busy;
            const auto score = v.last * (v.gate ? 1.0f : 0.1f) * (v.dying ? 0.02f : 1.0f) + (float) (v.order & 0xffff) * 1.0e-7f;
            if (score < least)
            {
                least = score;
                best = &v;
            }
        }
        // 정해 둔 수를 넘으면 가장 작은 소리를 빠르게 지운다
        if (busy >= allowed && best != nullptr && empty != nullptr)
        {
            Voice* oldest = nullptr;
            float low = 1.0e9f;
            for (auto& v : voices_)
                if (v.on && ! v.dying)
                {
                    const auto score = v.last * (v.gate ? 1.0f : 0.1f) + (float) (v.order & 0xffff) * 1.0e-7f;
                    if (score < low) { low = score; oldest = &v; }
                }
            if (oldest != nullptr)
                fade (*oldest);
        }
        if (empty != nullptr)
            return *empty;
        best->on = false;
        return *best;
    }

    void render (Voice& v, float* left, float* right, int n, const Patch& p, const float* global, float seconds)
    {
        // 1) 움직이는 것들의 지금 값 (한 묶음 앞의 값으로 자기 자신도 움직일 수 있다)
        auto& s = v.source;
        s[off] = 0.0f;
        s[velocitySource] = v.velocity;
        s[keySource] = dsp::clamp ((v.pitch + v.slide - 60.0f) / 48.0f, -1.0f, 1.0f);
        s[wheel] = global[wheel];
        s[pressure] = std::max (global[pressure], v.pressure);
        s[randomSource] = v.random;
        for (int i = 0; i < 4; ++i)
            s[macroA + i] = global[macroA + i];

        auto& m = work_;
        m = p.v;
        const auto apply = [&] (bool early)
        {
            for (int k = 0; k < p.numLinks; ++k)
            {
                const auto& link = p.links[(size_t) k];
                const auto t = link.target;
                if (link.source == off || isGlobal (t) || (t >= e1A && t < macro1) != early)
                    continue;
                m[(size_t) t] = moved (p.range[(size_t) t], m[(size_t) t], link.amount * s[link.source]);
            }
        };
        apply (true); // 엔벨로프 · LFO 의 손잡이부터
        for (int l = 0; l < 4; ++l)
        {
            const auto* q = m.data() + l1Rate + l * lfoSize;
            s[lfo1 + l] = (int) q[3] == 1 ? global[lfo1 + l] : v.lfo[l].step (q, seconds, p.bpm, p.drawn[l], dice_);
        }
        for (int e = 0; e < 3; ++e)
            s[env1 + e] = v.env[e].next (m.data() + e1A + e * envSize, seconds);
        apply (false);

        // 2) 음높이
        if (std::abs (v.slide) > 1.0e-3f && m[glide] > 0.001f)
            v.slide *= std::exp (-5.0f * seconds / m[glide]);
        else
            v.slide = 0.0f;
        v.wobble += (dice_.bi() - v.wobble) * 0.0025f;
        const auto pitch = v.pitch + v.slide + m[tune] + bend_ * m[bendRange] + 0.16f * m[drift] * v.wobble;

        float in[4][2][chunk] {}; // 필터 1 · 필터 2 · (안 씀) · 바로
        const auto into = [&] (int route, const float* l, const float* r, float g)
        {
            const auto add = [&] (int bus) { for (int i = 0; i < n; ++i) { in[bus][0][i] += l[i] * g; in[bus][1][i] += r[i] * g; } };
            if (route == toFilter1 || route == toBoth) add (0);
            if (route == toFilter2 || route == toBoth) add (1);
            if (route == direct) add (3);
        };

        // 3) 오실레이터: 다른 쪽을 쓰는 것(FM · 링)을 나중에
        const auto borrows = [&] (int o) { return m[(size_t) (o * oscSize + aWarp)] >= (float) fmWarp; };
        const auto firstOsc = borrows (0) && ! borrows (1) ? 1 : 0;
        for (int turn = 0; turn < 2; ++turn)
        {
            const auto o = turn == 0 ? firstOsc : 1 - firstOsc;
            const auto* q = m.data() + o * oscSize;
            const auto lent = borrows (1 - o);
            if ((q[aOn] < 0.5f && ! lent) || p.table[o] == nullptr)
            {
                std::fill (std::begin (v.mono[o]), std::end (v.mono[o]), 0.0f);
                continue;
            }
            const auto hz = 440.0f * std::exp2 ((pitch + q[aSemi] + q[aFine] * 0.01f - 69.0f) / 12.0f);
            float l[chunk] {}, r[chunk] {};
            v.osc[o].render (*p.table[o], q, hz, rate_, borrows (o) ? v.mono[1 - o] : nullptr, l, r, v.mono[o], n);
            if (q[aOn] > 0.5f)
                into ((int) q[aRoute], l, r, 1.0f);
            v.shownPosition[o] = q[aPos];
        }
        if (m[subLevel] > 0.001f && p.basic != nullptr)
        {
            static constexpr int frames[4] = { 0, 5, 10, 15 }; // 사인 · 세모 · 톱니 · 네모 ("basic" 표의 장)
            const auto hz = 440.0f * std::exp2 ((pitch + 12.0f * std::round (m[subOctave]) - 69.0f) / 12.0f);
            const auto step = std::min (0.45f, hz / rate_);
            const auto lvl = Table::levelFor (step);
            const auto* t = p.basic->at (frames[std::clamp ((int) m[subShape], 0, 3)], lvl);
            const auto shift = p.basic->size[(size_t) lvl] == 2048 ? 21 : 22;
            const auto scale = 1.0f / (float) (1u << shift);
            const auto inc = (std::uint32_t) (step * 4294967296.0f);
            float x[chunk];
            for (int i = 0; i < n; ++i)
            {
                const auto k = v.subPhase >> shift;
                const auto f = (float) (v.subPhase & ((1u << shift) - 1u)) * scale;
                x[i] = t[k] + (t[k + 1] - t[k]) * f;
                v.subPhase += inc;
            }
            into ((int) m[subRoute], x, x, m[subLevel] * m[subLevel] * 1.3f);
        }
        if (m[noiseLevel] > 0.001f)
        {
            float l[chunk], r[chunk];
            noise (v, l, r, n, (int) m[noiseKind], m[noiseTone], pitch);
            into ((int) m[noiseRoute], l, r, m[noiseLevel] * m[noiseLevel]);
        }

        // 4) 필터
        float hz[2];
        for (int f = 0; f < 2; ++f)
        {
            const auto* q = m.data() + f1Kind + f * filterSize;
            hz[f] = q[1] * std::exp2 (q[4] * (pitch - 60.0f) / 12.0f);
            v.shownCut[f] = hz[f];
        }
        const auto* q1 = m.data() + f1Kind;
        const auto* q2 = m.data() + f2Kind;
        v.filter[0].process (in[0][0], in[0][1], n, (int) q1[0], hz[0], q1[2], q1[3], q1[5]);
        const auto serial = m[filterOrder] < 0.5f;
        if (serial)
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    in[1][c][i] += in[0][c][i];
                    in[0][c][i] = 0.0f;
                }
        v.filter[1].process (in[1][0], in[1][1], n, (int) q2[0], hz[1], q2[2], q2[3], q2[5]);

        // 5) 크기
        if (v.dying)
        {
            v.killed -= seconds / 0.006f;
            if (v.killed <= 0.0f)
                v.on = false;
        }
        const auto touch = 1.0f - m[velocity] * (1.0f - v.velocity);
        const auto level = s[env1] * std::max (0.0f, v.killed) * touch * touch * 0.34f;
        const auto dg = (level - v.last) / (float) n;
        int i = 0;
        for (; i + 4 <= n; i += 4)
        {
            const auto g = v.last + dg * (dsp::F4 { 1, 2, 3, 4 } + (float) i);
            dsp::store (left + i, dsp::load (left + i) + (dsp::load (in[0][0] + i) + dsp::load (in[1][0] + i) + dsp::load (in[3][0] + i)) * g);
            dsp::store (right + i, dsp::load (right + i) + (dsp::load (in[0][1] + i) + dsp::load (in[1][1] + i) + dsp::load (in[3][1] + i)) * g);
        }
        for (; i < n; ++i)
        {
            const auto g = v.last + dg * (float) (i + 1);
            left[i] += (in[0][0][i] + in[1][0][i] + in[3][0][i]) * g;
            right[i] += (in[0][1][i] + in[1][1][i] + in[3][1][i]) * g;
        }
        v.last = level;
        if (v.env[0].stage == Envelope::done)
            v.on = false;
    }

    void noise (Voice& v, float* l, float* r, int n, int kind, float tone, float pitch)
    {
        const auto a = 1.0f - std::exp (-dsp::twoPi * std::min (rate_ * 0.45f, 200.0f * std::pow (100.0f, tone)) / rate_);
        for (int i = 0; i < n; ++i)
        {
            float x[2] = { dice_.bi(), dice_.bi() };
            for (int c = 0; c < 2; ++c)
            {
                switch (kind)
                {
                    case 1: v.pink[c] += 0.045f * (x[c] - v.pink[c]); x[c] = x[c] * 0.22f + v.pink[c] * 3.0f; break;
                    case 2: v.brown[c] += 0.012f * (x[c] - v.brown[c]); x[c] = v.brown[c] * 9.0f; break;
                    case 3:
                        if (c == 0 && dice_.unit() < 0.0007f) v.crackle = dice_.bi() * 2.6f;
                        x[c] = x[c] * 0.03f + v.crackle;
                        if (c == 1) v.crackle *= 0.62f;
                        break;
                    case 4: v.pink[c] += 0.35f * (x[c] - v.pink[c]); v.brown[c] += 0.08f * (v.pink[c] - v.brown[c]); x[c] = (v.pink[c] - v.brown[c]) * 1.5f; break;
                    case 5:
                        if (c == 0) v.stepCount += 440.0f * std::exp2 ((pitch - 45.0f) / 12.0f) / rate_;
                        if (v.stepCount >= 1.0f) { v.stepHeld[c] = x[c]; if (c == 1) v.stepCount -= std::floor (v.stepCount); }
                        x[c] = v.stepHeld[c] * 0.8f;
                        break;
                    default: break;
                }
                v.tone[c] += a * (x[c] - v.tone[c]);
            }
            l[i] = v.tone[0];
            r[i] = v.tone[1];
        }
    }

    float rate_ = 48000.0f, bend_ = 0, bendGoal_ = 0, wheel_ = 0, pressure_ = 0, last_ = -1.0f;
    bool sustain_ = false;
    std::uint32_t clock_ = 0;
    std::array<Voice, most> voices_;
    Lfo shared_[4];
    std::vector<int> held_;
    std::array<float, numParams> work_ {}, effect_ {};
    dsp::Dice dice_;
    Effects effects_;
    int quiet_ = 0; // 켜진 목소리 없이 조용한 지 (표본)
};

} // namespace pd::wave
