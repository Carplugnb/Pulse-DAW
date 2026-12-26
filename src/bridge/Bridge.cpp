#include "Bridge.h"
#include "AddOn.h"
#include "../Edition.h"
#include "RemoteEditor.h"
#include "WinScreen.h"
#include "GpuInfo.h"
#include <mutex>
#if ! JUCE_WINDOWS
 #include <unistd.h>
 #include <fcntl.h>
 #include <signal.h>
 #include <sys/wait.h>
#endif
#include "../../bridge/NetFrames.h"
#include "../engine/AppFolders.h"

#include <thread>
#include <array>
#if JUCE_LINUX || JUCE_ANDROID || JUCE_MAC
 #include <sys/stat.h>
#endif
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
 #include <immintrin.h>
#endif
#if JUCE_LINUX || JUCE_ANDROID || JUCE_MAC
 #include <cstdlib>
#endif
#if JUCE_ANDROID
 #include <android/log.h>
#endif

namespace pd::bridge
{

static void cpuPause()
{
   #if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    _mm_pause();
   #elif defined(__aarch64__)
    asm volatile ("yield");
   #endif
}

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

//==============================================================================
// 런타임
juce::String Runtime::toHostPath (const juce::File& f) const
{
    if (! windowsPaths)
        return f.getFullPathName();

    // Wine의 Z: 드라이브는 리눅스 / 와 같다.
    return "Z:" + f.getFullPathName().replaceCharacter ('/', '\\');
}

/** 심볼릭 링크를 만든다 (JUCE 는 안드로이드에서 만들지 못한다). 이미 있으면 바꾼다. */
static bool makeSymlink (const juce::File& link, const juce::String& target)
{
   #if JUCE_WINDOWS
    return juce::File::createSymbolicLink (link, target, true);
   #else
    if (link.isSymbolicLink() || link.existsAsFile())
        link.deleteFile();
    return ::symlink (target.toRawUTF8(), link.getFullPathName().toRawUTF8()) == 0;
   #endif
}

/** 파일 안의 바이트열을 같은 길이의 다른 바이트열로 모두 바꾼다 (바이너리에 박힌 경로 고치기). 바꾼 수. */
[[maybe_unused]] static int replaceBytesSameLength (const juce::File& f, const char* from, const char* to)
{
    const auto n = std::strlen (from);
    jassert (n == std::strlen (to));
    juce::MemoryBlock data;
    if (n == 0 || ! f.loadFileAsData (data))
        return 0;
    auto* bytes = static_cast<char*> (data.getData());
    int count = 0;
    for (size_t i = 0; i + n <= data.getSize(); ++i)
        if (std::memcmp (bytes + i, from, n) == 0)
        {
            std::memcpy (bytes + i, to, n);
            ++count;
            i += n - 1;
        }
    if (count > 0)
    {
       #if JUCE_WINDOWS
        const auto wasExecutable = false;
       #else
        const auto wasExecutable = ::access (f.getFullPathName().toRawUTF8(), X_OK) == 0;
       #endif
        f.replaceWithData (data.getData(), data.getSize()); // 새 파일로 바뀌며 실행 권한이 빠진다
        if (wasExecutable || f.getFileName() == "wineserver")
            f.setExecutePermission (true);
    }
    return count;
}

namespace
{
    /** 기기에서 Wine 을 들여다볼 때: 앱 외부 폴더에 wine-env.txt (KEY=VALUE 줄) 를 adb 로 넣으면
        그 값이 Wine 환경에 더해지고(WINEDEBUG 등), wineboot 출력 전체가 같은 폴더에 남는다. 없으면 아무 일도 없다. */
    juce::File wineDebugFolder()
    {
       #if JUCE_ANDROID
        for (const auto& f : { juce::File ("/storage/emulated/0/Android/data/com.pocketdaw.app/files"),
                               juce::File ("/sdcard/Android/data/com.pocketdaw.app/files") })
            if (f.getChildFile ("wine-env.txt").existsAsFile())
                return f;
       #else
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("PD_WINE_DEBUG_DIR", {}); dir.isNotEmpty())
            if (juce::File (dir).getChildFile ("wine-env.txt").existsAsFile())
                return juce::File (dir);
       #endif
        return {};
    }
}

namespace
{
    /** Wine 런타임을 띄우기 전 준비 (box64 + Wine 검증에서 찾은 것):
        - XDG_RUNTIME_DIR 폴더가 없으면 Wine 9가 시작하자마자 'double free or corruption'으로 죽는다 → 런타임 안에 만들어 넘긴다.
        - Serum 데이터 폴더(Documents/Xfer/Serum 2 Presets 등)를 앱 프리셋 폴더에 이어, 파일 탐색기로 프리셋을 넣고 뺄 수 있게. */
/** 빠른 코어 묶음: 가장 빠른 코어의 60% 넘는 최고 클럭을 가진 코어들. 모두 비슷하면 0 (고정하지 않는다). */
    juce::uint64 bigCoreMask()
{
   #if JUCE_ANDROID || JUCE_LINUX
    static const juce::uint64 mask = []
    {
        std::vector<juce::int64> freq;
        for (int i = 0; i < 64; ++i)
        {
            const auto f = juce::File ("/sys/devices/system/cpu/cpu" + juce::String (i) + "/cpufreq/cpuinfo_max_freq");
            if (! f.existsAsFile())
                break;
            freq.push_back (f.loadFileAsString().trim().getLargeIntValue());
        }
        if (freq.empty())
            return (juce::uint64) 0;
        const auto top = *std::max_element (freq.begin(), freq.end());
        juce::uint64 m = 0;
        int count = 0;
        for (size_t i = 0; i < freq.size(); ++i)
            if (freq[i] * 10 >= top * 6)
            {
                m |= (juce::uint64) 1 << i;
                ++count;
            }
        return (count == (int) freq.size() || count == 0) ? (juce::uint64) 0 : m;
    }();
    return mask;
   #else
    return 0;
   #endif
}

    /** 이 기기에서 쓸 DXVK 의 판. 시험: wine-env.txt 의 PD_DXVK=1.10.3 */
    juce::String wantedDxvk()
    {
        if (const auto dbg = wineDebugFolder(); dbg != juce::File())
            for (const auto& line : juce::StringArray::fromLines (dbg.getChildFile ("wine-env.txt").loadFileAsString()))
                if (line.startsWith ("PD_DXVK="))
                    return line.fromFirstOccurrenceOf ("=", false, false).trim();
        return gpuInfo().dxvk();
    }

    juce::StringArray wineEnvironment (const Runtime& r)
    {
        auto env = r.env;
        if (! r.windowsPaths)
            return env;

        // 에뮬레이션(Box64)에서는 Wine 프로세스 하나하나가 수백 MB 를 먹는다. 접두 만들기(wineboot)가 띄우는
        // plugplay · svchost · winedevice(×3) · iexplore 까지 합치면 10개 남짓이 한꺼번에 떠서
        // 4GB 기기(TB370FU)는 메모리가 바닥나고, 안드로이드는 앱의 자식 프로세스를 정리(phantom process)해 버렸다.
        // 플러그인을 띄우는 데는 이것들이 필요 없어서 끈다 (PC에서 접두 만들기 · 검사 확인, 동시 프로세스 10 → 5).
        // explorer 는 남긴다: 데스크톱 창을 만드는 프로세스라 끄면 창(숨은 메시지 창 포함)을 만드는 플러그인이 실패할 수 있다.
        if (r.launcher.joinIntoString (" ").containsIgnoreCase ("box64"))
        {
            static const char* lean = "plugplay.exe=d;iexplore.exe=d;winemenubuilder.exe=d;winedevice.exe=d;svchost.exe=d";
            bool found = false;
            for (auto& e : env)
                if (e.startsWith ("WINEDLLOVERRIDES="))
                {
                    found = true;
                    if (! e.contains ("plugplay.exe"))
                        e << (e.endsWithChar ('=') ? "" : ";") << lean;
                }
            if (! found)
                env.add (juce::String ("WINEDLLOVERRIDES=") + lean);
        }

        // 플러그인 화면: 앱 안 X 서버를 켜고 Wine 이 거기에 창을 만들게 한다 (winex11 + DXVK → Vortek → 기기 Vulkan).
        // 못 켜면 DISPLAY 가 없어 winex11 이 실패하고 Wine 은 null 드라이버로 넘어간다 (Graphics = "x11,null").
        if (r.hasScreen)
        {
            juce::String why;
            if (winscreen::start (why))
            {
                for (auto& e : env)
                    if (e.startsWith ("WINEDLLOVERRIDES="))
                        e = e.replace ("winex11.drv=;", "").replace ("winex11.drv=", "");
                env.add ("DISPLAY=:" + juce::String (winscreen::displayNumber));
                // 셰이더 상태는 디스크에 둔다: 플러그인 화면이 두 번째부터 버벅이지 않게 (용량을 쓰고 끊김을 줄인다)
                const auto shaderCache = r.root.getSiblingFile (r.root.getFileName() + "-cache").getChildFile ("dxvk");
                shaderCache.createDirectory();
                env.add ("DXVK_STATE_CACHE_PATH=" + shaderCache.getFullPathName());
                // GPU 가 있으면 그 GPU 에 맞는 DXVK 로, 없으면 Wine 기본(wined3d)으로 그린다. dll 이 호스트 옆에 있어서
                // 이름을 적어 주지 않으면 Vulkan 이 없어도 DXVK 가 불려 플러그인이 화면을 열 때 죽었다
                const auto dxvk = winscreen::hasVulkan() ? placeDxvk (r, wantedDxvk()) : juce::String();
                for (auto extra : r.screenEnv)
                {
                    if (extra == "DXVK_STATE_CACHE=0")
                        extra = "DXVK_STATE_CACHE=1";
                    const auto key = extra.upToFirstOccurrenceOf ("=", true, false);
                    auto* existing = std::find_if (env.begin(), env.end(), [&] (const juce::String& e) { return e.startsWith (key); });
                    if (key == "WINEDLLOVERRIDES=" && existing != env.end())
                    {
                        *existing << (existing->endsWithChar ('=') ? "" : ";")
                                  << (dxvk.isNotEmpty() ? extra.fromFirstOccurrenceOf ("=", false, false) : juce::String ("dxgi,d3d11,d3d10core=b"));
                    }
                    else if (existing != env.end())
                        *existing = extra;
                    else
                        env.add (extra);
                }
            }
            else
                DBG ("WinScreen: " << why);
        }

        // Box64 빠르게: 번역한 코드를 디스크에 두고 다시 쓴다(DynaCache, 두 번째부터 처음 소리 · 로딩이 덜 끊긴다),
        // 큰 블록으로 번역. 런타임이나 wine-env.txt 가 같은 이름을 주면 그쪽을 따른다.
        if (r.launcher.joinIntoString (" ").containsIgnoreCase ("box64"))
        {
            // 런타임을 다시 깔아도 남게 런타임 폴더 옆에 둔다
            const auto cache = r.root.getSiblingFile (r.root.getFileName() + "-cache").getChildFile ("box64");
            cache.createDirectory();
            const juce::StringArray perf {
                "BOX64_DYNACACHE=1",
                "BOX64_DYNACACHE_FOLDER=" + cache.getFullPathName(),
                "BOX64_DYNACACHE_LIMIT=4096",
                "BOX64_DYNAREC_BIGBLOCK=2",
                "BOX64_DYNAREC_FORWARD=1024",
                "BOX64_DYNAREC_FASTNAN=1",
                "BOX64_DYNAREC_FASTROUND=1",
                "PD_WARMUP=1", // 브리지가 플러그인을 올리자마자 소리 없이 몇 음 쳐서 번역해 둔다
            };
            for (const auto& e : perf)
            {
                const auto key = e.upToFirstOccurrenceOf ("=", true, false);
                if (std::none_of (env.begin(), env.end(), [&] (const juce::String& x) { return x.startsWith (key); }))
                    env.add (e);
            }
        }
        // 브리지 오디오 스레드는 큰 코어에만 (작은 코어에 붙으면 블록이 늦는다)
        if (const auto mask = bigCoreMask(); mask != 0)
            env.add ("PD_AUDIO_CPUMASK=" + juce::String::toHexString ((juce::int64) mask));

        if (const auto dbg = wineDebugFolder(); dbg != juce::File())
            for (const auto& line : juce::StringArray::fromLines (dbg.getChildFile ("wine-env.txt").loadFileAsString()))
                if (const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim(); key.isNotEmpty() && line.contains ("="))
                {
                    for (int i = env.size(); --i >= 0;)
                        if (env[i].startsWith (key + "="))
                            env.remove (i);
                    env.add (line.trim());
                }

        const auto hasOwn = std::any_of (env.begin(), env.end(), [] (const juce::String& e) { return e.startsWith ("XDG_RUNTIME_DIR="); });
        const juce::File inherited (juce::SystemStats::getEnvironmentVariable ("XDG_RUNTIME_DIR", {}));
        if (! hasOwn && ! (inherited.getFullPathName().isNotEmpty() && inherited.isDirectory()))
        {
            const auto base = r.root != juce::File() ? r.root : r.winePrefix().getParentDirectory();
            const auto dir = base.getChildFile ("run");
            dir.createDirectory();
           #if JUCE_LINUX || JUCE_ANDROID || JUCE_MAC
            ::chmod (dir.getFullPathName().toRawUTF8(), 0700);
           #endif
            env.add ("XDG_RUNTIME_DIR=" + dir.getFullPathName());
        }

        // Serum 데이터 폴더 → 앱 프리셋 폴더 (이미 진짜 폴더가 있으면 건드리지 않는다)
        const auto users = r.winePrefix().getChildFile ("drive_c").getChildFile ("users");
        for (const auto& user : users.findChildFiles (juce::File::findDirectories, false))
        {
            if (user.getFileName() == "Public")
                continue;
            const auto xfer = user.getChildFile ("Documents").getChildFile ("Xfer");
            for (auto [inPrefix, appName] : { std::pair<const char*, const char*> { "Serum 2 Presets", "Serum 2" }, { "Serum Presets", "Serum" } })
            {
                const auto link = xfer.getChildFile (inPrefix);
                if (link.exists() || link.isSymbolicLink())
                    continue;
                const auto target = folders::presets (appName);
                target.createDirectory();
                xfer.createDirectory();
                makeSymlink (link, target.getFullPathName());
            }
        }
        return env;
    }
}

juce::StringArray Runtime::command (const juce::StringArray& hostArgs) const
{
    juce::StringArray c;
    const auto env = wineEnvironment (*this);
    if (! env.isEmpty())
    {
        // ChildProcess는 환경 변수를 따로 받지 않아서 env 명령으로 넘긴다.
       #if JUCE_ANDROID
        c.add ("/system/bin/env");
       #else
        c.add ("/usr/bin/env");
       #endif
        c.addArray (env);
    }
    c.addArray (launcher);
    c.add (hostExecutable.getFullPathName());
    c.addArray (hostArgs);
    return c;
}

juce::StringArray Runtime::programCommand (const juce::StringArray& programAndArgs) const
{
    juce::StringArray c;
    const auto env = wineEnvironment (*this);
    if (! env.isEmpty())
    {
       #if JUCE_ANDROID
        c.add ("/system/bin/env");
       #else
        c.add ("/usr/bin/env");
       #endif
        c.addArray (env);
    }
    c.addArray (launcher);
    c.addArray (programAndArgs);
    return c;
}

juce::File Runtime::winePrefix() const
{
    for (const auto& e : env)
        if (e.startsWith ("WINEPREFIX="))
            return juce::File (e.fromFirstOccurrenceOf ("=", false, false));
    const auto fromEnv = juce::SystemStats::getEnvironmentVariable ("WINEPREFIX", {});
    return fromEnv.isNotEmpty() ? juce::File (fromEnv) : juce::File ("~/.wine");
}


#if ! JUCE_WINDOWS
/** juce::ChildProcess 대신 (같은 쓰임새). 안드로이드 앱 프로세스에서는 자식이 끝나기 전에 다른 쪽이 거둬 가
    waitpid 가 ECHILD 를 돌려준다. JUCE 는 그걸 "끝남, 코드 0" 으로 읽어서 wineboot · 검사가 시작하자마자 끝난 것처럼
    되었다 ("wineboot exit 0 in 0 s", "플러그인을 찾지 못했어요 (코드 0)"). 여기서는 /proc/<pid> 로 살아 있는지 본다. */
class BridgeChild
{
public:
    static constexpr int wantStdOut = 1, wantStdErr = 2;
    ~BridgeChild() { closePipe(); }

    bool start (const juce::StringArray& args, int streamFlags = wantStdOut | wantStdErr)
    {
        if (args.isEmpty())
            return false;
        closePipe();
        int fds[2] = { -1, -1 };
        if (streamFlags != 0 && pipe (fds) != 0)
            return false;
        std::vector<std::string> storage;
        for (auto& a : args)
            storage.push_back (a.toStdString());
        std::vector<char*> argv;
        for (auto& a : storage)
            argv.push_back (a.data());
        argv.push_back (nullptr);

        const auto child = fork();
        if (child < 0)
        {
            if (fds[0] >= 0) { ::close (fds[0]); ::close (fds[1]); }
            return false;
        }
        if (child == 0)
        {
            if (fds[1] >= 0)
            {
                if ((streamFlags & wantStdOut) != 0) dup2 (fds[1], STDOUT_FILENO); else { const int n = open ("/dev/null", O_WRONLY); dup2 (n, STDOUT_FILENO); }
                if ((streamFlags & wantStdErr) != 0) dup2 (fds[1], STDERR_FILENO); else { const int n = open ("/dev/null", O_WRONLY); dup2 (n, STDERR_FILENO); }
                ::close (fds[0]);
                ::close (fds[1]);
            }
            execvp (argv[0], argv.data());
            _exit (127);
        }
        pid_ = child;
        exitCode_ = 0;
        addOnId_ = 0;
        if (fds[1] >= 0)
        {
            ::close (fds[1]);
            readFd_ = fds[0];
            fcntl (readFd_, F_SETFL, fcntl (readFd_, F_GETFL) | O_NONBLOCK);
        }
        return true;
    }

    /** 따로 까는 앱이 띄운 것: 그 앱에 물어보고, 그 앱이 끝낸다 */
    bool startInAddOn (int port, juce::String& error)
    {
        addOnId_ = addon::start (port, error);
        return addOnId_ != 0;
    }

    bool isRunning()
    {
        if (addOnId_ != 0)
        {
            const auto code = addon::exitCode (addOnId_);
            exitCode_ = (juce::uint32) code.value_or (0);
            return ! code.has_value();
        }
        if (pid_ <= 0)
            return false;
        int state = 0;
        const auto r = waitpid (pid_, &state, WNOHANG);
        if (r == 0)
            return true;
        if (r == pid_)
        {
            exitCode_ = WIFEXITED (state) ? (juce::uint32) WEXITSTATUS (state) : 255u;
            pid_ = 0;
            return false;
        }
        // 다른 쪽이 거둬 갔다: /proc 으로 본다 (좀비 'Z' 는 끝난 것)
        const auto stat = juce::File ("/proc/" + juce::String (pid_) + "/stat").loadFileAsString();
        const auto alive = stat.isNotEmpty() && stat.fromLastOccurrenceOf (")", false, false).trimStart()[0] != 'Z';
        if (! alive)
            pid_ = 0;
        return alive;
    }

