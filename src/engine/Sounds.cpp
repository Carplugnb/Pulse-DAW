// 순정 소리(Pulse Sounds)로 트랙 만들기 · 바꾸기, MIDI 파일 · 트랙 이름에 어울리는 소리 고르기
#include "Sounds.h"
#include "PerfLog.h"
#include "SessionInternal.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/wave/PulseWave.h"

namespace pd
{

/** 되돌리기에 남기는 그때의 소리 (고른 소리 · 손잡이) */
static const juce::Identifier soundState ("pdSound");

sounds::PulseSoundsProcessor* soundsOf (te::Plugin* plugin)
{
    return innerOf<sounds::PulseSoundsProcessor> (plugin);
}

/** 순정 소리의 몇 번째 손잡이인지 (아니면 -1) */
static int macroIndex (te::AutomatableParameter& p)
{
    return p.paramID.isNotEmpty() && p.paramID.containsOnly ("0123456789") && soundsOf (p.getPlugin()) != nullptr
               && p.paramID.getIntValue() < sounds::Patch::maxMacros ? p.paramID.getIntValue() : -1;
}

juce::String parameterName (te::AutomatableParameter& p)
{
    if (const auto i = macroIndex (p); i >= 0)
        if (const auto now = soundsOf (p.getPlugin())->macroName (i); now.isNotEmpty())
            return now;
    // 신스의 매크로: 프리셋이 붙인 이름 ("밝게", "공간" …)
    if (const auto name = p.getParameterName(); name.startsWith (juce::String::fromUTF8 ("매크로 ")))
        if (const auto* wave = innerOf<wave::PulseWaveProcessor> (p.getPlugin()))
            if (const auto now = wave->macroName (juce::jlimit (0, 3, name.getTrailingIntValue() - 1)); now.isNotEmpty())
                return now;
    // 엔진이 플러그인마다 붙이는 두 손잡이: 그대로 지나가는 소리와 플러그인을 거친 소리
    if (isEngineLevel (p))
    {
        auto& ext = *static_cast<te::ExternalPlugin*> (p.getPlugin());
        return juce::String::fromUTF8 (&p == ext.dryGain.get() ? "원래 소리 (Dry)" : ext.isSynth() ? "악기 음량" : "이펙트 소리 (Wet)");
    }
    return p.getParameterName();
}

bool isEngineLevel (te::AutomatableParameter& p)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (p.getPlugin());
    return ext != nullptr && (&p == ext->dryGain.get() || &p == ext->wetGain.get());
}

bool isUnusedParameter (te::AutomatableParameter& p)
{
    // 악기에는 지나갈 소리가 없다
    if (isEngineLevel (p))
        return static_cast<te::ExternalPlugin*> (p.getPlugin())->isSynth() && &p == static_cast<te::ExternalPlugin*> (p.getPlugin())->dryGain.get();
    const auto i = macroIndex (p);
    return i >= 0 && soundsOf (p.getPlugin())->macroName (i).isEmpty();
}

//==============================================================================
juce::String Session::sound (te::AudioTrack& track) const
{
    auto* s = soundsOf (instrumentOf (track));
    return s != nullptr ? s->patchId() : juce::String();
}

static juce::String encoded (sounds::PulseSoundsProcessor& s)
{
    juce::MemoryBlock b;
    s.getStateInformation (b);
    return b.toBase64Encoding();
}

/** 이름을 따로 짓지 않은 트랙(소리 이름 그대로인 것)은 이름도 새 소리를 따라간다. 그 이름을 물려받은 리전도 함께. */
static void followSoundName (Session& session, te::AudioTrack& track, const juce::String& before, const juce::String& after)
{
    const auto name = track.getName();
    const auto number = name.fromFirstOccurrenceOf (before, false, false).trim();
    if (! name.startsWith (before) || (number.isNotEmpty() && ! number.containsOnly ("0123456789")))
        return;
    juce::StringArray taken;
    for (auto* t : session.tracks())
        if (t != &track)
            taken.add (t->getName());
    const auto fresh = uniqueName (after, taken);
    for (auto* clip : track.getClips())
        if (clip->getName() == name)
            clip->setName (fresh);
    track.setName (fresh);
}

