#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace pd
{

/** 입력 장치와 무관한 "의미 있는 동작".
    키보드 단축키, 화면 버튼, 터치 제스처가 전부 같은 Action으로 모인다. */
enum class Action
{
    togglePlay,
    stopAndRewind,
    toggleRecord,
    captureFlashback,
    undo,
    redo,
    deleteSelection,
    duplicateSelection,
    copy,
    cut,
    paste,
    selectAll,
    zoomIn,
    zoomOut,
    nudgeLeft,
    nudgeRight,
    nudgeUp,
    nudgeDown,
    octaveUp,
    octaveDown,
    toggleLoop,
    togglePunch,
    toggleMetronome,
    toggleEditor,
    toggleMixer,
    toggleKeyboard,
    save,
    showProjects,
    showTempoTrack,
    showTuner,
    quantize,
    toggleBrowser,
    toggleInspector,
    togglePlugins,
    closeAllPanels
};

struct ActionTarget
{
    virtual ~ActionTarget() = default;
    /** 처리했으면 true. */
    virtual bool perform (Action) = 0;
};

/** 키 → Action 매핑. 나중에 사용자 설정 단축키로 바꿀 수 있게 테이블로 둔다. */
class KeyMap
{
public:
    void bind (const juce::KeyPress& key, Action action) { bindings_.push_back ({ key, action }); }

    std::optional<Action> lookup (const juce::KeyPress& key) const
    {
        for (const auto& b : bindings_)
            if (b.key == key)
                return b.action;

        return {};
    }

    /** Logic Pro와 비슷한 기본 단축키. (macOS에서는 Ctrl 대신 Cmd) */
    static KeyMap defaults()
    {
        using K = juce::KeyPress;
        using M = juce::ModifierKeys;
        const auto cmd = M::commandModifier;

        KeyMap m;
        m.bind (K (K::spaceKey), Action::togglePlay);
        m.bind (K (K::returnKey), Action::stopAndRewind);
        m.bind (K (K::homeKey), Action::stopAndRewind);
        m.bind (K ('z', cmd, 0), Action::undo);
        m.bind (K ('z', cmd | M::shiftModifier, 0), Action::redo);
        m.bind (K ('y', cmd, 0), Action::redo);
        m.bind (K (K::deleteKey), Action::deleteSelection);
        m.bind (K (K::backspaceKey), Action::deleteSelection);
        m.bind (K ('d', cmd, 0), Action::duplicateSelection);
        m.bind (K ('c', cmd, 0), Action::copy);
        m.bind (K ('x', cmd, 0), Action::cut);
        m.bind (K ('v', cmd, 0), Action::paste);
        m.bind (K ('a', cmd, 0), Action::selectAll);
        m.bind (K ('=', cmd, 0), Action::zoomIn);
        m.bind (K ('-', cmd, 0), Action::zoomOut);
        m.bind (K (K::leftKey), Action::nudgeLeft);
        m.bind (K (K::rightKey), Action::nudgeRight);
        m.bind (K (K::upKey), Action::nudgeUp);
        m.bind (K (K::downKey), Action::nudgeDown);
        m.bind (K (K::upKey, M::shiftModifier, 0), Action::octaveUp);
        m.bind (K (K::downKey, M::shiftModifier, 0), Action::octaveDown);
        m.bind (K ('r', 0, 0), Action::toggleRecord);     // Logic: Record
        m.bind (K ('R', M::shiftModifier, 0), Action::captureFlashback); // 방금 연주 넣기
        m.bind (K ('c', 0, 0), Action::toggleLoop);       // Logic: Cycle
        m.bind (K ('k', 0, 0), Action::toggleMetronome);  // Logic: Metronome
        m.bind (K ('e', 0, 0), Action::toggleEditor);     // Logic: Editor
        m.bind (K ('x', 0, 0), Action::toggleMixer);      // Logic: Mixer
        m.bind (K ('p', 0, 0), Action::toggleKeyboard);     // Play Panel
        m.bind (K ('q', 0, 0), Action::quantize);           // Logic: Quantize
        m.bind (K ('y', 0, 0), Action::toggleBrowser);      // Logic: Browser
        m.bind (K ('i', 0, 0), Action::toggleInspector);    // Logic: Inspector
        m.bind (K ('b', 0, 0), Action::togglePlugins);      // Plug-ins 영역
        m.bind (K ('s', cmd, 0), Action::save);
        m.bind (K ('o', cmd, 0), Action::showProjects);
        return m;
    }

private:
    struct Binding
    {
        juce::KeyPress key;
        Action action;
    };

    std::vector<Binding> bindings_;
};

} // namespace pd
