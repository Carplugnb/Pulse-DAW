#include "VideoTrack.h"

namespace pd
{

VideoTrack::VideoTrack (Session& s) : juce::Thread ("Video"), session_ (s)
{
    session_.addListener (this);
    attach();
}

VideoTrack::~VideoTrack()
{
    cancelPendingUpdate();
    session_.removeListener (this);
    watched_.removeListener (this);
    signalThreadShouldExit();
    notify();
    stopThread (4000);
}

void VideoTrack::attach()
{
    watched_.removeListener (this);
    watched_ = session_.edit().state;
    watched_.addListener (this);
    read();
}

void VideoTrack::read()
{
    const auto tree = watched_.getChildWithName (treeId);
    const auto path = tree.isValid() ? tree[fileId].toString() : juce::String();
    const auto file = path.isEmpty() ? juce::File() : session_.audioFolder().getChildFile (path);
    name_ = tree.isValid() ? tree[nameId].toString() : juce::String();
    start_ = tree.isValid() ? (double) tree[startId] : 0.0;
    if (file != file_)
    {
        file_ = file;
        {
            const juce::ScopedLock sl (lock_);
            wantedFile_ = file;
            info_ = {};
            problem_ = {};
            image_ = {};
            shown_ = -1;
        }
        notify();
    }
    sendChangeMessage();
}

void VideoTrack::set (const juce::File& inProject, const juce::String& name, double startSeconds)
{
    session_.batch ("Video", [&]
    {
        auto tree = session_.edit().state.getOrCreateChildWithName (treeId, &session_.undoManager());
        tree.setProperty (fileId, inProject.getRelativePathFrom (session_.audioFolder()), &session_.undoManager());
        tree.setProperty (nameId, name, &session_.undoManager());
        tree.setProperty (startId, juce::jmax (0.0, startSeconds), &session_.undoManager());
    });
}

void VideoTrack::remove()
{
    if (const auto tree = session_.edit().state.getChildWithName (treeId); tree.isValid())
        session_.batch ("Remove video", [&] { session_.edit().state.removeChild (tree, &session_.undoManager()); });
}

void VideoTrack::setStart (double seconds)
{
    if (auto tree = session_.edit().state.getChildWithName (treeId); tree.isValid())
        session_.batch ("Move video", [&] { tree.setProperty (startId, juce::jmax (0.0, seconds), &session_.undoManager()); });
}

juce::Image VideoTrack::at (double songSeconds)
{
    const auto t = songSeconds - start_;
    const juce::ScopedLock sl (lock_);
    if (wantedFile_ == juce::File())
        return {};
    const auto outside = t < 0.0 || (info_.seconds > 0.0 && t > info_.seconds + 0.05);
    if (! outside && (std::abs (t - wanted_) > 1.0e-4 || resting_))
    {
        wanted_ = t;
        resting_ = false;
        if (! isThreadRunning())
            startThread (juce::Thread::Priority::low);
        notify();
    }
    return outside ? juce::Image() : image_;
}

void VideoTrack::setMaxSide (int pixels)
{
    const auto side = juce::jlimit (160, 1280, (pixels + 79) / 80 * 80);
    const juce::ScopedLock sl (lock_);
    if (std::exchange (maxSide_, side) != side)
        notify();
}

void VideoTrack::rest()
{
    const juce::ScopedLock sl (lock_);
    resting_ = true;
    notify();
}

juce::Image VideoTrack::waitFor (double songSeconds, int timeoutMs)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    at (songSeconds);
    for (;;)
    {
        {
            const juce::ScopedLock sl (lock_);
            if (std::abs (shown_ - (songSeconds - start_)) < 1.0e-4 || problem_.isNotEmpty())
                return image_;
        }
        if (juce::Time::getMillisecondCounter() > until)
            return {};
        made_.wait (20);
    }
}

void VideoTrack::run()
{
    std::unique_ptr<phonevideo::Reader> reader;
    juce::File opened;
    int side = 0;
    while (! threadShouldExit())
    {
        juce::File file;
        double want = 0, shown = 0;
        int wantSide = 0;
        auto resting = false;
        {
            const juce::ScopedLock sl (lock_);
            file = wantedFile_;
            want = wanted_;
            shown = shown_;
            wantSide = maxSide_;
            resting = resting_;
        }
        if (resting || file == juce::File())
        {
            reader.reset();
            opened = juce::File();
            wait (-1);
            continue;
        }
        if (file != opened || side != wantSide)
        {
            opened = file;
            side = wantSide;
            juce::String error;
            reader.reset();
            reader = phonevideo::Reader::open (file, side, error);
            {
                const juce::ScopedLock sl (lock_);
                if (file == wantedFile_)
                {
                    info_ = reader != nullptr ? reader->info() : phonevideo::Info();
                    problem_ = error;
                    shown_ = -1;
                }
            }
            sendChangeMessage();
            continue;
        }
        if (reader == nullptr || std::abs (want - shown) < 1.0e-4)
        {
            wait (-1);
            continue;
        }
        auto image = reader->frameAt (want);
        {
            const juce::ScopedLock sl (lock_);
            if (file == wantedFile_)
            {
                image_ = image;
                shown_ = want;
            }
        }
        made_.signal();
    }
}

} // namespace pd
