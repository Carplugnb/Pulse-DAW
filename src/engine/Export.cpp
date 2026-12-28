// 내보내기: 믹스 한 파일 · 트랙마다 한 파일(스템) · 휴대폰용 m4a. 그 자리에서 끝까지(시험 · 마스터링) 또는 뒤에서(화면은 진행을 보인다)
#include "Session.h"
#include "PerfLog.h"
#include "PhoneMedia.h"
#include "SessionInternal.h"
#include "StretchNow.h"
#include "VoiceScore.h"

namespace pd
{

juce::String Session::extensionFor (ExportOptions::Format f)
{
    switch (f)
    {
        case ExportOptions::Format::flac: return ".flac";
        case ExportOptions::Format::ogg:  return ".ogg";
        case ExportOptions::Format::aiff: return ".aiff";
        case ExportOptions::Format::m4a:  return ".m4a";
        case ExportOptions::Format::wav:  break;
    }
    return ".wav";
}

bool Session::canExport (ExportOptions::Format f)
{
    return f != ExportOptions::Format::m4a || phonemedia::available();
}

namespace
{
    /** 내보내기 공통: 범위·형식을 채운 렌더러 설정. */
    te::Renderer::Parameters exportParameters (Session& s, te::Engine& engine, const juce::File& file, const Session::ExportOptions& o)
    {
        const auto part = o.toBeat > o.fromBeat && o.fromBeat >= 0.0;
        const auto start = part ? o.fromBeat : o.loopOnly ? s.loopStartBeat() : 0.0;
        const auto end = part ? o.toBeat : o.loopOnly ? s.loopEndBeat() : s.songLengthBeats();
        const auto tail = o.tailSeconds >= 0.0 ? o.tailSeconds : (part || o.loopOnly ? 0.0 : s.beatsToSeconds (s.beatsPerBarAt (0.0)) - s.beatsToSeconds (0.0));
        const te::TimeRange range (te::TimePosition::fromSeconds (s.beatsToSeconds (start)),
                                   te::TimePosition::fromSeconds (s.beatsToSeconds (end) + juce::jmax (0.0, tail)));

        auto& formats = engine.getAudioFileFormatManager();
        te::Renderer::Parameters r (s.edit());
        r.destFile = file;
        using F = Session::ExportOptions::Format;
        r.audioFormat = o.format == F::flac ? formats.getFlacFormat()
                      : o.format == F::ogg  ? formats.getOggFormat()
                      : o.format == F::aiff ? formats.getAiffFormat()
                                            : formats.getWavFormat();
        r.bitDepth = o.format == F::flac ? juce::jmin (24, o.bitDepth) : (o.format == F::ogg ? 16 : o.bitDepth);
        if (o.format == F::ogg)
            r.quality = juce::jlimit (0, juce::jmax (0, r.audioFormat->getQualityOptions().size() - 1), 8); // 약 256 kbps
        const auto deviceRate = engine.getDeviceManager().getSampleRate();
        r.sampleRateForAudio = o.sampleRate > 7000.0 ? o.sampleRate : (deviceRate > 7000.0 ? deviceRate : 44100.0);
        if (o.format == F::ogg || o.format == F::m4a)
            r.sampleRateForAudio = juce::jmin (48000.0, r.sampleRateForAudio);
        r.blockSizeForAudio = 512;
        r.time = range;
        r.usePlugins = true;
        r.useMasterPlugins = true;
        r.checkNodesForAudio = false; // 전부 뮤트여도 무음 파일을 만든다
        r.shouldNormalise = o.normalise;
        r.normaliseToLevelDb = -0.3f;
        return r;
    }

    /** 렌더한 파일을 마지막 형식으로 (m4a 는 WAV 로 렌더한 뒤 기기의 코덱으로 줄인다). 뒤의 스레드에서 불러도 된다 */
    bool finishFile (const juce::File& rendered, const juce::File& target, const Session::ExportOptions& o, juce::String& error)
    {
        if (rendered == target)
            return target.existsAsFile();
        const auto ok = phonemedia::encodeM4a (rendered, target, o.kbps, error);
        rendered.deleteFile();
        return ok;
    }
}

//==============================================================================
/** 내보낼 파일 하나하나의 계획과, 그동안 곡에 걸어 두는 것들 */
struct Session::ExportPlan
{
    struct Item
    {
        juce::File rendered, target; // 렌더러가 쓰는 파일과 마지막 파일 (m4a 가 아니면 같다)
        te::Renderer::Parameters params;
    };

