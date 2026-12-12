// PocketDAW: Dragonfly 리버브 DSP 하나를 juce::AudioProcessor로 감싼다.
//
// 원본은 DPF 플러그인이라 DSP(DragonflyReverbDSP)만 가져오고, 파라미터·프리셋·상태 저장은 여기서 맡는다.
// 화면은 원본(DGL)을 쓰지 않고 앱의 파라미터 보기로 만진다.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>
#include <vector>

#include "../common/AbstractDSP.hpp"

namespace pocketdaw_dragonfly
{

struct ParamSpec
{
    juce::String id, name, unit;
    float min = 0.0f, max = 1.0f;
    juce::StringArray choices; // 비어 있지 않으면 고르기 파라미터 (값은 0, 1, 2 …)
};

struct PresetSpec
{
    juce::String name;
    std::vector<float> values; // 파라미터마다 하나, 원본 단위 그대로
};

struct Spec
{
    juce::String name;
    std::vector<ParamSpec> params;
    std::vector<PresetSpec> presets;
    int defaultPreset = 0;
    std::function<std::unique_ptr<AbstractDSP> (double sampleRate)> createDsp;
};

class Processor : public juce::AudioProcessor
{
public:
    explicit Processor (Spec s)
        : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                 .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          spec_ (std::move (s))
    {
        const auto& defaults = spec_.presets[(size_t) spec_.defaultPreset].values;

        for (size_t i = 0; i < spec_.params.size(); ++i)
        {
            const auto& p = spec_.params[i];
            const juce::ParameterID pid { p.id, 1 };

            if (! p.choices.isEmpty())
            {
                auto* c = new juce::AudioParameterChoice (pid, p.name, p.choices, juce::roundToInt (defaults[i]));
                params_.push_back (c);
                addParameter (c);
                continue;
            }

            juce::NormalisableRange<float> range (p.min, p.max);
            // 주파수처럼 넓은 범위는 손가락으로 고르기 쉽게 가운데를 기하 평균으로 둔다.
            if (p.unit == "Hz" && p.min > 0.0f && p.max / p.min >= 8.0f)
                range.setSkewForCentre (std::sqrt (p.min * p.max));

            auto* f = new juce::AudioParameterFloat (pid, p.name, range, defaults[i],
                                                     juce::AudioParameterFloatAttributes().withLabel (p.unit));
            params_.push_back (f);
            addParameter (f);
        }

        current_ = spec_.defaultPreset;
    }

    //==============================================================================
    const juce::String getName() const override { return spec_.name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
            && l.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
    }

    void prepareToPlay (double sampleRate, int blockSize) override
    {
        // DSP는 샘플레이트를 생성자에서 받으므로 새로 만든다 (오디오 스레드 밖).
        dsp_ = spec_.createDsp (sampleRate);
        scratch_.setSize (2, juce::jmax (1, blockSize), false, false, true);
    }

    void releaseResources() override {}

    void reset() override
    {
        if (dsp_ != nullptr)
            dsp_->mute();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int n = buffer.getNumSamples();
        if (dsp_ == nullptr || buffer.getNumChannels() < 2 || n <= 0)
            return;

        // 바뀐 값만 DSP가 다시 계산한다 (DSP 안에서 이전 값과 비교).
        for (size_t i = 0; i < params_.size(); ++i)
            dsp_->setParameterValue ((uint32_t) i, valueOf (i));

        // 원본 DSP는 입력과 출력이 다른 버퍼라고 가정하므로 입력을 옮겨 두고 돌린다.
        const int chunkMax = scratch_.getNumSamples();
        for (int offset = 0; offset < n; offset += chunkMax)
        {
            const int len = juce::jmin (chunkMax, n - offset);
            scratch_.copyFrom (0, 0, buffer, 0, offset, len);
            scratch_.copyFrom (1, 0, buffer, 1, offset, len);

            const float* in[2] = { scratch_.getReadPointer (0), scratch_.getReadPointer (1) };
            float* out[2] = { buffer.getWritePointer (0, offset), buffer.getWritePointer (1, offset) };
            dsp_->run (in, out, (uint32_t) len);
        }
    }

    //==============================================================================
    int getNumPrograms() override { return (int) spec_.presets.size(); }
    int getCurrentProgram() override { return current_; }
    const juce::String getProgramName (int i) override
    {
        return juce::isPositiveAndBelow (i, (int) spec_.presets.size()) ? spec_.presets[(size_t) i].name : juce::String();
    }
    void changeProgramName (int, const juce::String&) override {}

    void setCurrentProgram (int i) override
    {
        if (! juce::isPositiveAndBelow (i, (int) spec_.presets.size()))
            return;

        current_ = i;
        const auto& v = spec_.presets[(size_t) i].values;
        for (size_t p = 0; p < params_.size(); ++p)
            setValue (p, v[p]);
    }

    //==============================================================================
    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("DragonflyState");
        xml.setAttribute ("preset", current_);
        for (size_t i = 0; i < params_.size(); ++i)
            xml.setAttribute (spec_.params[i].id, (double) valueOf (i));

        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr || ! xml->hasTagName ("DragonflyState"))
            return;

        current_ = juce::jlimit (0, juce::jmax (0, (int) spec_.presets.size() - 1), xml->getIntAttribute ("preset", current_));
        for (size_t i = 0; i < params_.size(); ++i)
            if (xml->hasAttribute (spec_.params[i].id))
                setValue (i, (float) xml->getDoubleAttribute (spec_.params[i].id));
    }

    /** 원본 단위의 파라미터 값 (시험용). */
    float valueOf (size_t i) const
    {
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (params_[i]))
            return (float) c->getIndex();

        return static_cast<juce::AudioParameterFloat*> (params_[i])->get();
    }

private:
    void setValue (size_t i, float v)
    {
        auto* p = params_[i];
        float norm = 0.0f;
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p))
            norm = c->convertTo0to1 ((float) juce::roundToInt (v));
        else
            norm = static_cast<juce::AudioParameterFloat*> (p)->convertTo0to1 (v);

        p->setValueNotifyingHost (norm);
    }

    Spec spec_;
    std::vector<juce::RangedAudioParameter*> params_;
    std::unique_ptr<AbstractDSP> dsp_;
    juce::AudioBuffer<float> scratch_;
    int current_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};

} // namespace pocketdaw_dragonfly
