#pragma once

#include "Dsp.h"
#include <utility>

/** 순정 악기 뒤에 붙는 이펙트: 앰프 · 톤 · 코러스/페이저/트레몰로/로터리 · 컴프레서 · 딜레이 · 울림.
    소리 하나마다 이 가운데 필요한 것만 켠다. 켜지 않은 것은 일을 하지 않는다. */
namespace pd::sounds
{

struct Fx
{
    // 앰프 (0 = 끔)
    float drive = 0.0f;          // dB
    int amp = 0;                 // 0 없음(따뜻한 포화) · 1 맑은 앰프 · 2 크런치 · 3 하이게인 · 4 베이스 앰프 · 5 테이프
    float bass = 0.0f, middle = 0.0f, treble = 0.0f; // 앰프 톤 (dB)
    // 톤
    float lowCut = 0.0f;         // Hz (0 = 끔)
    float highCut = 20000.0f;
    float low = 0.0f, lowAt = 120.0f, mid = 0.0f, midAt = 800.0f, midQ = 0.8f, high = 0.0f, highAt = 6000.0f;
    // 흔들림
    float chorus = 0.0f, chorusRate = 0.6f, chorusDepth = 0.5f;
    float ensemble = 0.0f;       // 현악 합주기의 세 겹 코러스
    float phaser = 0.0f, phaserRate = 0.35f, phaserDepth = 1.0f, phaserFeedback = 0.35f;
    float tremolo = 0.0f, tremoloRate = 5.0f; bool pan = false; // pan: 좌우로 오간다
    float rotary = 0.0f; bool fast = false;
    // 크기
    float squeeze = 0.0f;        // 0 … 1
    // 딜레이
    float echo = 0.0f, echoBeats = 0.75f, echoFeedback = 0.35f, echoTone = 3500.0f, echoWide = 1.0f; // echoWide: 좌우로 번갈아 튀는 정도
    // 울림
    int room = 1;                // 0 방 · 1 홀 · 2 플레이트
    float reverb = 0.0f, reverbTime = 1.8f, preDelay = 0.0f, reverbTone = 0.5f;
    float strings = 0.0f;        // 피아노 줄이 함께 우는 소리 (페달을 밟았을 때)
    float width = 1.0f, gain = 0.0f;
};

namespace fx
{
using namespace dsp;

//==============================================================================
/** 앰프와 스피커: 두 배로 올려서 찌그러뜨리고, 스피커 통의 모양을 필터로 흉내 낸다 */
class Amp
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        clear();
        type_ = -1;
    }
    void clear()
    {
        half_.clear();
        for (auto* b : { &pre_, &tight_, &bass_, &mid_, &treble_, &cabLow_, &cabBump_, &cabDip_, &cabBite_, &cabTop_, &cabTop2_ })
            b->clear();
        dc_[0].z = dc_[1].z = 0.0f;
        first_ = true;
    }
    void set (const Fx& f)
    {
        const auto same = type_ == f.amp && b_ == f.bass && m_ == f.middle && t_ == f.treble;
        drive_.to (f.drive);
        if (std::exchange (first_, false))
            drive_.reset (f.drive); // 첫 음부터 제 세기로
        if (same)
            return;
        type_ = f.amp; b_ = f.bass; m_ = f.middle; t_ = f.treble;
        using K = Biquad::Kind;
        dc_[0].setLow (12.0f, rate_);
        dc_[1].setLow (12.0f, rate_);
        const auto guitar = type_ >= 1 && type_ <= 3;
        tight_.set (guitar ? K::highpass : K::off, type_ == 3 ? 140.0f : 85.0f, 0.707f, 0.0f, rate_);
        pre_.set (guitar ? K::peak : K::off, type_ == 1 ? 2600.0f : 1300.0f, 0.6f, type_ == 1 ? 4.0f : 6.0f, rate_);
        bass_.set (K::lowShelf, type_ == 4 ? 80.0f : 160.0f, 0.707f, b_, rate_);
        mid_.set (K::peak, type_ == 4 ? 500.0f : 650.0f, 0.7f, m_, rate_);
        treble_.set (K::highShelf, type_ == 4 ? 1800.0f : 2500.0f, 0.707f, t_, rate_);
        if (guitar) // 12인치 스피커 두 개 든 통
        {
            cabLow_.set (K::highpass, 78.0f, 0.9f, 0.0f, rate_);
            cabBump_.set (K::peak, 115.0f, 1.1f, 3.5f, rate_);
            cabDip_.set (K::peak, 430.0f, 0.9f, type_ == 1 ? -2.5f : -4.0f, rate_);
            cabBite_.set (K::peak, 2700.0f, 1.2f, type_ == 1 ? 3.5f : 5.0f, rate_);
            cabTop_.set (K::lowpass, type_ == 1 ? 5600.0f : 4700.0f, 0.9f, 0.0f, rate_);
            cabTop2_.set (K::lowpass, type_ == 1 ? 6800.0f : 5600.0f, 0.65f, 0.0f, rate_);
        }
        else if (type_ == 4) // 10인치 넷 든 베이스 통
        {
            cabLow_.set (K::highpass, 36.0f, 0.75f, 0.0f, rate_);
            cabBump_.set (K::peak, 95.0f, 0.9f, 2.5f, rate_);
            cabDip_.set (K::peak, 380.0f, 0.8f, -3.0f, rate_);
            cabBite_.set (K::peak, 1700.0f, 0.9f, 2.5f, rate_);
            cabTop_.set (K::lowpass, 4800.0f, 0.75f, 0.0f, rate_);
            cabTop2_.set (K::off, 0, 1, 0, rate_);
        }
        else
        {
            for (auto* c : { &cabLow_, &cabBump_, &cabDip_, &cabBite_, &cabTop2_ })
                c->set (K::off, 0, 1, 0, rate_);
            cabTop_.set (type_ == 5 ? K::lowpass : K::off, 13000.0f, 0.6f, 0.0f, rate_);
        }
    }
    bool active() const { return type_ > 0 || drive_.goal > 0.05f; }

