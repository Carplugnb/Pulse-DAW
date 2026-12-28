#include "Session.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/master/PulseMaster.h"
#include "../plugins/loudness/PulseLoudness.h"

namespace pd
{

// 마스터링 도우미.
// 1) 믹스를 32비트로 한 번 렌더한다 (이미 있는 Pulse Master 는 잠시 끈다).
// 2) 라우드니스(BS.1770) · 트루 피크 · 옥타브별 에너지 · 좌우 차이를 잰다.
// 3) 옥타브 에너지를 "보통 팝 믹스" 곡선과 비교해 톤 4밴드를 반만 고치고(±3 dB), 피크와 음량 차이로 글루를, 좌우 차이로 넓이를 정한다.
// 4) 같은 Pulse Master 를 앱 안에서 렌더한 소리에 돌려 보며 입력 음량을 목표 LUFS 에 맞춘다 (렌더를 다시 하지 않는다).
// 5) 마스터에 넣는다 (있으면 바꿔 끼운다). 되돌리기 한 번이면 원래대로.

namespace
{
constexpr std::array<float, 9> octaveCentres { 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };
// 상업 팝·록 믹스의 평균 옥타브 에너지 (1 kHz 기준 dB). 대략적인 길잡이일 뿐이라 반만 따라간다.
constexpr std::array<float, 9> referenceCurve { 6.0f, 5.0f, 3.0f, 1.5f, 0.0f, -2.5f, -5.5f, -9.0f, -15.0f };

struct Measure
{
    float lufs = -70.0f, peakDb = -100.0f;
};

/** source 를 (process 가 있으면 거쳐) 미터에 흘려 통합 라우드니스와 트루 피크를 잰다. */
Measure measure (const juce::AudioBuffer<float>& source, double rate, juce::AudioProcessor* process)
{
    loudness::PulseLoudnessProcessor meter;
    constexpr int block = 512;
    meter.setPlayConfigDetails (2, 2, rate, block);
    meter.prepareToPlay (rate, block);
    if (process != nullptr)
    {
        process->setPlayConfigDetails (2, 2, rate, block);
        process->prepareToPlay (rate, block);
    }
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    const auto n = source.getNumSamples();
    // 처리 지연만큼 조용히 더 흘려 끝을 다 내보낸다
    const auto extra = process != nullptr ? process->getLatencySamples() : 0;
    for (int pos = 0; pos < n + extra; pos += block)
    {
        const auto len = juce::jmin (block, n + extra - pos);
        buffer.setSize (2, len, false, false, true);
        buffer.clear();
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto avail = juce::jlimit (0, len, n - pos);
            if (avail > 0)
                buffer.copyFrom (ch, 0, source, juce::jmin (ch, source.getNumChannels() - 1), pos, avail);
        }
        if (process != nullptr)
            process->processBlock (buffer, midi);
        meter.processBlock (buffer, midi);
    }
    if (process != nullptr)
        process->releaseResources();
    return { meter.integrated(), meter.truePeakDb() };
}

/** 옥타브별 에너지 (dB, 1 kHz 기준). 거의 없는 칸은 nan. */
std::array<float, 9> octaveLevels (const juce::AudioBuffer<float>& source, double rate)
{
    constexpr int order = 12, size = 1 << order;
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann, false);
    std::vector<float> data ((size_t) size * 2);
    std::vector<double> power ((size_t) size / 2 + 1, 0.0);
    const auto n = source.getNumSamples();
    const auto channels = source.getNumChannels();
    // 긴 곡은 골고루 최대 600조각만 본다
    const auto frames = juce::jmax (1, n / size);
    const auto step = juce::jmax (1, frames / 600);
    for (int f = 0; f < frames; f += step)
    {
        std::fill (data.begin(), data.end(), 0.0f);
        for (int i = 0; i < size; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                v += source.getSample (ch, f * size + i);
            data[(size_t) i] = v / (float) channels;
        }
        window.multiplyWithWindowingTable (data.data(), (size_t) size);
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        for (size_t k = 0; k < power.size(); ++k)
            power[k] += (double) data[k] * data[k];
    }
    std::array<double, 9> bands {};
    for (size_t b = 0; b < octaveCentres.size(); ++b)
    {
        const auto lo = octaveCentres[b] / std::sqrt (2.0f), hi = octaveCentres[b] * std::sqrt (2.0f);
        for (size_t k = 1; k < power.size(); ++k)
        {
            const auto hz = (double) k * rate / size;
            if (hz >= lo && hz < hi && hz < rate * 0.48)
                bands[b] += power[k];
        }
    }
    std::array<float, 9> db {};
    const auto ref = bands[4] > 0.0 ? bands[4] : 1.0e-20;
    const auto loudest = *std::max_element (bands.begin(), bands.end());
    for (size_t b = 0; b < bands.size(); ++b)
        db[b] = bands[b] > loudest * 1.0e-5 && bands[b] > 0.0 ? (float) (10.0 * std::log10 (bands[b] / ref)) : std::numeric_limits<float>::quiet_NaN();
    return db;
}

