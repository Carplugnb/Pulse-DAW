#pragma once

#include "../sounds/Dsp.h"
#include <complex>
#include <functional>
#include <memory>
#include <string>

/** 웨이브테이블: 한 주기짜리 파형을 여러 장 이어 놓고 그 사이를 오가며 읽는다.
    파형은 배음의 크기로 만들고(앱이 그 자리에서 만들어 낸다: 남의 소리를 담지 않는다), 높은 음에서 접힌 소리가 나지 않게
    반 옥타브마다 배음을 덜어 낸 표를 따로 둔다. JUCE 도 남의 코드도 쓰지 않는다. */
namespace pd::wave
{
namespace dsp = pd::sounds::dsp;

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

/** 만들어 둔 표 하나. 여러 악기가 함께 쓴다 (고치지 않는다) */
struct Table
{
    static constexpr int harmonics = 512, levels = 18, cycle = 2048;
    std::string id, name;
    int frames = 1;
    std::vector<float> data;               // [장][단] 이어서
    std::array<int, levels> offset {}, size {};
    int stride = 0;                        // 한 장의 길이
    std::vector<float> shape;              // 화면용: 장마다 128점

    /** 이 단에 남아 있는 배음 수 */
    static int harmonicsAt (int level) { return std::max (1, (int) std::floor ((float) harmonics * std::exp2 (-0.5f * (float) level))); }
    const float* at (int frame, int level) const noexcept { return data.data() + (size_t) (frame * stride + offset[(size_t) level]); }
    /** 한 표본에 step 바퀴 도는 소리에 맞는 단: 가장 높은 배음이 28 kHz(48 kHz 에서) 를 넘지 않는 것. 그 위로 접힌 것은 20 kHz 위에 떨어진다 */
    static int levelFor (float step) noexcept
    {
        const auto need = step * (float) harmonics / 0.583f;
        return need <= 1.0f ? 0 : std::min (levels - 1, (int) std::ceil (2.0f * std::log2 (need)));
    }
};

/** 한 장의 배음: 크기와 위상 (1 = 기본음) */
struct Spectrum
{
    std::array<float, (size_t) Table::harmonics + 1> amount {}, phase {}; // 위상은 바퀴 (0 = 사인)
    void set (int h, float a, float p = 0.0f) { if (h >= 1 && h <= Table::harmonics) { amount[(size_t) h] = a; phase[(size_t) h] = p; } }
    void add (int h, float a, float p = 0.0f)
    {
        if (h < 1 || h > Table::harmonics)
            return;
        const auto z = std::polar (amount[(size_t) h], phase[(size_t) h] * dsp::twoPi) + std::polar (a, p * dsp::twoPi);
        amount[(size_t) h] = std::abs (z);
        phase[(size_t) h] = std::arg (z) / dsp::twoPi;
    }
};

class Builder
{
public:
    explicit Builder (int frames)
    {
        table_ = std::make_shared<Table>();
        table_->frames = frames;
        int at = 0;
        for (int l = 0; l < Table::levels; ++l)
        {
            table_->offset[(size_t) l] = at;
            table_->size[(size_t) l] = l < 4 ? 2048 : 1024;
            at += table_->size[(size_t) l] + 1;
        }
        table_->stride = at;
        table_->data.assign ((size_t) (at * frames), 0.0f);
        table_->shape.assign ((size_t) (frames * 128), 0.0f);
    }

