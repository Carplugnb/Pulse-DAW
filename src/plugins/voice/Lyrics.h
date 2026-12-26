#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

/** 가사 → 부를 음절. 가나 · 로마자 · 한글을 섞어 적어도 된다. JUCE 를 쓰지 않는다. */
namespace pd::voice
{

/** 부를 음절 하나 (박 하나에 하나) */
struct Syllable
{
    std::u32string text;    // 부를 글자 ("か" · "사")
    std::string onset;      // 첫소리: "" k g s z t d n h b p m r y w sh ch j ts f v
                            // 한국어: 예사소리 k0 t0 p0 ch0 s0 sh0 (ㄱㄷㅂㅈㅅ) · 된소리 kk tt pp cch ss (ㄲㄸㅃㅉㅆ) · l (ㄹㄹ) · eu (의)
    bool glide = false;     // 첫소리 뒤의 y (きゃ)
    bool round = false;     // 첫소리 뒤의 w (과)
    std::string vowel;      // a i u e o N(ん) · 한국어 모음: A(ㅓ) U(ㅡ) O(ㅗ) V(ㅜ) · "" 이면 소리 없음(っ)
    std::string coda;       // 한국어 받침: n m ng l k t p
    std::string kana;       // 가장 가까운 가나 (UTF-8, 히라가나): 일본어 목소리로 부를 때
    bool hold = false;      // ー · - : 앞의 모음을 이어 간다