void setPlan (master::PulseMasterProcessor& p, const Session::MasterPlan& plan)
{
    p.input() = plan.input;
    p.low() = plan.low;
    p.mid() = plan.mid;
    p.presence() = plan.presence;
    p.air() = plan.air;
    p.glue() = plan.glue;
    p.width() = plan.width;
    p.ceiling() = plan.ceilingDb;
}

master::PulseMasterProcessor* innerMaster (te::Plugin* plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        if (auto* wrapped = dynamic_cast<WrappedProcessor*> (ext->getAudioPluginInstance()))
            return dynamic_cast<master::PulseMasterProcessor*> (&wrapped->inner());
    return nullptr;
}
} // namespace

std::array<float, 9> Session::toneAgainstPop (const juce::AudioBuffer<float>& source, double rate)
{
    auto levels = octaveLevels (source, rate);
    float mean = 0.0f;
    int counted = 0;
    for (size_t b = 0; b < levels.size(); ++b)
        if (! std::isnan (levels[b]))
        {
            levels[b] -= referenceCurve[b];
            mean += levels[b];
            ++counted;
        }
    for (auto& l : levels)
        l -= counted > 0 ? mean / (float) counted : 0.0f; // nan 은 nan 으로 남는다
    return levels;
}

Session::MasterPlan Session::planMaster (const juce::AudioBuffer<float>& source, double rate, float targetLufs, float ceilingDb)
{
    MasterPlan plan;
    plan.targetLufs = targetLufs;
    plan.ceilingDb = ceilingDb;
    if (source.getNumSamples() < (int) (rate * 1.0) || source.getNumChannels() == 0)
    {
        plan.error = juce::String::fromUTF8 ("곡이 너무 짧아요 (1초 넘게 필요해요).");
        return plan;
    }
    const auto before = measure (source, rate, nullptr);
    plan.beforeLufs = before.lufs;
    plan.beforePeakDb = before.peakDb;
    if (before.lufs < -60.0f)
    {
        plan.error = juce::String::fromUTF8 ("곡에 소리가 거의 없어요.");
        return plan;
    }

    // 톤: 보통 곡선과의 차이를 반만 고친다
    const auto levels = toneAgainstPop (source, rate);
    for (size_t b = 0; b < levels.size(); ++b)
        plan.bandDeviation[b] = std::isnan (levels[b]) ? 0.0f : levels[b];
    const auto fix = [&plan, &levels] (std::initializer_list<int> bands)
    {
        float sum = 0.0f;
        int n = 0;
        for (auto b : bands)
            if (! std::isnan (levels[(size_t) b]))
            {
                sum += plan.bandDeviation[(size_t) b];
                ++n;
            }
        if (n == 0)
            return 0.0f;
        const auto v = -0.5f * sum / (float) n;
        return std::abs (v) < 0.5f ? 0.0f : juce::jlimit (-3.0f, 3.0f, std::round (v * 2.0f) / 2.0f);
    };
    plan.low = fix ({ 0, 1 });
    plan.mid = fix ({ 3, 4 });
    plan.presence = fix ({ 5, 6 });
    plan.air = fix ({ 7, 8 });

    // 글루: 피크와 평균 음량의 차이가 클수록 (아직 덜 다듬은 믹스) 조금 더
    const auto plr = before.peakDb - before.lufs;
    plan.glue = plr > 18.0f ? 0.45f : plr > 14.0f ? 0.3f : plr > 10.0f ? 0.2f : 0.1f;

    // 넓이: 좌우 차이 (사이드 / 미드 에너지)
    if (source.getNumChannels() >= 2)
    {
        double mid = 0.0, side = 0.0;
        const auto* l = source.getReadPointer (0);
        const auto* r = source.getReadPointer (1);
        for (int i = 0; i < source.getNumSamples(); ++i)
        {
            const auto m = 0.5 * (l[i] + r[i]), s = 0.5 * (l[i] - r[i]);
            mid += m * m;
            side += s * s;
        }
        const auto ratio = mid > 0.0 ? side / mid : 0.0;
        plan.width = ratio < 0.005 ? 1.0f          // 모노 믹스는 그대로
                   : ratio < 0.06 ? 1.12f          // 좁으면 조금 넓게
                   : ratio > 0.6 ? 0.9f            // 너무 벌어졌으면 모은다 (모노에서 빠지는 소리)
                                 : 1.0f;
    }

    // 입력 음량: 같은 처리를 돌려 보며 목표에 맞춘다
    plan.input = juce::jlimit (-12.0f, 24.0f, targetLufs - before.lufs);
    master::PulseMasterProcessor proc;
    Measure after;
    for (int round = 0; round < 6; ++round)
    {
        setPlan (proc, plan);
        after = measure (source, rate, &proc);
        const auto error = targetLufs - after.lufs;
        if (std::abs (error) < 0.25f)
            break;
        // 리미터가 많이 누를수록 입력을 올려도 음량이 덜 오른다: 조금 더 밀어 준다
        plan.input = juce::jlimit (-12.0f, 24.0f, plan.input + error * (error > 0.0f ? 1.3f : 1.0f));
        if (plan.input >= 24.0f && error > 0.0f)
            break;
    }
    plan.afterLufs = after.lufs;
    plan.afterPeakDb = after.peakDb;
    plan.ok = true;
    return plan;
}