    /** 배음으로 한 장 */
    void frame (int f, const Spectrum& s)
    {
        std::vector<std::complex<float>> a;
        for (int l = 0; l < Table::levels; ++l)
        {
            const auto n = table_->size[(size_t) l];
            a.assign ((size_t) n, {});
            const auto most = Table::harmonicsAt (l);
            for (int h = 1; h <= most; ++h)
            {
                const auto v = s.amount[(size_t) h];
                if (v == 0.0f)
                    continue;
                // 끊긴 자리에서 울퉁불퉁하지 않게 위쪽 1/4 은 부드럽게 줄인다 (가장 낮은 단은 그대로)
                const auto x = (float) h / (float) (most + 1);
                const auto soft = x < 0.75f || most < 8 ? 1.0f : 0.5f + 0.5f * std::cos (dsp::pi * (x - 0.75f) * 4.0f * 0.8f);
                // 사인 기준: a sin(2π(h t + p)) = Im
                const auto z = std::polar (0.5f * v * soft, (s.phase[(size_t) h] - 0.25f) * dsp::twoPi);
                a[(size_t) h] = z;
                a[(size_t) (n - h)] = std::conj (z);
            }
            fft (a, true);
            auto* out = table_->data.data() + (size_t) (f * table_->stride + table_->offset[(size_t) l]);
            for (int i = 0; i < n; ++i)
                out[i] = a[(size_t) i].real();
            out[n] = out[0];
        }
    }
    /** 그린 한 주기로 한 장 (길이는 아무래도 좋다) */
    void frame (int f, const std::vector<float>& cycle)
    {
        std::vector<std::complex<float>> a ((size_t) Table::cycle);
        const auto n = (float) cycle.size();
        for (int i = 0; i < Table::cycle; ++i)
        {
            const auto x = (float) i * n / (float) Table::cycle;
            const auto k = (int) x;
            const auto part = x - (float) k;
            a[(size_t) i] = cycle[(size_t) k % cycle.size()] * (1.0f - part) + cycle[(size_t) (k + 1) % cycle.size()] * part;
        }
        fft (a, false);
        Spectrum s;
        for (int h = 1; h <= Table::harmonics; ++h)
        {
            const auto z = a[(size_t) h] * (2.0f / (float) Table::cycle);
            s.set (h, std::abs (z), std::arg (z) / dsp::twoPi + 0.25f);
        }
        frame (f, s);
    }
    void frame (int f, const std::function<float (float)>& wave)
    {
        std::vector<float> c ((size_t) Table::cycle);
        for (int i = 0; i < Table::cycle; ++i)
            c[(size_t) i] = wave ((float) i / (float) Table::cycle);
        frame (f, c);
    }

    /** 장마다 크기를 맞춘다: 꼭대기와 느껴지는 크기의 중간으로 (장을 오갈 때 크기가 출렁이지 않게) */
    std::shared_ptr<const Table> finish (std::string id, std::string name)
    {
        table_->id = std::move (id);
        table_->name = std::move (name);
        for (int f = 0; f < table_->frames; ++f)
        {
            const auto* base = table_->at (f, 0);
            const auto n = table_->size[0];
            float peak = 1.0e-6f, sum = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                peak = std::max (peak, std::abs (base[i]));
                sum += base[i] * base[i];
            }
            const auto rms = std::sqrt (sum / (float) n) + 1.0e-6f;
            const auto g = std::min (1.35f / peak, std::sqrt ((1.0f / peak) * (0.5f / rms)));
            for (int i = 0; i < table_->stride; ++i)
                table_->data[(size_t) (f * table_->stride + i)] *= g;
            for (int i = 0; i < 128; ++i)
                table_->shape[(size_t) (f * 128 + i)] = base[i * n / 128];
        }
        return table_;
    }

private:
    std::shared_ptr<Table> table_;
};

//==============================================================================
/** 앱에 있는 표의 목록과 만드는 법 */
struct Recipe
{
    const char* id;
    const char* name;
    const char* group;
    int frames;
    std::function<void (Builder&, int f, float x)> make; // x = 0 … 1 (장의 자리)
};

namespace recipe
{
inline float dice (int a, int b)
{
    auto h = (std::uint32_t) a * 374761393u + (std::uint32_t) b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffffff) / 16777216.0f;
}
inline float mix (float a, float b, float x) { return a + (b - a) * x; }
/** 배음 자리 h 를 가운데 at, 폭 width(옥타브) 의 언덕으로 */
inline float hill (float h, float at, float width) { const auto d = std::log2 (h / at) / width; return std::exp (-d * d); }
inline float saw (int h) { return 1.0f / (float) h; }
inline float square (int h) { return h % 2 == 1 ? 1.0f / (float) h : 0.0f; }
inline float triangle (int h) { return h % 2 == 1 ? ((h / 2) % 2 == 0 ? 1.0f : -1.0f) * 0.8f / (float) (h * h) : 0.0f; }

