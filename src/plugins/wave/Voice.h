#pragma once

#include "Params.h"
#include "Tables.h"

namespace pd::wave
{

constexpr int chunk = 32;

/** 모듈레이션 한 줄 */
struct Link
{
    int source = off, target = 0;
    float amount = 0.0f; // -1 … 1 (1 = 손잡이의 처음부터 끝까지)
};
constexpr int maxLinks = 32;

/** 손잡이의 범위 (모듈레이션이 넘지 않게) */
struct Range
{
    float low = 0, high = 1;
    bool log = false;
    float octaves = log ? std::log2 (high / std::max (1.0e-3f, low)) : 0.0f; // 로그 손잡이의 끝에서 끝까지
};

/** 소리 스레드가 한 묶음 동안 쓰는 것 전부 */
struct Patch
{
    std::array<float, numParams> v {};
    std::array<Range, numParams> range {};
    std::array<Link, maxLinks> links {};
    int numLinks = 0;
    const Table* table[2] { nullptr, nullptr };
    const Table* basic = nullptr;
    const float* drawn[4] { nullptr, nullptr, nullptr, nullptr }; // 그린 LFO (257점, -1 … 1)
    float bpm = 120.0f;
    double beat = -1.0; // 곡이 흐르는 중이면 이 블록 첫 표본의 자리 (4분음표 수), 멈춰 있으면 -1
};

/** 손잡이를 모듈레이션만큼 옮긴다 */
inline float moved (const Range& r, float base, float by) noexcept
{
    if (r.log)
    {
        const auto low = std::max (1.0e-3f, r.low);
        return dsp::clamp (std::max (low, base) * std::exp2 (by * r.octaves), r.low, r.high);
    }
    return dsp::clamp (base + by * (r.high - r.low), r.low, r.high);
}

//==============================================================================
struct Envelope
{
    enum Stage { attack, hold, decay, sustain, release, done };
    Stage stage = done;
    float level = 0, time = 0, from = 0;

    void start (bool fromHere) noexcept { stage = attack; time = 0; from = fromHere ? level : 0.0f; if (! fromHere) level = 0.0f; }
    void let() noexcept { if (stage != release && stage != done) { stage = release; time = 0; from = level; } }
    static float bend (float x, float curve) noexcept
    {
        const auto k = curve * 9.0f;
        return k < 0.05f ? 1.0f - x : (std::exp (-k * x) - std::exp (-k)) / (1.0f - std::exp (-k));
    }
    float next (const float* p, float seconds) noexcept // p = 어택부터 여섯
    {
        const auto curve = p[5];
        for (int guard = 0; guard < 5; ++guard)
        {
            switch (stage)
            {
                case attack:
                    time += seconds;
                    if (time >= p[0]) { seconds = time - p[0]; stage = hold; time = 0; level = 1.0f; continue; }
                    {
                        const auto x = time / p[0];
                        level = from + (1.0f - from) * (x + curve * 0.7f * x * (1.0f - x));
                    }
                    return level;
                case hold:
                    time += seconds;
                    level = 1.0f;
                    if (time >= p[1]) { seconds = time - p[1]; stage = decay; time = 0; continue; }
                    return level;
                case decay:
                    time += seconds;
                    if (time >= p[2]) { stage = sustain; level = p[3]; return level; }
                    level = p[3] + (1.0f - p[3]) * bend (time / p[2], curve);
                    return level;
                case sustain:
                    level += (p[3] - level) * std::min (1.0f, seconds * 200.0f);
                    return level;
                case release:
                    time += seconds;
                    if (time >= p[4]) { stage = done; level = 0.0f; return 0.0f; }
                    level = from * bend (time / p[4], curve);
                    return level;
                case done: return 0.0f;
            }
        }
        return level;
    }
};

struct Lfo
{
    float phase = 0, age = 0, held = 0, next = 0;
    bool over = false;
    void start (dsp::Dice& d) noexcept { phase = age = 0; over = false; held = d.bi(); next = d.bi(); }

    /** 곡이 흐르는 동안 박자에 맞춘 것은 곡의 자리를 따른다: 어디서 틀어도, 몇 번을 틀어도 같은 자리에서 같은 움직임 (무작위 모양도) */
    void follow (double beat, int sync, int which) noexcept
    {
        const auto at = beat / (double) beatLength (sync);
        const auto cycle = std::floor (at);
        phase = std::min (0.99999f, (float) (at - cycle));
        over = false;
        held = recipe::dice ((int) cycle, 71 + which) * 2.0f - 1.0f;
        next = recipe::dice ((int) cycle + 1, 71 + which) * 2.0f - 1.0f;
    }

