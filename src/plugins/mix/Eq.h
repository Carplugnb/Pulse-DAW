#pragma once

#include "../sounds/Dsp.h"
#include <atomic>

/** 이퀄라이저의 셈. 필터의 곡선을 아날로그 필터와 같은 모양으로 맞춘다: 극은 그대로 옮기고 크기를 세 곳에서 맞춘다
    (M. Vicanek, "Matched Second Order Digital Filters" 의 방식). 그래서 고음에서도 찌그러지지 않고 지연이 없다. JUCE 를 쓰지 않는다. */
namespace pd::mix
{
namespace dsp = pd::sounds::dsp;

//==============================================================================
/** 2차 필터의 계수 (a0 = 1). 낮은 주파수에서도 정확하게 배정밀도로 */
struct Coefs
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    /** 크기의 제곱. s = sin²(w / 2) */
    double power (double s) const noexcept
    {
        const auto c = 1.0 - s, both = 4.0 * s * c;
        const auto sq = [] (double v) { return v * v; };
        const auto top = sq (b0 + b1 + b2) * c + sq (b0 - b1 + b2) * s - 4.0 * b0 * b2 * both;
        const auto bottom = sq (1.0 + a1 + a2) * c + sq (1.0 - a1 + a2) * s - 4.0 * a2 * both;
        return std::max (0.0, top) / std::max (1.0e-30, bottom);
    }
    Coefs inverse() const noexcept { return { 1.0 / b0, a1 / b0, a2 / b0, b1 / b0, b2 / b0 }; }
};

namespace design
{
    constexpr double pi = 3.14159265358979323846;

    /** 아날로그 극 (각속도 w, 공명 q) 을 그대로 옮긴 분모 */
    inline void poles (Coefs& c, double w, double q) noexcept
    {
        const auto k = 0.5 / q, e = std::exp (-k * w);
        c.a2 = e * e;
        c.a1 = k <= 1.0 ? -2.0 * e * std::cos (w * std::sqrt (1.0 - k * k)) : -2.0 * e * std::cosh (w * std::sqrt (k * k - 1.0));
    }
    /** 0 Hz · 맨 위(표본화율의 절반) · s 의 자리에서 크기(제곱)를 맞춘 분자 */
    inline void zeros (Coefs& c, double s, double atZero, double atTop, double atS) noexcept
    {
        const auto r = 1.0 - s, both = 4.0 * s * r;
        const auto sq = [] (double v) { return v * v; };
        const auto a0 = sq (1.0 + c.a1 + c.a2), a1 = sq (1.0 - c.a1 + c.a2), a2 = -4.0 * c.a2;
        const auto n0 = atZero * a0, n1 = atTop * a1;
        const auto n2 = (atS * (a0 * r + a1 * s + a2 * both) - n0 * r - n1 * s) / both;
        const auto r0 = std::sqrt (n0), r1 = std::sqrt (n1), w = 0.5 * (r0 + r1);
        c.b0 = 0.5 * (w + std::sqrt (std::max (0.0, w * w + n2)));
        c.b1 = 0.5 * (r0 - r1);
        c.b2 = w - c.b0;
    }
    /** |n2 s² + n1 s + n0|², s = jx */
    inline double square (double n2, double n1, double n0, double x) noexcept
    {
        const auto re = n0 - n2 * x * x, im = n1 * x;
        return re * re + im * im;
    }

    struct At { double w, s, top; }; // 각속도 · sin²(w/2) · 맨 위 주파수가 f 의 몇 배인지
    inline At at (double f, double rate) noexcept
    {
        f = std::min (std::max (f, 1.0), rate * 0.49);
        const auto w = 2.0 * pi * f / rate, h = std::sin (w * 0.5);
        return { w, h * h, 0.5 * rate / f };
    }

