#pragma once

#include "../sounds/Dsp.h"

/** 공간 울림. JUCE 도 남의 코드도 쓰지 않는다. 짜임은 교과서에 있는 것이다:
    흩뜨리기(여러 갈래 지연 + 하다마르 섞기를 거듭한다) → 되먹임 지연 망(지연 줄 열여섯, 에너지를 잃지 않는 행렬, 줄마다 대역별로 줄어드는 정도)
    + 앞선 반사(벽에서 바로 오는 소리 몇 개). M. Schroeder 1962, M. Gerzon 1971, J.-M. Jot · A. Chaigne 1991 의 논문에 나오는 방식이다. */
namespace pd::reverb
{
namespace dsp = pd::sounds::dsp;

struct Settings
{
    int kind = 2;            // 0 방 · 1 챔버 · 2 홀 · 3 대성당 · 4 플레이트 · 5 앞선 반사만 · 6 끊기는 울림 · 7 용수철
    float size = 0.5f;       // 0 … 1
    float decay = 2.2f;      // 초 (60 dB 줄어드는 데)
    float preDelay = 0.02f;  // 초
    float early = 0.5f;      // 앞선 반사 ↔ 긴 울림 (0.5 = 둘 다 그대로)
    float density = 0.8f;    // 흩뜨린 정도
    float lowDecay = 1.1f;   // 250 Hz 아래가 줄어드는 시간의 배수
    float highDecay = 0.45f; // 5 kHz 위
    float lowCut = 60.0f, highCut = 14000.0f;
    float motion = 0.3f;     // 울림 속의 느린 흔들림
    float width = 1.0f;
    float duck = 0.0f;       // 마른 소리가 나는 동안 울림을 낮춘다
    float shimmer = 0.0f;    // 한 옥타브 위가 울림에 섞여 든다
    float mix = 1.0f;
    bool freeze = false;     // 지금 울리는 소리를 붙잡아 둔다
};

/** 하다마르 섞기: 여덟 갈래를 에너지 그대로 고르게 섞는다 */
inline void hadamard8 (float (&x)[8]) noexcept
{
    float y[8];
    for (int i = 0; i < 4; ++i) { y[i] = x[i] + x[i + 4]; y[i + 4] = x[i] - x[i + 4]; }
    for (int k = 0; k < 8; k += 4)
        for (int i = 0; i < 2; ++i) { x[k + i] = y[k + i] + y[k + i + 2]; x[k + i + 2] = y[k + i] - y[k + i + 2]; }
    for (int k = 0; k < 8; k += 2)
    {
        const auto a = x[k], b = x[k + 1];
        x[k] = (a + b) * 0.35355339f;
        x[k + 1] = (a - b) * 0.35355339f;
    }
}

class Engine
{
public:
    static constexpr int lines = 16, stages = 4, chunk = 32, kinds = 8;

    void prepare (double rate)
    {
        rate_ = (float) rate;
        const auto room = [this] (double seconds) { int n = 64; while (n < (int) (seconds * rate_) + chunk + 8) n *= 2; return n; };
        tankSize_ = room (0.36);
        tank_.assign ((size_t) (tankSize_ * lines), 0.0f);
        for (int s = 0; s < stages; ++s)
        {
            diffuseSize_[s] = room (0.17);
            diffuse_[s].assign ((size_t) (diffuseSize_[s] * 8), 0.0f);
        }
        for (auto& p : pre_) p.resize ((int) (0.62 * rate) + chunk);
        for (auto& p : shift_) p.resize ((int) (0.2 * rate));
        clear();
    }