    void process (float* l, float* r, int n)
    {
        const auto d = lin (drive_.next (0.25f));
        tight_.process (l, r, n);
        pre_.process (l, r, n);
        const auto bias = type_ == 0 || type_ == 5 ? 0.06f : type_ == 4 ? 0.12f : 0.18f; // 짝수 배음
        // 세게 밀면 천장에 닿아 커지지 않는다: 여린 소리 기준으로 크기를 맞춘다
        const auto make = type_ == 3 ? 0.42f / std::pow (d, 0.25f) : 1.0f / std::pow (d, 0.62f);
        for (int c = 0; c < 2; ++c)
        {
            auto* x = c == 0 ? l : r;
            const auto offset = shape (bias);
            for (int i = 0; i < n; ++i)
            {
                float a, b;
                half_.upsample (c, x[i] * d, a, b);
                a = shape (a + bias) - offset;
                b = shape (b + bias) - offset;
                if (type_ == 3) // 두 번째 단
                {
                    a = shape (a * 3.0f - 0.1f);
                    b = shape (b * 3.0f - 0.1f);
                }
                x[i] = dc_[c].high (half_.downsample (c, a, b)) * make;
            }
        }
        for (auto* b : { &bass_, &mid_, &treble_, &cabLow_, &cabBump_, &cabDip_, &cabBite_, &cabTop_, &cabTop2_ })
            b->process (l, r, n);
    }

private:
    static float shape (float x) noexcept { return soft (x); }
    float rate_ = 48000.0f, b_ = 0, m_ = 0, t_ = 0;
    int type_ = -1;
    bool first_ = true;
    Glide drive_;
    Halfband half_;
    OnePole dc_[2];
    Biquad pre_, tight_, bass_, mid_, treble_, cabLow_, cabBump_, cabDip_, cabBite_, cabTop_, cabTop2_;
};

