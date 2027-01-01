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

/** 하다마르 섞기: 여덟 갈래를 에너지 그대로 고르게 섞는다 (갈래마다 네 표본씩) */
inline void hadamard8 (dsp::F4 (&x)[8]) noexcept
{
    dsp::F4 y[8];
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
        tank_.assign ((size_t) ((tankSize_ + guard) * lines), 0.0f);
        for (int s = 0; s < stages; ++s)
        {
            // 앞 단일수록 짧게 흩뜨리므로 그만큼만 잡는다 (가장 넓은 방에서 마지막 단이 0.19초)
            const auto seconds = 0.2 * std::pow (0.5, stages - 1 - s);
            diffuseSize_[s] = room (seconds);
            for (auto& d : diffuse_[s])
                d.resize ((int) (seconds * rate_) + chunk);
        }
        for (auto& p : pre_) p.resize ((int) (0.62 * rate) + chunk);
        for (auto& p : shift_) p.resize ((int) (0.2 * rate));
        clear();
    }

    void clear() noexcept
    {
        std::fill (tank_.begin(), tank_.end(), 0.0f);
        for (auto& stage : diffuse_)
            for (auto& d : stage)
                d.clear();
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
        for (int i = 0; i < lines; ++i)
        {
            wave_[i].restart();
            wave_[i].rate (0.11f + 0.83f * dice (i, 23), rate_);
            drift_[i] = dice (i, 31);
        }
        paceFor_ = 0;
        crossLow_ = 1.0f - std::exp (-dsp::twoPi * 250.0f / rate_);
        crossHigh_ = 1.0f - std::exp (-dsp::twoPi * std::min (5000.0f, rate_ * 0.3f) / rate_);
        duckAttack_ = 1.0f - std::exp (-1.0f / (0.004f * rate_));
        duckRelease_ = 1.0f - std::exp (-1.0f / (0.22f * rate_));
        gateFall_ = 1.0f - std::exp (-1.0f / (0.012f * rate_));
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
            if (m == chunk)
                run<chunk> (l, r, m, s);
            else
                run<0> (l, r, m, s);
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

    /** 이번 묶음이 갈 곳: 길이 · 줄어드는 정도 · 필터. 손잡이가 그대로면 앞 묶음에서 셈한 것을 그대로 쓴다 (지수와 거듭제곱이 백 번 넘게 든다) */
    void aim (const Settings& s, int m) noexcept
    {
        const auto& k = shape (s.kind);
        const auto ms = rate_ * 0.001f;
        if (m != paceFor_)
        {
            paceFor_ = m;
            ease_ = 1.0f - std::exp (-(float) m / (0.12f * rate_));
            easeFreeze_ = 1.0f - std::exp (-(float) m / (0.05f * rate_));
            easeLevel_ = 1.0f - std::exp (-(float) m / (0.02f * rate_));
        }
        const auto same = ! fresh_ && s.kind == last_.kind && s.size == last_.size && s.decay == last_.decay && s.preDelay == last_.preDelay
                       && s.density == last_.density && s.lowDecay == last_.lowDecay && s.highDecay == last_.highDecay;
        last_ = s;
        if (! same)
            place (s, k);
        else if (moved_)
            settle();

        // 되먹임 줄
        const auto frozen = s.freeze ? 1.0f : 0.0f, was = freeze_;
        freeze_ = fresh_ ? frozen : freeze_ + (frozen - freeze_) * easeFreeze_;
        const auto time = s.kind == 6 ? std::max (2.5f, s.decay * 4.0f) : s.decay;
        for (int i = 0; i < lines; ++i)
        {
            // 크기를 돌리면 천천히 옮겨 간다 (한 표본에 0.4 표본보다 빠르지 않게: 테이프를 당기는 듯한 소리)
            const auto before = length_[i], goal = lengthGoal_[i];
            length_[i] = fresh_ ? goal : before + std::clamp ((goal - before) * ease_, -0.4f * (float) m, 0.4f * (float) m);
            if (same && length_[i] == before && freeze_ == was)
                continue;
            // 이 줄을 한 번 돌 때 줄어드는 정도 (대역마다)
            const auto loop = length_[i] / rate_;
            const auto keep = [&] (float seconds) { return std::pow (10.0f, -3.0f * loop / std::max (0.05f, seconds)); };
            const auto mid = keep (time), low = keep (time * s.lowDecay), high = keep (time * s.highDecay);
            const auto hold = 0.99999f;
            keepMid_[i] = mid + (hold - mid) * freeze_;
            keepLow_[i] = low + (hold - low) * freeze_;
            keepHigh_[i] = high + (hold - high) * freeze_;
        }
        // 줄마다 다른 빠르기로 아주 조금씩 길이가 흔들린다
        const auto depth = s.motion * k.motion * 0.22f * ms * (1.0f - freeze_);
        for (int i = 0; i < lines; ++i)
        {
            wave_[i].advance (m);
            readGoal_[i] = length_[i] + depth * (1.0f + wave_[i].sine (drift_[i]));
        }
        if (fresh_)
            std::copy (readGoal_, readGoal_ + lines, read_);

        // 크기: 오래 울릴수록 겹쳐 쌓이므로 그만큼 덜어 낸다 (다는 아니고: 큰 방은 조금 더 크게 들려야 한다)
        const auto e = std::clamp (s.early, 0.0f, 1.0f);
        const auto near = s.kind == 5 ? 1.0f : std::min (1.0f, 2.0f * (1.0f - e));
        const auto wallGoal = k.walls * near * 0.42f;
        haze_.to (k.haze * near * 0.5f);
        const auto tailGoal = k.tail * std::min (1.0f, 2.0f * e) * lean_ * 0.62f;
        wallLevel_.to (wallGoal);
        tailLevel_.to (tailGoal);
        mix_.to (std::clamp (s.mix, 0.0f, 1.0f));
        side_.to (std::clamp (s.width, 0.0f, 1.5f));
        inLevel_.to (1.0f - freeze_);
        // 한 바퀴 도는 크기가 1 을 넘지 않게: 오래 울릴수록 조금만 되돌려 넣는다
        shimmer_.to (std::clamp (s.shimmer, 0.0f, 1.0f) * 0.42f * std::sqrt (1.0f - average_ * average_));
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

    /** 손잡이가 바뀌었을 때: 줄과 벽의 자리 */
    void place (const Settings& s, const Shape& k) noexcept
    {
        const auto scale = 0.45f * std::pow (3.6f, std::clamp (s.size, 0.0f, 1.0f)); // 0.45 … 1.62
        const auto ms = rate_ * 0.001f;
        // 되먹임 줄: 가장 짧은 것부터 가장 긴 것까지 로그로 벌리고 조금씩 어긋나게 (서로 배수가 되면 쇳소리가 난다)
        for (int i = 0; i < lines; ++i)
        {
            const auto at = ((float) i + 0.15f + 0.7f * dice (i, 11)) / (float) lines;
            lengthGoal_[i] = std::clamp (k.shortest * std::pow (k.longest / k.shortest, at) * scale * ms, (float) (chunk + 4), (float) (tankSize_ - chunk - 8));
        }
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
                const auto at = ((float) w + 0.2f + 0.7f * dice (w, 200 + c)) / (float) walls;
                const auto t = (k.firstWall + (k.lastWall - k.firstWall) * at * at) * scale * ms;
                const auto goal = std::clamp (t + 1.0f, 1.0f, 0.55f * rate_);
                wallFrom_[c][w] = fresh_ ? (int) goal : wallTo_[c][w];
                wallTo_[c][w] = (int) goal;
                const auto far = k.firstWall / std::max (0.1f, t / ms / scale + 0.6f * k.lastWall);
                wallGain_[c][w] = (dice (w, 300 + c) < 0.5f ? -1.0f : 1.0f) * (0.35f + far) * (1.0f - 0.55f * at);
            }
        const auto goalPre = std::clamp (s.preDelay * rate_, 0.0f, 0.5f * rate_);
        preFrom_ = fresh_ ? (int) goalPre : preTo_;
        preTo_ = (int) goalPre;
        moved_ = true;
        average_ = std::pow (10.0f, -3.0f * 0.5f * (k.shortest + k.longest) * scale * 0.001f / std::max (0.05f, s.decay));
        lean_ = std::pow (1.0f - average_ * average_, 0.42f);
    }

    /** 새 자리로 다 넘어왔다 */
    void settle() noexcept
    {
        std::memcpy (diffuseFrom_, diffuseTo_, sizeof (diffuseTo_));
        std::memcpy (wallFrom_, wallTo_, sizeof (wallTo_));
        preFrom_ = preTo_;
        moved_ = false;
    }

    /** 지연 줄에서 n 표본. 자리가 옮겨 가는 중이면 옛 자리에서 새 자리로 겹쳐 넘긴다 */
    [[gnu::always_inline]] static void fetch (const dsp::Line& line, int to, int from, const float* fade, float* __restrict out, int n) noexcept
    {
        float spare[2][chunk];
        const auto* a = line.see (to + n - 1, n, spare[0]);
        if (to == from)
        {
            std::memcpy (out, a, sizeof (float) * (size_t) n);
            return;
        }
        const auto* b = line.see (from + n - 1, n, spare[1]);
        for (int i = 0; i < n; ++i)
            out[i] = a[i] * fade[i] + b[i] * (1.0f - fade[i]);
    }

    /** 한 묶음(32표본까지)을 단계마다 한꺼번에. 되먹임 줄은 묶음보다 늘 길어서 (chunk + 4 표본부터) 먼저 다 읽고 나중에 다 적어도 같다 */
    template <int whole> // 거의 늘 꽉 찬 묶음이다: 길이를 미리 아는 것으로 따로 만들어 두면 고리를 다 펼 수 있다
    void run (float* __restrict l, float* __restrict r, int given, const Settings& s) noexcept
    {
        const auto n = whole > 0 ? whole : given;
        const auto coefficient = easeLevel_;
        const auto wall0 = wallLevel_.now, wall1 = wallLevel_.next (coefficient);
        const auto haze0 = haze_.now, haze1 = haze_.next (coefficient);
        const auto tail0 = tailLevel_.now, tail1 = tailLevel_.next (coefficient);
        const auto mix0 = mix_.now, mix1 = mix_.next (coefficient);
        const auto side0 = side_.now, side1 = side_.next (coefficient);
        const auto in0 = inLevel_.now, in1 = inLevel_.next (coefficient);
        const auto up0 = shimmer_.now, up1 = shimmer_.next (coefficient);
        const auto one = 1.0f / (float) n;
        float fade[chunk];
        for (int i = 0; i < n; ++i)
            fade[i] = (float) (i + 1) * one;

        alignas (16) float in[2][chunk];
        std::memcpy (in[0], l, sizeof (float) * (size_t) n);
        std::memcpy (in[1], r, sizeof (float) * (size_t) n);
        dsp::Biquad::process (cutLow_[0], cutHigh_[0], in[0], in[1], n);
        for (auto& c : in)
            for (int i = 0; i < n; ++i)
                c[i] *= in0 + (in1 - in0) * fade[i];
        pre_[0].push (in[0], n);
        pre_[1].push (in[1], n);

        // 되먹임 지연 망: 읽고, 대역별로 줄이고, 섞는다
        alignas (16) float ring[chunk][lines], out[2][chunk];
        recirculate (ring, out, one, n);

        // 반짝임: 울림을 한 옥타브 올려 다음 표본에 다시 넣는다
        float again[2][chunk + 1];
        const auto shimmering = up0 > 1.0e-4f || up1 > 1.0e-4f;
        if (shimmering)
            lift (out, again, n);
        else
            shimmerIn_[0] = shimmerIn_[1] = 0.0f;

        // 앞선 반사
        float wall[2][chunk] {};
        for (int w = 0; w < walls; ++w)
            for (int c = 0; c < 2; ++c)
            {
                // 셋에 하나는 반대쪽 소리가 맞은편 벽에서 온다
                const auto& line = pre_[w % 3 == 2 ? 1 - c : c];
                const auto to = preTo_ + wallTo_[c][w], from = preFrom_ + wallFrom_[c][w];
                float spare[chunk];
                const float* a = spare;
                if (to == from)
                    a = line.see (to + n - 1, n, spare);
                else
                    fetch (line, to, from, fade, spare, n);
                auto* __restrict sum = wall[c];
                const auto gain = wallGain_[c][w];
                for (int i = 0; i < n; ++i)
                    sum[i] += a[i] * gain;
            }

        // 흩뜨리기: 여덟 갈래로 나눠 지연 → 섞기를 네 번
        alignas (16) float x[8][chunk] {};
        for (int c = 0; c < 2; ++c)
        {
            fetch (pre_[c], preTo_, preFrom_, fade, x[c], n);
            if (shimmering)
                for (int i = 0; i < n; ++i)
                    x[c][i] += again[c][i] * (up0 + (up1 - up0) * fade[i]);
        }
        if (s.kind == 7)
            drip (x, n);
        else
            for (int c = 2; c < 8; ++c)
                std::memcpy (x[c], x[c - 2], sizeof (x[c]));
        for (int t = 0; t < stages; ++t)
        {
            alignas (16) float spare[8][chunk + 4];
            const float* late[8];
            dsp::F4 sign[8];
            for (int c = 0; c < 8; ++c)
            {
                auto& d = diffuse_[t][c];
                const auto to = diffuseTo_[t][c], from = diffuseFrom_[t][c];
                d.push (x[c], n);
                sign[c] = dsp::splat (((t + c) * 5) % 3 == 0 ? -1.0f : 1.0f);
                if (to == from)
                    late[c] = d.see (to + n - 1, n, spare[c]);
                else
                {
                    fetch (d, to, from, fade, spare[c], n);
                    late[c] = spare[c];
                }
            }
            for (int i = 0; i < n; i += 4)
            {
                dsp::F4 v[8];
                for (int c = 0; c < 8; ++c)
                    v[c] = dsp::load (late[c] + i) * sign[c];
                hadamard8 (v);
                for (int c = 0; c < 8; ++c)
                    dsp::store (x[c] + i, v[c]);
            }
        }
        feed (ring, x, n);

        // 끊기는 울림 · 비키기: 표본마다 앞 표본을 보고 정한다
        float tail[chunk], away[chunk];
        const auto gateHold = (int) (std::max (0.04f, s.decay) * rate_);
        for (int i = 0; i < n; ++i)
        {
            const auto loud = std::max (std::abs (l[i]), std::abs (r[i]));
            if (s.kind == 6)
            {
                // 들어오는 소리가 잦아든 뒤 정해진 시간이 지나면 뚝 끊는다
                gateEnv_ = std::max (loud, gateEnv_ * 0.9995f);
                if (loud > 0.02f && loud > gateEnv_ * 0.5f)
                    hold_ = gateHold;
                else if (hold_ > 0)
                    --hold_;
                const auto open = hold_ > 0 ? 1.0f : 0.0f;
                gate_ += (open - gate_) * (open > gate_ ? 0.02f : gateFall_);
            }
            else
                gate_ = 1.0f;
            tail[i] = (tail0 + (tail1 - tail0) * fade[i]) * gate_;
            duckEnv_ += (loud - duckEnv_) * (loud > duckEnv_ ? duckAttack_ : duckRelease_);
            away[i] = s.duck > 0.001f ? 1.0f / (1.0f + s.duck * 14.0f * duckEnv_) : 1.0f;
        }

        alignas (16) float wet[2][chunk] {};
        for (int i = 0; i < n; ++i)
        {
            const auto f = fade[i];
            const auto wallGain = wall0 + (wall1 - wall0) * f, hazeGain = haze0 + (haze1 - haze0) * f;
            const auto wetL = (wall[0][i] * wallGain + (x[0][i] - x[3][i] + x[5][i]) * hazeGain + out[0][i] * tail[i]) * away[i];
            const auto wetR = (wall[1][i] * wallGain + (x[1][i] - x[2][i] + x[6][i]) * hazeGain + out[1][i] * tail[i]) * away[i];
            const auto middle = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * (side0 + (side1 - side0) * f);
            wet[0][i] = middle + side;
            wet[1][i] = middle - side;
        }
        for (int i = 0; i < n; ++i)
        {
            const auto amount = mix0 + (mix1 - mix0) * fade[i];
            // 반반까지는 마른 소리가 그대로 남고, 그 뒤로 줄어든다
            const auto dryGain = std::min (1.0f, 2.0f * (1.0f - amount)), wetGain = std::min (1.0f, 2.0f * amount);
            l[i] = l[i] * dryGain + wet[0][i] * wetGain;
            r[i] = r[i] * dryGain + wet[1][i] * wetGain;
        }
        dsp::F4 sum {};
        for (int i = 0; i < n; i += 4)
        {
            const auto a = dsp::load (wet[0] + i), b = dsp::load (wet[1] + i);
            sum += a * a + b * b;
        }
        energy_ = std::sqrt (dsp::sum (sum) / (float) (2 * n));
        at_ += n;
    }

    /** 되먹임 줄 열여섯을 넷씩: 읽기 (소수 자리는 네 표본으로 잇는다) → 대역별로 줄이기 → 섞기.
        ring: 다시 넣을 소리 (표본마다 열여섯), out: 나가는 소리 (짝수 줄은 왼쪽, 홀수 줄은 오른쪽) */
    [[gnu::always_inline]] void recirculate (float (&ring)[chunk][lines], float (&out)[2][chunk], float one, int n) noexcept
    {
        constexpr int groups = lines / 4;
        const auto mask = tankSize_ - 1, stride = tankSize_ + guard;
        dsp::F4 at[groups], step[groups], low[groups], high[groups], keepLow[groups], keepMid[groups], keepHigh[groups];
        for (int g = 0; g < groups; ++g)
        {
            const auto k = g * 4;
            at[g] = dsp::load (read_ + k);
            step[g] = (dsp::load (readGoal_ + k) - at[g]) * one;
            low[g] = dsp::load (lowState_ + k);
            high[g] = dsp::load (highState_ + k);
            keepLow[g] = dsp::load (keepLow_ + k);
            keepMid[g] = dsp::load (keepMid_ + k);
            keepHigh[g] = dsp::load (keepHigh_ + k);
        }
        const auto* tank = tank_.data();
        for (int i = 0; i < n; ++i)
        {
            dsp::F4 y[groups];
            for (int g = 0; g < groups; ++g)
            {
                at[g] += step[g];
                const auto whole = __builtin_convertvector (at[g], dsp::I4);
                const auto part = at[g] - __builtin_convertvector (whole, dsp::F4);
                const auto from = (at_ + i - 2 - whole) & mask;
                const auto* line = tank + (size_t) (g * 4) * (size_t) stride;
                // 둘 뒤 · 하나 뒤 · 여기 · 하나 앞
                auto d = dsp::load (line + from[0]), c = dsp::load (line + stride + from[1]);
                auto b = dsp::load (line + 2 * stride + from[2]), a = dsp::load (line + 3 * stride + from[3]);
                dsp::turn (d, c, b, a);
                const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
                const auto x = ((c3 * part + c2) * part + c1) * part + b;
                low[g] += crossLow_ * (x - low[g]);
                high[g] += crossHigh_ * (x - high[g]);
                y[g] = low[g] * keepLow[g] + (high[g] - low[g]) * keepMid[g] + (x - high[g]) * keepHigh[g];
            }
            const auto all = y[0] + y[1] + y[2] + y[3];
            out[0][i] = all[0] - all[2];
            out[1][i] = all[1] - all[3];
            // 4 x 4 하우스홀더를 두 방향으로 (모든 줄이 모든 줄에 같은 크기로 들어간다)
            const auto column = 0.5f * all;
            for (int g = 0; g < groups; ++g)
            {
                const auto v = y[g] - column;
                dsp::store (ring[i] + g * 4, v - 0.5f * dsp::sum (v));
            }
        }
        for (int g = 0; g < groups; ++g)
        {
            dsp::store (lowState_ + g * 4, low[g]);
            dsp::store (highState_ + g * 4, high[g]);
        }
        std::copy (readGoal_, readGoal_ + lines, read_);
    }

    /** 섞은 것에 새로 흩뜨린 소리를 더해 되먹임 줄에 적는다 */
    [[gnu::always_inline]] void feed (const float (&ring)[chunk][lines], const float (&x)[8][chunk], int n) noexcept
    {
        const auto mask = tankSize_ - 1, stride = tankSize_ + guard, start = at_ & mask, first = std::min (n, tankSize_ - start);
        for (int k = 0; k < lines; k += 4)
        {
            alignas (16) float w[4][chunk];
            for (int i = 0; i < n; i += 4)
            {
                // n 이 넷의 배수가 아니면 뒤쪽은 아무 값이나 읽지만 적지는 않는다
                auto a = dsp::load (ring[i] + k), b = dsp::load (ring[i + 1] + k), c = dsp::load (ring[i + 2] + k), d = dsp::load (ring[i + 3] + k);
                dsp::turn (a, b, c, d);
                const dsp::F4 v[4] = { a, b, c, d };
                for (int j = 0; j < 4; ++j)
                {
                    const auto line = k + j;
                    const auto& from = line < 8 ? x[line] : x[15 - line];
                    dsp::store (w[j] + i, v[j] + (line < 8 || line % 2 == 0 ? 0.5f : -0.5f) * dsp::load (from + i));
                }
            }
            for (int j = 0; j < 4; ++j)
            {
                auto* line = tank_.data() + (size_t) (k + j) * (size_t) stride;
                if (first == n)
                    std::memcpy (line + start, w[j], sizeof (float) * (size_t) n);
                else
                {
                    std::memcpy (line + start, w[j], sizeof (float) * (size_t) first);
                    std::memcpy (line, w[j] + first, sizeof (float) * (size_t) (n - first));
                }
                if (start < guard || first < n)
                    std::memcpy (line + tankSize_, line, sizeof (float) * guard); // 끝을 넘어 이어 읽을 수 있게
            }
        }
    }

    /** 울림을 한 옥타브 올린다 (두 머리가 번갈아 읽는다). again[c][i]: i 번째 표본에 다시 넣을 소리 */
    void lift (const float (&out)[2][chunk], float (&again)[2][chunk + 1], int n) noexcept
    {
        const auto grain = 0.085f * rate_, grainStep = 1.0f / grain;
        again[0][0] = shimmerIn_[0];
        again[1][0] = shimmerIn_[1];
        for (int i = 0; i < n; ++i)
        {
            shift_[0].push (out[0][i]);
            shift_[1].push (out[1][i]);
            shiftPhase_ += grainStep;
            if (shiftPhase_ >= 1.0f)
                shiftPhase_ -= 1.0f;
            const auto other = shiftPhase_ < 0.5f ? shiftPhase_ + 0.5f : shiftPhase_ - 0.5f;
            const auto w1 = 0.5f - 0.5f * dsp::sine (dsp::splat (shiftPhase_ + 0.25f))[0], w2 = 1.0f - w1;
            const auto d1 = (1.0f - shiftPhase_) * grain + 3.0f, d2 = (1.0f - other) * grain + 3.0f;
            for (int c = 0; c < 2; ++c)
            {
                const auto v = shift_[c].linear (d1) * w1 + shift_[c].linear (d2) * w2;
                again[c][i + 1] = dsp::soft (upLow_[c].low (v) * 0.9f);
            }
        }
        shimmerIn_[0] = again[0][n];
        shimmerIn_[1] = again[1][n];
    }

    /** 용수철: 높은 소리일수록 늦게 온다 (다섯 표본씩 건너뛰는 전대역통과를 길게 잇는다). 네 가닥, 4.5 kHz 까지.
        한 단씩 묶음을 통째로 지난다: 다섯 표본 안에서는 서로 기다릴 것이 없다 */
    void drip (float (&x)[8][chunk], int n) noexcept
    {
        dsp::F4 v[chunk];
        int place[chunk];
        for (int i = 0; i < n; ++i)
        {
            v[i] = dsp::F4 { x[0][i], x[1][i], 0.7f * x[0][i], 0.7f * x[1][i] };
            coil_ = coil_ == 0 ? skip - 1 : coil_ - 1;
            place[i] = coil_;
        }
        const auto a = dsp::load (coilA);
        for (int k = 0; k < coils; ++k)
            for (int i = 0; i < n; ++i)
            {
                // y = a x + z, z' = x - a y
                auto* z = coilState_[k][place[i]];
                const auto y = a * v[i] + dsp::load (z);
                dsp::store (z, v[i] - a * y);
                v[i] = y;
            }
        auto low0 = dsp::load (coilLow_[0]), low1 = dsp::load (coilLow_[1]);
        for (int i = 0; i < n; ++i)
        {
            low0 += coilCut_ * (v[i] - low0);
            low1 += coilCut_ * (low0 - low1);
            for (int c = 0; c < 4; ++c)
                x[c][i] = x[c + 4][i] = 1.3f * low1[c];
        }
        dsp::store (coilLow_[0], low0);
        dsp::store (coilLow_[1], low1);
    }

    static constexpr int walls = 12, coils = 56, skip = 5;
    static constexpr float coilA[4] = { 0.62f, 0.60f, 0.57f, 0.64f };
    alignas (16) float coilState_[coils][skip][4] {}, coilLow_[2][4] {};
    int coil_ = 0;
    float coilCut_ = 0.5f;
    float rate_ = 48000.0f;
    int at_ = 0, tankSize_ = 64, diffuseSize_[stages] { 64, 64, 64, 64 };
    static constexpr int guard = 4; // 되먹임 줄의 끝에 처음 몇 표본을 한 번 더 둔다
    std::vector<float> tank_;       // 줄마다 따로 이어서: 읽는 자리가 줄마다 다르므로 그래야 캐시를 덜 드나든다
    dsp::Line pre_[2], shift_[2], diffuse_[stages][8];
    float length_[lines] {}, lengthGoal_[lines] {}, read_[lines] {}, readGoal_[lines] {}, drift_[lines] {};
    alignas (16) float keepLow_[lines] {}, keepMid_[lines] {}, keepHigh_[lines] {}, lowState_[lines] {}, highState_[lines] {};
    dsp::Wave wave_[lines];
    int diffuseFrom_[stages][8] {}, diffuseTo_[stages][8] {}, wallFrom_[2][walls] {}, wallTo_[2][walls] {}, preFrom_ = 0, preTo_ = 0;
    float wallGain_[2][walls] {};
    float crossLow_ = 0, crossHigh_ = 0, freeze_ = 0, lastLowCut_ = 0, lastHighCut_ = 0;
    dsp::Glide wallLevel_, haze_, tailLevel_, mix_, side_, inLevel_, shimmer_;
    dsp::Biquad cutLow_[1], cutHigh_[1];
    dsp::OnePole upLow_[2];
    Settings last_;       // 앞 묶음의 손잡이
    bool moved_ = false;  // 자리가 옮겨 가는 중
    int paceFor_ = 0;     // 아래 셋을 셈한 묶음 길이
    float ease_ = 0, easeFreeze_ = 0, easeLevel_ = 0, average_ = 0, lean_ = 1, duckAttack_ = 0, duckRelease_ = 0, gateFall_ = 0;
    float duckEnv_ = 0, gateEnv_ = 0, gate_ = 0, shiftPhase_ = 0, shimmerIn_[2] {}, energy_ = 0;
    int hold_ = 0;
    bool fresh_ = true;
};

} // namespace pd::reverb