    bool waitForProcessToFinish (int timeoutMs)
    {
        const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (isRunning())
        {
            drainInto (pending_);
            if (timeoutMs >= 0 && juce::Time::getMillisecondCounter() > until)
                return false;
            juce::Thread::sleep (20);
        }
        return true;
    }

    bool kill()
    {
        if (addOnId_ != 0)
            addon::kill (addOnId_);
        if (pid_ > 0)
            ::kill (pid_, SIGKILL);
        return true;
    }

    juce::uint32 getExitCode() const { return exitCode_; }

    /** 막히지 않는다: 지금 있는 만큼 (앞서 모아 둔 것 먼저) */
    int readProcessOutput (void* dest, int numBytes)
    {
        drainInto (pending_);
        const auto n = juce::jmin ((int) pending_.getSize(), numBytes);
        if (n > 0)
        {
            std::memcpy (dest, pending_.getData(), (size_t) n);
            pending_.removeSection (0, (size_t) n);
        }
        return n;
    }

    juce::String readAllProcessOutput()
    {
        waitForProcessToFinish (-1);
        drainInto (pending_);
        auto text = juce::String::fromUTF8 (static_cast<const char*> (pending_.getData()), (int) pending_.getSize());
        pending_.reset();
        return text;
    }

private:
    void drainInto (juce::MemoryBlock& into)
    {
        if (readFd_ < 0)
            return;
        char buffer[4096];
        for (;;)
        {
            const auto n = ::read (readFd_, buffer, sizeof (buffer));
            if (n <= 0)
                break;
            into.append (buffer, (size_t) n);
        }
    }
    void closePipe()
    {
        if (readFd_ >= 0)
            ::close (readFd_);
        readFd_ = -1;
    }

    pid_t pid_ = 0;
    int addOnId_ = 0;
    int readFd_ = -1;
    juce::uint32 exitCode_ = 0;
    juce::MemoryBlock pending_;
};
#else
using BridgeChild = juce::ChildProcess;
#endif

/** 뒤에서 오래 도는 일(접두 만들기 · 검사)은 낮은 우선순위로: Box64 가 큰 코어를 다 차지해 화면과 소리가 끊겼다 */
static juce::StringArray niced (juce::StringArray cmd, const Runtime& r)
{
   #if JUCE_ANDROID
    const juce::File nice ("/system/bin/nice");
   #else
    const juce::File nice ("/usr/bin/nice");
   #endif
    if (! nice.existsAsFile() || r.launcher.isEmpty())
        return cmd;
    const auto at = cmd.indexOf (r.launcher[0]);
    if (at < 0)
        return cmd;
    cmd.insert (at, "10");
    cmd.insert (at, "-n");
    cmd.insert (at, nice.getFullPathName());
    return cmd;
}

bool isPrefixReady (const Runtime& r)
{
    if (! r.windowsPaths || r.launcher.isEmpty())
        return true;
    const auto prefix = r.winePrefix();
    return prefix.getChildFile ("system.reg").existsAsFile() && prefix.getChildFile ("drive_c").isDirectory();
}

/** Wine 에 넣을 설정 (.reg 글). 바꿀 것이 없는 런타임이면 비어 있다.

    - 그래픽 드라이버: 화면 없는 기기(안드로이드)에서는 null 로 둔다. 드라이버가 없으면 창을 하나도 못 만들어서
      (JUCE 의 숨은 메시지 창 포함) 브리지가 앱의 명령을 처리하지 못하고 "플러그인을 여는 중에 브리지가 응답하지
      않았어요"로 끝났다 (TB322FC). 화면이 있는 런타임은 앱 X 서버를 먼저 쓰고, 없으면 (DISPLAY 없음) null 로.
    - 글꼴: Wine 에는 Tahoma 하나뿐이라, JUCE 플러그인(기본 글꼴 Verdana)은 글자가 나오지 않고 그릴 때마다 글꼴을 찾느라
      느렸다. 윈도우 기본 글꼴 이름을 런타임에 든 글꼴(너비가 같은 Liberation · DejaVu · Selawik)로, 없으면 Tahoma 로 잇는다.
      이름이 같은 진짜 글꼴이 깔려 있으면 Wine 은 그것을 쓴다.
    - 창 관리자 없음: 앱 X 서버에는 창 관리자가 없다. 그대로 두면 Wine 은 답을 기다리느라 창을 숨기거나 옮기지 못하고,
      대화 상자에 제목 줄 · 닫기 단추도 없었다. Managed=N 이면 Wine 이 스스로 그리고 움직인다. */
//==============================================================================
// 플러그인이 여는 인터넷 주소 (세럼의 인증 단추 등)

namespace
{
    std::mutex linkLock;
    juce::Array<juce::File> linkFiles; // 스크립트가 주소를 적는 곳들

   #if JUCE_ANDROID
    const char* const unixShell = "/system/bin/sh";
   #else
    const char* const unixShell = "/bin/sh";
   #endif

    juce::File linkScript (const Runtime& r) { return r.root.getChildFile ("open-url.sh"); }
}

juce::File writeLinkScript (const Runtime& r)
{
    const auto script = linkScript (r), list = r.root.getChildFile ("open-url.txt");
    const auto text = juce::String ("#!") + unixShell + "\nprintf '%s\\n' \"$1\" >> '" + list.getFullPathName() + "'\n";
    if (script.loadFileAsString() != text)
        script.replaceWithText (text, false, false, "\n");
    const std::lock_guard<std::mutex> lock (linkLock);
    linkFiles.addIfNotAlreadyThere (list);
    return script;
}

juce::StringArray takeOpenedLinks()
{
    juce::StringArray links;
    const std::lock_guard<std::mutex> lock (linkLock);
    for (const auto& f : linkFiles)
    {
        if (! f.existsAsFile())
            continue;
        // 화면이 닫혀 있을 때 적힌 옛 주소를 한참 뒤에 불쑥 열지 않는다
        const auto fresh = juce::Time::getCurrentTime() - f.getLastModificationTime() < juce::RelativeTime::seconds (10.0);
        const auto lines = juce::StringArray::fromLines (f.loadFileAsString());
        f.deleteFile();
        for (const auto& line : lines)
            if (const auto link = line.trim(); fresh && link.length() < 4000
                                               && (link.startsWithIgnoreCase ("https://") || link.startsWithIgnoreCase ("http://") || link.startsWithIgnoreCase ("mailto:")))
                links.addIfNotAlreadyThere (link);
    }
    if (! edition::windowsHere)
        for (const auto& link : addon::links())
            if (link.length() < 4000 && (link.startsWithIgnoreCase ("https://") || link.startsWithIgnoreCase ("http://") || link.startsWithIgnoreCase ("mailto:")))
                links.addIfNotAlreadyThere (link);
    return links;
}

bool hasOpenGL (const Runtime& r) { return r.root.getChildFile ("gl/50_mesa.json").existsAsFile(); }

juce::String windowsSettings (const Runtime& r)
{
    // Box64 (안드로이드) 이거나, 런타임이 X11 · Wayland 드라이버를 꺼 둔 경우 (화면 없이 도는 PC 시험 런타임)
    const auto noDisplayDriver = std::any_of (r.env.begin(), r.env.end(), [] (const juce::String& e)
                                              { return e.startsWith ("WINEDLLOVERRIDES=") && e.contains ("winex11.drv=;"); });
    if (! r.launcher.joinIntoString (" ").containsIgnoreCase ("box64") && ! noDisplayDriver && ! r.hasScreen)
        return {};

    juce::String s ("REGEDIT4\r\n");
    const auto key = [&s] (const char* path) { s << "\r\n[HKEY_CURRENT_USER\\Software\\Wine\\" << path << "]\r\n"; };
    const auto value = [&s] (const char* name, const juce::String& text) { s << "\"" << name << "\"=\"" << text << "\"\r\n"; };

    key ("Drivers");
    value ("Graphics", r.hasScreen ? "x11,null" : "null");
    if (r.hasScreen)
    {
        key ("X11 Driver");
        value ("Managed", "N");
        // OpenGL 로 그리는 플러그인: 앱 안 X 서버에는 GLX 가 없다. 묶음에 Mesa 가 있으면 EGL 길로 (bridge/gl/pulse_egl.c)
        if (hasOpenGL (r))
            value ("UseEGL", "Y");
    }

    // 플러그인이 여는 인터넷 주소는 앱이 받아서 연다 (writeLinkScript). 안드로이드에는 Wine 이 찾는 xdg-open 이 없어서
    // 세럼의 인증 단추를 눌러도 아무 일도 없었다
    const auto opener = juce::String (unixShell) + " \\\"" + linkScript (r).getFullPathName() + "\\\"";
    key ("WineBrowser");
    value ("Browsers", opener);
    value ("Mailers", opener);

    const auto fonts = r.root.getChildFile ("wine/share/wine/fonts");
    const auto pick = [&fonts] (const char* file, const char* family) { return juce::String (fonts.getChildFile (file).existsAsFile() ? family : "Tahoma"); };
    const auto sans = pick ("LiberationSans-Regular.ttf", "Liberation Sans"), serif = pick ("LiberationSerif-Regular.ttf", "Liberation Serif"),
               mono = pick ("LiberationMono-Regular.ttf", "Liberation Mono"), wide = pick ("DejaVuSans.ttf", "DejaVu Sans"),
               ui = pick ("selawk.ttf", "Selawik");
    key ("Fonts\\Replacements");
    for (auto* name : { "Arial", "Helvetica Neue", "Microsoft Sans Serif", "Arial Unicode MS" })
        value (name, sans);
    for (auto* name : { "Times New Roman", "Georgia", "Cambria" })
        value (name, serif);
    for (auto* name : { "Courier New", "Consolas", "Lucida Console" })
        value (name, mono);
    for (auto* name : { "Verdana", "Trebuchet MS", "Lucida Sans Unicode", "Lucida Grande" })
        value (name, wide);
    for (auto* name : { "Segoe UI", "Segoe UI Variable", "Calibri" })
        value (name, ui);
    if (ui == "Selawik")
    {
        value ("Segoe UI Semibold", "Selawik Semibold");
        value ("Segoe UI Light", "Selawik Light");
    }
    return s;
}

/** windowsSettings 를 접두에 넣는다. 내용이 바뀌었을 때만 (넣은 내용을 접두 안에 적어 둔다): 이미 깔린 접두도 앱을 올리면 고쳐진다. */
static void applyWindowsSettings (const Runtime& r, juce::String& log)
{
    const auto settings = windowsSettings (r);
    if (settings.isNotEmpty())
        writeLinkScript (r); // 런타임을 새로 깔면 스크립트는 없다 (설정은 접두에 남아 있다)
    const auto applied = r.winePrefix().getChildFile (".pulse-settings.reg"), file = r.winePrefix().getChildFile ("drive_c/pulse-settings.reg");
    if (settings.isEmpty() || (applied.existsAsFile() && applied.loadFileAsString() == settings))
        return;
    file.replaceWithText (settings, false, false, nullptr); // 줄 끝을 이미 넣었다
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (attempt > 0)
            juce::Thread::sleep (2000); // 막 끝난 wineboot 의 wineserver 가 내려가는 중이면 한 번 실패한다
        BridgeChild child;
        if (! child.start (niced (r.programCommand ({ "reg", "import", "C:\\pulse-settings.reg" }), r),
                           BridgeChild::wantStdOut | BridgeChild::wantStdErr))
            return;
        if (! child.waitForProcessToFinish (180 * 1000))
        {
            child.kill();
            log << "\nreg import timed out";
            return;
        }
        juce::StringArray lines;
        for (const auto& line : juce::StringArray::fromLines (child.readAllProcessOutput()))
            if (! line.contains ("Error initializing native") && line.trim().isNotEmpty())
                lines.add (line);
        log << "\nreg import exit " << (int) child.getExitCode() << ": " << lines.joinIntoString (" | ").getLastCharacters (600);
        if (child.getExitCode() == 0)
        {
            applied.replaceWithText (settings, false, false, nullptr);
            break;
        }
    }
    file.deleteFile();
}

#if JUCE_ANDROID || JUCE_LINUX
/** 이 폴더(런타임) 안의 프로그램으로 도는 우리 프로세스를 모두 끝낸다 (box64 · wineserver · Wine 이 띄운 것). keepChildren 이면 지금
    앱이 직접 띄운 것은 둔다.

    앞서 앱이 강제로 끝나면 (작업 관리자에서 밀기 · 업데이트 · 메모리 부족) Wine 프로세스들이 init 아래에 남는다.
    새 앱은 그 wineserver 에 붙는데, 거기 남은 브리지 · 플러그인이 멈춰 있으면 새 플러그인이 끝없이 뜨지 않았다
    (기기 시험: 세럼 · 시험 신스 모두 8분 동안 응답 없음 → 남은 프로세스를 없애자 2초에 떴다). */
static int killWineProcesses (const juce::File& folder, bool keepChildren)
{
    if (folder == juce::File())
        return 0;
    const auto root = folder.getFullPathName() + "/";
    const auto me = ::getpid();
    const auto uid = ::getuid();
    int killed = 0;
    for (const auto& d : juce::File ("/proc").findChildFiles (juce::File::findDirectories, false))
    {
        const auto pid = d.getFileName().getIntValue();
        if (pid <= 1 || pid == me || ! d.getFileName().containsOnly ("0123456789"))
            continue;
        struct stat st {};
        if (::stat (d.getFullPathName().toRawUTF8(), &st) != 0 || st.st_uid != uid)
            continue;
        // 실행 파일이 런타임 안 (box64 · wineserver · wine 프리로더)인 것만
        char exe[1024] = {};
        const auto n = ::readlink (d.getChildFile ("exe").getFullPathName().toRawUTF8(), exe, sizeof (exe) - 1);
        if (n <= 0 || ! juce::String::fromUTF8 (exe, (int) n).startsWith (root))
            continue;
        // 우리 자식(이번에 띄운 것)은 건드리지 않는다
        const auto stat = d.getChildFile ("stat").loadFileAsString().fromLastOccurrenceOf (")", false, false).trim();
        const auto parent = juce::StringArray::fromTokens (stat, " ", {})[1].getIntValue();
        if (keepChildren && parent == me)
            continue;
        if (::kill (pid, SIGKILL) == 0)
            ++killed;
    }
    return killed;
}
#else
static int killWineProcesses (const juce::File&, bool) { return 0; }
#endif

namespace
{
    /** 런타임(폴더)마다 지금 쓰는 수. 플러그인 · 검사 · 설치 프로그램이 쓰는 동안은 갈아 끼우지 않는다. */
    std::mutex runtimeLock;
    std::map<juce::String, int> runtimeUsers;

    struct RuntimeUse
    {
        explicit RuntimeUse (const juce::File& root) : key (root.getFullPathName())
        {
            const std::lock_guard<std::mutex> lock (runtimeLock);
            ++runtimeUsers[key];
        }
        ~RuntimeUse()
        {
            const std::lock_guard<std::mutex> lock (runtimeLock);
            if (--runtimeUsers[key] <= 0)
                runtimeUsers.erase (key);
        }
        RuntimeUse (const RuntimeUse&) = delete;
        RuntimeUse& operator= (const RuntimeUse&) = delete;

        const juce::String key;
    };
}

std::shared_ptr<void> holdRuntime (const Runtime& r) { return std::make_shared<RuntimeUse> (r.root); }

/** 새 런타임으로 옮겨 온 접두에 남기는 표시: 다음 준비 때 새 Wine 에 맞게 고친다 (wineboot -u). */
static const char* const updateMarker = ".pulse-wine-changed";
bool prefixNeedsUpdate (const Runtime& r) { return isPrefixReady (r) && r.winePrefix().getChildFile (updateMarker).existsAsFile(); }

juce::String placeDxvk (const Runtime& r, const juce::String& version)
{
    const auto folders = r.root.getChildFile ("dxvk");
    if (version.isEmpty() || ! folders.isDirectory())
        return version.isEmpty() ? juce::String() : juce::String ("2.4.1"); // 예전 묶음에는 2.4.1 만 호스트 옆에 있다
    const auto from = folders.getChildFile (version), marker = r.root.getChildFile (".dxvk");
    if (! from.isDirectory())
        return {};
    static std::mutex m;
    const std::lock_guard<std::mutex> lock (m);
    if (marker.loadFileAsString() == version)
        return version;
    for (const auto& dll : from.findChildFiles (juce::File::findFiles, false, "*.dll"))
        if (! dll.copyFileTo (r.hostExecutable.getSiblingFile (dll.getFileName())))
            return {};
    marker.replaceWithText (version);
    return version;
}

