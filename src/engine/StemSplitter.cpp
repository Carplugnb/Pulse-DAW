#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "StemSplitter.h"
#include "Session.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <cstring>
#include <thread>

namespace pd::stems
{

const char* stemName (int s)
{
    static const char* names[] = { "Vocals", "Drums", "Bass", "Other" };
    return s >= 0 && s < numStems ? names[s] : "";
}

namespace
{
constexpr int T = 512, F = 1024, fftOrder = 12, N = 1 << fftOrder, hop = 1024, bins = N / 2 + 1;
constexpr int encC[6] = { 16, 32, 64, 128, 256, 512 };
constexpr int decC[6] = { 256, 128, 64, 32, 16, 1 };

struct Layer
{
    std::vector<float> w, bias, scale, shift;
};
struct Net
{
    Layer enc[6], dec[6];
    std::vector<float> finalW, finalB;
};

float halfToFloat (uint16_t h)
{
    const uint32_t sign = (uint32_t) (h & 0x8000u) << 16;
    uint32_t exp = (h >> 10) & 0x1fu, mant = h & 0x3ffu, bits;
    if (exp == 0)
    {
        if (mant == 0)
            bits = sign;
        else
        {
            exp = 127 - 15 + 1;
            while ((mant & 0x400u) == 0)
            {
                mant <<= 1;
                --exp;
            }
            bits = sign | (exp << 23) | ((mant & 0x3ffu) << 13);
        }
    }
    else if (exp == 31)
        bits = sign | 0x7f800000u | (mant << 13);
    else
        bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
    float f;
    std::memcpy (&f, &bits, 4);
    return f;
}
} // namespace

struct Model
{
    std::array<Net, numStems> nets;
};

//==============================================================================
std::shared_ptr<const Model> loadModel (const juce::File& file, juce::String& error)
{
    juce::FileInputStream in (file);
    if (! in.openedOk())
    {
        error = "no model file";
        return {};
    }
    char magic[4] {};
    in.read (magic, 4);
    const auto version = (uint32_t) in.readInt(), count = (uint32_t) in.readInt();
    if (std::memcmp (magic, "PSPL", 4) != 0 || version != 1 || count != numStems)
    {
        error = "not a Pulse stem model";
        return {};
    }
    in.skipNextBytes (16 * count);

    auto model = std::make_shared<Model>();
    std::vector<uint16_t> raw;
    const auto read = [&] (std::vector<float>& into, size_t expected)
    {
        const auto n = (uint32_t) in.readInt();
        if (n != expected || in.isExhausted())
            return false;
        raw.resize (n);
        if (in.read (raw.data(), (int) (n * 2)) != (int) (n * 2))
            return false;
        into.resize (n);
        for (size_t i = 0; i < n; ++i)
            into[i] = halfToFloat (juce::ByteOrder::swapIfBigEndian (raw[i]));
        return true;
    };
    for (auto& net : model->nets)
    {
        int cin = 2;
        for (int l = 0; l < 6; ++l)
        {
            const auto cout = (size_t) encC[l];
            auto& L = net.enc[l];
            if (! read (L.w, 25 * (size_t) cin * cout) || ! read (L.bias, cout) || ! read (L.scale, cout) || ! read (L.shift, cout))
            {
                error = "broken model file";
                return {};
            }
            cin = encC[l];
        }
        cin = 512;
        for (int l = 0; l < 6; ++l)
        {
            const auto cout = (size_t) decC[l];
            auto& L = net.dec[l];
            if (! read (L.w, 25 * (size_t) cin * cout) || ! read (L.bias, cout) || ! read (L.scale, cout) || ! read (L.shift, cout))
            {
                error = "broken model file";
                return {};
            }
            cin = decC[l] + (l < 5 ? encC[4 - l] : 0);
        }
        if (! read (net.finalW, 32) || ! read (net.finalB, 2))
        {
            error = "broken model file";
            return {};
        }
    }
    return model;
}

//==============================================================================
#if JUCE_ANDROID
} // namespace pd::stems
namespace juce
{
std::unique_ptr<InputStream> makeAndroidInputStreamWrapper (LocalRef<jobject> stream);
}
namespace pd::stems
{
namespace
{
/** APK 에셋을 파일로 꺼낸다 (.part 에 쓰고 다 쓰면 이름을 바꾼다: 중간에 꺼져도 깨진 모델이 남지 않게). */
bool extractAsset (const juce::String& asset, const juce::File& to)
{
    auto* env = juce::getEnv();
    const juce::LocalRef<jobject> manager { env->CallObjectMethod (juce::getAppContext().get(), juce::AndroidContext.getAssets) };
    if (manager == nullptr)
        return false;
    const juce::LocalRef<jclass> managerClass { env->GetObjectClass (manager) };
    const auto open = env->GetMethodID (managerClass, "open", "(Ljava/lang/String;)Ljava/io/InputStream;");
    if (open == nullptr)
    {
        juce::jniCheckHasExceptionOccurredAndClear();
        return false;
    }
    const juce::LocalRef<jobject> stream { env->CallObjectMethod (manager, open, juce::javaString (asset).get()) };
    juce::jniCheckHasExceptionOccurredAndClear();
    if (stream == nullptr)
        return false;
    auto in = juce::makeAndroidInputStreamWrapper (stream);
    if (in == nullptr)
        return false;
    if (to.getFullPathName().isEmpty())
        return true; // 있는지만 볼 때
    to.getParentDirectory().createDirectory();
    const auto temp = to.getSiblingFile (to.getFileName() + ".part");
    {
        juce::FileOutputStream out (temp);
        if (! out.openedOk())
            return false;
        out.setPosition (0);
        out.truncate();
        if (out.writeFromInputStream (*in, -1) <= 0)
            return false;
    }
    return temp.moveFileTo (to);
}
} // namespace
#endif

bool modelAvailable()
{
    // 화면에서 자주 묻는다: 한 번 있으면 계속 있다고 본다 (안드로이드는 에셋을 열어 보기만 하고 꺼내지 않는다)
    static std::atomic<bool> known { false };
    if (known)
        return true;
    const auto env = juce::SystemStats::getEnvironmentVariable ("PULSE_STEM_MODEL", {});
    bool found = env.isNotEmpty() && juce::File::isAbsolutePath (env) && juce::File (env).existsAsFile();
    found = found || juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PocketDAW/Models/spleeter4.bin").existsAsFile();
#if JUCE_ANDROID
    found = found || extractAsset ("stems/spleeter4.bin", juce::File());
#endif
    if (! found)
        for (auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory(); dir.exists() && ! dir.isRoot();
             dir = dir.getParentDirectory())
            found = found || dir.getChildFile ("stem-model/spleeter4.bin").existsAsFile();
    known = found;
    return found;
}

juce::File findModelFile()
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("PULSE_STEM_MODEL", {});
    if (env.isNotEmpty() && juce::File::isAbsolutePath (env) && juce::File (env).existsAsFile())
        return juce::File (env);
    const auto data = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PocketDAW/Models/spleeter4.bin");
#if JUCE_ANDROID
    // 에셋에서 처음 한 번 꺼낸다 (약 80MB)
    if (! data.existsAsFile() || data.getSize() < 1000000)
        extractAsset ("stems/spleeter4.bin", data);
#endif
    if (data.existsAsFile())
        return data;
    // 데스크톱 빌드: 실행 파일 근처의 stem-model 폴더 (CI 가 만든다)
    for (auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory(); dir.exists() && ! dir.isRoot();
         dir = dir.getParentDirectory())
    {
        const auto candidate = dir.getChildFile ("stem-model/spleeter4.bin");
        if (candidate.existsAsFile())
            return candidate;
    }
    return {};
}

