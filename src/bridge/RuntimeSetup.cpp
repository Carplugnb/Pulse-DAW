#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "RuntimeSetup.h"
#include "Bridge.h"
#include "../ui/Updater.h"
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>

namespace pd::bridge::setup
{
namespace
{
    const char* folderName = "wine";        // runtimesFolder()/wine (시나리오 · 손으로 깐 것과 같은 자리)

    juce::CriticalSection& lock() { static juce::CriticalSection l; return l; }
    Status& shared() { static Status s; return s; }
    juce::Array<std::function<void()>*>& listeners() { static juce::Array<std::function<void()>*> l; return l; }

    void notifyListeners()
    {
        juce::MessageManager::callAsync ([]
        {
            for (auto* l : listeners())
                if (l != nullptr && *l)
                    (*l)();
        });
    }

    void set (Stage stage, const juce::String& message = {}, float progress = 0.0f, juce::int64 bytes = 0, juce::int64 total = 0)
    {
        {
            const juce::ScopedLock sl (lock());
            auto& s = shared();
            s.stage = stage;
            s.message = message;
            s.progress = progress;
            s.bytes = bytes;
            s.total = total;
        }
        notifyListeners();
    }

    std::atomic<bool>& busy() { static std::atomic<bool> b { false }; return b; }

    juce::File installedFolder() { return runtimesFolder().getChildFile (folderName); }

    std::optional<Runtime> installedWine()
    {
        juce::String error;
        if (auto r = loadRuntimeManifest (installedFolder().getChildFile ("runtime.json"), error); r && r->isAvailable())
            return r;
        return {};
    }

    struct Latest
    {
        juce::String version, url, sha256;
        juce::int64 size = 0;
    };

    std::optional<Latest> fetchLatest()
    {
        // 앱 업데이트와 같다: GitHub 릴리스를 먼저 보고, 없으면 R2 주소
        for (const auto& address : latestUrls())
        {
            int status = 0;
            auto in = juce::URL (address).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                 .withConnectionTimeoutMs (15000).withNumRedirectsToFollow (8).withStatusCode (&status));
            if (in == nullptr || (status != 0 && status != 200))
                continue;
            const auto json = juce::JSON::parse (in->readEntireStreamAsString());
            Latest l;
            l.version = json["version"].toString();
            l.url = json["url"].toString();
            l.sha256 = json["sha256"].toString().toLowerCase();
            l.size = (juce::int64) json["size"];
            if (l.version.isNotEmpty() && l.url.isNotEmpty())
                return l;
        }
        return {};
    }

    juce::String megabytes (juce::int64 b) { return juce::String (juce::roundToInt ((double) b / (1024.0 * 1024.0))) + " MB"; }

    class Worker : public juce::Thread
    {
    public:
        Worker() : juce::Thread ("Pulse runtime setup") {}
        ~Worker() override { stopThread (10000); }

        std::atomic<bool> userAsked { false };

        void run() override
        {
            set (Stage::checking, juce::String::fromUTF8 ("확인하는 중…"));
            const auto have = installedVersion();
            const auto installed = installedWine();
            const auto latest = fetchLatest();
            if (threadShouldExit())
                return;

            if (! latest)
            {
                if (installed)
                    return prepare (*installed);
                set (Stage::failed, juce::String::fromUTF8 ("받을 곳에 연결하지 못했어요. 인터넷이 되면 다시 해 볼게요"));
                return;
            }

            if (installed && have == latest->version)
                return prepare (*installed);

            // 못 받거나 못 깔면: 이미 깔린 것이 있으면 그것을 계속 쓰고 다음에 켤 때 다시 해 본다
            const auto giveUp = [&] (Stage stage, const juce::String& why)
            {
                if (installed)
                    prepare (*installed);
                else
                    set (stage, why);
            };

            if (readyRuntimeVersion (folderName) != latest->version && ! downloadAndUnpack (*latest, giveUp))
                return;

            // 열려 있는 Windows 플러그인의 발밑을 갈지 않는다: 다 닫히면, 아니면 다음에 앱을 켤 때 (finishPending)
            waitForQuiet();
            if (threadShouldExit())
                return;
            juce::String error;
            auto swap = swapInRuntime (folderName, error);
            if (swap == RuntimeSwap::inUse && installed)
                prepare (*installed);
            while (swap == RuntimeSwap::inUse)
            {
                wait (1000);
                if (threadShouldExit())
                    return;
                swap = swapInRuntime (folderName, error);
            }
            if (swap != RuntimeSwap::done)
                return giveUp (Stage::failed, error.isNotEmpty() ? error : juce::String::fromUTF8 ("깔지 못했어요"));

            removeOldRuntimes();
            if (auto r = installedWine())
                return prepare (*r);
            set (Stage::failed, juce::String::fromUTF8 ("깔았지만 쓸 수 없어요"));
        }