    /** 지금 값 (-1 … 1). p = 빠르기 · 박자 · 모양 · 방식 · 서서히 */
    float step (const float* p, float seconds, float bpm, const float* drawn, dsp::Dice& d) noexcept
    {
        const auto sync = (int) p[1];
        const auto hz = sync > 0 ? bpm / 60.0f / beatLength (sync) : p[0];
        const auto shape = (int) p[2];
        const auto value = read (shape, drawn);
        age += seconds;
        if (! over)
        {
            phase += hz * seconds;
            if (phase >= 1.0f)
            {
                if ((int) p[3] == 2)
                {
                    phase = 0.99999f;
                    over = true;
                }
                else
                {
                    phase -= std::floor (phase);
                    held = next;
                    next = d.bi();
                }
            }
        }
        return p[4] > 0.001f ? value * std::min (1.0f, age / p[4]) : value;
    }
    float read (int shape, const float* drawn) const noexcept
    {
        switch (shape)
        {
            case 0: return std::sin (dsp::twoPi * phase);
            case 1: return phase < 0.25f ? 4.0f * phase : phase < 0.75f ? 2.0f - 4.0f * phase : 4.0f * phase - 4.0f;
            case 2: return 2.0f * phase - 1.0f;
            case 3: return 1.0f - 2.0f * phase;
            case 4: return phase < 0.5f ? 1.0f : -1.0f;
            case 5: return held;
            case 6: { const auto s = phase * phase * (3.0f - 2.0f * phase); return held + (next - held) * s; }
            default:
                if (drawn != nullptr)
                {
                    const auto x = phase * 256.0f;
                    const auto i = std::min (255, (int) x);
                    return drawn[i] + (drawn[i + 1] - drawn[i]) * (x - (float) i);
                }
                return 0.0f;
        }
    }
};

//==============================================================================
/** 음마다 하나씩 있는 필터 (두 채널) */
class Filter
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        int n = 64;
        while (n < (int) (rate / 24.0f) + chunk) n *= 2;
        for (auto& l : line_) l.assign ((size_t) n, 0.0f);
        mask_ = n - 1;
    }
    void clear() noexcept
    {
        std::memset (z_, 0, sizeof (z_));
        std::memset (all_, 0, sizeof (all_));
        combLow_[0] = combLow_[1] = 0.0f;
        fresh_ = true;
        dirty_ = true;
    }

    void process (float* l, float* r, int n, int kind, float hz, float reso, float driveDb, float mix) noexcept
    {
        if (kind == filterOff || mix < 0.001f)
            return;
        hz = dsp::clamp (hz, 20.0f, std::min (20000.0f, rate_ * 0.46f));
        const auto from = fresh_ ? hz : last_;
        last_ = hz;
        fresh_ = false;
        const auto push = dsp::lin (driveDb), pull = driveDb > 0.05f ? 1.0f / std::pow (push, 0.72f) : 1.0f;
        float dry[2][chunk];
        const auto blend = mix < 0.999f;
        if (blend)
        {
            std::memcpy (dry[0], l, sizeof (float) * (size_t) n);
            std::memcpy (dry[1], r, sizeof (float) * (size_t) n);
        }
        if (driveDb > 0.05f && kind != ladder)
            for (auto* x : { l, r })
            {
                int i = 0;
                for (; i + 4 <= n; i += 4)
                    dsp::store (x + i, dsp::soft (dsp::load (x + i) * push) * pull);
                for (; i < n; ++i)
                    x[i] = dsp::soft (x[i] * push) * pull;
            }
        // 묶음 안에서 절반씩 두 번에 나눠 움직인다 (빠른 엔벨로프에서 계단 소리가 나지 않게)
        const auto half = n / 2;
        const auto mid = std::sqrt (from * hz);
        run (l, r, half, kind, mid, reso, push, pull);
        run (l + half, r + half, n - half, kind, hz, reso, push, pull);
        if (blend)
            for (int i = 0; i < n; ++i)
            {
                l[i] = dry[0][i] + (l[i] - dry[0][i]) * mix;
                r[i] = dry[1][i] + (r[i] - dry[1][i]) * mix;
            }
    }

