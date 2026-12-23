#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

/** 순정 악기가 함께 쓰는 작은 신호 처리 부품들. JUCE 도 다른 곳의 코드도 쓰지 않는다 (유료판 엔진으로 그대로 옮길 수 있게). */
namespace pd::sounds::dsp
{

constexpr float pi = 3.14159265358979323846f;
constexpr float twoPi = 2.0f * pi;

inline float lin (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
inline float dB (float g) noexcept { return 20.0f * std::log10 (std::max (1.0e-9f, g)); }
inline float semis (float s) noexcept { return std::exp2 (s / 12.0f); }
inline float clamp (float v, float lo, float hi) noexcept { return v < lo ? lo : (v > hi ? hi : v); }

/** tanh 를 닮은 빠른 포화 (±3 안에서 오차 2% 안쪽, 그 밖은 ±1) */
inline float soft (float x) noexcept
{
    x = clamp (x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/** 값이 뚝뚝 끊기지 않게 천천히 따라가는 손잡이 값 (블록마다 목표를 주고, 32표본마다 한 걸음) */
struct Glide
{
    void reset (float v) noexcept { now = goal = v; }
    void to (float v) noexcept { goal = v; }
    float next (float coefficient) noexcept
    {
        now += (goal - now) * coefficient;
        if (std::abs (goal - now) < 1.0e-5f)
            now = goal;
        return now;
    }
    float now = 0.0f, goal = 0.0f;
};

//==============================================================================
/** 2차 필터 (RBJ 쿡북), 두 채널 함께 */
struct Biquad
{
    enum class Kind { off, lowpass, highpass, bandpass, peak, lowShelf, highShelf };

    void set (Kind kind, float f, float q, float gain, float rate) noexcept
    {
        active = kind != Kind::off && ! ((kind == Kind::peak || kind == Kind::lowShelf || kind == Kind::highShelf) && std::abs (gain) < 0.05f);
        if (! active)
            return;
        const auto w = twoPi * std::min (f, rate * 0.48f) / rate;
        const auto cw = std::cos (w), sw = std::sin (w), al = sw / (2.0f * q), a = std::pow (10.0f, gain / 40.0f);
        float n0 = 1, n1 = 0, n2 = 0, d0 = 1, d1 = 0, d2 = 0;
        switch (kind)
        {
            case Kind::lowpass:  n0 = n2 = (1 - cw) * 0.5f; n1 = 1 - cw; d0 = 1 + al; d1 = -2 * cw; d2 = 1 - al; break;
            case Kind::highpass: n0 = n2 = (1 + cw) * 0.5f; n1 = -(1 + cw); d0 = 1 + al; d1 = -2 * cw; d2 = 1 - al; break;
            case Kind::bandpass: n0 = al; n1 = 0; n2 = -al; d0 = 1 + al; d1 = -2 * cw; d2 = 1 - al; break;
            case Kind::peak:     n0 = 1 + al * a; n1 = -2 * cw; n2 = 1 - al * a; d0 = 1 + al / a; d1 = -2 * cw; d2 = 1 - al / a; break;
            case Kind::lowShelf:
            {
                const auto s = 2 * std::sqrt (a) * al;
                n0 = a * ((a + 1) - (a - 1) * cw + s); n1 = 2 * a * ((a - 1) - (a + 1) * cw); n2 = a * ((a + 1) - (a - 1) * cw - s);
                d0 = (a + 1) + (a - 1) * cw + s; d1 = -2 * ((a - 1) + (a + 1) * cw); d2 = (a + 1) + (a - 1) * cw - s;
                break;
            }
            case Kind::highShelf:
            {
                const auto s = 2 * std::sqrt (a) * al;
                n0 = a * ((a + 1) + (a - 1) * cw + s); n1 = -2 * a * ((a - 1) + (a + 1) * cw); n2 = a * ((a + 1) + (a - 1) * cw - s);
                d0 = (a + 1) - (a - 1) * cw + s; d1 = 2 * ((a - 1) - (a + 1) * cw); d2 = (a + 1) - (a - 1) * cw - s;
                break;
            }
            case Kind::off: break;
        }
        b0 = n0 / d0; b1 = n1 / d0; b2 = n2 / d0; a1 = d1 / d0; a2 = d2 / d0;
    }
    float tick (int c, float x) noexcept
    {
        const auto y = b0 * x + z1[c];
        z1[c] = b1 * x - a1 * y + z2[c];
        z2[c] = b2 * x - a2 * y;
        return y;
    }
    void process (float* l, float* r, int n) noexcept
    {
        if (! active)
            return;
        for (int i = 0; i < n; ++i) l[i] = tick (0, l[i]);
        for (int i = 0; i < n; ++i) r[i] = tick (1, r[i]);
    }
    void clear() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0f; }

    bool active = false;
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
};

/** 되먹임을 그 자리에서 푸는 상태 변수 필터 (빠르게 움직여도 터지지 않는다). 두 채널 함께 */
struct Svf
{
    void set (float f, float q, float rate) noexcept
    {
        g = std::tan (pi * std::min (f, rate * 0.47f) / rate);
        k = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    /** 저역 통과. 대역은 band 로 */
    float low (int c, float x) noexcept
    {
        const auto v3 = x - ic2[c], v1 = a1 * ic1[c] + a2 * v3, v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
        ic1[c] = 2.0f * v1 - ic1[c];
        ic2[c] = 2.0f * v2 - ic2[c];
        band = v1;
        return v2;
    }
    void clear() noexcept { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f; }
    float g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, ic1[2] {}, ic2[2] {}, band = 0;
};

struct OnePole
{
    void setLow (float f, float rate) noexcept { a = 1.0f - std::exp (-twoPi * f / rate); }
    float low (float x) noexcept { z += a * (x - z); return z; }
    float high (float x) noexcept { z += a * (x - z); return x - z; }
    float a = 1.0f, z = 0.0f;
};

//==============================================================================
/** 지연 줄 (길이는 2의 거듭제곱). 소수 자리는 이웃 네 표본으로 잇는다 */
struct Line
{
    void resize (int samples)
    {
        int n = 16;
        while (n < samples + 8)
            n *= 2;
        data.assign ((size_t) n, 0.0f);
        mask = n - 1;
        at = 0;
    }
    void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); }
    void push (float x) noexcept { at = (at + 1) & mask; data[(size_t) at] = x; }
    float tap (int d) const noexcept { return data[(size_t) ((at - d) & mask)]; }
    float tap (float d) const noexcept
    {
        const auto i = (int) d;
        const auto f = d - (float) i;
        const auto a = tap (i - 1), b = tap (i), c = tap (i + 1), e = tap (i + 2);
        const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }
    float linear (float d) const noexcept
    {
        const auto i = (int) d;
        const auto f = d - (float) i;
        return tap (i) * (1.0f - f) + tap (i + 1) * f;
    }
    std::vector<float> data { std::vector<float> (16, 0.0f) };
    int mask = 15, at = 0;
};

/** 가벼운 무작위 수 (xorshift) */
struct Dice
{
    uint32_t s = 0x9E3779B9u;
    uint32_t next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float unit() noexcept { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
    float bi() noexcept { return unit() * 2.0f - 1.0f; }
};

/** 한 바퀴 0 … 1 을 도는 느린 물결 */
struct Wave
{
    void rate (float hz, float sampleRate) noexcept { step = hz / sampleRate; }
    void advance (int n) noexcept { p += step * (float) n; p -= std::floor (p); }
    float sine (float offset = 0.0f) const noexcept { const auto q = p + offset; return std::sin (twoPi * (q - std::floor (q))); }
    float triangle (float offset = 0.0f) const noexcept { auto q = p + offset; q -= std::floor (q); return q < 0.5f ? 4.0f * q - 1.0f : 3.0f - 4.0f * q; }
    float p = 0, step = 0;
};

//==============================================================================
/** 두 배로 올렸다 내리는 반대역 필터 (전대역통과 두 갈래, 6차): 찌그러뜨릴 때 접힌 소리가 덜 난다 */
struct Halfband
{
    float up[2][2][3] {}, down[2][2][3] {}, hold[2] {};
    static constexpr float a[2][3] = { { 0.07986642623635751f, 0.5453536510711322f, 0.0f }, { 0.28382934487410993f, 0.8344118914807379f, 0.0f } };

    static float pass (float x, float (&z)[3], const float (&c)[3]) noexcept
    {
        // y = c (x - y1) + x1 을 두 번
        const auto y0 = c[0] * (x - z[1]) + z[0];
        const auto y1 = c[1] * (y0 - z[2]) + z[1];
        z[0] = x;
        z[1] = y0;
        z[2] = y1;
        return y1;
    }
    void upsample (int ch, float x, float& a0, float& a1) noexcept
    {
        a0 = pass (x, up[ch][0], a[0]);
        a1 = pass (x, up[ch][1], a[1]);
    }
    float downsample (int ch, float x0, float x1) noexcept
    {
        const auto p = pass (x0, down[ch][1], a[1]);
        const auto q = pass (x1, down[ch][0], a[0]);
        const auto y = 0.5f * (hold[ch] + q);
        hold[ch] = p;
        return y;
    }
    void clear() noexcept { std::memset (up, 0, sizeof (up)); std::memset (down, 0, sizeof (down)); hold[0] = hold[1] = 0.0f; }
};

} // namespace pd::sounds::dsp
