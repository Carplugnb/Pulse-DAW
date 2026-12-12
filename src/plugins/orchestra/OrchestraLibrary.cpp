#include "OrchestraLibrary.h"
#include <map>

namespace pd::orchestra
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

//==============================================================================
const std::vector<Pack>& knownPacks()
{
    static const std::vector<Pack> packs {
        { "vsco2ce", "VSCO 2 Community Edition", "VSCO", "CC0 1.0",
          "https://versilian-studios.com/vsco-community/",
          "https://github.com/sgossner/VSCO-2-CE/archive/refs/tags/1.1.0.zip",
          u8 ("VSCO 2 Community Edition\n"
              "만든 곳: Versilian Studios LLC (Sam Gossner 외)\n"
              "라이선스: CC0 1.0 (퍼블릭 도메인 기증)\n"
              "이 소리로 만든 음악과 라이브러리 자체를 어떤 목적으로든 자유롭게 쓸 수 있어요. 출처를 밝힐 의무는 없지만 만든 이를 적어 둬요.\n"
              "https://versilian-studios.com/vsco-community/") },

        { "vpo", "Virtual Playing Orchestra 3", "VPO", u8 ("무료 (여러 CC 라이선스 묶음)"),
          "https://virtualplaying.com/virtual-playing-orchestra/",
          {}, // 배포처가 OneDrive로 넘겨 주므로 사용자가 받아 zip을 가져온다
          u8 ("Virtual Playing Orchestra 3\n"
              "만든 이: Paul Battersby (virtualplaying.com)\n"
              "이 라이브러리로 만든 음악은 상업적 이용을 포함해 제한이 없고, 음악에 출처를 밝힐 의무도 없어요.\n"
              "라이브러리 자체(샘플·SFZ)를 다시 나눠 줄 때는 만든 이를 밝히고(최소한 virtualplaying.com 링크) 무료로만 나눠야 하며, 팔 수 없어요.\n"
              "원본 샘플 출처와 라이선스:\n"
              "• Sonatina Symphonic Orchestra — Mattias Westlund, CC Sampling Plus 1.0\n"
              "• Mattias Westlund 추가 샘플 — CC BY-SA 3.0\n"
              "• No Budget Orchestra — CC BY-SA 4.0\n"
              "• VSCO 2 Community Edition — Versilian Studios, CC0 1.0\n"
              "• University of Iowa Electronic Music Studios — 제한 없이 자유 이용\n"
              "• stamperadam (freesound.org) — CC0\n"
              "• Philharmonia Orchestra 샘플 — 작품에는 상업적으로도 쓸 수 있지만, 샘플 그대로나 샘플러 악기로 팔거나 배포할 수 없음\n"
              "Pulse는 VPO를 앱에 넣어 배포하지 않아요. virtualplaying.com에서 받은 파일을 가져와서 써요.") },

        { "user", u8 ("가져온 SFZ"), "SFZ", u8 ("라이브러리마다 다름"), {}, {},
          u8 ("직접 가져온 SFZ 라이브러리\n"
              "라이브러리마다 라이선스가 달라요. 각 폴더에 들어 있는 license.txt · readme 파일의 조건을 따라 주세요.\n"
              "(No Budget Orchestra의 SFZ는 악기마다 CC BY-SA 4.0 등 라이선스가 다르게 적혀 있어요.)") },
    };
    return packs;
}

const Pack* findPack (const juce::String& id)
{
    for (auto& p : knownPacks())
        if (p.id == id)
            return &p;
    return nullptr;
}

juce::String engineNotice()
{
    return u8 ("샘플 재생 엔진: sfizz (BSD 2-Clause, sfizz contributors)\n"
               "sfizz가 쓰는 라이브러리: Abseil (Apache-2.0), pugixml (MIT), dr_libs (퍼블릭 도메인·MIT-0), stb_vorbis (퍼블릭 도메인·MIT), "
               "libaiff (MIT 계열, Marco Trillo), st_audiofile (BSD-2), atomic_queue (MIT), kiss_fft (BSD-3), spline (BSD-3), cpuid (BSD-3), "
               "hiir (WTFPL), jsl (Boost 1.0), ThreadPool (zlib), cephes (Netlib)\n"
               "각 라이선스 전문은 소스의 third_party/sfizz 폴더에 있어요.");
}

