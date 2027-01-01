#pragma once

#include "Dsp.h"
#include "SoundPack.h"

namespace pd::sounds
{

/** 소리 하나를 어떻게 연주할지 (패치가 정하고, 손잡이가 바꾼다). 시간은 초, 크기는 dB. */
struct Play
{
    // 세기
    float range = 30.0f;        // 가장 여린 음과 가장 센 음의 크기 차이
    float curve = 1.0f;         // 1 = 곧게, 크면 여린 쪽이 더 작다
    float openness = 1.0f;      // 세게 칠수록 밝아지는 정도 (옥타브)
    float cutoff = 20000.0f;    // 가장 세게 쳤을 때의 저역 통과
    float follow = 0.4f;        // 높은 음일수록 필터가 열리는 정도 (0 … 1)
    float resonance = 0.7f;
    // 크기 모양
    float attack = 0.0f, hold = 0.0f, decay = 0.0f, sustain = 0.0f /* dB */, release = 0.25f;
    float releaseHigh = 0.5f;   // 한 옥타브 올라갈 때 놓은 뒤 사라지는 시간의 배율
    int undamped = 128;         // 이 음부터는 놓아도 계속 울린다 (피아노 맨 위)
    float skip = 0.0f;          // 앞을 건너뛴다 (부드러운 시작)
    // 흔들림
    float vibrato = 0.0f, vibratoRate = 5.2f, vibratoDelay = 0.35f; // 센트
    float modVibrato = 35.0f;   // 모드 휠을 끝까지 올렸을 때
    // 한 음씩
    bool mono = false;
    float glide = 0.06f;
    float legatoSkip = 0.09f;   // 이어 칠 때 새 음의 앞부분을 건너뛰는 길이
    // 잔소리
    float noise = 0.0f;         // 건반을 놓을 때 나는 소리 (dB, -60 이하면 끔)
    float pedal = -60.0f;       // 페달 소리
    float bendRange = 2.0f;
    float tune = 0.0f;          // 반음
    float spread = 0.0f;        // 낮은 음은 왼쪽, 높은 음은 오른쪽 (0 … 1)
    bool neighbours = false;    // 번갈아 치기 녹음이 없으면 옆 음의 녹음을 빌려 온다
    float human = 0.0f;         // 칠 때마다 조금씩 다르게 (0 … 1)
};

/** 겹쳐 내는 소리 한 겹 */
struct Layer
{
    int group = 0;
    int lo = 0, hi = 127, fadeLo = 0, fadeHi = 0; // 건반 범위와 양 끝에서 서서히 사라지는 반음 수
    float semis = 0.0f, cents = 0.0f, pan = 0.0f, gain = 0.0f, delay = 0.0f; // delay 초
    int shift = 0;               // 음높이는 그대로, 녹음만 몇 반음 옆의 것을 쓴다 (겹의 결이 달라지게)
};

/** 묶음 하나를 연주한다. 오디오 스레드에서만 쓰고 메모리를 잡지 않는다. */
class Sampler
{
public:
    static constexpr int maxVoices = 96;

    void prepare (double rate)
    {
        rate_ = rate > 0.0 ? rate : 48000.0;
        kernels(); // 표를 미리 만든다
        allOff();
    }

    void setPack (const SoundPack* p)
    {
        if (p == pack_)
            return;
        allOff();
        pack_ = p;
        turn_.fill (0);
    }
    const SoundPack* pack() const { return pack_; }
    void setOffline (bool o) { offline_ = o; }