private:
    struct Coefficients { float g, k, a1, a2, a3; };
    Coefficients svf (float hz, float q) const noexcept
    {
        Coefficients c;
        c.g = std::tan (dsp::pi * hz / rate_);
        c.k = 1.0f / q;
        c.a1 = 1.0f / (1.0f + c.g * (c.g + c.k));
        c.a2 = c.g * c.a1;
        c.a3 = c.g * c.a2;
        return c;
    }
    using F4 = dsp::F4;
    /** 상태 변수 필터 한 단을 네 자리 함께. low · band 를 준다 */
    struct Stage
    {
        F4 a1, a2, a3, z0, z1;
        void tick (F4 x, F4& low, F4& band) noexcept
        {
            const auto v3 = x - z1, v1 = a1 * z0 + a2 * v3, v2 = z1 + a2 * z0 + a3 * v3;
            z0 = 2.0f * v1 - z0;
            z1 = 2.0f * v2 - z1;
            low = v2;
            band = v1;
        }
    };
    /** 두 채널을 앞 두 자리와 뒤 두 자리에: a 단과 b 단 (같아도 된다) */
    Stage stage (const Coefficients& a, int unitA, const Coefficients& b, int unitB) const noexcept
    {
        return { F4 { a.a1, a.a1, b.a1, b.a1 }, F4 { a.a2, a.a2, b.a2, b.a2 }, F4 { a.a3, a.a3, b.a3, b.a3 },
                 F4 { z_[0][unitA][0], z_[1][unitA][0], z_[0][unitB][0], z_[1][unitB][0] }, F4 { z_[0][unitA][1], z_[1][unitA][1], z_[0][unitB][1], z_[1][unitB][1] } };
    }
    void keep (const Stage& s, int unitA, int unitB) noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            z_[ch][unitB][0] = s.z0[2 + ch]; z_[ch][unitB][1] = s.z1[2 + ch];
            z_[ch][unitA][0] = s.z0[ch];     z_[ch][unitA][1] = s.z1[ch];
        }
    }
    /** 울림에 따라 달라지는 것 (거듭제곱): 손잡이가 그대로면 다시 셈하지 않는다 */
    void sharpen (float reso) noexcept
    {
        if (reso == lastReso_)
            return;
        lastReso_ = reso;
        sharp12_ = 0.7071f * std::pow (28.0f, reso * reso * 0.35f + reso * 0.65f);
        sharp24_ = 1.3066f * std::pow (12.0f, reso);
    }

    void run (float* l, float* r, int n, int kind, float hz, float reso, float push, float pull) noexcept
    {
        if (n < 1)
            return;
        float* x[2] = { l, r };
        switch (kind)
        {
            case low12: case high12: case band12: case notch:
            {
                sharpen (reso);
                const auto c = svf (hz, sharp12_);
                auto s = stage (c, 0, c, 0);
                // 나가는 소리 = 들어온 것 · 대역 · 저역을 이만큼씩
                const auto in = kind == low12 || kind == band12 ? 0.0f : 1.0f, mid = kind == low12 ? 0.0f : kind == band12 ? c.k * (1.0f + reso) : -c.k;
                const auto bass = kind == low12 ? 1.0f : kind == high12 ? -1.0f : 0.0f;
                for (int i = 0; i < n; ++i)
                {
                    const auto v = F4 { l[i], r[i], 0.0f, 0.0f };
                    F4 low, band;
                    s.tick (v, low, band);
                    const auto y = in * v + mid * band + bass * low;
                    l[i] = y[0];
                    r[i] = y[1];
                }
                keep (s, 0, 0);
                break;
            }
            case low24: case high24:
            {
                // 네 단: 앞 단은 판판하게, 뒤 단에 울림을 준다. 뒤 단은 한 표본 늦게 따라가며 같은 줄에 탄다
                sharpen (reso);
                const auto c0 = svf (hz, 0.5412f + 0.16f * reso), c1 = svf (hz, sharp24_);
                const auto tame = 1.0f / (1.0f + 0.9f * reso);
                const auto high = kind == high24;
                const auto in = high ? 1.0f : 0.0f, bass = high ? -1.0f : 1.0f;
                const auto mid = high ? F4 { -c0.k, -c0.k, -c1.k, -c1.k } : F4 {};
                auto s = stage (c0, 0, c1, 1);
                const auto pass = [&] (F4 v) noexcept
                {
                    F4 low, band;
                    s.tick (v, low, band);
                    return in * v + mid * band + bass * low;
                };
                const auto half = [&] (F4 v, bool second) noexcept // 처음과 끝: 한 단만 나아간다
                {
                    const auto z0 = s.z0, z1 = s.z1;
                    const auto y = pass (v);
                    const auto moves = second ? dsp::I4 { 0, 0, -1, -1 } : dsp::I4 { -1, -1, 0, 0 };
                    s.z0 = dsp::pick (moves, s.z0, z0);
                    s.z1 = dsp::pick (moves, s.z1, z1);
                    return y;
                };
                auto y = half (F4 { l[0], r[0], 0.0f, 0.0f }, false);
                for (int i = 1; i < n; ++i)
                {
                    y = pass (F4 { l[i], r[i], y[0], y[1] });
                    l[i - 1] = y[2] * tame;
                    r[i - 1] = y[3] * tame;
                }
                y = half (F4 { 0.0f, 0.0f, y[0], y[1] }, true);
                l[n - 1] = y[2] * tame;
                r[n - 1] = y[3] * tame;
                keep (s, 0, 1);
                break;
            }
            case ladder:
            {
                const auto g = std::tan (dsp::pi * hz / rate_), G = g / (1.0f + g), k = 4.05f * reso, G4 = G * G * G * G;
                const auto makeup = 1.0f + 0.3f * k;
                const auto s0 = k * G * G * G / (1.0f + g), s1 = k * G * G / (1.0f + g), s2 = k * G / (1.0f + g), s3 = k / (1.0f + g);
                const auto in = push * 1.15f, ease = 1.0f / (1.0f + k * G4), out = pull * makeup * 0.87f;
                F4 z[4];
                for (int s = 0; s < 4; ++s)
                    z[s] = F4 { all_[0][s], all_[1][s], 0.0f, 0.0f };
                for (int i = 0; i < n; ++i)
                {
                    auto u = dsp::soft ((F4 { l[i], r[i], 0.0f, 0.0f } * in - (s0 * z[0] + s1 * z[1] + (s2 * z[2] + s3 * z[3]))) * ease);
                    for (auto& s : z)
                    {
                        const auto d = (u - s) * G, y = d + s;
                        s = y + d;
                        u = y;
                    }
                    l[i] = u[0] * out;
                    r[i] = u[1] * out;
                }
                for (int s = 0; s < 4; ++s)
                    for (int ch = 0; ch < 2; ++ch)
                        all_[ch][s] = z[s][ch];
                break;
            }
            case comb: case combInverse:
            {
                const auto delay = dsp::clamp (rate_ / hz - 0.5f, 2.0f, (float) (mask_ - 4));
                const auto feed = (kind == comb ? 1.0f : -1.0f) * (0.35f + 0.63f * std::sqrt (reso)) * (reso > 0.001f ? 1.0f : 0.6f);
                const auto a = 1.0f - std::exp (-dsp::twoPi * 9000.0f / rate_);
                const auto level = 0.75f * std::sqrt (1.0f - feed * feed) + 0.2f;
                dirty_ = true;
                for (int i = 0; i < n; ++i)
                {
                    ++at_;
                    const auto whole = (int) delay;
                    const auto part = delay - (float) whole;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        auto& d = line_[ch];
                        const auto back = d[(size_t) ((at_ - whole) & mask_)] * (1.0f - part) + d[(size_t) ((at_ - whole - 1) & mask_)] * part;
                        combLow_[ch] += a * (back - combLow_[ch]);
                        const auto y = x[ch][i] + feed * combLow_[ch];
                        d[(size_t) (at_ & mask_)] = y;
                        x[ch][i] = y * level;
                    }
                }
                break;
            }
            case vowelFilter:
            {
                // 밝기를 돌리면 우 → 오 → 아 → 에 → 이
                const auto t = dsp::clamp (std::log2 (hz / 60.0f) / std::log2 (12000.0f / 60.0f), 0.0f, 1.0f);
                static constexpr float hz3[5][3] = { { 320, 800, 2300 }, { 500, 900, 2450 }, { 760, 1200, 2550 }, { 500, 1850, 2550 }, { 290, 2250, 3050 } };
                static constexpr float db3[5][3] = { { 0, -10, -24 }, { 0, -6, -22 }, { 0, -4, -14 }, { 0, -7, -11 }, { 0, -12, -16 } };
                const auto p = t * 4.0f;
                const auto i0 = std::min (3, (int) p);
                const auto f = p - (float) i0;
                const auto width = 4.0f + 14.0f * reso;
                Coefficients c[3];
                float g[3];
                for (int k = 0; k < 3; ++k)
                {
                    c[k] = svf (hz3[i0][k] + (hz3[i0 + 1][k] - hz3[i0][k]) * f, width * (k == 0 ? 0.8f : 1.2f));
                    g[k] = dsp::lin (db3[i0][k] + (db3[i0 + 1][k] - db3[i0][k]) * f) * c[k].k * (1.6f + 1.4f * reso);
                }
                auto a = stage (c[0], 0, c[1], 1), b = stage (c[2], 2, c[2], 2);
                const auto ga = F4 { g[0], g[0], g[1], g[1] };
                for (int i = 0; i < n; ++i)
                {
                    const auto v = F4 { l[i], r[i], l[i], r[i] };
                    F4 low, band, band2;
                    a.tick (v, low, band);
                    b.tick (v, low, band2);
                    band *= ga;
                    l[i] = band[0] + band[2] + g[2] * band2[0];
                    r[i] = band[1] + band[3] + g[2] * band2[1];
                }
                keep (a, 0, 1);
                keep (b, 2, 2);
                break;
            }
            case phaserFilter:
            {
                const auto g = std::tan (dsp::pi * hz / rate_), a = (g - 1.0f) / (g + 1.0f);
                const auto feed = 0.9f * reso;
                F4 z[6], last { combLow_[0], combLow_[1], 0.0f, 0.0f };
                for (int s = 0; s < 6; ++s)
                    z[s] = F4 { all_[0][s], all_[1][s], 0.0f, 0.0f };
                for (int i = 0; i < n; ++i)
                {
                    const auto in = F4 { l[i], r[i], 0.0f, 0.0f };
                    auto y = in + feed * dsp::soft (last);
                    for (auto& s : z)
                    {
                        const auto v = a * y + s;
                        s = y - a * v;
                        y = v;
                    }
                    last = y;
                    y = 0.62f * (in + y);
                    l[i] = y[0];
                    r[i] = y[1];
                }
                for (int ch = 0; ch < 2; ++ch)
                {
                    combLow_[ch] = last[ch];
                    for (int s = 0; s < 6; ++s)
                        all_[ch][s] = z[s][ch];
                }
                break;
            }
            default: break;
        }
    }

