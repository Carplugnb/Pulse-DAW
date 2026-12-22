#pragma once

#include <juce_core/juce_core.h>
#include <map>
#include "Bridge.h"

namespace pd
{

/** Windows 플러그인 설치 프로그램(.exe·.msi)에서 플러그인을 꺼낸다.

    1) 실행하지 않고 풀 수 있으면 푼다: zip, zip이 붙은 자기 압축 .exe.
    2) 아니면 Windows 런타임(Wine) 안에서 설치 프로그램을 조용히 돌린다 (창 없이). 종류마다 조용히 설치하는
       인자가 다르므로 머리를 읽어 종류를 알아낸다: Inno Setup, NSIS, MSI, InstallShield, WiX Burn, 7-Zip SFX.
    3) 설치 앞뒤로 Wine의 C: 드라이브를 훑어 새로 생기거나 바뀐 플러그인(.vst3, VSTPluginMain을 내보내는 .dll)을
       찾는다 (LV2 .lv2 묶음도). 찾은 위치는 기억해 두고 브라우저가 검사한다 (플러그인은 설치된 자리에서 그대로 연다:
       옆에 둔 자료 파일·레지스트리를 그대로 쓰게).

    iLok·Native Access처럼 계정 로그인이나 인터넷 인증이 필요한 설치 프로그램은 여기서 끝까지 갈 수 없다. */
namespace installer
{
    enum class Kind { notInstaller, zip, zipSfx, innoSetup, nsis, msi, installShield, wixBurn, sevenZipSfx, otherExe };

    inline juce::String kindName (Kind k)
    {
        switch (k)
        {
            case Kind::zip:           return "zip";
            case Kind::zipSfx:        return "zip SFX";
            case Kind::innoSetup:     return "Inno Setup";
            case Kind::nsis:          return "NSIS";
            case Kind::msi:           return "MSI";
            case Kind::installShield: return "InstallShield";
            case Kind::wixBurn:       return "WiX Burn";
            case Kind::sevenZipSfx:   return "7-Zip SFX";
            case Kind::otherExe:      return juce::String::fromUTF8 ("알 수 없는 설치 프로그램");
            case Kind::notInstaller:  break;
        }
        return juce::String::fromUTF8 ("설치 프로그램 아님");
    }

    /** 실행하지 않고 풀 수 있는 종류 */
    inline bool extractable (Kind k) { return k == Kind::zip || k == Kind::zipSfx; }

    namespace detail
    {
        inline bool contains (const juce::MemoryBlock& data, const void* needle, size_t size)
        {
            const auto* d = static_cast<const char*> (data.getData());
            const auto* n = static_cast<const char*> (needle);
            if (size == 0 || data.getSize() < size)
                return false;
            return std::search (d, d + data.getSize(), n, n + size) != d + data.getSize();
        }

        inline bool contains (const juce::MemoryBlock& data, const char* text) { return contains (data, text, std::strlen (text)); }

        /** 앞 8MB와 끝 1MB (작으면 전부) */
        inline juce::MemoryBlock readEnds (const juce::File& f)
        {
            juce::MemoryBlock out;
            juce::FileInputStream in (f);
            if (! in.openedOk())
                return out;
            const auto total = in.getTotalLength();
            constexpr juce::int64 head = 8 << 20, tail = 1 << 20;
            if (total <= head + tail)
            {
                in.readIntoMemoryBlock (out);
                return out;
            }
            in.readIntoMemoryBlock (out, (ssize_t) head);
            in.setPosition (total - tail);
            juce::MemoryBlock end;
            in.readIntoMemoryBlock (end, (ssize_t) tail);
            out.append (end.getData(), end.getSize());
            return out;
        }