    inline Coefs bell (double f, double q, double db, double rate) noexcept
    {
        const auto p = at (f, rate);
        const auto a = std::pow (10.0, std::abs (db) / 40.0);
        Coefs c;
        poles (c, p.w, a * q);
        zeros (c, p.s, 1.0, square (1.0, a / q, 1.0, p.top) / square (1.0, 1.0 / (a * q), 1.0, p.top), a * a * a * a);
        return db < 0.0 ? c.inverse() : c;
    }
    inline Coefs lowShelf (double f, double q, double db, double rate) noexcept
    {
        const auto p = at (f, rate);
        const auto a = std::pow (10.0, std::abs (db) / 40.0), k = std::sqrt (a) / q;
        Coefs c;
        poles (c, p.w / std::sqrt (a), q);
        zeros (c, p.s, a * a * a * a, a * a * square (1.0, k, a, p.top) / square (a, k, 1.0, p.top), a * a);
        return db < 0.0 ? c.inverse() : c;
    }
    inline Coefs highShelf (double f, double q, double db, double rate) noexcept
    {
        // 낮추는 것으로 만들고 뒤집는다: 올릴 때의 극은 표본화율을 넘어갈 수 있다
        const auto p = at (f, rate);
        const auto a = std::pow (10.0, -std::abs (db) / 40.0), k = std::sqrt (a) / q;
        Coefs c;
        poles (c, p.w * std::sqrt (a), q);
        zeros (c, p.s, 1.0, a * a * square (a, k, 1.0, p.top) / square (1.0, k, a, p.top), a * a);
        return db > 0.0 ? c.inverse() : c;
    }
    inline Coefs lowpass (double f, double q, double rate) noexcept
    {
        const auto p = at (f, rate);
        Coefs c;
        poles (c, p.w, q);
        zeros (c, p.s, 1.0, 1.0 / square (1.0, 1.0 / q, 1.0, p.top), q * q);
        return c;
    }
    inline Coefs highpass (double f, double q, double rate) noexcept
    {
        const auto p = at (f, rate);
        Coefs c;
        poles (c, p.w, q);
        const auto r = 1.0 - p.s;
        const auto sq = [] (double v) { return v * v; };
        const auto d = sq (1.0 + c.a1 + c.a2) * r + sq (1.0 - c.a1 + c.a2) * p.s - 16.0 * c.a2 * p.s * r;
        const auto k = q * std::sqrt (std::max (0.0, d)) / (4.0 * p.s);
        c.b0 = c.b2 = k;
        c.b1 = -2.0 * k;
        return c;
    }
    inline Coefs lowpass1 (double f, double rate) noexcept
    {
        const auto p = at (f, rate);
        const auto e = std::exp (-p.w), zero = 1.0 - e, top = (1.0 + e) / std::sqrt (1.0 + p.top * p.top);
        return { 0.5 * (zero + top), 0.5 * (zero - top), 0.0, -e, 0.0 };
    }
    inline Coefs highpass1 (double f, double rate) noexcept
    {
        const auto p = at (f, rate);
        const auto e = std::exp (-p.w), k = 0.5 * (1.0 + e) * p.top / std::sqrt (1.0 + p.top * p.top);
        return { k, -k, 0.0, -e, 0.0 };
    }
    inline Coefs notch (double f, double q, double rate) noexcept
    {
        const auto p = at (f, rate);
        Coefs c;
        poles (c, p.w, q);
        const auto k = (1.0 + c.a1 + c.a2) / (4.0 * p.s);
        c.b0 = c.b2 = k;
        c.b1 = -2.0 * k * std::cos (p.w);
        return c;
    }
} // namespace design

//==============================================================================
struct BandSettings
{
    enum Kind { bell, lowShelf, highShelf, lowCut, highCut, notch, tilt };
    enum Where { everywhere, middle, sides };
    bool on = false;
    int kind = bell;
    float freq = 1000.0f, gain = 0.0f, q = 0.71f;
    int slope = 1;            // 자르기의 가파름: 0 = 6, 1 = 12, 2 = 24, 3 = 36, 4 = 48 dB/옥타브
    float range = 0.0f;       // 소리가 커지면 이만큼까지 더 움직인다 (dB). 0 = 늘 그대로
    float threshold = -100.0f; // 움직이기 시작하는 크기 (dB). -60 아래 = 저절로 (평소보다 커지면)
    int where = everywhere;

    bool cuts() const noexcept { return kind == lowCut || kind == highCut; }
    bool moves() const noexcept { return std::abs (range) > 0.05f && ! cuts() && kind != notch; }
    /** 켜 두었지만 아무 일도 하지 않는가 */
    bool flat() const noexcept { return ! cuts() && kind != notch && std::abs (gain) < 0.02f && ! moves(); }
};

