// 악기와 이펙트의 손잡이: list_effects · get_device · add_effects · set_device · automate
#include "Hands.h"
#include "../engine/PluginCatalog.h"
#include "../engine/Sounds.h"
#include "../engine/TrackSets.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/OwnProcessor.h"
#include "../ui/ValueText.h"
#include <map>

namespace pd::ai
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

namespace
{
    /** 손잡이 하나를 AI 가 읽고 돌릴 수 있는 모양으로: 값은 사람이 쓰는 단위로 (Hz · dB · %) */
    struct Knob
    {
        te::AutomatableParameter* param = nullptr;
        juce::String id, name, unit;           // id 는 우리가 만든 것에만 (영어), unit 은 "%" · "dB" · "Hz" · "s" · "ms" …
        double value = 0.0, low = 0.0, high = 100.0;
        juce::StringArray choices;             // 고르는 것
        bool onOff = false;
        std::function<double (double)> to01;   // 사람의 단위 → 0 … 1
        std::function<double (double)> from01;
    };

    /** 앱 안에 넣은 플러그인이면 그 속의 파라미터 (엔진의 번호가 곧 속의 번호다) */
    juce::AudioProcessorParameter* innerParameter (te::AutomatableParameter& p)
    {
        auto* ext = dynamic_cast<te::ExternalPlugin*> (p.getPlugin());
        auto* wrapped = ext != nullptr ? dynamic_cast<WrappedProcessor*> (ext->getAudioPluginInstance()) : nullptr;
        if (wrapped == nullptr || isEngineLevel (p) || p.paramID.isEmpty() || ! p.paramID.containsOnly ("0123456789"))
            return nullptr;
        const auto& all = wrapped->inner().getParameters();
        return juce::isPositiveAndBelow (p.paramID.getIntValue(), all.size()) ? all[p.paramID.getIntValue()] : nullptr;
    }

    std::vector<Knob> knobsOf (te::Plugin& plugin)
    {
        std::vector<Knob> out;
        auto* own = innerOf<own::Processor> (&plugin);
        for (auto* p : plugin.getAutomatableParameters())
        {
            if (p == nullptr || p->getParameterName().isEmpty() || isUnusedParameter (*p) || isEngineLevel (*p))
                continue;
            Knob k;
            k.param = p;
            k.name = parameterName (*p);
            auto* inner = innerParameter (*p);
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (inner);
            const own::Knob* table = nullptr;
            if (own != nullptr && ranged != nullptr)
                for (size_t i = 0; i < own->knobs().size(); ++i)
                    if (own->parameter ((int) i) == ranged)
                        table = &own->knobs()[i];
            if (table != nullptr)
            {
                using U = own::Knob::Unit;
                k.id = table->id;
                k.onOff = table->onOff;
                for (const auto* c : table->choices)
                    k.choices.add (u8 (c));
                const auto scale = table->unit == U::percent ? 100.0 : 1.0;
                k.unit = table->unit == U::percent ? "%" : table->unit == U::seconds ? "s" : table->unit == U::millis ? "ms" : table->unit == U::hertz ? "Hz"
                       : table->unit == U::db || table->unit == U::decibels ? "dB" : table->unit == U::semitones ? "semitones" : table->unit == U::cents ? "cents" : "";
                k.low = table->low * scale;
                k.high = table->high * scale;
                k.to01 = [ranged, scale] (double v) { return (double) ranged->convertTo0to1 ((float) (v / scale)); };
                k.from01 = [ranged, scale] (double v) { return (double) ranged->convertFrom0to1 ((float) v) * scale; };
            }
            else if (ranged != nullptr && dynamic_cast<juce::AudioParameterChoice*> (ranged) != nullptr)
            {
                k.choices = dynamic_cast<juce::AudioParameterChoice*> (ranged)->choices;
                k.low = 0.0;
                k.high = juce::jmax (0, k.choices.size() - 1);
                k.to01 = [ranged] (double v) { return (double) ranged->convertTo0to1 ((float) v); };
                k.from01 = [ranged] (double v) { return (double) ranged->convertFrom0to1 ((float) v); };
            }
            else if (inner != nullptr || dynamic_cast<te::ExternalPlugin*> (&plugin) != nullptr)
            {
                // 단위를 알 수 없는 것: 0 … 100 으로 돌리고, 실제로 얼마가 되는지는 글자로 알려 준다
                k.unit = "%";
                k.to01 = [] (double v) { return v / 100.0; };
                k.from01 = [] (double v) { return v * 100.0; };
            }
            else
            {
                k.low = p->getValueRange().getStart();
                k.high = p->getValueRange().getEnd();
                k.to01 = [p] (double v) { return (double) p->valueRange.convertTo0to1 ((float) v); };
                k.from01 = [p] (double v) { return (double) p->valueRange.convertFrom0to1 ((float) v); };
            }
            k.value = k.from01 (p->getCurrentNormalisedValue());
            out.push_back (std::move (k));
        }
        return out;
    }

