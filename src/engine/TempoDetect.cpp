#include "TempoDetect.h"
#include <juce_dsp/juce_dsp.h>

namespace pd::tempo
{
namespace
{
constexpr int fftOrder = 10, fftSize = 1 << fftOrder, hop = 128;
constexpr double targetRate = 11025.0;

/** 스펙트럼 변화(로그 크기가 커진 만큼의 합) → 온셋 곡선. 프레임 속도 = rate / hop. */
std::vector<float> onsetEnvelope (const std::vector<float>& x, double rate, double& frameRate)
{
    frameRate = rate / hop;
    std::vector<float> env;
    if ((int) x.size() < fftSize * 2)
        return env;

    juce::dsp::FFT fft (fftOrder);
    std::vector<float> window ((size_t) fftSize), frame ((size_t) fftSize * 2), prev ((size_t) fftSize / 2 + 1, 0.0f), mag ((size_t) fftSize / 2 + 1);
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);

    // 세 띠 (킥 · 스네어 · 하이햇 쪽) 의 변화를 따로 재고 띠마다 크기를 맞춰 더한다:
    // 잡음 같은 하이햇이 킥보다 훨씬 크게 잡혀 박을 반으로 · 두 배로 잘못 보는 것을 막는다
    const double edges[] = { 30.0, 200.0, 2000.0, 5000.0 };
    const float weights[] = { 1.0f, 1.0f, 0.5f };
    std::vector<float> bands[3];
    for (size_t start = 0; start + fftSize <= x.size(); start += hop)
    {
        std::fill (frame.begin(), frame.end(), 0.0f);
        for (int i = 0; i < fftSize; ++i)
            frame[(size_t) i] = x[start + (size_t) i] * window[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (frame.data(), true);
        for (int band = 0; band < 3; ++band)
        {
            const auto lo = juce::jmax ((size_t) 1, (size_t) (edges[band] * fftSize / rate));
            const auto hi = juce::jmin ((size_t) fftSize / 2, (size_t) (edges[band + 1] * fftSize / rate));
            float flux = 0.0f;
            for (size_t bin = lo; bin < hi; ++bin)
            {
                mag[bin] = std::log1p (100.0f * frame[bin]);
                flux += juce::jmax (0.0f, mag[bin] - prev[bin]);
                prev[bin] = mag[bin];
            }
            bands[band].push_back (flux);
        }
    }
    env.assign (bands[0].size(), 0.0f);
    for (int band = 0; band < 3; ++band)
    {
        if (! bands[band].empty())
            bands[band][0] = 0.0f;
        // 띠마다 상위 값(98%)으로 나눠 크기를 맞춘다
        auto sorted = bands[band];
        std::sort (sorted.begin(), sorted.end());
        const auto top = sorted.empty() ? 0.0f : sorted[(size_t) ((double) (sorted.size() - 1) * 0.98)];
        if (top > 1.0e-6f)
            for (size_t i = 0; i < env.size(); ++i)
                env[i] += weights[band] * juce::jmin (1.5f, bands[band][i] / top);
    }

    // 천천히 변하는 바탕을 빼고 (0.25초 평균) 양수만
    const int w = juce::jmax (2, (int) (frameRate * 0.25));
    std::vector<float> out (env.size());
    double run = 0.0;
    std::vector<double> prefix (env.size() + 1, 0.0);
    for (size_t i = 0; i < env.size(); ++i)
        prefix[i + 1] = prefix[i] + env[i];
    for (size_t i = 0; i < env.size(); ++i)
    {
        const auto a = (size_t) juce::jmax (0, (int) i - w), b = juce::jmin (env.size(), i + (size_t) w + 1);
        run = (prefix[b] - prefix[a]) / (double) (b - a);
        out[i] = (float) juce::jmax (0.0, env[i] - run);
    }
    float peak = 0.0f;
    for (auto v : out)
        peak = juce::jmax (peak, v);
    if (peak > 0.0f)
        for (auto& v : out)
            v /= peak;
    return out;
}

float sampleAt (const std::vector<float>& env, double pos)
{
    const auto i = (size_t) pos;
    if (i + 1 >= env.size())
        return 0.0f;
    const auto f = (float) (pos - (double) i);
    return env[i] * (1.0f - f) + env[i + 1] * f;
}

/** 이 빠르기의 박 자리에 온셋이 얼마나 모이나 (가장 잘 맞는 위상에서). */
float combScore (const std::vector<float>& env, double frameRate, double bpm, double& bestPhase)
{
    const auto period = frameRate * 60.0 / bpm;
    const auto beats = (int) ((double) env.size() / period) - 1;
    if (beats < 4)
        return 0.0f;
    float best = 0.0f;
    for (double phase = 0.0; phase < period; phase += 0.5)
    {
        float sum = 0.0f;
        for (int k = 0; k < beats; ++k)
            sum += sampleAt (env, phase + k * period);
        sum /= (float) beats;
        if (sum > best)
        {
            best = sum;
            bestPhase = phase;
        }
    }
    return best;
}
} // namespace

Guess detect (const float* samples, int numSamples, double sampleRate)
{
    Guess g;
    if (samples == nullptr || numSamples <= 0 || sampleRate <= 0.0)
        return g;

    // 약 11 kHz 로 줄인다 (구간 평균)
    const auto factor = juce::jmax (1, (int) std::round (sampleRate / targetRate));
    std::vector<float> x;
    x.reserve ((size_t) (numSamples / factor + 1));
    for (int i = 0; i + factor <= numSamples; i += factor)
    {
        float s = 0.0f;
        for (int k = 0; k < factor; ++k)
            s += samples[i + k];
        x.push_back (s / (float) factor);
    }
    double frameRate = 0.0;
    const auto env = onsetEnvelope (x, sampleRate / factor, frameRate);
    if (env.size() < 64)
        return g;

    // 1) 60~200 BPM 을 0.5 씩: 박 자리 점수 × 귀의 선호 (120 근처)
    struct Candidate { double bpm; float raw, weighted; double phase; };
    std::vector<Candidate> cands;
    for (double bpm = 60.0; bpm <= 200.0; bpm += 0.5)
    {
        double phase = 0.0;
        const auto raw = combScore (env, frameRate, bpm, phase);
        const auto octaves = std::log2 (bpm / 120.0);
        const auto prior = (float) std::exp (-0.5 * (octaves / 0.55) * (octaves / 0.55));
        cands.push_back ({ bpm, raw, raw * (0.55f + 0.45f * prior), phase });
    }
    const auto best = std::max_element (cands.begin(), cands.end(), [] (auto& a, auto& b) { return a.weighted < b.weighted; });

    // 2) 둘레 ±0.6 을 0.02 씩 다시 (정확한 소수점)
    auto bpm = best->bpm;
    auto phase = best->phase;
    float bestRaw = best->raw;
    for (double b = best->bpm - 0.6; b <= best->bpm + 0.6; b += 0.02)
    {
        double ph = 0.0;
        const auto s = combScore (env, frameRate, b, ph);
        if (s > bestRaw)
        {
            bestRaw = s;
            bpm = b;
            phase = ph;
        }
    }

    // 반 박 자리(뒷박)에도 박만큼 센 소리가 있으면 사실은 두 배 빠르기 (드럼앤베이스 · 빠른 곡을 반으로 듣는 실수)
    {
        const auto period = frameRate * 60.0 / bpm;
        const auto beats = (int) ((double) env.size() / period) - 1;
        double on = 0.0, off = 0.0;
        for (int k = 0; k < beats; ++k)
        {
            on += sampleAt (env, phase + k * period);
            off += sampleAt (env, phase + (k + 0.5) * period);
        }
        if (beats > 4 && bpm * 2.0 <= 200.0 && off > on * 0.6)
        {
            double ph = 0.0;
            const auto doubled = bpm * 2.0;
            bestRaw = combScore (env, frameRate, doubled, ph);
            bpm = doubled;
            phase = ph;
        }
    }

    // 믿을 만한가: 박 자리의 온셋이 곡선 평균보다 얼마나 센가 (잡음은 1 남짓, 박이 뚜렷하면 3 넘게)
    double mean = 0.0;
    for (auto v : env)
        mean += v;
    mean /= (double) env.size();
    const auto ratio = mean > 1.0e-9 ? (double) bestRaw / mean : 0.0;
    g.confidence = (float) juce::jlimit (0.0, 1.0, (ratio - 1.6) / 2.0);

    // 정수에 가까우면 정수로 (대부분의 곡)
    if (std::abs (bpm - std::round (bpm)) < 0.3)
        bpm = std::round (bpm);
    g.bpm = bpm;
    g.firstBeatSeconds = (phase * hop + fftSize * 0.5) / (sampleRate / factor);
    return g;
}

Guess detect (juce::AudioFormatReader& reader, double maxSeconds)
{
    const auto count = (int) juce::jmin ((juce::int64) (maxSeconds * reader.sampleRate), reader.lengthInSamples);
    if (count <= 0)
        return {};
    juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader.numChannels), count);
    reader.read (&buffer, 0, count, 0, true, true);
    for (int ch = 1; ch < buffer.getNumChannels(); ++ch)
        buffer.addFrom (0, 0, buffer, ch, 0, count);
    return detect (buffer.getReadPointer (0), count, reader.sampleRate);
}

} // namespace pd::tempo