/** 이 대역의 필터들 (많아야 넷). 몇 개인지 돌려준다 */
inline int makeSections (const BandSettings& s, float gain, double rate, Coefs (&out)[4]) noexcept
{
    const auto f = (double) s.freq, q = (double) std::max (0.05f, s.q), g = (double) gain;
    switch (s.kind)
    {
        case BandSettings::lowShelf:  out[0] = design::lowShelf (f, q, g, rate); return 1;
        case BandSettings::highShelf: out[0] = design::highShelf (f, q, g, rate); return 1;
        case BandSettings::notch:     out[0] = design::notch (f, q * 2.0, rate); return 1;
        case BandSettings::tilt:
        {
            out[0] = design::highShelf (f, 0.4, g * 2.0, rate);
            const auto k = std::pow (10.0, -g / 20.0);
            out[0].b0 *= k;
            out[0].b1 *= k;
            out[0].b2 *= k;
            return 1;
        }
        case BandSettings::lowCut:
        case BandSettings::highCut:
        {
            const auto low = s.kind == BandSettings::lowCut;
            if (s.slope <= 0)
            {
                out[0] = low ? design::highpass1 (f, rate) : design::lowpass1 (f, rate);
                return 1;
            }
            // 버터워스를 2차씩 나눈 것. '폭' 을 올리면 가장 뾰족한 마디만 더 울린다
            const auto n = std::min (4, s.slope);
            for (int i = 0; i < n; ++i)
            {
                auto part = 0.5 / std::sin (design::pi * (2.0 * i + 1.0) / (4.0 * n));
                if (i == 0)
                    part *= q / 0.70710678;
                out[i] = low ? design::highpass (f, part, rate) : design::lowpass (f, part, rate);
            }
            return n;
        }
        default: out[0] = design::bell (f, q, g, rate); return 1;
    }
}

/** 이 주파수에서 몇 dB 인가 (화면의 곡선) */
inline float responseDb (const BandSettings& s, float gain, float freq, double rate) noexcept
{
    Coefs c[4];
    const auto n = makeSections (s, gain, rate, c);
    const auto h = std::sin (design::pi * std::min ((double) freq, rate * 0.4999) / rate);
    auto p = 1.0;
    for (int i = 0; i < n; ++i)
        p *= c[i].power (h * h);
    return (float) (10.0 * std::log10 (std::max (1.0e-12, p)));
}

//==============================================================================
/** 한 대역. 손잡이는 32표본마다 천천히 따라가고, 켜고 끄거나 종류를 바꿀 때는 잠깐 줄였다가 바꾼다 (딸깍 소리가 나지 않게) */
class BandRunner
{
public:
    static constexpr int step = 32;

    void prepare (double rate) noexcept
    {
        rate_ = rate;
        glide_ = (float) (1.0 - std::exp (-step / (0.012 * rate)));
        fade_ = (float) (step / (0.006 * rate));
        restart();
    }
    /** 처음부터 다시: 다음 블록의 손잡이 값에서 바로 시작한다 (앞의 값에서 미끄러져 오지 않는다) */
    void restart() noexcept
    {
        ready_ = false;
        clear();
    }
    void clear() noexcept
    {
        for (auto& s : z1_) s[0] = s[1] = 0.0;
        for (auto& s : z2_) s[0] = s[1] = 0.0;
        probe_.clear();
        power_ = average_ = 1.0e-10f;
        settled_ = 0.0f;
        offset_ = 0.0f;
    }
    void set (const BandSettings& s) noexcept
    {
        goal_ = s;
        if (! ready_)
        {
            now_ = s;
            level_ = s.on && ! s.flat() ? 1.0f : 0.0f;
            ready_ = true;
            made_ = false;
        }
    }