    juce::String describe (const Knob& k)
    {
        juce::String s = k.id.isNotEmpty() ? k.id + " (" + k.name + ")" : k.name;
        s << ": ";
        if (k.onOff)
            return s + (k.value > 0.5 ? "on" : "off") + " (on or off)";
        if (! k.choices.isEmpty())
            return s + k.choices[juce::jlimit (0, k.choices.size() - 1, juce::roundToInt (k.value))] + " (one of: " + k.choices.joinIntoString (" | ") + ")";
        const auto places = k.high - k.low > 20.0 ? 1 : 3;
        s << text::number (k.value, places) << (k.unit.isNotEmpty() ? " " + k.unit : juce::String()) << " (" << text::number (k.low, places) << " to " << text::number (k.high, places) << ")";
        if (const auto shown = valueText (*k.param); shown.isNotEmpty() && k.id.isEmpty())
            s << ", shows " << shown;
        return s;
    }

    /** "2 kHz" · "350 ms" · "40%" · -20 → 그 손잡이의 단위로 */
    std::optional<double> amount (const Knob& k, const juce::var& v)
    {
        if (v.isInt() || v.isInt64() || v.isDouble())
            return (double) v;
        auto s = v.toString().trim().toLowerCase().replace ("+", "");
        const auto digits = s.initialSectionContainingOnly ("-.0123456789");
        if (digits.isEmpty() || ! digits.containsAnyOf ("0123456789"))
            return {};
        const auto word = s.substring (digits.length()).trim();
        auto x = digits.getDoubleValue();
        if (word == "khz" || word == "k")
            x *= 1000.0;
        else if (word == "ms" && k.unit == "s")
            x /= 1000.0;
        else if ((word == "s" || word == "sec") && k.unit == "ms")
            x *= 1000.0;
        return x;
    }

    /** 프리셋과 세트의 이름은 한국어인데 AI 는 영어로 찾는다: 자주 쓰는 말의 짝 (이름에 나오는 만큼만) */
    const std::multimap<juce::String, juce::String>& koreanFor()
    {
        static const auto table = []
        {
            const std::pair<const char*, const char*> words[] = {
                { "vocal", "보컬" }, { "vocals", "보컬" }, { "voice", "보컬" }, { "vox", "보컬" }, { "singer", "보컬" }, { "singing", "보컬" }, { "vocaloid", "보컬로이드" }, { "rap", "랩" }, { "backing", "받쳐" }, { "harmony", "받쳐" },
                { "choir", "받쳐" }, { "lead", "리드" }, { "drum", "드럼" }, { "drums", "드럼" }, { "bus", "전체" }, { "kick", "킥" }, { "snare", "스네어" }, { "hat", "하이햇" }, { "hihat", "하이햇" }, { "cymbal", "심벌" }, { "cymbals", "심벌" },
                { "bass", "베이스" }, { "sub", "서브" }, { "guitar", "기타" }, { "electric", "일렉" }, { "acoustic", "통기타" }, { "crunch", "크런치" }, { "clean", "맑" }, { "solo", "솔로" }, { "funky", "펑키" }, { "piano", "피아노" },
                { "keys", "건반" }, { "pad", "패드" }, { "synth", "신스" }, { "strings", "현악" }, { "organ", "오르간" }, { "stab", "스탭" }, { "house", "하우스" }, { "pop", "팝" }, { "ballad", "발라드" }, { "lofi", "로파이" }, { "lo-fi", "로파이" },
                { "warm", "따뜻" }, { "wide", "넓" }, { "bright", "또렷" }, { "clear", "또렷" }, { "presence", "또렷" }, { "deep", "묵직" }, { "heavy", "묵직" }, { "punch", "딱" }, { "punchy", "딱" }, { "tight", "단단" }, { "soft", "부드" },
                { "smooth", "부드" }, { "loud", "크게" }, { "telephone", "전화" }, { "phone", "전화" }, { "radio", "전화" }, { "tape", "테이프" }, { "vintage", "낡은" }, { "old", "낡은" }, { "underwater", "물속" }, { "reverse", "거꾸로" },
                { "riser", "차오르" }, { "buildup", "차오르" }, { "build", "차오르" }, { "pump", "펌핑" }, { "pumping", "펌핑" }, { "sidechain", "킥에 맞춰" }, { "sidechain", "펌핑" }, { "duck", "비켜" }, { "ducking", "비켜" }, { "room", "방" },
                { "hall", "홀" }, { "plate", "플레이트" }, { "spring", "스프링" }, { "shimmer", "하늘" }, { "chorus", "코러스" }, { "flanger", "플랜저" }, { "phaser", "페이저" }, { "tremolo", "트레몰로" }, { "vibrato", "비브라토" }, { "amp", "앰프" },
                { "fuzz", "퍼즈" }, { "distortion", "디스토션" }, { "echo", "메아리" }, { "delay", "메아리" }, { "pingpong", "핑퐁" }, { "ping-pong", "핑퐁" }, { "slapback", "슬랩" }, { "autotune", "음정" }, { "glue", "덩어리" }, { "gate", "게이트" },
                { "small", "작은" }, { "large", "큰" }, { "big", "큰" }, { "short", "짧" }, { "long", "긴" }, { "dark", "어두" }, { "gentle", "살짝" }, { "subtle", "살짝" } };
            std::multimap<juce::String, juce::String> out;
            for (const auto& [en, ko] : words)
                out.insert ({ en, u8 (ko) });
            return out;
        }();
        return table;
    }

