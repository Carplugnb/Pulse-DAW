#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include "../../bridge/Protocol.h"

namespace pd
{

namespace te = tracktion;

/** 플러그인 브리지 (DAW 쪽).

    다른 운영체제용 플러그인(주로 Windows VST3)을 별도 프로세스 PocketDAWBridge에서 띄우고
    오디오·MIDI·파라미터를 주고받는다 (bridge/Protocol.h). Tracktion에는 "Bridge" 형식의
    외부 플러그인으로 보여서 저장·되돌리기·오토메이션이 그대로 된다.

    런타임 = 호스트를 어떻게 띄우는가:
      - native : 같은 OS용 호스트 (리눅스 VST3). 브리지 자체 검사와 데스크톱용
      - wine   : Wine 위의 PocketDAWBridge.exe 로 Windows VST3
      - (안드로이드) Wine + Box64/FEX 런타임은 따로 내려받아 붙인다 (아직) */
namespace bridge
{

struct Runtime
{
    juce::String id;            // "native", "wine"
    juce::String name;          // 화면에 보이는 이름
    juce::File hostExecutable;  // PocketDAWBridge(.exe)
    juce::StringArray launcher; // 호스트 앞에 붙는 명령 (예: wine 경로)
    juce::StringArray env;      // "이름=값" (런타임 묶음이 정하는 환경 변수)
    juce::File root;            // 설치된 런타임 묶음 폴더 (없으면 비어 있음)
    bool windowsPaths = false;  // 호스트에 Z:\... 형식 경로를 넘긴다
    juce::Array<juce::File> pluginFolders; // 기본으로 찾아볼 VST3 폴더
    juce::StringArray archs;    // 돌릴 수 있는 바이너리 종류 (BinaryArch.h의 archKey: "windows-x64" …)
    juce::String problem;       // 비어 있지 않으면 쓸 수 없는 이유
    // 플러그인 화면 (runtime.json "screen"): 앱 안 X 서버(WinScreen)에 Wine 창을 띄운다. 켜졌을 때만 screenEnv 를 더한다
    // (DISPLAY 는 앱이 넣는다). WINEDLLOVERRIDES 는 기존 값 뒤에 이어 붙인다.
    bool hasScreen = false;
    juce::StringArray screenEnv;
    // PC 브리지 (id "pc"): 같은 Wi-Fi의 PC에서 도는 PocketDAWBridge --serve
    juce::String remoteHost, remoteCode;
    int remotePort = 0, remoteLatencyMs = 40;
    bool isRemote() const { return remotePort > 0; }
    // 따로 까는 앱이 돌린다 (id "addon", AddOn.h): 호스트를 띄우고 메모리를 만드는 일만 그 앱에 부탁하고, 나머지는 여기서 돌릴 때와 같다
    bool addOn = false;

