#pragma once

#include "../sounds/Dsp.h"

/** 딜레이의 셈: 좌우로 튀기 · 테이프 · 뒤집기 · 번지기 · 비키기 · 붙잡기. JUCE 를 쓰지 않는다. */
namespace pd::mix
{
namespace dsp = pd::sounds::dsp;

class Delay
{
public:
    enum Style { clean, tape, reverse };
    static constexpr float longest = 4.0f; // 초
    struct Settings
    {
        int style = clean;
        float left = 0.375f, right = 0.375f; // 초
        float feedback = 0.35f;    // 0 … 1.05
        float bounce = 0.0f;       // 0 = 좌우 따로, 1 = 좌우로 번갈아
        float lowCut = 120.0f, highCut = 6500.0f; // 되풀이될 때마다 깎인다
        float drive = 0.0f;
        float wow = 0.0f;          // 흔들림
        float blur = 0.0f;         // 번지기
        float duck = 0.0f;         // 원래 소리가 나는 동안 비킨다
        float width = 1.0f;
        float mix = 0.3f;
        bool freeze = false;
    };

    void prepare (double rate)
    {
        rate_ = (float) rate;
        for (auto& l : line_)
            l.resize ((int) (rate_ * (longest * 2.0f + 0.3f)));
        static constexpr float at[2][4] = { { 7.13f, 11.7f, 19.1f, 29.3f }, { 8.41f, 12.9f, 17.3f, 31.7f } };
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 4; ++i)
            {
                length_[c][i] = (int) (at[c][i] * 0.001f * rate_);
                smear_[c][i].resize (length_[c][i] + 4);
            }
        clear();
    }
    void clear() noexcept
    {
        slow_.restart();
        quick_.restart();
        for (auto& l : line_) l.clear();
        for (auto& c : smear_) for (auto& l : c) l.clear();
        for (auto& f : low_) f.clear();
        for (auto& f : high_) f.clear();
        for (int c = 0; c < 2; ++c)
        {
            now_[c] = to_[c] = -1.0f;
            fade_[c] = 1.0f;
            chunk_[c] = 0.0f;
            tail_[c] = 0.0f;
        }
        envelope_ = 0.0f;
        held_ = 0.0f;
        duck_ = 1.0f;
        mix_.reset (-1.0f);
        feedback_.reset (-1.0f);
        lastLow_ = lastHigh_ = -1.0f;
    }

