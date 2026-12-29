#pragma once

#include "../ai/Accounts.h"
#include "Components.h"

namespace pd
{

/** 표시(번호 · ✓ · 점) · 제목 · 설명 · 단추 한 줄. 글은 너비에 맞춰 접힌다 (AI 화면들이 함께 쓴다) */
class AiLine : public juce::Component
{
public:
    enum class Mark { none, number, done, dot };
    void set (Mark m, const juce::String& title, const juce::String& detail, juce::Component* button = nullptr, int number = 0, juce::Colour dot = {})
    {
        mark_ = m;
        title_ = title;
        detail_ = detail;
        number_ = number;
        dot_ = dot;
        if (button_ != button)
        {
            button_ = button;
            if (button != nullptr)
                addAndMakeVisible (*button);
        }
        setTitle ((m == Mark::number ? juce::String (number) + ". " : juce::String()) + title + (detail.isNotEmpty() ? ". " + detail : juce::String()));
        repaint();
    }
    void setMark (Mark m) { mark_ = m; repaint(); }
    juce::String title() const { return title_; }
    juce::String detail() const { return detail_; }

    int heightFor (int width) const
    {
        const auto t = texts (width);
        return juce::jmax (theme::size::touch, (int) std::ceil (t.first.getHeight() + (detail_.isEmpty() ? 0.0f : gap + t.second.getHeight())) + 2 * theme::space::m);
    }

    void paint (juce::Graphics& g) override
    {
        const auto t = texts (getWidth());
        const auto left = (float) (mark_ == Mark::none ? 0 : markWidth);
        const auto text = t.first.getHeight() + (detail_.isEmpty() ? 0.0f : gap + t.second.getHeight());
        const auto top = juce::jmax ((float) theme::space::m, ((float) getHeight() - text) * 0.5f);
        t.first.draw (g, { left, top, t.first.getWidth(), t.first.getHeight() });
        t.second.draw (g, { left, top + t.first.getHeight() + gap, t.second.getWidth(), t.second.getHeight() });

        const auto first = juce::Rectangle<float> (0.0f, top, (float) markWidth, t.first.getNumLines() > 0 ? t.first.getLine (0).getLineBounds().getHeight() : 18.0f); // 제목 첫 줄의 높이
        g.setColour (theme::primary);
        if (mark_ == Mark::number)
        {
            g.setFont (theme::font (theme::type::body, true));
            g.drawText (juce::String (number_), first, juce::Justification::centredLeft);
        }
        else if (mark_ == Mark::done)
            drawTick (g, first.withWidth (16.0f).withSizeKeepingCentre (16.0f, 16.0f));
        else if (mark_ == Mark::dot)
        {
            g.setColour (dot_);
            g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ 7.0f, first.getCentreY() }));
        }
    }

    void resized() override
    {
        if (button_ == nullptr)
            return;
        auto r = getLocalBounds().removeFromRight (buttonWidth);
        button_->setBounds (getHeight() > theme::size::touch + theme::space::xl ? r.removeFromTop (theme::size::control + theme::space::s).removeFromBottom (theme::size::control)
                                                                                : r.withSizeKeepingCentre (buttonWidth, theme::size::control));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText); }

    static void drawTick (juce::Graphics& g, juce::Rectangle<float> b)
    {
        juce::Path p;
        p.startNewSubPath (b.getX() + b.getWidth() * 0.12f, b.getY() + b.getHeight() * 0.52f);
        p.lineTo (b.getX() + b.getWidth() * 0.40f, b.getY() + b.getHeight() * 0.78f);
        p.lineTo (b.getX() + b.getWidth() * 0.90f, b.getY() + b.getHeight() * 0.24f);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    /** 너비에 맞춰 접은 글 */
    static juce::TextLayout wrapped (const juce::String& text, juce::Font font, juce::Colour colour, float width)
    {
        juce::AttributedString s;
        s.append (text, font, colour);
        s.setWordWrap (juce::AttributedString::byWord);
        s.setLineSpacing (2.0f);
        juce::TextLayout l;
        l.createLayout (s, width);
        return l;
    }
    static constexpr int markWidth = 26, buttonWidth = 100;
    static constexpr float gap = 3.0f;

private:
    std::pair<juce::TextLayout, juce::TextLayout> texts (int width) const
    {
        const auto room = (float) juce::jmax (60, width - (mark_ == Mark::none ? 0 : markWidth) - (button_ != nullptr ? buttonWidth + theme::space::m : 0));
        return { wrapped (title_, theme::font (theme::type::body), theme::text, room), wrapped (detail_, theme::font (theme::type::label), theme::textDim, room) };
    }

    Mark mark_ = Mark::none;
    juce::String title_, detail_;
    int number_ = 0;
    juce::Colour dot_;
    juce::Component* button_ = nullptr;
};

