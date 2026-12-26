#pragma once

#include "../sounds/Dsp.h"

/** 박자에 맞춰 그린 곡선으로 소리를 움직인다: 음량 · 필터 · 좌우. 킥 트랙 없이도 '펌핑' 이 되고, 게이트 · 트레몰로 · 자동 필터도 이것 하나다.
    다른 트랙(킥)의 타격에 맞춰 한 번씩 돌릴 수도 있다. JUCE 를 쓰지 않는다. */
namespace pd::mix
{
namespace dsp = pd::sounds::dsp;

class Shaper
{
public:
    static constexpr int points = 256;
    using Curve = std::array<float, points + 1>; // 0 = 다 줄임, 1 = 그대로
    enum Trigger { beat, hit };
    struct Settings
    {
        int trigger = beat;
        double beats = 1.0;        // 한 바퀴의 길이 (박)
        double shift = 0.0;        // 앞뒤로 밀기 (바퀴)
        float volume = 1.0f, filter = 0.0f, pan = 0.0f; // 저마다 얼마나
        bool highpass = false;     // 필터: 아래를 자른다
        float ring = 0.2f;         // 필터의 울림
        float smooth = 0.004f;     // 초
        float mix = 1.0f;
        float sensitivity = 0.5f;  // 타격을 알아듣는 정도
    };

    void prepare (double rate) noexcept { rate_ = (float) rate; clear(); }
    void clear() noexcept
    {
        value_ = 1.0f;
        turn_ = 1.0;
        svf_[0].clear();
        svf_[1].clear();
        fast_ = slow_ = 0.0f;
        rest_ = 0;
        live_ = 0.0f;
        shown_ = -1.0f;
        filterOn_ = 0.0f;
    }

    static float read (const Curve& c, double at) noexcept
    {
        const auto x = (float) (at - std::floor (at)) * (float) points;
        const auto i = std::min ((int) x, points - 1);
        return c[(size_t) i] + (c[(size_t) i + 1] - c[(size_t) i]) * (x - (float) i);
    }

    /** beat = 이 블록이 시작하는 자리(박), playing 이 아니면 그대로 지나간다. kl · kr = 다른 트랙의 소리 */
    void process (float* l, float* r, const float* kl, const float* kr, int n, const Settings& s, const Curve& curve, double beat, double bpm, bool playing) noexcept
    {
        const auto perSample = bpm / 60.0 / (double) rate_ / std::max (0.01, s.beats);
        const auto hits = s.trigger == hit && kl != nullptr && kr != nullptr;
        auto at = beat / std::max (0.01, s.beats) + s.shift;
        const auto k = 1.0f - std::exp (-1.0f / (std::max (0.0003f, s.smooth) * rate_));
        const auto wake = 1.0f - std::exp (-1.0f / (0.012f * rate_));
        const auto fastUp = 1.0f - std::exp (-1.0f / (0.0008f * rate_)), fastDown = 1.0f - std::exp (-1.0f / (0.030f * rate_)), slowK = 1.0f - std::exp (-1.0f / (0.12f * rate_));
        const auto lift = 1.6f + 3.4f * (1.0f - s.sensitivity), least = dsp::lin (-18.0f - 30.0f * s.sensitivity);
        const auto works = playing || hits;
        for (int i = 0; i < n; ++i)
        {
            auto want = 1.0f;
            if (hits)
            {
                const auto x = std::max (std::abs (kl[i]), std::abs (kr[i]));
                fast_ += (x - fast_) * (x > fast_ ? fastUp : fastDown);
                slow_ += (x - slow_) * slowK;
                if (rest_ > 0)
                    --rest_;
                else if (fast_ > least && fast_ > slow_ * lift)
                {
                    turn_ = 0.0;
                    rest_ = (int) (0.09f * rate_);
                }
                want = turn_ < 1.0 ? read (curve, turn_) : read (curve, 0.99999);
                shown_ = turn_ < 1.0 ? (float) turn_ : -1.0f;
                turn_ += perSample;
            }
            else if (playing)
            {
                want = read (curve, at);
                at += perSample;
            }
            live_ += ((works ? 1.0f : 0.0f) - live_) * wake;
            value_ += (want - value_) * k;

            float x[2] = { l[i], r[i] };
            const auto down = (1.0f - value_) * live_;
            if (s.filter > 0.001f || filterOn_ > 0.001f)
            {
                filterOn_ += ((s.filter > 0.001f ? 1.0f : 0.0f) - filterOn_) * wake;
                if ((i & 15) == 0)
                {
                    const auto f = s.highpass ? 20.0f * std::exp2 (9.3f * down * s.filter) : 20000.0f * std::exp2 (-8.6f * down * s.filter);
                    for (auto& v : svf_) v.set (f, 0.6f + 5.0f * s.ring * s.ring, rate_);
                }
                for (int c = 0; c < 2; ++c)
                {
                    const auto low = svf_[c].low (c, x[c]);
                    const auto y = s.highpass ? x[c] - low - svf_[c].k * svf_[c].band : low;
                    x[c] += (y - x[c]) * filterOn_;
                }
            }
            const auto g = 1.0f - down * s.volume;
            // 좌우: 곡선이 내려간 만큼 왼쪽, 가득하면 오른쪽 (한가운데 = 절반)
            const auto side = (value_ * 2.0f - 1.0f) * s.pan * live_;
            x[0] *= g * (side > 0.0f ? 1.0f - side : 1.0f);
            x[1] *= g * (side < 0.0f ? 1.0f + side : 1.0f);
            l[i] += (x[0] - l[i]) * s.mix;
            r[i] += (x[1] - r[i]) * s.mix;
        }
        if (! hits)
            shown_ = playing ? (float) (at - std::floor (at)) : -1.0f;
        heard_ = value_;
    }
    /** 지금 곡선의 어디인가 (0…1, 멈췄으면 -1) · 그 값 (화면) */
    float position() const noexcept { return shown_; }
    float value() const noexcept { return heard_; }

private:
    float rate_ = 48000.0f, value_ = 1, live_ = 0, fast_ = 0, slow_ = 0, shown_ = -1, heard_ = 1, filterOn_ = 0;
    double turn_ = 1.0;
    int rest_ = 0;
    dsp::Svf svf_[2];
};

} // namespace pd::mix
