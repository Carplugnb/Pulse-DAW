// 이 판에 없는 내장 플러그인 → 가까운 우리 것 (StandIns.h)
#include "StandIns.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/OwnProcessor.h"
#include "../plugins/wave/PresetImport.h"
#include "Presets.h"

namespace pd::standins
{
namespace
{
using juce::String;

const juce::Identifier originalId ("PULSEORIGINAL");

/** 공개판에만 있는 것: id · 보이던 이름 · 대신하는 것 */
struct Gone { const char* id; const char* name; const char* now; };
constexpr Gone gone[] = {
    { "vial", "VitaRM", "pulse-wave" }, { "dexed", "Dexed", "pulse-wave" }, { "obxf", "OB-Xf", "pulse-wave" },
    { "dragonfly-hall", "Dragonfly Hall", "pulse-reverb" }, { "dragonfly-room", "Dragonfly Room", "pulse-reverb" },
    { "dragonfly-plate", "Dragonfly Plate", "pulse-reverb" }, { "dragonfly-early", "Dragonfly Early Reflections", "pulse-reverb" },
};
const Gone* find (const String& id)
{
    for (const auto& g : gone)
        if (id == g.id)
            return &g;
    return nullptr;
}

/** 소리 이름에 든 말 → Pulse Wave 의 소리. 위에서부터 처음 맞는 것. 갈래(bass · lead …)를 알면 그 갈래의 것만 본다 */
struct Word { const char* family; const char* words; const char* sound; };
constexpr Word words[] = {
    { "bass", "808", "808" },
    { "bass", "acid|303|tb", "애시드" },
    { "bass", "reese|dnb|neuro", "리스 베이스" },
    { "bass", "wobble|dubstep|growl|yoi", "워블 베이스" },
    { "bass", "donk", "동크" },
    { "bass", "sub", "깨끗한 서브" },
    { "bass", "organ bass|m1 bass", "오르간 베이스 (90년대)" },
    { "bass", "slap|pluck bass|e bass|el bass|electric bass", "튕기는 베이스" },
    { "bass", "fm bass|syn bass|solid bass|bass 1|bass 2|bass 3", "FM 베이스" },
    { "bass", "bass", "신스웨이브 베이스" },
    { "lead", "hoover|mentasm|rave", "레이브 후버" },
    { "lead", "supersaw|super saw|trance lead|unison", "슈퍼소우 리드" },
    { "lead", "chip|8bit|8 bit|nes|square|sqr", "8비트 리드" },
    { "lead", "whistle|whisl|sine lead|theremin", "휘파람" },
    { "lead", "sync", "레트로 싱크 리드" },
    { "keys", "e piano|epiano|electric piano|rhodes|tine|dx piano|fm piano", "FM 일렉 피아노" },
    { "keys", "wurl|soft keys", "포근한 일렉 피아노" },
    { "keys", "harpsi|cembalo", "챔발로 닮은" },
    { "keys", "clav", "클라비 닮은" },
    { "keys", "toy", "장난감 피아노" },
    { "keys", "organ|hammond|e organ", "하우스 오르간" },
    { "keys", "piano|keys", "90년대 하우스 건반" },
    { "bells", "marimba|xylo|log drum|wood", "마림바 닮은" },
    { "bells", "kalimba|thumb", "칼림바 닮은" },
    { "bells", "steel dr|steeldr|steel pan", "스틸 드럼 닮은" },
    { "bells", "music box|musicbox|celest", "오르골" },
    { "bells", "crystal|glass", "수정 종" },
    { "bells", "bell|chime|glock|vibe|tub", "맑은 종" },
    { "strings", "koto|sitar|guitar|harp|lute|banjo|shamisen|pizz", "줄 뜯기 (가야금 닮은)" },
    { "strings", "flute|recorder|pan pipe|oboe|clarinet|bassoon|sax|ocarina|woodwind|calliope", "피리 닮은" },
    { "strings", "brass|horn|trumpet|trombone|tuba", "80년대 브라스" },
    { "strings", "string|violin|cello|orch", "스트링 머신" },
    { "pad", "choir|voice|vox|vocal|aah|ooh", "아 합창" },
    { "pluck", "arp|seq", "무작위 시퀀스" },
    { "pluck", "stab|chord", "하우스 스탭" },
    { "pluck", "pluck", "슈퍼소우 플럭" },
    { "pad", "warm", "따뜻한 패드" },
    { "pad", "dark", "어두운 구름" },
    { "pad", "atmos|ambient|drone|space|texture|evol", "별빛 패드" },
    { "pad", "pad|sweep|soft", "따뜻한 패드" },
    { "fx", "riser|uplift|take off|takeoff", "올라가는 바람" },
    { "fx", "laser|zap", "레이저" },
    { "fx", "siren", "사이렌" },
    { "fx", "impact|boom", "쿵 (임팩트)" },
    { "fx", "noise|wind|sfx|fx|effect|train", "우주 바람" },
    { "lead", "lead|solo|saw", "부드러운 레가토" },
};
/** 신스가 적어 둔 갈래 이름 → 위의 갈래와, 이름으로 못 고를 때의 소리 */
struct Family { const char* words; const char* family; const char* sound; };
constexpr Family families[] = {
    { "bass", "bass", "신스웨이브 베이스" }, { "lead", "lead", "부드러운 레가토" }, { "pad|atmos", "pad", "별빛 패드" }, { "key|piano|organ", "keys", "90년대 하우스 건반" },
    { "bell|mallet|perc", "bells", "맑은 종" }, { "string|brass|wind|orch", "strings", "스트링 머신" }, { "pluck|seq|arp", "pluck", "슈퍼소우 플럭" }, { "fx|sfx|effect", "fx", "우주 바람" },
};

/** 말의 첫머리에서만 찾는다 ("slow" 속의 "low" 는 아니다) */
bool says (const String& text, const char* any)
{
    for (const auto& word : juce::StringArray::fromTokens (any, "|", {}))
        if (text.contains (" " + word))
            return true;
    return false;
}

const char* soundFor (const String& name, const String& category, float meanNote)
{
    const auto plain = [] (const String& s) // 낱말 사이는 빈칸 하나로
    {
        String out (" ");
        for (auto c : s.toLowerCase())
            if (juce::CharacterFunctions::isLetterOrDigit (c) || ! out.endsWithChar (' '))
                out << (juce::CharacterFunctions::isLetterOrDigit (c) ? String::charToString (c) : " ");
        return out;
    };
    const auto n = plain (name), c = plain (category);
    const Family* family = nullptr;
    for (const auto& f : families)
        if (family == nullptr && says (c, f.words))
            family = &f;
    for (const auto& w : words)
        if ((family == nullptr || juce::StringRef (w.family) == juce::StringRef (family->family)) && says (n, w.words))
            return w.sound;
    return family != nullptr ? family->sound : meanNote < 48.0f ? "신스웨이브 베이스" : meanNote > 84.0f ? "맑은 종" : "톱니 둘과 필터";
}

/** 우리 플러그인 하나를 만들어 손본 뒤 그 상태를 담는다 */
juce::MemoryBlock stateOf (const String& id, const std::function<void (own::Processor&)>& adjust)
{
    juce::MemoryBlock block;
    if (const auto* info = findBuiltIn (id))
        if (const auto made = info->create())
            if (auto* own = dynamic_cast<own::Processor*> (made.get()))
            {
                adjust (*own);
                own->getStateInformation (block);
            }
    return block;
}

Made wave (const char* sound)
{
    Made m { "pulse-wave", String::fromUTF8 (sound), {} };
    m.state = stateOf (m.id, [&] (own::Processor& p) { p.setCurrentProgram (juce::jmax (0, p.indexOfPreset (m.sound))); });
    return m;
}

float number (const juce::XmlElement& xml, std::initializer_list<const char*> names, float otherwise)
{
    for (const auto* n : names)
        if (xml.hasAttribute (n))
            return (float) xml.getDoubleAttribute (n);
    return otherwise;
}

/** Dragonfly 가 남긴 값(백분율 · 미터 · 초)을 Pulse Reverb 로 */
Made reverb (const String& id, const juce::MemoryBlock& state)
{
    Made m { "pulse-reverb", {}, {} };
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    const auto kind = id.endsWith ("plate") ? 4 : id.endsWith ("early") ? 5 : id.endsWith ("room") ? 0 : 2;
    m.sound = String::fromUTF8 (kind == 4 ? "플레이트" : kind == 5 ? "앞선 반사" : kind == 0 ? "방" : "홀");
    m.state = stateOf (m.id, [&] (own::Processor& p)
    {
        p.set ("kind", (float) kind);
        if (xml == nullptr)
            return;
        const auto dry = number (*xml, { "dry_level" }, 80.0f) / 100.0f;
        const auto early = number (*xml, { "early_level" }, kind == 5 ? 100.0f : 0.0f) / 100.0f, late = number (*xml, { "late_level", "wet_level" }, 20.0f) / 100.0f;
        const auto wet = juce::jmax (kind == 5 ? early : early * 0.6f, late);
        p.set ("mix", wet / juce::jmax (0.01f, wet + dry));
        p.set ("early", early + late > 0.0f ? juce::jlimit (0.0f, 1.0f, late / (early + late)) : 0.5f);
        p.set ("decay", number (*xml, { "decay" }, kind == 0 ? 0.8f : 2.2f));
        p.set ("predelay", number (*xml, { "delay", "predelay" }, 10.0f) / 1000.0f);
        const auto metres = number (*xml, { "size" }, 30.0f);
        p.set ("size", juce::jlimit (0.0f, 1.0f, kind == 5 ? metres / 25.0f : (metres - 8.0f) / 52.0f));
        p.set ("width", number (*xml, { "width" }, 100.0f) / 100.0f);
        p.set ("lowcut", number (*xml, { "low_cut" }, 60.0f));
        p.set ("highcut", number (*xml, { "high_cut" }, 14000.0f));
        p.set ("lowdecay", number (*xml, { "low_mult" }, 1.1f));
        p.set ("highdecay", number (*xml, { "high_mult" }, 0.5f));
        p.set ("density", number (*xml, { "diffuse" }, 80.0f) / 100.0f);
        p.set ("motion", juce::jlimit (0.0f, 1.0f, number (*xml, { "modulation" }, 30.0f) / 100.0f + number (*xml, { "wander" }, 0.0f) / 80.0f));
    });
    return m;
}

/** 이 트랙이 치는 음의 가운데 */
float meanNoteOf (const juce::ValueTree& track)
{
    double sum = 0.0;
    int count = 0;
    const std::function<void (const juce::ValueTree&)> walk = [&] (const juce::ValueTree& v)
    {
        for (const auto& child : v)
        {
            if (child.hasType (te::IDs::NOTE))
            {
                sum += (double) child[te::IDs::p];
                ++count;
            }
            else if (! child.hasType (te::IDs::PLUGIN))
                walk (child);
        }
    };
    walk (track);
    return count > 0 ? (float) (sum / count) : 60.0f;
}

/** 곡 안의 플러그인들과 그것이 든 트랙 (마스터의 것이면 빈 것) */
void collect (const juce::ValueTree& v, const juce::ValueTree& track, std::vector<std::pair<juce::ValueTree, juce::ValueTree>>& out)
{
    for (const auto& child : v)
    {
        if (child.hasType (originalId))
            continue;
        if (child.hasType (te::IDs::PLUGIN))
            out.push_back ({ child, track });
        collect (child, child.hasType (te::IDs::TRACK) || child.hasType (te::IDs::FOLDERTRACK) ? child : track, out);
    }
}

/** 이 PLUGIN 이 앱 안에 넣은 것이면 그 id */
String builtInOf (const juce::ValueTree& plugin)
{
    const auto prefix = builtInIdentifier ({}), file = plugin[te::IDs::filename].toString();
    return file.startsWith (prefix) ? file.substring (prefix.length()) : String();
}

/** PLUGIN 하나를 그 자리에서 바꾼다. 바꾼 것의 소리 이름 (못 바꿨으면 빈 글) */
String swap (te::Engine& engine, juce::ValueTree plugin, const String& id, float meanNote)
{
    juce::MemoryBlock state;
    state.fromBase64Encoding (plugin[te::IDs::state].toString());
    const auto made = make (id, state, meanNote);
    const auto* info = findBuiltIn (made.id);
    if (info == nullptr || made.state.isEmpty())
        return {};

    juce::ValueTree keep (originalId);
    keep.appendChild (plugin.createCopy(), nullptr);

    const auto fresh = te::ExternalPlugin::create (engine, describe (*info));
    for (int i = 0; i < fresh.getNumProperties(); ++i)
        plugin.setProperty (fresh.getPropertyName (i), fresh.getProperty (fresh.getPropertyName (i)), nullptr);
    plugin.setProperty (te::IDs::state, made.state.toBase64Encoding(), nullptr);
    for (const auto& old : { te::IDs::programNum, te::IDs::layout, te::IDs::quickParamName })
        plugin.removeProperty (old, nullptr);
    for (int i = plugin.getNumChildren(); --i >= 0;) // 손잡이가 다르므로 그 플러그인의 오토메이션은 원래 것에만 남는다
        if (const auto child = plugin.getChild (i); child.hasType (te::IDs::AUTOMATIONCURVE) || child.hasType (te::IDs::MODIFIERASSIGNMENTS))
            plugin.removeChild (i, nullptr);
    plugin.setProperty (presets::loadedNameId, made.sound, nullptr);
    plugin.appendChild (keep, nullptr);
    return made.sound;
}
} // namespace

//==============================================================================
bool covers (const String& id) { return find (id) != nullptr; }

juce::StringArray foldersFor (const String& id)
{
    juce::StringArray names;
    for (const auto& g : gone)
        if (id == g.now && findBuiltIn (g.id) == nullptr)
            names.add (g.name);
    return names;
}

Made make (const String& id, const juce::MemoryBlock& state, float meanNote)
{
    if (id.startsWith ("dragonfly-"))
        return reverb (id, state);

    if (id == "vial")
    {
        const auto preset = juce::JSON::parse (String::fromUTF8 (static_cast<const char*> (state.getData()), (int) state.getSize()));
        const auto name = preset["preset_name"].toString().trim();
        if (const auto xml = wave::fromVital (preset))
        {
            Made m { "pulse-wave", name.isNotEmpty() ? name : String::fromUTF8 ("VitaRM 에서 옮긴 소리"), {} };
            juce::AudioProcessor::copyXmlToBinary (*xml, m.state);
            return m;
        }
        return wave (soundFor (name, preset["preset_style"].toString(), meanNote));
    }
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    if (id == "dexed")
    {
        const auto* cartridge = xml != nullptr ? xml->getChildByName ("cartridge") : nullptr;
        const auto name = cartridge != nullptr ? cartridge->getStringAttribute ("voiceName") : String();
        const auto* sound = soundFor (name, {}, meanNote);
        return wave (juce::StringRef (sound) == juce::StringRef ("톱니 둘과 필터") ? "FM 일렉 피아노" : sound); // 이름으로 모르면 FM 신스의 대표 소리로
    }
    if (id == "obxf")
    {
        const auto* program = xml != nullptr ? xml->getChildByName ("program") : nullptr;
        const auto category = program != nullptr ? program->getStringAttribute ("category") : String(), name = program != nullptr ? program->getStringAttribute ("programName") : String();
        return wave (soundFor (name, category, meanNote));
    }
    return {};
}

std::vector<Swap> apply (te::Engine& engine, juce::ValueTree song, const std::function<bool (const String&)>& missing)
{
    std::vector<std::pair<juce::ValueTree, juce::ValueTree>> plugins;
    collect (song, {}, plugins);
    std::vector<Swap> done;
    for (auto& [plugin, track] : plugins)
    {
        const auto id = builtInOf (plugin);
        const auto* old = find (id);
        if (old == nullptr || ! (missing ? missing (id) : findBuiltIn (id) == nullptr))
            continue;
        if (const auto sound = swap (engine, plugin, id, meanNoteOf (track)); sound.isNotEmpty())
            done.push_back ({ track[te::IDs::name].toString(), old->name, findBuiltIn (old->now)->name + String::fromUTF8 (" · ") + sound });
    }
    return done;
}

juce::ValueTree converted (te::Engine& engine, const juce::ValueTree& plugin)
{
    const auto id = builtInOf (plugin);
    auto copy = plugin.createCopy();
    return covers (id) && swap (engine, copy, id, 60.0f).isNotEmpty() ? copy : juce::ValueTree();
}

String sentence (const std::vector<Swap>& swaps)
{
    if (swaps.empty())
        return {};
    juce::StringArray lines;
    for (const auto& s : swaps)
        lines.addIfNotAlreadyThere (s.was);
    return lines.joinIntoString (", ") + String::fromUTF8 (" 소리 ") + String (swaps.size()) + String::fromUTF8 ("개를 이 앱의 소리로 바꿨어요. 들어 보고 다르면 악기 창에서 고를 수 있어요. 원래 설정은 곡 안에 남아 있어요");
}

} // namespace pd::standins