/** 잇기 전에 보이는 말: 무엇이 그 회사로 가는지 (대화창과 설정이 함께 쓴다) */
inline juce::String whatGoesToTheAi()
{
    return ui::u8 ("부탁할 때 적은 말과 열어 둔 곡의 내용(트랙 · 음 · 코드 · 손잡이 값 · 화면 그림)이 고른 회사로 가요. 소리와 다른 파일은 가지 않아요.");
}

/** 상태에 따라 줄이 달라지는 시트 페이지의 바탕 (줄들은 물려받은 쪽이 갖고 있고, 놓기만 새로 한다) */
class AiForm : public juce::Component, public ui::SheetContent
{
public:
    AiForm()
    {
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);
    }
    int preferredHeight (int width) override { return form_ != nullptr ? form_->heightFor (width) : 0; }
    void resized() override
    {
        view_.setBounds (getLocalBounds());
        if (form_ == nullptr)
            return;
        const auto w = getWidth() - (form_->heightFor (getWidth()) > getHeight() ? 6 : 0);
        form_->setBounds (0, 0, w, form_->heightFor (w));
    }
    juce::Viewport& viewport() { return view_; }

protected:
    static void line (ui::FormList& form, AiLine& l)
    {
        form.addTall (l, [&l] (int width) { return l.heightFor (width); });
    }
    /** 보던 자리는 그대로 */
    void show (std::unique_ptr<ui::FormList> form)
    {
        const auto at = view_.getViewPosition();
        view_.setViewedComponent (form.get(), false);
        form_ = std::move (form);
        if (getWidth() > 0)
            resized();
        view_.setViewPosition (at);
        ui::sheetContentChanged (*this);
    }

    std::unique_ptr<ui::FormList> form_;
    juce::Viewport view_;
};

/** 누르면 '복사했어요' 로 바뀌었다가 돌아온다 */
class AiCopyButton : public juce::TextButton, private juce::Timer
{
public:
    explicit AiCopyButton (const juce::String& label) : juce::TextButton (label), label_ (label) {}
    void copy (const juce::String& text)
    {
        juce::SystemClipboard::copyTextToClipboard (text);
        setButtonText (ui::u8 ("복사했어요"));
        startTimer (2500);
    }

private:
    void timerCallback() override
    {
        stopTimer();
        setButtonText (label_);
    }
    const juce::String label_;
};

/** 대화창에서 쓸 AI 하나: 잇기 · 끊기 · 지금 어떤지 */
class AiAccountCard : public juce::Component
{
public:
    AiAccountCard (ai::Accounts& a, ai::Who w) : accounts_ (a), who_ (w)
    {
        for (auto* b : { &main_, &other_ })
            addAndMakeVisible (*b);
        refresh();
    }

    /** 키를 넣는 화면을 연다 */
    std::function<void (ai::Who)> onKey;
    ai::Who who() const { return who_; }
    juce::TextButton& mainButton() { return main_; }
    juce::TextButton& otherButton() { return other_; }
    juce::String title() const { return title_; }
    juce::String detail() const { return detail_; }
    juce::String problem() const { return problem_; }

