#include "PhoneVideo.h"
#include "PhoneMedia.h"

#if JUCE_ANDROID
 #include <fcntl.h>
 #include <media/NdkImageReader.h>
 #include <media/NdkMediaCodec.h>
 #include <media/NdkMediaExtractor.h>
 #include <media/NdkMediaFormat.h>
 #include <media/NdkMediaMuxer.h>
 #include <unistd.h>
#endif

namespace pd::phonevideo
{
bool looksLikeVideo (const juce::String& fileName)
{
    const auto ext = fileName.fromLastOccurrenceOf (".", true, false).toLowerCase();
    return juce::StringArray { ".mp4", ".mov", ".m4v", ".3gp", ".mkv", ".webm" }.contains (ext);
}

#if ! JUCE_ANDROID

bool available() { return Reader::madeUp != nullptr; }
std::unique_ptr<Reader> Reader::open (const juce::File& f, int, juce::String& error)
{
    if (madeUp)
        if (auto r = madeUp (f))
            return r;
    error = juce::String::fromUTF8 ("이 기기에서는 영상을 열 수 없어요");
    return {};
}
bool withSound (const juce::File&, const juce::File&, const juce::File&, int, juce::String& error, std::atomic<float>*)
{
    error = juce::String::fromUTF8 ("이 기기에서는 영상을 만들 수 없어요");
    return false;
}
bool makeTestVideo (const juce::File&, double, int, int, juce::String&) { return false; }

#else

bool available() { return true; }

namespace
{
template <typename T, media_status_t (*destroy) (T*)>
struct Deleter { void operator() (T* p) const { destroy (p); } };
using Extractor = std::unique_ptr<AMediaExtractor, Deleter<AMediaExtractor, AMediaExtractor_delete>>;
using Codec = std::unique_ptr<AMediaCodec, Deleter<AMediaCodec, AMediaCodec_delete>>;
using Format = std::unique_ptr<AMediaFormat, Deleter<AMediaFormat, AMediaFormat_delete>>;
using Muxer = std::unique_ptr<AMediaMuxer, Deleter<AMediaMuxer, AMediaMuxer_delete>>;
struct ReaderDeleter { void operator() (AImageReader* r) const { AImageReader_delete (r); } };
struct ImageDeleter { void operator() (AImage* i) const { AImage_delete (i); } };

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
    if (AMediaFormat_getInt32 (f, key, &v))
        return (int) v;
    float x = 0;
    return AMediaFormat_getFloat (f, key, &x) ? juce::roundToInt (x) : fallback;
}

bool fail (juce::String& error, const char* text)
{
    error = juce::String::fromUTF8 (text);
    return false;
}

/** 파일에서 이 갈래("video/" · "audio/")의 첫 트랙을 고른다 */
Format selectTrack (AMediaExtractor* x, const char* kind, juce::String& mime)
{
    for (size_t i = 0; i < AMediaExtractor_getTrackCount (x); ++i)
    {
        Format f (AMediaExtractor_getTrackFormat (x, i));
        const char* m = nullptr;
        if (f != nullptr && AMediaFormat_getString (f.get(), AMEDIAFORMAT_KEY_MIME, &m) && juce::String (m).startsWith (kind))
        {
            mime = m;
            AMediaExtractor_selectTrack (x, i);
            return f;
        }
    }
    return {};
}

/** YUV 420 그림 → 줄인 그림 (가까운 점 하나씩, 돌려 놓으면서) */
juce::Image picture (AImage* from, int turned, int maxSide, bool wideColours)
{
    int32_t w = 0, h = 0;
    AImage_getWidth (from, &w);
    AImage_getHeight (from, &h);
    AImageCropRect crop { 0, 0, w, h };
    if (AImage_getCropRect (from, &crop) == AMEDIA_OK && crop.right > crop.left && crop.bottom > crop.top)
    {
        w = crop.right - crop.left;
        h = crop.bottom - crop.top;
    }
    uint8_t* plane[3] {};
    int length[3] {}, row[3] {}, step[3] {};
    for (int i = 0; i < 3; ++i)
        if (AImage_getPlaneData (from, i, &plane[i], &length[i]) != AMEDIA_OK || AImage_getPlaneRowStride (from, i, &row[i]) != AMEDIA_OK
            || AImage_getPlanePixelStride (from, i, &step[i]) != AMEDIA_OK)
            return {};
    const auto sideways = turned == 90 || turned == 270;
    const auto scale = juce::jmin (1.0f, (float) maxSide / (float) juce::jmax (w, h));
    const auto outW = juce::jmax (1, juce::roundToInt ((float) (sideways ? h : w) * scale)), outH = juce::jmax (1, juce::roundToInt ((float) (sideways ? w : h) * scale));
    juce::Image out (juce::Image::RGB, outW, outH, false);
    juce::Image::BitmapData bits (out, juce::Image::BitmapData::writeOnly);
    // BT.601 · BT.709, 좁은 범위(16..235)
    const int rv = wideColours ? 459 : 409, gu = wideColours ? 55 : 100, gv = wideColours ? 136 : 208, bu = wideColours ? 541 : 516;
    for (int y = 0; y < outH; ++y)
    {
        auto* line = bits.getLinePointer (y);
        for (int x = 0; x < outW; ++x)
        {
            const auto u = (float) (x + 0.5f) / (float) outW, v = (float) (y + 0.5f) / (float) outH;
            const auto sx = turned == 90 ? v : turned == 180 ? 1.0f - u : turned == 270 ? 1.0f - v : u;
            const auto sy = turned == 90 ? 1.0f - u : turned == 180 ? 1.0f - v : turned == 270 ? u : v;
            const auto px = crop.left + juce::jlimit (0, w - 1, (int) (sx * (float) w)), py = crop.top + juce::jlimit (0, h - 1, (int) (sy * (float) h));
            const auto c = 298 * (plane[0][py * row[0] + px * step[0]] - 16);
            const auto d = plane[1][(py / 2) * row[1] + (px / 2) * step[1]] - 128, e = plane[2][(py / 2) * row[2] + (px / 2) * step[2]] - 128;
            reinterpret_cast<juce::PixelRGB*> (line + x * bits.pixelStride)->setARGB (255, (juce::uint8) juce::jlimit (0, 255, (c + rv * e + 128) >> 8),
                                                                                      (juce::uint8) juce::jlimit (0, 255, (c - gu * d - gv * e + 128) >> 8),
                                                                                      (juce::uint8) juce::jlimit (0, 255, (c + bu * d + 128) >> 8));
        }
    }
    return out;
}

class DeviceReader final : public Reader
{
public:
    DeviceReader (const juce::File& f, int maxSide) : in_ (f, O_RDONLY), maxSide_ (maxSide) {}
    ~DeviceReader() override
    {
        if (codec_ != nullptr)
            AMediaCodec_stop (codec_.get());
        codec_.reset(); // 그림을 받는 쪽보다 먼저
    }

