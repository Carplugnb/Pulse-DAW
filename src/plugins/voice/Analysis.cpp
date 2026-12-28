// 녹음한 목소리를 나누는 곳: WORLD (third_party/world, BSD) 로 재고, 우리 꼴(Frame)로 줄여 적는다. JUCE 를 쓰지 않는다.
#include "Analysis.h"
#include "../../../third_party/world/src/world/cheaptrick.h"
#include "../../../third_party/world/src/world/d4c.h"
#include "../../../third_party/world/src/world/harvest.h"

namespace pd::voice
{
namespace
{
constexpr int reference = 48000; // Frame 의 굵기는 이 표본화율의 주파수 축으로 적는다

/** 표본화율 바꾸기 (sinc 32점). 분석에만 쓴다 */
std::vector<double> resample (const float* s, int n, double rate)
{
    if (std::abs (rate - reference) < 0.5)
        return { s, s + n };
    const auto step = rate / reference, cut = std::min (1.0, reference / rate) * 0.95;
    std::vector<double> out ((size_t) std::max (1.0, std::floor (n / step)));
    constexpr int half = 16;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const auto at = (double) i * step;
        const auto centre = (int) std::floor (at);
        auto sum = 0.0;
        for (int k = centre - half + 1; k <= centre + half; ++k)
        {
            if (k < 0 || k >= n)
                continue;
            const auto x = at - k;
            const auto window = 0.5 + 0.5 * std::cos (3.14159265358979 * x / half);
            const auto y = 3.14159265358979 * x * cut;
            sum += s[k] * window * cut * (std::abs (y) < 1.0e-9 ? 1.0 : std::sin (y) / y);
        }
        out[i] = sum;
    }
    return out;
}

/** WORLD 가 바라는 [장][칸] 표 */
struct Grid
{
    Grid (int frames, int bins) : cells ((size_t) frames * (size_t) bins), rows ((size_t) frames)
    {
        for (int i = 0; i < frames; ++i)
            rows[(size_t) i] = cells.data() + (size_t) i * (size_t) bins;
    }
    std::vector<double> cells;
    std::vector<double*> rows;
};
}

std::shared_ptr<Sound> analyse (const float* samples, int count, double rate, const Cut& cut)
{
    if (samples == nullptr || count < 64 || rate < 8000.0)
        return {};
    const auto total = count / rate;
    const auto from = std::min (std::max (0.0, cut.from), total);
    const auto length = std::min (cut.length > 0.0 ? cut.length : total - from, total - from);
    if (length < 0.02)
        return {};
    // 앞뒤로 조금 더 넣어 재면 가장자리가 덜 흔들린다
    constexpr double margin = 0.06;
    const auto first = (int) (std::max (0.0, from - margin) * rate), last = std::min (count, (int) ((from + length + margin) * rate));
    const auto x = resample (samples + first, last - first, rate);
    const auto lead = from - first / rate;
    const auto n = (int) x.size();

    HarvestOption h;
    InitializeHarvestOption (&h);
    h.frame_period = frameSeconds * 1000.0;
    h.f0_floor = 55.0;
    h.f0_ceil = 1100.0;
    const auto frames = GetSamplesForHarvest (reference, n, h.frame_period);
    std::vector<double> times ((size_t) frames), f0 ((size_t) frames);
    Harvest (x.data(), n, reference, &h, times.data(), f0.data());

    CheapTrickOption c;
    InitializeCheapTrickOption (reference, &c);
    c.f0_floor = 71.0;
    c.fft_size = Synth::smallest;
    const auto bins = c.fft_size / 2 + 1;
    Grid power (frames, bins), breath (frames, bins);
    CheapTrick (x.data(), n, reference, times.data(), f0.data(), frames, &c, power.rows.data());
    D4COption d;
    InitializeD4COption (&d);
    d.threshold = 0.85;
    D4C (x.data(), n, reference, times.data(), f0.data(), frames, c.fft_size, &d, breath.rows.data());

    auto out = std::make_shared<Sound>();
    out->before = (float) std::min (std::max (0.0, cut.before), length);
    out->overlap = (float) std::max (0.0, cut.overlap);
    out->fixed = (float) std::min (std::max (cut.fixed, 0.02), std::max (0.02, length - 0.02));
    std::vector<std::complex<float>> work ((size_t) c.fft_size);
    const auto start = (int) std::lround (lead / frameSeconds), wanted = std::max (2, (int) std::floor (length / frameSeconds));
    for (int i = 0; i < wanted; ++i)
    {
        const auto at = std::min (frames - 1, start + i);
        const auto* p = power.rows[(size_t) at];
        const auto* b = breath.rows[(size_t) at];
        for (int k = 0; k < bins; ++k)
        {
            const auto l = (float) (0.5 * std::log (p[k] + 1.0e-14));
            work[(size_t) k] = l;
            if (k > 0 && k < bins - 1)
                work[(size_t) (c.fft_size - k)] = l;
        }
        wave::fft (work, true);
        Frame f;
        for (int k = 0; k < cepstrumSize; ++k)
        {
            const auto taper = k < cepstrumSize * 3 / 4 ? 1.0f : 0.5f + 0.5f * std::cos (3.14159265f * (float) (k - cepstrumSize * 3 / 4) / (float) (cepstrumSize / 4));
            f.shape[(size_t) k] = work[(size_t) k].real() / (float) c.fft_size * taper;
        }
        for (int band = 0; band < breathBands; ++band)
        {
            const auto centre = (int) (3000.0 * (band + 1) * c.fft_size / reference), around = (int) (1000.0 * c.fft_size / reference);
            auto sum = 0.0;
            for (int k = centre - around; k <= centre + around; ++k)
                sum += b[k] * b[k];
            f.breath[(size_t) band] = (float) std::min (1.0, std::sqrt (sum / (2 * around + 1)));
        }
        f.pitch = (float) f0[(size_t) at];
        if (f.pitch <= 0.0f)
            f.breath.fill (1.0f);
        out->frames.push_back (f);
    }
    out->measure();
    return out;
}
} // namespace pd::voice