    bool isAvailable() const { return problem.isEmpty(); }
    /** 이 런타임의 호스트가 보는 경로로 바꾼다. */
    juce::String toHostPath (const juce::File&) const;
    juce::StringArray command (const juce::StringArray& hostArgs) const;
    /** 호스트 대신 다른 프로그램을 이 런타임으로 돌리는 명령 (설치 프로그램 등). 첫 칸이 프로그램. */
    juce::StringArray programCommand (const juce::StringArray& programAndArgs) const;
    /** Wine 런타임의 WINEPREFIX 폴더 (env에 없으면 환경 변수, 그것도 없으면 ~/.wine). */
    juce::File winePrefix() const;
};

/** 앱 실행 파일이 있는 폴더 (브리지 호스트를 여기서 찾는다). */
juce::File executableFolder();

/** 앱의 네이티브 라이브러리 폴더 (안드로이드: APK에서 풀린 lib 폴더. Box64가 여기 있다). */
juce::File nativeLibraryFolder();

/** 설치한 런타임 묶음들이 있는 폴더 (앱 데이터/PocketDAW/Runtimes). */
juce::File runtimesFolder();
/** 앱 안에 받아 둔 플러그인 폴더 (플러그인 추가 화면이 여기로 복사한다).
    windows = Windows용(.dll·Windows VST3, Wine 런타임이 검사), 아니면 이 기기용. */
juce::File userPluginsFolder (bool windows);

/** runtime.json 하나를 읽는다. {root} {nativeLibs} {appDir} {home} 을 실제 경로로 바꾼다.

    {
      "id": "wine-box64", "name": "Windows VST3 (Wine + Box64)", "windowsPaths": true,
      "host": "{root}/PocketDAWBridge.exe",
      "launcher": ["{nativeLibs}/libbox64.so", "{root}/wine/bin/wine64"],
      "env": { "WINEPREFIX": "{root}/prefix", "BOX64_LD_LIBRARY_PATH": "{root}/lib" },
      "pluginFolders": ["{root}/prefix/drive_c/Program Files/Common Files/VST3"],
      "requires": ["{nativeLibs}/libbox64.so"]
    } */
std::optional<Runtime> loadRuntimeManifest (const juce::File& runtimeJson, juce::String& error);

/** 묶음을 만들 때 실행 파일에 박아 두는 128자 자리표시 경로. 설치할 때 실제 경로로 바뀐다
    (runtime.json의 "patchRoot": ["box64/box64", ...]). */
constexpr const char* rootPlaceholder =
    "/pocketdaw-runtime-root-placeholder_____________________________________________________________________________________________";
static_assert (std::char_traits<char>::length (rootPlaceholder) == 128);
bool patchRootPlaceholder (const juce::File& file, const juce::File& root, juce::String& error);

/** 런타임 묶음(.zip, 안에 runtime.json) 깔기는 두 단계다: 풀기(오래 걸린다. 그동안 플러그인을 써도 된다)와 갈아 끼우기(폴더 이름만 바꾼다). */
constexpr const char* runtimeVersionFile = ".pd-version";
/** runtimesFolder()/<이름>.ready 에 푼다 (아직 쓰이지 않는다). 뒤 스레드에서. version 은 폴더 안 .pd-version 에 적는다. */
bool unpackRuntime (juce::InputStream& zipData, const juce::String& folderName, const juce::String& version, juce::String& error);
/** 풀어 두고 아직 갈아 끼우지 않은 것의 판. 없으면 빈 문자열. */
juce::String readyRuntimeVersion (const juce::String& folderName);
enum class RuntimeSwap { done, nothing, inUse, failed };
/** 풀어 둔 것으로 갈아 끼운다. 깔아 둔 Windows 플러그인 · 프리셋 · 인증(접두)은 그대로 옮겨 온다.
    Windows 플러그인 · 검사 · 설치 프로그램이 돌고 있으면 아무것도 하지 않고 inUse. */
RuntimeSwap swapInRuntime (const juce::String& folderName, juce::String& error);
/** 갈아 끼우고 남은 옛 폴더를 지운다 (파일이 많아 오래 걸린다: 뒤 스레드에서). */
void removeOldRuntimes();
/** 풀고 바로 갈아 끼우기까지 (파일로 깔기 · 시험). 성공하면 그 런타임 id. 쓰는 중이면 빈 값과 까닭: 다음에 앱을 켤 때 갈아 끼운다. */
juce::String installRuntime (juce::InputStream& zipData, const juce::String& folderName, juce::String& error);
/** 들고 있는 동안 그 런타임을 갈아 끼우지 않게 한다. */
std::shared_ptr<void> holdRuntime (const Runtime&);

/** 지운 플러그인의 프로세스가 모두 끝날 때까지 기다린다 (앱을 끌 때 · 시험). 그 안에 안 끝나면 false. */
bool waitForLeavingHosts (int timeoutMs);

/** 이 기기에서 쓸 수 있는(또는 왜 못 쓰는지 알려 줄) 런타임들. */
std::vector<Runtime> findRuntimes();
std::optional<Runtime> findRuntime (const juce::String& id);
/** 이 종류(archKey)의 플러그인을 돌릴 수 있는 설치된 런타임 (빠른 길 먼저). 없으면 비어 있음. */
std::optional<Runtime> runtimeForArch (const juce::String& archKey);
/** Windows 프로그램(설치 프로그램)을 돌릴 수 있는 런타임. 호스트가 없어도 Wine만 있으면 된다. */
std::optional<Runtime> windowsProgramRunner();

/** 설치 프로그램으로 설치한 플러그인 자리를 기억한다 (Windows 런타임이 늘 검사한다). */
void rememberPluginLocations (const juce::Array<juce::File>&);
juce::Array<juce::File> rememberedPluginLocations();
void forgetPluginLocation (const juce::File&);

//==============================================================================
// PC 브리지 (bridge/NetFrames.h): iLok 같은 복사 방지 플러그인은 폰·Wine에서 돌지 않으니, 그것이 되는 PC에서 돌리고
// 폰은 MIDI·파라미터를 보내고 소리를 받는다.
struct PcConfig
{
    juce::String host, code, name;
    int port = 0, latencyMs = 40;
    bool isSet() const { return host.isNotEmpty() && port > 0; }
};
PcConfig loadPcConfig();
void savePcConfig (const PcConfig&);
/** 같은 네트워크의 PC 브리지 서버들 ("이름|주소|포트") */
juce::StringArray discoverPcs (int timeoutMs = 1500);
/** 짝짓기 코드 확인. 맞으면 PC 이름. */
bool pcHello (const PcConfig&, juce::String& name, juce::String& error);
/** PC의 플러그인 목록 (엔진에 넣을 브리지 설명). scanning이면 PC가 아직 검사 중. */
juce::Array<juce::PluginDescription> pcList (const PcConfig&, bool& scanning, juce::String& error);
/** 그 목록을 엔진 목록에 넣는다 (예전 PC 항목은 뺀다). 넣은 수. */
int registerPcPlugins (te::Engine&, const juce::Array<juce::PluginDescription>&);
/** PC 플러그인 식별자: "bridge:pc|<원래 형식>|<PC 쪽 식별자>" */
bool parsePcIdentifier (const juce::String& id, juce::String& format, juce::String& pcIdentifier);

//==============================================================================
// 따로 까는 앱 (AddOn.h)
/** 그 앱에 깔린 플러그인을 엔진 목록에 넣는다 (예전 것은 뺀다). 넣은 수. 뒤 스레드에서 목록을 받아 넘겨준다. */
int registerAddOnPlugins (te::Engine&, const juce::String& xml);
/** 거꾸로, 이 앱이 다른 앱의 부탁을 받는 쪽 (HostSide.cpp): 이 포트로 붙을 호스트를 띄운다. 번호 (0 = 못 띄웠다) */
int startHostForOthers (int port, juce::String& error);
/** 돌고 있으면 비어 있고, 끝났으면 끝난 코드. */
std::optional<int> hostForOthersExit (int id);
void killHostForOthers (int id);
/** 다른 앱에 빌려준 호스트: 지금 도는 수, 켠 뒤로 띄운 수 */
struct Lending { int running = 0, started = 0; };
Lending lending();
/** 검사로 찾은 Windows 플러그인을 적어 두는 파일 (다른 앱에 알려 줄 목록). */
juce::File knownPluginsFile();
void writeKnownPlugins (te::Engine&);

constexpr const char* formatName = "Bridge";
juce::String makeIdentifier (const juce::String& runtimeId, const juce::File& pluginFile);
bool parseIdentifier (const juce::String& identifier, juce::String& runtimeId, juce::File& pluginFile);

/** 폴더(또는 .vst3 하나)를 호스트로 검사해서 찾은 플러그인을 엔진 목록에 넣는다. */
struct ScanResult
{
    juce::Array<juce::PluginDescription> found;
    juce::StringArray failed;
};
ScanResult scan (te::Engine&, const Runtime&, const juce::File& folderOrPlugin, int timeoutMsPerPlugin = 120000);

/** 플러그인이 여는 인터넷 주소를 앱에 넘기는 작은 스크립트를 둔다 (Wine 의 winebrowser 가 부른다: windowsSettings). 돌려주는 값: 그 스크립트. */
juce::File writeLinkScript (const Runtime&);
/** 플러그인이 방금 열어 달라고 한 인터넷 주소 (http · https · mailto 만. 한 번 읽으면 비운다). */
juce::StringArray takeOpenedLinks();
/** 플러그인 화면(Direct3D 11 · Direct2D)을 그릴 DXVK 를 호스트 옆에 둔다 (Windows 프로그램은 자기 폴더의 dll 을 먼저 찾는다).
    묶음에는 dxvk/<판>/ 이 여럿 있다 (tools/make_wine_runtime.sh). 고르는 까닭은 GpuInfo::dxvk 에.
    돌려주는 값: 쓰는 판. 쓸 것이 없으면 빈 문자열 (Wine 기본 wined3d 로). */
juce::String placeDxvk (const Runtime&, const juce::String& version);
/** Wine 접두(가짜 C: 드라이브)가 만들어졌는지. 처음 한 번 wineboot 가 몇 분 걸린다 (Box64 위에서). */
bool isPrefixReady (const Runtime&);
/** 런타임을 새로 깔아서 옛 접두를 새 Wine 에 맞게 고쳐야 하나 (preparePrefix 가 한다). */
bool prefixNeedsUpdate (const Runtime&);
/** Wine 접두를 만든다 (wineboot -i). 이미 있으면 바로 true. 뒤 스레드에서만 부른다.
    한 번에 하나만 돌고, 다른 쪽이 만드는 중이면 끝날 때까지 기다린다. log 에 출력 끝부분. */
bool preparePrefix (const Runtime&, juce::String& log, int timeoutMs = 10 * 60 * 1000);
/** 묶음에 OpenGL (Mesa, gl/) 이 들어 있는가: OpenGL 로만 그리는 플러그인의 화면도 나온다. */
bool hasOpenGL (const Runtime&);
/** preparePrefix 가 접두에 넣는 Wine 설정 (.reg 글: 그래픽 드라이버 · 글꼴 이름 잇기 · 창 관리자 없음). 넣을 것이 없으면 비어 있다. */
juce::String windowsSettings (const Runtime&);

/** Wine 런타임 플러그인을 한 블록 늦게 받아 쓸지 (기본 켬). 시험에서 끄고 바로 받는 길과 비교한다. */
inline std::atomic<bool> pipelineEmulated { true };

/** 엔진 목록에 있는 브리지 플러그인들. */
juce::Array<juce::PluginDescription> knownBridgedPlugins (te::Engine&);

/** 브리지 형식을 엔진에 등록한다. Engine을 만든 직후 한 번. */
void registerFormat (te::Engine&);

//==============================================================================
class Process;

/** 브리지 너머의 플러그인 하나. */
struct PendingReply;

/** 이것이 있는 동안 메시지 스레드는 플러그인 상태들을 모두 합쳐 이만큼만 기다린다 (앱이 뒤로 갈 때 · 자동 저장).
    넘으면 마지막으로 받아 둔 상태를 쓴다. 0 이면 기다리지 않는다. */
struct StatePatience
{
    explicit StatePatience (int totalMs);
    ~StatePatience();
    static int remaining (int wantedMs);

private:
    static inline double until_ = 0.0;
    const double previous_;
};

/** 브리지 플러그인들의 상태를 새로 부탁해 둔다 (기다리지 않는다. 바뀐 것이 있는 것만). */
void refreshStates (te::Edit&);
/** 부탁해 둔 상태 가운데 아직 안 온 것이 있나. */
bool statesPending (te::Edit&);

class BridgedInstance : public juce::AudioPluginInstance
{
public:
    /** 호스트를 띄우고 플러그인을 연다. 실패하면 nullptr과 error. */
    static std::unique_ptr<BridgedInstance> create (const Runtime&, const juce::PluginDescription& bridgedDesc,
                                                    double sampleRate, int blockSize, juce::String& error);
    ~BridgedInstance() override;