    void clear() noexcept
    {
        std::fill (tank_.begin(), tank_.end(), 0.0f);
        for (auto& d : diffuse_) std::fill (d.begin(), d.end(), 0.0f);
        for (auto& p : pre_) p.clear();
        for (auto& p : shift_) p.clear();
        std::memset (lowState_, 0, sizeof (lowState_));
        std::memset (highState_, 0, sizeof (highState_));
        for (auto& f : cutLow_) f.clear();
        for (auto& f : cutHigh_) f.clear();
        at_ = 0;
        fresh_ = true;
        duckEnv_ = gateEnv_ = 0.0f;
        gate_ = 0.0f;
        hold_ = 0;
        shiftPhase_ = 0.0f;
        shimmerIn_[0] = shimmerIn_[1] = 0.0f;
        energy_ = 0.0f;
        for (auto& w : wave_) w.restart();
        coil_ = 0;
        std::memset (coilState_, 0, sizeof (coilState_));
        std::memset (coilLow_, 0, sizeof (coilLow_));
        coilCut_ = 1.0f - std::exp (-dsp::twoPi * std::min (5200.0f, rate_ * 0.3f) / rate_);
        for (auto& p : upLow_) { p.setLow (9000.0f, rate_); p.z = 0.0f; }
    }

    /** 지금 울리는 소리의 크기 (화면용) */
    float level() const noexcept { return energy_; }

    void process (float* l, float* r, int n, const Settings& s) noexcept
    {
        while (n > 0)
        {
            const auto m = std::min (n, chunk);
            aim (s, m);
            run (l, r, m, s);
            l += m;
            r += m;
            n -= m;
        }
    }

private:
    struct Shape
    {
        float shortest, longest;   // 되먹임 줄 (ms)
        float spread;              // 흩뜨리는 폭 (ms, 마지막 단)
        float firstWall, lastWall; // 앞선 반사 (ms)
        float walls;               // 앞선 반사의 크기
        float haze;                // 흩뜨린 소리를 되먹임 없이 바로 (앞선 반사와 긴 울림 사이를 메운다)
        float tail;                // 긴 울림의 크기
        float motion;              // 흔들림의 기본
    };
    static const Shape& shape (int kind) noexcept
    {
        static constexpr Shape all[kinds] = {
            { 13.0f, 61.0f, 20.0f, 2.2f, 24.0f, 0.80f, 0.55f, 0.95f, 0.7f },    // 방
            { 19.0f, 83.0f, 34.0f, 3.5f, 38.0f, 0.62f, 0.50f, 1.00f, 0.9f },    // 챔버
            { 37.0f, 139.0f, 68.0f, 9.0f, 82.0f, 0.55f, 0.45f, 1.05f, 1.2f },   // 홀
            { 61.0f, 211.0f, 118.0f, 21.0f, 150.0f, 0.42f, 0.42f, 1.20f, 1.4f }, // 대성당
            { 7.0f, 59.0f, 11.0f, 0.6f, 6.0f, 0.00f, 0.70f, 1.05f, 1.6f },      // 플레이트
            { 9.0f, 31.0f, 46.0f, 2.0f, 52.0f, 0.90f, 1.20f, 0.00f, 0.3f },     // 앞선 반사만
            { 19.0f, 67.0f, 26.0f, 1.0f, 30.0f, 0.40f, 0.50f, 0.72f, 0.7f },    // 끊기는 울림
            { 33.0f, 41.0f, 9.0f, 0.8f, 3.0f, 0.00f, 0.35f, 0.95f, 0.3f },      // 용수철
        };
        return all[std::clamp (kind, 0, kinds - 1)];
    }
    /** 늘 같은 무작위 (0 … 1): 같은 설정은 언제나 같은 방이 된다 */
    static float dice (int a, int b) noexcept
    {
        auto h = (std::uint32_t) a * 374761393u + (std::uint32_t) b * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return (float) ((h ^ (h >> 16)) & 0xffffff) / 16777216.0f;
    }

