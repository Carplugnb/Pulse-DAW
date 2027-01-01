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
        low_.clear();
        high_.clear();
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
            low_.set (dsp::Biquad::Kind::highpass, s.lowCut, 0.6f, 0.0f, rate_);
            high_.set (dsp::Biquad::Kind::lowpass, s.highCut, 0.6f, 0.0f, rate_);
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
        const Pace pace { k, slide, fadeStep, up, down };
        // 한 묶음 안에서는 줄에서 먼저 다 읽고 나중에 적는다: 가장 짧은 딜레이도 묶음보다 길다
        const auto most = std::max (1, std::min (chunk, (int) (0.001f * rate_) - 4));
        for (int at = 0; at < n;)
        {
            auto m = std::min (most, n - at);
            if (s.style == reverse)
                // 뒤집기는 조각이 새로 시작할 때 바로 앞을 읽는다: 그 자리에서 묶음을 끊는다 (그 뒤로는 두 배로 멀어지므로 괜찮다)
                for (int c = 0; c < 2; ++c)
                    for (const auto end : { 0.5f, 1.0f })
                        if (const auto left = (end - chunk_[c]) * goal[c]; left >= 0.0f)
                            m = std::min (m, std::max (1, (int) left - 1));
            slice (l + at, r + at, m, s, goal, pace);
            at += m;
        }
    }
    float tail (int c) const noexcept { return tail_[c]; }

