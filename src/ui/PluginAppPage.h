#pragma once

#include "Components.h"
#include "UpdateButton.h"

namespace pd
{

/** Windows 플러그인을 쓰려면 (닫힌 판): 플러그인을 돌려 주는 앱(공개판)을 받아 깐다. 스토어에서 받은 앱은 받는 곳만 알려 준다. */
class PluginAppPage : public ui::FormList
{
public:
    explicit PluginAppPage (std::function<void()> onInstalled)
    {
        text_.setText (ui::u8 ("Windows 플러그인은 함께 까는 앱 'Pulse 공개판'이 돌려요. 그 앱에 플러그인을 깔면 여기 목록에 그대로 나와요. 소스가 모두 공개된 무료 앱이에요."), juce::dontSendNotification);
        text_.setFont (theme::font (theme::type::body));
        text_.setColour (juce::Label::textColourId, theme::text);
        text_.setJustificationType (juce::Justification::topLeft);
        addTall (text_, 100);
        message_.setFont (theme::small (theme::type::caption));
        message_.setColour (juce::Label::textColourId, theme::textDim);
        message_.setJustificationType (juce::Justification::centredRight);
        get_.onMessage = [this] (const juce::String& m) { message_.setText (m, juce::dontSendNotification); };
        get_.onInstalled = [onInstalled = std::move (onInstalled)] { updater::open (updater::other); if (onInstalled) onInstalled(); };
        addRow (ui::u8 ("Pulse 공개판"), get_, 130, ui::u8 ("한 번만 받으면 돼요"));
        addWide (message_);
    }

    UpdateButton& button() { return get_; }

private:
    juce::Label text_, message_;
    UpdateButton get_ { updater::other };
};

} // namespace pd