    /** n 은 step 까지. kl · kr = 움직이는 대역이 들을 다른 트랙의 소리 (없으면 nullptr) */
    void process (float* l, float* r, int n, const float* kl = nullptr, const float* kr = nullptr) noexcept
    {
        const auto same = now_.kind == goal_.kind && now_.slope == goal_.slope && now_.where == goal_.where;
        const auto wanted = goal_.on && ! goal_.flat() && same ? 1.0f : 0.0f;
        const auto from = level_;
        level_ += dsp::clamp (wanted - level_, -fade_, fade_);
        if (from <= 0.0f && level_ <= 0.0f)
        {
            if (! same || (goal_.on && ! goal_.flat()) || ! (now_.on == goal_.on))
            {
                now_ = goal_; // 소리가 없는 동안 바꾼다
                made_ = false;
                clear();
            }
            offset_ = 0.0f;
            return;
        }
        // 손잡이를 따라간다
        now_.freq *= std::exp2 (std::log2 (goal_.freq / now_.freq) * glide_);
        now_.q *= std::exp2 (std::log2 (goal_.q / now_.q) * glide_);
        now_.gain += (goal_.gain - now_.gain) * glide_;
        now_.range = goal_.range;
        now_.threshold = goal_.threshold;

        const auto middle = now_.where == BandSettings::middle, sides = now_.where == BandSettings::sides;
        float a[step], b[step]; // 고칠 소리: 왼쪽 · 오른쪽, 또는 가운데/양옆 하나
        const auto one = middle || sides;
        if (one)
            for (int i = 0; i < n; ++i)
                a[i] = 0.5f * (middle ? l[i] + r[i] : l[i] - r[i]);
        else
        {
            std::copy (l, l + n, a);
            std::copy (r, r + n, b);
        }
        if (kl != nullptr && kr != nullptr)
            follow (kl, kr, n, false);
        else
            follow (a, b, n, one);

        const auto gain = now_.gain + offset_;
        if (! made_ || std::abs (gain - madeGain_) > 0.01f || std::abs (now_.freq - madeFreq_) > madeFreq_ * 1.0e-4f || std::abs (now_.q - madeQ_) > madeQ_ * 1.0e-3f)
        {
            count_ = makeSections (now_, gain, rate_, coefs_);
            madeGain_ = gain;
            madeFreq_ = now_.freq;
            madeQ_ = now_.q;
            made_ = true;
        }
        int k = 0;
        for (; k + 2 <= count_; k += 2)
            runTwo (k, a, one ? a : b, n);
        if (k < count_)
            runOne (k, a, one ? a : b, n);

        const auto slope = (level_ - from) / (float) n;
        if (one)
            for (int i = 0; i < n; ++i)
            {
                const auto d = (a[i] - 0.5f * (middle ? l[i] + r[i] : l[i] - r[i])) * (from + slope * (float) (i + 1));
                l[i] += d;
                r[i] += middle ? d : -d;
            }
        else if (from >= 1.0f && level_ >= 1.0f) // 다 켜져 있으면 섞을 것이 없다
        {
            std::copy (a, a + n, l);
            std::copy (b, b + n, r);
        }
        else
            for (int i = 0; i < n; ++i)
            {
                const auto mix = from + slope * (float) (i + 1);
                l[i] += (a[i] - l[i]) * mix;
                r[i] += (b[i] - r[i]) * mix;
            }
    }

