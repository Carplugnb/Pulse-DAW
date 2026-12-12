#pragma once

#include "Session.h"
#include "../plugins/ArticulationSource.h"

namespace pd::articulations
{

/** 노트마다 붙이는 주법 번호 (Logic의 Articulation ID).

    번호는 노트의 ValueTree에 "pdArt" 속성으로 저장한다 (1부터, 없으면 '정하지 않음').
    Tracktion이 노트를 복사·나누기·퀀타이즈할 때 상태를 그대로 복사하므로 번호도 따라간다.

    재생할 때는 Sync가 클립마다 "노트 시작 자리의 폴리 애프터터치"(노트 번호, 값 = 주법 번호)를
    숨은 컨트롤러 이벤트로 만들어 둔다 (pdArtGen 표시). 노트가 움직이거나 번호가 바뀌면 다시 만든다.
    악기(ArticulationSource)는 같은 자리의 폴리 애프터터치로 그 노트의 주법을 고른다. */

inline const juce::Identifier noteProperty { "pdArt" };
inline const juce::Identifier generatedProperty { "pdArtGen" };

/** 노트의 주법 번호 (1부터, 0 = 정하지 않음). */
int get (const te::MidiNote&);
/** 번호를 바꾼다 (0이면 지운다). 되돌리기에 들어간다. */
void set (te::MidiNote&, int articulation, juce::UndoManager*);

/** 이 트랙 악기가 주법을 내놓으면 그 인터페이스, 아니면 nullptr. */
ArticulationSource* sourceFor (Session&, te::AudioTrack&);
ArticulationSource* sourceFor (te::Plugin*);

/** 시퀀스(MidiList의 ValueTree) 하나의 숨은 폴리 애프터터치를 노트 번호에 맞게 다시 만든다. */
void rebuild (juce::ValueTree sequence);

/** Edit를 지켜보다가 노트가 바뀌면 그 시퀀스를 다시 만든다. Session이 하나 가진다. */
class Sync : private Session::Listener,
             private juce::ValueTree::Listener,
             private juce::AsyncUpdater
{
public:
    explicit Sync (Session&);
    ~Sync() override;

    /** 기다리는 일을 바로 처리한다 (렌더링 직전·시험용). */
    void flush() { handleUpdateNowIfNeeded(); }

private:
    void editReplaced() override { attach(); }
    void attach();
    void markDirty (const juce::ValueTree& sequence);
    void handleAsyncUpdate() override;

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override;
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override;

    Session& session_;
    juce::ValueTree watched_;
    juce::Array<juce::ValueTree> dirty_;
    bool rebuilding_ = false;
};

} // namespace pd::articulations
