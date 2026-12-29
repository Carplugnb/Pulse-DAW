#pragma once

#include "../ai/Link.h"
#include "Components.h"

namespace pd
{

/** AI 연결 (시트 안 내용). 지금 필요한 것만 보인다:
    꺼짐 → 스위치와 무엇이 오가는지 · 켰지만 아직 아무도 오지 않음 → 주소를 넣는 세 걸음 · AI 앱이 말을 건 뒤 → 부탁해 볼 말과 한 일 */
class AiPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    explicit AiPage (ai::Link& l) : link_ (l)
    {
        using ui::u8;
        on_.onClick = [this] { link_.setOn (on_.getToggleState()); layLater(); };
        level_.onChange = [this] (int i) { link_.setLevel (i == 0 ? ai::Level::look : ai::Level::change); };
        nearby_.onClick = [this] { link_.setNearby (nearby_.getToggleState()); layLater(); };
        copy_.onClick = [this]
        {
            copied_ = true;
            copyFrom (copy_, link_.address());
            mark();
        };
        open_.onClick = [this]
        {
            opened_ = true;
            juce::URL ("https://claude.ai/customize/connectors").launchInDefaultBrowser();
            mark();
        };
        again_.onClick = [this] { copyFrom (again_, link_.address()); };
        nearbyCopy_.onClick = [this] { copyFrom (nearbyCopy_, "claude mcp add --transport http pulse " + link_.nearbyAddress()); };
        renew_.onClick = [this] { askRenew(); };
        for (auto* b : { &open_, &first_, &again_, &nearbyCopy_, &renew_ })
            ui::style (*b, ui::Variant::secondary);

        // 화면 읽기(TalkBack)에는 단추만 따로 들린다: 무엇을 복사하고 여는지까지
        copy_.setTitle (u8 ("주소 복사"));
        open_.setTitle (u8 ("claude.ai 의 커넥터 화면 열기"));
        nearbyCopy_.setTitle (u8 ("Claude Code 명령 복사"));

        step1_.set (Line::Mark::number, u8 ("주소를 복사해요"), {}, &copy_, 1);
        step2_.set (Line::Mark::number, u8 ("claude.ai 에 붙여 넣어요"), u8 ("추가(Add) › 사용자 지정 커넥터(custom connector)\n이름은 Pulse, 로그인은 없음(No sign-in)"), &open_, 2);
        static const char* const examples[] = { "Pulse 곡에 8마디 드럼과 베이스 넣어 줘", "Pulse 곡을 듣고 믹스에서 고칠 점 알려 줘", "Pulse 곡 멜로디에 맞는 코드 추천해 줘" };
        first_.setTitle (u8 ("부탁할 말 복사"));
        first_.onClick = [this] { copyFrom (first_, juce::String::fromUTF8 (examples[0])); };
        step3_.set (Line::Mark::number, u8 ("Claude 앱에서 부탁해요"), u8 ("“") + u8 (examples[0]) + u8 ("”\n도구를 써도 되는지 물으면 허락해요."), &first_, 3);
        for (size_t i = 0; i < asks_.size(); ++i)
        {
            auto& a = asks_[i];
            const auto text = u8 (examples[i]);
            ui::style (a.copy, ui::Variant::secondary);
            a.copy.setTitle (text + u8 (" 복사"));
            a.copy.onClick = [this, &a, text] { copyFrom (a.copy, text); };
            a.line.set (Line::Mark::none, text, {}, &a.copy);
        }
        other_.set (Line::Mark::none, u8 ("다른 AI 앱에도 넣기"), u8 ("커넥터(MCP)를 받는 앱이면 같은 주소로 이어져요."), &again_);

        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);
        refresh();
        startTimer (300);
    }

    int preferredHeight (int width) override { return form_->heightFor (width); }

    void resized() override
    {
        view_.setBounds (getLocalBounds());
        const auto w = getWidth() - (form_->heightFor (getWidth()) > getHeight() ? 6 : 0);
        form_->setBounds (0, 0, w, form_->heightFor (w));
    }

    void renew()
    {
        link_.renewAddress();
        copied_ = opened_ = false;
        refresh();
    }

    ui::Toggle& onSwitch() { return on_; }
    ui::Toggle& nearbySwitch() { return nearby_; }
    ui::Segmented& levelControl() { return level_; }
    juce::TextButton& copyButton() { return copy_; }
    juce::TextButton& openButton() { return open_; }
    juce::TextButton& renewButton() { return renew_; }
    juce::TextButton& exampleButton (int i) { return asks_[(size_t) i].copy; }
    juce::String statusText() const { return status_.title(); }
    juce::StringArray historyText() const { return history_.lines(); }
    juce::Viewport& viewport() { return view_; }

