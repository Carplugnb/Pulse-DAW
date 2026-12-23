// 프로젝트 파일: 새로 만들기 · 열기 · 저장 (자동 저장) · 백업 · 이름 바꾸기 · 오디오로 내보내기
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "Metronome.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

bool Session::hasUnsavedChanges()
{
    // 변경 표시는 UndoManager 알림으로 비동기로 켜지므로 밀린 알림을 먼저 처리한다.
    edit_->getUndoManager().dispatchPendingMessages();
    return edit_->hasChangedSinceSaved();
}

juce::File Session::defaultProjectsFolder()
{
    // 안드로이드에서는 앱 전용 저장소(/data/data/.../files)로 잡힌다.
    return folders::projects();
}

void Session::configureNewEdit()
{
    edit_->tempoSequence.getTempo (0)->setBpm (140.0);
    auto& transport = edit_->getTransport();
    transport.looping = true;
    transport.setLoopRange ({ {}, edit_->tempoSequence.toTime (beatPos (16.0)) });
}

juce::File Session::uniqueProjectFile (const juce::String& baseName) const
{
    auto name = juce::File::createLegalFileName (baseName.trim());
    if (name.isEmpty())
        name = "Untitled";

    auto f = folder_.getChildFile (name + fileExtension);
    for (int i = 2; f.exists(); ++i)
        f = folder_.getChildFile (name + " " + juce::String (i) + fileExtension);

    return f;
}

void Session::newProject (bool withDemo)
{
    newProject (withDemo ? ProjectTemplate::demo : ProjectTemplate::empty);
}

juce::String Session::templateName (ProjectTemplate t)
{
    switch (t)
    {
        case ProjectTemplate::beat:      return "Beat";
        case ProjectTemplate::band:      return "Band";
        case ProjectTemplate::recording: return "Recording";
        case ProjectTemplate::demo:      return "Demo";
        case ProjectTemplate::canon:     return "Canon (VitaRM)";
        case ProjectTemplate::empty:     break;
    }
    return "Untitled";
}

void Session::newProject (ProjectTemplate kind)
{
    finishAutoSave();
    if (edit_ != nullptr && hasUnsavedChanges())
        save();

    const auto file = uniqueProjectFile (templateName (kind));
    auto created = te::createEmptyEdit (engine_, file);
    for (auto* t : te::getAudioTracks (*created)) // 빈 Edit에 기본으로 들어 있는 트랙은 지우고 우리 트랙으로 채운다
        created->deleteTrack (t);

    // 트랙 · 리전을 만들 때마다 모든 패널이 새로 그리지 않게, 다 만든 뒤에 한 번만 알린다
    const ScopedNotifyOnce once (*this);
    installEdit (std::move (created), file);
    configureNewEdit();

    switch (kind)
    {
        case ProjectTemplate::demo:
            seedDemo();
            break;

        case ProjectTemplate::canon:
            seedCanonDemo();
            break;

        case ProjectTemplate::beat:
        {
            // 드럼 패드 · 베이스 · 건반에 빈 4마디 리전을 깔아 두고 드럼을 고른 채로 연다 (바로 찍어 넣게)
            auto* drums = addBuiltInTrack ("drums");
            if (drums != nullptr)
                drums->setName ("Drums");
            auto* bass = addInstrumentTrack (InstrumentPreset::bass, "Bass");
            auto* keys = addInstrumentTrack (InstrumentPreset::keys, "Keys");
            te::MidiClip* first = nullptr;
            for (auto* t : { drums, bass, keys })
                if (t != nullptr)
                    if (auto* c = createClip (*t, 0.0, 16.0); first == nullptr)
                        first = c;
            if (drums != nullptr && first != nullptr)
                select (drums, first);
            break;
        }

        case ProjectTemplate::band:
        {
            // 여덟 마디의 코드 진행을 깔고 Pulse Band 세 연주자가 그 길이만큼 따라 연주한다 (열자마자 들을 것이 있게. 코드는 눌러서 바꾼다)
            const char* progression[] = { "C", "G", "Am", "F" };
            for (int bar = 0; bar < 8; ++bar)
                if (const auto c = chords::parse (progression[bar % 4]))
                    setChord (bar * 4.0, *c);
            setLoopRange (0.0, 32.0);
            setLoopEnabled (true);
            const std::pair<PlayerKind, const char*> players[] = { { PlayerKind::drums, "Drums" }, { PlayerKind::bass, "Bass" }, { PlayerKind::keys, "Keys" } };
            te::AudioTrack* firstTrack = nullptr;
            te::MidiClip* firstClip = nullptr;
            for (const auto& [kindOf, name] : players)
            {
                auto* t = kindOf == PlayerKind::drums ? addBuiltInTrack ("drums")
                                                      : addInstrumentTrack (kindOf == PlayerKind::bass ? InstrumentPreset::bass : InstrumentPreset::keys);
                if (t == nullptr)
                    continue;
                t->setName (name);
                PlayerSettings settings;
                settings.kind = kindOf;
                auto* c = createSessionPlayer (*t, settings);
                if (firstTrack == nullptr)
                    firstTrack = t, firstClip = c;
            }
            if (firstTrack != nullptr)
                select (firstTrack, firstClip);
            break;
        }

        case ProjectTemplate::recording:
        {
            // 목소리·악기를 받을 오디오 트랙 하나 + 반주를 칠 건반 (오디오 트랙을 고른 채로: 녹음 단추가 바로 그 트랙에)
            auto* keys = addInstrumentTrack (InstrumentPreset::keys, "Keys");
            if (keys != nullptr)
                createClip (*keys, 0.0, 16.0);
            if (auto* voice = addAudioTrack ("Vocal"))
                select (voice, nullptr);
            break;
        }

        case ProjectTemplate::empty:
        {
            auto* t = addInstrumentTrack (InstrumentPreset::keys);
            if (auto* clip = createClip (*t, 0.0, 16.0))
                select (t, clip);
            break;
        }
    }

    undoManager().clearUndoHistory();
    save();
}

