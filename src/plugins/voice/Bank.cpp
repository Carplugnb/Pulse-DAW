#include "Bank.h"

namespace pd::voice
{
namespace
{
#include "ShiftJisTable.h"

/** 두 바이트 글자 하나 (없으면 0) */
juce::juce_wchar shiftJis (juce::uint8 lead, juce::uint8 trail)
{
    const auto row = lead >= 0x81 && lead <= 0x9f ? lead - 0x81 : lead >= 0xe0 && lead <= 0xfc ? lead - 0xe0 + 31 : -1;
    const auto cell = trail >= 0x40 && trail <= 0x7e ? trail - 0x40 : trail >= 0x80 && trail <= 0xfc ? trail - 0x80 + 63 : -1;
    return row < 0 || cell < 0 ? 0 : (juce::juce_wchar) shiftJisTable[row * 188 + cell];
}

bool isUtf8 (const juce::uint8* d, size_t n)
{
    for (size_t i = 0; i < n;)
    {
        const auto c = d[i];
        const auto more = c < 0x80 ? 0 : c >= 0xc2 && c < 0xe0 ? 1 : c >= 0xe0 && c < 0xf0 ? 2 : c >= 0xf0 && c < 0xf5 ? 3 : -1;
        if (more < 0 || i + (size_t) more >= n + (more == 0 ? 1 : 0))
            return false;
        for (int k = 1; k <= more; ++k)
            if ((d[i + (size_t) k] & 0xc0) != 0x80)
                return false;
        i += (size_t) more + 1;
    }
    return true;
}

/** 이름을 견줄 수 있게: 가타카나 → 히라가나, 빈칸 하나로 */
juce::String plain (const juce::String& s)
{
    juce::String out;
    for (auto p = s.trim().getCharPointer(); ! p.isEmpty();)
        out << (juce::juce_wchar) lyrics::toHiragana ((char32_t) p.getAndAdvance());
    while (out.contains ("  "))
        out = out.replace ("  ", " ");
    return out;
}

int noteNumber (const juce::String& name) // "C4" "F#3" → 미디 번호 (C4 = 60)
{
    static const juce::String letters ("C D EF G A B");
    const auto letter = letters.indexOfChar (juce::CharacterFunctions::toUpperCase (name[0]));
    if (letter < 0)
        return -1;
    const auto sharp = name[1] == '#' ? 1 : name[1] == 'b' ? -1 : 0;
    return letter + sharp + (name.substring (sharp != 0 ? 2 : 1).getIntValue() + 1) * 12;
}
}

bool writeShiftJis (const juce::String& text, juce::MemoryBlock& out)
{
    static const auto codes = []
    {
        std::unordered_map<juce::juce_wchar, juce::uint16> m;
        for (int lead = 0x81; lead <= 0xfc; ++lead)
            for (int trail = 0x40; trail <= 0xfc; ++trail)
                if (const auto c = shiftJis ((juce::uint8) lead, (juce::uint8) trail); c != 0)
                    m.emplace (c, (juce::uint16) (lead << 8 | trail)); // 같은 글자가 둘이면 앞의 것
        return m;
    }();
    for (auto t = text.getCharPointer(); ! t.isEmpty();)
    {
        const auto c = t.getAndAdvance();
        if (c < 0x80 || (c >= 0xff61 && c <= 0xff9f))
        {
            const auto b = (juce::uint8) (c < 0x80 ? c : c - 0xff61 + 0xa1);
            out.append (&b, 1);
        }
        else if (const auto it = codes.find (c); it != codes.end())
        {
            const juce::uint8 two[] = { (juce::uint8) (it->second >> 8), (juce::uint8) it->second };
            out.append (two, 2);
        }
        else
            return false;
    }
    return true;
}

juce::String readText (const void* data, size_t size)
{
    const auto* d = static_cast<const juce::uint8*> (data);
    if (size >= 3 && d[0] == 0xef && d[1] == 0xbb && d[2] == 0xbf)
        return juce::String::fromUTF8 (reinterpret_cast<const char*> (d + 3), (int) size - 3);
    if (size >= 2 && ((d[0] == 0xff && d[1] == 0xfe) || (d[0] == 0xfe && d[1] == 0xff)))
        return juce::String::createStringFromData (data, (int) size);
    if (isUtf8 (d, size))
        return juce::String::fromUTF8 (reinterpret_cast<const char*> (d), (int) size);
    juce::String out;
    out.preallocateBytes (size * 2);
    for (size_t i = 0; i < size; ++i)
    {
        const auto c = d[i];
        if (c < 0x80)
            out << (juce::juce_wchar) c;
        else if (c >= 0xa1 && c <= 0xdf)
            out << (juce::juce_wchar) (0xff61 + c - 0xa1); // 반각 가타카나
        else if (i + 1 < size)
        {
            const auto w = shiftJis (c, d[++i]);
            out << (w != 0 ? w : (juce::juce_wchar) '?');
        }
    }
    return out;
}

//==============================================================================
std::shared_ptr<Bank> Bank::open (const juce::File& folder, juce::String& error)
{
    std::shared_ptr<Bank> b (new Bank());
    b->folder_ = folder;
    b->formats_.registerBasicFormats();
    for (const auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.ini"))
        if (f.getFileName().equalsIgnoreCase ("oto.ini"))
            b->readOto (f);
    if (b->entries_.empty())
    {
        // oto.ini 가 없는 목소리: 파일 이름이 곧 음절이다
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.wav"))
        {
            Entry e;
            e.alias = f.getFileNameWithoutExtension();
            e.file = f;
            e.fixed = 100;
            e.before = 40;
            e.overlap = 15;
            b->entries_.emplace (plain (e.alias), e);
        }
        if (b->entries_.empty())
        {
            error = juce::String::fromUTF8 ("목소리 라이브러리가 아니에요 (oto.ini 와 WAV 파일이 든 폴더나 zip 이어야 해요)");
            return {};
        }
    }
    b->readPrefixMap (folder.getChildFile ("prefix.map"));
    b->readCharacter();
    return b;
}

void Bank::readOto (const juce::File& oto)
{
    juce::MemoryBlock data;
    if (! oto.loadFileAsData (data))
        return;
    const auto here = oto.getParentDirectory();
    // 대소문자가 다른 이름 · 글자가 깨진 이름도 찾을 수 있게 폴더 안의 이름을 모아 둔다
    std::map<juce::String, juce::File> files;
    for (const auto& f : here.findChildFiles (juce::File::findFiles, false))
        files[f.getFileName().toLowerCase()] = f;
    for (const auto& raw : juce::StringArray::fromLines (readText (data.getData(), data.getSize())))
    {
        // 파일.wav=이름,왼쪽 자르기,늘이지 않는 길이,오른쪽 자르기,박까지,겹침
        const auto file = raw.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto parts = juce::StringArray::fromTokens (raw.fromFirstOccurrenceOf ("=", false, false), ",", {});
        if (file.isEmpty() || parts.size() < 6)
            continue;
        const auto found = files.find (file.toLowerCase());
        if (found == files.end())
            continue;
        Entry e;
        e.alias = parts[0].trim().isNotEmpty() ? parts[0].trim() : found->second.getFileNameWithoutExtension();
        e.file = found->second;
        e.offset = parts[1].getDoubleValue();
        e.fixed = parts[2].getDoubleValue();
        e.cutoff = parts[3].getDoubleValue();
        e.before = parts[4].getDoubleValue();
        e.overlap = parts[5].getDoubleValue();
        entries_.emplace (plain (e.alias), e); // 같은 이름이면 처음 것
    }
}

void Bank::readPrefixMap (const juce::File& map)
{
    juce::MemoryBlock data;
    if (! map.existsAsFile() || ! map.loadFileAsData (data))
        return;
    for (const auto& line : juce::StringArray::fromLines (readText (data.getData(), data.getSize())))
    {
        const auto cells = juce::StringArray::fromTokens (line, "\t", {});
        if (cells.size() >= 3)
            if (const auto n = noteNumber (cells[0].trim()); n >= 0)
                affix_[n] = { cells[1], cells[2] };
    }
}

void Bank::readCharacter()
{
    name_ = folder_.getFileName();
    juce::MemoryBlock data;
    if (const auto f = folder_.getChildFile ("character.txt"); f.loadFileAsData (data))
        for (const auto& line : juce::StringArray::fromLines (readText (data.getData(), data.getSize())))
        {
            const auto separator = line.contains ("=") ? "=" : ":";
            const auto key = line.upToFirstOccurrenceOf (separator, false, false).trim().toLowerCase(), value = line.fromFirstOccurrenceOf (separator, false, false).trim();
            if (value.isEmpty())
                continue;
            if (key == "name") name_ = value;
            else if (key == "author" || key == "voice" || key == "cv") author_ = value;
            else if (key == "image") picture_ = folder_.getChildFile (value.replaceCharacter ('\\', '/'));
        }
    if (! picture_.existsAsFile())
        picture_ = juce::File();
    for (const auto& f : folder_.findChildFiles (juce::File::findFiles, false, juce::String::fromUTF8 ("readme*.txt;*規約*.txt;*利用*.txt;*license*.txt")))
        if (juce::MemoryBlock text; f.loadFileAsData (text)) // 읽은 것은 통의 뒤에 붙는다: character.txt 를 읽은 통을 다시 쓰지 않는다
        {
            note_ = readText (text.getData(), juce::jmin (text.getSize(), (size_t) 16384)).trim();
            break;
        }
}

const Bank::Entry* Bank::lookUp (const juce::String& alias, float pitch) const
{
    const auto key = plain (alias);
    if (! affix_.empty())
    {
        // 음높이마다 따로 녹음한 목소리: 이 음에 맞는 것부터
        const auto it = affix_.find (juce::roundToInt (pitch));
        if (it != affix_.end() && (it->second.first.isNotEmpty() || it->second.second.isNotEmpty()))
            if (const auto e = entries_.find (plain (it->second.first + alias + it->second.second)); e != entries_.end())
                return &e->second;
    }
    const auto e = entries_.find (key);
    return e != entries_.end() ? &e->second : nullptr;
}

/** 앞 소리 → 목소리 라이브러리가 쓰는 로마자 (연속음 "a か" 의 a). 막는 받침 뒤는 새로 시작하는 것과 같다 */
static juce::String romajiOf (const std::string& sound)
{
    if (sound == "N" || sound == "n" || sound == "m" || sound == "ng") return "n";
    if (sound == "A" || sound == "O") return "o";
    if (sound == "U" || sound == "V" || sound == "l") return "u";
    if (sound.empty() || sound == "k" || sound == "t" || sound == "p") return "-";
    return juce::String (sound);
}

const Bank::Entry* Bank::choose (const Syllable& s, const std::string& before, float pitch) const
{
    juce::StringArray names;
    const auto written = juce::String::fromUTF8 (lyrics::encode (s.text).c_str());
    names.add (written);
    if (! s.kana.empty())
        names.addIfNotAlreadyThere (juce::String::fromUTF8 (s.kana.c_str()));
    for (const auto& [kana, roma] : lyrics::kanaTable()) // 로마자로 적힌 목소리
        if (s.kana == kana)
            names.addIfNotAlreadyThere (roma);
    // 앞 모음의 로마자: 연속음은 "a か", 처음은 "- か"
    const auto from = romajiOf (before);
    for (const auto& n : names)
        for (const auto& pattern : { from + " " + n, from + n, n, "- " + n, "* " + n })
            if (const auto* e = lookUp (pattern, pitch))
                return e;
    return nullptr;
}

std::shared_ptr<const Sound> Bank::find (const Syllable& s, const std::string& before, float pitch)
{
    const auto* e = choose (s, before, pitch);
    return e != nullptr ? sound (*e) : nullptr;
}

std::shared_ptr<const Sound> Bank::ending (const std::string& vowel, const std::string& coda, float pitch)
{
    if (vowel.empty())
        return {};
    const auto v = romajiOf (vowel);
    juce::StringArray names;
    if (coda.empty())
        names = { v + " R", v + " -", v + "R", v + "-" }; // 소절의 끝 숨
    else
    {
        names = { v + " " + juce::String (coda), v + juce::String (coda) };
        if (coda == "n" || coda == "m" || coda == "ng") // 일본어 목소리의 받침은 ん 이 가장 가깝다
            names.addArray ({ v + juce::String::fromUTF8 (" ん"), juce::String::fromUTF8 ("ん") });
    }
    for (const auto& n : names)
        if (const auto* e = lookUp (n, pitch))
            return sound (*e);
    return {};
}

//==============================================================================
juce::File Bank::cacheOf (const Entry& e) const
{
    // 자리나 파일이 바뀌면 다른 이름이 된다
    juce::String key;
    key << e.file.getFullPathName() << '|' << e.file.getSize() << '|' << e.file.getLastModificationTime().toMilliseconds() << '|' << e.offset << '|' << e.fixed << '|' << e.cutoff << '|' << e.before << '|' << e.overlap;
    return folder_.getChildFile (".pulse").getChildFile (juce::String::toHexString (key.hashCode64()) + ".v1");
}

std::shared_ptr<const Sound> Bank::sound (const Entry& e)
{
    if (const auto it = ready_.find (&e); it != ready_.end())
        return it->second;

    constexpr int version = 0x31535650; // "PVS1"
    constexpr int values = cepstrumSize + breathBands + 1;
    const auto kept = cacheOf (e);
    std::shared_ptr<Sound> s;
    if (juce::FileInputStream in (kept); in.openedOk() && in.readInt() == version)
    {
        s = std::make_shared<Sound>();
        s->before = in.readFloat();
        s->overlap = in.readFloat();
        s->fixed = in.readFloat();
        s->loudness = in.readFloat();
        const auto frames = in.readInt();
        std::vector<juce::int16> row ((size_t) values);
        if (frames > 0 && frames < 20000 && in.getNumBytesRemaining() == (juce::int64) frames * values * 2)
            for (int i = 0; i < frames; ++i)
            {
                in.read (row.data(), values * 2);
                Frame f;
                for (size_t k = 0; k < cepstrumSize; ++k) f.shape[k] = (float) row[k] / 2048.0f;
                for (size_t k = 0; k < breathBands; ++k) f.breath[k] = (float) row[cepstrumSize + k] / 32767.0f;
                f.pitch = (float) row[(size_t) values - 1] / 20.0f;
                s->frames.push_back (f);
            }
        if (s->frames.empty())
            s.reset();
    }
    if (s == nullptr)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats_.createReaderFor (e.file));
        if (reader == nullptr || reader->lengthInSamples < 64)
        {
            ready_[&e] = nullptr;
            return {};
        }
        const auto count = (int) juce::jmin (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
        juce::AudioBuffer<float> audio (1, count);
        reader->read (&audio, 0, count, 0, true, false);
        const auto total = count / reader->sampleRate;
        Cut c;
        c.from = e.offset * 0.001;
        c.length = e.cutoff < 0 ? -e.cutoff * 0.001 : total - c.from - e.cutoff * 0.001; // 음수면 왼쪽 자르기에서부터의 길이
        c.fixed = e.fixed * 0.001;
        c.before = e.before * 0.001;
        c.overlap = e.overlap * 0.001;
        s = analyse (audio.getReadPointer (0), count, reader->sampleRate, c);
        ++analysed;
        if (s != nullptr)
        {
            juce::MemoryOutputStream out;
            out.writeInt (version);
            out.writeFloat (s->before);
            out.writeFloat (s->overlap);
            out.writeFloat (s->fixed);
            out.writeFloat (s->loudness);
            out.writeInt ((int) s->frames.size());
            for (const auto& f : s->frames)
            {
                for (const auto v : f.shape) out.writeShort ((short) juce::jlimit (-32767, 32767, juce::roundToInt (v * 2048.0f)));
                for (const auto v : f.breath) out.writeShort ((short) juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * 32767.0f));
                out.writeShort ((short) juce::roundToInt (f.pitch * 20.0f));
            }
            kept.getParentDirectory().createDirectory();
            kept.replaceWithData (out.getData(), out.getDataSize());
        }
    }
    if (s != nullptr)
        s->name = e.alias.toStdString();
    ready_[&e] = s;
    return s;
}

