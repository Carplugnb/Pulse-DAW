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

//==============================================================================
/** 네 값을 한꺼번에 셈한다 (GCC · Clang 의 벡터: 휴대폰의 NEON 과 컴퓨터의 SSE 로 똑같이 옮겨진다).
    되먹임이 있는 것(필터 · 봉투 · 위상)은 시간으로 나눌 수 없으니, 서로 모르는 것끼리 (왼쪽과 오른쪽, 목소리와 목소리) 한 줄에 태운다.
    자리마다 하는 셈은 하나씩 할 때와 같아서 소리도 같다 (더하는 차례만 달라 맨 끝자리가 다를 수 있다). */
using F4 = float __attribute__ ((vector_size (16)));
using I4 = std::int32_t __attribute__ ((vector_size (16)));

inline F4 splat (float x) noexcept { return F4 { x, x, x, x }; }
inline F4 load (const float* p) noexcept { F4 v; std::memcpy (&v, p, 16); return v; }
inline void store (float* p, F4 v) noexcept { std::memcpy (p, &v, 16); }
inline F4 pick (I4 yes, F4 a, F4 b) noexcept { return (F4) ((yes & (I4) a) | (~yes & (I4) b)); }
inline F4 clamp (F4 v, float lo, float hi) noexcept { return pick (v < lo, splat (lo), pick (v > hi, splat (hi), v)); }
inline float sum (F4 v) noexcept
{
    const auto two = v + __builtin_shufflevector (v, v, 2, 3, 0, 1);
    return two[0] + two[1];
}
/** a 의 합과 b 의 합 */
inline void sums (F4 a, F4 b, float& sumA, float& sumB) noexcept
{
    const auto two = __builtin_shufflevector (a, b, 0, 1, 4, 5) + __builtin_shufflevector (a, b, 2, 3, 6, 7);
    sumA = two[0] + two[1];
    sumB = two[2] + two[3];
}
inline F4 soft (F4 x) noexcept
{
    x = clamp (x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
/** 네 줄을 행과 열을 바꿔 놓는다 */
inline void turn (F4& a, F4& b, F4& c, F4& d) noexcept
{
    const auto ab = __builtin_shufflevector (a, b, 0, 4, 1, 5), cd = __builtin_shufflevector (c, d, 0, 4, 1, 5);
    const auto ef = __builtin_shufflevector (a, b, 2, 6, 3, 7), gh = __builtin_shufflevector (c, d, 2, 6, 3, 7);
    a = __builtin_shufflevector (ab, cd, 0, 1, 4, 5);
    b = __builtin_shufflevector (ab, cd, 2, 3, 6, 7);
    c = __builtin_shufflevector (ef, gh, 0, 1, 4, 5);
    d = __builtin_shufflevector (ef, gh, 2, 3, 6, 7);
}
/** 한 바퀴(0 이상)의 사인: 11차 다항식 (float 의 끝자리까지 맞는다) */
inline F4 sine (F4 p) noexcept
{
    auto x = p - __builtin_convertvector (__builtin_convertvector (p, I4), F4);
    x = pick (x < 0.5f, x, x - 1.0f); // -0.5 … 0.5
    x = pick (x > 0.25f, 0.5f - x, pick (x < -0.25f, -0.5f - x, x));
    const auto y = x * twoPi, q = y * y;
    return y * (1.0f + q * (-0.16666667f + q * (0.0083333310f + q * (-0.00019840874f + q * (2.7525562e-6f - q * 2.3889859e-8f)))));
}

/** 바퀴 수(부호가 있어도 된다)의 사인과 코사인 */
inline void sinCos (F4 p, F4& sin, F4& cos) noexcept
{
    auto x = p - __builtin_convertvector (__builtin_convertvector (p, I4), F4);
    x = pick (x < 0.0f, x + 1.0f, x);
    sin = sine (x);
    cos = sine (x + 0.25f);
}
/** e^x (float 의 끝자리 가까이까지) */
inline F4 exp (F4 x) noexcept
{
    // 2 의 거듭제곱 (정수) 과 나머지 (-0.5 … 0.5) 로 나눈다
    const auto y = clamp (x * 1.44269504f, -126.0f, 126.0f);
    const auto whole = __builtin_convertvector (y + pick (y < 0.0f, splat (-0.5f), splat (0.5f)), I4);
    const auto f = (y - __builtin_convertvector (whole, F4)) * 0.69314718f;
    const auto part = 1.0f + f * (1.0f + f * (0.5f + f * (0.16666667f + f * (0.041666667f + f * (0.0083333333f + f * 0.0013888889f)))));
    return part * (F4) ((whole + 127) << 23);
}
/** tanh (std::tanh 와 같은 값: 오차 천만분의 몇) */
inline F4 tanh (F4 x) noexcept { return 1.0f - 2.0f / (exp (2.0f * x) + 1.0f); }
/** 밑이 2 인 로그 (0 보다 큰 값. 오차 백만분의 하나 안쪽) */
inline F4 log2 (F4 x) noexcept
{
    // 지수를 떼어 내고 나머지를 0.707 … 1.414 로 모은 다음, (m - 1) / (m + 1) 의 홀수 차수로 편다
    auto bits = (I4) x;
    const auto part = (bits & 0x7fffff) | 0x3f800000; // 1 … 2
    const auto big = (F4) part > 1.41421356f;
    const auto m = pick (big, 0.5f * (F4) part, (F4) part);
    const auto whole = __builtin_convertvector (((bits >> 23) & 255) - 127 - big, F4); // big 은 참이면 -1
    const auto t = (m - 1.0f) / (m + 1.0f), q = t * t;
    return whole + t * (2.8853900817f + q * (0.9617966939f + q * (0.5770780164f + q * (0.4121985831f + q * 0.3205988980f))));
}
/** 제곱근 (넷을 따로 적어도 컴파일러가 한 명령으로 묶는다) */
inline F4 root (F4 x) noexcept { return F4 { std::sqrt (x[0]), std::sqrt (x[1]), std::sqrt (x[2]), std::sqrt (x[3]) }; }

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
        auto y1 = F4 { z1[0], z1[1], 0.0f, 0.0f }, y2 = F4 { z2[0], z2[1], 0.0f, 0.0f };
        for (int i = 0; i < n; ++i)
        {
            const auto x = F4 { l[i], r[i], 0.0f, 0.0f }, y = b0 * x + y1;
            y1 = b1 * x - a1 * y + y2;
            y2 = b2 * x - a2 * y;
            l[i] = y[0];
            r[i] = y[1];
        }
        z1[0] = y1[0]; z1[1] = y1[1];
        z2[0] = y2[0]; z2[1] = y2[1];
    }
    /** 이어진 필터 둘을 한꺼번에 (p 를 지난 것이 q 로): q 는 한 표본 늦게 따라가며 같은 줄에 탄다 */
    static void process (Biquad& p, Biquad& q, float* l, float* r, int n) noexcept
    {
        if (n < 1)
            return;
        auto left = p.tick (0, l[0]), right = p.tick (1, r[0]);
        const auto c0 = F4 { p.b0, p.b0, q.b0, q.b0 }, c1 = F4 { p.b1, p.b1, q.b1, q.b1 }, c2 = F4 { p.b2, p.b2, q.b2, q.b2 };
        const auto d1 = F4 { p.a1, p.a1, q.a1, q.a1 }, d2 = F4 { p.a2, p.a2, q.a2, q.a2 };
        auto y1 = F4 { p.z1[0], p.z1[1], q.z1[0], q.z1[1] }, y2 = F4 { p.z2[0], p.z2[1], q.z2[0], q.z2[1] };
        auto y = F4 { left, right, 0.0f, 0.0f };
        for (int i = 1; i < n; ++i)
        {
            const auto x = __builtin_shufflevector (F4 { l[i], r[i], 0.0f, 0.0f }, y, 0, 1, 4, 5);
            y = c0 * x + y1;
            y1 = c1 * x - d1 * y + y2;
            y2 = c2 * x - d2 * y;
            l[i - 1] = y[2];
            r[i - 1] = y[3];
        }
        p.z1[0] = y1[0]; p.z1[1] = y1[1]; q.z1[0] = y1[2]; q.z1[1] = y1[3];
        p.z2[0] = y2[0]; p.z2[1] = y2[1]; q.z2[0] = y2[2]; q.z2[1] = y2[3];
        l[n - 1] = q.tick (0, y[0]);
        r[n - 1] = q.tick (1, y[1]);
    }
    /** 차례대로 모두 (꺼진 것은 건너뛴다) */
    template <size_t count>
    static void process (Biquad* const (&chain)[count], float* l, float* r, int n) noexcept
    {
        Biquad* before = nullptr;
        for (auto* b : chain)
            if (b->active)
            {
                if (before == nullptr)
                {
                    before = b;
                    continue;
                }
                process (*before, *b, l, r, n);
                before = nullptr;
            }
        if (before != nullptr)
            before->process (l, r, n);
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
        data.assign ((size_t) (n + spill), 0.0f);
        mask = n - 1;
        at = 0;
    }
    void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); }
    void push (float x) noexcept { at = (at + 1) & mask; data[(size_t) at] = x; }
    float tap (int d) const noexcept { return data[(size_t) ((at - d) & mask)]; }
    /** back: 묶음을 먼저 다 넣고 나서 읽을 때, 이 표본 뒤로 넣은 수 (아직 덜 넣었으면 음수) */
    float tap (float d, int back = 0) const noexcept
    {
        auto i = (int) d;
        const auto f = d - (float) i;
        i += back;
        const auto a = tap (i - 1), b = tap (i), c = tap (i + 1), e = tap (i + 2);
        const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }
    /** 같은 자리를 두 줄에서 (tap 과 같은 셈, 네 이웃을 한 번에 읽어서) */
    static void tapTwo (const Line& p, const Line& q, float d, int back, float& a, float& b) noexcept
    {
        const auto i = (int) d;
        const auto f = d - (float) i;
        const auto from = (p.at - i - back - 2) & p.mask;
        if (p.at != q.at || p.mask != q.mask || from + 4 > p.mask + 1)
        {
            a = p.tap (d, back);
            b = q.tap (d, back);
            return;
        }
        // { 둘 뒤, 하나 뒤, 여기, 하나 앞 } 의 몫
        const auto w = ((F4 { 0.5f, -1.5f, 1.5f, -0.5f } * f + F4 { -0.5f, 2.0f, -2.5f, 1.0f }) * f + F4 { 0.0f, 0.5f, 0.0f, -0.5f }) * f + F4 { 0.0f, 0.0f, 1.0f, 0.0f };
        sums (load (p.data.data() + from) * w, load (q.data.data() + from) * w, a, b);
    }
    float linear (float d, int back = 0) const noexcept
    {
        auto i = (int) d;
        const auto f = d - (float) i;
        i += back;
        return tap (i) * (1.0f - f) + tap (i + 1) * f;
    }
    /** 여러 표본을 한꺼번에: 넣고, d 표본 전의 것을 차례대로 꺼낸다. 꺼내는 자리는 '넣은 다음' 을 바탕으로 하므로 (마지막으로 넣은 것이 d = 0),
        n 표본을 넣은 다음 i 번째 표본의 자리에서 본 d 는 take (d + n - 1) 부터다 */
    [[gnu::always_inline]] void push (const float* x, int n) noexcept
    {
        if (const auto from = (at + 1) & mask; from + n <= mask + 1)
        {
            std::memcpy (data.data() + from, x, sizeof (float) * (size_t) n); // n 이 정해진 수면 부르지 않고 바로 베낀다
            at = (at + n) & mask;
            return;
        }
        for (int done = 0; done < n;)
        {
            const auto from = (at + 1) & mask, m = std::min (n - done, mask + 1 - from);
            std::memcpy (data.data() + from, x + done, sizeof (float) * (size_t) m);
            at = (at + m) & mask;
            done += m;
        }
    }
    [[gnu::always_inline]] void take (int d, float* out, int n) const noexcept
    {
        if (const auto from = (at - d) & mask; from + n <= mask + 1)
        {
            std::memcpy (out, data.data() + from, sizeof (float) * (size_t) n);
            return;
        }
        for (int done = 0; done < n;)
        {
            const auto from = (at - d + done) & mask, m = std::min (n - done, mask + 1 - from);
            std::memcpy (out + done, data.data() + from, sizeof (float) * (size_t) m);
            done += m;
        }
    }
    /** take 와 같은데, 이어져 있으면 베끼지 않고 그 자리를 그대로 준다 (넷씩 읽느라 n 을 셋까지 넘겨 읽어도 된다. 값은 없다) */
    const float* see (int d, int n, float* spare) const noexcept
    {
        const auto from = (at - d) & mask;
        if (from + n <= mask + 1)
            return data.data() + from;
        take (d, spare, n);
        return spare;
    }
    static constexpr int spill = 4;
    std::vector<float> data { std::vector<float> (16 + spill, 0.0f) };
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
    void restart() noexcept { p = 0.0f; }
    /** 한 표본씩 n 번 나아가며 그때그때의 자리를 적는다 (한꺼번에 곱해서 구하면 반올림이 달라 물결이 조금씩 어긋난다) */
    void walk (float* places, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            p += step;
            p -= p >= 1.0f ? 1.0f : 0.0f;
            places[i] = p;
        }
    }
    float sine (float offset = 0.0f) const noexcept { const auto q = p + offset; return std::sin (twoPi * (q - std::floor (q))); }
    float triangle (float offset = 0.0f) const noexcept { auto q = p + offset; q -= std::floor (q); return q < 0.5f ? 4.0f * q - 1.0f : 3.0f - 4.0f * q; }
    float p = 0, step = 0;
};

