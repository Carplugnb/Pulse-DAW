#pragma once

#include "Lyrics.h"
#include "Vocoder.h"
#include <algorithm>
#include <memory>

/** 앱에 든 목소리. 사람의 녹음 없이 입 모양(포먼트)과 숨소리로 만들어 낸다: 받은 목소리 라이브러리가 없어도 바로 부를 수 있다.
    모음의 울림 자리와 자음의 움직임은 음성학 교과서의 표에서 (Fant 1960, Klatt 1980 의 값 언저리). JUCE 를 쓰지 않는다. */
namespace pd::voice
{

/** 분석해 둔(또는 만들어 낸) 소리 하나. 음절 하나, 또는 앞 모음에서 이어지는 음절 */
struct Sound
{
    std::string name;
    float before = 0.0f;   // 박에 맞출 자리까지의 길이 (첫소리는 박보다 먼저 시작한다)
    float overlap = 0.0f;  // 앞 소리와 겹치는 길이
    float fixed = 0.0f;    // 늘이지 않는 앞부분의 길이
    float loudness = 0.0f; // 모음의 크기 (자연로그): 소리마다 고르게 맞춘다
    std::vector<Frame> frames;

    float length() const { return (float) frames.size() * frameSeconds; }
    /** 모음 가운데의 크기를 재어 둔다: 이 모양으로 소리를 냈을 때의 실효값 (귀에 덜 들리는 낮은 데는 덜 친다) */
    void measure()
    {
        std::vector<std::complex<float>> w ((size_t) Synth::smallest);
        auto sum = 0.0;
        auto n = 0;
        const auto from = (size_t) std::min ((float) std::max<size_t> (1, frames.size()) - 1.0f, (before + 0.05f) / frameSeconds);
        for (auto i = from; i < frames.size() && n < 12; i += 4, ++n)
        {
            std::fill (w.begin(), w.end(), std::complex<float>());
            w[0] = frames[i].shape[0];
            for (size_t k = 1; k < cepstrumSize; ++k)
                w[k] = 2.0f * frames[i].shape[k];
            wave::fft (w, false);
            for (int k = 1; k < Synth::smallest / 2; ++k)
            {
                const auto hz = (float) k * 48000.0f / (float) Synth::smallest;
                const auto heard = std::min (1.0f, hz / 250.0f) * (hz > 1500.0f ? 1.5f : 1.0f);
                sum += std::exp (2.0 * w[(size_t) k].real()) * heard * heard * 2.0 / Synth::smallest;
            }
        }
        loudness = n > 0 ? (float) (0.5 * std::log (sum / n + 1.0e-12)) : 0.0f;
    }
};

namespace robot
{
/** 입 모양: 울림 자리 다섯과 그 너비 (Hz), 콧소리의 빈자리(zero, 0 이면 없음) */
struct Mouth
{
    std::array<float, 5> f, b;
    float zero = 0.0f;
};

inline const Mouth& vowel (const std::string& v)
{
    static const std::vector<std::pair<const char*, Mouth>> all {
        { "a", { { 880, 1450, 2850, 4050, 5000 }, { 90, 110, 160, 220, 300 } } },
        { "i", { { 330, 2700, 3350, 4250, 5150 }, { 55, 120, 200, 260, 320 } } },
        { "u", { { 390, 1400, 2650, 3900, 4950 }, { 65, 120, 170, 240, 320 } } },
        { "e", { { 560, 2250, 3000, 4050, 5050 }, { 65, 110, 170, 240, 320 } } },
        { "o", { { 520, 900, 2850, 3900, 4950 }, { 75, 95, 160, 230, 320 } } },
        { "A", { { 680, 1130, 2900, 3950, 4950 }, { 80, 100, 160, 230, 320 } } },  // ㅓ
        { "U", { { 430, 1550, 2700, 3900, 4950 }, { 65, 110, 170, 240, 320 } } },  // ㅡ
        { "O", { { 407.41f, 820, 2750, 3850, 4950 }, { 70, 90, 170, 240, 320 } } },    // ㅗ
        { "V", { { 370, 850, 2600, 3800, 4900 }, { 65, 95, 180, 250, 330 } } },    // ㅜ
        { "N", { { 280, 1180, 2350, 3500, 4700 }, { 70, 260, 320, 400, 480 }, 1500 } },  // ん
        { "m", { { 260, 1150, 2200, 3300, 4500 }, { 60, 280, 340, 420, 500 }, 800 } },
        { "n", { { 270, 1500, 2500, 3500, 4700 }, { 60, 280, 330, 420, 500 }, 1800 } },
        { "ng", { { 290, 1300, 2500, 3500, 4700 }, { 70, 260, 330, 420, 500 }, 3200 } },
        { "l", { { 370, 1350, 2850, 3700, 4800 }, { 80, 160, 240, 340, 420 } } },
        { "y", { { 290, 2700, 3400, 4250, 5150 }, { 60, 140, 220, 280, 340 } } },
        { "w", { { 320, 720, 2400, 3700, 4800 }, { 70, 110, 220, 300, 380 } } },
    };
    for (const auto& [name, m] : all)
        if (v == name) return m;
    return all[0].second;
}

inline Mouth between (const Mouth& a, const Mouth& b, float x, float first)
{
    Mouth m;
    for (size_t i = 0; i < 5; ++i)
    {
        const auto w = i == 0 ? first : x;
        m.f[i] = a.f[i] * std::pow (b.f[i] / a.f[i], w);
        m.b[i] = a.b[i] + (b.b[i] - a.b[i]) * w;
    }
    m.zero = x < 0.5f ? a.zero : b.zero;
    return m;
}
inline Mouth between (const Mouth& a, const Mouth& b, float x) { return between (a, b, x, x); }

/** 자음을 내는 자리 */
enum class Place { none, lips, teeth, palate, back, throat };
inline Place placeOf (const std::string& c)
{
    if (c.empty()) return Place::none;
    if (c == "p" || c == "p0" || c == "pp" || c == "b" || c == "m" || c == "f" || c == "v" || c == "w") return Place::lips;
    if (c == "k" || c == "k0" || c == "kk" || c == "g" || c == "ng") return Place::back;
    if (c == "sh" || c == "sh0" || c == "ssh" || c == "ch" || c == "ch0" || c == "cch" || c == "j" || c == "y") return Place::palate;
    if (c == "h" || c == "eu") return Place::none;
    return Place::teeth;
}
/** 자음의 자리에서 본 모음 m 의 처음(끝) 입 모양: 혀와 입술이 아직 자음 쪽에 있다 (locus) */
inline Mouth locus (Place p, const Mouth& m)
{
    auto s = m;
    switch (p)
    {
        case Place::lips:   s.f = { 330, 0.78f * m.f[1] + 120, 2350, 3500, 4700 }; break;
        case Place::teeth:  s.f = { 330, 0.45f * m.f[1] + 1050, 2900, 3950, 4950 }; break;
        case Place::palate: s.f = { 310, 0.35f * m.f[1] + 1550, 3050, 4050, 5050 }; break;
        case Place::back:
            s.f[0] = 310;
            s.f[1] = m.f[1] > 1700 ? 0.55f * m.f[1] + 1250 : 1.12f * m.f[1] + 150;
            s.f[2] = std::max (s.f[1] + 250.0f, m.f[1] > 1700 ? 3050.0f : 2150.0f);
            break;
        default: break;
    }
    s.zero = 0.0f;
    return s;
}

/** 마찰음 · 터짐의 스펙트럼 모양 (dB, 가운데 · 너비 · 바닥) */
struct Hiss { float centre, octaves, floor; };
inline Hiss hissOf (const std::string& c, const Mouth& next)
{
    if (c == "s" || c == "z" || c == "ts" || c == "s0" || c == "ss") return { 7000, 0.6f, -28 };
    if (c == "sh" || c == "ch" || c == "j" || c == "sh0" || c == "ssh" || c == "ch0" || c == "cch") return { 3800, 0.8f, -26 };
    switch (placeOf (c))
    {
        case Place::teeth: return { 4500, 1.1f, -18 };
        case Place::back:  return { std::max (1300.0f, locus (Place::back, next).f[1] * 1.05f), 0.45f, -18 };
        case Place::lips:  return { 1000, 2.0f, -14 };
        default:           return { 1600, 2.5f, -10 };
    }
}

/** 자음 하나를 어떻게 내는지 (초 · dB, 모음의 보통 크기가 0) */
struct Manner
{
    float closed = 0, burst = 0, wind = 0;                    // 막힘 · 터짐 · 바람
    float burstDb = -90, hissDb = -90, airDb = -90;           // 터짐 · 마찰 · 입 모양을 지나는 숨
    float settle = 0.045f;                                    // 모음 자리를 찾는 시간
    float breathy = 0.0f;                                     // 모음의 앞머리에 섞이는 숨 (초)
    bool voiced = false;                                      // 막은 동안에도 울린다
};
inline Manner mannerOf (const std::string& c)
{
    Manner m;
    const auto place = placeOf (c);
    const auto slow = place == Place::back ? 1.25f : place == Place::lips ? 0.8f : 1.0f;
    m.settle = 0.045f * slow;
    const auto stop = [&] (float closed, float burst, float wind, float burstDb, float airDb, float breathy, bool voiced)
    {
        m.closed = closed; m.burst = burst; m.wind = wind * slow; m.burstDb = burstDb; m.airDb = airDb; m.breathy = breathy; m.voiced = voiced;
    };
    const auto louder = place == Place::back ? 0.0f : place == Place::lips ? -12.0f : 0.0f;
    if (c == "k" || c == "t" || c == "p")          stop (0.05f, 0.012f, 0.045f, 0.0f + louder, -10.0f, 0.03f, false);
    else if (c == "k0" || c == "t0" || c == "p0")  stop (0.045f, 0.012f, 0.03f, -3.0f + louder, -13.0f, 0.04f, false);
    else if (c == "kk" || c == "tt" || c == "pp")  stop (0.08f, 0.01f, 0.004f, -2.0f + louder, -40.0f, 0.0f, false);
    else if (c == "g" || c == "d" || c == "b")     stop (0.04f, 0.008f, 0.003f, -8.0f + louder, -40.0f, 0.0f, true);
    else if (c == "s" || c == "s0" || c == "ss" || c == "sh" || c == "sh0" || c == "ssh")
    {
        const auto wide = placeOf (c) == Place::palate;
        m.wind = c == "ss" || c == "ssh" ? 0.130f : 0.11f;
        m.hissDb = wide ? -4.0f : -4.0f;
        m.breathy = c == "s0" || c == "sh0" ? 0.03f : 0.012f;
    }
    else if (c == "ts" || c == "ch" || c == "ch0" || c == "cch")
    {
        m.closed = c == "cch" ? 0.075f : 0.045f; m.burst = 0.008f;
        m.wind = c == "cch" ? 0.030f : c == "ch0" ? 0.050f : 0.065f;
        m.hissDb = placeOf (c) == Place::palate ? -4.0f : -4.0f;
        m.burstDb = m.hissDb + 2.0f;
        m.breathy = c == "cch" ? 0.0f : 0.02f;
    }
    else if (c == "z") { m.closed = 0.012f; m.wind = 0.065f; m.hissDb = -11.0f; m.voiced = true; }
    else if (c == "j") { m.closed = 0.030f; m.burst = 0.006f; m.wind = 0.040f; m.hissDb = -9.0f; m.burstDb = -8.0f; m.voiced = true; }
    else if (c == "h") { m.wind = 0.104f; m.airDb = -6.0f; m.breathy = 0.03f; m.settle = 0.02f; }
    else if (c == "f") { m.wind = 0.085f; m.hissDb = -16.0f; m.airDb = -14.0f; m.breathy = 0.02f; }
    else if (c == "v") { m.wind = 0.055f; m.hissDb = -24.0f; m.voiced = true; }
    return m;
}

/** 한 순간: 울림(입 모양 · 세기)과 바람(모양 · 세기)을 합친 것 → Frame. 세기는 dB, 모음의 보통 크기가 0 */
class Painter
{
public:
    Painter() : log_ ((size_t) Synth::smallest), power_ ((size_t) Synth::smallest / 2 + 1), wind_ ((size_t) Synth::smallest / 2 + 1) {}

