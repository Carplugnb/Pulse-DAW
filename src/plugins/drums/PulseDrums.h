#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>

namespace pd::drums
{

/** Pulse Drums: 샘플 없이 소리를 합성하는 드럼 킷 (808 계열).
    C1(36)부터 16음이 드럼 패드 16개와 맞는다 (GM 드럼 자리):
      36 Kick · 37 Rim · 38 Snare · 39 Clap · 40 Snare 2 · 41 Tom L · 42 HH · 43 Tom L2
      44 HH Pedal · 45 Tom M · 46 HH Open · 47 Tom M2 · 48 Tom H · 49 Crash · 50 Tom H2 · 51 Ride
    샘플을 쓰지 않으므로 앱 용량도, 라이선스 걱정도 없다. 닫힌 하이햇은 열린 하이햇을 끊는다. */
class PulseDrumsProcessor final : public juce::AudioProcessor
{
public:
    static constexpr int firstNote = 36, numDrums = 16;

    PulseDrumsProcessor()
        : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        addParameter (level_ = new juce::AudioParameterFloat ({ "level", 1 }, "Level", 0.0f, 1.5f, 0.9f));
        addParameter (tune_ = new juce::AudioParameterFloat ({ "tune", 1 }, "Tune", -12.0f, 12.0f, 0.0f));
        addParameter (decay_ = new juce::AudioParameterFloat ({ "decay", 1 }, "Decay", 0.4f, 2.5f, 1.0f));
        addParameter (drive_ = new juce::AudioParameterFloat ({ "drive", 1 }, "Drive", 0.0f, 1.0f, 0.15f));
        addParameter (tone_ = new juce::AudioParameterFloat ({ "tone", 1 }, "Tone", 0.0f, 1.0f, 0.6f));
    }

    const juce::String getName() const override { return "Pulse Drums"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.5; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }

    // 프로그램 = 킷 성격 (값만 바꾼다)
    int getNumPrograms() override { return (int) kits().size(); }
    int getCurrentProgram() override { return program_; }
    const juce::String getProgramName (int i) override { return juce::isPositiveAndBelow (i, getNumPrograms()) ? kits()[(size_t) i].name : juce::String(); }
    void changeProgramName (int, const juce::String&) override {}
    void setCurrentProgram (int i) override
    {
        if (! juce::isPositiveAndBelow (i, getNumPrograms()))
            return;
        program_ = i;
        const auto& k = kits()[(size_t) i];
        *tune_ = k.tune;
        *decay_ = k.decay;
        *drive_ = k.drive;
        *tone_ = k.tone;
    }

    void prepareToPlay (double sampleRate, int) override
    {
        sr_ = sampleRate > 0.0 ? sampleRate : 44100.0;
        for (auto& v : voices_)
            v = {};
    }
    void releaseResources() override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("PulseDrums");
        xml.setAttribute ("program", program_);
        for (auto* p : { level_, tune_, decay_, drive_, tone_ })
            xml.setAttribute (p->getParameterID(), (double) p->get());
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName ("PulseDrums"))
        {
            program_ = juce::jlimit (0, getNumPrograms() - 1, xml->getIntAttribute ("program", 0));
            for (auto* p : { level_, tune_, decay_, drive_, tone_ })
                *p = (float) xml->getDoubleAttribute (p->getParameterID(), (double) p->get());
        }
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        const auto n = buffer.getNumSamples();
        auto* left = buffer.getWritePointer (0);
        auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;

        const auto tune = std::pow (2.0f, tune_->get() / 12.0f);
        const auto decay = decay_->get();
        const auto tone = tone_->get();
        const auto drive = 1.0f + drive_->get() * 5.0f;
        const auto driveNorm = 1.0f / std::tanh (drive);
        const auto level = level_->get();

        auto event = midi.cbegin();
        for (int i = 0; i < n; ++i)
        {
            for (; event != midi.cend() && (*event).samplePosition <= i; ++event)
            {
                const auto m = (*event).getMessage();
                if (m.isNoteOn())
                    trigger (m.getNoteNumber(), m.getFloatVelocity());
                else if (m.isAllNotesOff() || m.isAllSoundOff())
                    for (auto& v : voices_)
                        v.active = false;
            }

            float l = 0.0f, r = 0.0f;
            for (int d = 0; d < numDrums; ++d)
            {
                auto& v = voices_[(size_t) d];
                if (! v.active)
                    continue;
                const auto s = render (d, v, tune, decay, tone) * v.gain;
                l += s * (1.0f - juce::jmax (0.0f, pan (d)));
                r += s * (1.0f + juce::jmin (0.0f, pan (d)));
            }

            // 부드럽게 눌러 준다 (킥과 스네어가 겹쳐도 깨지지 않게)
            l = std::tanh (l * drive) * driveNorm * level;
            r = std::tanh (r * drive) * driveNorm * level;
            left[i] = l;
            if (right != nullptr)
                right[i] = r;
        }
        midi.clear();
    }

