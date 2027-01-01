#pragma once

#include "../wave/Tables.h"
#include <array>
#include <complex>
#include <cstdint>
#include <vector>

/** 목소리를 '굵기(성도의 모양) · 숨 섞인 정도 · 음높이' 셋으로 나눈 것과, 그것을 다시 소리로 만드는 부분.
    나누는 쪽(분석)은 Analysis.cpp 가 WORLD (BSD) 로 하고, 만드는 쪽은 여기다: 성대가 한 번 닫힐 때마다 울림 하나를 놓는다.
    JUCE 를 쓰지 않는다. */
namespace pd::voice
{
namespace dsp = pd::sounds::dsp;

constexpr int cepstrumSize = 200;          // 굵기를 적는 계수의 수
constexpr int breathBands = 5;             // 숨: 3 · 6 · 9 · 12 · 15 kHz
constexpr float frameSeconds = 0.005f;

/** 5 ms 마다의 목소리 */
struct Frame
{
    std::array<float, cepstrumSize> shape {}; // 진폭 스펙트럼 로그의 켑스트럼 (자연로그)
    std::array<float, breathBands> breath {}; // 0 (맑음) … 1 (숨 · 마찰음뿐)
    float pitch = 0.0f;                       // 원래 소리의 음높이 (Hz, 0 = 울림 없음)
};

/** 여러 소리를 섞은 지금 순간의 목소리 */
struct Moment
{
    std::array<float, cepstrumSize> shape {};
    std::array<float, breathBands> breath {};

    void clear() noexcept { shape.fill (0.0f); breath.fill (0.0f); }
    void add (const Frame& f, float weight) noexcept
    {
        for (size_t i = 0; i < shape.size(); ++i) shape[i] += f.shape[i] * weight;
        for (size_t i = 0; i < breath.size(); ++i) breath[i] += f.breath[i] * weight;
    }
};

/** 손잡이로 바꾸는 목소리의 성격 */
struct Character
{
    float size = 1.0f;    // 성도의 길이: 1 보다 크면 어리게(포먼트를 위로), 작으면 굵게
    float breath = 0.0f;  // 0 … 1 숨을 더 섞는다
    float tension = 0.0f; // -1 (부드럽게) … 1 (힘주어): 높은 배음의 세기
    float gain = 1.0f;
};

/** 울림을 하나씩 놓아 소리를 만든다. 늦어짐: ahead 표본 (부르는 쪽이 그만큼 앞의 시각을 물어 맞춘다) */
class Synth
{
public:
    /** 굵기를 적는 주파수 축: 48 kHz 를 2048 로 나눈 칸 */
    static constexpr int smallest = 2048, ahead = 48;
    static constexpr float reference = 48000.0f;

    void prepare (float rate)
    {
        rate_ = rate;
        size_ = rate > 50000.0f ? 4096 : 2048;
        ring_.assign ((size_t) size_ * 2, 0.0f);
        wave_.assign ((size_t) size_, 0.0f);
        for (auto* bins : { &spectrumRe_, &spectrumIm_, &noiseRe_, &noiseIm_, &lean_, &foot_ })
            bins->assign ((size_t) size_ / 2 + 5, 0.0f); // 넷씩 셈하므로 조금 더
        logRe_.assign ((size_t) smallest / 2 + 1, 0.0f);
        logIm_.assign ((size_t) smallest / 2 + 1, 0.0f);
        // 주파수마다 늘 같은 것은 미리: 1.5 kHz 를 가운데로 한 기울기, 60 Hz 아래 줄이기
        const auto binHz = rate / (float) size_;
        top_ = 0;
        for (int k = 0; k <= size_ / 2; ++k)
        {
            const auto hz = (float) k * binHz;
            lean_[(size_t) k] = 0.35f * std::log2 (std::max (0.25f, hz / 1500.0f));
            foot_[(size_t) k] = hz < 60.0f ? hz / 60.0f : 1.0f;
            if (hz <= 23000.0f)
                top_ = k;
        }
        clear();
    }
    void clear()
    {
        std::fill (ring_.begin(), ring_.end(), 0.0f);
        at_ = 0;
        toNext_ = 0.0;
        since_ = noiseLeft_ = 0.0f;
        fresh_ = true;
        dice_ = {}; // 숨소리도 처음부터: 같은 곡은 언제 뽑아도 같은 소리
    }

