#pragma once

#include "Dsp.h"
#include <memory>

namespace pd::sounds
{

/** 합성 소리의 손잡이. 파형: 0 톱니 · 1 네모 · 2 세모 · 3 사인 · 4 풍부한 톱니(두 옥타브) · 5 목소리 · 6 종 · 7 오르간 */
struct SynthPlay
{
    float wave1 = 0, wave2 = 0, level1 = 1, level2 = 0, semis2 = 0, cents2 = 0, sub = 0, noise = 0;
    float unison = 1, detune = 12, spread = 0.6f;             // 겹 수 · 겹 사이 (센트) · 좌우 폭
    float width = 0.5f, sweep = 0, sweepRate = 0.4f;          // 네모의 폭과 흔들림
    float fm = 0, fmRatio = 1, fmDecay = 0.6f, fmHold = 0;    // 둘째가 첫째를 흔드는 깊이, 줄어드는 시간, 남는 깊이
    float cutoff = 18000, reso = 0.1f, filterType = 0;        // 0 저역 24 · 1 저역 12 · 2 대역 · 3 고역
    float envCut = 0, follow = 0.4f, velCut = 0.6f, push = 0; // 옥타브 · 건반 · 세기 · 필터 앞에서 밀기 (dB)
    float fAttack = 0.002f, fDecay = 0.4f, fSustain = 0, fRelease = 0.3f;
    float attack = 0.003f, decay = 0.5f, sustain = 1, release = 0.2f;
    float lfoRate = 5, lfoBeats = 0, lfoCut = 0, lfoPitch = 0, lfoAmp = 0, lfoDelay = 0, lfoShape = 0; // lfoBeats 가 있으면 곡의 박자에 맞춘다. 옥타브 · 센트 · 0…1
    float drop = 0, dropTime = 0.05f;                         // 치는 순간 음이 drop 반음 위에서 내려온다
    float mono = 0, glide = 0, alwaysGlide = 0;
    float drift = 0.25f, velocity = 0.6f, range = 24;         // 음마다 조금씩 다른 정도 · 세기로 커지는 정도 · dB
    float tune = 0, bend = 2, vibrato = 30;                   // 모드 휠 비브라토 (센트)
};

/** 접히지 않는 파형 표: 옥타브마다 배음 수를 줄여 둔다 (한 번 만들어 모두 함께 쓴다) */
class WaveTables
{
public:
    static constexpr int size = 2048, octaves = 11, shapes = 8;
    static const WaveTables& get()
    {
        static const auto t = std::make_unique<WaveTables>();
        return *t;
    }
    /** 이 빠르기(한 표본에 도는 바퀴 수)에 맞는 표 */
    const float* table (int shape, float step) const
    {
        // 배음이 나이퀴스트를 넘지 않는 가장 풍부한 표
        int o = 0;
        for (auto s = step * 1100.0f; s > 0.52f && o < octaves - 1; s *= 0.5f)
            ++o;
        return data[(size_t) std::clamp (shape, 0, shapes - 1)][(size_t) o].data();
    }
    static float read (const float* t, float phase) noexcept
    {
        const auto x = phase * (float) size;
        const auto i = (int) x;
        const auto f = x - (float) i;
        return t[i] + (t[i + 1] - t[i]) * f;
    }