private:
    struct Kit { const char* name; float tune, decay, drive, tone; };
    static const std::array<Kit, 5>& kits()
    {
        static const std::array<Kit, 5> k { { { "808 Classic", 0.0f, 1.0f, 0.15f, 0.6f },
                                               { "Tight", 2.0f, 0.6f, 0.25f, 0.75f },
                                               { "Boom", -3.0f, 1.8f, 0.3f, 0.45f },
                                               { "Lo-Fi", -1.0f, 0.8f, 0.7f, 0.25f },
                                               { "Bright", 4.0f, 0.9f, 0.1f, 1.0f } } };
        return k;
    }

    struct Voice
    {
        bool active = false, choked = false;
        double t = 0.0;         // 시작한 뒤 흐른 시간 (초)
        double phase = 0.0, phase2 = 0.0;
        std::array<double, 6> metal {};
        float gain = 0.0f, chokeGain = 1.0f;
        float lp1 = 0.0f, lp2 = 0.0f;
        juce::uint32 seed = 0x1234567u;
    };

    /** -1 왼쪽 … +1 오른쪽 (드러머가 보는 자리와 비슷하게 살짝만 벌린다) */
    static float pan (int d)
    {
        static const float p[numDrums] = { 0.0f, -0.15f, 0.0f, 0.1f, 0.05f, -0.35f, 0.25f, -0.25f,
                                           0.25f, -0.1f, 0.25f, 0.1f, 0.3f, -0.3f, 0.4f, 0.35f };
        return p[d];
    }

    void trigger (int note, float velocity)
    {
        auto d = note - firstNote;
        if (note == 35)
            d = 0; // GM 의 두 번째 킥
        if (! juce::isPositiveAndBelow (d, numDrums))
            return;

        auto& v = voices_[(size_t) d];
        const auto seed = v.seed * 1664525u + 1013904223u;
        v = {};
        v.seed = seed;
        v.active = true;
        v.gain = std::pow (juce::jlimit (0.0f, 1.0f, velocity), 1.5f);

        // 닫힌·페달 하이햇은 열린 하이햇을 끊는다
        if (d == 6 || d == 8)
            voices_[10].choked = true;
    }

    static float noise (Voice& v)
    {
        v.seed = v.seed * 1664525u + 1013904223u;
        return (float) ((v.seed >> 8) & 0xffffu) / 32768.0f - 1.0f;
    }

    /** 808 식 금속성 소리: 서로 어긋난 사각파 여섯 개 */
    float metallic (Voice& v, float tune) const
    {
        static const double f[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
        float s = 0.0f;
        for (size_t i = 0; i < 6; ++i)
        {
            v.metal[i] += f[i] * 1.6 * tune / sr_;
            v.metal[i] -= std::floor (v.metal[i]);
            s += v.metal[i] < 0.5 ? 1.0f : -1.0f;
        }
        return s / 6.0f;
    }

    /** 한 극 하이패스 (cutoff 위만 남긴다) */
    float highpass (float x, float& state, double cutoff) const
    {
        const auto a = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / sr_));
        state += a * (x - state);
        return x - state;
    }
    float lowpass (float x, float& state, double cutoff) const
    {
        const auto a = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / sr_));
        state += a * (x - state);
        return state;
    }

    float sine (double& phase, double freq) const
    {
        phase += freq / sr_;
        phase -= std::floor (phase);
        return (float) std::sin (juce::MathConstants<double>::twoPi * phase);
    }

    float render (int d, Voice& v, float tune, float decay, float tone)
    {
        const auto t = v.t;
        v.t += 1.0 / sr_;
        float out = 0.0f;
        double length = 1.0;
        const auto env = [t] (double seconds) { return (float) std::exp (-t / seconds); };
        const auto bright = 0.5 + tone; // 0.5 … 1.5

        switch (d)
        {
            case 0: // Kick: 떨어지는 사인 + 짧은 클릭
            {
                const auto f = (45.0 + 130.0 * std::exp (-t * 30.0)) * tune;
                out = sine (v.phase, f) * env (0.3 * decay) + noise (v) * env (0.003) * 0.35f * (float) bright;
                length = 2.2 * decay;
                break;
            }
            case 1: // Rim
                out = sine (v.phase, 1700.0 * tune) * env (0.012) * 0.7f + sine (v.phase2, 480.0 * tune) * env (0.02) * 0.5f;
                length = 0.2;
                break;
            case 2: // Snare
            case 4: // Snare 2 (더 짧고 밝게)
            {
                const auto tight = d == 4;
                const auto body = sine (v.phase, (tight ? 220.0 : 180.0) * tune) * 0.55f + sine (v.phase2, (tight ? 400.0 : 330.0) * tune) * 0.3f;
                const auto hiss = highpass (noise (v), v.lp1, (tight ? 2600.0 : 1600.0) * bright);
                out = body * env (tight ? 0.06 : 0.09) + hiss * env ((tight ? 0.1 : 0.17) * decay) * 0.75f;
                length = 0.9 * decay;
                break;
            }
            case 3: // Clap: 짧은 소음 세 번 + 꼬리
            {
                const auto band = lowpass (highpass (noise (v), v.lp1, 900.0), v.lp2, 3200.0 * bright);
                float e = 0.0f;
                for (auto start : { 0.0, 0.011, 0.023 })
                    if (t >= start)
                        e = juce::jmax (e, (float) std::exp (-(t - start) * 220.0));
                if (t >= 0.03)
                    e = juce::jmax (e, 0.8f * (float) std::exp (-(t - 0.03) / (0.11 * decay)));
                out = band * e * 1.6f;
                length = 0.9 * decay;
                break;
            }
            case 5: case 7: case 9: case 11: case 12: case 14: // Toms
            {
                static const double base[numDrums] = { 0, 0, 0, 0, 0, 90, 0, 110, 0, 140, 0, 170, 200, 0, 240, 0 };
                const auto f = base[d] * tune * (1.0 + 0.7 * std::exp (-t * 20.0));
                out = sine (v.phase, f) * env (0.24 * decay) * 0.9f;
                length = 1.6 * decay;
                break;
            }
            case 6: case 8: case 10: // Hi-hats: 닫힘 · 페달 · 열림
            {
                const auto seconds = d == 6 ? 0.045 : d == 8 ? 0.028 : 0.33 * decay;
                out = highpass (metallic (v, tune), v.lp1, 6500.0 * bright) * env (seconds) * 2.2f;
                length = d == 10 ? 2.0 * decay : 0.4;
                break;
            }
            case 13: // Crash
                out = (highpass (metallic (v, tune), v.lp1, 4200.0 * bright) * 0.6f + highpass (noise (v), v.lp2, 5200.0) * 0.45f) * env (0.85 * decay) * 1.5f;
                length = 4.5 * decay;
                break;
            case 15: // Ride
                out = highpass (metallic (v, tune * 1.25f), v.lp1, 5200.0 * bright) * env (0.6 * decay) * 1.1f
                      + sine (v.phase, 5400.0 * tune) * env (0.08) * 0.12f;
                length = 3.2 * decay;
                break;
            default:
                break;
        }

        if (v.choked)
        {
            v.chokeGain *= (float) std::exp (-1.0 / (0.012 * sr_));
            out *= v.chokeGain;
            if (v.chokeGain < 1.0e-3f)
                v.active = false;
        }
        if (t > length)
            v.active = false;
        return out;
    }

    std::array<Voice, numDrums> voices_ {};
    double sr_ = 44100.0;
    int program_ = 0;
    juce::AudioParameterFloat *level_ = nullptr, *tune_ = nullptr, *decay_ = nullptr, *drive_ = nullptr, *tone_ = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseDrumsProcessor)
};

} // namespace pd::drums