//==============================================================================
/** 코러스 (양쪽이 엇갈려 움직인다)와, 세 겹이 두 빠르기로 흔들리는 합주기 */
class Chorus
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        for (auto& l : line_)
            l.resize ((int) (0.045f * rate));
        clear();
    }
    void clear()
    {
        for (auto& l : line_)
            l.clear();
        slow_.restart();
        quick_.restart();
        for (auto& t : tone_)
        {
            t.setLow (9000.0f, rate_);
            t.z = 0.0f;
        }
    }
    void process (float* l, float* r, int n, const Fx& f)
    {
        const auto wet = f.chorus > 0.001f ? f.chorus : f.ensemble;
        const auto strings = f.chorus <= 0.001f;
        slow_.rate (strings ? 0.62f : f.chorusRate, rate_);
        quick_.rate (6.1f, rate_);
        const auto depth = (strings ? 1.9f : 0.4f + 2.6f * f.chorusDepth) * 0.001f * rate_, mid = (strings ? 9.0f : 7.5f) * 0.001f * rate_;
        const auto dry = 1.0f - 0.3f * wet;
        for (int i = 0; i < n; ++i)
        {
            slow_.advance (1);
            quick_.advance (1);
            line_[0].push (l[i]);
            line_[1].push (r[i]);
            float a, b;
            if (strings)
            {
                const auto wobble = [&] (float o) { return mid + depth * slow_.sine (o) + 0.22f * depth * quick_.sine (o); };
                const auto x = wobble (0.0f), y = wobble (0.333f), z = wobble (0.667f);
                a = 0.62f * (line_[0].tap (x) + 0.8f * line_[1].tap (y) + 0.5f * line_[0].tap (z));
                b = 0.62f * (line_[1].tap (z) + 0.8f * line_[0].tap (y) + 0.5f * line_[1].tap (x));
            }
            else
            {
                a = line_[0].tap (mid + depth * slow_.triangle());
                b = line_[1].tap (mid + depth * slow_.triangle (0.5f));
            }
            l[i] = l[i] * dry + tone_[0].low (a) * wet * 0.85f;
            r[i] = r[i] * dry + tone_[1].low (b) * wet * 0.85f;
        }
    }

private:
    float rate_ = 48000.0f;
    Line line_[2];
    Wave slow_, quick_;
    OnePole tone_[2];
};

/** 여섯 단 페이저 */
class Phaser
{
public:
    void prepare (float rate) { rate_ = rate; clear(); }
    void clear() { std::memset (z_, 0, sizeof (z_)); back_[0] = back_[1] = 0.0f; wave_.restart(); }
    void process (float* l, float* r, int n, const Fx& f)
    {
        wave_.rate (f.phaserRate, rate_);
        const auto wet = f.phaser * 0.7f;
        for (int at = 0; at < n; at += 16)
        {
            const auto m = std::min (16, n - at);
            wave_.advance (m);
            for (int c = 0; c < 2; ++c)
            {
                const auto freq = 350.0f * std::exp2 (1.6f + 1.6f * f.phaserDepth * wave_.sine (c * 0.12f));
                const auto t = std::tan (pi * std::min (freq, rate_ * 0.45f) / rate_);
                const auto k = (t - 1.0f) / (t + 1.0f);
                auto* x = (c == 0 ? l : r) + at;
                for (int i = 0; i < m; ++i)
                {
                    auto y = x[i] + back_[c] * f.phaserFeedback;
                    for (auto& z : z_[c])
                    {
                        const auto out = k * y + z;
                        z = y - k * out;
                        y = out;
                    }
                    back_[c] = y;
                    x[i] = x[i] * (1.0f - 0.35f * wet) + y * wet;
                }
            }
        }
    }

private:
    float rate_ = 48000.0f, z_[2][6] {}, back_[2] {};
    Wave wave_;
};