    /** 움직이는 대역이 지금 더한 양 (dB) */
    float offset() const noexcept { return offset_; }

private:
    /** 두 채널을 한꺼번에 (배정밀도 둘이 한 줄에 탄다). 한 줄만 고칠 때는 x 와 y 가 같은 곳이다 */
    using D2 = double __attribute__ ((vector_size (16)));
    struct Section
    {
        D2 b0, b1, b2, a1, a2, z1, z2;
        D2 tick (D2 x) noexcept
        {
            const auto y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    Section section (int k) const noexcept
    {
        const auto& c = coefs_[k];
        const auto both = [] (double v) { return D2 { v, v }; };
        return { both (c.b0), both (c.b1), both (c.b2), both (c.a1), both (c.a2), D2 { z1_[k][0], z1_[k][1] }, D2 { z2_[k][0], z2_[k][1] } };
    }
    void keep (int k, const Section& s) noexcept
    {
        z1_[k][0] = s.z1[0]; z1_[k][1] = s.z1[1];
        z2_[k][0] = s.z2[0]; z2_[k][1] = s.z2[1];
    }
    void runOne (int k, float* x, float* y, int n) noexcept
    {
        auto s = section (k);
        for (int i = 0; i < n; ++i)
        {
            const auto out = s.tick (D2 { (double) x[i], (double) y[i] });
            x[i] = (float) out[0];
            y[i] = (float) out[1];
        }
        keep (k, s);
    }
    /** 이어진 둘: 뒤의 것이 한 표본 늦게 따라가면 서로 기다리지 않는다 */
    void runTwo (int k, float* x, float* y, int n) noexcept
    {
        auto s = section (k), t = section (k + 1);
        const auto cut = [] (D2 v) { return D2 { (double) (float) v[0], (double) (float) v[1] }; }; // 단 사이는 배정밀도가 아니라 소리의 정밀도로
        auto between = cut (s.tick (D2 { (double) x[0], (double) y[0] }));
        for (int i = 1; i < n; ++i)
        {
            const auto next = cut (s.tick (D2 { (double) x[i], (double) y[i] }));
            const auto out = t.tick (between);
            x[i - 1] = (float) out[0];
            y[i - 1] = (float) out[1];
            between = next;
        }
        const auto out = t.tick (between);
        x[n - 1] = (float) out[0];
        y[n - 1] = (float) out[1];
        keep (k, s);
        keep (k + 1, t);
    }

    void follow (const float* a, const float* b, int n, bool one) noexcept
    {
        if (! now_.moves())
        {
            offset_ += (0.0f - offset_) * glide_;
            if (std::abs (offset_) < 0.005f)
                offset_ = 0.0f;
            settled_ = 0.0f;
            return;
        }
        // 이 대역의 크기를 잰다: 종은 그 언저리, 선반과 기울기는 그 위나 아래
        const auto shelf = now_.kind == BandSettings::lowShelf || now_.kind == BandSettings::highShelf || now_.kind == BandSettings::tilt;
        const auto high = now_.kind != BandSettings::lowShelf;
        const auto q = shelf ? 0.7f : std::max (0.3f, now_.q);
        probe_.set (now_.freq, q, (float) rate_);
        auto sum = 0.0f;
        {
            const auto ofX = shelf && high ? 1.0f : 0.0f, ofBand = ! shelf ? 1.0f / q : high ? -1.0f / q : 0.0f, ofLow = ! shelf ? 0.0f : high ? -1.0f : 1.0f;
            dsp::F4 ic1 { probe_.ic1[0], probe_.ic1[1], 0.0f, 0.0f }, ic2 { probe_.ic2[0], probe_.ic2[1], 0.0f, 0.0f }, sums {};
            for (int i = 0; i < n; ++i)
            {
                const auto x = dsp::F4 { a[i], one ? 0.0f : b[i], 0.0f, 0.0f };
                const auto v3 = x - ic2, v1 = probe_.a1 * ic1 + probe_.a2 * v3, v2 = ic2 + probe_.a2 * ic1 + probe_.a3 * v3;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                const auto y = ofX * x + ofBand * v1 + ofLow * v2;
                sums += y * y;
            }
            for (int c = 0; c < (one ? 1 : 2); ++c)
            {
                probe_.ic1[c] = ic1[c];
                probe_.ic2[c] = ic2[c];
                sum += sums[c];
            }
        }
        const auto now = sum / (float) (n * (one ? 1 : 2)) + 1.0e-12f;
        const auto cycle = 1.0f / std::max (30.0f, now_.freq);
        const auto time = now > power_ ? std::max (0.003f, cycle * 1.0f) : 0.09f + cycle * 3.0f;
        power_ += (now - power_) * (1.0f - std::exp (-(float) n / (time * (float) rate_)));
        const auto level = 10.0f * std::log10 (power_) + 3.0f;
        // 저절로: 평소의 크기보다 커지면. 소리가 없는 동안은 평소의 크기를 바꾸지 않는다
        if (level > -70.0f)
        {
            settled_ = std::min (1.0f, settled_ + (float) n / (0.6f * (float) rate_));
            const auto slow = 1.0f - std::exp (-(float) n / ((0.3f + 3.2f * settled_) * (float) rate_));
            average_ = settled_ <= 0.02f ? power_ : average_ + (power_ - average_) * slow;
        }
        const auto line = now_.threshold > -60.0f ? now_.threshold : 10.0f * std::log10 (average_) + 4.0f;
        const auto over = level - line;
        const auto most = std::abs (now_.range);
        const auto soft = over <= -4.0f ? 0.0f : over < 4.0f ? (over + 4.0f) * (over + 4.0f) / 16.0f : over;
        const auto want = most * (1.0f - std::exp (-0.7f * soft / most));
        offset_ += ((now_.range > 0.0f ? want : -want) - offset_) * std::min (1.0f, glide_ * 6.0f);
    }

    double rate_ = 48000.0;
    float glide_ = 0.05f, fade_ = 0.1f, level_ = 0.0f;
    bool ready_ = false, made_ = false;
    BandSettings goal_, now_;
    Coefs coefs_[4];
    int count_ = 1;
    double z1_[4][2] {}, z2_[4][2] {};
    float madeGain_ = 0, madeFreq_ = 1000, madeQ_ = 1;
    dsp::Svf probe_;
    float power_ = 1.0e-10f, average_ = 1.0e-10f, settled_ = 0, offset_ = 0;
};

//==============================================================================
class Equalizer
{
public:
    static constexpr int bands = 8;
    struct Settings
    {
        std::array<BandSettings, bands> band;
        float output = 0.0f;  // dB
        bool level = false;   // 고친 만큼 크기를 되돌린다
        int listen = -1;      // 이 대역만 들어 보기
    };

