#include "SoundBook.h"
#include "../engine/Sounds.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/orchestra/OrchestraLibrary.h"
#include "../plugins/wave/PulseWave.h"
#include "../ui/SoundMenu.h"
#include <map>

namespace pd::ai::sounds_
{

namespace
{
    juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    /** 이름은 한국어인데 AI 는 영어로 찾을 때가 많다: 이름에 든 말의 영어를 찾는 말에 더한다 */
    juce::String english (const juce::String& korean)
    {
        static const std::pair<const char*, const char*> words[] = {
            { "베이스", "bass" }, { "리드", "lead" }, { "패드", "pad" }, { "플럭", "pluck" }, { "건반", "keys keyboard" }, { "종", "bell" }, { "말렛", "mallet" },
            { "현", "strings" }, { "관", "brass winds" }, { "목소리", "vocal voice choir" }, { "합창", "choir" }, { "노래", "vocal" }, { "움직임", "motion moving rhythmic" },
            { "처음부터", "init basic" }, { "슈퍼소우", "supersaw" }, { "하우스", "house" }, { "개러지", "garage ukg" }, { "테크노", "techno" }, { "트랜스", "trance" },
            { "애시드", "acid 303" }, { "퓨처", "future bass" }, { "로파이", "lofi lo-fi" }, { "신스웨이브", "synthwave retro 80s" }, { "8비트", "8bit chiptune game" },
            { "게임", "game chiptune" }, { "따뜻한", "warm" }, { "어두운", "dark" }, { "유리", "glass" }, { "레이브", "rave hoover" }, { "레트로", "retro" }, { "하드", "hard" },
            { "하이퍼", "hyperpop" }, { "페스티벌", "festival edm big room" }, { "휘파람", "whistle" }, { "으르렁", "growl dubstep" }, { "뉴로", "neuro dnb" }, { "리스", "reese dnb" },
            { "워블", "wobble dubstep" }, { "서브", "sub" }, { "808", "808 trap" }, { "동크", "donk bounce" }, { "오르간", "organ" }, { "스탭", "stab" }, { "일렉 피아노", "electric piano ep" },
            { "챔발로", "harpsichord" }, { "클라비", "clav funk" }, { "장난감", "toy" }, { "기타", "guitar" }, { "브라스", "brass" }, { "스트링", "strings" }, { "피리", "flute pipe" },
            { "디스코", "disco" }, { "트로피컬", "tropical" }, { "뮤트", "mute" }, { "무작위", "random arp" }, { "시퀀스", "sequence arp" }, { "숨쉬는", "sidechain pumping" },
            { "사이드체인", "sidechain" }, { "시네마틱", "cinematic" }, { "거꾸로", "reverse" }, { "넓은", "wide" }, { "별빛", "sparkle shimmer" }, { "안개", "fog ambient" },
            { "로봇", "robot vocoder" }, { "마림바", "marimba" }, { "칼림바", "kalimba" }, { "오르골", "music box" }, { "스틸 드럼", "steel drum" }, { "수정", "crystal" },
            { "맑은", "clear" }, { "깨끗한", "clean" }, { "튕기는", "slap plucky" }, { "통통", "bouncy plucky octave" }, { "말하는", "talking formant" }, { "금속", "metallic" }, { "네모", "square" },
            { "톱니", "saw" }, { "사인", "sine" }, { "가야금", "gayageum koto" }, { "태평소", "taepyeongso korean oboe" }, { "보컬 찹", "vocal chop" }, { "싱크", "sync" }, { "부드러운", "smooth soft" } };
        juce::StringArray out;
        for (const auto& [ko, en] : words)
            if (korean.contains (u8 (ko)))
                out.add (en);
        return out.joinIntoString (" ");
    }

    /** 순정 악기의 갈래마다 AI 가 쓰는 영어 (찾는 말에 갈래 이름이 빠져 있는 것이 많다) */
    juce::String englishFor (const juce::String& category, const juce::String& id)
    {
        static const std::map<juce::String, const char*> groups {
            { "piano", "piano keys keyboard" }, { "epiano", "electric piano ep epiano keys keyboard" }, { "organ", "organ keys keyboard" }, { "bass", "bass guitar electric" }, { "guitar", "guitar" },
            { "strings", "strings orchestral orchestra" }, { "brass", "brass horns orchestral orchestra" }, { "wind", "woodwind winds" }, { "mallet", "mallet bell percussion tuned" }, { "world", "world ethnic folk" },
            { "lead", "synth lead synthesizer" }, { "pad", "synth pad synthesizer" }, { "pluck", "synth pluck synthesizer" }, { "synbass", "synth bass synthesizer" } };
        static const std::map<juce::String, const char*> single {
            { "grand", "acoustic" }, { "grand-pop", "acoustic" }, { "grand-soft", "acoustic felt mellow" }, { "upright", "acoustic" }, { "grand-lofi", "lo-fi" }, { "contra", "acoustic" }, { "steel", "steel-string strumming" },
            { "nylon", "nylon-string classical spanish" }, { "clean", "clean" }, { "strings", "ensemble violins" }, { "sax-alto", "saxophone" }, { "sax-tenor", "saxophone" }, { "sax-soprano", "saxophone" }, { "sax-baritone", "saxophone" },
            { "bass808", "sub" }, { "chiplead", "chip" }, { "handchime", "chimes" }, { "tubular", "bell church" }, { "glock", "bells" }, { "choirpad", "voices aah" }, { "synthbrass", "80s" }, { "organstab", "ukg" }, { "housestab", "chord" } };
        const auto g = groups.find (category);
        const auto i = single.find (id);
        return juce::String (g != groups.end() ? g->second : "") + " " + (i != single.end() ? i->second : "");
    }

