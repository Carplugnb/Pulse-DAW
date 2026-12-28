#include "Ear.h"
#include "../plugins/loudness/PulseLoudness.h"
#include "../ui/Theme.h"
#include <juce_dsp/juce_dsp.h>

namespace pd::ai::ear
{

namespace
{
    constexpr int order = 12, fftSize = 1 << order;

    /** 한 창의 세기 (power). 두 채널을 따로 재서 더한다: 위상이 어긋난 소리가 사라지지 않게 */
    class Spectrum
    {
    public:
        const std::vector<float>& at (const juce::AudioBuffer<float>& audio, int start)
        {
            std::fill (power_.begin(), power_.end(), 0.0f);
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                std::fill (data_.begin(), data_.end(), 0.0f);
                const auto* x = audio.getReadPointer (ch);
                for (int i = 0; i < fftSize; ++i)
                    if (const auto k = start + i; k >= 0 && k < audio.getNumSamples())
                        data_[(size_t) i] = x[k];
                window_.multiplyWithWindowingTable (data_.data(), (size_t) fftSize);
                fft_.performFrequencyOnlyForwardTransform (data_.data(), true);
                for (size_t k = 0; k < power_.size(); ++k)
                    power_[k] += data_[k] * data_[k];
            }
            return power_;
        }

    private:
        juce::dsp::FFT fft_ { order };
        juce::dsp::WindowingFunction<float> window_ { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false };
        std::vector<float> data_ = std::vector<float> ((size_t) fftSize * 2), power_ = std::vector<float> ((size_t) fftSize / 2 + 1);
    };

    float correlationOf (const juce::AudioBuffer<float>& a)
    {
        if (a.getNumChannels() < 2)
            return 1.0f;
        double lr = 0.0, ll = 0.0, rr = 0.0;
        const auto* l = a.getReadPointer (0);
        const auto* r = a.getReadPointer (1);
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            lr += (double) l[i] * r[i];
            ll += (double) l[i] * l[i];
            rr += (double) r[i] * r[i];
        }
        return ll > 1.0e-12 && rr > 1.0e-12 ? (float) (lr / std::sqrt (ll * rr)) : 1.0f;
    }

    /** 어두운 남색 → 자주 → 주황 → 노랑 (밝기가 고르게 늘어 흑백으로 봐도 읽힌다) */
    juce::Colour heat (float v)
    {
        static const juce::uint32 stops[] = { 0xff0b0b1c, 0xff2a1452, 0xff6b1d73, 0xffb5345f, 0xffe8653a, 0xfff9ac3a, 0xfffcf3b0 };
        const auto x = juce::jlimit (0.0f, 1.0f, v) * (float) (std::size (stops) - 1);
        const auto i = juce::jmin ((int) x, (int) std::size (stops) - 2);
        return juce::Colour (stops[i]).interpolatedWith (juce::Colour (stops[i + 1]), x - (float) i);
    }
}

double bandCentre (int band) { return 1000.0 * std::pow (2.0, (band - 15) / 3.0); }

