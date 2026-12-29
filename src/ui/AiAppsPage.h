#pragma once

#include "../ai/Link.h"
#include "AiParts.h"

namespace pd
{

/** 다른 AI 앱에서 Pulse 를 부르기 (시트 안 페이지). 지금 필요한 것만 보인다:
    꺼짐 → 스위치와 무엇이 오가는지 · 켰지만 고른 앱이 아직 오지 않음 → 주소를 넣는 세 걸음 · 말을 건 뒤 → 부탁해 볼 말 */
class AiAppsPage : public AiForm, private juce::Timer
{
public:
    explicit AiAppsPage (ai::Link& l) : link_ (l)
    {
        using ui::u8;
        on_.onClick = [this] { link_.setOn (on_.getToggleState()); layLater(); };
        nearby_.onClick = [this] { link_.setNearby (nearby_.getToggleState()); layLater(); };
        which_.onChange = [this] (int i)
        {
            app_ = i;
            opened_ = false;
            layLater();
        };
        copy_.onClick = [this]
        {
            copied_ = true;
            copy_.copy (link_.address());
            mark();
        };
        open_.onClick = [this]
        {
            opened_ = true;
            openPage (apps()[(size_t) app_].where);
            mark();
        };
        again_.onClick = [this] { again_.copy (link_.address()); };
        command_.onClick = [this] { command_.copy (apps()[(size_t) app_].command + link_.nearbyAddress()); };
        plain_.onClick = [this] { plain_.copy (link_.nearbyAddress()); };
        renew_.onClick = [this] { askRenew(); };
        for (auto* b : std::initializer_list<juce::TextButton*> { &open_, &first_, &again_, &command_, &plain_, &renew_ })
            ui::style (*b, ui::Variant::secondary);

        // 화면 읽기(TalkBack)에는 단추만 따로 들린다: 무엇을 복사하고 여는지까지
        copy_.setTitle (u8 ("주소 복사"));
        plain_.setTitle (u8 ("같은 Wi-Fi 의 주소 복사"));
        first_.setTitle (u8 ("부탁할 말 복사"));

        step1_.set (AiLine::Mark::number, u8 ("주소를 복사해요"), {}, &copy_, 1);
        static const char* const examples[] = { "Pulse 곡에 8마디 드럼과 베이스 넣어 줘", "Pulse 곡을 듣고 믹스에서 고칠 점 알려 줘", "Pulse 곡 멜로디에 맞는 코드 추천해 줘" };
        first_.onClick = [this] { first_.copy (juce::String::fromUTF8 (examples[0])); };
        example_ = u8 (examples[0]);
        for (size_t i = 0; i < asks_.size(); ++i)
        {
            auto& a = asks_[i];
            const auto text = u8 (examples[i]);
            ui::style (a.copy, ui::Variant::secondary);
            a.copy.setTitle (text + u8 (" 복사"));
            a.copy.onClick = [&a, text] { a.copy.copy (text); };
            a.line.set (AiLine::Mark::none, text, {}, &a.copy);
        }
        other_.set (AiLine::Mark::none, u8 ("주소 다시 복사"), u8 ("커넥터(MCP)를 받는 다른 앱에도 같은 주소로 이어져요."), &again_);
        for (size_t i = 0; i < apps().size(); ++i)
            if (link_.aiApp() == apps()[i].name)
                app_ = (int) i;
        which_.setSelected (app_);
        refresh();
        startTimer (300);
    }

    void renew()
    {
        link_.renewAddress();
        copied_ = opened_ = false;
        refresh();
    }

