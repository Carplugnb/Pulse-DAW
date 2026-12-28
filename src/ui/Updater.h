#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include "../Edition.h"
#include "../engine/AppFolders.h"
#include "../net/ApkDelta.h"

namespace pd
{

/** 앱 자체 업데이트.

    CI가 GitHub 릴리스(와 열쇠가 있으면 Cloudflare R2 버킷)에 APK와 latest.json을 올린다:

        android/latest.json
        { "version": "0.14.0", "versionCode": 1400, "apk": "https://…/android/PocketDAW-0.14.0-arm64.apk",
          "size": 53099146, "notes": "…", "sha256": "…",
          "delta": { "url": "https://…/Pulse-android-arm64.delta", "size": 26000000, "parts": [[자리, 크기, crc32], …] } }

    delta 가 있고 그 조각들이 지금 설치된 APK 에 모두 있으면 바뀐 부분만 받는다 (src/net/ApkDelta).

    앱은 켤 때 하루 한 번(또는 설정 → 정보 → 업데이트 확인) 이 파일을 읽고, 새 버전이면 APK를 받아
    안드로이드 PackageInstaller로 설치한다 (안드로이드가 확인 창을 한 번 띄운다). 데스크톱은 릴리스 페이지를 연다.
    서명 키가 같아야 덮어 설치되므로 CI는 고정 키로 서명한다 (.github/workflows/android.yml). */
namespace updater
{
    // R2 버킷(pocketdaw-releases: 안에서만 쓰는 이름)에 붙인 공개 주소. 사람에게 보이는 이름은 Pulse.
    // 바꾸면 .github/workflows/android-publish.yml의 DOWNLOAD_BASE도 같이 바꾼다.
    #define POCKETDAW_DOWNLOAD_BASE "https://pulse.semanti-symptom.org"
    #define PULSE_RELEASES "https://github.com/Carplugnb/Pulse-DAW/releases"

    /** 앱 하나가 새 판을 받는 곳. 두 판(src/Edition.h)은 다른 앱이라 릴리스도 따로다: CI 가 main 빌드마다 둘 다 올린다.
        먼저 GitHub 릴리스를 보고 (공개 저장소라 키가 필요 없다), 거기서 못 받으면 R2 주소를 본다. */
    struct Channel
    {
        const char* json;     // 최신 정보
        const char* mirror;   // 첫 곳에서 못 받을 때 (없으면 nullptr)
        const char* page;     // 사람이 보는 곳
        const char* app;      // 앱의 이름표 (applicationId)
    };
    inline constexpr Channel openChannel   { PULSE_RELEASES "/download/android-latest/latest.json", POCKETDAW_DOWNLOAD_BASE "/android/latest.json", PULSE_RELEASES "/tag/android-latest", "com.pocketdaw.app" };
    inline constexpr Channel closedChannel { PULSE_RELEASES "/download/pulse-latest/latest.json", nullptr, PULSE_RELEASES "/tag/pulse-latest", "com.semantilabs.daw" };
    /** 이 앱의 것과, 함께 쓰는 다른 앱의 것 */
    inline constexpr const Channel& mine  = edition::gplParts ? openChannel : closedChannel;
    inline constexpr const Channel& other = edition::gplParts ? closedChannel : openChannel;

    struct Info
    {
        juce::String version, apkUrl, notes, sha256;
        int versionCode = 0;
        juce::int64 size = 0;
        Delta delta;
        std::vector<juce::int64> where; // delta 의 조각이 설치된 APK 의 어디에 있는지 (비어 있으면 통째로 받는다)
        juce::int64 toReceive() const { return where.empty() ? size : delta.size; }
    };

    /** "0.13.0" 꼴을 비교한다 (a가 크면 양수). 숫자가 아닌 꼬리(-beta 등)는 무시. */
    inline int compareVersions (const juce::String& a, const juce::String& b)
    {
        const auto pa = juce::StringArray::fromTokens (a.trim().upToFirstOccurrenceOf ("-", false, false), ".", {});
        const auto pb = juce::StringArray::fromTokens (b.trim().upToFirstOccurrenceOf ("-", false, false), ".", {});
        for (int i = 0; i < juce::jmax (pa.size(), pb.size()); ++i)
        {
            const auto x = pa[i].getIntValue(), y = pb[i].getIntValue();
            if (x != y)
                return x < y ? -1 : 1;
        }
        return 0;
    }

    /** 안드로이드 versionCode: 0.13.2 → 1302 (major·10000 + minor·100 + patch) */
    inline int versionCodeFor (const juce::String& version)
    {
        const auto p = juce::StringArray::fromTokens (version, ".", {});
        return p[0].getIntValue() * 10000 + p[1].getIntValue() * 100 + p[2].getIntValue();
    }

    inline std::optional<Info> parse (const juce::String& json, juce::String& error)
    {
        const auto v = juce::JSON::parse (json);
        Info i;
        i.version = v["version"].toString().trim();
        i.apkUrl = v["apk"].toString().trim();
        i.notes = v["notes"].toString();
        i.versionCode = (int) v["versionCode"];
        i.size = (juce::int64) v["size"];
        i.sha256 = v["sha256"].toString().trim().toLowerCase();
        const auto d = v["delta"];
        i.delta.url = d["url"].toString().trim();
        i.delta.size = (juce::int64) d["size"];
        if (const auto* parts = d["parts"].getArray())
            for (const auto& p : *parts)
                i.delta.parts.push_back ({ (juce::int64) p[0], (juce::int64) p[1], (juce::uint32) (juce::int64) p[2] });
        if (i.version.isEmpty() || ! i.apkUrl.startsWith ("https://"))
        {
            error = juce::String::fromUTF8 ("업데이트 정보를 읽지 못했어요");
            return std::nullopt;
        }
        return i;
    }