    //==============================================================================
    /** art: 주법 번호. 소리마다 제 주법의 값(plays[art])으로 울린다 */
    void noteOn (int note, float velocity, const std::vector<Layer>& layers, int art, const Play& p)
    {
        if (pack_ == nullptr || note < 0 || note > 127)
            return;
        const auto midi = std::clamp ((int) std::lround (velocity * 127.0f), 1, 127);
        const auto turn = turn_[(size_t) note]++;

        float from = (float) note;
        bool legato = false;
        if (p.mono)
        {
            for (auto& v : voices_)
                if (v.on() && ! v.noise && ! v.dying)
                {
                    if (! v.released || held_ > 0)
                    {
                        legato = legato || ! v.released;
                        from = v.pitch + v.slide;
                    }
                    kill (v, legato ? 0.045f : 0.012f);
                }
        }
        else
        {
            // 같은 음을 다시 치면 앞의 울림은 자리를 비켜 준다
            for (auto& v : voices_)
                if (v.on() && v.note == note && ! v.noise && ! v.dying)
                    kill (v, v.released || v.pedalled ? 0.12f : 0.06f);
        }

        bool any = false;
        for (const auto& l : layers)
        {
            const auto g = keyGain (l, note);
            if (g <= 0.0f)
                continue;
            if (const auto* z = pick (l.group, note + l.shift, midi, turn, p.neighbours))
            {
                start (*z, note, midi, l, g, art, p, legato, from);
                any = true;
            }
        }
        if (! any)
        {
            // 음역 밖의 음: 조용한 것보다 가장 가까운 겹으로 낸다
            const Layer* near = nullptr;
            const auto away = [note] (const Layer& l) { return note < l.lo ? l.lo - note : std::max (0, note - l.hi); };
            for (const auto& l : layers)
                if (near == nullptr || away (l) < away (*near))
                    near = &l;
            if (near != nullptr)
                if (const auto* z = pick (near->group, note + near->shift, midi, turn, false))
                    start (*z, note, midi, *near, 1.0f, art, p, legato, from);
        }
        held_ += p.mono ? 1 : 0;
    }

    void noteOff (int note, const Play* plays, int noiseGroup)
    {
        held_ = std::max (0, held_ - 1);
        bool any = false;
        int midi = 80, art = 0;
        float seconds = 0.0f;
        for (auto& v : voices_)
            if (v.on() && v.note == note && ! v.released && ! v.noise && ! v.dying)
            {
                midi = v.midi;
                art = v.art;
                seconds = std::max (seconds, (float) (v.age / rate_));
                if (sustain_)
                    v.pedalled = true;
                else
                {
                    release (v, plays[v.art]);
                    any = true;
                }
            }
        if (any && noiseGroup >= 0 && plays[art].noise > -59.0f)
            noise (noiseGroup, note, plays[art].noise - std::min (18.0f, seconds * 2.5f) - (float) (127 - midi) * 0.12f);
    }

    void setSustain (bool down, const Play* plays, int downGroup, int upGroup)
    {
        if (down == sustain_)
            return;
        sustain_ = down;
        if (! down)
            for (auto& v : voices_)
                if (v.on() && v.pedalled)
                {
                    v.pedalled = false;
                    release (v, plays[v.art]);
                }
        const auto g = down ? downGroup : upGroup;
        if (g >= 0 && plays[0].pedal > -59.0f)
            noise (g, 60, plays[0].pedal);
    }
    bool sustained() const { return sustain_; }

    void setBend (float semis) { bendGoal_ = semis; }
    void setMod (float m) { mod_ = m; }

    void releaseAll (const Play* plays)
    {
        sustain_ = false;
        held_ = 0;
        for (auto& v : voices_)
            if (v.on() && ! v.released)
                release (v, plays[v.art]);
    }
    void allOff()
    {
        for (auto& v : voices_)
            free (v);
        sustain_ = false;
        held_ = 0;
        bend_ = bendGoal_ = mod_ = 0.0f;
        turn_.fill (0); // 번갈아 쓰는 녹음도 처음부터: 같은 곡은 언제 뽑아도 같은 소리
        noiseTurn_ = 0;
        dice_ = {};
    }
    int sounding() const
    {
        int n = 0;
        for (const auto& v : voices_)
            n += v.on() ? 1 : 0;
        return n;
    }

    /** 울리는 소리를 더한다 */
    void render (float* left, float* right, int n, const Play* plays)
    {
        for (int at = 0; at < n;)
        {
            const auto m = std::min (step, n - at);
            bend_ += (bendGoal_ - bend_) * 0.35f;
            // 넷씩 모아서: 읽기는 따로, 필터는 함께, 더하기는 차례대로
            Part parts[together];
            int count = 0;
            for (auto& v : voices_)
                if (v.on() && read (v, parts[count], m, plays[v.art]) && ++count == together)
                {
                    finish (parts, count, left + at, right + at, m);
                    count = 0;
                }
            finish (parts, count, left + at, right + at, m);
            at += m;
        }
    }