Heard measure (const juce::AudioBuffer<float>& audio, double rate)
{
    Heard h;
    const auto n = audio.getNumSamples();
    h.seconds = n / rate;
    if (n < 64 || audio.getNumChannels() == 0)
        return h;

    // 크기: 마스터의 미터와 같은 것으로 잰다
    loudness::PulseLoudnessProcessor meter;
    const auto block = juce::jmax (64, juce::roundToInt (rate / 10.0));
    meter.setPlayConfigDetails (2, 2, rate, block);
    meter.prepareToPlay (rate, block);
    juce::AudioBuffer<float> chunk (2, block);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < n; pos += block)
    {
        const auto len = juce::jmin (block, n - pos);
        chunk.clear();
        for (int ch = 0; ch < 2; ++ch)
            chunk.copyFrom (ch, 0, audio, juce::jmin (ch, audio.getNumChannels() - 1), pos, len);
        meter.processBlock (chunk, midi);
        h.momentary.push_back (juce::jmax (-90.0f, meter.momentary()));
        h.loudest = juce::jmax (h.loudest, h.seconds >= 3.0 ? meter.shortTerm() : meter.momentary());
    }
    h.lufs = meter.integrated();
    h.range = juce::jmax (0.0f, meter.loudnessRange());
    h.truePeakDb = meter.truePeakDb();
    h.peakDb = juce::Decibels::gainToDecibels (audio.getMagnitude (0, n), -200.0f);
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const auto* x = audio.getReadPointer (ch);
        for (int i = 0; i < n; ++i)
            h.clipped += std::abs (x[i]) >= 0.99999f ? 1 : 0;
    }

    // 좌우
    h.correlation = correlationOf (audio);
    if (audio.getNumChannels() > 1)
    {
        double mid = 0.0, side = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const auto l = audio.getSample (0, i), r = audio.getSample (1, i);
            mid += juce::square (0.5 * (l + r));
            side += juce::square (0.5 * (l - r));
        }
        h.side = mid + side > 0.0 ? (float) (side / (mid + side)) : 0.0f;
        juce::AudioBuffer<float> low;
        low.makeCopyOf (audio);
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::dsp::IIR::Filter<float> f1 (juce::dsp::IIR::Coefficients<float>::makeLowPass (rate, 150.0f)), f2 (juce::dsp::IIR::Coefficients<float>::makeLowPass (rate, 150.0f));
            auto* x = low.getWritePointer (ch);
            for (int i = 0; i < n; ++i)
                x[i] = f2.processSample (f1.processSample (x[i]));
        }
        h.lowCorrelation = correlationOf (low);
    }

    // 음역: 고루 골라 많아야 800 자리만 본다
    Spectrum spectrum;
    const auto frames = juce::jmax (1, n / (fftSize / 2)), step = juce::jmax (1, frames / 800);
    for (int f = 0; f < frames; f += step)
    {
        const auto& power = spectrum.at (audio, f * (fftSize / 2));
        for (size_t k = 1; k < power.size(); ++k)
        {
            const auto hz = (double) k * rate / fftSize;
            const auto band = juce::roundToInt (15.0 + 3.0 * std::log2 (hz / 1000.0));
            if (juce::isPositiveAndBelow (band, numBands))
                h.bands[(size_t) band] += power[k];
        }
    }

    // 조용한 자리
    for (size_t i = 0; i < h.momentary.size();)
    {
        auto j = i;
        while (j < h.momentary.size() && h.momentary[j] < -60.0f)
            ++j;
        if (j - i >= 8) // 재는 창이 0.4초라서 그만큼 더 길어야 정말 빈 자리다
            h.silences.push_back ({ (double) i * 0.1, (double) j * 0.1 });
        i = juce::jmax (j, i + 1);
    }
    return h;
}

std::pair<double, double> span (const Heard& h)
{
    double total = 0.0;
    for (const auto e : h.bands)
        total += e;
    if (total <= 0.0)
        return { 0.0, 0.0 };
    double sum = 0.0, low = 0.0, high = 0.0;
    for (int b = 0; b < numBands; ++b)
    {
        const auto before = sum;
        sum += h.bands[(size_t) b];
        if (before < total * 0.1 && sum >= total * 0.1)
            low = bandCentre (b) / std::pow (2.0, 1.0 / 6.0);
        if (before < total * 0.9 && sum >= total * 0.9)
            high = bandCentre (b) * std::pow (2.0, 1.0 / 6.0);
    }
    return { low, high };
}

