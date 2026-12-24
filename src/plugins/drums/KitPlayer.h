#pragma once

#include "DrumKit.h"
#include <cmath>

namespace pd::drums
{

/** 녹음한 킷을 연주한다: 세기에 맞는 층을 고르고, 같은 음을 이어 쳐도 매번 다른 타격이 난다.
    오디오 스레드에서만 쓴다 (킷을 바꿀 때는 부르는 쪽이 잠근다). 메모리를 잡지 않는다. */
class KitPlayer
{
public:
    struct Settings
    {
        float tune = 1.0f;   // 빠르기 배율 (2^(반음/12))
        float decay = 1.0f;  // 1 = 녹음 그대로, 작으면 짧게, 크면 꼬리를 키운다
        float room = 0.5f;   // 방 소리 크기
    };

    void prepare (double sampleRate)
    {
        rate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
        turn_.fill (0);
        stopAll();
    }

    /** 다른 킷으로 바꾼다. 울리던 소리는 멈춘다 (옛 킷의 메모리를 가리키므로). */
    void setKit (int slot, const DrumKit* kit)
    {
        for (auto& v : voices_)
            if (v.kit != nullptr && v.kit == kits_[(size_t) slot])
                v.kit = nullptr;
        kits_[(size_t) slot] = kit;
        turn_.fill (0);
    }

    /** 이 음을 낼 소리가 있으면 true (아직 덜 풀렸으면 소리는 나지 않는다). */
    bool noteOn (int note, float velocity)
    {
        if (! juce::isPositiveAndBelow (note, 128))
            return false;
        const DrumKit* kit = nullptr;
        for (auto* k : kits_)
            if (k != nullptr && k->padOf[(size_t) note] >= 0)
            {
                kit = k;
                break;
            }
        if (kit == nullptr)
            return false;
        const auto padIndex = kit->padOf[(size_t) note];
        const auto& pad = kit->pads[(size_t) padIndex];
        const auto midi = juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f));
        const DrumKit::Layer* layer = &pad.layers.back();
        for (const auto& l : pad.layers)
            if (midi <= l.upTo)
            {
                layer = &l;
                break;
            }
        const auto& hit = kit->hits[(size_t) (layer->first + turn_[(size_t) note] % layer->count)];
        turn_[(size_t) note] = (turn_[(size_t) note] + 1) % 5040; // 1 … 10 으로 모두 나누어떨어진다
        if (! kit->available (hit))
            return true;

        // 같은 묶음(하이햇)은 서로 끊고, 같은 북을 다시 치면 앞 울림을 줄인다. 심벌은 겹쳐 울린다
        int ringing = 0;
        for (auto& v : voices_)
            if (v.kit == kit && v.fade == 1.0f)
            {
                if (pad.choke != 0 && kit->pads[(size_t) v.pad].choke == pad.choke)
                    fadeOut (v, 0.012);
                else if (v.pad == padIndex && ! pad.ring)
                    fadeOut (v, 0.05);
                else if (v.pad == padIndex && ++ringing >= 3)
                    fadeOut (v, 0.12);
            }

        auto& v = freeVoice();
        v = {};
        v.kit = kit;
        v.pad = padIndex;
        v.hit = &hit;
        // 세기 → 크기: 스튜디오 드러머의 강약 폭에 맞춘 곡선 (64 = -10 dB, 20 = -27 dB)
        v.gain = std::pow (juce::jlimit (0.0f, 1.0f, velocity), 1.7f);
        const auto angle = (pad.pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        v.left = std::cos (angle) * juce::MathConstants<float>::sqrt2;
        v.right = std::sin (angle) * juce::MathConstants<float>::sqrt2;
        v.age = ++clock_;
        return true;
    }

    /** 부드럽게 다 멈춘다 */
    void release()
    {
        for (auto& v : voices_)
            if (v.kit != nullptr)
                fadeOut (v, 0.01);
    }
    void stopAll()
    {
        for (auto& v : voices_)
            v.kit = nullptr;
    }
    bool silent() const
    {
        for (const auto& v : voices_)
            if (v.kit != nullptr)
                return false;
        return true;
    }

    /** 울리고 있는 소리를 더한다 */
    void render (float* left, float* right, int n, const Settings& s)
    {
        for (auto& v : voices_)
            if (v.kit != nullptr)
                render (v, left, right, n, s);
    }

private:
    struct Voice
    {
        const DrumKit* kit = nullptr;
        const DrumKit::Hit* hit = nullptr;
        int pad = 0;
        double position = 0.0;           // 킷의 표본 단위
        float gain = 0.0f, left = 1.0f, right = 1.0f;
        float envelope = 1.0f;           // 길이 손잡이
        float level = 1.0f, fade = 1.0f; // 끊을 때: 표본마다 fade 를 곱한다 (1 = 안 끊음)
        juce::uint32 age = 0;
    };