        /** zip 끝 목록(End Of Central Directory)을 찾아 zip이 파일 어디서 시작하는지. 없으면 -1. */
        inline juce::int64 zipStart (const juce::File& f)
        {
            juce::FileInputStream in (f);
            if (! in.openedOk())
                return -1;
            const auto total = in.getTotalLength();
            const auto window = std::min<juce::int64> (total, (juce::int64) (65536 + 22));
            in.setPosition (total - window);
            juce::MemoryBlock b;
            in.readIntoMemoryBlock (b, (ssize_t) window);
            const auto* d = static_cast<const juce::uint8*> (b.getData());
            for (auto i = (juce::int64) b.getSize() - 22; i >= 0; --i)
            {
                if (d[i] == 'P' && d[i + 1] == 'K' && d[i + 2] == 5 && d[i + 3] == 6)
                {
                    const auto cdSize = (juce::int64) juce::ByteOrder::littleEndianInt (d + i + 12);
                    const auto cdOffset = (juce::int64) juce::ByteOrder::littleEndianInt (d + i + 16);
                    const auto eocdPos = total - window + i;
                    // 앞에 붙은 것(설치 프로그램 실행 부분)만큼 오프셋이 밀린다
                    const auto start = eocdPos - cdSize - cdOffset;
                    return start >= 0 ? start : 0;
                }
            }
            return -1;
        }
    }

    /** 파일 머리를 읽어 설치 프로그램 종류를 알아낸다. */
    inline Kind detect (const juce::File& f)
    {
        if (! f.existsAsFile())
            return Kind::notInstaller;
        const auto data = detail::readEnds (f);
        if (data.getSize() < 8)
            return Kind::notInstaller;
        const auto* d = static_cast<const juce::uint8*> (data.getData());

        static const juce::uint8 ole[] = { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 };
        if (std::memcmp (d, ole, sizeof (ole)) == 0)
            return f.hasFileExtension ("msi") || detail::contains (data, "Windows Installer") ? Kind::msi : Kind::notInstaller;

        if (d[0] == 'P' && d[1] == 'K' && d[2] == 3 && d[3] == 4)
            return Kind::zip;

        if (! (d[0] == 'M' && d[1] == 'Z'))
            return Kind::notInstaller;

        // 실행 파일: 설치 프로그램마다 남기는 표시
        if (detail::contains (data, ".wixburn"))
            return Kind::wixBurn;
        if (detail::contains (data, "Inno Setup Setup Data") || detail::contains (data, "rDlPtS"))
            return Kind::innoSetup;
        if (detail::contains (data, "NullsoftInst"))
            return Kind::nsis;
        if (detail::contains (data, "InstallShield"))
            return Kind::installShield;
        static const juce::uint8 sevenZip[] = { '7', 'z', 0xBC, 0xAF, 0x27, 0x1C };
        if (detail::contains (data, sevenZip, sizeof (sevenZip)))
            return Kind::sevenZipSfx;
        // 끝에 zip 목록이 있는 실행 파일 = zip 자기 압축 (오프셋을 고친 것은 시작이 0, 안 고친 것은 실행 부분 길이)
        if (detail::zipStart (f) >= 0)
            return Kind::zipSfx;
        return Kind::otherExe;
    }

    /** zip이나 zip이 붙은 .exe를 푼다. */
    inline juce::Result extractZip (const juce::File& f, const juce::File& dest)
    {
        const auto start = detail::zipStart (f);
        if (start < 0)
            return juce::Result::fail (juce::String::fromUTF8 ("압축을 찾지 못했어요"));
        auto in = std::make_unique<juce::FileInputStream> (f);
        if (! in->openedOk())
            return juce::Result::fail (juce::String::fromUTF8 ("파일을 열 수 없어요"));
        const auto length = in->getTotalLength() - start;
        juce::ZipFile zip (new juce::SubregionStream (in.release(), start, length, true), true);
        if (zip.getNumEntries() == 0)
            return juce::Result::fail (juce::String::fromUTF8 ("압축 안이 비었어요"));
        dest.createDirectory();
        return zip.uncompressTo (dest, true);
    }

    /** 플러그인 .dll(VST2)인지: VST2 진입점 이름을 내보낸다. */
    inline bool looksLikeVst2Dll (const juce::File& f)
    {
        if (! f.hasFileExtension ("dll") || ! f.existsAsFile())
            return false;
        juce::FileInputStream in (f);
        if (! in.openedOk())
            return false;
        // 수백 MB짜리도 있으니 겹치게 조금씩 읽는다
        static constexpr char needle[] = "VSTPluginMain";
        constexpr int chunk = 1 << 20, overlap = (int) sizeof (needle);
        juce::HeapBlock<char> buf (chunk + overlap);
        int carry = 0;
        while (! in.isExhausted())
        {
            const auto n = in.read (buf.get() + carry, chunk);
            if (n <= 0)
                break;
            const auto end = buf.get() + carry + n;
            if (std::search (buf.get(), end, needle, needle + sizeof (needle) - 1) != end)
                return true;
            carry = juce::jmin (overlap, carry + n);
            std::memmove (buf.get(), end - carry, (size_t) carry);
        }
        return false;
    }

