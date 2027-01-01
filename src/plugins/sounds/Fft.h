#pragma once

#include "Dsp.h"
#include <complex>
#include <vector>

/** 2의 거듭제곱 길이(4096 까지)의 푸리에 변환. 네 갈래로 나누며 자리를 저절로 맞추는 짜임이다
    (Stockham 의 auto-sort FFT, radix-4: W. T. Cochran 외 1967). 실수부와 허수부를 따로 두고 네 값씩 한꺼번에 셈한다. */
namespace pd::wave
{

namespace fftparts
{
using sounds::dsp::F4, sounds::dsp::load, sounds::dsp::store;
constexpr int longest = 4096;
/** 거꾸로 된 차례로 읽기: p[0], p[-1], p[-2], p[-3] */
inline F4 back (const float* p) noexcept { const auto v = load (p - 3); return __builtin_shufflevector (v, v, 3, 2, 1, 0); }
/** 짝수 번째와 홀수 번째로 가르기 · 다시 끼우기 (넷의 배수가 아닌 짧은 것은 하나씩) */
inline void part (const float* x, float* even, float* odd, int n) noexcept
{
    int i = 0;
    for (; i + 4 <= n; i += 4)
    {
        const auto a = load (x + 2 * i), b = load (x + 2 * i + 4);
        store (even + i, __builtin_shufflevector (a, b, 0, 2, 4, 6));
        store (odd + i, __builtin_shufflevector (a, b, 1, 3, 5, 7));
    }
    for (; i < n; ++i)
    {
        even[i] = x[2 * i];
        odd[i] = x[2 * i + 1];
    }
}
inline void join (const float* even, const float* odd, float* x, int n) noexcept
{
    int i = 0;
    for (; i + 4 <= n; i += 4)
    {
        const auto a = load (even + i), b = load (odd + i);
        store (x + 2 * i, __builtin_shufflevector (a, b, 0, 4, 1, 5));
        store (x + 2 * i + 4, __builtin_shufflevector (a, b, 2, 6, 3, 7));
    }
    for (; i < n; ++i)
    {
        x[2 * i] = even[i];
        x[2 * i + 1] = odd[i];
    }
}

/** 돌림수: 길이 n 의 단이 쓰는 e^(-2πi p·j/n) (j = 1, 2, 3, p < n/4). 한 번만 셈해 둔다 */
struct Turns
{
    std::vector<float> re[3], im[3];
    static constexpr int from (int n) noexcept { return n / 4; } // 단 n 의 것은 n/4 번째부터 n/4 개
    Turns()
    {
        for (int j = 0; j < 3; ++j)
        {
            re[j].assign ((size_t) longest, 1.0f);
            im[j].assign ((size_t) longest, 0.0f);
            for (int n = 4; n <= 2 * longest; n *= 2) // 실수 변환이 두 배 길이의 것을 쓴다
                for (int p = 0; p < n / 4; ++p)
                {
                    const auto a = -2.0 * 3.14159265358979323846 * (double) p * (j + 1) / n;
                    re[j][(size_t) (from (n) + p)] = (float) std::cos (a);
                    im[j][(size_t) (from (n) + p)] = (float) std::sin (a);
                }
        }
    }
    static const Turns& get() { static const Turns t; return t; }
};

/** 길이 n 을 (re, im) 에서 바꿔 (re, im) 에 둔다. work 는 같은 크기의 빈 자리 둘. sign: 바로 = 1, 거꾸로 = -1 */
inline void transform (float* re, float* im, float* workRe, float* workIm, int n, float sign) noexcept
{
    using namespace sounds::dsp;
    const auto& turns = Turns::get();
    auto *xr = re, *xi = im, *yr = workRe, *yi = workIm;
    int length = n, stride = 1;
    for (; length >= 4; length /= 4, stride *= 4)
    {
        const auto m = length / 4;
        const float *w[3], *v[3];
        for (int j = 0; j < 3; ++j)
        {
            w[j] = turns.re[j].data() + Turns::from (length);
            v[j] = turns.im[j].data() + Turns::from (length);
        }
        /** 네 갈래를 한 번에: 더하고 빼고, 돌린다 */
        const auto cross = [sign] (const F4 (&r)[4], const F4 (&i)[4], const F4 (&wr)[3], const F4 (&wi)[3], F4 (&outR)[4], F4 (&outI)[4])
        {
            const auto acR = r[0] + r[2], acI = i[0] + i[2], amR = r[0] - r[2], amI = i[0] - i[2];
            const auto bdR = r[1] + r[3], bdI = i[1] + i[3];
            const auto jR = (i[3] - i[1]) * sign, jI = (r[1] - r[3]) * sign; // j (b - d)
            const F4 sr[3] = { amR - jR, acR - bdR, amR + jR }, si[3] = { amI - jI, acI - bdI, amI + jI };
            outR[0] = acR + bdR;
            outI[0] = acI + bdI;
            for (int j = 0; j < 3; ++j)
            {
                outR[j + 1] = sr[j] * wr[j] - si[j] * wi[j] * sign;
                outI[j + 1] = sr[j] * wi[j] * sign + si[j] * wr[j];
            }
        };
        F4 r[4], i[4], wr[3], wi[3], outR[4], outI[4];
        if (stride == 1 && m >= 4)
        {
            for (int p = 0; p < m; p += 4)
            {
                for (int j = 0; j < 4; ++j) { r[j] = load (xr + p + j * m); i[j] = load (xi + p + j * m); }
                for (int j = 0; j < 3; ++j) { wr[j] = load (w[j] + p); wi[j] = load (v[j] + p); }
                cross (r, i, wr, wi, outR, outI);
                turn (outR[0], outR[1], outR[2], outR[3]);
                turn (outI[0], outI[1], outI[2], outI[3]);
                for (int j = 0; j < 4; ++j) { store (yr + 4 * (p + j), outR[j]); store (yi + 4 * (p + j), outI[j]); }
            }
        }
        else if (stride >= 4)
        {
            for (int p = 0; p < m; ++p)
            {
                for (int j = 0; j < 3; ++j) { wr[j] = splat (w[j][p]); wi[j] = splat (v[j][p]); }
                const auto from = stride * p, to = stride * 4 * p;
                for (int q = 0; q < stride; q += 4)
                {
                    for (int j = 0; j < 4; ++j) { r[j] = load (xr + from + j * stride * m + q); i[j] = load (xi + from + j * stride * m + q); }
                    cross (r, i, wr, wi, outR, outI);
                    for (int j = 0; j < 4; ++j) { store (yr + to + j * stride + q, outR[j]); store (yi + to + j * stride + q, outI[j]); }
                }
            }
        }
        else // 아주 짧은 것 (n = 4, 8)
        {
            for (int p = 0; p < m; ++p)
            {
                for (int j = 0; j < 4; ++j) { r[j] = splat (xr[p + j * m]); i[j] = splat (xi[p + j * m]); }
                for (int j = 0; j < 3; ++j) { wr[j] = splat (w[j][p]); wi[j] = splat (v[j][p]); }
                cross (r, i, wr, wi, outR, outI);
                for (int j = 0; j < 4; ++j) { yr[4 * p + j] = outR[j][0]; yi[4 * p + j] = outI[j][0]; }
            }
        }
        std::swap (xr, yr);
        std::swap (xi, yi);
    }
    if (length == 2)
    {
        for (int q = 0; q < stride; ++q)
        {
            const auto ar = xr[q], ai = xi[q], br = xr[q + stride], bi = xi[q + stride];
            yr[q] = ar + br; yi[q] = ai + bi;
            yr[q + stride] = ar - br; yi[q + stride] = ai - bi;
        }
        std::swap (xr, yr);
        std::swap (xi, yi);
    }
    if (xr != re)
    {
        std::memcpy (re, xr, sizeof (float) * (size_t) n);
        std::memcpy (im, xi, sizeof (float) * (size_t) n);
    }
}
} // namespace fftparts

/** 제자리 (되돌릴 때 길이로 나누지 않는다) */
inline void fft (std::vector<std::complex<float>>& a, bool inverse)
{
    const auto n = (int) a.size();
    if (n < 2)
        return;
    alignas (16) float re[fftparts::longest], im[fftparts::longest], workRe[fftparts::longest], workIm[fftparts::longest];
    for (int i = 0; i < n; ++i)
    {
        re[i] = a[(size_t) i].real();
        im[i] = a[(size_t) i].imag();
    }
    fftparts::transform (re, im, workRe, workIm, n, inverse ? -1.0f : 1.0f);
    for (int i = 0; i < n; ++i)
        a[(size_t) i] = { re[i], im[i] };
}

/** 실수 n 개 → 배음 0 … n/2 (re · im 에 n/2 + 1 개씩). 반 길이의 변환 하나로 한다 (보통 것의 절반) */
inline void realToBins (const float* x, float* re, float* im, int n) noexcept
{
    const auto half = n / 2;
    alignas (16) float zr[fftparts::longest / 2 + 1], zi[fftparts::longest / 2 + 1], workRe[fftparts::longest / 2], workIm[fftparts::longest / 2];
    fftparts::part (x, zr, zi, half);
    fftparts::transform (zr, zi, workRe, workIm, half, 1.0f);
    zr[half] = zr[0];
    zi[half] = zi[0];
    // 짝수 번째 표본의 것과 홀수 번째 표본의 것으로 갈라, 홀수 쪽을 한 표본만큼 돌려 더한다
    const auto& turns = fftparts::Turns::get();
    const auto *c = turns.re[1].data() + fftparts::Turns::from (2 * n), *s = turns.im[1].data() + fftparts::Turns::from (2 * n); // e^(-2πik/n)
    const auto one = [] (auto r, auto i, auto farR, auto farI, auto cos, auto sin, auto& outR, auto& outI)
    {
        const auto evenR = 0.5f * (r + farR), evenI = 0.5f * (i - farI), oddR = 0.5f * (i + farI), oddI = 0.5f * (farR - r);
        outR = evenR + oddR * cos - oddI * sin;
        outI = evenI + oddR * sin + oddI * cos;
    };
    int k = 0;
    for (; k + 4 <= half; k += 4)
    {
        using namespace fftparts;
        F4 outR, outI;
        one (load (zr + k), load (zi + k), back (zr + half - k), back (zi + half - k), load (c + k), load (s + k), outR, outI);
        store (re + k, outR);
        store (im + k, outI);
    }
    for (; k < half; ++k)
        one (zr[k], zi[k], zr[half - k], zi[half - k], c[k], s[k], re[k], im[k]);
    re[half] = zr[0] - zi[0];
    im[half] = 0.0f;
}

/** 배음 0 … n/2 → 실수 n 개 (길이로 나누지 않는다). 나머지 절반은 켤레로 본다 */
inline void binsToReal (const float* re, const float* im, float* x, int n) noexcept
{
    const auto half = n / 2;
    alignas (16) float zr[fftparts::longest / 2], zi[fftparts::longest / 2], workRe[fftparts::longest / 2], workIm[fftparts::longest / 2];
    const auto& turns = fftparts::Turns::get();
    const auto *c = turns.re[1].data() + fftparts::Turns::from (2 * n), *s = turns.im[1].data() + fftparts::Turns::from (2 * n);
    const auto one = [] (auto r, auto i, auto farR, auto farI, auto cos, auto sin, auto& outR, auto& outI)
    {
        const auto evenR = r + farR, evenI = i - farI, dR = r - farR, dI = i + farI;
        outR = evenR - (dI * cos - dR * sin);
        outI = evenI + (dR * cos + dI * sin);
    };
    int k = 0;
    for (; k + 4 <= half; k += 4)
    {
        using namespace fftparts;
        F4 outR, outI;
        one (load (re + k), load (im + k), back (re + half - k), back (im + half - k), load (c + k), load (s + k), outR, outI);
        store (zr + k, outR);
        store (zi + k, outI);
    }
    for (; k < half; ++k)
        one (re[k], im[k], re[half - k], im[half - k], c[k], s[k], zr[k], zi[k]);
    fftparts::transform (zr, zi, workRe, workIm, half, -1.0f);
    fftparts::join (zr, zi, x, half);
}

} // namespace pd::wave
