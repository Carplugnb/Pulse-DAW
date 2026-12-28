#pragma once

#include "../bridge/Bridge.h"
#include "Components.h"

namespace pd
{

/** PC 브리지 설정 (시트 페이지): 같은 Wi-Fi의 PC 찾기 → 짝짓기 코드 → 목록 받기.
    PC에서는 PocketDAWBridge --serve 를 켜 둔다 (창에 주소와 6자리 코드가 보인다). */
class PcBridgePage : public juce::Component, public ui::SheetContent
{
public:
    explicit PcBridgePage (te::Engine& e) : engine_ (e)
    {
        info_.setText (juce::String::fromUTF8 (
                           "iLok·Native Access·Waves처럼 폰에서 못 도는 플러그인을 PC에서 돌리고, 폰은 같은 Wi-Fi로 건반·노브를 보내고 소리를 받아요. "
                           "PC에서 'PocketDAWBridge --serve'를 켜면 창에 주소와 6자리 코드가 나와요. 플러그인 화면은 PC 화면에 떠요."),
                       juce::dontSendNotification);
        info_.setFont (theme::font (theme::type::label));
        info_.setColour (juce::Label::textColourId, theme::textDim);
        info_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (info_);

        const auto cfg = bridge::loadPcConfig();
        for (auto* t : { &host_, &code_ })
        {
            t->setFont (theme::font (theme::type::body));
            t->setIndents (theme::space::m, (theme::size::control - 18) / 2);
            addAndMakeVisible (*t);
        }
        host_.setTextToShowWhenEmpty (juce::String::fromUTF8 ("PC 주소 (예: 192.168.0.10)"), theme::textDim);
        code_.setTextToShowWhenEmpty (juce::String::fromUTF8 ("짝짓기 코드 6자리"), theme::textDim);
        code_.setInputRestrictions (6, "0123456789");
        host_.setText (cfg.isSet() ? cfg.host + (cfg.port != pdbridgePort() ? ":" + juce::String (cfg.port) : juce::String()) : juce::String(), false);
        code_.setText (cfg.code, false);

        ui::style (find_, ui::Variant::secondary);
        find_.onClick = [this] { discover(); };
        addAndMakeVisible (find_);
        ui::style (connect_, ui::Variant::primary);
        connect_.onClick = [this] { connect(); };
        addAndMakeVisible (connect_);

        latency_.setValue (cfg.latencyMs / 10);
        latency_.onChange = [this] (int v)
        {
            auto c = bridge::loadPcConfig();
            c.latencyMs = v * 10;
            bridge::savePcConfig (c);
        };
        latencyLabel_.setText (juce::String::fromUTF8 ("지연 (Wi-Fi가 흔들리면 늘려요, 다음에 여는 플러그인부터)"), juce::dontSendNotification);
        latencyLabel_.setFont (theme::font (theme::type::label));
        latencyLabel_.setColour (juce::Label::textColourId, theme::text);
        addAndMakeVisible (latencyLabel_);
        addAndMakeVisible (latency_);

        status_.setFont (theme::font (theme::type::label));
        status_.setColour (juce::Label::textColourId, theme::text);
        status_.setJustificationType (juce::Justification::topLeft);
        status_.setText (cfg.isSet() ? juce::String::fromUTF8 ("짝지은 PC: ") + (cfg.name.isNotEmpty() ? cfg.name : cfg.host) : juce::String(), juce::dontSendNotification);
        addAndMakeVisible (status_);
    }

    ~PcBridgePage() override { alive_->store (false); }

    /** 연결하고 목록을 넣은 뒤 (브라우저 다시 그리기) */
    std::function<void()> onConnected;

    int preferredHeight (int) override { return 420; }
    int fixedHeight (int) override { return 350; } // 상태 글이 두 줄은 보이게

    juce::TextEditor& hostField() { return host_; }
    juce::TextEditor& codeField() { return code_; }
    juce::String status() const { return status_.getText(); }

