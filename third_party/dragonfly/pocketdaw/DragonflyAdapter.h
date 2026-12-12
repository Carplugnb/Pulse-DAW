#pragma once
// PocketDAW: Dragonfly Reverb의 DSP(DPF 없이)를 JUCE AudioProcessor로 감싼다. 화면은 앱의 파라미터 보기를 쓴다.

#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <memory>
#include <vector>

namespace pocketdaw_dragonfly
{

struct ParamDef
{
    const char* name;
    const char* symbol;
    float min, max;
    const char* unit;
    juce::StringArray choices = {}; // 고르는 값이면 이름들 (값은 0, 1, 2…)
};

struct Program
{
    juce::String name;
    std::vector<float> values;
};

/** DSP: setParameterValue (index, value), run (inputs, outputs, frames), sampleRateChanged, mute 가 있는 Dragonfly DSP. */
template <typename DSP>
class Processor : public juce::AudioProcessor
{
public:
    Processor (const juce::String& name, std::vector<ParamDef> defs, std::vector<Program> programs, int defaultProgram)
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo())
                                           .withOutput ("Output", juce::AudioChannelSet::stereo())),
          name_ (name), programs_ (std::move (programs))
    {
        for (size_t i = 0; i < defs.size(); ++i)
        {
            const auto& d = defs[i];
            const auto id = juce::ParameterID (d.symbol, 1);
            if (! d.choices.isEmpty())
                params_.push_back (new juce::AudioParameterChoice (id, d.name, d.choices, 0));
            else
                params_.push_back (new juce::AudioParameterFloat (id, d.name, juce::NormalisableRange<float> (d.min, d.max), d.min,
                                                                  juce::AudioParameterFloatAttributes().withLabel (d.unit)));
            addParameter (params_.back());
        }
        dsp_ = std::make_unique<DSP> (48000.0);
        if (juce::isPositiveAndBelow (defaultProgram, (int) programs_.size()))
            setCurrentProgram (defaultProgram);
    }

    const juce::String getName() const override { return name_; }
    void prepareToPlay (double sampleRate, int blockSize) override
    {
        dsp_->sampleRateChanged (sampleRate);
        temp_.setSize (2, juce::jmax (1, blockSize));
        pushParameters();
        dsp_->mute();
    }
    void releaseResources() override {}
    void reset() override { dsp_->mute(); }
    double getTailLengthSeconds() const override { return 10.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            && (l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainInputChannelSet() == juce::AudioChannelSet::mono());
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (buffer.getNumChannels() == 0 || n == 0)
            return;
        if (temp_.getNumSamples() < n)
            temp_.setSize (2, n, false, false, true);

        // 입력을 따로 둔다 (DSP가 같은 버퍼에 쓰므로), 모노면 두 쪽에 같은 소리
        temp_.copyFrom (0, 0, buffer, 0, 0, n);
        temp_.copyFrom (1, 0, buffer, juce::jmin (1, buffer.getNumChannels() - 1), 0, n);
        pushParameters();

        const float* in[2] = { temp_.getReadPointer (0), temp_.getReadPointer (1) };
        if (buffer.getNumChannels() >= 2)
        {
            float* out[2] = { buffer.getWritePointer (0), buffer.getWritePointer (1) };
            dsp_->run (in, out, (uint32_t) n);
        }
        else
        {
            juce::AudioBuffer<float> stereo (2, n);
            float* out[2] = { stereo.getWritePointer (0), stereo.getWritePointer (1) };
            dsp_->run (in, out, (uint32_t) n);
            buffer.copyFrom (0, 0, stereo, 0, 0, n);
            buffer.addFrom (0, 0, stereo, 1, 0, n);
            buffer.applyGain (0, 0, n, 0.5f);
        }
    }

    int getNumPrograms() override { return juce::jmax (1, (int) programs_.size()); }
    int getCurrentProgram() override { return current_; }
    void setCurrentProgram (int index) override
    {
        if (! juce::isPositiveAndBelow (index, (int) programs_.size()))
            return;
        current_ = index;
        const auto& values = programs_[(size_t) index].values;
        for (size_t i = 0; i < params_.size() && i < values.size(); ++i)
            params_[i]->setValueNotifyingHost (params_[i]->convertTo0to1 (values[i]));
    }
    const juce::String getProgramName (int index) override
    {
        return juce::isPositiveAndBelow (index, (int) programs_.size()) ? programs_[(size_t) index].name : juce::String ("Default");
    }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("DRAGONFLY");
        xml.setAttribute ("program", current_);
        for (auto* p : params_)
            xml.setAttribute (p->paramID, valueOf (*p));
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
        {
            current_ = xml->getIntAttribute ("program", current_);
            for (auto* p : params_)
                if (xml->hasAttribute (p->paramID))
                    p->setValueNotifyingHost (p->convertTo0to1 ((float) xml->getDoubleAttribute (p->paramID)));
        }
    }

private:
    static float valueOf (juce::RangedAudioParameter& p) { return p.convertFrom0to1 (p.getValue()); }

    void pushParameters()
    {
        for (size_t i = 0; i < params_.size(); ++i)
            dsp_->setParameterValue ((uint32_t) i, valueOf (*params_[i]));
    }

    juce::String name_;
    std::vector<Program> programs_;
    std::vector<juce::RangedAudioParameter*> params_;
    std::unique_ptr<DSP> dsp_;
    juce::AudioBuffer<float> temp_;
    int current_ = 0;
};

} // namespace pocketdaw_dragonfly
