#pragma once

#include <juce_core/juce_core.h>

/** 플러그인 바이너리가 어느 OS·CPU용인지 머리(header)만 읽어 알아낸다.
    안드로이드 arm64 기기에서 어떤 길로 돌려야 하는지 정하는 데 쓴다:

    | 바이너리            | 길 (런타임)                                   | 속도          |
    |---------------------|-----------------------------------------------|---------------|
    | Windows ARM64       | Wine (arm64 빌드)                             | 거의 그대로   |
    | Windows ARM64EC/X   | Wine arm64 + x64 부분은 에뮬레이터 (Hangover) | 섞임          |
    | Windows x64         | Wine + Box64 (또는 FEX, WoW64)                | 에뮬레이션    |
    | Windows x86 (32비트)| Wine WoW64 + Box32/FEX                        | 에뮬레이션    |
    | Linux aarch64       | glibc 실행기로 별도 프로세스 (에뮬레이션 없음)| 그대로        |
    | Linux x86_64        | Box64로 별도 프로세스                         | 에뮬레이션    |
    | macOS (Mach-O)      | 지원 안 함                                    | -             |

    순수 함수라 기기 없이 시험한다. */
namespace pd::bridge
{

enum class Arch { unknown, windowsX64, windowsArm64, windowsArm64ec, windowsX86, linuxArm64, linuxX64, linuxOther, macos };

inline juce::String archKey (Arch a)
{
    switch (a)
    {
        case Arch::windowsX64:     return "windows-x64";
        case Arch::windowsArm64:   return "windows-arm64";
        case Arch::windowsArm64ec: return "windows-arm64ec";
        case Arch::windowsX86:     return "windows-x86";
        case Arch::linuxArm64:     return "linux-arm64";
        case Arch::linuxX64:       return "linux-x64";
        case Arch::linuxOther:     return "linux-other";
        case Arch::macos:          return "macos";
        case Arch::unknown:        break;
    }
    return "unknown";
}

inline juce::String archLabel (Arch a)
{
    switch (a)
    {
        case Arch::windowsX64:     return "Windows x64";
        case Arch::windowsArm64:   return "Windows ARM64";
        case Arch::windowsArm64ec: return "Windows ARM64EC";
        case Arch::windowsX86:     return juce::String::fromUTF8 ("Windows 32비트");
        case Arch::linuxArm64:     return "Linux ARM64";
        case Arch::linuxX64:       return "Linux x64";
        case Arch::linuxOther:     return "Linux";
        case Arch::macos:          return "macOS";
        case Arch::unknown:        break;
    }
    return juce::String::fromUTF8 ("알 수 없음");
}

/** 이 기기(안드로이드 arm64)에서 돌리는 길 설명. */
inline juce::String archRoute (Arch a)
{
    switch (a)
    {
        case Arch::windowsArm64:   return juce::String::fromUTF8 ("Wine (ARM64, 에뮬레이션 없음)");
        case Arch::windowsArm64ec: return juce::String::fromUTF8 ("Wine ARM64 + x64 에뮬레이터");
        case Arch::windowsX64:     return juce::String::fromUTF8 ("Wine + Box64 (x64 에뮬레이션)");
        case Arch::windowsX86:     return juce::String::fromUTF8 ("Wine WoW64 + 32비트 에뮬레이션");
        case Arch::linuxArm64:     return juce::String::fromUTF8 ("glibc 실행기 (에뮬레이션 없음)");
        case Arch::linuxX64:       return juce::String::fromUTF8 ("Box64 (x64 에뮬레이션)");
        case Arch::linuxOther:     return juce::String::fromUTF8 ("지원 안 함 (32비트 Linux)");
        case Arch::macos:          return juce::String::fromUTF8 ("지원 안 함 (macOS 전용)");
        case Arch::unknown:        break;
    }
    return juce::String::fromUTF8 ("확인 못 함");
}

/** 바이너리 첫 부분으로 판단한다. */
inline Arch archOfBytes (const void* data, size_t size)
{
    const auto* b = static_cast<const juce::uint8*> (data);
    const auto u16 = [&] (size_t at) { return at + 2 <= size ? (int) (b[at] | (b[at + 1] << 8)) : -1; };
    const auto u32 = [&] (size_t at) { return at + 4 <= size ? (juce::uint32) (b[at] | (b[at + 1] << 8) | (b[at + 2] << 16) | ((juce::uint32) b[at + 3] << 24)) : 0u; };

    if (size >= 64 && b[0] == 'M' && b[1] == 'Z')
    {
        const auto pe = (size_t) u32 (0x3c);
        if (pe + 6 > size || b[pe] != 'P' || b[pe + 1] != 'E' || b[pe + 2] != 0 || b[pe + 3] != 0)
            return Arch::unknown;
        switch (u16 (pe + 4))
        {
            case 0x8664: return Arch::windowsX64;
            case 0xAA64: return Arch::windowsArm64; // ARM64 · ARM64X
            case 0xA641: return Arch::windowsArm64ec;
            case 0x014C: return Arch::windowsX86;
            default:     return Arch::unknown;
        }
    }

    if (size >= 20 && b[0] == 0x7f && b[1] == 'E' && b[2] == 'L' && b[3] == 'F')
    {
        switch (u16 (18))
        {
            case 0xB7: return Arch::linuxArm64;
            case 0x3E: return Arch::linuxX64;
            default:   return Arch::linuxOther;
        }
    }

    const auto magic = u32 (0);
    if (magic == 0xfeedfacf || magic == 0xcffaedfe || magic == 0xbebafeca || magic == 0xcafebabe)
        return Arch::macos;

    return Arch::unknown;
}

inline Arch archOfFile (const juce::File& f)
{
    juce::FileInputStream in (f);
    if (! in.openedOk())
        return Arch::unknown;
    juce::HeapBlock<char> head (4096, true);
    const auto n = in.read (head, 4096);
    if (n <= 0)
        return Arch::unknown;

    // PE 머리가 4KB 너머에 있으면 그 자리를 다시 읽는다
    auto arch = archOfBytes (head, (size_t) n);
    if (arch == Arch::unknown && n >= 64 && head[0] == 'M' && head[1] == 'Z')
    {
        const auto pe = (juce::int64) (juce::uint8) head[0x3c] | ((juce::int64) (juce::uint8) head[0x3d] << 8)
                        | ((juce::int64) (juce::uint8) head[0x3e] << 16) | ((juce::int64) (juce::uint8) head[0x3f] << 24);
        if (pe > 0 && pe < f.getSize() && in.setPosition (pe))
        {
            juce::MemoryBlock fake (64 + 8, true);
            auto* d = static_cast<juce::uint8*> (fake.getData());
            d[0] = 'M'; d[1] = 'Z'; d[0x3c] = 64;
            if (in.read (d + 64, 8) == 8)
                arch = archOfBytes (d, fake.getSize());
        }
    }
    return arch;
}

/** 플러그인 (단일 파일 .dll/.so/.vst3 또는 VST3 묶음 폴더). 묶음이면 안의 바이너리들을 보고 이 기기에 가장 좋은 것을 고른다
    (ARM64 > ARM64EC > x64 > x86). 찾은 것 전부도 돌려준다. */
inline Arch archOfPlugin (const juce::File& plugin, juce::Array<Arch>* found = nullptr)
{
    if (! plugin.isDirectory())
    {
        const auto a = archOfFile (plugin);
        if (found != nullptr)
            found->add (a);
        return a;
    }

    juce::Array<Arch> all;
    for (auto& dir : plugin.getChildFile ("Contents").findChildFiles (juce::File::findDirectories, false))
        for (auto& bin : dir.findChildFiles (juce::File::findFiles, false))
            if (bin.hasFileExtension (".vst3;.so;.dll") || bin.getFileExtension().isEmpty())
                all.addIfNotAlreadyThere (archOfFile (bin));
    if (found != nullptr)
        *found = all;
    for (auto pref : { Arch::linuxArm64, Arch::windowsArm64, Arch::windowsArm64ec, Arch::windowsX64, Arch::linuxX64, Arch::windowsX86, Arch::macos })
        if (all.contains (pref))
            return pref;
    return Arch::unknown;
}

} // namespace pd::bridge