bool Session::changeSound (te::Plugin& plugin, const juce::String& id)
{
    auto* s = soundsOf (&plugin);
    if (s == nullptr || sounds::PatchBank::get().find (id) == nullptr)
        return false;
    if (s->patchId() == id && s->lastError().isEmpty())
        return true;
    // 되돌리면 앞 소리와 만지던 손잡이가 그대로 돌아온다 (restoreSounds 가 이 속성을 보고 되살린다)
    plugin.state.setProperty (soundState, encoded (*s), nullptr);
    newTransaction ("Change sound");
    const auto* before = s->patch();
    s->loadPatch (id);
    plugin.state.setProperty (soundState, encoded (*s), &undoManager());
    if (auto* track = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()); track != nullptr && before != nullptr)
        followSoundName (*this, *track, before->name, sounds::PatchBank::get().find (id)->name);
    plugin.state.removeProperty ("pdPresetName", nullptr);
    edit_->markAsChanged();
    return true;
}

bool Session::setSound (te::AudioTrack& track, const juce::String& id)
{
    if (sounds::PatchBank::get().find (id) == nullptr)
        return false;
    if (soundsOf (instrumentOf (track)) != nullptr)
        return changeSound (*instrumentOf (track), id);
    if (! setBuiltInInstrument (track, "sounds"))
        return false;
    startSound (track, id);
    return true;
}

te::AudioTrack* Session::addSoundTrack (const juce::String& id, const juce::String& name)
{
    PD_PERF ("session.addSoundTrack");
    const auto* patch = sounds::PatchBank::get().find (id);
    if (patch == nullptr)
        return addInstrumentTrack (InstrumentPreset::keys, name); // 소리 목록이 없는 판 (개발용 빌드)
    auto* track = addBuiltInTrack ("sounds", name.isNotEmpty() ? name : patch->name);
    if (track != nullptr)
        startSound (*track, id);
    return track;
}

/** 막 만든 순정 악기의 첫 소리 (악기를 만든 되돌리기 단위에 든다) */
void Session::startSound (te::AudioTrack& track, const juce::String& id)
{
    auto* plugin = instrumentOf (track);
    if (auto* s = soundsOf (plugin))
    {
        s->loadPatch (id);
        plugin->state.setProperty (soundState, encoded (*s), nullptr);
    }
}

std::map<te::EditItemID, juce::String> Session::soundMarks() const
{
    std::map<te::EditItemID, juce::String> marks;
    for (auto* track : tracks())
        if (auto* plugin = instrumentOf (*track); soundsOf (plugin) != nullptr)
            marks[plugin->itemID] = plugin->state[soundState].toString();
    return marks;
}

void Session::restoreSounds (const std::map<te::EditItemID, juce::String>& before)
{
    for (auto* track : tracks())
    {
        auto* plugin = instrumentOf (*track);
        auto* s = soundsOf (plugin);
        if (s == nullptr)
            continue;
        const auto wanted = plugin->state[soundState].toString();
        const auto last = before.find (plugin->itemID);
        if (wanted.isEmpty() || (last != before.end() && last->second == wanted))
            continue; // 이번 되돌리기가 건드리지 않은 소리
        juce::MemoryBlock then;
        if (then.fromBase64Encoding (wanted))
        {
            s->setStateInformation (then.getData(), (int) then.getSize());
            flushQuietly (*plugin); // 이 트랙까지 지웠다 살려도 이 소리로
        }
    }
}

