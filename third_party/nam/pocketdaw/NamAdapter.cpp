// PocketDAW: Neural Amp Modeler 코어(MIT, Steven Atkinson)를 arm64에서 바로 도는 내장 이펙트로.
// - .nam 모델(앰프 캡처)과 캐비닛 IR(.wav)을 프리셋처럼 불러온다 (앱 프리셋 폴더 Presets/NAM Amp).
// - 모델 읽기는 메시지 스레드에서, 바꿔 끼우기는 오디오 스레드를 막지 않게 (try-lock).
// - 지연 0: NAM도, IR(JUCE Convolution, 0 지연 모드)도 블록을 더 쌓지 않는다.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "NAM/dsp.h"
#include "NAM/get_dsp.h"
#include "../../../src/plugins/BlockLock.h"

namespace pocketdaw_nam
{
namespace
{
    class Processor : public juce::AudioProcessor
    {
    public:
        Processor()
            : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo())
                                               .withOutput ("Output", juce::AudioChannelSet::stereo()))
        {
            addParameter (input_ = new juce::AudioParameterFloat (juce::ParameterID ("input", 1), "Input", -24.0f, 24.0f, 0.0f));
            addParameter (output_ = new juce::AudioParameterFloat (juce::ParameterID ("output", 1), "Output", -36.0f, 12.0f, 0.0f));
            addParameter (gate_ = new juce::AudioParameterFloat (juce::ParameterID ("gate", 1), "Noise Gate", -100.0f, -20.0f, -80.0f));
            addParameter (cab_ = new juce::AudioParameterBool (juce::ParameterID ("cab", 1), "Cabinet IR", true));
        }

        const juce::String getName() const override { return "NAM Amp"; }

        /** .nam 또는 .wav(IR)를 불러온다. 메시지 스레드에서.
            내용을 통째로 상태에 넣어 두므로, 프로젝트를 다른 기기로 옮겨도(드라이브 백업 등) 소리가 같다. */
        bool loadFile (const juce::File& f, juce::String& error)
        {
            juce::MemoryBlock data;
            if (! f.loadFileAsData (data))
            {
                error = "NAM: could not read " + f.getFileName();
                return false;
            }
            const auto ext = f.getFileExtension().toLowerCase();
            if (ext == ".wav" || ext == ".aif" || ext == ".aiff")
                return loadIr (data, f.getFileName(), error);
            return loadModel (data.toString(), f.getFileNameWithoutExtension(), error);
        }

        bool loadModel (const juce::String& json, const juce::String& name, juce::String& error)
        {
            std::unique_ptr<nam::DSP> model;
            try
            {
                model = nam::get_dsp (nlohmann::json::parse (json.toStdString()));
            }
            catch (const std::exception& e)
            {
                error = juce::String ("NAM: ") + e.what();
                return false;
            }
            if (model == nullptr)
            {
                error = "NAM: could not read the model";
                return false;
            }
            if (sampleRate_ > 0.0)
                model->ResetAndPrewarm (sampleRate_, maxBlock_);

            // 모델이 알려 준 음량으로 맞춘다 (모델마다 크기가 달라서)
            loudnessGain_ = model->HasLoudness() ? juce::Decibels::decibelsToGain ((float) (-18.0 - model->GetLoudness())) : 1.0f;
            expectedRate_ = model->GetExpectedSampleRate();
            {
                const juce::SpinLock::ScopedLockType sl (swapLock_);
                std::swap (model_, model);
            }
            modelJson_ = json;
            modelName_ = name;
            return true; // 옛 모델은 여기(메시지 스레드)에서 지워진다
        }

        bool loadIr (const juce::MemoryBlock& wav, const juce::String& name, juce::String& error)
        {
            if (wav.getSize() == 0)
            {
                error = "NAM: empty IR";
                return false;
            }
            convolution_.loadImpulseResponse (wav.getData(), wav.getSize(), juce::dsp::Convolution::Stereo::no,
                                              juce::dsp::Convolution::Trim::yes, 0, juce::dsp::Convolution::Normalise::yes);
            irData_ = wav;
            irName_ = name;
            hasIr_ = true;
            return true;
        }

        /** 모델이 학습된 샘플레이트와 지금이 다르면 음색이 달라진다 (보통 48 kHz). */
        bool rateMismatch() const { return model_ != nullptr && expectedRate_ > 0.0 && sampleRate_ > 0.0 && std::abs (expectedRate_ - sampleRate_) > 1.0; }

        juce::String modelName() const { return modelName_; }
        bool hasModel() const { return model_ != nullptr; }

        void prepareToPlay (double sampleRate, int blockSize) override
        {
            sampleRate_ = sampleRate;
            maxBlock_ = juce::jmax (1, blockSize);
            mono_.setSize (1, maxBlock_);
            namOut_.setSize (1, maxBlock_);
            {
                const juce::SpinLock::ScopedLockType sl (swapLock_);
                if (model_ != nullptr)
                    model_->ResetAndPrewarm (sampleRate, maxBlock_);
            }
            convolution_.prepare ({ sampleRate, (juce::uint32) maxBlock_, 1 });
            gateGain_ = 1.0f;
        }

        void releaseResources() override {}
        double getTailLengthSeconds() const override { return hasIr_ ? 0.5 : 0.0; }
        bool acceptsMidi() const override { return false; }
        bool producesMidi() const override { return false; }
        bool hasEditor() const override { return false; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return modelName_; }
        void changeProgramName (int, const juce::String&) override {}