    /** 화면 스레드가 브리지의 답을 기다리는 가장 긴 시간. 안드로이드는 5초 멈추면 앱을 닫으려 든다. */
    static inline std::atomic<int> uiPatienceMs {
       #if JUCE_ANDROID
        4000
       #else
        20000
       #endif
    };

    bool isAlive() const;
    /** 살아 있고, 부탁에 제때 답하고 있나. */
    bool isAnswering() const;
    /** 같은 Wine 프로세스에 함께 있는 플러그인 수 (자기 포함). 혼자 띄웠으면 0. */
    int sharedSessions() const;
    /** 플러그인 자체 화면을 호스트 쪽 창으로 연다 (Wine 창). */
    bool showRemoteEditor();
    /** 호스트 프로세스를 강제로 끝낸다 (답이 없는 플러그인을 다시 켤 때). 같은 프로세스의 플러그인도 함께 끝난다. */
    void killHost();
    /** 시험용: 호스트의 화면 스레드를 이만큼 붙잡아 둔다 (멈춘 플러그인 흉내). */
    void holdHostForTesting (int ms);
    int numLateBlocks() const { return lateBlocks_.load(); }

    void fillInPluginDescription (juce::PluginDescription& d) const override { d = desc_; }
    const juce::String getName() const override { return desc_.name; }
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    double getTailLengthSeconds() const override { return tail_; }
    bool acceptsMidi() const override { return acceptsMidi_; }
    bool producesMidi() const override { return producesMidi_; }
    /** 플러그인 화면을 앱 안에 그림으로 (Wine 너머, PC 브리지는 아님). */
    bool hasEditor() const override;
    juce::AudioProcessorEditor* createEditor() override;
    /** 브리지에 메시지 하나 보내고 답을 기다린다 (플러그인 화면 그림 · 입력, 스레드에서). */
    juce::ValueTree editorRequest (juce::ValueTree msg, int timeoutMs, const std::function<bool()>& cancelled = {});

