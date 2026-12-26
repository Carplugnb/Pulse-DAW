// 실기기 시나리오 2 (Windows 플러그인: Wine + Box64) · 6 · 7 (그것을 다른 앱에 빌려주고 빌려 쓰기)과 공통 도구.
// 시나리오 3 (곡 하나 끝까지)은 DeviceScenarioSong.cpp.
#include "DeviceScenario.h"
#include "../bridge/WinScreen.h"
#include "../bridge/GpuInfo.h"
#include <sys/stat.h>
#include <unistd.h>
#include "../bridge/RemoteEditor.h"
#include <set>
#include "../bridge/AddOn.h"
#include "../bridge/Bridge.h"
#include "../bridge/HostSide.h"
#if ! defined (_WIN32)
 #include <dirent.h>
#endif
#include "../engine/AppFolders.h"
#include "../engine/Presets.h"
#include "../ui/SystemInfo.h"

namespace pd
{

namespace
{
    /** 이 앱이 띄운 Box64 · Wine 프로세스 수와 그 메모리 합 (MB). /proc 을 읽는다 (같은 앱 사용자만 보인다). */
    std::pair<int, int> emulatedProcesses (juce::StringArray& names)
    {
        int count = 0;
        juce::int64 rssKb = 0;
        juce::Array<juce::File> dirs;
       #if ! defined (_WIN32)
        if (auto* d = ::opendir ("/proc"))
        {
            while (auto* e = ::readdir (d))
                if (e->d_name[0] >= '1' && e->d_name[0] <= '9')
                    dirs.add (juce::File ("/proc/" + juce::String (e->d_name)));
            ::closedir (d);
        }
       #endif
        for (const auto& dir : dirs)
        {
            juce::MemoryBlock raw;
            dir.getChildFile ("cmdline").loadFileAsData (raw); // /proc 파일은 크기가 0 으로 보여서 읽고도 false 를 돌려준다 (그래서 늘 0개로 세었다)
            if (raw.isEmpty())
                continue;
            juce::String cmd (static_cast<const char*> (raw.getData()), raw.getSize());
            cmd = cmd.replaceCharacter (0, ' ').trim();
            if (! (cmd.containsIgnoreCase ("box64") || cmd.containsIgnoreCase ("wine") || cmd.containsIgnoreCase ("PocketDAWBridge")
                   || cmd.endsWithIgnoreCase (".exe")))
                continue;
            ++count;
            names.addIfNotAlreadyThere (cmd.fromLastOccurrenceOf ("/", false, false).upToFirstOccurrenceOf (" ", false, false).substring (0, 24));
            for (const auto& line : juce::StringArray::fromLines (dir.getChildFile ("status").loadFileAsString()))
                if (line.startsWith ("VmRSS:"))
                    rssKb += line.fromFirstOccurrenceOf (":", false, false).trim().getLargeIntValue();
        }
        return { count, (int) (rssKb / 1024) };
    }

    juce::File downloadsFile (const juce::String& name)
    {
        // 앱 전용 외부 폴더(권한 없이 읽힌다)를 먼저, 그다음 다운로드 폴더
        for (const auto& base : { DeviceScenario::defaultOutputFolder().getParentDirectory(), juce::File ("/sdcard/Download"),
                                  juce::File ("/storage/emulated/0/Download"), juce::File::getCurrentWorkingDirectory() })
            if (base.getChildFile (name).existsAsFile())
                return base.getChildFile (name);
        const auto env = juce::SystemStats::getEnvironmentVariable ("PD_SCENARIO_FILES", {});
        if (env.isNotEmpty() && juce::File (env).getChildFile (name).existsAsFile())
            return juce::File (env).getChildFile (name);
        return {};
    }

    std::optional<bridge::Runtime> wineRuntime()
    {
        // 설치된 것 먼저 (설치 전에도 '설치해 주세요' 자리표시 런타임이 목록에 있다)
        std::optional<bridge::Runtime> placeholder;
        for (auto& r : bridge::findRuntimes())
            if (r.windowsPaths && ! r.isRemote())
            {
                if (r.isAvailable())
                    return r;
                if (! placeholder)
                    placeholder = r;
            }
        return placeholder;
    }

    /** 시험하는 동안만 켜는 들여다보기 파일 (Bridge.cpp wineDebugFolder): DXVK 가 기기 GPU 를 어떻게 보았는지 기록에 남긴다. */
    juce::File wineEnvFile() { return DeviceScenario::defaultOutputFolder().getParentDirectory().getChildFile ("wine-env.txt"); }

    /** 두 그림에서 다른 점 수 (4픽셀마다 하나). 크기가 다르면 0. */
    int samplesChanged (const juce::Image& a, const juce::Image& b)
    {
        int n = 0;
        if (a.isValid() && b.isValid() && a.getBounds() == b.getBounds())
            for (int y = 0; y < a.getHeight(); y += 4)
                for (int x = 0; x < a.getWidth(); x += 4)
                    n += a.getPixelAt (x, y) != b.getPixelAt (x, y) ? 1 : 0;
        return n;
    }

    const char* const linkForTest = "https://example.com/pulse?m=a%2Bb&n=1";
    const char* const dxvkLogSettings = "DXVK_LOG_LEVEL=info\nDXVK_LOG_PATH=none\n";

    /** 가장 최근 브리지 출력에서 GPU 쪽 줄만. */
    juce::StringArray gpuLines()
    {
        auto files = wineEnvFile().getParentDirectory().findChildFiles (juce::File::findFiles, false, "bridge-*.txt");
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        juce::StringArray out;
        for (int i = 0; i < juce::jmin (2, files.size()); ++i)
            for (const auto& line : juce::StringArray::fromLines (files[i].loadFileAsString().getLastCharacters (200000)))
                if (line.startsWith ("err:") || line.startsWith ("warn:") || line.contains ("DXVK: v") || line.contains ("Vulkan:") || line.contains ("Driver")
                    || line.contains ("eature level") || line.contains ("kipping") || line.contains ("resenter") || line.contains ("Mali") || line.contains ("Adreno")
                    || line.contains ("Xclipse") || line.contains ("fixme:") || line.contains ("err:"))
                    out.addIfNotAlreadyThere (line.trim().substring (0, 220));
        while (out.size() > 60)
            out.remove (out.size() - 1);
        return out;
    }

    /** Wine 쪽 기록(검사 · 브리지 출력의 끝부분)을 결과 폴더에 함께 둔다: 기기에서 앱 폴더 밖으로 나오는 것은 결과 폴더뿐이다. */
    void keepWineLogs (const juce::File& out)
    {
        for (const auto* pattern : { "scan-*.txt", "bridge-*.txt", "wineboot*.txt" })
            for (const auto& f : wineEnvFile().getParentDirectory().findChildFiles (juce::File::findFiles, false, pattern))
                out.getChildFile (f.getFileName()).replaceWithText (f.loadFileAsString().getLastCharacters (100000));
    }

    /** 그림 위쪽(시험 신스의 GPU 칸)만. */
    /** 그림을 CPU 로 그리는 가상 기기: Direct3D 로 그리는 칸(시험 신스의 위쪽과 가운데)은 비어 있는 것이 맞다. OpenGL 칸(맨 아래)만 본다 */
    bool noRealGpu()
    {
        const auto n = bridge::gpuInfo().describe();
        return n.containsIgnoreCase ("llvmpipe") || n.containsIgnoreCase ("SwiftShader");
    }

    juce::Image topPart (const juce::Image& img, float share)
    {
        return img.isValid() ? img.getClippedImage (img.getBounds().withHeight (juce::jmax (1, juce::roundToInt ((float) img.getHeight() * share)))) : img;
    }

