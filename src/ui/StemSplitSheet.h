#pragma once
#include "../engine/Session.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** Stem Separator 시트: 나눌 것을 고르고 "나누기". 기기 안에서만 돈다. */
class StemSplitPage : public juce::Component, public ui::SheetContent
{
public:
    StemSplitPage (Session& s, te::AudioClipBase& clip, std::function<void()> close) : session_ (s), clipId_ (clip.itemID), close_ (std::move (close))
    {
        for (int i = 0; i < 4; ++i)
        {
            toggles_[(size_t) i].setToggleState (true, juce::dontSendNotification);
            toggles_[(size_t) i].onClick = [this]
            {
                haptics::tick();
                updateButton();
            };
            addAndMakeVisible (toggles_[(size_t) i]);
        }
        ui::style (split_, ui::Variant::primary);
        split_.onClick = [this] { start(); };
        addAndMakeVisible (split_);
        updateButton();
    }

    int preferredHeight (int) override { return 82 + 4 * rowHeight + 70; }
    int fixedHeight (int width) override { return preferredHeight (width); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 8);
        intro_ = r.removeFromTop (64);
        r.removeFromTop (10);
        for (int i = 0; i < 4; ++i)
        {
            auto line = r.removeFromTop (rowHeight);
            rows_[(size_t) i] = line;
            toggles_[(size_t) i].setBounds (line.removeFromRight (64));
        }
        r.removeFromTop (14);
        split_.setBounds (r.removeFromTop (44).removeFromLeft (juce::jmin (220, r.getWidth())));
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::textDim);
        g.setFont (theme::font (13.5f));
        g.drawFittedText (session_.stemSplitterAvailable()
                              ? u8 ("리전의 소리를 AI 로 나눠 원래 트랙 아래 새 트랙들에 놓아요. 원래 리전은 음소거되고, 되돌리기 한 번이면 처음으로 돌아가요. "
                                    "기기 안에서만 돌고, 곡 길이에 따라 1분 넘게 걸릴 수 있어요. 그동안 다른 작업을 해도 돼요.")
                              : u8 ("이 빌드에는 Stem Separator 모델이 들어 있지 않아요."),
                          intro_, juce::Justification::topLeft, 4, 0.9f);
        static const char* names[] = { "보컬", "드럼", "베이스", "나머지" };
        static const char* notes[] = { "노래 · 코러스", "킥 · 스네어 · 심벌", "베이스 기타 · 신스 베이스", "기타 · 건반 · 신스 · 그 밖의 모든 것" };
        for (int i = 0; i < 4; ++i)
        {
            auto line = rows_[(size_t) i].withTrimmedRight (72);
            g.setColour (theme::text);
            g.setFont (theme::font (15.0f, true));
            g.drawText (u8 (names[i]), line.removeFromTop (line.getHeight() / 2 + 4), juce::Justification::bottomLeft, true);
            g.setColour (theme::textDim);
            g.setFont (theme::font (12.5f));
            g.drawText (u8 (notes[i]), line, juce::Justification::topLeft, true);
            if (i < 3)
            {
                g.setColour (theme::lineMid);
                g.fillRect (rows_[(size_t) i].getX(), rows_[(size_t) i].getBottom() - 1, rows_[(size_t) i].getWidth(), 1);
            }
        }
    }

    // 시험용
    ui::Toggle& toggle (int i) { return toggles_[(size_t) i]; }
    juce::TextButton& splitButton() { return split_; }