    /** 소리가 아직 안 풀려서 끊긴 횟수 (시험 · 점검) */
    int dropouts() const { return dropouts_; }

private:
    static constexpr int step = 48;      // 이만큼마다 한 번 모양(봉투 · 흔들림)을 새로 셈한다
    static constexpr int taps = 8, phaseBits = 9, phases = 1 << phaseBits;
    static constexpr int together = 4;

    struct Voice
    {
        const SoundPack::Zone* zone = nullptr;
        SoundPack::Sample* sample = nullptr;
        int note = 0, midi = 64, art = 0;
        double pos = 0.0;
        float base = 0.0f;                // 녹음을 제 음으로 옮기는 반음
        float pitch = 0.0f, slide = 0.0f, slideStep = 0.0f;
        float gain = 0.0f, left = 1.0f, right = 1.0f;
        float env = 0.0f, last = 0.0f;    // 봉투 (선형), 앞 토막 끝의 크기
        float attackStep = 0.0f, decayTo = 1.0f, releaseMul = 1.0f, killMul = 1.0f;
        float open = 0.0f, detune = 0.0f;
        float bend = 1.0e9f, speed = 1.0f; // 앞 토막의 음높이(반음)와 그 빠르기: 그대로면 다시 셈하지 않는다
        float bright = -1.0f, edge = -1.0f; // 필터를 마지막으로 맞춘 자리와 울림
        int wait = 0;
        std::int64_t age = 0;
        bool released = false, pedalled = false, noise = false, dying = false, filtered = false;
        dsp::Svf filter;
        std::uint32_t order = 0;
        bool on() const { return sample != nullptr; }
    };

    //==============================================================================
    /** 여덟 표본을 이어 읽는 sinc 표. 음을 많이 올릴 때는 접히지 않게 대역을 좁힌 표를 쓴다 */
    struct Kernel { float c[phases + 1][taps]; };
    static const std::array<Kernel, 4>& kernels()
    {
        static const auto table = []
        {
            auto t = std::make_unique<std::array<Kernel, 4>>();
            const float bands[4] = { 0.94f, 0.72f, 0.5f, 0.34f };
            for (size_t b = 0; b < 4; ++b)
                for (int ph = 0; ph <= phases; ++ph)
                {
                    float sum = 0.0f;
                    for (int i = 0; i < taps; ++i)
                    {
                        const auto x = (float) i - (float) (taps / 2 - 1) - (float) ph / (float) phases;
                        const auto y = dsp::pi * x * bands[b];
                        const auto s = std::abs (y) < 1.0e-5f ? 1.0f : std::sin (y) / y;
                        // 카이저 창
                        const auto w = x / (float) (taps / 2);
                        const auto win = std::abs (w) >= 1.0f ? 0.0f : bessel (6.2f * std::sqrt (1.0f - w * w)) / bessel (6.2f);
                        (*t)[b].c[ph][i] = s * win;
                        sum += s * win;
                    }
                    for (auto& c : (*t)[b].c[ph])
                        c /= sum;
                }
            return t;
        }();
        return *table;
    }
    static float bessel (float x)
    {
        float sum = 1.0f, term = 1.0f;
        for (int k = 1; k < 20; ++k)
        {
            term *= (x / (2.0f * (float) k)) * (x / (2.0f * (float) k));
            sum += term;
        }
        return sum;
    }

    //==============================================================================
    static float keyGain (const Layer& l, int note)
    {
        if (note < l.lo || note > l.hi)
            return 0.0f;
        float g = 1.0f;
        if (l.fadeLo > 0 && note < l.lo + l.fadeLo)
            g *= std::sin (dsp::pi * 0.5f * (float) (note - l.lo + 1) / (float) (l.fadeLo + 1));
        if (l.fadeHi > 0 && note > l.hi - l.fadeHi)
            g *= std::sin (dsp::pi * 0.5f * (float) (l.hi - note + 1) / (float) (l.fadeHi + 1));
        return g;
    }

