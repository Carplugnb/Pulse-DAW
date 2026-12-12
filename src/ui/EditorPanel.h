#pragma once

#include "PianoRoll.h"
#include "Widgets.h"
#include "Components.h"
#include "AppSettings.h"
#include "Haptics.h"

namespace pd
{

/** 에디터 영역: 위 메뉴 막대(편집 모드 · Select · Copy · Snap · 클립 이름) + 피아노롤. */
class EditorPanel : public juce::Component, private Session::Listener
{
public:
    explicit EditorPanel (Session& s) : session_ (s), roll_ (s)
    {
        addAndMakeVisible (roll_);

        const std::pair<ModeButton*, PianoRoll::Mode> modes[] = { { &trim_, PianoRoll::Mode::trim }, { &pencil_, PianoRoll::Mode::pencil },
                                                                  { &brush_, PianoRoll::Mode::brush }, { &velocity_, PianoRoll::Mode::velocity } };
        for (auto [b, m] : modes)
        {
            addAndMakeVisible (*b);
            b->onClick = [this, m = m, b = b] { if (b->getToggleState()) roll_.setMode (m); };
        }
        trim_.setToggleState (true, juce::dontSendNotification);

        for (auto* b : { &select_, &copy_ })
        {
            addAndMakeVisible (*b);
            b->editCounter = [this] { return roll_.editCount(); };
        }
        select_.onStateChange = [this] (bool on) { roll_.setSelectModifier (on); };
        copy_.onStateChange = [this] (bool on) { roll_.setCopyModifier (on); };

        addAndMakeVisible (snap_);

        // 도구 줄 접기: 오른쪽 끝 ⌃ → 얇은 띠만 남고, 띠를 누르면 다시 편다
        addAndMakeVisible (fold_);
        fold_.setTooltip (juce::String::fromUTF8 ("도구 줄 접기"));
        fold_.onClick = [this] { setToolsFolded (true); };
        addChildComponent (strip_);
        strip_.onOpen = [this] { setToolsFolded (false); };
        toolsFolded_ = settings::folded ("editorTools");
        snap_.onChange = [this] (double beats) { roll_.setGrid (beats); };

        addAndMakeVisible (quantize_);
        quantize_.onClick = [this] { roll_.quantizeSelection(); };
        quantize_.setTooltip (juce::String::fromUTF8 ("퀀타이즈 (Q): 고른 노트(없으면 전부)를 스냅 값에 맞춰요"));

        for (auto* b : { &octDown_, &octUp_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
            b->setRepeatSpeed (400, 150);
        }
        octUp_.onClick = [this] { roll_.octave (1); };
        octDown_.onClick = [this] { roll_.octave (-1); };
        octUp_.setTooltip (juce::String::fromUTF8 ("옥타브 위로: 고른 노트 (없으면 보는 음역) (Shift+↑)"));
        octDown_.setTooltip (juce::String::fromUTF8 ("옥타브 아래로: 고른 노트 (없으면 보는 음역) (Shift+↓)"));

        addAndMakeVisible (title_);
        title_.setFont (theme::font (13.0f, true));
        title_.setJustificationType (juce::Justification::centredRight);
        title_.setInterceptsMouseClicks (false, false);

        session_.addListener (this);
        selectionChanged();
    }

    ~EditorPanel() override { session_.removeListener (this); }

    PianoRoll& roll() { return roll_; }
    ModeButton& modeButton (PianoRoll::Mode m)
    {
        switch (m)
        {
            case PianoRoll::Mode::pencil:   return pencil_;
            case PianoRoll::Mode::brush:    return brush_;
            case PianoRoll::Mode::velocity: return velocity_;
            default:                        return trim_;
        }
    }
    ModifierButton& selectButton() { return select_; }
    ModifierButton& copyButton() { return copy_; }

    /** 도구 줄을 접는다 (띠만 남김). 기기에 기억한다. */
    void setToolsFolded (bool f)
    {
        haptics::tick();
        toolsFolded_ = f;
        settings::setFolded ("editorTools", f);
        resized();
        repaint();
    }
    bool toolsFolded() const { return toolsFolded_; }
    ui::FoldStrip& foldStrip() { return strip_; }
    IconButton& foldButton() { return fold_; }

    void paint (juce::Graphics& g) override
    {
        if (! toolsFolded_)
            paintMenuBar (g, getLocalBounds().removeFromTop (barHeightFor (getHeight())), theme::surface);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const auto toolButtons = { (juce::Component*) &trim_, (juce::Component*) &pencil_, (juce::Component*) &brush_, (juce::Component*) &velocity_,
                                   (juce::Component*) &select_, (juce::Component*) &copy_, (juce::Component*) &snap_, (juce::Component*) &quantize_,
                                   (juce::Component*) &octDown_, (juce::Component*) &octUp_, (juce::Component*) &title_, (juce::Component*) &fold_ };
        strip_.setVisible (toolsFolded_);
        if (toolsFolded_)
        {
            for (auto* c : toolButtons)
                c->setVisible (false);
            strip_.setBounds (r.removeFromTop (ui::FoldStrip::thickness));
            roll_.setBounds (r);
            return;
        }
        for (auto* c : toolButtons)
            c->setVisible (true);
        auto bar = r.removeFromTop (barHeightFor (getHeight())).reduced (8, getHeight() < 260 ? 4 : theme::density::pick (6, 5)).withTrimmedBottom (1);
        roll_.setBounds (r);
        fold_.setBounds (bar.removeFromRight (bar.getHeight()));
        bar.removeFromRight (4);

        const auto narrow = getWidth() < 640;
        trim_.setButtonText (narrow ? "Trim" : "Trim");
        pencil_.setButtonText (narrow ? "Pen" : "Pencil");
        velocity_.setButtonText (narrow ? "Vel" : "Velocity");
        select_.setButtonText (narrow ? "Sel" : "Select");

        const auto place = [&] (juce::Component& c, int w, int gap = 4) { c.setBounds (bar.removeFromLeft (w)); bar.removeFromLeft (gap); };
        const auto modeW = narrow ? 50 : 68;
        place (trim_, modeW);
        place (pencil_, modeW);
        place (brush_, modeW);
        place (velocity_, narrow ? 44 : 76, 12);
        place (select_, narrow ? 44 : 64);
        place (copy_, narrow ? 48 : 56, 12);

        const auto roomForSnap = bar.getWidth() >= 92;
        snap_.setVisible (roomForSnap);
        if (roomForSnap)
            place (snap_, 92);

        const auto roomForQ = bar.getWidth() >= 44;
        quantize_.setVisible (roomForQ);
        if (roomForQ)
            place (quantize_, 40, 8);

        const auto roomForOct = bar.getWidth() >= 2 * theme::size::touch + 4;
        octDown_.setVisible (roomForOct);
        octUp_.setVisible (roomForOct);
        if (roomForOct)
        {
            place (octDown_, theme::size::touch);
            place (octUp_, theme::size::touch, 8);
        }

        title_.setBounds (bar);
        title_.setVisible (bar.getWidth() > 80);
    }

    static int barHeightFor (int panelHeight) { return panelHeight < 260 ? 40 : theme::density::pick (50, 45); }

private:
    void selectionChanged() override
    {
        auto* clip = session_.selectedClip();
        title_.setText (clip != nullptr ? clip->getName() + "  " + juce::String (std::floor (session_.clipStartBeat (*clip) / session_.beatsPerBar() + 1.0e-6) + 1.0, 0)
                                              + juce::String::fromUTF8 ("마디~")
                                        : juce::String(),
                        juce::dontSendNotification);
    }

    void editReplaced() override { selectionChanged(); }

    IconButton fold_ { "Fold tools", icons::Kind::chevronUp };
    ui::FoldStrip strip_ { juce::String::fromUTF8 ("편집 도구"), icons::Kind::chevronDown };
    bool toolsFolded_ = false;
    Session& session_;
    PianoRoll roll_;
    juce::TextButton octDown_ { juce::String::fromUTF8 ("8▼") }, octUp_ { juce::String::fromUTF8 ("8▲") };
    ModeButton trim_ { "Trim", juce::String::fromUTF8 ("Trim: 노트 선택·이동·길이 조절 (꾹 누르면 소리 듣기)"), 2001 },
               pencil_ { "Pencil", juce::String::fromUTF8 ("Pencil: 빈 곳을 눌러 노트 추가, 노트를 눌러 삭제"), 2001 },
               brush_ { "Brush", juce::String::fromUTF8 ("Brush: 문질러서 노트 여러 개 칠하기, 꾹 누르면 삭제"), 2001 },
               velocity_ { "Velocity", juce::String::fromUTF8 ("Velocity: 노트를 위아래로 끌어 세기 바꾸기"), 2001 };
    ModifierButton select_ { "Select", juce::String::fromUTF8 ("Select: 누르고 있는 동안 여러 개 고르기 (Shift)") },
                   copy_ { "Copy", juce::String::fromUTF8 ("Copy: 끌면 복사 (Alt)") };
    SnapButton snap_ { { { "Off", 0.0 }, { "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 }, { "1/8T", 1.0 / 3.0 }, { "1/16T", 1.0 / 6.0 } }, 3 };
    juce::TextButton quantize_ { "Q" };
    juce::Label title_;
};

} // namespace pd