bool Session::open (const juce::File& file)
{
    if (! file.existsAsFile())
        return false;

    finishAutoSave(); // 같은 파일을 다시 열 때 쓰다 만 것을 읽지 않게
    if (edit_ != nullptr && hasUnsavedChanges())
        save();

    // 엔진은 불러올 때마다 새 ID를 붙이고 그 ID 이름의 임시 폴더에서 얼린 파일을 찾는다.
    // 같은 프로젝트는 같은 ID로 열어, 그 자리에 얼린 파일을 먼저 되돌려 둔다 (다시 렌더하지 않게).
    // 파일이 깨졌으면 백업으로 되살린다.
    auto loaded = loadEditOrBackup (file);
    if (loaded == nullptr)
        return false;

    installEdit (std::move (loaded), file);
    edit_->resetChangedStatus();
    return true;
}

bool Session::writeProjectFile (const juce::ValueTree& state, const juce::File& file)
{
    // 저장하는 도중에 앱이 죽어도 프로젝트가 깨지지 않게: 옆 파일에 다 쓴 뒤 한 번에 바꿔치기한다
    const auto temp = file.getSiblingFile (file.getFileName() + ".saving");
    temp.deleteFile();
    auto ok = false;
    if (const auto xml = state.createXml())
    {
        juce::FileOutputStream out (temp);
        if (out.openedOk())
        {
            xml->writeTo (out);
            out.flush();
            ok = out.getStatus().wasOk() && out.getPosition() > 0;
        }
    }
    ok = ok && temp.moveFileTo (file);
    temp.deleteFile();
    return ok;
}

bool Session::save()
{
    PD_PERF ("session.save");
    finishAutoSave();
    if (file_ == juce::File())
        return false;

    edit_->flushState();
    const auto ok = writeProjectFile (edit_->state, file_);
    if (ok)
    {
        edit_->resetChangedStatus();
        if (bridge::statesPending (*edit_))
            edit_->markAsChanged(); // 아직 답이 안 온 플러그인의 설정은 다음 자동 저장에 담는다
        lastSaveMs_ = juce::Time::getMillisecondCounterHiRes();
        backupIfDue();
    }

    return ok;
}