    /** aspirated: 바람이 입 모양을 지난다 (h, 거센소리의 끝) */
    Frame frame (const Mouth& m, float voiceDb, const Hiss& h, float hissDb, float aspirateDb = -120.0f, float airy = 0.0f)
    {
        constexpr auto rate = 48000.0f;
        const auto toPower = [] (float db) { return std::exp (0.2302585f * db); };
        const auto voiceAt = toPower (voiceDb + 9.0f), airAt = toPower (aspirateDb);
        for (int k = 0; k <= Synth::smallest / 2; ++k)
        {
            const auto f = std::max (20.0f, (float) k * rate / (float) Synth::smallest);
            const auto tube = tract (m, f);
            // 성대 -12 dB/옥타브, 입술 +6 = -6 dB/옥타브: (1 + f/220)^-2 의 힘
            const auto s = 1.0f + f / 220.0f;
            const auto voiced = tube * voiceAt / (s * s);
            const auto away = std::log2 (f / h.centre) / h.octaves;
            const auto hiss = hissDb < -85.0f ? 0.0f : toPower (hissDb + std::max (h.floor, -6.0f * away * away));
            const auto aspirate = aspirateDb < -85.0f ? 0.0f : tube * airAt * (0.3f + f / 1500.0f);
            // 맑은 모음에도 높은 데는 숨이 섞인다
            const auto natural = voiced * (0.0015f + 0.10f * dsp::clamp ((f - 1800.0f) / 9000.0f, 0.0f, 1.0f) + airy * dsp::clamp (f / 6000.0f, 0.02f, 1.0f));
            wind_[(size_t) k] = hiss + aspirate + natural;
            power_[(size_t) k] = voiced + hiss + aspirate + 1.0e-12f;
        }
        Frame out;
        for (int i = 0; i < breathBands; ++i)
        {
            const auto k = (size_t) std::min (Synth::smallest / 2, (int) (3000.0f * (float) (i + 1) / rate * (float) Synth::smallest));
            out.breath[(size_t) i] = std::sqrt (dsp::clamp (wind_[k] / power_[k], 0.0f, 1.0f));
        }
        // 낮은 데까지 바람뿐이면 통째로 울림 없는 소리다
        const auto low = (size_t) (400.0f / rate * (float) Synth::smallest);
        if (wind_[low] > power_[low] * 0.75f)
            out.breath.fill (1.0f);
        for (int k = 0; k <= Synth::smallest / 2; ++k)
        {
            const auto l = 0.5f * std::log (power_[(size_t) k]);
            log_[(size_t) k] = l;
            if (k > 0 && k < Synth::smallest / 2)
                log_[(size_t) (Synth::smallest - k)] = l;
        }
        wave::fft (log_, true);
        for (int i = 0; i < cepstrumSize; ++i)
        {
            const auto taper = i < cepstrumSize * 3 / 4 ? 1.0f : 0.5f + 0.5f * std::cos (3.14159265f * (float) (i - cepstrumSize * 3 / 4) / (float) (cepstrumSize / 4));
            out.shape[(size_t) i] = log_[(size_t) i].real() / (float) Synth::smallest * taper;
        }
        return out;
    }

private:
    /** 성도의 울림 (힘의 배율): 다섯 포먼트와 그 위로 1 kHz 마다 이어지는 것들 */
    static float tract (const Mouth& m, float f)
    {
        auto below = 1.0;
        for (int i = 0; i < 24; ++i)
        {
            const auto fc = i < 5 ? m.f[(size_t) i] : m.f[4] + 1050.0f * (float) (i - 4);
            const auto bw = i < 5 ? m.b[(size_t) i] : m.b[4] + 90.0f * (float) (i - 4);
            const auto r = f / fc;
            const auto re = 1.0f - r * r, im = r * bw / fc;
            below *= (double) (re * re + im * im);
        }
        auto power = 1.0 / below;
        if (m.zero > 0.0f)
        {
            // 콧소리: 입 안이 막힌 채 곁가지로 울려 그 자리가 빈다 (바로 위에 짝이 되는 울림)
            const auto dip = [&] (float at, float wide) { const auto r = f / at; const auto re = 1.0f - r * r, im = r * wide / at; return (double) (re * re + im * im); };
            power *= dip (m.zero, 180.0f) / dip (m.zero * 1.35f, 400.0f);
        }
        return (float) power;
    }