    bool matches (const juce::String& text, const juce::StringArray& words)
    {
        for (const auto& w : words)
        {
            auto here = text.containsIgnoreCase (w);
            const auto [from, to] = koreanFor().equal_range (w.toLowerCase());
            for (auto i = from; i != to && ! here; ++i)
                here = text.contains (i->second);
            if (! here)
                return false;
        }
        return true;
    }

    juce::StringArray wordsOf (const juce::String& s)
    {
        auto w = juce::StringArray::fromTokens (s, " ,", {});
        w.removeEmptyStrings();
        return w;
    }

    /** 이펙트를 가리키는 말 → 우리 것 · 함께 든 것의 id. 못 찾으면 빈 글자 */
    juce::String effectId (const juce::String& given)
    {
        const auto wanted = given.trim(), lower = wanted.toLowerCase();
        for (const auto& p : builtInPlugins())
            if (! p.isInstrument && (p.id.equalsIgnoreCase (wanted) || p.name.equalsIgnoreCase (wanted)))
                return p.id;
        // 흔히 쓰는 이름은 우리 것으로 ("eq" 는 엔진에 딸린 것보다 Pulse EQ 가 먼저다)
        static const std::pair<const char*, const char*> also[] = {
            { "eq", "pulse-eq" }, { "equalizer", "pulse-eq" }, { "equaliser", "pulse-eq" }, { "comp", "pulse-comp" }, { "limiter", "pulse-master" }, { "reverb", "pulse-reverb" }, { "echo", "pulse-delay" },
            { "delay", "pulse-delay" }, { "chorus", "pulse-motion" }, { "phaser", "pulse-motion" }, { "flanger", "pulse-motion" }, { "tremolo", "pulse-motion" }, { "distortion", "pulse-drive" },
            { "overdrive", "pulse-drive" }, { "saturat", "pulse-drive" }, { "tape", "pulse-drive" }, { "drive", "pulse-drive" }, { "amp", "pulse-drive" }, { "sidechain", "pulse-shape" }, { "ducking", "pulse-shape" },
            { "gate", "pulse-shape" }, { "autotune", "pulse-tune" }, { "tune", "pulse-tune" }, { "pitch correct", "pulse-tune" } };
        for (const auto exact : { true, false })
        {
            for (const auto& [word, id] : also)
                if ((exact ? lower == word : lower.contains (word) && juce::String (word) != "eq") && findBuiltIn (id) != nullptr)
                    return id;
            if (exact)
                for (const auto& e : builtInEffects())
                    if (wanted.equalsIgnoreCase (e.type) || wanted.equalsIgnoreCase (u8 (e.name)))
                        return e.type;
        }
        for (const auto& p : builtInPlugins())
            if (! p.isInstrument && p.name.containsIgnoreCase (wanted))
                return p.id;
        return {};
    }