    WaveTables()
    {
        for (int s = 0; s < shapes; ++s)
        {
            float peak = 0.0f;
            for (int o = 0; o < octaves; ++o)
            {
                auto& t = data[(size_t) s][(size_t) o];
                t.assign (size + 1, 0.0f);
                const auto most = std::max (1, 1100 >> o);
                for (int h = 1; h <= std::min (most, size / 2 - 1); ++h)
                {
                    const auto a = amplitude (s, h);
                    if (a == 0.0f)
                        continue;
                    // 끝 배음을 부드럽게 줄여 울퉁불퉁하지 않게
                    const auto soft = std::cos (dsp::pi * 0.5f * (float) h / (float) (most + 1));
                    const auto w = dsp::twoPi * (float) h / (float) size;
                    const auto g = a * (0.35f + 0.65f * soft);
                    // 회전으로 셈한다 (sin 을 매번 부르지 않는다)
                    double c = 1.0, q = 0.0;
                    const double dc = std::cos ((double) w), dq = std::sin ((double) w);
                    for (int i = 0; i < size; ++i)
                    {
                        t[(size_t) i] += g * (float) q;
                        const auto nc = c * dc - q * dq;
                        q = q * dc + c * dq;
                        c = nc;
                    }
                }
                t[size] = t[0];
                for (auto x : t)
                    peak = std::max (peak, o == 0 ? std::abs (x) : 0.0f);
            }
            for (auto& t : data[(size_t) s])
                for (auto& x : t)
                    x /= peak;
        }
    }

private:
    static float amplitude (int shape, int h)
    {
        const auto n = (float) h;
        const auto bump = [n] (float at, float width) { const auto d = std::log2 (n / at) / width; return std::exp (-d * d); };
        switch (shape)
        {
            case 0: return 1.0f / n;
            case 1: return h % 2 == 1 ? 1.0f / n : 0.0f;
            case 2: return h % 2 == 1 ? ((h / 2) % 2 == 0 ? 1.0f : -1.0f) / (n * n) : 0.0f;
            case 3: return h == 1 ? 1.0f : 0.0f;
            case 4: return 1.0f / n + (h % 2 == 0 ? 0.8f / n : 0.0f);
            case 5: return (0.25f / n + 0.9f * bump (3.0f, 0.35f) + 0.55f * bump (7.0f, 0.3f) + 0.22f * bump (15.0f, 0.25f)) * (h > 40 ? 0.0f : 0.6f);
            case 6: return h == 1 ? 1.0f : h == 4 ? 0.42f : h == 7 ? 0.2f : h == 11 ? 0.12f : h == 16 ? 0.06f : 0.0f;
            case 7: return h == 1 ? 1.0f : h == 2 ? 0.9f : h == 3 ? 0.55f : h == 4 ? 0.6f : h == 6 ? 0.3f : h == 8 ? 0.35f : 0.0f;
            default: return 0.0f;
        }
    }
    std::array<std::array<std::vector<float>, octaves>, shapes> data;
};

/** 아날로그 닮은 합성기: 오실레이터 둘(겹치기 · FM) + 서브 + 노이즈 → 필터 → 크기 */
class Synth
{
public:
    static constexpr int maxVoices = 24, maxUnison = 9;

    void prepare (double rate)
    {
        rate_ = (float) rate;
        tables_ = &WaveTables::get();
        allOff();
    }
    void allOff()
    {
        for (auto& v : voices_)
            v = {};
        bend_ = bendGoal_ = mod_ = 0.0f;
        sustain_ = false;
        last_ = -1.0f;
        held_.clear();
        held_.reserve (128);
    }

    void noteOn (int note, float velocity, const SynthPlay& p)
    {
        const auto mono = p.mono > 0.5f;
        Voice* v = nullptr;
        bool tied = false;
        if (mono)
        {
            held_.erase (std::remove (held_.begin(), held_.end(), note), held_.end());
            held_.push_back (note);
            for (auto& o : voices_)
                if (o.on && ! o.dying)
                {
                    tied = o.gate; // 앞 음을 누른 채 치면 봉투를 다시 시작하지 않고 음만 옮긴다
                    v = &o;
                }
        }
        else
            for (auto& o : voices_)
                if (o.on && o.note == note && ! o.dying)
                    kill (o, 0.012f);
        if (v == nullptr)
            v = &freeVoice();
        const auto fresh = ! v->on;
        const auto from = last_ >= 0.0f && p.glide > 0.001f && (tied || p.alwaysGlide > 0.5f) ? (v->on ? v->pitch + v->slide : last_) : (float) note;
        if (fresh)
        {
            *v = {};
            for (int u = 0; u < maxUnison; ++u)
            {
                v->phase1[u] = dice_.unit();
                v->phase2[u] = dice_.unit();
            }
            if (p.unison < 1.5f) // 한 겹이면 늘 같은 자리에서 시작한다 (베이스의 첫 타격이 고르게)
                v->phase1[0] = v->phase2[0] = 0.0f;
            v->phaseS = 0.0f;
            v->wobble = dice_.bi();
        }
        v->on = v->gate = true;
        v->pedalled = false;
        v->note = note;
        v->pitch = (float) note;
        v->slide = from - (float) note;
        v->velocity = velocity;
        v->order = ++clock_;
        if (! tied)
        {
            v->stage = v->fStage = 0;
            v->age = 0;
            if (! fresh && ! mono)
                v->amp = 0.0f;
            v->mod = 1.0f;
            v->drop = p.drop;
            v->gain = dsp::lin (p.range * p.velocity * (velocity - 1.0f));
        }
        last_ = (float) note;
    }

