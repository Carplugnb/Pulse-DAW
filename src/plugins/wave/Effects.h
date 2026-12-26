#pragma once

#include "../reverb/Space.h"
#include "../sounds/SoundFx.h"
#include "Voice.h"
#include <utility>

namespace pd::wave
{

/** 찌그러뜨리기 여섯 가지: 두 배로 올려서 셈한다 */
class Drive
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        clear();
        tone_.set (dsp::Biquad::Kind::lowpass, 18000.0f, 0.6f, 0.0f, rate);
        dc_.set (dsp::Biquad::Kind::highpass, 12.0f, 0.7f, 0.0f, rate);
        lastTone_ = -1.0f;
    }
    void clear() noexcept { half_.clear(); tone_.clear(); dc_.clear(); held_[0] = held_[1] = 0.0f; count_ = 0.0f; amount_ = 0.0f; }

    void process (float* l, float* r, int n, int kind, float amount, float tone, float mix) noexcept
    {
        if (amount < 0.002f && amount_ < 0.002f)
        {
            amount_ = amount;
            return;
        }
        if (tone != lastTone_)
        {
            lastTone_ = tone;
            tone_.set (dsp::Biquad::Kind::lowpass, 500.0f * std::pow (40.0f, tone), 0.6f, 0.0f, rate_);
        }
        const auto from = amount_;
        amount_ = amount;
        for (int i = 0; i < n; ++i)
        {
            const auto a = from + (amount - from) * (float) (i + 1) / (float) n;
            const auto push = std::exp2 (a * 6.0f), pull = 1.0f / std::pow (push, 0.62f);
            float x[2] = { l[i], r[i] };
            if (kind == 4)
            {
                // 비트 줄이기: 표본을 건너뛰며 붙잡고, 칸을 성기게
                count_ += 1.0f / (1.0f + a * a * 38.0f);
                if (count_ >= 1.0f)
                {
                    count_ -= 1.0f;
                    const auto steps = std::exp2 (12.0f - 9.0f * a);
                    for (int c = 0; c < 2; ++c)
                        held_[c] = std::round (x[c] * steps) / steps;
                }
                for (int c = 0; c < 2; ++c)
                    x[c] = x[c] + (held_[c] - x[c]) * std::min (1.0f, a * 12.0f);
            }
            else
                for (int c = 0; c < 2; ++c)
                {
                    float a0, a1;
                    half_.upsample (c, x[c] * push, a0, a1);
                    x[c] = half_.downsample (c, shape (kind, a0, a), shape (kind, a1, a)) * pull;
                }
            for (int c = 0; c < 2; ++c)
                x[c] = dc_.tick (c, tone_.tick (c, x[c]));
            l[i] += (x[0] - l[i]) * mix;
            r[i] += (x[1] - r[i]) * mix;
        }
    }

private:
    static float shape (int kind, float x, float a) noexcept
    {
        switch (kind)
        {
            case 1: { const auto y = x + 0.35f * a; const auto s = y > 0.0f ? 1.0f - std::exp (-y) : -1.6f * (1.0f - std::exp (y / 1.6f)); return s - (1.0f - std::exp (-0.35f * a)); }
            case 2: return dsp::clamp (x, -1.0f, 1.0f);
            case 3: return std::sin (x * 1.5f);
            case 5: { const auto s = x > 0.0f ? 1.0f : -1.0f; return s * (1.0f - std::exp (-3.0f * std::abs (x))) * (std::abs (x) > 0.02f ? 1.0f : std::abs (x) * 50.0f); }
            default: return dsp::soft (x);
        }
    }
    float rate_ = 48000.0f, held_[2] {}, count_ = 0, amount_ = 0, lastTone_ = -1;
    dsp::Halfband half_;
    dsp::Biquad tone_, dc_;
};