    const sets::Set* findChain (const juce::String& given)
    {
        const sets::Set* best = nullptr;
        for (const auto& s : sets::all())
        {
            const auto name = u8 (s.name);
            if (name.equalsIgnoreCase (given.trim()))
                return &s;
            if (best == nullptr && (name.containsIgnoreCase (given.trim()) || matches (name + " " + u8 (s.what) + " " + u8 (s.group), wordsOf (given))))
                best = &s;
        }
        return best;
    }
}

//==============================================================================
Answer Tools::Impl::listEffects (const Args& a)
{
    const auto words = wordsOf (a.text ("search"));
    const auto one = effectId (a.text ("search"));
    juce::String s;
    int shown = 0;
    if (! words.isEmpty() && one.isNotEmpty())
        if (const auto* p = findBuiltIn (one))
        {
            s << p->id << ": " << p->name << ", " << p->description << "\n";
            ++shown;
            if (const auto made = std::unique_ptr<juce::AudioProcessor> (p->create()); made != nullptr && made->getNumPrograms() > 1)
            {
                juce::StringArray presets;
                for (int i = 0; i < made->getNumPrograms(); ++i)
                    presets.add (made->getProgramName (i));
                s << "  presets: " << presets.joinIntoString (" | ") << "\n";
            }
        }

    if (words.isEmpty())
        s << "Pulse's own effects (id: name, what it does, presets):\n";
    for (const auto* p : ourEffects())
    {
        const auto made = std::unique_ptr<juce::AudioProcessor> (p->create());
        juce::StringArray presets;
        if (made != nullptr && made->getNumPrograms() > 1)
            for (int i = 0; i < made->getNumPrograms(); ++i)
                presets.add (made->getProgramName (i));
        if (words.isEmpty())
            s << "- " << p->id << ": " << p->name << ", " << p->description << (presets.isEmpty() ? juce::String() : ". Presets: " + presets.joinIntoString (" | ")) << "\n";
        else if (p->id != one)
        {
            juce::StringArray fitting;
            for (const auto& name : presets)
                if (matches (name, words))
                    fitting.add (name);
            if (! fitting.isEmpty() || matches (p->id + " " + p->name + " " + p->description, words))
            {
                s << "- " << p->id << ": " << p->name << ", " << p->description << (fitting.isEmpty() ? juce::String() : ". Presets: " + fitting.joinIntoString (" | ")) << "\n";
                ++shown;
            }
        }
    }

    juce::StringArray others;
    for (const auto& p : builtInPlugins())
        if (! p.isInstrument && ! p.ours() && (words.isEmpty() || (p.id != one && matches (p.id + " " + p.name + " " + p.description + " " + p.category, words))))
            others.add (p.id + (words.isEmpty() ? juce::String() : ": " + p.name + ", " + p.description));
    for (const auto& e : builtInEffects())
        if (words.isEmpty() || matches (juce::String (e.type) + " " + u8 (e.name) + " " + u8 (e.category), words))
            others.add (words.isEmpty() ? juce::String (e.type) : juce::String (e.type) + ": " + u8 (e.name) + " (" + u8 (e.category) + ")");
    if (! others.isEmpty())
    {
        s << (words.isEmpty() ? "Others: " + others.joinIntoString (", ") : "- " + others.joinIntoString ("\n- ")) << "\n";
        shown += others.size();
    }

    juce::StringArray chains;
    for (const auto& c : sets::all())
        if (words.isEmpty() || matches (u8 (c.group) + " " + u8 (c.name) + " " + u8 (c.what), words))
            chains.add ("\"" + u8 (c.name) + "\" (" + u8 (c.what) + ")");
    if (! chains.isEmpty())
    {
        s << "Ready-made chains: " << chains.joinIntoString (", ") << "\n";
        shown += chains.size();
    }
    Answer out;
    out.text = words.isEmpty() || shown > 0 ? s.trimEnd() : "No effect fits \"" + a.text ("search") + "\". Call list_effects without a search to see them all.";
    return out;
}