public:
    /** 새 음을 위해 빗살의 지연 줄까지 비운다 (썼을 때만) */
    void wipe() noexcept
    {
        if (dirty_)
            for (auto& l : line_) std::fill (l.begin(), l.end(), 0.0f);
        clear();
        dirty_ = false;
    }

private:
    float rate_ = 48000.0f, last_ = 1000.0f;
    float lastReso_ = -1.0f, sharp12_ = 0.7071f, sharp24_ = 1.3066f;
    float z_[2][3][2] {}, all_[2][8] {}, combLow_[2] {};
    std::vector<float> line_[2];
    int mask_ = 63, at_ = 0;
    bool fresh_ = true, dirty_ = false;
};

//==============================================================================
/** 웨이브테이블 오실레이터 하나 (겹치기까지) */
class Oscillator
{
public:
    static constexpr int most = 16;

    void start (const float* p, dsp::Dice& d, bool keep) noexcept
    {
        if (keep)
            return;
        for (int u = 0; u < most; ++u)
        {
            auto t = p[aPhase] + p[aRandom] * d.unit();
            t -= std::floor (t);
            phase_[u] = (std::uint32_t) (t * 4294967040.0f);
        }
        half_.clear();
        spreadFor_ = {};
        lastOther_ = 0.0f;
        first_ = true;
    }

