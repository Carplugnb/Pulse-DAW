#pragma once

#include "../ai/Link.h"
#include "Components.h"

namespace pd
{

/** AI 연결의 지금 상태를 한 줄로 */
inline juce::String aiStatusText (const ai::Link& link)
{
    using ui::u8;
    if (! link.isOn())
        return u8 ("꺼짐");
    if (! link.canReachRelay())
        return u8 ("이 기기에서는 같은 Wi-Fi 로만 이을 수 있어요");
    switch (link.state())
    {
        case ai::Relay::State::connected: return u8 ("이어져 있어요");
        case ai::Relay::State::waiting: return u8 ("서버에 닿지 못했어요 · 곧 다시 해 볼게요");
        default: return u8 ("잇는 중이에요");
    }
}

/** AI 연결 (시트 안 내용): 켜고 끄기 · 어디까지 · Claude 에 붙여 넣을 주소 · 같은 Wi-Fi · AI 가 한 일 */
class AiPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    explicit AiPage (ai::Link& l) : link_ (l)
    {
        using ui::u8;
        on_.onClick = [this] { link_.setOn (on_.getToggleState()); refresh(); };
        level_.onChange = [this] (int i) { link_.setLevel (i == 0 ? ai::Level::look : ai::Level::change); refresh(); };
        nearby_.onClick = [this] { link_.setNearby (nearby_.getToggleState()); refresh(); };
        for (auto* l1 : { &status_, &nearbyStatus_ })
        {
            l1->setFont (theme::font (theme::type::body));
            l1->setColour (juce::Label::textColourId, theme::text);
            l1->setJustificationType (juce::Justification::centredRight);
            l1->setMinimumHorizontalScale (0.75f);
        }
        ui::style (copy_, ui::Variant::primary);
        copy_.onClick = [this] { copied (copy_, link_.address()); };
        ui::style (connectors_, ui::Variant::secondary);
        connectors_.onClick = [] { juce::URL ("https://claude.ai/customize/connectors").launchInDefaultBrowser(); };
        ui::style (renew_, ui::Variant::secondary);
        renew_.onClick = [this]
        {
            link_.renewAddress();
            renew_.setButtonText (ui::u8 ("새로 만들었어요"));
            refresh();
        };
        ui::style (nearbyCopy_, ui::Variant::secondary);
        nearbyCopy_.onClick = [this] { copied (nearbyCopy_, "claude mcp add --transport http pulse " + link_.nearbyAddress()); };

        auto form = std::make_unique<ui::FormList>();
        form->addSection (u8 ("AI 연결"));
        form->addRow (u8 ("AI 와 잇기"), on_, 60, u8 ("Claude 같은 AI 앱에 말로 부탁하면 열어 둔 곡을 함께 만들어요"));
        form->addRow (u8 ("상태"), status_, 0);
        form->addRow (u8 ("어디까지"), level_, 220, u8 ("고친 것은 하나씩 되돌려요"));
        form->addSection (u8 ("Claude 에서 쓰기"));
        form->addText (u8 ("1. '주소 복사' 를 누르고 '커넥터 화면 열기' 를 눌러요. 브라우저에서 claude.ai/customize/connectors 를 열어도 돼요.\n"
                           "2. 추가(Add) › 사용자 지정 커넥터(custom connector)에 복사한 주소를 붙여 넣어요. 이름은 Pulse, 로그인 방식은 '로그인 없음(No sign-in)'이에요.\n"
                           "3. Claude 앱에서 새 대화를 열고 이렇게 말해 보세요: Pulse 에 열어 둔 곡을 보고, 여덟 마디 드럼과 베이스를 만들어 줘.\n"
                           "Claude 가 도구를 써도 되는지 물으면 허락해요. 늘 허락해 두면 다음부터 묻지 않아요."));
        form->addWide (buttons_);
        form->addRow (u8 ("주소 새로 만들기"), renew_, 130, u8 ("예전 주소로는 더 이을 수 없게 돼요"));
        form->addSection (u8 ("같은 Wi-Fi 에서 바로 쓰기"));
        form->addRow (u8 ("바로 잇기"), nearby_, 60, u8 ("같은 Wi-Fi 의 컴퓨터에서 Claude Code 로 써요. 암호화하지 않으니 집이나 작업실에서만 켜요"));
        form->addRow (u8 ("Claude Code 에 넣을 명령"), nearbyCopy_, 100);
        form->addRow (u8 ("이 기기의 주소"), nearbyStatus_, 0);
        form->addSection (u8 ("AI 가 한 일"));
        form->addTall (history_, History::rowHeight * History::rows + theme::space::s);
        form->addSection (u8 ("알아 두기"));
        form->addText (u8 ("AI 앱에 가는 것: 열어 둔 곡의 트랙 · 음 · 코드 · 손잡이 값, 곡 이름들, 그리고 AI 가 부탁할 때의 화면 그림과 소리를 잰 값이에요. 소리 자체와 다른 파일은 가지 않아요.\n"
                           "중간의 서버는 말을 전하기만 하고 적어 두지 않아요. 주소를 아는 사람은 누구나 이어질 수 있으니 남에게 보이지 마세요."));
        buttons_.addAndMakeVisible (copy_);
        buttons_.addAndMakeVisible (connectors_);
        form_ = std::move (form);
        view_.setViewedComponent (form_.get(), false);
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

