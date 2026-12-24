#include "ApkDelta.h"
#include <juce_cryptography/juce_cryptography.h>
#include <map>

namespace pd::updater
{

bool Delta::isValid (juce::int64 apkSize) const
{
    juce::int64 end = 0;
    for (const auto& p : parts)
    {
        if (p.at < end || p.size <= 0)
            return false;
        end = p.at + p.size;
    }
    return url.startsWith ("https://") && size > 0 && ! parts.empty() && end <= apkSize;
}

std::vector<juce::int64> locateParts (const Delta& delta, const juce::File& apk)
{
    juce::FileInputStream in (apk);
    const auto length = in.openedOk() ? in.getTotalLength() : 0;
    if (length < 22)
        return {};

    // zip 끝의 목차 자리
    const auto tail = (int) juce::jmin ((juce::int64) 65557, length);
    juce::HeapBlock<char> end ((size_t) tail);
    in.setPosition (length - tail);
    if (in.read (end, tail) != tail)
        return {};
    int eocd = -1;
    for (int i = tail - 22; i >= 0 && eocd < 0; --i)
        if (juce::ByteOrder::littleEndianInt (end + i) == 0x06054b50)
            eocd = i;
    if (eocd < 0)
        return {};
    const auto entries = (int) juce::ByteOrder::littleEndianShort (end + eocd + 10);
    const auto bytes = (juce::int64) juce::ByteOrder::littleEndianInt (end + eocd + 12);
    const auto start = (juce::int64) juce::ByteOrder::littleEndianInt (end + eocd + 16);
    if (start + bytes > length || bytes > (64 << 20))
        return {};
    juce::MemoryBlock directory ((size_t) bytes);
    in.setPosition (start);
    if (in.read (directory.getData(), (int) bytes) != (int) bytes)
        return {};

    std::map<std::pair<juce::uint32, juce::int64>, juce::int64> files; // (crc, 압축한 크기) → 파일 머리의 자리
    const auto* d = static_cast<const char*> (directory.getData());
    for (juce::int64 at = 0, i = 0; i < entries && at + 46 <= bytes; ++i)
    {
        if (juce::ByteOrder::littleEndianInt (d + at) != 0x02014b50)
            return {};
        files[{ juce::ByteOrder::littleEndianInt (d + at + 16), (juce::int64) juce::ByteOrder::littleEndianInt (d + at + 20) }]
            = (juce::int64) juce::ByteOrder::littleEndianInt (d + at + 42);
        at += 46 + juce::ByteOrder::littleEndianShort (d + at + 28) + juce::ByteOrder::littleEndianShort (d + at + 30) + juce::ByteOrder::littleEndianShort (d + at + 32);
    }

    std::vector<juce::int64> where;
    for (const auto& p : delta.parts)
    {
        const auto found = files.find ({ p.crc, p.size });
        if (found == files.end())
            return {};
        char head[30] = {};
        in.setPosition (found->second);
        if (in.read (head, 30) != 30 || juce::ByteOrder::littleEndianInt (head) != 0x04034b50)
            return {};
        const auto data = found->second + 30 + juce::ByteOrder::littleEndianShort (head + 26) + juce::ByteOrder::littleEndianShort (head + 28);
        if (data + p.size > length)
            return {};
        where.push_back (data);
    }
    return where;
}

bool assemble (const Delta& delta, const std::vector<juce::int64>& where, const juce::File& installedApk, juce::InputStream& changed,
               const juce::File& dest, juce::int64 apkSize, const std::function<void (float)>& progress,
               const std::function<bool()>& shouldStop, juce::String& error)
{
    const auto fail = [&] (const char* why)
    {
        error = juce::String::fromUTF8 (why);
        return false;
    };
    if (where.size() != delta.parts.size() || ! delta.isValid (apkSize))
        return fail ("업데이트 정보가 맞지 않아요");
    juce::FileInputStream old (installedApk);
    dest.deleteFile();
    juce::FileOutputStream out (dest, 1 << 18);
    if (! old.openedOk() || ! out.openedOk())
        return fail ("저장할 곳을 열지 못했어요");
    juce::GZIPDecompressorInputStream fresh (&changed, false, juce::GZIPDecompressorInputStream::gzipFormat);
    juce::HeapBlock<char> buffer (1 << 18);

    const auto copy = [&] (juce::InputStream& from, juce::int64 n)
    {
        while (n > 0)
        {
            if (shouldStop && shouldStop())
                return fail ("멈췄어요");
            const auto got = from.read (buffer, (int) juce::jmin ((juce::int64) (1 << 18), n));
            if (got <= 0)
                return fail ("다 받지 못했어요");
            if (! out.write (buffer, (size_t) got))
                return fail ("저장 공간이 모자라요");
            n -= got;
            if (progress)
                progress ((float) juce::jlimit (0.0, 1.0, (double) changed.getPosition() / (double) delta.size));
        }
        return true;
    };

    juce::int64 at = 0;
    for (size_t i = 0; i < delta.parts.size(); ++i)
    {
        const auto& p = delta.parts[i];
        if (! copy (fresh, p.at - at) || ! old.setPosition (where[i]) || ! copy (old, p.size))
            return false;
        at = p.at + p.size;
    }
    if (! copy (fresh, apkSize - at))
        return false;
    out.flush();
    return out.getStatus().wasOk() || fail ("저장 공간이 모자라요");
}

juce::String sha256Of (const juce::File& f)
{
    juce::FileInputStream in (f);
    return in.openedOk() ? juce::SHA256 (in).toHexString() : juce::String();
}

} // namespace pd::updater
