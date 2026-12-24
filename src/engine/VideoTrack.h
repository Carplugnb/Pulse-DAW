#pragma once

#include "PhoneVideo.h"
#include "Session.h"

namespace pd
{

/** 곡에 붙여 둔 영상 하나: 뮤직비디오 · 광고 · 게임 화면을 보며 만들 때. 곡과 함께 저장되고(파일은 프로젝트의 소리 폴더에), 붙이고 떼는 것은 되돌릴 수 있다.
    그림은 뒤의 스레드에서 풀고, 화면은 재생 위치를 물으면서 마지막으로 풀린 그림을 가져간다. */
class VideoTrack : private juce::Thread, private Session::Listener, private juce::ValueTree::Listener, private juce::AsyncUpdater, public juce::ChangeBroadcaster
{
public:
    explicit VideoTrack (Session&);
    ~VideoTrack() override;

    bool has() const { return file_ != juce::File(); }
    const juce::File& file() const { return file_; }
    juce::String name() const { return name_; }
    /** 영상의 처음이 놓인 곡의 시각 (초) */
    double start() const { return start_; }
    void setStart (double seconds);
    /** 열어 본 뒤에 안다 (그 전에는 0) */
    phonevideo::Info info() const { const juce::ScopedLock sl (lock_); return info_; }
    /** 못 여는 까닭 */
    juce::String problem() const { const juce::ScopedLock sl (lock_); return problem_; }

    /** 이미 곡의 폴더(Session::audioFolder)에 있는 파일을 붙인다 */
    void set (const juce::File& inProject, const juce::String& name, double startSeconds = 0.0);
    void remove();

    /** 화면이 부른다: 이 시각의 그림을 부탁하고, 마지막으로 풀린 것을 받는다. 영상 밖이면 빈 그림 */
    juce::Image at (double songSeconds);
    /** 보는 창의 긴 쪽 (이보다 큰 그림은 풀지 않는다) */
    void setMaxSide (int pixels);
    /** 창을 닫았다: 코덱을 놓아 준다 */
    void rest();

    /** 시험: 이 시각의 그림이 풀릴 때까지 기다려서 받는다 */
    juce::Image waitFor (double songSeconds, int timeoutMs);

private:
    void run() override;
    void editReplaced() override { attach(); }
    void valueTreePropertyChanged (juce::ValueTree& t, const juce::Identifier&) override { if (t.hasType (treeId)) triggerAsyncUpdate(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& c) override { if (c.hasType (treeId)) triggerAsyncUpdate(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree& c, int) override { if (c.hasType (treeId)) triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { read(); }
    void attach();
    void read();

    static inline const juce::Identifier treeId { "PDVIDEO" }, fileId { "file" }, nameId { "name" }, startId { "start" };

    Session& session_;
    juce::ValueTree watched_;
    juce::File file_;
    juce::String name_;
    double start_ = 0;

    juce::CriticalSection lock_;
    juce::File wantedFile_;
    double wanted_ = 0;
    int maxSide_ = 640;
    bool resting_ = true;
    phonevideo::Info info_;
    juce::String problem_;
    juce::Image image_;
    double shown_ = -1;
    juce::WaitableEvent made_;
};

} // namespace pd