    bool silent() const { return ! hold && vowel.empty(); }
};

namespace lyrics
{
inline std::u32string decode (std::string_view s)
{
    std::u32string out;
    for (size_t i = 0; i < s.size();)
    {
        const auto c = (unsigned char) s[i];
        const auto n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        auto v = (char32_t) (n == 1 ? c : c & (0xff >> (n + 1)));
        for (int k = 1; k < n && i + (size_t) k < s.size(); ++k)
            v = (v << 6) | ((unsigned char) s[i + (size_t) k] & 0x3f);
        out += v;
        i += (size_t) n;
    }
    return out;
}
inline std::string encode (std::u32string_view s)
{
    std::string out;
    for (const auto c : s)
    {
        if (c < 0x80) out += (char) c;
        else if (c < 0x800) { out += (char) (0xc0 | (c >> 6)); out += (char) (0x80 | (c & 0x3f)); }
        else if (c < 0x10000) { out += (char) (0xe0 | (c >> 12)); out += (char) (0x80 | ((c >> 6) & 0x3f)); out += (char) (0x80 | (c & 0x3f)); }
        else { out += (char) (0xf0 | (c >> 18)); out += (char) (0x80 | ((c >> 12) & 0x3f)); out += (char) (0x80 | ((c >> 6) & 0x3f)); out += (char) (0x80 | (c & 0x3f)); }
    }
    return out;
}

/** 가나 ↔ 로마자. 앞에 있는 것이 먼저 (같은 소리면 처음 것이 대표) */
inline const std::vector<std::pair<const char*, const char*>>& kanaTable()
{
    static const std::vector<std::pair<const char*, const char*>> t {
        { "きゃ", "kya" }, { "きゅ", "kyu" }, { "きぇ", "kye" }, { "きょ", "kyo" }, { "ぎゃ", "gya" }, { "ぎゅ", "gyu" }, { "ぎぇ", "gye" }, { "ぎょ", "gyo" },
        { "しゃ", "sha" }, { "しゅ", "shu" }, { "しぇ", "she" }, { "しょ", "sho" }, { "じゃ", "ja" }, { "じゅ", "ju" }, { "じぇ", "je" }, { "じょ", "jo" },
        { "ちゃ", "cha" }, { "ちゅ", "chu" }, { "ちぇ", "che" }, { "ちょ", "cho" }, { "ぢゃ", "ja" }, { "ぢゅ", "ju" }, { "ぢょ", "jo" },
        { "にゃ", "nya" }, { "にゅ", "nyu" }, { "にぇ", "nye" }, { "にょ", "nyo" }, { "ひゃ", "hya" }, { "ひゅ", "hyu" }, { "ひぇ", "hye" }, { "ひょ", "hyo" },
        { "びゃ", "bya" }, { "びゅ", "byu" }, { "びぇ", "bye" }, { "びょ", "byo" }, { "ぴゃ", "pya" }, { "ぴゅ", "pyu" }, { "ぴぇ", "pye" }, { "ぴょ", "pyo" },
        { "みゃ", "mya" }, { "みゅ", "myu" }, { "みぇ", "mye" }, { "みょ", "myo" }, { "りゃ", "rya" }, { "りゅ", "ryu" }, { "りぇ", "rye" }, { "りょ", "ryo" },
        { "ふぁ", "fa" }, { "ふぃ", "fi" }, { "ふぇ", "fe" }, { "ふぉ", "fo" }, { "てぃ", "ti" }, { "とぅ", "tu" }, { "でぃ", "di" }, { "どぅ", "du" },
        { "つぁ", "tsa" }, { "つぃ", "tsi" }, { "つぇ", "tse" }, { "つぉ", "tso" }, { "うぃ", "wi" }, { "うぇ", "we" }, { "うぉ", "wo" }, { "すぃ", "si" }, { "ずぃ", "zi" },
        { "ゔぁ", "va" }, { "ゔぃ", "vi" }, { "ゔぇ", "ve" }, { "ゔぉ", "vo" }, { "ゔ", "vu" }, { "いぇ", "ye" }, { "くぁ", "kwa" }, { "ぐぁ", "gwa" },
        { "か", "ka" }, { "き", "ki" }, { "く", "ku" }, { "け", "ke" }, { "こ", "ko" }, { "が", "ga" }, { "ぎ", "gi" }, { "ぐ", "gu" }, { "げ", "ge" }, { "ご", "go" },
        { "さ", "sa" }, { "し", "shi" }, { "す", "su" }, { "せ", "se" }, { "そ", "so" }, { "ざ", "za" }, { "じ", "ji" }, { "ず", "zu" }, { "ぜ", "ze" }, { "ぞ", "zo" },
        { "た", "ta" }, { "ち", "chi" }, { "つ", "tsu" }, { "て", "te" }, { "と", "to" }, { "だ", "da" }, { "ぢ", "ji" }, { "づ", "zu" }, { "で", "de" }, { "ど", "do" },
        { "な", "na" }, { "に", "ni" }, { "ぬ", "nu" }, { "ね", "ne" }, { "の", "no" }, { "は", "ha" }, { "ひ", "hi" }, { "ふ", "fu" }, { "へ", "he" }, { "ほ", "ho" },
        { "ば", "ba" }, { "び", "bi" }, { "ぶ", "bu" }, { "べ", "be" }, { "ぼ", "bo" }, { "ぱ", "pa" }, { "ぴ", "pi" }, { "ぷ", "pu" }, { "ぺ", "pe" }, { "ぽ", "po" },
        { "ま", "ma" }, { "み", "mi" }, { "む", "mu" }, { "め", "me" }, { "も", "mo" }, { "や", "ya" }, { "ゆ", "yu" }, { "よ", "yo" },
        { "ら", "ra" }, { "り", "ri" }, { "る", "ru" }, { "れ", "re" }, { "ろ", "ro" }, { "わ", "wa" }, { "ん", "n" },
        { "あ", "a" }, { "い", "i" }, { "う", "u" }, { "え", "e" }, { "お", "o" }, { "を", "o" }, { "ぁ", "a" }, { "ぃ", "i" }, { "ぅ", "u" }, { "ぇ", "e" }, { "ぉ", "o" },
    };
    return t;
}
/** 다르게 적는 로마자 (사람마다 다르다) */
inline const std::vector<std::pair<const char*, const char*>>& otherSpellings()
{
    static const std::vector<std::pair<const char*, const char*>> t {
        { "sya", "sha" }, { "syu", "shu" }, { "sye", "she" }, { "syo", "sho" }, { "tya", "cha" }, { "tyu", "chu" }, { "tye", "che" }, { "tyo", "cho" }, { "zya", "ja" }, { "zyu", "ju" }, { "zyo", "jo" },
        { "jya", "ja" }, { "jyu", "ju" }, { "jyo", "jo" }, { "cya", "cha" }, { "cyu", "chu" }, { "cyo", "cho" }, { "hu", "fu" }, { "wo", "wo" }, { "la", "ra" }, { "li", "ri" }, { "lu", "ru" }, { "le", "re" }, { "lo", "ro" },
        { "ca", "ka" }, { "cu", "ku" }, { "co", "ko" }, { "nn", "n" },
    };
    return t;
}

/** 로마자 한 음절 → 소리 */
inline Syllable fromRomaji (const std::string& r)
{
    Syllable s;
    if (r == "n") { s.vowel = "N"; return s; }
    size_t at = 0;
    for (const auto* two : { "sh", "ch", "ts" })
        if (r.rfind (two, 0) == 0) { s.onset = two; at = 2; break; }
    if (at == 0 && ! r.empty() && std::string ("aiueo").find (r[0]) == std::string::npos) { s.onset = r.substr (0, 1); at = 1; }
    if (at > 0 && at < r.size() && r[at] == 'y') { s.glide = true; ++at; }
    if (at > 0 && at < r.size() && r[at] == 'w') { s.round = true; ++at; }
    s.vowel = r.substr (at);
    return s;
}

inline char32_t toHiragana (char32_t c) { return c >= 0x30a1 && c <= 0x30f6 ? c - 0x60 : c; }
inline bool isKana (char32_t c) { return (c >= 0x3041 && c <= 0x3096) || (c >= 0x30a1 && c <= 0x30fa); }

inline bool isHangul (char32_t c) { return c >= 0xac00 && c <= 0xd7a3; }

/** 한글 한 글자 → 소리와 가장 가까운 가나. between: 앞이 모음이나 ㄴㅁㅇㄹ 이라 예사소리가 울린다 (아기 의 ㄱ) */
inline Syllable fromHangul (char32_t c, bool between = false)
{
    // 첫소리 19 · 가운뎃소리 21 · 끝소리 28
    static constexpr const char* onsets[] = { "k0", "kk", "n", "t0", "tt", "r", "m", "p0", "pp", "s0", "ss", "", "ch0", "cch", "ch", "k", "t", "p", "h" };
    static constexpr const char* voiced[] = { "g", "kk", "n", "d", "tt", "r", "m", "b", "pp", "s0", "ss", "", "j", "cch", "ch", "k", "t", "p", "h" };
    static constexpr const char* kana[] = { "k", "k", "n", "t", "t", "r", "m", "p", "p", "s", "s", "", "ch", "ch", "ch", "k", "t", "p", "h" };
    static constexpr const char* softKana[] = { "g", "k", "n", "d", "t", "r", "m", "b", "p", "s", "s", "", "j", "ch", "ch", "k", "t", "p", "h" };
    struct V { const char* before; const char* vowel; const char* kana; };
    static constexpr V vowels[] = { { "", "a", "a" }, { "", "e", "e" }, { "y", "a", "a" }, { "y", "e", "e" }, { "", "A", "o" }, { "", "e", "e" }, { "y", "A", "o" }, { "y", "e", "e" }, { "", "O", "o" },
                                    { "w", "a", "a" }, { "w", "e", "e" }, { "w", "e", "e" }, { "y", "O", "o" }, { "", "V", "u" }, { "w", "A", "o" }, { "w", "e", "e" }, { "w", "i", "i" }, { "y", "V", "u" },
                                    { "", "U", "u" }, { "eu", "i", "i" }, { "", "i", "i" } };
    static constexpr const char* codas[] = { "", "k", "k", "k", "n", "n", "n", "t", "l", "k", "m", "l", "l", "l", "p", "l", "m", "p", "p", "t", "t", "ng", "t", "t", "k", "t", "p", "t" };
    const auto n = (int) (c - 0xac00);
    const auto first = n / 588, mid = (n % 588) / 28, last = n % 28;
    const auto& v = vowels[mid];
    Syllable s;
    s.text = std::u32string (1, c);
    s.onset = (between ? voiced : onsets)[first];
    s.vowel = v.vowel;
    s.glide = v.before[0] == 'y';
    s.round = v.before[0] == 'w';
    if (s.onset.empty()) // 야 · 와 · 의: 그 미끄러지는 소리가 첫소리다. 자음 뒤의 ㅢ 는 ㅣ 로 난다 (희 → 히)
    {
        s.onset = v.before;
        s.glide = s.round = false;
    }
    if (s.vowel == "i" || s.glide)
    {
        if (s.onset == "s0") s.onset = "sh0";
        if (s.onset == "ss") s.onset = "ssh";
    }
    s.coda = codas[last];
    // 가까운 가나: ㅓ → お, ㅡ → う
    auto k = std::string ((between ? softKana : kana)[first]);
    const auto u = std::string (v.kana);
    const auto y = s.glide || (k.empty() && s.onset == "y"), w = s.round || (k.empty() && s.onset == "w");
    if (k == "s" && (u == "i" || y)) k = "sh";
    if (k == "t" && u == "u") k = "ts";
    if (k == "h" && u == "u") k = "f";
    auto spell = k;
    if (y) spell += (k == "ch" || k == "sh" || k == "j") ? "" : "y";
    if (w && k.empty()) spell += "w";
    if (y && u == "i") spell = k;
    spell += u;
    for (const auto& [name, roma] : kanaTable())
        if (spell == roma) { s.kana = name; break; }
    if (s.kana.empty()) // 그런 가나가 없으면 y · w 를 빼고
        for (const auto& [name, roma] : kanaTable())
            if (k + u == roma) { s.kana = name; break; }
    return s;
}

/** 이어 부르는 한글 두 글자를 소리 나는 대로 고친다: 음악 → 으막, 합니다 → 함니다, 학교 → 학꾜, 좋아 → 조아, 같이 → 가치 (표준 발음법의 큰 규칙들).
    돌려주는 값: b 의 예사소리가 울리는 자리인지 */
inline bool join (char32_t& a, char32_t& b)
{
    // 받침 차례: 0 없음 1ㄱ 2ㄲ 3ㄳ 4ㄴ 5ㄵ 6ㄶ 7ㄷ 8ㄹ 9ㄺ 10ㄻ 11ㄼ 12ㄽ 13ㄾ 14ㄿ 15ㅀ 16ㅁ 17ㅂ 18ㅄ 19ㅅ 20ㅆ 21ㅇ 22ㅈ 23ㅊ 24ㅋ 25ㅌ 26ㅍ 27ㅎ
    // 첫소리 차례: 0ㄱ 1ㄲ 2ㄴ 3ㄷ 4ㄸ 5ㄹ 6ㅁ 7ㅂ 8ㅃ 9ㅅ 10ㅆ 11ㅇ 12ㅈ 13ㅉ 14ㅊ 15ㅋ 16ㅌ 17ㅍ 18ㅎ
    const auto na = (int) (a - 0xac00), nb = (int) (b - 0xac00);
    auto t = na % 28, l = nb / 588;
    const auto v = (nb % 588) / 28;
    // ㅎ 과 만나면 거센소리
    if (l == 18)
    {
        struct Pair { int t, stays, becomes; };
        for (const auto& p : { Pair { 1, 0, 15 }, { 3, 0, 15 }, { 9, 8, 15 }, { 24, 0, 15 }, { 7, 0, 16 }, { 19, 0, 16 }, { 25, 0, 16 }, { 5, 4, 14 }, { 22, 0, 14 }, { 23, 0, 14 }, { 11, 8, 17 }, { 17, 0, 17 }, { 18, 0, 17 }, { 26, 0, 17 } })
            if (t == p.t) { t = p.stays; l = p.becomes; break; }
    }
    else if (t == 27 || t == 6 || t == 15)
    {
        const auto stays = t == 27 ? 0 : t == 6 ? 4 : 8;
        if (l == 0 || l == 3 || l == 12) { l = l == 0 ? 15 : l == 3 ? 16 : 14; t = stays; }
        else if (l == 9) { l = 10; t = stays; }
        else if (l == 2) t = t == 15 ? 8 : 4;
        else if (l != 11 && t != 27) t = stays;
    }
    if (l == 11 && t != 0 && t != 21)
    {
        // 받침이 넘어간다
        static constexpr int stays[] = { 0, 0, 0, 1, 0, 4, 0, 0, 0, 8, 8, 8, 8, 8, 8, 0, 0, 0, 17, 0, 0, 21, 0, 0, 0, 0, 0, 0 };
        static constexpr int moves[] = { 11, 0, 1, 10, 2, 12, 2, 3, 5, 0, 6, 7, 10, 16, 17, 5, 6, 7, 10, 9, 10, 11, 12, 14, 15, 16, 17, 11 };
        l = v == 20 && t == 7 ? 12 : v == 20 && (t == 25 || t == 13) ? 14 : moves[t];
        t = stays[t];
    }
    else if (t != 0)
    {
        if (t == 9 && l == 0) t = 11; // 읽고 → 일꼬
        const auto hard = t == 5 || t == 11 || t == 13; // 앉고 · 넓고 · 핥고
        static constexpr int plain[] = { 0, 1, 1, 1, 4, 4, 4, 7, 8, 1, 16, 8, 8, 8, 17, 8, 16, 17, 17, 7, 7, 21, 7, 7, 1, 7, 17, 7 };
        t = plain[t];
        const auto stop = t == 1 || t == 7 || t == 17;
        if ((stop || hard) && (l == 0 || l == 3 || l == 7 || l == 9 || l == 12)) l += 1;
        else if (stop && (l == 2 || l == 6 || l == 5)) { t = t == 1 ? 21 : t == 7 ? 4 : 16; if (l == 5) l = 2; }
        else if ((t == 16 || t == 21) && l == 5) l = 2;
        else if (t == 4 && l == 5) t = 8;
        else if (t == 8 && l == 2) l = 5;
    }
    a = (char32_t) (0xac00 + na - na % 28 + t);
    b = (char32_t) (0xac00 + nb % 588 + l * 588);
    return t == 0 || t == 4 || t == 8 || t == 16 || t == 21;
}

/** 이어 부르는 음절들을 소리 나는 대로 고친다. 한글이 아닌 것은 지나간다 */
inline void pronounce (const std::vector<Syllable*>& row)
{
    std::vector<char32_t> sung;
    for (const auto* s : row)
        sung.push_back (s->text.size() == 1 && isHangul (s->text[0]) ? s->text[0] : 0);
    std::vector<bool> between (row.size(), false);
    for (size_t i = 0; i + 1 < row.size(); ++i)
        if (sung[i] != 0 && sung[i + 1] != 0)
            between[i + 1] = join (sung[i], sung[i + 1]);
    for (size_t i = 0; i < row.size(); ++i)
        if (sung[i] != 0)
        {
            auto s = fromHangul (sung[i], between[i]);
            if (i > 0 && s.onset == "r" && row[i - 1]->coda == "l")
                s.onset = "l";
            *row[i] = std::move (s);
        }
}

/** 가사를 음절로 나눈다. 빈칸 · 줄바꿈 · 문장 부호는 지나간다. */
inline std::vector<Syllable> split (std::string_view utf8)
{
    static const auto toRoma = []
    {
        std::unordered_map<std::string, std::string> m;
        for (const auto& [kana, roma] : kanaTable()) m.emplace (kana, roma);
        return m;
    }();
    static const auto toKana = []
    {
        std::unordered_map<std::string, std::string> m;
        for (const auto& [kana, roma] : kanaTable()) m.emplace (roma, kana);
        for (const auto& [odd, roma] : otherSpellings())
            if (const auto it = m.find (roma); it != m.end()) m.emplace (odd, it->second);
        return m;
    }();

    const auto s = decode (utf8);
    std::vector<Syllable> out;
    for (size_t i = 0; i < s.size();)
    {
        const auto c = s[i];
        if (isHangul (c))
        {
            out.push_back (fromHangul (c));
            ++i;
        }
        else if (c == U'ー' || c == U'〜' || c == U'~' || c == U'-' || c == U'_')
        {
            Syllable h;
            h.text = std::u32string (1, c);
            h.hold = true;
            out.push_back (std::move (h));
            ++i;
        }
        else if (c == U'っ' || c == U'ッ')
        {
            Syllable h;
            h.text = std::u32string (1, c);
            h.kana = "っ";
            out.push_back (std::move (h));
            ++i;
        }
        else if (isKana (c))
        {
            // 작은 글자까지 두 글자로 먼저, 안 되면 한 글자
            auto taken = false;
            for (size_t n = std::min<size_t> (2, s.size() - i); n >= 1 && ! taken; --n)
            {
                std::u32string part;
                for (size_t k = 0; k < n; ++k) part += toHiragana (s[i + k]);
                const auto kana = encode (part);
                if (const auto it = toRoma.find (kana); it != toRoma.end())
                {
                    auto h = fromRomaji (it->second);
                    h.text = s.substr (i, n);
                    h.kana = kana;
                    out.push_back (std::move (h));
                    i += n;
                    taken = true;
                }
            }
            if (! taken) ++i;
        }
        else if ((c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z'))
        {
            size_t end = i;
            std::string word;
            while (end < s.size() && ((s[end] >= U'a' && s[end] <= U'z') || (s[end] >= U'A' && s[end] <= U'Z') || s[end] == U'\''))
                word += (char) (s[end] >= U'A' && s[end] <= U'Z' ? s[end] + 32 : s[end]), ++end;
            for (size_t k = 0; k < word.size();)
            {
                auto n = std::min<size_t> (4, word.size() - k);
                for (; n >= 1; --n)
                {
                    const auto it = toKana.find (word.substr (k, n));
                    if (it == toKana.end()) continue;
                    // "konnichiwa" 는 こん・に…: nn 뒤에 모음이 오면 앞의 n 만 ん 이다
                    if (n == 2 && word.compare (k, 2, "nn") == 0 && k + 2 < word.size() && std::string_view ("aiueoy").find (word[k + 2]) != std::string_view::npos) continue;
                    // "na" 의 n 을 ん 으로 읽지 않는다: 긴 것부터 찾으므로 여기 오는 n 은 뒤에 모음이 없다
                    auto h = fromRomaji (toRoma.at (it->second));
                    h.kana = it->second;
                    h.text = decode (word.substr (k, n));
                    out.push_back (std::move (h));
                    break;
                }
                k += std::max<size_t> (1, n);
            }
            i = end;
        }
        else
            ++i;
    }
    return out;
}
} // namespace lyrics
} // namespace pd::voice