    juce::Image bottomPart (const juce::Image& img, float share)
    {
        return img.isValid() ? img.getClippedImage (img.getBounds().removeFromBottom (juce::jmax (1, juce::roundToInt ((float) img.getHeight() * share)))) : img;
    }
}

void DeviceScenario::watchHealth (const juce::String& phase)
{
    // 화면 스레드가 이 단계(100ms 마다 불림) 사이에 얼마나 멈췄는지
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (watchedPhase_ == phase && lastPoll_ > 0.0) // 새 단계의 첫 번째는 앞 단계와의 사이라 세지 않는다
        worstGapMs_ = juce::jmax (worstGapMs_, now - lastPoll_ - 100.0);
    lastPoll_ = now;
    watchedPhase_ = phase;

    if (juce::Time::getMillisecondCounter() - lastHealthLog_ < 5000)
        return;
    lastHealthLog_ = juce::Time::getMillisecondCounter();
    juce::StringArray names;
    const auto [count, rss] = emulatedProcesses (names);
    juce::String audio;
    if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
        audio = ", xruns " + juce::String (dev->getXRunCount() - xruns0_);
    log (phase + ": screen stalled up to " + juce::String (juce::roundToInt (worstGapMs_)) + " ms, app peak " + juce::String (peakMemoryKb() / 1024) + " MB, "
         + juce::String (count) + " Wine/Box64 processes " + juce::String (rss) + " MB [" + names.joinIntoString (" ") + "]" + audio
         + ", CPU " + juce::String (juce::roundToInt (session_.engine().getDeviceManager().getCpuUsage() * 100.0)) + "%");
}

void DeviceScenario::buildWine()
{
    then (500, [this]
    {
        log ("device " + juce::SystemStats::getDeviceManufacturer() + " " + juce::SystemStats::getDeviceDescription() + ", cores "
             + juce::String (juce::SystemStats::getNumCpus()) + ", RAM " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB");
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
        {
            xruns0_ = dev->getXRunCount();
            log ("audio " + juce::String (juce::roundToInt (dev->getCurrentSampleRate())) + " Hz, buffer " + juce::String (dev->getCurrentBufferSizeSamples()));
        }
        log ("GPU " + bridge::gpuInfo().describe());
        wineEnvFile().replaceWithText (dxvkLogSettings);
        // 지난 시험 프로젝트를 다시 열면 그 안의 Wine 플러그인들이 접두 만들기와 겹쳐 떠서 시간이 몇 배로 늘었다:
        // 새 프로젝트에서 시작한다
        if (session_.isPlaying())
            session_.togglePlay();
        session_.newProject (false);
        // 소리가 나는 동안 브리지를 띄워야 렉·끊김이 보인다: 반복 재생
        session_.setLoopRange (0.0, 16.0);
        if (! session_.isPlaying())
            session_.togglePlay();
    });

    // 1. 런타임 묶음 설치 (이미 있으면 건너뛴다)
    then (300, [this]
    {
        // reinstall-runtime 파일을 넣으면 깔린 묶음이 있어도 새로 깐다 (한 번)
        const auto reinstall = downloadsFile ("reinstall-runtime");
        const auto force = reinstall.existsAsFile();
        if (force)
            reinstall.deleteFile();
        if (auto r = wineRuntime(); ! force && r && r->isAvailable())
        {
            log ("wine runtime already installed");
            bgDone_ = true;
            return;
        }
        const auto zip = downloadsFile ("pd-wine-runtime.zip");
        check (zip.existsAsFile(), "the Wine runtime pack was pushed to the device (Download/pd-wine-runtime.zip)");
        if (! zip.existsAsFile())
        {
            bgDone_ = true;
            return;
        }
        {
            juce::FileInputStream probe (zip);
            log ("runtime pack " + juce::String (zip.getSize() / (1024 * 1024)) + " MB, readable " + juce::String (probe.openedOk() ? "yes" : "no: " + probe.getStatus().getErrorMessage()));
        }
        t0_ = juce::Time::getMillisecondCounterHiRes();
        bgDone_ = false;
        bgThread_ = std::thread ([this, zip]
        {
            juce::FileInputStream in (zip);
            juce::String error;
            const auto id = bridge::installRuntime (in, "wine", error);
            bgResult_ = id.isNotEmpty() ? "installed " + id : "install failed: " + error;
            bgDone_ = true;
        });
    });
    waitUntil ("runtime install", 8 * 60 * 1000, [this] { watchHealth ("installing runtime"); return bgDone_.load(); });
    then (100, [this]
    {
        if (bgThread_.joinable())
            bgThread_.join();
        if (bgResult_.isNotEmpty())
            log (bgResult_ + " in " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s");
        const auto r = wineRuntime();
        check (r && r->isAvailable(), "the Wine + Box64 runtime is usable" + (r ? juce::String (" (") + r->problem + ")" : juce::String()));
        if (r)
            log ("runtime root " + r->root.getFullPathName() + ", launcher " + r->launcher.joinIntoString (" "));
    });

    // 2. Windows 준비 (접두, 처음 한 번 wineboot) — 앱 화면이 멈추지 않는지 같이 본다
    then (100, [this]
    {
        const auto r = wineRuntime();
        if (! r || ! r->isAvailable())
        {
            bgDone_ = true;
            return;
        }
        log ("prefix ready before: " + juce::String (bridge::isPrefixReady (*r) ? "yes" : "no"));
        // 진단: Box64 가 이 기기에서 뜨는지, 명령이 어떻게 생겼는지
        {
            const auto cmd = r->programCommand ({ "wineboot", "-i" });
            log ("wineboot command: " + cmd.joinIntoString (" ").substring (0, 600));
            log ("wineboot command tail: " + cmd.joinIntoString (" ").substring (600));
            auto envOnly = cmd;
            const auto at = envOnly.indexOf (r->launcher[0]);
            if (at > 0)
                envOnly.removeRange (at, envOnly.size() - at);
            auto version = envOnly;
            version.add (r->launcher[0]);
            version.add ("--version");
            auto niceVersion = envOnly;
            niceVersion.addArray ({ "/system/bin/nice", "-n", "10", r->launcher[0], "--version" });
            auto wineVersion = envOnly;
            wineVersion.addArray ({ r->launcher[0], r->launcher.size() > 1 ? r->launcher[1] : juce::String(), "--version" });
            // 셸로 감싸서 신호로 죽었는지(128+신호) 보이게
            const auto root = r->launcher[0].upToLastOccurrenceOf ("/box64/", false, false);
            const auto envText = envOnly.joinIntoString (" ", 1).replace (";", "\\;");
            const auto ld = root + "/aarch64-libs/ld-linux-aarch64.so.1";
            auto shProbe = [] (const juce::String& line) { return juce::StringArray { "/system/bin/sh", "-c", line + " 2>&1; echo rc=$?" }; };
            for (const auto& probe : { shProbe (ld.quoted() + " --version | head -1"),
                                       shProbe (ld.quoted() + " --list " + r->launcher[0].quoted()),
                                       shProbe ("/system/bin/env " + envText + " " + r->launcher[0].quoted() + " --version"),
                                       shProbe ("/system/bin/env " + envText + " GLIBC_TUNABLES=glibc.pthread.rseq=0 " + r->launcher[0].quoted() + " --version"),
                                       shProbe ("/system/bin/env " + envText + " BOX64_LOG=2 BOX64_NOBANNER=0 " + r->launcher[0].quoted() + " " + r->launcher[1].quoted() + " --version | tail -20"),
                                       shProbe ("cat /proc/self/status | grep -i seccomp; getprop ro.build.version.sdk") })
            {
                juce::ChildProcess c;
                if (c.start (probe, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
                    log ("probe2 " + probe[2].fromLastOccurrenceOf ("Runtimes/wine", false, false).substring (0, 60) + ": "
                         + c.readAllProcessOutput().trim().replace ("\n", " | ").substring (0, 900));
            }
            for (const auto& probe : { version, niceVersion, wineVersion,
                                       juce::StringArray { r->launcher[0], "--version" },
                                       juce::StringArray { "/system/bin/sh", "-c", "id; ls -l " + r->launcher[0].quoted() + "; uname -a" } })
            {
                juce::ChildProcess c;
                if (c.start (probe, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
                {
                    const auto text = c.readAllProcessOutput();
                    log ("probe " + probe.joinIntoString (" ").fromLastOccurrenceOf ("Runtimes/wine", false, false).substring (0, 80) + " exit " + juce::String ((int) c.getExitCode()) + ": "
                         + text.trim().replace ("\n", " | ").substring (0, 400));
                }
                else
                    log ("probe " + probe[0] + " did not start");
            }
        }
        t0_ = juce::Time::getMillisecondCounterHiRes();
        worstGapMs_ = 0.0;
        lastPoll_ = 0.0;
        bgDone_ = false;
        bgThread_ = std::thread ([this, runtime = *r]
        {
            juce::String wlog;
            const auto ok = bridge::preparePrefix (runtime, wlog);
            bgResult_ = (ok ? "prefix ready: " : "prefix FAILED: ") + wlog;
            bgDone_ = true;
        });
    });
    waitUntil ("wineboot", 12 * 60 * 1000, [this] { watchHealth ("wineboot"); return bgDone_.load(); });
    then (100, [this]
    {
        if (bgThread_.joinable())
            bgThread_.join();
        for (const auto& line : juce::StringArray::fromLines (bgResult_))
            if (line.trim().isNotEmpty())
                log ("  " + line.substring (0, 300));
        const auto r = wineRuntime();
        check (r && bridge::isPrefixReady (*r), "Windows is prepared once (wineboot, " + juce::String (juce::roundToInt ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0)) + " s)");
        check (worstGapMs_ < 700.0, "the screen keeps moving while Windows is prepared (worst stall " + juce::String (juce::roundToInt (worstGapMs_)) + " ms)");
    });

    // 3. 시험 신스(PDTestSynth.vst3, Windows x64)를 플러그인 폴더에 넣고 브라우저처럼 검사
    then (100, [this]
    {
        const auto r = wineRuntime();
        const auto synthZip = downloadsFile ("pd-testsynth.zip");
        check (synthZip.existsAsFile(), "the Windows test synth was pushed to the device (Download/pd-testsynth.zip)");
        if (! r || r->pluginFolders.isEmpty() || ! synthZip.existsAsFile())
            return;
        const auto folder = r->pluginFolders.getFirst();
        folder.createDirectory();
        juce::ZipFile zip (synthZip);
        const auto result = zip.uncompressTo (folder, true);
        check (result.wasOk() && folder.getChildFile ("PDTestSynth.vst3").isDirectory(), "the test synth is in the Windows VST3 folder (" + result.getErrorMessage() + ")");
        worstGapMs_ = 0.0;
        lastPoll_ = 0.0;
        t0_ = juce::Time::getMillisecondCounterHiRes();
        main_.showSide (MainComponent::Side::browser);
        main_.browser().showInstruments();
        main_.browser().rescanAfterImport();
        snap ("w1-scanning");
    });
    waitUntil ("bridge scan", 8 * 60 * 1000, [this] { watchHealth ("scanning"); return ! main_.browser().isScanning(); });
    then (300, [this]
    {
        const auto known = bridge::knownBridgedPlugins (session_.engine());
        juce::StringArray names;
        for (auto& d : known)
            names.add (d.name);
        log ("scan took " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s: " + main_.browser().lastScanMessage() + " [" + names.joinIntoString (", ") + "]");
        check (names.contains ("PDTestSynth"), "the Windows synth is found through Wine + Box64");
        keepWineLogs (out_);
        check (worstGapMs_ < 700.0, "the screen keeps moving while scanning (worst stall " + juce::String (juce::roundToInt (worstGapMs_)) + " ms)");
        snap ("w2-scanned");
    });

    // 4. 트랙에 넣기: 넣는 순간 화면이 멈추지 않고, 뒤에서 뜬 뒤 소리가 나는지
    then (300, [this]
    {
        const juce::PluginDescription* synth = nullptr;
        const auto known = bridge::knownBridgedPlugins (session_.engine());
        for (auto& d : known)
            if (d.name == "PDTestSynth")
                synth = &d;
        if (synth == nullptr)
            return;
        worstGapMs_ = 0.0;
        lastPoll_ = 0.0;
        t0_ = juce::Time::getMillisecondCounterHiRes();
        auto* t = session_.addPluginTrack (*synth);
        const auto took = juce::Time::getMillisecondCounterHiRes() - t0_;
        check (t != nullptr, "the Windows synth goes on a new track (" + session_.lastPluginError() + ")");
        check (took < 700.0, "adding it does not freeze the screen (" + juce::String (juce::roundToInt (took)) + " ms)");
        if (t != nullptr)
            joinTrack_ = t->itemID;
    });
    waitUntil ("bridged synth loads", 6 * 60 * 1000, [this]
    {
        watchHealth ("loading plug-in");
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        return ext == nullptr || ext->getAudioPluginInstance() != nullptr || ! ext->isInitialisingAsync();
    });
    then (300, [this]
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        auto* inst = ext != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) : nullptr;
        log ("plug-in start took " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s"
             + (ext != nullptr && ext->getLoadError().isNotEmpty() ? ", error: " + ext->getLoadError() : juce::String()));
        check (inst != nullptr && inst->isAlive(), "the Windows synth runs in Wine + Box64");
        check (worstGapMs_ < 700.0, "the screen keeps moving while it starts (worst stall " + juce::String (juce::roundToInt (worstGapMs_)) + " ms)");
        if (t == nullptr || inst == nullptr)
            return;
        // 4마디 음표를 넣고 그 트랙만 들어 본다
        auto* clip = session_.createClip (*t, 0.0, 16.0);
        for (int i = 0; i < 16; ++i)
            clip->getSequence().addNote (57 + (i % 4) * 3, te::BeatPosition::fromBeats (i * 1.0), te::BeatDuration::fromBeats (0.8), 110, 0, nullptr);
        session_.setSolo (*t, true);
        session_.seek (0.0);
        if (! session_.isPlaying())
            session_.togglePlay();
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            xruns0_ = dev->getXRunCount();
        peak_ = -100.0f;
        session_.takePeakDb (nullptr);
        snap ("w3-loaded");
    });
    for (int i = 0; i < 40; ++i)
        then (250, [this] { peak_ = juce::jmax (peak_, session_.takePeakDb (nullptr)); watchHealth ("playing the Windows synth"); });
    then (100, [this]
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        auto* inst = ext != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) : nullptr;
        if (inst == nullptr)
            return;
        check (peak_ > -40.0f, "the Windows synth is heard (peak " + juce::String (peak_, 1) + " dB)");
        const auto late = inst->numLateBlocks();
        log ("late blocks while playing: " + juce::String (late));
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            check (dev->getXRunCount() - xruns0_ <= 3, "no audio dropouts with the Windows synth (" + juce::String (dev->getXRunCount() - xruns0_) + " xruns, "
                                                         + juce::String (late) + " late bridge blocks)");
        session_.setSolo (*t, false);
        if (session_.isPlaying())
            session_.togglePlay();
        snap ("w4-played");
    });

    // 5. 사용자가 가진 Windows 플러그인 하나 더 (extra-plugin.zip + extra-plugin.txt 의 첫 줄 = 플러그인 이름).
    //    상용 플러그인은 앱에 넣지 않고, 시험할 때만 기기로 보낸다
    then (300, [this]
    {
        extraZip_ = downloadsFile ("extra-plugin.zip");
        const auto nameFile = downloadsFile ("extra-plugin.txt");
        extraName_ = nameFile.existsAsFile() ? nameFile.loadFileAsString().trim().upToFirstOccurrenceOf ("\n", false, false).trim() : juce::String();
        const auto r = wineRuntime();
        if (! extraZip_.existsAsFile() || extraName_.isEmpty() || ! r || r->pluginFolders.isEmpty())
            return log ("no extra plug-in to try");
        const auto folder = r->pluginFolders.getFirst();
        juce::ZipFile zip (extraZip_);
        const auto result = zip.uncompressTo (folder, true);
        check (result.wasOk(), extraName_ + " goes into the Windows VST3 folder (" + result.getErrorMessage() + ")");
        worstGapMs_ = 0.0;
        lastPoll_ = 0.0;
        t0_ = juce::Time::getMillisecondCounterHiRes();
        main_.showSide (MainComponent::Side::browser);
        main_.browser().showInstruments();
        main_.browser().rescanAfterImport();
    });
    waitUntil ("extra plug-in scan", 10 * 60 * 1000, [this] { watchHealth ("scanning extra"); return extraName_.isEmpty() || ! main_.browser().isScanning(); });
    pluginSteps();

    // 7b. Windows 프로그램이 여는 인터넷 주소가 앱까지 오는지 (세럼의 인증 단추가 이 길이다). 브라우저는 열지 않는다
    then (100, [this]
    {
        links_.clear();
        linkOpener_.reset();
        if (const auto r = wineRuntime(); r && r->isAvailable())
        {
            linkOpener_ = std::make_unique<juce::ChildProcess>();
            linkOpener_->start (r->programCommand ({ "start", linkForTest }), juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr);
        }
    });
    waitUntil ("a web page opened inside Wine", 60 * 1000, [this]
    {
        links_.addArray (bridge::takeOpenedLinks());
        return linkOpener_ == nullptr || ! links_.isEmpty();
    });
    then (100, [this]
    {
        if (linkOpener_ != nullptr)
        {
            check (links_.contains (linkForTest), "a web page opened by a Windows program reaches the app (" + links_.joinIntoString (" | ") + ")");
            if (links_.isEmpty() && ! linkOpener_->isRunning())
                for (const auto& line : juce::StringArray::fromLines (linkOpener_->readAllProcessOutput().getLastCharacters (1500)))
                    log ("  start: " + line);
        }
        linkOpener_.reset();
    });

    // 8. 이 GPU 에서 다른 DXVK 로는 어떤지: 고르는 규칙(GpuInfo::dxvk)이 맞는지 기기마다 알아 둔다 (기록만 하고 판정하지 않는다)
    then (300, [this]
    {
        for (const auto& line : gpuLines())
            log ("  gpu: " + line);
        joinTrack_ = {};
        if (extraName_ != "PDTestSynth" || noRealGpu() || ! winscreen::hasVulkan() || ! wineRuntime() || ! wineRuntime()->root.getChildFile ("dxvk").isDirectory())
            return extraName_.clear();
        extraName_ = bridge::gpuInfo().dxvk() == "1.10.3" ? "2.4.1" : "1.10.3";
        wineEnvFile().replaceWithText (dxvkLogSettings + ("PD_DXVK=" + extraName_) + "\n");
        // Wine 프로세스를 새로 띄우려면 그 프로세스를 나눠 쓰는 플러그인이 모두 없어야 한다
        for (auto* t : te::getAudioTracks (session_.edit()))
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)))
                if (dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) != nullptr)
                    session_.deleteTrack (*t);
    });
    then (4000, [this]
    {
        if (extraName_.isEmpty())
            return;
        const auto known = bridge::knownBridgedPlugins (session_.engine());
        for (auto& d : known)
            if (d.name == "PDTestSynth")
                if (auto* t = session_.addPluginTrack (d))
                {
                    joinTrack_ = t->itemID;
                    break;
                }
    });
    waitUntil ("the synth with the other DXVK loads", 2 * 60 * 1000, [this]
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        return ext == nullptr || ext->getAudioPluginInstance() != nullptr || ! ext->isInitialisingAsync();
    });
    then (300, [this]
    {
        screenCache_ = {};
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        if (auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr)
        {
            main_.showPanel (MainComponent::Panel::plugins);
            main_.pluginsArea().openView (t->itemID, ext->itemID, PluginDetailView::View::native);
        }
    });
    waitUntil ("the GPU part with the other DXVK", 25 * 1000, [this]
    {
        auto* view = remoteView();
        return view == nullptr || ! view->usesScreen() || view->errorText().isNotEmpty() || colourCount (topPart (screenImage(), 0.5f)) > 60;
    });
    then (1500, [this]
    {
        if (auto* view = remoteView(); view != nullptr && extraName_.isNotEmpty())
        {
            const auto img = screenImage (true);
            log ("with DXVK " + extraName_ + " (" + wineRuntime()->root.getChildFile (".dxvk").loadFileAsString() + "): GPU part "
                 + juce::String (colourCount (topPart (img, 0.5f))) + " colours, whole screen " + juce::String (colourCount (img)) + ". " + view->describeScreen());
            for (const auto& line : gpuLines())
                log ("  gpu: " + line);
            juce::PNGImageFormat png;
            if (auto out = out_.getChildFile ("x6-dxvk-" + extraName_ + ".png").createOutputStream())
                png.writeImageToStream (img, *out);
            main_.pluginsArea().closeDetail();
        }
        keepWineLogs (out_);
        wineEnvFile().deleteFile();
    });
}