Crowd crowding (const Heard& a, const Heard& b, const Heard& mix)
{
    double totalA = 0.0, totalB = 0.0, totalMix = 0.0;
    for (int i = 0; i < numBands; ++i)
    {
        totalA += a.bands[(size_t) i];
        totalB += b.bands[(size_t) i];
        totalMix += mix.bands[(size_t) i];
    }
    Crowd c;
    if (totalA <= 0.0 || totalB <= 0.0 || totalMix <= 0.0)
        return c;
    // 한 칸에서 둘의 크기가 6 dB 안이고, 둘 다 그 칸이 제 소리의 중요한 몫일 때 겹친다고 본다
    for (int i = 0; i < numBands; ++i)
    {
        const auto x = a.bands[(size_t) i], y = b.bands[(size_t) i];
        const auto shareA = x / totalA, shareB = y / totalB;
        const auto near = juce::jmin (x, y) / juce::jmax (1.0e-20, juce::jmax (x, y));
        if (near < 0.25 || juce::jmin (shareA, shareB) < 0.05)
            continue;
        const auto hz = bandCentre (i);
        c.low = c.amount == 0.0 ? hz / std::pow (2.0, 1.0 / 6.0) : c.low;
        c.high = hz * std::pow (2.0, 1.0 / 6.0);
        c.amount += std::sqrt (shareA * shareB) * near;
    }
    c.amount = juce::jmin (1.0, c.amount);
    return c;
}

//==============================================================================
namespace
{
    constexpr int left = 54, right = 12, plot = 1034, top = 22, loudH = 92, gap = 8, specH = 330, laneH = 17, bottom = 10, specTop = top + loudH + gap;
    int laneTopFor (int lanes) { return specTop + specH + (lanes == 0 ? 0 : gap + 14); }
    const double lowest = std::log2 (30.0);
    double highestFor (double rate) { return std::log2 (juce::jmin (16000.0, rate * 0.47)); }
}

juce::Image paint (const juce::AudioBuffer<float>& audio, double rate, int numLanes)
{
    juce::Image image (juce::Image::RGB, left + plot + right, laneTopFor (numLanes) + numLanes * laneH + bottom, true, juce::SoftwareImageType());
    image.clear (image.getBounds(), juce::Colour (0xff101016));

    // 칸 하나하나를 곧바로 적는다 (30 Hz … 16 kHz, 위가 높은 소리)
    const auto highest = highestFor (rate);
    Spectrum spectrum;
    juce::Image::BitmapData pixels (image, left, specTop, plot, specH, juce::Image::BitmapData::writeOnly);
    const auto full = 10.0f * std::log10 (juce::square ((float) fftSize * 0.25f));
    for (int x = 0; x < plot; ++x)
    {
        const auto centre = (int) ((x + 0.5) / plot * audio.getNumSamples());
        const auto& power = spectrum.at (audio, centre - fftSize / 2);
        for (int y = 0; y < specH; ++y)
        {
            const auto hz = std::pow (2.0, highest - (highest - lowest) * y / (specH - 1));
            const auto bin = hz * fftSize / rate, width = juce::jmax (0.5, bin * 0.015);
            auto best = 0.0f;
            for (auto k = juce::jmax (1, (int) std::floor (bin - width)); k <= juce::jmin (fftSize / 2, (int) std::ceil (bin + width)); ++k)
                best = juce::jmax (best, power[(size_t) k]);
            // 고역은 원래 작다: 옥타브마다 3 dB 씩 올려 고르게 보인다
            const auto level = 10.0f * std::log10 (best + 1.0e-12f) + 3.0f * (float) std::log2 (hz / 1000.0);
            pixels.setPixelColour (x, y, heat ((level - full + 78.0f) / 72.0f));
        }
    }
    return image;
}