//==============================================================================
juce::File unpackVoice (const juce::File& archive, const juce::File& into, juce::String& error)
{
    // 이름은 직접 읽는다: 일본어 윈도에서 만든 묶음은 이름이 Shift_JIS 라 그대로 풀면 깨진다
    juce::StringArray names;
    {
        juce::FileInputStream in (archive);
        juce::MemoryBlock tail;
        const auto size = in.openedOk() ? in.getTotalLength() : 0;
        const auto from = juce::jmax ((juce::int64) 0, size - 66000);
        in.setPosition (from);
        in.readIntoMemoryBlock (tail);
        const auto* t = static_cast<const juce::uint8*> (tail.getData());
        for (auto i = (int) tail.getSize() - 22; i >= 0; --i)
            if (juce::ByteOrder::littleEndianInt (t + i) == 0x06054b50)
            {
                const auto count = juce::ByteOrder::littleEndianShort (t + i + 10);
                in.setPosition (juce::ByteOrder::littleEndianInt (t + i + 16));
                for (int k = 0; k < count; ++k)
                {
                    juce::uint8 h[46];
                    if (in.read (h, 46) != 46 || juce::ByteOrder::littleEndianInt (h) != 0x02014b50)
                        break;
                    const auto nameLength = juce::ByteOrder::littleEndianShort (h + 28);
                    juce::MemoryBlock name;
                    in.readIntoMemoryBlock (name, nameLength);
                    names.add (readText (name.getData(), name.getSize()).replaceCharacter ('\\', '/'));
                    in.skipNextBytes (juce::ByteOrder::littleEndianShort (h + 30) + juce::ByteOrder::littleEndianShort (h + 32));
                }
                break;
            }
    }
    juce::ZipFile zip (archive);
    if (zip.getNumEntries() == 0 || names.size() != zip.getNumEntries())
    {
        error = juce::String::fromUTF8 ("압축 파일을 읽지 못했어요");
        return {};
    }
    auto hasVoice = false;
    juce::int64 total = 0;
    for (int i = 0; i < names.size(); ++i)
    {
        hasVoice = hasVoice || names[i].endsWithIgnoreCase (".wav");
        total += zip.getEntry (i)->uncompressedSize;
    }
    if (! hasVoice)
    {
        error = juce::String::fromUTF8 ("이 압축 파일에는 목소리(WAV)가 없어요");
        return {};
    }
    if (total > (juce::int64) 4 << 30)
    {
        error = juce::String::fromUTF8 ("압축을 푼 크기가 4 GB 를 넘어요");
        return {};
    }
    const auto target = into.getNonexistentChildFile (juce::File::createLegalFileName (archive.getFileNameWithoutExtension()), "", false);
    for (int i = 0; i < names.size(); ++i)
    {
        if (names[i].endsWithChar ('/') || names[i].contains ("__MACOSX"))
            continue;
        const auto file = target.getChildFile (names[i]);
        if (! file.isAChildOf (target)) // "../" 로 밖에 쓰려는 묶음
            continue;
        file.getParentDirectory().createDirectory();
        if (std::unique_ptr<juce::InputStream> in { zip.createStreamForEntry (i) })
        {
            juce::FileOutputStream out (file);
            if (out.openedOk())
                out.writeFromInputStream (*in, -1);
        }
    }
    return target;
}

juce::Array<juce::File> findVoices (const juce::File& root)
{
    juce::Array<juce::File> out;
    const std::function<void (const juce::File&, int)> look = [&] (const juce::File& f, int depth)
    {
        // 목소리 하나의 가장 위 폴더: 안내 글이나 oto.ini 가 처음 나오는 곳 (음높이마다 나눈 폴더는 그 아래에 있다)
        const auto voice = f.getChildFile ("character.txt").existsAsFile() || f.getChildFile ("oto.ini").existsAsFile() || f.getChildFile ("prefix.map").existsAsFile()
                           || f.getNumberOfChildFiles (juce::File::findFiles, "*.wav") > 20;
        if (voice)
        {
            out.add (f);
            return;
        }
        if (depth < 4)
            for (const auto& d : f.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false))
                look (d, depth + 1);
    };
    for (const auto& d : root.findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false))
        look (d, 0);
    return out;
}
} // namespace pd::voice