    bool start (juce::int64 size, juce::String& error)
    {
        extractor_.reset (AMediaExtractor_new());
        if (in_.fd < 0 || extractor_ == nullptr || AMediaExtractor_setDataSourceFd (extractor_.get(), in_.fd, 0, size) != AMEDIA_OK)
            return fail (error, "이 영상은 열 수 없는 형식이에요");
        format_ = selectTrack (extractor_.get(), "video/", info_.codec);
        if (format_ == nullptr)
            return fail (error, "이 파일에는 그림이 없어요");
        const auto w = intOf (format_.get(), AMEDIAFORMAT_KEY_WIDTH, 0), h = intOf (format_.get(), AMEDIAFORMAT_KEY_HEIGHT, 0);
        info_.turned = ((intOf (format_.get(), "rotation-degrees", 0) % 360) + 360) % 360;
        const auto sideways = info_.turned == 90 || info_.turned == 270;
        info_.width = sideways ? h : w;
        info_.height = sideways ? w : h;
        info_.fps = juce::jlimit (1, 240, intOf (format_.get(), AMEDIAFORMAT_KEY_FRAME_RATE, 30));
        int64_t length = 0;
        AMediaFormat_getInt64 (format_.get(), AMEDIAFORMAT_KEY_DURATION, &length);
        info_.seconds = (double) length / 1.0e6;
        if (w <= 0 || h <= 0)
            return fail (error, "이 파일에는 그림이 없어요");

        AImageReader* images = nullptr;
        if (AImageReader_new (w, h, AIMAGE_FORMAT_YUV_420_888, 4, &images) != AMEDIA_OK || images == nullptr)
            return fail (error, "영상을 풀 준비를 하지 못했어요");
        images_.reset (images);
        codec_.reset (AMediaCodec_createDecoderByType (info_.codec.toRawUTF8()));
        if (codec_ == nullptr || ! begin())
            return fail (error, "이 기기가 풀 수 없는 영상 형식이에요");
        return true;
    }