    ui::Toggle& onSwitch() { return on_; }
    ui::Toggle& nearbySwitch() { return nearby_; }
    ui::Segmented& levelControl() { return level_; }
    juce::TextButton& copyButton() { return copy_; }
    juce::TextButton& renewButton() { return renew_; }
    juce::String statusText() const { return status_.getText(); }
    juce::StringArray historyText() const { return history_.lines(); }
    juce::Viewport& viewport() { return view_; }

private:
    /** 단추 둘을 나란히 */
    struct Pair : juce::Component
    {
        void resized() override
        {
            auto area = getLocalBounds();
            const auto each = (area.getWidth() - theme::space::s) / 2;
            for (auto* c : getChildren())
            {
                c->setBounds (area.removeFromLeft (each));
                area.removeFromLeft (theme::space::s);
            }
        }
    };

    /** 언제 · 무엇을 (새것부터) */
    struct History : juce::Component
    {
        static constexpr int rowHeight = 34, rows = 8;
        explicit History (const ai::Link& l) : link (l) {}
        juce::StringArray lines() const
        {
            juce::StringArray out;
            for (const auto& d : link.history())
                if (out.size() < rows)
                    out.add (d.what + (d.failed ? ui::u8 (" · 안 됐어요") : juce::String()));
            return out;
        }
        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds().withTrimmedTop (theme::space::s);
            if (link.history().empty())
            {
                g.setColour (theme::textDim);
                g.setFont (theme::font (theme::type::label));
                g.drawText (ui::u8 ("아직 없어요"), area.removeFromTop (rowHeight), juce::Justification::centredLeft);
                return;
            }
            for (const auto& d : link.history())
            {
                if (area.getHeight() < rowHeight)
                    break;
                auto row = area.removeFromTop (rowHeight);
                g.setFont (theme::font (theme::type::caption));
                g.setColour (theme::textDim);
                g.drawText (d.at.toString (false, true, false, true), row.removeFromLeft (52), juce::Justification::centredLeft);
                g.drawText (d.client, row.removeFromRight (92), juce::Justification::centredRight);
                g.setFont (theme::font (theme::type::label));
                g.setColour (d.changed ? theme::text : theme::textDim); // 곡을 바꾼 일이 눈에 먼저 들어오게
                g.drawFittedText (d.what + (d.failed ? ui::u8 (" · 안 됐어요") : juce::String()), row, juce::Justification::centredLeft, 1, 0.8f);
            }
        }
        const ai::Link& link;
    };

    void copied (juce::TextButton& b, const juce::String& text)
    {
        juce::SystemClipboard::copyTextToClipboard (text);
        b.setButtonText (ui::u8 ("복사했어요"));
        copiedAt_ = juce::Time::getMillisecondCounter();
    }

    void timerCallback() override
    {
        refresh();
        if (copiedAt_ > 0 && juce::Time::getMillisecondCounter() - copiedAt_ > 2500)
        {
            copiedAt_ = 0;
            copy_.setButtonText (ui::u8 ("주소 복사"));
            nearbyCopy_.setButtonText (ui::u8 ("복사"));
        }
    }

    void refresh()
    {
        const auto on = link_.isOn();
        on_.setToggleState (on, juce::dontSendNotification);
        level_.setSelected (link_.level() == ai::Level::look ? 0 : 1);
        nearby_.setToggleState (link_.nearby(), juce::dontSendNotification);
        for (auto* c : std::initializer_list<juce::Component*> { &level_, &copy_, &renew_, &nearby_ })
            c->setEnabled (on);
        const auto here = link_.nearbyAddress();
        nearbyCopy_.setEnabled (on && here.isNotEmpty());
        nearbyStatus_.setText (! on || ! link_.nearby() ? ui::u8 ("꺼짐") : here.isEmpty() ? ui::u8 ("Wi-Fi 에 붙어 있지 않아요") : here.fromFirstOccurrenceOf ("//", false, false).upToFirstOccurrenceOf ("/", false, false), juce::dontSendNotification);
        status_.setText (aiStatusText (link_), juce::dontSendNotification);
        status_.setColour (juce::Label::textColourId, link_.state() == ai::Relay::State::connected ? theme::primary : theme::text);
        if (std::exchange (shownJobs_, link_.history().empty() ? juce::int64 (0) : link_.history().front().at.toMilliseconds() + (juce::int64) link_.history().size()) != shownJobs_)
            history_.repaint();
    }

    ai::Link& link_;
    ui::Toggle on_, nearby_;
    ui::Segmented level_ { juce::StringArray { juce::String::fromUTF8 ("보기만"), juce::String::fromUTF8 ("고치기까지") } };
    juce::Label status_, nearbyStatus_;
    juce::TextButton copy_ { ui::u8 ("주소 복사") }, connectors_ { ui::u8 ("커넥터 화면 열기") }, renew_ { ui::u8 ("새로 만들기") }, nearbyCopy_ { ui::u8 ("복사") };
    Pair buttons_;
    History history_ { link_ };
    juce::uint32 copiedAt_ = 0;
    juce::int64 shownJobs_ = -1;
    std::unique_ptr<ui::FormList> form_; // 위의 것들을 자식으로 두므로 먼저 지워진다
    juce::Viewport view_;
};

} // namespace pd