void Session::autoSave()
{
    if (file_ == juce::File() || autoSaveJob_.valid() || edit_->isSaveInhibited())
        return; // 앞의 것을 아직 쓰는 중이거나, 렌더하느라 잠깐 바꿔 둔 상태면 다음 번에

    PD_PERF ("session.autosave");
    {
        const bridge::StatePatience noWaiting (0); // 플러그인 설정은 미리 받아 두었다 (pollAutoSave)
        edit_->flushState();
    }
    // 트리만 복사한다 (긴 글자는 나눠 쓰므로 가볍다). 뒤에서는 이 사본만 읽는다
    autoSaveJob_ = std::async (std::launch::async, [state = edit_->state.createCopy(), file = file_, dir = backupFolder (file_), backup = backupDue (false)]
    {
        const auto ok = writeProjectFile (state, file);
        if (ok && backup)
            writeBackup (file, dir);
        return ok;
    });
    edit_->resetChangedStatus();
    lastSaveMs_ = juce::Time::getMillisecondCounterHiRes();
}

void Session::finishAutoSave()
{
    if (! autoSaveJob_.valid())
        return;
    if (! autoSaveJob_.get() && edit_ != nullptr)
        edit_->markAsChanged(); // 못 썼다 (저장 공간 부족 등): 다음 번에 다시
}

//==============================================================================
juce::File Session::backupFolder (const juce::File& project) const
{
    return folder_.getChildFile (".backup").getChildFile (project.getFileNameWithoutExtension());
}

juce::Array<juce::File> Session::backupsIn (const juce::File& backupDir)
{
    auto files = backupDir.findChildFiles (juce::File::findFiles, false, "*" + juce::String (fileExtension));
    struct NewestFirst { static int compareElements (const juce::File& a, const juce::File& b)
                         { return b.getFileName().compare (a.getFileName()); } } order; // 이름이 시각이라 이름 순 = 시간 순
    files.sort (order);
    return files;
}

juce::Array<juce::File> Session::backupsOf (const juce::File& project) const { return backupsIn (backupFolder (project)); }

bool Session::backupDue (bool force)
{
    // 자동 저장과 별도로 5분마다 사본을 남긴다 (프로젝트마다 최근 10개). 잘못 지운 것·깨진 파일을 되살리는 용도
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (! force && lastBackupMs_ > 0.0 && now - lastBackupMs_ < 5.0 * 60.0 * 1000.0)
        return false;
    lastBackupMs_ = now;
    return true;
}

void Session::writeBackup (const juce::File& project, const juce::File& backupDir)
{
    backupDir.createDirectory();
    const auto name = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + juce::String (fileExtension);
    project.copyFileTo (backupDir.getChildFile (name));

    const auto all = backupsIn (backupDir);
    for (int i = maxBackups; i < all.size(); ++i)
        all[i].deleteFile();
}

void Session::backupIfDue (bool force)
{
    finishAutoSave();
    if (backupDue (force))
        writeBackup (file_, backupFolder (file_));
}

std::unique_ptr<te::Edit> Session::loadEditOrBackup (const juce::File& file)
{
    const auto tryLoad = [this] (const juce::File& f, const juce::File& editFile) -> std::unique_ptr<te::Edit>
    {
        const auto id = stableEditId (editFile);
        auto state = te::loadEditFromFile (engine_, f, te::ProjectItemRef (id));
        if (! state.isValid() || ! state.hasType (te::IDs::EDIT))
            return {};
        restoreFreezeFiles (editFile, te::ProjectItemRef (id));
        return te::Edit::createEdit (te::Edit::Options { engine_, state, te::ProjectItemRef (id), te::Edit::forEditing, nullptr,
                                                         te::Edit::getDefaultNumUndoLevels(), [editFile] { return editFile; } });
    };

    if (auto e = tryLoad (file, file))
        return e;

    // 깨진 프로젝트: 가장 최근 백업부터 열어 보고, 열리면 그것으로 되돌린다 (깨진 파일은 .broken으로 남긴다)
    for (const auto& b : backupsOf (file))
        if (auto e = tryLoad (b, file))
        {
            file.copyFileTo (file.getSiblingFile (file.getFileName() + ".broken"));
            b.copyFileTo (file);
            recoveryMessage_ = juce::String::fromUTF8 ("프로젝트 파일이 깨져 있어서 ") + b.getFileNameWithoutExtension()
                               + juce::String::fromUTF8 (" 백업으로 되살렸어요");
            return e;
        }

    return {};
}