    std::vector<std::complex<float>> log_;
    std::vector<float> power_, wind_;
};

inline float ease (float x) { x = dsp::clamp (x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }

/** 음절 하나를 만든다. from: 바로 앞에 이어지던 소리 (모음 · 받침, 소절의 처음이면 빈 글) */
inline std::shared_ptr<Sound> make (const Syllable& s, const std::string& from = {})
{
    auto out = std::make_shared<Sound>();
    Painter p;
    const auto& target = vowel (s.vowel);
    const auto on = s.onset;
    const auto place = placeOf (on);
    const auto way = mannerOf (on);
    const auto nasal = on == "m" || on == "n", tongue = on == "r" || on == "l", slide = on == "y" || on == "w" || on == "eu";
    static const std::vector<std::string> codas { "N", "n", "m", "ng", "l", "k", "t", "p" };
    const auto afterVowel = ! from.empty() && std::find (codas.begin(), codas.end(), from) == codas.end();
    const auto afterNose = from == "N" || from == "n" || from == "m" || from == "ng";

    // 앞 모음이 자음 쪽으로 옮겨 가는 동안 (바로 이어 부를 때만)
    const auto approach = on.empty() || ! afterVowel ? 0.0f : on == "r" ? 0.025f : slide ? 0.045f : 0.04f;
    const auto hold = nasal ? (from.empty() ? 0.085f : 0.06f) : on == "r" ? 0.028f : on == "l" ? 0.075f : slide ? (from.empty() ? 0.055f : 0.030f) : way.closed + way.burst + way.wind;
    const auto lead = approach + hold;
    out->before = lead;
    out->overlap = on.empty() ? 0.045f : approach > 0.0f ? std::min (0.030f, approach * 0.8f) : std::min (0.025f, lead * 0.35f);
    const auto glideTime = s.glide || s.round ? 0.075f : 0.0f;
    const auto settle = way.settle + glideTime;
    out->fixed = lead + settle + 0.02f;

    // 자음에서 모음으로 옮겨 가는 처음 자리 (locus)
    const auto medial = s.glide ? vowel ("y") : s.round ? vowel ("w") : target;
    auto start = locus (place, medial);
    if (on == "y") start = vowel ("y");
    else if (on == "w") start = vowel ("w");
    else if (on == "eu") start = vowel ("U");
    else if (on == "l") start = between (vowel ("l"), medial, 0.15f);
    else if (on.empty() && afterVowel) start = between (vowel (from), target, 0.35f);
    else if (on.empty() || on == "h") start = target;
    const auto ending = afterVowel ? locus (place, vowel (from)) : start; // 앞 모음 쪽의 자리
    const auto hiss = hissOf (on, medial);
    const Mouth shut { { 220, 1100, 2300, 3400, 4600 }, { 90, 500, 600, 700, 800 } };

    const auto total = out->fixed + 0.35f;
    const auto frames = (int) std::ceil (total / frameSeconds);
    for (int i = 0; i < frames; ++i)
    {
        const auto at = ((float) i + 0.5f) * frameSeconds;
        Frame f;
        if (at < approach)
        {
            // 앞 모음의 끝: 입이 자음의 자리로 옮겨 간다
            const auto x = at / approach;
            const auto closing = way.closed > 0.0f || nasal || on == "r" || on == "l" ? -4.0f * ease (x) : -3.0f * ease (x);
            const auto airy = way.wind > 0.0f && ! way.voiced ? -14.0f - 30.0f * (1.0f - x) : -90.0f;
            auto mouth = between (vowel (from), slide ? start : ending, (on == "h" ? 0.0f : 0.9f) * ease (x));
            if (nasal)
                mouth.b[0] += 120.0f * ease (x);
            f = p.frame (mouth, closing, hiss, -90.0f, airy);
        }
        else if (at < lead)
        {
            const auto t = at - approach;
            const auto x = t / hold;
            if (nasal)
            {
                auto m = vowel (on);
                m.f[1] = 0.7f * m.f[1] + 0.3f * start.f[1];
                f = p.frame (m, -4.0f - 3.0f * (1.0f - ease (x * 3.0f)), hiss, -90.0f);
            }
            else if (on == "r")
                f = p.frame (start, -14.0f + 8.0f * std::abs (2.0f * x - 1.0f), hiss, -90.0f);
            else if (on == "l")
                f = p.frame (vowel ("l"), -5.0f, hiss, -90.0f);
            else if (slide)
                f = p.frame (start, -5.0f + 3.0f * ease (x), hiss, -90.0f);
            else if (t < way.closed)
                f = way.voiced || (afterNose && (on == "k0" || on == "t0" || on == "p0")) ? p.frame (shut, -17.0f, hiss, -90.0f) // 막은 채 울림
                                                                                         : p.frame (start, -90.0f, hiss, -90.0f);
            else if (t < way.closed + way.burst)
                f = p.frame (start, way.voiced ? -18.0f : -90.0f, hiss, way.burstDb);
            else
            {
                const auto w = (t - way.closed - way.burst) / std::max (0.001f, way.wind);
                // 바람: 마찰음은 부풀었다 줄고, 거센소리는 입 모양을 지나는 숨으로
                const auto swell = way.hissDb > -85.0f || on == "h" ? -8.0f + 8.0f * ease (std::min (w * 3.0f, (1.0f - w) * 5.0f + 0.4f)) : 0.0f;
                f = p.frame (between (start, target, on == "h" ? 1.0f : 0.5f * w), way.voiced ? -13.0f + 6.0f * w : -90.0f, hiss, way.hissDb + swell, way.airDb + swell);
            }
        }
        else
        {
            const auto since = at - lead;
            auto mouth = glideTime > 0.0f ? (since < glideTime ? between (between (start, medial, ease (since / 0.03f)), target, ease ((since - 0.025f) / (glideTime - 0.02f)))
                                                               : target)
                                          : between (start, target, ease (since / way.settle + (way.wind > 0.02f ? 0.25f : 0.0f)),
                                                     ease (since / (way.settle * (nasal ? 0.5f : 0.6f)) + (nasal ? 0.6f : way.wind > 0.02f ? 0.3f : 0.0f))); // 턱은 혀보다 먼저 열린다
            // 콧소리 뒤의 모음은 잠깐 코로도 샌다
            if (nasal)
                mouth.b[0] += 120.0f * (1.0f - ease (since / 0.06f));
            // 가만히 있는 입은 없다: 아주 조금씩 움직인다
            const auto drift = 1.0f + 0.006f * std::sin (since * 9.0f) + 0.004f * std::sin (since * 23.0f);
            mouth.f[0] *= drift;
            mouth.f[1] *= 2.0f - drift;
            const auto swell = on.empty() ? 0.0f : -4.0f * (1.0f - ease (since / 0.03f));
            const auto tail = way.breathy > 0.0f ? -14.0f - 60.0f * ease (since / (way.breathy * 2.0f)) : -90.0f;
            const auto hissing = way.hissDb > -85.0f ? way.hissDb - 10.0f - 70.0f * ease (since / 0.025f) : -90.0f;
            f = p.frame (mouth, s.vowel == "N" ? -4.0f + swell : swell, hiss, hissing, tail, way.breathy > 0.025f ? 0.3f * (1.0f - ease (since / 0.06f)) : 0.0f);
        }
        out->frames.push_back (f);
    }
    out->name = lyrics::encode (s.text);
    out->measure();
    return out;
}

/** 받침 (한국어): 모음 뒤에 붙는 닫는 소리. 길이 = 끝까지 */
inline std::shared_ptr<Sound> close (const std::string& vowelBefore, const std::string& coda)
{
    auto out = std::make_shared<Sound>();
    Painter p;
    const auto from = vowel (vowelBefore);
    const auto nasal = coda == "n" || coda == "m" || coda == "ng", liquid = coda == "l";
    const auto place = coda == "k" || coda == "ng" ? Place::back : coda == "p" || coda == "m" ? Place::lips : Place::teeth;
    const auto to = liquid ? vowel (coda) : locus (place, from);
    const auto length = nasal || liquid ? 0.15f : 0.09f;
    out->before = 0.0f;
    out->overlap = 0.03f;
    out->fixed = length;
    const auto frames = (int) std::ceil (length / frameSeconds);
    for (int i = 0; i < frames; ++i)
    {
        const auto x = ((float) i + 0.5f) / (float) frames;
        if (nasal && x > 0.33f)
            out->frames.push_back (p.frame (vowel (coda), -4.0f - 2.0f * ease (x), { 2000, 1, -30 }, -90.0f));
        else
        {
            const auto level = nasal ? -3.0f * ease (x * 3.0f) : liquid ? -5.0f * ease (x * 2.0f) : x < 0.55f ? -4.0f * ease (x * 2.0f) : -90.0f;
            auto m = between (from, to, ease (x * (nasal ? 3.0f : liquid ? 2.2f : 1.8f)));
            if (nasal) m.b[0] += 80.0f * ease (x * 3.0f);
            out->frames.push_back (p.frame (m, level, { 2000, 1, -30 }, -90.0f));
        }
    }
    out->name = coda;
    out->loudness = 0.0f;
    return out;
}
} // namespace robot
} // namespace pd::voice