    /** 이 음 · 세기의 녹음. 꼭 맞는 것이 없으면(음역 밖 · 빠진 세기 층) 가장 가까운 것: 눌렀는데 소리가 안 나는 일은 없게 */
    const SoundPack::Zone* pick (int group, int note, int midi, int turn, bool neighbours)
    {
        const SoundPack::Zone* first = nullptr;
        const SoundPack::Zone* below = nullptr;
        const SoundPack::Zone* above = nullptr;
        const SoundPack::Zone* nearest = nullptr;
        int far = 1 << 20;
        for (const auto& z : pack_->zones)
        {
            if (z.group != group)
                continue;
            const auto keys = note < z.lo ? z.lo - note : std::max (0, note - z.hi);
            const auto strength = midi < z.vlo ? z.vlo - midi : std::max (0, midi - z.vhi);
            const auto mine = z.turn == turn % z.turns;
            if (keys == 0 && strength == 0)
            {
                if (mine)
                    first = &z;
                continue;
            }
            if (const auto d = keys * 4 + strength; mine && d < far)
            {
                far = d;
                nearest = &z;
            }
            if (strength == 0 && z.turn == 0)
            {
                if (z.hi < note && (below == nullptr || z.hi > below->hi)) below = &z;
                if (z.lo > note && (above == nullptr || z.lo < above->lo)) above = &z;
            }
        }
        if (first == nullptr)
            return nearest;
        if (neighbours && first->turns == 1)
        {
            // 옆 음의 녹음을 번갈아 (다섯 반음 안에서만)
            const auto* other = turn % 3 == 1 ? below : turn % 3 == 2 ? above : nullptr;
            if (other != nullptr && std::abs (other->root - (float) note) < 5.0f)
                return other;
        }
        return first;
    }

    void start (const SoundPack::Zone& z, int note, int midi, const Layer& l, float keyScale, int art, const Play& p, bool legato, float from)
    {
        auto& s = pack_->sample (z.sample);
        auto& v = freeVoice();
        v = {};
        v.zone = &z;
        v.sample = &s;
        v.note = note;
        v.midi = midi;
        v.art = art;
        v.pitch = (float) note;
        v.order = ++clock_;
        const auto rough = p.human > 0.0f ? p.human : 0.0f;
        v.detune = l.cents * 0.01f + l.semis + dice_.bi() * 0.04f * rough;
        v.base = (float) note - z.root + p.tune;
        const auto level = p.range * (std::pow ((float) midi / 127.0f, 1.0f / std::max (0.2f, p.curve)) - 1.0f);
        v.gain = dsp::lin (z.gain + l.gain + level + dice_.bi() * 0.7f * rough) * keyScale;
        const auto place = dsp::clamp (z.pan + l.pan + p.spread * ((float) note - 60.0f) / 40.0f, -1.0f, 1.0f);
        const auto angle = (place + 1.0f) * dsp::pi * 0.25f;
        v.left = std::cos (angle) * 1.41421356f;
        v.right = std::sin (angle) * 1.41421356f;
        v.open = p.openness * (float) (z.vhi - midi) / 127.0f; // 층 안에서 여린 만큼 닫는다
        v.wait = (int) (l.delay * rate_);
        const auto skip = legato ? p.legatoSkip : p.skip;
        v.pos = skip > 0.0f ? std::min ((double) skip * pack_->rate, s.frames * 0.4) : 0.0;
        const auto rise = legato ? std::max (0.03f, p.attack) : p.attack;
        const auto chunks = rise * (float) rate_ / (float) step;
        v.attackStep = chunks > 1.0f ? 1.0f / chunks : (v.pos > 0.0 ? 0.34f : 1.0f);
        v.env = v.attackStep >= 1.0f ? 1.0f : 0.0f;
        v.last = v.env * v.gain;
        if (v.pos == 0.0 && v.attackStep >= 1.0f)
            v.last = v.gain;
        if (p.mono && std::abs (from - (float) note) > 0.01f && legato && p.glide > 0.001f)
        {
            v.slide = from - (float) note;
            v.slideStep = v.slide / std::max (1.0f, p.glide * (float) rate_ / (float) step);
        }
        s.want.store ((int) v.pos, std::memory_order_relaxed);
        pack_->hold (s);
        if (offline_)
            pack_->decodeAll (s);
    }

