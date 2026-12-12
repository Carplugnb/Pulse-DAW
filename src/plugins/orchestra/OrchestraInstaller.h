#pragma once

#include "OrchestraLibrary.h"
#include <juce_events/juce_events.h>

namespace pd::orchestra
{

/** 라이브러리 받기·가져오기 (뒤 스레드 하나). 화면을 닫아도 이어서 진행된다.

    - 받기: 배포처 주소(Pack::downloadUrl)에서 zip을 받아 Instruments/<묶음>/ 에 푼다.
    - 가져오기: 사용자가 고른 zip을 같은 자리에 푼다. VPO는 '샘플 zip'과 'SFZ zip'을 따로 받으므로
      두 번 가져오면 같은 폴더에 합쳐진다 (VPO 안내대로 같은 폴더에 풀기).
    끝나면 Library를 다시 훑는다. */
class Installer : public juce::ChangeBroadcaster, private juce::AsyncUpdater
{
public:
    static Installer& get();

    struct Status
    {
        bool busy = false;
        juce::String packId;
        juce::String message;  // "받는 중 34%" · "다 됐어요" · 오류
        float progress = 0.0f; // 0~1, 모르면 -1
        bool failed = false;
    };
    Status status() const;

    void download (const juce::String& packId);
    /** zip 파일을 묶음 폴더에 푼다. deleteAfter이면 다 푼 뒤 zip을 지운다 (임시로 받은 파일). */
    void importZip (const juce::String& packId, const juce::File& zip, bool deleteAfter);
    /** 파일 고르기 창이 준 주소(안드로이드 content:// 포함)를 임시 파일로 옮긴 뒤 푼다. */
    void importUrl (const juce::String& packId, const juce::URL& url);
    /** 묶음 하나를 지운다 (확인은 화면에서). */
    bool remove (const juce::String& packId);

    /** zip 하나를 폴더에 푼다 (경로 밖으로 나가는 이름은 건너뛴다). 진행률 콜백이 false를 주면 멈춘다. */
    static bool extract (const juce::File& zip, const juce::File& destination, std::function<bool (float)> progress, juce::String& error);

private:
    Installer() = default;
    void handleAsyncUpdate() override;
    void set (Status);

    mutable juce::CriticalSection lock_;
    Status status_;
    juce::ThreadPool pool_ { juce::ThreadPoolOptions{}.withThreadName ("Orchestra installer").withNumberOfThreads (1) };
};

} // namespace pd::orchestra