    /** 이 폴더 아래의 플러그인: .vst3 (파일·묶음, 묶음 안은 다시 세지 않음)와 VST2 .dll. Windows 시스템 폴더는 뺀다. */
    /** 진짜 플러그인 묶음인지: LV2 묶음은 안에 실행 파일(.dll · .so)이 있어야 한다. Wine 이 C: 드라이브에 깔아 두는
        LV2 규격 묶음(atom.lv2 · core.lv2 등, .ttl 뿐)이 설치 뒤 '새로 생긴 플러그인' 으로 잡혀 목록에 섞였다. */
    inline bool isRealPluginBundle (const juce::File& f)
    {
        const auto path = f.getFullPathName();
        if (path.containsIgnoreCase ("/windows/") || path.containsIgnoreCase ("\\windows\\"))
            return false;
        if (f.isDirectory() && f.hasFileExtension ("lv2"))
            return ! f.findChildFiles (juce::File::findFiles, true, "*.dll;*.so").isEmpty();
        return true;
    }

    inline juce::Array<juce::File> findPlugins (const juce::File& root)
    {
        juce::Array<juce::File> out;
        if (! root.isDirectory())
            return out;
        for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*.vst3;*.lv2;*.dll", juce::File::findFilesAndDirectories))
        {
            const auto f = entry.getFile();
            const auto path = f.getFullPathName();
            if (path.containsIgnoreCase ("/windows/") || path.containsIgnoreCase ("\\windows\\"))
                continue;
            // 묶음 안의 것은 묶음으로 센다
            bool insideBundle = false;
            for (auto p = f.getParentDirectory(); p != root && p.getFullPathName().length() > root.getFullPathName().length(); p = p.getParentDirectory())
                if (p.hasFileExtension ("vst3;lv2"))
                {
                    insideBundle = true;
                    break;
                }
            if (insideBundle)
                continue;
            if ((f.hasFileExtension ("vst3") || (f.isDirectory() && f.hasFileExtension ("lv2")) || looksLikeVst2Dll (f)) && isRealPluginBundle (f))
                out.add (f);
        }
        return out;
    }

    /** 플러그인 후보 자리(.vst3, Windows 폴더 밖 .dll) → (크기, 고친 시각). 설치 앞뒤를 비교한다.
        .dll 내용은 읽지 않아 빠르다 (플러그인인지는 바뀐 것만 본다). */
    using Snapshot = std::map<juce::String, std::pair<juce::int64, juce::int64>>;

    inline juce::int64 sizeOf (const juce::File& f)
    {
        if (! f.isDirectory())
            return f.getSize();
        juce::int64 total = 0;
        for (const auto& e : juce::RangedDirectoryIterator (f, true, "*", juce::File::findFiles))
            total += e.getFileSize();
        return total;
    }

    inline Snapshot snapshot (const juce::File& root)
    {
        Snapshot s;
        if (! root.isDirectory())
            return s;
        for (const auto& entry : juce::RangedDirectoryIterator (root, true, "*.vst3;*.lv2;*.dll", juce::File::findFilesAndDirectories))
        {
            const auto f = entry.getFile();
            const auto path = f.getFullPathName();
            if (path.containsIgnoreCase ("/windows/") || path.containsIgnoreCase ("\\windows\\"))
                continue;
            bool insideBundle = false;
            for (auto p = f.getParentDirectory(); p.getFullPathName().length() > root.getFullPathName().length(); p = p.getParentDirectory())
                if (p.hasFileExtension ("vst3;lv2"))
                {
                    insideBundle = true;
                    break;
                }
            if (! insideBundle)
                s[path] = { sizeOf (f), f.getLastModificationTime().toMilliseconds() };
        }
        return s;
    }