Answer Tools::Impl::getDevice (const Args& a)
{
    auto& t = track (a.text ("track"), true);
    auto& p = device (t, a.text ("device"));
    const auto words = wordsOf (a.text ("search"));
    juce::String s;
    s << id (p) << " " << p.getName() << " on " << named (t) << (p.isEnabled() ? "" : ", switched off") << "\n";
    if (&p == session.instrumentOf (t))
        if (const auto sound = sounds_::of (session, t); sound.id.isNotEmpty())
            s << "Sound: " << sound.id << " (" << sound.name << "). change_tracks chooses another.\n";

    // 순정 소리와 드럼의 프로그램은 곧 소리 고르기라서 (list_sounds) 여기서는 늘어놓지 않는다
    const auto programs = session.sound (t).isNotEmpty() && &p == session.instrumentOf (t) ? juce::StringArray() : session.programNames (p);
    if (programs.size() > 1)
    {
        juce::StringArray fitting;
        for (const auto& name : programs)
            if (words.isEmpty() || matches (name, words))
                fitting.add (name);
        const auto now = session.currentProgram (p);
        s << "Preset: " << (juce::isPositiveAndBelow (now, programs.size()) ? programs[now] : juce::String ("none")) << "\n";
        if (fitting.size() > 120)
            s << "It has " << programs.size() << " presets; search for a word to see the ones that fit.\n";
        else if (! fitting.isEmpty())
            s << "Presets: " << fitting.joinIntoString (" | ") << "\n";
    }
    const auto knobs = knobsOf (p);
    juce::StringArray lines;
    std::map<juce::String, juce::String> told; // 고를 것이 같은 손잡이 (이퀄라이저의 대역마다): 처음 한 번만 늘어놓는다
    for (const auto& k : knobs)
        if (words.isEmpty() || matches (k.id + " " + k.name, words))
        {
            auto line = describe (k);
            if (const auto choices = line.fromFirstOccurrenceOf ("(one of: ", false, false).upToLastOccurrenceOf (")", false, false); choices.length() > 24)
            {
                const auto [first, isNew] = told.emplace (choices, k.id.isNotEmpty() ? k.id : k.name);
                if (! isNew)
                    line = line.replace ("(one of: " + choices + ")", "(choices as for " + first->second + ")");
            }
            lines.add (line);
        }
    constexpr int most = 150;
    s << (lines.isEmpty() ? juce::String (words.isEmpty() ? "It has no knobs." : "No knob has those words.") : "Knobs:\n" + juce::StringArray (lines.begin(), juce::jmin (most, lines.size())).joinIntoString ("\n"));
    if (lines.size() > most)
        s << "\nand " << (lines.size() - most) << " more; search for a word to see them.";
    if (session.canSidechain (p))
        s << "\nAnother track can drive it (sidechain): " << (session.sidechainSource (p) != nullptr ? named (*session.sidechainSource (p)) : juce::String ("none now")) << ".";
    Answer out;
    out.text = s;
    return out;
}

//==============================================================================
te::AutomatableParameter& Tools::Impl::knob (te::Plugin& p, const juce::String& name) const
{
    const auto knobs = knobsOf (p);
    const auto wanted = name.trim();
    for (const auto& k : knobs)
        if ((k.id.isNotEmpty() && k.id.equalsIgnoreCase (wanted)) || k.name.equalsIgnoreCase (wanted))
            return *k.param;
    const Knob* found = nullptr;
    int similar = 0;
    for (const auto& k : knobs)
        if (k.name.containsIgnoreCase (wanted) || k.id.containsIgnoreCase (wanted))
        {
            found = &k;
            ++similar;
        }
    if (similar == 1)
        return *found->param;
    juce::StringArray names;
    for (const auto& k : knobs)
        if (similar == 0 || k.name.containsIgnoreCase (wanted) || k.id.containsIgnoreCase (wanted))
            names.add (k.id.isNotEmpty() ? k.id : k.name);
    while (names.size() > 40)
        names.remove (names.size() - 1);
    throw Problem { p.getName() + (similar > 1 ? " has more than one knob like \"" : " has no knob \"") + wanted + "\". " + (similar > 1 ? "They are: " : "It has: ") + names.joinIntoString (", ") + "." };
}