bool preparePrefix (const Runtime& r, juce::String& log, int timeoutMs)
{
    if (r.addOn)
        return true; // 그 앱이 스스로 준비한다
    const RuntimeUse use (r.root);
    static std::mutex m; // 두 곳(검사 · 플러그인 띄우기)이 동시에 wineboot 를 돌리면 접두가 깨진다
    const std::lock_guard<std::mutex> lock (m);
   #if JUCE_ANDROID
    static bool cleaned = false;
    if (! cleaned)
    {
        cleaned = true;
        if (const auto n = killWineProcesses (r.root, true); n > 0)
        {
            log << "killed " << n << " leftover Wine processes from an earlier run\n";
            juce::Thread::sleep (300);
        }
    }
   #endif
    // wineserver 소켓 폴더의 부모 (안드로이드: 설치할 때 "/tmp/.wine-%u" 를 "./tmp/wine-%u" 로 바꿨다)
    r.winePrefix().getChildFile ("tmp").createDirectory();
   #if JUCE_ANDROID
    // 런타임 안에서 찾을 때 링크를 따라가지 않는다: 접두의 z: 는 기기의 "/" 라서, 권한이 느슨한 기기에서는 기기 전체를 뒤지느라 끝나지 않았다
    constexpr auto noLinks = juce::File::FollowSymlinks::no;
    // 예전에 설치한 묶음도 고친다 (한 번 바꾸면 다시 찾지 않는다)
    if (r.root != juce::File() && ! r.root.getChildFile (".tmp-patched").exists())
    {
        for (const auto& f : r.root.findChildFiles (juce::File::findFiles, true, "wineserver;ntdll.so", noLinks))
            if (! f.isSymbolicLink())
                replaceBytesSameLength (f, "/tmp/.wine-%u", "./tmp/wine-%u");
        r.root.getChildFile (".tmp-patched").create();
    }
    if (const auto usual = r.root.getChildFile ("wine/bin/wineserver"); ! usual.existsAsFile() || ::access (usual.getFullPathName().toRawUTF8(), X_OK) != 0)
        for (const auto& f : r.root.findChildFiles (juce::File::findFiles, true, "wineserver", noLinks))
            if (! f.isSymbolicLink() && ::access (f.getFullPathName().toRawUTF8(), X_OK) != 0)
                f.setExecutePermission (true);
   #endif
    // 들여다보기: reset-prefix 파일이 있으면 접두를 지우고 새로 만든다 (한 번만)
    if (const auto dbg = wineDebugFolder(); dbg != juce::File() && dbg.getChildFile ("reset-prefix").existsAsFile())
    {
        dbg.getChildFile ("reset-prefix").deleteFile();
        r.winePrefix().deleteRecursively();
        r.winePrefix().getChildFile ("tmp").createDirectory();
    }
    // 런타임을 새로 깔았으면 옛 접두를 새 Wine 에 맞게 고친다. 깔아 둔 플러그인과 설정은 그대로다
    const auto changed = r.winePrefix().getChildFile (updateMarker);
    const auto update = prefixNeedsUpdate (r);
    if (isPrefixReady (r) && ! update)
    {
        applyWindowsSettings (r, log);
        return true;
    }

    r.winePrefix().createDirectory();
    BridgeChild child;
    const auto cmd = niced (r.programCommand ({ "wineboot", update ? "-u" : "-i" }), r);
    if (! child.start (cmd, BridgeChild::wantStdOut | BridgeChild::wantStdErr))
    {
        log = "wineboot did not start";
        return false;
    }
    const auto started = juce::Time::getMillisecondCounter();
    juce::MemoryOutputStream out;
    std::unique_ptr<juce::FileOutputStream> dump;
    if (const auto dbg = wineDebugFolder(); dbg != juce::File())
    {
        const auto f = dbg.getChildFile ("wineboot-" + juce::Time::getCurrentTime().formatted ("%H%M%S") + ".txt");
        dump = std::make_unique<juce::FileOutputStream> (f);
        if (dump->openedOk())
            *dump << "command: " << cmd.joinIntoString (" ") << "\n";
        else
            dump.reset();
    }
    char buffer[4096];
    while (child.isRunning())
    {
        const auto n = child.readProcessOutput (buffer, (int) sizeof (buffer));
        if (n > 0 && dump != nullptr && dump->getPosition() < 300 * 1024 * 1024)
            dump->write (buffer, (size_t) n);
        if (n > 0 && out.getDataSize() > 4 * 1024 * 1024)
        {
            const auto tail = out.toString().getLastCharacters (64 * 1024);
            out.reset();
            out << tail;
        }
        if (n > 0)
            out.write (buffer, (size_t) n);
        else
            juce::Thread::sleep (200);
        if ((int) (juce::Time::getMillisecondCounter() - started) > timeoutMs)
        {
            child.kill();
            log = "wineboot timed out\n" + out.toString().getLastCharacters (1500);
            return false;
        }
    }
    // 끝난 뒤에 남은 출력도 읽는다 (금방 끝나면 위 반복에서 한 번도 못 읽었다)
    for (;;)
    {
        const auto n = child.readProcessOutput (buffer, (int) sizeof (buffer));
        if (n <= 0)
            break;
        out.write (buffer, (size_t) n);
    }
    // Box64 가 "Error initializing native libz…" 같은 줄(에뮬레이션 쪽 라이브러리로 대신 씀)을 잔뜩 찍어 진짜 오류를 가린다
    juce::StringArray lines;
    for (const auto& line : juce::StringArray::fromLines (out.toString()))
        if (! line.contains ("Error initializing native") && line.trim().isNotEmpty())
            lines.add (line);
    log = "wineboot exit " + juce::String ((int) child.getExitCode()) + " in "
          + juce::String ((juce::Time::getMillisecondCounter() - started) / 1000) + " s\n" + lines.joinIntoString ("\n").getLastCharacters (1500);
    // wineboot 가 끝나도 wineserver 가 레지스트리를 몇 초 뒤에 쓴다
    for (int i = 0; i < 100 && ! isPrefixReady (r); ++i)
        juce::Thread::sleep (200);
    changed.deleteFile(); // 고치기가 덜 되었어도 Wine 이 뜰 때 스스로 다시 해 본다: 매번 기다리게 하지 않는다
    if (isPrefixReady (r))
        applyWindowsSettings (r, log);
    return isPrefixReady (r);
}

juce::File executableFolder()
{
    // 앱이 도는 동안 바뀌지 않는다: 한 번만 알아낸다
    static const auto folder = []
    {
       #if JUCE_LINUX || JUCE_ANDROID
        // argv[0] 기준 경로는 작업 폴더가 바뀌면 틀어지므로 커널이 아는 실제 경로를 쓴다.
        const auto self = juce::File ("/proc/self/exe").getLinkedTarget();
        if (self.existsAsFile())
            return self.getParentDirectory();
       #endif
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    }();
    return folder;
}

static juce::File appFolder() { return executableFolder(); }

static juce::File envFile (const char* name)
{
    const auto v = juce::SystemStats::getEnvironmentVariable (name, {});
    return v.isNotEmpty() ? juce::File (v) : juce::File();
}

static juce::File findInPath (const juce::String& name)
{
    for (auto dir : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PATH", {}), ":", {}))
    {
        auto f = juce::File (dir).getChildFile (name);
        if (f.existsAsFile())
            return f;
    }
    return {};
}

std::vector<Runtime> findRuntimes()
{
    std::vector<Runtime> list;

   #if ! JUCE_ANDROID && ! JUCE_IOS
    {
        Runtime r;
        r.id = "native";
       #if JUCE_WINDOWS
        r.name = "Windows VST3";
        r.hostExecutable = appFolder().getChildFile ("PocketDAWBridge.exe");
        r.pluginFolders.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files/VST3"));
       #elif JUCE_MAC
        r.name = "macOS VST3";
        r.hostExecutable = appFolder().getChildFile ("PocketDAWBridge");
        r.pluginFolders.add (juce::File ("~/Library/Audio/Plug-Ins/VST3"));
        r.pluginFolders.add (juce::File ("/Library/Audio/Plug-Ins/VST3"));
       #else
        r.name = u8 ("리눅스 VST3");
        r.hostExecutable = appFolder().getChildFile ("PocketDAWBridge");
        r.pluginFolders.add (juce::File ("~/.vst3"));
        r.pluginFolders.add (juce::File ("/usr/lib/vst3"));
        r.pluginFolders.add (juce::File ("/usr/local/lib/vst3"));
        r.pluginFolders.add (juce::File ("~/.lv2"));
        r.pluginFolders.add (juce::File ("/usr/lib/lv2"));
        r.pluginFolders.add (juce::File ("/usr/local/lib/lv2"));
       #endif
        if (auto f = envFile ("POCKETDAW_BRIDGE_HOST"); f != juce::File())
            r.hostExecutable = f;
        if (! r.hostExecutable.existsAsFile())
            r.problem = u8 ("브리지 호스트(PocketDAWBridge)가 없어요");
        list.push_back (r);
    }
   #endif

   #if JUCE_LINUX
    {
        Runtime r;
        r.id = "wine";
        r.name = u8 ("Windows VST3 (Wine)");
        r.windowsPaths = true;
        r.hostExecutable = appFolder().getChildFile ("PocketDAWBridge.exe");
        if (auto f = envFile ("POCKETDAW_BRIDGE_EXE"); f != juce::File())
            r.hostExecutable = f;

        auto wine = envFile ("POCKETDAW_WINE");
        if (wine == juce::File())
            wine = findInPath ("wine");

        const auto prefix = juce::SystemStats::getEnvironmentVariable ("WINEPREFIX", juce::File ("~/.wine").getFullPathName());
        r.pluginFolders.add (juce::File (prefix).getChildFile ("drive_c/Program Files/Common Files/VST3"));
        r.pluginFolders.add (juce::File (prefix).getChildFile ("drive_c/Program Files/Common Files/LV2"));

        if (! wine.existsAsFile())
            r.problem = u8 ("Wine이 설치되어 있지 않아요");
        else
        {
            r.launcher.add (wine.getFullPathName()); // 설치 프로그램은 호스트 없이도 돌릴 수 있다
            if (! r.hostExecutable.existsAsFile())
                r.problem = u8 ("Windows용 브리지(PocketDAWBridge.exe)가 없어요");
        }
        list.push_back (r);
    }
   #endif

    // 설치한 런타임 묶음 (Wine + Box64 등)
    bool haveWindowsRuntime = false;
    for (const auto& dir : runtimesFolder().findChildFiles (juce::File::findDirectories, false))
    {
        juce::String error;
        if (auto r = loadRuntimeManifest (dir.getChildFile ("runtime.json"), error))
        {
            haveWindowsRuntime = haveWindowsRuntime || r->windowsPaths;
            list.push_back (*r);
        }
    }

   #if JUCE_ANDROID
    if (! edition::windowsHere)
    {
        // 이 앱은 Windows 플러그인을 스스로 돌리지 않는다: 따로 까는 앱이 있으면 그 앱이 돌린다
        if (const auto s = addon::status(); s.stage != addon::Stage::missing)
        {
            Runtime r;
            r.id = "addon";
            r.name = u8 ("Windows 플러그인 앱");
            r.windowsPaths = true;
            r.addOn = true;
            r.hasScreen = true;
            if (s.stage != addon::Stage::ready)
                r.problem = s.stage == addon::Stage::notAllowed ? u8 ("Windows 플러그인 앱에서 이 앱을 허락해 주세요")
                                                                : s.text.isNotEmpty() ? s.text : u8 ("Windows 플러그인 앱을 기다리는 중이에요");
            list.push_back (r);
        }
    }
    else if (! haveWindowsRuntime)
    {
        Runtime r;
        r.id = "wine";
        r.name = u8 ("Windows VST3 (Wine + Box64)");
        r.windowsPaths = true;
        r.problem = u8 ("Wine 런타임 묶음(.zip)을 설치해 주세요");
        list.push_back (r);
    }
   #else
    juce::ignoreUnused (haveWindowsRuntime);
   #endif

    // PC 브리지 (설정에서 짝지은 PC)
    if (const auto pc = loadPcConfig(); pc.isSet())
    {
        Runtime r;
        r.id = "pc";
        r.name = u8 ("PC 브리지 (") + (pc.name.isNotEmpty() ? pc.name : pc.host) + ")";
        r.remoteHost = pc.host;
        r.remotePort = pc.port;
        r.remoteCode = pc.code;
        r.remoteLatencyMs = pc.latencyMs;
        list.push_back (r);
    }

    // 플러그인 추가 화면으로 받아 둔 플러그인과 설치 프로그램으로 설치한 플러그인도 늘 검사한다 (PC 브리지는 PC가 검사)
    const auto installedLocations = rememberedPluginLocations();
    for (auto& r : list)
    {
        if (r.isRemote() || r.addOn)
            continue;
        r.pluginFolders.addIfNotAlreadyThere (userPluginsFolder (r.windowsPaths));
        if (r.windowsPaths)
            for (const auto& f : installedLocations)
                r.pluginFolders.addIfNotAlreadyThere (f);
    }

    return list;
}

juce::File nativeLibraryFolder()
{
    // 앱이 도는 동안 바뀌지 않는다: 한 번만 알아낸다.
    // (안드로이드에서 /proc/self/maps 는 수천 줄이라 한 번 읽는 데 20 ms 쯤 든다. 전에는 runtime.json 의 값 하나를 풀 때마다 읽어서
    //  findRuntimes() 한 번이 300~450 ms, 프로젝트를 열거나 브라우저 · 플러그인 추가를 열 때마다 화면이 1초 넘게 멈췄다)
    static const auto folder = []
    {
       #if JUCE_ANDROID
        // 앱의 .so가 매핑된 경로에서 lib 폴더를 찾는다 (/data/app/.../lib/arm64).
        juce::StringArray maps;
        juce::File ("/proc/self/maps").readLines (maps);
        for (const auto& line : maps)
        {
            const auto path = line.fromFirstOccurrenceOf ("/", true, false).trim();
            if (path.startsWith ("/data/app/") && path.endsWith (".so") && path.contains ("/lib/"))
                return juce::File (path).getParentDirectory();
        }
       #endif
        return executableFolder();
    }();
    return folder;
}

std::optional<Runtime> windowsProgramRunner()
{
    std::optional<Runtime> fallback;
    for (const auto& r : findRuntimes())
    {
        if (! r.windowsPaths || r.launcher.isEmpty())
            continue;
        if (r.isAvailable())
            return r;
        if (! fallback)
            fallback = r; // 호스트는 없어도 Wine은 있다
    }
    return fallback;
}

static juce::File pluginLocationsFile()
{
    return userPluginsFolder (true).getParentDirectory().getChildFile ("installed-locations.txt");
}

juce::Array<juce::File> rememberedPluginLocations()
{
    juce::Array<juce::File> out;
    juce::StringArray lines;
    pluginLocationsFile().readLines (lines);
    for (const auto& l : lines)
        if (l.trim().isNotEmpty() && juce::File::isAbsolutePath (l.trim()) && juce::File (l.trim()).exists())
        {
            const juce::File f (l.trim());
            // Wine 의 LV2 규격 묶음(.ttl 뿐)처럼 플러그인이 아닌 것은 건너뛴다 (예전 설치가 잘못 기억한 것: 검사가 쏟아졌다)
            if (f.isDirectory() && f.hasFileExtension ("lv2") && f.findChildFiles (juce::File::findFiles, true, "*.dll;*.so").isEmpty())
                continue;
            out.addIfNotAlreadyThere (f);
        }
    return out;
}

void rememberPluginLocations (const juce::Array<juce::File>& files)
{
    auto all = rememberedPluginLocations();
    for (const auto& f : files)
        all.addIfNotAlreadyThere (f);
    juce::StringArray lines;
    for (const auto& f : all)
        lines.add (f.getFullPathName());
    pluginLocationsFile().getParentDirectory().createDirectory();
    pluginLocationsFile().replaceWithText (lines.joinIntoString ("\n") + "\n");
}

void forgetPluginLocation (const juce::File& f)
{
    auto all = rememberedPluginLocations();
    all.removeAllInstancesOf (f);
    juce::StringArray lines;
    for (const auto& x : all)
        lines.add (x.getFullPathName());
    pluginLocationsFile().replaceWithText (lines.joinIntoString ("\n") + (lines.isEmpty() ? "" : "\n"));
}

juce::File userPluginsFolder (bool windows)
{
    return folders::plugins (windows);
}

juce::File runtimesFolder()
{
    if (auto f = envFile ("POCKETDAW_RUNTIMES"); f != juce::File())
        return f;

    return folders::runtimes();
}

std::optional<Runtime> loadRuntimeManifest (const juce::File& json, juce::String& error)
{
    if (! json.existsAsFile())
    {
        error = "runtime.json not found";
        return {};
    }

    const auto v = juce::JSON::parse (json);
    if (! v.isObject())
    {
        error = "runtime.json is not valid JSON";
        return {};
    }

    const auto root = json.getParentDirectory();
    const auto expand = [&] (const juce::String& text)
    {
        if (! text.containsChar ('{'))
            return text;
        return text.replace ("{root}", root.getFullPathName())
                   .replace ("{nativeLibs}", nativeLibraryFolder().getFullPathName())
                   .replace ("{appDir}", executableFolder().getFullPathName())
                   .replace ("{home}", juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName());
    };

    Runtime r;
    r.root = root;
    r.id = v["id"].toString();
    r.name = v["name"].toString();
    r.windowsPaths = (bool) v["windowsPaths"];
    r.hostExecutable = juce::File (expand (v["host"].toString()));
    if (r.id.isEmpty() || r.hostExecutable == juce::File())
    {
        error = "runtime.json needs id and host";
        return {};
    }
    if (r.name.isEmpty())
        r.name = r.id;

    if (auto* arr = v["launcher"].getArray())
        for (const auto& a : *arr)
            r.launcher.add (expand (a.toString()));

    if (auto* obj = v["env"].getDynamicObject())
        for (const auto& p : obj->getProperties())
            r.env.add (p.name.toString() + "=" + expand (p.value.toString()));

    if (auto* screen = v["screen"].getDynamicObject())
    {
        r.hasScreen = true;
        if (auto* obj = screen->getProperty ("env").getDynamicObject())
            for (const auto& p : obj->getProperties())
                r.screenEnv.add (p.name.toString() + "=" + expand (p.value.toString()));
    }

    if (auto* arr = v["pluginFolders"].getArray())
        for (const auto& a : *arr)
            r.pluginFolders.add (juce::File (expand (a.toString())));

    // 돌릴 수 있는 바이너리 종류. 적지 않은 옛 묶음은 Windows면 x64·x86, 아니면 이 기기와 같은 종류로 본다.
    if (auto* arr = v["archs"].getArray())
        for (const auto& a : *arr)
            r.archs.add (a.toString());
    if (r.archs.isEmpty())
        r.archs = r.windowsPaths ? juce::StringArray { "windows-x64", "windows-x86" } : juce::StringArray { "native" };

    // 꼭 있어야 하는 파일 (Box64 등)
    juce::StringArray required;
    required.add (r.hostExecutable.getFullPathName());
    if (auto* arr = v["requires"].getArray())
        for (const auto& a : *arr)
            required.add (expand (a.toString()));

    for (const auto& path : required)
        if (! juce::File (path).exists())
            r.problem = u8 ("런타임에 필요한 파일이 없어요: ") + juce::File (path).getFileName();

    return r;
}

bool patchRootPlaceholder (const juce::File& file, const juce::File& root, juce::String& error)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
    {
        error = u8 ("바꿀 파일이 없어요: ") + file.getFileName();
        return false;
    }

    const juce::String placeholder (rootPlaceholder);
    const auto rootPath = root.getFullPathName();
    if (rootPath.length() > placeholder.length())
    {
        error = u8 ("설치 경로가 너무 길어요");
        return false;
    }

    const auto replacement = rootPath + juce::String::repeatedString ("/", placeholder.length() - rootPath.length());
    const auto* p = placeholder.toRawUTF8();
    const auto n = (size_t) placeholder.getNumBytesAsUTF8();
    auto* bytes = static_cast<char*> (data.getData());
    int count = 0;
    for (size_t i = 0; i + n <= data.getSize(); ++i)
    {
        if (std::memcmp (bytes + i, p, n) == 0)
        {
            std::memcpy (bytes + i, replacement.toRawUTF8(), n);
            ++count;
            i += n - 1;
        }
    }

    if (count > 0 && ! file.replaceWithData (data.getData(), data.getSize()))
    {
        error = u8 ("파일을 고치지 못했어요: ") + file.getFileName();
        return false;
    }
    file.setExecutePermission (true);
    return true;
}

/** 런타임 폴더 지우기. Wine 은 접두 안에 쓰기 금지 폴더를 만들기도 해서 (그러면 안의 파일을 못 지운다) 먼저 쓰기 권한을 돌려놓는다. */
static void clearRuntimeFolder (const juce::File& dir)
{
    if (! dir.exists() && ! dir.isSymbolicLink())
        return;
   #if ! JUCE_WINDOWS
    if (! dir.isSymbolicLink())
        for (const auto& d : dir.findChildFiles (juce::File::findDirectories, true, "*", juce::File::FollowSymlinks::no))
            if (! d.isSymbolicLink())
                ::chmod (d.getFullPathName().toRawUTF8(), 0700);
    ::chmod (dir.getFullPathName().toRawUTF8(), 0700);
   #endif
    dir.deleteRecursively (false);
}

static juce::File runtimeTarget (const juce::String& folderName) { return runtimesFolder().getChildFile (juce::File::createLegalFileName (folderName)); }
static juce::File readyFolder (const juce::File& target) { return target.getSiblingFile (target.getFileName() + ".ready"); }

