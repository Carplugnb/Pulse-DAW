#pragma once

#include "TestUtils.h"

namespace pd
{

/** 다른 판에서 만든 곡: 없는 악기를 가까운 것으로 (engine/StandIns.h) · 옛 앱의 곡을 가져오기 (engine/MoveIn.h). PD_SELFTEST_ONLY=standins
    PD_MEASURE=1 을 더하면 두 신스의 눈금을 견주어 적는다 (plugins/wave/PresetImport.cpp 를 고칠 때). */
void selfTestStandIns (test::Checker&);

namespace standinstest
{
    using juce::String;

    /** .vital 글의 가장 작은 꼴: 톱니 하나와 고른 값들 */
    inline juce::var vital (std::initializer_list<std::pair<const char*, double>> values, const String& name = "Test")
    {
        auto* settings = new juce::DynamicObject();
        for (const auto& [id, v] : std::initializer_list<std::pair<const char*, double>> { { "osc_1_on", 1 }, { "osc_1_level", 0.7071 }, { "osc_1_wave_frame", 0 }, { "env_1_attack", 0.15 }, { "env_1_decay", 1 }, { "env_1_sustain", 1 }, { "env_1_release", 0.55 }, { "polyphony", 8 }, { "volume", 5473.04 } })
            settings->setProperty (id, v);
        for (const auto& [id, v] : values)
            settings->setProperty (id, v);
        std::vector<float> saw (2048);
        for (size_t i = 0; i < saw.size(); ++i)
            saw[i] = 1.0f - 2.0f * (float) i / 2048.0f;
        auto* key = new juce::DynamicObject();
        key->setProperty ("position", 0);
        key->setProperty ("wave_data", juce::Base64::toBase64 (saw.data(), saw.size() * sizeof (float)));
        auto* part = new juce::DynamicObject();
        part->setProperty ("type", "Wave Source");
        part->setProperty ("interpolation", 1);
        part->setProperty ("keyframes", juce::Array<juce::var> { juce::var (key) });
        auto* group = new juce::DynamicObject();
        group->setProperty ("components", juce::Array<juce::var> { juce::var (part) });
        auto* table = new juce::DynamicObject();
        table->setProperty ("name", "Saw");
        table->setProperty ("groups", juce::Array<juce::var> { juce::var (group) });
        settings->setProperty ("wavetables", juce::Array<juce::var> { juce::var (table) });
        auto* all = new juce::DynamicObject();
        all->setProperty ("preset_name", name);
        all->setProperty ("settings", juce::var (settings));
        return juce::var (all);
    }

    inline juce::MemoryBlock text (const juce::var& v)
    {
        const auto s = juce::JSON::toString (v, true);
        return { s.toRawUTF8(), s.getNumBytesAsUTF8() };
    }
}

} // namespace pd
