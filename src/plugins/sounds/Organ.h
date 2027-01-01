#pragma once

#include "Dsp.h"

namespace pd::sounds
{

/** 톤휠 오르간의 손잡이: 드로바 아홉 개(0 … 8), 퍼커션, 건반 닿는 소리, 비브라토 */
struct OrganPlay
{
    float bar16 = 8, bar513 = 8, bar8 = 8, bar4 = 0, bar223 = 0, bar2 = 0, bar135 = 0, bar113 = 0, bar1 = 0;
    float percussion = 0;        // 0 끔 · 2 둘째 배음 · 3 셋째 배음
    float percussionLevel = 0.7f, percussionDecay = 0.25f;
    float click = 0.5f;
    float vibrato = 0;           // 0 … 1
    float chorus = 1;            // 1 이면 원음을 섞는다
    float leak = 0.35f;          // 옆 바퀴가 새는 소리
};

/** 아흔한 개의 바퀴가 늘 돌고 있고, 건반은 그 가운데 아홉 개씩을 이어 줄 뿐이다. 그래서 같은 음을 다시 쳐도 위상이 이어지고
    화음을 쳐도 소리가 흐려지지 않는다. */
class Organ
{
public:
    void prepare (double rate)
    {
        rate_ = (float) rate;
        static constexpr double gear[12] = { 85.0 / 104, 71.0 / 82, 67.0 / 73, 105.0 / 108, 103.0 / 100, 84.0 / 77, 74.0 / 64, 98.0 / 80, 96.0 / 74, 88.0 / 64, 67.0 / 46, 108.0 / 70 };
        for (int w = 0; w < wheels; ++w)
        {
            const auto f = 20.0 * gear[w % 12] * (double) (2 << (w / 12)); // 1초에 20바퀴, 톱니 2 · 4 · 8 … 개
            step_[(size_t) w] = (float) (f / rate);
            // 낮은 바퀴는 순수한 사인에서 조금 벗어나 있다
            rough_[(size_t) w] = w < 12 ? 0.16f : w < 24 ? 0.05f : 0.018f;
        }
        line_.resize ((int) (0.004f * rate_));
        allOff();
    }

    void noteOn (int note, const OrganPlay& p)
    {
        if (note < 0 || note > 127)
            return;
        auto& k = keys_[(size_t) note];
        if (! anyHeld() && p.percussion > 1.5f)
        {
            hit_ = 1.0f; // 다 뗀 뒤 처음 친 음에만
            hitNotes_ = 0;
        }
        k.down = true;
        k.held = true;
        k.percussive = hit_ > 0.4f && p.percussion > 1.5f;
        for (auto& w : k.wait)
            w = (int) (dice_.unit() * 0.0028f * rate_); // 접점 아홉 개가 조금씩 어긋나게 닿는다
    }
    void noteOff (int note)
    {
        if (note < 0 || note > 127)
            return;
        auto& k = keys_[(size_t) note];
        k.held = false;
        if (! sustain_)
            lift (k);
    }
    void setSustain (bool down)
    {
        sustain_ = down;
        if (! down)
            for (auto& k : keys_)
                if (k.down && ! k.held)
                    lift (k);
    }
    void allOff()
    {
        for (auto& k : keys_)
            k = {};
        level_.fill (0.0f);
        for (int w = 0; w < wheels; ++w)
            phase_[(size_t) w] = std::fmod ((float) w * 0.381966f, 1.0f);
        dice_ = {};
        wave_.restart();
        hit_ = 0.0f;
        sustain_ = false;
        line_.clear();
        quiet_ = 1000000;
    }
    void releaseAll()
    {
        sustain_ = false;
        for (auto& k : keys_)
        {
            k.held = false;
            if (k.down)
                lift (k);
        }
    }
    bool silent() const { return quiet_ > (int) (0.05f * rate_); }