    ui::Toggle& onSwitch() { return on_; }
    ui::Toggle& nearbySwitch() { return nearby_; }
    ui::Segmented& appControl() { return which_; }
    juce::TextButton& copyButton() { return copy_; }
    juce::TextButton& openButton() { return open_; }
    juce::TextButton& renewButton() { return renew_; }
    juce::TextButton& commandButton() { return command_; }
    juce::TextButton& exampleButton (int i) { return asks_[(size_t) i].copy; }
    juce::String statusText() const { return status_.title(); }
    juce::String stepText() const { return step2_.title() + " " + step2_.detail(); }
    /** 붙여 넣을 곳을 연다 (시험에서 바꾼다) */
    std::function<void (const juce::String&)> openPage = [] (const juce::String& a) { juce::URL (a).launchInDefaultBrowser(); };

private:
    struct App
    {
        const char *name, *where, *put, *how, *ask, *asking;
        const char* limits; // 그 회사가 정한 조건
        const char *tool, *command; // 같은 회사의 컴퓨터용 도구와, 주소를 붙여 한 줄로 넣는 명령
    };
    static const std::array<App, 3>& apps()
    {
        static const std::array<App, 3> all { {
            { "Claude", "https://claude.ai/customize/connectors", "claude.ai 에 붙여 넣어요", "추가(Add) › 사용자 지정 커넥터(custom connector)\n이름은 Pulse, 로그인은 없음(No sign-in)",
              "Claude 앱에서 부탁해요", "도구를 써도 되는지 물으면 허락해요.", "",
              "Claude Code", "claude mcp add --scope user --transport http pulse " },
            { "ChatGPT", "https://chatgpt.com/plugins", "chatgpt.com 에 붙여 넣어요", "플러그인(Plugins) › + › Add custom MCP server\n이름은 Pulse, 인증은 없음(No authentication)",
              "ChatGPT 웹에서 부탁해요", "입력칸에 @ 를 적고 Pulse 를 골라요.",
              "OpenAI 의 안내(2026년 12월)로는 Business · Enterprise · Edu 요금제에서 되고, Pro 는 보기만 돼요. 휴대폰 앱에서는 안 돼요. 다른 요금제라면 Pulse 안에서 바로 대화하는 쪽이 쉬워요.",
              "Codex", "codex mcp add pulse --url " },
            { "Gemini", "https://gemini.google.com/app", "gemini.google.com 에 붙여 넣어요", "설정(Settings) › Connected Apps › Add a custom app",
              "Gemini 앱에서 부탁해요", "입력칸에 @ 를 적고 Pulse 를 골라요.",
              "Google 의 안내(2026년 12월)로는 미국에 사는 18세 이상의 개인 계정에서, 영어로만 돼요. 다른 나라에서는 Pulse 안에서 바로 대화하는 쪽을 쓰세요.",
              "Gemini CLI", "gemini mcp add --scope user --transport http pulse " } } };
        return all;
    }

