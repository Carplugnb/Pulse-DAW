#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <bit>
#include <deque>
#include <vector>

namespace pd::own
{

/** 손잡이 하나. 고르기(choices)가 있으면 목록, step 이 1 이고 0~1 이면 켜고 끄기. */
struct Knob
{
    enum class Unit { plain, whole, percent, seconds, millis, hertz, db, decibels, semitones, cents, times }; // db 는 부호를 붙이고 decibels 는 붙이지 않는다
    const char* id;
    const char* name;
    float low = 0.0f, high = 1.0f, start = 0.0f;
    Unit unit = Unit::percent;
    float centre = 0.0f;                  // 0 이 아니면 손잡이 한가운데의 값 (주파수 · 시간처럼 로그로 느껴지는 것)
    std::vector<const char*> choices = {};
    bool onOff = false;
    const char* atLow = nullptr;          // 맨 아래에서 값 대신 보일 말 ("바로" · "끔")
};

struct Preset
{
    juce::String name;
    std::vector<std::pair<juce::String, float>> values; // 적지 않은 것은 처음 값

    Preset() = default;
    Preset (const char* n, std::initializer_list<std::pair<const char*, float>> v) : name (juce::String::fromUTF8 (n))
    {
        for (const auto& [id, value] : v)
            values.push_back ({ id, value });
    }
};

inline juce::String text (Knob::Unit unit, float v)
{
    using U = Knob::Unit;
    const auto whole = [&] (float x) { return juce::String (juce::roundToInt (x)); };
    switch (unit)
    {
        case U::whole:     return whole (v);
        case U::percent:   return whole (v * 100.0f) + "%";
        case U::seconds:   return v < 0.1f ? whole (v * 1000.0f) + " ms" : juce::String (v, v < 10.0f ? 2 : 1) + juce::String::fromUTF8 (" 초");
        case U::millis:    return juce::String (v, v < 10.0f ? 1 : 0) + " ms";
        case U::hertz:     return v < 1000.0f ? juce::String (v, v < 20.0f ? 2 : 0) + " Hz" : juce::String (v / 1000.0f, v < 10000.0f ? 1 : 0) + " kHz";
        case U::db:        return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB";
        case U::decibels:  return juce::String (v, v < 9.95f ? 1 : 0) + " dB";
        case U::semitones: return (v > 0.005f ? "+" : "") + juce::String (v, std::abs (v - std::round (v)) < 0.005f ? 0 : 2) + juce::String::fromUTF8 (" 반음");
        case U::cents:     return (v > 0.05f ? "+" : "") + juce::String (v, std::abs (v) < 10.0f ? 1 : 0) + juce::String::fromUTF8 (" 센트");
        case U::times:     return juce::String (v, 2) + juce::String::fromUTF8 (" 배");
        case U::plain:     break;
    }
    return juce::String (v, 2);
}

/** Pulse 가 직접 만든 악기 · 이펙트의 공통 부분: 손잡이 표로 파라미터를 만들고, 프리셋과 저장을 맡는다. */
class Processor : public juce::AudioProcessor
{
public:
    /** hearsOthers: 다른 트랙의 소리를 셋째 · 넷째 채널로 받는다 (사이드체인) */
    Processor (const char* id, const char* name, bool instrument, std::vector<Knob> knobs, std::vector<Preset> presets, bool hearsOthers = false)
        : juce::AudioProcessor (instrument ? BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                : hearsOthers ? BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withInput ("Sidechain", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                              : BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          id_ (id), name_ (juce::String::fromUTF8 (name)), instrument_ (instrument), knobs_ (std::move (knobs)), presets_ (std::move (presets))
    {
        for (const auto& k : knobs_)
        {
            const auto label = juce::String::fromUTF8 (k.name);
            juce::RangedAudioParameter* p = nullptr;
            if (! k.choices.empty())
            {
                juce::StringArray names;
                for (const auto* c : k.choices)
                    names.add (juce::String::fromUTF8 (c));
                p = new juce::AudioParameterChoice ({ k.id, 1 }, label, names, (int) k.start);
            }
            else if (k.onOff)
                p = new juce::AudioParameterBool ({ k.id, 1 }, label, k.start > 0.5f,
                                                  juce::AudioParameterBoolAttributes().withStringFromValueFunction ([] (bool on, int) { return juce::String::fromUTF8 (on ? "켜짐" : "꺼짐"); }));
            else
            {
                juce::NormalisableRange<float> range (k.low, k.high);
                if (k.centre > k.low && k.centre < k.high)
                    range.setSkewForCentre (k.centre);
                p = new juce::AudioParameterFloat ({ k.id, 1 }, label, range, k.start,
                                                   juce::AudioParameterFloatAttributes().withStringFromValueFunction ([unit = k.unit, low = k.low, word = k.atLow] (float v, int)
                                                   {
                                                       return word != nullptr && v <= low + 1.0e-5f ? juce::String::fromUTF8 (word) : text (unit, v);
                                                   }));
            }
            addParameter (p);
            params_.push_back (p);
            floats_.push_back (dynamic_cast<juce::AudioParameterFloat*> (p));
            seen_.emplace_back (~juce::uint64 {});
        }
    }

    /** 지금 값 (소리 스레드에서 불러도 된다) */
    float get (int index) const
    {
        // 값은 0 … 1 로 바꿨다가 되돌린 것이다 (저장하고 읽어 들일 때와 같은 반올림). 로그와 지수가 드는데 소리 묶음마다 손잡이를
        // 백 개 넘게 읽으므로, 본디 값이 그대로면 지난번에 바꿔 둔 것을 준다. 두 값을 한 덩이로 두어 여러 스레드가 함께 읽어도 된다
        const auto* p = params_[(size_t) index];
        const auto* f = floats_[(size_t) index];
        if (f == nullptr)
            return p->convertFrom0to1 (p->getValue());
        auto& seen = seen_[(size_t) index];
        const auto raw = f->get();
        const auto now = (juce::uint64) std::bit_cast<juce::uint32> (raw);
        if (const auto was = seen.load (std::memory_order_relaxed); (was >> 32) == now)
            return std::bit_cast<float> ((juce::uint32) was);
        const auto v = p->convertFrom0to1 (p->convertTo0to1 (raw));
        seen.store (now << 32 | std::bit_cast<juce::uint32> (v), std::memory_order_relaxed);
        return v;
    }
    int indexOf (const juce::String& id) const
    {
        for (int i = 0; i < (int) knobs_.size(); ++i)
            if (id == knobs_[(size_t) i].id)
                return i;
        return -1;
    }
    juce::RangedAudioParameter* parameter (int index) const { return params_[(size_t) index]; }
    juce::RangedAudioParameter* parameter (const juce::String& id) const { const auto i = indexOf (id); return i < 0 ? nullptr : params_[(size_t) i]; }
    void set (const juce::String& id, float value)
    {
        if (auto* p = parameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    }
    const std::vector<Knob>& knobs() const { return knobs_; }
    const std::vector<Preset>& presetList() const { return presets_; }
    int indexOfPreset (const juce::String& name) const
    {
        for (int i = 0; i < (int) presets_.size(); ++i)
            if (presets_[(size_t) i].name == name)
                return i;
        return -1;
    }

    const juce::String getName() const override { return name_; }
    bool acceptsMidi() const override { return instrument_; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    /** 들어오는 것도 나가는 것도 이만큼(초) 조용하면 다음 소리가 올 때까지 셈을 쉰다 (WrappedProcessor). 안에 든 것이 다시 나오기까지의
        가장 긴 틈보다 길어야 한다. 0 = 쉬지 않는다: 악기는 들어오는 소리가 없어도 스스로 소리를 낸다 */
    virtual double sleepsAfter() const { return instrument_ ? 0.0 : 1.0; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return juce::jmax (1, (int) presets_.size()); }
    int getCurrentProgram() override { return program_; }
    void setCurrentProgram (int index) override
    {
        if (! juce::isPositiveAndBelow (index, (int) presets_.size()))
            return;
        program_ = index;
        const auto& preset = presets_[(size_t) index];
        for (int i = 0; i < (int) knobs_.size(); ++i)
        {
            auto v = knobs_[(size_t) i].start;
            for (const auto& [id, value] : preset.values)
                if (id == knobs_[(size_t) i].id)
                    v = value;
            if (! keepsOnPreset (knobs_[(size_t) i]))
                params_[(size_t) i]->setValueNotifyingHost (params_[(size_t) i]->convertTo0to1 (v));
        }
        presetChosen (index);
    }
    const juce::String getProgramName (int index) override
    {
        return juce::isPositiveAndBelow (index, (int) presets_.size()) ? presets_[(size_t) index].name : juce::String();
    }
    void changeProgramName (int, const juce::String&) override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        if (l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
            return false;
        if (l.inputBuses.size() > 1 && ! l.inputBuses.getReference (1).isDisabled() && l.inputBuses.getReference (1) != juce::AudioChannelSet::stereo())
            return false;
        return instrument_ || l.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
    }
    void releaseResources() override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        juce::XmlElement xml ("Pulse");
        xml.setAttribute ("plugin", id_);
        xml.setAttribute ("program", program_);
        for (int i = 0; i < (int) knobs_.size(); ++i)
            xml.setAttribute (knobs_[(size_t) i].id, (double) get (i));
        saveMore (xml);
        copyXmlToBinary (xml, dest);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size);
        if (xml == nullptr)
            return;
        if (! xml->hasTagName ("Pulse"))
        {
            loadOld (*xml);
            return;
        }
        program_ = juce::jlimit (0, juce::jmax (0, (int) presets_.size() - 1), xml->getIntAttribute ("program", 0));
        for (int i = 0; i < (int) knobs_.size(); ++i)
        {
            // 새로 생긴 손잡이는 처음 값으로 (옛 프로젝트는 옛 소리 그대로)
            const auto v = (float) xml->getDoubleAttribute (knobs_[(size_t) i].id, (double) knobs_[(size_t) i].start);
            params_[(size_t) i]->setValueNotifyingHost (params_[(size_t) i]->convertTo0to1 (v));
        }
        loadMore (*xml);
    }

protected:
    /** 프리셋을 바꿔도 그대로 두는 손잡이 (섞는 양 등) */
    virtual bool keepsOnPreset (const Knob&) const { return false; }
    virtual void presetChosen (int) {}
    virtual void saveMore (juce::XmlElement&) {}
    virtual void loadMore (const juce::XmlElement&) {}
    /** 이 부품이 다른 것이었을 때 저장한 것 */
    virtual void loadOld (const juce::XmlElement&) {}

    int program_ = 0;

private:
    const juce::String id_, name_;
    const bool instrument_;
    const std::vector<Knob> knobs_;
    const std::vector<Preset> presets_;
    std::vector<juce::RangedAudioParameter*> params_;
    std::vector<juce::AudioParameterFloat*> floats_; // 값이 이어지는 손잡이만 (고르기 · 켜고 끄기는 nullptr)
    mutable std::deque<std::atomic<juce::uint64>> seen_; // 앞 32 비트는 본디 값, 뒤 32 비트는 get() 이 줄 값

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};

} // namespace pd::own