    int getNumPrograms() override { return programs_.size(); }
    int getCurrentProgram() override { return currentProgram_; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int i) override { return programs_[i]; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    /** 상태를 새로 부탁해 둔다 (기다리지 않는다). 바뀐 것이 없으면 false. */
    bool refreshState();
    /** 부탁한 상태가 아직 안 왔나. */
    bool isStatePending() const;

    bool remoteHasEditor() const { return remoteHasEditor_; }

    /** 브리지 너머 플러그인의 형식 고유 프리셋 파일 (VST2 .fxp/.fxb, VST3 .vstpreset). */
    juce::StringArray presetExtensions() const { return presetExts_; }
    bool loadPresetFile (const juce::String& fileName, const juce::MemoryBlock& data, juce::String& error);
    /** 지금 상태를 형식 고유 파일로. 돌려준 확장자가 비면 못 한 것. */
    juce::String savePresetFile (juce::MemoryBlock& out);

protected:
    bool isBusesLayoutSupported (const BusesLayout&) const override;

private:
    struct Param;
    BridgedInstance (std::unique_ptr<Process>, const juce::PluginDescription&, const juce::ValueTree& info);

    void handleNotification (const juce::ValueTree&);
    void becomePrepared (const juce::ValueTree& reply);
    void queueParam (int index, float value);
    juce::String textFor (int index, float value);
    float valueFor (int index, const juce::String& text);
    bool processChunk (juce::AudioBuffer<float>&, int start, int num, const juce::MidiBuffer& in, juce::MidiBuffer& out);
    /** 미리 처리 (에뮬레이션 길): 들어온 블록을 줄 세워 브리지에 보내고, 받아 둔 소리를 정해진 만큼 늦게 내보낸다.
        오디오 스레드는 기다리지 않는다. 브리지가 잠깐 늦어도(번역 · 메모리 정리) 미리 받아 둔 만큼은 끊기지 않고,
        밀린 블록은 다음에 한꺼번에 보내 따라잡는다. 비어서 조용히 내보낸 만큼은 나중에 온 소리에서 버려 박자를 지킨다. */
    void processPipelined (juce::AudioBuffer<float>&, juce::MidiBuffer& midi);
public:
    /** Wine · Box64 처럼 느린 길: 미리 처리한다 (그만큼 지연으로 알리고 DAW 가 맞춘다). */
    void setPipelined (bool on) { pipelined_ = on; }
    bool isPipelined() const { return pipelined_; }
    /** 직접 연주 · 녹음 중인 트랙: 미리 처리를 짧게 (한 블록). 메시지 스레드에서. 지연이 바뀌면 true. */
    bool setLivePlaying (bool live);
    bool isLivePlaying() const { return pipeLive_.load(); }
    /** 재생 중 미리 처리 길이 (샘플). */
    int anticipationSamples() const { return pipeDepth_; }
    /** 미리 처리 길이 (ms, 기본 80). 다음 prepareToPlay 부터. */
    static inline std::atomic<int> anticipationMs { 80 };
private:
    bool pipelined_ = false;
    bool pipePending_ = false;
    int pipeLatency_ = 0;            // 짧은 지연 (한 블록): 멈춰 있을 때 · 직접 연주할 때
    int pipeDepth_ = 0;              // 재생 중 지연 (미리 처리)
    int pluginLatency_ = 0;
    std::atomic<bool> pipeLive_ { false };
    int pipeTarget_ = -1;            // 지금 맞춰 둔 지연
    juce::AudioBuffer<float> pipeFifo_;
    int pipeRead_ = 0, pipeFill_ = 0;
    juce::AudioBuffer<float> pipeIn_; // 아직 보내지 않은 입력
    int pipeInLen_ = 0, pipeInflight_ = 0, pipeDebt_ = 0, pipeGap_ = 0;
    juce::MidiBuffer pipeInMidi_, pipeMidiTemp_, pipeMidiOut_;
    struct QueuedBlock { int length = 0; bool hasPosition = false; juce::AudioPlayHead::PositionInfo position; };
    std::array<QueuedBlock, 32> pipeBlocks_;
    int pipeBlockCount_ = 0;
    const QueuedBlock* positionOverride_ = nullptr;
    void pipeAppend (const float* const* data, int channels, int n);
    void fillRequest (pdbridge::SharedBlock&, const juce::AudioBuffer<float>&, int start, int num, const juce::MidiBuffer& in);
    void processRemote (juce::AudioBuffer<float>&, juce::MidiBuffer&);
    struct Remote;
    std::unique_ptr<Remote> remote_;

    std::unique_ptr<Process> process_;
    juce::PluginDescription desc_;
    int numInputs_ = 0, numOutputs_ = 2;
    bool acceptsMidi_ = true, producesMidi_ = false, remoteHasEditor_ = false;
    juce::StringArray presetExts_;
    double tail_ = 0.0, sampleRate_ = 44100.0;
    juce::StringArray programs_;
    std::atomic<int> currentProgram_ { 0 };
    std::atomic<bool> prepared_ { false };
    std::atomic<int> lateBlocks_ { 0 };
    juce::MemoryBlock lastState_;               // 마지막으로 받았거나 넣은 상태 (stateLock_)
    std::atomic<std::uint32_t> changes_ { 1 };  // 상태가 바뀌었을 수 있는 일마다 +1
    std::uint32_t stateOf_ = 0;                 // lastState_ 가 담은 데까지의 번호 (stateLock_)
    std::shared_ptr<PendingReply> stateFetch_;  // 부탁해 둔 상태 (stateLock_)
    bool externalEditor_ = false;
    juce::CriticalSection stateLock_;
    int prepareRound_ = 0;

    juce::AbstractFifo paramFifo_ { 2048 };
    std::vector<pdbridge::ParamChange> paramQueue_ = std::vector<pdbridge::ParamChange> (2048);
    juce::SpinLock paramWriteLock_;

    static BusesProperties busesFor (int numInputs, int numOutputs);

    JUCE_DECLARE_WEAK_REFERENCEABLE (BridgedInstance)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BridgedInstance)
};

class BridgeFormat : public juce::AudioPluginFormat
{
public:
    explicit BridgeFormat (te::Engine& e) : engine_ (e) {}

