#include "PitchDetect.h"

namespace pd::pitch
{
namespace
{
constexpr double minHz = 60.0, maxHz = 1000.0;

/** YIN: 차이 함수 → 누적 평균으로 나눈 값이 문턱 아래로 처음 내려간 자리의 골짜기. 반환: 주기(샘플, 소수) 와 비주기성. */
std::pair<double, float> yin (const float* x, int window, int tauMin, int tauMax, std::vector<float>& d)
{
    d.assign ((size_t) tauMax + 2, 0.0f);
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        float sum = 0.0f;
        for (int j = 0; j < window; ++j)
        {
            const auto diff = x[j] - x[j + tau];
            sum += diff * diff;
        }
        d[(size_t) tau] = sum;
    }
    // 누적 평균으로 나누기
    float running = 0.0f;
    d[0] = 1.0f;
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        running += d[(size_t) tau];
        d[(size_t) tau] = running > 0.0f ? d[(size_t) tau] * (float) tau / running : 1.0f;
    }
    int best = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau)
        if (d[(size_t) tau] < 0.15f)
        {
            while (tau + 1 <= tauMax && d[(size_t) tau + 1] < d[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }
    if (best < 0)
        return { 0.0, 1.0f };
    // 포물선으로 소수 자리
    const auto a = d[(size_t) best - 1], b = d[(size_t) best], c = d[(size_t) best + 1];
    const auto denom = a - 2.0f * b + c;
    const auto shift = std::abs (denom) > 1.0e-9f ? 0.5f * (a - c) / denom : 0.0f;
    return { (double) best + juce::jlimit (-0.5f, 0.5f, shift), b };
}

std::vector<float> decimate (const float* x, int n, double rate, double& outRate)
{
    const auto factor = juce::jmax (1, (int) std::floor (rate / 11025.0));
    outRate = rate / factor;
    std::vector<float> y;
    y.reserve ((size_t) (n / factor + 1));
    for (int i = 0; i + factor <= n; i += factor)
    {
        float s = 0.0f;
        for (int k = 0; k < factor; ++k)
            s += x[i + k];
        y.push_back (s / (float) factor);
    }
    return y;
}

float median (std::vector<float> v)
{
    if (v.empty())
        return 0.0f;
    std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
    return v[v.size() / 2];
}
} // namespace

float frequencyOf (const float* samples, int numSamples, double sampleRate)
{
    double rate = 0.0;
    const auto x = decimate (samples, numSamples, sampleRate, rate);
    const auto tauMax = (int) (rate / minHz), tauMin = (int) (rate / maxHz);
    const auto window = (int) (rate * 0.04);
    if ((int) x.size() < window + tauMax + 2)
        return 0.0f;
    std::vector<float> d;
    const auto [period, aperiodic] = yin (x.data(), window, tauMin, tauMax, d);
    return period > 0.0 ? (float) (rate / period) : 0.0f;
}

std::vector<Note> detectNotes (const float* samples, int numSamples, double sampleRate)
{
    std::vector<Note> notes;
    double rate = 0.0;
    const auto x = decimate (samples, numSamples, sampleRate, rate);
    const auto tauMax = (int) (rate / minHz), tauMin = juce::jmax (2, (int) (rate / maxHz));
    const auto window = (int) (rate * 0.04);
    const auto hop = juce::jmax (1, (int) (rate * 0.01));
    if ((int) x.size() < window + tauMax + 2)
        return notes;

    // 1) 10ms 마다 음높이 (소리가 작거나 음이 아니면 NaN)
    std::vector<float> d, track;
    for (int start = 0; start + window + tauMax + 2 <= (int) x.size(); start += hop)
    {
        float energy = 0.0f;
        for (int j = 0; j < window; ++j)
            energy += x[(size_t) (start + j)] * x[(size_t) (start + j)];
        const auto rms = std::sqrt (energy / (float) window);
        if (rms < 0.006f)
        {
            track.push_back (std::numeric_limits<float>::quiet_NaN());
            continue;
        }
        const auto [period, aperiodic] = yin (x.data() + start, window, tauMin, tauMax, d);
        if (period <= 0.0 || aperiodic > 0.2f)
        {
            track.push_back (std::numeric_limits<float>::quiet_NaN());
            continue;
        }
        track.push_back ((float) (69.0 + 12.0 * std::log2 (rate / period / 440.0)));
    }

    // 2) 이어지는 프레임을 음으로: 3프레임(30ms) 넘게 끊기거나, 3프레임 이어서 0.8 반음 넘게 벗어나면 새 음
    const auto frameTime = [&] (int i) { return ((double) i * hop + window * 0.5) / rate; };
    std::vector<float> values;
    int noteStart = -1, lastVoiced = -1, gap = 0, away = 0;
    const auto finish = [&] (int endFrame)
    {
        if (noteStart >= 0 && endFrame - noteStart + 1 >= 6 && ! values.empty())
            notes.push_back ({ frameTime (noteStart) - hop * 0.5 / rate, frameTime (endFrame) + hop * 0.5 / rate, median (values) });
        values.clear();
        noteStart = -1;
        away = 0;
    };
    for (int i = 0; i < (int) track.size(); ++i)
    {
        const auto m = track[(size_t) i];
        if (std::isnan (m))
        {
            if (noteStart >= 0 && ++gap > 3)
            {
                finish (lastVoiced);
                gap = 0;
            }
            continue;
        }
        gap = 0;
        if (noteStart < 0)
        {
            noteStart = i;
            values = { m };
            lastVoiced = i;
            continue;
        }
        // 지금 음의 최근 값들과 비교
        std::vector<float> recent (values.end() - (long) juce::jmin ((size_t) 8, values.size()), values.end());
        const auto centre = median (recent);
        if (std::abs (m - centre) > 0.8f)
        {
            if (++away >= 3)
            {
                // 벗어나기 시작한 자리에서 나눈다
                const auto splitAt = i - away + 1;
                const auto keep = values.size() - (size_t) (away - 1);
                values.resize (keep);
                finish (splitAt - 1);
                noteStart = splitAt;
                for (int k = splitAt; k <= i; ++k)
                    if (! std::isnan (track[(size_t) k]))
                        values.push_back (track[(size_t) k]);
                away = 0;
            }
            else
                values.push_back (m);
        }
        else
        {
            away = 0;
            values.push_back (m);
        }
        lastVoiced = i;
    }
    finish (lastVoiced);
    return notes;
}

std::vector<Note> detectNotes (juce::AudioFormatReader& reader)
{
    const auto count = (int) juce::jmin (reader.lengthInSamples, (juce::int64) (reader.sampleRate * 60.0 * 10.0));
    if (count <= 0)
        return {};
    juce::AudioBuffer<float> buffer ((int) juce::jmax (1u, reader.numChannels), count);
    reader.read (&buffer, 0, count, 0, true, true);
    if (buffer.getNumChannels() > 1)
    {
        buffer.addFrom (0, 0, buffer, 1, 0, count);
        buffer.applyGain (0, 0, count, 0.5f);
    }
    return detectNotes (buffer.getReadPointer (0), count, reader.sampleRate);
}

juce::String noteName (int midi)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1);
}

} // namespace pd::pitch
