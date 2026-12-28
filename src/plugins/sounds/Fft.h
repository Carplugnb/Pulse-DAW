#pragma once

#include <complex>
#include <vector>

namespace pd::wave
{

/** 2의 거듭제곱 길이(4096 까지)의 FFT (제자리) */
inline void fft (std::vector<std::complex<float>>& a, bool inverse)
{
    const auto n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        auto bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (a[i], a[j]);
    }
    // 돌림수는 한 번만 셈해 둔다: 단마다 이어서 (단 len 의 것은 len/2 번째부터)
    static const auto turns = []
    {
        std::vector<std::complex<float>> w (4096);
        for (size_t half = 1; half <= 2048; half *= 2)
            for (size_t k = 0; k < half; ++k)
                w[half + k] = std::complex<float> (std::polar (1.0, -3.14159265358979323846 * (double) k / (double) half));
        return w;
    }();
    auto* v = reinterpret_cast<float*> (a.data());
    const auto sign = inverse ? -1.0f : 1.0f;
    for (size_t half = 1; half < n; half *= 2)
    {
        const auto* w = reinterpret_cast<const float*> (turns.data() + half);
        for (size_t i = 0; i < n; i += 2 * half)
        {
            auto* p = v + 2 * i;
            auto* q = p + 2 * half;
            for (size_t k = 0; k < half; ++k)
            {
                const auto wr = w[2 * k], wi = sign * w[2 * k + 1];
                const auto yr = q[2 * k] * wr - q[2 * k + 1] * wi, yi = q[2 * k] * wi + q[2 * k + 1] * wr;
                const auto xr = p[2 * k], xi = p[2 * k + 1];
                p[2 * k] = xr + yr;
                p[2 * k + 1] = xi + yi;
                q[2 * k] = xr - yr;
                q[2 * k + 1] = xi - yi;
            }
        }
    }
}

} // namespace pd::wave