bool unpackRuntime (juce::InputStream& zipData, const juce::String& folderName, const juce::String& version, juce::String& error)
{
    juce::ZipFile zip (zipData);
    if (zip.getNumEntries() == 0)
    {
        error = u8 ("zip 파일을 읽지 못했어요");
        return false;
    }

    // runtime.json이 있는 위치 (묶음 맨 위 또는 폴더 하나 아래)
    juce::String prefix;
    bool found = false;
    for (int i = 0; i < zip.getNumEntries() && ! found; ++i)
    {
        const auto name = zip.getEntry (i)->filename.replaceCharacter ('\\', '/');
        if (name == "runtime.json" || (name.endsWith ("/runtime.json") && name.dropLastCharacters (13).indexOfChar ('/') < 0))
        {
            prefix = name.dropLastCharacters (12);
            found = true;
        }
    }
    if (! found)
    {
        error = u8 ("묶음 안에 runtime.json이 없어요");
        return false;
    }

    const auto target = runtimeTarget (folderName);
    const auto temp = target.getSiblingFile (target.getFileName() + ".installing");
    temp.deleteRecursively();
    if (! temp.createDirectory())
    {
        error = u8 ("런타임 폴더를 만들지 못했어요");
        return false;
    }

    // 하나씩 푼다: 심볼릭 링크(wine/bin 의 링크 · .so 버전 링크)는 직접 만든다.
    // JUCE 의 File::createSymbolicLink 는 안드로이드에서 늘 실패해서 묶음 설치가 첫 링크에서 멈췄다 ("Failed to create symbolic link: wine").
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        const auto* entry = zip.getEntry (i);
        if (entry == nullptr)
            continue;
        const auto name = entry->filename.replaceCharacter ('\\', '/');
        if (name.contains ("../") || name.startsWithChar ('/'))
            continue; // 묶음 밖으로 나가는 이름은 건너뛴다
        if (entry->isSymbolicLink)
        {
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            const auto linkTarget = in != nullptr ? in->readEntireStreamAsString() : juce::String();
            const auto link = temp.getChildFile (name);
            link.getParentDirectory().createDirectory();
            if (linkTarget.isEmpty() || ! makeSymlink (link, linkTarget))
            {
                error = u8 ("링크를 만들지 못했어요: ") + name;
                temp.deleteRecursively();
                return false;
            }
            continue;
        }
        if (auto r = zip.uncompressEntry (i, temp, true); r.failed())
        {
            error = r.getErrorMessage();
            temp.deleteRecursively();
            return false;
        }
       #if ! JUCE_WINDOWS
        // zip 에 적힌 유닉스 권한(실행 비트)을 그대로: lib/wine/x86_64-unix/wine 처럼 확장자 없는 실행 파일이
        // 실행 권한 없이 풀려 Box64 가 "is not an executable file" 로 멈췄다
        if (const auto mode = (entry->externalFileAttributes >> 16) & 0777; mode != 0 && ! name.endsWithChar ('/'))
            ::chmod (temp.getChildFile (name).getFullPathName().toRawUTF8(), (mode_t) (mode | 0600));
       #endif
    }

    // 실행 권한 (zip은 권한을 잃기 쉽다). 안드로이드에선 어차피 Box64가 읽어서 돌린다.
    const auto unpacked = prefix.isEmpty() ? temp : temp.getChildFile (prefix.dropLastCharacters (1));
    for (const auto& f : unpacked.findChildFiles (juce::File::findFiles, true))
    {
        if (f.isSymbolicLink())
            continue;
        bool elf = false;
        if (! f.hasFileExtension ("dll;exe;so;json;txt;nls;reg;inf"))
            if (juce::FileInputStream in (f); in.openedOk())
            {
                char magic[4] = {};
                elf = in.read (magic, 4) == 4 && magic[0] == 0x7f && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F';
            }
        if (elf || f.getParentDirectory().getFileName() == "bin" || f.hasFileExtension ("exe;so") || f.getFileName().contains (".so."))
            f.setExecutePermission (true);
    }

   #if JUCE_ANDROID
    // 안드로이드에는 /tmp 가 없다: Wine 은 서버 소켓 폴더를 "/tmp/.wine-<uid>" 로 박아 두어 wineserver 가
    // "mkdir /tmp/.wine-…: No such file" 로 멈췄다. 같은 길이의 상대 경로 "./tmp/wine-<uid>" 로 바꾼다
    // (wineserver 와 ntdll 모두 그 경로를 만들 때 WINEPREFIX 폴더 안에 있으므로 접두/tmp/wine-<uid> 가 된다).
    for (const auto& f : unpacked.findChildFiles (juce::File::findFiles, true, "wineserver;ntdll.so"))
        if (! f.isSymbolicLink())
            replaceBytesSameLength (f, "/tmp/.wine-%u", "./tmp/wine-%u");
   #endif

    // 묶음 안 실행 파일에 박아 둔 자리표시 경로(ELF 인터프리터·RPATH)를 실제 설치 경로로 바꾼다.
    // 같은 길이여야 해서 남는 자리는 '/'로 채운다 (경로에서 '//'는 '/'와 같다).
    if (auto manifest = juce::JSON::parse (unpacked.getChildFile ("runtime.json")); auto* list = manifest["patchRoot"].getArray())
        for (const auto& rel : *list)
            if (! patchRootPlaceholder (unpacked.getChildFile (rel.toString()), target, error))
            {
                temp.deleteRecursively();
                return false;
            }
    if (version.isNotEmpty())
        unpacked.getChildFile (runtimeVersionFile).replaceWithText (version);

    // 다 푼 것만 .ready 로: 중간에 앱이 꺼져도 반쪽짜리가 쓰이지 않는다
    const auto ready = readyFolder (target);
    clearRuntimeFolder (ready);
    const auto moved = unpacked.moveFileTo (ready);
    temp.deleteRecursively();
    if (! moved)
        error = u8 ("런타임을 옮기지 못했어요");
    return moved;
}

juce::String readyRuntimeVersion (const juce::String& folderName)
{
    return readyFolder (runtimeTarget (folderName)).getChildFile (runtimeVersionFile).loadFileAsString().trim();
}