    juce::String getName() const override { return formatName; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override;
    bool fileMightContainThisPluginType (const juce::String& id) override { return id.startsWith ("bridge:"); }
    juce::String getNameOfPluginFromIdentifier (const juce::String& id) override;
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override;
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return false; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    /** 브리지 플러그인은 띄우는 데 수십 초(처음 Wine은 몇 분) 걸린다. 화면 스레드에서 기다리면 화면이 멈추고
        안드로이드가 '응답 없음'으로 앱을 닫는다 (Box64를 켜면 렉 먹다 튕기던 문제). 그래서 뒤 스레드에서 띄우고,
        다 뜨면 Tracktion 이 플러그인을 마저 붙인다 (그동안 그 트랙만 조용). 시험은 끄고 바로 기다릴 수 있다. */
    static inline std::atomic<bool> asyncCreation {
       #if JUCE_ANDROID
        true
       #else
        false
       #endif
    };
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return asyncCreation.load(); }

    /** 지금 뒤에서 띄우는 중인 브리지 플러그인 수 (화면의 '불러오는 중' 표시) */
    static inline std::atomic<int> loadingCount { 0 };
    /** 뒤에서 띄우기가 끝났을 때 (메시지 스레드): 이름, 실패면 이유 */
    static inline std::function<void (const juce::String& name, const juce::String& error)> onLoaded;

protected:
    void createPluginInstance (const juce::PluginDescription&, double sampleRate, int blockSize,
                               PluginCreationCallback) override;

private:
    te::Engine& engine_;
};

} // namespace bridge
} // namespace pd