    /** 새로 생기거나 바뀐 플러그인 (.vst3, VST2 .dll) */
    inline juce::Array<juce::File> changedPlugins (const Snapshot& before, const Snapshot& after)
    {
        juce::Array<juce::File> out;
        for (const auto& [path, info] : after)
        {
            auto it = before.find (path);
            if (it != before.end() && it->second == info)
                continue;
            const juce::File f (path);
            if ((f.hasFileExtension ("vst3") || (f.isDirectory() && f.hasFileExtension ("lv2")) || looksLikeVst2Dll (f)) && isRealPluginBundle (f))
                out.add (f);
        }
        return out;
    }

    /** Wine 안에서 조용히 설치하는 명령들 (앞 것이 아무것도 설치하지 못하면 다음 것). installerPath는 Wine이 보는 경로. */
    inline std::vector<juce::StringArray> silentCommands (Kind k, const juce::String& installerPath)
    {
        switch (k)
        {
            case Kind::innoSetup:     return { { installerPath, "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-", "/NOCANCEL" } };
            case Kind::nsis:          return { { installerPath, "/S" } };
            case Kind::msi:           return { { "msiexec", "/i", installerPath, "/qn", "/norestart" } };
            case Kind::installShield: return { { installerPath, "/s", "/v/qn" } };
            case Kind::wixBurn:       return { { installerPath, "/quiet", "/norestart" } };
            case Kind::sevenZipSfx:   return { { installerPath, "-y" } };
            case Kind::otherExe:      return { { installerPath, "/S" }, { installerPath, "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" }, { installerPath, "/quiet", "/norestart" } };
            case Kind::zip: case Kind::zipSfx: case Kind::notInstaller: break;
        }
        return {};
    }

    /** 설치 결과 */
    struct Result
    {
        bool ok = false;
        Kind kind = Kind::notInstaller;
        juce::String message;
        juce::Array<juce::File> plugins; // 새로 생기거나 바뀐 플러그인 (설치된 자리)
        juce::StringArray log;
        bool waitedForInput = false; // 창 없이 돌렸는데 입력을 기다리다 멈춘 것 같음
    };

    /** 런타임의 Wine C: 드라이브 */
    inline juce::File driveC (const bridge::Runtime& r) { return r.winePrefix().getChildFile ("drive_c"); }