/** 모음 다섯 (아 에 이 오 우) 의 울림 자리와 크기. 낮은 남자 목소리(약 110 Hz) 의 배음 번호로 */
struct Vowel { float at[4], gain[4]; };
inline Vowel vowel (float x)
{
    static constexpr float hz[5][4] = { { 730, 1090, 2440, 3400 }, { 530, 1840, 2480, 3500 }, { 270, 2290, 3010, 3700 }, { 570, 840, 2410, 3300 }, { 300, 870, 2240, 3200 } };
    static constexpr float db[5][4] = { { 0, -5, -14, -22 }, { 0, -9, -13, -20 }, { 0, -15, -18, -22 }, { 0, -7, -24, -30 }, { 0, -12, -28, -34 } };
    const auto p = std::clamp (x, 0.0f, 1.0f) * 4.0f;
    const auto i = std::min (3, (int) p);
    const auto f = p - (float) i;
    Vowel v {};
    for (int k = 0; k < 4; ++k)
    {
        v.at[k] = mix (hz[i][k], hz[i + 1][k], f) / 110.0f;
        v.gain[k] = dsp::lin (mix (db[i][k], db[i + 1][k], f));
    }
    return v;
}
inline float voiced (int h, const Vowel& v, float width)
{
    float a = 0.0f;
    for (int k = 0; k < 4; ++k)
        a += v.gain[k] * hill ((float) h, v.at[k], width * (k == 0 ? 1.2f : 0.7f));
    return a;
}

