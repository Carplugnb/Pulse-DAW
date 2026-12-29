#pragma once

#include "../ai/Chat.h"
#include "AiParts.h"
#include "Haptics.h"
#include "Icons.h"

namespace pd
{

/** AI 대화 칸. 넓은 화면에서는 옆 칸으로, 휴대폰을 세우면 아래에서 올라오는 판으로 뜬다 (MainComponent 가 자리를 정한다): 어느 쪽이든 곡이 함께 보인다.
    이은 AI 가 없으면 고르는 화면이, 있으면 대화가 보인다. */
class ChatView : public juce::Component, private juce::KeyListener, private juce::Timer
{
public:
    ChatView (ai::Chat& c, ai::Accounts& a, Session& s) : chat_ (c), accounts_ (a), talk_ (*this, s)
    {
        using ui::u8;
        who_.onClick = [this] { showMenu(); };
        fresh_.onClick = [this] { chat_.startOver(); };
        close_.onClick = [this] { if (onClose) onClose(); };
        for (auto* b : std::initializer_list<juce::Component*> { &who_, &fresh_, &close_ })
            addAndMakeVisible (b);

        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);

        field_.setMultiLine (true);
        field_.setReturnKeyStartsNewLine (true);
        field_.setFont (theme::font (theme::type::body));
        field_.setIndents (theme::space::m, 10);
        field_.setScrollbarsShown (false);
        field_.setTextToShowWhenEmpty (u8 ("말로 부탁하기"), theme::textDim);
        field_.setTitle (u8 ("부탁할 말"));
        field_.getProperties().set ("bare", true); // 바탕은 보내기 단추와 함께 여기서 그린다
        field_.onTextChange = [this] { composerChanged(); };
        field_.addKeyListener (this);
        addAndMakeVisible (field_);
        send_.onClick = [this] { chat_.isBusy() ? chat_.stop() : send(); };
        addAndMakeVisible (send_);

        for (size_t i = 0; i < cards_.size(); ++i)
        {
            cards_[i] = std::make_unique<AiAccountCard> (a, ai::everyone[i]);
            cards_[i]->onKey = [this] (ai::Who w) { if (onKey) onKey (w); };
        }
        setup_ = std::make_unique<ui::FormList>();
        setup_->addSection (u8 ("누구와 만들까요"));
        setup_->addText (u8 ("하나를 이으면 곡을 보면서 말로 부탁할 수 있어요. ") + whatGoesToTheAi());
        for (auto& card : cards_)
            setup_->addTall (*card, [c2 = card.get()] (int width) { return c2->heightFor (width); });
        refresh();
    }
    ~ChatView() override { field_.removeKeyListener (this); }

    std::function<void()> onClose, onSettings;
    std::function<void (ai::Who)> onKey;
    /** 화면 자판이 아니라 달린 키보드로 쓰는 중인지: 그때는 엔터가 보내기다 */
    std::function<bool()> hasKeyboard;
    std::function<void()> onShortChanged;

    /** 휴대폰을 세운 화면: 아래에서 올라온 판으로. 손잡이가 생기고, 적는 줄만 남게 접을 수 있다 */
    void setSheet (bool s, bool hidesSong)
    {
        hidesSong_ = s && hidesSong;
        if (std::exchange (sheet_, s) == s)
            return;
        short_ = false; // 접는 것은 세운 화면에서만 뜻이 있다
        resized();
    }
    void setShort (bool s)
    {
        if (std::exchange (short_, s && sheet_) == (s && sheet_))
            return;
        resized();
        repaint();
        if (onShortChanged)
            onShortChanged();
    }
    bool isShort() const { return short_; }
    static constexpr int shortHeight = 104;