    void fadeOut (Voice& v, double seconds) const { v.fade = (float) std::exp (-1.0 / (seconds * rate_)); }

    Voice& freeVoice()
    {
        Voice* oldest = &voices_[0];
        for (auto& v : voices_)
        {
            if (v.kit == nullptr)
                return v;
            if (v.age < oldest->age)
                oldest = &v;
        }
        return *oldest;
    }

    void render (Voice& v, float* left, float* right, int n, const Settings& s) const
    {
        const auto step = v.kit->rate / rate_ * (double) s.tune;

        // 이번 토막의 처음과 끝 크기. 토막 안에서는 곧게 잇는다 (토막이 짧아 귀에 들리지 않는다)
        const auto from = v.gain * v.envelope * v.level;
        if (s.decay < 0.995f) // 짧게: 북에 천을 덮은 것처럼
            v.envelope *= std::exp ((float) -n / (float) rate_ / (0.25f * s.decay / (1.0f - s.decay)));
        else if (s.decay > 1.005f) // 길게: 꼬리를 최대 +12 dB 까지 키운다
            v.envelope = juce::jmin (4.0f, v.envelope * std::exp ((float) n / (float) rate_ * (s.decay - 1.0f) * 2.0f));
        if (v.fade < 1.0f)
            v.level *= std::pow (v.fade, (float) n);
        const auto to = v.gain * v.envelope * v.level;

        bool alive = false;
        for (int p = 0; p < DrumKit::numParts; ++p)
        {
            const auto& slice = v.hit->part[(size_t) p];
            if (slice.length == 0 || v.position >= (double) slice.length)
                continue;
            alive = true;
            const auto g = slice.gain / 32768.0f * (p == 2 ? s.room : 1.0f);
            if (g <= 0.0f)
                continue;
            const auto* data = v.kit->pcm[(size_t) p] + (size_t) slice.start * (size_t) DrumKit::channels[p];
            if (DrumKit::channels[p] == 1)
                mix<1> (data, slice.length, v.position, step, left, right, n, from * g * v.left, to * g * v.left, from * g * v.right, to * g * v.right);
            else
                mix<2> (data, slice.length, v.position, step, left, right, n, from * g, to * g, from * g, to * g);
        }
        v.position += step * n;
        if (! alive || to < 1.0e-5f)
            v.kit = nullptr;
    }

    template <int channels>
    static void mix (const juce::int16* data, int length, double position, double step, float* left, float* right, int n,
                     float l0, float l1, float r0, float r1)
    {
        const auto dl = (l1 - l0) / (float) n, dr = (r1 - r0) / (float) n;
        if (std::abs (step - 1.0) < 1.0e-9 && position == std::floor (position))
        {
            // 기기와 표본의 속도가 같고 음높이도 그대로: 그냥 옮긴다 (거의 모든 경우)
            const auto* d = data + (size_t) position * channels;
            const auto count = juce::jmin (n, length - (int) position);
            for (int i = 0; i < count; ++i)
            {
                left[i] += (float) d[i * channels] * (l0 + dl * (float) i);
                right[i] += (float) d[i * channels + channels - 1] * (r0 + dr * (float) i);
            }
            return;
        }
        const auto at = [data, length] (int i, int c) { return juce::isPositiveAndBelow (i, length) ? (float) data[i * channels + c] : 0.0f; };
        for (int i = 0; i < n; ++i)
        {
            const auto x = position + step * i;
            const auto k = (int) x;
            if (k >= length)
                break;
            const auto t = (float) (x - k);
            const auto read = [&] (int c)
            {
                const auto a = at (k - 1, c), b = at (k, c), d = at (k + 1, c), e = at (k + 2, c);
                return b + 0.5f * t * (d - a + t * (2.0f * a - 5.0f * b + 4.0f * d - e + t * (3.0f * (b - d) + e - a)));
            };
            left[i] += read (0) * (l0 + dl * (float) i);
            right[i] += read (channels - 1) * (r0 + dr * (float) i);
        }
    }

    std::array<const DrumKit*, 2> kits_ {}; // 고른 킷 · 모든 킷이 함께 쓰는 타악기
    std::array<Voice, 48> voices_ {};
    std::array<int, 128> turn_ {};
    double rate_ = 48000.0;
    juce::uint32 clock_ = 0;
};

} // namespace pd::drums