    /** 이번 묶음이 갈 곳: 길이 · 줄어드는 정도 · 필터 */
    void aim (const Settings& s, int m) noexcept
    {
        const auto& k = shape (s.kind);
        const auto scale = 0.45f * std::pow (3.6f, std::clamp (s.size, 0.0f, 1.0f)); // 0.45 … 1.62
        const auto ms = rate_ * 0.001f;
        const auto ease = 1.0f - std::exp (-(float) m / (0.12f * rate_));

        // 되먹임 줄: 가장 짧은 것부터 가장 긴 것까지 로그로 벌리고 조금씩 어긋나게 (서로 배수가 되면 쇳소리가 난다)
        const auto frozen = s.freeze ? 1.0f : 0.0f;
        freeze_ = fresh_ ? frozen : freeze_ + (frozen - freeze_) * (1.0f - std::exp (-(float) m / (0.05f * rate_)));
        for (int i = 0; i < lines; ++i)
        {
            const auto place = ((float) i + 0.15f + 0.7f * dice (i, 11)) / (float) lines;
            const auto goal = std::clamp (k.shortest * std::pow (k.longest / k.shortest, place) * scale * ms, (float) (chunk + 4), (float) (tankSize_ - chunk - 8));
            // 크기를 돌리면 천천히 옮겨 간다 (한 표본에 0.4 표본보다 빠르지 않게: 테이프를 당기는 듯한 소리)
            length_[i] = fresh_ ? goal : length_[i] + std::clamp ((goal - length_[i]) * ease, -0.4f * (float) m, 0.4f * (float) m);

            // 이 줄을 한 번 돌 때 줄어드는 정도 (대역마다)
            const auto loop = length_[i] / rate_;
            const auto keep = [&] (float seconds) { return std::pow (10.0f, -3.0f * loop / std::max (0.05f, seconds)); };
            const auto time = s.kind == 6 ? std::max (2.5f, s.decay * 4.0f) : s.decay;
            const auto mid = keep (time), low = keep (time * s.lowDecay), high = keep (time * s.highDecay);
            const auto hold = 0.99999f;
            keepMid_[i] = mid + (hold - mid) * freeze_;
            keepLow_[i] = low + (hold - low) * freeze_;
            keepHigh_[i] = high + (hold - high) * freeze_;

            // 줄마다 다른 빠르기로 아주 조금씩 길이가 흔들린다
            wave_[i].rate (0.11f + 0.83f * dice (i, 23), rate_);
            wave_[i].advance (m);
            const auto depth = s.motion * k.motion * 0.22f * ms * (1.0f - freeze_);
            const auto next = length_[i] + depth * (1.0f + wave_[i].sine (dice (i, 31)));
            readGoal_[i] = next;
            if (fresh_)
                read_[i] = next;
        }
        crossLow_ = 1.0f - std::exp (-dsp::twoPi * 250.0f / rate_);
        crossHigh_ = 1.0f - std::exp (-dsp::twoPi * std::min (5000.0f, rate_ * 0.3f) / rate_);

        // 흩뜨리기: 단마다 두 배씩 넓어진다
        const auto spread = k.spread * scale * (0.12f + 0.88f * std::clamp (s.density, 0.0f, 1.0f));
        for (int t = 0; t < stages; ++t)
        {
            const auto range = spread * std::pow (0.5f, (float) (stages - 1 - t)) * ms;
            for (int c = 0; c < 8; ++c)
            {
                const auto goal = std::clamp ((range * ((float) c + 0.1f + 0.8f * dice (c, 100 + t))) / 8.0f + 1.0f, 1.0f, (float) (diffuseSize_[t] - chunk - 4));
                // 흩뜨리는 길이는 정수 자리로 (고역이 깎이지 않게). 바뀌면 옛 자리와 새 자리를 겹쳐 넘긴다
                diffuseFrom_[t][c] = fresh_ ? (int) goal : diffuseTo_[t][c];
                diffuseTo_[t][c] = (int) goal;
            }
        }

        // 앞선 반사: 벽 여섯 개씩 좌우
        for (int c = 0; c < 2; ++c)
            for (int w = 0; w < walls; ++w)
            {
                const auto place = ((float) w + 0.2f + 0.7f * dice (w, 200 + c)) / (float) walls;
                const auto t = (k.firstWall + (k.lastWall - k.firstWall) * place * place) * scale * ms;
                const auto goal = std::clamp (t + 1.0f, 1.0f, 0.55f * rate_);
                wallFrom_[c][w] = fresh_ ? (int) goal : wallTo_[c][w];
                wallTo_[c][w] = (int) goal;
                const auto far = k.firstWall / std::max (0.1f, t / ms / scale + 0.6f * k.lastWall);
                wallGain_[c][w] = (dice (w, 300 + c) < 0.5f ? -1.0f : 1.0f) * (0.35f + far) * (1.0f - 0.55f * place);
            }
        const auto goalPre = std::clamp (s.preDelay * rate_, 0.0f, 0.5f * rate_);
        preFrom_ = fresh_ ? (int) goalPre : preTo_;
        preTo_ = (int) goalPre;

        // 크기: 오래 울릴수록 겹쳐 쌓이므로 그만큼 덜어 낸다 (다는 아니고: 큰 방은 조금 더 크게 들려야 한다)
        const auto average = std::pow (10.0f, -3.0f * 0.5f * (k.shortest + k.longest) * scale * 0.001f / std::max (0.05f, s.decay));
        const auto lean = std::pow (1.0f - average * average, 0.42f);
        const auto e = std::clamp (s.early, 0.0f, 1.0f);
        const auto near = s.kind == 5 ? 1.0f : std::min (1.0f, 2.0f * (1.0f - e));
        const auto wallGoal = k.walls * near * 0.42f;
        haze_.to (k.haze * near * 0.5f);
        const auto tailGoal = k.tail * std::min (1.0f, 2.0f * e) * lean * 0.62f;
        wallLevel_.to (wallGoal);
        tailLevel_.to (tailGoal);
        mix_.to (std::clamp (s.mix, 0.0f, 1.0f));
        side_.to (std::clamp (s.width, 0.0f, 1.5f));
        inLevel_.to (1.0f - freeze_);
        // 한 바퀴 도는 크기가 1 을 넘지 않게: 오래 울릴수록 조금만 되돌려 넣는다
        shimmer_.to (std::clamp (s.shimmer, 0.0f, 1.0f) * 0.42f * std::sqrt (1.0f - average * average));
        if (fresh_)
            for (auto* g : { &wallLevel_, &haze_, &tailLevel_, &mix_, &side_, &inLevel_, &shimmer_ })
                g->reset (g->goal);

        if (fresh_ || s.lowCut != lastLowCut_ || s.highCut != lastHighCut_)
        {
            lastLowCut_ = s.lowCut;
            lastHighCut_ = s.highCut;
            cutLow_[0].set (dsp::Biquad::Kind::highpass, std::max (15.0f, s.lowCut), 0.6f, 0.0f, rate_);
            cutHigh_[0].set (dsp::Biquad::Kind::lowpass, std::min (s.highCut, rate_ * 0.46f), 0.6f, 0.0f, rate_);
        }
        fresh_ = false;
    }