    /** 달라졌으면 true (높이도 달라졌을 수 있다) */
    bool refresh()
    {
        using ui::u8;
        using ui::Variant;
        const auto& s = accounts_.of (who_);
        const auto plan = who_ == ai::Who::chatgpt && ai::Accounts::planAllowed();
        juce::String detail, mainText, otherText;
        auto mainKind = Variant::secondary;
        std::function<void()> mainDoes, otherDoes;
        if (s.busy != ai::Accounts::Busy::no)
        {
            detail = s.busy == ai::Accounts::Busy::browser ? u8 ("브라우저에서 로그인하고 돌아와 주세요…") : u8 ("확인하는 중…");
            mainText = u8 ("그만두기");
            mainDoes = [this] { accounts_.cancel (who_); };
        }
        else if (s.connected)
        {
            detail = (s.label.isNotEmpty() ? s.label + u8 (" · ") : juce::String()) + (s.plan ? u8 ("내 ChatGPT 요금제로") : u8 ("내 키로"));
            mainText = u8 ("끊기");
            mainDoes = [this] { askForget(); };
            if (s.plan)
            {
                otherText = u8 ("사용량 보기");
                otherDoes = [] { juce::URL (usagePage).launchInDefaultBrowser(); };
            }
        }
        else if (plan)
        {
            detail = u8 ("쓰고 있는 ChatGPT 요금제(Plus · Pro …)의 사용량 안에서 써요.");
            mainText = u8 ("ChatGPT 로 계속하기");
            mainKind = accounts_.any() ? Variant::secondary : Variant::primary; // 이미 이은 것이 있으면 '대화 열기' 가 눈에 띄어야 한다
            mainDoes = [this] { accounts_.signIn (false); };
            otherText = u8 ("다른 방법");
            otherDoes = [this]
            {
                juce::PopupMenu m;
                const juce::Component::SafePointer<AiAccountCard> safe (this);
                m.addItem (u8 ("다른 ChatGPT 계정으로"), [safe] { if (safe != nullptr) safe->accounts_.signIn (true); });
                m.addItem (u8 ("OpenAI API 키로"), [safe] { if (safe != nullptr && safe->onKey) safe->onKey (safe->who_); });
                ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (other_));
            };
        }
        else
        {
            detail = who_ == ai::Who::gemini ? u8 ("Google AI Studio 에서 만든 키로 써요. 무료로 쓸 수 있는 양이 있어요.")
                     : who_ == ai::Who::claude ? u8 ("Claude API 의 키로 써요. 쓴 만큼 Anthropic 에 내요.") : u8 ("OpenAI API 의 키로 써요. 쓴 만큼 OpenAI 에 내요.");
            mainText = u8 ("키 넣기");
            mainDoes = [this] { if (onKey) onKey (who_); };
        }
        const auto now = juce::String ((int) s.busy) + (s.connected ? "c" : "") + (mainKind == Variant::primary ? "p" : "") + detail + mainText + otherText + s.problem;
        if (std::exchange (shown_, now) == now)
            return false;
        title_ = ai::nameOf (who_);
        detail_ = detail;
        problem_ = s.problem;
        connected_ = s.connected && s.busy == ai::Accounts::Busy::no;
        ui::style (main_, mainKind);
        ui::style (other_, Variant::ghost);
        main_.setButtonText (mainText);
        other_.setButtonText (otherText);
        main_.setTitle (title_ + " " + mainText);
        other_.setTitle (title_ + " " + otherText);
        main_.onClick = std::move (mainDoes);
        other_.onClick = std::move (otherDoes);
        other_.setVisible (otherText.isNotEmpty());
        setTitle (title_ + ". " + detail_ + (problem_.isNotEmpty() ? ". " + problem_ : juce::String()));
        resized();
        repaint();
        return true;
    }

    int heightFor (int width) const { return textHeight (width) + theme::size::control + 2 * theme::space::m + theme::space::s; }

    void resized() override
    {
        auto row = getLocalBounds().withTrimmedTop (textHeight (getWidth()) + theme::space::m + theme::space::s).withHeight (theme::size::control);
        const auto widthOf = [] (const juce::TextButton& b) { return juce::jmax (88, juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), b.getButtonText())) + 2 * theme::space::xl); };
        main_.setBounds (row.removeFromLeft (juce::jmin (row.getWidth(), widthOf (main_))));
        row.removeFromLeft (theme::space::s);
        other_.setBounds (row.removeFromLeft (juce::jmin (row.getWidth(), widthOf (other_))));
    }

    void paint (juce::Graphics& g) override
    {
        const auto w = (float) getWidth();
        auto y = (float) theme::space::m;
        const auto name = AiLine::wrapped (title_, theme::font (theme::type::body, true), theme::text, w);
        const auto left = connected_ ? (float) AiLine::markWidth : 0.0f;
        if (connected_)
        {
            g.setColour (theme::primary);
            AiLine::drawTick (g, { 0.0f, y + (name.getHeight() - 16.0f) * 0.5f, 16.0f, 16.0f });
        }
        name.draw (g, { left, y, w - left, name.getHeight() });
        y += name.getHeight() + AiLine::gap;
        const auto about = AiLine::wrapped (detail_, theme::font (theme::type::label), theme::textDim, w);
        about.draw (g, { 0.0f, y, w, about.getHeight() });
        y += about.getHeight() + AiLine::gap;
        if (problem_.isNotEmpty())
        {
            const auto why = AiLine::wrapped (problem_, theme::font (theme::type::label), theme::orange, w);
            why.draw (g, { 0.0f, y, w, why.getHeight() });
        }
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group); }

    static constexpr const char* usagePage = "https://chatgpt.com/settings/usage";