        /** 묶음을 받아 옆 폴더에 푼다. 못 했으면 까닭을 알리고 false. */
        bool downloadAndUnpack (const Latest& latest, const std::function<void (Stage, const juce::String&)>& giveUp)
        {
            const auto fail = [&] (const juce::String& why)
            {
                giveUp (Stage::failed, why);
                return false;
            };
            if (! userAsked && isMeteredNetwork())
            {
                giveUp (Stage::waitingForWifi, juce::String::fromUTF8 ("Wi-Fi 에 연결되면 받아요 (") + megabytes (latest.size) + ")");
                return false;
            }

            // 풀 자리: 묶음은 푼 뒤 네 배쯤이고, 갈아 끼우는 동안 옛것과 새것이 함께 있다
            const auto need = latest.size * 5 + (juce::int64) 200 * 1024 * 1024, room = runtimesFolder().getParentDirectory().getBytesFreeOnVolume();
            if (latest.size > 0 && room > 0 && room < need)
                return fail (juce::String::fromUTF8 ("저장 공간이 모자라요. ") + megabytes (need) + juce::String::fromUTF8 (" 가 있어야 하는데 ") + megabytes (room)
                             + juce::String::fromUTF8 (" 남았어요"));

            // 받기 (앱 캐시에, 이어 받지는 않는다). 지난번에 다 받아 두고 깔지 못한 채 꺼졌으면 그것을 쓴다
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pd-wine-runtime-download.zip");
            const auto intact = [&]
            {
                juce::FileInputStream check (temp);
                return check.openedOk() && (latest.sha256.isEmpty() || juce::SHA256 (check).toHexString().toLowerCase() == latest.sha256);
            };
            if (latest.sha256.isEmpty() || temp.getSize() != latest.size || ! intact())
            {
                if (const auto why = download (latest, temp); why.isNotEmpty() || threadShouldExit())
                {
                    temp.deleteFile();
                    return ! threadShouldExit() && fail (why);
                }
                set (Stage::installing, juce::String::fromUTF8 ("확인하고 까는 중…"));
                if (! intact())
                {
                    temp.deleteFile();
                    return fail (juce::String::fromUTF8 ("받은 파일이 깨졌어요. 다시 받아 주세요"));
                }
            }

            waitForQuiet();
            if (threadShouldExit())
                return false; // 받은 파일은 남겨 둔다
            set (Stage::installing, juce::String::fromUTF8 ("확인하고 까는 중…"));
            juce::String error;
            bool unpacked = false;
            {
                juce::FileInputStream zipIn (temp);
                unpacked = unpackRuntime (zipIn, folderName, latest.version, error);
            }
            temp.deleteFile();
            return unpacked || fail (error.isNotEmpty() ? error : juce::String::fromUTF8 ("깔지 못했어요"));
        }

        /** 받아서 temp 에 적는다. 못 받았으면 까닭. */
        juce::String download (const Latest& latest, const juce::File& temp)
        {
            temp.deleteFile();
            set (Stage::downloading, {}, 0.0f, 0, latest.size);
            auto in = juce::URL (latest.url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                    .withConnectionTimeoutMs (20000).withNumRedirectsToFollow (8));
            juce::FileOutputStream out (temp);
            if (in == nullptr || ! out.openedOk())
                return juce::String::fromUTF8 ("받지 못했어요 (연결)");
            const auto total = latest.size > 0 ? latest.size : in->getTotalLength();
            juce::HeapBlock<char> buffer (1 << 16);
            juce::int64 done = 0, lastReport = 0;
            while (! threadShouldExit())
            {
                const auto n = in->read (buffer, 1 << 16);
                if (n <= 0)
                    break;
                out.write (buffer, (size_t) n);
                done += n;
                if (done - lastReport > 512 * 1024)
                {
                    lastReport = done;
                    set (Stage::downloading, {}, total > 0 ? (float) ((double) done / (double) total) : 0.0f, done, total);
                }
            }
            out.flush();
            if (latest.size > 0 && done != latest.size)
                return juce::String::fromUTF8 ("받다가 끊겼어요 (") + megabytes (done) + " / " + megabytes (latest.size) + ")";
            return {};
        }

        /** 풀기(파일 4천여 개)와 Windows 준비는 무겁다: 재생 · 녹음하는 동안에는 소리가 끊기지 않게 미룬다. 사용자가 시킨 것이면 바로. */
        void waitForQuiet()
        {
            if (busy().load() && ! userAsked.load() && ! installedWine())
                set (Stage::installing, juce::String::fromUTF8 ("재생이 멈추면 이어서 준비해요"));
            while (busy().load() && ! userAsked.load() && ! threadShouldExit())
                wait (1000);
        }

        /** Windows 준비 (wineboot) 를 미리: 처음 플러그인을 고를 때 20초쯤 기다리지 않게. */
        void prepare (const Runtime& r)
        {
            {
                const juce::ScopedLock sl (lock());
                shared().version = installedVersion();
            }
            if (! isPrefixReady (r) || prefixNeedsUpdate (r))
            {
                waitForQuiet();
                if (threadShouldExit())
                    return;
                set (Stage::preparing, juce::String::fromUTF8 ("Windows 를 준비하는 중… (한 번만)"));
                juce::String log;
                if (! preparePrefix (r, log))
                {
                    set (Stage::failed, juce::String::fromUTF8 ("Windows 준비가 안 됐어요: ") + log.upToFirstOccurrenceOf ("\n", false, false));
                    return;
                }
            }
            else
            {
                juce::String log;
                preparePrefix (r, log); // 이미 있으면 빠르다 (그래픽 드라이버 설정 등만 확인)
            }
            set (Stage::ready, juce::String::fromUTF8 ("준비됨"));
        }
    };