    /** 더한다. p = 이 오실레이터의 첫 손잡이, other = 다른 오실레이터가 막 낸 소리 (모노, FM · 링) */
    void render (const Table& table, const float* p, float hz, float rate, const float* other, float* left, float* right, float* mono, int n) noexcept
    {
        const auto count = std::clamp ((int) std::lround (p[aVoices]), 1, most);
        const auto step = std::min (0.45f, hz / rate);
        const auto kind = (int) p[aWarp];
        const auto amount = p[aWarpAmount];
        const auto amount0 = first_ ? amount : lastAmount_;
        lastAmount_ = amount;

        // 비틀면 배음이 위로 늘어난다: 그만큼 배음이 적은 표를 읽는다
        auto stretch = 1.0f;
        switch (kind)
        {
            case syncWarp:    stretch = 1.0f + 15.0f * amount * amount; break;
            case bendWarp:    stretch = 1.0f + 2.2f * amount; break;
            case squeezeWarp: stretch = 1.0f / (1.0f - 0.94f * amount); break;
            case leanWarp:    stretch = 0.5f / (0.5f - 0.46f * amount); break;
            case mirrorWarp:  stretch = 1.0f + amount; break;
            case fmWarp:      stretch = 1.0f + 5.0f * amount * amount; break;
            default: break;
        }

        const auto place = dsp::clamp (p[aPos], 0.0f, 1.0f) * (float) (table.frames - 1);
        const auto frame = std::min (std::max (0, table.frames - 2), (int) place);
        const auto part = table.frames > 1 ? place - (float) frame : 0.0f;
        const auto part0 = first_ || frame != lastFrame_ ? part : lastPart_;
        lastFrame_ = frame;
        lastPart_ = part;

        spread (count, p);
        const auto total = total_;
        const auto level = p[aLevel] * p[aLevel] / std::sqrt (std::max (1.0e-6f, total)) * 1.2f;
        const auto level0 = first_ ? level : lastLevel_;
        lastLevel_ = level;
        first_ = false;

        // 비튼 파형은 끊긴 자리에서 배음이 끝없이 생긴다: 두 배 빠르기로 셈하고 걸러서 내린다 (접힌 소리가 덜 난다)
        const auto twice = kind >= syncWarp && kind <= fmWarp;
        const auto many = twice ? 2 * n : n;
        if (twice && other != nullptr)
            for (int i = 0; i < n; ++i)
            {
                const auto before = i == 0 ? lastOther_ : other[i - 1];
                otherTwice_[2 * i] = 0.5f * (before + other[i]);
                otherTwice_[2 * i + 1] = other[i];
            }
        lastOther_ = other != nullptr ? other[n - 1] : 0.0f;
        std::fill (bufferL_, bufferL_ + many, 0.0f);
        std::fill (bufferR_, bufferR_ + many, 0.0f);
        for (int u = 0; u < count; ++u)
        {
            const auto s = std::min (0.45f, step * off_[u]);
            const auto lvl = Table::levelFor (s * stretch);
            Job j;
            j.a = table.at (frame, lvl);
            j.b = table.at (std::min (table.frames - 1, frame + 1), lvl);
            j.shift = table.size[(size_t) lvl] == 2048 ? 21 : 22;
            j.increment = (std::uint32_t) (s * (twice ? 0.5f : 1.0f) * 4294967296.0f);
            j.part = part0;
            j.partStep = (part - part0) / (float) many;
            j.warp = amount0;
            j.warpStep = (amount - amount0) / (float) many;
            j.gl = gainL_[u];
            j.gr = gainR_[u];
            j.other = other != nullptr && twice ? otherTwice_ : other;
            switch (kind)
            {
                case syncWarp:    go<syncWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
                case bendWarp:    go<bendWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
                case squeezeWarp: go<squeezeWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
                case leanWarp:    go<leanWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
                case mirrorWarp:  go<mirrorWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
                case stepWarp:    go<stepWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
                case fmWarp:      go<fmWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
                default:          go<noWarp> (j, phase_[u], bufferL_, bufferR_, many); break;
            }
        }
        if (twice)
        {
            dsp::Halfband::Both half (half_);
            for (int i = 0; i < n; ++i)
                half.downsample (F4 { bufferL_[2 * i], bufferL_[2 * i + 1], bufferR_[2 * i], bufferR_[2 * i + 1] }, bufferL_[i], bufferR_[i]);
            half.end (half_);
        }
        const auto slope = (level - level0) / (float) n;
        const auto even = 1.0f / std::sqrt (std::max (1.0e-6f, total));
        if ((kind == ringWarp || kind == amWarp) && other != nullptr)
            for (int i = 0; i < n; ++i)
            {
                const auto w = amount0 + (amount - amount0) * (float) i / (float) n;
                const auto g = kind == ringWarp ? 1.0f - w + w * 1.6f * other[i] : (1.0f + w * 1.4f * other[i]) / (1.0f + 0.5f * w);
                bufferL_[i] *= g;
                bufferR_[i] *= g;
            }
        int i = 0;
        for (; i + 4 <= n; i += 4)
        {
            const auto g = level0 + slope * (F4 { 1, 2, 3, 4 } + (float) i), l = dsp::load (bufferL_ + i), r = dsp::load (bufferR_ + i);
            dsp::store (left + i, dsp::load (left + i) + l * g);
            dsp::store (right + i, dsp::load (right + i) + r * g);
            dsp::store (mono + i, 0.70710678f * (l + r) * even);
        }
        for (; i < n; ++i)
        {
            const auto g = level0 + slope * (float) (i + 1);
            left[i] += bufferL_[i] * g;
            right[i] += bufferR_[i] * g;
            mono[i] = 0.70710678f * (bufferL_[i] + bufferR_[i]) * even;
        }
    }

private:
    /** 겹친 소리들의 음높이 · 크기 · 자리. 손잡이가 그대로면 앞에서 셈한 것을 쓴다 */
    void spread (int count, const float* p) noexcept
    {
        const std::array<float, 5> now { (float) count, p[aBlend], p[aPan], p[aSpread], p[aDetune] };
        if (now == spreadFor_)
            return;
        spreadFor_ = now;
        total_ = 0.0f;
        for (int u = 0; u < count; ++u)
        {
            const auto x = count == 1 ? 0.0f : 2.0f * (float) u / (float) (count - 1) - 1.0f;
            const auto centre = std::abs (x) < 1.01f / (float) std::max (1, count - 1);
            const auto gain = count < 3 ? 1.0f : centre ? std::min (1.0f, 2.0f * (1.0f - p[aBlend]) + 0.15f) : std::min (1.0f, 2.0f * p[aBlend]);
            total_ += gain * gain;
            const auto pan = dsp::clamp (p[aPan] + x * p[aSpread] * (u % 2 == 0 ? 1.0f : -1.0f), -1.0f, 1.0f);
            const auto angle = (pan + 1.0f) * dsp::pi * 0.25f;
            gainL_[u] = std::cos (angle) * 1.41421356f * gain;
            gainR_[u] = std::sin (angle) * 1.41421356f * gain;
            off_[u] = count == 1 ? 1.0f : std::exp2 ((x + (count > 2 ? 0.12f * std::sin (2.4f * (float) u) : 0.0f)) * p[aDetune] / 1200.0f);
        }
    }