RuntimeSwap swapInRuntime (const juce::String& folderName, juce::String& error)
{
    const auto target = runtimeTarget (folderName), ready = readyFolder (target);
    if (! ready.getChildFile ("runtime.json").existsAsFile())
        return RuntimeSwap::nothing;

    // 이 잠금을 잡고 있는 동안은 새 플러그인이 뜨지 못한다 (폴더 이름만 바꾸므로 잠깐이다)
    const std::lock_guard<std::mutex> lock (runtimeLock);
    if (runtimeUsers[target.getFullPathName()] > 0)
        return RuntimeSwap::inUse;
    // 놀고 있는 wineserver 도 끝낸다: 새 Wine 이 옛 wineserver 에 붙으면 판이 달라 뜨지 않는다
    if (killWineProcesses (target, false) > 0)
        juce::Thread::sleep (300);

    const auto aside = target.getSiblingFile (target.getFileName() + ".old-" + juce::String (juce::Time::currentTimeMillis()));
    const auto had = target.exists();
    if (had && ! target.moveFileTo (aside))
    {
        error = u8 ("예전 런타임을 치우지 못했어요");
        return RuntimeSwap::failed;
    }
    if (! ready.moveFileTo (target))
    {
        error = u8 ("런타임을 옮기지 못했어요");
        if (had)
            aside.moveFileTo (target);
        return RuntimeSwap::failed;
    }
    // 깔아 둔 Windows 플러그인 · 프리셋 · 인증은 접두(가짜 C: 드라이브) 안에 있다: 새 런타임으로 그대로 옮긴다
    for (const auto* keep : { "prefix", "home" })
    {
        const auto old = aside.getChildFile (keep), fresh = target.getChildFile (keep);
        if (! old.isDirectory() || old.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
            continue;
        fresh.deleteRecursively (false);
        if (! old.moveFileTo (fresh))
        {
            // 하나라도 못 옮기면 옛것으로 되돌린다 (플러그인을 잃지 않게)
            error = u8 ("깔아 둔 Windows 플러그인을 옮기지 못해 예전 런타임을 그대로 둬요");
            if (juce::String (keep) == "home" && ! aside.getChildFile ("prefix").exists())
                target.getChildFile ("prefix").moveFileTo (aside.getChildFile ("prefix"));
            target.moveFileTo (aside.getSiblingFile (aside.getFileName() + "-new"));
            aside.moveFileTo (target);
            return RuntimeSwap::failed;
        }
    }
    if (target.getChildFile ("prefix/drive_c").isDirectory())
        target.getChildFile ("prefix").getChildFile (updateMarker).create();
    return RuntimeSwap::done;
}

void removeOldRuntimes()
{
    for (const auto& old : runtimesFolder().findChildFiles (juce::File::findDirectories, false, "*.old-*"))
        clearRuntimeFolder (old);
}

juce::String installRuntime (juce::InputStream& zipData, const juce::String& folderName, juce::String& error)
{
    if (! unpackRuntime (zipData, folderName, {}, error))
        return {};
    switch (swapInRuntime (folderName, error))
    {
        case RuntimeSwap::inUse:
            error = u8 ("받아 뒀어요. 앱을 다시 켜면 깔려요 (지금은 Windows 플러그인이 열려 있어요)");
            return {};
        case RuntimeSwap::nothing:
        case RuntimeSwap::failed:
            return {};
        case RuntimeSwap::done:
            break;
    }
    removeOldRuntimes();
    const auto r = loadRuntimeManifest (runtimeTarget (folderName).getChildFile ("runtime.json"), error);
    return r ? r->id : juce::String();
}

std::optional<Runtime> runtimeForArch (const juce::String& archKey)
{
    // "native" = 이 앱과 같은 OS·CPU의 플러그인 (데스크톱 리눅스의 .so 등)
   #if JUCE_ANDROID
    const juce::String hostKey = "android";
   #elif JUCE_LINUX && (defined (__aarch64__))
    const juce::String hostKey = "linux-arm64";
   #elif JUCE_LINUX
    const juce::String hostKey = "linux-x64";
   #else
    const juce::String hostKey = "other";
   #endif
    for (auto& r : findRuntimes())
        if (r.isAvailable() && (r.archs.contains (archKey) || (archKey == hostKey && r.archs.contains ("native"))))
            return r;
    return {};
}

std::optional<Runtime> findRuntime (const juce::String& id)
{
    for (auto& r : findRuntimes())
        if (r.id == id)
            return r;
    return {};
}

juce::String makeIdentifier (const juce::String& runtimeId, const juce::File& pluginFile)
{
    return "bridge:" + runtimeId + "|" + pluginFile.getFullPathName();
}

bool parseIdentifier (const juce::String& identifier, juce::String& runtimeId, juce::File& pluginFile)
{
    if (! identifier.startsWith ("bridge:") || ! identifier.contains ("|"))
        return false;

    runtimeId = identifier.fromFirstOccurrenceOf ("bridge:", false, false).upToFirstOccurrenceOf ("|", false, false);
    pluginFile = juce::File (identifier.fromFirstOccurrenceOf ("|", false, false));
    return runtimeId.isNotEmpty();
}

static juce::PluginDescription toBridged (juce::PluginDescription d, const Runtime& r, const juce::File& file)
{
    d.pluginFormatName = formatName;
    d.fileOrIdentifier = makeIdentifier (r.id, file);
    return d;
}

static juce::PluginDescription toHost (juce::PluginDescription d, const Runtime& r, const juce::File& file)
{
    // 원래 형식: .vst3 → VST3, .lv2 → LV2 (호스트가 묶음을 읽고 이름으로 고른다), 그 밖(.dll·.so) → VST2 (JUCE 이름 "VST")
    d.pluginFormatName = file.hasFileExtension ("vst3") ? "VST3" : file.hasFileExtension ("lv2") ? "LV2" : "VST";
    d.fileOrIdentifier = r.toHostPath (file);
    return d;
}

//==============================================================================
// 검사
static juce::Array<juce::PluginDescription> scanOne (const Runtime& r, const juce::File& plugin, int timeoutMs, juce::String& error)
{
    const auto out = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getNonexistentChildFile ("pocketdaw-scan", ".xml");
    const RuntimeUse use (r.root);
    BridgeChild child;
    const auto dbg = wineDebugFolder();
    if (! child.start (niced (r.command ({ "--scan", r.toHostPath (plugin), "--out", r.toHostPath (out) }), r),
                       dbg != juce::File() ? BridgeChild::wantStdOut | BridgeChild::wantStdErr : 0))
    {
        error = u8 ("브리지를 실행하지 못했어요");
        return {};
    }

    bool finished = true;
    if (dbg != juce::File())
    {
        // 들여다보기: 검사 출력 전체를 남긴다
        juce::FileOutputStream dump (dbg.getChildFile ("scan-" + juce::Time::getCurrentTime().formatted ("%H%M%S") + ".txt"));
        const auto started = juce::Time::getMillisecondCounter();
        char buffer[4096];
        for (;;)
        {
            const auto running = child.isRunning();
            const auto n = child.readProcessOutput (buffer, (int) sizeof (buffer));
            if (n > 0 && dump.openedOk() && dump.getPosition() < 300 * 1024 * 1024)
                dump.write (buffer, (size_t) n);
            if (! running && n <= 0)
                break;
            if ((int) (juce::Time::getMillisecondCounter() - started) > timeoutMs)
            {
                finished = false;
                break;
            }
            if (n <= 0)
                juce::Thread::sleep (50);
        }
    }
    else
    {
        finished = child.waitForProcessToFinish (timeoutMs);
    }

    if (! finished)
    {
        child.kill();
        error = u8 ("검사 시간이 너무 오래 걸려요");
        out.deleteFile();
        return {};
    }

    juce::Array<juce::PluginDescription> found;
    if (auto xml = juce::parseXML (out))
    {
        for (auto* e : xml->getChildIterator())
        {
            juce::PluginDescription d;
            if (d.loadFromXml (*e))
                found.add (toBridged (d, r, plugin));
        }
    }
    out.deleteFile();

    if (found.isEmpty())
        error = u8 ("플러그인을 찾지 못했어요 (코드 ") + juce::String ((int) child.getExitCode()) + ")";

    return found;
}

ScanResult scan (te::Engine& engine, const Runtime& r, const juce::File& target, int timeoutMs)
{
    ScanResult result;
    if (! r.isAvailable())
    {
        result.failed.add (r.problem);
        return result;
    }

    // Wine: 처음이면 접두부터 (검사마다 시간 제한 안에서 접두를 만들다 시간이 다 가서 '오래 걸려요'로 실패했다)
    if (juce::String log; ! preparePrefix (r, log))
    {
        // 예전 런타임 묶음(32비트 wine 이 든 것)은 Box64 에서 접두를 못 만든다: 새 묶음을 받게 알린다
        if (log.contains ("BOX32") || log.contains ("i386-unix"))
            result.failed.add (u8 ("이 런타임 묶음은 예전 것이라 이 기기에서 Windows 를 준비하지 못해요. 새 런타임 묶음(wow64)을 받아 다시 설치해 주세요"));
        else
            result.failed.add (u8 ("Windows 런타임 준비(wineboot)가 끝나지 않았어요: ") + log.upToFirstOccurrenceOf ("\n", false, false));
        return result;
    }

    // VST3 (.vst3 파일·묶음), VST2 (Windows .dll / 이 기기 .so, 브리지 호스트가 FST 헤더로 연다), LV2 (.lv2 묶음)
    const auto vst2Ext = r.windowsPaths ? juce::String ("dll") : juce::String ("so");
    juce::Array<juce::File> plugins;
    if (target.hasFileExtension ("vst3") || target.hasFileExtension ("lv2") || target.hasFileExtension (vst2Ext))
        plugins.add (target);
    else
        for (const auto& entry : juce::RangedDirectoryIterator (target, true, "*.vst3;*.lv2;*." + vst2Ext,
                                                                juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
        {
            // 묶음(폴더) 안의 .vst3·.so·.dll은 다시 세지 않는다.
            const auto f = entry.getFile();
            const auto sep = juce::String (juce::File::getSeparatorChar());
            if (f.getFullPathName().containsIgnoreCase (".vst3" + sep) || f.getParentDirectory().getFullPathName().containsIgnoreCase (".vst3")
                || f.getFullPathName().containsIgnoreCase (".lv2" + sep))
                continue;
            if (f.hasFileExtension ("lv2") && ! f.isDirectory())
                continue;
            if (f.hasFileExtension (vst2Ext) && f.isDirectory())
                continue;
            plugins.add (f);
        }

    auto& list = engine.getPluginManager().knownPluginList;
    for (const auto& p : plugins)
    {
        juce::String error;
        const auto found = scanOne (r, p, timeoutMs, error);
        if (found.isEmpty())
            result.failed.add (p.getFileName() + ": " + error);

        for (const auto& d : found)
        {
            // 같은 플러그인을 다시 검사하면 이전 항목을 바꾼다.
            for (const auto& existing : list.getTypes())
                if (existing.fileOrIdentifier == d.fileOrIdentifier && existing.uniqueId == d.uniqueId)
                    list.removeType (existing);

            list.addType (d);
            result.found.add (d);
        }
    }
    writeKnownPlugins (engine);
    return result;
}

//==============================================================================
// 다른 앱과 (AddOn.h · HostSide.cpp)
juce::File knownPluginsFile() { return userPluginsFolder (true).getParentDirectory().getChildFile ("windows-plugins.xml"); }

void writeKnownPlugins (te::Engine& engine)
{
    if (! edition::windowsHere)
        return;
    juce::XmlElement xml ("PLUGINS");
    for (const auto& d : knownBridgedPlugins (engine))
    {
        juce::String runtimeId;
        juce::File file;
        if (! d.fileOrIdentifier.startsWith ("bridge:pc|") && parseIdentifier (d.fileOrIdentifier, runtimeId, file) && file.exists())
            xml.addChildElement (d.createXml().release());
    }
    const auto text = xml.toString();
    if (knownPluginsFile().loadFileAsString() != text)
        knownPluginsFile().replaceWithText (text);
}

int registerAddOnPlugins (te::Engine& engine, const juce::String& text)
{
    auto& list = engine.getPluginManager().knownPluginList;
    juce::Array<juce::PluginDescription> fresh;
    if (const auto xml = juce::parseXML (text))
        for (auto* e : xml->getChildIterator())
        {
            juce::PluginDescription d;
            juce::String runtimeId;
            juce::File file;
            if (! d.loadFromXml (*e) || ! parseIdentifier (d.fileOrIdentifier, runtimeId, file))
                continue;
            d.fileOrIdentifier = makeIdentifier ("addon", file);
            d.pluginFormatName = formatName;
            fresh.add (d);
        }
    for (const auto& existing : list.getTypes())
        if (existing.fileOrIdentifier.startsWith ("bridge:addon|"))
            list.removeType (existing);
    for (const auto& d : fresh)
        list.addType (d);
    return fresh.size();
}

#if ! JUCE_WINDOWS
namespace
{
    struct Lent
    {
        juce::CriticalSection lock;
        std::map<int, std::unique_ptr<BridgeChild>> hosts;
        int last = 0;
    };
    Lent& lent() { static Lent l; return l; }
}

int startHostForOthers (int port, juce::String& error)
{
    std::optional<Runtime> r;
    for (const auto& x : findRuntimes())
        if (x.windowsPaths && ! x.addOn && x.isAvailable())
            r = x;
    if (! r)
    {
        error = "no runtime";
        return 0;
    }
    if (juce::String log; ! preparePrefix (*r, log))
    {
        error = "wineboot: " + log.upToFirstOccurrenceOf ("\n", false, false);
        return 0;
    }
    auto child = std::make_unique<BridgeChild>();
    if (! child->start (r->command ({ "--connect", juce::String (port) }), 0))
    {
        error = "fork";
        return 0;
    }
    auto& l = lent();
    const juce::ScopedLock sl (l.lock);
    // 끝난 것은 치운다 (번호는 다시 쓰지 않는다)
    for (auto it = l.hosts.begin(); it != l.hosts.end();)
        it = it->second->isRunning() ? std::next (it) : l.hosts.erase (it);
    l.hosts[++l.last] = std::move (child);
    return l.last;
}

std::optional<int> hostForOthersExit (int id)
{
    auto& l = lent();
    const juce::ScopedLock sl (l.lock);
    const auto it = l.hosts.find (id);
    if (it == l.hosts.end())
        return 255;
    return it->second->isRunning() ? std::nullopt : std::optional<int> ((int) it->second->getExitCode());
}

void killHostForOthers (int id)
{
    auto& l = lent();
    const juce::ScopedLock sl (l.lock);
    if (const auto it = l.hosts.find (id); it != l.hosts.end())
        it->second->kill();
}

Lending lending()
{
    auto& l = lent();
    const juce::ScopedLock sl (l.lock);
    Lending out;
    out.started = l.last;
    for (const auto& [id, host] : l.hosts)
        out.running += host->isRunning() ? 1 : 0;
    return out;
}
#else
int startHostForOthers (int, juce::String&) { return 0; }
Lending lending() { return {}; }
std::optional<int> hostForOthersExit (int) { return 255; }
void killHostForOthers (int) {}
#endif

juce::Array<juce::PluginDescription> knownBridgedPlugins (te::Engine& engine)
{
    juce::Array<juce::PluginDescription> result;
    for (const auto& d : engine.getPluginManager().knownPluginList.getTypes())
        if (d.pluginFormatName == formatName)
            result.add (d);
    return result;
}

void registerFormat (te::Engine& engine)
{
   #if JUCE_LINUX
    // Wine이 표준 출력에 쏟는 진단 메시지를 끈다 (이미 정해 두었으면 그대로).
    ::setenv ("WINEDEBUG", "-all", 0);
   #endif
    engine.getPluginManager().pluginFormatManager.addFormat (std::make_unique<BridgeFormat> (engine));
}

//==============================================================================
/** 답이 없는 Wine 프로세스의 스레드마다 무엇을 기다리는지 기기 로그에 남긴다 (adb logcat -s PulseHang).
    기기에서만 멈추는 플러그인은 여기서 되살려 볼 수 없어서, 멈춘 그 자리에서 적어 두어야 까닭을 안다. 실행 한 번에 네 번까지. */
static void logWaitingThreads (const juce::String& what)
{
   #if JUCE_LINUX || JUCE_ANDROID
    static std::atomic<int> reports { 0 };
    if (++reports > 4)
        return;
    const auto say = [] (const juce::String& line)
    {
       #if JUCE_ANDROID
        __android_log_print (ANDROID_LOG_WARN, "PulseHang", "%s", line.toRawUTF8());
       #else
        juce::Logger::writeToLog ("PulseHang: " + line);
       #endif
    };
    say (what);
    const auto me = juce::String ((int) getpid());
    int lines = 0;
    for (const auto& proc : juce::RangedDirectoryIterator (juce::File ("/proc"), false, "*", juce::File::findDirectories))
    {
        const auto pid = proc.getFile().getFileName();
        if (! pid.containsOnly ("0123456789") || pid == me)
            continue;
        const auto cmd = proc.getFile().getChildFile ("cmdline").loadFileAsString();
        if (! cmd.containsIgnoreCase ("wine") && ! cmd.containsIgnoreCase ("PocketDAWBridge"))
            continue;
        for (const auto& task : juce::RangedDirectoryIterator (proc.getFile().getChildFile ("task"), false, "*", juce::File::findDirectories))
        {
            const auto dir = task.getFile();
            const auto read = [&dir] (const char* name) { return dir.getChildFile (name).loadFileAsString().trim(); };
            const auto call = juce::StringArray::fromTokens (read ("syscall"), " ", {});
            juce::String fd;
            // 읽기 · 쓰기 · 소켓이면 무엇에 대고 기다리는지 (arm64 · x86_64 의 read, write, sendmsg, recvmsg)
            if (call.size() > 2 && juce::StringArray { "63", "64", "211", "212", "0", "1", "46", "47" }.contains (call[0]))
                fd = " fd " + proc.getFile().getChildFile ("fd/" + juce::String (call[1].getHexValue64())).getLinkedTarget().getFileName();
            say (pid + "/" + dir.getFileName() + " " + read ("comm") + " " + read ("stat").fromLastOccurrenceOf (")", false, false).trim().substring (0, 1)
                 + " " + read ("wchan") + " " + call.joinIntoString (" ", 0, 4) + fd);
            if (++lines > 160)
                return;
        }
    }
   #else
    juce::ignoreUnused (what);
   #endif
}

/** 호스트에 보낸 부탁 하나와 그 답. */
struct PendingReply
{
    int id = 0;
    juce::WaitableEvent done { true };
    juce::ValueTree reply;
    bool late = false; // 기다리던 쪽이 이미 포기했다
    /** 답이 오면 연결 스레드에서 부른다. 포기한 뒤에 와도 부른다 (late): 늦게 온 상태 · 준비됐다는 답도 쓸모가 있다. */
    std::function<void (const juce::ValueTree&, bool late)> onReply;
};

/** 플러그인을 지우면 그 프로세스가 스스로 끝나기를 기다리고, 끝나지 않으면 끊는다. 화면 스레드에서 지운 것은 뒤에서 기다린다:
    기다리는 동안 (느린 기기에서는 1초 가까이) 화면이 멈췄다. 런타임은 그때까지 쓰는 중이다. */
namespace leaving
{
    static std::atomic<int> count { 0 };

    static void wait (BridgeChild& child)
    {
        if (child.waitForProcessToFinish (1500))
            return;
        child.kill();
        child.waitForProcessToFinish (500);
    }

    static void seeOff (std::shared_ptr<BridgeChild> child, std::shared_ptr<RuntimeUse> use)
    {
        if (! child->isRunning())
            return;
        ++count;
        const auto behind = juce::MessageManager::existsAndIsCurrentThread() && juce::Thread::launch ([child, use]() mutable
        {
            wait (*child);
            child.reset();
            use.reset();
            --count;
        });
        if (behind)
            return;
        wait (*child);
        --count;
    }
}

bool waitForLeavingHosts (int timeoutMs)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax (0, timeoutMs);
    while (leaving::count.load() > 0)
    {
        if (juce::Time::getMillisecondCounter() >= until)
            return false;
        juce::Thread::sleep (10);
    }
    return true;
}

/** 호스트 프로세스 하나: 실행, 제어 연결, 공유 메모리. */
class Process
{
public:
    using Ticket = std::shared_ptr<PendingReply>;
    using OnReply = std::function<void (const juce::ValueTree&, bool late)>;

    ~Process()
    {
        quitting_ = true;
        if (link_ != nullptr && link_->isConnected())
        {
            juce::ValueTree q (pdbridge::msg::quit);
            send (q);
        }

        unregisterFromPool();
        server_.stop();
        audio_.reset();
        link_.reset();
        shm_.reset();
        lent_.reset();
        shmFile_.deleteFile();
        // 같은 Wine 프로세스를 다른 플러그인이 아직 쓰면 프로세스는 그대로 둔다 (그 연결만 끝났다)
        if (child_.use_count() == 1)
            leaving::seeOff (std::move (child_), std::move (use_));
    }

    static std::unique_ptr<Process> launch (const Runtime& r, juce::String& error, int timeoutMs)
    {
        std::unique_ptr<Process> p (new Process());
        p->use_ = std::make_shared<RuntimeUse> (r.root);
        if (r.addOn && ! addon::connect (15000))
        {
            error = u8 ("Windows 플러그인 앱에 연결하지 못했어요");
            return {};
        }
        if (! p->createSharedMemory (r))
        {
            error = u8 ("공유 메모리를 만들지 못했어요");
            return {};
        }

        if (! p->server_.beginWaitingForSocket (0, "127.0.0.1"))
        {
            error = u8 ("브리지 연결 포트를 열지 못했어요");
            return {};
        }

       #if ! JUCE_WINDOWS
        if (r.addOn)
        {
            if (! p->child_->startInAddOn (p->server_.getBoundPort(), error))
            {
                error = u8 ("Windows 플러그인 앱이 플러그인을 띄우지 못했어요: ") + error;
                return {};
            }
            return p->waitForHello (r, error, timeoutMs) ? std::move (p) : nullptr;
        }
       #endif

        auto cmd = r.command ({ "--connect", juce::String (p->server_.getBoundPort()) });
       #if ! JUCE_WINDOWS
        // 들여다보기: 브리지 출력을 파일로 남긴다
        if (const auto dbg = wineDebugFolder(); dbg != juce::File())
        {
            const auto log = dbg.getChildFile ("bridge-" + juce::Time::getCurrentTime().formatted ("%H%M%S") + ".txt");
           #if JUCE_ANDROID
            const juce::String shell ("/system/bin/sh");
           #else
            const juce::String shell ("/bin/sh");
           #endif
            juce::StringArray wrapped { shell, "-c", "exec \"$0\" \"$@\" > '" + log.getFullPathName() + "' 2>&1" };
            wrapped.addArray (cmd);
            cmd = wrapped;
        }
       #endif
        if (! p->child_->start (cmd, 0))
        {
            error = u8 ("브리지를 실행하지 못했어요");
            return {};
        }
        return p->waitForHello (r, error, timeoutMs) ? std::move (p) : nullptr;
    }

    /** 띄운 호스트가 붙어 인사할 때까지. 처음 Wine을 띄우면 오래 걸린다. */
    bool waitForHello (const Runtime& r, juce::String& error, int timeoutMs)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        while (! helloReceived_.wait (100))
        {
            if (! child_->isRunning())
            {
                error = u8 ("브리지가 바로 끝나 버렸어요 (코드 ") + juce::String ((int) child_->getExitCode()) + ")";
                return false;
            }
            if (juce::Time::getMillisecondCounter() > deadline)
            {
                error = u8 ("브리지가 응답하지 않아요");
                return false;
            }
        }
        noteHostPath (r);
        return true;
    }
    void noteHostPath (const Runtime& r) { hostShmPath_ = lent_ != nullptr ? lent_->hostName : r.toHostPath (shmFile_); }

    /** 네트워크로 붙는다 (PC 브리지). waitHello면 호스트의 hello까지 기다린다 (서버 연결은 hello가 없다). */
    static std::unique_ptr<Process> connect (const juce::String& host, int port, bool waitHello, juce::String& error, int timeoutMs = 8000)
    {
        std::unique_ptr<Process> p (new Process());
        p->remote_ = true;
        {
            const juce::ScopedLock sl (p->linkLock_);
            p->link_ = std::make_unique<Link> (*p);
        }
        if (! p->link_->connectToSocket (host, port, timeoutMs))
        {
            error = u8 ("PC에 연결하지 못했어요 (") + host + ":" + juce::String (port) + ")";
            return {};
        }
        if (! waitHello)
        {
            p->alive_ = true;
            return p;
        }
        if (! p->helloReceived_.wait (timeoutMs))
        {
            error = u8 ("PC의 플러그인 호스트가 응답하지 않아요");
            return {};
        }
        return p;
    }

    bool isRemote() const { return remote_; }

    /** PC 브리지 오디오 연결: 붙고 토큰을 보낸다. 응답 프레임은 listenToAudio 가 준 곳으로 (연결 스레드에서). */
    bool connectAudio (const juce::String& host, int port, const juce::String& token)
    {
        audio_ = std::make_unique<AudioLink> (*this);
        if (! audio_->connectToSocket (host, port, 8000))
        {
            audio_.reset();
            return false;
        }
        return audio_->sendMessage (juce::MemoryBlock (token.toRawUTF8(), token.getNumBytesAsUTF8()));
    }

    bool sendAudio (const juce::MemoryBlock& frame) { return audio_ != nullptr && audio_->isConnected() && audio_->sendMessage (frame); }

    /** 플러그인 쪽에서 온 알림과 오디오를 받을 곳. 연결 스레드에서 불린다. 비우면(nullptr) 부르던 것이 끝나기를 기다린다:
        돌아온 다음에는 받던 것을 지워도 된다 */
    void listen (std::function<void (const juce::ValueTree&)> f)
    {
        const juce::ScopedLock sl (notificationLock_);
        onNotification_ = std::move (f);
    }
    void listenToAudio (std::function<void (const juce::MemoryBlock&)> f)
    {
        const juce::ScopedLock sl (audioLock_);
        onAudio_ = std::move (f);
    }

    pdbridge::SharedBlock* shared() const
    {
        return static_cast<pdbridge::SharedBlock*> (lent_ != nullptr ? lent_->data() : shm_ != nullptr ? shm_->getData() : nullptr);
    }
    juce::String hostShmPath() const { return hostShmPath_; }
    bool isAlive() const { return alive_.load() && link_ != nullptr; }

    /** 명령을 보내고 답을 기다린다. 실패하면 빈 ValueTree. 어느 스레드에서나 불러도 된다. */
    juce::ValueTree request (juce::ValueTree msg, int timeoutMs, OnReply onReply = {})
    {
        return finish (begin (std::move (msg), std::move (onReply)), timeoutMs);
    }

    /** 명령만 보내고 기다리지 않는다. 못 보냈으면 nullptr. */
    Ticket begin (juce::ValueTree msg, OnReply onReply = {})
    {
        if (! isAlive())
            return {};

        auto pending = std::make_shared<PendingReply>();
        pending->onReply = std::move (onReply);
        {
            const juce::ScopedLock sl (pendingLock_);
            pending->id = ++nextId_;
            pending_[pending->id] = pending;
        }

        msg.setProperty ("id", pending->id, nullptr);
        if (send (msg))
            return pending;
        const juce::ScopedLock sl (pendingLock_);
        pending_.erase (pending->id);
        return {};
    }

    /** 보내 둔 명령의 답을 기다린다. cancelled 가 참이 되면 그만둔다 (답은 버린다). */
    juce::ValueTree finish (const Ticket& ticket, int timeoutMs, const std::function<bool()>& cancelled = {})
    {
        if (ticket == nullptr)
            return {};
        // 화면 스레드가 5초 서 있으면 안드로이드가 '응답 없음' 으로 앱을 닫는다 (미디어텍 태블릿: 플러그인 화면을 연 채 앱을 내리다가
        // 상태를 10초 기다렸다). 벌써 답이 없는 프로세스라면 잠깐만 본다.
        if (juce::MessageManager::existsAndIsCurrentThread())
            timeoutMs = juce::jmin (timeoutMs, isAnswering() ? BridgedInstance::uiPatienceMs.load() : 200);
        auto arrived = false, gaveUp = false;
        for (int waited = 0; ! arrived && ! gaveUp;)
        {
            const auto step = cancelled != nullptr ? juce::jlimit (0, 50, timeoutMs - waited) : timeoutMs;
            arrived = ticket->done.wait (step);
            waited += step;
            gaveUp = waited >= timeoutMs || (cancelled != nullptr && cancelled());
        }
        if (! arrived)
        {
            const juce::ScopedLock sl (pendingLock_);
            if (pending_.count (ticket->id) > 0)
            {
                if (ticket->onReply != nullptr)
                    ticket->late = true;
                else
                    pending_.erase (ticket->id);
                if (timeoutMs >= 400 && (cancelled == nullptr || ! cancelled()))
                    noteSilence (timeoutMs);
                return {};
            }
        }
        ticket->done.wait (2000); // 막 도착한 답
        return ticket->reply;
    }

    /** 호스트가 답하고 있나. 시간 안에 답이 안 온 부탁이 있으면 false, 무엇이든 답이 오면 다시 true (같은 프로세스의 플러그인이 함께 본다). */
    bool isAnswering() const { return answering_->unanswered.load() == 0; }

    bool send (const juce::ValueTree& v)
    {
        juce::MemoryOutputStream out;
        v.writeToStream (out);
        const juce::ScopedLock sl (linkLock_);
        return link_ != nullptr && link_->sendMessage (out.getMemoryBlock());
    }

    void kill()
    {
        alive_ = false;
        child_->kill();
    }

    //==========================================================================
    // 한 Wine 프로세스에 플러그인 여럿 (메모리 아끼기): 같은 런타임의 브리지 프로세스가 있으면
    // 새 프로세스를 띄우지 않고 그 안에 연결(플러그인)을 하나 더 만든다. 플러그인 하나가 죽으면 같은 프로세스의
    // 플러그인이 함께 멈추므로, 그런 일이 한 번 생기면 이번 실행 동안은 하나씩 띄운다.
    static inline std::atomic<bool> sharingEnabled { true };
    static constexpr int maxPerProcess = 8;

    static std::unique_ptr<Process> launchOrJoin (const Runtime& r, juce::String& error, int timeoutMs)
    {
        const auto shareAll = juce::SystemStats::getEnvironmentVariable ("PD_BRIDGE_SHARE_ALL", {}) == "1"; // 시험용
        const auto key = (r.windowsPaths || shareAll) && ! r.isRemote() && sharingEnabled.load() && ! pool().disabled.load() ? r.id : juce::String();
        if (key.isNotEmpty())
            if (auto joined = join (r, key))
                return joined;
        auto p = launch (r, error, timeoutMs);
        if (p != nullptr && key.isNotEmpty())
            p->registerInPool (key);
        return p;
    }

    /** 같은 프로세스를 쓰는 플러그인 수 (시험용). */
    int sessionsInProcess() const
    {
        const juce::ScopedLock sl (pool().lock);
        int n = 0;
        for (auto* other : pool().sessions)
            if (other->child_ == child_)
                ++n;
        return n;
    }

private:
    Process() = default;

    juce::CriticalSection notificationLock_, audioLock_;
    std::function<void (const juce::ValueTree&)> onNotification_;
    std::function<void (const juce::MemoryBlock&)> onAudio_;

    struct Pool
    {
        juce::CriticalSection lock;
        std::vector<Process*> sessions;
        std::atomic<bool> disabled { false };
    };
    static Pool& pool()
    {
        static Pool p;
        return p;
    }

    void registerInPool (const juce::String& key)
    {
        poolKey_ = key;
        const juce::ScopedLock sl (pool().lock);
        pool().sessions.push_back (this);
    }

    void unregisterFromPool()
    {
        if (poolKey_.isEmpty())
            return;
        const juce::ScopedLock sl (pool().lock);
        auto& v = pool().sessions;
        v.erase (std::remove (v.begin(), v.end(), this), v.end());
    }

    static std::unique_ptr<Process> join (const Runtime& r, const juce::String& key)
    {
        std::unique_ptr<Process> p (new Process());
        if (! p->createSharedMemory (r) || ! p->server_.beginWaitingForSocket (0, "127.0.0.1"))
            return {};

        // 묶음을 잡은 채로 부탁한다: 그동안 그 플러그인이 지워지지 않게 (지우는 쪽은 잠깐 기다린다)
        const juce::ScopedLock sl (pool().lock);
        std::map<BridgeChild*, int> counts;
        for (auto* other : pool().sessions)
            if (other->poolKey_ == key && other->isAlive() && other->child_->isRunning())
                ++counts[other->child_.get()];
        Process* host = nullptr;
        for (auto* other : pool().sessions)
            if (other->poolKey_ == key && other->isAlive() && counts[other->child_.get()] > 0 && counts[other->child_.get()] < maxPerProcess)
            {
                host = other;
                break;
            }
        if (host == nullptr)
            return {};

        juce::ValueTree q (pdbridge::msg::spawnSession);
        q.setProperty ("port", p->server_.getBoundPort(), nullptr);
        const auto reply = host->request (q, 20000);
        if (! reply.isValid() || ! (bool) reply["ok"] || ! p->helloReceived_.wait (20000))
            return {};
        p->child_ = host->child_;
        p->answering_ = host->answering_;
        p->use_ = host->use_;
        p->noteHostPath (r);
        p->poolKey_ = key;
        pool().sessions.push_back (p.get());
        return p;
    }

    struct Answering { std::atomic<int> unanswered { 0 }; };

    void noteSilence (int waitedMs)
    {
        if (answering_->unanswered.fetch_add (1) == 0)
            juce::Thread::launch ([waitedMs] { logWaitingThreads ("a plug-in host did not answer in " + juce::String (waitedMs) + " ms"); });
    }

    struct Link : public juce::InterprocessConnection
    {
        explicit Link (Process& o) : juce::InterprocessConnection (false, pdbridge::connectionMagic), owner (o) {}
        ~Link() override { disconnect(); }

        void connectionMade() override {}
        void connectionLost() override { owner.lost(); }
        void messageReceived (const juce::MemoryBlock& m) override
        {
            owner.received (juce::ValueTree::readFromData (m.getData(), m.getSize()));
        }

        Process& owner;
    };

    struct AudioLink : public juce::InterprocessConnection
    {
        explicit AudioLink (Process& o) : juce::InterprocessConnection (false, pdbridge::connectionMagic), owner (o) {}
        ~AudioLink() override { disconnect(); }
        void connectionMade() override {}
        void connectionLost() override {}
        void messageReceived (const juce::MemoryBlock& m) override
        {
            const juce::ScopedLock sl (owner.audioLock_);
            if (owner.onAudio_)
                owner.onAudio_ (m);
        }
        Process& owner;
    };

    struct Server : public juce::InterprocessConnectionServer
    {
        explicit Server (Process& o) : owner (o) {}
        juce::InterprocessConnection* createConnectionObject() override
        {
            const juce::ScopedLock sl (owner.linkLock_);
            if (owner.link_ != nullptr)
                return nullptr; // 호스트는 하나만 붙는다
            owner.link_ = std::make_unique<Link> (owner);
            return owner.link_.get();
        }
        Process& owner;
    };

    bool createSharedMemory (const Runtime& r)
    {
        if (r.addOn)
        {
            // 파일은 그 앱의 폴더에 있고, 이 앱은 받은 번호로 비춰 본다
            lent_ = addon::SharedMemory::create (sizeof (pdbridge::SharedBlock));
            if (lent_ == nullptr)
                return false;
            shared()->magic = pdbridge::sharedMagic;
            shared()->version = pdbridge::protocolVersion;
            return true;
        }
        static std::atomic<int> counter { 0 };
        auto dir = juce::File ("/dev/shm");
        if (! dir.isDirectory() || ! dir.hasWriteAccess())
            dir = juce::File::getSpecialLocation (juce::File::tempDirectory);

        shmFile_ = dir.getChildFile ("pocketdaw-bridge-" + juce::String (juce::Time::currentTimeMillis()) + "-"
                                     + juce::String (++counter) + "-" + juce::String (juce::Random::getSystemRandom().nextInt()));
        {
            juce::FileOutputStream out (shmFile_);
            if (! out.openedOk())
                return false;
            juce::HeapBlock<char> zeros (64 * 1024, true);
            for (size_t written = 0; written < sizeof (pdbridge::SharedBlock); written += 64 * 1024)
                out.write (zeros, juce::jmin ((size_t) 64 * 1024, sizeof (pdbridge::SharedBlock) - written));
        }

        shm_ = std::make_unique<juce::MemoryMappedFile> (shmFile_, juce::MemoryMappedFile::readWrite, false);
        if (shm_->getData() == nullptr || shm_->getSize() < sizeof (pdbridge::SharedBlock))
            return false;

        auto* s = shared();
        s->magic = pdbridge::sharedMagic;
        s->version = pdbridge::protocolVersion;
        return true;
    }

    void received (const juce::ValueTree& v)
    {
        if (v.hasType (pdbridge::msg::hello))
        {
            alive_ = true;
            helloReceived_.signal();
            return;
        }

        if (v.hasType (pdbridge::msg::reply))
        {
            answering_->unanswered = 0;
            Ticket p;
            auto late = false;
            {
                const juce::ScopedLock sl (pendingLock_);
                auto it = pending_.find ((int) v["id"]);
                if (it == pending_.end())
                    return;
                p = it->second;
                late = p->late;
                pending_.erase (it);
            }
            p->reply = v;
            if (p->onReply != nullptr)
                p->onReply (v, late);
            p->done.signal();
            return;
        }

        const juce::ScopedLock sl (notificationLock_);
        if (onNotification_)
            onNotification_ (v);
    }

    void lost()
    {
        // 나눠 쓰던 프로세스가 갑자기 끝났다 (플러그인 하나가 죽으면 모두 끝난다): 이번 실행 동안은 하나씩 띄운다
        if (! quitting_ && poolKey_.isNotEmpty())
            pool().disabled = true;
        alive_ = false;
        const juce::ScopedLock sl (pendingLock_);
        for (auto& [id, p] : pending_)
            p->done.signal(); // 기다리던 쪽을 깨운다 (빈 답)
        pending_.clear();
    }

    std::shared_ptr<RuntimeUse> use_; // 이 플러그인이 떠 있는 동안은 런타임을 갈아 끼우지 않는다 (PC 브리지는 없다)
    std::shared_ptr<BridgeChild> child_ = std::make_shared<BridgeChild>();
    std::shared_ptr<Answering> answering_ = std::make_shared<Answering>(); // 프로세스를 나눠 쓰는 플러그인끼리 함께 본다
    bool remote_ = false;
    juce::String poolKey_;   // 같은 Wine 프로세스를 나눠 쓰는 묶음 (비면 혼자)
    bool quitting_ = false;
    std::unique_ptr<AudioLink> audio_;
    Server server_ { *this };
    juce::CriticalSection linkLock_;
    std::unique_ptr<Link> link_;
    juce::File shmFile_;
    juce::String hostShmPath_;
    std::unique_ptr<juce::MemoryMappedFile> shm_;
    std::unique_ptr<addon::SharedMemory> lent_; // 따로 까는 앱이 만들어 준 것
    juce::WaitableEvent helloReceived_;
    std::atomic<bool> alive_ { false };

    juce::CriticalSection pendingLock_;
    std::map<int, Ticket> pending_;
    int nextId_ = 0;
};

//==============================================================================
// PC 브리지
static juce::File pcConfigFile()
{
    return userPluginsFolder (true).getParentDirectory().getChildFile ("pc-bridge.json");
}

PcConfig loadPcConfig()
{
    PcConfig c;
    const auto v = juce::JSON::parse (pcConfigFile());
    c.host = v["host"].toString();
    c.port = (int) v["port"];
    c.code = v["code"].toString();
    c.name = v["name"].toString();
    if (v.hasProperty ("latencyMs"))
        c.latencyMs = juce::jlimit (5, 500, (int) v["latencyMs"]);
    return c;
}

void savePcConfig (const PcConfig& c)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("host", c.host);
    o->setProperty ("port", c.port);
    o->setProperty ("code", c.code);
    o->setProperty ("name", c.name);
    o->setProperty ("latencyMs", c.latencyMs);
    pcConfigFile().getParentDirectory().createDirectory();
    pcConfigFile().replaceWithText (juce::JSON::toString (juce::var (o)));
}

