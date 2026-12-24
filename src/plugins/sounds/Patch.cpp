#include "Patch.h"
#include "../../engine/AppAssets.h"
#include <cstddef>

namespace pd::sounds
{

namespace
{
template <typename T> constexpr Knob::Kind kindOf()
{
    return std::is_same_v<T, bool> ? Knob::Kind::flag : std::is_same_v<T, int> ? Knob::Kind::whole : Knob::Kind::real;
}
} // namespace

// 이름은 구조체의 이름 그대로 ("play.attack")
#define PD_KNOB(part, field) Knob { #part "." #field, kindOf<decltype (Values {}.part.field)>(), offsetof (Values, part) + offsetof (decltype (Values::part), field) }

const std::vector<Knob>& Knob::all()
{
    static const std::vector<Knob> list {
        PD_KNOB (play, range), PD_KNOB (play, curve), PD_KNOB (play, openness), PD_KNOB (play, cutoff), PD_KNOB (play, follow), PD_KNOB (play, resonance),
        PD_KNOB (play, attack), PD_KNOB (play, hold), PD_KNOB (play, decay), PD_KNOB (play, sustain), PD_KNOB (play, release), PD_KNOB (play, releaseHigh),
        PD_KNOB (play, undamped), PD_KNOB (play, skip), PD_KNOB (play, vibrato), PD_KNOB (play, vibratoRate), PD_KNOB (play, vibratoDelay), PD_KNOB (play, modVibrato),
        PD_KNOB (play, mono), PD_KNOB (play, glide), PD_KNOB (play, legatoSkip), PD_KNOB (play, noise), PD_KNOB (play, pedal), PD_KNOB (play, bendRange),
        PD_KNOB (play, tune), PD_KNOB (play, spread), PD_KNOB (play, neighbours), PD_KNOB (play, human),

        PD_KNOB (synth, wave1), PD_KNOB (synth, wave2), PD_KNOB (synth, level1), PD_KNOB (synth, level2), PD_KNOB (synth, semis2), PD_KNOB (synth, cents2),
        PD_KNOB (synth, sub), PD_KNOB (synth, noise), PD_KNOB (synth, unison), PD_KNOB (synth, detune), PD_KNOB (synth, spread), PD_KNOB (synth, width),
        PD_KNOB (synth, sweep), PD_KNOB (synth, sweepRate), PD_KNOB (synth, fm), PD_KNOB (synth, fmRatio), PD_KNOB (synth, fmDecay), PD_KNOB (synth, fmHold),
        PD_KNOB (synth, cutoff), PD_KNOB (synth, reso), PD_KNOB (synth, filterType), PD_KNOB (synth, envCut), PD_KNOB (synth, follow), PD_KNOB (synth, velCut),
        PD_KNOB (synth, push), PD_KNOB (synth, fAttack), PD_KNOB (synth, fDecay), PD_KNOB (synth, fSustain), PD_KNOB (synth, fRelease), PD_KNOB (synth, attack),
        PD_KNOB (synth, decay), PD_KNOB (synth, sustain), PD_KNOB (synth, release), PD_KNOB (synth, lfoRate), PD_KNOB (synth, lfoBeats), PD_KNOB (synth, lfoCut), PD_KNOB (synth, lfoPitch),
        PD_KNOB (synth, lfoAmp), PD_KNOB (synth, lfoDelay), PD_KNOB (synth, lfoShape), PD_KNOB (synth, drop), PD_KNOB (synth, dropTime), PD_KNOB (synth, mono),
        PD_KNOB (synth, glide), PD_KNOB (synth, alwaysGlide), PD_KNOB (synth, drift), PD_KNOB (synth, velocity), PD_KNOB (synth, range), PD_KNOB (synth, tune),
        PD_KNOB (synth, bend), PD_KNOB (synth, vibrato),

        PD_KNOB (organ, bar16), PD_KNOB (organ, bar513), PD_KNOB (organ, bar8), PD_KNOB (organ, bar4), PD_KNOB (organ, bar223), PD_KNOB (organ, bar2),
        PD_KNOB (organ, bar135), PD_KNOB (organ, bar113), PD_KNOB (organ, bar1), PD_KNOB (organ, percussion), PD_KNOB (organ, percussionLevel),
        PD_KNOB (organ, percussionDecay), PD_KNOB (organ, click), PD_KNOB (organ, vibrato), PD_KNOB (organ, chorus), PD_KNOB (organ, leak),

        PD_KNOB (fx, drive), PD_KNOB (fx, amp), PD_KNOB (fx, bass), PD_KNOB (fx, middle), PD_KNOB (fx, treble), PD_KNOB (fx, lowCut), PD_KNOB (fx, highCut),
        PD_KNOB (fx, low), PD_KNOB (fx, lowAt), PD_KNOB (fx, mid), PD_KNOB (fx, midAt), PD_KNOB (fx, midQ), PD_KNOB (fx, high), PD_KNOB (fx, highAt),
        PD_KNOB (fx, chorus), PD_KNOB (fx, chorusRate), PD_KNOB (fx, chorusDepth), PD_KNOB (fx, ensemble), PD_KNOB (fx, phaser), PD_KNOB (fx, phaserRate),
        PD_KNOB (fx, tremolo), PD_KNOB (fx, tremoloRate), PD_KNOB (fx, pan), PD_KNOB (fx, rotary), PD_KNOB (fx, fast), PD_KNOB (fx, squeeze),
        PD_KNOB (fx, echo), PD_KNOB (fx, echoBeats), PD_KNOB (fx, echoFeedback), PD_KNOB (fx, echoTone), PD_KNOB (fx, room), PD_KNOB (fx, reverb),
        PD_KNOB (fx, reverbTime), PD_KNOB (fx, preDelay), PD_KNOB (fx, reverbTone), PD_KNOB (fx, strings), PD_KNOB (fx, width), PD_KNOB (fx, gain),
    };
    return list;
}
#undef PD_KNOB

const Knob* Knob::find (const juce::String& name)
{
    static const auto map = []
    {
        std::map<juce::String, const Knob*> m;
        for (const auto& k : all())
            m[k.name] = &k;
        return m;
    }();
    const auto it = map.find (name);
    return it != map.end() ? it->second : nullptr;
}

void Knob::set (Values& v, float x) const
{
    auto* p = reinterpret_cast<char*> (&v) + offset;
    if (kind == Kind::real)
        *reinterpret_cast<float*> (p) = x;
    else if (kind == Kind::whole)
        *reinterpret_cast<int*> (p) = juce::roundToInt (x);
    else
        *reinterpret_cast<bool*> (p) = x > 0.5f;
}

float Knob::get (const Values& v) const
{
    const auto* p = reinterpret_cast<const char*> (&v) + offset;
    return kind == Kind::real ? *reinterpret_cast<const float*> (p) : kind == Kind::whole ? (float) *reinterpret_cast<const int*> (p) : (*reinterpret_cast<const bool*> (p) ? 1.0f : 0.0f);
}

juce::String Patch::Macro::text (float value) const
{
    if (unit == "%" || unit.isEmpty() || targets.empty())
        return juce::String (juce::roundToInt (value * 100.0f)) + "%";
    const auto& t = targets.front();
    const auto x = t.from + (t.to - t.from) * std::pow (value, t.curve);
    if (unit == "onoff")
        return juce::String::fromUTF8 (value > 0.5f ? "켬" : "끔");
    if (unit == "Hz")
        return x >= 1000.0f ? juce::String (x / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (x)) + " Hz";
    if (unit == "s")
        return x < 1.0f ? juce::String (juce::roundToInt (x * 1000.0f)) + " ms" : juce::String (x, 1) + juce::String::fromUTF8 ("초");
    if (unit == "dB")
        return (x > 0.0f ? "+" : "") + juce::String (x, 1) + " dB";
    return juce::String (x, 1) + " " + unit;
}

//==============================================================================
PatchBank PatchBank::parse (const juce::String& text)
{
    PatchBank bank;
    juce::var json;
    if (const auto r = juce::JSON::parse (text, json); r.failed())
    {
        bank.problems_.add (r.getErrorMessage());
        return bank;
    }
    const auto problem = [&bank] (const juce::String& where, const juce::String& what) { bank.problems_.add (where + ": " + what); };
    if (const auto* list = json["categories"].getArray())
        for (const auto& c : *list)
            bank.categories_.push_back ({ c["id"].toString(), c["name"].toString() });

    const auto values = [&] (const juce::var& v, const juce::String& where)
    {
        std::vector<std::pair<const Knob*, float>> out;
        if (const auto* o = v.getDynamicObject())
            for (const auto& p : o->getProperties())
            {
                if (const auto* k = Knob::find (p.name.toString()))
                    out.push_back ({ k, (float) (double) p.value });
                else
                    problem (where, "unknown value " + p.name.toString());
            }
        return out;
    };

    if (const auto* list = json["patches"].getArray())
        for (const auto& p : *list)
        {
            Patch patch;
            patch.id = p["id"].toString();
            patch.name = p["name"].toString();
            patch.category = p["category"].toString();
            patch.pack = p["pack"].toString();
            patch.about = p["about"].toString();
            patch.tags.addTokens (p["tags"].toString(), " ", {});
            const auto engine = p["engine"].toString();
            patch.engine = engine == "synth" ? Patch::Engine::synth : engine == "organ" ? Patch::Engine::organ : Patch::Engine::sampler;
            if (const auto* range = p["keys"].getArray(); range != nullptr && range->size() == 2)
            {
                patch.lowest = range->getReference (0);
                patch.highest = range->getReference (1);
            }
            patch.noiseGroup = p["noiseGroup"].toString();
            patch.pedalDownGroup = p["pedalDownGroup"].toString();
            patch.pedalUpGroup = p["pedalUpGroup"].toString();
            for (const auto& [k, v] : values (p["values"], patch.id))
                k->set (patch.values, v);

            if (const auto* arts = p["articulations"].getArray())
                for (const auto& a : *arts)
                {
                    Patch::Articulation art;
                    art.id = a["id"].toString();
                    art.name = a["name"].toString();
                    art.shortName = a["short"].toString();
                    art.values = values (a["values"], patch.id + "/" + art.id);
                    if (const auto* layers = a["layers"].getArray())
                        for (const auto& l : *layers)
                        {
                            Layer layer;
                            const auto num = [&l] (const char* key, double fallback) { return l.hasProperty (key) ? (double) l[key] : fallback; };
                            layer.lo = (int) num ("lo", 0);
                            layer.hi = (int) num ("hi", 127);
                            layer.fadeLo = (int) num ("fadeLo", 0);
                            layer.fadeHi = (int) num ("fadeHi", 0);
                            layer.semis = (float) num ("semis", 0);
                            layer.cents = (float) num ("cents", 0);
                            layer.pan = (float) num ("pan", 0);
                            layer.gain = (float) num ("gain", 0);
                            layer.delay = (float) num ("delay", 0);
                            layer.shift = (int) num ("shift", 0);
                            art.layers.push_back (layer);
                            art.groups.push_back (l["group"].toString());
                        }
                    if (art.layers.size() > 8)
                        problem (patch.id, "too many layers");
                    patch.articulations.push_back (std::move (art));
                }
            if (const auto* macros = p["macros"].getArray())
                for (const auto& m : *macros)
                {
                    Patch::Macro macro;
                    macro.name = m["name"].toString();
                    macro.unit = m["unit"].toString();
                    macro.start = (float) (double) m["start"];
                    if (const auto* targets = m["to"].getArray())
                    {
                        for (const auto& t : *targets)
                        {
                            const auto* k = Knob::find (t["knob"].toString());
                            if (k == nullptr)
                                problem (patch.id, "unknown knob " + t["knob"].toString());
                            else
                                macro.targets.push_back ({ k, (float) (double) t["from"], (float) (double) t["to"], t.hasProperty ("curve") ? (float) (double) t["curve"] : 1.0f });
                        }
                    }
                    if (macro.targets.empty() || macro.name.isEmpty())
                        problem (patch.id, "a knob does nothing: " + macro.name);
                    patch.macros.push_back (std::move (macro));
                }
            if ((int) patch.macros.size() > Patch::maxMacros)
                problem (patch.id, "too many knobs");
            if (patch.id.isEmpty() || patch.name.isEmpty() || bank.find (patch.id) != nullptr)
                problem (patch.id, "needs a unique id and a name");
            if (patch.engine == Patch::Engine::sampler && (patch.pack.isEmpty() || patch.articulations.empty()))
                problem (patch.id, "a sampled sound needs a pack and at least one articulation");
            if (std::none_of (bank.categories_.begin(), bank.categories_.end(), [&] (const Category& c) { return c.id == patch.category; }))
                problem (patch.id, "unknown category " + patch.category);
            bank.patches_.push_back (std::move (patch));
        }
    if (bank.patches_.empty())
        bank.problems_.add ("no sounds");
    return bank;
}

const PatchBank& PatchBank::get()
{
    static const auto bank = []
    {
        juce::MemoryBlock text;
        assets::load ("sounds/patches.json", text);
        return parse (text.toString());
    }();
    return bank;
}

const Patch* PatchBank::find (const juce::String& id) const
{
    for (const auto& p : patches_)
        if (p.id == id)
            return &p;
    return nullptr;
}

int PatchBank::indexOf (const juce::String& id) const
{
    for (size_t i = 0; i < patches_.size(); ++i)
        if (patches_[i].id == id)
            return (int) i;
    return -1;
}

} // namespace pd::sounds