    void process (float* l, float* r, int n, const Settings& s) noexcept
    {
        if (s.lowCut != lastLow_ || s.highCut != lastHigh_)
        {
            lastLow_ = s.lowCut;
            lastHigh_ = s.highCut;
            for (auto& f : low_) f.set (dsp::Biquad::Kind::highpass, s.lowCut, 0.6f, 0.0f, rate_);
            for (auto& f : high_) f.set (dsp::Biquad::Kind::lowpass, s.highCut, 0.6f, 0.0f, rate_);
        }
        const float goal[2] = { dsp::clamp (s.left, 0.001f, longest) * rate_, dsp::clamp (s.right, 0.001f, longest) * rate_ };
        for (int c = 0; c < 2; ++c)
            if (now_[c] < 0.0f)
                now_[c] = to_[c] = goal[c];
        mix_.to (s.mix);
        feedback_.to (s.feedback);
        if (mix_.now < 0.0f) mix_.now = mix_.goal;
        if (feedback_.now < 0.0f) feedback_.now = feedback_.goal;

        slow_.rate (0.43f, rate_);
        quick_.rate (5.2f, rate_);
        const auto k = 1.0f - std::exp (-1.0f / (0.02f * rate_));
        const auto slide = 1.0f - std::exp (-1.0f / (0.16f * rate_)); // 테이프: 시간을 바꾸면 음이 미끄러진다
        const auto fadeStep = 1.0f / (0.045f * rate_);
        const auto up = 1.0f - std::exp (-1.0f / (0.004f * rate_)), down = 1.0f - std::exp (-1.0f / (0.22f * rate_));
        const auto push = 1.0f + s.drive * 5.0f, back2 = 1.0f + s.drive; // 도는 동안에는 작은 소리를 키우지 않고, 나갈 때 되키운다
        const auto g = 0.68f * s.blur;
        for (int i = 0; i < n; ++i)
        {
            const float in[2] = { l[i], r[i] };
            const auto mix = mix_.next (k), feedback = feedback_.next (k);
            held_ += ((s.freeze ? 1.0f : 0.0f) - held_) * k;
            slow_.advance (1);
            quick_.advance (1);
            const auto wow = s.wow * rate_ * (0.0016f * slow_.sine() + 0.00022f * quick_.sine (0.3f)) * (s.style == tape ? 1.0f : 0.6f);

            float heard[2];
            for (int c = 0; c < 2; ++c)
            {
                const auto shake = (c == 0 ? wow : -0.8f * wow) + s.wow * rate_ * 0.002f;
                if (s.style == tape)
                {
                    now_[c] += (goal[c] - now_[c]) * slide;
                    to_[c] = now_[c];
                    fade_[c] = 1.0f;
                    heard[c] = line_[c].tap (std::max (2.0f, now_[c] + shake));
                }
                else if (s.style == reverse)
                {
                    // 앞의 조각을 거꾸로: 반씩 겹친 두 조각을 이어 붙인다
                    now_[c] = to_[c] = goal[c];
                    chunk_[c] += 1.0f / goal[c];
                    if (chunk_[c] >= 1.0f) chunk_[c] -= 1.0f;
                    const auto part = [&] (float p)
                    {
                        const auto w = std::sin (dsp::pi * p);
                        return line_[c].tap (2.0f + p * 2.0f * goal[c]) * w * w;
                    };
                    const auto other = chunk_[c] + 0.5f;
                    heard[c] = part (chunk_[c]) + part (other >= 1.0f ? other - 1.0f : other);
                }
                else
                {
                    // 깨끗하게: 시간을 바꾸면 옛 자리에서 새 자리로 겹쳐 넘어간다
                    if (fade_[c] >= 1.0f && std::abs (goal[c] - to_[c]) > 1.0f)
                    {
                        now_[c] = to_[c];
                        to_[c] = goal[c];
                        fade_[c] = 0.0f;
                    }
                    heard[c] = line_[c].tap (std::max (2.0f, to_[c] + shake));
                    if (fade_[c] < 1.0f)
                    {
                        const auto old = line_[c].tap (std::max (2.0f, now_[c] + shake));
                        heard[c] = old + (heard[c] - old) * fade_[c];
                        fade_[c] += fadeStep;
                    }
                }
                if (g > 0.001f)
                    for (int a = 0; a < 4; ++a)
                    {
                        auto& z = smear_[c][a];
                        const auto old = z.tap (length_[c][a] - 1);
                        const auto x = heard[c] - g * old;
                        z.push (x);
                        heard[c] = old + g * x;
                    }
            }

            // 되돌리기: 깎고, 살짝 찌그러뜨리고 (그래서 끝없이 커지지 않는다)
            float back[2];
            for (int c = 0; c < 2; ++c)
            {
                auto x = heard[c] + (heard[1 - c] - heard[c]) * s.bounce;
                auto y = high_[c].tick (c, low_[c].tick (c, x));
                if (s.drive > 0.001f || feedback > 0.95f)
                    y = dsp::soft (y * push) / push;
                y *= feedback;
                back[c] = y + (x - y) * held_; // 붙잡으면 깎지 않고 그대로 돈다
            }
            const auto open = 1.0f - held_;
            const auto both = 0.5f * (in[0] + in[1]) * s.bounce;
            line_[0].push ((in[0] * (1.0f - s.bounce) + both * 1.35f) * open + back[0]);
            line_[1].push (in[1] * (1.0f - s.bounce) * open + back[1]);

            const auto level = std::max (std::abs (in[0]), std::abs (in[1]));
            envelope_ += (level - envelope_) * (level > envelope_ ? up : down);
            const auto want = 1.0f - s.duck * std::min (1.0f, envelope_ * 5.0f) * 0.94f;
            duck_ += (want - duck_) * 0.002f;
            const auto m = 0.5f * (heard[0] + heard[1]), d = 0.5f * (heard[0] - heard[1]) * s.width;
            const auto wet = std::min (1.0f, 2.0f * mix) * duck_ * back2, dry = std::min (1.0f, 2.0f - 2.0f * mix); // 절반까지는 원래 소리를 그대로 둔다
            l[i] = in[0] * dry + (m + d) * wet;
            r[i] = in[1] * dry + (m - d) * wet;
            tail_[0] = std::abs (heard[0]);
            tail_[1] = std::abs (heard[1]);
        }
    }
    float tail (int c) const noexcept { return tail_[c]; }

private:
    float rate_ = 48000.0f;
    dsp::Line line_[2], smear_[2][4];
    int length_[2][4] {};
    dsp::Biquad low_[2], high_[2];
    dsp::Wave slow_, quick_;
    dsp::Glide mix_, feedback_;
    float now_[2] { -1, -1 }, to_[2] { -1, -1 }, fade_[2] { 1, 1 }, chunk_[2] {}, tail_[2] {};
    float envelope_ = 0, duck_ = 1, held_ = 0, lastLow_ = -1, lastHigh_ = -1;
};

} // namespace pd::mix
