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
        for (int at = 0; at < n; at += chunk)
            slice (l + at, r + at, std::min (chunk, n - at), kind, from, amount, mix, at, n);
    }

private:
    /** 모두 whole 표본인 묶음에서 first 부터 n 표본 */
    void slice (float* l, float* r, int n, int kind, float from, float amount, float mix, int first, int whole) noexcept
    {
        auto a = amount, push = std::exp2 (a * 6.0f), pull = 1.0f / std::pow (push, 0.62f);
        /** 양이 움직이는 동안만 표본마다 새로 셈한다 */
        const auto move = [&] (int i)
        {
            if (from == amount)
                return;
            a = from + (amount - from) * (float) (first + i + 1) / (float) whole;
            push = std::exp2 (a * 6.0f);
            pull = 1.0f / std::pow (push, 0.62f);
        };
        float wet[2][chunk];
        if (kind == 4)
            for (int i = 0; i < n; ++i)
            {
                // 비트 줄이기: 표본을 건너뛰며 붙잡고, 칸을 성기게
                move (i);
                const float x[2] = { l[i], r[i] };
                count_ += 1.0f / (1.0f + a * a * 38.0f);
                if (count_ >= 1.0f)
                {
                    count_ -= 1.0f;
                    const auto steps = std::exp2 (12.0f - 9.0f * a);
                    for (int c = 0; c < 2; ++c)
                        held_[c] = std::round (x[c] * steps) / steps;
                }
                for (int c = 0; c < 2; ++c)
                    wet[c][i] = x[c] + (held_[c] - x[c]) * std::min (1.0f, a * 12.0f);
            }
        else
        {
            dsp::Halfband::Both half (half_);
            for (int i = 0; i < n; ++i)
            {
                move (i);
                half.downsample (shape (kind, half.upsample (l[i] * push, r[i] * push), a), wet[0][i], wet[1][i]);
                wet[0][i] *= pull;
                wet[1][i] *= pull;
            }
            half.end (half_);
        }
        dsp::Biquad::process (tone_, dc_, wet[0], wet[1], n);
        for (int i = 0; i < n; ++i)
        {
            l[i] += (wet[0][i] - l[i]) * mix;
            r[i] += (wet[1][i] - r[i]) * mix;
        }
    }
    static dsp::F4 shape (int kind, dsp::F4 x, float a) noexcept
    {
        using dsp::pick, dsp::splat;
        switch (kind)
        {
            case 1: { const auto y = x + 0.35f * a; const auto up = y > 0.0f; const auto e = 1.0f - dsp::exp (pick (up, -y, y * (1.0f / 1.6f))); return pick (up, e, -1.6f * e) - (1.0f - std::exp (-0.35f * a)); }
            case 2: return dsp::clamp (x, -1.0f, 1.0f);
            case 3: { dsp::F4 s, c; dsp::sinCos (x * (1.5f / dsp::twoPi), s, c); return s; }
            case 5: { const auto size = pick (x < 0.0f, -x, x), y = (1.0f - dsp::exp (-3.0f * size)) * pick (size > 0.02f, splat (1.0f), size * 50.0f); return pick (x > 0.0f, y, -y); }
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
        static constexpr float attack[3] = { 0.030f, 0.012f, 0.006f }, release[3] = { 0.18f, 0.12f, 0.09f };
        for (int b = 0; b < 3; ++b)
        {
            up_[b] = 1.0f - std::exp (-1.0f / (attack[b] * rate_));
            down_[b] = 1.0f - std::exp (-1.0f / (release[b] * rate_));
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
        for (int at = 0; at < n; at += chunk)
            slice (l + at, r + at, std::min (chunk, n - at), amount);
    }

private:
    void slice (float* l, float* r, int n, float amount) noexcept
    {
        static constexpr float makeup[3] = { 1.05f, 0.95f, 1.0f };
        // 세 대역: 낮은 것 · (나머지에서) 가운데 · 높은 것
        float split[3][2][chunk];
        for (int c = 0; c < 2; ++c)
            for (const auto b : { 0, 2 })
                std::copy_n (c == 0 ? l : r, n, split[b][c]);
        dsp::Biquad::process (split_[0][0], split_[0][1], split[0][0], split[0][1], n);
        dsp::Biquad::process (split_[1][0], split_[1][1], split[2][0], split[2][1], n);
        for (int c = 0; c < 2; ++c)
            std::copy_n (split[2][c], n, split[1][c]);
        dsp::Biquad::process (split_[2][0], split_[2][1], split[1][0], split[1][1], n);
        dsp::Biquad::process (split_[3][0], split_[3][1], split[2][0], split[2][1], n);
        for (int i = 0; i < n; ++i)
        {
            const float band[3][2] = { { split[0][0][i], split[0][1][i] }, { split[1][0][i], split[1][1][i] }, { split[2][0][i], split[2][1][i] } };
            float out[2] = { 0, 0 };
            for (int b = 0; b < 3; ++b)
            {
                const auto e = std::max (band[b][0] * band[b][0], band[b][1] * band[b][1]);
                env_[b] += (e - env_[b]) * (e > env_[b] ? up_[b] : down_[b]);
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

    float rate_ = 48000.0f, up_[3] {}, down_[3] {}, env_[3] {}, gain_[3] { 1, 1, 1 }, goal_[3] { 1, 1, 1 };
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
        dsp::Biquad::process ({ &eq_[0], &eq_[1], &eq_[2] }, l, r, n);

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