    /** 같은 네트워크의 PC 찾기 (뒤에서) */
    void discover()
    {
        status_.setText (juce::String::fromUTF8 ("찾는 중…"), juce::dontSendNotification);
        juce::Thread::launch ([safe = juce::Component::SafePointer<PcBridgePage> (this)]
        {
            const auto found = bridge::discoverPcs (1500);
            juce::MessageManager::callAsync ([safe, found]
            {
                if (safe == nullptr)
                    return;
                if (found.isEmpty())
                {
                    safe->status_.setText (juce::String::fromUTF8 ("PC를 찾지 못했어요. PC에서 서버를 켰는지, 같은 Wi-Fi인지 봐 주세요. 주소를 직접 넣어도 돼요."),
                                           juce::dontSendNotification);
                    return;
                }
                const auto first = juce::StringArray::fromTokens (found[0], "|", {});
                safe->host_.setText (first[1] + (first[2].getIntValue() != pdbridgePort() ? ":" + first[2] : juce::String()), false);
                safe->status_.setText (juce::String::fromUTF8 ("찾았어요: ") + first[0] + " (" + first[1] + ")"
                                           + (found.size() > 1 ? juce::String::fromUTF8 (" 외 ") + juce::String (found.size() - 1) : juce::String())
                                           + juce::String::fromUTF8 (" · PC 창의 코드를 넣고 '연결'"),
                                       juce::dontSendNotification);
            });
        });
    }

    /** 짝짓고 목록을 받는다 (뒤에서). */
    void connect()
    {
        auto cfg = bridge::loadPcConfig();
        const auto text = host_.getText().trim();
        cfg.host = text.upToFirstOccurrenceOf (":", false, false).trim();
        cfg.port = text.contains (":") ? text.fromFirstOccurrenceOf (":", false, false).getIntValue() : pdbridgePort();
        cfg.code = code_.getText().trim();
        if (cfg.host.isEmpty() || cfg.code.length() != 6)
        {
            status_.setText (juce::String::fromUTF8 ("PC 주소와 6자리 코드를 넣어 주세요"), juce::dontSendNotification);
            return;
        }
        status_.setText (juce::String::fromUTF8 ("연결하는 중…"), juce::dontSendNotification);
        juce::Thread::launch ([safe = juce::Component::SafePointer<PcBridgePage> (this), cfg]() mutable
        {
            juce::String name, error;
            bool scanning = false;
            juce::Array<juce::PluginDescription> list;
            if (bridge::pcHello (cfg, name, error))
                list = bridge::pcList (cfg, scanning, error);
            juce::MessageManager::callAsync ([safe, cfg, name, error, list, scanning]() mutable
            {
                if (safe == nullptr)
                    return;
                if (error.isNotEmpty())
                {
                    safe->status_.setText (error, juce::dontSendNotification);
                    return;
                }
                cfg.name = name;
                bridge::savePcConfig (cfg);
                bridge::registerPcPlugins (safe->engine_, list);
                safe->status_.setText (juce::String::fromUTF8 ("연결했어요: ") + name + juce::String::fromUTF8 (" · 플러그인 ") + juce::String (list.size())
                                           + juce::String::fromUTF8 ("개를 브라우저에 넣었어요")
                                           + (scanning ? juce::String::fromUTF8 (" (PC가 아직 검사 중이라 나중에 브라우저의 '목록 받기'로 더 받아요)") : juce::String()),
                                       juce::dontSendNotification);
                if (safe->onConnected)
                    safe->onConnected();
            });
        });
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::l, theme::space::m);
        info_.setBounds (r.removeFromTop (78));
        r.removeFromTop (theme::space::s);
        auto row = r.removeFromTop (theme::size::control);
        find_.setBounds (row.removeFromRight (88));
        row.removeFromRight (theme::space::s);
        host_.setBounds (row);
        r.removeFromTop (theme::space::s);
        row = r.removeFromTop (theme::size::control);
        connect_.setBounds (row.removeFromRight (88));
        row.removeFromRight (theme::space::s);
        code_.setBounds (row);
        r.removeFromTop (theme::space::m);
        row = r.removeFromTop (theme::size::control);
        latency_.setBounds (row.removeFromRight (150));
        latencyLabel_.setBounds (row);
        r.removeFromTop (theme::space::m);
        status_.setBounds (r);
    }

private:
    static int pdbridgePort() { return 47800; }

    te::Engine& engine_;
    juce::Label info_, status_, latencyLabel_;
    juce::TextEditor host_, code_;
    juce::TextButton find_ { juce::String::fromUTF8 ("찾기") }, connect_ { juce::String::fromUTF8 ("연결") };
    ui::Stepper latency_ { 2, 30, [] (int v) { return juce::String (v * 10) + " ms"; } };
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>> (true);
};

} // namespace pd