/** 이름이 extraName_ 인 플러그인 하나를 트랙에 넣고, 소리와 자체 화면이 되는지: 이 앱이 돌릴 때(2)도, 다른 앱이 돌려 줄 때(7)도 같다 */
void DeviceScenario::pluginSteps()
{
    then (300, [this]
    {
        if (extraName_.isEmpty())
            return;
        const juce::PluginDescription* found = nullptr;
        const auto known = bridge::knownBridgedPlugins (session_.engine());
        juce::StringArray names;
        for (auto& d : known)
        {
            names.add (d.name);
            if (d.name.containsIgnoreCase (extraName_))
                found = &d;
        }
        log ("extra scan took " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s: " + main_.browser().lastScanMessage() + " [" + names.joinIntoString (", ") + "]");
        check (found != nullptr, extraName_ + " is found through Wine + Box64");
        if (found == nullptr)
        {
            extraName_.clear();
            return;
        }
        t0_ = juce::Time::getMillisecondCounterHiRes();
        auto* t = session_.addPluginTrack (*found);
        check (t != nullptr, extraName_ + " goes on a new track (" + session_.lastPluginError() + ")");
        if (t != nullptr)
            joinTrack_ = t->itemID;
        else
            extraName_.clear();
    });
    waitUntil ("extra plug-in loads", 8 * 60 * 1000, [this]
    {
        watchHealth ("loading extra");
        if (extraName_.isEmpty())
            return true;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        return ext == nullptr || ext->getAudioPluginInstance() != nullptr || ! ext->isInitialisingAsync();
    });
    then (300, [this]
    {
        if (extraName_.isEmpty())
            return;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        auto* inst = ext != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) : nullptr;
        log (extraName_ + " start took " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s"
             + (ext != nullptr && ext->getLoadError().isNotEmpty() ? ", error: " + ext->getLoadError() : juce::String()));
        check (inst != nullptr && inst->isAlive(), extraName_ + " runs in Wine + Box64");
        if (t == nullptr || inst == nullptr)
        {
            extraName_.clear();
            return;
        }
        log (extraName_ + ": " + juce::String (inst->getParameters().size()) + " parameters, " + juce::String (inst->getNumPrograms()) + " programs");
        auto* clip = session_.createClip (*t, 0.0, 16.0);
        for (int i = 0; i < 16; ++i)
            clip->getSequence().addNote (57 + (i % 4) * 3, te::BeatPosition::fromBeats (i * 1.0), te::BeatDuration::fromBeats (0.8), 110, 0, nullptr);
        session_.setSolo (*t, true);
        session_.seek (0.0);
        if (! session_.isPlaying())
            session_.togglePlay();
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            xruns0_ = dev->getXRunCount();
        peak_ = -100.0f;
        session_.takePeakDb (nullptr);
        snap ("x1-loaded");
    });
    for (int i = 0; i < 40; ++i)
        then (250, [this] { if (extraName_.isNotEmpty()) peak_ = juce::jmax (peak_, session_.takePeakDb (nullptr)); watchHealth ("playing extra"); });
    then (100, [this]
    {
        if (extraName_.isEmpty())
            return;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        auto* inst = ext != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) : nullptr;
        check (peak_ > -40.0f, extraName_ + " is heard (peak " + juce::String (peak_, 1) + " dB)");
        if (inst != nullptr)
            log (extraName_ + " late blocks: " + juce::String (inst->numLateBlocks()) + ", alive " + juce::String (inst->isAlive() ? "yes" : "no"));
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            log (extraName_ + " xruns: " + juce::String (dev->getXRunCount() - xruns0_));
        if (t != nullptr)
            session_.setSolo (*t, false);
        if (session_.isPlaying())
            session_.togglePlay();
        logMemory ("plug-in loaded, screen closed");
        snap ("x2-played");
    });

    // 6. 플러그인 자체 화면을 앱 안에서: 열고 → 그림이 오고 → 톡 하면 화면이 바뀐다
    then (300, [this]
    {
        if (extraName_.isEmpty())
            return;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
        auto* inst = ext != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) : nullptr;
        check (inst != nullptr && inst->hasEditor(), extraName_ + " offers its own screen inside the app");
        if (inst == nullptr || ! inst->hasEditor())
            return;
        main_.showPanel (MainComponent::Panel::plugins);
        main_.pluginsArea().openView (t->itemID, ext->itemID, PluginDetailView::View::native);
        t0_ = juce::Time::getMillisecondCounterHiRes();
    });
    waitUntil ("plug-in screen arrives", 2 * 60 * 1000, [this]
    {
        watchHealth ("opening plug-in screen");
        auto* view = remoteView();
        // 첫 그림은 빈 창일 수 있다 (플러그인이 화면을 다 그리기 전): 그려질 때까지
        return extraName_.isEmpty() || view == nullptr || view->errorText().isNotEmpty() || view->looksBlank()
               || ((view->framesReceived() > 0 || view->usesScreen()) && colourCount (screenImage()) > 20);
    });
    then (100, [this]
    {
        if (auto* view = remoteView())
        {
            log ("plug-in windows: " + view->windowsInfo());
            log ("plug-in screen path: " + juce::String (view->usesScreen() ? "app X server (winex11 + Vortek)" : "captured frames")
                 + ", X server " + juce::String (winscreen::running() ? "on" : "off") + ", Vulkan " + juce::String (winscreen::hasVulkan() ? "yes" : "no")
                 + ", X windows " + juce::String (winscreen::mappedWindows()));
            log ("plug-in screen state: " + view->describeScreen());
            for (const auto& line : gpuLines())
                log ("  gpu: " + line);
            log ("auto method colours: " + juce::String (colourCount (screenImage (true))));
            if (! view->usesScreen() && colourCount (view->snapshot()) <= 20)
                view->setMethod (2); // 다른 방법: WM_PRINTCLIENT
        }
    });
    waitUntil ("plug-in screen (print method)", 12 * 1000, [this]
    {
        auto* view = remoteView();
        return extraName_.isEmpty() || view == nullptr || view->usesScreen() || colourCount (view->snapshot()) > 20;
    });
    then (100, [this]
    {
        if (auto* view = remoteView())
        {
            log ("after method change colours: " + juce::String (colourCount (view->snapshot())));
            view->setMethod (-1);
        }
    });
    // 시험 신스는 위쪽이 GPU(Direct2D)로 그리는 칸이다: 손대지 않아도 그 칸까지 그려지는지 (한 번만 그리는 플러그인도 보여야 한다)
    waitUntil ("the GPU part of the plug-in screen", 20 * 1000, [this]
    {
        auto* view = remoteView();
        return extraName_ != "PDTestSynth" || noRealGpu() || view == nullptr || ! view->usesScreen() || colourCount (topPart (screenImage(), 0.5f)) > 60;
    });
    then (1500, [this]
    {
        auto* view = remoteView();
        if (extraName_.isEmpty())
            return;
        if (view != nullptr && view->usesScreen())
        {
            log ("plug-in screen state: " + view->describeScreen());
            check (! main_.isRenderingWithGpu(), "the app's own GPU screen is out of the way of the plug-in's screen");
            if (extraName_ == "PDTestSynth")
            {
                const auto n = colourCount (topPart (screenImage (true), 0.5f));
                if (noRealGpu())
                    log ("no GPU in this device: the part drawn with Direct3D stays empty (" + juce::String (n) + " colours)");
                else
                    check (n > 60, "the part drawn with the GPU shows without a touch (" + juce::String (n) + " colours)");
                if (const auto r = wineRuntime(); r && bridge::hasOpenGL (*r))
                {
                    const auto gl = colourCount (bottomPart (screenImage(), 0.15f)); // 시험 신스 맨 아래 칸 (tests/plugin/GlPanel.cpp)
                    check (gl > 60, "the part drawn with OpenGL shows too (" + juce::String (gl) + " colours)");
                }
            }
        }
        check (view != nullptr && (view->framesReceived() > 0 || view->usesScreen()),
               extraName_ + "'s screen shows in the app (" + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s"
               + (view != nullptr && view->errorText().isNotEmpty() ? ", " + view->errorText() : juce::String())
               + (view != nullptr ? ", " + view->editorArea().toString() : juce::String()) + ")");
        if (view == nullptr || (view->framesReceived() == 0 && ! view->usesScreen()))
            return;
        logMemory ("plug-in screen open");
        // 화면이 비지 않았는지 (모두 같은 색이 아님)
        const auto img = screenImage (true);
        const auto colours = colourCount (img);
        check (colours > 20, extraName_ + "'s screen is drawn, not blank (" + juce::String (colours) + " colours)");
        juce::PNGImageFormat png;
        if (auto out = out_.getChildFile ("x3-screen-raw.png").createOutputStream())
            png.writeImageToStream (img, *out);
        snap ("x3-screen");
        frames0_ = view->framesReceived();
        before_ = img;
        // 가운데쯤을 톡 (세럼: 오실레이터 쪽 칸)
        const auto area = view->editorArea();
        view->sendTap ({ area.getWidth() / 2, noRealGpu() ? area.getHeight() * 9 / 10 : area.getHeight() / 3 });
    });
    then (3000, [this]
    {
        auto* view = remoteView();
        if (extraName_.isEmpty() || view == nullptr || ! before_.isValid())
            return;
        const auto after = screenImage (true);
        const auto diff = samplesChanged (before_, after);
        log (extraName_ + " screen after a tap: " + juce::String (view->framesReceived() - frames0_) + " updates, " + juce::String (diff) + " samples changed");
        check (view->framesReceived() > frames0_ || diff > 0, extraName_ + "'s screen answers a tap");
        snap ("x4-tapped");
        if (view->usesScreen())
        {
            juce::PNGImageFormat png;
            if (auto out = out_.getChildFile ("x4-screen-raw.png").createOutputStream())
                png.writeImageToStream (after, *out);
        }
    });

    // 6b. 화면 옆의 도구: 크게 → 누른 자리가 그림과 맞고, 옮기기 → 플러그인은 그대로 두고 화면만, 작게 → 한눈에
    then (300, [this]
    {
        auto* view = remoteView();
        auto* detail = main_.pluginsArea().detail();
        if (extraName_.isEmpty() || view == nullptr || ! view->usesScreen() || detail == nullptr)
            return;
        auto* tools = detail->screenTools();
        check (tools != nullptr && tools->closerButton().isShowing() && view->screen()->zoom() < 1.01f, "a Windows plug-in's screen has the tools beside it");
        if (tools != nullptr)
            tapOn (tools->closerButton());
    });
    then (1200, [this]
    {
        auto* view = remoteView();
        auto* detail = main_.pluginsArea().detail();
        if (extraName_.isEmpty() || view == nullptr || ! view->usesScreen() || detail == nullptr || detail->screenTools() == nullptr)
            return;
        const auto z = view->screen()->zoom();
        check (z >= 1.55f, "one tap enlarges it (x" + juce::String (z, 2) + ")");
        const auto image = screenImage (true);
        // 키운 자리에는 빨강 · 하양 · 검정 넓은 면과 경계뿐이다. 빌려 온 화면은 반 크기로 읽어 경계가 더 적다: 빈 화면(한두 가지)만 가려내면 된다
        check (colourCount (image) > 6, "the enlarged screen is drawn (" + juce::String (colourCount (image)) + " colours)");
        juce::PNGImageFormat png;
        if (auto out = out_.getChildFile ("x4z-zoomed-raw.png").createOutputStream())
            png.writeImageToStream (image, *out);
        const auto lands = [&] (juce::Point<float> at)
        {
            const auto r = view->touchForTest (at);
            if (r.size() < 7)
                return false;
            const auto scale = juce::jmin ((float) r[2] / (float) r[4], (float) r[3] / (float) r[5]) * (float) r[6] / 1000.0f;
            // 키운 뒤에도 가운데는 가운데: 거기서 떨어진 만큼을 배율로 나눈다
            const auto expected = [scale] (float f, int seen, int content) { return juce::jlimit (0.0f, (float) content - 1.0f, (float) content * 0.5f + (f - 0.5f) * (float) seen / scale); };
            const auto x = expected (at.x, r[2], r[4]), y = expected (at.y, r[3], r[5]);
            log ("  tap at " + juce::String (at.x, 2) + ", " + juce::String (at.y, 2) + " of " + juce::String (r[2]) + "x" + juce::String (r[3]) + " -> "
                 + juce::String (r[0]) + ", " + juce::String (r[1]) + " in " + juce::String (r[4]) + "x" + juce::String (r[5]) + ", expected " + juce::String (juce::roundToInt (x)) + ", " + juce::String (juce::roundToInt (y)));
            return std::abs ((float) r[0] - x) <= 2.5f && std::abs ((float) r[1] - y) <= 2.5f;
        };
        check (lands ({ 0.5f, 0.5f }) && lands ({ 0.62f, 0.4f }), "a tap on the enlarged screen lands on what is drawn there");
        snap ("x4z-zoomed");
        tapOn (detail->screenTools()->moveButton());
    });
    then (600, [this]
    {
        auto* view = remoteView();
        auto* detail = main_.pluginsArea().detail();
        if (extraName_.isEmpty() || view == nullptr || ! view->usesScreen() || detail == nullptr || detail->screenTools() == nullptr)
            return;
        // 옮기기: 톡 해도 플러그인의 마우스는 그대로, 두 손가락으로 벌리면 커진다
        const auto z = view->screen()->zoom();
        const auto before = view->touchForTest ({ 0.3f, 0.7f }), after = view->touchForTest ({ 0.7f, 0.3f });
        check (before.size() == 7 && after.size() == 7 && before[0] == after[0] && before[1] == after[1], "with the move tool a finger does not touch the plug-in");
        view->touchForTest ({ 0.6f, 0.5f }, 1.4f);
        check (view->screen()->zoom() > z * 1.3f, "spreading two fingers enlarges it further (x" + juce::String (view->screen()->zoom(), 2) + ")");
        snap ("x4z-moved");
        tapOn (detail->screenTools()->operateButton());
        for (int i = 0; i < 6; ++i)
            detail->screenTools()->furtherButton().triggerClick();
    });
    then (1200, [this]
    {
        auto* view = remoteView();
        if (extraName_.isNotEmpty() && view != nullptr && view->usesScreen())
            check (view->screen()->zoom() < 1.01f, "zooming out shows the whole plug-in again");
        main_.pluginsArea().closeDetail();
    });
    then (3000, [this] { if (extraName_.isNotEmpty()) logMemory ("plug-in screen closed"); });

    // 7. 닫았다 다시 열어도 보이는지 (화면을 떼면 GL 자원이 모두 사라진다: 두 번째부터 까맣던 적이 있다)
    for (int round = 2; round <= 3; ++round)
    {
        then (300, [this]
        {
            before_ = {};
            screenCache_ = {};
            if (extraName_.isEmpty())
                return;
            auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
            auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr;
            if (ext == nullptr)
                return;
            main_.showPanel (MainComponent::Panel::plugins);
            main_.pluginsArea().openView (t->itemID, ext->itemID, PluginDetailView::View::native);
            t0_ = juce::Time::getMillisecondCounterHiRes();
        });
        waitUntil ("plug-in screen opens again", 60 * 1000, [this]
        {
            auto* view = remoteView();
            return extraName_.isEmpty() || view == nullptr || view->errorText().isNotEmpty()
                   || colourCount (screenImage()) > (extraName_ == "PDTestSynth" && view->usesScreen() ? 60 : 20);
        });
        then (2000, [this, round]
        {
            auto* view = remoteView();
            if (extraName_.isEmpty() || view == nullptr)
                return;
            const auto img = screenImage (true);
            const auto colours = colourCount (img);
            log ("plug-in screen state: " + view->describeScreen());
            check (colours > 20, extraName_ + "'s screen is drawn when opened again (time " + juce::String (round) + ", " + juce::String (colours) + " colours)");
            juce::PNGImageFormat png;
            if (auto out = out_.getChildFile ("x5-again-" + juce::String (round) + ".png").createOutputStream())
                png.writeImageToStream (img, *out);
            main_.pluginsArea().closeDetail();
        });
        then (1500, [] {});
    }

    // 7a. 플러그인 화면을 연 채 다른 화면에 갔다 와도 보이고 눌리는지 (인증하러 브라우저에 다녀오기 · 라이선스 파일 고르기)
    then (300, [this]
    {
        before_ = {};
        screenCache_ = {};
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_));
        if (auto* ext = t != nullptr ? dynamic_cast<te::ExternalPlugin*> (session_.instrumentOf (*t)) : nullptr; ext != nullptr && extraName_.isNotEmpty())
        {
            main_.showPanel (MainComponent::Panel::plugins);
            main_.pluginsArea().openView (t->itemID, ext->itemID, PluginDetailView::View::native);
        }
    });
    waitUntil ("plug-in screen before leaving the app", 60 * 1000, [this]
    {
        auto* view = remoteView();
        return view == nullptr || view->errorText().isNotEmpty() || (view->isOpen() && colourCount (screenImage()) > 20);
    });
    then (2500, [this]
    {
        covered_ = remoteView() != nullptr && remoteView()->usesScreen() && systeminfo::coverForTest (true);
    });
    then (4000, [this]
    {
        if (! covered_)
            return;
        if (auto* view = remoteView())
            log ("app covered by another screen: " + view->describeScreen().upToFirstOccurrenceOf (", scene", false, false));
        systeminfo::coverForTest (false);
    });
    then (2500, [this]
    {
        auto* view = remoteView();
        if (! covered_ || view == nullptr)
            return;
        before_ = screenImage (true);
        const auto colours = colourCount (before_), gpuColours = colourCount (topPart (before_, 0.5f));
        log ("back in the app: " + view->describeScreen());
        check (colours > 20 && (extraName_ != "PDTestSynth" || noRealGpu() || gpuColours > 60),
               extraName_ + "'s screen is still there after leaving the app and coming back (" + juce::String (colours) + " colours, GPU part " + juce::String (gpuColours) + ")");
        const auto area = view->editorArea();
        view->sendTap ({ area.getWidth() / 3, noRealGpu() ? area.getHeight() * 9 / 10 : area.getHeight() / 4 });
    });
    then (2500, [this]
    {
        auto* view = remoteView();
        if (! covered_ || view == nullptr || ! before_.isValid())
            return;
        const auto after = screenImage (true);
        check (after.isValid() && samplesChanged (before_, after) > 0, extraName_ + "'s screen answers a tap after coming back");
        juce::PNGImageFormat png;
        if (auto out = out_.getChildFile ("x5-back.png").createOutputStream())
            png.writeImageToStream (after, *out);
    });

    // 7c. 플러그인 화면을 연 채 기기를 세웠다 눕혀도 그림이 남아 있고, 누른 자리가 그림과 맞는지
    then (100, [this] { wasTall_ = tall(); });
    for (const auto upright : { true, false })
    {
        then (300, [this, upright] { if (remoteView() != nullptr) turnDevice (upright); });
        waitUntil ("turning the device with the plug-in's screen open", 6000, [this, upright] { return remoteView() == nullptr || tall() == upright; }, 20);
        then (2500, [this, upright]
        {
            auto* view = remoteView();
            if (extraName_.isEmpty() || view == nullptr || ! view->usesScreen())
                return;
            const juce::String way (upright ? "upright" : "sideways");
            const auto img = screenImage (true);
            const auto colours = colourCount (img), gpuColours = colourCount (topPart (img, 0.5f));
            log ("held " + way + ": " + view->describeScreen());
            check (tall() == upright && fillsWindow() && colours > 20 && (extraName_ != "PDTestSynth" || noRealGpu() || gpuColours > 60),
                   extraName_ + "'s screen is still there when the device is held " + way + " (" + juce::String (colours) + " colours, GPU part " + juce::String (gpuColours) + ", "
                       + juce::String (main_.getWidth()) + "x" + juce::String (main_.getHeight()) + ")");
            const auto r = view->touchForTest ({ 0.5f, 0.5f });
            check (r.size() == 7 && std::abs (r[0] - r[4] / 2) <= 3 && std::abs (r[1] - r[5] / 2) <= 3,
                   "and a tap in the middle lands in the middle (" + (r.size() == 7 ? juce::String (r[0]) + ", " + juce::String (r[1]) + " of " + juce::String (r[4]) + "x" + juce::String (r[5]) : juce::String ("no screen")) + ")");
            snap ("x6-" + way);
            juce::PNGImageFormat png;
            if (auto out = out_.getChildFile ("x6-" + way + "-raw.png").createOutputStream())
                png.writeImageToStream (img, *out);
        });
    }
    then (100, [this]
    {
        main_.pluginsArea().closeDetail();
        turnDevice (wasTall_);
    });
    waitUntil ("turning the device back", 5000, [this] { return tall() == wasTall_; }, 20);
    then (1500, [] { settings::applyTurn(); });
}