/** 세 대역을 위아래로 함께 누른다: 큰 소리는 줄이고 작은 소리는 키운다 (전자 음악의 꽉 찬 소리) */
class Squash
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        for (int s = 0; s < 2; ++s)
        {
            split_[0][s].set (dsp::Biquad::Kind::lowpass, 120.0f, 0.7071f, 0.0f, rate);
            split_[1][s].set (dsp::Biquad::Kind::highpass, 120.0f, 0.7071f, 0.0f, rate);
            split_[2][s].set (dsp::Biquad::Kind::lowpass, 2500.0f, 0.7071f, 0.0f, rate);
            split_[3][s].set (dsp::Biquad::Kind::highpass, 2500.0f, 0.7071f, 0.0f, rate);
        }
        clear();
    }
    void clear() noexcept
    {
        for (auto& b : split_) for (auto& f : b) f.clear();
        for (int b = 0; b < 3; ++b) { env_[b] = 1.0e-4f; gain_[b] = goal_[b] = 1.0f; }
        idle_ = true;
    }
    void process (float* l, float* r, int n, float amount) noexcept
    {
        if (amount < 0.002f)
        {
            if (! idle_)
                clear();
            return;
        }
        idle_ = false;
        static constexpr float attack[3] = { 0.030f, 0.012f, 0.006f }, release[3] = { 0.18f, 0.12f, 0.09f };
        static constexpr float makeup[3] = { 1.05f, 0.95f, 1.0f };
        float up[3], down[3];
        for (int b = 0; b < 3; ++b)
        {
            up[b] = 1.0f - std::exp (-1.0f / (attack[b] * rate_));
            down[b] = 1.0f - std::exp (-1.0f / (release[b] * rate_));
        }
        for (int i = 0; i < n; ++i)
        {
            float band[3][2];
            const float in[2] = { l[i], r[i] };
            for (int c = 0; c < 2; ++c)
            {
                band[0][c] = split_[0][1].tick (c, split_[0][0].tick (c, in[c]));
                const auto rest = split_[1][1].tick (c, split_[1][0].tick (c, in[c]));
                band[1][c] = split_[2][1].tick (c, split_[2][0].tick (c, rest));
                band[2][c] = split_[3][1].tick (c, split_[3][0].tick (c, rest));
            }
            float out[2] = { 0, 0 };
            for (int b = 0; b < 3; ++b)
            {
                const auto e = std::max (band[b][0] * band[b][0], band[b][1] * band[b][1]);
                env_[b] += (e - env_[b]) * (e > env_[b] ? up[b] : down[b]);
                if (((i + b * 5) & 15) == 0)
                {
                    const auto db = 10.0f * std::log10 (env_[b] + 1.0e-9f);
                    auto change = 0.0f;
                    if (db > -20.0f) change = (-20.0f - db) * 0.78f;       // 위에서 누르기
                    else if (db < -34.0f) change = std::min (22.0f, (-34.0f - db) * 0.62f) * (db < -72.0f ? std::max (0.0f, (db + 92.0f) / 20.0f) : 1.0f); // 아래에서 올리기
                    goal_[b] = dsp::lin ((change + 7.0f) * amount) * (1.0f + (makeup[b] - 1.0f) * amount);
                }
                gain_[b] += (goal_[b] - gain_[b]) * 0.004f;
                out[0] += band[b][0] * gain_[b];
                out[1] += band[b][1] * gain_[b];
            }
            // 나눴다 합치면 위상이 돌아가므로 양이 적을 때만 원래 소리를 섞지 않고, 처음 10% 에서 넘어간다
            const auto w = std::min (1.0f, amount * 10.0f);
            l[i] += (out[0] - l[i]) * w;
            r[i] += (out[1] - r[i]) * w;
        }
    }

private:
    float rate_ = 48000.0f, env_[3] {}, gain_[3] { 1, 1, 1 }, goal_[3] { 1, 1, 1 };
    dsp::Biquad split_[4][2];
    bool idle_ = true;
};

/** 이펙트를 차례대로: 드라이브 → 꽉 누르기 → 코러스 → 페이저 → 딜레이 → 리버브 → EQ → 안전하게 */
class Effects
{
public:
    void prepare (double rate)
    {
        rate_ = (float) rate;
        drive_.prepare (rate_);
        squash_.prepare (rate_);
        chorus_.prepare (rate_);
        phaser_.prepare (rate_);
        echo_.prepare (rate_);
        room_.prepare (rate);
        clear();
    }
    void clear() noexcept
    {
        drive_.clear();
        squash_.clear();
        room_.clear();
        chorus_.clear();
        phaser_.clear();
        echo_.clear();
        for (auto& e : eq_) e.clear();
        lastEq_[0] = lastEq_[1] = lastEq_[2] = 1000.0f;
        roomRest_ = 0;
        volume_ = -1.0f;
    }

