#pragma once

#include <juce_core/juce_core.h>

namespace pd::bridge::setup
{

/** Windows 플러그인용 런타임(Wine + Box64)을 미리 깔아 둔다 (안드로이드).

    CI 가 main 에서 묶음과 latest.json 을 GitHub 릴리스 windows-runtime 에 올린다 (.github/workflows/bridge-windows.yml):
        { "id": "wine-box64", "version": "1a2b3c4", "url": "https://….zip", "size": 228611641, "sha256": "…" }
    거기서 못 받으면 R2 (<downloadBase>/runtimes/wine-box64/latest.json) 를 본다.

    앱을 켜면 뒤에서 확인해, 없거나 낡았으면 받아서 깔고 (Wi-Fi 같은 요금 없는 연결에서만, 아니면 "지금 받기"를 기다린다)
    Windows 준비(wineboot)까지 해 둔다. 그래서 처음 Windows 플러그인을 고를 때 기다리지 않는다.
    APK 에 넣지 않는 까닭: 묶음이 약 300 MB 로 커서 앱을 업데이트할 때마다 다시 받게 된다. */
enum class Stage { idle, checking, waitingForWifi, downloading, installing, preparing, ready, failed };

struct Status
{
    Stage stage = Stage::idle;
    float progress = 0.0f;          // downloading: 0..1
    juce::int64 bytes = 0, total = 0;
    juce::String version, message;  // message: 사용자에게 보일 한 줄
};

Status status();
/** 한 줄 설명 (설정 · 플러그인 목록에 보인다). */
juce::String describe (const Status&);

/** 뒤에서 확인하고 필요하면 받는다. userAsked 면 요금 있는 연결에서도 받는다. 이미 하는 중이면 아무것도 안 한다. */
void start (bool userAsked);
/** 앱을 켤 때, 프로젝트를 열기 전에: 지난번에 받아 풀어 두고 (Windows 플러그인이 열려 있어서) 못 갈아 끼운 런타임이 있으면 갈아 끼운다.
    폴더 이름만 바꾸므로 빠르다. 깔아 둔 플러그인은 그대로 있다. */
void finishPending();
/** 앱을 켤 때 (안드로이드만, 시험 · 시나리오에서는 부르지 않는다). 설정에서 끄면 아무것도 안 한다. */
void startAtLaunch();
/** 재생 · 녹음 중인가 (앱 화면이 1초마다 알려 준다). 그동안 뒤에서 하는 무거운 일(풀기 · Windows 준비)을 미룬다. */
void setBusy (bool playingOrRecording);
/** 앱을 닫을 때 받던 것을 멈춘다. */
void stop();

bool autoDownloadEnabled();
void setAutoDownloadEnabled (bool);

/** 깔린 Wine 런타임의 판 (없으면 빈 문자열). */
juce::String installedVersion();
/** latest.json 을 찾아볼 주소들, 앞에서부터 (환경 변수 PD_RUNTIME_BASE 를 두면 그곳만: 시험용). */
juce::StringArray latestUrls();
/** 지금 연결이 데이터 요금이 드는 연결인지 (안드로이드 ConnectivityManager). 데스크톱은 false. */
bool isMeteredNetwork();

/** 상태가 바뀌면 메시지 스레드에서 부른다 (화면을 새로 그리게). */
void addListener (std::function<void()>* callback);
void removeListener (std::function<void()>* callback);

} // namespace pd::bridge::setup
