#pragma once

#include "Eq.h"

/** 컴프레서의 셈. 크기를 데시벨로 재어 줄일 양을 정하고, 정한 빠르기로 따라간다
    (D. Giannoulis 외, "Digital Dynamic Range Compressor Design" 의 무릎과 시정수). JUCE 를 쓰지 않는다. */
namespace pd::mix
{

/** 듣는 소리의 크기 분포 (최근 몇 초): 기준을 저절로 맞출 때 쓴다 */
class LevelMemory
{
public:
    static constexpr int bins = 90; // -80 … +9 dB
    void clear() noexcept { for (auto& b : count_) b.store (0.0f, std::memory_order_relaxed); }
    /** seconds 만큼의 크기 하나. 앞의 것은 천천히 잊는다 */
    void add (float db, float seconds) noexcept
    {
        if (db < -75.0f)
            return;
        const auto keep = 1.0f - seconds / 9.0f;
        const auto at = (int) dsp::clamp (db + 80.0f, 0.0f, (float) bins - 1.0f);
        if (++turn_ >= 16) // 잊기는 열여섯 번에 한 번씩 몰아서
        {
            turn_ = 0;
            const auto k = std::pow (keep, 16.0f);
            for (auto& b : count_)
                b.store (b.load (std::memory_order_relaxed) * k, std::memory_order_relaxed);
        }
        count_[(size_t) at].store (count_[(size_t) at].load (std::memory_order_relaxed) + seconds, std::memory_order_relaxed);
    }
    float seconds() const noexcept
    {
        auto all = 0.0f;
        for (const auto& b : count_)
            all += b.load (std::memory_order_relaxed);
        return all;
    }
    /** 분포에서 f 를 재어 평균 낸다 */
    template <typename F> float average (F&& f) const noexcept
    {
        auto sum = 0.0f, all = 0.0f;
        for (int i = 0; i < bins; ++i)
        {
            const auto c = count_[(size_t) i].load (std::memory_order_relaxed);
            sum += c * f ((float) i - 79.5f);
            all += c;
        }
        return all > 0.0f ? sum / all : 0.0f;
    }
    /** 아래에서부터 이만큼(0~1)이 있는 크기 */
    float level (float part) const noexcept
    {
        const auto want = seconds() * part;
        auto sum = 0.0f;
        for (int i = 0; i < bins; ++i)
            if ((sum += count_[(size_t) i].load (std::memory_order_relaxed)) >= want && sum > 0.0f)
                return (float) i - 79.5f;
        return 0.0f;
    }

private:
    std::array<std::atomic<float>, bins> count_ {};
    int turn_ = 0;
};

//==============================================================================
class Compressor
{
public:
    enum Style { clean, glue, punch, smooth, deess, gate };
    struct Settings
    {
        int style = clean;
        float threshold = -18.0f;  // dB
        float ratio = 3.0f;        // 20 이면 끝까지 막는다
        float attack = 0.010f, release = 0.120f; // 초
        bool autoRelease = false;  // 곡에 맞춰: 짧은 것은 금방, 오래 눌린 것은 천천히 놓는다
        float knee = 6.0f;         // dB
        float range = 40.0f;       // 가장 많이 줄이는 양 (dB)
        float makeup = 0.0f;       // dB
        bool autoMakeup = true;
        float warmth = 0.0f;       // 배음 0 … 1
        float lowCut = 20.0f;      // 듣는 소리에서 이 아래를 뺀다 (킥이 다 누르지 않게)
        float focus = 6500.0f;     // 치찰음의 자리
        float hold = 0.05f;        // 문을 열어 두는 시간
        float mix = 1.0f;
        bool key = false;          // 다른 트랙의 소리로 움직인다
        bool hearKey = false;      // 듣는 소리를 들어 보기
    };

    void prepare (double rate) noexcept
    {
        rate_ = (float) rate;
        clear();
    }
    void clear() noexcept
    {
        power_ = 0.0f;
        count_ = 0;
        gain_ = slow_ = 0.0f;
        held_ = 0.0f;
        open_ = false;
        for (auto& f : low_) f.clear();
        side_.clear();
        split_.clear();
        out_.reset (-1000.0f);
        mix_.reset (-1.0f);
        lastCut_ = lastFocus_ = -1.0f;
        shown_ = 0.0f;
        heard_ = -100.0f;
        steady_[0] = steady_[1] = 0.0f;
    }

