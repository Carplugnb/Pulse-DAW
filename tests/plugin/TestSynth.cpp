/*  PDTestSynth: 플러그인 브리지를 검사하려고 만든 아주 작은 VST3 신스.

    - 파라미터 2개 (Gain, Wave), 프로그램 3개, 상태 저장, 기본 편집 화면
    - 노트마다 사인파(또는 사각파)를 낸다. 소리 크기는 Gain × 벨로시티.
    PocketDAW 자체 테스트(--selftest)가 리눅스용을 쓰고, Windows용은 Wine 브리지 검사에 쓴다. */

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#if JUCE_WINDOWS
 #include <juce_gui_extra/juce_gui_extra.h>
 #include "GpuPanel.h"
 #include "GlPanel.h"

/** Windows 편집 화면: 위는 Direct2D 창에 바로 그리는 칸 (기기 GPU 길, GpuPanel.cpp), 가운데는 JUCE 기본 화면, 아래는 OpenGL 칸 (GlPanel.cpp). */
class TestSynthEditor final : public juce::AudioProcessorEditor
{
public:
    explicit TestSynthEditor (juce::AudioProcessor& p) : AudioProcessorEditor (p), generic (p)
    {
        addAndMakeVisible (gpu);
        gpu.setHWND (pdCreateGpuPanel());
        addAndMakeVisible (generic);
        addAndMakeVisible (gl);
        gl.setHWND (pdCreateGlPanel());
        setSize (generic.getWidth(), gpuHeight + generic.getHeight() + glHeight);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        gpu.setBounds (r.removeFromTop (gpuHeight));
        gl.setBounds (r.removeFromBottom (glHeight));
        generic.setBounds (r);
    }

private:
    static constexpr int gpuHeight = 160, glHeight = 70;
    juce::HWNDComponent gpu, gl;
    juce::GenericAudioProcessorEditor generic;
};
#endif

class TestSynth final : public juce::AudioProcessor
{
public:
    TestSynth() : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        addParameter (gain = new juce::AudioParameterFloat (juce::ParameterID { "gain", 1 }, "Gain", 0.0f, 1.0f, 0.5f));
        addParameter (wave = new juce::AudioParameterChoice (juce::ParameterID { "wave", 1 }, "Wave", juce::StringArray { "Sine", "Square" }, 0));
    }

    const juce::String getName() const override { return "PDTestSynth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override
    {
       #if JUCE_WINDOWS
        return new TestSynthEditor (*this);
       #else
        return new juce::GenericAudioProcessorEditor (*this);
       #endif
    }

    int getNumPrograms() override { return 3; }
    int getCurrentProgram() override { return program; }
    const juce::String getProgramName (int i) override { return juce::StringArray { "Init", "Soft", "Loud" }[i]; }
    void changeProgramName (int, const juce::String&) override {}
    void setCurrentProgram (int i) override
    {
        program = juce::jlimit (0, 2, i);
        gain->setValueNotifyingHost (std::array<float, 3> { 0.5f, 0.2f, 0.9f }[(size_t) program]);
        updateHostDisplay (ChangeDetails().withProgramChanged (true));
    }

    void prepareToPlay (double sr, int) override
    {
        sampleRate = sr;
        phase = 0.0;
        note = -1;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        buffer.clear();
        int pos = 0;
        for (const auto meta : midi)
        {
            render (buffer, pos, meta.samplePosition);
            pos = meta.samplePosition;
            const auto m = meta.getMessage();
            if (m.isNoteOn())
            {
                note = m.getNoteNumber();
                velocity = m.getFloatVelocity();
            }
            else if (m.isNoteOff() && m.getNoteNumber() == note)
                note = -1;
        }
        render (buffer, pos, buffer.getNumSamples());
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("PDTestSynth");
        xml.setAttribute ("gain", (double) gain->get());
        xml.setAttribute ("wave", wave->getIndex());
        xml.setAttribute ("program", program);
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
        {
            *gain = (float) xml->getDoubleAttribute ("gain", 0.5);
            *wave = xml->getIntAttribute ("wave", 0);
            program = xml->getIntAttribute ("program", 0);
        }
    }

private:
    void render (juce::AudioBuffer<float>& buffer, int from, int to)
    {
        if (note < 0 || to <= from)
            return;

        const auto freq = juce::MidiMessage::getMidiNoteInHertz (note);
        const auto amp = gain->get() * velocity * 0.5f;
        const auto square = wave->getIndex() == 1;
        for (int i = from; i < to; ++i)
        {
            const auto s = (float) std::sin (phase);
            const auto v = amp * (square ? (s >= 0.0f ? 1.0f : -1.0f) : s);
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.setSample (c, i, v);
            phase += juce::MathConstants<double>::twoPi * freq / sampleRate;
            if (phase > juce::MathConstants<double>::twoPi)
                phase -= juce::MathConstants<double>::twoPi;
        }
    }

    juce::AudioParameterFloat* gain = nullptr;
    juce::AudioParameterChoice* wave = nullptr;
    int program = 0, note = -1;
    float velocity = 0.0f;
    double sampleRate = 44100.0, phase = 0.0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestSynth(); }
