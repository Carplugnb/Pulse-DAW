#pragma once

#include "../engine/Session.h"
#include "../input/Actions.h"
#include "ArrangeView.h"
#include "ControlBar.h"
#include "KeyboardPanel.h"
#include "MixerView.h"
#include "PianoRoll.h"
#include "ProjectBrowser.h"

namespace pd
{

/** 아이패드 Logic Pro처럼 위에는 트랙, 아래에는 에디터 / 믹서 / 건반 패널.
    아래 패널은 위쪽 손잡이를 끌어 높이를 바꾸고, 상단 바 버튼이나 E·X·P 키로 열고 닫는다.
    키보드 단축키는 여기서 Action으로 바꿔서, 마지막으로 만진 영역(트랙 또는 에디터)에 보낸다. */
class MainComponent : public juce::Component, public ActionTarget, private Session::Listener
{
public:
    enum class Panel { editor, mixer, keyboard };

    explicit MainComponent (Session&);
    ~MainComponent() override;

    bool perform (Action) override;
    bool keyPressed (const juce::KeyPress&) override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    void showPanel (Panel);
    void hidePanel();
    bool isPanelVisible() const { return panelVisible_; }
    Panel currentPanel() const { return panel_; }

    /** 안드로이드 뒤로 가기. 처리했으면 true. */
    bool backPressed();

    // ---- 테스트용 ----
    ArrangeView& arrange() { return arrange_; }
    PianoRoll& pianoRoll() { return pianoRoll_; }
    MixerView& mixer() { return mixer_; }
    ControlBar& controlBar() { return controlBar_; }
    ProjectBrowser& projectBrowser() { return browser_; }

private:
    void selectionChanged() override;
    void editReplaced() override;
    void updatePanelTabs();
    juce::Rectangle<int> handleArea() const;
    int barHeight() const { return ControlBar::heightFor (getWidth(), getHeight()); }

    Session& session_;
    KeyMap keyMap_ = KeyMap::defaults();

    ControlBar controlBar_;
    ArrangeView arrange_;
    PianoRoll pianoRoll_;
    MixerView mixer_;
    KeyboardPanel keyboard_;
    ProjectBrowser browser_;
    juce::TextButton editorTab_, mixerTab_, keysTab_;
    juce::Label editorTitle_;

    bool panelVisible_ = true;
    Panel panel_ = Panel::editor;
    float panelFraction_ = 0.46f;
    float dragStartFraction_ = 0.0f;
    bool draggingHandle_ = false;
    enum class Area { arrange, editor } lastArea_ = Area::arrange;

    static constexpr int tabsHeight = 42;
    static constexpr int handleHeight = 12;
};

} // namespace pd