    /** 이 크기의 소리를 얼마나 줄이는가 (dB, 0 이하). 화면의 곡선도 이것으로 그린다 */
    static float curve (const Settings& s, float level) noexcept
    {
        const auto slope = s.ratio >= 19.9f ? 1.0f : 1.0f - 1.0f / std::max (1.0f, s.ratio);
        if (s.style == gate)
        {
            const auto under = s.threshold - level;
            return under <= 0.0f ? 0.0f : -std::min (s.range, under * (s.ratio - 1.0f));
        }
        const auto over = level - s.threshold;
        // 부드럽게는 무릎이 훨씬 넓다
        const auto knee = std::max (0.01f, s.style == smooth ? std::max (18.0f, s.knee) : s.style == glue ? std::max (8.0f, s.knee) : s.knee);
        const auto x = 2.0f * over < -knee ? 0.0f : 2.0f * over <= knee ? (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee) : over;
        return -std::min (s.range, slope * x);
    }
    /** 저절로 되돌리는 크기 (dB): 기준보다 조금 위의 소리가 줄어든 만큼 */
    static float autoMakeup (const Settings& s) noexcept
    {
        if (s.style == gate || s.style == deess || s.key)
            return 0.0f;
        return -0.55f * curve (s, std::min (0.0f, s.threshold * 0.35f));
    }

    /** kl · kr 은 다른 트랙의 소리 (없으면 nullptr) */
    void process (float* l, float* r, const float* kl, const float* kr, int n, const Settings& s) noexcept
    {
        if (s.lowCut != lastCut_)
        {
            lastCut_ = s.lowCut;
            const auto c = design::highpass (std::max (10.0f, s.lowCut), 0.7071, rate_);
            low_[0].set (c);
        }
        if (s.focus != lastFocus_)
        {
            lastFocus_ = s.focus;
            side_.set (design::highpass (s.focus, 0.9, rate_));
        }
        const auto keyed = s.key && kl != nullptr && kr != nullptr;
        const auto cut = s.lowCut > 21.0f;
        const auto ess = s.style == deess, door = s.style == gate;

        // 크기를 재는 창과 빠르기: 부르는 이름마다 다르다
        const auto time = [this] (float sec) { return 1.0f - std::exp (-1.0f / (std::max (1.0e-5f, sec) * rate_)); };
        const auto window = time (s.style == glue ? 0.008f : s.style == smooth ? 0.005f : s.style == punch ? 0.0004f : 0.0015f);
        const auto fall = time (s.style == glue ? 0.008f : s.style == smooth ? 0.005f : door ? 0.010f : 0.0040f);
        const auto down = time (s.style == punch ? s.attack * 0.35f : s.style == smooth ? std::max (0.004f, s.attack) : s.attack);
        const auto up = time (s.release);
        const auto autoUp = s.autoRelease || s.style == smooth;
        const auto slowDown = time (0.14f + s.attack * 2.0f), slowUp = time (0.45f + s.release * 5.0f);

        out_.to (s.makeup + (s.autoMakeup ? autoMakeup (s) : 0.0f));
        mix_.to (s.mix);
        if (out_.now < -900.0f) out_.now = out_.goal;
        if (mix_.now < 0.0f) mix_.now = mix_.goal;
        const auto glide = 1.0f - std::exp (-(float) step / (0.02f * rate_));

        auto deepest = 0.0f, loudest = 0.0f;
        for (int at = 0; at < n; at += step)
        {
            const auto m = std::min (step, n - at);
            const auto g0 = dsp::lin (out_.now), g1 = dsp::lin (out_.next (glide));
            const auto m0 = mix_.now, m1 = mix_.next (glide);
            if (ess) // 치찰음은 그 위의 소리만 눕힌다
                split_.set (design::highShelf (s.focus * 0.72f, 0.75, std::min (-0.01f, gain_), rate_));
            for (int i = at; i < at + m; ++i)
            {
                float d[2] = { keyed ? kl[i] : l[i], keyed ? kr[i] : r[i] };
                if (cut)
                    for (int c = 0; c < 2; ++c)
                        d[c] = low_[0].tick (c, d[c]);
                if (ess)
                    for (int c = 0; c < 2; ++c)
                        d[c] = side_.tick (c, d[c]);
                const auto e = std::max (d[0] * d[0], d[1] * d[1]);
                power_ += (e - power_) * (e > power_ ? window : fall);
                loudest = std::max (loudest, power_);

                // 줄일 양은 네 표본마다 정하고, 그 사이는 따라간다
                if ((count_++ & 3) == 0)
                {
                    const auto level = 10.0f * std::log10 (power_ + 1.0e-10f) + (s.style == punch ? 0.0f : 1.5f);
                    want_ = curve (s, level);
                    if (door)
                    {
                        // 한 번 열리면 조금 작아져도 열어 둔다 (떨지 않게)
                        if (level >= s.threshold) { open_ = true; held_ = s.hold; }
                        else if (level < s.threshold - 4.0f && held_ <= 0.0f) open_ = false;
                        held_ -= 4.0f / rate_;
                        if (open_)
                            want_ = 0.0f;
                    }
                }
                if (door)
                    gain_ += (want_ - gain_) * (want_ > gain_ ? down : up); // 문은 여는 쪽이 빠르다
                else if (autoUp)
                {
                    slow_ += (want_ - slow_) * (want_ < slow_ ? slowDown : slowUp);
                    const auto goal = std::min (want_, slow_ * 0.6f);
                    gain_ += (goal - gain_) * (goal < gain_ ? down : up);
                }
                else
                    gain_ += (want_ - gain_) * (want_ < gain_ ? down : up);
                deepest = std::min (deepest, gain_);

                const auto part = (float) (i - at + 1) / (float) m;
                const auto g = fast (gain_), makeup = g0 + (g1 - g0) * part, mix = m0 + (m1 - m0) * part;
                float x[2] = { l[i], r[i] };
                for (int c = 0; c < 2; ++c)
                {
                    const auto dry = x[c];
                    auto wet = ess ? split_.tick (c, dry) : dry * g;
                    if (s.warmth > 0.001f)
                    {
                        wet = warm (wet, s.warmth, s.style == punch);
                        steady_[c] += (wet - steady_[c]) * 0.0012f; // 짝수 배음에 딸려 오는 직류를 뺀다
                        wet -= steady_[c];
                    }
                    wet *= makeup;
                    x[c] = s.hearKey ? d[c] : dry + (wet - dry) * mix;
                }
                l[i] = x[0];
                r[i] = x[1];
            }
        }
        shown_ = deepest;
        heard_ = 10.0f * std::log10 (loudest + 1.0e-10f) + (s.style == punch ? 0.0f : 1.5f);
        memory_.add (heard_, (float) n / rate_);
    }

