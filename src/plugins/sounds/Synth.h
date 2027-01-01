#pragma once

#include "Dsp.h"
#include "Fft.h"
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
        std::vector<std::complex<float>> bins;
        for (int s = 0; s < shapes; ++s)
        {
            float peak = 0.0f;
            for (int o = 0; o < octaves; ++o)
            {
                auto& t = data[(size_t) s][(size_t) o];
                t.assign (size + 1, 0.0f);
                const auto most = std::max (1, 1100 >> o);
                bins.assign (size, {});
                for (int h = 1; h <= std::min (most, size / 2 - 1); ++h)
                {
                    // 끝 배음을 부드럽게 줄여 울퉁불퉁하지 않게
                    const auto soft = std::cos (dsp::pi * 0.5f * (float) h / (float) (most + 1));
                    bins[(size_t) h] = { 0.0f, -amplitude (s, h) * (0.35f + 0.65f * soft) }; // 사인
                }
                // 한 번에 되돌린다 (배음을 하나씩 더하면 갤럭시 S24 에서 0.14초: 신스를 처음 넣을 때 화면이 굳었다)
                wave::fft (bins, true);
                for (int i = 0; i < size; ++i)
                    t[(size_t) i] = bins[(size_t) i].real();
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
        dice_ = {};
        sweep_.restart();
        clock_ = 0;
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
        if (sounding() > 0)
            settle (p);
        for (int at = 0; at < n; at += chunk)
        {
            const auto m = std::min (chunk, n - at);
            bend_ += (bendGoal_ - bend_) * 0.3f;
            sweep_.rate (p.sweepRate, rate_);
            sweep_.advance (m);
            if (shared_.length != m)
                pace (m, p);
            // 목소리마다 파형을 먼저 다 만들어 두고, 필터는 네 줄씩 함께, 그다음에 더한다
            int ready = 0;
            for (auto& v : voices_)
                if (v.on)
                    oscillate (v, rendered_[(size_t) ready++], m, p, lfo);
            if (shared_.count == 1)
                together (ready, m, p);
            filter (ready, m, p);
            for (int i = 0; i < ready; ++i)
                mix (rendered_[(size_t) i], left + at, right + at, m, p);
        }
    }

private:
    static constexpr int chunk = 32;

    /** 한 묶음(render 한 번) 동안 모든 목소리가 함께 쓰는 값 */
    struct Shared
    {
        int count = 1, length = 0;                                                     // 겹 수 · fall 들을 구한 토막의 길이
        float off[maxUnison] {}, gl[maxUnison] {}, gr[maxUnison] {};                   // 겹마다: 음높이의 배수 · 좌우 크기
        float ratio2 = 1, push = 1, pull = 1;                                          // 둘째 오실레이터 · 필터 앞에서 밀기
        float seconds = 0, glideFall = 0, dropFall = 0, modFall = 0;                   // 토막마다 줄어드는 정도
        float decayFall = 0, releaseFall = 0, fDecayFall = 0, fReleaseFall = 0;
    };
    /** 파형까지 만든 목소리 하나 */
    struct Voice;
    struct Rendered
    {
        Voice* voice = nullptr;
        float wave = 0, cutoff = 1000;
        float step[2] {}, index = 0, width = 0.5f;
        bool wide = false;              // 좌우가 다르다 (아니면 왼쪽만 셈한다)
        alignas (16) float l[chunk], r[chunk];
    };

    void settle (const SynthPlay& p) noexcept
    {
        auto& s = shared_;
        s.length = 0;
        s.count = std::clamp ((int) std::lround (p.unison), 1, maxUnison);
        const auto norm = 1.0f / std::sqrt ((float) s.count);
        for (int u = 0; u < s.count; ++u)
        {
            const auto place = s.count == 1 ? 0.0f : 2.0f * (float) u / (float) (s.count - 1) - 1.0f;
            s.off[u] = std::exp2 (place * p.detune / 1200.0f + (s.count > 2 ? 0.13f * p.detune / 1200.0f * std::sin (2.4f * (float) u) : 0.0f));
            const auto angle = (place * p.spread * (u % 2 == 0 ? 1.0f : -1.0f) + 1.0f) * dsp::pi * 0.25f;
            s.gl[u] = std::cos (angle) * 1.41421356f * norm;
            s.gr[u] = std::sin (angle) * 1.41421356f * norm;
        }
        if (s.count == 1)
            s.gr[0] = s.gl[0]; // 가운데: 좌우가 꼭 같다
        s.ratio2 = std::exp2 ((p.semis2 + p.cents2 * 0.01f) / 12.0f);
        s.push = dsp::lin (p.push);
        s.pull = 1.0f / std::pow (s.push, 0.7f);
    }
    void pace (int n, const SynthPlay& p) noexcept
    {
        auto& s = shared_;
        s.length = n;
        s.seconds = (float) n / rate_;
        s.glideFall = p.glide > 0.001f ? std::exp (-5.0f * s.seconds / p.glide) : 0.0f;
        s.dropFall = std::exp (-4.0f * s.seconds / std::max (0.002f, p.dropTime));
        s.modFall = std::exp (-4.0f * s.seconds / std::max (0.01f, p.fmDecay));
        s.decayFall = std::exp (-4.0f * s.seconds / std::max (0.002f, p.decay));
        s.releaseFall = std::exp (-5.5f * s.seconds / std::max (0.003f, p.release));
        s.fDecayFall = std::exp (-4.0f * s.seconds / std::max (0.002f, p.fDecay));
        s.fReleaseFall = std::exp (-5.5f * s.seconds / std::max (0.003f, p.fRelease));
    }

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
    static void envelope (int& stage, float& level, float a, float s, float seconds, float decayFall, float releaseFall)
    {
        switch (stage)
        {
            case 0:
                level += seconds / std::max (0.0005f, a);
                if (level >= 1.0f) { level = 1.0f; stage = 1; }
                break;
            case 1:
                level = s + (level - s) * decayFall;
                break;
            case 3:
                level *= releaseFall;
                break;
            default: break;
        }
    }

    /** 목소리 하나의 봉투 · 음높이를 한 걸음 옮기고 파형을 만든다 */
    void oscillate (Voice& v, Rendered& out, int n, const SynthPlay& p, float lfoRate)
    {
        const auto& s = shared_;
        envelope (v.stage, v.amp, p.attack, p.sustain, s.seconds, s.decayFall, s.releaseFall);
        envelope (v.fStage, v.cut, p.fAttack, p.fSustain, s.seconds, s.fDecayFall, s.fReleaseFall);
        if (v.dying)
            v.killed *= v.killMul;

        // 흔들림
        v.lfo.rate (lfoRate, rate_);
        v.lfo.advance (n);
        const auto fade = p.lfoDelay > 0.01f ? dsp::clamp ((float) v.age / (rate_ * p.lfoDelay), 0.0f, 1.0f) : 1.0f;
        const auto wave = (p.lfoShape < 0.5f ? v.lfo.sine() : p.lfoShape < 1.5f ? v.lfo.triangle() : p.lfoShape < 2.5f ? (v.lfo.p < 0.5f ? 1.0f : -1.0f) : 1.0f - 2.0f * v.lfo.p) * fade;

        // 음높이
        if (std::abs (v.slide) > 1.0e-3f && p.glide > 0.001f)
            v.slide *= s.glideFall;
        else
            v.slide = 0.0f;
        v.drop *= s.dropFall;
        v.wobble += (dice_.bi() - v.wobble) * 0.002f;
        const auto cents = p.lfoPitch * wave + mod_ * p.vibrato * v.lfo.sine() + v.wobble * p.drift * 6.0f;
        const auto pitch = v.pitch + v.slide + v.drop + p.tune + bend_ * p.bend + cents * 0.01f;
        const auto hz = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f);
        const auto step = std::min (0.45f, hz / rate_);
        const auto step2 = std::min (0.45f, step * s.ratio2);

        // FM: 사인 하나가 첫 오실레이터의 위상을 흔든다
        v.mod *= s.modFall;
        const auto index = p.fm * (p.fmHold + (1.0f - p.fmHold) * v.mod) * (0.35f + 0.65f * v.velocity) * 0.159155f;
        const auto pw = dsp::clamp (p.width + 0.42f * p.sweep * sweep_.triangle(), 0.06f, 0.94f);

        out.voice = &v;
        out.wave = wave;
        out.wide = s.count > 1 || p.noise > 0.001f;
        out.step[0] = step;
        out.step[1] = step2;
        out.index = index;
        out.width = pw;
        if (s.count > 1)
        {
            dsp::F4 left[chunk] {}, right[chunk] {};
            stack (out, 0, p, left, right, n);
            stack (out, 1, p, left, right, n);
            for (int i = 0; i < n; ++i)
                dsp::sums (left[i], right[i], out.l[i], out.r[i]);
        }
        else // 한 겹이면 나중에 다른 목소리들과 함께 (together)
        {
            std::fill (out.l, out.l + n, 0.0f);
            std::fill (out.r, out.r + n, 0.0f);
        }

        if (p.sub > 0.001f)
        {
            const auto* sine = tables_->table (3, step);
            for (int i = 0; i < n; ++i)
            {
                v.phaseSub += step * 0.5f;
                v.phaseSub -= v.phaseSub >= 1.0f ? 1.0f : 0.0f;
                const auto x = p.sub * WaveTables::read (sine, v.phaseSub);
                out.l[i] += x;
                out.r[i] += x;
            }
        }
        if (p.noise > 0.001f)
            for (int i = 0; i < n; ++i)
            {
                out.l[i] += p.noise * 0.5f * dice_.bi();
                out.r[i] += p.noise * 0.5f * dice_.bi();
            }
        const auto octaves = p.envCut * v.cut + p.lfoCut * wave + p.follow * (pitch - 60.0f) / 12.0f + p.velCut * 2.5f * (v.velocity - 1.0f);
        out.cutoff = dsp::clamp (p.cutoff * std::exp2 (octaves), 25.0f, std::min (20000.0f, rate_ * 0.45f));
    }

    static bool quiet (const SynthPlay& p, int which) noexcept { return (which == 0 ? p.level1 : p.level2) <= 0.001f; }
    /** 들리지 않아도 위상은 흐른다 */
    static void drift (float& phase, float step, int n) noexcept
    {
        phase += step * (float) n;
        phase -= (float) (int) phase;
    }

    /** 오실레이터 하나의 겹들을 네 겹씩 */
    void stack (Rendered& out, int which, const SynthPlay& p, dsp::F4* left, dsp::F4* right, int n) noexcept
    {
        const auto& s = shared_;
        auto& v = *out.voice;
        auto* phase = which == 0 ? v.phase1 : v.phase2;
        if (quiet (p, which))
        {
            for (int u = 0; u < s.count; ++u)
                drift (phase[u], out.step[which] * s.off[u], n);
            return;
        }
        const auto level = which == 0 ? p.level1 : p.level2;
        const auto modulated = which == 0 && out.index > 0.0002f;
        auto last = v.phaseS;
        for (int u = 0; u < s.count; u += 4)
        {
            Lanes o;
            const auto some = std::min (4, s.count - u);
            dsp::F4 gl {}, gr {};
            for (int j = 0; j < some; ++j)
            {
                o.set (j, *tables_, (int) (which == 0 ? p.wave1 : p.wave2), phase[u + j], out.step[which] * s.off[u + j], out.width, out.index, v.phaseS);
                gl[j] = level * s.gl[u + j];
                gr[j] = level * s.gr[u + j];
            }
            o.rest (some);
            o.start (p.fmRatio, (int) (which == 0 ? p.wave1 : p.wave2) == 1, modulated, n, [&] (int i, dsp::F4 x)
            {
                left[i] += x * gl;
                right[i] += x * gr;
            });
            for (int j = 0; j < some; ++j)
                phase[u + j] = o.phase[j];
            last = o.fmPhase[some - 1];
        }
        if (modulated)
            v.phaseS = last;
    }

    /** 한 겹짜리 목소리들의 오실레이터를 네 목소리씩 */
    void together (int ready, int n, const SynthPlay& p) noexcept
    {
        for (int at = 0; at < ready; at += 4)
        {
            const auto some = std::min (4, ready - at);
            auto* r = rendered_.data() + at;
            dsp::F4 heard[chunk] {}; // 자리마다 목소리 하나
            for (int which = 0; which < 2; ++which)
            {
                const auto phase = [which] (Rendered& x) -> float& { return which == 0 ? x.voice->phase1[0] : x.voice->phase2[0]; };
                if (quiet (p, which))
                {
                    for (int j = 0; j < some; ++j)
                        drift (phase (r[j]), r[j].step[which], n);
                    continue;
                }
                const auto shape = (int) (which == 0 ? p.wave1 : p.wave2);
                const auto fm = [which] (const Rendered& x) { return which == 0 && x.index > 0.0002f; };
                auto modulated = false;
                Lanes o;
                for (int j = 0; j < some; ++j)
                {
                    o.set (j, *tables_, shape, phase (r[j]), r[j].step[which], r[j].width, fm (r[j]) ? r[j].index : 0.0f, r[j].voice->phaseS);
                    modulated = modulated || fm (r[j]);
                }
                o.rest (some);
                const auto level = (which == 0 ? p.level1 : p.level2) * shared_.gl[0];
                o.start (p.fmRatio, shape == 1, modulated, n, [&heard, level] (int i, dsp::F4 x) { heard[i] += x * level; });
                for (int j = 0; j < some; ++j)
                {
                    phase (r[j]) = o.phase[j];
                    if (fm (r[j]))
                        r[j].voice->phaseS = o.fmPhase[j];
                }
            }
            for (int j = 0; j < some; ++j)
                for (int i = 0; i < n; ++i)
                {
                    r[j].l[i] += heard[i][j];
                    r[j].r[i] += heard[i][j];
                }
        }
    }

    /** 오실레이터 넷을 한꺼번에. 자리마다 위상이 흐르는 셈은 하나씩 할 때와 같다 */
    struct Lanes
    {
        dsp::F4 phase {}, step {}, width {}, index {}, fmPhase {}, fmStep {};
        const float *table[4], *sine[4];

        void set (int j, const WaveTables& t, int shape, float at, float by, float w, float push, float fmAt) noexcept
        {
            phase[j] = at;
            step[j] = by;
            width[j] = w;
            index[j] = push;
            fmPhase[j] = fmAt;
            table[j] = t.table (shape == 1 ? 0 : shape, by);
            sine[j] = t.table (3, by);
        }
        /** 빈자리도 읽기는 하므로 아무 표나 가리키게 */
        void rest (int from) noexcept
        {
            for (int j = from; j < 4; ++j)
            {
                table[j] = table[0];
                sine[j] = sine[0];
            }
        }
        template <typename Sink>
        void start (float ratio, bool pulse, bool modulated, int n, const Sink& sink) noexcept
        {
            fmStep = step * ratio;
            if (pulse)
                modulated ? run<true, true> (n, sink) : run<true, false> (n, sink);
            else
                modulated ? run<false, true> (n, sink) : run<false, false> (n, sink);
        }

    private:
        static dsp::F4 whole (dsp::F4 x) noexcept { return __builtin_convertvector (__builtin_convertvector (x, dsp::I4), dsp::F4); }
        static dsp::F4 wrap (dsp::F4 x) noexcept { return x - dsp::pick (x >= 1.0f, dsp::splat (1.0f), dsp::splat (0.0f)); }
        /** 표 넷에서 한 자리씩, 이웃과 곧게 이어서 */
        static dsp::F4 read (const float* const (&t)[4], dsp::F4 at) noexcept
        {
            using D2 = double __attribute__ ((vector_size (16)));
            const auto x = at * (float) WaveTables::size;
            const auto k = __builtin_convertvector (x, dsp::I4);
            const auto f = x - __builtin_convertvector (k, dsp::F4);
            double pair[4];
            for (int j = 0; j < 4; ++j)
                std::memcpy (&pair[j], t[j] + k[j], 8);
            const auto a = (dsp::F4) D2 { pair[0], pair[1] }, b = (dsp::F4) D2 { pair[2], pair[3] };
            const auto here = __builtin_shufflevector (a, b, 0, 2, 4, 6), next = __builtin_shufflevector (a, b, 1, 3, 5, 7);
            return here + (next - here) * f;
        }
        template <bool Pulse, bool Fm, typename Sink>
        void run (int n, const Sink& sink) noexcept
        {
            auto p = phase, m = fmPhase;
            for (int i = 0; i < n; ++i)
            {
                auto q = p;
                if constexpr (Fm)
                {
                    q += index * read (sine, m);
                    q -= whole (q);                                                  // 0 쪽으로 자르고
                    q += dsp::pick (q < 0.0f, dsp::splat (1.0f), dsp::splat (0.0f)); // 음수면 하나 더한다 (내림과 같다)
                    m += fmStep;
                    m -= whole (m);
                }
                auto x = read (table, q);
                if constexpr (Pulse) // 톱니 두 개를 어긋나게 빼면 폭이 바뀌는 네모가 된다
                    x = 0.62f * (x - read (table, wrap (q + width)));
                sink (i, x);
                p = wrap (p + step);
            }
            phase = p;
            fmPhase = m;
        }
    };

    /** 모든 목소리의 필터. 목소리 · 채널 넷을 한 줄에 */
    void filter (int ready, int n, const SynthPlay& p) noexcept
    {
        struct Job { float* x; float* ladder; dsp::Svf* svf; int channel; float cutoff; };
        Job jobs[2 * maxVoices];
        int count = 0;
        for (int i = 0; i < ready; ++i)
        {
            auto& r = rendered_[(size_t) i];
            for (int c = 0; c < (r.wide ? 2 : 1); ++c)
                jobs[count++] = { c == 0 ? r.l : r.r, r.voice->ladder[c], &r.voice->svf, c, r.cutoff };
        }
        alignas (16) float nothing[chunk];
        const auto& s = shared_;
        const auto ladder = p.filterType < 0.5f;
        const auto q = 0.6f + 8.0f * p.reso * p.reso;
        const auto type = (int) std::lround (p.filterType);
        for (int at = 0; at < count; at += 4)
        {
            const auto some = std::min (4, count - at);
            float* x[4];
            dsp::F4 g;
            for (int j = 0; j < 4; ++j)
            {
                x[j] = j < some ? jobs[at + j].x : nothing;
                g[j] = j == 1 && some > 1 && jobs[at].svf == jobs[at + 1].svf ? g[0] // 한 목소리의 좌우
                       : j < some ? std::tan (dsp::pi * (ladder ? jobs[at + j].cutoff : std::min (jobs[at + j].cutoff, rate_ * 0.47f)) / rate_) : 0.1f;
            }
            if (some < 4)
                std::fill (std::begin (nothing), std::end (nothing), 0.0f);
            if (ladder)
            {
                // 네 단 사다리 (되먹임을 그 자리에서 푼다)
                dsp::F4 z[4] {};
                for (int j = 0; j < some; ++j)
                    for (int k = 0; k < 4; ++k)
                        z[k][j] = jobs[at + j].ladder[k];
                const auto k = 3.95f * p.reso;
                const auto G = g / (1.0f + g), G2 = G * G, G3 = G2 * G, G4 = G3 * G;
                const auto inner = 1.0f / (1.0f + g), outer = 1.0f / (1.0f + k * G4);
                const auto makeup = s.pull * (1.0f + 0.55f * k * 0.5f);
                for (int i = 0; i < n; ++i)
                {
                    const auto S = (G3 * z[0] + G2 * z[1] + G * z[2] + z[3]) * inner;
                    auto u = dsp::soft ((dsp::F4 { x[0][i], x[1][i], x[2][i], x[3][i] } * s.push - k * S) * outer);
                    for (auto& stage : z)
                    {
                        const auto d = (u - stage) * G, y = d + stage;
                        stage = y + d;
                        u = y;
                    }
                    u *= makeup;
                    for (int j = 0; j < 4; ++j)
                        x[j][i] = u[j];
                }
                for (int j = 0; j < some; ++j)
                    for (int l = 0; l < 4; ++l)
                        jobs[at + j].ladder[l] = z[l][j];
            }
            else
            {
                dsp::F4 z1 {}, z2 {};
                for (int j = 0; j < some; ++j)
                {
                    z1[j] = jobs[at + j].svf->ic1[jobs[at + j].channel];
                    z2[j] = jobs[at + j].svf->ic2[jobs[at + j].channel];
                }
                const auto k = 1.0f / q;
                const auto a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
                for (int i = 0; i < n; ++i)
                {
                    const auto in = dsp::soft (dsp::F4 { x[0][i], x[1][i], x[2][i], x[3][i] } * s.push) * s.pull;
                    const auto v3 = in - z2, v1 = a1 * z1 + a2 * v3, v2 = z2 + a2 * z1 + a3 * v3;
                    z1 = 2.0f * v1 - z1;
                    z2 = 2.0f * v2 - z2;
                    const auto y = type == 1 ? v2 : type == 2 ? v1 * k * 1.4f : in - k * v1 - v2;
                    for (int j = 0; j < 4; ++j)
                        x[j][i] = y[j];
                }
                for (int j = 0; j < some; ++j)
                {
                    jobs[at + j].svf->ic1[jobs[at + j].channel] = z1[j];
                    jobs[at + j].svf->ic2[jobs[at + j].channel] = z2[j];
                }
            }
        }
    }

    void mix (Rendered& x, float* left, float* right, int n, const SynthPlay& p) noexcept
    {
        auto& v = *x.voice;
        if (! x.wide) // 나중에 겹이 늘어도 오른쪽이 이어지게
        {
            std::copy (std::begin (v.ladder[0]), std::end (v.ladder[0]), v.ladder[1]);
            v.svf.ic1[1] = v.svf.ic1[0];
            v.svf.ic2[1] = v.svf.ic2[0];
        }
        const auto level = v.amp * v.killed * v.gain * (1.0f - p.lfoAmp * 0.5f * (1.0f + x.wave)) * 0.32f;
        auto g = v.last;
        const auto dg = (level - g) / (float) n;
        const auto* from = x.wide ? x.r : x.l;
        for (int i = 0; i < n; ++i)
        {
            g += dg;
            left[i] += x.l[i] * g;
            right[i] += from[i] * g;
        }
        v.last = level;
        v.age += n;
        if ((v.stage == 3 && v.amp < 1.0e-4f) || v.killed < 1.0e-3f || (v.stage == 1 && p.sustain < 1.0e-4f && v.amp < 1.0e-4f))
            v.on = false;
    }

    float rate_ = 48000.0f, bend_ = 0, bendGoal_ = 0, mod_ = 0, last_ = -1.0f;
    bool sustain_ = false;
    std::uint32_t clock_ = 0;
    const WaveTables* tables_ = nullptr;
    std::array<Voice, maxVoices> voices_;
    Shared shared_;
    std::array<Rendered, maxVoices> rendered_;
    std::vector<int> held_;
    dsp::Dice dice_;
    dsp::Wave sweep_;
};

} // namespace pd::sounds