private:
    int textHeight (int width) const
    {
        const auto w = (float) juce::jmax (60, width);
        auto h = AiLine::wrapped (title_, theme::font (theme::type::body, true), theme::text, w).getHeight() + AiLine::gap
                 + AiLine::wrapped (detail_, theme::font (theme::type::label), theme::text, w).getHeight();
        if (problem_.isNotEmpty())
            h += AiLine::gap + AiLine::wrapped (problem_, theme::font (theme::type::label), theme::text, w).getHeight();
        return (int) std::ceil (h);
    }

    void askForget()
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle (title_ + ui::u8 (" 끊기"))
                                          .withMessage (accounts_.of (who_).plan ? ui::u8 ("이 기기에서 로그아웃해요. 다시 쓰려면 또 로그인하면 돼요.") : ui::u8 ("이 기기에서 키를 지워요. 키 자체는 그 회사의 화면에서 지워야 없어져요."))
                                          .withButton (ui::u8 ("끊기"), 1)
                                          .withButton (ui::u8 ("취소"), 0)
                                          .withAssociatedComponent (this),
                                      [safe = juce::Component::SafePointer<AiAccountCard> (this)] (int result)
                                      {
                                          if (safe != nullptr && result == 1)
                                              safe->accounts_.forget (safe->who_);
                                      });
    }

    ai::Accounts& accounts_;
    const ai::Who who_;
    juce::TextButton main_, other_;
    juce::String title_, detail_, problem_, shown_;
    bool connected_ = false;
};