    /** 마지막 블록에서 가장 많이 줄인 양 · 들은 크기 (dB) */
    float reduction() const noexcept { return shown_; }
    float heard() const noexcept { return heard_; }
    const LevelMemory& memory() const noexcept { return memory_; }
    void forget() noexcept { memory_.clear(); }

    /** 최근에 들은 소리를 평균 amount dB 줄이는 기준. 들은 것이 모자라면 지금 값 */
    static float suggest (const LevelMemory& m, Settings s, float amount) noexcept
    {
        if (m.seconds() < 0.6f)
            return s.threshold;
        if (s.style == gate) // 조용한 틈과 소리의 사이
        {
            const auto quiet = m.level (0.08f), loud = m.level (0.75f);
            return dsp::clamp (quiet + (loud - quiet) * 0.45f, -70.0f, -6.0f);
        }
        auto lo = -60.0f, hi = 0.0f;
        for (int i = 0; i < 14; ++i)
        {
            s.threshold = 0.5f * (lo + hi);
            const auto now = -m.average ([&s] (float level) { return curve (s, level); });
            (now > amount ? lo : hi) = s.threshold;
        }
        return 0.5f * (lo + hi);
    }

private:
    static constexpr int step = 16;
    /** 10^(db/20) 을 빠르게 (줄이는 쪽만, 오차 0.01 dB 안쪽) */
    static float fast (float db) noexcept
    {
        return db > -0.0005f ? 1.0f : std::exp2 (db * 0.16609640474f);
    }
    /** 짝수 · 홀수 배음을 조금: 크게 들어올수록 더 */
    static float warm (float x, float amount, bool hard) noexcept
    {
        const auto v = dsp::clamp (x, -1.4f, 1.4f);
        const auto third = hard ? 0.34f : 0.16f, second = hard ? 0.05f : 0.13f;
        const auto y = v - amount * third * v * v * v + amount * second * (v * v - 0.12f * std::abs (v)) * (1.0f - 0.35f * std::abs (v));
        return y + (x - v) * (1.0f - amount);
    }
    struct Pair // 두 채널 함께 도는 2차 필터
    {
        void set (const Coefs& k) noexcept { c = k; }
        void clear() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }
        float tick (int ch, float in) noexcept
        {
            const double x = in, y = c.b0 * x + z1[ch];
            z1[ch] = c.b1 * x - c.a1 * y + z2[ch];
            z2[ch] = c.b2 * x - c.a2 * y;
            return (float) y;
        }
        Coefs c;
        double z1[2] {}, z2[2] {};
    };

    float rate_ = 48000.0f, power_ = 0, gain_ = 0, slow_ = 0, want_ = 0, held_ = 0;
    bool open_ = false;
    unsigned count_ = 0;
    Pair low_[1], side_, split_;
    float lastCut_ = -1, lastFocus_ = -1, shown_ = 0, heard_ = -100;
    float steady_[2] {};
    dsp::Glide out_, mix_;
    LevelMemory memory_;
};

} // namespace pd::mix
