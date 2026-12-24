#include "PhoneVideo.h"
#include "PhoneMedia.h"
#include "VideoPicture.h"

#if JUCE_ANDROID
 #include <dlfcn.h>
 #include <fcntl.h>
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

/** Android 9 부터 있는 것 (앱은 8 부터 돈다) */
struct Newer
{
    using BufferFormat = AMediaFormat* (*) (AMediaCodec*, size_t);
    using GetRect = bool (*) (AMediaFormat*, const char*, int32_t*, int32_t*, int32_t*, int32_t*);
    BufferFormat bufferFormat = nullptr;
    GetRect getRect = nullptr;

    static const Newer& get()
    {
        static const Newer n = []
        {
            Newer x;
            if (auto* lib = dlopen ("libmediandk.so", RTLD_NOW))
            {
                x.bufferFormat = (BufferFormat) dlsym (lib, "AMediaCodec_getBufferFormat");
                x.getRect = (GetRect) dlsym (lib, "AMediaFormat_getRect");
            }
            return x;
        }();
        return n;
    }
};

/** 코덱이 풀어 준 그림 하나의 자리 */
videopicture::Layout layoutOf (AMediaFormat* f, size_t size)
{
    juce::Rectangle<int> crop;
    int32_t left = 0, top = 0, right = -1, bottom = -1;
    if (auto* rect = Newer::get().getRect; rect != nullptr && rect (f, "crop", &left, &top, &right, &bottom) && right >= left && bottom >= top)
        crop = juce::Rectangle<int>::leftTopRightBottom (left, top, right + 1, bottom + 1); // 끝 점까지 들어 있다
    void* table = nullptr;
    size_t length = 0;
    if (AMediaFormat_getBuffer (f, "image-data", &table, &length))
        if (const auto l = videopicture::fromImageData (table, length, crop); l.fits (size))
            return l;
    return videopicture::fromFormat (intOf (f, AMEDIAFORMAT_KEY_COLOR_FORMAT, 21), intOf (f, AMEDIAFORMAT_KEY_WIDTH, 0), intOf (f, AMEDIAFORMAT_KEY_HEIGHT, 0),
                                     intOf (f, "stride", 0), intOf (f, "slice-height", 0), crop, size);
}

/** 그림을 화면이 아니라 메모리에 풀게 한다 (모양은 코덱이 고르고 알려 준다). 그림을 받는 창(AImageReader)으로 받으면 기기의
    영상 전용 압축 모양이 그대로 와서, S24 에서는 읽다가 앱이 꺼지고 탭 S10+ 에서는 까맣게 나왔다. */
class DeviceReader final : public Reader
{
public:
    DeviceReader (const juce::File& f, int maxSide) : in_ (f, O_RDONLY), maxSide_ (maxSide) {}
    ~DeviceReader() override
    {
        if (codec_ != nullptr)
            AMediaCodec_stop (codec_.get());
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

        codec_.reset (AMediaCodec_createDecoderByType (info_.codec.toRawUTF8()));
        if ((codec_ == nullptr || ! begin()) && ! plain())
            return fail (error, "이 기기가 풀 수 없는 영상 형식이에요");
        return true;
    }

    juce::Image frameAt (double seconds) override
    {
        const auto want = (int64_t) (juce::jmax (0.0, seconds) * 1.0e6);
        const auto frame = (int64_t) (1.0e6 / info_.fps);
        if ((shown_.isValid() && want >= shownAt_ && want < shownAt_ + frame) || codec_ == nullptr)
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
                if (! begin() && (plain_ || ! plain()))
                    return shown_;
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
            const auto image = useful ? take ((size_t) o, info) : juce::Image();
            AMediaCodec_releaseOutputBuffer (codec_.get(), (size_t) o, false);
            if (! useful)
                continue;
            if (image.isValid())
            {
                shown_ = image;
                shownAt_ = info.presentationTimeUs;
            }
            break;
        }
        // 한 장도 주지 않거나 읽을 수 없는 모양으로 준다: 안드로이드에 늘 들어 있는 코덱으로 바꿔 처음부터
        if (! shown_.isValid() && ! plain_ && plain())
            return frameAt (seconds);
        return shown_;
    }