    struct Job
    {
        const float *a, *b, *other;
        int shift;
        std::uint32_t increment;
        float part, partStep, warp, warpStep, gl, gr;
    };

    // 네 표본을 한꺼번에 (GCC · Clang 의 벡터: 휴대폰의 NEON 과 컴퓨터의 SSE 로 똑같이 옮겨진다)
    using F4 = float __attribute__ ((vector_size (16)));
    using U4 = std::uint32_t __attribute__ ((vector_size (16)));
    using I4 = std::int32_t __attribute__ ((vector_size (16)));
    static F4 splat (float x) noexcept { return F4 { x, x, x, x }; }
    static F4 toFloat (U4 x) noexcept { return __builtin_convertvector ((I4) x, F4); } // 2^31 아래만
    static U4 toPhase (F4 x) noexcept { return (U4) __builtin_convertvector (x * 2147483520.0f, I4) << 1; } // 0 … 1 → 위상
    static F4 pick (I4 yes, F4 a, F4 b) noexcept { return (F4) ((yes & (I4) a) | (~yes & (I4) b)); }
    static F4 least (F4 a, F4 b) noexcept { return pick (a < b, a, b); }

    /** 표에서 네 자리를 읽어 이웃과 곧게 잇는다. 이웃한 둘을 한 번에 읽어서 (여덟 번이 아니라 네 번) 짝을 맞춘다 */
    static F4 read (const float* t, U4 k, F4 f) noexcept
    {
        using D2 = double __attribute__ ((vector_size (16)));
        double pair[4];
        for (int i = 0; i < 4; ++i)
            std::memcpy (&pair[i], t + k[i], 8);
        const auto x = (F4) D2 { pair[0], pair[1] }, y = (F4) D2 { pair[2], pair[3] };
        const auto a = __builtin_shufflevector (x, y, 0, 2, 4, 6), b = __builtin_shufflevector (x, y, 1, 3, 5, 7);
        return a + (b - a) * f;
    }