//==============================================================================
std::vector<PreviewNote> previewPhrase (const sounds::Patch* patch)
{
    if (patch == nullptr)
        return { { 0, 60, 520, 92 }, { 140, 64, 520, 92 }, { 280, 67, 520, 92 }, { 420, 72, 700, 92 } };
    const auto fit = [patch] (int note)
    {
        while (note < patch->lowest) note += 12;
        while (note > patch->highest) note -= 12;
        return note;
    };
    const auto& c = patch->category;
    std::vector<PreviewNote> out;
    const auto add = [&] (int at, int note, int length, int velocity) { out.push_back ({ at, fit (note), length, velocity }); };
    const auto mono = patch->values.play.mono || patch->values.synth.mono;
    if (c == "bass" || c == "synbass")
    {
        const int line[] = { 0, 0, 12, 0, 7, 10, 12 };
        for (int i = 0; i < 7; ++i)
            add (i * 170, 33 + line[i], i == 6 ? 420 : 140, i % 2 == 0 ? 108 : 92);
    }
    else if (c == "pad" || c == "strings" || c == "organ" || c == "brass")
    {
        if (mono)
            for (int i = 0; i < 4; ++i)
                add (i * 300, 60 + std::array { 0, 4, 7, 12 }[(size_t) i], i == 3 ? 900 : 320, 92);
        else
            for (auto n : { 48, 60, 64, 67, 72 })
                add (0, n, c == "pad" ? 1900 : 1300, 88);
    }
    else if (mono || c == "lead" || c == "wind")
    {
        const int line[] = { 0, 4, 7, 12, 11, 7 };
        for (int i = 0; i < 6; ++i)
            add (i * 210, 60 + line[i], i == 5 ? 600 : 220, 96);
    }
    else
    {
        // 펼친 화음 다음에 함께
        for (int i = 0; i < 4; ++i)
            add (i * 130, 60 + std::array { 0, 4, 7, 12 }[(size_t) i], 420, 90);
        for (auto n : { 48, 60, 64, 67 })
            add (620, n, 900, 84);
    }
    return out;
}

std::vector<PreviewNote> drumPhrase()
{
    std::vector<PreviewNote> out;
    for (int i = 0; i < 8; ++i)
        out.push_back ({ i * 230, 42, 120, i % 2 == 0 ? 92 : 64 });       // 하이햇
    for (const auto at : { 0, 5, 6 })
        out.push_back ({ at * 230, 36, 200, 112 });                       // 킥
    for (const auto at : { 2, 6 })
        out.push_back ({ at * 230 + (at == 6 ? 2 : 0), 38, 200, 108 });   // 스네어
    out.push_back ({ 8 * 230, 49, 1200, 100 });                           // 크래시
    out.push_back ({ 8 * 230, 36, 300, 116 });
    return out;
}

//==============================================================================
juce::String soundForProgram (int gm)
{
    static const char* const map[128] = {
        // 피아노 · 말렛
        "grand", "grand-pop", "stagegrand", "upright", "tine", "fm-ep", "harpsichord", "fm-clav",
        "glock", "glock", "musicbox", "vibes", "marimba", "xylophone", "tubular", "dantranh",
        // 오르간 · 기타
        "organ-gospel", "organ-jazz", "organ-rock", "pipe", "accordion", "accordion", "harmonica", "accordion",
        "nylon", "steel", "jazzgtr", "clean", "clean", "crunch", "heavygtr", "clean",
        // 베이스 · 현악
        "contra", "finger", "pick", "flat", "finger", "finger", "analogbass", "fmbass",
        "violin", "violin", "cello", "contrabass", "strings", "strings-pizz", "harp", "timpani",
        // 합주 · 금관
        "strings", "strings-warm", "stringmachine", "stringmachine", "choirpad", "choirpad", "voxlead", "brass",
        "trumpet", "trombone", "tuba", "trumpet-mute", "horn", "brass", "synthbrass", "synthbrass",
        // 목관
        "sax-soprano", "sax-alto", "sax-tenor", "sax-baritone", "oboe", "oboe", "bassoon", "clarinet",
        "flute", "flute", "recorder", "ocarina", "ocarina", "flute", "softlead", "ocarina",
        // 신스 리드 · 패드
        "squarelead", "supersaw", "ocarina", "chiplead", "hardlead", "voxlead", "supersaw", "sawlead",
        "glasspad", "warmpad", "synthbrass", "choirpad", "glasspad", "sweeppad", "sweeppad", "sweeppad",
        // 신스 효과 · 세계 악기
        "fmbell", "darkpad", "fmbell", "pluck", "fmbell", "darkpad", "glasspad", "sweeppad",
        "dantranh", "steel", "dantranh", "dantranh", "kalimba", "accordion", "violin", "oboe",
        // 타악기 · 효과음
        "glock", "xylophone", "steeldrum", "xylophone", "timpani", "timpani", "timpani", "darkpad",
        "steel", "darkpad", "darkpad", "ocarina", "fmbell", "darkpad", "darkpad", "darkpad" };
    return map[(size_t) juce::jlimit (0, 127, gm)];
}