    /** 계정이나 대화가 달라졌다 */
    void refresh()
    {
        const auto any = accounts_.any();
        for (auto& c : cards_)
            c->refresh();
        auto* wanted = any ? (juce::Component*) &talk_ : setup_.get();
        if (view_.getViewedComponent() != wanted)
        {
            view_.setViewedComponent (wanted, false);
            resized();
        }
        const auto who = accounts_.who();
        const auto text = any ? ai::nameOf (who) : ui::u8 ("AI");
        if (who_.getButtonText() != text)
        {
            who_.setButtonText (text);
            resized();
        }
        fresh_.setEnabled (! chat_.lines().empty());
        field_.setVisible (any);
        send_.setVisible (any);
        send_.set (chat_.isBusy(), field_.getText().trim().isNotEmpty(), chat_.state() == ai::Chat::State::stopping);

        if (! any)
            layForm();
        else if (talk_.sync())
            layTalk();
        const auto busy = chat_.isBusy();
        if (busy != isTimerRunning())
            busy ? startTimer (50) : stopTimer();
        if (std::exchange (wasBusy_, busy) && ! busy && ! chat_.lines().empty())
            a11y::announce (chat_.lines().back().text);
        repaint();
    }

    void say (const juce::String& text)
    {
        chat_.say (text);
        follow_ = true;
        layTalk();
        if (hidesSong_)
            setShort (true); // 작은 휴대폰을 눕히면 이 칸이 화면을 다 덮는다: 보냈으면 접어서 곡이 보이게
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        if (sheet_)
        {
            g.setColour (theme::outlineVariant);
            g.fillRect (0, 0, getWidth(), 1);
            g.setColour (theme::textDim.withAlpha (0.4f));
            g.fillRoundedRectangle (juce::Rectangle<float> (32.0f, 4.0f).withCentre ({ (float) getWidth() * 0.5f, 8.0f }), 2.0f);
        }
        if (! accounts_.any() && ! short_)
        {
            g.setColour (theme::text);
            g.setFont (theme::font (theme::type::title, true));
            g.drawText (ui::u8 ("AI 와 만들기"), header_.withTrimmedLeft (theme::space::l), juce::Justification::centredLeft);
        }
        else if (! short_ && accounts_.of (accounts_.who()).plan)
        {
            // 누구의 돈으로 쓰는지가 고르는 단추 곁에 보이게
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::caption));
            g.drawText (ui::u8 ("내 요금제로"), juce::Rectangle<int> (who_.getRight() + theme::space::s, header_.getY(), juce::jmax (0, fresh_.getX() - who_.getRight() - theme::space::m), header_.getHeight()), juce::Justification::centredLeft, true);
        }
        if (short_)
        {
            const auto doing = chat_.doing();
            auto row = header_.reduced (theme::space::l, 0);
            if (chat_.isBusy())
                drawSpinner (g, row.removeFromLeft (22).toFloat());
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::label));
            g.drawText (doing.isNotEmpty() ? doing : chat_.lines().empty() ? juce::String() : chat_.lines().back().text.upToFirstOccurrenceOf ("\n", false, false), row, juce::Justification::centredLeft, true);
        }
        if (field_.isVisible())
        {
            g.setColour (theme::surfaceHighest);
            g.fillRoundedRectangle (box_.toFloat(), 22.0f);
            if (field_.hasKeyboardFocus (true))
            {
                g.setColour (theme::primary);
                g.drawRoundedRectangle (box_.toFloat().reduced (0.75f), 21.25f, 1.5f);
            }
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (sheet_)
            r.removeFromTop (12);
        const auto low = ! short_ && r.getHeight() < 180; // 눕힌 휴대폰에서 자판이 올라왔다: 적는 칸과 마지막 말만
        header_ = r.removeFromTop (short_ ? 26 : low ? 0 : 46);
        if (! short_ && ! low)
        {
            auto h = header_.reduced (theme::space::s, 4);
            close_.setBounds (h.removeFromRight (h.getHeight()));
            fresh_.setBounds (h.removeFromRight (h.getHeight()));
            h.removeFromLeft (theme::space::xs);
            const auto w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), who_.getButtonText())) + 48;
            who_.setBounds (h.removeFromLeft (juce::jmin (w, h.getWidth())));
        }
        view_.setVisible (! short_);
        close_.setVisible (! short_ && ! low);
        for (auto* b : std::initializer_list<juce::Component*> { &who_, &fresh_ })
            b->setVisible (! short_ && ! low && accounts_.any());
        if (accounts_.any())
        {
            const auto lines = juce::jlimit (1, short_ ? 2 : 5, fieldLines (r.getWidth()));
            auto bottom = r.removeFromBottom (lines * lineHeight() + 24 + 2 * theme::space::s);
            box_ = bottom.reduced (theme::space::s);
            send_.setBounds (box_.withTrimmedTop (box_.getHeight() - 44).removeFromRight (44));
            field_.setBounds (box_.withTrimmedRight (44));
        }
        if (! short_) // 접힌 동안에는 앞의 크기대로 두고 새 말을 따라간다: 펴면 그대로 맨 아래가 보인다
        {
            follow_ = follow_ || atEnd();
            view_.setBounds (r);
        }
        if (accounts_.any())
            layTalk();
        else
            layForm();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        // 손잡이: 톡 하거나 끌어서 접고 편다
        if (! sheet_ || (e.getMouseDownY() > header_.getBottom()))
            return;
        const auto dy = e.getDistanceFromDragStartY();
        if (std::abs (dy) < 8 ? (short_ || e.getMouseDownY() < 14) : (dy > 0) != short_)
        {
            haptics::tick();
            setShort (! short_);
        }
    }

    // ---- 시험용 ----
    juce::TextEditor& field() { return field_; }
    juce::Button& sendButton() { return send_; }
    juce::Button& whoButton() { return who_; }
    juce::Button& freshButton() { return fresh_; }
    juce::Button& closeButton() { return close_; }
    juce::Button& undoButton() { return talk_.undo; }
    juce::Button& fixButton() { return talk_.fix; }
    juce::Button& againButton() { return talk_.again; }
    juce::Button& suggestion (int i) { return *talk_.asks[(size_t) i]; }
    AiAccountCard& card (ai::Who w) { return *cards_[(size_t) w]; }
    juce::Viewport& viewport() { return view_; }
    bool showsSetup() const { return view_.getViewedComponent() == setup_.get(); }
    juce::StringArray shownText() const { return talk_.texts(); }