    /** 건반을 놓을 때 · 페달을 밟을 때 나는 소리 */
    void noise (int group, int note, float gain)
    {
        const auto turn = noiseTurn_++;
        const auto* z = pick (group, note, 64, turn, false);
        if (z == nullptr)
            return;
        auto& s = pack_->sample (z->sample);
        auto& v = freeVoice();
        v = {};
        v.zone = z;
        v.sample = &s;
        v.note = note;
        v.noise = true;
        v.pitch = (float) note;
        v.base = std::abs ((float) note - z->root) < 24.0f && z->hi - z->lo < 100 ? (float) note - z->root : 0.0f;
        v.gain = dsp::lin (z->gain + gain);
        v.env = v.attackStep = 1.0f;
        v.last = v.gain;
        v.order = ++clock_;
        pack_->hold (s);
        if (offline_)
            pack_->decodeAll (s);
    }

    void release (Voice& v, const Play& p)
    {
        v.released = true;
        if (v.note >= p.undamped)
            return;
        const auto seconds = std::max (0.004f, p.release * std::pow (p.releaseHigh, std::max (0.0f, (float) (v.note - 60)) / 12.0f));
        v.releaseMul = std::exp (-6.9f * (float) step / (seconds * (float) rate_)); // seconds 뒤에 -60 dB
    }

    void kill (Voice& v, float seconds)
    {
        v.dying = true;
        v.killMul = std::exp (-6.9f * (float) step / (seconds * (float) rate_));
    }

    void free (Voice& v)
    {
        if (v.sample != nullptr)
            SoundPack::letGo (*v.sample);
        v.sample = nullptr;
    }

    Voice& freeVoice()
    {
        Voice* best = nullptr;
        float least = 1.0e9f;
        for (auto& v : voices_)
        {
            if (! v.on())
                return v;
            // 놓은 음 가운데 가장 작은 것, 없으면 가장 오래된 것
            const auto score = v.last * (v.dying ? 0.01f : v.released ? 0.1f : 1.0f) + (float) (v.order & 0xffff) * 1.0e-9f;
            if (score < least)
            {
                least = score;
                best = &v;
            }
        }
        free (*best);
        return *best;
    }

    //==============================================================================
    /** 목소리 하나가 이번 토막에 낸 소리 (필터와 크기는 아직) */
    struct Part
    {
        Voice* voice;
        float level;
        bool stereo, filtered;
        alignas (16) float out[2][step];
    };