juce::StringArray discoverPcs (int timeoutMs)
{
    juce::StringArray found;
    juce::DatagramSocket socket (true);
    if (! socket.bindToPort (0))
        return found;
    const auto query = juce::String (pdbridge::net::discoveryQuery);
    socket.write ("255.255.255.255", pdbridge::net::discoveryPort, query.toRawUTF8(), (int) query.getNumBytesAsUTF8());
    socket.write ("127.0.0.1", pdbridge::net::discoveryPort, query.toRawUTF8(), (int) query.getNumBytesAsUTF8());
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    char buf[512];
    while (juce::Time::getMillisecondCounter() < end)
    {
        if (socket.waitUntilReady (true, 100) <= 0)
            continue;
        juce::String sender;
        int senderPort = 0;
        const auto n = socket.read (buf, (int) sizeof (buf) - 1, false, sender, senderPort);
        if (n <= 0)
            continue;
        buf[n] = 0;
        const auto parts = juce::StringArray::fromTokens (juce::String::fromUTF8 (buf), "|", {});
        if (parts.size() >= 3 && parts[0] == pdbridge::net::discoveryAnswer)
            found.addIfNotAlreadyThere (parts[1] + "|" + sender + "|" + parts[2]);
    }
    return found;
}

static std::unique_ptr<Process> pcServerConnection (const PcConfig& c, juce::String& name, juce::String& error)
{
    auto p = Process::connect (c.host, c.port, false, error);
    if (p == nullptr)
        return {};
    juce::ValueTree hello (pdbridge::net::msg::hello);
    hello.setProperty ("code", c.code, nullptr);
    const auto r = p->request (hello, 8000);
    if (! r.isValid())
    {
        error = u8 ("PC가 응답하지 않아요");
        return {};
    }
    if (! (bool) r["ok"])
    {
        error = r["error"].toString() == "wrong code" ? u8 ("짝짓기 코드가 맞지 않아요 (PC 창의 6자리)") : r["error"].toString();
        return {};
    }
    name = r["name"].toString();
    return p;
}

bool pcHello (const PcConfig& c, juce::String& name, juce::String& error)
{
    return pcServerConnection (c, name, error) != nullptr;
}

static juce::String makePcIdentifier (const juce::String& format, const juce::String& pcIdentifier)
{
    return "bridge:pc|" + format + "|" + pcIdentifier;
}

bool parsePcIdentifier (const juce::String& id, juce::String& format, juce::String& pcIdentifier)
{
    if (! id.startsWith ("bridge:pc|"))
        return false;
    const auto rest = id.fromFirstOccurrenceOf ("bridge:pc|", false, false);
    format = rest.upToFirstOccurrenceOf ("|", false, false);
    pcIdentifier = rest.fromFirstOccurrenceOf ("|", false, false);
    return format.isNotEmpty() && pcIdentifier.isNotEmpty();
}

juce::Array<juce::PluginDescription> pcList (const PcConfig& c, bool& scanning, juce::String& error)
{
    juce::Array<juce::PluginDescription> out;
    juce::String name;
    auto p = pcServerConnection (c, name, error);
    if (p == nullptr)
        return out;
    const auto r = p->request (juce::ValueTree (pdbridge::net::msg::list), 15000);
    if (! r.isValid() || ! (bool) r["ok"])
    {
        error = r.isValid() ? r["error"].toString() : u8 ("PC가 목록을 주지 않았어요");
        return out;
    }
    scanning = (bool) r["scanning"];
    if (auto xml = juce::parseXML (r["xml"].toString()))
        for (auto* e : xml->getChildIterator())
        {
            juce::PluginDescription d;
            if (! d.loadFromXml (*e))
                continue;
            d.fileOrIdentifier = makePcIdentifier (d.pluginFormatName, d.fileOrIdentifier);
            d.pluginFormatName = formatName;
            d.manufacturerName = d.manufacturerName.isNotEmpty() ? d.manufacturerName : name;
            out.add (d);
        }
    return out;
}

int registerPcPlugins (te::Engine& engine, const juce::Array<juce::PluginDescription>& plugins)
{
    auto& list = engine.getPluginManager().knownPluginList;
    for (const auto& existing : list.getTypes())
        if (existing.fileOrIdentifier.startsWith ("bridge:pc|"))
            list.removeType (existing);
    for (const auto& d : plugins)
        list.addType (d);
    return plugins.size();
}

//==============================================================================
/** PC 브리지의 오디오: 블록을 보내고, 응답은 정해진 만큼 늦게 꺼내 쓴다 (Wi-Fi 흔들림 흡수). */
struct BridgedInstance::Remote
{
    static constexpr int capacity = 1 << 18;          // 표본 (48kHz에서 5초)
    static constexpr int seqSlots = 4096;

    explicit Remote (int outputs) : numOutputs (outputs)
    {
        audio.setSize (juce::jmax (1, outputs), capacity);
        audio.clear();
        for (auto& s : stamps)
            s.store (-1);
        for (auto& p : positions)
            p.store (-1);
        request = std::make_unique<pdbridge::SharedBlock>();
        std::memset ((void*) request.get(), 0, sizeof (pdbridge::SharedBlock));
    }

    void reset()
    {
        for (auto& s : stamps)
            s.store (-1, std::memory_order_relaxed);
        for (auto& p : positions)
            p.store (-1, std::memory_order_relaxed);
        seq = 0;
        writePos = 0;
    }

    /** 응답 프레임 (연결 스레드) */
    void received (const juce::MemoryBlock& data)
    {
        pdbridge::net::ResponseHeader h;
        const float* samples = nullptr;
        if (! pdbridge::net::readResponse (data, h, midiScratch, samples))
            return;
        const auto pos = positions[h.seq % seqSlots].load (std::memory_order_acquire);
        if (pos < 0)
            return;
        for (int i = 0; i < h.numSamples; ++i)
        {
            const auto idx = (int) ((pos + i) & (capacity - 1));
            for (int c = 0; c < numOutputs; ++c)
                audio.setSample (c, idx, (c < h.numOutputs && h.processed) ? samples[(size_t) c * (size_t) h.numSamples + (size_t) i] : 0.0f);
            stamps[(size_t) idx].store (pos + i, std::memory_order_release);
        }
    }

    /** 표본 at부터 num개가 다 왔는지 */
    bool has (juce::int64 at, int num) const
    {
        if (at + num <= 0)
            return true;
        const auto last = at + num - 1;
        return stamps[(size_t) (last & (capacity - 1))].load (std::memory_order_acquire) == last;
    }

    /** 늦게 꺼내 쓴다. 아직 안 온 곳은 0 (늦음). */
    bool read (juce::AudioBuffer<float>& buffer, int start, int num, juce::int64 at)
    {
        bool complete = true;
        for (int i = 0; i < num; ++i)
        {
            const auto p = at + i;
            const auto idx = (int) (p & (capacity - 1));
            const auto ok = p >= 0 && stamps[(size_t) idx].load (std::memory_order_acquire) == p;
            complete = complete && (ok || p < 0);
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.setSample (c, start + i, ok && c < numOutputs ? audio.getSample (c, idx) : 0.0f);
        }
        return complete;
    }

    int numOutputs;
    juce::AudioBuffer<float> audio;
    std::array<std::atomic<juce::int64>, capacity> stamps;
    std::array<std::atomic<juce::int64>, seqSlots> positions;
    std::unique_ptr<pdbridge::SharedBlock> request;
    std::vector<pdbridge::MidiEvent> midiScratch;
    juce::MemoryOutputStream frame;
    std::uint32_t seq = 0;
    juce::int64 writePos = 0;
    int delaySamples = 0, latencyMs = 40, pluginLatency = 0;
};

//==============================================================================
struct BridgedInstance::Param : public juce::HostedAudioProcessorParameter
{
    Param (BridgedInstance& o, int i, const juce::ValueTree& info)
        : owner (o), index (i),
          name (info["name"].toString()), label (info["label"].toString()), paramId (info["id"].toString()),
          defaultValue ((float) info["default"]), steps ((int) info["steps"]),
          discrete ((bool) info["discrete"]), boolean ((bool) info["boolean"]), automatable ((bool) info["automatable"]),
          meta ((bool) info["meta"]), inverted ((bool) info["inverted"]),
          category ((Category) (int) info["category"]),
          valueStrings (juce::StringArray::fromLines (info["values"].toString()))
    {
        value = (float) info["value"];
        if (paramId.isEmpty())
            paramId = juce::String (i);
        valueStrings.removeEmptyStrings();
    }

    juce::String getParameterID() const override { return paramId; }
    float getValue() const override { return value.load(); }
    void setValue (float v) override
    {
        value = v;
        owner.queueParam (index, v);
    }
    float getDefaultValue() const override { return defaultValue; }
    juce::String getName (int maxLen) const override { return name.substring (0, maxLen); }
    juce::String getLabel() const override { return label; }
    int getNumSteps() const override { return steps > 0 ? steps : juce::AudioProcessor::getDefaultNumParameterSteps(); }
    bool isDiscrete() const override { return discrete; }
    bool isBoolean() const override { return boolean; }
    bool isAutomatable() const override { return automatable; }
    bool isMetaParameter() const override { return meta; }
    bool isOrientationInverted() const override { return inverted; }
    Category getCategory() const override { return category; }
    juce::StringArray getAllValueStrings() const override { return valueStrings; }
    juce::String getText (float v, int maxLen) const override { return owner.textFor (index, v).substring (0, maxLen); }
    float getValueForText (const juce::String& t) const override { return owner.valueFor (index, t); }

    /** 플러그인 쪽에서 바뀐 값 (자체 화면 등). */
    void changedRemotely (float v)
    {
        value = v;
        sendValueChangedMessageToListeners (v);
    }

    BridgedInstance& owner;
    const int index;
    juce::String name, label, paramId;
    float defaultValue;
    int steps;
    bool discrete, boolean, automatable, meta, inverted;
    Category category;
    juce::StringArray valueStrings;
    std::atomic<float> value { 0.0f };
};

juce::AudioProcessor::BusesProperties BridgedInstance::busesFor (int numInputs, int numOutputs)
{
    BusesProperties props;
    if (numInputs > 0)
        props.addBus (true, "Input", juce::AudioChannelSet::canonicalChannelSet (numInputs), true);
    if (numOutputs > 0)
        props.addBus (false, "Output", juce::AudioChannelSet::canonicalChannelSet (numOutputs), true);
    return props;
}