/** 도는 스피커: 높은 소리는 나팔, 낮은 소리는 북이 따로 돈다 (도플러 + 멀고 가까움). 빠르기는 서서히 바뀐다 */
class Rotary
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        horn_.resize ((int) (0.006f * rate));
        drum_.resize ((int) (0.006f * rate));
        clear();
    }
    void clear()
    {
        horn_.clear();
        drum_.clear();
        split_[0].clear();
        split_[1].clear();
        split_[0].set (Biquad::Kind::lowpass, 780.0f, 0.707f, 0.0f, rate_);
        split_[1].set (Biquad::Kind::highpass, 780.0f, 0.707f, 0.0f, rate_);
        tone_.clear();
        tone_.set (Biquad::Kind::lowpass, 6800.0f, 0.7f, 0.0f, rate_);
        horn2_ = 0.8f;
        drum2_ = 0.7f;
        hornPhase_ = drumPhase_ = 0.0f;
    }
    void process (float* l, float* r, int n, const Fx& f)
    {
        const auto wet = f.rotary;
        for (int i = 0; i < n; ++i)
        {
            horn2_ += ((f.fast ? 6.7f : 0.8f) - horn2_) / (rate_ * (f.fast ? 0.45f : 0.75f));
            drum2_ += ((f.fast ? 5.8f : 0.7f) - drum2_) / (rate_ * (f.fast ? 1.9f : 1.4f));
            hornPhase_ += horn2_ / rate_;
            drumPhase_ += drum2_ / rate_;
            hornPhase_ -= (float) (int) hornPhase_;
            drumPhase_ -= (float) (int) drumPhase_;
            const auto x = 0.5f * (l[i] + r[i]);
            horn_.push (split_[1].tick (0, x));
            drum_.push (split_[0].tick (0, x));
            float out[2];
            for (int m = 0; m < 2; ++m) // 마이크 둘 (90도쯤 벌려)
            {
                const auto a = twoPi * (hornPhase_ + (m == 0 ? 0.0f : 0.31f)), b = -twoPi * (drumPhase_ + (m == 0 ? 0.1f : 0.39f));
                const auto ca = std::cos (a), cb = std::cos (b);
                const auto h = horn_.linear ((0.00095f + 0.00055f * ca) * rate_ + 2.0f) * (0.66f + 0.34f * -ca);
                const auto d = drum_.linear ((0.0011f + 0.0003f * cb) * rate_ + 2.0f) * (0.86f + 0.14f * -cb);
                out[m] = tone_.tick (m, h * 1.15f) + d;
            }
            l[i] += (out[0] * 1.25f - l[i]) * wet;
            r[i] += (out[1] * 1.25f - r[i]) * wet;
        }
    }

private:
    float rate_ = 48000.0f, horn2_ = 0.8f, drum2_ = 0.7f, hornPhase_ = 0.0f, drumPhase_ = 0.0f;
    Line horn_, drum_;
    Biquad split_[2], tone_;
};

//==============================================================================
/** 버스 컴프레서: 손잡이 하나로 (세기 · 비율 · 되키우기를 함께) */
class Squeeze
{
public:
    void prepare (float rate) { rate_ = rate; clear(); }
    void clear() { env_ = 0.0f; last_ = 1.0f; }
    void process (float* l, float* r, int n, float amount)
    {
        const auto threshold = -12.0f - 14.0f * amount, slope = 1.0f - 1.0f / (1.5f + 3.0f * amount);
        const auto up = 1.0f - std::exp (-1.0f / (0.006f * rate_)), down = 1.0f - std::exp (-1.0f / (0.12f * rate_));
        const auto make = -threshold * slope * 0.42f;
        for (int at = 0; at < n; at += 8)
        {
            const auto m = std::min (8, n - at);
            float peak = 0.0f;
            for (int i = 0; i < m; ++i)
                peak = std::max (peak, std::max (std::abs (l[at + i]), std::abs (r[at + i])));
            const auto over = dB (peak) - threshold;
            const auto want = over <= -5.0f ? 0.0f : over >= 5.0f ? over * slope : slope * (over + 5.0f) * (over + 5.0f) / 20.0f;
            const auto c = 1.0f - std::pow (1.0f - (want > env_ ? up : down), (float) m);
            env_ += (want - env_) * c;
            const auto g = lin (make - env_);
            const auto step = (g - last_) / (float) m;
            for (int i = 0; i < m; ++i)
            {
                last_ += step;
                l[at + i] *= last_;
                r[at + i] *= last_;
            }
        }
    }

private:
    float rate_ = 48000.0f, env_ = 0.0f, last_ = 1.0f;
};

