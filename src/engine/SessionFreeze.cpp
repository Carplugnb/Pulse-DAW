// 얼리기 (Freeze): 뒤에서 렌더하기 · 자동 프리즈 · 트랙 CPU 재기
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "Metronome.h"
#include "VoiceScore.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

//==============================================================================
static const juce::Identifier autoFrozenId { "pdAutoFrozen" };

juce::File Session::freezeFolder() const
{
    // 프로젝트 파일 이름으로 (이름을 바꾸면 같이 옮기고, 지우면 같이 지운다)
    return folder_.getChildFile (".freeze").getChildFile (file_.getFileNameWithoutExtension());
}

/** 엔진은 얼린 파일을 자기 임시 폴더(앱을 닫으면 지움)에서 찾고, 불러오는 순간 없으면 녹여 버린다.
    그래서 프로젝트 쪽(.freeze/<이름>)에 사본을 두고, 프로젝트를 열기 전에 엔진이 찾을 자리로 되돌려 둔다. */
te::ProjectItemID Session::stableEditId (const juce::File& editFile)
{
    const auto hash = (juce::uint32) editFile.getFullPathName().hashCode();
    return te::ProjectItemID ("0/" + juce::String::toHexString ((int) (hash & 0x7fffffff)));
}

void Session::restoreFreezeFiles (const juce::File& editFile, const te::ProjectItemRef& ref)
{
    const auto store = folder_.getChildFile (".freeze").getChildFile (editFile.getFileNameWithoutExtension());
    if (! store.isDirectory())
        return;

    const auto target = engine_.getTemporaryFileManager().getTempDirectory().getChildFile ("edit_" + ref.toIDForFilename());
    target.createDirectory();
    for (auto& f : store.findChildFiles (juce::File::findFiles, false, "*.freeze"))
        if (const auto dest = target.getChildFile (f.getFileName()); ! dest.existsAsFile())
            f.copyFileTo (dest);
}

void Session::prepareFreezeFolder()
{
    // 0.21 까지는 다른 트랙을 듣는 이펙트까지, 그 트랙 없이 굳혔다: 눌려야 할 소리가 눌리지 않은 채다
    const auto deaf = [this] (te::AudioTrack& t)
    {
        for (auto* p : t.pluginList.getPlugins())
        {
            if (dynamic_cast<te::FreezePointPlugin*> (p) != nullptr)
                break;
            if (sidechainSource (*p) != nullptr)
                return true;
        }
        return false;
    };
    for (auto* t : tracks())
        if (t->isFrozen (te::Track::individualFreeze) && (deaf (*t) || ! te::TemporaryFileManager::getFreezeFileForTrack (*t).existsAsFile()))
            setTrackFrozen (*t, false); // 파일을 잃었어도 녹인다 (소리가 비지 않게)
}

int Session::freezeIndex (te::AudioTrack& t) const
{
    const auto& list = t.pluginList;
    int i = 0;
    for (; i < list.size() && dynamic_cast<te::VolumeAndPanPlugin*> (list[i]) == nullptr; ++i)
        if (sidechainSource (*list[i]) != nullptr)
        {
            auto* instrument = instrumentOf (t);
            return i == 0 || (instrument != nullptr && list.indexOf (instrument) >= i) ? -1 : i;
        }
    return i;
}

juce::String Session::whyNotFreeze (te::AudioTrack& t) const
{
    if (t.getOutput().getDestinationTrack() != nullptr)
        return juce::String::fromUTF8 ("다른 트랙으로 보내는 트랙은 얼릴 수 없어요");
    if (t.getClips().isEmpty())
        return juce::String::fromUTF8 ("얼릴 클립이 없어요");
    if (freezeIndex (t) < 0)
        return juce::String::fromUTF8 ("다른 트랙을 듣고 움직이는 이펙트가 맨 앞이라 미리 만들어 둘 소리가 없어요");
    return {};
}

bool Session::isTrackFrozen (te::AudioTrack& t) const { return t.isFrozen (te::Track::individualFreeze); }
bool Session::isAutoFrozen (te::AudioTrack& t) const { return isTrackFrozen (t) && (bool) t.state.getProperty (autoFrozenId, false); }