    ExportPlan (Session& s, const ExportOptions& opts) : session (s), options (opts), arrangementOnly (s.edit())
    {
        s.voiceFeeder().flush(); // 방금 적은 가사까지
    }
    ~ExportPlan()
    {
        for (auto& [track, on] : soloed)
            if (track != nullptr)
                track->state.setProperty (te::IDs::solo, on, nullptr);
    }

    Item& add (const juce::File& target)
    {
        const auto packed = options.format == ExportOptions::Format::m4a;
        const auto rendered = packed ? target.getSiblingFile (target.getFileNameWithoutExtension() + ".render.wav") : target;
        items.push_back ({ rendered, target, exportParameters (session, session.engine(), rendered, options) });
        rendered.deleteFile();
        target.deleteFile();
        return items.back();
    }

    Session& session;
    const ExportOptions options;
    std::vector<Item> items;
    ScopedArrangementOnly arrangementOnly; // 내보내기는 편곡을 렌더한다
    std::vector<std::pair<te::Track::Ptr, bool>> soloed;
};

std::unique_ptr<Session::ExportPlan> Session::planExport (const juce::File& file, const ExportOptions& o)
{
    if (isPlaying())
        togglePlay();
    auto plan = std::make_unique<ExportPlan> (*this, o);
    // 트랙을 지정하는 renderToFile 은 고른 트랙의 뮤트를 풀어 버리므로(스템용),
    // 뮤트·솔로를 그대로 지키는 Parameters 방식으로 믹스를 렌더링한다.
    plan->add (file).params.tracksToDo.setRange (0, te::getAllTracks (*edit_).size(), true);
    return plan;
}

std::unique_ptr<Session::ExportPlan> Session::planStems (const juce::File& folder, const ExportOptions& o)
{
    if (isPlaying())
        togglePlay();
    folder.createDirectory();
    auto plan = std::make_unique<ExportPlan> (*this, o);

    // 솔로는 잠시 풀고(되돌리기 기록 없이) 트랙 하나씩 렌더링한 뒤 원래대로
    const auto all = te::getAllTracks (*edit_);
    for (auto* t : all)
        if (t->state.getProperty (te::IDs::solo, false))
        {
            plan->soloed.push_back ({ t, true });
            t->state.setProperty (te::IDs::solo, false, nullptr);
        }

    juce::StringArray taken;
    int number = 0;
    const auto addFile = [&] (te::AudioTrack& track) -> te::Renderer::Parameters&
    {
        auto name = juce::File::createLegalFileName (juce::String (number).paddedLeft ('0', 2) + " " + track.getName());
        while (taken.contains (name))
            name << "_";
        taken.add (name);

        auto& r = plan->add (folder.getChildFile (name + extensionFor (o.format))).params;
        r.tracksToDo.setBit (all.indexOf (&track));
        r.useMasterPlugins = false; // 스템은 마스터 효과 없이
        r.shouldNormalise = false;  // 하나씩 키우면 트랙끼리의 크기가 어긋난다
        return r;
    };
    for (auto* track : tracks())
    {
        ++number;
        if (track->isMuted (true)) // 제 묶음이 뮤트돼 있어도 건너뛴다
            continue;
        auto& r = addFile (*track);
        // 묶음에 든 트랙은 묶음 트랙을 거쳐 나가고, 묶음 트랙의 스템은 구성원을 모두 모은 소리다
        if (auto* stack = stackOf (*track))
            r.tracksToDo.setBit (all.indexOf (stack));
        if (isStack (*track))
            for (auto* m : stackMembers (*track))
                r.tracksToDo.setBit (all.indexOf (m));
        // 폴더 트랙 안이면 부모도
        for (auto* p = track->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
            r.tracksToDo.setBit (all.indexOf (p));
        addUnheardSources (r);
    }

    // 함께 쓰는 울림 · 메아리 (버스) 도 한 파일씩: 트랙 파일에는 보내기 전의 소리만 있으므로, 이것까지 더해야 곡이 된다
    for (const auto& [which, bus] : usedBuses())
    {
        if (bus->isMuted (true))
            continue;
        ++number;
        addUnheardSources (addFile (*bus));
    }
    return plan;
}

void Session::addUnheardSources (te::Renderer::Parameters& r) const
{
    const auto all = te::getAllTracks (*edit_);
    juce::Array<te::AudioTrack*> heard, sources, through; // 들릴 트랙 · 그 소리를 움직이는 트랙 · 움직이는 트랙이 지나가는 묶음
    for (int i = 0; i < all.size(); ++i)
        if (auto* t = dynamic_cast<te::AudioTrack*> (all[i]); t != nullptr && r.tracksToDo[i])
            heard.add (t);

    const auto need = [&] (te::AudioTrack* t)
    {
        if (t != nullptr && ! heard.contains (t))
            sources.addIfNotAlreadyThere (t);
    };
    const auto listensTo = [&] (te::AudioTrack& t)
    {
        for (auto* p : t.pluginList.getPlugins())
        {
            need (sidechainSource (*p));
            if (auto* ret = dynamic_cast<te::AuxReturnPlugin*> (p))
                for (auto* sender : te::getAudioTracks (*edit_))
                    if (sendsTo (*sender, (Bus) ret->busNumber.get()))
                        need (sender);
        }
    };
    for (auto* t : heard)
        listensTo (*t);
    for (int i = 0; i < sources.size(); ++i) // 찾는 동안 늘어난다
    {
        auto& t = *sources.getUnchecked (i);
        listensTo (t);
        for (auto* m : stackMembers (t)) // 묶음의 소리는 구성원들의 소리
            need (m);
        if (auto* stack = stackOf (t); stack != nullptr && ! heard.contains (stack))
            through.addIfNotAlreadyThere (stack);
    }

    for (auto* list : { &sources, &through })
        for (auto* t : *list)
        {
            r.tracksToDo.setBit (all.indexOf (t));
            // 들리지 않게: 뮤트한 트랙은 이미 들리지 않고(사이드체인으로는 그래도 보낸다), 들리지 않는 묶음으로 나가는 트랙은 묶음에서 막힌다
            const auto* stack = stackOf (*t);
            if (! t->isMuted (true) && (stack == nullptr || heard.contains (stackOf (*t))))
                r.tracksToProcessWhileMuted.addIfNotAlreadyThere (t->itemID);
        }
    if (! r.allowedClips.isEmpty())
        for (auto* t : sources)
            for (auto* c : t->getClips())
                r.allowedClips.addIfNotAlreadyThere (c);
}

juce::Array<juce::File> Session::runExport (ExportPlan& plan)
{
    juce::Array<juce::File> made;
    makeStretchedCopies (*edit_);
    for (auto& item : plan.items)
        if (te::Renderer::renderToFile ("Export", item.params).existsAsFile() && finishFile (item.rendered, item.target, plan.options, lastExportError_))
            made.add (item.target);
    return made;
}

//==============================================================================
bool Session::exportWav (const juce::File& file, bool loopRangeOnly)
{
    ExportOptions o;
    o.loopOnly = loopRangeOnly;
    o.tailSeconds = loopRangeOnly ? 0.0 : beatsToSeconds (4.0) - beatsToSeconds (0.0); // 리버브 꼬리 4박
    return exportAudio (file, o);
}

bool Session::exportAudio (const juce::File& file, const ExportOptions& o)
{
    return ! runExport (*planExport (file, o)).isEmpty();
}

juce::Array<juce::File> Session::exportStems (const juce::File& folder, const ExportOptions& o)
{
    return runExport (*planStems (folder, o));
}

//==============================================================================
// 뒤에서: 렌더 작업 하나하나는 메시지 스레드에서 만들고(그래프는 거기서만 만든다), 블록을 돌리는 일은 다른 스레드가 한다.
// 그동안 이 곡은 만지면 안 된다: 부르는 쪽이 진행 화면으로 덮는다.
struct Session::ExportJob : private juce::Thread, private juce::AsyncUpdater
{
    ExportJob (Session& s, std::unique_ptr<ExportPlan> p, std::function<void (juce::Array<juce::File>, juce::String)> done)
        : juce::Thread ("Export"), session (s), plan (std::move (p)), finished (std::move (done)), rendering (std::make_unique<te::Edit::ScopedRenderStatus> (s.edit(), true))
    {
        te::TransportControl::stopAllTransports (s.engine(), false, true);
        next();
    }

    ~ExportJob() override
    {
        cancelled = true;
        cancelPendingUpdate();
        stopThread (10000);
        task.reset();
        for (auto& item : plan->items)
            if (item.rendered != item.target)
                item.rendered.deleteFile();
    }

    float progress() const
    {
        const auto n = juce::jmax (1, (int) plan->items.size());
        return juce::jlimit (0.0f, 1.0f, ((float) index + taskProgress.load()) / (float) n);
    }

    void cancel() { cancelled = true; }

private:
    /** 메시지 스레드: 다음 파일의 렌더를 만들어 돌리거나, 다 됐으면 알린다 */
    void next()
    {
        if (cancelled || index >= (int) plan->items.size())
        {
            finish();
            return;
        }
        auto& item = plan->items[(size_t) index];
        taskProgress = 0.0f;
        task = te::render_utils::createRenderTask (item.params, "Export", &taskProgress, nullptr);
        if (task == nullptr)
        {
            ++index;
            triggerAsyncUpdate();
            return;
        }
        task->setCancellationCheck ([this] { return cancelled.load(); });
        startThread (juce::Thread::Priority::high);
    }

    void run() override
    {
        while (! cancelled && task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain) {}
        auto& item = plan->items[(size_t) index];
        if (! cancelled)
        {
            if (task->errorMessage.isNotEmpty())
                error = task->errorMessage;
            else if (item.rendered.existsAsFile() && finishFile (item.rendered, item.target, plan->options, error))
                made.add (item.target);
        }
        triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        stopThread (10000);
        task.reset();
        if (index < (int) plan->items.size())
            ++index;
        next();
    }

    void finish()
    {
        if (cancelled)
            for (auto& item : plan->items)
            {
                item.rendered.deleteFile();
                item.target.deleteFile();
            }
        rendering.reset(); // 다시 들을 수 있게
        auto done = std::move (finished);
        finished = nullptr;
        // 이 뒤에 이 작업이 지워질 수 있다
        juce::MessageManager::callAsync ([done, files = cancelled ? juce::Array<juce::File>() : made, text = error] { if (done) done (files, text); });
    }

    Session& session;
    std::unique_ptr<ExportPlan> plan;
    std::function<void (juce::Array<juce::File>, juce::String)> finished;
    std::unique_ptr<te::Edit::ScopedRenderStatus> rendering;
    std::unique_ptr<te::Renderer::RenderTask> task;
    std::atomic<float> taskProgress { 0.0f };
    std::atomic<bool> cancelled { false };
    int index = 0;
    juce::Array<juce::File> made;
    juce::String error;
};

void Session::startExport (const juce::File& target, const ExportOptions& o, bool stems, std::function<void (juce::Array<juce::File>, juce::String)> done)
{
    exportJob_ = nullptr;
    exportJob_ = std::make_shared<ExportJob> (*this, stems ? planStems (target, o) : planExport (target, o),
                                              [this, done = std::move (done), alive = alive_] (juce::Array<juce::File> files, juce::String error)
                                              {
                                                  if (! *alive)
                                                      return;
                                                  exportJob_ = nullptr;
                                                  done (files, error);
                                              });
}

float Session::exportProgress() const { return exportJob_ != nullptr ? exportJob_->progress() : 1.0f; }
bool Session::isExporting() const { return exportJob_ != nullptr; }
void Session::cancelExport()
{
    if (exportJob_ != nullptr)
        exportJob_->cancel();
}

} // namespace pd