juce::File libraryFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("PocketDAW").getChildFile ("Instruments");
    f.createDirectory();
    return f;
}

juce::File packFolder (const juce::String& packId) { return libraryFolder().getChildFile (packId); }

bool isPackInstalled (const juce::String& packId)
{
    const auto folder = packFolder (packId);
    if (! folder.isDirectory())
        return false;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*.sfz"))
    {
        juce::ignoreUnused (entry);
        return true;
    }
    return false;
}

//==============================================================================
namespace
{
struct ArtInfo { const char* id; const char* name; const char* shortName; int order; };

// 보이는 순서: 긴 음 → 짧은 음 → 현 특수 주법 → 약음기 → 모드휠용
const ArtInfo artTable[] = {
    { "default",         "기본",                     "",      0 },
    { "sustain",         "서스테인",                 "Sus",   10 },
    { "sustain-vib",     "서스테인 (비브라토)",       "Vib",   11 },
    { "sustain-nv",      "서스테인 (논비브라토)",     "NV",    12 },
    { "vibrato",         "비브라토",                 "Vib",   13 },
    { "expressive-vib",  "익스프레시브 비브라토",     "Exp",   14 },
    { "legato",          "레가토",                   "Leg",   15 },
    { "legato-sustain",  "레가토 (서스테인)",         "Leg",   16 },
    { "legato-mode",     "레가토 (모노)",             "Leg",   17 },
    { "legato-pedal",    "레가토 (페달)",             "LegP",  18 },
    { "normal",          "노멀",                     "Norm",  19 },
    { "full",            "풀",                       "Full",  20 },
    { "accent",          "액센트",                   "Acc",   30 },
    { "marcato",         "마르카토",                 "Marc",  31 },
    { "staccato",        "스타카토",                 "Stac",  32 },
    { "spiccato",        "스피카토",                 "Spic",  33 },
    { "pizzicato",       "피치카토",                 "Pizz",  40 },
    { "tremolo",         "트레몰로",                 "Trem",  41 },
    { "trill",           "트릴",                     "Tr",    42 },
    { "harmonics",       "하모닉스",                 "Harm",  43 },
    { "roll",            "롤",                       "Roll",  44 },
    { "mute",            "약음기",                   "Mute",  50 },
    { "harmon-mute",     "하먼 뮤트",                "Harm",  51 },
    { "straight-mute",   "스트레이트 뮤트",          "Str",   52 },
    { "normal-mod-wheel","노멀 (모드휠 어택)",        "NormM", 60 },
    { "sustain-dxf",     "서스테인 (모드휠 다이내믹)", "DXF",   61 },
    { "perf",            "퍼포먼스 (모드휠 볼륨)",    "Perf",  62 },
};

const ArtInfo* artInfo (const juce::String& id)
{
    const auto base = id.upToFirstOccurrenceOf ("+", false, false);
    for (auto& a : artTable)
        if (base == a.id)
            return &a;
    return nullptr;
}

// "-" "_" 로 나뉜 낱말 → 주법 id (VPO·NBO). 여러 낱말이 이어 붙으면 순서대로 합친다.
const std::map<juce::String, juce::String>& wordArticulations()
{
    static const std::map<juce::String, juce::String> m {
        { "sustain", "sustain" }, { "sus", "sustain" }, { "sustains", "sustain" }, { "long", "sustain" },
        { "staccato", "staccato" }, { "stac", "staccato" }, { "stacc", "staccato" }, { "short", "staccato" },
        { "spiccato", "spiccato" }, { "spic", "spiccato" },
        { "pizzicato", "pizzicato" }, { "pizz", "pizzicato" }, { "pizzi", "pizzicato" },
        { "tremolo", "tremolo" }, { "trem", "tremolo" }, { "tremulo", "tremolo" },
        { "legato", "legato" }, { "leg", "legato" }, { "legsus", "legato-sustain" }, { "legmode", "legato-mode" }, { "legped", "legato-pedal" },
        { "marcato", "marcato" }, { "accent", "accent" }, { "normal", "normal" }, { "harmonics", "harmonics" },
        { "trill", "trill" }, { "mute", "mute" }, { "muted", "mute" }, { "vib", "vibrato" }, { "vibrato", "vibrato" },
        { "full", "full" }, { "perf", "perf" }, { "dxf", "dxf" }, { "mod", "mod" }, { "wheel", "wheel" }, { "roll", "roll" }, { "rolls", "roll" },
    };
    return m;
}

// CamelCase 끝말 → 주법 id (VSCO). 긴 것부터 맞춘다.
const std::pair<const char*, const char*> camelSuffixes[] = {
    { "HarmonMuteSus", "harmon-mute" }, { "StraightMuteSus", "straight-mute" }, { "SusVib", "sustain-vib" }, { "SusNV", "sustain-nv" },
    { "SusVB", "sustain-vib" }, { "ExpVib", "expressive-vib" }, { "Rolls", "roll" }, { "Stac", "staccato" }, { "Spic", "spiccato" },
    { "Pizz", "pizzicato" }, { "Trem", "tremolo" }, { "Mute", "mute" }, { "Sus", "sustain" }, { "Vib", "vibrato" }, { "NV", "sustain-nv" },
};

juce::StringArray splitWords (const juce::String& s)
{
    juce::StringArray words;
    words.addTokens (s, "-_ .", {});
    words.removeEmptyStrings();
    return words;
}

// CamelCase·숫자 경계에서 나눈다: "ViolinEns" → Violin, Ens / "1stViolins" → 1st, Violins
juce::StringArray splitCamel (const juce::String& s)
{
    juce::StringArray out;
    juce::String cur;
    for (int i = 0; i < s.length(); ++i)
    {
        const auto c = s[i];
        const auto prev = i > 0 ? s[i - 1] : 0;
        const auto next = i + 1 < s.length() ? s[i + 1] : 0;
        const bool boundary = cur.isNotEmpty()
                              && ((juce::CharacterFunctions::isUpperCase (c) && (juce::CharacterFunctions::isLowerCase (prev)
                                                                                 || (juce::CharacterFunctions::isUpperCase (prev) && juce::CharacterFunctions::isLowerCase (next)))));
        if (boundary)
        {
            out.add (cur);
            cur.clear();
        }
        cur += juce::String::charToString (c);
    }
    if (cur.isNotEmpty())
        out.add (cur);
    return out;
}
} // namespace