//==============================================================================
/** 6 (공개판): 2번이 준비해 둔 것을, 함께 깔아 둔 닫힌 판에 빌려준다. 그 앱의 7번을 띄우고 다 쓸 때까지 기다린다 */
void DeviceScenario::buildLend()
{
    then (500, [this]
    {
        if (session_.isPlaying())
            session_.togglePlay();
        session_.newProject (Session::ProjectTemplate::empty); // 우리 쪽 플러그인은 모두 놓는다
        const auto r = wineRuntime();
        check (r && r->isAvailable() && bridge::isPrefixReady (*r), "Windows is ready here (scenario 2 has run)");
        juce::StringArray names;
        for (const auto& d : bridge::knownBridgedPlugins (session_.engine()))
            names.add (d.name);
        check (names.contains ("PDTestSynth"), "there is a plug-in to lend [" + names.joinIntoString (", ") + "]");

        // 다른 앱이 가져갈 곡: 저쪽에는 없는 신스와 리버브로
        if (auto* t = session_.addBuiltInTrack ("vial", "Old Pad"))
        {
            if (auto* synth = session_.instrumentOf (*t))
                session_.setProgram (*synth, 3);
            auto* clip = session_.createClip (*t, 0.0, 8.0);
            for (int i = 0; i < 4; ++i)
                clip->getSequence().addNote (48 + i * 5, te::BeatPosition::fromBeats (i * 2.0), te::BeatDuration::fromBeats (1.8), 100, 0, nullptr);
            session_.addEffectPlugin (*t, describe (*findBuiltIn ("dragonfly-hall")));
        }
        session_.save();
        for (int i = 1; i < 100 && ! session_.renameProject (session_.currentFile(), i == 1 ? "Old Song" : "Old Song " + juce::String (i)); ++i) {}
        log ("the song to take over: " + session_.currentFile().getFileName());
        juce::String error;
        check (launchScenario ("com.semantilabs.daw", 7, error), "the other edition starts (" + error + ")");
        lastBusy_ = juce::Time::getMillisecondCounterHiRes();
    });
    waitUntil ("the other app asks for a plug-in", 4 * 60 * 1000, [this] { watchHealth ("waiting for a borrower"); return bridge::lending().started > 0; });
    // 하나도 돌지 않는 채로 40초: 다 썼다
    waitUntil ("the other app is done", 10 * 60 * 1000, [this]
    {
        watchHealth ("lending");
        if (bridge::lending().running > 0)
            lastBusy_ = juce::Time::getMillisecondCounterHiRes();
        return juce::Time::getMillisecondCounterHiRes() - lastBusy_ > 40000.0;
    });
    then (100, [this]
    {
        const auto l = bridge::lending();
        log ("lent " + juce::String (l.started) + " plug-in hosts, " + juce::String (l.running) + " still running");
        check (l.started > 0 && l.running == 0, "a plug-in was lent, and given back");
        for (const auto& a : bridge::hostside::askers())
            log ("asked by " + a.package + (a.allowed ? " (allowed)" : " (not allowed)"));
        keepWineLogs (out_);
    });
}