    /** 녹음에서 이번 토막만큼 읽는다. 낼 소리가 없으면 false */
    bool read (Voice& v, Part& part, int n, const Play& p)
    {
        if (v.wait > 0)
        {
            v.wait -= n;
            return false;
        }
        // 봉투
        if (v.env < 1.0f && ! v.released && ! v.dying && v.attackStep > 0.0f)
        {
            v.env = std::min (1.0f, v.env + v.attackStep);
            if (v.env >= 1.0f)
                v.attackStep = 0.0f;
        }
        else if (! v.released && ! v.dying && p.decay > 0.0f && ! v.noise && (float) v.age > (p.attack + p.hold) * (float) rate_)
        {
            const auto floor = dsp::lin (p.sustain);
            v.env = floor + (v.env - floor) * std::exp (-3.0f * (float) n / (p.decay * (float) rate_));
        }
        if (v.released)
            v.env *= v.releaseMul;
        if (v.dying)
            v.env *= v.killMul;
        const auto& s = *v.sample;
        float shape = v.env;
        if (s.loopEnd > 0 && s.fall > 0.0f && v.pos > s.loopStart)
            shape *= dsp::lin (-s.fall * (float) ((v.pos - s.loopStart) / pack_->rate));
        part.voice = &v;
        part.level = shape * v.gain;

        // 음높이
        if (v.slide != 0.0f)
        {
            v.slide = std::abs (v.slide) <= std::abs (v.slideStep) ? 0.0f : v.slide - v.slideStep;
        }
        float bend = v.base + v.detune + v.slide + bend_ * p.bendRange;
        const auto depth = p.vibrato * dsp::clamp (((float) v.age / (float) rate_ - p.vibratoDelay) * 3.0f, 0.0f, 1.0f) + mod_ * p.modVibrato;
        if (depth > 0.1f && ! v.noise)
            bend += depth * 0.01f * std::sin (dsp::twoPi * p.vibratoRate * (float) v.age / (float) rate_);
        if (bend != v.bend)
        {
            v.bend = bend;
            v.speed = dsp::semis (bend) * (float) (pack_->rate / rate_);
        }
        const auto speed = v.speed;

        // 원본에서 필요한 만큼 꺼낸다
        const auto whole = (std::int64_t) v.pos;
        const auto need = (int) (speed * (float) n) + taps + 2;
        float srcL[step * 9 + 32], srcR[step * 9 + 32];
        const auto count = std::min (need, (int) std::size (srcL));
        const auto before = std::min<std::int64_t> (whole, taps / 2 - 1);
        const auto pad = (int) (taps / 2 - 1 - before);
        for (int i = 0; i < pad; ++i)
            srcL[i] = srcR[i] = 0.0f;
        if (! SoundPack::read (s, whole - before, count - pad, srcL + pad, srcR + pad))
        {
            // 아직 안 풀렸다: 첫머리면 기다리고, 가운데면 조용히 줄인다
            ++dropouts_;
            if (whole == 0 && s.headReady.load() < std::min (s.headFrames, count))
                return false;
        }

        const auto& kernel = kernels()[speed <= 1.2f ? 0 : speed <= 1.7f ? 1 : speed <= 2.6f ? 2 : 3];
        part.stereo = s.channels > 1;
        const auto frac = v.pos - (double) whole;
        if (part.stereo)
            resample<true> (kernel, srcL, srcR, count - taps, frac, speed, part.out[0], part.out[1], n);
        else
            resample<false> (kernel, srcL, srcR, count - taps, frac, speed, part.out[0], part.out[1], n);
        v.pos += (double) speed * n;
        s.want.store (std::max (s.want.load (std::memory_order_relaxed), (int) std::min<double> (v.pos, s.frames)), std::memory_order_relaxed);

        // 밝기
        if (! v.noise)
        {
            const auto key = p.follow * (float) (v.note - 60) / 12.0f;
            const auto f = p.cutoff * std::exp2 (key - v.open);
            if (f < 17000.0f || v.filtered)
            {
                v.filtered = true;
                if (f != v.bright || p.resonance != v.edge)
                {
                    v.bright = f;
                    v.edge = p.resonance;
                    v.filter.set (dsp::clamp (f, 60.0f, 20000.0f), p.resonance, (float) rate_);
                }
            }
        }
        part.filtered = v.filtered && ! v.noise;
        return true;
    }

    /** 여덟 표본을 이어 읽는다. 자리는 32비트 정수에 32비트 소수: 표본마다 더하기 한 번이면 된다 */
    template <bool stereo>
    static void resample (const Kernel& kernel, const float* srcL, const float* srcR, int last, double frac, float speed, float* outL, float* outR, int n) noexcept
    {
        constexpr auto one = 4294967296.0;
        constexpr int below = 32 - phaseBits;
        auto pos = (std::uint64_t) (frac * one);
        const auto forward = (std::uint64_t) ((double) speed * one);
        for (int i = 0; i < n; ++i)
        {
            const auto at = (int) std::min<std::uint64_t> (pos >> 32, (std::uint64_t) last);
            const auto part = (std::uint32_t) pos;
            const auto k = part >> below;
            const auto mix = (float) (int) (part & ((1u << below) - 1)) * (1.0f / (float) (1u << below));
            const auto *a = kernel.c[k], *b = kernel.c[k + 1];
            const auto a0 = dsp::load (a), a1 = dsp::load (a + 4);
            const auto c0 = a0 + (dsp::load (b) - a0) * mix, c1 = a1 + (dsp::load (b + 4) - a1) * mix;
            const auto l = dsp::load (srcL + at) * c0 + dsp::load (srcL + at + 4) * c1;
            if constexpr (stereo)
                dsp::sums (l, dsp::load (srcR + at) * c0 + dsp::load (srcR + at + 4) * c1, outL[i], outR[i]);
            else
                outL[i] = dsp::sum (l);
            pos += forward;
        }
    }

