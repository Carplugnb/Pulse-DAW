#pragma once
#include <juce_core/juce_core.h>
#include <functional>
#include <string>

namespace pd::net
{

/** 조금씩 오는 답(Server-Sent Events)을 사건 하나씩으로 나눈다. 글자나 줄이 조각 사이에서 잘려 와도 된다. */
class EventStream
{
public:
    /** event: 이름이 없으면 빈 글자. data: 여러 줄이면 줄바꿈으로 이어 붙인 것 */
    std::function<void (const juce::String& event, const juce::String& data)> onEvent;

    void feed (const char* bytes, int size)
    {
        for (int i = 0; i < size; ++i)
        {
            const auto c = bytes[i];
            if (c == '\n' && std::exchange (afterReturn_, false))
                continue; // \r\n 의 뒤쪽
            if (c != '\n' && c != '\r')
            {
                afterReturn_ = false;
                line_ += c;
                continue;
            }
            afterReturn_ = c == '\r';
            take();
        }
    }

    /** 끝났다: 빈 줄 없이 끝난 마지막 사건도 넘긴다 */
    void finish()
    {
        if (! line_.empty())
            take();
        give();
    }

private:
    void take()
    {
        const auto line = std::exchange (line_, {});
        if (line.empty())
            return give();
        if (line[0] == ':')
            return; // 살아 있다는 표시
        const auto colon = line.find (':');
        const auto name = line.substr (0, colon);
        auto value = colon == std::string::npos ? std::string() : line.substr (colon + 1);
        if (! value.empty() && value[0] == ' ')
            value.erase (0, 1);
        if (name == "event")
            event_ = value;
        else if (name == "data")
        {
            if (std::exchange (any_, true))
                data_ += '\n';
            data_ += value;
        }
    }
    void give()
    {
        const auto event = std::exchange (event_, {}), data = std::exchange (data_, {});
        if (std::exchange (any_, false) && onEvent)
            onEvent (juce::String::fromUTF8 (event.data(), (int) event.size()), juce::String::fromUTF8 (data.data(), (int) data.size()));
    }

    std::string line_, event_, data_;
    bool any_ = false, afterReturn_ = false;
};

} // namespace pd::net