inline const std::vector<Recipe>& all()
{
    static const std::vector<Recipe> list = {
        // ---- 기본
        { "basic", "사인 → 세모 → 톱니 → 네모", "기본", 16, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              const auto p = x * 3.0f;
              for (int h = 1; h <= Table::harmonics; ++h)
              {
                  const float w[4] = { h == 1 ? 1.0f : 0.0f, triangle (h), 0.6f * saw (h), 0.8f * square (h) };
                  const auto i = std::min (2, (int) p);
                  s.add (h, std::abs (mix (w[i], w[i + 1], p - (float) i)), mix (w[i], w[i + 1], p - (float) i) < 0.0f ? 0.5f : 0.0f);
              }
              b.frame (f, s);
          } },
        { "saw-square", "톱니 ↔ 네모", "기본", 12, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= Table::harmonics; ++h) s.set (h, mix (saw (h), 1.2f * square (h), x)); b.frame (f, s); } },
        { "sine-saw", "사인 ↔ 톱니", "기본", 16, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= Table::harmonics; ++h) s.set (h, saw (h) * (h == 1 ? 1.0f : std::pow (x, 0.25f + 1.6f / std::sqrt ((float) h)))); b.frame (f, s); } },
        { "pulse", "펄스 폭", "기본", 24, [] (Builder& b, int f, float x)
          {
              const auto w = 0.5f - 0.47f * x;
              Spectrum s;
              for (int h = 1; h <= Table::harmonics; ++h)
              {
                  const auto a = 2.0f / (dsp::pi * (float) h) * std::sin (dsp::pi * (float) h * w);
                  s.set (h, std::abs (a), 0.25f - 0.5f * (float) h * w + (a < 0.0f ? 0.5f : 0.0f));
              }
              b.frame (f, s);
          } },
        { "saw-stack", "겹친 톱니 (옥타브 · 5도)", "기본", 12, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              for (int h = 1; h <= Table::harmonics; ++h)
              {
                  auto a = saw (h);
                  if (h % 2 == 0) a += x * 1.4f * saw (h / 2) * 0.7f;
                  if (h % 3 == 0) a += std::max (0.0f, x - 0.4f) * 1.4f * saw (h / 3) * 0.6f;
                  if (h % 4 == 0) a += std::max (0.0f, x - 0.7f) * 1.6f * saw (h / 4) * 0.5f;
                  s.set (h, a);
              }
              b.frame (f, s);
          } },
        // ---- 아날로그
        { "warm-saw", "따뜻한 톱니", "아날로그", 12, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= Table::harmonics; ++h) s.set (h, saw (h) / (1.0f + std::pow ((float) h / mix (18.0f, 90.0f, x), 2.0f)), 0.03f * (dice (h, 3) - 0.5f) * std::min (1.0f, (float) h / 12.0f)); b.frame (f, s); } },
        { "worn-square", "낡은 네모", "아날로그", 12, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= Table::harmonics; ++h) s.set (h, square (h) + (h % 2 == 0 ? 0.25f * x * saw (h) : 0.0f), 0.08f * x * (dice (h, 5) - 0.5f)); b.frame (f, s); } },
        { "curved-saw", "휜 톱니", "아날로그", 16, [] (Builder& b, int f, float x)
          { const auto k = 1.0f + 5.0f * x; b.frame (f, std::function<float (float)> ([k] (float t) { return 2.0f * std::pow (t, k) - 1.0f; })); } },
        { "sync-saw", "맞물린 톱니 (싱크)", "아날로그", 32, [] (Builder& b, int f, float x)
          { const auto r = 1.0f + 6.0f * x; b.frame (f, std::function<float (float)> ([r] (float t) { const auto q = t * r; return (2.0f * (q - std::floor (q)) - 1.0f) * (1.0f - 0.35f * t); })); } },
        { "sync-square", "맞물린 네모 (싱크)", "아날로그", 32, [] (Builder& b, int f, float x)
          { const auto r = 1.0f + 5.0f * x; b.frame (f, std::function<float (float)> ([r] (float t) { const auto q = t * r; return (q - std::floor (q) < 0.5f ? 1.0f : -1.0f) * (1.0f - 0.25f * t); })); } },
        // ---- 디지털
        { "harmonics", "배음 쓸기", "디지털", 32, [] (Builder& b, int f, float x)
          { Spectrum s; const auto at = std::exp2 (x * 5.5f); for (int h = 1; h <= 200; ++h) s.set (h, (h == 1 ? 0.7f : 0.0f) + hill ((float) h, at, 0.22f), 0.25f * dice (h, 7)); b.frame (f, s); } },
        { "comb", "빗살", "디지털", 24, [] (Builder& b, int f, float x)
          { Spectrum s; const auto every = 2.0f + 14.0f * x; for (int h = 1; h <= Table::harmonics; ++h) s.set (h, saw (h) * std::pow (0.5f + 0.5f * std::cos (dsp::twoPi * ((float) h - 1.0f) / every), 3.0f)); b.frame (f, s); } },
        { "fm-1", "FM 1 : 1", "디지털", 32, [] (Builder& b, int f, float x)
          { const auto m = 7.0f * x * x; b.frame (f, std::function<float (float)> ([m] (float t) { return std::sin (dsp::twoPi * t + m * std::sin (dsp::twoPi * t)); })); } },
        { "fm-2", "FM 1 : 2", "디지털", 32, [] (Builder& b, int f, float x)
          { const auto m = 6.0f * x * x; b.frame (f, std::function<float (float)> ([m] (float t) { return std::sin (dsp::twoPi * t + m * std::sin (2.0f * dsp::twoPi * t)); })); } },
        { "fm-3", "FM 1 : 3 (종)", "디지털", 32, [] (Builder& b, int f, float x)
          { const auto m = 5.0f * x * x; b.frame (f, std::function<float (float)> ([m] (float t) { return std::sin (dsp::twoPi * t + m * std::sin (3.0f * dsp::twoPi * t)); })); } },
        { "fm-feedback", "되먹임 FM", "디지털", 24, [] (Builder& b, int f, float x)
          {
              std::vector<float> c (2048);
              float y = 0.0f, z = 0.0f;
              for (int turn = 0; turn < 3; ++turn)
                  for (int i = 0; i < 2048; ++i)
                  {
                      const auto v = std::sin (dsp::twoPi * (float) i / 2048.0f + 1.45f * x * (y + z) * 0.75f);
                      z = y;
                      y = v;
                      c[(size_t) i] = v;
                  }
              b.frame (f, c);
          } },
        { "fold", "접은 사인", "디지털", 32, [] (Builder& b, int f, float x)
          { const auto g = 1.0f + 6.0f * x; b.frame (f, std::function<float (float)> ([g] (float t) { return std::sin (g * std::sin (dsp::twoPi * t) * 1.5707963f); })); } },
        { "bits", "비트 부수기", "디지털", 16, [] (Builder& b, int f, float x)
          { const auto n = std::exp2 (4.0f - 3.0f * x); b.frame (f, std::function<float (float)> ([n] (float t) { return std::round (std::sin (dsp::twoPi * t) * n) / n; })); } },
        { "digital-vox", "유리 합창", "디지털", 24, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= 96; ++h) s.set (h, (0.9f * hill ((float) h, 2.0f, 0.8f) + 0.5f * hill ((float) h, mix (6.0f, 22.0f, x), 0.35f)) * (h % 2 == 1 ? 1.0f : mix (0.3f, 1.0f, x)), dice (h, 11)); b.frame (f, s); } },
        // ---- 목소리
        { "vowels", "모음 (아 에 이 오 우)", "목소리", 33, [] (Builder& b, int f, float x)
          { Spectrum s; const auto v = vowel (x); for (int h = 1; h <= 90; ++h) s.set (h, voiced (h, v, 0.32f) + 0.02f * saw (h)); b.frame (f, s); } },
        { "choir", "합창 (우 → 아)", "목소리", 16, [] (Builder& b, int f, float x)
          { Spectrum s; const auto v = vowel (1.0f - x); for (int h = 1; h <= 60; ++h) s.set (h, voiced (h, v, 0.5f) + 0.12f / (float) (h * h), 0.5f * dice (h, 13)); b.frame (f, s); } },
        { "throat", "목 울림", "목소리", 24, [] (Builder& b, int f, float x)
          { Spectrum s; const auto at = mix (5.0f, 18.0f, x); for (int h = 1; h <= 80; ++h) s.set (h, 0.6f * saw (h) + 1.2f * hill ((float) h, at, 0.09f) + 0.2f * hill ((float) h, 24.0f, 0.2f)); b.frame (f, s); } },
        { "talk", "말하는 베이스", "목소리", 32, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              const auto v = vowel (0.5f + 0.5f * std::sin (dsp::twoPi * (x * 0.75f - 0.25f)));
              for (int h = 1; h <= 160; ++h)
                  s.set (h, (voiced (h, v, 0.24f) + 0.06f * hill ((float) h, 60.0f, 0.6f)) * (0.7f + 0.3f * (float) (h % 2)) + (h == 1 ? 0.6f : 0.0f), 0.1f * dice (h, 17));
              b.frame (f, s);
          } },
        // ---- 거친 것
        { "growl-1", "으르렁 하나", "거친 것", 32, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              const auto a = std::exp2 (1.2f + 2.6f * x), c = std::exp2 (3.4f + 1.8f * std::sin (dsp::pi * x));
              for (int h = 1; h <= 220; ++h)
                  s.set (h, 0.55f * saw (h) + 1.0f * hill ((float) h, a, 0.16f) + 0.75f * hill ((float) h, c, 0.12f) + 0.35f * hill ((float) h, c * 1.9f, 0.1f), 0.35f * dice (h, 19) * x);
              b.frame (f, s);
          } },
        { "growl-2", "으르렁 둘", "거친 것", 32, [] (Builder& b, int f, float x)
          {
              const auto m = 1.0f + 5.0f * x, r = 2.0f + 3.0f * (float) ((int) (x * 3.99f));
              b.frame (f, std::function<float (float)> ([m, r, x] (float t)
              {
                  const auto y = std::sin (dsp::twoPi * t + m * std::sin (dsp::twoPi * t * r) * (0.5f + 0.5f * std::cos (dsp::twoPi * t)));
                  return std::tanh (y * (1.2f + 3.0f * x));
              }));
          } },
        { "growl-3", "으르렁 셋 (금속)", "거친 것", 32, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              for (int h = 1; h <= 300; ++h)
                  s.set (h, saw (h) * 0.8f + 0.7f * std::pow (0.5f + 0.5f * std::cos (dsp::twoPi * ((float) h * mix (0.11f, 0.29f, x))), 6.0f) / std::sqrt ((float) h), 0.5f * dice (h, 23));
              b.frame (f, s);
          } },
        { "razor", "면도날", "거친 것", 24, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= Table::harmonics; ++h) s.set (h, (1.0f / std::pow ((float) h, mix (1.0f, 0.55f, x))) * (h % 7 == 0 ? 1.0f - x : 1.0f), 0.5f * x * dice (h, 29)); b.frame (f, s); } },
        { "hoover", "후버", "거친 것", 16, [] (Builder& b, int f, float x)
          {
              const auto w = 0.5f - 0.38f * x;
              b.frame (f, std::function<float (float)> ([w] (float t)
              {
                  const auto q = t * 2.0f - std::floor (t * 2.0f);
                  return 0.6f * (2.0f * t - 1.0f) + (q < w ? 0.5f : -0.5f) * (t < 0.5f ? 1.0f : 0.4f);
              }));
          } },
        // ---- 종 · 쇠
        { "bell", "종", "종 · 쇠", 16, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              static constexpr int at[] = { 1, 2, 3, 5, 7, 11, 16, 19, 25, 31 };
              for (int k = 0; k < 10; ++k)
                  s.add (at[k], std::pow (mix (0.42f, 0.86f, x), (float) k), dice (k, 31));
              b.frame (f, s);
          } },
        { "metal", "쇠막대", "종 · 쇠", 16, [] (Builder& b, int f, float x)
          { Spectrum s; for (int k = 0; k < 14; ++k) s.add ((int) std::lround (std::pow ((float) k + 1.0f, 1.55f + 0.35f * x)), std::pow (0.8f, (float) k), dice (k, 37)); b.frame (f, s); } },
        { "glass", "유리", "종 · 쇠", 16, [] (Builder& b, int f, float x)
          { Spectrum s; s.set (1, 1.0f); for (int h = 2; h <= 64; ++h) s.set (h, dice (h, 41) < 0.22f ? 0.55f * hill ((float) h, mix (5.0f, 26.0f, x), 0.9f) : 0.0f, dice (h, 43)); b.frame (f, s); } },
        // ---- 악기 닮은 것
        { "organ", "오르간 막대", "악기", 24, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              static constexpr int pipes[] = { 1, 2, 3, 4, 6, 8, 10, 12, 16 };
              for (int k = 0; k < 9; ++k)
                  s.add (pipes[k], std::clamp (x * 9.0f - (float) k + 1.0f, 0.0f, 1.0f) * (k == 0 ? 1.0f : 0.75f));
              b.frame (f, s);
          } },
        { "reed", "홑리드 (홀수 배음)", "악기", 16, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= 60; ++h) s.set (h, (h % 2 == 1 ? 1.0f : 0.08f + 0.35f * x) * std::pow ((float) h, -mix (1.6f, 0.8f, x)) * (1.0f + 1.2f * hill ((float) h, 9.0f, 0.4f) * x)); b.frame (f, s); } },
        { "double-reed", "겹리드 (태평소 닮은)", "악기", 16, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= 70; ++h) s.set (h, 0.35f / std::sqrt ((float) h) * (0.25f + 1.4f * hill ((float) h, mix (3.5f, 5.0f, x), 0.5f) + 0.9f * hill ((float) h, mix (9.0f, 14.0f, x), 0.3f))); b.frame (f, s); } },
        { "string", "줄 (활로 긋는)", "악기", 16, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= 120; ++h) s.set (h, saw (h) * (0.55f + 0.9f * hill ((float) h, 3.0f, 0.5f) + mix (0.2f, 1.1f, x) * hill ((float) h, 11.0f, 0.5f)), 0.12f * dice (h, 47)); b.frame (f, s); } },
        { "pluck", "뜯은 줄 (뜯는 자리)", "악기", 24, [] (Builder& b, int f, float x)
          { Spectrum s; const auto at = mix (0.5f, 0.06f, x); for (int h = 1; h <= 160; ++h) s.set (h, std::abs (std::sin (dsp::pi * (float) h * at)) / std::pow ((float) h, 1.3f), std::sin (dsp::pi * (float) h * at) < 0.0f ? 0.5f : 0.0f); b.frame (f, s); } },
        { "brass", "금관 (여리게 → 세게)", "악기", 24, [] (Builder& b, int f, float x)
          { Spectrum s; const auto top = std::exp2 (1.0f + 4.6f * x); for (int h = 1; h <= 120; ++h) s.set (h, std::pow ((float) h, -0.55f) * std::exp (-(float) (h - 1) / top) * (1.0f + 0.5f * hill ((float) h, 5.0f, 0.5f))); b.frame (f, s); } },
        { "epiano", "일렉 피아노 (여리게 → 세게)", "악기", 16, [] (Builder& b, int f, float x)
          { const auto m = 0.15f + 1.7f * x; b.frame (f, std::function<float (float)> ([m, x] (float t) { return std::sin (dsp::twoPi * t + m * std::sin (dsp::twoPi * t)) + 0.12f * x * std::sin (dsp::twoPi * t * 14.0f); })); } },
        // ---- 8비트
        { "chip", "8비트 펄스 (12.5 · 25 · 50)", "8비트", 3, [] (Builder& b, int f, float)
          { const float w[] = { 0.125f, 0.25f, 0.5f }; const auto d = w[f]; b.frame (f, std::function<float (float)> ([d] (float t) { return t < d ? 1.0f : -1.0f; })); } },
        { "chip-triangle", "8비트 세모 (열여섯 칸)", "8비트", 4, [] (Builder& b, int f, float)
          { const auto n = f == 0 ? 15.0f : f == 1 ? 7.0f : f == 2 ? 5.0f : 3.0f; b.frame (f, std::function<float (float)> ([n] (float t) { const auto v = t < 0.5f ? t * 2.0f : 2.0f - t * 2.0f; return std::round (v * n) / n * 2.0f - 1.0f; })); } },
        // ---- 잡음 섞인 것
        { "dust", "먼지 (고르지 않은 배음)", "질감", 24, [] (Builder& b, int f, float x)
          { Spectrum s; for (int h = 1; h <= 256; ++h) s.set (h, saw (h) * mix (1.0f, 2.2f * dice (h, 53 + f / 3), x), dice (h, 59) * x); b.frame (f, s); } },
        { "air", "바람", "질감", 16, [] (Builder& b, int f, float x)
          { Spectrum s; s.set (1, 1.0f - 0.7f * x); for (int h = 8; h <= 400; ++h) s.set (h, 0.16f * dice (h, 61 + f) * hill ((float) h, mix (40.0f, 120.0f, x), 1.2f), dice (h, 67 + f)); b.frame (f, s); } },
        { "drift", "별빛", "질감", 32, [] (Builder& b, int f, float x)
          {
              Spectrum s;
              for (int h = 1; h <= 48; ++h)
              {
                  const auto turn = 0.5f + 0.5f * std::sin (dsp::twoPi * (x * (1.0f + std::floor (3.0f * dice (h, 71))) + dice (h, 73)));
                  s.set (h, turn * turn / std::pow ((float) h, 0.8f), dice (h, 79));
              }
              b.frame (f, s);
          } },
    };
    return list;
}
} // namespace recipe

} // namespace pd::wave