juce::String drumKitForProgram (int gm)
{
    return gm >= 24 && gm < 26 ? "tr808" : gm >= 32 && gm < 48 ? "jazz" : gm >= 8 && gm < 24 ? "vintage" : gm >= 26 && gm < 32 ? "house" : "studio";
}

juce::String soundForName (const juce::String& trackName, int lowestNote)
{
    // 앞에 있는 것이 이긴다: 좁은 말을 먼저 ("electric piano" 는 "piano" 보다 앞)
    static const std::pair<const char*, const char*> words[] = {
        { "808", "bass808" }, { "sub bass|subbass|서브", "sub" }, { "synth bass|synthbass|신스 베이스|acid", "analogbass" }, { "slap|bass guitar|e.bass|electric bass", "finger" },
        { "double bass|upright bass|contrabass|콘트라|ac.bass|acoustic bass", "contra" },
        { "rhodes|e.piano|e-piano|ep 1|epiano|electric piano|일렉 피아노|일렉피아노", "tine" }, { "wurli", "reed" }, { "clav", "fm-clav" }, { "harpsi|쳄발로|하프시", "harpsichord" },
        { "organ|오르간", "organ-gospel" }, { "accord|아코디언", "accordion" }, { "harmonica|하모니카", "harmonica" },
        { "pizz|피치카토", "strings-pizz" }, { "violin|바이올린|viola|비올라|fiddle", "violin" }, { "cello|첼로", "cello" }, { "string|스트링|현악|orchestra", "strings" }, { "timp|팀파니", "timpani" },
        { "harp|하프", "harp" }, { "sax|색소폰", "sax-alto" }, { "trumpet|트럼펫", "trumpet" }, { "trombone|트롬본", "trombone" }, { "tuba|튜바", "tuba" }, { "horn|호른", "horn" },
        { "synth brass|synthbrass", "synthbrass" }, { "brass|브라스|금관", "brass" }, { "flute|플루트|플룻|piccolo", "flute" }, { "oboe|오보에", "oboe" }, { "clarinet|클라리넷", "clarinet" },
        { "bassoon|바순", "bassoon" }, { "recorder|리코더", "recorder" }, { "ocarina|오카리나|whistle|휘파람", "ocarina" },
        { "vibra|vibe|비브라폰", "vibes" }, { "marimba|마림바", "marimba" }, { "xylo|실로폰", "xylophone" }, { "glock|celesta|글로켄", "glock" }, { "music box|orgel|오르골", "musicbox" },
        { "kalimba|칼림바", "kalimba" }, { "steel drum|steelpan|스틸 드럼", "steeldrum" }, { "tubular|chime|종", "tubular" }, { "bell|벨", "fmbell" },
        { "nylon|classic guitar|클래식 기타", "nylon" }, { "ukulele|우쿨렐레", "ukulele" }, { "acoustic guitar|ac.guitar|a.guitar|steel guitar|통기타|어쿠스틱 기타", "steel" },
        { "dist|heavy|metal|헤비", "heavygtr" }, { "overdrive|crunch", "crunch" }, { "lead guitar|guitar solo|기타 솔로|리드 기타", "leadgtr" }, { "jazz guitar", "jazzgtr" }, { "guitar|gtr|기타", "clean" },
        { "koto|가야금|gayageum|거문고|shamisen|sitar|zither|guzheng", "dantranh" }, { "erhu|해금|haegeum|얼후", "erhu" },
        { "choir|합창|코러스|aah|ooh", "choirpad" }, { "pad|패드", "warmpad" }, { "arp|pluck|플럭|아르페", "pluck" }, { "stab|스탭", "housestab" },
        { "melody|vocal|vox|voice|멜로디|보컬|노래", "softlead" }, { "bass|베이스", "finger" }, { "piano|피아노|keys|건반", "grand" }, { "lead|synth|리드|신스", "supersaw" } };
    const auto n = trackName.toLowerCase();
    for (const auto& [names, id] : words)
        for (const auto& w : juce::StringArray::fromTokens (juce::String::fromUTF8 (names), "|", {}))
            if (n.contains (w))
                return id;
    return lowestNote < 40 ? "finger" : "grand";
}

} // namespace pd
