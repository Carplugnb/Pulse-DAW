#include "PhoneMedia.h"
#include <juce_audio_formats/juce_audio_formats.h>

#if JUCE_ANDROID
 #include <fcntl.h>
 #include <media/NdkMediaCodec.h>
 #include <media/NdkMediaExtractor.h>
 #include <media/NdkMediaFormat.h>
 #include <media/NdkMediaMuxer.h>
 #include <unistd.h>
#endif

namespace pd::phonemedia
{

static const char* const kinds[] = { "m4a", "aac", "mp4", "m4v", "mov", "3gp", "3g2", "amr", "webm", "mkv", "mka", "oga" };

bool looksLikeMedia (const juce::String& fileName)
{
    const auto ext = fileName.fromLastOccurrenceOf (".", false, false).toLowerCase();
    for (const auto* k : kinds)
        if (ext == k)
            return true;
    return false;
}

#if ! JUCE_ANDROID

bool available() { return false; }
juce::String patterns() { return {}; }
bool decodeToWav (const juce::File&, const juce::File&, juce::String& error)
{
    error = juce::String::fromUTF8 ("이 형식은 휴대폰 · 태블릿에서만 열 수 있어요");
    return false;
}
bool encodeM4a (const juce::File&, const juce::File&, int, juce::String& error)
{
    error = juce::String::fromUTF8 ("m4a 는 휴대폰 · 태블릿에서만 만들 수 있어요");
    return false;
}

#else

bool available() { return true; }

juce::String patterns()
{
    juce::StringArray p;
    for (const auto* k : kinds)
        p.add ("*." + juce::String (k));
    return p.joinIntoString (";");
}

namespace
{
template <typename T, media_status_t (*destroy) (T*)>
struct Deleter { void operator() (T* p) const { destroy (p); } };
using Extractor = std::unique_ptr<AMediaExtractor, Deleter<AMediaExtractor, AMediaExtractor_delete>>;
using Codec = std::unique_ptr<AMediaCodec, Deleter<AMediaCodec, AMediaCodec_delete>>;
using Format = std::unique_ptr<AMediaFormat, Deleter<AMediaFormat, AMediaFormat_delete>>;
using Muxer = std::unique_ptr<AMediaMuxer, Deleter<AMediaMuxer, AMediaMuxer_delete>>;

struct Descriptor
{
    Descriptor (const juce::File& f, int flags) : fd (::open (f.getFullPathName().toRawUTF8(), flags | O_CLOEXEC, 0600)) {}
    ~Descriptor() { if (fd >= 0) ::close (fd); }
    int fd;
    JUCE_DECLARE_NON_COPYABLE (Descriptor)
};

int intOf (AMediaFormat* f, const char* key, int fallback)
{
    int32_t v = fallback;
    return AMediaFormat_getInt32 (f, key, &v) ? (int) v : fallback;
}

bool fail (juce::String& error, const char* text)
{
    error = juce::String::fromUTF8 (text);
    return false;
}
} // namespace

bool decodeToWav (const juce::File& source, const juce::File& wav, juce::String& error)
{
    const Descriptor in (source, O_RDONLY);
    const Extractor extractor (AMediaExtractor_new());
    if (in.fd < 0 || extractor == nullptr || AMediaExtractor_setDataSourceFd (extractor.get(), in.fd, 0, source.getSize()) != AMEDIA_OK)
        return fail (error, "이 파일은 열 수 없는 형식이에요");

    Format format;
    juce::String mime;
    for (size_t i = 0; i < AMediaExtractor_getTrackCount (extractor.get()) && format == nullptr; ++i)
    {
        Format f (AMediaExtractor_getTrackFormat (extractor.get(), i));
        const char* m = nullptr;
        if (f != nullptr && AMediaFormat_getString (f.get(), AMEDIAFORMAT_KEY_MIME, &m) && juce::String (m).startsWith ("audio/"))
        {
            mime = m;
            AMediaExtractor_selectTrack (extractor.get(), i);
            format = std::move (f);
        }
    }
    if (format == nullptr)
        return fail (error, "이 파일에는 소리가 없어요");

    const Codec codec (AMediaCodec_createDecoderByType (mime.toRawUTF8()));
    if (codec == nullptr || AMediaCodec_configure (codec.get(), format.get(), nullptr, nullptr, 0) != AMEDIA_OK || AMediaCodec_start (codec.get()) != AMEDIA_OK)
        return fail (error, "이 기기가 풀 수 없는 소리 형식이에요");

    auto rate = intOf (format.get(), AMEDIAFORMAT_KEY_SAMPLE_RATE, 48000), channels = intOf (format.get(), AMEDIAFORMAT_KEY_CHANNEL_COUNT, 2);
    auto encoding = 2;                                                   // 2: 16비트, 4: 실수
    auto skip = juce::jmax (0, intOf (format.get(), "encoder-delay", 0)); // AAC 가 앞에 덧붙인 빈 표본
    std::unique_ptr<juce::AudioFormatWriter> writer;
    juce::AudioBuffer<float> block;
    wav.deleteFile();

    const auto write = [&] (const uint8_t* data, int bytes)
    {
        const auto width = encoding == 4 ? 4 : 2;
        auto frames = bytes / (width * juce::jmax (1, channels));
        const auto used = juce::jmin (2, channels);
        if (writer == nullptr)
        {
            std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
            if (stream != nullptr)
                writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (used).withBitsPerSample (24));
            if (writer == nullptr)
                return false;
        }
        const auto first = juce::jmin (skip, frames);
        skip -= first;
        frames -= first;
        block.setSize (used, juce::jmax (1, frames), false, false, true);
        for (int c = 0; c < used; ++c)
        {
            auto* out = block.getWritePointer (c);
            if (encoding == 4)
            {
                const auto* s = reinterpret_cast<const float*> (data) + first * channels + c;
                for (int i = 0; i < frames; ++i)
                    out[i] = s[i * channels];
            }
            else
            {
                const auto* s = reinterpret_cast<const int16_t*> (data) + first * channels + c;
                for (int i = 0; i < frames; ++i)
                    out[i] = (float) s[i * channels] / 32768.0f;
            }
        }
        return frames <= 0 || writer->writeFromAudioSampleBuffer (block, 0, frames);
    };