    void run (float* l, float* r, int n, const Settings& s) noexcept
    {
        const auto coefficient = 1.0f - std::exp (-(float) n / (0.02f * rate_));
        const auto wall0 = wallLevel_.now, wall1 = wallLevel_.next (coefficient);
        const auto haze0 = haze_.now, haze1 = haze_.next (coefficient);
        const auto tail0 = tailLevel_.now, tail1 = tailLevel_.next (coefficient);
        const auto mix0 = mix_.now, mix1 = mix_.next (coefficient);
        const auto side0 = side_.now, side1 = side_.next (coefficient);
        const auto in0 = inLevel_.now, in1 = inLevel_.next (coefficient);
        const auto up0 = shimmer_.now, up1 = shimmer_.next (coefficient);
        const auto one = 1.0f / (float) n;
        const auto mask = tankSize_ - 1;
        float step[lines];
        for (int i = 0; i < lines; ++i)
            step[i] = (readGoal_[i] - read_[i]) * one;
        const auto attack = 1.0f - std::exp (-1.0f / (0.004f * rate_)), release = 1.0f - std::exp (-1.0f / (0.22f * rate_));
        const auto gateHold = (int) (std::max (0.04f, s.decay) * rate_);
        const auto gateFall = 1.0f - std::exp (-1.0f / (0.012f * rate_));
        const auto grain = 0.085f * rate_, grainStep = 1.0f / grain;
        const auto shimmering = up0 > 1.0e-4f || up1 > 1.0e-4f;
        auto sum = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const auto f = (float) (i + 1) * one;
            const auto dryL = l[i], dryR = r[i];
            const auto gainIn = in0 + (in1 - in0) * f;
            auto inL = cutHigh_[0].tick (0, cutLow_[0].tick (0, dryL)) * gainIn;
            auto inR = cutHigh_[0].tick (1, cutLow_[0].tick (1, dryR)) * gainIn;
            pre_[0].push (inL);
            pre_[1].push (inR);

            // 앞선 반사
            float wallL = 0.0f, wallR = 0.0f;
            for (int w = 0; w < walls; ++w)
            {
                const auto across = w % 3 == 2 ? 1 : 0; // 셋에 하나는 반대쪽 소리가 맞은편 벽에서 온다
                const auto &from = pre_[across], &other = pre_[1 - across];
                const auto a = from.tap (preTo_ + wallTo_[0][w]) * f + from.tap (preFrom_ + wallFrom_[0][w]) * (1.0f - f);
                const auto b = other.tap (preTo_ + wallTo_[1][w]) * f + other.tap (preFrom_ + wallFrom_[1][w]) * (1.0f - f);
                wallL += a * wallGain_[0][w];
                wallR += b * wallGain_[1][w];
            }

            // 흩뜨리기: 여덟 갈래로 나눠 지연 → 섞기를 네 번
            const auto preL = pre_[0].tap (preTo_) * f + pre_[0].tap (preFrom_) * (1.0f - f) + shimmerIn_[0] * (up0 + (up1 - up0) * f);
            const auto preR = pre_[1].tap (preTo_) * f + pre_[1].tap (preFrom_) * (1.0f - f) + shimmerIn_[1] * (up0 + (up1 - up0) * f);
            float x[8] = { preL, preR, preL, preR, preL, preR, preL, preR };
            if (s.kind == 7)
                drip (x);
            for (int t = 0; t < stages; ++t)
            {
                auto* d = diffuse_[t].data();
                const auto dm = diffuseSize_[t] - 1;
                const auto w = at_ & dm;
                for (int c = 0; c < 8; ++c)
                    d[w * 8 + c] = x[c];
                for (int c = 0; c < 8; ++c)
                {
                    const auto to = d[((at_ - diffuseTo_[t][c]) & dm) * 8 + c];
                    const auto y = diffuseTo_[t][c] == diffuseFrom_[t][c] ? to : to * f + d[((at_ - diffuseFrom_[t][c]) & dm) * 8 + c] * (1.0f - f);
                    x[c] = ((t + c) * 5) % 3 == 0 ? -y : y;
                }
                hadamard8 (x);
            }

            // 되먹임 지연 망: 읽기 (소수 자리는 네 표본으로 잇는다)
            float y[lines];
            auto* tank = tank_.data();
            for (int k = 0; k < lines; ++k)
            {
                read_[k] += step[k];
                const auto whole = (int) read_[k];
                const auto part = read_[k] - (float) whole;
                const auto p = at_ - whole;
                const auto a = tank[((p + 1) & mask) * lines + k], b = tank[(p & mask) * lines + k];
                const auto c = tank[((p - 1) & mask) * lines + k], d = tank[((p - 2) & mask) * lines + k];
                const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
                y[k] = ((c3 * part + c2) * part + c1) * part + b;
            }
            // 대역별로 줄이기
            for (int k = 0; k < lines; ++k)
            {
                lowState_[k] += crossLow_ * (y[k] - lowState_[k]);
                highState_[k] += crossHigh_ * (y[k] - highState_[k]);
                const auto low = lowState_[k], mid = highState_[k] - low, high = y[k] - highState_[k];
                y[k] = low * keepLow_[k] + mid * keepMid_[k] + high * keepHigh_[k];
            }
            // 나가는 소리: 짝수 줄은 왼쪽, 홀수 줄은 오른쪽
            float outL = 0.0f, outR = 0.0f;
            for (int k = 0; k < lines; k += 4)
            {
                outL += y[k] - y[k + 2];
                outR += y[k + 1] - y[k + 3];
            }
            // 섞기: 4 x 4 하우스홀더를 두 방향으로 (모든 줄이 모든 줄에 같은 크기로 들어간다)
            float column[4];
            for (int c = 0; c < 4; ++c)
                column[c] = 0.5f * (y[c] + y[4 + c] + y[8 + c] + y[12 + c]);
            for (int k = 0; k < lines; k += 4)
                for (int c = 0; c < 4; ++c)
                    y[k + c] -= column[c];
            for (int k = 0; k < lines; k += 4)
            {
                const auto row = 0.5f * (y[k] + y[k + 1] + y[k + 2] + y[k + 3]);
                for (int c = 0; c < 4; ++c)
                    y[k + c] -= row;
            }
            auto* write = tank + (at_ & mask) * lines;
            for (int k = 0; k < 8; ++k)
            {
                write[k] = y[k] + 0.5f * x[k];
                write[k + 8] = y[k + 8] + (k % 2 == 0 ? 0.5f : -0.5f) * x[7 - k];
            }

            // 반짝임: 울림을 한 옥타브 올려 다시 넣는다 (두 머리가 번갈아 읽는다)
            if (shimmering)
            {
                shift_[0].push (outL);
                shift_[1].push (outR);
                shiftPhase_ += grainStep;
                if (shiftPhase_ >= 1.0f)
                    shiftPhase_ -= 1.0f;
                const auto other = shiftPhase_ < 0.5f ? shiftPhase_ + 0.5f : shiftPhase_ - 0.5f;
                const auto w1 = 0.5f - 0.5f * std::cos (dsp::twoPi * shiftPhase_), w2 = 1.0f - w1;
                const auto d1 = (1.0f - shiftPhase_) * grain + 3.0f, d2 = (1.0f - other) * grain + 3.0f;
                for (int c = 0; c < 2; ++c)
                {
                    const auto v = shift_[c].linear (d1) * w1 + shift_[c].linear (d2) * w2;
                    shimmerIn_[c] = dsp::soft (upLow_[c].low (v) * 0.9f);
                }
            }
            else
                shimmerIn_[0] = shimmerIn_[1] = 0.0f;

            // 끊기는 울림: 들어오는 소리가 잦아든 뒤 정해진 시간이 지나면 뚝 끊는다
            const auto loud = std::max (std::abs (dryL), std::abs (dryR));
            if (s.kind == 6)
            {
                gateEnv_ = std::max (loud, gateEnv_ * 0.9995f);
                if (loud > 0.02f && loud > gateEnv_ * 0.5f)
                    hold_ = gateHold;
                else if (hold_ > 0)
                    --hold_;
                const auto open = hold_ > 0 ? 1.0f : 0.0f;
                gate_ += (open - gate_) * (open > gate_ ? 0.02f : gateFall);
            }
            else
                gate_ = 1.0f;

            // 비키기
            duckEnv_ += (loud - duckEnv_) * (loud > duckEnv_ ? attack : release);
            const auto away = s.duck > 0.001f ? 1.0f / (1.0f + s.duck * 14.0f * duckEnv_) : 1.0f;

            const auto wallGain = wall0 + (wall1 - wall0) * f, hazeGain = haze0 + (haze1 - haze0) * f, tailGain = (tail0 + (tail1 - tail0) * f) * gate_;
            auto wetL = (wallL * wallGain + (x[0] - x[3] + x[5]) * hazeGain + outL * tailGain) * away;
            auto wetR = (wallR * wallGain + (x[1] - x[2] + x[6]) * hazeGain + outR * tailGain) * away;
            const auto middle = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * (side0 + (side1 - side0) * f);
            wetL = middle + side;
            wetR = middle - side;
            const auto wet = mix0 + (mix1 - mix0) * f;
            // 반반까지는 마른 소리가 그대로 남고, 그 뒤로 줄어든다
            const auto dryGain = std::min (1.0f, 2.0f * (1.0f - wet)), wetGain = std::min (1.0f, 2.0f * wet);
            l[i] = dryL * dryGain + wetL * wetGain;
            r[i] = dryR * dryGain + wetR * wetGain;
            sum += wetL * wetL + wetR * wetR;
            ++at_;
        }
        energy_ = std::sqrt (sum / (float) (2 * n));
        for (int i = 0; i < lines; ++i)
            read_[i] = readGoal_[i];
    }