    void render (float* left, float* right, int n, const OrganPlay& p, float velocityGain)
    {
        const float bars[9] = { p.bar16, p.bar513, p.bar8, p.bar4, p.bar223, p.bar2, p.bar135, p.bar113, p.bar1 };
        static constexpr int offset[9] = { -12, 7, 0, 12, 19, 24, 28, 31, 36 };
        float gain[9];
        for (int b = 0; b < 9; ++b)
            gain[b] = bars[b] < 0.05f ? 0.0f : dsp::lin ((bars[b] - 8.0f) * 3.0f);
        if (p.percussion > 1.5f)
            gain[8] = 0.0f; // 퍼커션을 켜면 1' 접점을 빌려 쓴다
        const auto percBar = p.percussion > 2.5f ? 4 : 3;
        const auto fall = std::exp (-6.9f * (float) chunk / (std::max (0.05f, p.percussionDecay * 3.0f) * rate_));
        // 빠르게 붙고 떨어지되 딸깍 소리가 날 만큼: click 이 크면 더 가파르다
        const auto snap = 1.0f - std::exp (-(float) 1 / ((0.0022f - 0.0019f * p.click) * rate_));

        for (int at = 0; at < n; at += chunk)
        {
            const auto m = std::min (chunk, n - at);
            goal_.fill (0.0f);
            bool any = false;
            for (int note = 0; note < 128; ++note)
            {
                auto& k = keys_[(size_t) note];
                if (! k.down)
                    continue;
                any = true;
                for (int b = 0; b < 9; ++b)
                {
                    const auto closed = k.lifting ? k.wait[b] > 0 : k.wait[b] <= 0;
                    k.wait[b] = std::max (0, k.wait[b] - m);
                    if (! closed)
                        continue;
                    auto w = note - 24 + offset[b];
                    while (w < 0) w += 12;
                    while (w >= wheels) w -= 12;
                    auto g = gain[b];
                    if (b == percBar && k.percussive)
                        g += hit_ * p.percussionLevel * 1.6f;
                    // 높은 바퀴는 조금 작게 (둥글게)
                    goal_[(size_t) w] += g * (w > 60 ? 1.0f - 0.012f * (float) (w - 60) : 1.0f);
                }
                if (k.lifting && std::all_of (std::begin (k.wait), std::end (k.wait), [] (int x) { return x <= 0; }))
                    k = {};
            }
            hit_ *= fall;
            for (auto& g : goal_) // 한 바퀴에 여러 건반이 매달리면 그만큼 커지지는 않는다
                g = g > 1.0f ? 1.0f + 0.55f * (g - 1.0f) : g;

            const auto leak = p.leak * 0.0035f * (any ? 1.0f : 0.0f);
            // 도는 바퀴만 추려서 넷씩
            int turning[wheels + 3], count = 0;
            for (int w = 0; w < wheels; ++w)
            {
                const auto i = (size_t) w;
                goal_[i] += leak;
                if (goal_[i] < 1.0e-6f && level_[i] < 1.0e-5f)
                {
                    level_[i] = 0.0f;
                    phase_[i] += step_[i] * (float) m;
                    phase_[i] -= std::floor (phase_[i]);
                }
                else
                    turning[count++] = w;
            }
            dsp::F4 heard[chunk] {};
            for (int at4 = 0; at4 < count; at4 += 4)
            {
                const auto some = std::min (4, count - at4);
                dsp::F4 ph {}, lv {}, st {}, r {}, goal {};
                for (int j = 0; j < some; ++j)
                {
                    const auto i = (size_t) turning[at4 + j];
                    ph[j] = phase_[i];
                    lv[j] = level_[i];
                    st[j] = step_[i];
                    r[j] = rough_[i];
                    goal[j] = goal_[i];
                }
                for (int s = 0; s < m; ++s)
                {
                    lv += (goal - lv) * snap;
                    ph += st;
                    ph -= dsp::pick (ph >= 1.0f, dsp::splat (1.0f), dsp::splat (0.0f));
                    const auto x = sine (ph);
                    heard[s] += lv * (x + r * x * x * x);
                }
                for (int j = 0; j < some; ++j)
                {
                    const auto i = (size_t) turning[at4 + j];
                    phase_[i] = ph[j];
                    level_[i] = lv[j];
                }
            }
            float mono[chunk];
            for (int s = 0; s < m; ++s)
                mono[s] = dsp::sum (heard[s]);
            quiet_ = any ? 0 : quiet_ + m;

            // 스캐너 비브라토: 짧은 지연 줄을 초마다 일곱 번 훑는다
            wave_.rate (6.85f, rate_);
            for (int s = 0; s < m; ++s)
            {
                auto x = mono[s];
                line_.push (x);
                if (p.vibrato > 0.01f)
                {
                    wave_.advance (1);
                    const auto y = line_.linear ((0.00055f + 0.00052f * p.vibrato * wave_.triangle()) * rate_ + 1.0f);
                    x = p.chorus > 0.5f ? 0.7f * (x + y) : y;
                }
                x *= 0.11f * velocityGain;
                left[at + s] += x;
                right[at + s] += x;
            }
        }
    }

private:
    static constexpr int wheels = 91, chunk = 16;
    struct Key
    {
        bool down = false, held = false, percussive = false, lifting = false;
        int wait[9] {};
    };
    bool anyHeld() const
    {
        for (const auto& k : keys_)
            if (k.held)
                return true;
        return false;
    }
    void lift (Key& k)
    {
        k.lifting = true;
        for (auto& w : k.wait)
            w = std::max (1, (int) (dice_.unit() * 0.0025f * rate_));
    }
    static dsp::F4 sine (dsp::F4 p) noexcept // p 0 … 1
    {
        // 5차 다항식 (오차 0.02% 안쪽)
        auto x = dsp::pick (p < 0.5f, p, p - 1.0f); // -0.5 … 0.5
        x = dsp::pick (x > 0.25f, 0.5f - x, dsp::pick (x < -0.25f, -0.5f - x, x));
        const auto y = x * dsp::twoPi, q = y * y;
        return y * (1.0f + q * (-0.16666657f + q * (0.0083329f - q * 0.000195f)));
    }

    float rate_ = 48000.0f, hit_ = 0.0f;
    int hitNotes_ = 0, quiet_ = 0;
    bool sustain_ = false;
    std::array<float, wheels> step_ {}, phase_ {}, level_ {}, goal_ {}, rough_ {};
    std::array<Key, 128> keys_;
    dsp::Dice dice_;
    dsp::Line line_;
    dsp::Wave wave_;
};

} // namespace pd::sounds