    /** n 표본을 만든다. moment (표본 자리, Moment&, Character&, 음높이 Hz&) → 소리가 있으면 true. 자리는 이 블록의 처음부터 센다. */
    template <typename Ask>
    void render (float* out, int n, Ask&& ask)
    {
        int done = 0;
        while (done < n)
        {
            // 다음 울림까지는 이미 놓은 것이 흘러나온다
            const auto wait = std::min (n - done, (int) toNext_);
            for (int i = 0; i < wait;)
            {
                const auto m = std::min (wait - i, (int) ring_.size() - at_);
                std::copy_n (ring_.data() + at_, m, out + done + i);
                std::fill_n (ring_.data() + at_, m, 0.0f);
                at_ = at_ + m == (int) ring_.size() ? 0 : at_ + m;
                i += m;
            }
            done += wait;
            toNext_ -= wait;
            if (toNext_ >= 1.0)
                continue;
            Character c;
            auto hz = 0.0f;
            moment_.clear();
            const auto sounding = ask (done, moment_, c, hz);
            if (! sounding)
            {
                toNext_ += rate_ * 0.002; // 조용한 동안에는 2 ms 마다 다시 물어본다
                fresh_ = true;
                continue;
            }
            hz = dsp::clamp (hz, 40.0f, 1600.0f);
            const auto period = (double) rate_ / hz;
            pulse (c, (float) toNext_, (float) period);
            toNext_ += period;
        }
    }

private:
    /** 굵기 → 로그 스펙트럼(실수: 크기, 허수: 위상). 켑스트럼을 접어 한 번에 푼다: 가장 덜 늦는 위상이 저절로 나온다 */
    void unfold()
    {
        float folded[smallest] {};
        folded[0] = moment_.shape[0];
        for (int i = 1; i < cepstrumSize; ++i)
            folded[i] = 2.0f * moment_.shape[(size_t) i];
        wave::realToBins (folded, logRe_.data(), logIm_.data(), smallest);
    }