std::unique_ptr<BridgedInstance> BridgedInstance::create (const Runtime& r, const juce::PluginDescription& bridgedDesc,
                                                          double sampleRate, int blockSize, juce::String& error)
{
    // PC 브리지: 서버에 호스트를 하나 띄워 달라고 하고, 그 호스트에 붙는다
    if (r.isRemote())
    {
        juce::String format, pcId, pcName;
        if (! parsePcIdentifier (bridgedDesc.fileOrIdentifier, format, pcId))
        {
            error = "bad PC bridge identifier";
            return {};
        }
        PcConfig cfg;
        cfg.host = r.remoteHost;
        cfg.port = r.remotePort;
        cfg.code = r.remoteCode;
        auto server = pcServerConnection (cfg, pcName, error);
        if (server == nullptr)
            return {};
        const auto spawned = server->request (juce::ValueTree (pdbridge::net::msg::spawn), 20000);
        if (! spawned.isValid() || ! (bool) spawned["ok"])
        {
            error = spawned.isValid() ? spawned["error"].toString() : u8 ("PC가 플러그인 호스트를 띄우지 못했어요");
            return {};
        }
        auto process = Process::connect (r.remoteHost, (int) spawned["port"], true, error);
        if (process == nullptr)
            return {};
        const auto token = spawned["token"].toString();

        auto pcDesc = bridgedDesc;
        pcDesc.pluginFormatName = format;
        pcDesc.fileOrIdentifier = pcId;
        juce::ValueTree load (pdbridge::msg::load);
        load.setProperty ("net", true, nullptr);
        load.setProperty ("token", token, nullptr);
        load.setProperty ("description", pcDesc.createXml()->toString(), nullptr);
        load.setProperty ("sampleRate", sampleRate > 0 ? sampleRate : 44100.0, nullptr);
        load.setProperty ("blockSize", blockSize > 0 ? blockSize : 512, nullptr);
        const auto info = process->request (load, 120000);
        if (! info.isValid() || ! (bool) info["ok"])
        {
            error = info.isValid() ? info["error"].toString() : u8 ("PC에서 플러그인을 여는 중에 응답이 없었어요");
            return {};
        }
        if (! process->connectAudio (r.remoteHost, (int) info["audioPort"], token))
        {
            error = u8 ("PC 오디오 연결을 열지 못했어요");
            return {};
        }

        std::unique_ptr<BridgedInstance> inst (new BridgedInstance (std::move (process), bridgedDesc, info));
        inst->remote_ = std::make_unique<Remote> (inst->numOutputs_);
        inst->remote_->latencyMs = r.remoteLatencyMs;
        inst->remote_->pluginLatency = (int) info["latency"];
        // 지연 버퍼만큼을 처음부터 플러그인 지연으로 알린다 (준비할 때 샘플레이트에 맞춰 다시 잰다)
        inst->remote_->delaySamples = juce::roundToInt (r.remoteLatencyMs * (sampleRate > 0 ? sampleRate : 44100.0) / 1000.0);
        inst->setLatencySamples (inst->remote_->pluginLatency + inst->remote_->delaySamples);
        auto* remote = inst->remote_.get();
        inst->process_->listenToAudio ([remote] (const juce::MemoryBlock& m) { remote->received (m); });
        return inst;
    }

    juce::String runtimeId;
    juce::File file;
    if (! parseIdentifier (bridgedDesc.fileOrIdentifier, runtimeId, file))
    {
        error = "bad bridge identifier";
        return {};
    }

    if (juce::String log; ! preparePrefix (r, log))
    {
        error = u8 ("Windows 런타임 준비(wineboot)가 끝나지 않았어요");
        return {};
    }
    auto process = Process::launchOrJoin (r, error, 90000);
    if (process == nullptr)
        return {};

    juce::ValueTree load (pdbridge::msg::load);
    load.setProperty ("shm", process->hostShmPath(), nullptr);
    load.setProperty ("description", toHost (bridgedDesc, r, file).createXml()->toString(), nullptr);
    load.setProperty ("sampleRate", sampleRate > 0 ? sampleRate : 44100.0, nullptr);
    load.setProperty ("blockSize", blockSize > 0 ? blockSize : 512, nullptr);

    const auto info = process->request (load, 120000);
    if (! info.isValid() || ! (bool) info["ok"])
    {
        error = info.isValid() ? info["error"].toString() : u8 ("플러그인을 여는 중에 브리지가 응답하지 않았어요");
        return {};
    }

    std::unique_ptr<BridgedInstance> inst (new BridgedInstance (std::move (process), bridgedDesc, info));
    // Wine(+ Box64) 런타임: 한 블록 늦게 받아 쓴다 (에뮬레이션은 블록마다 걸리는 시간이 들쭉날쭉하다)
    inst->setPipelined (r.windowsPaths && pipelineEmulated.load());
    return inst;
}

BridgedInstance::BridgedInstance (std::unique_ptr<Process> p, const juce::PluginDescription& d, const juce::ValueTree& info)
    : juce::AudioPluginInstance (busesFor (juce::jlimit (0, pdbridge::maxChannels, (int) info["numInputs"]),
                                           juce::jlimit (0, pdbridge::maxChannels, (int) info["numOutputs"]))),
      process_ (std::move (p)), desc_ (d)
{
    numInputs_ = juce::jlimit (0, pdbridge::maxChannels, (int) info["numInputs"]);
    numOutputs_ = juce::jlimit (0, pdbridge::maxChannels, (int) info["numOutputs"]);
    acceptsMidi_ = (bool) info["acceptsMidi"];
    producesMidi_ = (bool) info["producesMidi"];
    remoteHasEditor_ = (bool) info["hasEditor"];
    presetExts_ = juce::StringArray::fromTokens (info["presetExts"].toString(), ";", {});
    presetExts_.removeEmptyStrings();
    tail_ = (double) info["tail"];
    currentProgram_ = (int) info["program"];
    setLatencySamples ((int) info["latency"]);

    int index = 0;
    for (const auto& child : info)
    {
        if (child.hasType ("PROGRAM"))
            programs_.add (child["name"].toString());
        else if (child.hasType ("PARAM"))
            addHostedParameter (std::make_unique<Param> (*this, index++, child));
    }

    process_->listen ([this] (const juce::ValueTree& v) { handleNotification (v); });
}

BridgedInstance::~BridgedInstance()
{
    if (process_ != nullptr)
    {
        process_->listen (nullptr);
        process_->listenToAudio (nullptr);
    }
    process_.reset();
    remote_.reset();
}

bool BridgedInstance::isAlive() const { return process_ != nullptr && process_->isAlive(); }
bool BridgedInstance::isAnswering() const { return isAlive() && process_->isAnswering(); }
int BridgedInstance::sharedSessions() const { return process_ != nullptr ? process_->sessionsInProcess() : 0; }

void BridgedInstance::killHost()
{
    if (process_ != nullptr)
        process_->kill();
}

void BridgedInstance::holdHostForTesting (int ms)
{
    juce::ValueTree q (pdbridge::msg::ping);
    q.setProperty ("hold", ms, nullptr);
    process_->begin (q);
}

bool BridgedInstance::hasEditor() const
{
    return remoteHasEditor_ && process_ != nullptr && ! process_->isRemote();
}

juce::AudioProcessorEditor* BridgedInstance::createEditor()
{
    if (! hasEditor())
        return nullptr;
    return new RemoteEditorView (*this, [this] (juce::ValueTree v, int timeoutMs, const RemoteEditorView::Cancelled& cancelled)
                                        { return editorRequest (std::move (v), timeoutMs, cancelled); },
                                 [this] { return isAlive(); });
}

juce::ValueTree BridgedInstance::editorRequest (juce::ValueTree msg, int timeoutMs, const std::function<bool()>& cancelled)
{
    // 그림을 받아 오는 것 · 답하는지 보는 것 말고는 (누르기 · 글자 · 열고 닫기) 설정이 바뀔 수 있다
    if (! msg.hasType (pdbridge::msg::editorFrame) && ! msg.hasType (pdbridge::msg::ping))
        ++changes_;
    return process_ != nullptr ? process_->finish (process_->begin (std::move (msg)), timeoutMs, cancelled) : juce::ValueTree();
}

bool BridgedInstance::showRemoteEditor()
{
    externalEditor_ = true; // 따로 뜬 창에서 무엇을 만지는지는 다 알 수 없다: 이제부터 상태를 늘 새로 받는다
    const auto r = process_->request (juce::ValueTree (pdbridge::msg::showEditor), 20000);
    return r.isValid() && (bool) r["ok"];
}

bool BridgedInstance::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannels() == numInputs_ && l.getMainOutputChannels() == numOutputs_;
}

void BridgedInstance::handleNotification (const juce::ValueTree& v)
{
    ++changes_; // 플러그인 쪽에서 무엇이든 바뀌었다고 알려 왔다
    using namespace pdbridge;
    if (v.hasType (msg::paramChanged))
    {
        if (auto* p = dynamic_cast<Param*> (getParameters()[(int) v["index"]]))
            p->changedRemotely ((float) v["value"]);
    }
    else if (v.hasType (msg::gesture))
    {
        if (auto* p = getParameters()[(int) v["index"]])
            (bool) v["begin"] ? p->beginChangeGesture() : p->endChangeGesture();
    }
    else if (v.hasType (msg::infoChanged))
    {
        currentProgram_ = (int) v["program"];
        if ((int) v["latency"] != getLatencySamples())
            setLatencySamples ((int) v["latency"]);
    }
}

void BridgedInstance::queueParam (int index, float value)
{
    ++changes_;
    const juce::SpinLock::ScopedLockType sl (paramWriteLock_);
    const auto scope = paramFifo_.write (1);
    if (scope.blockSize1 > 0)
        paramQueue_[(size_t) scope.startIndex1] = { index, value };
    else if (scope.blockSize2 > 0)
        paramQueue_[(size_t) scope.startIndex2] = { index, value };
}

juce::String BridgedInstance::textFor (int index, float value)
{
    // 오디오 스레드 등에서는 기다리지 않는다.
    if (juce::MessageManager::existsAndIsCurrentThread() && isAnswering())
    {
        juce::ValueTree q (pdbridge::msg::paramText);
        q.setProperty ("index", index, nullptr);
        q.setProperty ("value", value, nullptr);
        const auto r = process_->request (q, 500);
        if (r.isValid() && (bool) r["ok"])
            return r["text"].toString();
    }

    return juce::String (value, 3);
}

float BridgedInstance::valueFor (int index, const juce::String& text)
{
    if (juce::MessageManager::existsAndIsCurrentThread() && isAnswering())
    {
        juce::ValueTree q (pdbridge::msg::textToValue);
        q.setProperty ("index", index, nullptr);
        q.setProperty ("text", text, nullptr);
        const auto r = process_->request (q, 500);
        if (r.isValid() && (bool) r["ok"])
            return (float) r["value"];
    }

    return text.getFloatValue();
}

void BridgedInstance::setCurrentProgram (int index)
{
    ++changes_;
    juce::ValueTree q (pdbridge::msg::setProgram);
    q.setProperty ("index", index, nullptr);
    const auto r = process_->request (q, 5000);
    if (r.isValid() && (bool) r["ok"])
        currentProgram_ = (int) r["program"];
}

//==============================================================================
// 상태: 자동 저장이 자주 받아 간다. Wine 너머 큰 플러그인(Serum 등)은 한 번에 수백 ms 가 걸려 그동안 화면이 멈추므로,
//   - 지난번에 받은 뒤로 바뀐 것이 없으면 (손잡이 · 화면 조작 · 프로그램 · 프리셋 · MIDI 컨트롤러) 그때 것을 그대로 쓰고,
//   - 자동 저장은 먼저 부탁만 해 두었다가(refreshState) 온 뒤에 쓰고,
//   - 답이 없으면 정한 만큼만 기다리고 마지막으로 받은 것을 쓴다. 늦게 온 것도 다음 저장에 쓴다.
StatePatience::StatePatience (int totalMs) : previous_ (until_)
{
    until_ = juce::Time::getMillisecondCounterHiRes() + (double) totalMs;
}

StatePatience::~StatePatience() { until_ = previous_; }

int StatePatience::remaining (int wantedMs)
{
    if (until_ <= 0.0 || ! juce::MessageManager::existsAndIsCurrentThread())
        return wantedMs;
    return juce::jlimit (0, wantedMs, juce::roundToInt (until_ - juce::Time::getMillisecondCounterHiRes()));
}

bool BridgedInstance::refreshState()
{
    const juce::ScopedLock sl (stateLock_);
    if (isStatePending())
        return true;
    const auto upTo = changes_.load();
    if (upTo == stateOf_ && ! externalEditor_)
        return false;
    stateFetch_ = process_->begin (juce::ValueTree (pdbridge::msg::getState), [this, upTo] (const juce::ValueTree& r, bool)
    {
        auto* data = (bool) r["ok"] ? r["data"].getBinaryData() : nullptr;
        const juce::ScopedLock keep (stateLock_);
        if (data != nullptr && (std::int32_t) (upTo - stateOf_) >= 0) // 그사이 프로젝트가 넣은 것이 더 새것이면 버린다
        {
            lastState_ = *data;
            stateOf_ = upTo;
        }
    });
    return stateFetch_ != nullptr;
}

bool BridgedInstance::isStatePending() const
{
    const juce::ScopedLock sl (stateLock_);
    return isAlive() && stateFetch_ != nullptr && ! stateFetch_->done.wait (0);
}

void BridgedInstance::getStateInformation (juce::MemoryBlock& dest)
{
    const auto wanted = changes_.load();
    // 벌써 오고 있던 것이 그 뒤의 변화를 못 담았으면 한 번 더
    for (int tries = 0; tries < 2; ++tries)
    {
        const auto wait = StatePatience::remaining (10000);
        if (wait <= 0 || ! refreshState())
            break;
        std::shared_ptr<PendingReply> fetch;
        {
            const juce::ScopedLock sl (stateLock_);
            fetch = stateFetch_;
        }
        if (! process_->finish (fetch, wait).isValid())
            break;
        const juce::ScopedLock sl (stateLock_);
        if ((std::int32_t) (stateOf_ - wanted) >= 0)
            break;
    }

    // 브리지가 죽었어도 마지막으로 알던 상태를 돌려줘서 프로젝트에서 설정이 사라지지 않게 한다.
    const juce::ScopedLock sl (stateLock_);
    dest = lastState_;
}

void BridgedInstance::setStateInformation (const void* data, int size)
{
    {
        // 플러그인이 이대로 받는다: 다음에 바뀔 때까지는 이것이 플러그인의 상태다
        const juce::ScopedLock sl (stateLock_);
        lastState_.replaceAll (data, (size_t) size);
        stateOf_ = ++changes_;
    }

    juce::ValueTree q (pdbridge::msg::setState);
    q.setProperty ("data", juce::var (juce::MemoryBlock (data, (size_t) size)), nullptr);
    const auto r = process_->request (q, 20000, [this] (const juce::ValueTree& reply, bool)
    {
        if ((bool) reply["ok"])
            currentProgram_ = (int) reply["program"];
    });
    juce::ignoreUnused (r);
}

void refreshStates (te::Edit& edit)
{
    for (auto* p : te::getAllPlugins (edit, false))
        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p))
            if (auto* inst = dynamic_cast<BridgedInstance*> (ext->getAudioPluginInstance()))
                inst->refreshState();
}

bool statesPending (te::Edit& edit)
{
    for (auto* p : te::getAllPlugins (edit, false))
        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p))
            if (auto* inst = dynamic_cast<BridgedInstance*> (ext->getAudioPluginInstance()))
                if (inst->isStatePending())
                    return true;
    return false;
}

bool BridgedInstance::loadPresetFile (const juce::String& fileName, const juce::MemoryBlock& data, juce::String& error)
{
    ++changes_;
    juce::ValueTree q (pdbridge::msg::loadPreset);
    q.setProperty ("name", fileName, nullptr);
    q.setProperty ("data", juce::var (data), nullptr);
    const auto r = process_->request (q, 20000);
    if (! r.isValid() || ! (bool) r["ok"])
    {
        error = r.isValid() ? r["error"].toString() : juce::String ("bridge did not answer");
        return false;
    }
    currentProgram_ = (int) r["program"];
    return true;
}

juce::String BridgedInstance::savePresetFile (juce::MemoryBlock& out)
{
    const auto r = process_->request (juce::ValueTree (pdbridge::msg::savePreset), 10000);
    if (! r.isValid() || ! (bool) r["ok"])
        return {};
    if (auto* data = r["data"].getBinaryData())
        out = *data;
    return r["ext"].toString();
}

void BridgedInstance::prepareToPlay (double sampleRate, int blockSize)
{
    sampleRate_ = sampleRate;
    prepared_ = false;
    juce::ValueTree q (pdbridge::msg::prepare);
    q.setProperty ("sampleRate", sampleRate, nullptr);
    q.setProperty ("blockSize", juce::jmin (blockSize, pdbridge::maxBlockSize), nullptr);
    if (pipelined_)
    {
        q.setProperty ("relaxed", true, nullptr); // 호스트도 돌며 기다리지 않고 잠들어 기다린다
        pipeLatency_ = juce::jlimit (32, pdbridge::maxBlockSize, blockSize);
        pipeDepth_ = juce::jlimit (pipeLatency_, pdbridge::maxBlockSize * 2,
                                   juce::jmax (pipeLatency_ * 2, juce::roundToInt (anticipationMs.load() * sampleRate / 1000.0)));
        pipeFifo_.setSize (juce::jmax (1, numOutputs_), pdbridge::maxBlockSize * 5);
        pipeFifo_.clear();
        pipeIn_.setSize (juce::jmax (1, numInputs_), pdbridge::maxBlockSize * 4);
        pipeIn_.clear();
        pipeRead_ = pipeFill_ = pipeInLen_ = pipeInflight_ = pipeDebt_ = pipeGap_ = pipeBlockCount_ = 0;
        pipeTarget_ = -1; // 첫 블록에서 맞춘다
        pipePending_ = false;
        pipeInMidi_.clear();
        pipeInMidi_.ensureSize (8192);
        pipeMidiTemp_.ensureSize (8192);
        pipeMidiOut_.ensureSize (2048);
    }
    // 늦게라도 준비됐다고 하면 그때부터 소리를 낸다 (예전에는 기다리다 포기하면 다음에 다시 준비할 때까지 조용했다)
    const auto round = ++prepareRound_;
    const juce::WeakReference<BridgedInstance> weak (this);
    const auto r = process_->request (q, 20000, [weak, round] (const juce::ValueTree& reply, bool late)
    {
        if (late)
            juce::MessageManager::callAsync ([weak, round, reply]
            {
                if (weak != nullptr && weak->prepareRound_ == round)
                    weak->becomePrepared (reply);
            });
    });
    if (r.isValid())
        becomePrepared (r);
}

void BridgedInstance::becomePrepared (const juce::ValueTree& r)
{
    if (! (bool) r["ok"])
        return;
    auto latency = (int) r["latency"];
    pluginLatency_ = latency;
    if (pipelined_)
        latency += pipeLive_.load() ? pipeLatency_ : pipeDepth_;
    if (remote_ != nullptr)
    {
        // PC 브리지: 응답을 이만큼 늦게 쓴다. DAW가 지연을 맞춰 준다.
        remote_->reset();
        remote_->pluginLatency = latency;
        remote_->delaySamples = juce::roundToInt (remote_->latencyMs * sampleRate_ / 1000.0);
        latency += remote_->delaySamples;
    }
    if (latency != getLatencySamples())
        setLatencySamples (latency);
    prepared_ = true;
}

void BridgedInstance::releaseResources()
{
    prepared_ = false;
    ++prepareRound_; // 아직 안 온 "준비됐다" 는 이제 옛것이다
    process_->request (juce::ValueTree (pdbridge::msg::release), 5000);
}

void BridgedInstance::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();

    if (! prepared_ || ! isAlive())
    {
        buffer.clear();
        midi.clear();
        return;
    }

    if (remote_ != nullptr)
    {
        processRemote (buffer, midi);
        return;
    }

    if (pipelined_ && ! isNonRealtime() && total <= pdbridge::maxBlockSize)
    {
        processPipelined (buffer, midi);
        return;
    }
    if (pipePending_)
    {
        // 실시간 → 내보내기로 바뀌었다: 보내 둔 블록의 답을 기다려 버린다 (공유 메모리를 덮어쓰지 않게)
        auto* s = process_->shared();
        const auto until = juce::Time::getMillisecondCounter() + 2000;
        while (s->responseSeq.load (std::memory_order_acquire) != s->requestSeq.load (std::memory_order_relaxed)
               && juce::Time::getMillisecondCounter() < until && isAlive())
            std::this_thread::sleep_for (std::chrono::microseconds (100));
        pipePending_ = false;
    }

    juce::MidiBuffer out;
    for (int start = 0; start < total; start += pdbridge::maxBlockSize)
    {
        const auto num = juce::jmin (pdbridge::maxBlockSize, total - start);
        if (! processChunk (buffer, start, num, midi, out))
        {
            buffer.clear (start, total - start);
            break;
        }
    }

    midi.swapWith (out);
}