    void process (float* l, float* r, int n, const std::array<float, numParams>& v, float bpm) noexcept
    {
        drive_.process (l, r, n, (int) v[driveKind], v[driveAmount], v[driveTone], v[driveMix]);
        squash_.process (l, r, n, v[squash]);

        sounds::Fx f;
        f.chorus = v[chorusMix];
        f.chorusRate = v[chorusRate];
        f.chorusDepth = v[chorusDepth];
        f.phaser = v[phaserMix];
        f.phaserRate = v[phaserRate];
        f.phaserDepth = v[phaserDepth];
        f.phaserFeedback = v[phaserFeedback];
        f.echo = v[delayMix];
        f.echoBeats = beatLength (std::max (1, (int) v[delayTime]));
        f.echoFeedback = v[delayFeedback];
        f.echoTone = 600.0f * std::pow (24.0f, v[delayTone]);
        f.echoWide = v[delayWide];
        // 쓰지 않는 것은 쉬고, 끌 때 한 번 비운다 (다시 켰을 때 옛 소리가 나오지 않게)
        const auto run = [&] (float amount, bool& on, auto& effect, auto&& go)
        {
            if (amount > 0.001f)
            {
                go();
                on = true;
            }
            else if (std::exchange (on, false))
                effect.clear();
        };
        run (f.chorus, chorusOn_, chorus_, [&] { chorus_.process (l, r, n, f); });
        run (f.phaser, phaserOn_, phaser_, [&] { phaser_.process (l, r, n, f); });
        run (f.echo, echoOn_, echo_, [&] { echo_.process (l, r, n, f, bpm); });

        // 리버브: 쓰지 않으면 쉰다 (끄고 나서 꼬리가 사라질 때까지는 돈다)
        if (v[reverbMix] > 0.001f)
            roomRest_ = (int) (rate_ * std::min (12.0f, v[reverbDecay] + 0.5f));
        if (roomRest_ > 0)
        {
            roomRest_ -= n;
            reverb::Settings s;
            s.kind = std::clamp ((int) v[reverbKind], 0, 4);
            s.size = v[reverbSize];
            s.decay = v[reverbDecay];
            s.preDelay = 0.012f;
            s.lowCut = 160.0f;
            s.highCut = 11000.0f;
            s.motion = 0.4f;
            s.mix = 0.62f * v[reverbMix];
            room_.process (l, r, n, s);
            if (roomRest_ <= 0)
                room_.clear();
        }

        const float want[3] = { v[eqLow], v[eqMid], v[eqHigh] };
        if (want[0] != lastEq_[0] || want[1] != lastEq_[1] || want[2] != lastEq_[2])
        {
            eq_[0].set (dsp::Biquad::Kind::lowShelf, 140.0f, 0.7f, want[0], rate_);
            eq_[1].set (dsp::Biquad::Kind::peak, 1100.0f, 0.6f, want[1], rate_);
            eq_[2].set (dsp::Biquad::Kind::highShelf, 5500.0f, 0.7f, want[2], rate_);
            std::copy (std::begin (want), std::end (want), std::begin (lastEq_));
        }
        for (auto& e : eq_)
            e.process (l, r, n);

        const auto goal = dsp::lin (v[volume]);
        const auto from = volume_ < 0.0f ? goal : volume_;
        volume_ = goal;
        for (int i = 0; i < n; ++i)
        {
            const auto g = from + (goal - from) * (float) (i + 1) / (float) n;
            // 넘칠 때만 부드럽게 접는다 (0.8 아래는 손대지 않는다)
            l[i] = ceiling (l[i] * g);
            r[i] = ceiling (r[i] * g);
        }
    }

private:
    static float ceiling (float x) noexcept
    {
        const auto a = std::abs (x);
        if (a <= 0.8f)
            return x;
        const auto y = 0.8f + 0.2f * std::tanh ((a - 0.8f) * 2.5f) * 1.0f;
        return x < 0.0f ? -y : y;
    }
    float rate_ = 48000.0f, lastEq_[3] {}, volume_ = -1.0f;
    int roomRest_ = 0;
    Drive drive_;
    Squash squash_;
    sounds::fx::Chorus chorus_;
    sounds::fx::Phaser phaser_;
    sounds::fx::Echo echo_;
    bool chorusOn_ = false, phaserOn_ = false, echoOn_ = false;
    reverb::Engine room_;
    dsp::Biquad eq_[3];
};

} // namespace pd::wave