    void noteOff (int note, const SynthPlay& p)
    {
        if (p.mono > 0.5f)
        {
            held_.erase (std::remove (held_.begin(), held_.end(), note), held_.end());
            for (auto& v : voices_)
                if (v.on && v.gate && v.note == note && ! v.dying)
                {
                    if (! held_.empty()) // 아직 누르고 있는 앞 음으로 돌아간다
                    {
                        const auto back = held_.back();
                        v.slide = p.glide > 0.001f ? v.pitch + v.slide - (float) back : 0.0f;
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
    void setBend (float b) { bendGoal_ = b; }
    void setMod (float m) { mod_ = m; }
    int sounding() const
    {
        int n = 0;
        for (const auto& v : voices_)
            n += v.on ? 1 : 0;
        return n;
    }

    void render (float* left, float* right, int n, const SynthPlay& p, float bpm)
    {
        const auto lfo = p.lfoBeats > 0.01f ? bpm / 60.0f / p.lfoBeats : p.lfoRate;
        for (int at = 0; at < n; at += chunk)
        {
            const auto m = std::min (chunk, n - at);
            bend_ += (bendGoal_ - bend_) * 0.3f;
            sweep_.rate (p.sweepRate, rate_);
            sweep_.advance (m);
            for (auto& v : voices_)
                if (v.on)
                    render (v, left + at, right + at, m, p, lfo);
        }
    }

private:
    static constexpr int chunk = 32;

    struct Voice
    {
        bool on = false, gate = false, pedalled = false, dying = false;
        int note = 60, stage = 0, fStage = 0;
        std::uint32_t order = 0;
        std::int64_t age = 0;
        float pitch = 60, slide = 0, velocity = 1, gain = 1, wobble = 0, drop = 0, mod = 1;
        float amp = 0, cut = 0, last = 0, killMul = 1, killed = 1;
        float phase1[maxUnison] {}, phase2[maxUnison] {}, phaseS = 0;
        float ladder[2][4] {};
        dsp::Svf svf;
        dsp::Wave lfo;
        float phaseSub = 0;
    };

    void lift (Voice& v) { v.gate = v.pedalled = false; v.stage = v.fStage = 3; }
    void kill (Voice& v, float seconds)
    {
        v.dying = true;
        v.gate = false;
        v.killMul = std::exp (-6.9f * (float) chunk / (seconds * rate_));
    }
    Voice& freeVoice()
    {
        Voice* best = &voices_[0];
        float least = 1.0e9f;
        for (auto& v : voices_)
        {
            if (! v.on)
                return v;
            const auto score = v.last * (v.gate ? 1.0f : 0.1f) * (v.dying ? 0.05f : 1.0f) + (float) (v.order & 0xffff) * 1.0e-8f;
            if (score < least)
            {
                least = score;
                best = &v;
            }
        }
        *best = {};
        return *best;
    }

    /** 봉투 한 걸음: 0 오르기 · 1 내리기 · 2 머물기 · 3 사라지기 */
    static void envelope (int& stage, float& level, float a, float d, float s, float r, float seconds)
    {
        switch (stage)
        {
            case 0:
                level += seconds / std::max (0.0005f, a);
                if (level >= 1.0f) { level = 1.0f; stage = 1; }
                break;
            case 1:
                level = s + (level - s) * std::exp (-4.0f * seconds / std::max (0.002f, d));
                break;
            case 3:
                level *= std::exp (-5.5f * seconds / std::max (0.003f, r));
                break;
            default: break;
        }
    }

    void render (Voice& v, float* left, float* right, int n, const SynthPlay& p, float lfoRate)
    {
        const auto seconds = (float) n / rate_;
        envelope (v.stage, v.amp, p.attack, p.decay, p.sustain, p.release, seconds);
        envelope (v.fStage, v.cut, p.fAttack, p.fDecay, p.fSustain, p.fRelease, seconds);
        if (v.dying)
            v.killed *= v.killMul;

        // 흔들림
        v.lfo.rate (lfoRate, rate_);
        v.lfo.advance (n);
        const auto fade = p.lfoDelay > 0.01f ? dsp::clamp ((float) v.age / (rate_ * p.lfoDelay), 0.0f, 1.0f) : 1.0f;
        const auto wave = (p.lfoShape < 0.5f ? v.lfo.sine() : p.lfoShape < 1.5f ? v.lfo.triangle() : p.lfoShape < 2.5f ? (v.lfo.p < 0.5f ? 1.0f : -1.0f) : 1.0f - 2.0f * v.lfo.p) * fade;

        // 음높이
        if (std::abs (v.slide) > 1.0e-3f && p.glide > 0.001f)
            v.slide *= std::exp (-5.0f * seconds / p.glide);
        else
            v.slide = 0.0f;
        v.drop *= std::exp (-4.0f * seconds / std::max (0.002f, p.dropTime));
        v.wobble += (dice_.bi() - v.wobble) * 0.002f;
        const auto cents = p.lfoPitch * wave + mod_ * p.vibrato * v.lfo.sine() + v.wobble * p.drift * 6.0f;
        const auto pitch = v.pitch + v.slide + v.drop + p.tune + bend_ * p.bend + cents * 0.01f;
        const auto hz = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f);
        const auto step = std::min (0.45f, hz / rate_);
        const auto step2 = std::min (0.45f, step * std::exp2 ((p.semis2 + p.cents2 * 0.01f) / 12.0f));

        // FM: 사인 하나가 첫 오실레이터의 위상을 흔든다
        v.mod *= std::exp (-4.0f * seconds / std::max (0.01f, p.fmDecay));
        const auto index = p.fm * (p.fmHold + (1.0f - p.fmHold) * v.mod) * (0.35f + 0.65f * v.velocity) * 0.159155f;

        const auto count = std::clamp ((int) std::lround (p.unison), 1, maxUnison);
        const auto norm = 1.0f / std::sqrt ((float) count);
        const auto wave1 = (int) p.wave1, wave2 = (int) p.wave2;
        float outL[chunk] {}, outR[chunk] {};
        const auto pw = dsp::clamp (p.width + 0.42f * p.sweep * sweep_.triangle(), 0.06f, 0.94f);

        for (int u = 0; u < count; ++u)
        {
            const auto place = count == 1 ? 0.0f : 2.0f * (float) u / (float) (count - 1) - 1.0f;
            const auto off = std::exp2 (place * p.detune / 1200.0f + (count > 2 ? 0.13f * p.detune / 1200.0f * std::sin (2.4f * (float) u) : 0.0f));
            const auto angle = (place * p.spread * (u % 2 == 0 ? 1.0f : -1.0f) + 1.0f) * dsp::pi * 0.25f;
            const auto gl = std::cos (angle) * 1.41421356f * norm, gr = std::sin (angle) * 1.41421356f * norm;
            const auto s1 = step * off, s2 = step2 * off;
            const auto* t1 = tables_->table (wave1 == 1 ? 0 : wave1, s1);
            const auto* t2 = tables_->table (wave2 == 1 ? 0 : wave2, s2);
            const auto* sine = tables_->table (3, s1);
            auto a = v.phase1[u], b = v.phase2[u];
            auto fmPhase = v.phaseS;
            for (int i = 0; i < n; ++i)
            {
                float x = 0.0f;
                if (p.level1 > 0.001f)
                {
                    auto q = a;
                    if (index > 0.0002f)
                    {
                        q += index * WaveTables::read (sine, fmPhase);
                        q -= std::floor (q);
                        fmPhase += s1 * p.fmRatio;
                        fmPhase -= (float) (int) fmPhase;
                    }
                    x += p.level1 * (wave1 == 1 ? pulse (t1, q, pw) : WaveTables::read (t1, q));
                }
                if (p.level2 > 0.001f)
                    x += p.level2 * (wave2 == 1 ? pulse (t2, b, pw) : WaveTables::read (t2, b));
                outL[i] += x * gl;
                outR[i] += x * gr;
                a += s1;
                a -= (float) (int) a;
                b += s2;
                b -= (float) (int) b;
            }
            v.phase1[u] = a;
            v.phase2[u] = b;
            if (u == count - 1 && index > 0.0002f)
                v.phaseS = fmPhase;
        }
        if (p.sub > 0.001f)
        {
            const auto* sine = tables_->table (3, step);
            for (int i = 0; i < n; ++i)
            {
                v.phaseSub += step * 0.5f;
                v.phaseSub -= (float) (int) v.phaseSub;
                const auto x = p.sub * WaveTables::read (sine, v.phaseSub);
                outL[i] += x;
                outR[i] += x;
            }
        }
        if (p.noise > 0.001f)
            for (int i = 0; i < n; ++i)
            {
                outL[i] += p.noise * 0.5f * dice_.bi();
                outR[i] += p.noise * 0.5f * dice_.bi();
            }

        // 필터
        const auto octaves = p.envCut * v.cut + p.lfoCut * wave + p.follow * (pitch - 60.0f) / 12.0f + p.velCut * 2.5f * (v.velocity - 1.0f);
        const auto fc = dsp::clamp (p.cutoff * std::exp2 (octaves), 25.0f, std::min (20000.0f, rate_ * 0.45f));
        const auto push = dsp::lin (p.push), pull = 1.0f / std::pow (push, 0.7f);
        if (p.filterType < 0.5f)
        {
            // 네 단 사다리 (되먹임을 그 자리에서 푼다)
            const auto g = std::tan (dsp::pi * fc / rate_), G = g / (1.0f + g), k = 3.95f * p.reso;
            const auto G4 = G * G * G * G;
            const auto makeup = 1.0f + 0.55f * k * 0.5f;
            for (int c = 0; c < 2; ++c)
            {
                auto* x = c == 0 ? outL : outR;
                auto* z = v.ladder[c];
                for (int i = 0; i < n; ++i)
                {
                    const auto S = (G * G * G * z[0] + G * G * z[1] + G * z[2] + z[3]) / (1.0f + g);
                    auto u = (x[i] * push - k * S) / (1.0f + k * G4);
                    u = dsp::soft (u);
                    for (int s = 0; s < 4; ++s)
                    {
                        const auto d = (u - z[s]) * G;
                        const auto y = d + z[s];
                        z[s] = y + d;
                        u = y;
                    }
                    x[i] = u * pull * makeup;
                }
            }
        }
        else
        {
            v.svf.set (fc, 0.6f + 8.0f * p.reso * p.reso, rate_);
            const auto type = (int) std::lround (p.filterType);
            for (int c = 0; c < 2; ++c)
            {
                auto* x = c == 0 ? outL : outR;
                for (int i = 0; i < n; ++i)
                {
                    const auto in = dsp::soft (x[i] * push) * pull;
                    const auto low = v.svf.low (c, in);
                    x[i] = type == 1 ? low : type == 2 ? v.svf.band * v.svf.k * 1.4f : in - v.svf.k * v.svf.band - low;
                }
            }
        }

        const auto level = v.amp * v.killed * v.gain * (1.0f - p.lfoAmp * 0.5f * (1.0f + wave)) * 0.32f;
        auto g = v.last;
        const auto dg = (level - g) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            g += dg;
            left[i] += outL[i] * g;
            right[i] += outR[i] * g;
        }
        v.last = level;
        v.age += n;
        if ((v.stage == 3 && v.amp < 1.0e-4f) || v.killed < 1.0e-3f || (v.stage == 1 && p.sustain < 1.0e-4f && v.amp < 1.0e-4f))
            v.on = false;
    }

    /** 톱니 두 개를 어긋나게 빼면 폭이 바뀌는 네모가 된다 */
    static float pulse (const float* saw, float phase, float width) noexcept
    {
        auto q = phase + width;
        q -= (float) (int) q;
        return 0.62f * (WaveTables::read (saw, phase) - WaveTables::read (saw, q));
    }

    float rate_ = 48000.0f, bend_ = 0, bendGoal_ = 0, mod_ = 0, last_ = -1.0f;
    bool sustain_ = false;
    std::uint32_t clock_ = 0;
    const WaveTables* tables_ = nullptr;
    std::array<Voice, maxVoices> voices_;
    std::vector<int> held_;
    dsp::Dice dice_;
    dsp::Wave sweep_;
};

} // namespace pd::sounds