bool BridgedInstance::setLivePlaying (bool live)
{
    if (! pipelined_ || pipeLive_.exchange (live) == live)
        return false;
    if (prepared_)
        setLatencySamples (pluginLatency_ + (live ? pipeLatency_ : pipeDepth_));
    return true;
}

void BridgedInstance::pipeAppend (const float* const* data, int channels, int n)
{
    // 받은 소리를 줄 끝에 붙인다. 이미 조용히 내보낸 만큼(빚)은 버린다. data 가 없으면 무음.
    const auto cap = pipeFifo_.getNumSamples();
    const auto outs = pipeFifo_.getNumChannels();
    int skip = juce::jmin (pipeDebt_, n);
    pipeDebt_ -= skip;
    n -= skip;
    if (pipeFill_ + n > cap)
    {
        n = cap - pipeFill_;
        ++lateBlocks_;
    }
    for (int c = 0; c < outs; ++c)
        for (int i = 0; i < n; ++i)
            pipeFifo_.setSample (c, (pipeRead_ + pipeFill_ + i) % cap, (data != nullptr && c < channels) ? data[c][skip + i] : 0.0f);
    pipeFill_ += juce::jmax (0, n);
}

void BridgedInstance::processPipelined (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto* s = process_->shared();
    const auto num = buffer.getNumSamples();
    const auto cap = pipeFifo_.getNumSamples();
    const auto outs = pipeFifo_.getNumChannels();

    QueuedBlock now;
    now.length = num;
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
        {
            now.hasPosition = true;
            now.position = *pos;
        }
    const auto playing = now.hasPosition && now.position.getIsPlaying();

    // 1. 앞서 보낸 것의 답이 왔으면 줄에 붙인다 (그 뒤에 넘쳐서 버린 입력만큼 무음)
    if (pipePending_ && s->responseSeq.load (std::memory_order_acquire) == s->requestSeq.load (std::memory_order_relaxed))
    {
        const auto n = juce::jlimit (0, pdbridge::maxBlockSize, (int) s->numSamples);
        const float* chans[pdbridge::maxChannels] {};
        const auto numCh = juce::jmin (numOutputs_, pdbridge::maxChannels);
        for (int c = 0; c < numCh; ++c)
            chans[c] = s->audio[c];
        pipeAppend (s->processed ? chans : nullptr, numCh, n);
        if (pipeGap_ > 0)
        {
            pipeAppend (nullptr, 0, pipeGap_);
            pipeGap_ = 0;
        }
        for (int i = 0; i < juce::jmin (s->numMidiOut, pdbridge::maxMidiEvents); ++i)
        {
            const auto& e = s->midiOut[i];
            if (e.size > 0 && e.size <= 3)
                pipeMidiOut_.addEvent (e.data, e.size, 0);
        }
        pipeInflight_ = 0;
        pipePending_ = false;
    }

    // 2. 지연 맞추기: 재생 중에는 미리 처리(pipeDepth_), 멈췄거나 직접 연주하면 한 블록
    //    (줄 + 보낼 것 + 보낸 것 - 빚 = 지연. 모자라면 앞에 무음을 넣고, 넘치면 앞을 버린다)
    const auto target = (playing && ! pipeLive_.load()) ? pipeDepth_ : pipeLatency_;
    if (target != pipeTarget_)
    {
        const auto inSystem = pipeFill_ + pipeInLen_ + pipeInflight_ + pipeGap_ - pipeDebt_;
        if (inSystem < target)
        {
            const auto add = juce::jmin (target - inSystem, cap - pipeFill_);
            pipeRead_ = (pipeRead_ - add + cap) % cap;
            for (int c = 0; c < outs; ++c)
                for (int i = 0; i < add; ++i)
                    pipeFifo_.setSample (c, (pipeRead_ + i) % cap, 0.0f);
            pipeFill_ += add;
        }
        else if (inSystem > target)
        {
            auto drop = inSystem - target;
            const auto fromFifo = juce::jmin (drop, pipeFill_);
            pipeRead_ = (pipeRead_ + fromFifo) % cap;
            pipeFill_ -= fromFifo;
            pipeDebt_ += drop - fromFifo;
        }
        pipeTarget_ = target;
    }

    // 3. 이번 입력을 줄에 세운다 (꽉 찼으면 가장 오래된 것부터 버리고 그만큼 무음으로)
    const auto inCap = pipeIn_.getNumSamples();
    const auto ins = juce::jmin (numInputs_, buffer.getNumChannels(), pipeIn_.getNumChannels());
    while ((pipeInLen_ + num > inCap || pipeBlockCount_ >= (int) pipeBlocks_.size()) && pipeBlockCount_ > 0)
    {
        const auto len = pipeBlocks_[0].length;
        for (int c = 0; c < pipeIn_.getNumChannels(); ++c)
            std::memmove (pipeIn_.getWritePointer (c), pipeIn_.getReadPointer (c, len), sizeof (float) * (size_t) (pipeInLen_ - len));
        pipeMidiTemp_.clear();
        pipeMidiTemp_.addEvents (pipeInMidi_, len, -1, -len);
        pipeInMidi_.swapWith (pipeMidiTemp_);
        pipeInLen_ -= len;
        pipeGap_ += len;
        std::move (pipeBlocks_.begin() + 1, pipeBlocks_.begin() + pipeBlockCount_, pipeBlocks_.begin());
        --pipeBlockCount_;
        ++lateBlocks_;
    }
    for (int c = 0; c < pipeIn_.getNumChannels(); ++c)
    {
        if (c < ins)
            pipeIn_.copyFrom (c, pipeInLen_, buffer, c, 0, num);
        else
            pipeIn_.clear (c, pipeInLen_, num);
    }
    pipeInMidi_.addEvents (midi, 0, num, pipeInLen_);
    pipeInLen_ += num;
    pipeBlocks_[(size_t) pipeBlockCount_++] = now;

    // 4. 브리지가 쉬고 있으면 밀린 블록을 한꺼번에 보낸다 (한 번에 maxBlockSize 까지, 블록 단위로)
    if (! pipePending_ && pipeBlockCount_ > 0)
    {
        int len = 0, count = 0;
        while (count < pipeBlockCount_ && len + pipeBlocks_[(size_t) count].length <= pdbridge::maxBlockSize)
            len += pipeBlocks_[(size_t) count++].length;
        if (count == 0)
        {
            count = 1;
            len = juce::jmin (pdbridge::maxBlockSize, pipeBlocks_[0].length);
        }
        positionOverride_ = &pipeBlocks_[0];
        fillRequest (*s, pipeIn_, 0, len, pipeInMidi_);
        positionOverride_ = nullptr;
        s->requestSeq.store (s->requestSeq.load (std::memory_order_relaxed) + 1, std::memory_order_release);
        pipePending_ = true;
        pipeInflight_ = len;

        for (int c = 0; c < pipeIn_.getNumChannels(); ++c)
            if (pipeInLen_ > len)
                std::memmove (pipeIn_.getWritePointer (c), pipeIn_.getReadPointer (c, len), sizeof (float) * (size_t) (pipeInLen_ - len));
        pipeMidiTemp_.clear();
        pipeMidiTemp_.addEvents (pipeInMidi_, len, -1, -len);
        pipeInMidi_.swapWith (pipeMidiTemp_);
        pipeInLen_ -= len;
        std::move (pipeBlocks_.begin() + count, pipeBlocks_.begin() + pipeBlockCount_, pipeBlocks_.begin());
        pipeBlockCount_ -= count;
    }

    // 5. 줄에서 이번 블록만큼 꺼낸다. 모자라면 그만큼 무음으로 내보내고 빚으로 적어 둔다 (나중에 오면 버린다)
    const auto take = juce::jmin (num, pipeFill_);
    for (int c = 0; c < buffer.getNumChannels(); ++c)
    {
        if (c >= outs)
        {
            buffer.clear (c, 0, num);
            continue;
        }
        for (int i = 0; i < take; ++i)
            buffer.setSample (c, i, pipeFifo_.getSample (c, (pipeRead_ + i) % cap));
        if (take < num)
            buffer.clear (c, take, num - take);
    }
    pipeRead_ = (pipeRead_ + take) % cap;
    pipeFill_ -= take;
    if (take < num)
    {
        pipeDebt_ += num - take;
        ++lateBlocks_;
    }

    midi.clear();
    midi.swapWith (pipeMidiOut_);
}

void BridgedInstance::fillRequest (pdbridge::SharedBlock& s, const juce::AudioBuffer<float>& buffer, int start, int num, const juce::MidiBuffer& in)
{
    const auto numIn = juce::jmin (numInputs_, buffer.getNumChannels(), pdbridge::maxChannels);
    s.numSamples = num;
    s.numInputChannels = numIn;
    s.numOutputChannels = numOutputs_;
    s.nonRealtime = isNonRealtime() ? 1 : 0;
    for (int c = 0; c < numIn; ++c)
        std::memcpy (s.audio[c], buffer.getReadPointer (c, start), sizeof (float) * (size_t) num);

    int numMidi = 0;
    for (const auto meta : in)
    {
        if (meta.samplePosition < start || meta.samplePosition >= start + num || meta.numBytes > 3)
            continue;
        if (numMidi >= pdbridge::maxMidiEvents)
            break;
        auto& e = s.midiIn[numMidi++];
        e.sampleOffset = meta.samplePosition - start;
        e.size = (std::uint8_t) meta.numBytes;
        std::memcpy (e.data, meta.data, (size_t) meta.numBytes);
        if (const auto kind = e.data[0] & 0xf0; kind == 0xb0 || kind == 0xc0)
            ++changes_; // 컨트롤러 · 프로그램 바꾸기는 플러그인 설정을 바꿀 수 있다
    }
    s.numMidiIn = numMidi;

    {
        int n = 0;
        const auto scope = paramFifo_.read (juce::jmin (paramFifo_.getNumReady(), pdbridge::maxParamChanges));
        for (int i = 0; i < scope.blockSize1; ++i)
            s.paramChanges[n++] = paramQueue_[(size_t) (scope.startIndex1 + i)];
        for (int i = 0; i < scope.blockSize2; ++i)
            s.paramChanges[n++] = paramQueue_[(size_t) (scope.startIndex2 + i)];
        s.numParamChanges = n;
        if (n > 0)
            ++changes_; // 이제야 플러그인에 닿는다 (보내기 전에 받은 상태에는 안 들어 있다)
    }

    s.hasPosition = 0;
    juce::Optional<juce::AudioPlayHead::PositionInfo> pos;
    if (positionOverride_ != nullptr)
    {
        if (positionOverride_->hasPosition)
            pos = positionOverride_->position;
    }
    else if (auto* head = getPlayHead())
        pos = head->getPosition();
    {
        if (pos)
        {
            s.hasPosition = 1;
            s.isPlaying = pos->getIsPlaying() ? 1 : 0;
            s.isLooping = pos->getIsLooping() ? 1 : 0;
            s.bpm = pos->getBpm().orFallback (120.0);
            s.ppqPosition = pos->getPpqPosition().orFallback (0.0);
            s.ppqLastBarStart = pos->getPpqPositionOfLastBarStart().orFallback (0.0);
            s.timeInSeconds = pos->getTimeInSeconds().orFallback (0.0);
            s.timeInSamples = pos->getTimeInSamples().orFallback (0);
            const auto sig = pos->getTimeSignature().orFallback (juce::AudioPlayHead::TimeSignature {});
            s.timeSigNumerator = sig.numerator;
            s.timeSigDenominator = sig.denominator;
        }
    }

}

void BridgedInstance::processRemote (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    auto& r = *remote_;
    const auto total = buffer.getNumSamples();
    for (int start = 0; start < total; start += pdbridge::maxBlockSize)
    {
        const auto num = juce::jmin (pdbridge::maxBlockSize, total - start);
        fillRequest (*r.request, buffer, start, num, midi);

        const auto seq = ++r.seq;
        const auto pos = r.writePos;
        r.writePos += num;
        r.positions[seq % Remote::seqSlots].store (pos, std::memory_order_release);
        r.frame.reset();
        pdbridge::net::writeRequest (r.frame, seq, *r.request);
        if (! process_->sendAudio (r.frame.getMemoryBlock()))
            ++lateBlocks_;

        // 늦게 꺼내기. 내보내기(실시간 아님)는 올 때까지 기다린다.
        const auto at = pos - r.delaySamples;
        if (isNonRealtime())
        {
            const auto deadline = juce::Time::getMillisecondCounter() + 10000;
            while (! r.has (at, num) && isAlive() && juce::Time::getMillisecondCounter() < deadline)
                juce::Thread::sleep (1);
        }
        if (! r.read (buffer, start, num, at))
            ++lateBlocks_;
    }
    midi.clear(); // PC 쪽 MIDI 출력은 아직 받지 않는다
}

bool BridgedInstance::processChunk (juce::AudioBuffer<float>& buffer, int start, int num,
                                    const juce::MidiBuffer& in, juce::MidiBuffer& out)
{
    auto* s = process_->shared();
    const auto previous = s->requestSeq.load (std::memory_order_relaxed);

    // 앞 블록을 아직 처리 중이면(늦음) 이번 블록은 건너뛴다. 공유 메모리를 덮어쓰지 않기 위해.
    if (s->responseSeq.load (std::memory_order_acquire) != previous)
    {
        buffer.clear (start, num);
        ++lateBlocks_;
        return true;
    }

    fillRequest (*s, buffer, start, num, in);

    const auto seq = previous + 1;
    s->requestSeq.store (seq, std::memory_order_release);

    // 실시간이면 블록 길이 안에서만 기다린다 (늦으면 이 트랙만 조용해지고 전체 소리는 끊기지 않게).
    const auto blockSeconds = num / juce::jmax (1.0, sampleRate_);
    const auto waitSeconds = isNonRealtime() ? 10.0 : juce::jmax (0.002, blockSeconds * 0.8);
    const auto deadline = juce::Time::getHighResolutionTicks() + juce::Time::secondsToHighResolutionTicks (waitSeconds);

    int spins = 0;
    while (s->responseSeq.load (std::memory_order_acquire) != seq)
    {
        // 처음 잠깐만 돌고, 그 뒤로는 잔다: 우리가 실시간 오디오 스레드면, 답을 만들 프로세스가 이 코어를 기다리고 있을 때 비켜 주지 않는다 (yield 로는 안 된다)
        const auto resting = ++spins >= 4000;
        if (resting)
            std::this_thread::sleep_for (std::chrono::microseconds (50));
        else
            cpuPause();

        if ((resting || (spins & 63) == 0) && (juce::Time::getHighResolutionTicks() > deadline || ! isAlive()))
        {
            buffer.clear (start, num);
            ++lateBlocks_;
            return isAlive();
        }
    }

    for (int c = 0; c < buffer.getNumChannels(); ++c)
    {
        if (c < numOutputs_ && s->processed)
            buffer.copyFrom (c, start, s->audio[c], num);
        else
            buffer.clear (c, start, num);
    }

    for (int i = 0; i < juce::jmin (s->numMidiOut, pdbridge::maxMidiEvents); ++i)
    {
        const auto& e = s->midiOut[i];
        if (e.size > 0 && e.size <= 3)
            out.addEvent (e.data, e.size, start + juce::jlimit (0, num - 1, (int) e.sampleOffset));
    }

    return true;
}

//==============================================================================
void BridgeFormat::findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& results, const juce::String& id)
{
    if (id.startsWith ("bridge:pc|"))
    {
        bool scanning = false;
        juce::String error;
        for (const auto& d : pcList (loadPcConfig(), scanning, error))
            if (d.fileOrIdentifier == id)
                results.add (new juce::PluginDescription (d));
        return;
    }

    juce::String runtimeId;
    juce::File file;
    if (! parseIdentifier (id, runtimeId, file))
        return;

    if (auto r = findRuntime (runtimeId); r && r->isAvailable())
    {
        juce::String error;
        for (const auto& d : scanOne (*r, file, 120000, error))
            results.add (new juce::PluginDescription (d));
    }
}

juce::String BridgeFormat::getNameOfPluginFromIdentifier (const juce::String& id)
{
    juce::String format, pcId;
    if (parsePcIdentifier (id, format, pcId))
        return pcId.fromLastOccurrenceOf ("\\", false, false).fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false);

    juce::String runtimeId;
    juce::File file;
    return parseIdentifier (id, runtimeId, file) ? file.getFileNameWithoutExtension() : id;
}

bool BridgeFormat::doesPluginStillExist (const juce::PluginDescription& d)
{
    if (d.fileOrIdentifier.startsWith ("bridge:pc|"))
        return loadPcConfig().isSet(); // PC에 있는지는 열 때 안다

    juce::String runtimeId;
    juce::File file;
    if (! parseIdentifier (d.fileOrIdentifier, runtimeId, file))
        return false;
    return runtimeId == "addon" || file.exists(); // 다른 앱의 폴더는 들여다볼 수 없다: 열 때 안다
}

void BridgeFormat::createPluginInstance (const juce::PluginDescription& d, double sampleRate, int blockSize,
                                         PluginCreationCallback callback)
{
    juce::String runtimeId, error;
    juce::File file;
    if (d.fileOrIdentifier.startsWith ("bridge:pc|"))
        runtimeId = "pc";
    else if (! parseIdentifier (d.fileOrIdentifier, runtimeId, file))
    {
        callback (nullptr, "not a bridged plug-in");
        return;
    }

    auto r = findRuntime (runtimeId);
    if (! edition::windowsHere && ! r && runtimeId != "pc")
    {
        // 스스로 돌리는 판에서 만든 곡: 같은 플러그인이 따로 까는 앱에 있으면 그것으로 연다
        for (const auto& known : knownBridgedPlugins (engine_))
            if (known.fileOrIdentifier.startsWith ("bridge:addon|") && known.name == d.name && known.uniqueId == d.uniqueId)
            {
                createPluginInstance (known, sampleRate, blockSize, std::move (callback));
                return;
            }
    }
    if (! r || ! r->isAvailable())
    {
        callback (nullptr, r ? r->problem : u8 ("이 기기에는 없는 브리지 런타임이에요: ") + runtimeId);
        return;
    }

    if (asyncCreation.load() && juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        // 뒤 스레드에서 띄우고, 결과는 메시지 스레드로 넘긴다 (JUCE 비동기 생성 규칙)
        ++loadingCount;
        auto shared = std::make_shared<PluginCreationCallback> (std::move (callback));
        juce::Thread::launch ([runtime = *r, d, sampleRate, blockSize, shared]
        {
            juce::String err;
            auto box = std::make_shared<std::unique_ptr<BridgedInstance>> (BridgedInstance::create (runtime, d, sampleRate, blockSize, err));
            const auto posted = juce::MessageManager::callAsync ([box, err, shared, name = d.name]
            {
                --loadingCount;
                std::unique_ptr<juce::AudioPluginInstance> instance (box->release());
                (*shared) (std::move (instance), err);
                if (onLoaded)
                    onLoaded (name, err);
            });
            if (! posted)
                --loadingCount;
        });
        return;
    }

    auto instance = BridgedInstance::create (*r, d, sampleRate, blockSize, error);
    if (instance == nullptr)
    {
        callback (nullptr, error);
        return;
    }

    callback (std::move (instance), {});
}

} // namespace pd::bridge
