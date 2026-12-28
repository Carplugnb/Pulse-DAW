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
struct Range { float low = 0, high = 1; bool log = false; };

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
        return dsp::clamp (std::max (low, base) * std::exp2 (by * std::log2 (r.high / low)), r.low, r.high);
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
            for (int i = 0; i < n; ++i)
            {
                l[i] = dsp::soft (l[i] * push) * pull;
                r[i] = dsp::soft (r[i] * push) * pull;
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
    /** 상태 변수 필터 한 단. low · band 를 준다 */
    static void tick (const Coefficients& c, float (&z)[2], float x, float& low, float& band) noexcept
    {
        const auto v3 = x - z[1], v1 = c.a1 * z[0] + c.a2 * v3, v2 = z[1] + c.a2 * z[0] + c.a3 * v3;
        z[0] = 2.0f * v1 - z[0];
        z[1] = 2.0f * v2 - z[1];
        low = v2;
        band = v1;
    }

    void run (float* l, float* r, int n, int kind, float hz, float reso, float push, float pull) noexcept
    {
        float* x[2] = { l, r };
        const auto q = 0.7071f * std::pow (28.0f, reso * reso * 0.35f + reso * 0.65f);
        switch (kind)
        {
            case low12: case high12: case band12: case notch:
            {
                const auto c = svf (hz, q);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i)
                    {
                        const auto in = x[ch][i];
                        float low, band;
                        tick (c, z_[ch][0], in, low, band);
                        x[ch][i] = kind == low12 ? low : kind == high12 ? in - c.k * band - low : kind == band12 ? band * c.k * (1.0f + reso) : in - c.k * band;
                    }
                break;
            }
            case low24: case high24:
            {
                // 네 단: 앞 단은 판판하게, 뒤 단에 울림을 준다
                const auto c0 = svf (hz, 0.5412f + 0.16f * reso), c1 = svf (hz, 1.3066f * std::pow (12.0f, reso));
                const auto tame = 1.0f / (1.0f + 0.9f * reso);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i)
                    {
                        const auto in = x[ch][i];
                        float low, band;
                        tick (c0, z_[ch][0], in, low, band);
                        const auto y = kind == low24 ? low : in - c0.k * band - low;
                        tick (c1, z_[ch][1], y, low, band);
                        x[ch][i] = (kind == low24 ? low : y - c1.k * band - low) * tame;
                    }
                break;
            }
            case ladder:
            {
                const auto g = std::tan (dsp::pi * hz / rate_), G = g / (1.0f + g), k = 4.05f * reso, G4 = G * G * G * G;
                const auto makeup = 1.0f + 0.3f * k;
                for (int ch = 0; ch < 2; ++ch)
                {
                    auto& z = all_[ch];
                    for (int i = 0; i < n; ++i)
                    {
                        const auto S = (G * G * G * z[0] + G * G * z[1] + G * z[2] + z[3]) / (1.0f + g);
                        auto u = dsp::soft ((x[ch][i] * push * 1.15f - k * S) / (1.0f + k * G4));
                        for (int s = 0; s < 4; ++s)
                        {
                            const auto d = (u - z[s]) * G, y = d + z[s];
                            z[s] = y + d;
                            u = y;
                        }
                        x[ch][i] = u * pull * makeup * 0.87f;
                    }
                }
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
                float out[2][chunk] {};
                for (int k = 0; k < 3; ++k)
                {
                    const auto c = svf (hz3[i0][k] + (hz3[i0 + 1][k] - hz3[i0][k]) * f, width * (k == 0 ? 0.8f : 1.2f));
                    const auto g = dsp::lin (db3[i0][k] + (db3[i0 + 1][k] - db3[i0][k]) * f) * c.k * (1.6f + 1.4f * reso);
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < n; ++i)
                        {
                            float low, band;
                            tick (c, z_[ch][k], x[ch][i], low, band);
                            out[ch][i] += g * band;
                        }
                }
                for (int ch = 0; ch < 2; ++ch)
                    std::memcpy (x[ch], out[ch], sizeof (float) * (size_t) n);
                break;
            }
            case phaserFilter:
            {
                const auto g = std::tan (dsp::pi * hz / rate_), a = (g - 1.0f) / (g + 1.0f);
                const auto feed = 0.9f * reso;
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < n; ++i)
                    {
                        auto y = x[ch][i] + feed * dsp::soft (combLow_[ch]);
                        for (int s = 0; s < 6; ++s)
                        {
                            const auto v = a * y + all_[ch][s];
                            all_[ch][s] = y - a * v;
                            y = v;
                        }
                        combLow_[ch] = y;
                        x[ch][i] = 0.62f * (x[ch][i] + y);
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

        float gains[most], pans[most], total = 0.0f;
        for (int u = 0; u < count; ++u)
        {
            const auto x = count == 1 ? 0.0f : 2.0f * (float) u / (float) (count - 1) - 1.0f;
            const auto centre = std::abs (x) < 1.01f / (float) std::max (1, count - 1);
            gains[u] = count < 3 ? 1.0f : centre ? std::min (1.0f, 2.0f * (1.0f - p[aBlend]) + 0.15f) : std::min (1.0f, 2.0f * p[aBlend]);
            total += gains[u] * gains[u];
            pans[u] = dsp::clamp (p[aPan] + x * p[aSpread] * (u % 2 == 0 ? 1.0f : -1.0f), -1.0f, 1.0f);
        }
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
            const auto x = count == 1 ? 0.0f : 2.0f * (float) u / (float) (count - 1) - 1.0f;
            const auto off = count == 1 ? 1.0f : std::exp2 ((x + (count > 2 ? 0.12f * std::sin (2.4f * (float) u) : 0.0f)) * p[aDetune] / 1200.0f);
            const auto s = std::min (0.45f, step * off);
            const auto lvl = Table::levelFor (s * stretch);
            const auto angle = (pans[u] + 1.0f) * dsp::pi * 0.25f;
            Job j;
            j.a = table.at (frame, lvl);
            j.b = table.at (std::min (table.frames - 1, frame + 1), lvl);
            j.shift = table.size[(size_t) lvl] == 2048 ? 21 : 22;
            j.increment = (std::uint32_t) (s * (twice ? 0.5f : 1.0f) * 4294967296.0f);
            j.part = part0;
            j.partStep = (part - part0) / (float) many;
            j.warp = amount0;
            j.warpStep = (amount - amount0) / (float) many;
            j.gl = std::cos (angle) * 1.41421356f * gains[u];
            j.gr = std::sin (angle) * 1.41421356f * gains[u];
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
            for (int i = 0; i < n; ++i)
            {
                bufferL_[i] = half_.downsample (0, bufferL_[2 * i], bufferL_[2 * i + 1]);
                bufferR_[i] = half_.downsample (1, bufferR_[2 * i], bufferR_[2 * i + 1]);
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
        for (int i = 0; i < n; ++i)
        {
            const auto g = level0 + slope * (float) (i + 1);
            left[i] += bufferL_[i] * g;
            right[i] += bufferR_[i] * g;
            mono[i] = 0.70710678f * (bufferL_[i] + bufferR_[i]) * even;
        }
    }

private:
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
    float lastOther_ = 0, lastAmount_ = 0, lastPart_ = 0, lastLevel_ = 0;
    int lastFrame_ = -1;
    bool first_ = true;
};

} // namespace pd::wave