juce::String Tools::Impl::turn (te::Plugin& p, const juce::String& name, const juce::var& value)
{
    auto& param = knob (p, name);
    for (const auto& k : knobsOf (p))
    {
        if (k.param != &param)
            continue;
        const auto label = k.id.isNotEmpty() ? k.id : k.name;
        auto target = 0.0;
        const auto word = value.toString().trim();
        if (k.onOff)
        {
            const auto on = word.equalsIgnoreCase ("on") || word.equalsIgnoreCase ("true") || word == "1" || word == u8 ("켜짐");
            const auto off = word.equalsIgnoreCase ("off") || word.equalsIgnoreCase ("false") || word == "0" || word == u8 ("꺼짐");
            if (! on && ! off)
                throw Problem { label + " is either on or off." };
            target = on ? 1.0 : 0.0;
        }
        else if (! k.choices.isEmpty())
        {
            auto index = -1;
            for (int i = 0; i < k.choices.size(); ++i)
                if (k.choices[i].equalsIgnoreCase (word))
                    index = i;
            for (int i = 0; i < k.choices.size() && index < 0; ++i)
                if (word.isNotEmpty() && k.choices[i].containsIgnoreCase (word))
                    index = i;
            if (index < 0)
                throw Problem { label + " takes one of: " + k.choices.joinIntoString (" | ") + "." };
            target = k.to01 (index);
        }
        else
        {
            const auto x = amount (k, value);
            const auto places = k.high - k.low > 20.0 ? 1 : 3;
            if (! x.has_value() || *x < k.low - 1.0e-6 || *x > k.high + 1.0e-6)
                throw Problem { label + " takes a number from " + text::number (k.low, places) + " to " + text::number (k.high, places) + (k.unit.isNotEmpty() ? " " + k.unit : juce::String()) + ", not " + word + "." };
            target = k.to01 (*x);
        }
        session.turnKnob (param, (float) juce::jlimit (0.0, 1.0, target));
        return label + " " + valueText (param);
    }
    return {};
}

juce::String Tools::Impl::choosePreset (te::Plugin& p, const juce::String& name)
{
    const auto programs = session.programNames (p);
    if (programs.size() < 2)
        throw Problem { p.getName() + " has no presets." };
    auto index = -1;
    for (int i = 0; i < programs.size() && index < 0; ++i)
        if (programs[i].equalsIgnoreCase (name.trim()) || programs[i].fromLastOccurrenceOf (" / ", false, false).equalsIgnoreCase (name.trim()))
            index = i;
    for (int i = 0; i < programs.size() && index < 0; ++i)
        if (matches (programs[i], wordsOf (name)))
            index = i;
    if (index < 0)
        throw Problem { p.getName() + " has no preset \"" + name + "\". " + (programs.size() <= 60 ? "It has: " + programs.joinIntoString (" | ") : "get_device with a search lists them.") };
    session.setProgram (p, index);
    return programs[index];
}

te::Plugin& Tools::Impl::putEffect (te::AudioTrack& t, const Args& a)
{
    const auto wanted = effectId (a.text ("effect"));
    if (wanted.isEmpty())
        throw Problem { "There is no effect \"" + a.text ("effect") + "\". list_effects shows what there is." };
    const auto* info = findBuiltIn (wanted);
    auto* made = info != nullptr ? session.addEffectPlugin (t, pd::describe (*info)) : session.addEffect (t, wanted);
    if (made == nullptr)
        throw Problem { "Couldn't make " + a.text ("effect") + "." };
    if (a.has ("preset"))
        choosePreset (*made, a.text ("preset"));
    if (const auto knobs = a.value ("knobs"); knobs.getDynamicObject() != nullptr)
        for (const auto& [name, value] : knobs.getDynamicObject()->getProperties())
            turn (*made, name.toString(), value);
    return *made;
}

Answer Tools::Impl::addEffects (const Args& a)
{
    auto& t = track (a.text ("track"), true);
    const auto wanted = a.items ("effects");
    if (wanted.empty() == ! a.has ("chain"))
        throw Problem { wanted.empty() ? "Give effects, or the name of a ready-made chain." : "Give effects or a chain, not both." };

    Answer out;
    if (a.has ("chain"))
    {
        const auto* chain = findChain (a.text ("chain"));
        if (chain == nullptr)
            throw Problem { "There is no chain \"" + a.text ("chain") + "\". list_effects shows the ready-made chains." };
        const auto had = session.effectsOf (t).size();
        change ("add_effects", { &t }, [&]
        {
            if (! sets::apply (session, t, *chain))
                throw Problem { "Couldn't load the chain." };
        });
        juce::StringArray now;
        for (auto* p : session.effectsOf (t))
            now.add (describeEffect (*p));
        out.text = "Loaded the chain \"" + u8 (chain->name) + "\" on " + named (t) + ": " + now.joinIntoString ("; ") + ". Sends: reverb " + juce::String (juce::roundToInt (chain->room * 100.0f)) + ", delay "
                   + juce::String (juce::roundToInt (chain->echo * 100.0f)) + "." + (had > 0 ? " It replaced " + juce::String (had) + (had == 1 ? " effect." : " effects.") : juce::String());
        out.said = u8 ("'") + brief (t.getName()) + u8 ("' 에 '") + u8 (chain->name) + u8 ("' 세트를 넣었어요");
        return out;
    }

    juce::StringArray made, names;
    change ("add_effects", { &t }, [&]
    {
        auto place = a.whole ("place", 0);
        for (const auto& e : wanted)
        {
            auto& p = putEffect (t, e);
            if (place > 0)
            {
                const auto effects = session.effectsOf (t);
                const auto from = effects.indexOf (&p), to = juce::jlimit (0, effects.size() - 1, place - 1);
                for (int i = from; i > to; --i)
                    session.movePlugin (p, -1);
                ++place;
            }
            made.add (describeEffect (p));
            names.add (p.getName());
        }
    });
    out.text = "Added to " + named (t) + ": " + made.joinIntoString ("; ") + ".";
    out.said = u8 ("'") + brief (t.getName()) + u8 ("' 에 ") + names.joinIntoString (" · ") + u8 (" 을 넣었어요");
    return out;
}