juce::Result Session::setTrackFrozen (te::AudioTrack& t, bool frozen, bool automatic)
{
    if (frozen == isTrackFrozen (t))
        return juce::Result::ok();

    if (frozen)
    {
        if (inputMonitorTrack() == &t)
            setInputMonitor (nullptr); // 얼리면 이펙트를 거치지 않으니 입력 듣기는 끈다
        if (isPlaying() || recording_)
            edit_->getTransport().stop (false, true);
        allPreviewNotesOff();
        freezeFolder().createDirectory();
        const auto r = t.setFrozen (true, te::Track::individualFreeze);
        if (r.failed())
            return r;
        // 프로젝트 쪽에 사본 (다음에 열 때 다시 렌더하지 않게)
        const auto rendered = te::TemporaryFileManager::getFreezeFileForTrack (t);
        rendered.copyFileTo (freezeFolder().getChildFile (rendered.getFileName()));
        if (automatic)
            t.state.setProperty (autoFrozenId, true, nullptr);
    }
    else
    {
        t.unfreeze (te::Track::individualFreeze);
        t.removeFreezePoint(); // 엔진은 볼륨 바로 앞의 것만 치운다
        const auto rendered = te::TemporaryFileManager::getFreezeFileForTrack (t);
        freezeFolder().getChildFile (rendered.getFileName()).deleteFile();
        rendered.deleteFile();
        t.state.removeProperty (autoFrozenId, nullptr);
    }

    edit_->getTransport().ensureContextAllocated();
    return juce::Result::ok();
}

//==============================================================================
// 뒤에서 얼리기

namespace
{
    // AudioTrack은 자기 상태 트리의 리스너다 (보호된 부모). frozenIndividually를 바꾸면 그 자리에서 렌더를 시작하므로,
    // 이미 렌더한 파일을 끼울 때는 이 리스너만 빼고 알린다 (캐시 값·재생 그래프 쪽은 그대로 알림을 받는다).
    struct TrackListenerAccess : te::AudioTrack
    {
        static juce::ValueTree::Listener* of (te::AudioTrack& t) { return &t; }
    };

    juce::int64 trackFingerprint (te::AudioTrack& t)
    {
        // 플러그인의 지금 상태를 트리에 담은 뒤 비교한다 (렌더 시작·끝 둘 다 같은 방법으로)
        for (auto* p : t.pluginList.getPlugins())
            p->flushPluginStateToValueTree();
        return t.state.toXmlString().hashCode64();
    }
}