    /** Pulse Orchestra 의 녹음은 따로 받는다: 받은 묶음이 하나라도 있을 때만 권한다 */
    bool orchestraHere()
    {
        for (const auto& pack : orchestra::knownPacks())
            if (orchestra::isPackInstalled (pack.id))
                return true;
        return false;
    }

    struct Kit { const char* id; const char* words; const char* about; };
    const Kit kits[] = {
        { "studio", "studio acoustic real rock pop drums 어쿠스틱 록 팝", "진짜 드럼 · 팝과 록" },
        { "vintage", "vintage acoustic real 60s 70s soul funk drums 소울 펑크", "진짜 드럼 · 60~70년대" },
        { "jazz", "jazz acoustic real brushes swing drums 스윙", "진짜 드럼 · 작고 둥근 재즈" },
        { "tr808", "808 electronic hiphop electro city pop drums 힙합 시티팝", "전자 드럼 808" },
        { "trap", "trap electronic hiphop 808 drums 힙합", "전자 드럼 · 트랩" },
        { "house", "house electronic 909 techno edm garage trance drums 테크노 개러지", "전자 드럼 · 하우스와 테크노" },
        { "lofi", "lofi lo-fi dusty chill hiphop drums 힙합 잔잔한", "낡은 샘플러에 담은 드럼" } };
}

std::vector<Sound> all()
{
    std::vector<Sound> out;
    const auto& bank = sounds::PatchBank::get();
    for (const auto& c : bank.categories())
        for (const auto& p : bank.patches())
            if (p.category == c.id)
                out.push_back ({ p.id, p.name, c.name, p.about, p.tags.joinIntoString (" ") + " " + englishFor (c.id, p.id), Sound::Kind::instrument, p.lowest, p.highest });

    for (const auto& k : kits)
        if (const auto i = drums::PulseDrumsProcessor::presetIndex (k.id); i >= 0)
            out.push_back ({ "kit:" + juce::String (k.id), u8 (drums::PulseDrumsProcessor::presets()[(size_t) i].name) + u8 (" 킷"), u8 ("드럼"), u8 (k.about), u8 (k.words) + " kit", Sound::Kind::drums, 35, 84 });

    for (const auto& v : voiceItems())
        out.push_back ({ v.id, v.name, u8 ("노래하는 목소리"), v.about, "voice singing sing vocal vocaloid singer lyrics " + english (v.name), Sound::Kind::voice, 48, 84 });

    for (const auto& p : wave::factoryPresets())
        out.push_back ({ "wave:" + p.name, p.name, u8 ("신스 · ") + p.category, "Pulse Wave", "synth " + english (p.name + " " + p.category), Sound::Kind::instrument, 0, 127 });

    for (const auto& p : builtInPlugins())
        if (p.isInstrument && p.id != "sounds" && p.id != "pulse-wave" && p.id != "pulse-voice" && p.id != "drums")
        {
            if (p.id == "orchestra" && ! orchestraHere())
                continue;
            out.push_back ({ "synth:" + p.id, p.name, u8 ("다른 신스"), p.description, "synth plugin " + p.id, Sound::Kind::instrument, 0, 127 });
        }
    return out;
}

std::vector<Sound> search (const juce::String& given, std::optional<Sound::Kind> kind)
{
    auto words = juce::StringArray::fromTokens (given.toLowerCase().replaceCharacters ("_-/,", "    "), " ", "\"");
    words.removeEmptyStrings();
    // 소리를 가리키지 않는 말은 뺀다
    for (const auto* w : { "a", "the", "sound", "instrument", "track", "with", "for", "and", "of", "some", "소리", "악기", "느낌", "트랙" })
        words.removeString (w);

    std::vector<std::pair<int, Sound>> scored;
    for (auto& s : all())
    {
        if (kind.has_value() && s.kind != *kind)
            continue;
        const auto name = s.name.toLowerCase(), id = s.id.toLowerCase(), tags = " " + s.words.toLowerCase() + " ", group = s.group.toLowerCase(), about = s.about.toLowerCase();
        int score = 0, hits = 0;
        for (const auto& w : words)
        {
            const auto here = words.size() == 1 && (name == w || id == w) ? 9 : name.contains (w) ? 6 : tags.contains (" " + w + " ") ? 5 : id.contains (w) ? 4 : tags.contains (w) && w.length() > 2 ? 3 : group.contains (w) ? 3 : about.contains (w) ? 2 : 0;
            score += here;
            hits += here > 0 ? 1 : 0;
        }
        if (words.size() > 1 && tags.contains (" " + words.joinIntoString (" ") + " ")) // "electric piano" 처럼 붙여 쓰는 말
            score += 4;
        // 여러 말이 함께 맞는 것이 먼저. 비슷하면 순정 악기를, 다른 신스는 이름을 대야 나오게 뒤로
        const auto leaning = s.id.startsWith ("synth:") ? -4 : s.id.containsChar (':') ? 0 : 2;
        if (words.isEmpty() || hits > 0)
            scored.push_back ({ score + hits * 4 + (words.isEmpty() ? 0 : leaning), std::move (s) });
    }
    std::stable_sort (scored.begin(), scored.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Sound> out;
    for (auto& [score, s] : scored)
    {
        juce::ignoreUnused (score);
        out.push_back (std::move (s));
    }
    return out;
}

std::optional<Sound> pick (const juce::String& given)
{
    const auto wanted = given.trim();
    for (auto& s : all())
        if (s.id.equalsIgnoreCase (wanted) || s.name.equalsIgnoreCase (wanted))
            return s;

    const auto lower = wanted.toLowerCase();
    const auto says = [&] (std::initializer_list<const char*> words) { for (const auto* w : words) if (lower.contains (u8 (w))) return true; return false; };
    std::optional<Sound::Kind> kind;
    if (says ({ "drum", "kit", "드럼", "킷", "percussion" }) && ! says ({ "steel drum", "steeldrum", "스틸 드럼" }))
        kind = Sound::Kind::drums;
    else if (says ({ "singing", "singer", "sing ", "vocaloid", "노래하는", "보컬로이드", "voice:" }))
        kind = Sound::Kind::voice;
    if (auto found = search (wanted, kind); ! found.empty())
        return found.front();
    if (kind.has_value()) // "drums" 처럼 갈래만 말했다
        for (auto& s : all())
            if (s.kind == *kind)
                return s;

    // 악기 이름 표 (가져온 트랙의 이름으로 소리를 고를 때 쓰는 것). 표에 없으면 음역에 따라 답이 달라진다
    const auto low = soundForName (wanted, 24), high = soundForName (wanted, 60);
    if (low == high)
        for (auto& s : all())
            if (s.id == low)
                return s;
    return {};
}

bool use (Session& session, te::AudioTrack& track, const Sound& sound)
{
    const auto rest = sound.id.fromFirstOccurrenceOf (":", false, false);
    if (sound.id.startsWith ("wave:"))
    {
        if (auto* now = session.instrumentOf (track); (now == nullptr || builtInIdOf (*now) != "pulse-wave") && ! session.setBuiltInInstrument (track, "pulse-wave"))
            return false;
        auto* inst = session.instrumentOf (track);
        if (inst == nullptr)
            return false;
        session.setProgram (*inst, wave::presetNamed (rest.toRawUTF8()));
        return true;
    }
    if (sound.id.startsWith ("synth:"))
        return session.setBuiltInInstrument (track, rest);
    applySound (session, track, sound.id);
    return true;
}

te::AudioTrack* addTrack (Session& session, const Sound& sound, const juce::String& given)
{
    const auto name = given.isNotEmpty() ? given : sound.name; // "Pulse Drums" 보다 "스튜디오 킷"
    const auto rest = sound.id.fromFirstOccurrenceOf (":", false, false);
    if (sound.id.startsWith ("wave:"))
    {
        auto* t = session.addBuiltInTrack ("pulse-wave", name);
        if (t != nullptr)
            if (auto* inst = session.instrumentOf (*t))
                session.setProgram (*inst, wave::presetNamed (rest.toRawUTF8()));
        return t;
    }
    if (sound.id.startsWith ("synth:"))
        return session.addBuiltInTrack (rest, name);
    return addTrackWithSound (session, sound.id, name);
}

Sound of (Session& session, te::AudioTrack& track)
{
    auto id = currentSound (session, track);
    auto* inst = session.instrumentOf (track);
    if (id.isEmpty() && inst != nullptr)
    {
        const auto builtIn = builtInIdOf (*inst);
        if (builtIn == "pulse-wave")
        {
            const auto& presets = wave::factoryPresets();
            if (const auto i = session.currentProgram (*inst); juce::isPositiveAndBelow (i, (int) presets.size()))
                id = "wave:" + presets[(size_t) i].name;
        }
        else if (builtIn.isNotEmpty())
            id = "synth:" + builtIn;
    }
    if (id == "voice:" && inst != nullptr) // 로봇 목소리의 어느 부르는 법인지
    {
        const auto& ways = voice::PulseVoiceProcessor::presets();
        if (const auto i = session.currentProgram (*inst); juce::isPositiveAndBelow (i, (int) ways.size()) && ! ways[(size_t) i].values.empty())
            id = "voice:#" + ways[(size_t) i].name;
    }
    if (id.isNotEmpty())
        for (auto& s : all())
            if (s.id == id)
                return s;
    Sound unknown;
    unknown.name = session.instrumentLabel (track);
    return unknown;
}

} // namespace pd::ai::sounds_