juce::String articulationName (const juce::String& id)
{
    juce::String name;
    if (auto* a = artInfo (id))
        name = u8 (a->name);
    else
        name = id.upToFirstOccurrenceOf ("+", false, false).replaceCharacter ('-', ' ');
    if (id.contains ("+quiet"))
        name << u8 (" · 여리게");
    return name;
}

juce::String articulationShortName (const juce::String& id)
{
    juce::String s;
    if (auto* a = artInfo (id))
        s = a->shortName;
    else
        s = id.substring (0, 4);
    if (id.contains ("+quiet"))
        s << "p";
    return s;
}

int articulationOrder (const juce::String& id)
{
    auto* a = artInfo (id);
    return (a != nullptr ? a->order : 90) * 2 + (id.contains ("+quiet") ? 1 : 0);
}

ParsedName parseSfzName (const juce::String& fileName)
{
    ParsedName r;
    auto name = fileName.trim();
    juce::String variant;

    // 키스위치로 여러 주법을 묶은 파일 (VSCO "Flute-KS", VPO "...-KS-C2")
    const auto words = splitWords (name);
    for (auto& w : words)
        if (w.equalsIgnoreCase ("KS"))
        {
            r.skip = true;
            r.stem = name;
            return r;
        }

    if (name.endsWithIgnoreCase ("-Quiet"))
    {
        variant = "+quiet";
        name = name.dropLastCharacters (6);
    }

    // 1) 낱말로 나뉜 이름 (VPO·NBO): 앞쪽은 악기, 처음 나온 주법 낱말부터 끝까지는 주법
    const auto parts = splitWords (name);
    if (parts.size() > 1)
    {
        const auto& table = wordArticulations();
        int first = -1;
        for (int i = 1; i < parts.size(); ++i)
            if (table.count (parts[i].toLowerCase()) > 0)
            {
                first = i;
                break;
            }

        if (first > 0)
        {
            juce::StringArray stemParts, artParts;
            for (int i = 0; i < parts.size(); ++i)
                (i < first ? stemParts : artParts).add (parts[i]);
            for (auto& a : artParts)
            {
                auto it = table.find (a.toLowerCase());
                a = it != table.end() ? it->second : a.toLowerCase();
            }
            auto art = artParts.joinIntoString ("-");
            // VPO의 조합 이름 정리
            if (art == "normal-mod-wheel" || art == "normal-mod")
                art = "normal-mod-wheel";
            else if (art.contains ("dxf"))
                art = "sustain-dxf";
            else if (art.startsWith ("perf") || art.endsWith ("perf"))
                art = "perf";
            r.stem = stemParts.joinIntoString ("-");
            r.artId = art + variant;
            return r;
        }

        // 마지막 낱말이 PERF뿐인 VPO 파일 ("oboe-SOLO-PERF")
        if (parts[parts.size() - 1].equalsIgnoreCase ("PERF"))
        {
            juce::StringArray stemParts (parts);
            stemParts.remove (stemParts.size() - 1);
            r.stem = stemParts.joinIntoString ("-");
            r.artId = "perf" + variant;
            return r;
        }
    }

    // 2) CamelCase 끝말 (VSCO): "ViolinEnsSusVib" → ViolinEns + sustain-vib
    for (auto& [suffix, id] : camelSuffixes)
    {
        const juce::String sfx (suffix);
        if (name.length() > sfx.length() && name.endsWith (sfx))
        {
            r.stem = name.dropLastCharacters (sfx.length());
            r.artId = juce::String (id) + variant;
            return r;
        }
    }

    // 3) 주법이 따로 없는 악기 (하프·팀파니 등)
    r.stem = name;
    r.artId = "default" + variant;
    return r;
}