juce::Result Session::startFreeze (te::AudioTrack& t, bool automatic, int attempt)
{
    PD_PERF ("session.startFreeze");
    if (isTrackFrozen (t) || isFreezing (t))
        return juce::Result::ok();
    if (inputMonitorTrack() == &t)
    {
        if (automatic)
            return juce::Result::fail (juce::String::fromUTF8 ("입력을 듣고 있는 트랙은 얼리지 않아요"));
        setInputMonitor (nullptr);
    }
    if (const auto why = whyNotFreeze (t); why.isNotEmpty())
        return juce::Result::fail (why);

    // 지금 플러그인 상태를 트리에 담아 복사한다 (트랙 하나 + 마스터만 남겨 가볍게)
    voiceFeeder_->flush();
    edit_->flushState();
    auto copy = edit_->state.createCopy();
    const auto id = t.itemID;
    for (int i = copy.getNumChildren(); --i >= 0;)
    {
        auto child = copy.getChild (i);
        if (child.hasType (te::IDs::TRACK) || child.hasType (te::IDs::FOLDERTRACK))
        {
            if (te::EditItemID::fromID (child) != id)
                copy.removeChild (i, nullptr);
            else
                child.removeProperty (te::IDs::playSlotClips, nullptr); // 얼리는 것은 편곡의 소리 (Loop Grid 칸을 틀고 있어도)
        }
    }
    auto masterPlugins = copy.getChildWithName (te::IDs::MASTERPLUGINS);
    if (masterPlugins.isValid())
        masterPlugins.removeAllChildren (nullptr);

    // 그 트랙: 소리 나게(뮤트·솔로 풀기), 얼림 지점부터 뒤는 끄기 (얼린 뒤에도 그것들은 살아서 돈다. 보통은 볼륨·팬부터)
    auto* firstLive = t.pluginList[freezeIndex (t)];
    for (int i = 0; i < copy.getNumChildren(); ++i)
    {
        auto track = copy.getChild (i);
        if (! track.hasType (te::IDs::TRACK))
            continue;
        track.setProperty (te::IDs::mute, false, nullptr);
        track.setProperty (te::IDs::solo, false, nullptr);
        bool live = false;
        for (int p = 0; p < track.getNumChildren(); ++p)
        {
            auto plugin = track.getChild (p);
            if (! plugin.hasType (te::IDs::PLUGIN))
                continue;
            live = live || (firstLive != nullptr && te::EditItemID::fromID (plugin) == firstLive->itemID);
            if (live)
                plugin.setProperty (te::IDs::enabled, false, nullptr);
        }
    }

    auto job = std::make_unique<FreezeJob>();
    job->trackId = id;
    job->automatic = automatic;
    job->attempt = attempt;
    job->fingerprint = trackFingerprint (t);
    freezeFolder().createDirectory();
    job->output = freezeFolder().getChildFile (".rendering-" + id.toString() + ".wav");
    job->output.deleteFile();

    const auto file = file_;
    job->renderEdit = te::Edit::createEdit (te::Edit::Options { engine_, copy, te::ProjectItemRef (te::ProjectItemID::createNewID (te::ProjectID (0))),
                                                                te::Edit::forRendering, nullptr, 0, [file] { return file; } });
    if (job->renderEdit == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("얼릴 복사본을 만들지 못했어요"));
    auto* renderTrack = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*job->renderEdit, id));
    if (renderTrack == nullptr)
        return juce::Result::fail (juce::String::fromUTF8 ("얼릴 트랙을 찾지 못했어요"));

    auto& dm = engine_.getDeviceManager();
    te::Renderer::Parameters r (*job->renderEdit);
    juce::BigInteger tracks;
    tracks.setBit (renderTrack->getIndexInEditTrackList());
    r.tracksToDo = tracks;
    r.destFile = job->output;
    r.audioFormat = engine_.getAudioFileFormatManager().getFrozenFileFormat();
    r.blockSizeForAudio = juce::jmax (256, dm.getBlockSize());
    r.sampleRateForAudio = dm.getSampleRate();
    r.time = { {}, renderTrack->getLengthIncludingInputTracks() };
    juce::Array<te::EditItemID> ids { id };
    r.endAllowance = te::RenderOptions::findEndAllowance (*job->renderEdit, &ids, nullptr);
    r.canRenderInMono = true;
    r.mustRenderInMono = false;
    r.usePlugins = true;
    r.useMasterPlugins = false;

    auto* raw = job.get();
    job->handle = te::EditRenderer::render (r, [raw] (tl::expected<juce::File, std::string> result)
    {
        // 렌더 스레드에서 불린다: 표시만 하고 마무리는 메시지 스레드(pollFreezeJobs)에서
        const juce::ScopedLock sl (raw->lock);
        raw->ok = result.has_value();
        if (! result.has_value())
            raw->error = juce::String (result.error());
        raw->finished = true;
    });

    freezeJobs_[id] = std::move (job);
    return juce::Result::ok();
}

bool Session::isFreezing (te::AudioTrack& t) const { return freezeJobs_.count (t.itemID) > 0; }

float Session::freezeProgress (te::AudioTrack& t) const
{
    const auto it = freezeJobs_.find (t.itemID);
    if (it == freezeJobs_.end())
        return -1.0f;
    return it->second->finished ? 1.0f : (it->second->handle != nullptr ? it->second->handle->getProgress() : 0.0f);
}

void Session::cancelFreeze (te::AudioTrack& t)
{
    const auto it = freezeJobs_.find (t.itemID);
    if (it == freezeJobs_.end())
        return;
    auto job = std::move (it->second);
    freezeJobs_.erase (it);
    if (job->handle != nullptr)
        job->handle->cancel();
    job->handle.reset();     // 렌더 스레드가 끝날 때까지 기다린다
    job->renderEdit.reset(); // 메시지 스레드에서 치운다
    job->output.deleteFile();
}