    /** n 표본을 L · R 에 더한다 (n 이 4 의 배수가 아니면 끝에서 조금 더 쓴다: 버퍼에 자리가 있다) */
    template <int Kind, bool Morph>
    static void turn (const Job& j, std::uint32_t& phase, float* left, float* right, int n) noexcept
    {
        const auto inc = j.increment;
        U4 p = U4 { 0, 1, 2, 3 } * inc + phase;
        const auto ramp = F4 { 0, 1, 2, 3 };
        auto part = splat (j.part) + ramp * j.partStep, w = splat (j.warp) + ramp * j.warpStep;
        const auto low = (1u << j.shift) - 1u;
        const auto scale = 1.0f / (float) (1u << j.shift);
        const auto one = splat (0.9999999f), window0 = splat (1.0f);
        // 셈이 무거운 것은 묶음의 처음과 끝에서만 구해 곧게 잇는다
        const auto last = j.warp + j.warpStep * (float) n;
        const auto steps0 = std::exp2 (7.0f - 6.0f * j.warp), steps1 = std::exp2 (7.0f - 6.0f * last);
        auto steps = splat (steps0) + ramp * ((steps1 - steps0) / (float) n);
        for (int i = 0; i < n; i += 4)
        {
            auto q = p;
            auto window = window0;
            if constexpr (Kind != noWarp)
            {
                const auto t = toFloat (p >> 8) * (1.0f / 16777216.0f);
                if constexpr (Kind == syncWarp)
                {
                    const auto r = t * (1.0f + 15.0f * w * w);
                    q = toPhase (r - __builtin_convertvector (__builtin_convertvector (r, I4), F4));
                    window = least (splat (1.0f), (1.0f - t) * 26.0f); // 되감기는 자리를 부드럽게
                }
                else if constexpr (Kind == bendWarp)
                {
                    const auto k = 1.0f + 7.0f * w;
                    const auto first = t < 0.5f;
                    const auto half = pick (first, 2.0f * t, 2.0f - 2.0f * t);
                    const auto y = 0.5f * half / (half + k * (1.0f - half));
                    q = toPhase (pick (first, y, one - y));
                }
                else if constexpr (Kind == squeezeWarp)
                    q = toPhase (least (one, t / (1.0f - 0.94f * w)));
                else if constexpr (Kind == leanWarp)
                {
                    const auto c = 0.5f - 0.46f * w;
                    q = toPhase (pick (t < c, 0.5f * t / c, least (one, 0.5f + 0.5f * (t - c) / (1.0f - c))));
                }
                else if constexpr (Kind == mirrorWarp)
                {
                    const auto m = pick (t < 0.5f, 2.0f * t, 2.0f - 2.0f * t);
                    q = toPhase (least (one, t + (m - t) * w));
                }
                else if constexpr (Kind == stepWarp)
                {
                    q = toPhase (__builtin_convertvector (__builtin_convertvector (t * steps, I4), F4) / steps);
                    steps += 4.0f * (steps1 - steps0) / (float) n;
                }
                else if constexpr (Kind == fmWarp)
                {
                    if (j.other != nullptr)
                    {
                        F4 o;
                        std::memcpy (&o, j.other + i, 16);
                        const auto x = o * w * w * 0.9f;
                        const auto push = pick (x < -1.9f, splat (-1.9f), least (splat (1.9f), x));
                        q = p + (U4) __builtin_convertvector (push * 1073741824.0f, I4);
                    }
                }
                w += 4.0f * j.warpStep;
            }
            const auto k = q >> j.shift;
            const auto f = toFloat (q & low) * scale;
            auto y = read (j.a, k, f);
            if constexpr (Morph)
            {
                y += (read (j.b, k, f) - y) * part;
                part += 4.0f * j.partStep;
            }
            if constexpr (Kind == syncWarp)
                y *= window;
            F4 l, r;
            std::memcpy (&l, left + i, 16);
            std::memcpy (&r, right + i, 16);
            l += y * j.gl;
            r += y * j.gr;
            std::memcpy (left + i, &l, 16);
            std::memcpy (right + i, &r, 16);
            p += 4u * inc;
        }
        phase += (std::uint32_t) n * inc;
        unused (part, window0, steps);
    }
    template <typename... T> static void unused (const T&...) noexcept {}
    /** 장 사이에 있지 않으면 한 장만 읽는다 */
    template <int Kind>
    static void go (const Job& j, std::uint32_t& phase, float* left, float* right, int n) noexcept
    {
        if (j.a == j.b || (j.part < 1.0e-4f && std::abs (j.partStep) < 1.0e-7f))
            turn<Kind, false> (j, phase, left, right, n);
        else
            turn<Kind, true> (j, phase, left, right, n);
    }

    std::uint32_t phase_[most] {};
    float bufferL_[2 * chunk + 4] {}, bufferR_[2 * chunk + 4] {}, otherTwice_[2 * chunk + 4] {};
    dsp::Halfband half_;
    std::array<float, 5> spreadFor_ {}; // 아래를 셈한 손잡이 값 (겹침 수가 0 이면 아직)
    float off_[most] {}, gainL_[most] {}, gainR_[most] {}, total_ = 0;
    float lastOther_ = 0, lastAmount_ = 0, lastPart_ = 0, lastLevel_ = 0;
    int lastFrame_ = -1;
    bool first_ = true;
};

} // namespace pd::wave