/** 7 (닫힌 판): 공개판이 돌리는 시험 신스를 트랙에 넣고, 소리와 화면이 오는지 */
void DeviceScenario::buildBorrow()
{
    then (500, [this]
    {
        if (session_.isPlaying())
            session_.togglePlay();
        session_.newProject (Session::ProjectTemplate::empty);
        t0_ = juce::Time::getMillisecondCounterHiRes();
        const auto s = bridge::addon::status(); // 여기서 묶기 시작한다
        check (s.stage != bridge::addon::Stage::missing, "the plug-in app is found");
    });
    waitUntil ("the plug-in app answers", 90 * 1000, [this]
    {
        watchHealth ("connecting");
        const auto s = bridge::addon::status().stage;
        return s == bridge::addon::Stage::ready || s == bridge::addon::Stage::missing || s == bridge::addon::Stage::notAllowed;
    });
    then (100, [this]
    {
        const auto s = bridge::addon::status();
        log ("plug-in app: stage " + juce::String ((int) s.stage) + " '" + s.text + "', list " + s.listVersion + ", after " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s");
        check (s.stage == bridge::addon::Stage::ready, "the plug-in app is ready to run plug-ins for this one");
        bgDone_ = false;
        bgThread_ = std::thread ([this] { bgResult_ = bridge::addon::plugins(); bgDone_ = true; });
    });
    waitUntil ("its list of plug-ins", 20 * 1000, [this] { return bgDone_.load(); });
    then (100, [this]
    {
        if (bgThread_.joinable())
            bgThread_.join();
        const auto n = bridge::registerAddOnPlugins (session_.engine(), bgResult_);
        juce::StringArray names;
        for (const auto& d : bridge::knownBridgedPlugins (session_.engine()))
            names.add (d.name);
        check (n > 0 && names.contains ("PDTestSynth"), "its plug-ins are in this app's list (" + juce::String (n) + ": " + names.joinIntoString (", ") + ")");
        extraName_ = "PDTestSynth";
        t0_ = juce::Time::getMillisecondCounterHiRes();
        main_.showSide (MainComponent::Side::browser);
        main_.browser().showInstruments();
    });
    then (600, [this] { snap ("b1-list"); main_.showSide (MainComponent::Side::none); });

    // 옛 앱의 곡을 첫 화면의 카드로 가져와서 열어 본다
    then (300, [this]
    {
        t0_ = juce::Time::getMillisecondCounterHiRes();
        main_.showHome();
        if (auto& b = main_.home()->moveInCard().button(); b.state() == MoveInButton::State::idle)
            b.look(); // 켤 때 찾아본 것은 저쪽에 곡이 생기기 전이었다
    });
    waitUntil ("the old app's songs are offered", 40 * 1000, [this] { return main_.home()->moveInCard().isVisible(); });
    then (800, [this]
    {
        const auto& o = main_.home()->moveInCard().button().offer();
        log ("offered " + juce::String (o.songs) + " songs, " + juce::String ((int) o.items.size()) + " files, " + juce::File::descriptionOfSizeInBytes (o.bytes));
        check (o.songs > 0, "there are songs to bring over");
        snap ("b2-offer");
        tapOn (main_.home()->moveInCard().button());
    });
    waitUntil ("they come over", 3 * 60 * 1000, [this] { watchHealth ("bringing songs"); return main_.home()->moveInCard().button().state() == MoveInButton::State::idle; });
    then (800, [this]
    {
        log ("brought over after " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s");
        snap ("b3-brought");
        ProjectCard* old = nullptr;
        for (int i = 0; i < main_.home()->numCards(); ++i)
            if (main_.home()->card (i)->file().getFileName().startsWith ("Old Song"))
                old = main_.home()->card (i);
        check (old != nullptr, "the song made there is in the list here");
        if (old != nullptr && old->onOpen)
            old->onOpen (*old);
    });
    waitUntil ("it opens", 30 * 1000, [this] { return ! main_.homeShown() && session_.currentFile().getFileName().startsWith ("Old Song"); });
    then (1500, [this]
    {
        snap ("b4-opened");
        te::Plugin* synth = nullptr;
        juce::StringArray effects;
        for (auto* t : session_.tracks())
            if (t->getName() == "Old Pad")
            {
                synth = session_.instrumentOf (*t);
                for (auto* e : session_.effectsOf (*t))
                    effects.add (builtInIdOf (*e));
            }
        check (synth != nullptr && builtInIdOf (*synth) == "pulse-wave" && effects.contains ("pulse-reverb"),
               "the synth and the reverb this edition lacks have stand-ins (" + (synth != nullptr ? synth->getName() + " · " + presets::loadedName (*synth) : juce::String ("nothing")) + ", " + effects.joinIntoString (", ") + ")");
        peak_ = -100.0f;
        session_.seek (0.0);
        session_.togglePlay();
    });
    for (int i = 0; i < 8; ++i)
        then (400, [this] { peak_ = juce::jmax (peak_, session_.takePeakDb (nullptr)); });
    then (100, [this]
    {
        session_.togglePlay();
        check (peak_ > -45.0f, "and the old song sounds (" + juce::String (peak_, 1) + " dB)");
        session_.newProject (Session::ProjectTemplate::empty);
    });
    pluginSteps();
    then (300, [this]
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), joinTrack_)))
            session_.deleteTrack (*t); // 돌려준다
        session_.newProject (Session::ProjectTemplate::empty);
    });
    then (3000, [this] { snap ("b9-end"); });
}