void Session::cancelAllFreezeJobs()
{
    for (auto* t : edit_ != nullptr ? tracks() : juce::Array<te::AudioTrack*>())
        cancelFreeze (*t);
    for (auto& [id, job] : freezeJobs_)
    {
        if (job->handle != nullptr)
            job->handle->cancel();
        job->handle.reset();
        job->renderEdit.reset();
        job->output.deleteFile();
    }
    freezeJobs_.clear();
}

int Session::pollFreezeJobs()
{
    int done = 0;
    for (auto it = freezeJobs_.begin(); it != freezeJobs_.end();)
    {
        auto& job = *it->second;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, job.trackId));

        // 자동으로 얼리던 트랙을 사용자가 고르면 그만둔다 (지금 만지는 트랙이다)
        const auto abandon = t == nullptr || (job.automatic && job.trackId == selectedTrackId_);
        if (! abandon && ! job.finished)
        {
            ++it;
            continue;
        }

        auto owned = std::move (it->second);
        it = freezeJobs_.erase (it);
        owned->handle.reset();
        owned->renderEdit.reset();
        ++done;

        const auto skipForAWhile = [this, &owned]
        {
            if (owned->automatic)
                autoFreezeSkipUntilMs_[owned->trackId] = juce::Time::getMillisecondCounterHiRes() + 600000.0;
        };
        if (abandon)
        {
            owned->output.deleteFile();
            skipForAWhile();
            continue;
        }

        // 렌더하는 동안 트랙이 바뀌었으면 그 파일은 버린다 (손으로 얼린 것은 바뀐 상태로 다시 얼린다)
        if (owned->ok && trackFingerprint (*t) != owned->fingerprint)
        {
            owned->output.deleteFile();
            skipForAWhile();
            if (! owned->automatic && owned->attempt < 2)
                startFreeze (*t, false, owned->attempt + 1);
            else if (! owned->automatic && onFreezeFinished)
                onFreezeFinished (*t, false, juce::String::fromUTF8 ("트랙이 계속 바뀌어서 얼리지 못했어요"));
            continue;
        }

        const auto ok = owned->ok && adoptFreezeFile (*t, owned->output, owned->automatic);
        owned->output.deleteFile();
        if (! ok)
            skipForAWhile();
        if (onFreezeFinished)
            onFreezeFinished (*t, ok, ok ? juce::String() : (owned->error.isNotEmpty() ? owned->error : juce::String::fromUTF8 ("얼리지 못했어요")));
    }
    return done;
}

bool Session::adoptFreezeFile (te::AudioTrack& t, const juce::File& rendered, bool automatic)
{
    if (! rendered.existsAsFile() || rendered.getSize() == 0)
        return false;

    const auto freezeFile = te::TemporaryFileManager::getFreezeFileForTrack (t);
    freezeFile.getParentDirectory().createDirectory();
    freezeFile.deleteFile();
    if (! rendered.copyFileTo (freezeFile))
        return false;
    freezeFile.copyFileTo (freezeFolder().getChildFile (freezeFile.getFileName()));

    // 얼림 지점(FreezePoint)을 둔다. Tracktion은 얼린 트랙에 얼림 지점이 없으면 바로 녹여 버린다.
    t.removeFreezePoint();
    const auto index = freezeIndex (t);
    if (index < 0)
        return false;
    t.pluginList.insertPlugin (te::FreezePointPlugin::create(), index);

    // 얼림 지점 앞의 플러그인(악기·이펙트)은 쉬게 하고, 트랙은 얼었다고 표시한다 (다시 렌더하지 않게 트랙 리스너만 빼고)
    for (auto* p : t.pluginList.getPlugins())
    {
        if (dynamic_cast<te::FreezePointPlugin*> (p) != nullptr)
            break;
        p->setFrozen (true);
    }
    t.state.setPropertyExcludingListener (TrackListenerAccess::of (t), te::IDs::frozenIndividually, true, nullptr);
    if (automatic)
        t.state.setProperty (autoFrozenId, true, nullptr);
    t.changed();
    edit_->restartPlayback();
    return isTrackFrozen (t);
}