//==============================================================================
namespace
{
typedef float v4 __attribute__ ((vector_size (16)));

inline v4 load4 (const float* p)
{
    v4 v;
    std::memcpy (&v, p, 16);
    return v;
}
inline void store4 (float* p, v4 v) { std::memcpy (p, &v, 16); }

/** out[i][n] = (bias ? bias[n] : 0) + Σk a[i*lda + k] · w[k*ldw + n], i < rows (≤ 4). n 는 0..N. */
void gemm4 (const float* a, int lda, int rows, int K, const float* w, int ldw, int N, const float* bias, float* out, int ldo)
{
    const float* ar[4];
    for (int i = 0; i < 4; ++i)
        ar[i] = a + (size_t) juce::jmin (i, rows - 1) * (size_t) lda;
    int n = 0;
    for (; n + 16 <= N; n += 16)
    {
        v4 acc[4][4];
        for (int j = 0; j < 4; ++j)
        {
            const v4 b = bias != nullptr ? load4 (bias + n + 4 * j) : v4 { 0, 0, 0, 0 };
            acc[0][j] = acc[1][j] = acc[2][j] = acc[3][j] = b;
        }
        const float* wp = w + n;
        for (int k = 0; k < K; ++k, wp += ldw)
        {
            const v4 w0 = load4 (wp), w1 = load4 (wp + 4), w2 = load4 (wp + 8), w3 = load4 (wp + 12);
            for (int i = 0; i < 4; ++i)
            {
                const float s = ar[i][k];
                const v4 x = { s, s, s, s };
                acc[i][0] += x * w0;
                acc[i][1] += x * w1;
                acc[i][2] += x * w2;
                acc[i][3] += x * w3;
            }
        }
        for (int i = 0; i < rows; ++i)
            for (int j = 0; j < 4; ++j)
                store4 (out + (size_t) i * (size_t) ldo + n + 4 * j, acc[i][j]);
    }
    for (; n < N; ++n)
        for (int i = 0; i < rows; ++i)
        {
            float acc = bias != nullptr ? bias[n] : 0.0f;
            for (int k = 0; k < K; ++k)
                acc += ar[i][k] * w[(size_t) k * (size_t) ldw + n];
            out[(size_t) i * (size_t) ldo + n] = acc;
        }
}

/** 5×5, 보폭 2, "same" (앞에 1, 뒤에 2 채움). in [H][W][Cin] → out [H/2][W/2][Cout]. */
void conv5s2 (const float* in, int H, int W, int Cin, const Layer& L, int Cout, float* out, std::vector<float>& col)
{
    const int OH = H / 2, OW = W / 2, K = 25 * Cin;
    col.resize ((size_t) 4 * (size_t) K);
    for (int oy = 0; oy < OH; ++oy)
        for (int ox0 = 0; ox0 < OW; ox0 += 4)
        {
            const int rows = juce::jmin (4, OW - ox0);
            for (int i = 0; i < rows; ++i)
            {
                float* c = col.data() + (size_t) i * (size_t) K;
                for (int ky = 0; ky < 5; ++ky)
                {
                    const int iy = 2 * oy + ky - 1;
                    for (int kx = 0; kx < 5; ++kx, c += Cin)
                    {
                        const int ix = 2 * (ox0 + i) + kx - 1;
                        if (iy < 0 || iy >= H || ix < 0 || ix >= W)
                            std::fill (c, c + Cin, 0.0f);
                        else
                            std::memcpy (c, in + ((size_t) iy * (size_t) W + (size_t) ix) * (size_t) Cin, sizeof (float) * (size_t) Cin);
                    }
                }
            }
            gemm4 (col.data(), K, rows, K, L.w.data(), Cout, Cout, L.bias.data(), out + ((size_t) oy * (size_t) OW + (size_t) ox0) * (size_t) Cout, Cout);
        }
}

/** 전치 합성곱 5×5, 보폭 2, "same": in [H][W][Cin] → out [2H][2W] 의 채널 [off, off+Cout) (한 칸에 stride 개 채널).
    바이어스 · ELU · BN 까지. */
void deconv5s2 (const float* in, int H, int W, int Cin, const Layer& L, int Cout, float* out, int stride, int off, std::vector<float>& tmp)
{
    const int OH = 2 * H, OW = 2 * W, NN = 25 * Cout;
    for (size_t p = 0; p < (size_t) OH * (size_t) OW; ++p)
        std::fill (out + p * (size_t) stride + off, out + p * (size_t) stride + off + Cout, 0.0f);
    tmp.resize ((size_t) 4 * (size_t) NN);
    for (int iy = 0; iy < H; ++iy)
        for (int ix0 = 0; ix0 < W; ix0 += 4)
        {
            const int rows = juce::jmin (4, W - ix0);
            gemm4 (in + ((size_t) iy * (size_t) W + (size_t) ix0) * (size_t) Cin, Cin, rows, Cin, L.w.data(), NN, NN, nullptr, tmp.data(), NN);
            for (int i = 0; i < rows; ++i)
            {
                const float* t = tmp.data() + (size_t) i * (size_t) NN;
                for (int ky = 0; ky < 5; ++ky)
                {
                    const int oy = 2 * iy + ky - 1;
                    for (int kx = 0; kx < 5; ++kx, t += Cout)
                    {
                        const int ox = 2 * (ix0 + i) + kx - 1;
                        if (oy < 0 || oy >= OH || ox < 0 || ox >= OW)
                            continue;
                        float* o = out + ((size_t) oy * (size_t) OW + (size_t) ox) * (size_t) stride + off;
                        for (int c = 0; c < Cout; ++c)
                            o[c] += t[c];
                    }
                }
            }
        }
    for (size_t p = 0; p < (size_t) OH * (size_t) OW; ++p)
    {
        float* o = out + p * (size_t) stride + off;
        for (int c = 0; c < Cout; ++c)
        {
            auto v = o[c] + L.bias[(size_t) c];
            v = v > 0.0f ? v : std::expm1 (v);
            o[c] = v * L.scale[(size_t) c] + L.shift[(size_t) c];
        }
    }
}

/** 넷 하나를 돌릴 작업 공간 (약 45MB, 넷마다 하나) */
struct Work
{
    std::vector<float> E[6], act, mA, mB, last, col, tmp;
};

void runNet (const Net& net, const float* spec, float* out, Work& w, std::atomic<int>* steps = nullptr, const std::atomic<bool>* abort = nullptr)
{
    const float* in = spec;
    int H = T, W = F, C = 2;
    for (int l = 0; l < 6; ++l)
    {
        const auto oh = H / 2, ow = W / 2, oc = encC[l];
        auto& E = w.E[l];
        E.resize ((size_t) oh * (size_t) ow * (size_t) oc);
        conv5s2 (in, H, W, C, net.enc[l], oc, E.data(), w.col);
        if (steps != nullptr)
            ++*steps;
        if (abort != nullptr && abort->load())
            return;
        if (l < 5)
        {
            w.act.resize (E.size());
            const auto& L = net.enc[l];
            for (size_t p = 0; p < (size_t) oh * (size_t) ow; ++p)
                for (int c = 0; c < oc; ++c)
                {
                    const auto v = E[p * (size_t) oc + (size_t) c] * L.scale[(size_t) c] + L.shift[(size_t) c];
                    w.act[p * (size_t) oc + (size_t) c] = v > 0.0f ? v : std::expm1 (v);
                }
            in = w.act.data();
        }
        H = oh;
        W = ow;
        C = oc;
    }

    // 디코더: 그 층의 출력 앞에 같은 크기 인코더 출력(BN 전)을 붙인다
    const float* din = w.E[5].data();
    int dC = 512;
    std::vector<float>* bufs[2] = { &w.mA, &w.mB };
    for (int l = 0; l < 6; ++l)
    {
        const int oh = H * 2, ow = W * 2, oc = decC[l];
        if (l < 5)
        {
            const int skipC = encC[4 - l], stride = skipC + oc;
            auto& m = *bufs[l % 2];
            m.resize ((size_t) oh * (size_t) ow * (size_t) stride);
            const auto& skip = w.E[4 - l];
            for (size_t p = 0; p < (size_t) oh * (size_t) ow; ++p)
                std::memcpy (m.data() + p * (size_t) stride, skip.data() + p * (size_t) skipC, sizeof (float) * (size_t) skipC);
            deconv5s2 (din, H, W, dC, net.dec[l], oc, m.data(), stride, skipC, w.tmp);
            din = m.data();
            dC = stride;
        }
        else
        {
            w.last.resize ((size_t) oh * (size_t) ow);
            deconv5s2 (din, H, W, dC, net.dec[l], 1, w.last.data(), 1, 0, w.tmp);
        }
        if (steps != nullptr)
            ++*steps;
        if (abort != nullptr && abort->load())
            return;
        H = oh;
        W = ow;
    }

    // 마지막: 4×4, 팽창 2, "same" (앞뒤 3) → 시그모이드 마스크 × 입력
    const auto* x = w.last.data();
    const auto* k = net.finalW.data();
    for (int y = 0; y < T; ++y)
        for (int fx = 0; fx < F; ++fx)
        {
            float a0 = net.finalB[0], a1 = net.finalB[1];
            for (int ky = 0; ky < 4; ++ky)
            {
                const int iy = y + 2 * ky - 3;
                if (iy < 0 || iy >= T)
                    continue;
                for (int kx = 0; kx < 4; ++kx)
                {
                    const int ix = fx + 2 * kx - 3;
                    if (ix < 0 || ix >= F)
                        continue;
                    const auto v = x[(size_t) iy * F + (size_t) ix];
                    a0 += v * k[(ky * 4 + kx) * 2];
                    a1 += v * k[(ky * 4 + kx) * 2 + 1];
                }
            }
            const auto p = ((size_t) y * F + (size_t) fx) * 2;
            out[p] = spec[p] / (1.0f + std::exp (-a0));
            out[p + 1] = spec[p + 1] / (1.0f + std::exp (-a1));
        }
}

/** 44.1kHz 스테레오 32비트 float WAV 쓰기 */
std::unique_ptr<juce::AudioFormatWriter> makeWriter (const juce::File& file)
{
    auto out = std::make_unique<juce::FileOutputStream> (file);
    if (! out->openedOk())
        return {};
    std::unique_ptr<juce::OutputStream> stream = std::move (out);
    juce::WavAudioFormat wav;
    return wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (modelSampleRate).withNumChannels (2).withBitsPerSample (32)
                                            .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
}

/** 44.1kHz 가 아닌 소리를 44.1kHz 임시 파일로 */
bool resampleToTemp (juce::AudioFormatReader& in, const juce::File& to, const std::function<bool (float)>& progress)
{
    auto writer = makeWriter (to);
    if (writer == nullptr)
        return false;
    const auto ratio = in.sampleRate / modelSampleRate;
    constexpr int block = 16384;
    juce::AudioBuffer<float> src (2, block + 64), dst (2, (int) std::ceil (block / ratio) + 8);
    juce::WindowedSincInterpolator interp[2];
    juce::int64 pos = 0;
    // 보간기는 들어온 만큼 쓰지 않을 수 있어 남은 것을 앞으로 옮겨 이어 준다
    int carry = 0;
    while (pos < in.lengthInSamples || carry > 0)
    {
        const auto want = (int) std::min<juce::int64> (block - carry, std::max<juce::int64> (0, in.lengthInSamples - pos));
        if (want > 0)
        {
            in.read (&src, carry, want, pos, true, in.numChannels > 1);
            if (in.numChannels == 1)
                src.copyFrom (1, carry, src, 0, carry, want);
        }
        const auto end = pos + want >= in.lengthInSamples;
        auto avail = carry + want;
        if (end)
        {
            src.clear (avail, src.getNumSamples() - avail); // 끝에 조용한 꼬리
            avail = juce::jmin (src.getNumSamples(), avail + 32);
        }
        const auto outCount = juce::jmax (0, (int) ((avail - 8) / ratio));
        int used = 0;
        for (int c = 0; c < 2; ++c)
            used = interp[c].process (ratio, src.getReadPointer (c), dst.getWritePointer (c), outCount);
        writer->writeFromAudioSampleBuffer (dst, 0, outCount);
        carry = juce::jmax (0, avail - used);
        for (int c = 0; c < 2; ++c)
            std::memmove (src.getWritePointer (c), src.getReadPointer (c) + used, sizeof (float) * (size_t) carry);
        pos += want;
        if (end)
            break;
        if (progress && ! progress (0.05f * (float) pos / (float) std::max<juce::int64> (1, in.lengthInSamples)))
            return false;
    }
    return true;
}
} // namespace