    void pulse (const Character& c, float fraction, float period)
    {
        using namespace dsp;
        // 목소리의 모양은 5 ms 에 한 번만 다시 푼다: 울림마다 할 일을 줄인다
        since_ -= period;
        if (fresh_ || since_ <= 0.0f)
        {
            unfold();
            since_ = rate_ * frameSeconds * 0.8f;
        }
        fresh_ = false;

        // 숨: 다음 울림까지의 길이만큼 하얀 소리 (이어 붙이면 끊임없는 숨소리가 된다)
        const auto half = size_ / 2;
        const auto length = std::min (half, (int) std::lround (period + noiseLeft_));
        noiseLeft_ += period - (float) length;
        std::fill (wave_.begin(), wave_.end(), 0.0f);
        for (int i = 0; i < length; ++i)
            wave_[(size_t) i] = dice_.bi() * 1.7320508f; // 힘이 1 인 하얀 소리
        wave::realToBins (wave_.data(), noiseRe_.data(), noiseIm_.data(), size_);

        const auto step = twoPi / (float) size_;
        const auto level = c.gain * std::sqrt (rate_ / reference); // 표본화율이 달라도 같은 크기로
        const auto pulseGain = std::sqrt (period) * level;
        const auto binHz = rate_ / (float) size_;
        const auto scale = 1.0f / std::max (0.25f, c.size), toRow = binHz * scale * (float) smallest / reference;
        constexpr int lastRow = smallest / 2;
        // 숨 손잡이: 가운데까지는 높은 데부터 바람이 섞이고, 끝으로 가면 낮은 데까지 떨림이 사라져 속삭임이 된다
        const auto most = clamp ((c.breath - 0.55f) / 0.4f, 0.0f, 1.0f), whisper = most * most * (3.0f - 2.0f * most);
        // 늦추기: 주파수마다 조금씩 더 도는 것을 네 칸씩 건너뛰며 곱해 나간다
        struct Spin
        {
            F4 re, im;
            float stepRe, stepIm;
            explicit Spin (float angle) noexcept
                : re { 1.0f, std::cos (angle), std::cos (2.0f * angle), std::cos (3.0f * angle) },
                  im { 0.0f, std::sin (angle), std::sin (2.0f * angle), std::sin (3.0f * angle) },
                  stepRe (std::cos (4.0f * angle)), stepIm (std::sin (4.0f * angle)) {}
            void next() noexcept
            {
                const auto r = re * stepRe - im * stepIm;
                im = re * stepIm + im * stepRe;
                re = r;
            }
        };
        Spin spin (-step * (fraction + (float) ahead)), noiseSpin (-step * (float) ahead);
        // 숨의 많고 적음: 0 Hz 와 3 kHz 마다의 값을 곧게 잇는다. 3 kHz 아래는 맑다 (숨뿐인 소리(1)는 끝까지 숨이다)
        float airy[breathBands + 1];
        airy[0] = moment_.breath[0] > 0.9f ? moment_.breath[0] : moment_.breath[0] * 0.35f;
        std::copy (moment_.breath.begin(), moment_.breath.end(), airy + 1);

        std::fill (spectrumRe_.begin(), spectrumRe_.end(), 0.0f);
        std::fill (spectrumIm_.begin(), spectrumIm_.end(), 0.0f);
        for (int k = 0; k <= top_; k += 4)
        {
            const auto at = F4 { 0.0f, 1.0f, 2.0f, 3.0f } + (float) k;
            const auto hz = at * binHz;
            // 포먼트 옮기기: 주파수 축을 늘이고 줄여 읽는다
            const auto place = clamp (at * toRow, 0.0f, (float) lastRow - 0.001f);
            const auto row = __builtin_convertvector (place, I4);
            const auto band = clamp (hz * (scale / 3000.0f), 0.0f, (float) breathBands);
            const auto knot = __builtin_convertvector (clamp (band, 0.0f, (float) breathBands - 1.0f), I4);
            F4 re0, re1, im0, im1, air0, air1;
            for (int j = 0; j < 4; ++j)
            {
                const auto i = (size_t) row[j];
                re0[j] = logRe_[i]; re1[j] = logRe_[i + 1];
                im0[j] = logIm_[i]; im1[j] = logIm_[i + 1];
                air0[j] = airy[knot[j]]; air1[j] = airy[knot[j] + 1];
            }
            const auto f = place - __builtin_convertvector (row, F4);
            const auto size = dsp::exp (re0 + (re1 - re0) * f + c.tension * load (&lean_[(size_t) k]));
            F4 sin, cos;
            dsp::sinCos ((im0 + (im1 - im0) * f) * (1.0f / twoPi), sin, cos);
            auto b = air0 + (air1 - air0) * (band - __builtin_convertvector (knot, F4));
            b += (1.0f - b) * c.breath * (clamp (hz * (1.0f / 5000.0f), 0.04f, 0.9f) * (1.0f - whisper) + whisper);
            const auto low = load (&foot_[(size_t) k]);
            const auto clear = root (pick (b * b < 1.0f, 1.0f - b * b, splat (0.0f))) * (pulseGain * low), air = b * (level * low);
            const auto nr = load (&noiseRe_[(size_t) k]), ni = load (&noiseIm_[(size_t) k]);
            const auto r = spin.re * clear + (nr * noiseSpin.re - ni * noiseSpin.im) * air;
            const auto i = spin.im * clear + (nr * noiseSpin.im + ni * noiseSpin.re) * air;
            store (&spectrumRe_[(size_t) k], size * (cos * r - sin * i));
            store (&spectrumIm_[(size_t) k], size * (cos * i + sin * r));
            spin.next();
            noiseSpin.next();
        }
        for (int k = top_ + 1; k < top_ + 5; ++k)
            if (k < (int) spectrumRe_.size())
                spectrumRe_[(size_t) k] = spectrumIm_[(size_t) k] = 0.0f;
        spectrumRe_[0] = spectrumIm_[0] = spectrumIm_[(size_t) half] = 0.0f;
        wave::binsToReal (spectrumRe_.data(), spectrumIm_.data(), wave_.data(), size_);
        // 끝자락은 부드럽게 0 으로 (잘린 자리가 딱딱거리지 않게)
        for (int i = size_ - 256; i < size_; ++i)
            wave_[(size_t) i] *= (float) (size_ - i) / 256.0f;
        const auto norm = 1.0f / (float) size_;
        const auto total = (int) ring_.size();
        for (int i = 0; i < size_;)
        {
            const auto to = (at_ + i) % total, m = std::min (size_ - i, total - to);
            auto* __restrict ring = ring_.data() + to;
            const auto* from = wave_.data() + i;
            for (int j = 0; j < m; ++j)
                ring[j] += from[j] * norm;
            i += m;
        }
    }

    float rate_ = 48000.0f, since_ = 0.0f, noiseLeft_ = 0.0f;
    int size_ = 2048;
    std::vector<float> ring_;
    int at_ = 0;
    double toNext_ = 0.0;
    bool fresh_ = true;
    Moment moment_;
    std::vector<float> wave_, spectrumRe_, spectrumIm_, noiseRe_, noiseIm_, logRe_, logIm_, lean_, foot_;
    int top_ = 0; // 23 kHz 까지
    dsp::Dice dice_;
};

} // namespace pd::voice