private:
    static constexpr int rowHeight = 56;
    static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    std::array<bool, 4> wanted() const
    {
        return { toggles_[0].getToggleState(), toggles_[1].getToggleState(), toggles_[2].getToggleState(), toggles_[3].getToggleState() };
    }

    void updateButton()
    {
        const auto w = wanted();
        const auto count = (int) std::count (w.begin(), w.end(), true);
        split_.setEnabled (count > 0 && session_.stemSplitterAvailable() && session_.stemSplitProgress() < 0.0f);
        split_.setButtonText (count == 4 ? u8 ("넷으로 나누기") : juce::String (count) + u8 ("개로 나누기"));
    }

    void start()
    {
        auto* clip = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), clipId_));
        if (clip == nullptr)
            return;
        if (session_.startStemSplit (*clip, wanted()))
        {
            haptics::click();
            if (close_)
                close_();
        }
        else if (session_.onAudioNotice)
            session_.onAudioNotice (session_.lastImportError().isNotEmpty() ? session_.lastImportError() : u8 ("나누기를 시작하지 못했어요"));
    }

    Session& session_;
    te::EditItemID clipId_;
    std::function<void()> close_;
    std::array<ui::Toggle, 4> toggles_;
    std::array<juce::Rectangle<int>, 4> rows_;
    juce::Rectangle<int> intro_;
    juce::TextButton split_;
};

/** 나누는 동안 화면 아래에 뜨는 띠: 몇 % · 멈추기. 리전 위에도 진행이 그려진다 (ArrangeView). */
class StemProgressBar : public juce::Component, private juce::Timer
{
public:
    explicit StemProgressBar (Session& s) : session_ (s)
    {
        ui::style (stop_, ui::Variant::ghost);
        stop_.onClick = [this]
        {
            haptics::tick();
            session_.cancelStemSplit();
        };
        addAndMakeVisible (stop_);
        startTimerHz (8);
    }

    /** 보일 때 (나누는 중) 바뀌면 부른다: 리전 위 진행도 다시 그리게. */
    std::function<void()> onTick;

    void resized() override { stop_.setBounds (getLocalBounds().removeFromRight (84).reduced (6, 6)); }
    void parentSizeChanged() override { place(); }
    void visibilityChanged() override { place(); }
    /** 알림 띠(스낵바) 바로 위 가운데 */
    void place()
    {
        if (auto* p = getParentComponent())
            setBounds (p->getLocalBounds().withSizeKeepingCentre (juce::jmin (520, p->getWidth() - 32), 48).withY (p->getHeight() - 48 - 88 - 56));
    }

    void paint (juce::Graphics& g) override
    {
        const auto p = juce::jlimit (0.0f, 1.0f, shown_);
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::surfaceHigh);
        g.fillRoundedRectangle (r, 14.0f);
        auto text = getLocalBounds().withTrimmedRight (90).reduced (16, 0);
        g.setColour (theme::text);
        g.setFont (theme::font (14.0f, true));
        g.drawText (juce::String::fromUTF8 ("Stem Separator · ") + session_.stemSplitClipName() + "  " + juce::String (juce::roundToInt (p * 100.0f)) + "%",
                    text.withTrimmedBottom (6), juce::Justification::centredLeft, true);
        // 아래 진행 막대
        auto bar = r.reduced (16.0f, 0.0f).removeFromBottom (10.0f).withHeight (4.0f).withWidth (r.getWidth() - 32.0f - 90.0f);
        g.setColour (theme::lineMid);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (theme::primary);
        g.fillRoundedRectangle (bar.withWidth (juce::jmax (4.0f, bar.getWidth() * p)), 2.0f);
    }

    float shownForTest() const { return shown_; }

private:
    void timerCallback() override
    {
        const auto p = session_.stemSplitProgress();
        const auto busy = p >= 0.0f;
        if (busy != isVisible())
            setVisible (busy);
        if (! busy)
            return;
        // 조각마다 크게 뛰지 않게 부드럽게 따라간다
        shown_ = p < shown_ ? p : shown_ + (p - shown_) * 0.35f;
        repaint();
        if (onTick)
            onTick();
    }

    Session& session_;
    juce::TextButton stop_ { juce::String::fromUTF8 ("멈추기") };
    float shown_ = 0.0f;
};

} // namespace pd