    /** 바뀐 부분만 받을 수 있는지 본다 (Info::where 를 채운다) */
    void plan (Info&);

    /** latest.json을 받는다 (기다린다: 메시지 스레드가 아닌 곳에서). */
    inline std::optional<Info> fetch (juce::String& error, const Channel& from = mine, int timeoutMs = 15000)
    {
        for (auto* url : { from.json, from.mirror })
        {
            if (url == nullptr)
                continue;
            int status = 0;
            auto in = juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                             .withConnectionTimeoutMs (timeoutMs)
                                                             .withNumRedirectsToFollow (8)
                                                             .withStatusCode (&status));
            if (in == nullptr || (status != 0 && status != 200))
            {
                error = juce::String::fromUTF8 ("업데이트 서버에 닿지 못했어요") + (status != 0 ? " (" + juce::String (status) + ")" : juce::String());
                continue;
            }
            if (auto info = parse (in->readEntireStreamAsString(), error))
            {
                error.clear();
                plan (*info);
                return info;
            }
        }
        return std::nullopt;
    }

    /** 이 앱보다 새 버전인지 */
    bool isNewer (const Info&);

    /** 받은 APK를 둘 곳 (앱 캐시) */
    inline juce::File downloadFile (const Channel& of = mine)
    {
        return folders::cache().getChildFile (&of == &mine ? "update.apk" : "other-app.apk");
    }

    /** APK를 받는다. progress는 0~1. */
    inline bool download (const Info& info, const juce::File& dest, const std::function<void (float)>& progress,
                          const std::function<bool()>& shouldStop, juce::String& error)
    {
        int status = 0;
        auto in = juce::URL (info.apkUrl).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                 .withConnectionTimeoutMs (20000)
                                                                 .withNumRedirectsToFollow (8)
                                                                 .withStatusCode (&status));
        if (in == nullptr || (status != 0 && status != 200))
        {
            error = juce::String::fromUTF8 ("APK를 받지 못했어요") + (status != 0 ? " (" + juce::String (status) + ")" : juce::String());
            return false;
        }
        const auto total = info.size > 0 ? info.size : in->getTotalLength();
        dest.deleteFile();
        {
            juce::FileOutputStream out (dest);
            if (! out.openedOk())
            {
                error = juce::String::fromUTF8 ("저장할 곳을 열지 못했어요");
                return false;
            }
            juce::HeapBlock<char> buf (1 << 16);
            juce::int64 done = 0;
            for (;;)
            {
                if (shouldStop && shouldStop())
                {
                    error = juce::String::fromUTF8 ("멈췄어요");
                    return false;
                }
                const auto n = in->read (buf.get(), 1 << 16);
                if (n <= 0)
                    break;
                out.write (buf.get(), (size_t) n);
                done += n;
                if (progress && total > 0)
                    progress ((float) juce::jlimit (0.0, 1.0, (double) done / (double) total));
            }
        }
        if (info.size > 0 && dest.getSize() != info.size)
        {
            error = juce::String::fromUTF8 ("받은 크기가 맞지 않아요 (") + juce::String (dest.getSize()) + " / " + juce::String (info.size) + ")";
            dest.deleteFile();
            return false;
        }
        if (info.sha256.length() == 64 && sha256Of (dest) != info.sha256)
        {
            error = juce::String::fromUTF8 ("받은 파일이 달라졌어요. 잠시 뒤에 다시 받아 주세요");
            dest.deleteFile();
            return false;
        }
        // APK는 zip이다
        juce::FileInputStream check (dest);
        char head[2] = {};
        if (check.read (head, 2) != 2 || head[0] != 'P' || head[1] != 'K')
        {
            error = juce::String::fromUTF8 ("받은 파일이 APK가 아니에요");
            dest.deleteFile();
            return false;
        }
        return true;
    }

    /** 새 APK 를 만든다: 바뀐 부분만 받아 이어 붙이고, 안 되면 통째로 받는다. */
    bool receive (const Info& info, const juce::File& dest, const std::function<void (float)>& progress,
                  const std::function<bool()>& shouldStop, juce::String& error);

    /** 이 기기에서 설치까지 할 수 있는지 (안드로이드). 데스크톱은 false: 릴리스 페이지를 연다. */
    bool canInstallHere();
    /** 다른 앱 설치 허용(출처를 알 수 없는 앱)이 켜져 있는지 (안드로이드 8+) */
    bool installAllowed();
    /** 그 설정 화면을 연다 */
    void openInstallPermissionSettings();
    /** 설치를 시작한다. ""이면 안드로이드 확인 창이 곧 뜬다. 아니면 오류. */
    juce::String install (const juce::File& apk, const Channel& of = mine);
    /** 그 앱이 깔려 있는지, 그 앱을 연다 (안드로이드) */
    bool installed (const Channel&);
    bool open (const Channel&);
    /** 마지막 설치 결과 ("ok", "pending", "error …", 아직 없으면 "") */
    juce::String lastInstallStatus();
    /** 최신 버전 정보 열기 (데스크톱) */
    inline void openReleasesPage (const Channel& of = mine) { juce::URL (of.page).launchInDefaultBrowser(); }

    /** 하루 한 번 자동 확인할 때인지, 확인한 시각 기록 */
    bool dueForAutoCheck();
    void markChecked();
}

} // namespace pd