te::Plugin* Session::masterChainPlugin() const
{
    if (edit_ == nullptr)
        return nullptr;
    for (auto* p : edit_->getMasterPluginList())
        if (builtInIdOf (*p) == "pulse-master")
            return p;
    return nullptr;
}

bool readRendered (const juce::File& file, juce::AudioBuffer<float>& audio, double& rate)
{
    juce::AudioFormatManager formats; // 뒤의 스레드에서도 읽는다: 엔진의 것을 빌리지 않는다
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;
    rate = reader->sampleRate;
    audio.setSize (2, (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (rate * 60 * 20)));
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, reader->numChannels > 1);
    if (reader->numChannels == 1)
        audio.copyFrom (1, 0, audio, 0, 0, audio.getNumSamples());
    return true;
}

/** 마스터 볼륨(페이더 · 팬)은 마스터 체인 뒤에 걸리므로, 렌더한 소리에서 빼고 듣고 목표에서도 뺀다. 어느 스레드에서나 */
static Session::MasterPlan planBefore (juce::AudioBuffer<float>& audio, double rate, float targetLufs, float ceilingDb, float postL, float postR)
{
    const auto postLoudDb = juce::Decibels::gainToDecibels (std::sqrt (0.5f * (postL * postL + postR * postR)), -100.0f);
    const auto postPeakDb = juce::Decibels::gainToDecibels (juce::jmax (postL, postR), -100.0f);
    if (postL > 1.0e-4f && postR > 1.0e-4f)
    {
        audio.applyGain (0, 0, audio.getNumSamples(), 1.0f / postL);
        audio.applyGain (1, 0, audio.getNumSamples(), 1.0f / postR);
    }
    auto plan = Session::planMaster (audio, rate, targetLufs - postLoudDb, ceilingDb - juce::jmax (0.0f, postPeakDb));
    if (! plan.ok)
        return plan;
    plan.targetLufs = targetLufs;
    plan.ceilingDb = ceilingDb;
    plan.beforeLufs += postLoudDb;
    plan.beforePeakDb += postPeakDb;
    plan.afterLufs += postLoudDb;
    plan.afterPeakDb += postPeakDb;
    return plan;
}

static std::pair<float, float> gainAfterMaster (te::Edit& edit)
{
    float l = 1.0f, r = 1.0f;
    if (auto vp = edit.getMasterVolumePlugin())
        te::getGainsFromVolumeFaderPositionAndPan (vp->getSliderPos(), vp->getPan(), vp->getPanLaw(), l, r);
    return { std::abs (l), std::abs (r) };
}