juce::Image DeviceScenario::screenImage (bool fresh)
{
    auto* view = remoteView();
    if (view == nullptr)
        return {};
    if (! view->usesScreen())
        return view->snapshot();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (fresh || ! screenCache_.isValid() || now - screenCacheAt_ > 1000.0)
    {
        screenCache_ = view->screenSnapshot();
        screenCacheAt_ = now;
    }
    return screenCache_;
}

void DeviceScenario::logMemory (const juce::String& label)
{
   #if JUCE_LINUX || JUCE_ANDROID
    // 같은 사용자(앱)의 프로세스마다 PSS (smaps_rollup, 없으면 RSS)
    const auto uid = ::getuid();
    juce::int64 total = 0;
    juce::StringArray parts;
    for (const auto& d : juce::File ("/proc").findChildFiles (juce::File::findDirectories, false))
    {
        if (! d.getFileName().containsOnly ("0123456789"))
            continue;
        struct stat st {};
        if (::stat (d.getFullPathName().toRawUTF8(), &st) != 0 || st.st_uid != uid)
            continue;
        juce::int64 kb = 0;
        for (const auto& line : juce::StringArray::fromLines (d.getChildFile ("smaps_rollup").loadFileAsString()))
            if (line.startsWith ("Pss:"))
                kb = line.fromFirstOccurrenceOf (":", false, false).trim().getLargeIntValue();
        if (kb == 0)
            for (const auto& line : juce::StringArray::fromLines (d.getChildFile ("status").loadFileAsString()))
                if (line.startsWith ("VmRSS:"))
                    kb = line.fromFirstOccurrenceOf (":", false, false).trim().getLargeIntValue();
        if (kb <= 0)
            continue;
        auto name = d.getChildFile ("cmdline").loadFileAsString().replaceCharacter ('\0', ' ').trim();
        name = name.fromLastOccurrenceOf ("/", false, false).substring (0, 40);
        total += kb;
        parts.add (name + " " + juce::String (kb / 1024) + " MB");
    }
    log ("memory (" + label + "): total " + juce::String (total / 1024) + " MB | " + parts.joinIntoString (" | "));
   #else
    juce::ignoreUnused (label);
   #endif
}