double Session::measuredTrackCpu (te::AudioTrack& t) const
{
    const auto it = trackCpu_.find (t.itemID);
    return it != trackCpu_.end() ? it->second : 0.0;
}

void Session::setMeasuredTrackCpuForTesting (te::AudioTrack& t, double cpu) { trackCpu_[t.itemID] = cpu; }

void Session::ageTimersForTesting (double seconds)
{
    const auto past = juce::Time::getMillisecondCounterHiRes() - seconds * 1000.0;
    stoppedSinceMs_ = lastEditChangeMs_ = past;
    lastAutoFreezeMs_ = 0.0;
}

void Session::sampleTrackCpu()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();

    // 되돌리기 기록이 늘면 프로젝트를 고친 것
    const auto units = edit_->getUndoManager().getNumberOfUnitsTakenUpByStoredCommands();
    if (units != lastUndoUnits_)
    {
        lastUndoUnits_ = units;
        lastEditChangeMs_ = now;
    }

    if (! isPlaying())
    {
        if (stoppedSinceMs_ <= 0.0)
            stoppedSinceMs_ = now;
        return;
    }
    stoppedSinceMs_ = 0.0;

    for (auto* t : tracks())
    {
        if (isTrackFrozen (*t))
            continue;
        double cpu = 0.0;
        for (auto* p : t->pluginList.getPlugins())
            cpu += p->getCpuUsage();
        auto& slot = trackCpu_[t->itemID];
        slot = juce::jmax (cpu, slot * 0.98); // 가장 높았던 값을 기억하되 천천히 잊는다
    }
}

te::AudioTrack* Session::autoFreezeTick (double userIdleSeconds, const AutoFreezeRules& rules)
{
    if (! autoFreeze_ || isPlaying() || recording_ || edit_ == nullptr || ! freezeJobs_.empty())
        return nullptr; // 한 번에 하나씩 (뒤에서 얼리는 중이면 기다린다)

    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto secondsSince = [now] (double ms) { return juce::exactlyEqual (ms, 0.0) ? 0.0 : (now - ms) / 1000.0; }; // 0: 아직 없던 일
    if (userIdleSeconds < rules.idleSeconds || secondsSince (stoppedSinceMs_) < rules.stoppedSeconds
        || secondsSince (lastEditChangeMs_) < rules.unchangedSeconds
        || (lastAutoFreezeMs_ > 0.0 && secondsSince (lastAutoFreezeMs_) < 10.0))
        return nullptr;

    // 가장 무거운 트랙 하나 (고른 트랙·이미 얼린 트랙·입력을 듣고 있는 트랙·렌더가 오래 걸릴 트랙은 빼고)
    te::AudioTrack* best = nullptr;
    double bestCpu = 0.0;
    auto* monitored = inputMonitorTrack();
    for (auto* t : tracks())
    {
        if (t->itemID == selectedTrackId_ || t == monitored || isTrackFrozen (*t) || isFreezing (*t) || whyNotFreeze (*t).isNotEmpty())
            continue;
        if (const auto skip = autoFreezeSkipUntilMs_.find (t->itemID); skip != autoFreezeSkipUntilMs_.end() && now < skip->second)
            continue;
        auto cpu = measuredTrackCpu (*t);
        // Wine(Box64) 플러그인은 다른 프로세스에서 돌아 여기 CPU 로 잡히지 않지만 가장 무겁다: 먼저 얼린다
        for (auto* plugin : t->pluginList)
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
                if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()); bridged != nullptr && bridged->isPipelined())
                    cpu = juce::jmax (cpu, 0.6);
        const auto length = t->getLengthIncludingInputTracks().inSeconds();
        const auto estimate = length * juce::jmax (cpu, 0.02) * 1.5 + 0.5;
        if (cpu >= rules.minCpu && estimate <= rules.maxRenderSeconds && cpu > bestCpu)
        {
            best = t;
            bestCpu = cpu;
        }
    }

    if (best == nullptr)
        return nullptr;

    lastAutoFreezeMs_ = now;
    return startFreeze (*best, true).wasOk() ? best : nullptr;
}

} // namespace pd