void label (juce::Image& image, double rate, const Heard& h, const std::vector<Mark>& marks, const std::vector<Lane>& lanes)
{
    const auto highest = highestFor (rate);
    const auto laneTop = laneTopFor ((int) lanes.size()), height = image.getHeight();
    const auto seconds = juce::jmax (0.01, h.seconds);
    const auto xAt = [&] (double t) { return (float) left + (float) (t / seconds * plot); };

    juce::Graphics g (image);
    const auto dim = juce::Colours::white.withAlpha (0.55f);
    g.setFont (theme::small (12.0f));
    // 크기의 흐름 (-42 … -3 LUFS)
    const auto loudArea = juce::Rectangle<int> (left, top, plot, loudH);
    g.setColour (juce::Colour (0xff1a1a24));
    g.fillRect (loudArea);
    const auto yAt = [&] (float lufs) { return (float) loudArea.getBottom() - juce::jlimit (0.0f, 1.0f, (lufs + 42.0f) / 39.0f) * (float) loudH; };
    juce::Path curve;
    curve.startNewSubPath ((float) left, (float) loudArea.getBottom());
    for (size_t i = 0; i < h.momentary.size(); ++i)
        curve.lineTo (xAt (((double) i + 0.5) * 0.1), yAt (h.momentary[i]));
    curve.lineTo ((float) (left + plot), (float) loudArea.getBottom());
    curve.closeSubPath();
    g.setColour (juce::Colour (0xff6fb7ff).withAlpha (0.75f));
    g.fillPath (curve);
    for (const auto level : { -12, -18, -24, -36 })
    {
        g.setColour (juce::Colours::white.withAlpha (0.14f));
        g.drawHorizontalLine ((int) yAt ((float) level), (float) left, (float) (left + plot));
        g.setColour (dim);
        g.drawText (juce::String (level), 0, (int) yAt ((float) level) - 7, left - 6, 14, juce::Justification::centredRight);
    }
    // 주파수 눈금
    for (const auto& [hz, name] : { std::pair (60.0, "60"), std::pair (125.0, "125"), std::pair (250.0, "250"), std::pair (500.0, "500"), std::pair (1000.0, "1k"), std::pair (2000.0, "2k"),
                                    std::pair (4000.0, "4k"), std::pair (8000.0, "8k") })
    {
        const auto y = specTop + (int) ((highest - std::log2 (hz)) / (highest - lowest) * (specH - 1));
        g.setColour (juce::Colours::white.withAlpha (0.13f));
        g.drawHorizontalLine (y, (float) left, (float) (left + plot));
        g.setColour (dim);
        g.drawText (name, 0, y - 7, left - 6, 14, juce::Justification::centredRight);
    }
    // 트랙마다: 언제 얼마나 큰지
    if (! lanes.empty())
    {
        auto loudest = -90.0f;
        for (const auto& lane : lanes)
            for (const auto v : lane.momentary)
                loudest = juce::jmax (loudest, v);
        g.setColour (dim);
        g.drawText ("Each track, brighter is louder", left, laneTop - 15, plot, 13, juce::Justification::centredLeft);
        for (size_t i = 0; i < lanes.size(); ++i)
        {
            const auto y = laneTop + (int) i * laneH;
            const auto& m = lanes[i].momentary;
            for (int x = 0; x < plot && ! m.empty(); x += 2)
                if (const auto k = (size_t) juce::jlimit (0, (int) m.size() - 1, (int) ((x + 0.5) / plot * (double) m.size())); m[k] > loudest - 45.0f)
                {
                    g.setColour (heat (0.15f + 0.85f * (m[k] - loudest + 45.0f) / 45.0f));
                    g.fillRect (left + x, y + 1, 2, laneH - 2);
                }
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawText (lanes[i].name, 0, y, left - 4, laneH, juce::Justification::centredRight);
        }
    }
    // 마디 선과 구간 이름
    auto lastText = -100.0f;
    for (const auto& m : marks)
    {
        const auto x = xAt (m.at);
        g.setColour (juce::Colours::white.withAlpha (m.bar ? 0.16f : 0.5f));
        g.drawVerticalLine ((int) x, (float) (m.bar ? top : 4), (float) (height - bottom));
        const auto width = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), m.name) + 8.0f;
        if (m.name.isNotEmpty() && (! m.bar || x > lastText))
        {
            g.setColour (m.bar ? dim : juce::Colours::white);
            g.drawText (m.name, juce::Rectangle<float> (x + 3.0f, m.bar ? (float) top + 1.0f : 3.0f, width, 15.0f), juce::Justification::centredLeft);
            if (m.bar)
                lastText = x + width;
        }
    }
}

} // namespace pd::ai::ear