//==============================================================================
/** 좌우로 튀는 딜레이 */
class Echo
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        for (auto& l : line_)
            l.resize ((int) (2.6f * rate));
        clear();
    }
    void clear()
    {
        for (auto& l : line_)
            l.clear();
        for (int c = 0; c < 2; ++c)
            top_[c].z = low_[c].z = 0.0f;
        time_ = 0.0f;
    }
    void process (float* l, float* r, int n, const Fx& f, float bpm)
    {
        const auto goal = clamp (f.echoBeats * 60.0f / std::max (30.0f, bpm), 0.02f, 2.5f) * rate_;
        if (time_ <= 0.0f)
            time_ = goal;
        for (int c = 0; c < 2; ++c)
        {
            top_[c].setLow (f.echoTone, rate_);
            low_[c].setLow (220.0f, rate_);
        }
        for (int i = 0; i < n; ++i)
        {
            time_ += (goal - time_) * 0.0004f;
            const auto a = line_[0].linear (time_), b = line_[1].linear (time_);
            const auto x = 0.5f * (l[i] + r[i]);
            line_[0].push (low_[0].high (top_[0].low (x + b * f.echoFeedback)));
            line_[1].push (low_[1].high (top_[1].low (a * (f.echoFeedback > 0.0f ? 0.94f : 0.0f))));
            const auto across = 0.5f * (1.0f - f.echoWide);
            l[i] += (a + (b - a) * across) * f.echo;
            r[i] += (b + (a - b) * across) * f.echo;
        }
    }

private:
    float rate_ = 48000.0f, time_ = 0.0f;
    Line line_[2];
    OnePole top_[2], low_[2];
};

//==============================================================================
/** 울림. 입구에서 흩뜨린 뒤 여덟 자 모양으로 돌리는 전대역통과 울림통 (J. Dattorro 가 1997년 논문에 실은 구조).
    방 · 홀은 앞에 벽에서 처음 되돌아오는 소리를 더한다 */