    juce::Image frameAt (double seconds) override
    {
        const auto want = (int64_t) (juce::jmax (0.0, seconds) * 1.0e6);
        const auto frame = (int64_t) (1.0e6 / info_.fps);
        if (shown_.isValid() && want >= shownAt_ && want < shownAt_ + frame)
            return shown_;
        // 뒤로 가거나 2초 넘게 앞이면 온전한 그림부터 다시
        if (! shown_.isValid() || want < shownAt_ || want > shownAt_ + 2000000)
        {
            AMediaExtractor_seekTo (extractor_.get(), want, AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC);
            // 켜자마자 비우면 코덱이 받아 둔 영상의 머리말까지 사라져 한 장도 풀지 못한다. 아무것도 주지 않았으면 비울 것이 없고,
            // 아직 한 번도 대답이 없었으면 처음부터 다시 켠다
            if (answered_)
                AMediaCodec_flush (codec_.get());
            else if (given_)
            {
                AMediaCodec_stop (codec_.get());
                begin();
            }
            fed_ = ended_ = false;
        }
        const auto until = juce::Time::getMillisecondCounter() + 1500;
        while (! ended_ && juce::Time::getMillisecondCounter() < until)
        {
            if (! fed_)
                if (const auto i = AMediaCodec_dequeueInputBuffer (codec_.get(), 2000); i >= 0)
                {
                    size_t room = 0;
                    auto* to = AMediaCodec_getInputBuffer (codec_.get(), (size_t) i, &room);
                    const auto n = to != nullptr ? AMediaExtractor_readSampleData (extractor_.get(), to, room) : -1;
                    fed_ = n < 0;
                    AMediaCodec_queueInputBuffer (codec_.get(), (size_t) i, 0, (size_t) juce::jmax ((ssize_t) 0, n), (uint64_t) juce::jmax ((int64_t) 0, AMediaExtractor_getSampleTime (extractor_.get())),
                                                  fed_ ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
                    given_ = true;
                    if (! fed_)
                        AMediaExtractor_advance (extractor_.get());
                }
            AMediaCodecBufferInfo info {};
            const auto o = AMediaCodec_dequeueOutputBuffer (codec_.get(), &info, 4000);
            answered_ = answered_ || o >= 0 || o == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED;
            if (o < 0)
                continue;
            ended_ = (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
            // 볼 시각을 덮는 그림만 꺼낸다. 앞의 것은 버린다 (꺼내는 일이 푸는 일보다 비싸다)
            const auto useful = info.size > 0 && (info.presentationTimeUs + frame > want || ended_);
            AMediaCodec_releaseOutputBuffer (codec_.get(), (size_t) o, useful);
            if (! useful)
                continue;
            if (auto image = take(); image != nullptr)
            {
                shown_ = picture (image.get(), info_.turned, maxSide_, info_.width * info_.height >= 1280 * 720);
                shownAt_ = info.presentationTimeUs;
            }
            break;
        }
        return shown_;
    }

private:
    bool begin()
    {
        ANativeWindow* window = nullptr;
        given_ = answered_ = false;
        return AImageReader_getWindow (images_.get(), &window) == AMEDIA_OK && window != nullptr
            && AMediaCodec_configure (codec_.get(), format_.get(), window, nullptr, 0) == AMEDIA_OK && AMediaCodec_start (codec_.get()) == AMEDIA_OK;
    }

    std::unique_ptr<AImage, ImageDeleter> take()
    {
        // 코덱이 그림을 넘기기까지 잠깐 걸린다
        for (int i = 0; i < 100; ++i)
        {
            AImage* image = nullptr;
            if (AImageReader_acquireLatestImage (images_.get(), &image) == AMEDIA_OK && image != nullptr)
                return std::unique_ptr<AImage, ImageDeleter> (image);
            juce::Thread::sleep (2);
        }
        return {};
    }

    const Descriptor in_;
    const int maxSide_;
    Extractor extractor_;
    Format format_;
    std::unique_ptr<AImageReader, ReaderDeleter> images_;
    Codec codec_;
    juce::Image shown_;
    int64_t shownAt_ = -1;
    bool fed_ = false, ended_ = false;       // 다 주었다 · 다 받았다
    bool given_ = false, answered_ = false;  // 켠 뒤로 준 것이 있다 · 대답이 있었다
};
} // namespace

std::unique_ptr<Reader> Reader::open (const juce::File& f, int maxSide, juce::String& error)
{
    if (madeUp)
        if (auto r = madeUp (f))
            return r;
    auto r = std::make_unique<DeviceReader> (f, maxSide);
    return r->start (f.getSize(), error) ? std::move (r) : nullptr;
}

bool withSound (const juce::File& video, const juce::File& wav, const juce::File& mp4, int kbps, juce::String& error, std::atomic<float>* progress)
{
    // 소리를 먼저 AAC 로, 그다음 두 파일의 조각을 시간 차례로 한 파일에
    const auto sound = mp4.getSiblingFile (mp4.getFileNameWithoutExtension() + ".sound.m4a");
    const juce::ScopeGuard tidy { [&] { sound.deleteFile(); } };
    if (! phonemedia::encodeM4a (wav, sound, kbps, error))
        return false;

    const Descriptor videoIn (video, O_RDONLY), soundIn (sound, O_RDONLY);
    const Extractor a (AMediaExtractor_new()), b (AMediaExtractor_new());
    if (videoIn.fd < 0 || soundIn.fd < 0 || a == nullptr || b == nullptr || AMediaExtractor_setDataSourceFd (a.get(), videoIn.fd, 0, video.getSize()) != AMEDIA_OK
        || AMediaExtractor_setDataSourceFd (b.get(), soundIn.fd, 0, sound.getSize()) != AMEDIA_OK)
        return fail (error, "영상을 열지 못했어요");
    juce::String videoKind, soundKind;
    const auto videoFormat = selectTrack (a.get(), "video/", videoKind), soundFormat = selectTrack (b.get(), "audio/", soundKind);
    if (videoFormat == nullptr || soundFormat == nullptr)
        return fail (error, "이 파일에는 그림이 없어요");

    mp4.deleteFile();
    const Descriptor out (mp4, O_RDWR | O_CREAT | O_TRUNC);
    const Muxer muxer (out.fd >= 0 ? AMediaMuxer_new (out.fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4) : nullptr);
    if (muxer == nullptr)
        return fail (error, "저장할 곳을 열지 못했어요");
    if (const auto turned = intOf (videoFormat.get(), "rotation-degrees", 0); turned != 0)
        AMediaMuxer_setOrientationHint (muxer.get(), turned);
    const auto videoTrack = AMediaMuxer_addTrack (muxer.get(), videoFormat.get()), soundTrack = AMediaMuxer_addTrack (muxer.get(), soundFormat.get());
    if (videoTrack < 0 || soundTrack < 0 || AMediaMuxer_start (muxer.get()) != AMEDIA_OK)
    {
        mp4.deleteFile();
        return fail (error, "이 영상 형식은 mp4 로 옮겨 담을 수 없어요 (H.264 · H.265 영상이면 돼요)");
    }

    int64_t length = 0;
    AMediaFormat_getInt64 (videoFormat.get(), AMEDIAFORMAT_KEY_DURATION, &length);
    std::vector<uint8_t> buffer ((size_t) juce::jlimit (1 << 20, 32 << 20, intOf (videoFormat.get(), AMEDIAFORMAT_KEY_MAX_INPUT_SIZE, 4 << 20)));
    auto ok = true, any = false;
    while (ok)
    {
        const auto t = AMediaExtractor_getSampleTime (a.get()), s = AMediaExtractor_getSampleTime (b.get());
        const auto soundLeft = s >= 0 && (length <= 0 || s < length); // 영상이 끝나면 소리도 끝난다
        if (t < 0 && ! soundLeft)
            break;
        const auto takeVideo = t >= 0 && (! soundLeft || t <= s);
        auto* x = takeVideo ? a.get() : b.get();
        const auto n = AMediaExtractor_readSampleData (x, buffer.data(), buffer.size());
        if (n < 0)
        {
            // 한 조각이 그릇보다 크다: 늘려서 다시
            if (buffer.size() >= (64u << 20))
                ok = false;
            buffer.resize (buffer.size() * 2);
            continue;
        }
        AMediaCodecBufferInfo info {};
        info.offset = 0;
        info.size = (int32_t) n;
        info.presentationTimeUs = takeVideo ? t : s;
        info.flags = (AMediaExtractor_getSampleFlags (x) & AMEDIAEXTRACTOR_SAMPLE_FLAG_SYNC) != 0 ? 1u : 0u; // 온전한 그림 표시
        ok = AMediaMuxer_writeSampleData (muxer.get(), (size_t) (takeVideo ? videoTrack : soundTrack), buffer.data(), &info) == AMEDIA_OK;
        any = any || takeVideo;
        AMediaExtractor_advance (x);
        if (progress != nullptr && length > 0 && takeVideo)
            *progress = juce::jlimit (0.0f, 1.0f, (float) ((double) t / (double) length));
    }
    ok = AMediaMuxer_stop (muxer.get()) == AMEDIA_OK && ok && any;
    if (! ok)
    {
        mp4.deleteFile();
        return fail (error, "영상에 소리를 입히지 못했어요 (저장 공간이 모자라면 비우고 다시 해 보세요)");
    }
    return true;
}

bool makeTestVideo (const juce::File& mp4, double seconds, int width, int height, juce::String& error)
{
    constexpr int fps = 30;
    const Format format (AMediaFormat_new());
    AMediaFormat_setString (format.get(), AMEDIAFORMAT_KEY_MIME, "video/avc");
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_WIDTH, width);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_HEIGHT, height);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_BIT_RATE, 1500000);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_FRAME_RATE, fps);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1);
    AMediaFormat_setInt32 (format.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, 0x7F420888); // YUV 420 (모양은 기기 마음대로)
    const Codec codec (AMediaCodec_createEncoderByType ("video/avc"));
    if (codec == nullptr || AMediaCodec_configure (codec.get(), format.get(), nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK || AMediaCodec_start (codec.get()) != AMEDIA_OK)
        return fail (error, "이 기기에서 시험 영상을 만들 수 없어요");
    mp4.deleteFile();
    const Descriptor out (mp4, O_RDWR | O_CREAT | O_TRUNC);
    const Muxer muxer (out.fd >= 0 ? AMediaMuxer_new (out.fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4) : nullptr);
    if (muxer == nullptr)
        return fail (error, "저장할 곳을 열지 못했어요");
    const auto total = (int) (seconds * fps);
    int frame = 0, idle = 0;
    ssize_t track = -1;
    auto fed = false, done = false, ok = true;
    while (! done && ok && idle < 500)
    {
        if (! fed)
            if (const auto i = AMediaCodec_dequeueInputBuffer (codec.get(), 5000); i >= 0)
            {
                size_t room = 0;
                auto* to = AMediaCodec_getInputBuffer (codec.get(), (size_t) i, &room);
                fed = frame >= total || to == nullptr;
                const auto size = juce::jmin (room, (size_t) (width * height * 3 / 2));
                if (! fed)
                {
                    // 밝기 하나로 칠한 회색: 색 자리의 모양(평면 · 반평면)이 어떻든 같다
                    const auto grey = (uint8_t) juce::jlimit (16, 235, 40 + 20 * (frame / fps));
                    std::fill (to, to + size, (uint8_t) 128);
                    std::fill (to, to + juce::jmin (size, (size_t) (width * height)), grey);
                }
                AMediaCodec_queueInputBuffer (codec.get(), (size_t) i, 0, fed ? 0 : size, (uint64_t) ((int64_t) frame * 1000000 / fps), fed ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0);
                ++frame;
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
    ok = track >= 0 && AMediaMuxer_stop (muxer.get()) == AMEDIA_OK && ok && done;
    return ok || fail (error, "시험 영상을 만들지 못했어요");
}

#endif
} // namespace pd::phonevideo
