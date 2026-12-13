#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>

namespace pd
{

/** 마이크·오디오 인터페이스 입력을 WAV 파일로 받아 적는다.
    재생 엔진과는 따로 여는 입력 전용 장치에 붙인다 (재생 쪽 장치를 다시 열지 않아도 되게).
    오디오 스레드에서는 버퍼에만 넣고, 파일 쓰기는 뒤쪽 스레드가 한다. */
class AudioRecorder final : public juce::AudioIODeviceCallback
{
public:
    AudioRecorder() { thread_.startThread(); }
    ~AudioRecorder() override { stop(); thread_.stopThread (2000); }

    /** 파일을 정해 둔다. 실제 쓰기는 장치가 시작될 때(표본화 주파수를 알 때) 연다. */
    void prepare (const juce::File& file, int maxChannels = 2)
    {
        stop();
        file_ = file;
        maxChannels_ = juce::jlimit (1, 2, maxChannels);
        samples_ = 0;
        peak_ = 0.0f;
        firstBlockMs_ = 0.0;
        gateOpen_ = true;
        error_.clear();
    }

    /** 다 쓰고 닫는다. 받아 적은 표본 수를 돌려준다. */
    juce::int64 stop()
    {
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
        {
            const juce::SpinLock::ScopedLockType sl (lock_);
            old = std::move (writer_);
        }
        old.reset(); // 남은 것을 다 쓰고 닫는다
        return samples_.load();
    }

    /** 닫아 두면 들어오는 입력을 버린다 (카운트인 동안). 열리는 순간부터 받아 적는다. */
    void setGate (bool open) { gateOpen_ = open; }
    bool gateOpen() const { return gateOpen_.load(); }
    bool isOpen() const { return writer_ != nullptr; }
    juce::File file() const { return file_; }
    double sampleRate() const { return sampleRate_; }
    juce::int64 samplesWritten() const { return samples_.load(); }
    /** 첫 입력이 들어온 시각 (Time::getMillisecondCounterHiRes, 0 = 아직). 재생 위치와 맞출 때 쓴다. */
    double firstBlockMs() const { return firstBlockMs_.load(); }
    /** 최근 입력 크기 0..1 (읽으면 조금씩 내려간다): 녹음 중 레벨 표시용. */
    float level()
    {
        const auto p = peak_.load();
        peak_ = p * 0.85f;
        return p;
    }
    juce::String error() const { return error_; }

    //==========================================================================
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override
    {
        open (device != nullptr ? device->getCurrentSampleRate() : 44100.0,
              device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 1);
    }

    void audioDeviceStopped() override {}

    void audioDeviceIOCallbackWithContext (const float* const* input, int numInputs, float* const* output, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOutputs; ++c)
            if (output[c] != nullptr)
                juce::FloatVectorOperations::clear (output[c], numSamples);

        const juce::SpinLock::ScopedTryLockType sl (lock_);
        if (! sl.isLocked() || writer_ == nullptr || numInputs <= 0 || input[0] == nullptr || ! gateOpen_.load())
            return;

        if (firstBlockMs_.load() <= 0.0)
            firstBlockMs_ = juce::Time::getMillisecondCounterHiRes();

        // 모노 입력이면 그대로, 스테레오면 두 채널 (없는 채널은 첫 채널로 채운다)
        const float* chans[2] = { input[0], numInputs > 1 && input[1] != nullptr ? input[1] : input[0] };
        writer_->write (chans, numSamples);
        samples_ += numSamples;

        float p = peak_.load();
        for (int c = 0; c < channels_; ++c)
        {
            const auto r = juce::FloatVectorOperations::findMinAndMax (chans[c], numSamples);
            p = juce::jmax (p, -r.getStart(), r.getEnd());
        }
        peak_ = juce::jmin (1.0f, p);
    }

    /** 장치 없이 쓰기를 연다 (시험, 또는 장치가 이미 돌고 있을 때). */
    bool open (double sampleRate, int inputChannels)
    {
        stop();
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
        channels_ = juce::jlimit (1, maxChannels_, inputChannels);
        file_.deleteFile();
        file_.getParentDirectory().createDirectory();

        std::unique_ptr<juce::OutputStream> stream = file_.createOutputStream();
        if (stream == nullptr)
        {
            error_ = "cannot create " + file_.getFullPathName();
            return false;
        }
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate_)
                                                       .withNumChannels (channels_).withBitsPerSample (24));
        if (writer == nullptr)
        {
            error_ = "cannot write WAV";
            return false;
        }
        auto threaded = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), thread_, 1 << 18); // 저장소가 잠깐 멈칫해도(5초쯤) 소리를 잃지 않게
        const juce::SpinLock::ScopedLockType sl (lock_);
        writer_ = std::move (threaded);
        return true;
    }

private:
    juce::TimeSliceThread thread_ { "Pulse audio recorder" };
    juce::SpinLock lock_;
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer_;
    juce::File file_;
    juce::String error_;
    double sampleRate_ = 44100.0;
    int channels_ = 1, maxChannels_ = 2;
    std::atomic<juce::int64> samples_ { 0 };
    std::atomic<float> peak_ { 0.0f };
    std::atomic<double> firstBlockMs_ { 0.0 };
    std::atomic<bool> gateOpen_ { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioRecorder)
};

} // namespace pd