void runNetForTest (const Model& model, int stem, const float* spec, float* out)
{
    Work w;
    runNet (model.nets[(size_t) stem], spec, out, w);
}

//==============================================================================
bool separate (const Model& model, juce::AudioFormatReader& source, const std::array<juce::File, numStems>& outs, const std::array<bool, numStems>& wanted,
               const Options& options, juce::String& error)
{
    // 44.1kHz 가 아니면 먼저 바꿔 둔다
    juce::TemporaryFile resampled (".wav");
    std::unique_ptr<juce::AudioFormatReader> resampledReader;
    juce::AudioFormatReader* reader = &source;
    if (std::abs (source.sampleRate - modelSampleRate) > 0.5)
    {
        if (! resampleToTemp (source, resampled.getFile(), options.progress))
        {
            error = "resample failed";
            return false;
        }
        juce::WavAudioFormat wav;
        resampledReader.reset (wav.createReaderFor (new juce::FileInputStream (resampled.getFile()), true));
        if (resampledReader == nullptr)
        {
            error = "resample failed";
            return false;
        }
        reader = resampledReader.get();
    }
    const auto length = reader->lengthInSamples;
    if (length <= 0)
    {
        error = "empty audio";
        return false;
    }

    std::array<std::unique_ptr<juce::AudioFormatWriter>, numStems> writers;
    juce::WavAudioFormat wav;
    for (int s = 0; s < numStems; ++s)
        if (wanted[(size_t) s])
        {
            outs[(size_t) s].deleteFile();
            writers[(size_t) s] = makeWriter (outs[(size_t) s]);
            if (writers[(size_t) s] == nullptr)
            {
                error = "cannot write " + outs[(size_t) s].getFileName();
                return false;
            }
        }

    // STFT 는 앞에 N 개의 0 을 붙인 신호에서 (Spleeter 와 같다)
    const auto padded = length + N;
    const auto frames = (int) ((padded + hop - 1) / hop);
    const auto segments = (frames + T - 1) / T;

    juce::dsp::FFT fft (fftOrder);
    std::vector<float> window ((size_t) N);
    for (int i = 0; i < N; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) N);

    // 한 조각(512프레임)의 복소 STFT: [프레임][채널][bins] 을 (re, im) 으로
    std::vector<float> stft ((size_t) T * 2 * bins * 2);
    std::vector<float> spec ((size_t) T * F * 2);
    std::array<std::vector<float>, numStems> netOut;
    for (auto& o : netOut)
        o.resize (spec.size());
    std::array<Work, numStems> work;

    // 출력 겹쳐 더하기: 한 조각 길이 + N
    const auto span = (size_t) T * hop;
    std::array<juce::AudioBuffer<float>, numStems> ola;
    for (auto& b : ola)
    {
        b.setSize (2, (int) (span + N));
        b.clear();
    }
    juce::int64 written = 0; // 실제 신호 기준으로 쓴 샘플 수

    juce::AudioBuffer<float> input (2, (int) ((T - 1) * hop + N));
    std::vector<float> fftBuf ((size_t) N * 2);
    std::vector<float> mask ((size_t) numStems * bins);

    auto threads = options.threads;
    if (threads <= 0)
        threads = juce::jlimit (1, (int) numStems, (int) std::thread::hardware_concurrency() - 1);
    juce::ThreadPool pool (juce::ThreadPoolOptions{}.withNumberOfThreads (threads).withThreadName ("Stems"));

    for (int seg = 0; seg < segments; ++seg)
    {
        // 1. 입력 읽기 (앞뒤 바깥은 0)
        const auto first = (juce::int64) seg * (juce::int64) span - N; // 실제 신호 기준 시작
        input.clear();
        {
            const auto from = std::max<juce::int64> (0, first), to = std::min<juce::int64> (length, first + input.getNumSamples());
            if (to > from)
            {
                reader->read (&input, (int) (from - first), (int) (to - from), from, true, reader->numChannels > 1);
                if (reader->numChannels == 1)
                    input.copyFrom (1, (int) (from - first), input, 0, (int) (from - first), (int) (to - from));
            }
        }

        // 2. STFT · 크기
        std::fill (spec.begin(), spec.end(), 0.0f);
        for (int t = 0; t < T; ++t)
        {
            const auto f = seg * T + t;
            float* st = stft.data() + (size_t) t * 2 * bins * 2;
            if (f >= frames)
            {
                std::fill (st, st + 2 * bins * 2, 0.0f);
                continue;
            }
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto* x = input.getReadPointer (ch) + t * hop;
                for (int i = 0; i < N; ++i)
                    fftBuf[(size_t) i] = x[i] * window[(size_t) i];
                fft.performRealOnlyForwardTransform (fftBuf.data(), true);
                std::memcpy (st + (size_t) ch * bins * 2, fftBuf.data(), sizeof (float) * bins * 2);
                for (int k = 0; k < F; ++k)
                    spec[((size_t) t * F + (size_t) k) * 2 + (size_t) ch] = std::hypot (fftBuf[(size_t) k * 2], fftBuf[(size_t) k * 2 + 1]);
            }
        }

        // 3. 넷 넷 (악기마다 하나, 나란히)
        std::atomic<int> done { 0 }, steps { 0 };
        std::atomic<bool> abort { false };
        juce::WaitableEvent finished;
        for (int s = 0; s < numStems; ++s)
            pool.addJob ([&, s]
            {
                runNet (model.nets[(size_t) s], spec.data(), netOut[(size_t) s].data(), work[(size_t) s], &steps, &abort);
                if (++done == numStems)
                    finished.signal();
            });
        // 층마다 진행을 알린다 (넷 넷 × 12층). 멈추라고 해도 넷은 이 조각을 끝내야 한다
        bool stopAsked = false;
        while (! finished.wait (100))
            if (options.progress && ! stopAsked)
                abort = stopAsked = ! options.progress (0.05f + 0.95f * ((float) seg + 0.97f * (float) steps.load() / (float) (numStems * 12)) / (float) segments);
        if (stopAsked)
        {
            error = "cancelled";
            for (int s = 0; s < numStems; ++s)
            {
                writers[(size_t) s].reset();
                if (wanted[(size_t) s])
                    outs[(size_t) s].deleteFile();
            }
            return false;
        }

        // 4. 마스크 · 역STFT · 겹쳐 더하기
        for (int t = 0; t < T; ++t)
        {
            const auto f = seg * T + t;
            if (f >= frames)
                break;
            for (int ch = 0; ch < 2; ++ch)
            {
                for (int k = 0; k < F; ++k)
                {
                    const auto p = ((size_t) t * F + (size_t) k) * 2 + (size_t) ch;
                    float e[numStems], sum = 1.0e-10f;
                    for (int s = 0; s < numStems; ++s)
                        sum += (e[s] = netOut[(size_t) s][p] * netOut[(size_t) s][p]);
                    for (int s = 0; s < numStems; ++s)
                        mask[(size_t) s * bins + (size_t) k] = (e[s] + 1.0e-10f / (float) numStems) / sum;
                }
                for (int s = 0; s < numStems; ++s)
                {
                    float high = 0.0f;
                    if (options.extendHighs)
                    {
                        for (int k = F - 128; k < F; ++k)
                            high += mask[(size_t) s * bins + (size_t) k];
                        high /= 128.0f;
                    }
                    for (int k = F; k < bins; ++k)
                        mask[(size_t) s * bins + (size_t) k] = high;
                }
                const float* st = stft.data() + ((size_t) t * 2 + (size_t) ch) * bins * 2;
                for (int s = 0; s < numStems; ++s)
                {
                    if (! wanted[(size_t) s])
                        continue;
                    const float* m = mask.data() + (size_t) s * bins;
                    for (int k = 0; k < bins; ++k)
                    {
                        fftBuf[(size_t) k * 2] = st[k * 2] * m[k];
                        fftBuf[(size_t) k * 2 + 1] = st[k * 2 + 1] * m[k];
                    }
                    fft.performRealOnlyInverseTransform (fftBuf.data());
                    float* o = ola[(size_t) s].getWritePointer (ch) + (size_t) t * hop;
                    for (int i = 0; i < N; ++i)
                        o[i] += fftBuf[(size_t) i] * window[(size_t) i] * (2.0f / 3.0f);
                }
            }
        }

        // 5. 다 된 부분(다음 조각의 프레임이 닿지 않는 앞쪽)을 파일로
        const auto paddedDone = (juce::int64) (seg + 1) * (juce::int64) span; // 앞에 붙인 0 포함
        const auto realDone = std::min<juce::int64> (length, paddedDone - N);
        const auto segStart = (juce::int64) seg * (juce::int64) span; // 이 조각 OLA 버퍼 0번 = 이 padded 위치
        if (realDone > written)
        {
            const auto from = (int) (written + N - segStart), count = (int) (realDone - written);
            for (int s = 0; s < numStems; ++s)
                if (writers[(size_t) s] != nullptr)
                    writers[(size_t) s]->writeFromAudioSampleBuffer (ola[(size_t) s], from, count);
            written = realDone;
        }
        for (auto& b : ola)
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = b.getWritePointer (ch);
                std::memmove (d, d + span, sizeof (float) * N);
                std::fill (d + N, d + span + N, 0.0f);
            }

        if (options.progress && ! options.progress (0.05f + 0.95f * (float) (seg + 1) / (float) segments))
        {
            error = "cancelled";
            for (int s = 0; s < numStems; ++s)
            {
                writers[(size_t) s].reset();
                if (wanted[(size_t) s])
                    outs[(size_t) s].deleteFile();
            }
            return false;
        }
    }
    for (auto& w : writers)
        if (w != nullptr)
            w->flush();
    return true;
}

} // namespace pd::stems
