#include "AudioDecode.h"
#include "PhoneMedia.h"

namespace pd::audiofiles
{

bool looksLikeAudio (const juce::String& fileName)
{
    static const juce::StringArray known { ".wav", ".wave", ".bwf", ".aif", ".aiff", ".aifc", ".flac", ".ogg", ".oga", ".mp3" };
    const auto dot = fileName.lastIndexOfChar ('.');
    return (dot >= 0 && known.contains (fileName.substring (dot).toLowerCase())) || (phonemedia::available() && phonemedia::looksLikeMedia (fileName));
}

juce::String supportedFormats()
{
    return phonemedia::available() ? juce::String::fromUTF8 ("WAV · AIFF · MP3 · FLAC · OGG · M4A · 동영상") : juce::String::fromUTF8 ("WAV · AIFF · MP3 · FLAC · OGG");
}

juce::File playable (const juce::File& source, const juce::File& folder, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    // 이름에 확장자가 없을 수도 있어서(안드로이드 content://) 내용을 보고 형식을 찾는다
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (std::make_unique<juce::FileInputStream> (source)));
    const auto readable = reader != nullptr && reader->lengthInSamples > 0 && reader->numChannels > 0;
    const auto ext = source.getFileExtension().toLowerCase();
    if (readable && (ext == ".wav" || ext == ".aif" || ext == ".aiff"))
        return source;

    const auto wav = folder.getNonexistentChildFile (source.getFileNameWithoutExtension(), ".wav", false);
    if (! readable)
    {
        // JUCE 가 모르는 형식: 휴대폰 녹음(m4a) · 동영상은 기기에 든 코덱으로
        if (phonemedia::available() && phonemedia::decodeToWav (source, wav, error))
            return wav;
        wav.deleteFile();
        if (error.isEmpty())
            error = juce::String::fromUTF8 ("읽을 수 없는 오디오 형식이에요 (") + supportedFormats() + juce::String::fromUTF8 (" 파일을 쓸 수 있어요).");
        return {};
    }

    auto done = false;
    {
        auto file = std::make_unique<juce::FileOutputStream> (wav);
        const auto opened = file->openedOk();
        std::unique_ptr<juce::OutputStream> stream = std::move (file);
        // 성공하면 쓰는 쪽이 스트림을 가져간다
        const auto writer = opened ? juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (reader->sampleRate)
                                                                                         .withNumChannels ((int) juce::jmin (2u, reader->numChannels)).withBitsPerSample (24))
                                   : nullptr;
        done = writer != nullptr && writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples);
    }
    if (! done)
    {
        wav.deleteFile();
        error = juce::String::fromUTF8 ("오디오를 변환하지 못했어요. 저장 공간이 모자라지 않은지 봐 주세요.");
        return {};
    }
    return wav;
}

} // namespace pd::audiofiles
