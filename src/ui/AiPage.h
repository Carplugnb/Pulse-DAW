#pragma once

#include "AiAppsPage.h"

namespace pd
{

/** AI 와 함께 만들기 (시트 안 내용): Pulse 안에서 대화할 AI 를 잇고, 다른 AI 앱에서 부르는 길을 열고, AI 가 무엇까지 할 수 있는지 정한다 */
class AiPage : public AiForm, private juce::Timer
{
public:
    AiPage (ai::Link& l, ai::Accounts& a) : link_ (l), accounts_ (a)
    {
        using ui::u8;
        for (size_t i = 0; i < cards_.size(); ++i)
        {
            cards_[i] = std::make_unique<AiAccountCard> (a, ai::everyone[i]);
            cards_[i]->onKey = [this] (ai::Who w) { if (onKey) onKey (w); };
        }
        level_.onChange = [this] (int i) { link_.setLevel (i == 0 ? ai::Level::look : ai::Level::change); };
        talk_.onClick = [this] { if (onTalk) onTalk(); };
        apps_.onClick = [this] { if (onApps) onApps(); };
        ui::style (talk_, ui::Variant::primary);
        ui::style (apps_, ui::Variant::secondary);
        refresh();
        startTimer (300);
    }

    std::function<void()> onTalk, onApps;
    std::function<void (ai::Who)> onKey;

    AiAccountCard& card (ai::Who w) { return *cards_[(size_t) w]; }
    ui::Segmented& levelControl() { return level_; }
    juce::TextButton& talkButton() { return talk_; }
    juce::TextButton& appsButton() { return apps_; }
    juce::StringArray historyText() const { return history_.lines(); }

private:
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

    juce::String appsText() const
    {
        using ui::u8;
        return ! link_.isOn() ? u8 ("쓰던 AI 앱(Claude …)에서 말로 부탁하면 열어 둔 곡을 고쳐요") : link_.aiApp().isNotEmpty() ? link_.aiApp() + u8 (" 와 이어져 있어요") : u8 ("켜져 있어요. 아직 이은 앱은 없어요");
    }

    void lay()
    {
        using ui::u8;
        auto form = std::make_unique<ui::FormList>();
        form->addSection (u8 ("Pulse 안에서 대화하기"));
        if (accounts_.any())
            form->addWide (talk_);
        else
            form->addText (accounts_.reachable() ? u8 ("쓸 AI 를 하나 이으면 곡을 보면서 말로 부탁할 수 있어요. 바뀌는 것이 바로 보이고, 단추 하나로 되돌려요. ") + whatGoesToTheAi() : u8 ("이 기기에서는 쓸 수 없어요."));
        for (auto& c : cards_)
            form->addTall (*c, [card = c.get()] (int width) { return card->heightFor (width); });

        form->addSection (u8 ("다른 AI 앱에서 부탁하기"));
        form->addRow (u8 ("AI 앱과 잇기"), apps_, 100, appsText());

        form->addSection (u8 ("AI 가 할 수 있는 일"));
        form->addRow (u8 ("어디까지"), level_, 200, u8 ("고친 것은 하나씩 되돌려요"));

        form->addSection (u8 ("AI 가 한 일"));
        if (history_.rows() > 0)
            form->addTall (history_, History::rowHeight * history_.rows());
        else
            form->addText (u8 ("아직 없어요. AI 가 곡을 보거나 고치면 여기에 적혀요."));

        form->addSection (u8 ("알아 두기"));
        form->addText (u8 ("부탁할 때 그 AI 회사로 가는 것은 적은 말, 열어 둔 곡의 트랙 · 음 · 코드 · 손잡이 값, 곡 이름들, 그리고 AI 가 부탁할 때의 화면 그림과 소리를 잰 값이에요. 소리 자체와 다른 파일은 가지 않아요. "
                           "받은 것을 어떻게 다루는지는 그 회사의 약관을 따라요.\n"
                           "AI 는 소리를 재어 볼 뿐 듣지는 못해요. 좋은지는 귀로 정해 주세요."));
        show (std::move (form));
    }

    void timerCallback() override { refresh(); }

    void refresh()
    {
        level_.setSelected (link_.level() == ai::Level::look ? 0 : 1);
        auto moved = false;
        for (auto& c : cards_)
            moved = c->refresh() || moved;
        const auto shown = appsText() + juce::String (history_.rows()) + (accounts_.any() ? "t" : "");
        if (std::exchange (shown_, shown) != shown || moved)
            lay();
        if (std::exchange (shownJobs_, link_.history().empty() ? juce::int64 (0) : link_.history().front().at.toMilliseconds() + (juce::int64) link_.history().size()) != shownJobs_)
            history_.repaint();
    }

    ai::Link& link_;
    ai::Accounts& accounts_;
    std::array<std::unique_ptr<AiAccountCard>, 3> cards_;
    ui::Segmented level_ { juce::StringArray { juce::String::fromUTF8 ("보기만"), juce::String::fromUTF8 ("고치기까지") } };
    juce::TextButton talk_ { ui::u8 ("대화 열기") }, apps_ { ui::u8 ("열기") };
    History history_ { link_ };
    juce::String shown_;
    juce::int64 shownJobs_ = -1;
};

} // namespace pd