//==============================================================================
/** 두 배로 올렸다 내리는 반대역 필터 (전대역통과 두 갈래, 6차): 찌그러뜨릴 때 접힌 소리가 덜 난다 */
struct Halfband
{
    float up[2][2][3] {}, down[2][2][3] {};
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
        return 0.5f * (pass (x0, down[ch][1], a[1]) + pass (x1, down[ch][0], a[0]));
    }
    void clear() noexcept { std::memset (up, 0, sizeof (up)); std::memset (down, 0, sizeof (down)); }

    /** 두 채널의 두 갈래를 한꺼번에: { 왼쪽 앞 표본, 왼쪽 뒤 표본, 오른쪽 앞, 오른쪽 뒤 }.
        묶음의 처음에 꺼내고 (begin) 끝에 넣는다 (end) */
    struct Both
    {
        F4 u[3], d[3];
        explicit Both (const Halfband& h) noexcept
        {
            for (int k = 0; k < 3; ++k)
            {
                u[k] = F4 { h.up[0][0][k], h.up[0][1][k], h.up[1][0][k], h.up[1][1][k] };
                d[k] = F4 { h.down[0][1][k], h.down[0][0][k], h.down[1][1][k], h.down[1][0][k] };
            }
        }
        void end (Halfband& h) const noexcept
        {
            for (int k = 0; k < 3; ++k)
                for (int c = 0; c < 2; ++c)
                {
                    h.up[c][0][k] = u[k][2 * c];
                    h.up[c][1][k] = u[k][2 * c + 1];
                    h.down[c][1][k] = d[k][2 * c];
                    h.down[c][0][k] = d[k][2 * c + 1];
                }
        }
        static F4 pass (F4 x, F4 (&z)[3], F4 c0, F4 c1) noexcept
        {
            const auto y0 = c0 * (x - z[1]) + z[0], y1 = c1 * (y0 - z[2]) + z[1];
            z[0] = x;
            z[1] = y0;
            z[2] = y1;
            return y1;
        }
        F4 upsample (float left, float right) noexcept
        {
            return pass (F4 { left, left, right, right }, u, F4 { a[0][0], a[1][0], a[0][0], a[1][0] }, F4 { a[0][1], a[1][1], a[0][1], a[1][1] });
        }
        void downsample (F4 x, float& left, float& right) noexcept
        {
            const auto y = pass (x, d, F4 { a[1][0], a[0][0], a[1][0], a[0][0] }, F4 { a[1][1], a[0][1], a[1][1], a[0][1] });
            left = 0.5f * (y[0] + y[1]);
            right = 0.5f * (y[2] + y[3]);
        }
    };
};

} // namespace pd::sounds::dsp