bool Session::saveAs (const juce::String& name)
{
    const auto legal = juce::File::createLegalFileName (name.trim());
    if (legal.isEmpty())
        return false;

    const auto target = folder_.getChildFile (legal + fileExtension);
    if (target.exists() && target != file_)
        return false;

    const auto old = file_;
    file_ = target;
    edit_->editFileRetriever = [target] { return target; };

    if (! save())
    {
        file_ = old;
        return false;
    }

    notifySelection(); // 제목 표시 갱신용
    return true;
}

bool Session::deleteProject (const juce::File& f)
{
    finishAutoSave();
    if (f == file_ || f.getParentDirectory() != folder_)
        return false;

    folder_.getChildFile (".freeze").getChildFile (f.getFileNameWithoutExtension()).deleteRecursively();
    return f.deleteFile();
}

bool Session::renameProject (const juce::File& f, const juce::String& newName)
{
    const auto legal = juce::File::createLegalFileName (newName.trim());
    if (legal.isEmpty() || f.getParentDirectory() != folder_)
        return false;

    const auto target = folder_.getChildFile (legal + fileExtension);
    if (target == f)
        return true;
    if (target.exists())
        return false;

    if (f == file_)
    {
        // 열린 프로젝트: 새 이름으로 저장하고 옛 파일을 지운다 (오디오 폴더는 그대로 두어 참조가 깨지지 않게)
        const auto oldFreeze = freezeFolder();
        if (! saveAs (legal))
            return false;
        f.deleteFile();
        // 얼린 파일 폴더도 새 이름으로 옮긴다
        if (oldFreeze.isDirectory())
            oldFreeze.moveFileTo (freezeFolder());
        return true;
    }

    const auto oldFreeze = folder_.getChildFile (".freeze").getChildFile (f.getFileNameWithoutExtension());
    if (oldFreeze.isDirectory())
        oldFreeze.moveFileTo (oldFreeze.getSiblingFile (legal));
    return f.moveFileTo (target);
}

juce::File Session::duplicateProject (const juce::File& f)
{
    if (f.getParentDirectory() != folder_ || ! f.existsAsFile())
        return {};

    finishAutoSave();
    if (f == file_)
        save();

    auto base = f.getFileNameWithoutExtension() + juce::String::fromUTF8 (" 복사본");
    auto target = folder_.getChildFile (base + fileExtension);
    for (int n = 2; target.exists(); ++n)
        target = folder_.getChildFile (base + " " + juce::String (n) + fileExtension);

    return f.copyFileTo (target) ? target : juce::File();
}

Session::ProjectInfo Session::readProjectInfo (const juce::File& f)
{
    ProjectInfo info;
    if (auto xml = juce::XmlDocument::parse (f))
    {
        for (auto* t : xml->getChildWithTagNameIterator ("TRACK"))
        {
            if (t->hasAttribute ("pdBus"))
                continue; // 리버브 버스 같은 내부 트랙은 세지 않는다
            ++info.tracks;
            if (t->hasAttribute ("colour"))
                info.colours.add (juce::Colour::fromString (t->getStringAttribute ("colour")));
        }
        if (auto* tempoSeq = xml->getChildByName ("TEMPOSEQUENCE"))
            if (auto* tempo = tempoSeq->getChildByName ("TEMPO"))
                info.bpm = tempo->getDoubleAttribute ("bpm");
    }
    return info;
}

juce::Array<juce::File> Session::listProjects() const
{
    auto files = folder_.findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension);
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getLastModificationTime() > b.getLastModificationTime();
    });
    return files;
}

bool Session::exportWav (const juce::File& file, bool loopRangeOnly)
{
    ExportOptions o;
    o.loopOnly = loopRangeOnly;
    o.tailSeconds = loopRangeOnly ? 0.0 : beatsToSeconds (4.0) - beatsToSeconds (0.0); // 리버브 꼬리 4박
    return exportAudio (file, o);
}