Answer Tools::Impl::setDevice (const Args& a)
{
    auto& t = track (a.text ("track"), true);
    auto& p = device (t, a.text ("device"));
    const auto isInstrument = &p == session.instrumentOf (t);
    if (! a.has ("preset") && ! a.has ("knobs") && ! a.has ("on") && ! a.has ("sidechain") && ! a.has ("place"))
        throw Problem { "Say what to set: preset, knobs, on, sidechain or place." };
    if (isInstrument && (a.has ("on") || a.has ("place")))
        throw Problem { "\"on\" and \"place\" are for effects. To silence a track use change_tracks with mute." };

    juce::StringArray done;
    change ("set_device", { &t }, [&]
    {
        if (a.has ("preset"))
        {
            if (isInstrument && session.sound (t).isNotEmpty())
                throw Problem { "Choose this instrument's sound with change_tracks (sound)." };
            done.add ("preset " + choosePreset (p, a.text ("preset")));
        }
        if (const auto knobs = a.value ("knobs"); knobs.getDynamicObject() != nullptr)
            for (const auto& [name, value] : knobs.getDynamicObject()->getProperties())
                done.add (turn (p, name.toString(), value));
        if (a.has ("on"))
        {
            session.setPluginEnabled (p, a.flag ("on"));
            done.add (a.flag ("on") ? "on" : "off");
        }
        if (a.has ("sidechain"))
        {
            const auto source = a.text ("sidechain");
            if (! session.canSidechain (p))
                throw Problem { p.getName() + " can't listen to another track. pulse-comp and pulse-shape can." };
            auto* from = source.equalsIgnoreCase ("none") || source.isEmpty() ? nullptr : &track (source);
            if (from == &t)
                throw Problem { "A track can't drive its own effect this way." };
            session.setSidechainSource (p, from);
            done.add (from != nullptr ? "driven by " + named (*from) : juce::String ("no longer driven by another track"));
        }
        if (a.has ("place"))
        {
            const auto effects = session.effectsOf (t);
            const auto from = effects.indexOf (&p), to = juce::jlimit (0, juce::jmax (0, effects.size() - 1), a.whole ("place") - 1);
            for (int i = from; i != to; i += to > from ? 1 : -1)
                session.movePlugin (p, to > from ? 1 : -1);
            done.add ("place " + juce::String (to + 1));
        }
    });
    Answer out;
    out.text = p.getName() + " on " + named (t) + ": " + done.joinIntoString (", ") + ".";
    out.said = u8 ("'") + brief (t.getName()) + u8 ("' 의 ") + p.getName() + u8 (" 을 만졌어요");
    return out;
}

