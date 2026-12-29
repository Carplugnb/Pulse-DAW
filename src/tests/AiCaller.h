#pragma once

#include "TestUtils.h"
#include "../ai/Tools.h"

namespace pd::test
{
/** AI 가 하듯 도구를 부르고 답을 기다린다 */
struct AiCaller
{
    explicit AiCaller (Session& s) : tools (s) {}

    /** 한글이 든 글(소스에 적은 그대로)도 받는다 */
    ai::Answer operator() (const char* tool, const char* arguments = "{}", bool mayChange = true) { return (*this) (tool, juce::String::fromUTF8 (arguments), mayChange); }
    ai::Answer operator() (const char* tool, const juce::String& arguments, bool mayChange = true)
    {
        struct Got { ai::Answer answer; bool done = false; };
        auto got = std::make_shared<Got>();
        juce::var args;
        if (juce::JSON::parse (arguments, args).failed())
        {
            got->answer.failed = true;
            got->answer.text = "(the test's JSON is broken: " + arguments.substring (0, 80) + ")";
            return got->answer;
        }
        tools.call (tool, args, mayChange, [got] (ai::Answer a)
        {
            got->answer = std::move (a);
            got->done = true;
        });
        for (const auto end = juce::Time::getMillisecondCounterHiRes() + 180000.0; ! got->done && juce::Time::getMillisecondCounterHiRes() < end;)
            pumpMessages (10);
        if (! got->done)
        {
            got->answer.failed = true;
            got->answer.text = "(no answer)";
        }
        return got->answer;
    }

    ai::Tools tools;
};
} // namespace pd::test
