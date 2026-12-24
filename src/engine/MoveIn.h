#pragma once

#include "AppFolders.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

/** 예전 Pulse(공개판, com.pocketdaw.app)에 있는 곡 · 소리 · 프리셋 · 목소리를 이 앱으로 가져온다.

    안드로이드의 앱은 서로의 폴더를 볼 수 없다. 예전 앱의 서비스(HostService.java)가 목록과 파일을 건네준다: 같은 열쇠로 서명한
    앱에게만. 예전 앱의 것은 그대로 두고 베낀다. 여러 번 해도 된다: 이미 가져온 것은 건너뛰고, 그새 바뀐 것만 다시 가져온다.

    기기 없이도 시험할 수 있게, 목록을 받고 파일을 베끼는 일은 밖에서 넣어 준다 (안드로이드: bridge/AddOn.h). */
namespace pd::movein
{

struct Source
{
    std::function<bool (juce::StringArray& lines)> list;                          // "Projects/노래.tracktionedit \t 크기 \t 바꾼 때(ms)"
    std::function<bool (const juce::String& path, const juce::File& to)> copy;
};

struct Item
{
    juce::String path; // PocketDAW 폴더 아래의 자리
    juce::int64 size = 0, changed = 0;
    bool isSong() const { return path.startsWith ("Projects/") && path.endsWithIgnoreCase (".tracktionedit") && ! path.fromFirstOccurrenceOf ("/", false, false).containsChar ('/'); }
};

/** 아직 가져오지 않은 것 */
struct Offer
{
    std::vector<Item> items;
    int songs = 0;
    juce::int64 bytes = 0;
};

struct Result
{
    int songs = 0, files = 0, failed = 0;
    juce::String error; // 비어 있지 않으면 끝까지 하지 못했다
};

namespace detail
{
    /** 가져온 것의 기록: 자리 → 크기와 바꾼 때 (같은 것을 다시 가져오지 않게) */
    inline juce::File recordFile (const juce::File& root) { return root.getChildFile (".moved-in.txt"); }

    inline std::map<juce::String, juce::String> readRecord (const juce::File& root)
    {
        std::map<juce::String, juce::String> m;
        for (const auto& line : juce::StringArray::fromLines (recordFile (root).loadFileAsString()))
            if (line.containsChar ('\t'))
                m[line.upToFirstOccurrenceOf ("\t", false, false)] = line.fromFirstOccurrenceOf ("\t", false, false);
        return m;
    }
    inline juce::String stamp (const Item& i) { return juce::String (i.size) + "\t" + juce::String (i.changed); }

    /** 믿을 수 있는 자리인지: 정해진 폴더 아래이고 위로 거슬러 가지 않는다 */
    inline bool safe (const juce::String& path)
    {
        const auto parts = juce::StringArray::fromTokens (path, "/", {});
        static const juce::StringArray folders { "Projects", "Samples", "Presets", "Voices", "Recordings" };
        return parts.size() >= 2 && folders.contains (parts[0]) && ! parts.contains ("..") && ! parts.contains (".") && ! parts.contains ("") && ! path.containsChar ('\\');
    }

