#pragma once

#include <juce_core/juce_core.h>

/** Windows 플러그인을 대신 돌리는 따로 까는 앱 (안드로이드).

    소스를 닫은 판과 구글 플레이판에는 Wine · X 서버 · VST2 헤더가 들어가지 않는다 (src/Edition.h 의 windowsHere). 대신 소스가 열린
    다른 앱이 플러그인을 돌리고, 이 앱은 묶인 서비스로 부탁만 한다 (약속: android/java-hostcalls/HostCalls.java).
    소리는 두 앱이 함께 비춰 보는 메모리로, 명령은 127.0.0.1 의 소켓으로 오간다: 그 뒤는 이 앱이 스스로 돌릴 때와 똑같다 (bridge/Protocol.h).

    그 앱이 없거나, 이 앱이 스스로 돌리는 판이거나, 데스크톱이면 모두 조용히 '없음' 이다. */
namespace pd::bridge::addon
{
enum class Stage { missing, waiting, preparing, ready, notAllowed };

struct Status
{
    Stage stage = Stage::missing;
    juce::String text;        // 한마디 ("Windows 플러그인 준비 중 · 40%")
    juce::String listVersion; // 플러그인 목록이 바뀌면 달라진다
};

/** 지금 상태. 처음 부르면 묶기를 시작한다 (기다리지 않는다). */
Status status();
/** 묶일 때까지 기다린다 (뒤 스레드에서). */
bool connect (int timeoutMs);
/** 그 앱에 깔린 플러그인 (JUCE PluginDescription XML). */
juce::String plugins();
/** 그 앱을 연다 (플러그인 설치 · 허락). 없으면 false. */
bool openApp();

/** 두 앱이 함께 비춰 보는 메모리. hostName = 플러그인 쪽에서 여는 이름 */
class SharedMemory
{
public:
    static std::unique_ptr<SharedMemory> create (size_t size);
    ~SharedMemory();
    void* data() const { return data_; }
    const juce::String hostName;

private:
    SharedMemory (void* d, size_t s, juce::String name) : hostName (std::move (name)), data_ (d), size_ (s) {}
    void* const data_;
    const size_t size_;
    JUCE_DECLARE_NON_COPYABLE (SharedMemory)
};

/** 이 번호의 포트로 붙을 플러그인 호스트를 띄운다. 돌려주는 것: 번호 (0 = 못 띄웠다). */
int start (int port, juce::String& error);
/** 돌고 있으면 비어 있고, 끝났으면 끝난 코드. */
std::optional<int> exitCode (int id);
void kill (int id);
/** 플러그인이 열어 달라고 한 인터넷 주소들. */
juce::StringArray links();

/** 그 앱에 있는 곡 · 소리의 목록 (자리 \t 크기 \t 바꾼 때). 묶일 때까지 기다린다: 뒤 스레드에서. 줄 수 없으면 false (engine/MoveIn.h) */
bool files (juce::StringArray& lines);
/** 그 파일 하나를 베낀다 */
bool copyFile (const juce::String& path, const juce::File& to);
} // namespace pd::bridge::addon