private:
    bool begin()
    {
        given_ = answered_ = false;
        // 10비트 영상만 내주는 코덱은 그 모양(P010)으로 다시 묻는다
        for (const auto colours : { 0x7F420888, 54 })
        {
            AMediaFormat_setInt32 (format_.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, colours);
            if (AMediaCodec_configure (codec_.get(), format_.get(), nullptr, nullptr, 0) == AMEDIA_OK && AMediaCodec_start (codec_.get()) == AMEDIA_OK)
                return true;
            AMediaCodec_stop (codec_.get());
            codec_.reset (plain_ ? AMediaCodec_createCodecByName (plainName().toRawUTF8()) : AMediaCodec_createDecoderByType (info_.codec.toRawUTF8()));
            if (codec_ == nullptr)
                return false;
        }
        return false;
    }

    juce::String plainName() const
    {
        const auto kind = info_.codec.fromFirstOccurrenceOf ("/", false, false);
        return kind == "avc" || kind == "hevc" ? "c2.android." + kind + ".decoder" : kind.contains ("vp9") ? "c2.android.vp9.decoder"
             : kind.contains ("vp8") ? "c2.android.vp8.decoder" : kind == "av01" ? "c2.android.av1.decoder" : kind == "3gpp" ? "c2.android.h263.decoder"
             : kind.contains ("mp4v") ? "c2.android.mpeg4.decoder" : juce::String();
    }

    /** 기기 회사의 코덱 대신 안드로이드에 늘 들어 있는 코덱으로 (느리지만 모양이 분명하다) */
    bool plain()
    {
        plain_ = true;
        const auto name = plainName();
        if (codec_ != nullptr)
            AMediaCodec_stop (codec_.get());
        codec_.reset (name.isNotEmpty() ? AMediaCodec_createCodecByName (name.toRawUTF8()) : nullptr);
        shown_ = {};
        fed_ = ended_ = false;
        return codec_ != nullptr && begin();
    }

    juce::Image take (size_t index, const AMediaCodecBufferInfo& info)
    {
        size_t size = 0;
        const auto* data = AMediaCodec_getOutputBuffer (codec_.get(), index, &size);
        if (data == nullptr || info.offset < 0 || (size_t) info.offset >= size)
            return {};
        auto* ask = Newer::get().bufferFormat;
        Format format (ask != nullptr ? ask (codec_.get(), index) : nullptr);
        if (format == nullptr)
            format.reset (AMediaCodec_getOutputFormat (codec_.get()));
        if (format == nullptr)
            return {};
        const auto layout = layoutOf (format.get(), size - (size_t) info.offset);
        const auto image = videopicture::draw (data + info.offset, size - (size_t) info.offset, layout, info_.turned, maxSide_, info_.width * info_.height >= 1280 * 720);
        if (! told_)
        {
            told_ = true;
            const auto& p = layout.plane;
            juce::Logger::writeToLog ("video " + info_.codec + (plain_ ? " (android)" : "") + ": colours " + juce::String (intOf (format.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, -1)) + ", "
                                      + juce::String (layout.width) + "x" + juce::String (layout.height) + " rows " + juce::String (p[0].row) + "/" + juce::String (p[1].row) + ", steps "
                                      + juce::String (p[0].step) + "/" + juce::String (p[1].step) + ", planes at " + juce::String ((juce::int64) p[1].offset) + "/" + juce::String ((juce::int64) p[2].offset)
                                      + " of " + juce::String ((juce::int64) size) + (image.isValid() ? "" : ": not readable"));
        }
        return image;
    }

    const Descriptor in_;
    const int maxSide_;
    Extractor extractor_;
    Format format_;
    Codec codec_;
    juce::Image shown_;
    int64_t shownAt_ = -1;
    bool fed_ = false, ended_ = false;       // 다 주었다 · 다 받았다
    bool given_ = false, answered_ = false;  // 켠 뒤로 준 것이 있다 · 대답이 있었다
    bool plain_ = false, told_ = false;      // 안드로이드의 코덱으로 바꿨다 · 그림의 모양을 기록했다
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