juce::String Session::extensionFor (ExportOptions::Format f)
{
    switch (f)
    {
        case ExportOptions::Format::flac: return ".flac";
        case ExportOptions::Format::ogg:  return ".ogg";
        case ExportOptions::Format::aiff: return ".aiff";
        case ExportOptions::Format::wav:  break;
    }
    return ".wav";
}

namespace
{
    /** 내보내기 공통: 범위·형식을 채운 렌더러 설정. */
    te::Renderer::Parameters exportParameters (Session& s, te::Engine& engine, const juce::File& file, const Session::ExportOptions& o)
    {
        const auto start = o.loopOnly ? s.loopStartBeat() : 0.0;
        const auto end = o.loopOnly ? s.loopEndBeat() : s.songLengthBeats();
        const auto tail = o.tailSeconds >= 0.0 ? o.tailSeconds : (o.loopOnly ? 0.0 : s.beatsToSeconds (s.beatsPerBarAt (0.0)) - s.beatsToSeconds (0.0));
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
        if (o.format == F::ogg)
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
}

bool Session::exportAudio (const juce::File& file, const ExportOptions& o)
{
    if (isPlaying())
        togglePlay();

    // 트랙을 지정하는 renderToFile 은 고른 트랙의 뮤트를 풀어 버리므로(스템용),
    // 뮤트·솔로를 그대로 지키는 Parameters 방식으로 믹스를 렌더링한다.
    auto r = exportParameters (*this, engine_, file, o);
    r.tracksToDo.setRange (0, te::getAllTracks (*edit_).size(), true);
    file.deleteFile();
    ScopedArrangementOnly arrangementOnly (*edit_); // 내보내기는 편곡을 렌더한다
    return te::Renderer::renderToFile ("Export", r).existsAsFile();
}

juce::Array<juce::File> Session::exportStems (const juce::File& folder, const ExportOptions& o)
{
    if (isPlaying())
        togglePlay();
    folder.createDirectory();

    // 솔로는 잠시 풀고(되돌리기 기록 없이) 트랙 하나씩 렌더링한 뒤 원래대로
    const auto all = te::getAllTracks (*edit_);
    std::vector<std::pair<te::Track*, bool>> soloed;
    for (auto* t : all)
        if (t->state.getProperty (te::IDs::solo, false))
        {
            soloed.push_back ({ t, true });
            t->state.setProperty (te::IDs::solo, false, nullptr);
        }

    juce::Array<juce::File> made;
    juce::StringArray taken;
    int number = 0;
    ScopedArrangementOnly arrangementOnly (*edit_);
    for (auto* track : tracks())
    {
        ++number;
        if (track->isMuted (true)) // 제 묶음이 뮤트돼 있어도 건너뛴다
            continue;
        auto name = juce::File::createLegalFileName (juce::String (number).paddedLeft ('0', 2) + " " + track->getName());
        while (taken.contains (name))
            name << "_";
        taken.add (name);

        const auto file = folder.getChildFile (name + extensionFor (o.format));
        auto r = exportParameters (*this, engine_, file, o);
        r.tracksToDo.setBit (all.indexOf (track));
        // 묶음에 든 트랙은 묶음 트랙을 거쳐 나가고, 묶음 트랙의 스템은 구성원을 모두 모은 소리다
        if (auto* stack = stackOf (*track))
            r.tracksToDo.setBit (all.indexOf (stack));
        if (isStack (*track))
            for (auto* m : stackMembers (*track))
                r.tracksToDo.setBit (all.indexOf (m));
        // 폴더 트랙 안이면 부모도
        for (auto* p = track->getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
            r.tracksToDo.setBit (all.indexOf (p));
        r.useMasterPlugins = false; // 스템은 마스터 효과 없이
        file.deleteFile();
        if (te::Renderer::renderToFile ("Stem", r).existsAsFile())
            made.add (file);
    }

    for (auto& [t, on] : soloed)
        t->state.setProperty (te::IDs::solo, on, nullptr);
    return made;
}

} // namespace pd