//==============================================================================
juce::String instrumentName (const juce::String& stem, int* familyOut)
{
    struct Word { const char* key; const char* ko; int family; };
    static const Word words[] = {
        { "violins", "바이올린", 0 }, { "violin", "바이올린", 0 }, { "vln", "바이올린", 0 }, { "violas", "비올라", 0 }, { "viola", "비올라", 0 },
        { "cellos", "첼로", 0 }, { "cello", "첼로", 0 }, { "violoncello", "첼로", 0 }, { "contrabass", "콘트라베이스", 0 },
        { "basses", "콘트라베이스", 0 }, { "doublebass", "콘트라베이스", 0 }, { "strings", "현악", 0 },
        { "piccolo", "피콜로", 1 }, { "flutes", "플루트", 1 }, { "flute", "플루트", 1 }, { "oboes", "오보에", 1 }, { "oboe", "오보에", 1 },
        { "english", "잉글리시", 1 }, { "clarinets", "클라리넷", 1 }, { "clarinet", "클라리넷", 1 }, { "bassoons", "바순", 1 },
        { "bassoon", "바순", 1 }, { "contrabassoon", "콘트라바순", 1 }, { "altosax", "알토 색소폰", 1 }, { "sax", "색소폰", 1 },
        { "woodwinds", "목관", 1 },
        { "fhorn", "호른", 2 }, { "horns", "호른", 2 }, { "horn", "호른", 2 }, { "french", "", 2 }, { "trumpets", "트럼펫", 2 },
        { "trumpet", "트럼펫", 2 }, { "trombones", "트롬본", 2 }, { "trombone", "트롬본", 2 }, { "tuba", "튜바", 2 }, { "brass", "금관", 2 },
        { "timpani", "팀파니", 3 }, { "glockenspiel", "글로켄슈필", 3 }, { "xylophone", "실로폰", 3 }, { "marimba", "마림바", 3 },
        { "tubularbells", "튜블러 벨", 3 }, { "tubular", "튜블러", 3 }, { "bells", "벨", 3 }, { "chimes", "튜블러 벨", 3 },
        { "f", "", -1 }, { "percussion", "타악기", 3 }, { "perc", "타악기", 3 },
        { "harp", "하프", 4 }, { "piano", "피아노", 4 }, { "organ", "오르간", 4 }, { "celesta", "첼레스타", 4 }, { "harpsichord", "하프시코드", 4 },
        { "choir", "합창", 9 },
        { "ens", "섹션", -1 }, { "sec", "섹션", -1 }, { "sect", "섹션", -1 }, { "section", "섹션", -1 }, { "solo", "솔로", -1 },
        { "1st", "1st", -1 }, { "2nd", "2nd", -1 }, { "rolls", "롤", -1 }, { "loud", "강하게", -1 }, { "quiet", "여리게", -1 },
        { "pedal", "페달", -1 }, { "upright", "업라이트", -1 },
    };

    // VSCO의 솔로 바이올린 "SViolin"
    auto s = stem;
    bool solo = false;
    if (s.startsWith ("S") && s.length() > 2 && juce::CharacterFunctions::isUpperCase (s[1]))
    {
        solo = true;
        s = s.substring (1);
    }

    juce::StringArray tokens;
    for (auto& w : splitWords (s))
        tokens.addArray (splitCamel (w));

    juce::StringArray out;
    int family = 9;
    bool matchedAny = false;
    for (auto& t : tokens)
    {
        const auto lower = t.toLowerCase();
        const Word* hit = nullptr;
        for (auto& w : words)
            if (lower == w.key)
            {
                hit = &w;
                break;
            }
        if (hit == nullptr)
        {
            out.add (t);
            continue;
        }
        matchedAny = matchedAny || hit->family >= 0;
        if (hit->family >= 0 && family == 9)
            family = hit->family;
        if (juce::String (hit->ko).isNotEmpty())
            out.addIfNotAlreadyThere (u8 (hit->ko));
    }
    if (solo)
        out.add (u8 ("솔로"));
    if (familyOut != nullptr)
        *familyOut = family;

    return matchedAny ? out.joinIntoString (" ") : stem;
}