    void prepare (double rate) noexcept
    {
        rate_ = rate;
        for (auto& b : bands_)
            b.prepare (rate);
        clear();
    }
    void clear() noexcept
    {
        for (auto& b : bands_)
            b.restart();
        out_.reset (-1000.0f);
        listen_.clear();
        listening_ = 0.0f;
        shown_ = -1;
        makeup_ = 0.0f;
        count_ = 0;
    }

    void process (float* l, float* r, int n, const Settings& s, const float* kl = nullptr, const float* kr = nullptr) noexcept
    {
        const auto keyed = kl != nullptr && kr != nullptr;
        for (int i = 0; i < bands; ++i)
            bands_[(size_t) i].set (s.band[(size_t) i]);
        if (s.listen >= 0)
            shown_ = std::min (s.listen, bands - 1);
        const auto k = (float) (1.0 - std::exp (-BandRunner::step / (0.02 * rate_)));
        for (int at = 0; at < n; at += BandRunner::step)
        {
            const auto m = std::min (BandRunner::step, n - at);
            auto* x = l + at;
            auto* y = r + at;
            if (--count_ < 0)
            {
                count_ = 24; // 0.02초마다
                makeup_ = s.level ? -weight (s, rate_) : 0.0f;
            }
            float dry[2][BandRunner::step];
            const auto hear = s.listen >= 0 || listening_ > 0.0f;
            if (hear)
            {
                std::copy (x, x + m, dry[0]);
                std::copy (y, y + m, dry[1]);
            }
            for (auto& b : bands_)
                b.process (x, y, m, keyed ? kl + at : nullptr, keyed ? kr + at : nullptr);
            out_.to (s.output + makeup_);
            if (out_.now < -900.0f)
                out_.now = out_.goal;
            const auto before = out_.now, after = out_.next (k);
            const auto from = dsp::lin (before), to = after == before ? from : dsp::lin (after);
            if (from != 1.0f || to != 1.0f)
            for (int i = 0; i < m; ++i)
            {
                const auto g = from + (to - from) * (float) (i + 1) / (float) m;
                x[i] *= g;
                y[i] *= g;
            }
            if (hear)
            {
                const auto& b = s.band[(size_t) shown_];
                listen_.set (b.freq, std::max (1.2f, b.q * 1.5f), (float) rate_);
                const auto k2 = 1.0f / std::max (1.2f, b.q * 1.5f);
                for (int i = 0; i < m; ++i)
                {
                    listening_ = dsp::clamp (listening_ + (s.listen >= 0 ? 1.0f : -1.0f) / (0.01f * (float) rate_), 0.0f, 1.0f);
                    for (int c = 0; c < 2; ++c)
                    {
                        listen_.low (c, dry[c][i]);
                        auto& v = c == 0 ? x[i] : y[i];
                        v += (listen_.band * k2 * 1.4f - v) * listening_;
                    }
                }
            }
        }
    }
    /** 움직이는 대역이 지금 더한 양 (dB) */
    float offset (int band) const noexcept { return bands_[(size_t) band].offset(); }

    /** 고른 뒤 크기가 몇 dB 달라졌다고 느껴지는가: 귀가 잘 듣는 데를 더 치고, 음악처럼 낮은음이 많은 소리로 본다 */
    static float weight (const Settings& s, double rate) noexcept
    {
        static constexpr float at[] = { 60, 90, 130, 190, 280, 410, 600, 880, 1300, 1900, 2800, 4100, 6000, 8800, 13000 };
        static constexpr float much[] = { 0.25f, 0.45f, 0.65f, 0.85f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.05f, 1.05f, 0.9f, 0.6f, 0.35f, 0.15f };
        auto sum = 0.0, all = 0.0;
        for (size_t i = 0; i < std::size (at); ++i)
        {
            auto db = 0.0f;
            for (const auto& b : s.band)
                if (b.on && ! b.flat())
                    db += responseDb (b, b.gain, at[i], rate) * (b.where == BandSettings::sides ? 0.3f : b.where == BandSettings::middle ? 0.75f : 1.0f);
            sum += much[i] * std::pow (10.0, db * 0.1);
            all += much[i];
        }
        return (float) (10.0 * std::log10 (std::max (1.0e-6, sum / all)));
    }

private:
    double rate_ = 48000.0;
    std::array<BandRunner, bands> bands_;
    dsp::Glide out_;
    dsp::Svf listen_;
    float listening_ = 0.0f, makeup_ = 0.0f;
    int shown_ = -1, count_ = 0;
};

} // namespace pd::mix
