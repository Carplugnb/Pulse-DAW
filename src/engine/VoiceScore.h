#pragma once

#include "Session.h"
#include "../plugins/voice/PulseVoice.h"

/** 노래하는 트랙의 가사: 음마다 "pdLyric" 속성으로 적어 두고, 바뀔 때마다 그 트랙의 Pulse Voice 에 악보를 통째로 넘긴다. */
namespace pd::voicescore
{
inline const juce::Identifier lyricProperty { "pdLyric" };

juce::String get (const te::MidiNote&);
/** 비우면 지운다 (목소리의 기본 가사로 부른다). 되돌리기에 들어간다. */
void set (te::MidiNote&, const juce::String&, juce::UndoManager*);

/** 이 트랙이 노래하는 트랙이면 그 목소리, 아니면 nullptr */
voice::PulseVoiceProcessor* voiceOf (Session&, te::AudioTrack&);

/** 가사를 음절로 나눠 음마다 하나씩 (시작하는 차례로). 남는 음에는 ー (앞 모음을 이어 간다). 쓴 음절 수. */
int spread (std::vector<te::MidiNote*> notes, const juce::String& text, juce::UndoManager*);
/** 음들의 가사를 이어 붙인 것 (가사 칸에 보여 준다) */
juce::String join (std::vector<te::MidiNote*> notes);

/** 트랙의 악보: 리전의 되풀이 · 잘린 자리 · 리전과 트랙의 설정(조옮김 · 세기 · 늦추기)까지, 들리는 그대로. 시간은 초. */
std::vector<voice::Note> collect (te::AudioTrack&);

/** Edit 를 지켜보다가 바뀌면 노래하는 트랙들에 악보를 다시 넘긴다. Session 이 하나 가진다. */
class Feeder : private Session::Listener, private juce::ValueTree::Listener, private juce::Timer
{
public:
    explicit Feeder (Session&);
    ~Feeder() override;
    /** 기다리는 일을 바로 한다 (내보내기 직전 · 시험) */
    void flush();

private:
    void editReplaced() override { attach(); }
    void attach();
    void changed() { if (! isTimerRunning()) startTimer (60); }
    void timerCallback() override { flush(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { changed(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { changed(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { changed(); }

    Session& session_;
    juce::ValueTree watched_;
};
} // namespace pd::voicescore