        bool isBusesLayoutSupported (const BusesLayout& l) const override
        {
            const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
            return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
                && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
        }

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
        {
            const juce::ScopedNoDenormals noDenormals;
            const auto n = buffer.getNumSamples();
            if (n == 0 || buffer.getNumChannels() == 0)
                return;
            if (mono_.getNumSamples() < n)
                mono_.setSize (1, n, false, false, true); // 큰 블록이 오면 (오프라인 렌더)

            // 기타는 모노: 왼쪽(첫 입력)을 쓴다
            auto* x = mono_.getWritePointer (0);
            juce::FloatVectorOperations::copyWithMultiply (x, buffer.getReadPointer (0), juce::Decibels::decibelsToGain (input_->get()), n);

            // 간단한 노이즈 게이트 (입력 기준, 앰프 앞에서): 하이게인 잡음 줄이기
            const auto threshold = juce::Decibels::decibelsToGain (gate_->get());
            const auto level = buffer.getMagnitude (0, 0, n);
            const auto target = level > threshold ? 1.0f : 0.0f;
            const auto step = (target - gateGain_) / (float) n * (target > gateGain_ ? 1.0f : 0.05f);
            for (int i = 0; i < n; ++i)
            {
                gateGain_ = juce::jlimit (0.0f, 1.0f, gateGain_ + step);
                x[i] *= gateGain_;
            }

            {
                const pd::BlockLock lock (swapLock_, isNonRealtime());
                if (lock.held() && model_ != nullptr)
                {
                    if (namOut_.getNumSamples() < n)
                        namOut_.setSize (1, n, false, false, true);
                    float* in[1] = { x };
                    float* out[1] = { namOut_.getWritePointer (0) };
                    model_->process (in, out, n);
                    juce::FloatVectorOperations::copyWithMultiply (x, namOut_.getReadPointer (0), loudnessGain_, n);
                }
            }

            if (hasIr_ && cab_->get())
            {
                juce::dsp::AudioBlock<float> block (mono_.getArrayOfWritePointers(), 1, (size_t) n);
                convolution_.process (juce::dsp::ProcessContextReplacing<float> (block));
            }

            juce::FloatVectorOperations::multiply (x, juce::Decibels::decibelsToGain (output_->get()), n);
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.copyFrom (c, 0, mono_, 0, 0, n);
        }

        void getStateInformation (juce::MemoryBlock& dest) override
        {
            juce::XmlElement xml ("NAMAMP");
            for (auto* p : getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                    xml.setAttribute (r->paramID, r->getValue());
            if (modelJson_.isNotEmpty())
            {
                auto* m = xml.createNewChildElement ("MODEL");
                m->setAttribute ("name", modelName_);
                m->addTextElement (pack (modelJson_.toRawUTF8(), modelJson_.getNumBytesAsUTF8()));
            }
            if (hasIr_)
            {
                auto* ir = xml.createNewChildElement ("IR");
                ir->setAttribute ("name", irName_);
                ir->addTextElement (pack (irData_.getData(), irData_.getSize()));
            }
            copyXmlToBinary (xml, dest);
        }

        void setStateInformation (const void* data, int size) override
        {
            auto xml = getXmlFromBinary (data, size);
            if (xml == nullptr)
                return;
            for (auto* p : getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                    if (xml->hasAttribute (r->paramID))
                        r->setValueNotifyingHost ((float) xml->getDoubleAttribute (r->paramID));
            juce::String error;
            if (auto* m = xml->getChildByName ("MODEL"))
                loadModel (unpack (m->getAllSubText()).toString(), m->getStringAttribute ("name"), error);
            if (auto* ir = xml->getChildByName ("IR"))
                loadIr (unpack (ir->getAllSubText()), ir->getStringAttribute ("name"), error);
        }

    private:
        static juce::String pack (const void* data, size_t size)
        {
            juce::MemoryOutputStream out;
            {
                juce::GZIPCompressorOutputStream gz (out, 9);
                gz.write (data, size);
            }
            return out.getMemoryBlock().toBase64Encoding();
        }

        static juce::MemoryBlock unpack (const juce::String& text)
        {
            juce::MemoryBlock packed;
            if (! packed.fromBase64Encoding (text))
                return {};
            juce::MemoryInputStream in (packed, false);
            juce::GZIPDecompressorInputStream gz (in);
            juce::MemoryBlock result;
            gz.readIntoMemoryBlock (result);
            return result;
        }

        juce::AudioParameterFloat* input_ = nullptr;
        juce::AudioParameterFloat* output_ = nullptr;
        juce::AudioParameterFloat* gate_ = nullptr;
        juce::AudioParameterBool* cab_ = nullptr;
        std::unique_ptr<nam::DSP> model_;
        juce::SpinLock swapLock_;
        juce::dsp::Convolution convolution_ { juce::dsp::Convolution::Latency { 0 } };
        juce::AudioBuffer<float> mono_ { 1, 512 }, namOut_ { 1, 512 };
        juce::String modelJson_, modelName_, irName_;
        juce::MemoryBlock irData_;
        double expectedRate_ = 0.0;
        bool hasIr_ = false;
        double sampleRate_ = 0.0;
        int maxBlock_ = 512;
        float loudnessGain_ = 1.0f, gateGain_ = 1.0f;
    };
} // namespace

std::unique_ptr<juce::AudioProcessor> create() { return std::make_unique<Processor>(); }

bool loadPresetFile (juce::AudioProcessor& p, const juce::File& f, juce::String& error)
{
    return static_cast<Processor&> (p).loadFile (f, error);
}

} // namespace pocketdaw_nam