    /** 설치 프로그램 하나를 처리한다 (오래 걸릴 수 있으니 메시지 스레드가 아닌 곳에서).
        풀 수 있으면 extractTo로 풀고, 아니면 runner 런타임의 Wine 안에서 조용히 설치한다. */
    inline Result run (const juce::File& file, const juce::File& extractTo, const bridge::Runtime* runner,
                       std::function<bool()> shouldStop = {}, int timeoutMs = 15 * 60 * 1000)
    {
        Result res;
        res.kind = detect (file);
        const auto name = file.getFileName();

        if (res.kind == Kind::notInstaller)
        {
            res.message = name + juce::String::fromUTF8 (": 설치 프로그램이 아니에요");
            return res;
        }

        if (extractable (res.kind))
        {
            const auto dest = extractTo.getChildFile (file.getFileNameWithoutExtension());
            dest.deleteRecursively();
            const auto r = extractZip (file, dest);
            res.plugins = findPlugins (dest);
            res.ok = r.wasOk() && ! res.plugins.isEmpty();
            if (! r.wasOk())
                res.message = name + ": " + r.getErrorMessage();
            else if (res.plugins.isEmpty())
            {
                dest.deleteRecursively();
                res.message = name + juce::String::fromUTF8 (": 풀었지만 안에 플러그인(.vst3·VST2 .dll)이 없어요");
            }
            else
                res.message = name + " (" + kindName (res.kind) + juce::String::fromUTF8 (")에서 플러그인 ") + juce::String (res.plugins.size())
                            + juce::String::fromUTF8 ("개를 꺼냈어요");
            return res;
        }

        if (runner == nullptr || runner->launcher.isEmpty())
        {
            res.message = name + " (" + kindName (res.kind) + juce::String::fromUTF8 (")는 Windows 런타임(Wine) 안에서 설치해야 해요. "
                                                                                     "런타임 묶음을 먼저 설치해 주세요");
            return res;
        }

        const auto c = driveC (*runner);
        // Wine은 접두 폴더의 상위 폴더가 없으면 접두를 못 만들고 멈춘다 (예: ~/.cache가 없는 새 계정).
        runner->winePrefix().createDirectory();
        const auto before = snapshot (c);
        const auto commands = silentCommands (res.kind, runner->toHostPath (file));

        for (const auto& cmd : commands)
        {
            if (shouldStop && shouldStop())
                break;
            juce::ChildProcess child;
            const auto inUse = bridge::holdRuntime (*runner); // 설치 프로그램이 도는 동안 런타임을 갈아 끼우지 않게
            const auto full = runner->programCommand (cmd);
            res.log.add ("$ " + full.joinIntoString (" "));
            if (! child.start (full, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
            {
                res.log.add ("start failed");
                continue;
            }
            const auto started = juce::Time::getMillisecondCounter();
            // 창 없이 돌리는데 확인 창(메시지 상자)을 띄우고 기다리는 설치 프로그램이 있다: 그러면 C: 드라이브가
            // 바뀌지 않은 채 끝나지 않는다. 2분 30초 동안 아무것도 바뀌지 않으면 멈추고 그렇게 알린다 (15분 기다리지 않게).
            auto lastChange = started;
            auto lastCheck = started;
            auto watched = snapshot (c);
            while (child.isRunning())
            {
                const auto now = juce::Time::getMillisecondCounter();
                if ((shouldStop && shouldStop()) || (int) (now - started) > timeoutMs)
                {
                    child.kill();
                    res.log.add ("stopped");
                    break;
                }
                if (now - lastCheck > 15000)
                {
                    lastCheck = now;
                    auto snap = snapshot (c);
                    if (snap != watched)
                    {
                        watched = std::move (snap);
                        lastChange = now;
                    }
                    else if (now - lastChange > 150000)
                    {
                        child.kill();
                        res.log.add ("no change for 150 s: waiting for input?");
                        res.waitedForInput = true;
                        break;
                    }
                }
                juce::Thread::sleep (200);
            }
            const auto out = child.readAllProcessOutput();
            res.log.add ("exit " + juce::String ((int) child.getExitCode()) + (out.isNotEmpty() ? "\n" + out.getLastCharacters (2000) : juce::String()));

            // 설치 프로그램은 자기를 다시 띄우고 먼저 끝나기도 한다 (Inno의 setup.tmp 등). C: 드라이브가
            // 몇 초 동안 더 바뀌지 않을 때까지 기다린다.
            auto last = snapshot (c);
            const auto settleStart = juce::Time::getMillisecondCounter();
            for (int quiet = 0; quiet < 2 && (int) (juce::Time::getMillisecondCounter() - settleStart) < juce::jmin (timeoutMs, 5 * 60 * 1000);)
            {
                if (shouldStop && shouldStop())
                    break;
                juce::Thread::sleep (1500);
                auto now = snapshot (c);
                quiet = now == last ? quiet + 1 : 0;
                last = std::move (now);
            }

            auto found = changedPlugins (before, last);
            if (! found.isEmpty())
            {
                res.plugins = found;
                break;
            }
        }

        res.ok = ! res.plugins.isEmpty();
        res.message = res.ok ? name + " (" + kindName (res.kind) + juce::String::fromUTF8 (")를 설치했어요 · 플러그인 ") + juce::String (res.plugins.size())
                                   + juce::String::fromUTF8 ("개")
                             : res.waitedForInput
                                   ? name + " (" + kindName (res.kind) + juce::String::fromUTF8 (")가 확인 창을 띄우고 기다리는 것 같아 멈췄어요. "
                                                                                                "업데이트 설치 파일이면 전체 설치 파일을 먼저 넣어 주세요. "
                                                                                                "PC 에 설치된 플러그인 폴더(.vst3)를 zip 으로 묶어 넣어도 돼요")
                                   : name + " (" + kindName (res.kind) + juce::String::fromUTF8 (")를 돌렸지만 새 플러그인을 찾지 못했어요. "
                                                                                          "계정 로그인·온라인 인증이 필요한 설치 프로그램일 수 있어요");
        return res;
    }
} // namespace installer
} // namespace pd