    std::unique_ptr<Worker>& worker() { static std::unique_ptr<Worker> w; return w; }
}

void setBusy (bool playingOrRecording) { busy() = playingOrRecording; }

Status status()
{
    const juce::ScopedLock sl (lock());
    return shared();
}

juce::String describe (const Status& s)
{
    switch (s.stage)
    {
        case Stage::downloading:
            return juce::String::fromUTF8 ("받는 중 ") + juce::String (juce::roundToInt (s.progress * 100.0f)) + "%  ("
                   + megabytes (s.bytes) + " / " + megabytes (s.total) + ")";
        case Stage::ready:
            return juce::String::fromUTF8 ("준비됨") + (s.version.isNotEmpty() ? " (" + s.version + ")" : juce::String());
        case Stage::idle:
            return installedVersion().isNotEmpty() ? juce::String::fromUTF8 ("깔려 있음 (") + installedVersion() + ")"
                                                   : juce::String::fromUTF8 ("아직 없어요");
        case Stage::checking:
        case Stage::waitingForWifi:
        case Stage::installing:
        case Stage::preparing:
        case Stage::failed:
            break;
    }
    return s.message;
}

void start (bool userAsked)
{
    auto& w = worker();
    if (w != nullptr && w->isThreadRunning())
    {
        if (userAsked)
            w->userAsked = true; // 기다리던 중이면 다음 확인에서 받는다
        return;
    }
    w = std::make_unique<Worker>();
    w->userAsked = userAsked;
    w->startThread (juce::Thread::Priority::low);
}

void finishPending()
{
    juce::String error;
    swapInRuntime (folderName, error);
    if (error.isNotEmpty())
        juce::Logger::writeToLog ("windows runtime: " + error);
    // 갈아 끼우고 남은 옛 폴더 (지난번에 다 못 지운 것도)
    if (runtimesFolder().getNumberOfChildFiles (juce::File::findDirectories, "*.old-*") > 0)
        juce::Thread::launch ([] { removeOldRuntimes(); });
}

void startAtLaunch()
{
   #if JUCE_ANDROID
    if (autoDownloadEnabled())
        start (false);
   #endif
}

void stop()
{
    if (auto& w = worker(); w != nullptr)
        w->stopThread (10000);
}

bool autoDownloadEnabled() { return ! runtimesFolder().getChildFile (".no-auto-download").existsAsFile(); }

void setAutoDownloadEnabled (bool on)
{
    const auto f = runtimesFolder().getChildFile (".no-auto-download");
    if (on)
        f.deleteFile();
    else
    {
        runtimesFolder().createDirectory();
        f.create();
    }
}

juce::String installedVersion()
{
    const auto f = installedFolder().getChildFile (runtimeVersionFile);
    if (f.existsAsFile())
        return f.loadFileAsString().trim();
    return installedWine() ? juce::String ("local") : juce::String();
}

juce::StringArray latestUrls()
{
    const juce::String path ("/runtimes/wine-box64/latest.json");
    // 시험: 정한 곳만 본다
    if (const auto base = juce::SystemStats::getEnvironmentVariable ("PD_RUNTIME_BASE", {}); base.isNotEmpty())
        return { base + path };
    return { "https://github.com/Carplugnb/Pulse-DAW/releases/download/windows-runtime/latest.json", POCKETDAW_DOWNLOAD_BASE + path };
}

bool isMeteredNetwork()
{
   #if JUCE_ANDROID
    auto* env = juce::getEnv();
    if (env == nullptr)
        return true;
    const auto clear = [env] { if (env->ExceptionCheck()) { env->ExceptionClear(); return true; } return false; };
    auto context = juce::getAppContext();
    juce::LocalRef<jclass> contextClass (env->FindClass ("android/content/Context"));
    if (clear() || contextClass == nullptr || context == nullptr)
        return true;
    const auto getService = env->GetMethodID (contextClass, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
    if (clear() || getService == nullptr)
        return true;
    juce::LocalRef<jobject> manager (env->CallObjectMethod (context.get(), getService, juce::javaString ("connectivity").get()));
    if (clear() || manager == nullptr)
        return true;
    juce::LocalRef<jclass> managerClass (env->FindClass ("android/net/ConnectivityManager"));
    if (clear() || managerClass == nullptr)
        return true;
    const auto metered = env->GetMethodID (managerClass, "isActiveNetworkMetered", "()Z");
    if (clear() || metered == nullptr)
        return true;
    const auto result = env->CallBooleanMethod (manager.get(), metered);
    return clear() ? true : (bool) result;
   #else
    return false;
   #endif
}

void addListener (std::function<void()>* callback) { listeners().addIfNotAlreadyThere (callback); }
void removeListener (std::function<void()>* callback) { listeners().removeAllInstancesOf (callback); }

} // namespace pd::bridge::setup