class Reverb
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        kind_ = -1;
        pre_.resize ((int) (0.2f * rate));
        early_.resize ((int) (0.12f * rate));
        build (1);
    }
    void clear()
    {
        pre_.clear();
        early_.clear();
        for (auto& l : in_) l.clear();
        for (auto& l : ap_) l.clear();
        for (auto& l : delay_) l.clear();
        damp_[0].z = damp_[1].z = 0.0f;
        band_.z = lowCut_.z = 0.0f;
        wave_.restart();
    }
    void process (float* l, float* r, int n, const Fx& f)
    {
        if (kind_ != f.room)
            build (f.room);
        const auto time = std::max (0.15f, f.reverbTime);
        const auto loopSeconds = (len_[0] + len_[1] + len_[2] + len_[3] + apLen_[0] + apLen_[1] + apLen_[2] + apLen_[3]) / rate_ * 0.5f;
        const auto decay = clamp (std::pow (10.0f, -3.0f * loopSeconds * 0.5f / time), 0.05f, 0.965f);
        band_.setLow (2500.0f + 9500.0f * f.reverbTone, rate_);
        lowCut_.setLow (kind_ == 2 ? 180.0f : 130.0f, rate_);
        for (auto& d : damp_)
            d.setLow (1800.0f + 9000.0f * f.reverbTone, rate_);
        wave_.rate (0.71f, rate_);
        const auto pre = (int) clamp (f.preDelay * rate_, 1.0f, 0.19f * rate_);
        const auto early = kind_ == 0 ? 0.75f : kind_ == 1 ? 0.4f : 0.0f;
        const auto wet = f.reverb;
        const auto dry = 1.0f - 0.35f * wet;
        for (int i = 0; i < n; ++i)
        {
            const auto x0 = 0.5f * (l[i] + r[i]);
            pre_.push (band_.low (lowCut_.high (x0)));
            const auto x1 = pre_.tap (pre);
            // 처음 되돌아오는 소리 (좌우가 다르다)
            float eL = 0.0f, eR = 0.0f;
            if (early > 0.0f)
            {
                early_.push (x1);
                for (int k = 0; k < 6; ++k)
                {
                    eL += early_.tap (earlyAt_[0][k]) * earlyGain_[k];
                    eR += early_.tap (earlyAt_[1][k]) * earlyGain_[k];
                }
            }
            // 입구: 흩뜨리기 넷
            auto x = x1;
            for (int k = 0; k < 4; ++k)
            {
                const auto g = k < 2 ? 0.75f : 0.625f;
                const auto d = in_[k].tap (inLen_[k]);
                const auto y = x - g * d;
                in_[k].push (y);
                x = d + g * y;
            }
            // 울림통: 두 갈래가 서로의 끝을 받아 돈다
            wave_.advance (1);
            const auto wob = 7.0f * rate_ / 48000.0f;
            const auto endL = delay_[1].tap (len_[1]), endR = delay_[3].tap (len_[3]);
            float in[2] = { x + decay * endR, x + decay * endL };
            for (int s = 0; s < 2; ++s)
            {
                auto& first = ap_[s * 2];
                const auto d = first.linear ((float) apLen_[s * 2] + wob * wave_.sine (s * 0.25f));
                const auto y = in[s] + 0.7f * d;
                first.push (y);
                delay_[s * 2].push (d - 0.7f * y);
                auto z = damp_[s].low (delay_[s * 2].tap (len_[s * 2])) * decay;
                auto& second = ap_[s * 2 + 1];
                const auto e = second.tap (apLen_[s * 2 + 1]);
                const auto v = z - 0.5f * e;
                second.push (v);
                delay_[s * 2 + 1].push (e + 0.5f * v);
            }
            auto oL = delay_[2].tap (tap_[0]) + delay_[2].tap (tap_[1]) - ap_[3].tap (tap_[2]) + delay_[3].tap (tap_[3])
                      - delay_[0].tap (tap_[4]) - ap_[1].tap (tap_[5]) - delay_[1].tap (tap_[6]);
            auto oR = delay_[0].tap (tap_[7]) + delay_[0].tap (tap_[8]) - ap_[1].tap (tap_[9]) + delay_[1].tap (tap_[10])
                      - delay_[2].tap (tap_[11]) - ap_[3].tap (tap_[12]) - delay_[3].tap (tap_[13]);
            l[i] = l[i] * dry + (oL * 0.6f + eL * early) * wet;
            r[i] = r[i] * dry + (oR * 0.6f + eR * early) * wet;
        }
    }