juce::String Instrument::displayName() const
{
    if (auto* p = findPack (packId))
        return name + u8 (" · ") + p->shortName;
    return name;
}

//==============================================================================
Library& Library::get()
{
    static Library lib;
    return lib;
}

std::vector<Instrument> Library::scanFolder (const juce::File& folder, const juce::String& packId)
{
    std::map<juce::String, Instrument> byStem;
    if (! folder.isDirectory())
        return {};

    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*.sfz", juce::File::findFiles))
    {
        const auto file = entry.getFile();
        const auto parsed = parseSfzName (file.getFileNameWithoutExtension());
        if (parsed.skip || parsed.stem.isEmpty())
            continue;

        // 같은 줄기라도 폴더가 다르면(VPO의 Standard/Performance 등) 같은 악기로 묶되, 파일 하나는 한 번만
        const auto stemKey = parsed.stem.toLowerCase();
        auto& inst = byStem[stemKey];
        if (inst.key.isEmpty())
        {
            inst.key = packId + "/" + parsed.stem;
            inst.packId = packId;
            inst.name = instrumentName (parsed.stem, &inst.family);
        }

        const auto already = std::any_of (inst.articulations.begin(), inst.articulations.end(),
                                          [&] (const Articulation& a) { return a.id == parsed.artId; });
        if (! already)
            inst.articulations.push_back ({ parsed.artId, articulationName (parsed.artId), articulationShortName (parsed.artId), file });
    }

    std::vector<Instrument> list;
    for (auto& [stem, inst] : byStem)
    {
        std::sort (inst.articulations.begin(), inst.articulations.end(), [] (const Articulation& a, const Articulation& b)
        {
            const auto oa = articulationOrder (a.id), ob = articulationOrder (b.id);
            return oa != ob ? oa < ob : a.id < b.id;
        });
        list.push_back (std::move (inst));
    }
    return list;
}

void Library::rescan()
{
    std::vector<Instrument> all;
    for (auto& p : knownPacks())
    {
        auto list = scanFolder (packFolder (p.id), p.id);
        all.insert (all.end(), std::make_move_iterator (list.begin()), std::make_move_iterator (list.end()));
    }
    std::stable_sort (all.begin(), all.end(), [] (const Instrument& a, const Instrument& b)
    {
        if (a.family != b.family)
            return a.family < b.family;
        if (a.name != b.name)
            return a.name.compareNatural (b.name) < 0;
        return a.packId < b.packId;
    });
    instruments_ = std::move (all);
    scanned_ = true;
    ++generation_;
}

const std::vector<Instrument>& Library::instruments()
{
    if (! scanned_)
        rescan();
    return instruments_;
}

const Instrument* Library::find (const juce::String& key)
{
    for (auto& i : instruments())
        if (i.key == key)
            return &i;
    return nullptr;
}

} // namespace pd::orchestra