private:
    static constexpr int chunk = 32;
    struct Pace { float k, slide, fadeStep, up, down; };

    /** 지연 줄에서 i 번째 표본이 읽을 자리 at[i] 를 차례대로. 아직 이 묶음을 넣기 전이다 */
    static void read (const dsp::Line& line, const float* at, bool still, float* out, int n) noexcept
    {
        if (! still)
        {
            for (int i = 0; i < n; ++i)
                out[i] = line.tap (at[i], -i);
            return;
        }
        // 자리가 그대로면 네 이웃의 몫도 그대로: 한꺼번에 곱해 더한다
        const auto whole = (int) at[0];
        const auto f = at[0] - (float) whole;
        float spare[chunk + 3];
        const auto* x = line.see (whole + 2, n + 3, spare); // 둘 뒤 · 하나 뒤 · 여기 · 하나 앞
        const auto w0 = ((-0.5f + 0.5f * f) * f) * f, w1 = ((2.0f - 1.5f * f) * f + 0.5f) * f, w2 = ((-2.5f + 1.5f * f) * f) * f + 1.0f, w3 = ((1.0f - 0.5f * f) * f - 0.5f) * f;
        for (int i = 0; i < n; ++i)
            out[i] = x[i] * w0 + x[i + 1] * w1 + x[i + 2] * w2 + x[i + 3] * w3;
    }

    void slice (float* __restrict l, float* __restrict r, int n, const Settings& s, const float (&goal)[2], const Pace& pace) noexcept
    {
        const auto push = 1.0f + s.drive * 5.0f, back2 = 1.0f + s.drive; // 도는 동안에는 작은 소리를 키우지 않고, 나갈 때 되키운다
        const auto g = 0.68f * s.blur;
        float mix[chunk], feedback[chunk], held[chunk], wow[chunk];
        float heard[2][chunk];
        auto loudest = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            mix[i] = mix_.next (pace.k);
            feedback[i] = feedback_.next (pace.k);
            loudest = std::max (loudest, feedback[i]);
            held_ += ((s.freeze ? 1.0f : 0.0f) - held_) * pace.k;
            held[i] = held_;
        }
        const auto shakes = s.wow > 0.0f;
        for (int i = 0; i < n; ++i)
        {
            slow_.advance (1);
            quick_.advance (1);
            wow[i] = shakes ? s.wow * rate_ * (0.0016f * slow_.sine() + 0.00022f * quick_.sine (0.3f)) * (s.style == tape ? 1.0f : 0.6f) : 0.0f;
        }

        for (int c = 0; c < 2; ++c)
        {
            float at[chunk] {}, shake[chunk];
            for (int i = 0; i < n; ++i)
                shake[i] = (c == 0 ? wow[i] : -0.8f * wow[i]) + s.wow * rate_ * 0.002f;
            if (s.style == tape)
            {
                const auto from = now_[c];
                for (int i = 0; i < n; ++i)
                {
                    now_[c] += (goal[c] - now_[c]) * pace.slide;
                    at[i] = std::max (2.0f, now_[c] + shake[i]);
                }
                to_[c] = now_[c];
                fade_[c] = 1.0f;
                read (line_[c], at, ! shakes && now_[c] == from, heard[c], n);
            }
            else if (s.style == reverse)
            {
                // 앞의 조각을 거꾸로: 반씩 겹친 두 조각을 이어 붙인다
                now_[c] = to_[c] = goal[c];
                for (int i = 0; i < n; ++i)
                {
                    chunk_[c] += 1.0f / goal[c];
                    if (chunk_[c] >= 1.0f) chunk_[c] -= 1.0f;
                    const auto p = chunk_[c], q = p + 0.5f >= 1.0f ? p + 0.5f - 1.0f : p + 0.5f;
                    const auto w = dsp::sine (dsp::F4 { 0.5f * p, 0.5f * q, 0.0f, 0.0f });
                    heard[c][i] = line_[c].tap (2.0f + p * 2.0f * goal[c], -i) * w[0] * w[0] + line_[c].tap (2.0f + q * 2.0f * goal[c], -i) * w[1] * w[1];
                }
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
                for (int i = 0; i < n; ++i)
                    at[i] = std::max (2.0f, to_[c] + shake[i]);
                read (line_[c], at, ! shakes, heard[c], n);
                for (int i = 0; i < n && fade_[c] < 1.0f; ++i)
                {
                    const auto old = line_[c].tap (std::max (2.0f, now_[c] + shake[i]), -i);
                    heard[c][i] = old + (heard[c][i] - old) * fade_[c];
                    fade_[c] += pace.fadeStep;
                }
            }
            if (g > 0.001f)
                for (int a = 0; a < 4; ++a)
                {
                    // 7 ms 부터이므로 묶음을 통째로 지난다
                    auto& z = smear_[c][a];
                    float spare[chunk], x[chunk];
                    const auto* old = z.see (length_[c][a] - 1, n, spare);
                    for (int i = 0; i < n; ++i)
                    {
                        x[i] = heard[c][i] - g * old[i];
                        heard[c][i] = old[i] + g * x[i];
                    }
                    z.push (x, n);
                }
        }

        // 되돌리기: 깎고, 살짝 찌그러뜨리고 (그래서 끝없이 커지지 않는다)
        float back[2][chunk], x[2][chunk];
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                back[c][i] = x[c][i] = heard[c][i] + (heard[1 - c][i] - heard[c][i]) * s.bounce;
        dsp::Biquad::process (low_, high_, back[0], back[1], n);
        for (int c = 0; c < 2; ++c)
        {
            auto& in = c == 0 ? l : r;
            if (s.drive > 0.001f || loudest > 0.95f)
                for (int i = 0; i < n; ++i)
                    if (s.drive > 0.001f || feedback[i] > 0.95f)
                        back[c][i] = dsp::soft (back[c][i] * push) / push;
            for (int i = 0; i < n; ++i)
            {
                const auto y = back[c][i] * feedback[i];
                back[c][i] = y + (x[c][i] - y) * held[i]; // 붙잡으면 깎지 않고 그대로 돈다
                const auto both = c == 0 ? 0.5f * (l[i] + r[i]) * s.bounce : 0.0f;
                x[c][i] = (in[i] * (1.0f - s.bounce) + both * 1.35f) * (1.0f - held[i]) + back[c][i];
            }
            line_[c].push (x[c], n);
        }

        for (int i = 0; i < n; ++i)
        {
            const auto level = std::max (std::abs (l[i]), std::abs (r[i]));
            envelope_ += (level - envelope_) * (level > envelope_ ? pace.up : pace.down);
            const auto want = 1.0f - s.duck * std::min (1.0f, envelope_ * 5.0f) * 0.94f;
            duck_ += (want - duck_) * 0.002f;
            held[i] = duck_;
        }
        for (int i = 0; i < n; ++i)
        {
            const auto m = 0.5f * (heard[0][i] + heard[1][i]), d = 0.5f * (heard[0][i] - heard[1][i]) * s.width;
            const auto wet = std::min (1.0f, 2.0f * mix[i]) * held[i] * back2, dry = std::min (1.0f, 2.0f - 2.0f * mix[i]); // 절반까지는 원래 소리를 그대로 둔다
            l[i] = l[i] * dry + (m + d) * wet;
            r[i] = r[i] * dry + (m - d) * wet;
        }
        tail_[0] = std::abs (heard[0][n - 1]);
        tail_[1] = std::abs (heard[1][n - 1]);
    }

    float rate_ = 48000.0f;
    dsp::Line line_[2], smear_[2][4];
    int length_[2][4] {};
    dsp::Biquad low_, high_;
    dsp::Wave slow_, quick_;
    dsp::Glide mix_, feedback_;
    float now_[2] { -1, -1 }, to_[2] { -1, -1 }, fade_[2] { 1, 1 }, chunk_[2] {}, tail_[2] {};
    float envelope_ = 0, duck_ = 1, held_ = 0, lastLow_ = -1, lastHigh_ = -1;
};

} // namespace pd::mix
