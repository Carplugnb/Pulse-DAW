#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../../../third_party/fat1/retuner.h"
#include <memory>
#include <vector>

namespace pd::tune
{

/** Pulse Tune: 음정 보정. x42 Fat1 (Robin Gareus) 의 Retuner — 원래 zita-AT1 (Fons Adriaensen), GPLv2+ — 를 옮겨 왔다.
    소리의 주기를 찾아 가장 가까운 허용 음(키 · 스케일)으로 끌어당긴다. 모노로 처리해 두 채널에 같이 내보낸다. */
class PulseTuneProcessor final : public juce::AudioProcessor
{
public:
    static juce::StringArray scaleNames()
    {
        return { juce::String::fromUTF8 ("반음 전부"), juce::String::fromUTF8 ("장조"), juce::String::fromUTF8 ("단조 (자연)"),
                 juce::String::fromUTF8 ("화성 단조"), juce::String::fromUTF8 ("장조 펜타토닉"), juce::String::fromUTF8 ("단조 펜타토닉"),
                 juce::String::fromUTF8 ("블루스") };
    }
    /** 스케일의 반음 (근음 0 기준) */
    static std::vector<int> scaleDegrees (int index)
    {
        switch (index)
        {
            case 1: return { 0, 2, 4, 5, 7, 9, 11 };
            case 2: return { 0, 2, 3, 5, 7, 8, 10 };
            case 3: return { 0, 2, 3, 5, 7, 8, 11 };
            case 4: return { 0, 2, 4, 7, 9 };
            case 5: return { 0, 3, 5, 7, 10 };
            case 6: return { 0, 3, 5, 6, 7, 10 };
            default: return { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
        }
    }
    /** 비트 i = 음 i (C = 0) 허용 */
    static int noteMask (int root, int scale)
    {
        int mask = 0;
        for (auto d : scaleDegrees (scale))
            mask |= 1 << ((root + d) % 12);
        return mask;
    }

    PulseTuneProcessor()
        : juce::AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                 .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        addParameter (root_ = new juce::AudioParameterChoice ({ "root", 1 }, "Key", juce::StringArray { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }, 0));
        addParameter (scale_ = new juce::AudioParameterChoice ({ "scale", 1 }, "Scale", scaleNames(), 0));
        addParameter (amount_ = new juce::AudioParameterFloat ({ "amount", 1 }, "Amount", 0.0f, 1.0f, 1.0f));
        addParameter (speed_ = new juce::AudioParameterFloat ({ "speed", 1 }, "Response", juce::NormalisableRange<float> (0.02f, 0.5f, 0.0f, 0.5f), 0.1f));
        addParameter (bias_ = new juce::AudioParameterFloat ({ "bias", 1 }, "Hold note", 0.0f, 1.0f, 0.5f));
        addParameter (offset_ = new juce::AudioParameterFloat ({ "offset", 1 }, "Offset", -2.0f, 2.0f, 0.0f));
        addParameter (reference_ = new juce::AudioParameterFloat ({ "reference", 1 }, "A4", 400.0f, 480.0f, 440.0f));
        addParameter (fast_ = new juce::AudioParameterBool ({ "fast", 1 }, "Low latency", false));
    }

    const juce::String getName() const override { return "Pulse Tune"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono()) && (in == out || in == juce::AudioChannelSet::mono());
    }

    void prepareToPlay (double sampleRate, int blockSize) override
    {
        rate_ = juce::roundToInt (sampleRate);
        retuner_ = std::make_unique<LV2AT::Retuner> (rate_);
        mono_.assign ((size_t) juce::jmax (1, blockSize), 0.0f);
        out_.assign ((size_t) juce::jmax (1, blockSize), 0.0f);
        lastFast_ = -1;
        updateLatency();
    }
    void releaseResources() override { retuner_.reset(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        const auto n = buffer.getNumSamples();
        if (retuner_ == nullptr || n == 0)
            return;
        if ((int) mono_.size() < n)
            return; // 준비한 크기보다 큰 블록은 오지 않는다 (호스트 약속)

        retuner_->set_fastmode (fast_->get() ? 1.0f : 0.0f);
        if ((int) fast_->get() != lastFast_)
            updateLatency();
        retuner_->set_refpitch (reference_->get());
        retuner_->set_notebias (bias_->get());
        retuner_->set_corrfilt (speed_->get());
        retuner_->set_corrgain (amount_->get());
        retuner_->set_corroffs (offset_->get());
        retuner_->set_notemask (noteMask (root_->getIndex(), scale_->getIndex()));

        const auto inputs = getTotalNumInputChannels();
        std::fill (mono_.begin(), mono_.begin() + n, 0.0f);
        for (int ch = 0; ch < juce::jmin (2, inputs); ++ch)
            juce::FloatVectorOperations::addWithMultiply (mono_.data(), buffer.getReadPointer (ch), inputs > 1 ? 0.5f : 1.0f, n);
        retuner_->process (n, mono_.data(), out_.data());
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            buffer.copyFrom (ch, 0, out_.data(), n);

        // 화면 · 시험용: 지금 보정하는 음과 어긋난 정도
        if (const auto set = retuner_->get_noteset(); set != 0)
            for (int i = 0; i < 12; ++i)
                if (set & (1 << i))
                    lastNote_ = i;
        lastError_ = retuner_->get_error();
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("PulseTune");
        xml.setAttribute ("root", root_->getIndex());
        xml.setAttribute ("scale", scale_->getIndex());
        for (auto* p : { amount_, speed_, bias_, offset_, reference_ })
            xml.setAttribute (p->getParameterID(), (double) p->get());
        xml.setAttribute ("fast", fast_->get());
        copyXmlToBinary (xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName ("PulseTune"))
        {
            *root_ = juce::jlimit (0, 11, xml->getIntAttribute ("root", 0));
            *scale_ = juce::jlimit (0, scaleNames().size() - 1, xml->getIntAttribute ("scale", 0));
            for (auto* p : { amount_, speed_, bias_, offset_, reference_ })
                *p = (float) xml->getDoubleAttribute (p->getParameterID(), (double) p->get());
            *fast_ = xml->getBoolAttribute ("fast", false);
        }
    }

    /** 시험용 */
    void setKey (int root, int scale) { *root_ = root; *scale_ = scale; }
    int lastNote() const { return lastNote_; }
    float lastError() const { return lastError_; }

private:
    void updateLatency()
    {
        lastFast_ = fast_->get() ? 1 : 0;
        int latency = rate_ < 64000 ? 1024 : rate_ < 128000 ? 2048 : 4096;
        if (lastFast_)
            latency /= 8;
        if (retuner_ != nullptr && retuner_->upsample())
            latency += 32;
        setLatencySamples (latency);
    }

    juce::AudioParameterChoice *root_ = nullptr, *scale_ = nullptr;
    juce::AudioParameterFloat *amount_ = nullptr, *speed_ = nullptr, *bias_ = nullptr, *offset_ = nullptr, *reference_ = nullptr;
    juce::AudioParameterBool* fast_ = nullptr;
    std::unique_ptr<LV2AT::Retuner> retuner_;
    std::vector<float> mono_, out_;
    int rate_ = 48000, lastFast_ = -1, lastNote_ = -1;
    float lastError_ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseTuneProcessor)
};

} // namespace pd::tune