private:
    void build (int kind)
    {
        kind_ = kind;
        // 방 · 홀 · 플레이트의 크기
        const auto size = (kind == 0 ? 0.42f : kind == 1 ? 1.28f : 0.92f) * rate_ / 29761.0f;
        const auto spread = rate_ / 29761.0f;
        static const int in[4] = { 142, 107, 379, 277 };
        static const int ap[4] = { 672, 1800, 908, 2656 }, d[4] = { 4453, 3720, 4217, 3163 };
        static const int taps[14] = { 266, 2974, 1913, 1996, 1990, 187, 1066, 353, 3627, 1228, 2673, 2111, 335, 121 };
        for (int k = 0; k < 4; ++k)
        {
            inLen_[k] = std::max (1, (int) ((float) in[k] * (kind == 0 ? 0.7f : 1.0f) * spread));
            in_[k].resize (inLen_[k] + 4);
            apLen_[k] = std::max (24, (int) ((float) ap[k] * size));
            ap_[k].resize (apLen_[k] + 40);
            len_[k] = std::max (8, (int) ((float) d[k] * size));
            delay_[k].resize (len_[k] + 4);
        }
        for (int k = 0; k < 14; ++k)
            tap_[k] = std::max (1, (int) ((float) taps[k] * size));
        // 벽에서 처음 되돌아오는 소리 (밀리초): 방은 촘촘하게, 홀은 성기게
        static const float at[2][2][6] = { { { 3.1f, 7.3f, 11.9f, 17.2f, 23.6f, 31.1f }, { 4.3f, 8.9f, 13.4f, 19.7f, 26.9f, 33.8f } },
                                           { { 13.7f, 23.1f, 37.9f, 49.3f, 67.1f, 83.9f }, { 17.3f, 29.9f, 41.3f, 57.7f, 71.9f, 91.3f } } };
        static const float gains[6] = { 0.62f, -0.50f, 0.42f, 0.34f, -0.27f, 0.2f };
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 6; ++k)
                earlyAt_[c][k] = std::max (1, (int) (at[kind == 0 ? 0 : 1][c][k] * 0.001f * rate_));
        std::copy (std::begin (gains), std::end (gains), earlyGain_);
        clear();
    }

    float rate_ = 48000.0f;
    int kind_ = -1, inLen_[4] {}, apLen_[4] {}, len_[4] {}, tap_[14] {}, earlyAt_[2][6] {};
    float earlyGain_[6] {};
    Line pre_, early_, in_[4], ap_[4], delay_[4];
    OnePole damp_[2], band_, lowCut_;
    Wave wave_;
};

/** 페달을 밟으면 치지 않은 줄들도 함께 운다: 한 옥타브의 줄 열두 개를 배음까지 울리게 둔다 */
class Strings
{
public:
    void prepare (float rate)
    {
        rate_ = rate;
        for (int k = 0; k < count; ++k)
        {
            length_[k] = rate / (440.0f * std::exp2 ((float) (33 + k - 69) / 12.0f)); // 라1 부터 한 옥타브
            line_[k].resize ((int) length_[k] + 8);
            side_[k] = k % 2 == 0 ? 0.75f : 0.25f;
        }
        clear();
    }
    void clear()
    {
        for (int k = 0; k < count; ++k)
        {
            line_[k].clear();
            tone_[k] = 0.0f;
        }
        gate_ = 0.0f;
    }
    void process (float* l, float* r, int n, float amount, bool pedal)
    {
        const auto goal = pedal ? 1.0f : 0.0f;
        const auto a = 1.0f - std::exp (-1.0f / (0.04f * rate_));
        const auto back = pedal ? 0.9965f : 0.93f;
        for (int i = 0; i < n; ++i)
        {
            gate_ += (goal - gate_) * a;
            const auto x = (l[i] + r[i]) * 0.5f * gate_ * 0.055f;
            float a0 = 0.0f, b0 = 0.0f;
            for (int k = 0; k < count; ++k)
            {
                const auto y = line_[k].linear (length_[k] - 0.5f);
                tone_[k] += 0.42f * (y - tone_[k]);
                line_[k].push (x + tone_[k] * back);
                a0 += tone_[k] * side_[k];
                b0 += tone_[k] * (1.0f - side_[k]);
            }
            l[i] += a0 * amount;
            r[i] += b0 * amount;
        }
    }

private:
    static constexpr int count = 12;
    float rate_ = 48000.0f, length_[count] {}, tone_[count] {}, side_[count] {}, gate_ = 0.0f;
    Line line_[count];
};
} // namespace fx

//==============================================================================
/** 이펙트를 차례대로 건다 */
class FxChain
{
public:
    void prepare (double rate)
    {
        rate_ = (float) rate;
        amp_.prepare (rate_);
        chorus_.prepare (rate_);
        phaser_.prepare (rate_);
        rotary_.prepare (rate_);
        squeeze_.prepare (rate_);
        echo_.prepare (rate_);
        reverb_.prepare (rate_);
        strings_.prepare (rate_);
        clear();
    }
    void clear()
    {
        amp_.clear();
        chorus_.clear();
        phaser_.clear();
        rotary_.clear();
        squeeze_.clear();
        echo_.clear();
        reverb_.clear();
        strings_.clear();
        for (auto& b : eq_)
            b.clear();
        wave_.restart();
        first_ = true;
    }