    struct Ask { AiLine line; AiCopyButton copy { ui::u8 ("복사") }; };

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
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<AiAppsPage> (this)] { if (safe != nullptr) safe->refresh(); });
    }

    /** 지금 할 차례인 걸음의 단추만 눈에 띄게 */
    void mark()
    {
        step1_.setMark (copied_ ? AiLine::Mark::done : AiLine::Mark::number);
        ui::style (copy_, copied_ ? ui::Variant::secondary : ui::Variant::primary);
        ui::style (open_, copied_ && ! opened_ ? ui::Variant::primary : ui::Variant::secondary);
    }

    void lay()
    {
        using ui::u8;
        auto form = std::make_unique<ui::FormList>();
        const auto& app = apps()[(size_t) app_];
        const auto known = link_.hasApp (app.name);

        form->addRow (u8 ("AI 앱과 잇기"), on_, 60, u8 ("쓰던 AI 앱에서 말로 부탁하면 열어 둔 곡을 고쳐요"));
        if (! link_.isOn())
        {
            form->addText (u8 ("켜면 AI 앱에 붙여 넣을 주소가 나와요. 그 앱에 부탁할 때만 곡의 내용(트랙 · 음 · 코드 · 손잡이 값 · 화면 그림)이 그리로 가고, 소리와 다른 파일은 가지 않아요."));
            return show (std::move (form));
        }
        line (*form, status_);
        form->addSection (u8 ("어느 앱에 넣을까요"));
        form->addWide (which_);
        if (known)
        {
            for (auto& a : asks_)
                line (*form, a.line);
            line (*form, other_);
        }
        else
        {
            open_.setTitle (u8 (app.put));
            step2_.set (AiLine::Mark::number, u8 (app.put), u8 (app.how), &open_, 2);
            step3_.set (AiLine::Mark::number, u8 (app.ask), u8 ("“") + example_ + u8 ("”\n") + u8 (app.asking), &first_, 3);
            line (*form, step1_);
            line (*form, step2_);
            line (*form, step3_);
        }
        if (*app.limits != 0)
            form->addText (u8 (app.limits));

        form->addSection (u8 ("컴퓨터에서"));
        form->addRow (u8 ("같은 Wi-Fi 에서 바로 잇기"), nearby_, 60, u8 ("암호화하지 않으니 집이나 작업실에서만 켜요"));
        if (link_.nearby())
        {
            const auto here = link_.nearbyAddress();
            const auto place = here.isEmpty() ? u8 ("Wi-Fi 에 붙어 있지 않아요") : here.fromFirstOccurrenceOf ("//", false, false).upToFirstOccurrenceOf ("/", false, false);
            form->addRow (app.tool + u8 (" 에 넣을 명령"), command_, 100, place);
            command_.setTitle (app.tool + u8 (" 명령 복사")); // 화면 읽기에는 단추만 따로 들린다
            form->addRow (u8 ("다른 도구에 넣을 주소"), plain_, 100, u8 ("MCP 를 HTTP 로 받는 도구에"));
            command_.setEnabled (here.isNotEmpty());
            plain_.setEnabled (here.isNotEmpty());
        }

        form->addSection (u8 ("알아 두기"));
        form->addText (u8 ("중간의 서버는 말을 전하기만 하고 적어 두지 않아요. 주소를 아는 사람은 누구나 이을 수 있으니 남에게 보이지 마세요."));
        form->addRow (u8 ("주소 새로 만들기"), renew_, 100, u8 ("주소가 남에게 알려졌을 때 바꿔요"));
        show (std::move (form));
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
                                      [safe = juce::Component::SafePointer<AiAppsPage> (this)] (int result)
                                      {
                                          if (safe != nullptr && result == 1)
                                              safe->renew();
                                      });
    }

    void timerCallback() override { refresh(); }

    void refresh()
    {
        using ui::u8;
        on_.setToggleState (link_.isOn(), juce::dontSendNotification);
        nearby_.setToggleState (link_.nearby(), juce::dontSendNotification);

        const auto state = now();
        const auto app = link_.aiApp();
        const auto shown = juce::String ((int) state) + app + "/" + juce::String (app_) + (link_.hasApp (apps()[(size_t) app_].name) ? "k" : "") + "/" + (link_.nearby() ? "n" + link_.nearbyAddress() : juce::String());
        if (std::exchange (shown_, shown) == shown)
            return;
        switch (state)
        {
            case Now::off: status_.set (AiLine::Mark::dot, u8 ("꺼짐"), {}, nullptr, 0, theme::textDim); break;
            case Now::unreachable: status_.set (AiLine::Mark::dot, u8 ("이 기기에서는 같은 Wi-Fi 로만 이을 수 있어요"), {}, nullptr, 0, theme::textDim); break;
            case Now::connecting: status_.set (AiLine::Mark::dot, u8 ("서버에 잇는 중이에요"), {}, nullptr, 0, theme::textDim); break;
            case Now::waiting: status_.set (AiLine::Mark::dot, u8 ("서버에 닿지 못했어요"), u8 ("인터넷이 되는지 봐 주세요. 저절로 다시 해 볼게요."), nullptr, 0, theme::orange); break;
            case Now::ready: status_.set (AiLine::Mark::dot, u8 ("준비됐어요"), u8 ("쓰는 앱을 고르고 차례대로 주소를 넣으면 이어져요."), nullptr, 0, theme::textDim); break;
            case Now::linked: status_.set (AiLine::Mark::dot, app + u8 (" 와 이어져 있어요"), u8 ("다른 앱을 보는 동안에도 이어져 있고, 30분 동안 부르지 않으면 쉬어요."), nullptr, 0, theme::primary); break;
        }
        mark();
        lay();
    }

    ai::Link& link_;
    ui::Toggle on_, nearby_;
    ui::Segmented which_ { juce::StringArray { "Claude", "ChatGPT", "Gemini" } };
    AiCopyButton copy_ { ui::u8 ("복사") }, first_ { ui::u8 ("복사") }, again_ { ui::u8 ("복사") }, command_ { ui::u8 ("복사") }, plain_ { ui::u8 ("복사") };
    juce::TextButton open_ { ui::u8 ("열기") }, renew_ { ui::u8 ("새로 만들기") };
    std::array<Ask, 3> asks_;
    AiLine status_, step1_, step2_, step3_, other_;
    int app_ = 0;
    bool copied_ = false, opened_ = false;
    juce::String shown_, example_;
};

} // namespace pd