int DeviceScenario::colourCount (const juce::Image& img)
{
    std::set<juce::uint32> colours;
    for (int y = 0; y < img.getHeight(); y += 7)
        for (int x = 0; x < img.getWidth(); x += 7)
            colours.insert (img.getPixelAt (x, y).getARGB());
    return (int) colours.size();
}

bridge::RemoteEditorView* DeviceScenario::remoteView()
{
    if (auto* d = main_.pluginsArea().detail())
        if (auto* h = d->nativeHolder())
            return dynamic_cast<bridge::RemoteEditorView*> (&h->editor());
    return nullptr;
}

//==============================================================================
/** 길이 손잡이 (진짜 손가락 길): 리전을 톡 → 양 끝에 손잡이 → 당기면 길어진다 → 빈 곳이나 다른 트랙을 톡 → 사라진다. 노트도 같다. */
void DeviceScenario::handleSteps()
{
    using E = trimhandle::End;
    const auto clip = [this] { return dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), handleClip_)); };
    const auto endHandle = [this, clip] { auto* c = clip(); return c != nullptr ? main_.arrange().trimHandleBounds (*c, handleRow_, E::end) : juce::Rectangle<float>(); };

    then (500, [this]
    {
        handleClip_ = {};
        const auto rows = session_.visibleTracks();
        for (int i = 0; i < rows.size() && ! handleClip_.isValid(); ++i)
            for (auto* c : rows[i]->getClips())
                if (auto* m = dynamic_cast<te::MidiClip*> (c); m != nullptr && session_.clipLengthBeats (*m) >= 2.0)
                {
                    handleClip_ = m->itemID;
                    handleRow_ = i;
                    break;
                }
        auto* c = te::findClipForID (session_.edit(), handleClip_);
        if (c == nullptr)
            return check (false, "a MIDI region to pull");
        // 리전의 끝이 칸의 왼쪽 3분의 1에 오게: 당길 자리와 그 뒤의 빈 곳까지 보이게
        auto& arrange = main_.arrange();
        const auto end = session_.clipStartBeat (*c) + session_.clipLengthBeats (*c);
        const auto lane = (arrange.getWidth() - arrange.pointFor (arrange.scrollBeats(), handleRow_).x) / arrange.pixelsPerBeat();
        arrange.setScrollBeatsForTest (juce::jmax (0.0, end - juce::jmax (1.5, lane * 0.33)));
        arrange.scrollToTrackForTest (handleRow_);
        arrange.finishMotionForTest();
        handleLength_ = session_.clipLengthBeats (*c);
        tapAt (toPeer (arrange, arrange.pointFor (end - 1.0, handleRow_)));
    });
    then (500, [this, clip, endHandle]
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        const auto h = endHandle();
        check (session_.selectedAnyClip() == c && ! h.isEmpty(),
               "tapping a region shows its handles (" + juce::String (h.getWidth() * mmPerPixel(), 1) + " x " + juce::String (h.getHeight() * mmPerPixel(), 1) + " mm)");
        snap ("06b-region-handles");
        handleAt_ = h.getCentre();
        auto& arrange = main_.arrange();
        dragAt (toPeer (arrange, handleAt_), toPeer (arrange, handleAt_.translated ((float) arrange.pixelsPerBeat() * 2.0f, 0.0f)), 400);
    });
    then (600, [this, clip]
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        const auto now = session_.clipLengthBeats (*c);
        check (std::abs (now - handleLength_ - 2.0) < 0.6, "pulling the handle with a finger makes the region longer (" + juce::String (handleLength_, 2) + " -> " + juce::String (now, 2) + " beats)");
        snap ("06c-region-pulled");
        // 리전 바로 뒤의 빈 곳
        auto& arrange = main_.arrange();
        tapAt (toPeer (arrange, arrange.pointFor (session_.clipStartBeat (*c) + now + 1.5, handleRow_)));
    });
    then (500, [this, clip, endHandle]
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        check (session_.selectedAnyClip() == nullptr && endHandle().isEmpty(), "tapping an empty spot puts the region down and its handles go away");
        snap ("06d-region-handles-gone");
        auto& arrange = main_.arrange();
        tapAt (toPeer (arrange, arrange.pointFor (session_.clipStartBeat (*c) + session_.clipLengthBeats (*c) - 1.0, handleRow_)));
    });
    then (500, [this, clip, endHandle]
    {
        if (clip() == nullptr)
            return;
        check (! endHandle().isEmpty(), "tapping the region brings the handles back");
        // 다른 트랙 (화면에 보이는 옆 줄), 없으면 트랙들 아래 빈 곳
        auto& arrange = main_.arrange();
        const auto rows = session_.visibleTracks().size();
        const auto other = handleRow_ + 1 < rows ? handleRow_ + 1 : handleRow_ > 0 ? handleRow_ - 1 : handleRow_ + 1;
        const auto x = endHandle().getRight() + (float) arrange.pixelsPerBeat();
        // 작은 폰의 가로 화면에는 트랙이 한 줄만 보인다: 옆 줄이 화면 밖이면 그 줄로 밀고 나서 (안 그러면 아래 피아노 롤 단추를 누른다)
        if (const auto y = arrange.pointFor (0.0, other).y; y < 40.0f || y > (float) arrange.getHeight() - 12.0f)
        {
            arrange.scrollToTrackForTest (other);
            arrange.finishMotionForTest();
        }
        tapAt (toPeer (arrange, { x, arrange.pointFor (0.0, other).y }));
    });
    then (500, [this, clip, endHandle]
    {
        if (clip() == nullptr)
            return;
        check (endHandle().isEmpty(), "tapping another track takes the handles away");
        // 노트로: 피아노 롤을 열고 첫 노트를 톡
        session_.select (session_.visibleTracks()[handleRow_], clip());
        main_.showPanel (MainComponent::Panel::editor);
    });
    const auto note = [clip]() -> te::MidiNote*
    {
        auto* c = clip();
        return c != nullptr ? c->getSequence().getNote (0) : nullptr;
    };
    then (700, [this, note]
    {
        auto* n = note();
        if (n == nullptr)
            return check (false, "a note to pull");
        auto& roll = main_.pianoRoll();
        roll.showPitchRange (n->getNoteNumber() - 6, n->getNoteNumber() + 6);
        handleLength_ = n->getLengthBeats().inBeats();
        tapAt (toPeer (roll, roll.pointFor (n->getStartBeat().inBeats() + handleLength_ * 0.5, n->getNoteNumber())));
    });
    then (500, [this, note]
    {
        auto* n = note();
        if (n == nullptr)
            return;
        auto& roll = main_.pianoRoll();
        const auto h = roll.noteHandle (*n, E::end);
        check (roll.selectedNotes().size() == 1 && ! h.isEmpty(),
               "tapping a note shows its handles (" + juce::String (h.getWidth() * mmPerPixel(), 1) + " x " + juce::String (h.getHeight() * mmPerPixel(), 1) + " mm)");
        snap ("06e-note-handles");
        dragAt (toPeer (roll, h.getCentre()), toPeer (roll, h.getCentre().translated ((float) roll.pixelsPerBeat(), 0.0f)), 400);
    });
    then (600, [this, note]
    {
        auto* n = note();
        if (n == nullptr)
            return;
        auto& roll = main_.pianoRoll();
        const auto now = n->getLengthBeats().inBeats();
        check (now > handleLength_ + 0.5, "pulling a note's handle with a finger makes it longer (" + juce::String (handleLength_, 2) + " -> " + juce::String (now, 2) + " beats)");
        snap ("06f-note-pulled");
        tapAt (toPeer (roll, roll.pointFor (n->getStartBeat().inBeats() + 0.5, n->getNoteNumber() + 4))); // 위쪽 빈 곳
    });
    then (500, [this, note]
    {
        auto* n = note();
        if (n == nullptr)
            return;
        check (main_.pianoRoll().selectedNotes().empty(), "tapping an empty spot takes a note's handles away");
        session_.undo(); // 노트
        session_.undo(); // 리전
    });
}

} // namespace pd
