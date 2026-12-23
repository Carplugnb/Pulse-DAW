#pragma once

#include "Organ.h"
#include "Sampler.h"
#include "SoundFx.h"
#include "Synth.h"

namespace pd::sounds
{

/** 소리 하나의 모든 값. 패치 파일의 이름("play.attack", "fx.reverb" …)이 여기의 자리와 이어진다. */
struct Values
{
    Play play;
    SynthPlay synth;
    OrganPlay organ;
    Fx fx;
};

/** 패치 파일에 적는 이름 → Values 안의 자리 */
struct Knob
{
    enum class Kind { real, whole, flag };
    const char* name = "";
    Kind kind = Kind::real;
    size_t offset = 0;

    void set (Values&, float) const;
    float get (const Values&) const;
    /** 없으면 nullptr */
    static const Knob* find (const juce::String& name);
    static const std::vector<Knob>& all();
};

/** 순정 소리 하나 (resources/sounds/patches.json, 만드는 곳은 tools/sounds/patches.py) */
struct Patch
{
    enum class Engine { sampler, synth, organ };

    /** 주법 하나: 어느 녹음을 어떻게 겹칠지 + 이 주법에서만 다른 값 */
    struct Articulation
    {
        juce::String id, name, shortName;
        std::vector<Layer> layers;
        std::vector<juce::String> groups;                     // layers 와 같은 순서의 녹음 묶음 이름
        std::vector<std::pair<const Knob*, float>> values;
    };

    /** 화면의 손잡이 하나: 여러 값을 함께 움직인다 (0 … 1 → from … to) */
    struct Macro
    {
        struct Target { const Knob* knob = nullptr; float from = 0, to = 1, curve = 1; };
        juce::String name, unit;    // unit: 화면에 보일 단위 ("%", "dB", "Hz", "s" …)
        float start = 0.5f;
        std::vector<Target> targets;
        juce::String text (float value) const;
    };

    juce::String id, name, category, pack, about;
    juce::StringArray tags;
    Engine engine = Engine::sampler;
    int lowest = 21, highest = 108;       // 잘 어울리는 음역
    juce::String noiseGroup, pedalDownGroup, pedalUpGroup;
    std::vector<Articulation> articulations;
    std::vector<Macro> macros;
    Values values;

    static constexpr int maxMacros = 8;
};

struct Category
{
    juce::String id, name;
};

/** 앱에 들어 있는 소리 목록 */
class PatchBank
{
public:
    static const PatchBank& get();
    const std::vector<Category>& categories() const { return categories_; }
    const std::vector<Patch>& patches() const { return patches_; }
    const Patch* find (const juce::String& id) const;
    int indexOf (const juce::String& id) const;
    /** 읽다가 만난 잘못 (시험에서 비어 있어야 한다) */
    const juce::StringArray& problems() const { return problems_; }

    static PatchBank parse (const juce::String& json);

private:
    std::vector<Category> categories_;
    std::vector<Patch> patches_;
    juce::StringArray problems_;
};

} // namespace pd::sounds