    /** 모은 목소리의 필터를 넷씩 함께 돌리고, 크기를 곱해 더한다 */
    void finish (Part* parts, int count, float* left, float* right, int n)
    {
        struct { dsp::Svf* f; int c; float* x; } lanes[together * 2];
        int used = 0;
        for (int i = 0; i < count; ++i)
            if (parts[i].filtered)
                for (int c = 0; c < (parts[i].stereo ? 2 : 1); ++c)
                    lanes[used++] = { &parts[i].voice->filter, c, parts[i].out[c] };
        for (int at = 0; at < used; at += 4)
        {
            const auto some = std::min (4, used - at);
            dsp::F4 a1 {}, a2 {}, a3 {}, ic1 {}, ic2 {};
            float nothing[step] {}, *x[4] { nothing, nothing, nothing, nothing };
            for (int j = 0; j < some; ++j)
            {
                const auto& w = lanes[at + j];
                a1[j] = w.f->a1; a2[j] = w.f->a2; a3[j] = w.f->a3;
                ic1[j] = w.f->ic1[w.c]; ic2[j] = w.f->ic2[w.c];
                x[j] = w.x;
            }
            for (int i = 0; i < n; ++i)
            {
                const auto v3 = dsp::F4 { x[0][i], x[1][i], x[2][i], x[3][i] } - ic2;
                const auto v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                x[0][i] = v2[0]; x[1][i] = v2[1]; x[2][i] = v2[2]; x[3][i] = v2[3];
            }
            for (int j = 0; j < some; ++j)
            {
                const auto& w = lanes[at + j];
                w.f->ic1[w.c] = ic1[j];
                w.f->ic2[w.c] = ic2[j];
            }
        }

        for (int k = 0; k < count; ++k)
        {
            auto& v = *parts[k].voice;
            const auto level = parts[k].level, from = v.last, dg = (level - from) / (float) n;
            const auto *l = parts[k].out[0], *r = parts[k].stereo ? parts[k].out[1] : l;
            int i = 0;
            const auto ramp = dsp::F4 { 1.0f, 2.0f, 3.0f, 4.0f };
            for (; i + 4 <= n; i += 4)
            {
                const auto g = from + dg * (ramp + (float) i);
                dsp::store (left + i, dsp::load (left + i) + dsp::load (l + i) * g * v.left);
                dsp::store (right + i, dsp::load (right + i) + dsp::load (r + i) * g * v.right);
            }
            for (; i < n; ++i)
            {
                const auto g = from + dg * (float) (i + 1);
                left[i] += l[i] * g * v.left;
                right[i] += r[i] * g * v.right;
            }
            v.last = level;
            v.age += n;

            const auto& s = *v.sample;
            const auto ended = s.loopEnd == 0 && v.pos >= (double) s.frames;
            if (ended || (v.env < 1.0e-4f && (v.released || v.dying)) || (level < 3.0e-6f && v.age > step * 8 && (v.attackStep <= 0.0f || v.released || v.dying)))
                free (v);
        }
    }

    const SoundPack* pack_ = nullptr;
    double rate_ = 48000.0;
    std::array<Voice, maxVoices> voices_;
    std::array<int, 128> turn_ {};
    int noiseTurn_ = 0, held_ = 0, dropouts_ = 0;
    std::uint32_t clock_ = 0;
    bool sustain_ = false, offline_ = false;
    float bend_ = 0.0f, bendGoal_ = 0.0f, mod_ = 0.0f;
    dsp::Dice dice_;
};

} // namespace pd::sounds
