#pragma once

#include "Components.h"
#include "../engine/VoiceScore.h"

namespace pd
{

/** 가사 쓰기 (시트 안 내용): 적는 대로 음마다 하나씩 들어간다. 고른 음이 있으면 그 음들에, 없으면 리전 전체에. */
class LyricsPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    LyricsPage (Session& s, te::MidiClip& clip, const std::vector<te::MidiNote*>& chosen)
        : session_ (s), clip_ (clip.itemID)
    {
        for (auto* n : chosen)
            notes_.push_back (n->state);
        text_.setMultiLine (true);
        text_.setReturnKeyStartsNewLine (true);
        text_.setFont (theme::font (theme::type::title));
        text_.setIndents (theme::space::m, theme::space::s);
        text_.setTextToShowWhenEmpty (ui::u8 ("さくら さくら · 사랑해 · sakura"), theme::textDim);
        text_.setText (voicescore::join (targets()), false);
        text_.onTextChange = [this] { startTimer (250); };
        addAndMakeVisible (text_);
        info_.setFont (theme::small (theme::type::label));
        info_.setColour (juce::Label::textColourId, theme::textDim);
        addAndMakeVisible (info_);
        help_.setFont (theme::small (theme::type::caption));
        help_.setColour (juce::Label::textColourId, theme::textDim);
        help_.setText (ui::u8 ("가나 · 로마자 · 한글을 섞어 적어도 돼요. ー 는 앞 소리를 이어 가고, っ 는 짧게 끊어요. 지우면 목소리의 기본 가사로 불러요."), juce::dontSendNotification);
        help_.setJustificationType (juce::Justification::topLeft);
        help_.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (help_);
        count();
    }
    ~LyricsPage() override
    {
        if (isTimerRunning())
            apply();
    }

    int preferredHeight (int) override { return 280; }
    int fixedHeight (int) override { return 200; }
    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::l, theme::space::m);
        info_.setBounds (r.removeFromTop (24));
        help_.setBounds (r.removeFromBottom (40));
        r.removeFromBottom (theme::space::s);
        text_.setBounds (r);
    }

    juce::TextEditor& textBox() { return text_; }
    juce::String info() const { return info_.getText(); }
    /** 지금 적힌 것을 음에 넣는다 */
    void apply()
    {
        stopTimer();
        auto notes = targets();
        if (notes.empty())
            return;
        auto& um = session_.undoManager();
        if (! begun_)
            um.beginNewTransaction ("Lyrics"); // 적는 동안의 글자 하나하나가 아니라 통째로 되돌린다
        begun_ = true;
        voicescore::spread (notes, text_.getText(), &um);
        count();
    }

private:
    void timerCallback() override { apply(); }

    std::vector<te::MidiNote*> targets() const
    {
        std::vector<te::MidiNote*> out;
        if (auto* clip = dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), clip_)))
            for (auto* n : clip->getSequence().getNotes())
                if (notes_.empty() || std::find (notes_.begin(), notes_.end(), n->state) != notes_.end())
                    out.push_back (n);
        return out;
    }

    void count()
    {
        const auto notes = (int) targets().size(), syllables = (int) voice::lyrics::split (text_.getText().toStdString()).size();
        info_.setText (ui::u8 (notes_.empty() ? "리전 전체 · 음 " : "고른 음 ") + juce::String (notes) + ui::u8 ("개 · 음절 ") + juce::String (syllables) + ui::u8 ("개")
                           + (syllables > notes ? ui::u8 (" (") + juce::String (syllables - notes) + ui::u8 ("개는 음이 모자라 못 불러요)") : juce::String()),
                       juce::dontSendNotification);
    }

    Session& session_;
    const te::EditItemID clip_;
    std::vector<juce::ValueTree> notes_; // 비어 있으면 리전 전체
    juce::TextEditor text_;
    juce::Label info_, help_;
    bool begun_ = false;
};

} // namespace pd