private:
    /** 표시(번호 · ✓ · 점) · 제목 · 설명 · 단추 한 줄. 글은 너비에 맞춰 접힌다 */
    class Line : public juce::Component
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
            {
                const auto b = first.withWidth (16.0f).withSizeKeepingCentre (16.0f, 16.0f);
                juce::Path p;
                p.startNewSubPath (b.getX() + b.getWidth() * 0.12f, b.getY() + b.getHeight() * 0.52f);
                p.lineTo (b.getX() + b.getWidth() * 0.40f, b.getY() + b.getHeight() * 0.78f);
                p.lineTo (b.getX() + b.getWidth() * 0.90f, b.getY() + b.getHeight() * 0.24f);
                g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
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

    private:
        static constexpr int markWidth = 26, buttonWidth = 100;
        static constexpr float gap = 3.0f;

        std::pair<juce::TextLayout, juce::TextLayout> texts (int width) const
        {
            const auto room = (float) juce::jmax (60, width - (mark_ == Mark::none ? 0 : markWidth) - (button_ != nullptr ? buttonWidth + theme::space::m : 0));
            const auto lay = [room] (const juce::String& text, juce::Font font, juce::Colour colour)
            {
                juce::AttributedString s;
                s.append (text, font, colour);
                s.setWordWrap (juce::AttributedString::byWord);
                s.setLineSpacing (2.0f);
                juce::TextLayout l;
                l.createLayout (s, room);
                return l;
            };
            return { lay (title_, theme::font (theme::type::body), theme::text), lay (detail_, theme::font (theme::type::label), theme::textDim) };
        }

        Mark mark_ = Mark::none;
        juce::String title_, detail_;
        int number_ = 0;
        juce::Colour dot_;
        juce::Component* button_ = nullptr;
    };

    /** 언제 · 무엇을 (새것부터) */
    struct History : juce::Component
    {
        static constexpr int rowHeight = 34, most = 8;
        explicit History (const ai::Link& l) : link (l) {}
        int rows() const { return juce::jmin (most, (int) link.history().size()); }
        juce::StringArray lines() const
        {
            juce::StringArray out;
            for (const auto& d : link.history())
                if (out.size() < most)
                    out.add (textOf (d));
            return out;
        }
        static juce::String textOf (const ai::Link::Did& d) { return d.what + (d.failed ? ui::u8 (" · 안 됐어요") : juce::String()); }
        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds();
            for (const auto& d : link.history())
            {
                if (area.getHeight() < rowHeight)
                    break;
                auto row = area.removeFromTop (rowHeight);
                g.setFont (theme::font (theme::type::caption));
                g.setColour (theme::textDim);
                g.drawText (d.at.toString (false, true, false, true), row.removeFromLeft (46), juce::Justification::centredLeft);
                g.drawText (d.client, row.removeFromRight (86), juce::Justification::centredRight);
                g.setFont (theme::font (theme::type::label));
                g.setColour (d.changed ? theme::text : theme::textDim); // 곡을 바꾼 일이 눈에 먼저 들어오게
                g.drawFittedText (textOf (d), row, juce::Justification::centredLeft, 1, 0.8f);
            }
        }
        const ai::Link& link;
    };

    struct Ask { Line line; juce::TextButton copy { ui::u8 ("복사") }; };

    enum class Now { off, unreachable, connecting, waiting, ready, linked };
    Now now() const
    {
        if (! link_.isOn())
            return Now::off;
        if (! link_.canReachRelay())
            return Now::unreachable;
        switch (link_.state())
        {
            case ai::Relay::State::connected: return link_.aiApp().isEmpty() ? Now::ready : Now::linked;
            case ai::Relay::State::waiting: return Now::waiting;
            default: return Now::connecting;
        }
    }

    /** 단추를 누른 그 자리에서 줄을 다시 놓지 않는다 */
    void layLater()
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AiPage> (this)] { if (safe != nullptr) safe->refresh(); });
    }

    /** 지금 할 차례인 걸음의 단추만 눈에 띄게 */
    void mark()
    {
        step1_.setMark (copied_ ? Line::Mark::done : Line::Mark::number);
        ui::style (copy_, copied_ ? ui::Variant::secondary : ui::Variant::primary);
        ui::style (open_, copied_ && ! opened_ ? ui::Variant::primary : ui::Variant::secondary);
    }

    void lay()
    {
        using ui::u8;
        auto form = std::make_unique<ui::FormList>();
        const auto line = [&form] (Line& l) { form->addTall (l, [&l] (int width) { return l.heightFor (width); }); };
        const auto known = link_.aiApp().isNotEmpty();

        form->addSection (u8 ("AI 연결"));
        form->addRow (u8 ("AI 와 잇기"), on_, 60, u8 ("Claude 같은 AI 앱에 말로 부탁해서 열어 둔 곡을 함께 만들어요"));
        if (! link_.isOn())
        {
            form->addText (u8 ("켜면 AI 앱에 붙여 넣을 주소가 나와요. 그 앱에 부탁할 때만 곡의 내용(트랙 · 음 · 코드 · 손잡이 값 · 화면 그림)이 그리로 가고, 소리와 다른 파일은 가지 않아요."));
            return show (std::move (form));
        }
        line (status_);
        form->addRow (u8 ("AI 가 할 수 있는 일"), level_, 200, u8 ("고친 것은 하나씩 되돌려요"));

        if (known)
        {
            form->addSection (u8 ("이렇게 부탁해 보세요"));
            for (auto& a : asks_)
                line (a.line);
            line (other_);
        }
        else
        {
            form->addSection (u8 ("Claude 에 넣기"));
            line (step1_);
            line (step2_);
            line (step3_);
        }

        form->addSection (u8 ("AI 가 한 일"));
        if (history_.rows() > 0)
            form->addTall (history_, History::rowHeight * history_.rows());
        else
            form->addText (u8 ("아직 없어요. AI 가 곡을 보거나 고치면 여기에 적혀요."));

        form->addSection (u8 ("컴퓨터의 Claude Code"));
        form->addRow (u8 ("같은 Wi-Fi 에서 바로 잇기"), nearby_, 60, u8 ("암호화하지 않으니 집이나 작업실에서만 켜요"));
        if (link_.nearby())
        {
            const auto here = link_.nearbyAddress();
            form->addRow (u8 ("컴퓨터에 넣을 명령"), nearbyCopy_, 100, here.isEmpty() ? u8 ("Wi-Fi 에 붙어 있지 않아요") : here.fromFirstOccurrenceOf ("//", false, false).upToFirstOccurrenceOf ("/", false, false));
            nearbyCopy_.setEnabled (here.isNotEmpty());
        }

        form->addSection (u8 ("알아 두기"));
        form->addText (u8 ("AI 앱에 가는 것은 열어 둔 곡의 트랙 · 음 · 코드 · 손잡이 값, 곡 이름들, 그리고 AI 가 부탁할 때의 화면 그림과 소리를 잰 값이에요. 소리 자체와 다른 파일은 가지 않아요.\n"
                           "중간의 서버는 말을 전하기만 하고 적어 두지 않아요. 주소를 아는 사람은 누구나 이을 수 있으니 남에게 보이지 마세요."));
        form->addRow (u8 ("주소 새로 만들기"), renew_, 100, u8 ("주소가 남에게 알려졌을 때 바꿔요"));
        show (std::move (form));
    }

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

    void askRenew()
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle (ui::u8 ("주소 새로 만들기"))
                                          .withMessage (ui::u8 ("예전 주소로 이은 AI 앱은 바로 끊겨요. 새 주소를 다시 넣어야 해요."))
                                          .withButton (ui::u8 ("새로 만들기"), 1)
                                          .withButton (ui::u8 ("취소"), 0)
                                          .withAssociatedComponent (this),
                                      [safe = juce::Component::SafePointer<AiPage> (this)] (int result)
                                      {
                                          if (safe != nullptr && result == 1)
                                              safe->renew();
                                      });
    }

    void copyFrom (juce::TextButton& b, const juce::String& text)
    {
        juce::SystemClipboard::copyTextToClipboard (text);
        putBack();
        copiedFrom_ = &b;
        copiedLabel_ = b.getButtonText();
        copiedAt_ = juce::Time::getMillisecondCounter();
        b.setButtonText (ui::u8 ("복사했어요"));
    }

    void putBack()
    {
        if (copiedFrom_ != nullptr)
            copiedFrom_->setButtonText (copiedLabel_);
        copiedFrom_ = nullptr;
    }

    void timerCallback() override
    {
        refresh();
        if (copiedFrom_ != nullptr && juce::Time::getMillisecondCounter() - copiedAt_ > 2500)
            putBack();
    }

    void refresh()
    {
        using ui::u8;
        on_.setToggleState (link_.isOn(), juce::dontSendNotification);
        level_.setSelected (link_.level() == ai::Level::look ? 0 : 1);
        nearby_.setToggleState (link_.nearby(), juce::dontSendNotification);

        const auto state = now();
        const auto app = link_.aiApp();
        const auto shown = juce::String ((int) state) + app + "/" + juce::String (history_.rows()) + "/" + (link_.nearby() ? "n" + link_.nearbyAddress() : juce::String());
        if (std::exchange (shown_, shown) != shown)
        {
            switch (state)
            {
                case Now::off: status_.set (Line::Mark::dot, u8 ("꺼짐"), {}, nullptr, 0, theme::textDim); break;
                case Now::unreachable: status_.set (Line::Mark::dot, u8 ("이 기기에서는 같은 Wi-Fi 로만 이을 수 있어요"), {}, nullptr, 0, theme::textDim); break;
                case Now::connecting: status_.set (Line::Mark::dot, u8 ("서버에 잇는 중이에요"), {}, nullptr, 0, theme::textDim); break;
                case Now::waiting: status_.set (Line::Mark::dot, u8 ("서버에 닿지 못했어요"), u8 ("인터넷이 되는지 봐 주세요. 저절로 다시 해 볼게요."), nullptr, 0, theme::orange); break;
                case Now::ready: status_.set (Line::Mark::dot, u8 ("준비됐어요"), u8 ("아래 차례대로 Claude 에 주소를 넣으면 이어져요."), nullptr, 0, theme::textDim); break;
                case Now::linked: status_.set (Line::Mark::dot, app + u8 (" 와 이어져 있어요"), u8 ("다른 앱을 보는 동안에도 이어져 있고, 30분 동안 부르지 않으면 쉬어요."), nullptr, 0, theme::primary); break;
            }
            mark();
            lay();
        }
        if (std::exchange (shownJobs_, link_.history().empty() ? juce::int64 (0) : link_.history().front().at.toMilliseconds() + (juce::int64) link_.history().size()) != shownJobs_)
            history_.repaint();
    }

    ai::Link& link_;
    ui::Toggle on_, nearby_;
    ui::Segmented level_ { juce::StringArray { juce::String::fromUTF8 ("보기만"), juce::String::fromUTF8 ("고치기까지") } };
    juce::TextButton copy_ { ui::u8 ("복사") }, open_ { ui::u8 ("열기") }, first_ { ui::u8 ("복사") }, again_ { ui::u8 ("주소 복사") }, renew_ { ui::u8 ("새로 만들기") }, nearbyCopy_ { ui::u8 ("복사") };
    std::array<Ask, 3> asks_;
    Line status_, step1_, step2_, step3_, other_;
    History history_ { link_ };
    bool copied_ = false, opened_ = false;
    juce::TextButton* copiedFrom_ = nullptr;
    juce::String copiedLabel_, shown_;
    juce::uint32 copiedAt_ = 0;
    juce::int64 shownJobs_ = -1;
    std::unique_ptr<ui::FormList> form_; // 위의 것들을 자식으로 두므로 먼저 지워진다
    juce::Viewport view_;
};

} // namespace pd
