#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <vector>

/** 샘플 라이브러리: 앱 안 Samples 폴더의 오디오 샘플·루프 목록.
    파일 이름에서 종류(드럼·베이스·…)·BPM·키를 읽는다 (샘플 팩 대부분이 이름에 적어 둔다:
    "Kick_Hard_01.wav", "Bass Loop 128 BPM Fm.wav", "vox_chop_90_C#min.wav").
    목록 만들기·가져오기·이름 읽기는 화면과 상관없는 순수 코드라 셀프테스트로 확인한다. */
namespace pd::samples
{

/** 종류 (브라우저의 거르기 순서). */
enum class Category { all = 0, drums, bass, melodic, vocal, fx, other };

inline juce::String categoryName (Category c)
{
    switch (c)
    {
        case Category::all:     return juce::String::fromUTF8 ("전체");
        case Category::drums:   return juce::String::fromUTF8 ("드럼");
        case Category::bass:    return juce::String::fromUTF8 ("베이스");
        case Category::melodic: return juce::String::fromUTF8 ("멜로디·코드");
        case Category::vocal:   return juce::String::fromUTF8 ("보컬");
        case Category::fx:      return "FX";
        case Category::other:   break;
    }
    return juce::String::fromUTF8 ("기타");
}

struct SampleInfo
{
    juce::File file;
    juce::String name;          // 확장자 뺀 이름
    juce::String folder;        // Samples 안 상대 폴더 (팩 이름)
    Category category = Category::other;
    double bpm = 0;             // 모르면 0
    juce::String key;           // "Am", "F#", "C#m" … 모르면 빈 문자열
    double seconds = 0;
    bool isLoop = false;        // 이름에 loop가 있거나 BPM이 있으면
    int semitones = 0;          // 넣을 때 이만큼 음을 옮긴다 (곡에 어울리게 찾은 소리)
};

inline bool isAudioFile (const juce::File& f)
{
    return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

/** MIDI 파일 (.mid) — 샘플 목록에 같이 보이고, 끌어 놓으면 새 MIDI 트랙이 된다. */
inline bool isMidiFile (const juce::File& f)
{
    return f.hasFileExtension ("mid;midi;smf");
}

inline bool isLibraryFile (const juce::File& f) { return isAudioFile (f) || isMidiFile (f); }

/** 파일 이름으로 쓸 수 있게. JUCE 의 것과 달리 '#' 은 남긴다 (지우면 C# 소리가 C 로 보인다). */
inline juce::String legalFileName (const juce::String& name)
{
    constexpr juce::juce_wchar sharp = 0x266f;
    return juce::File::createLegalFileName (name.replaceCharacter ('#', sharp)).replaceCharacter (sharp, '#');
}

/** 이름에서 BPM: "128bpm", "128 BPM", "_128_", "-90-" (60~200 사이 숫자만). */
inline double bpmFromName (const juce::String& name)
{
    const auto lower = name.toLowerCase();
    const auto tokens = juce::StringArray::fromTokens (lower.replaceCharacters ("_-.()[]", "       "), " ", {});
    for (int i = 0; i < tokens.size(); ++i)
    {
        auto t = tokens[i];
        if (t.endsWith ("bpm") && t.dropLastCharacters (3).containsOnly ("0123456789") && t.length() > 3)
            return t.dropLastCharacters (3).getDoubleValue();
        if (t == "bpm" && i > 0 && tokens[i - 1].containsOnly ("0123456789"))
            return tokens[i - 1].getDoubleValue();
    }
    // 숫자만 있는 토큰 중 템포 같은 것 (번호 01·02와 구별: 두 자리 이상이고 60~200)
    for (auto& t : tokens)
        if (t.containsOnly ("0123456789") && t.length() >= 2 && t.length() <= 3)
        {
            const auto v = t.getIntValue();
            if (v >= 60 && v <= 200 && ! t.startsWithChar ('0'))
                return (double) v;
        }
    return 0;
}

/** 이름에서 키: "Am", "C#min", "F#", "Ebmaj", "C_minor"처럼 단독 토큰. 글자 하나("A")는 뒤에 maj/min이 올 때만. */
inline juce::String keyFromName (const juce::String& name)
{
    const auto tokens = juce::StringArray::fromTokens (name.replaceCharacters ("_-.()[]", "       "), " ", {});
    const auto isNote = [] (juce::juce_wchar c) { return juce::String ("ABCDEFG").containsChar (c); };
    for (int i = 0; i < tokens.size(); ++i)
    {
        const auto t = tokens[i];
        if (t.isEmpty() || ! isNote (t[0])) // 대문자로 시작하는 것만 (am·be 같은 낱말과 헷갈리지 않게)
            continue;
        auto root = juce::String::charToString (t[0]);
        auto rest = t.substring (1);
        if (rest.startsWithChar ('#') || (rest.startsWithChar ('b') && ! rest.startsWithIgnoreCase ("ba") && ! rest.startsWithIgnoreCase ("be")))
        {
            root << juce::String::charToString (rest[0]);
            rest = rest.substring (1);
        }
        auto r = rest.toLowerCase();
        if (r.isEmpty())
        {
            const auto next = tokens[i + 1].toLowerCase();
            if (next == "min" || next == "minor" || next == "m")
                return root + "m";
            if (next == "maj" || next == "major" || root.length() == 2)
                return root;
            continue;
        }
        if (r == "m" || r == "min" || r == "minor")
            return root + "m";
        if (r == "maj" || r == "major")
            return root;
    }
    return {};
}

inline Category categoryFromName (const juce::String& nameAndFolder)
{
    const auto n = nameAndFolder.toLowerCase();
    const auto has = [&] (std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (n.contains (w))
                return true;
        return false;
    };
    if (has ({ "vox", "vocal", "voice", "acapella", "chant", "adlib" })) return Category::vocal;
    if (has ({ "fx", "riser", "impact", "sweep", "noise", "whoosh", "downlifter", "uplifter", "transition" })) return Category::fx;
    if (has ({ "808", "bass", "sub " })) return Category::bass;
    if (has ({ "kick", "snare", "hat", "clap", "perc", "drum", "cymbal", "crash", "ride", "tom", "rim", "shaker", "break", "top loop", "groove" })) return Category::drums;
    if (has ({ "chord", "piano", "key", "synth", "lead", "pad", "pluck", "guitar", "melody", "arp", "string", "bell", "brass" })) return Category::melodic;
    return Category::other;
}

inline SampleInfo describe (const juce::File& f, const juce::File& root, juce::AudioFormatManager* formats = nullptr)
{
    SampleInfo s;
    s.file = f;
    s.name = f.getFileNameWithoutExtension();
    s.folder = f.getParentDirectory() == root ? juce::String() : f.getParentDirectory().getRelativePathFrom (root);
    s.category = categoryFromName (s.name + " " + s.folder);
    s.bpm = bpmFromName (s.name);
    s.key = keyFromName (s.name);
    s.isLoop = s.bpm > 0 || s.name.containsIgnoreCase ("loop");
    if (formats != nullptr)
        if (std::unique_ptr<juce::AudioFormatReader> r { formats->createReaderFor (f) })
            if (r->sampleRate > 0)
                s.seconds = (double) r->lengthInSamples / r->sampleRate;
    return s;
}

/** 폴더 안 오디오 전부 (하위 폴더 포함, 이름순). */
inline std::vector<SampleInfo> scan (const juce::File& root)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::vector<SampleInfo> list;
    for (const auto& e : juce::RangedDirectoryIterator (root, true, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
        if (isLibraryFile (e.getFile()))
            list.push_back (describe (e.getFile(), root, isAudioFile (e.getFile()) ? &formats : nullptr));
    std::sort (list.begin(), list.end(), [] (const SampleInfo& a, const SampleInfo& b)
    {
        return a.folder != b.folder ? a.folder.compareNatural (b.folder) < 0 : a.name.compareNatural (b.name) < 0;
    });
    return list;
}

/** 거르기: 종류 + 찾는 말(이름·폴더·키, 공백으로 나눈 말이 모두 들어 있어야). */
inline std::vector<SampleInfo> filter (const std::vector<SampleInfo>& all, Category c, const juce::String& query)
{
    const auto words = juce::StringArray::fromTokens (query.toLowerCase(), " ", {});
    std::vector<SampleInfo> out;
    for (auto& s : all)
    {
        if (c != Category::all && s.category != c)
            continue;
        const auto hay = (s.name + " " + s.folder + " " + s.key).toLowerCase();
        bool ok = true;
        for (auto& w : words)
            ok = ok && hay.contains (w);
        if (ok)
            out.push_back (s);
    }
    return out;
}

/** 파일 하나(오디오) 또는 zip(안의 오디오만, 폴더 구조 유지)을 라이브러리로 가져온다. 받은 오디오 수. */
inline int importInto (const juce::File& library, const juce::File& source)
{
    library.createDirectory();
    if (source.hasFileExtension ("zip"))
    {
        juce::ZipFile zip (source);
        const auto pack = library.getChildFile (juce::File::createLegalFileName (source.getFileNameWithoutExtension()));
        int n = 0;
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            auto* e = zip.getEntry (i);
            if (e == nullptr || e->isSymbolicLink || ! isLibraryFile (juce::File::getCurrentWorkingDirectory().getChildFile (e->filename))
                || e->filename.contains ("__MACOSX"))
                continue;
            // 압축 안 경로를 안전하게 (.. 금지)
            auto rel = e->filename.replaceCharacter ('\\', '/');
            if (rel.contains ("../") || rel.startsWithChar ('/'))
                continue;
            const auto target = pack.getChildFile (rel);
            target.getParentDirectory().createDirectory();
            if (std::unique_ptr<juce::InputStream> in { zip.createStreamForEntry (i) })
            {
                target.deleteFile();
                juce::FileOutputStream out (target);
                if (out.openedOk() && out.writeFromInputStream (*in, -1) > 0)
                    ++n;
            }
        }
        return n;
    }
    if (isLibraryFile (source))
    {
        const auto target = library.getChildFile (source.getFileName());
        return source == target || source.copyFileTo (target) ? 1 : 0;
    }
    if (source.isDirectory())
    {
        int n = 0;
        const auto pack = library.getChildFile (source.getFileName());
        for (const auto& e : juce::RangedDirectoryIterator (source, true, "*", juce::File::findFiles))
            if (isLibraryFile (e.getFile()))
            {
                const auto target = pack.getChildFile (e.getFile().getRelativePathFrom (source));
                target.getParentDirectory().createDirectory();
                n += e.getFile().copyFileTo (target) ? 1 : 0;
            }
        return n;
    }
    return 0;
}

} // namespace pd::samples
