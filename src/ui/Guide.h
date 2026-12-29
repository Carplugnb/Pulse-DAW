#pragma once

#include "Components.h"
#include "Haptics.h"
#include "Icons.h"

namespace pd
{

class MainComponent;

/** 따라 하기: 설명서 대신, 화면의 진짜 단추를 가리키며 한 걸음씩 해 보게 한다.
    사용자가 그 일을 하면 저절로 다음으로 넘어가고, '대신 해 줘' 를 누르면 앱이 해 준다. */
namespace guide
{
/** 한 걸음 */
struct Step
{
    const char* title;
    const char* text;
    /** 걸음이 시작될 때 화면을 맞춘다 (필요한 칸 열기). 없으면 그대로. */
    std::function<void (MainComponent&)> enter;
    /** 가리킬 자리 (MainComponent 좌표). 비어 있으면 설명만. */
    std::function<juce::Rectangle<int> (MainComponent&)> where;
    /** 사용자가 했는지. 없으면 '다음' 을 눌러 넘어간다. */
    std::function<bool (MainComponent&)> done;
    /** 대신 해 주기. 없으면 단추가 없다. */
    std::function<void (MainComponent&)> doIt;
    const char* doItText = "대신 해 줘";
    /** 스텝 칸이 한 쪽에 8칸뿐일 때 (세워 든 휴대폰) 대신 하는 말 */
    const char* textIfNarrow = nullptr;
};

struct Lesson
{
    const char* id;
    const char* title;
    const char* caption;
    icons::Kind icon;
    std::function<void (MainComponent&)> prepare; // 새 곡을 만드는 것처럼 처음 한 번
    std::vector<Step> steps;
};

const std::vector<Lesson>& lessons();
const Lesson* find (const juce::String& id);
/** 끝까지 해 본 적이 있는지 (기기에 기억) */
bool finished (const juce::String& id);
void markFinished (const juce::String& id);
} // namespace guide

/** 따라 하기가 도는 동안 화면 위에 뜨는 것: 누를 자리를 밝히고 카드 하나를 띄운다.
    손가락은 카드만 받고 나머지는 그대로 아래 화면으로 간다 (진짜 단추를 직접 누른다). */
class GuideOverlay : public juce::Component, private juce::Timer
{
public:
    GuideOverlay (MainComponent&, const guide::Lesson&);

    /** 지금 걸음의 설명 */
    juce::String stepText() const;
    /** 끝나거나 그만뒀을 때. completed = 끝까지 했는지 */
    std::function<void (bool completed)> onEnd;

    const guide::Lesson& lesson() const { return lesson_; }
    int step() const { return step_; }
    juce::Rectangle<int> target() const { return target_; }
    juce::Rectangle<int> cardBounds() const { return card_; }
    juce::Button& doItButton() { return doIt_; }
    juce::Button& nextButton() { return next_; }
    juce::Button& endButton() { return end_; }

    /** 0.2초마다 하는 확인을 지금 한다 (시험에서도 부른다). */
    void check();

    void paint (juce::Graphics&) override;
    void resized() override;
    bool hitTest (int x, int y) override { return card_.contains (x, y); }

private:
    void timerCallback() override
    {
        if (++ticks_ == 8)
            startTimer (200); // 막 넘어온 걸음은 화면이 자리를 잡는 동안 촘촘히 보고, 그 뒤는 느긋하게
        check();
    }
    void go (int step);
    void advance();
    void layoutCard();


    MainComponent& main_;
    const guide::Lesson& lesson_;
    int step_ = -1;
    juce::Rectangle<int> target_, card_, textArea_, titleArea_;
    double doneSince_ = 0.0; // 한 것을 알아챈 때 (바로 넘기지 않고 잠깐 보여 준다)
    juce::TextButton doIt_, next_, end_;
    int cardTextHeight_ = 40, ticks_ = 0;
};

/** 따라 하기 목록 (시트 안) */
class GuideListPage : public juce::Component, public ui::SheetContent
{
public:
    GuideListPage();
    std::function<void (const juce::String& id)> onStart;
    int preferredHeight (int width) override;
    int preferredWidth() override { return 560; }
    void resized() override;
    juce::Button& row (int i) { return *rows_[i]; }
    int numRows() const { return rows_.size(); }

private:
    class Row;
    juce::OwnedArray<juce::Button> rows_;
    juce::Viewport view_;
    juce::Component body_;
};

} // namespace pd