/** 키 하나 넣기 (시트 안 페이지): 만드는 곳을 열고, 붙여 넣으면 바로 확인한다 */
class AiKeyPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    AiKeyPage (ai::Accounts& a, ai::Who w) : accounts_ (a), who_ (w)
    {
        using ui::u8;
        struct About { const char *make, *where, *note; };
        static const std::map<ai::Who, About> abouts {
            { ai::Who::chatgpt, { "platform.openai.com 에서 'Create new secret key' 를 눌러요. 크레딧을 조금 채워 둬야 해요 (ChatGPT 요금제와는 따로예요).", "https://platform.openai.com/api-keys", "쓴 만큼 OpenAI 에 돈을 내요." } },
            { ai::Who::gemini, { "Google AI Studio 에서 'API 키 만들기(Create API key)' 를 눌러요. 돈을 내지 않아도 만들 수 있어요.", "https://aistudio.google.com/apikey",
                                 "무료로 쓰는 동안 나눈 말은 Google 이 제품을 고치는 데 써요. 돈을 내는 키로 나눈 말은 그렇지 않아요. 무료로 쓸 수 있는 양은 모델마다 다르고, 넘으면 조금 쉬었다 이어 가요." } },
            { ai::Who::claude, { "platform.claude.com 에서 'Create Key' 를 눌러요. 크레딧을 조금 채워 둬야 해요 (Claude 요금제와는 따로예요).", "https://platform.claude.com/settings/keys", "쓴 만큼 Anthropic 에 돈을 내요." } }
        };
        const auto& about = abouts.at (w);
        open_.onClick = [this, where = juce::String (about.where)]
        {
            opened_ = true;
            openPage (where);
            mark();
        };
        paste_.onClick = [this] { use (juce::SystemClipboard::getTextFromClipboard()); };
        send_.onClick = [this] { use (field_.getText()); };
        open_.setTitle (u8 ("키 만드는 곳 열기"));
        field_.setPasswordCharacter ((juce::juce_wchar) 0x2022);
        field_.setKeyboardType (juce::TextInputTarget::passwordKeyboard);
        field_.setFont (theme::font (theme::type::body));
        field_.setIndents (theme::space::m, 0);
        field_.setJustification (juce::Justification::centredLeft);
        field_.setTextToShowWhenEmpty (u8 ("여기에 적어도 돼요"), theme::textDim);
        field_.setTitle (u8 ("키"));
        field_.onReturnKey = [this] { use (field_.getText()); };
        field_.onTextChange = [this] { mark(); };

        make_.set (AiLine::Mark::number, u8 ("키를 만들어요"), u8 (about.make), &open_, 1);
        put_.set (AiLine::Mark::number, u8 ("복사해서 붙여 넣어요"), u8 ("붙여 넣으면 바로 확인해요."), &paste_, 2);
        form_ = std::make_unique<ui::FormList>();
        const auto line = [this] (AiLine& l) { form_->addTall (l, [&l] (int width) { return l.heightFor (width); }); };
        line (make_);
        line (put_);
        form_->addTall (typed_, theme::size::touch);
        line (state_);
        form_->addText (u8 ("키는 이 기기에 잠가 두고, ") + ai::nameOf (w) + u8 (" 에 물어볼 때만 써요. ") + u8 (about.note));
        typed_.addAndMakeVisible (field_);
        typed_.addAndMakeVisible (send_);
        typed_.onResize = [this]
        {
            auto r = typed_.getLocalBounds().withSizeKeepingCentre (typed_.getWidth(), theme::size::control);
            send_.setBounds (r.removeFromRight (AiLine::buttonWidth));
            field_.setBounds (r.withTrimmedLeft (AiLine::markWidth).withTrimmedRight (theme::space::m));
        };
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        view_.setViewedComponent (form_.get(), false);
        addAndMakeVisible (view_);
        accounts_.dismissProblem (w);
        mark();
        refresh();
        startTimer (200);
    }

    int preferredHeight (int width) override { return form_->heightFor (width); }
    void resized() override
    {
        view_.setBounds (getLocalBounds());
        const auto w = getWidth() - (form_->heightFor (getWidth()) > getHeight() ? 6 : 0);
        form_->setBounds (0, 0, w, form_->heightFor (w));
    }

    void use (const juce::String& key)
    {
        field_.setText (key.trim(), juce::dontSendNotification);
        accounts_.useKey (who_, key);
        refresh();
    }

    juce::TextEditor& field() { return field_; }
    juce::Button& pasteButton() { return paste_; }
    juce::Button& openButton() { return open_; }
    juce::String statusText() const { return state_.title(); }
    /** 만드는 곳을 연다 (시험에서 바꾼다) */
    std::function<void (const juce::String&)> openPage = [] (const juce::String& a) { juce::URL (a).launchInDefaultBrowser(); };

private:
    struct Holder : juce::Component
    {
        std::function<void()> onResize;
        void resized() override { if (onResize) onResize(); }
    };

    void timerCallback() override { refresh(); }

    /** 지금 할 차례인 것만 눈에 띄게 */
    void mark()
    {
        const auto typed = field_.getText().isNotEmpty();
        ui::style (open_, opened_ || typed ? ui::Variant::secondary : ui::Variant::primary);
        ui::style (paste_, opened_ && ! typed ? ui::Variant::primary : ui::Variant::secondary);
        ui::style (send_, typed ? ui::Variant::primary : ui::Variant::secondary);
    }

    void refresh()
    {
        const auto& s = accounts_.of (who_);
        const auto busy = s.busy == ai::Accounts::Busy::checking;
        const auto text = busy ? ui::u8 ("확인하는 중…") : s.problem.isNotEmpty() ? s.problem : s.connected ? ai::nameOf (who_) + ui::u8 (" 와 이어졌어요") : juce::String();
        paste_.setEnabled (! busy);
        send_.setEnabled (! busy);
        if (std::exchange (shown_, text) == text)
            return;
        state_.set (AiLine::Mark::dot, text, {}, nullptr, 0, text.isEmpty() ? juce::Colours::transparentBlack : busy ? theme::textDim : s.problem.isNotEmpty() ? theme::orange : theme::primary);
        resized();
        ui::sheetContentChanged (*this);
    }

    ai::Accounts& accounts_;
    const ai::Who who_;
    juce::TextButton open_ { ui::u8 ("열기") }, paste_ { ui::u8 ("붙여 넣기") }, send_ { ui::u8 ("확인") };
    juce::TextEditor field_;
    Holder typed_;
    AiLine make_, put_, state_;
    bool opened_ = false;
    juce::String shown_ { "?" };
    std::unique_ptr<ui::FormList> form_;
    juce::Viewport view_;
};

} // namespace pd
