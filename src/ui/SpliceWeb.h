#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

/** Splice 웹 화면 (안드로이드 WebView, SpliceWeb.java). 로그인·결제는 Splice 화면에서 사용자가 직접 한다.
    받은 샘플은 Samples/Splice 폴더에 저장되고 poll()이 알려 준다. 데스크톱에는 화면이 없다 (available() == false). */
namespace pd::splice
{
/** 이 기기에서 Splice 화면을 띄울 수 있는지 (안드로이드). */
bool available();

/** 받은 샘플이 들어가는 폴더 (샘플 폴더 아래 Splice). */
inline juce::File folderIn (const juce::File& samplesRoot) { return samplesRoot.getChildFile ("Splice"); }

/** 다음 소식 하나: "start:이름", "ok:경로", "err:메시지". 없으면 빈 문자열. */
juce::String poll();
/** 시험용: 소식을 끼워 넣는다 (데스크톱에서도 받은 뒤 흐름을 시험하려고). */
void injectForTesting (const juce::String& event);

/** 웹 화면. 안드로이드가 아니면 아무것도 그리지 않는 빈 칸이다. */
class WebView : public juce::Component
{
public:
    WebView();
    ~WebView() override;

    /** 처음 보일 때 만든다 (WebView는 무거우니 탭을 열기 전에는 만들지 않는다). */
    void ensureCreated (const juce::File& downloadFolder);
    bool created() const;
    /** 작은 창: 글자를 조금 줄여 한 화면에 더 많이. */
    void setCompact (bool compact);
    void goHome();
    bool goBack();
    void reload();

    void resized() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