//==============================================================================
Answer Tools::Impl::automate (const Args& a)
{
    auto& t = track (a.text ("track"), true);
    const auto control = a.text ("control").toLowerCase();
    te::AutomatableParameter* param = nullptr;
    std::function<te::AutomatableParameter*()> make; // 아직 없는 것은 고칠 때 만든다
    std::function<double (double)> to01;
    juce::String label = control, unit;
    double low = 0.0, high = 100.0;
    const auto points = a.texts ("points");
    if (points.isEmpty() == ! a.flag ("clear"))
        throw Problem { points.isEmpty() ? "Give points, or clear: true." : "Give points or clear, not both." };

    if (! a.has ("device") && control == "volume")
    {
        param = session.volumeOrPanParam (t, Session::AutoParam::volume);
        to01 = [] (double v) { return (double) te::decibelsToVolumeFaderPosition ((float) v); };
        low = -100.0;
        high = 6.0;
        unit = "dB";
    }
    else if (! a.has ("device") && control == "pan")
    {
        param = session.volumeOrPanParam (t, Session::AutoParam::pan);
        to01 = [] (double v) { return (v + 100.0) / 200.0; };
        low = -100.0;
    }
    else if (! a.has ("device") && (control == "reverb" || control == "delay"))
    {
        if (session.busOfTrack (t))
            throw Problem { "An effect return has no sends." };
        const auto bus = control == "reverb" ? Session::Bus::reverb : Session::Bus::delay;
        param = session.busSendParam (t, bus);
        if (param == nullptr && ! points.isEmpty())
            make = [this, &t, bus]
            {
                session.setBusSend (t, bus, 0.002f, false); // 센드는 처음 보낼 때 생긴다
                return session.busSendParam (t, bus);
            };
        to01 = [] (double v) { return (double) te::decibelsToVolumeFaderPosition (juce::Decibels::gainToDecibels ((float) (v / 100.0), -100.0f)); };
    }
    else
    {
        auto& p = device (t, a.text ("device"));
        param = &knob (p, a.text ("control"));
        for (const auto& k : knobsOf (p))
            if (k.param == param)
            {
                to01 = k.to01;
                low = k.low;
                high = k.high;
                unit = k.unit;
                label = (k.id.isNotEmpty() ? k.id : k.name) + " of " + p.getName();
            }
    }
    if (param == nullptr && ! make)
        throw Problem { named (t) + " has no " + control + " to move." };

    Answer out;
    if (a.flag ("clear"))
    {
        change ("automate", { &t }, [&] { session.clearAutomationFor (param); });
        out.text = "Removed the movement of " + label + " on " + named (t) + ".";
        out.said = u8 ("'") + brief (t.getName()) + u8 ("' 의 움직임을 지웠어요");
        return out;
    }

    const auto bars = map();
    std::vector<std::pair<double, double>> path; // 박, 0 … 1
    for (const auto& point : points)
    {
        const auto where = point.upToFirstOccurrenceOf (" ", false, false), value = point.fromFirstOccurrenceOf (" ", false, false).trim();
        const auto beat = text::readPosition (bars, where, songEnd());
        if (! beat.has_value())
            throw Problem { "In \"" + point + "\": " + text::positionHelp (where) };
        const auto digits = value.replace ("+", "").initialSectionContainingOnly ("-.0123456789");
        if (digits.isEmpty())
            throw Problem { "\"" + point + "\" has no value. Write \"9:1 -12\"." };
        auto v = digits.getDoubleValue();
        if (value.containsIgnoreCase ("khz"))
            v *= 1000.0;
        if (value.startsWithIgnoreCase ("-inf"))
            v = low;
        if (v < low - 1.0e-6 || v > high + 1.0e-6)
            throw Problem { "In \"" + point + "\": " + label + " goes from " + text::number (low, 2) + " to " + text::number (high, 2) + (unit.isNotEmpty() ? " " + unit : juce::String()) + "." };
        if (! path.empty() && *beat < path.back().first - 1.0e-6)
            throw Problem { "The points must be in order; \"" + point + "\" goes back." };
        path.push_back ({ *beat, juce::jlimit (0.0, 1.0, to01 (v)) });
    }
    std::vector<Session::AutoPoint> drawn;
    for (size_t i = 0; i < path.size(); ++i)
    {
        if (a.text ("shape") == "step" && i > 0)
            drawn.push_back ({ juce::jmax (path[i - 1].first, path[i].first - 0.01), (float) path[i - 1].second, 0.0f });
        drawn.push_back ({ path[i].first, (float) path[i].second, 0.0f });
    }
    change ("automate", { &t }, [&]
    {
        if (param == nullptr)
            param = make();
        if (param == nullptr)
            throw Problem { "Couldn't make the " + control + " send." };
        session.writeAutomationRangeFor (param, path.front().first, path.back().first, drawn, false);
    });
    out.text = "Drew " + juce::String ((int) path.size()) + (path.size() == 1 ? " point" : " points") + " for " + label + " on " + named (t) + ", " + at (path.front().first) + " to " + at (path.back().first) + ".";
    out.said = u8 ("'") + brief (t.getName()) + u8 ("' 에 움직임을 그렸어요");
    return out;
}

} // namespace pd::ai
