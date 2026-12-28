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
        spectrum_.assign ((size_t) size_, {});
        work_.assign ((size_t) size_, {});
        folded_.assign ((size_t) smallest, {});
        logs_.assign ((size_t) smallest / 2 + 1, {});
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
            for (int i = 0; i < wait; ++i)
            {
                out[done + i] = ring_[(size_t) at_];
                ring_[(size_t) at_] = 0.0f;
                at_ = (at_ + 1) % (int) ring_.size();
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
    using Complex = std::complex<float>;

    /** 굵기 → 로그 스펙트럼(실수: 크기, 허수: 위상). 켑스트럼을 접어 한 번에 푼다: 가장 덜 늦는 위상이 저절로 나온다 */
    void unfold()
    {
        std::fill (folded_.begin(), folded_.end(), Complex());
        folded_[0] = moment_.shape[0];
        for (int i = 1; i < cepstrumSize; ++i)
            folded_[(size_t) i] = 2.0f * moment_.shape[(size_t) i];
        wave::fft (folded_, false);
        std::copy (folded_.begin(), folded_.begin() + smallest / 2 + 1, logs_.begin());
    }

    void pulse (const Character& c, float fraction, float period)
    {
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
        std::fill (work_.begin(), work_.end(), Complex());
        for (int i = 0; i < length; ++i)
            work_[(size_t) i] = dice_.bi() * 1.7320508f; // 힘이 1 인 하얀 소리
        wave::fft (work_, false);

        const auto step = dsp::twoPi / (float) size_;
        const auto turn = std::polar (1.0f, -step * (fraction + (float) ahead));
        const auto noiseTurn = std::polar (1.0f, -step * (float) ahead);
        auto spin = Complex (1.0f), noiseSpin = Complex (1.0f);
        const auto level = c.gain * std::sqrt (rate_ / reference); // 표본화율이 달라도 같은 크기로
        const auto pulseGain = std::sqrt (period) * level;
        const auto binHz = rate_ / (float) size_;
        const auto scale = 1.0f / std::max (0.25f, c.size), toRow = binHz * scale * (float) smallest / reference;
        constexpr int lastRow = smallest / 2;
        // 숨 손잡이: 가운데까지는 높은 데부터 바람이 섞이고, 끝으로 가면 낮은 데까지 떨림이 사라져 속삭임이 된다
        const auto most = dsp::clamp ((c.breath - 0.55f) / 0.4f, 0.0f, 1.0f), whisper = most * most * (3.0f - 2.0f * most);
        for (int k = 0; k <= half; ++k)
        {
            // 포먼트 옮기기: 주파수 축을 늘이고 줄여 읽는다
            const auto hz = (float) k * binHz;
            if (hz > 23000.0f)
            {
                spectrum_[(size_t) k] = 0.0f;
                continue;
            }
            const auto place = std::min ((float) lastRow - 0.001f, (float) k * toRow);
            const auto i = (int) place;
            const auto log = logs_[(size_t) i] + (logs_[(size_t) i + 1] - logs_[(size_t) i]) * (place - (float) i);
            const auto tilt = c.tension * 0.35f * std::log2 (std::max (0.25f, hz / 1500.0f)); // 1.5 kHz 를 가운데로
            const auto voice = std::exp (log.real() + tilt) * Complex (std::cos (log.imag()), std::sin (log.imag()));
            auto b = breathAt (hz * scale);
            b += (1.0f - b) * c.breath * (dsp::clamp (hz / 5000.0f, 0.04f, 0.9f) * (1.0f - whisper) + whisper);
            const auto low = hz < 60.0f ? hz / 60.0f : 1.0f;
            const auto clear = std::sqrt (std::max (0.0f, 1.0f - b * b)) * pulseGain * low;
            spectrum_[(size_t) k] = voice * (spin * clear + work_[(size_t) k] * noiseSpin * (b * level * low));
            spin *= turn;
            noiseSpin *= noiseTurn;
        }
        spectrum_[0] = 0.0f;
        spectrum_[(size_t) half] = spectrum_[(size_t) half].real();
        for (int k = 1; k < half; ++k)
            spectrum_[(size_t) (size_ - k)] = std::conj (spectrum_[(size_t) k]);
        wave::fft (spectrum_, true);
        const auto total = (int) ring_.size();
        const auto norm = 1.0f / (float) size_;
        for (int i = 0; i < size_; ++i)
        {
            // 끝자락은 부드럽게 0 으로 (잘린 자리가 딱딱거리지 않게)
            const auto fade = i < size_ - 256 ? 1.0f : (float) (size_ - i) / 256.0f;
            ring_[(size_t) ((at_ + i) % total)] += spectrum_[(size_t) i].real() * norm * fade;
        }
    }

    float breathAt (float hz) const noexcept
    {
        const auto x = dsp::clamp (hz / 3000.0f - 1.0f, -1.0f, (float) breathBands - 1.0f);
        if (x <= 0.0f)
        {
            // 3 kHz 아래: 아주 낮은 곳은 맑다. 숨뿐인 소리(1)는 끝까지 숨이다
            const auto b = moment_.breath[0];
            const auto low = b > 0.9f ? b : b * 0.35f;
            return low + (b - low) * (x + 1.0f);
        }
        const auto i = std::min (breathBands - 2, (int) x);
        return moment_.breath[(size_t) i] + (moment_.breath[(size_t) i + 1] - moment_.breath[(size_t) i]) * (x - (float) i);
    }

    float rate_ = 48000.0f, since_ = 0.0f, noiseLeft_ = 0.0f;
    int size_ = 2048;
    std::vector<float> ring_;
    int at_ = 0;
    double toNext_ = 0.0;
    bool fresh_ = true;
    Moment moment_;
    std::vector<Complex> spectrum_, work_, folded_, logs_;
    dsp::Dice dice_;
};

} // namespace pd::voice