    /** 곡 파일 속의 옛 앱 자리를 이 앱의 자리로: "/data/user/0/com.pocketdaw.app/…" · "/data/data/com.pocketdaw.app/…" → 이 앱의 폴더
        (사용자가 여럿인 기기에서는 0 이 아니다) */
    inline std::string withNewPlaces (const std::string& text, const juce::File& dataFolder)
    {
        const std::string app = "/com.pocketdaw.app/", now = dataFolder.getFullPathName().toStdString() + "/";
        std::string out;
        size_t from = 0;
        for (size_t hit; (hit = text.find (app, from)) != std::string::npos;)
        {
            auto start = text.rfind ("/data/", hit);
            if (start != std::string::npos && start >= 5 && text.compare (start - 5, 5, "/data") == 0) // "/data/data/…" 의 두 번째에 멈췄다
                start -= 5;
            const auto place = start != std::string::npos && start >= from && hit - start <= 16; // 그 사이는 "/user/0" · "/data" 뿐이다
            out.append (text, from, (place ? start : hit + app.size()) - from);
            if (place)
                out += now;
            from = hit + app.size();
        }
        return out.append (text, from, std::string::npos);
    }
}

/** 무엇을 가져올 수 있는지 (뒤 스레드에서). 목록을 못 받으면 빈 것 */
inline Offer look (const Source& source, const juce::File& root)
{
    Offer o;
    juce::StringArray lines;
    if (! source.list || ! source.list (lines))
        return o;
    const auto had = detail::readRecord (root);
    for (const auto& line : lines)
    {
        const auto parts = juce::StringArray::fromTokens (line, "\t", {});
        Item i { parts[0], parts[1].getLargeIntValue(), parts[2].getLargeIntValue() };
        if (parts.size() < 3 || ! detail::safe (i.path))
            continue;
        const auto known = had.find (i.path);
        if (known != had.end() && known->second == detail::stamp (i))
            continue;
        o.songs += i.isSong() ? 1 : 0;
        o.bytes += i.size;
        o.items.push_back (std::move (i));
    }
    // 소리를 먼저, 곡을 나중에: 도중에 멈춰도 목록에 뜬 곡은 온전하다
    std::stable_partition (o.items.begin(), o.items.end(), [] (const Item& i) { return ! i.isSong(); });
    return o;
}

/** 가져온다 (뒤 스레드에서). 같은 이름의 다른 곡이 이미 있으면 '(예전)' 을 붙인다. */
inline Result bring (const Source& source, const Offer& offer, const juce::File& root,
                     const std::function<void (float)>& progress = {}, const std::function<bool()>& shouldStop = {})
{
    using juce::String;
    Result r;
    if (const auto room = root.getBytesFreeOnVolume(); room > 0 && offer.bytes + 200'000'000 > room)
    {
        r.error = String::fromUTF8 ("저장 공간이 모자라요. ") + juce::File::descriptionOfSizeInBytes (offer.bytes) + String::fromUTF8 (" 가 필요해요");
        return r;
    }
    auto record = detail::readRecord (root);
    const auto saveRecord = [&]
    {
        juce::MemoryOutputStream out;
        for (const auto& [path, stamp] : record)
            out << path << "\t" << stamp << "\n";
        detail::recordFile (root).replaceWithData (out.getData(), out.getDataSize());
    };
    const auto temp = root.getChildFile (".moving-in.part");
    juce::int64 done = 0;
    int sinceSaved = 0;
    for (const auto& item : offer.items)
    {
        if (shouldStop && shouldStop())
        {
            r.error = String::fromUTF8 ("멈췄어요");
            break;
        }
        auto to = root.getChildFile (item.path);
        const auto broughtBefore = record.count (item.path) > 0;
        if (item.isSong() && to.existsAsFile() && ! broughtBefore)
        {
            // 이 앱에서 만든 같은 이름의 곡: 덮어쓰지 않는다
            const auto name = to.getFileNameWithoutExtension() + String::fromUTF8 (" (예전)");
            for (int n = 1; to.existsAsFile(); ++n)
                to = to.getSiblingFile (n == 1 ? name + to.getFileExtension() : name + " " + String (n) + to.getFileExtension());
        }
        const auto same = ! item.isSong() && to.existsAsFile() && to.getSize() == item.size;
        auto ok = same;
        if (! same)
        {
            to.getParentDirectory().createDirectory();
            temp.deleteFile();
            ok = source.copy && source.copy (item.path, temp) && temp.getSize() == item.size;
            if (ok && item.isSong())
            {
                juce::MemoryBlock data;
                temp.loadFileAsData (data);
                const std::string text ((const char*) data.getData(), data.getSize());
                if (const auto moved = detail::withNewPlaces (text, root.getParentDirectory()); moved != text)
                    ok = temp.replaceWithData (moved.data(), moved.size());
            }
            ok = ok && temp.replaceFileIn (to);
            if (ok && item.changed > 0)
                to.setLastModificationTime (juce::Time (item.changed)); // 최근에 만진 차례 그대로 보이게
        }
        if (ok)
        {
            record[item.path] = detail::stamp (item);
            ++r.files;
            r.songs += item.isSong() ? 1 : 0;
            if (++sinceSaved >= 50 || item.isSong())
            {
                saveRecord();
                sinceSaved = 0;
            }
        }
        else
            ++r.failed;
        done += item.size;
        if (progress)
            progress (offer.bytes > 0 ? (float) ((double) done / (double) offer.bytes) : 1.0f);
    }
    temp.deleteFile();
    saveRecord();
    if (r.error.isEmpty() && r.failed > 0)
        r.error = String::fromUTF8 ("가져오지 못한 파일이 ") + String (r.failed) + String::fromUTF8 ("개 있어요");
    return r;
}

} // namespace pd::movein