/** 마스터에 넣는다 (있던 것은 같은 자리에서 바꿔 끼운다: 되돌리면 예전 값이 그대로 돌아온다) */
void Session::useMasterPlan (MasterPlan& plan)
{
    newTransaction ("Mastering assistant"); // 만들기 앞에: 엔진은 플러그인을 만들면서도 되돌릴 것을 적는다 (createExternal)
    const auto* info = findBuiltIn ("pulse-master");
    auto created = info != nullptr ? createExternal (describe (*info)) : nullptr;
    auto* proc = innerMaster (created.get());
    if (proc == nullptr)
    {
        plan.ok = false;
        plan.error = juce::String::fromUTF8 ("Pulse Master 를 만들지 못했어요.");
        return;
    }
    auto& list = edit_->getMasterPluginList();
    int index = -1;
    if (auto* existing = masterChainPlugin())
    {
        index = list.indexOf (existing);
        existing->deleteFromParent();
    }
    if (index < 0)
    {
        // 레벨 미터 앞 (미터는 끝에서 최종 소리를 본다)
        index = list.size();
        for (int i = 0; i < list.size(); ++i)
            if (dynamic_cast<te::LevelMeterPlugin*> (list[i]) != nullptr)
            {
                index = i;
                break;
            }
    }
    setPlan (*proc, plan);
    const auto [l, r] = gainAfterMaster (*edit_);
    proc->ceiling() = plan.ceilingDb - juce::jmax (0.0f, juce::Decibels::gainToDecibels (juce::jmax (l, r), -100.0f));
    // 값을 먼저 적고 넣는다. 거꾸로 하면, 되돌리고 1초쯤 뒤에 다시 할 때 (엔진이 지운 플러그인을 새로 만들 때) 적힌 값이 아직 없어 기본값으로 살아난다
    static_cast<te::Plugin*> (created.get())->flushPluginStateToValueTree();
    list.insertPlugin (created, index, nullptr);
}

/** 마스터링할 소리를 렌더하는 동안 이미 있는 Pulse Master 는 빼고 듣는다 */
struct Session::MasterBypass
{
    explicit MasterBypass (te::Plugin* p) : plugin (p), wasOn (p != nullptr && p->isEnabled())
    {
        if (plugin != nullptr)
            plugin->setEnabled (false);
    }
    ~MasterBypass()
    {
        if (plugin != nullptr)
            plugin->setEnabled (wasOn);
    }
    te::Plugin::Ptr plugin;
    const bool wasOn;
};

static Session::ExportOptions masterListening()
{
    Session::ExportOptions o;
    o.bitDepth = 32;
    o.tailSeconds = 1.0;
    return o;
}

Session::MasterPlan Session::masterAssist (float targetLufs, float ceilingDb)
{
    MasterPlan plan;
    plan.targetLufs = targetLufs;
    if (edit_ == nullptr)
        return plan;
    if (isPlaying())
        togglePlay();

    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pulse-master-listen", ".wav");
    const auto rendered = [&] { const MasterBypass bypass (masterChainPlugin()); return exportAudio (temp, masterListening()); }();
    if (! rendered)
    {
        plan.error = juce::String::fromUTF8 ("곡을 렌더하지 못했어요.");
        return plan;
    }
    juce::AudioBuffer<float> audio;
    double rate = 44100.0;
    const auto readable = readRendered (temp, audio, rate);
    temp.deleteFile();
    if (! readable)
    {
        plan.error = juce::String::fromUTF8 ("렌더한 소리를 읽지 못했어요.");
        return plan;
    }
    const auto [l, r] = gainAfterMaster (*edit_);
    plan = planBefore (audio, rate, targetLufs, ceilingDb, l, r);
    if (plan.ok)
        useMasterPlan (plan);
    return plan;
}

void Session::startMasterAssist (float targetLufs, float ceilingDb, std::function<void (MasterPlan)> done)
{
    if (isPlaying())
        togglePlay();
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pulse-master-listen", ".wav");
    auto bypass = std::make_shared<std::optional<MasterBypass>>();
    bypass->emplace (masterChainPlugin());
    startExport (temp, masterListening(), false, [this, temp, targetLufs, ceilingDb, bypass, done = std::move (done)] (juce::Array<juce::File> files, juce::String error) mutable
    {
        bypass->reset();
        if (files.isEmpty())
        {
            temp.deleteFile();
            MasterPlan plan;
            plan.stopped = error.isEmpty();
            plan.error = plan.stopped ? juce::String::fromUTF8 ("멈췄어요 · 곡은 그대로예요") : error;
            done (plan);
            return;
        }
        // 재고 맞춰 보는 일(같은 처리를 여섯 번까지 돌린다)은 뒤에서
        juce::Thread::launch ([this, temp, targetLufs, ceilingDb, gains = gainAfterMaster (*edit_), alive = alive_, done = std::move (done)]() mutable
        {
            MasterPlan plan;
            juce::AudioBuffer<float> audio;
            double rate = 44100.0;
            if (alive->load() && readRendered (temp, audio, rate))
                plan = planBefore (audio, rate, targetLufs, ceilingDb, gains.first, gains.second);
            else
                plan.error = juce::String::fromUTF8 ("렌더한 소리를 읽지 못했어요.");
            temp.deleteFile();
            juce::MessageManager::callAsync ([this, plan, alive, done = std::move (done)]() mutable
            {
                if (! alive->load())
                    return;
                if (plan.ok)
                    useMasterPlan (plan);
                done (plan);
            });
        });
    });
}

} // namespace pd
