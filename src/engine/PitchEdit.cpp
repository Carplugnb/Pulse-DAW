#include "Session.h"
#include "PerfLog.h"

namespace pd
{

// 음높이 편집: 단선율 녹음에서 음을 찾고, 음 구간만 음높이를 바꿔(길이 그대로, Signalsmith Stretch) 새 파일로 쓴다.
// 구간 앞뒤는 20ms 크로스페이드로 원래 소리와 잇는다. 리전은 새 파일을 쓰고, 원래 파일은 그대로 남는다.

std::vector<pitch::Note> Session::pitchNotes (te::AudioClipBase& clip)
{
    const auto file = clip.getAudioFile().getFile();
    const auto key = file.getFullPathName() + ":" + juce::String (file.getLastModificationTime().toMilliseconds());
    if (auto it = pitchCache_.find (key); it != pitchCache_.end())
        return it->second;
    std::unique_ptr<juce::AudioFormatReader> reader (engine_.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
    auto notes = reader != nullptr ? pitch::detectNotes (*reader) : std::vector<pitch::Note>();
    pitchCache_[key] = notes;
    return notes;
}

namespace
{
/** buffer 의 [from, to) 구간을 semitones 만큼 (길이 그대로) 바꾼 소리. 지연은 0 반음으로 같이 돌려 맞춘다. */
juce::AudioBuffer<float> shiftedSegment (const juce::AudioBuffer<float>& source, int from, int to, double rate, float semitones)
{
    const auto channels = source.getNumChannels();
    const auto length = to - from;
    juce::AudioBuffer<float> out (channels, length);
    out.clear();

    const auto mode = te::TimeStretcher::checkModeIsAvailable (te::TimeStretcher::signalsmithDefault);
    te::TimeStretcher stretch;
    stretch.initialise (rate, 512, channels, mode, {}, false);
    if (! stretch.isInitialised() || ! stretch.setSpeedAndPitch (1.0f, semitones))
        return out;
    const auto latency = juce::jmax (0, stretch.getLatencySamples());

    // 입력: 구간 앞의 지연만큼도 같이 넣어 출력이 구간 처음에 맞게 (앞은 원래 소리라 자연스럽다)
    const auto inStart = juce::jmax (0, from - latency);
    const auto lead = from - inStart;
    const auto inEnd = juce::jmin (source.getNumSamples(), to + latency + 2048);
    juce::AudioBuffer<float> collected (channels, (inEnd - inStart) + 4 * 4096);
    collected.clear();
    int written = 0, readPos = inStart;
    juce::AudioBuffer<float> block (channels, 4096);
    std::vector<const float*> ins ((size_t) channels);
    std::vector<float*> outs ((size_t) channels);
    const auto pull = [&] (int got)
    {
        got = juce::jmin (got, collected.getNumSamples() - written);
        for (int ch = 0; ch < channels; ++ch)
            collected.copyFrom (ch, written, block, ch, 0, got);
        written += got;
    };
    while (readPos < inEnd && written < collected.getNumSamples() - 4096)
    {
        const auto need = juce::jmin (stretch.getFramesNeeded(), inEnd - readPos);
        if (need <= 0)
            break;
        for (int ch = 0; ch < channels; ++ch)
        {
            ins[(size_t) ch] = source.getReadPointer (ch, readPos);
            outs[(size_t) ch] = block.getWritePointer (ch);
        }
        pull (stretch.processData (ins.data(), need, outs.data()));
        readPos += need;
    }
    for (int guard = 0; guard < 64 && written < collected.getNumSamples() - 4096; ++guard)
    {
        for (int ch = 0; ch < channels; ++ch)
            outs[(size_t) ch] = block.getWritePointer (ch);
        const auto got = stretch.flush (outs.data());
        if (got <= 0)
            break;
        pull (got);
    }
    // 출력의 lead + latency 자리가 구간 처음
    const auto offset = lead + latency;
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < length; ++i)
            if (offset + i < written)
                out.setSample (ch, i, collected.getSample (ch, offset + i));
    return out;
}
} // namespace

bool Session::shiftPitchNotes (te::AudioClipBase& clip, const std::vector<std::pair<pitch::Note, float>>& shifts)
{
    PD_PERF ("session.shiftPitchNotes");
    const auto file = clip.getAudioFile().getFile();
    std::unique_ptr<juce::AudioFormatReader> reader (engine_.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
        return false;
    const auto rate = reader->sampleRate;
    const auto total = (int) reader->lengthInSamples;
    const auto channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> original (channels, total);
    reader->read (&original, 0, total, 0, true, channels > 1);
    reader.reset();

    juce::AudioBuffer<float> result;
    result.makeCopyOf (original);
    const auto fade = (int) (rate * 0.02);
    int changed = 0;
    for (const auto& [note, semis] : shifts)
    {
        if (std::abs (semis) < 0.005f)
            continue;
        const auto a = juce::jlimit (0, total, (int) (note.start * rate));
        const auto b = juce::jlimit (0, total, (int) (note.end * rate));
        if (b - a < fade)
            continue;
        // 앞뒤 크로스페이드 자리까지 바꾼 소리를 만든다
        const auto from = juce::jmax (0, a - fade), to = juce::jmin (total, b + fade);
        const auto shifted = shiftedSegment (original, from, to, rate, semis);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = from; i < to; ++i)
            {
                float w = 1.0f;
                if (i < a)
                    w = (float) (i - from) / (float) juce::jmax (1, a - from);
                else if (i >= b)
                    w = 1.0f - (float) (i - b) / (float) juce::jmax (1, to - b);
                // 같은 힘 크로스페이드
                const auto gNew = std::sin (w * juce::MathConstants<float>::halfPi), gOld = std::cos (w * juce::MathConstants<float>::halfPi);
                result.setSample (ch, i, result.getSample (ch, i) * gOld + shifted.getSample (ch, i - from) * gNew);
            }
        ++changed;
    }
    if (changed == 0)
        return false;

    // 새 파일 (원래 이름 + -pitch)
    const auto folder = audioFolder();
    folder.createDirectory();
    const auto base = file.getFileNameWithoutExtension().upToLastOccurrenceOf ("-pitch", false, false);
    const auto target = folder.getNonexistentChildFile ((base.isNotEmpty() ? base : file.getFileNameWithoutExtension()) + "-pitch", ".wav", false);
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (target);
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (result, 0, total))
        {
            writer.reset();
            target.deleteFile();
            return false;
        }
    }

    batch ("Pitch edit", [&]
    {
        clip.getSourceFileReference().setToFile (target, te::SourceFileReference::PathStyle::chooseBest, false);
    });
    return true;
}

int Session::correctPitch (te::AudioClipBase& clip, float strength)
{
    std::vector<std::pair<pitch::Note, float>> shifts;
    for (const auto& n : pitchNotes (clip))
        if (std::abs (n.cents()) > 6.0f)
            shifts.push_back ({ n, -n.cents() / 100.0f * juce::jlimit (0.0f, 1.0f, strength) });
    if (shifts.empty() || ! shiftPitchNotes (clip, shifts))
        return 0;
    return (int) shifts.size();
}

} // namespace pd
