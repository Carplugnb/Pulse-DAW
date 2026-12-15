// Stem Separator 를 프로젝트에 잇는다: 뒤에서 나누고, 끝나면 새 트랙들에 같은 설정의 리전을 놓는다.
#include "Session.h"
#include "StemSplitter.h"

namespace pd
{

struct Session::StemJob : public juce::Thread
{
    StemJob() : juce::Thread ("Stem Separator") {}
    ~StemJob() override { stopThread (10000); }

    te::EditItemID clipId, trackId;
    juce::String clipName;
    juce::File source;
    std::array<juce::File, stems::numStems> outs;
    std::array<bool, stems::numStems> wanted {};
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> finished { false }, ok { false };
    juce::String error;
    juce::AudioFormatManager formats; // 자기 것: 멈춘 뒤에도 프로젝트가 닫힌 다음까지 돌 수 있다

    void run() override
    {
        const auto modelFile = stems::findModelFile(); // 안드로이드는 처음이면 여기서 꺼낸다 (뒤 스레드)
        progress = 0.01f;
        auto model = stems::loadModel (modelFile, error);
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));
        if (model != nullptr && reader != nullptr)
        {
            stems::Options o;
            o.progress = [this] (float p)
            {
                progress = p;
                return ! threadShouldExit();
            };
            ok = stems::separate (*model, *reader, outs, wanted, o, error);
        }
        else if (reader == nullptr)
            error = "cannot read " + source.getFileName();
        finished = true;
    }
};

bool Session::stemSplitterAvailable() const { return stems::modelAvailable(); }

float Session::stemSplitProgress() const { return stemJob_ != nullptr ? stemJob_->progress.load() : -1.0f; }

te::EditItemID Session::stemSplitClipId() const { return stemJob_ != nullptr ? stemJob_->clipId : te::EditItemID(); }

juce::String Session::stemSplitClipName() const { return stemJob_ != nullptr ? stemJob_->clipName : juce::String(); }

void Session::cancelStemSplit()
{
    if (stemJob_ == nullptr)
        return;
    // 다음 조각이 끝나면 멈춘다. 기다리지 않게 다른 스레드에서 정리한다 (쓰던 파일 · 빈 폴더도 지운다)
    auto job = std::move (stemJob_);
    job->signalThreadShouldExit();
    juce::Thread::launch ([job]
    {
        job->stopThread (-1);
        const auto folder = job->outs[0].getParentDirectory();
        if (folder.isDirectory() && folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
            folder.deleteFile();
    });
    if (onStemSplitDone)
        onStemSplitDone (false, juce::String::fromUTF8 ("나누기를 멈췄어요"));
}

std::shared_ptr<Session::StemJob> Session::makeStemJob (te::AudioClipBase& clip, std::array<bool, 4> wanted)
{
    auto* wave = dynamic_cast<te::WaveAudioClip*> (&clip);
    auto* track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    if (wave == nullptr || track == nullptr || std::none_of (wanted.begin(), wanted.end(), [] (bool b) { return b; }))
        return {};
    auto source = wave->getOriginalFile();
    if (! source.existsAsFile())
        source = wave->getCurrentSourceFile();
    if (! source.existsAsFile())
    {
        lastImportError_ = juce::String::fromUTF8 ("리전의 소리 파일을 찾지 못했어요.");
        return {};
    }

    auto job = std::make_shared<StemJob>();
    job->clipId = clip.itemID;
    job->trackId = track->itemID;
    job->clipName = clip.getName();
    job->source = source;
    job->wanted = wanted;
    job->formats.registerBasicFormats();
    // 프로젝트 오디오 폴더의 "<리전> Stems" 폴더에 (같은 이름이 있으면 번호)
    auto folder = audioFolder().getNonexistentChildFile (juce::File::createLegalFileName (clip.getName().isNotEmpty() ? clip.getName() : "Region") + " Stems", {}, true);
    folder.createDirectory();
    for (int s = 0; s < stems::numStems; ++s)
        job->outs[(size_t) s] = folder.getChildFile (juce::String (stems::stemName (s)) + ".wav");
    return job;
}

bool Session::startStemSplit (te::AudioClipBase& clip, std::array<bool, 4> wanted)
{
    if (stemJob_ != nullptr)
        return false;
    auto job = makeStemJob (clip, wanted);
    if (job == nullptr)
        return false;
    stemJob_ = job;
    job->startThread (juce::Thread::Priority::normal);
    return true;
}

void Session::pollStemJob()
{
    if (stemJob_ == nullptr || ! stemJob_->finished)
        return;
    auto job = stemJob_;
    stemJob_.reset();
    job->stopThread (1000);
    const auto made = job->ok ? finishStemJob (*job) : std::vector<te::AudioTrack*>();
    if (onStemSplitDone)
        onStemSplitDone (! made.empty(), ! made.empty() ? juce::String (made.size()) + juce::String::fromUTF8 ("개 트랙으로 나눴어요 (원래 리전은 음소거)")
                                                       : juce::String::fromUTF8 ("나누지 못했어요") + (job->error.isNotEmpty() ? " (" + job->error + ")" : juce::String()));
}

std::vector<te::AudioTrack*> Session::splitStemsNow (te::AudioClipBase& clip, std::array<bool, 4> wanted)
{
    auto job = makeStemJob (clip, wanted);
    if (job == nullptr)
        return {};
    job->run();
    return job->ok ? finishStemJob (*job) : std::vector<te::AudioTrack*>();
}

std::vector<te::AudioTrack*> Session::finishStemJob (StemJob& job)
{
    std::vector<te::AudioTrack*> made;
    batch ("Stem Separator", [&]
    {
        auto* original = dynamic_cast<te::AudioClipBase*> (te::findClipForID (*edit_, job.clipId));
        auto* source = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, job.trackId));
        if (original == nullptr || source == nullptr)
            return;
        auto* stack = stackOf (*source);
        te::Track* after = source;
        for (int s = 0; s < stems::numStems; ++s)
        {
            if (! job.wanted[(size_t) s] || ! job.outs[(size_t) s].existsAsFile())
                continue;
            auto inserted = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, after), nullptr);
            if (inserted == nullptr)
                continue;
            auto* t = inserted.get();
            t->setName (juce::String (stems::stemName (s)) + " - " + job.clipName); // 좁은 트랙 머리에서도 어느 스템인지 보이게 이름을 앞에
            t->setColour (source->getColour());
            t->state.setProperty ("pocketdawAudio", true, &undoManager());
            if (stack != nullptr)
            {
                t->state.setProperty ("pdStackParent", stack->itemID.toVar(), &undoManager());
                t->getOutput().setOutputToTrack (stack);
            }
            // 원래 리전을 그대로 복사해 (자리 · 오프셋 · 속도 · 페이드 · Flex 까지) 소리 파일만 바꾼다
            if (auto copy = te::duplicateClip (*original))
            {
                copy->moveTo (*t);
                copy->getSourceFileReference().setToFile (job.outs[(size_t) s], te::SourceFileReference::PathStyle::chooseBest, false);
                copy->setName (stems::stemName (s));
                copy->setMuted (false);
            }
            made.push_back (t);
            after = t;
        }
        if (! made.empty())
        {
            original->setMuted (true);
            select (made.front(), made.front()->getClips().getFirst());
        }
    });
    edit_->getTransport().ensureContextAllocated();
    lastStemTracks_.clear();
    for (auto* t : made)
        lastStemTracks_.push_back (t->itemID);
    return made;
}

} // namespace pd