private:
    //==============================================================================
    /** AI 가 적은 글: 굵게(**) · 목록(- ) · 제목(#) 만 알아듣고 나머지 표시는 뺀다 */
    static juce::AttributedString formatted (const juce::String& text, juce::Colour colour)
    {
        juce::AttributedString out;
        const auto plain = theme::font (theme::type::body), strong = theme::strong (theme::type::body);
        auto first = true;
        for (auto l : juce::StringArray::fromLines (text))
        {
            const auto t = l.trimStart();
            if (t.startsWith ("```"))
                continue;
            if (! std::exchange (first, false))
                out.append ("\n", plain, colour);
            auto heading = false;
            if (t.startsWithChar ('#'))
            {
                heading = true;
                l = t.trimCharactersAtStart ("#").trimStart();
            }
            else if (t.startsWith ("- ") || t.startsWith ("* "))
                l = ui::u8 ("• ") + t.substring (2);
            const auto pieces = juce::StringArray::fromTokens (l.replace ("`", "").replace ("**", "\x01"), "\x01", {});
            for (int i = 0; i < pieces.size(); ++i)
                if (pieces[i].isNotEmpty())
                    out.append (pieces[i], heading || i % 2 == 1 ? strong : plain, colour);
        }
        out.setWordWrap (juce::AttributedString::byWord);
        out.setLineSpacing (3.0f);
        return out;
    }

    /** 말 한 덩이. 길게 누르면 복사한다 */
    struct Bubble : juce::Component, private juce::Timer
    {
        using Kind = ai::Chat::Line::Kind;
        int id = 0;

        void set (const ai::Chat::Line& l)
        {
            if (id == l.id && text == l.text)
                return;
            id = l.id;
            kind = l.kind;
            text = l.text;
            laidFor = 0;
            setTitle (kind == Kind::person ? ui::u8 ("나: ") + text : text);
            repaint();
        }
        int heightFor (int width)
        {
            lay (width);
            return juce::roundToInt (std::ceil (layout.getHeight())) + (kind == Kind::person ? 20 : kind == Kind::mind ? 4 : 2);
        }
        void lay (int width)
        {
            if (std::exchange (laidFor, width) == width)
                return;
            if (kind == Kind::person)
            {
                juce::AttributedString s;
                s.append (text, theme::font (theme::type::body), theme::onPrimaryContainer);
                s.setWordWrap (juce::AttributedString::byWord);
                s.setLineSpacing (2.0f);
                layout.createLayout (s, (float) juce::jmax (40, width * 86 / 100 - 2 * theme::space::m));
            }
            else if (kind == Kind::mind)
                layout.createLayout (formatted (text, theme::text), (float) width);
            else
                layout = AiLine::wrapped (text, theme::font (theme::type::label), kind == Kind::trouble ? theme::orange : theme::textDim, (float) (width - (kind == Kind::did ? 22 : 0)));
        }
        void paint (juce::Graphics& g) override
        {
            lay (getWidth());
            if (kind == Kind::person)
            {
                const auto r = getLocalBounds().toFloat().removeFromRight (std::ceil (layout.getWidth()) + 2.0f * (float) theme::space::m);
                g.setColour (theme::primaryContainer);
                g.fillRoundedRectangle (r, theme::corner::card);
                layout.draw (g, r.reduced ((float) theme::space::m, 10.0f));
            }
            else if (kind == Kind::did)
            {
                g.setColour (theme::primary);
                AiLine::drawTick (g, { 0.0f, 2.0f, 13.0f, 13.0f });
                layout.draw (g, getLocalBounds().toFloat().withTrimmedLeft (22.0f));
            }
            else
                layout.draw (g, getLocalBounds().toFloat());
        }
        void mouseDown (const juce::MouseEvent& e) override { e.mods.isPopupMenu() ? menu() : startTimer (IconButton::holdMs); }
        void mouseDrag (const juce::MouseEvent& e) override { if (e.getDistanceFromDragStart() > 10) stopTimer(); }
        void mouseUp (const juce::MouseEvent&) override { stopTimer(); }
        void timerCallback() override
        {
            stopTimer();
            haptics::click();
            menu();
        }
        void menu()
        {
            juce::PopupMenu m;
            m.addItem (ui::u8 ("복사"), [t = text] { juce::SystemClipboard::copyTextToClipboard (t); });
            ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
        }
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText); }

        Kind kind = Kind::person;
        juce::String text;
        juce::TextLayout layout;
        int laidFor = 0;
    };

    /** 부탁해 볼 말 하나 */
    struct Suggestion : juce::Button
    {
        Suggestion() : juce::Button ({}) { setWantsKeyboardFocus (false); }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            g.setColour (theme::stateLayer (theme::surfaceHighest, theme::text, over, down));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::corner::card);
            g.setColour (theme::text);
            g.setFont (theme::font (theme::type::body));
            g.drawFittedText (getButtonText(), getLocalBounds().reduced (theme::space::l, theme::space::xs), juce::Justification::centredLeft, 2, 0.9f);
        }
    };

    /** 대화 전체 (밀어 보는 칸의 속) */
    struct Talk : juce::Component
    {
        Talk (ChatView& v, Session& s) : view (v), session (s)
        {
            for (auto& a : asks)
            {
                a = std::make_unique<Suggestion>();
                a->onClick = [this, b = a.get()] { view.say (b->getButtonText()); };
                addChildComponent (*a);
            }
            undo.onClick = [this] { view.chat_.undoLast(); };
            again.onClick = [this] { view.chat_.tryAgain(); };
            fix.onClick = [this] { if (doFix) doFix(); };
            for (auto* b : { &undo, &again, &fix })
            {
                ui::style (*b, ui::Variant::secondary);
                addChildComponent (*b);
            }
        }

        /** 대화를 따라잡는다. 높이가 달라졌을 수 있으면 true */
        bool sync()
        {
            const auto& lines = view.chat_.lines();
            juce::String now;
            now << (int) view.chat_.isBusy() << (int) view.chat_.canTryAgain() << view.chat_.undoable() << "/" << (lines.empty() ? 0 : lines.back().id) << "/" << (int) lines.size() << "/"
                << (lines.empty() ? (int) session.isBlank() : lines.back().text.length());
            if (std::exchange (shown, now) == now)
                return false;

            // 사라진 것은 지우고, 있던 것은 그대로 쓰고, 새것은 만든다
            std::vector<std::unique_ptr<Bubble>> next;
            size_t at = 0;
            for (const auto& l : lines)
            {
                while (at < bubbles.size() && bubbles[at]->id < l.id)
                    ++at;
                auto b = at < bubbles.size() && bubbles[at]->id == l.id ? std::move (bubbles[at++]) : std::make_unique<Bubble>();
                b->set (l);
                if (b->getParentComponent() != this)
                    addAndMakeVisible (*b);
                next.push_back (std::move (b));
            }
            bubbles = std::move (next);

            const auto busy = view.chat_.isBusy();
            const auto steps = view.chat_.undoable();
            undo.setButtonText (steps > 1 ? juce::String (steps) + ui::u8 ("가지 모두 되돌리기") : ui::u8 ("되돌리기"));
            undo.setVisible (! busy && steps > 0);
            again.setVisible (view.chat_.canTryAgain());
            fix.setVisible (false);
            if (! busy && ! lines.empty() && lines.back().kind == ai::Chat::Line::Kind::trouble)
                offerFix (lines.back().why);

            static const char* const start[] = { "8마디 드럼과 베이스로 시작해 줘", "잔잔한 코드 진행 하나 만들어 줘", "밝은 느낌의 8마디 멜로디 만들어 줘" };
            static const char* const more[] = { "이 곡 듣고 고칠 점 알려 줘", "여기에 어울리는 트랙 하나 더해 줘", "뒤에 이어질 8마디 만들어 줘" };
            const auto blank = session.isBlank();
            for (size_t i = 0; i < asks.size(); ++i)
            {
                asks[i]->setButtonText (ui::u8 (blank ? start[i] : more[i]));
                asks[i]->setVisible (lines.empty());
            }
            repaint();
            return true;
        }

        /** 안 된 까닭에 맞는 단추 */
        void offerFix (ai::Trouble::Kind why)
        {
            using Why = ai::Trouble::Kind;
            juce::String text;
            const auto plan = view.accounts_.of (view.accounts_.who()).plan;
            if (why == Why::signIn || why == Why::credit || why == Why::plan)
            {
                text = ui::u8 ("AI 설정");
                doFix = [this] { if (view.onSettings) view.onSettings(); };
            }
            else if (why == Why::limit && plan)
            {
                text = ui::u8 ("사용량 보기");
                doFix = [] { juce::URL (AiAccountCard::usagePage).launchInDefaultBrowser(); };
            }
            else if (why == Why::model || why == Why::limit)
            {
                text = ui::u8 ("모델 고르기");
                doFix = [this] { view.showMenu(); };
            }
            else if (why == Why::tooLong)
            {
                text = ui::u8 ("새 대화");
                doFix = [this] { view.chat_.startOver(); };
            }
            fix.setButtonText (text);
            fix.setVisible (text.isNotEmpty());
        }
        /** 이 너비로 다시 놓고 높이를 돌려준다 */
        int lay (int width)
        {
            const auto inner = width - 2 * theme::space::l;
            auto y = theme::space::s;
            auto before = Bubble::Kind::person;
            for (auto& b : bubbles)
            {
                // 말이 바뀔 때는 넓게, 한 일끼리는 붙여서
                y += b->kind == Bubble::Kind::person ? theme::space::l : b->kind == Bubble::Kind::did && before == Bubble::Kind::did ? theme::space::xs : theme::space::m;
                const auto h = b->heightFor (inner);
                b->setBounds (theme::space::l, y, inner, h);
                y += h;
                before = b->kind;
            }
            if (bubbles.empty())
            {
                helloAt = y + theme::space::s;
                y = helloAt + 34;
                for (auto& a : asks)
                {
                    a->setBounds (theme::space::l, y, inner, theme::size::touch);
                    y += theme::size::touch + theme::space::s;
                }
            }
            doingAt = y + theme::space::m;
            if (view.chat_.isBusy())
                y = doingAt + 22;
            auto row = juce::Rectangle<int> (theme::space::l, y + theme::space::m, inner, theme::size::control);
            auto any = false;
            for (auto* b : { &again, &fix, &undo })
                if (b->isVisible())
                {
                    any = true;
                    const auto w = juce::jmax (88, juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), b->getButtonText())) + 2 * theme::space::xl);
                    b->setBounds (row.removeFromLeft (juce::jmin (w, row.getWidth())));
                    row.removeFromLeft (theme::space::s);
                }
            return y + (any ? theme::space::m + theme::size::control : 0) + theme::space::l;
        }

        void paint (juce::Graphics& g) override
        {
            if (bubbles.empty())
            {
                g.setColour (theme::text);
                g.setFont (theme::font (theme::type::title, true));
                g.drawText (ui::u8 ("무엇을 해 볼까요?"), theme::space::l, helloAt, getWidth() - 2 * theme::space::l, 24, juce::Justification::centredLeft);
            }
            if (const auto doing = view.chat_.doing(); doing.isNotEmpty())
            {
                auto row = juce::Rectangle<int> (theme::space::l, doingAt, getWidth() - 2 * theme::space::l, 22);
                drawSpinner (g, row.removeFromLeft (22).toFloat());
                g.setColour (theme::textDim);
                g.setFont (theme::font (theme::type::label));
                g.drawText (doing, row, juce::Justification::centredLeft, true);
            }
        }
        juce::Rectangle<int> doingArea() const { return { 0, doingAt, getWidth(), 22 }; }
        juce::StringArray texts() const
        {
            juce::StringArray out;
            for (const auto& b : bubbles)
                out.add (b->text);
            return out;
        }

        ChatView& view;
        Session& session;
        std::vector<std::unique_ptr<Bubble>> bubbles;
        std::array<std::unique_ptr<Suggestion>, 3> asks;
        juce::TextButton undo, again { ui::u8 ("다시 해 보기") }, fix;
        std::function<void()> doFix;
        juce::String shown { "?" };
        int doingAt = 0, helloAt = 0;
    };

    /** 보내기 (화살표) · 하는 중이면 멈추기 (네모) */
    struct SendButton : juce::Button
    {
        SendButton() : juce::Button ("Send") { setWantsKeyboardFocus (false); }
        void set (bool busy, bool ready, bool stopping)
        {
            setEnabled (busy ? ! stopping : ready);
            if (std::exchange (busy_, busy) != busy || getTitle().isEmpty())
                setTitle (busy ? ui::u8 ("멈추기") : ui::u8 ("보내기"));
            repaint();
        }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto c = getLocalBounds().toFloat().withSizeKeepingCentre (34.0f, 34.0f);
            const auto on = isEnabled();
            g.setColour (on ? theme::stateLayer (theme::primary, theme::onPrimary, over, down) : theme::text.withAlpha (0.10f));
            g.fillEllipse (c);
            g.setColour (on ? theme::onPrimary : theme::text.withAlpha (0.38f));
            if (busy_)
                g.fillRoundedRectangle (c.withSizeKeepingCentre (11.0f, 11.0f), 2.0f);
            else
            {
                const auto m = c.getCentre();
                juce::Path p;
                p.startNewSubPath (m.x, m.y + 7.0f);
                p.lineTo (m.x, m.y - 6.5f);
                p.startNewSubPath (m.x - 5.5f, m.y - 1.0f);
                p.lineTo (m.x, m.y - 6.5f);
                p.lineTo (m.x + 5.5f, m.y - 1.0f);
                g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
        bool busy_ = false;
    };

    static void drawSpinner (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto r = area.withSizeKeepingCentre (14.0f, 14.0f).withX (area.getX());
        const auto turn = ui::animationsEnabled() ? (float) (juce::Time::getMillisecondCounter() % 1000) * 0.001f * juce::MathConstants<float>::twoPi : 0.0f;
        juce::Path p;
        p.addCentredArc (r.getCentreX(), r.getCentreY(), 6.0f, 6.0f, turn, 0.0f, 4.4f, true);
        g.setColour (theme::primary);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    //==============================================================================
    void send()
    {
        const auto text = field_.getText().trim();
        if (text.isEmpty() || chat_.isBusy())
            return;
        field_.clear();
        // 화면 자판은 내린다: 곡이 바뀌는 것을 볼 자리가 난다
        if (hasKeyboard == nullptr || ! hasKeyboard())
            field_.giveAwayKeyboardFocus();
        say (text);
        composerChanged();
    }

    bool keyPressed (const juce::KeyPress& k, juce::Component*) override
    {
        if (! k.isKeyCode (juce::KeyPress::returnKey) || k.getModifiers().isShiftDown() || hasKeyboard == nullptr || ! hasKeyboard())
            return false;
        send();
        return true;
    }

    void composerChanged()
    {
        send_.set (chat_.isBusy(), field_.getText().trim().isNotEmpty(), chat_.state() == ai::Chat::State::stopping);
        if (std::exchange (lines_, fieldLines (getWidth())) != lines_)
            resized();
    }
    static int lineHeight() { return juce::roundToInt (theme::font (theme::type::body).getHeight() * 1.1f); }
    int fieldLines (int width) const
    {
        const auto text = field_.getText();
        if (text.isEmpty())
            return 1;
        juce::AttributedString s;
        s.append (text + (text.endsWithChar ('\n') ? " " : ""), theme::font (theme::type::body), theme::text);
        juce::TextLayout l;
        l.createLayout (s, (float) juce::jmax (40, width - 2 * theme::space::s - 44 - 2 * theme::space::m - 4));
        return juce::jmax (1, l.getNumLines());
    }

    bool atEnd() const { return view_.getViewPositionY() + view_.getHeight() >= talk_.getHeight() - 48; }
    void layTalk()
    {
        if (view_.getViewedComponent() != &talk_ || view_.getWidth() <= 0)
            return;
        // 맨 아래를 보고 있었으면 따라 내려간다. 위를 읽는 중이면 그대로 둔다
        const auto stay = follow_ || atEnd();
        const auto w = view_.getWidth() - 6;
        talk_.setSize (w, juce::jmax (view_.getHeight(), talk_.lay (w)));
        if (stay)
            view_.setViewPosition (0, juce::jmax (0, talk_.getHeight() - view_.getHeight()));
        follow_ = false;
    }
    void layForm()
    {
        if (view_.getViewedComponent() != setup_.get() || view_.getWidth() <= 0)
            return;
        const auto w = view_.getWidth() - 6;
        setup_->setBounds (0, setup_->getY(), w, setup_->heightFor (w));
        setup_->resized();
    }

    void timerCallback() override
    {
        // 도는 표시와 남은 초만 다시 그린다
        if (short_)
            repaint (header_);
        else
            talk_.repaint (talk_.doingArea());
    }

    void showMenu()
    {
        using ui::u8;
        const auto who = accounts_.who();
        const auto& s = accounts_.of (who);
        const juce::Component::SafePointer<ChatView> safe (this);
        juce::PopupMenu m;
        for (const auto w : ai::everyone)
            if (accounts_.of (w).connected)
                m.addItem (ai::nameOf (w), true, w == who, [safe, w] { if (safe != nullptr) safe->accounts_.choose (w); });
        m.addItem (u8 ("다른 AI 잇기 · 끊기…"), [safe] { if (safe != nullptr && safe->onSettings) safe->onSettings(); });
        m.addSectionHeader (u8 ("모델"));
        const auto model = accounts_.model (who).id;
        for (size_t i = 0; i < s.models.size() && i < 16; ++i)
            m.addItem (s.models[i].name, true, s.models[i].id == model, [safe, who, id = s.models[i].id] { if (safe != nullptr) safe->accounts_.chooseModel (who, id); });
        m.addSeparator();
        if (s.plan)
            m.addItem (u8 ("요금제 사용량 보기"), [] { juce::URL (AiAccountCard::usagePage).launchInDefaultBrowser(); });
        else
        {
            const auto n = [] (juce::int64 v) { return v < 1000 ? juce::String (v) : v < 10000 ? juce::String ((double) v / 1000.0, 1) + ui::u8 ("천") : juce::String ((double) v / 10000.0, 1) + ui::u8 ("만"); };
            m.addItem (u8 ("이 대화: 보낸 글 ") + n (chat_.used().in) + u8 (" · 받은 글 ") + n (chat_.used().out) + u8 (" 토큰"), false, false, [] {});
        }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (who_));
    }

    ai::Chat& chat_;
    ai::Accounts& accounts_;
    ui::Chip who_ { {}, ui::Chip::Kind::menu };
    IconButton fresh_ { "New chat", icons::Kind::pencilTool }, close_ { "Close", icons::Kind::close };
    juce::TextEditor field_;
    SendButton send_;
    juce::Rectangle<int> header_, box_;
    bool sheet_ = false, short_ = false, hidesSong_ = false, follow_ = false, wasBusy_ = false;
    int lines_ = 1;
    std::array<std::unique_ptr<AiAccountCard>, 3> cards_;
    std::unique_ptr<ui::FormList> setup_;
    Talk talk_;
    juce::Viewport view_; // 위의 것들을 보여 준다: 먼저 지워진다
};

} // namespace pd