    void process (float* l, float* r, int n, const Fx& f, float bpm, bool pedal)
    {
        amp_.set (f);
        tone (f);
        if (f.strings > 0.001f)
            strings_.process (l, r, n, f.strings, pedal);
        if (amp_.active())
            amp_.process (l, r, n);
        for (auto& b : eq_)
            b.process (l, r, n);
        if (f.squeeze > 0.001f)
            squeeze_.process (l, r, n, f.squeeze);
        if (f.phaser > 0.001f)
            phaser_.process (l, r, n, f);
        if (f.chorus > 0.001f || f.ensemble > 0.001f)
            chorus_.process (l, r, n, f);
        if (f.rotary > 0.001f)
            rotary_.process (l, r, n, f);
        if (f.tremolo > 0.001f)
            shake (l, r, n, f);
        if (f.echo > 0.001f)
            echo_.process (l, r, n, f, bpm);
        if (f.reverb > 0.001f)
            reverb_.process (l, r, n, f);

        const auto g = dsp::lin (f.gain);
        if (first_)
        {
            gain_ = g;
            width_ = f.width;
            first_ = false;
        }
        const auto dg = (g - gain_) / (float) n, dw = (f.width - width_) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            gain_ += dg;
            width_ += dw;
            const auto m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * width_;
            l[i] = ceiling ((m + s) * gain_);
            r[i] = ceiling ((m - s) * gain_);
        }
    }

private:
    /** 아주 세게 친 화음의 봉우리만 둥글게 눌러 천장(-0.3 dB)을 넘지 않게 한다. -3 dB 아래는 그대로 */
    static float ceiling (float x) noexcept
    {
        const auto a = std::abs (x);
        return a <= 0.7f ? x : std::copysign (0.7f + 0.27f * std::tanh ((a - 0.7f) / 0.27f), x);
    }

    void tone (const Fx& f)
    {
        const std::array<float, 9> now { f.lowCut, f.highCut, f.low, f.lowAt, f.mid, f.midAt, f.midQ, f.high, f.highAt };
        if (now == tone_)
            return;
        tone_ = now;
        using K = dsp::Biquad::Kind;
        eq_[0].set (f.lowCut > 10.0f ? K::highpass : K::off, f.lowCut, 0.707f, 0.0f, rate_);
        eq_[1].set (K::lowShelf, f.lowAt, 0.707f, f.low, rate_);
        eq_[2].set (K::peak, f.midAt, f.midQ, f.mid, rate_);
        eq_[3].set (K::highShelf, f.highAt, 0.707f, f.high, rate_);
        eq_[4].set (f.highCut < 19000.0f ? K::lowpass : K::off, f.highCut, 0.707f, 0.0f, rate_);
    }

    void shake (float* l, float* r, int n, const Fx& f)
    {
        wave_.rate (f.tremoloRate, rate_);
        for (int i = 0; i < n; ++i)
        {
            wave_.advance (1);
            const auto s = wave_.sine();
            const auto a = 1.0f - f.tremolo * 0.5f * (1.0f + s), b = 1.0f - f.tremolo * 0.5f * (1.0f + (f.pan ? -s : s));
            l[i] *= a;
            r[i] *= b;
        }
    }

    float rate_ = 48000.0f, gain_ = 1.0f, width_ = 1.0f;
    bool first_ = true;
    std::array<float, 9> tone_ {};
    std::array<dsp::Biquad, 5> eq_;
    dsp::Wave wave_;
    fx::Amp amp_;
    fx::Chorus chorus_;
    fx::Phaser phaser_;
    fx::Rotary rotary_;
    fx::Squeeze squeeze_;
    fx::Echo echo_;
    fx::Reverb reverb_;
    fx::Strings strings_;
};

} // namespace pd::sounds