    /** 용수철: 높은 소리일수록 늦게 온다 (다섯 표본씩 건너뛰는 전대역통과를 길게 잇는다). 네 가닥, 4.5 kHz 까지 */
    void drip (float (&x)[8]) noexcept
    {
        float v[4] = { x[0], x[1], 0.7f * x[0], 0.7f * x[1] };
        coil_ = coil_ == 0 ? skip - 1 : coil_ - 1;
        for (int k = 0; k < coils; ++k)
        {
            auto* z = coilState_[k][coil_];
            for (int c = 0; c < 4; ++c)
            {
                // y = a x + z, z' = x - a y
                const auto y = coilA[c] * v[c] + z[c];
                z[c] = v[c] - coilA[c] * y;
                v[c] = y;
            }
        }
        for (int c = 0; c < 4; ++c)
        {
            coilLow_[0][c] += coilCut_ * (v[c] - coilLow_[0][c]);
            coilLow_[1][c] += coilCut_ * (coilLow_[0][c] - coilLow_[1][c]);
            x[c] = x[c + 4] = 1.3f * coilLow_[1][c];
        }
    }

    static constexpr int walls = 12, coils = 56, skip = 5;
    static constexpr float coilA[4] = { 0.62f, 0.60f, 0.57f, 0.64f };
    alignas (16) float coilState_[coils][skip][4] {}, coilLow_[2][4] {};
    int coil_ = 0;
    float coilCut_ = 0.5f;
    float rate_ = 48000.0f;
    int at_ = 0, tankSize_ = 64, diffuseSize_[stages] { 64, 64, 64, 64 };
    std::vector<float> tank_, diffuse_[stages];
    dsp::Line pre_[2], shift_[2];
    float length_[lines] {}, read_[lines] {}, readGoal_[lines] {};
    alignas (16) float keepLow_[lines] {}, keepMid_[lines] {}, keepHigh_[lines] {}, lowState_[lines] {}, highState_[lines] {};
    dsp::Wave wave_[lines];
    int diffuseFrom_[stages][8] {}, diffuseTo_[stages][8] {}, wallFrom_[2][walls] {}, wallTo_[2][walls] {}, preFrom_ = 0, preTo_ = 0;
    float wallGain_[2][walls] {};
    float crossLow_ = 0, crossHigh_ = 0, freeze_ = 0, lastLowCut_ = 0, lastHighCut_ = 0;
    dsp::Glide wallLevel_, haze_, tailLevel_, mix_, side_, inLevel_, shimmer_;
    dsp::Biquad cutLow_[1], cutHigh_[1];
    dsp::OnePole upLow_[2];
    float duckEnv_ = 0, gateEnv_ = 0, gate_ = 0, shiftPhase_ = 0, shimmerIn_[2] {}, energy_ = 0;
    int hold_ = 0;
    bool fresh_ = true;
};

} // namespace pd::reverb