    bool fed = false, done = false, ok = true;
    int idle = 0;
    while (! done && ok && idle < 400)
    {
        if (! fed)
            if (const auto i = AMediaCodec_dequeueInputBuffer (codec.get(), 5000); i >= 0)
            {
                size_t room = 0;
                auto* to = AMediaCodec_getInputBuffer (codec.get(), (size_t) i, &room);
                const auto n = to != nullptr ? AMediaExtractor_readSampleData (extractor.get(), to, room) : -1;
                fed = n < 0;
                AMediaCodec_queueInputBuffer (codec.get(), (size_t) i, 0, (size_t) juce::jmax ((ssize_t) 0, n), (uint64_t) juce::jmax ((int64_t) 0, AMediaExtractor_getSampleTime (extractor.get())),
                                              fed ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
                if (! fed)
                    AMediaExtractor_advance (extractor.get());
            }

        AMediaCodecBufferInfo info {};
        const auto o = AMediaCodec_dequeueOutputBuffer (codec.get(), &info, 5000);
        if (o >= 0)
        {
            idle = 0;
            size_t size = 0;
            const auto* data = AMediaCodec_getOutputBuffer (codec.get(), (size_t) o, &size);
            if (data != nullptr && info.size > 0)
                ok = write (data + info.offset, info.size);
            done = (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
            AMediaCodec_releaseOutputBuffer (codec.get(), (size_t) o, false);
        }
        else if (o == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED)
        {
            const Format now (AMediaCodec_getOutputFormat (codec.get()));
            rate = intOf (now.get(), AMEDIAFORMAT_KEY_SAMPLE_RATE, rate);
            channels = intOf (now.get(), AMEDIAFORMAT_KEY_CHANNEL_COUNT, channels);
            encoding = intOf (now.get(), "pcm-encoding", encoding);
        }
        else
            ++idle;
    }
    AMediaCodec_stop (codec.get());
    const auto any = writer != nullptr;
    writer.reset();
    if (! ok || ! any)
    {
        wav.deleteFile();
        return fail (error, ok ? "이 파일의 소리를 풀지 못했어요" : "저장 공간이 모자라요");
    }
    return true;
}

bool encodeM4a (const juce::File& wav, const juce::File& m4a, int kbps, juce::String& error)
{
    juce::WavAudioFormat fmt;
    const std::unique_ptr<juce::AudioFormatReader> reader (fmt.createReaderFor (new juce::FileInputStream (wav), true));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return fail (error, "내보낼 소리를 읽지 못했어요");
    const auto channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
    const auto rate = juce::roundToInt (reader->sampleRate);

    const Format format (AMediaFormat_new());
    AMediaFormat_setString (format.get(), AMEDIAFORMAT_KEY_MIME, "audio/mp4a-latm");
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_SAMPLE_RATE, rate);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_CHANNEL_COUNT, channels);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_BIT_RATE, kbps * 1000);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_AAC_PROFILE, 2); // LC: 어디서나 열린다
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, 16384);
    const Codec codec (AMediaCodec_createEncoderByType ("audio/mp4a-latm"));
    if (codec == nullptr || AMediaCodec_configure (codec.get(), format.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK
        || AMediaCodec_start (codec.get()) != AMEDIA_OK)
        return fail (error, "이 기기에서 m4a 를 만들 수 없어요");
    m4a.deleteFile();
    const Descriptor out (m4a, O_RDWR | O_CREAT | O_TRUNC);
    const Muxer muxer (out.fd >= 0 ? AMediaMuxer_new (out.fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4) : nullptr);
    if (muxer == nullptr)
        return fail (error, "저장할 곳을 열지 못했어요");

    juce::AudioBuffer<float> block (2, 4096);
    juce::int64 at = 0;
    ssize_t track = -1;
    bool fed = false, done = false, ok = true;
    int idle = 0;
    while (! done && ok && idle < 400)
    {
        if (! fed)
            if (const auto i = AMediaCodec_dequeueInputBuffer (codec.get(), 5000); i >= 0)
            {
                size_t room = 0;
                auto* to = AMediaCodec_getInputBuffer (codec.get(), (size_t) i, &room);
                const auto n = (int) juce::jmin (reader->lengthInSamples - at, (juce::int64) juce::jmin (block.getNumSamples(), (int) room / (2 * channels)));
                fed = n <= 0 || to == nullptr;
                if (! fed)
                {
                    reader->read (&block, 0, n, at, true, true);
                    auto* s = reinterpret_cast<int16_t*> (to);
                    for (int c = 0; c < channels; ++c)
                        for (int k = 0; k < n; ++k)
                            s[k * channels + c] = (int16_t) juce::jlimit (-32768, 32767, juce::roundToInt (block.getSample (c, k) * 32767.0f));
                }
                AMediaCodec_queueInputBuffer (codec.get(), (size_t) i, 0, fed ? 0 : (size_t) (n * 2 * channels), (uint64_t) (at * 1000000 / rate),
                                              fed ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
                at += juce::jmax (0, n);
            }

        AMediaCodecBufferInfo info {};
        const auto o = AMediaCodec_dequeueOutputBuffer (codec.get(), &info, 5000);
        if (o >= 0)
        {
            idle = 0;
            size_t size = 0;
            const auto* data = AMediaCodec_getOutputBuffer (codec.get(), (size_t) o, &size);
            if (data != nullptr && info.size > 0 && track >= 0 && (info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) == 0)
                ok = AMediaMuxer_writeSampleData (muxer.get(), (size_t) track, data, &info) == AMEDIA_OK;
            done = (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
            AMediaCodec_releaseOutputBuffer (codec.get(), (size_t) o, false);
        }
        else if (o == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED)
        {
            const Format now (AMediaCodec_getOutputFormat (codec.get()));
            track = AMediaMuxer_addTrack (muxer.get(), now.get());
            ok = track >= 0 && AMediaMuxer_start (muxer.get()) == AMEDIA_OK;
        }
        else
            ++idle;
    }
    AMediaCodec_stop (codec.get());
    if (track >= 0)
        ok = AMediaMuxer_stop (muxer.get()) == AMEDIA_OK && ok && done;
    if (! ok || track < 0)
    {
        m4a.deleteFile();
        return fail (error, "m4a 로 줄이지 못했어요");
    }
    return true;
}

#endif

} // namespace pd::phonemedia
