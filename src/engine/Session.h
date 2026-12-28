#pragma once
#include <deque>
#include <array>
#include <atomic>
#include <future>

#include "AudioRecorder.h"
#include "AudioStream.h"
#include "BarMap.h"
#include "Chords.h"
#include "ParamRef.h"
#include <tracktion_engine/tracktion_engine.h>
#include "AppFolders.h"
#include "TempoDetect.h"
#include "PitchDetect.h"

namespace pd
{

namespace te = tracktion;
namespace articulations { class Sync; }
namespace voicescore { class Feeder; }
namespace scorefile { struct Song; }
class LinkSync;
namespace dawproject { struct Bundle; struct AudioPart; }

/** 렌더(내보내기·바운스)하는 동안 Loop Grid 칸을 틀고 있는 트랙도 편곡의 리전을 소리 내게 한다 (끝나면 되돌린다). */
struct ScopedArrangementOnly
{
    explicit ScopedArrangementOnly (te::Edit& edit)
    {
        for (auto* t : te::getAudioTracks (edit))
            if (t->playSlotClips.get())
            {
                tracks.push_back (t);
                t->playSlotClips = false;
            }
    }
    ~ScopedArrangementOnly()
    {
        for (auto& t : tracks)
            if (t != nullptr)
                t->playSlotClips = true;
    }
    std::vector<te::AudioTrack::Ptr> tracks;
};

/** 새 트랙을 만들 때 고르는 내장 신스(4OSC) 프리셋. */
enum class InstrumentPreset
{
    bass,
    lead,
    pad,
    keys,
    pluck
};

juce::String presetName (InstrumentPreset);
constexpr int numPresets = 5;

/** 새 트랙에 차례대로 주는 색. */
inline juce::Colour trackPaletteColour (int index)
{
    static const juce::uint32 palette[] = { 0xff4fc15a, 0xff3f9de0, 0xffe6b631, 0xff2fc2c0,
                                            0xffe0743a, 0xff9a6ae0, 0xffe05a8a, 0xff9fc23c };
    return juce::Colour (palette[(size_t) juce::jmax (0, index) % std::size (palette)]);
}

/** Tracktion Engine 위에 얹은 얇은 층.

    - Engine(장치·플러그인 관리)과 Edit(프로젝트 한 개)를 소유한다.
    - 화면은 Edit 안의 객체 포인터를 오래 들고 있지 않는다. 되돌리기를 하면 객체가 새로 만들어질 수 있어서
      선택은 EditItemID로 기억하고, 쓸 때마다 다시 찾는다.
    - 사용자 동작 하나마다 되돌리기 단위(transaction)를 하나씩 연다.
    - 프로젝트는 앱 전용 폴더에 .tracktionedit 파일로 저장하고, 바뀐 게 있으면 주기적으로 자동 저장한다. */
class Session : private juce::Timer
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        /** 새 프로젝트 / 불러오기로 Edit 자체가 바뀌었다. 들고 있던 포인터는 전부 버려야 한다. */
        virtual void editReplaced() {}
        /** 선택된 트랙이나 클립이 바뀌었다. */
        virtual void selectionChanged() {}
    };

    /** projectsFolder: 프로젝트 파일을 두는 폴더. openLastProject가 true면 가장 최근 프로젝트를 연다. */
    Session (const juce::File& projectsFolder, bool openLastProject);
    ~Session() override;

    static juce::File defaultProjectsFolder();

    te::Engine& engine() { return engine_; }
    te::Edit& edit() { return *edit_; }
    juce::UndoManager& undoManager() { return edit_->getUndoManager(); }
    /** 되돌리기 · 다시 하기. 볼륨·팬·플러그인 노브 같은 조절기도 되돌린 값으로 맞춘다
        (엔진은 저장된 값만 되돌리고 소리를 내는 파라미터 값은 그대로 둔다). */
    bool undo();
    bool redo();
    juce::AudioDeviceManager& deviceManager() { return engine_.getDeviceManager().deviceManager; }
    /** 48kHz(있으면)와 10ms 이상인 가장 작은 버퍼로 장치를 다시 연다. 처음 켤 때 저절로 한다. */
    void applyLowLatencyDefaults();
    void ensureOutputOnlyDevice();
    void prepareFirstAudioSetup();

    // ---- 버퍼: 끊기지 않는 가장 작은 값을 저절로 찾는다 (안드로이드. 규칙은 AudioStream.h) ----
    /** 화면이 0.1초마다 부른다. */
    void tickAudioStream();
    /** 손으로 치고 있다 (건반 · 패드 · MIDI 키보드): 한동안 빠른 버퍼로. 어느 스레드에서나. */
    void noteLivePlaying();
    /** 저절로 고르기 (기본). 끄면 사람이 정한 버퍼 그대로. */
    void setAutoBuffer (bool);
    bool autoBuffer() const { return autoBuffer_; }
    /** 지금 버퍼 · 길 (설정 화면과 기록용) */
    audiostream::State audioStream();
    const audiostream::BufferRule& bufferRule() const { return bufferRule_; }
    /** 출력 장치마다 찾은 값을 기억하는 곳 (화면이 이어 준다) */
    std::function<juce::String (const juce::String& device)> loadBufferMemory;
    std::function<void (const juce::String& device, const juce::String& memory)> saveBufferMemory;

    /** 오디오 장치를 꽂고 뺐는지 본다 (타이머가 2초마다). 바뀌면 장치를 옮기고 onAudioNotice로 알린다.
        재생 · 녹음 중에는 쓰던 장치가 빠졌을 때만 옮긴다. */
    void checkAudioDevices();
    /** 장치 목록이 바뀌었을지도 모르는지 (안드로이드는 시스템이 알려 준 때만 true). 없으면 늘 살펴본다. */
    std::function<bool()> audioDevicesMayHaveChanged;
    /** 화면에 잠깐 띄울 알림 (예: "USB 오디오로 바꿨어요"). */
    std::function<void (const juce::String&)> onAudioNotice;
    /** 오디오 파일을 가져와 리전이 생겼을 때 (빠르기 짐작 · 맞추기 제안에 쓴다). */
    std::function<void (te::WaveAudioClip&)> onAudioImported;
    /** 플러그인·트랙을 지웠을 때 (화면은 "되돌리기" 단추가 있는 알림을 띄운다). */
    std::function<void (const juce::String&)> onRemoved;
    /** Windows · PC 플러그인의 프로세스가 갑자기 끝났다. again 이면 다시 켤 차례다 (화면이 restartBridged 를 부른다),
        아니면 자꾸 꺼져서 저절로는 더 켜지 않는다. 없으면 Session 이 바로 다시 켠다. */
    std::function<void (te::Plugin&, bool again)> onBridgedPluginEnded;
    /** 멈췄거나 꺼진 Windows · PC 플러그인을 마지막으로 받은 설정으로 다시 켠다. 자체 화면은 먼저 닫아야 한다. */
    void restartBridged (te::Plugin&);
    /** 꺼진 Windows · PC 플러그인을 찾아 다시 켠다 (타이머가 1초마다). */
    void pollBridged();
    /** 지금 장치의 왕복 지연 (입력+출력+버퍼, ms). 장치가 없으면 0. */
    double roundTripLatencyMs() const;

    void addListener (Listener* l) { listeners_.add (l); }
    void removeListener (Listener* l) { listeners_.remove (l); }

    //==============================================================================
    // 프로젝트
    juce::File projectsFolder() const { return folder_; }
    juce::File currentFile() const { return file_; }
    juce::String projectName() const { return file_.getFileNameWithoutExtension(); }
    bool hasUnsavedChanges();

    /** 새 프로젝트. withDemo면 바로 소리를 들어 볼 수 있는 4트랙 데모를 넣는다. */
    void newProject (bool withDemo);
    /** 첫 화면의 새로 만들기 틀.
        empty: 건반 트랙 하나 · beat: 드럼 패드 + 베이스 + 건반 (빈 4마디) · band: Pulse Band 드럼·베이스·건반 연주자
        · recording: 녹음할 오디오 트랙 + 반주 건반 · demo: 들어 볼 수 있는 데모 곡. */
    enum class ProjectTemplate { empty, beat, band, recording, demo, canon };
    void newProject (ProjectTemplate);
    static juce::String templateName (ProjectTemplate);
    bool open (const juce::File&);
    /** 지금 저장한다 (다 쓸 때까지 기다린다). */
    bool save();
    /** 자동 저장: 프로젝트 상태를 모으는 것만 여기서 하고, XML 만들기 · 파일 쓰기 · 백업은 뒤에서 한다 (화면이 멈추지 않게).
        못 썼으면 다시 '저장 안 됨' 으로 돌려 다음 번에 또 해 본다. */
    void autoSave();
    /** 뒤에서 쓰는 중인 자동 저장이 있으면 끝날 때까지 기다린다 (같은 파일을 만지기 전에). */
    void finishAutoSave();
    bool isAutoSaving() const { return autoSaveJob_.valid(); }

    // ---- 백업·복구 (앱이 죽어도 작업을 잃지 않게) ----
    static constexpr int maxBackups = 10;
    juce::File backupFolder (const juce::File& project) const;
    /** 이 프로젝트의 백업 (최근 것이 앞). */
    juce::Array<juce::File> backupsOf (const juce::File& project) const;
    /** 5분마다 프로젝트 사본을 남긴다 (force면 지금). save()가 부른다. */
    void backupIfDue (bool force = false);
    /** 켤 때 알릴 말 (앱이 죽었었다, 깨진 파일을 백업으로 되살렸다). 한 번 읽으면 비운다. */
    juce::String takeRecoveryMessage() { return std::exchange (recoveryMessage_, {}); }
    /** 같은 폴더 안에서 이름만 바꿔 저장한다. 같은 이름이 있으면 덮어쓰지 않고 false. */
    bool saveAs (const juce::String& name);
    bool deleteProject (const juce::File&);
    /** 프로젝트 이름 바꾸기 (열려 있는 프로젝트도 됨). 같은 이름이 있으면 false. */
    bool renameProject (const juce::File&, const juce::String& newName);
    /** 프로젝트 복제 ("이름 복사본", 겹치면 번호). 만든 파일을 돌려준다 (실패하면 빈 파일). */
    juce::File duplicateProject (const juce::File&);

    /** 프로젝트 목록에 보일 요약 (파일을 열지 않고 XML만 읽는다). */
    struct ProjectInfo
    {
        int tracks = 0;
        double bpm = 0.0;
        juce::Array<juce::Colour> colours;
    };
    static ProjectInfo readProjectInfo (const juce::File&);
    /** 최근에 수정한 것부터. */
    juce::Array<juce::File> listProjects() const;
    /** 노래 전체(또는 루프 구간)를 WAV로 렌더링한다. 메시지 스레드에서 끝날 때까지 기다린다. */
    bool exportWav (const juce::File&, bool loopRangeOnly = false);

    /** 오디오 내보내기 설정. */
    struct ExportOptions
    {
        enum class Format { wav, flac, ogg, aiff, m4a };
        Format format = Format::wav;
        int bitDepth = 24;             // 16·24·32 (FLAC은 24까지, OGG는 무시)
        double sampleRate = 0;         // 0이면 지금 장치 값
        bool loopOnly = false;         // 루프 구간만
        double fromBeat = -1.0, toBeat = -1.0; // 이 구간만 (toBeat 가 더 뒤일 때)
        double tailSeconds = -1;       // 끝 뒤 여유 (리버브 꼬리). -1이면 곡은 1마디, 루프는 0
        bool normalise = false;        // 최고 레벨을 -0.3dB로
        int kbps = 256;                // m4a 의 두 채널을 합친 비트레이트
    };
    /** 이 기기에서 만들 수 있는 형식인지 (m4a 는 휴대폰의 코덱으로 만든다) */
    static bool canExport (ExportOptions::Format);
    static juce::String extensionFor (ExportOptions::Format);
    /** 믹스 한 파일 (뮤트·솔로 그대로). */
    bool exportAudio (const juce::File&, const ExportOptions&);
    /** 트랙마다 한 파일 (스템). 뮤트된 트랙은 건너뛰고, 솔로는 무시한다. 만든 파일 목록. */
    juce::Array<juce::File> exportStems (const juce::File& folder, const ExportOptions&);
    /** 뒤에서 내보낸다: 화면이 멈추지 않아 진행을 보여 주고 취소할 수 있다. 끝나면 done(만든 파일들, 틀린 까닭) — 취소했으면 빈 목록.
        그동안 이 곡은 만지면 안 되므로 부르는 쪽이 진행 화면으로 덮는다. stems 면 target 은 폴더. */
    void startExport (const juce::File& target, const ExportOptions&, bool stems, std::function<void (juce::Array<juce::File>, juce::String)> done);
    bool isExporting() const;
    float exportProgress() const;
    void cancelExport();

    static constexpr const char* fileExtension = ".tracktionedit";

    //==============================================================================
    // 트랙
    /** 사용자가 보는 트랙 (리버브 버스 같은 내부 버스 트랙은 뺀다). */
    juce::Array<te::AudioTrack*> tracks() const;
    te::AudioTrack* addInstrumentTrack (InstrumentPreset, const juce::String& name = {});
    void deleteTrack (te::AudioTrack&);
    void applyPreset (te::AudioTrack&, InstrumentPreset);
    std::optional<InstrumentPreset> presetOf (const te::AudioTrack&) const;
    te::FourOscPlugin* synthOf (te::AudioTrack&) const;
    /** 트랙 헤더에 보일 악기 이름 ("Bass", "Dexed" …). */
    juce::String instrumentLabel (te::AudioTrack&) const;
    /** 내장 악기(Dexed 등, plugins/BuiltIns.h)로 트랙을 만든다. */
    te::AudioTrack* addBuiltInTrack (const juce::String& builtInId, const juce::String& name = {});
    /** 샘플 하나를 건반·패드로 연주하는 악기 트랙 (샘플러). 가운데 도(C3 = 60)가 원래 높이. */
    te::AudioTrack* addSamplerTrack (const juce::File& sample);
    /** 빈 오디오 트랙 (녹음하거나 샘플을 올려놓는 트랙). */
    te::AudioTrack* addAudioTrack (const juce::String& name = {});
    /** 트랙의 악기를 내장 악기로 바꾼다. 실패하면 false (원래 악기는 그대로). */
    bool setBuiltInInstrument (te::AudioTrack&, const juce::String& builtInId);
    /** 엔진 목록의 플러그인(내장·브리지)으로 악기를 바꾼다. 실패하면 false와 lastPluginError(). */
    bool setInstrumentPlugin (te::AudioTrack&, const juce::PluginDescription&);
    te::AudioTrack* addPluginTrack (const juce::PluginDescription&);
    /** 엔진 목록의 플러그인을 이펙트로 넣는다. */
    te::Plugin* addEffectPlugin (te::AudioTrack&, const juce::PluginDescription&);
    juce::String lastPluginError() const { return lastPluginError_; }
    void setTrackName (te::AudioTrack&, const juce::String&);
    void setMute (te::AudioTrack&, bool);
    void setSolo (te::AudioTrack&, bool);
    void setVolumeDb (te::AudioTrack&, float db, bool startTransaction);
    void setPan (te::AudioTrack&, float pan, bool startTransaction);
    float volumeDb (te::AudioTrack&) const;
    float pan (te::AudioTrack&) const;

    // ---- 트랙 스택 (묶음): 여러 트랙의 소리를 묶음 트랙 하나로 모아 볼륨·팬·이펙트·센드를 한꺼번에 건다.
    //      화면에서는 묶음을 접어 구성원을 숨길 수 있다. 묶음 안에 묶음은 넣지 않는다 ----
    bool isStack (const te::AudioTrack&) const;
    /** 그 트랙이 든 묶음 트랙 (묶음에 들지 않았으면 nullptr). */
    te::AudioTrack* stackOf (const te::AudioTrack&) const;
    juce::Array<te::AudioTrack*> stackMembers (const te::AudioTrack& stack) const;
    /** 그 트랙들을 새 묶음으로 묶는다 (묶음 트랙은 첫 구성원 바로 위에 생긴다). 이미 묶음에 든 트랙·묶음 트랙은 건너뛴다. */
    te::AudioTrack* createStack (const juce::Array<te::AudioTrack*>& members, const juce::String& name = {});
    bool addToStack (te::AudioTrack& track, te::AudioTrack& stack);
    void removeFromStack (te::AudioTrack& track);
    /** 묶음을 푼다: 구성원은 남기고(다시 마스터로 나간다) 묶음 트랙만 지운다. */
    void dissolveStack (te::AudioTrack& stack);
    bool stackFolded (const te::AudioTrack& stack) const;
    void setStackFolded (te::AudioTrack& stack, bool folded);
    /** 트랙 화면에 줄로 보이는 트랙 (접힌 묶음의 구성원은 뺀다). */
    juce::Array<te::AudioTrack*> visibleTracks() const;
    /** 구성원의 출력이 제 묶음으로 가고 있는지 보고 어긋난 것을 바로잡는다 (되돌리기 뒤에, 타이머가 1초마다). */
    void repairStackRouting();

    // ---- 마커: 곡의 자리에 이름을 붙인다 (Intro · Verse · Chorus…). 프로젝트에 저장되고 되돌릴 수 있다 ----
    struct Marker { double beat = 0.0; juce::String name; };
    /** 박 순서로. */
    std::vector<Marker> markers() const;
    /** 넣고 그 번호(박 순서)를 돌려준다. 이름을 비우면 "마커 N". */
    int addMarker (double beat, const juce::String& name = {});
    void renameMarker (int index, const juce::String& name);
    void moveMarker (int index, double beat);
    void removeMarker (int index);
    /** 재생 위치 앞(direction -1)·뒤(+1)의 가장 가까운 마커로 간다. 없으면 false. */
    bool seekToMarker (int direction);

    // ---- Loop Grid: 트랙마다 줄, 장면마다 칸. 칸을 누르면 다음 마디에 맞춰 돌기 시작하고 같은 트랙의 다른 칸은 멈춘다.
    //      칸이 도는 트랙은 편곡의 리전을 쉰다 ("편곡으로 돌아가기"로 다시). 칸을 만들고 지우는 것만 되돌릴 수 있다 ----
    enum class CellState { empty, stopped, queued, playing, stopping };
    int sceneCount() const;
    /** 화면에 보일 장면 수 (적어도 8, 늘 빈 장면 하나가 더 있다). */
    int liveLoopColumns() const;
    /** Loop Grid 의 줄 (묶음 트랙은 빼고). */
    juce::Array<te::AudioTrack*> liveLoopTracks() const;
    te::Clip* cellClip (te::AudioTrack&, int scene) const;
    CellState cellState (te::AudioTrack&, int scene) const;
    /** 도는 칸이 한 바퀴의 어디쯤인지 0..1 (멈춰 있으면 0). */
    float cellProgress (te::AudioTrack&, int scene) const;
    double cellLengthBeats (te::Clip&) const;
    /** 칸의 루프가 도는 중이면 루프 안의 위치(클립 안의 박), 아니면 -1. */
    double cellPlayheadBeats (te::Clip&) const;
    /** 편곡의 리전을 그 트랙의 칸에 복사한다 (길이만큼 돈다). */
    te::Clip* copyToCell (te::Clip& region, te::AudioTrack&, int scene);
    /** 빈 MIDI 루프 (악기 트랙만). */
    te::MidiClip* createCellLoop (te::AudioTrack&, int scene, double lengthBeats);
    void setCellLength (te::Clip&, double lengthBeats);
    void deleteCell (te::AudioTrack&, int scene);
    /** 칸의 루프를 같은 트랙의 다른 칸으로 복사한다. */
    te::Clip* copyCellToCell (te::Clip& cell, te::AudioTrack&, int scene);
    /** 칸에 바로 녹음 (악기 트랙): 다음 마디(멈춰 있으면 지금 마디)부터 bars 마디를 녹음하고, 끝나면 그 칸의 루프로 만들어
        곧바로 이어서 돈다. 녹음은 편곡에 남지 않는다. 중간에 녹음을 멈추면 보통 녹음처럼 편곡에 남는다. */
    bool recordIntoCell (te::AudioTrack&, int scene, int bars);
    bool isRecordingCell (te::AudioTrack&, int scene) const;
    /** 칸의 루프 한 바퀴를 편곡(트랙 화면)의 그 박에 리전으로 놓는다. */
    te::Clip* copyCellToArrangement (te::AudioTrack&, int scene, double atBeat);
    /** 틀고 멈추는 단위 (마디 수): 0 = 바로, 0.25 = 한 박, 1 · 2 · 4 마디. 박자 변화를 따른다. */
    void setLaunchQuantisationBars (double bars);
    double launchQuantisationBars() const { return launchBars_; }
    bool launchCell (te::AudioTrack&, int scene);
    void stopCell (te::AudioTrack&, int scene);
    void stopTrackCells (te::AudioTrack&);
    void launchScene (int scene);
    void stopAllCells (bool immediately = false);
    bool anyCellPlaying() const;
    /** 칸이 돌거나 돌 차례인지. */
    bool trackPlaysCells (te::AudioTrack&) const;
    /** 그 트랙이 편곡 대신 칸을 틀고 있는지 (칸을 멈춰도 "편곡으로 돌아가기" 전까지는 리전을 쉰다). */
    bool trackFollowsCells (te::AudioTrack&) const;
    void returnToArrangement (bool immediately = false);

    // 장면 고치기: 끼워 넣기 · 지우기 · 복제 · 옮기기 (모든 트랙의 칸이 함께, 되돌리기 한 번)
    void insertScene (int at);
    void deleteScene (int scene);
    void duplicateScene (int scene);
    void moveScene (int from, int to);

    /** 칸을 누를 때의 동작. toggle = 톡 틀기 · 톡 멈추기, retrigger = 도는 중에 톡 = 처음부터 다시,
        gate = 누르고 있는 동안만, oneShot = 한 바퀴만 돌고 멈춘다 */
    enum class CellTrigger { toggle, retrigger, gate, oneShot };
    CellTrigger cellTrigger (const te::Clip&) const;
    void setCellTrigger (te::Clip&, CellTrigger);

    /** 공연 녹음: 켜 둔 동안 칸을 틀고 멈춘 것을 그대로 편곡에 리전으로 남긴다 (끄거나 재생을 멈추면 적는다). */
    void setPerformanceRecording (bool on);
    bool performanceRecording() const { return perfRecording_; }
    /** 시험용: 지금까지의 공연을 endBeat 까지로 편곡에 적고 끈다. 만든 리전 수. */
    int finishPerformanceRecording (double endBeat);
    struct PerfEvent { te::EditItemID track; double beat = 0.0; juce::ValueTree cell; };
    std::vector<PerfEvent>& performanceEventsForTesting() { return perfEvents_; }
    void notePerformance (te::AudioTrack&, te::Clip* cell, std::optional<te::MonotonicBeat> at);

    // ---- 오디오 리전 편집 (원본 파일은 그대로, 리전의 값만 바꾼다. 모두 되돌리기 한 번) ----
    /** 리전에서 가장 큰 소리가 -0.3 dB 가 되게 리전 게인을 맞춘다. 맞춘 게인(dB), 소리가 없거나 못 읽으면 없음. */
    std::optional<float> normaliseClip (te::AudioClipBase&);
    void setClipReversed (te::AudioClipBase&, bool);
    /** 음높이 (반음, -24~24). 길이는 그대로. */
    void setClipPitch (te::AudioClipBase&, float semitones);
    /** 속도: 0.5 = 반 속도 (리전이 두 배 길어진다), 2 = 두 배 속도. 음높이는 그대로 (타임 스트레치). */
    void setClipSpeed (te::AudioClipBase&, double ratio);

    // ---- Flex: 오디오 리전 안의 박(트랜지언트)을 옮겨, 그 사이를 늘이고 줄인다 (음높이는 그대로) ----
    // 마커는 리전 안의 소리 시각(초, 파일 기준)과 들리는 시각(초)의 짝. 처음과 끝 마커는 늘 있다.
    struct FlexMarker { double sourceSeconds = 0.0, warpSeconds = 0.0; };
    bool clipFlexOn (const te::AudioClipBase&) const;
    /** 켜면 처음·끝 마커가 생기고 소리는 그대로다. 끄면 마커는 남지만 듣지 않는다. 되돌리기 한 번. */
    void setClipFlex (te::AudioClipBase&, bool on);
    std::vector<FlexMarker> flexMarkers (te::AudioClipBase&) const;
    /** 들리는 시각(초) 에 마커를 넣는다 (그 자리의 소리 그대로, 소리는 안 바뀐다). 넣은 번호. */
    int addFlexMarker (te::AudioClipBase&, double warpSeconds);
    /** 마커의 들리는 시각을 옮긴다 (이웃 마커 사이로 제한). 옮긴 시각. 첫·끝 마커는 안 옮긴다. */
    double moveFlexMarker (te::AudioClipBase&, int index, double warpSeconds, bool startTransaction = true);
    void removeFlexMarker (te::AudioClipBase&, int index);
    /** 모든 마커를 지운다 (처음·끝만 남기고 원래대로). */
    void resetFlex (te::AudioClipBase&);
    /** 들리는 시각 → 파일의 소리 시각 (마커 사이를 곧게). Flex 가 꺼져 있으면 그대로. */
    double flexSourceAt (te::AudioClipBase&, double warpSeconds) const;
    double flexWarpAt (te::AudioClipBase&, double sourceSeconds) const;
    /** 파일의 트랜지언트(소리가 갑자기 커지는 자리) 시각들 (초). 한 번 재면 기억한다. */
    std::vector<double> transientSeconds (te::AudioClipBase&);
    /** 리전의 박 위치 ↔ 리전 안 들리는 시각 (초). */
    double clipSecondsAtBeat (const te::AudioClipBase&, double beat) const;
    double beatAtClipSeconds (const te::AudioClipBase&, double seconds) const;
    double clipSpeed (const te::AudioClipBase&) const;
    /** 템포 따라가기: 켜면 프로젝트 템포가 바뀌어도 리전이 박 자리·박 길이를 지키며 늘었다 줄었다 한다. */
    void setClipFollowsTempo (te::AudioClipBase&, bool);
    bool clipFollowsTempo (const te::AudioClipBase&) const;
    /** 리전 소리(원본 파일)의 빠르기를 짐작한다 (BPM · 첫 박 · 믿을 만한 정도). 수십 ms. */
    tempo::Guess detectClipTempo (te::AudioClipBase&);
    /** 짐작한 빠르기를 쓴다. setProject: 프로젝트 템포를 그 값으로 (리전은 원래 빠르기 그대로 들린다).
        아니면 리전이 프로젝트 템포를 따라가게 (원래 bpm 이라고 알려 주고 늘이고 줄인다). 되돌리기 한 번. */
    void applyClipTempo (te::AudioClipBase&, double bpm, bool setProject);

    //==============================================================================
    // 마스터링 도우미: 믹스를 한 번 렌더해 듣고 (음량 · 톤 · 다이내믹 · 넓이), 마스터 끝의 Pulse Master 값을 정한다.
    struct MasterPlan
    {
        bool ok = false, stopped = false; // stopped: 듣는 동안 사람이 멈췄다 (곡은 그대로다)
        juce::String error;
        float targetLufs = -14.0f, ceilingDb = -1.0f;
        float beforeLufs = -70.0f, beforePeakDb = -100.0f; // 듣기 전 (Pulse Master 없이)
        float afterLufs = -70.0f, afterPeakDb = -100.0f;   // 맞춘 뒤 (같은 처리를 앱 안에서 돌려 잰 값)
        float input = 0.0f, low = 0.0f, mid = 0.0f, presence = 0.0f, air = 0.0f, glue = 0.3f, width = 1.0f;
        std::array<float, 9> bandDeviation {};             // 63 Hz ~ 16 kHz 옥타브: 보통 곡보다 몇 dB 많은지
    };
    /** 소리 (스테레오)를 듣고 값을 정한다. 렌더 없이, 시험용으로도 쓴다. */
    static MasterPlan planMaster (const juce::AudioBuffer<float>&, double sampleRate, float targetLufs, float ceilingDb = -1.0f);
    /** 옥타브(63 Hz … 16 kHz)마다 보통 팝 믹스보다 몇 dB 많은지 (전체 높낮이는 빼고). 소리가 거의 없는 칸은 nan */
    static std::array<float, 9> toneAgainstPop (const juce::AudioBuffer<float>&, double sampleRate);
    /** 곡을 렌더해 듣고, 마스터에 Pulse Master 를 넣거나 (있으면) 값을 바꾼다. 되돌리기 한 번. 메시지 스레드에서 기다린다. */
    MasterPlan masterAssist (float targetLufs, float ceilingDb = -1.0f);
    /** … 화면을 멈추지 않고: 렌더하고 재는 일은 뒤에서 한다. 그동안 이 곡은 만지면 안 된다 (startExport 와 같다). */
    void startMasterAssist (float targetLufs, float ceilingDb, std::function<void (MasterPlan)> done);
    /** 마스터 체인의 Pulse Master (없으면 nullptr). */
    te::Plugin* masterChainPlugin() const;

    //==============================================================================
    // 음높이 편집 (단선율 오디오): 음을 찾아 하나씩 위아래로 옮기거나 가장 가까운 반음에 맞춘다.
    // 원본은 두고 고친 소리를 새 파일로 써서 리전이 그 파일을 쓰게 한다 (되돌리기 한 번에 원래 파일로).
    /** 리전 파일의 음들 (파일 안의 초). 한 번 재면 파일마다 기억한다. */
    std::vector<pitch::Note> pitchNotes (te::AudioClipBase&);
    /** 음마다 옮길 반음 (소수 = 센트). 0 은 건너뛴다. 성공하면 true. */
    bool shiftPitchNotes (te::AudioClipBase&, const std::vector<std::pair<pitch::Note, float>>& shifts);
    /** 모든 음을 가장 가까운 반음으로 (strength 1 = 딱 맞게, 0.5 = 반만). 고친 음 수. */
    int correctPitch (te::AudioClipBase&, float strength = 1.0f);
    /** 그 자리에서 오디오로 (Bounce in Place): 리전 하나를 그 트랙의 악기·이펙트·볼륨을 거쳐 오디오로 렌더해,
        바로 아래 새 오디오 트랙의 같은 자리에 놓고 원래 리전은 음소거한다. 실패하면 nullptr 과 lastImportError(). */
    te::WaveAudioClip* bounceInPlace (te::Clip&);
    // ---- Stem Separator: 오디오 리전을 보컬 · 드럼 · 베이스 · 나머지로 나눈다 (기기 안 AI 모델, Spleeter 4stems) ----
    /** 모델 파일이 있는지 (없는 빌드에서는 메뉴를 끈다). */
    bool stemSplitterAvailable() const;
    /** 나누기를 뒤에서 시작한다. 끝나면 원래 트랙 아래에 고른 넷마다 새 오디오 트랙이 생기고 (리전 설정은 원래와 같게)
        원래 리전은 음소거된다 (되돌리기 한 번). 이미 하는 중이거나 오디오 리전이 아니면 false. */
    bool startStemSplit (te::AudioClipBase&, std::array<bool, 4> wanted);
    /** 0..1, 하지 않을 때는 -1. */
    float stemSplitProgress() const;
    juce::String stemSplitClipName() const;
    te::EditItemID stemSplitClipId() const;
    void cancelStemSplit();
    /** 끝났을 때 (메시지 스레드): 성공 여부와 알릴 말. */
    std::function<void (bool ok, const juce::String& message)> onStemSplitDone;
    /** 마지막으로 나눠 만든 트랙들 (화면에서 보이게 스크롤하려고). */
    const std::vector<te::EditItemID>& lastStemTracks() const { return lastStemTracks_; }
    /** 시험용: 같은 일을 바로 하고 만든 트랙들을 돌려준다. */
    std::vector<te::AudioTrack*> splitStemsNow (te::AudioClipBase&, std::array<bool, 4> wanted);

    /** 리전 하나만 그 트랙을 거쳐(usePlugins) 임시 WAV 로 렌더한다 (뮤트·솔로·묶음 출력은 잠깐 풀었다 되돌린다). 만들지 못하면 없는 파일. */
    juce::File renderClipToTempFile (te::Clip&, bool usePlugins, double tailSeconds);
    /** 같은 트랙의 여러 리전을 startBeat..endBeat 구간으로 한 파일에 렌더한다. */
    juce::File renderClipsToTempFile (const std::vector<te::Clip*>&, double startBeat, double endBeat, bool usePlugins, double tailSeconds);

    // ---- 리전 파라미터 (원래 노트 · 파일은 그대로, 재생할 때만) ----
    struct ClipPlayParams
    {
        int velocity = 0;      // MIDI: 세기 더하기 (-99..99)
        int transpose = 0;     // MIDI: 조옮김 (반음)
        double delayMs = 0.0;  // MIDI: 늦추기 · 당기기 (-200..200 ms)
        int quantize = 0;      // MIDI: 비파괴 퀀타이즈 (regionQuantizeNames 의 번호, 0 = 끄기)
        float strength = 1.0f; // MIDI: 퀀타이즈 강도 0..1
        int fineCents = 0;     // 오디오: 미세 조정 (-50..50 센트)
    };
    static inline const juce::Identifier idVelocityOffset { "pdVelocityOffset" }, idPlayTranspose { "pdPlayTranspose" }, idDelayMs { "pdDelayMs" };
    // 스텝 시퀀서: 노트마다 확률(0..100) · 반복 횟수(1..8), 리전마다 주사위 씨앗
    static inline const juce::Identifier idStepChance { "pdChance" }, idStepRepeat { "pdRepeat" }, idStepSeed { "pdStepSeed" };
    static inline const juce::String regionParamsTransaction { "Region params" };
    /** 트랙 설정 (재생할 때만, 리전 노트는 그대로): 조옮김 · 세기 더하기 · 건반 범위 (밖의 음은 안 들린다) */
    struct TrackPlayParams
    {
        int transpose = 0, velocity = 0, keyLow = 0, keyHigh = 127;
        bool isDefault() const { return transpose == 0 && velocity == 0 && keyLow == 0 && keyHigh == 127; }
    };
    TrackPlayParams trackPlayParams (const te::Track&) const;
    void setTrackPlayParams (te::AudioTrack&, const TrackPlayParams&);
    static inline const juce::Identifier idTrackTranspose { "pdTrackTranspose" }, idTrackVelocity { "pdTrackVelocity" },
                                         idKeyLow { "pdKeyLow" }, idKeyHigh { "pdKeyHigh" };
    static inline const juce::String trackParamsTransaction { "Track params" };
    static juce::StringArray regionQuantizeNames();
    ClipPlayParams clipPlayParams (const te::Clip&) const;
    /** 바꾼 것만 적용한다. 같은 리전을 잇달아 바꾸면 되돌리기 한 번. */
    void setClipPlayParams (te::Clip&, const ClipPlayParams&);

    /** 빈틈 없애기: fromBeat 뒤의 리전들을 앞 리전 끝에 붙여 당긴다 (되돌리기 한 번). 옮긴 수. */
    int removeGaps (te::AudioTrack&, double fromBeat = 0.0);
    /** MIDI 리전을 음높이마다 한 리전으로 나눈다 (같은 트랙 같은 자리, 원래 리전은 지운다). */
    std::vector<te::MidiClip*> separateByPitch (te::MidiClip&);

    /** 리전 합치기 (Join): 같은 트랙의 MIDI 리전끼리는 음표를 한 리전으로, 오디오 리전끼리는 들리는 그대로 한 파일로 렌더해
        첫 리전 자리에 놓는다 (되돌리기 한 번). 못 하면 nullptr 과 lastImportError(). */
    te::Clip* joinClips (std::vector<te::Clip*>);
    /** 합칠 수 없으면 그 까닭, 되면 빈 문자열. */
    juce::String canJoinClips (const std::vector<te::Clip*>&) const;

    // ---- 페이드: 오디오 리전의 앞뒤를 서서히 (박 단위) ----
    double clipFadeInBeats (te::Clip&) const;
    double clipFadeOutBeats (te::Clip&) const;
    /** 오디오 리전만. 둘을 더해 리전 길이를 넘지 않게 맞춘다. 음수는 그대로 둔다는 뜻. */
    void setClipFades (te::Clip&, double fadeInBeats, double fadeOutBeats, bool startTransaction);

    // ---- 센드: 트랙 소리를 리버브 버스로 나눠 보낸다 ----
    // 버스 번호: 0 리버브 · 1 딜레이 (처음 보낼 때 저절로 생긴다), 2 부터는 사람이 만든 자유 버스 (이펙트는 직접 넣는다)
    enum class Bus : int { reverb = 0, delay = 1 };
    static constexpr int numBuses = 2;      // 저절로 생기는 버스
    static constexpr int maxBuses = 16;     // 버스 번호 0..15
    te::AudioTrack* bus (Bus) const;
    /** 지금 있는 버스들 (번호 순서). */
    std::vector<Bus> buses() const;
    /** 버스 번호와 그 숨은 트랙 (번호 순서). */
    std::vector<std::pair<Bus, te::AudioTrack*>> busTracks() const;
    /** 자유 버스를 하나 만든다 ("Bus 3" …, 이펙트 없이). 되돌리기 한 번. 더 만들 수 없으면 nullopt. */
    std::optional<Bus> createBus (const juce::String& name = {});
    /** 버스와 그리로 보내는 센드를 모두 지운다 (리버브·딜레이 버스도). 되돌리기 한 번. */
    void deleteBus (Bus);
    juce::String busName (Bus) const;
    void setBusName (Bus, const juce::String&);
    /** 버스가 없으면 만든다 (리버브·딜레이는 그 이펙트까지, 되돌리기 한 번). */
    te::AudioTrack* ensureBusForUi (Bus which)
    {
        if (auto* existing = bus (which))
            return existing;
        newTransaction ("New bus");
        auto* made = ensureBus (which);
        notifySelection();
        return made;
    }
    /** 이 트랙이 버스 트랙이면 그 번호. */
    std::optional<Bus> busOfTrack (te::AudioTrack&) const;
    te::Plugin* busPlugin (Bus) const;
    float busSend (te::AudioTrack&, Bus) const;
    void setBusSend (te::AudioTrack&, Bus, float amount01, bool startTransaction);
    float busReturnDb (Bus) const;
    void setBusReturnDb (Bus, float db, bool startTransaction);

    /** 0 = 안 보냄 … 1 = 원음과 같은 크기로 보냄. */
    float reverbSend (te::AudioTrack&) const;
    /** 처음 보낼 때 리버브 버스(숨은 트랙 + Dragonfly Hall, 잔향만)를 만든다. */
    void setReverbSend (te::AudioTrack&, float amount01, bool startTransaction);
    te::AudioTrack* reverbBus() const;
    /** 버스의 리버브 플러그인 (없으면 nullptr). */
    te::Plugin* reverbBusPlugin() const;
    /** 버스에서 돌아오는 잔향의 크기 (dB). */
    float reverbReturnDb() const;
    void setReverbReturnDb (float db, bool startTransaction);

    // ---- 오토메이션 (트랙 음량·팬이 곡을 따라 움직이게) ----
    enum class AutoParam { volume, pan };
    struct AutoPoint { double beat = 0.0; float value = 0.0f; float curve = 0.0f; }; // value 는 0..1 (음량: 페이더 위치, 팬: 0 왼쪽 · 0.5 가운데 · 1 오른쪽), curve = 다음 점까지 휘는 정도 -1..1
    std::vector<AutoPoint> automation (te::AudioTrack&, AutoParam) const;
    /** 점을 넣고 그 번호를 돌려준다. 첫 점을 넣을 때는 지금 값으로 시작한다 (넣자마자 소리가 튀지 않게). */
    int addAutomationPoint (te::AudioTrack&, AutoParam, double beat, float value01, bool startTransaction = true);
    /** 점을 옮기고 새 번호를 돌려준다 (이웃 점을 넘어가지 않는다). */
    int moveAutomationPoint (te::AudioTrack&, AutoParam, int index, double beat, float value01, bool startTransaction);
    void removeAutomationPoint (te::AudioTrack&, AutoParam, int index);
    void clearAutomation (te::AudioTrack&, AutoParam);
    /** 그 박에서의 값 0..1 (점이 없으면 지금 페이더·팬 값). */
    float automationValueAt (te::AudioTrack&, AutoParam, double beat) const;
    /** 값 0..1 을 사람이 읽는 글자로 ("-6.0 dB", "L30"). */
    juce::String automationText (te::AudioTrack&, AutoParam, float value01) const;

    /** 같은 일을 아무 파라미터에나 (악기·이펙트의 손잡이도 곡을 따라 움직이게). */
    struct AutoTarget { juce::String name, plugin; te::AutomatableParameter* param = nullptr; };
    std::vector<AutoTarget> automationTargets (te::AudioTrack&) const;
    te::AutomatableParameter* volumeOrPanParam (te::AudioTrack& t, AutoParam which) const { return autoParam (t, which); }
    std::vector<AutoPoint> automationFor (te::AutomatableParameter*) const;
    int addAutomationPointFor (te::AutomatableParameter*, double beat, float value01, bool startTransaction = true);
    int moveAutomationPointFor (te::AutomatableParameter*, int index, double beat, float value01, bool startTransaction);
    void removeAutomationPointFor (te::AutomatableParameter*, int index);
    void clearAutomationFor (te::AutomatableParameter*);
    /** 붓으로 그리기: from..to 의 점을 지우고 points 로 바꾼다 (되돌리기 한 번은 startTransaction 으로 연다). */
    void writeAutomationRangeFor (te::AutomatableParameter*, double from, double to, const std::vector<AutoPoint>& points, bool startTransaction);
    /** index 점에서 다음 점까지 선을 휜다 (-1..1, 0 = 곧게). */
    void setAutomationCurveFor (te::AutomatableParameter*, int index, float curve, bool startTransaction);
    /** 여러 점을 함께 옮기거나 지운다 (고른 점). 옮긴 뒤의 번호들을 돌려준다. */
    std::vector<int> moveAutomationPointsFor (te::AutomatableParameter*, const std::vector<int>& indices, double deltaBeats, float deltaValue, bool startTransaction);
    void removeAutomationPointsFor (te::AutomatableParameter*, std::vector<int> indices);
    /** 고른 점들 사이를 계단으로 (각 점 바로 앞에 앞 값을 하나 더 놓는다). */
    void makeAutomationSteppedFor (te::AutomatableParameter*, double from, double to);
    float automationValueAtFor (te::AutomatableParameter*, double beat) const;
    juce::String automationTextFor (te::AutomatableParameter*, float value01) const;

    // ---- 오토메이션 실시간 쓰기: 재생 중에 손잡이를 움직이면 그 움직임이 오토메이션으로 남는다 ----
    //   읽기  = 쓰지 않는다 (움직여도 곡선은 그대로)
    //   터치  = 손잡이를 잡고 있는 동안만 쓰고, 놓으면 원래 곡선으로 돌아간다
    //   래치  = 놓아도 그 값으로 계속 쓰다가 재생을 멈추면 끝난다
    enum class AutoWriteMode { read, touch, latch };
    AutoWriteMode automationWriteMode() const { return autoWriteMode_; }
    void setAutomationWriteMode (AutoWriteMode);
    /** 손잡이를 잡았다 / 놓았다. 화면이 끌기 시작과 끝에 짝을 맞춰 부른다 (쓰기 모드가 아니거나 멈춰 있으면 아무 일도 없다). */
    // 순정 악기와 이펙트의 손잡이는 잡았다 놓을 때까지가 되돌리기 한 번이다 (PluginUndo.cpp)
    void beginParamGesture (te::AutomatableParameter*);
    void endParamGesture (te::AutomatableParameter*);
    bool isWritingAutomation (const te::AutomatableParameter*) const;
    bool isWritingAnyAutomation() const { return ! autoWriters_.empty(); }
    /** 쓰고 있는 파라미터들의 지금 값을 지금 위치에 적는다 (타이머가 1초에 30번, 시험에서는 직접 부른다). */
    void automationWriteTick();
    /** 쓰던 것을 모두 마무리한다 (재생이 멈출 때 저절로). */
    void finishAutomationWrites();
    /** 센드 양 파라미터 (센드를 한 번이라도 쓴 트랙에만 있다). */
    te::AutomatableParameter* busSendParam (te::AudioTrack&, Bus) const;
    /** 플러그인 자체 화면(외부 플러그인의 GUI)에서 손잡이를 잡고 놓는 것도 받아 적게 한다. 화면을 띄울 때 부르고 닫을 때 푼다. */
    void watchPluginGestures (te::Plugin&);
    void unwatchPluginGestures (te::Plugin&);

    //==============================================================================
    // 플러그인 (트랙 신호 순서: 악기 → 이펙트들 → 볼륨·팬 → 미터)
    te::Plugin* instrumentOf (te::AudioTrack&) const;
    /** 악기·볼륨·미터를 뺀 이펙트들 (신호 순서대로). */
    juce::Array<te::Plugin*> effectsOf (te::AudioTrack&) const;
    /** 내장 이펙트를 체인 끝(볼륨 앞)에 넣는다. 실패하면 nullptr. */
    te::Plugin* addEffect (te::AudioTrack&, const juce::String& type);
    /** 사이드체인: 다른 트랙의 소리로 이 플러그인(컴프레서 등)을 움직인다. 못 받는 플러그인이면 false. */
    bool canSidechain (te::Plugin&) const;
    te::AudioTrack* sidechainSource (te::Plugin&) const;
    /** nullptr = 끄기. 되돌리기 한 번. 소스 트랙은 뮤트해도 사이드체인으로는 계속 소리를 보낸다. */
    void setSidechainSource (te::Plugin&, te::AudioTrack* source);
    void removePlugin (te::Plugin&);
    /** 이펙트 순서를 앞(-1)이나 뒤(+1)로 옮긴다. */
    void movePlugin (te::Plugin&, int delta);
    void setPluginEnabled (te::Plugin&, bool);

    /** 외부·내장 플러그인의 프로그램(프리셋) 목록. 프로그램이 없으면 비어 있다. */
    juce::StringArray programNames (te::Plugin&) const;
    int currentProgram (te::Plugin&) const;
    void setProgram (te::Plugin&, int index);
    /** 순정 악기 · 이펙트의 소리를 통째로 바꾸는 일(프리셋 파일 · 파형 표 …)을 되돌릴 수 있게 한다: 하기 전과 한 뒤의 상태를 적는다. */
    void changePlugin (te::Plugin&, const char* name, const std::function<void()>& change);
    /** 끌어서 그리는 것처럼 시작과 끝이 떨어져 있을 때. 바뀐 것이 없으면 적지 않는다. */
    void beginPluginChange (te::Plugin&);
    void endPluginChange (te::Plugin&, const char* name);
    /** 화면의 단추 · 고르개가 손잡이를 방금 돌렸다 (잡고 놓는 것이 없는 것). 한 메시지 안에서 돌린 것은 되돌리기 한 번. */
    void knobTurned (te::AutomatableParameter&, float before01);
    /** 손잡이 하나를 지금 되돌리기 단위 안에서 돌린다 (되돌리면 함께 돌아온다). */
    void turnKnob (te::AutomatableParameter&, float value01);

    /** 순정 소리(Pulse Sounds) 트랙이 쓰는 소리 id ("grand", "finger" …). 다른 악기면 빈 글자. (Sounds.cpp) */
    juce::String sound (te::AudioTrack&) const;
    /** 트랙의 악기를 이 순정 소리로 바꾼다 (되돌리기 한 번. 만지던 손잡이까지 돌아온다). */
    bool setSound (te::AudioTrack&, const juce::String& id);
    te::AudioTrack* addSoundTrack (const juce::String& id, const juce::String& name = {});

    /** 드럼 트랙(Pulse Drums)이 쓰는 킷 이름 ("studio", "trap" …). 드럼 트랙이 아니면 빈 글자. */
    juce::String drumKit (te::AudioTrack&) const;
    bool setDrumKit (te::AudioTrack&, const juce::String& kit);
    /** 드러머 스타일 번호에 어울리는 킷 */
    static juce::String drumKitForStyle (int style);
    /** 재생하기 전에, 드럼 트랙의 노트가 쓰는 타악기를 미리 읽어 둔다 (첫 타격부터 나게). */
    void prepareDrumKits();
    /** 패드가 보여 줄 음 16개의 소리를 미리 읽어 둔다. */
    void prepareDrumPads (te::AudioTrack&, int lowestNote);

    //==============================================================================
    // 선택
    te::AudioTrack* selectedTrack() const;
    /** 선택한 클립이 MIDI 클립이면 (피아노롤용). */
    te::MidiClip* selectedClip() const;
    /** 선택한 클립 (MIDI·오디오 무엇이든). */
    te::Clip* selectedAnyClip() const;
    /** 클립을 고르지 않았을 때 편집창이 열어 줄 클립: 고른 트랙에서 재생헤드가 놓인 것, 없으면 가장 가까운 것. */
    te::Clip* clipToOpen() const;
    void select (te::AudioTrack*, te::Clip*);

    //==============================================================================
    // 파일 주고받기 (engine/Interchange.cpp)
    /** MIDI 파일을 가져온다: 노트가 있는 트랙(타입 0이면 채널)마다 새 악기 트랙 + 클립. 비어 있는 프로젝트면 템포도 따른다.
        만든 트랙 수 (0이면 실패). */
    int importMidi (juce::InputStream&, const juce::String& fileName, double atBeat = 0.0);
    /** LMMS 프로젝트 (.mmp · .mmpz): 음표 · 비트 패턴 · 음량 · 팬을 트랙으로 (신스는 Pulse Wave, 샘플 드럼은 Pulse Drums).
        넣은 트랙 수. report 에 결과와 옮기지 못한 것. */
    int importLmms (juce::InputStream&, const juce::String& fileName, juce::String& report);
    /** 보컬로이드 · UTAU · Synthesizer V · MusicXML 에서 읽은 음과 가사 (ScoreFiles.h). 가사가 있으면 노래하는 트랙으로.
        비어 있는 곡이면 템포와 박자표도 따른다. 만든 트랙 수. */
    int importScore (const scorefile::Song&, double atBeat, juce::String& report);
    /** 샘플 목록 · Splice에서 온 .mid 파일: 그 박 자리에 새 MIDI 트랙(들)로. 만든 트랙 수. */
    int importMidiFile (const juce::File&, double atBeat);
    /** 곡 전체(onlyClip이 있으면 그 클립만)를 표준 MIDI 파일(타입 1, 960 tpq)로 쓴다. */
    bool exportMidi (juce::OutputStream&, te::MidiClip* onlyClip = nullptr);

    /** 다른 DAW에서 열 수 있게 내보낸다 (둘 다 zip 하나).
        DAWproject: Bitwig·Studio One·Cubase 14 등이 여는 공개 형식 (트랙·MIDI 노트·오디오 리전·템포·박자·볼륨/팬/뮤트).
        Reaper: .rpp + audio 폴더. 악기 소리는 옮기지 못하므로 트랙 설명(comment)에 악기 이름을 남긴다. */
    bool exportDawProject (juce::OutputStream&);
    bool exportReaperProject (juce::OutputStream&);
    /** 오디오 파일을 프로젝트 오디오 폴더로 복사하고 (MP3·OGG·FLAC은 WAV로 풀어서) 새 오디오 트랙(또는 into)에 넣는다. */
    te::WaveAudioClip* importAudio (juce::InputStream&, const juce::String& fileName, double atBeat = 0.0, te::AudioTrack* into = nullptr);
    /** 미리 풀어 둔 WAV · AIFF(audiofiles::playable)를 프로젝트로 옮겨 넣는다. 베끼지 않으므로 바로 끝난다. */
    te::WaveAudioClip* importAudioFile (const juce::File& ready, const juce::String& name, double atBeat = 0.0, te::AudioTrack* into = nullptr);
    /** DAWproject(Bitwig · Studio One · Cubase …)를 새 프로젝트로 연다: 트랙 · 폴더 · 노트 · 오디오(박자 맞춤까지) · 템포 · 박자표 · 마커 ·
        음량과 팬(오토메이션까지). Vital · Dexed · OB-Xf 는 소리 그대로, 이 기기에 없는 악기는 이름에 어울리는 순정 소리로 바꾼다.
        가져온 트랙 수 (0이면 실패). report 에 결과 한 줄. bundle 은 뒤의 스레드에서 미리 풀어 둔 것 (dawproject::unpack). */
    int importDawProject (const dawproject::Bundle&, const juce::String& name, juce::String& report);
    int importDawProject (const juce::File& archive, juce::String& report);
    juce::String lastImportError() const { return lastImportError_; }
    /** 악기 없이 오디오 클립을 담는 트랙인지. */
    bool isAudioTrack (te::AudioTrack&) const;
    // ---- 여러 트랙 같이 녹음 (오디오): 녹음 대기한 트랙마다 고른 입력을 따로 받는다 ----
    /** 0 = 입력 1+2 (스테레오, 하나뿐이면 그것), 1 = 입력 1만, 2 = 입력 2만 */
    int inputChannelOf (const te::AudioTrack& t) const { return juce::jlimit (0, 2, (int) t.state.getProperty ("pdInput", 0)); }
    void setInputChannel (te::AudioTrack&, int channel);
    bool isRecordArmed (const te::AudioTrack& t) const { return t.state.getProperty ("pdArm", false); }
    void setRecordArmed (te::AudioTrack&, bool);
    /** 녹음 대기한 오디오 트랙 (트랙 순서). 있으면 녹음 단추가 이 트랙들에 한꺼번에 녹음한다. */
    juce::Array<te::AudioTrack*> armedAudioTracks() const;
    juce::File audioFolder() const;
    /** 녹음 · 입력 모니터링에 쓸 장치. 빈 문자열(기본)이면 꽂은 오디오 인터페이스, 없으면 기기가 고르는 마이크. */
    void setAudioInputDevice (const juce::String& name);
    const juce::String& audioInputDevice() const { return inputDevice_; }
    juce::StringArray audioInputDevices();
    /** 연결된 MIDI 건반 · 컨트롤러. 꽂으면 저절로 켜지고, 쓰지 않을 것은 끈다 (이름으로 기억: mutedMidiInputs). */
    bool midiInputEnabled (const juce::MidiDeviceInfo& d) const { return ! mutedMidi_.contains (d.name); }
    void setMidiInputEnabled (const juce::MidiDeviceInfo&, bool);
    const juce::StringArray& mutedMidiInputs() const { return mutedMidi_; }
    void setMutedMidiInputs (const juce::StringArray&);

    /** 샘플 라이브러리 폴더 (프로젝트 폴더 옆 Samples). */
    // 앱 기본 프로젝트 폴더면 앱의 샘플 폴더, 시험처럼 다른 곳에 만든 Session이면 그 옆 (앱 폴더를 건드리지 않게)
    juce::File samplesFolder() const { return folder_ == folders::projects() ? folders::samples() : folder_.getSiblingFile ("Samples"); }
    /** 샘플을 트랙에 넣는다: into가 없으면 고른 오디오 트랙, 그것도 없으면 새 오디오 트랙.
        matchTempo이고 샘플 BPM을 알면 곡 템포에 맞춰 늘이고 줄인다 (음높이는 그대로). semitones 만큼 음을 옮긴다 (길이는 그대로). */
    te::WaveAudioClip* addSample (const juce::File& sample, double atBeat, double sampleBpm, bool matchTempo, te::AudioTrack* into = nullptr, int semitones = 0);

    //==============================================================================
    // 클립 (위치·길이는 전부 박 단위)
    te::MidiClip* createClip (te::AudioTrack&, double startBeat, double lengthBeats);
    void moveClip (te::Clip&, double startBeat, te::AudioTrack* targetTrack);
    void resizeClip (te::Clip&, double lengthBeats);
    te::Clip* duplicateClip (te::Clip&);
    te::MidiClip* duplicateClip (te::MidiClip& c) { return dynamic_cast<te::MidiClip*> (duplicateClip (static_cast<te::Clip&> (c))); }
    void deleteClip (te::Clip&);
    /** 클립을 그 박에서 둘로 나눈다. 뒤쪽 새 클립을 돌려준다. */
    te::Clip* splitClip (te::Clip&, double beat);

    /** 클립 복사: 내용을 앱 안 클립보드에 담는다 (원본을 지워도 붙여넣을 수 있게 상태를 통째로). */
    void copyClips (const std::vector<te::Clip*>&);
    bool hasClipboard() const { return ! clipboard_.empty(); }
    /** 클립보드 클립들을 targetTrack(첫 클립 기준, 나머지는 원래 트랙 간격대로)의 atBeat에 붙인다. 붙인 클립들. */
    std::vector<te::Clip*> pasteClips (te::AudioTrack& targetTrack, double atBeat);
    /** 리전 음소거: 자리와 내용은 그대로, 소리만 안 난다. */
    void setClipMuted (te::Clip&, bool);
    bool isClipMuted (const te::Clip&) const;
    /** 리전 색. 투명이면 트랙 색을 따른다. */
    void setClipColour (te::Clip&, juce::Colour);
    juce::Colour clipColour (const te::Clip&) const;
    /** 리전을 바로 뒤에 times 번 이어 붙인다. 마지막 복사본을 돌려준다. */
    te::Clip* repeatClip (te::Clip&, int times);
    /** 테이크: 루프를 켜고 오디오를 녹음하면 바퀴마다 한 테이크가 된다. 리전은 그중 하나를 들려준다.
        리전을 잘라 조각마다 다른 테이크를 고르면 컴핑이 된다. */
    int clipTakeCount (const te::Clip&) const;
    int clipTake (const te::Clip&) const;
    void setClipTake (te::Clip&, int take);
    /** 같은 녹음(같은 파일 · 테이크 있음) 에서 잘라 낸 조각들 (그 트랙, 시작 순). */
    std::vector<te::AudioClipBase*> takeGroup (te::Clip&);
    /** 쓸어 고르기 (컴핑): fromBeat~toBeat 를 그 테이크로. 조각을 잘라 고르고, 같은 테이크로 이어지는 조각은 다시 하나로. 되돌리기 한 번. */
    void compTake (te::Clip& anyPiece, double fromBeat, double toBeat, int take);
    /** 그 테이크의 그 박 자리가 녹음 파일의 몇 초인지 (테이크 줄 그림에 쓴다). */
    double takeSourceSeconds (const te::Clip& anyPiece, int take, double beat) const;

    /** 트랙 색. */
    void setTrackColour (te::AudioTrack&, juce::Colour);
    /** 고를 수 있는 색 (트랙·리전 공통). */
    static const juce::Array<juce::Colour>& palette();
    /** 트랙 순서를 위(-1)·아래(+1)로 옮긴다. */
    void moveTrack (te::AudioTrack&, int delta);
    /** 클립 이름 바꾸기. */
    void setClipName (te::Clip&, const juce::String&);
    /** 채널 스트립 복사 · 붙여넣기: 악기와 이펙트 체인(설정 그대로)을 다른 트랙으로. 볼륨·팬·센드는 그대로 둔다. */
    void copyChannelStrip (te::AudioTrack&);
    bool hasChannelStripCopy() const { return stripCopy_.from.isNotEmpty(); }
    juce::String channelStripCopySource() const { return stripCopy_.from; }
    bool channelStripCopyHasInstrument() const { return stripCopy_.instrument.isValid(); }
    /** withInstrument = 악기도 바꾼다 (오디오 트랙에는 악기를 넣지 않는다). 그 트랙의 이펙트는 복사한 것으로 바뀐다. 되돌리기 한 번. */
    bool pasteChannelStrip (te::AudioTrack&, bool withInstrument);
    /** 트랙을 바로 아래에 복제한다 (악기·이펙트·설정·클립 전부). */
    te::AudioTrack* duplicateTrack (te::AudioTrack&);

    /** 여러 동작을 되돌리기 한 번으로 묶는다. */
    void batch (const char* name, const std::function<void()>& fn);
    /** 이 동안의 고침은 바로 앞 되돌리기 단계에 합친다 (코드 고르기처럼 여러 번 누르는 것을 한 단계로). */
    struct ScopedSameTransaction
    {
        explicit ScopedSameTransaction (Session& s) : session (s) { ++session.batchDepth_; }
        ~ScopedSameTransaction() { --session.batchDepth_; }
        Session& session;
    };

    /** 여러 트랙 · 리전을 한꺼번에 만드는 동안 '고른 것이 바뀜' 알림을 모았다가 끝에 한 번만 보낸다. */
    struct ScopedNotifyOnce
    {
        explicit ScopedNotifyOnce (Session& s) : session (s) { ++session.notifyHold_; }
        ~ScopedNotifyOnce()
        {
            if (--session.notifyHold_ == 0 && std::exchange (session.notifyPending_, false))
                session.notifySelection();
        }
        Session& session;
        JUCE_DECLARE_NON_COPYABLE (ScopedNotifyOnce)
    };
    double clipStartBeat (const te::Clip&) const;
    double clipLengthBeats (const te::Clip&) const;
    /** 리전 안의 박 0 이 놓이는 편곡 자리 (박). 앞을 잘라 낸 리전(나누기의 뒤쪽 조각 등)은 시작보다 앞이다.
        노트의 편곡 자리 = 이 값 + 노트의 시작 박. */
    double clipContentStart (const te::Clip&) const;
    /** 리전의 앞 가장자리를 옮긴다. 안에 든 것과 끝은 제자리에 남는다: 뒤로 밀면 앞이 가려지고(지워지지 않는다), 앞으로 당기면
        가려진 것이 다시 나오고 그 앞은 비어 있다. 오디오는 파일의 처음까지만 당겨진다. */
    void trimClipStart (te::Clip&, double newStartBeat);
    /** 앞 가장자리를 끌 때 갈 수 있는 자리로 맞춘다 (끝에서 1박 앞까지, 오디오는 파일의 처음까지). */
    double limitClipStart (const te::Clip&, double wantedBeat) const;
    /** 클립들이 끝나는 지점을 마디 단위로 올림한 값. 최소 4마디. */
    double songLengthBeats() const;
    /** 아직 아무것도 적지 않은 곡 (새 프로젝트의 빈 리전만 있다): 파일을 들이면 그 템포와 박자표를 따른다 */
    bool isBlank() const;

    //==============================================================================
    // 트랜스포트
    void togglePlay();
    void stopAndRewind();
    bool isPlaying() const;
    void seek (double beat);
    /** 같은 Wi-Fi 의 다른 앱과 빠르기 · 박자 맞추기 (Ableton Link, LinkSync.h) */
    LinkSync& link() { return *link_; }
    /** 음에 적은 가사를 노래하는 악기에 넘기는 일 (VoiceScore.h) */
    voicescore::Feeder& voiceFeeder() { return *voiceFeeder_; }
    /** 상대가 바꾼 빠르기를 따라간다. newStep 이면 되돌릴 수 있는 한 단계로, 아니면 바로 앞의 같은 단계에 잇는다 */
    void followTempo (double bpm, bool newStep);
    double positionBeats() const;
    void setBpm (double);
    /** 재생 위치에 걸린 빠르기를 (곡 중간에 빠르기가 바뀌는 곡이면 그 구간의 것). 되돌리기 단계는 부르는 쪽이 연다 */
    void setBpmHere (double);
    double bpm() const;

    //==============================================================================
    // 템포 트랙: 곡 중간의 템포 변화. 0번은 곡 처음 템포(지울 수 없다). 리전은 박 자리를 지킨다.
    /** curve: 다음 템포 변화까지 가는 모양. 1 = 바로 바뀜 (계단), 0 = 서서히 (곧게), 그 사이·음수 = 휘게. */
    struct TempoPoint { double beat = 0.0; double bpm = 120.0; float curve = 1.0f; };
    std::vector<TempoPoint> tempoPoints() const;
    /** 그 박(마디 선에 맞춘다)에 템포 변화를 넣는다. 이미 있으면 값을 바꾼다. 들어간 자리의 번호. */
    int addTempoPoint (double beat, double bpm);
    void setTempoPoint (int index, double beat, double bpm);
    /** 그 템포에서 다음 템포까지 서서히 바뀌게 (true) 또는 다음 자리에서 바로 바뀌게 (false). 리전은 박 자리를 지킨다. */
    void setTempoRamp (int index, bool ramp);
    void removeTempoPoint (int index);
    double bpmAt (double beat) const;

    // 조: 0 = C … 11 = B, minor 면 단조. 표시와 코드·스케일 도우미가 쓴다.
    void setKey (int root, bool minor);
    int keyRoot() const;
    bool keyIsMinor() const;
    juce::String keyName() const;
    bool loopEnabled() const;
    void setLoopEnabled (bool);
    void setLoopRange (double startBeat, double endBeat);
    double loopStartBeat() const;
    double loopEndBeat() const;
    bool metronomeEnabled() const;
    void setMetronomeEnabled (bool);
    /** 지금 메트로놈이 울리는 상태인지: 켜져 있거나, 카운트인·펀치 프리롤이라 잠깐 울리게 했거나. */
    bool metronomeSounding() const;

    //==============================================================================
    // 박자표: 곡 처음의 박자표 + 마디 선에서 바뀌는 박자 변화들. 박(beat)은 언제나 4분음표 하나다
    // (6/8 의 한 마디는 3박, 7/8 은 3.5박). 템포는 4분음표가 1분에 몇 번인지다.
    /** 박자 변화 목록 (마디 순서). 0번은 곡 처음의 박자표로, 지울 수 없다. */
    struct TimeSigChange { int bar = 0; double beat = 0.0; int numerator = 4, denominator = 4; };
    std::vector<TimeSigChange> timeSignatures() const;
    /** 곡의 마디 지도 (마디 ↔ 박). 화면은 그릴 때 한 번 받아 여러 번 묻는다. */
    BarMap barMap() const;
    /** 그 박이 든 마디부터 박자를 바꾼다 (이미 그 마디에 있으면 값을 바꾼다). 들어간 자리의 번호. 되돌리기 한 번.
        리전과 노트는 박 자리를 지키므로, 그 뒤 마디 선이 리전을 가로지르게 될 수 있다. */
    int addTimeSignature (double atBeat, int numerator, int denominator);
    void setTimeSignatureAt (int index, int numerator, int denominator);
    /** 박자 변화를 다른 마디로 옮긴다 (0번과 이미 다른 변화가 있는 마디는 안 된다). 옮긴 뒤의 번호. */
    int moveTimeSignature (int index, int bar);
    void removeTimeSignature (int index);
    /** 재생 위치에서의 박자표. */
    int timeSigNumerator() const;
    int timeSigDenominator() const;
    /** 재생 위치에 걸려 있는 박자표를 바꾼다 (새 변화를 만들지는 않는다. 되돌리기 한 번). 분모는 2·4·8·16. */
    void setTimeSignature (int numerator, int denominator);
    /** 한 마디의 길이 (4분음표 박 단위): 4/4 → 4, 3/4 → 3, 6/8 → 3, 7/8 → 3.5. 자리를 주지 않으면 재생 위치에서. */
    double beatsPerBar() const { return beatsPerBarAt (positionBeats()); }
    double beatsPerBarAt (double beat) const { return barMap().perBarAt (beat); }
    /** 박자표의 한 칸 (4분음표 박 단위): 4/4 → 1, 6/8 → 0.5. */
    double beatUnit() const { return beatUnitAt (positionBeats()); }
    double beatUnitAt (double beat) const { return barMap().unitAt (beat); }
    /** 박 위치를 마디 경계로 내림/올림 (박자 변화를 따라간다). */
    double floorToBar (double beat) const { return barMap().floorToBar (beat); }
    double ceilToBar (double beat) const { return barMap().ceilToBar (beat); }
    /** 그 박이 든 마디 번호 (0부터). */
    int barIndexAt (double beat) const { return barMap().barAt (beat); }
    double barStartBeat (int bar) const { return barMap().barStart (bar); }
    /** LCD 표기 "마디.박.분할" (1부터). */
    juce::String positionText (double beat) const { return barMap().positionText (beat); }
    /** 시험용: 메트로놈에 지금 박자 지도를 바로 넘긴다 (평소에는 바뀔 때마다 저절로). */
    void syncMetronomeForTest() { syncMetronome(); }

    //==============================================================================
    // MIDI 배우기: 하드웨어 컨트롤러의 손잡이·페이더(CC)를 화면의 조절기에 잇는다.
    // 프로젝트에 저장되고, 잇고 지우는 것은 되돌릴 수 있다. 같은 CC 는 한 조절기에만 이어진다.
    struct MidiMapping { int channel = 1, controller = 0; te::EditItemID plugin; juce::String param, name; };
    std::vector<MidiMapping> midiMappings() const;
    /** 배우기를 켜고 끈다. 켜 둔 동안: 화면의 조절기를 움직인 다음 컨트롤러를 움직이면 둘이 이어진다 (여러 개 차례로). */
    void setMidiLearn (bool);
    bool midiLearnActive() const { return midiLearn_; }
    /** 배우는 중 마지막으로 움직인 화면의 조절기 이름 (없으면 빈 글). */
    juce::String midiLearnTargetName() const;
    void removeMidiMapping (int index);
    void clearMidiMappings();
    /** 들어온 MIDI 를 처리한다 (CC 만): 배우는 중이면 잇고, 아니면 이어진 조절기를 움직인다. 메시지 스레드에서. 처리했으면 true. */
    bool handleControllerMessage (const juce::MidiMessage&);
    /** 배우기에서 하나가 이어졌을 때 (화면이 알린다). */
    std::function<void (const juce::String&)> onMidiLearnt;
    /** 조절기 이름 (트랙 · 파라미터). */
    juce::String parameterDisplayName (te::AutomatableParameter&) const;

    //==============================================================================
    // 코드 트랙: 곡 위에 놓는 코드 진행. 코드는 다음 코드까지 (마지막은 그 마디 끝까지) 이어진다.
    // 프로젝트 안에 박 자리로 적어 둔다 (템포를 바꿔도 마디를 따라간다). 고치는 것은 모두 되돌릴 수 있다.
    struct ChordEvent { double beat = 0.0; chords::Chord chord; };
    /** 박 순서의 코드 목록. */
    std::vector<ChordEvent> chordEvents() const;
    /** Play Panel 코드 띠의 코드 묶음 (띠마다 코드 이름, | 로 잇는다. 빈칸 = 조 화음). 프로젝트에 저장된다. */
    juce::String chordStripChords() const { return edit_ != nullptr ? edit_->state.getProperty ("pdChordStrips").toString() : juce::String(); }
    void setChordStripChords (const juce::String& text)
    {
        if (edit_ == nullptr)
            return;
        if (text.isEmpty())
            edit_->state.removeProperty ("pdChordStrips", nullptr);
        else
            edit_->state.setProperty ("pdChordStrips", text, nullptr);
        edit_->markAsChanged();
    }
    /** 그 박에 울리는 코드의 번호 (-1 = 없음). */
    int chordIndexAt (double beat) const;
    /** index 번째 코드가 끝나는 박 (다음 코드, 마지막은 그 코드가 든 마디의 끝). */
    double chordEndBeat (int index) const;
    /** 이미 읽어 둔 목록(chordEvents)으로: 여러 코드의 끝을 잇달아 물을 때 목록을 매번 다시 읽지 않게. */
    double chordEndBeat (const std::vector<ChordEvent>&, int index) const;
    /** 그 박에 코드를 놓는다 (같은 자리에 있으면 바꾼다). 들어간 자리의 번호. */
    int setChord (double beat, const chords::Chord&);
    /** 코드를 다른 박으로 옮긴다 (그 자리의 다른 코드는 덮는다). 옮긴 뒤의 번호. */
    int moveChord (int index, double toBeat);
    void removeChord (int index);
    /** [from, to) 의 코드를 지운다. 지운 개수. */
    int clearChords (double from, double to);
    /** 코드들을 그 박이 든 마디부터 마디마다 하나씩 놓는다 (그 마디들에 있던 코드는 바꾼다). 되돌리기 한 번. 놓은 수. */
    int addChordsPerBar (double startBeat, const std::vector<chords::Chord>&);
    /** 코드 트랙을 화면에 보이는지 (프로젝트마다). 코드를 넣으면 저절로 보인다. */
    bool chordTrackShown() const;
    void setChordTrackShown (bool);
    /** 코드 이름을 내림표로 쓸지 (프로젝트 조를 따라). */
    bool chordsUseFlats() const;
    juce::String chordName (const chords::Chord& c) const { return chords::name (c, chordsUseFlats()); }

    /** Chord Finder: 리전(MIDI 는 노트, 오디오는 소리)을 듣고 코드를 찾아 코드 트랙에 적는다 (리전 구간의 코드는 바꾼다).
        unitBeats: 찾는 간격 (0 = 반 마디마다 보고 같으면 합친다). 찾은 코드 수. 되돌리기 한 번. */
    int detectChords (te::Clip&, double unitBeats = 0.0);
    /** 소리 데이터(모노)에서 음높이 무게와 가장 낮은 음을 잰다 (Chord Finder 의 오디오 쪽, 시험에서도 쓴다). */
    static std::pair<std::array<double, 12>, int> chromaOf (const float* samples, int numSamples, double sampleRate);

    // ---- Pulse Band (가상 연주자: Band Drums · Band Bass · Band Keys): 스타일 · 복잡도 · 세기를 고르면 그에 맞게 연주하는 리전.
    // 베이스·건반은 코드 트랙을 따른다 (코드가 없으면 프로젝트 조의 으뜸 화음). 설정은 리전에 남아, 바꾸면 다시 연주한다.
    enum class PlayerKind { drums = 0, bass = 1, keys = 2 };
    struct PlayerSettings
    {
        PlayerKind kind = PlayerKind::drums;
        int style = 0;            // 종류마다 스타일 이름은 playerStyles()
        float complexity = 0.5f;  // 단순 ↔ 복잡 (음 수, 당김음, 경과음)
        float intensity = 0.5f;   // 부드럽게 ↔ 세게 (세기, 심벌, 음역)
        float swing = 0.0f;       // 0 곧게 … 1 셔플
        bool fills = true;        // 드럼: 4마디마다 필인
        int seed = 1;             // 같은 설정이면 같은 연주 ("다르게 연주" 는 seed 를 바꾼다)
        bool halfTime = false;    // 드럼: 하프타임 (반 빠르기 느낌, 스네어가 3박에)
        bool simpleKit = false;   // 드럼: 킥 · 스네어 · 하이햇만 (심벌 · 탐 · 퍼커션 빼기)
        int octave = 0;           // 베이스 · 건반: 음역 (-1 낮게 · 0 · +1 높게)
        bool operator== (const PlayerSettings& o) const
        {
            return kind == o.kind && style == o.style && std::abs (complexity - o.complexity) < 1.0e-4f && std::abs (intensity - o.intensity) < 1.0e-4f
                   && std::abs (swing - o.swing) < 1.0e-4f && fills == o.fills && seed == o.seed && halfTime == o.halfTime && simpleKit == o.simpleKit
                   && octave == o.octave;
        }
    };
    static juce::StringArray playerStyles (PlayerKind);
    /** 새 플레이어 리전 (사이클이 켜져 있으면 사이클 구간, 아니면 코드 전체, 코드도 없으면 8마디). */
    te::MidiClip* createSessionPlayer (te::AudioTrack&, const PlayerSettings&);
    bool isSessionPlayer (const te::Clip&) const;
    std::optional<PlayerSettings> playerSettings (const te::Clip&) const;
    /** 설정을 바꾸고 리전을 다시 연주한다 (되돌리기 한 번). */
    void setPlayerSettings (te::MidiClip&, const PlayerSettings&);
    /** 리전 길이나 코드가 바뀐 뒤 같은 설정으로 다시 연주한다. */
    void regeneratePlayer (te::MidiClip&);
    /** 연주자가 친 리전을 평범한 리전으로: 음은 그대로 두고 설정만 잊는다 (손으로 고친 음이 다시 연주하면서 사라지지 않게). */
    void forgetPlayer (te::MidiClip&);

    /** 코드 트랙으로 리전을 만드는 방식 (Pulse Band 처럼 단순하게). */
    enum class ChordStyle { pad, rhythm, arpeggio, bass, bassFifth };
    /** 코드 트랙을 따라 연주하는 MIDI 리전을 그 트랙에 만든다 (사이클이 켜져 있으면 사이클 구간, 아니면 코드 전체). */
    te::MidiClip* createClipFromChords (te::AudioTrack&, ChordStyle);

    //==============================================================================
    // 메트로놈·카운트인 (기기 설정. 앱이 시작할 때 설정 파일 값으로 맞춘다)
    float metronomeVolume() const;
    void setMetronomeVolume (float gain01);
    bool metronomeAccent() const;
    void setMetronomeAccent (bool);
    bool metronomeRecordingOnly() const;
    void setMetronomeRecordingOnly (bool);
    /** 녹음 전에 세는 마디 수 (0·1·2). 재생 중이 아닐 때 녹음을 누르면 그만큼 앞에서 시작하고 그 동안은 녹음하지 않는다. */
    int countInBars() const { return countInBars_; }
    void setCountInBars (int bars) { countInBars_ = juce::jlimit (0, 2, bars); }
    /** 카운트인 중인지 (녹음은 눌렀지만 아직 세는 중). */
    bool isCountingIn() const;

    double beatsToSeconds (double beat) const { return edit_->tempoSequence.toTime (te::BeatPosition::fromBeats (beat)).inSeconds(); }
    double secondsToBeats (double s) const { return edit_->tempoSequence.toBeats (te::TimePosition::fromSeconds (s)).inBeats(); }

    //==============================================================================
    // MIDI 녹음: 화면 건반과 외부 MIDI 건반으로 친 것을 선택한 트랙에 새 클립으로 남긴다.
    // 루프가 켜져 있으면 돌 때마다 같은 구간에 겹쳐 쌓는다 (오버더브). 녹음 한 번 = 되돌리기 한 번.
    struct RecordedNote
    {
        double startBeat = 0, lengthBeats = 0;
        int pitch = 60, velocity = 100;
    };

    bool isRecording() const { return recording_; }
    /** 녹음 단추를 눌렀고 마이크를 여는 중 (안드로이드는 0.5초 넘게 걸릴 수 있어 뒤에서 연다). 화면은 녹음 중처럼 보인다. */
    bool isPreparingRecording() const { return inputOpening_; }

    //==========================================================================
    // 트랙 얼리기 (프리즈): 트랙을 오디오 파일로 미리 렌더해 두고 악기·이펙트를 돌리지 않는다.
    // 얼린 파일은 프로젝트마다 프로젝트 폴더의 .freeze/<프로젝트 ID>/ 에 남아 다시 열어도 그대로다.
    juce::Result setTrackFrozen (te::AudioTrack&, bool frozen, bool automatic = false);

    // 뒤에서 얼리기: 트랙만 담은 복사본 프로젝트를 다른 스레드에서 렌더하고, 다 되면 다시 렌더하지 않고 그 파일을 끼운다.
    // 그동안 재생·편집은 그대로 된다 (얼리는 동안 소리가 멈추거나 화면이 막히지 않는다).
    /** 얼리기를 시작한다. 이미 얼었거나 얼리는 중이면 그대로 ok. */
    juce::Result startFreeze (te::AudioTrack&, bool automatic = false, int attempt = 0);
    bool isFreezing (te::AudioTrack&) const;
    /** 얼리는 진행률 (0..1). 얼리는 중이 아니면 -1. */
    float freezeProgress (te::AudioTrack&) const;
    void cancelFreeze (te::AudioTrack&);
    bool anyFreezing() const { return ! freezeJobs_.empty(); }
    /** 뒤에서 얼리기가 끝났을 때 (성공·실패·취소 후 다시 시작 등 알림용). */
    std::function<void (te::AudioTrack&, bool ok, const juce::String& message)> onFreezeFinished;
    /** 얼릴 수 없는 트랙이면 그 까닭 (얼릴 수 있으면 빈 글). */
    juce::String whyNotFreeze (te::AudioTrack&) const;
    /** 끝난 얼리기를 마무리한다 (타이머가 1초마다 부른다, 시험에서도 부른다). 마무리한 수. */
    int pollFreezeJobs();
    bool isTrackFrozen (te::AudioTrack&) const;
    /** 자동 프리즈로 얼린 트랙 (고르면 저절로 녹는다). 손으로 얼린 트랙은 손으로 녹인다. */
    bool isAutoFrozen (te::AudioTrack&) const;
    /** 재생 중 잰 트랙의 CPU 몫 (0..1, 오디오 블록 시간 대비). 잰 적 없으면 0. */
    double measuredTrackCpu (te::AudioTrack&) const;
    juce::File freezeFolder() const;

    struct AutoFreezeRules
    {
        double idleSeconds = 30.0;      // 화면을 안 만진 시간
        double stoppedSeconds = 20.0;   // 재생을 멈춘 뒤
        double unchangedSeconds = 60.0; // 프로젝트를 고치지 않은 시간
        double minCpu = 0.05;           // 블록 시간의 5% 넘게 쓰는 트랙만
        double maxRenderSeconds = 90.0; // 렌더에 이보다 오래 걸릴 것 같으면 건너뛴다 (뒤에서 하므로 넉넉히)
    };
    /** 시스템이 여유 있을 때 무거운 트랙 하나를 얼린다. 1초마다 부른다. 얼렸으면 그 트랙. */
    te::AudioTrack* autoFreezeTick (double userIdleSeconds, const AutoFreezeRules&);
    te::AudioTrack* autoFreezeTick (double userIdleSeconds) { return autoFreezeTick (userIdleSeconds, AutoFreezeRules()); }
    void setAutoFreezeEnabled (bool on) { autoFreeze_ = on; }
    bool autoFreezeEnabled() const { return autoFreeze_; }
    /** 시험용: 잰 CPU 값을 직접 넣고, 멈춘·고친 시각을 오래전으로 돌린다. */
    void setMeasuredTrackCpuForTesting (te::AudioTrack&, double cpu);
    void ageTimersForTesting (double seconds);
    /** 선택한 트랙에 녹음을 시작한다. 재생 중이 아니면 재생도 시작한다. 트랙이 없으면 false. */
    bool startRecording();
    /** 녹음을 멈추고 친 노트를 클립으로 만든다 (재생은 그대로). 만든 클립, 친 게 없으면 nullptr. */
    te::MidiClip* stopRecording();
    void toggleRecording() { if (recording_) stopRecording(); else startRecording(); }

    // ---- 오디오 녹음 (고른 트랙이 오디오 트랙일 때 녹음 버튼이 이쪽으로 온다) ----
    /** 마이크·오디오 인터페이스 입력을 그 트랙에 녹음하기 시작한다. 권한이 없으면 먼저 묻고(허용하면 이어서 시작),
        장치를 못 열면 false + lastRecordError(). */
    bool startAudioRecording (te::AudioTrack&);
    /** 녹음을 끝내고 받은 소리를 리전으로 놓는다 (너무 짧으면 nullptr). */
    te::WaveAudioClip* stopAudioRecording();
    bool isRecordingAudio() const { return recAudio_; }
    /** 녹음 중 입력 크기 0..1 */
    float recordInputLevel();
    juce::String lastRecordError() const { return lastRecordError_; }
    // ---- 입력 모니터링: 오디오 트랙에 들어오는 소리를 그 트랙의 이펙트(앰프·리버브…)를 거쳐 바로 듣는다 ----
    /** 그 트랙에 입력을 물린다 (nullptr 이면 끈다). 한 번에 한 트랙. 권한이 없으면 먼저 묻고(허용하면 이어서 켠다),
        장치를 못 열면 false + lastRecordError(). 켜고 끄는 것은 되돌릴 수 있다. */
    bool setInputMonitor (te::AudioTrack*);
    te::AudioTrack* inputMonitorTrack() const;
    bool isInputMonitoring (te::AudioTrack& t) const { return inputMonitorTrack() == &t; }
    /** 모니터 중 입력 크기 0..1 */
    float inputMonitorLevel();
    /** 되돌리기 등으로 모니터가 사라졌으면 입력 장치도 닫는다 (타이머가 1초마다, 시험에서는 직접). */
    void pollInputMonitor();

    // ---- 펀치 녹음: 사이클 구간에서만 녹음한다. 그 앞(카운트인 마디 수, 없으면 한 마디)부터 재생하고, 구간 끝에서 녹음이 저절로 끝난다 ----
    bool punchEnabled() const { return punch_; }
    void setPunchEnabled (bool on) { punch_ = on; }
    /** 지금 녹음이 펀치 녹음인지. */
    bool isPunchRecording() const { return recording_ && recPunch_; }

    /** 시험용: 실제 입력 장치를 열지 않고, 이 함수로 입력을 흘려 넣는다. */
    void setRecordTestInput (bool on, int channels = 1) { recordTestInput_ = on; recordTestChannels_ = juce::jlimit (1, 2, channels); }
    void feedRecordTestInput (const juce::AudioBuffer<float>&);
    te::AudioTrack* recordingTrack() const;
    double recordingStartBeat() const { return recStartBeat_; }
    /** 지금까지 친 노트 (아직 누르고 있는 건 지금 위치까지). 녹음 중 화면 표시용. */
    std::vector<RecordedNote> recordedSoFar() const;
    /** 녹음 중인 지금 위치(박, 루프 안으로 접은 값). */
    double recordingNowBeat() const;
    /** 시험용: 시간(ms, Time::getMillisecondCounterHiRes 기준)을 직접 주고 이벤트를 넣는다. */
    void recordEventAt (double timeMs, int pitch, int velocity, bool noteOn);

    //==============================================================================
    // 미리듣기 (선택된 트랙으로 보낸다)
    // ---- 표현 덧입히기: 재생하며 손가락 슬라이더로 고른 트랙 MIDI 리전의 CC 를 다시 쓴다 ----
    /** 시작 (멈춰 있으면 재생을 건다). controllerType = CC 번호 또는 te::MidiControllerEvent::pitchWheelType.
        고른 트랙이 악기 트랙이 아니면 false. */
    bool beginExpressionWrite (int controllerType, float startValue);
    /** 지금 값 (0..1): 악기에 바로 보내고 기록한다. */
    void expressionValue (float value01);
    /** 시험용: 그 박 위치의 값으로 기록한다. */
    void expressionValueAt (double beat, float value01);
    /** 끝: 지나간 구간의 그 CC 를 기록한 값으로 바꾼다 (되돌리기 한 번). 쓴 이벤트 수. 재생은 시작할 때 건 것이면 멈춘다. */
    int endExpressionWrite (double endBeat = -1.0);
    bool isWritingExpression() const;

    /** MIDI 를 이미 있는 리전 위에 녹음할 때: true = 그 리전에 합친다 (병합 녹음), false = 새 리전(테이크). */
    void setMidiMergeRecording (bool m) { midiMerge_ = m; }
    bool midiMergeRecording() const { return midiMerge_; }

    /** 손가락 연주의 컨트롤러 (Play Panel 피치벤드 · 모드휠 · 서스테인): 고른 트랙에 바로 보내고, 녹음 중이면 함께 기록한다.
        type = CC 번호 (값 0..127) 또는 te::MidiControllerEvent::pitchWheelType (값 0..16383). */
    void previewController (int type, int value);
    struct RecordedController { double beat; int type, value; };
    std::vector<RecordedController> recordedControllersSoFar() const;

    // ---- 방금 연주 넣기 (녹음 안 하고 친 것을 나중에 리전으로) ----
    /** 지난 연주 하나 (ms = 밀리초 시계, beat = 재생 중이었으면 그 노래 위치, 아니면 -1). controller < 0 이면 노트. */
    struct FlashEvent { double ms = 0.0, beat = -1.0; int pitch = 0, value = 0; bool on = false; int controller = -1; };
    void flashbackNote (int pitch, int velocity, bool on, double ms = -1.0);
    void flashbackController (int type, int value, double ms = -1.0);
    /** 넣을 수 있는 연주가 있으면 노트 수. */
    int flashbackNoteCount() const;
    /** 마지막 연주 덩어리(4초 넘게 쉬기 전까지, 재생 중이었으면 마지막 사이클 한 바퀴)를 고른 악기 트랙에 새 리전으로 넣는다.
        멈춰 있을 때 친 것은 재생 위치부터 지금 빠르기로. 되돌리기 한 번. */
    te::MidiClip* captureFlashback();
    void clearFlashback() { flashback_.clear(); }

    void previewNoteOn (int pitch, int velocity = 100);
    void previewNoteOff (int pitch);
    void allPreviewNotesOff();

    /** 버퍼 + 장치가 보고한 출력 지연(ms). 실제 체감 지연은 기기마다 더 클 수 있다. */
    double outputLatencyMs() const;

    /** 트랙(또는 nullptr이면 마스터)의 최근 피크 레벨(dB). 미터 표시용, 메시지 스레드에서만. */
    float takePeakDb (te::AudioTrack*);

private:
    void timerCallback() override;
    // 순정 소리 (Sounds.cpp): 소리를 바꾼 것도 되돌리기에 남긴다
    bool changeSound (te::Plugin&, const juce::String& id);
    void startSound (te::AudioTrack&, const juce::String& id);
    std::map<te::EditItemID, juce::String> soundMarks() const;
    /** 재생 그래프를 만들 때만 읽는 값들(리전 · 트랙의 재생 설정)의 꼬리표: 되돌려서 바뀌었으면 그래프를 다시 만들어야 들린다 */
    juce::int64 playParamsMark() const;
    void restoreSounds (const std::map<te::EditItemID, juce::String>& before);
    void installEdit (std::unique_ptr<te::Edit>, const juce::File&);
    void configureNewEdit();
    void seedDemo();
    /** 신스 데모: 파헬벨 캐논 (1680년대, 퍼블릭 도메인) 진행을 Pulse Wave 로 편곡한 16마디. */
    void seedCanonDemo();
    void routeMidiInputsToSelectedTrack();
    juce::File uniqueProjectFile (const juce::String& baseName) const;
    te::WaveAudioClip* placeAudioFile (const juce::File& target, const juce::String& name, double atBeat, te::AudioTrack* into);
    te::WaveAudioClip* placeWarped (te::AudioTrack&, const dawproject::AudioPart&, const juce::File&);
    void restoreSynth (te::AudioTrack&, const juce::File& preset);
    /** 조금 뒤에 한다. 그 사이 세션이 지워졌으면 하지 않는다 (예약한 일이 지워진 세션을 만지면 앱이 죽는다). */
    void callLater (int ms, std::function<void()> fn);
    void notifySelection();
    int notifyHold_ = 0;
    bool notifyPending_ = false;
    void newTransaction (const char* name);
    struct BeatKeeper; // 되돌리기 · 다시 하기로 빠르기가 바뀌어도 루프와 재생 위치는 제 박에 (Session.cpp)
    /** 카운트인·펀치 프리롤 동안 사이클을 잠깐 꺼 둔다 (구간 앞에서 재생을 시작할 수 있게). 끝나면 저절로 다시 켠다. */
    void suspendLoopForPreroll (double prerollMs);
    void resumeSuspendedLoop();
    bool loopSuspended_ = false;
    int loopResumeGeneration_ = 0;
    /** 카운트인·펀치 프리롤의 길이 (박): 녹음 자리에서 그 마디 수만큼 앞. */
    double prerollBeats (double atBeat, int bars) const;
    void migrateTimeSignature();
    void ensureClickTrack();
    void syncMetronome();
    te::ClipSlot* cellSlot (te::AudioTrack&, int scene, bool create);
    std::optional<te::MonotonicBeat> nextLaunchBeat() const;
    void stopOtherCells (te::AudioTrack&, te::Clip* keep, std::optional<te::MonotonicBeat> at);
    void pollLiveLoops();
    double launchBars_ = 1.0;
    // 공연 녹음: 트랙마다 (박, 그때 튼 칸의 상태 · 빈 트리 = 멈춤)
    std::vector<PerfEvent> perfEvents_;
    bool perfRecording_ = false;
    double songBeatFor (std::optional<te::MonotonicBeat> at) const;
    juce::Array<te::EditItemID> pendingReturn_;
    struct CellRecord { te::EditItemID track; int scene = -1; double start = 0.0, end = 0.0; bool active = false; } cellRecord_;
    void finishCellRecording();
    struct LiveLoopTimer : juce::Timer
    {
        std::function<void()> tick;
        void timerCallback() override { if (tick) tick(); }
    } liveLoopTimer_;
    /** 트랙을 preceding 바로 다음 자리로 (nullptr 이면 맨 위로). */
    void moveTrackAfter (te::Track& track, te::Track* preceding);
    void tidyStackOrder (te::AudioTrack& stack);
    void adoptCopiedTrack (te::AudioTrack& copy, te::AudioTrack* stack);
    te::AudioTrack* duplicateStack (te::AudioTrack& stack);
    te::AutomatableParameter* autoParam (te::AudioTrack&, AutoParam) const;
    te::AuxSendPlugin* busSendPlugin (te::AudioTrack&, Bus) const;
    // 손잡이 되돌리기 (PluginUndo.cpp)
    struct HeldKnob { te::EditItemID plugin; juce::String id; float before = 0.0f; int hands = 0; juce::uint32 since = 0; };
    struct TurnedKnob { te::EditItemID plugin; juce::String id; float before = 0.0f, after = 0.0f; };
    std::vector<HeldKnob> heldKnobs_;     // 지금 잡고 있는 것
    std::vector<TurnedKnob> turnedKnobs_; // 막 놓은 것 (한꺼번에 놓은 것을 모은다)
    struct PluginMoment;
    struct SoundChange;
    std::shared_ptr<PluginMoment> pluginBefore_; // 바꾸는 중인 플러그인의 앞선 소리 (shared_ptr: 모양은 PluginUndo.cpp 안에만 있다)
    te::EditItemID freshPlugin_;                 // 이번 메시지에서 만든 플러그인: 이어서 고르는 소리(킷 · 프리셋)는 만든 것과 되돌리기 한 번이다
    void noteFreshPlugin (const te::Plugin&);
    bool knobsCanBeUndone (te::Plugin*) const;
    void holdKnob (te::AutomatableParameter&);
    void releaseKnob (te::AutomatableParameter&, bool written);
    void recordTurnedKnobs();
    /** 이 트랙의 소리가 그 버스로 가는지 (크기를 0 으로 되돌린 센드는 남아 있어도 아니다). */
    bool sendsTo (te::AudioTrack&, Bus) const;
    /** 들리는 트랙이 하나라도 보내는 버스만. */
    std::vector<std::pair<Bus, te::AudioTrack*>> usedBuses() const;
    /** 몇 트랙만 골라 렌더할 때 (r.tracksToDo = 들려야 할 트랙): 그 소리를 움직이는 다른 트랙들 — 이펙트가 듣는 트랙(사이드체인),
        버스로 보내는 트랙 — 도 그래프에 넣되 그 소리는 파일에 담지 않는다. */
    void addUnheardSources (te::Renderer::Parameters& r) const;
    /** 얼림 지점: 이 자리 앞의 플러그인까지만 소리로 굳힌다. 볼륨 앞이고, 다른 트랙을 듣는 이펙트가 있으면 그 앞이다
        (굳혀 버리면 그 트랙을 고쳐도 따라오지 못한다). 굳힐 것이 없으면 -1. */
    int freezeIndex (te::AudioTrack&) const;
    te::AudioTrack* ensureBus (Bus);
    void removeInstruments (te::AudioTrack&);
    te::Plugin::Ptr createExternal (const juce::PluginDescription&);
    juce::String lastPluginError_, lastImportError_;
    struct StemJob;
    std::shared_ptr<StemJob> stemJob_;
    std::vector<te::EditItemID> lastStemTracks_;
    bool inputOpening_ = false;
    int inputOpenGeneration_ = 0;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>> (true); // shared_ptr: StemJob 은 Stems.cpp 안에만 있다
    std::shared_ptr<StemJob> makeStemJob (te::AudioClipBase&, std::array<bool, 4> wanted);
    std::vector<te::AudioTrack*> finishStemJob (StemJob&);
    void pollStemJob();
    struct ClipboardItem { juce::ValueTree state; double relStart = 0; int trackOffset = 0; };
    std::vector<ClipboardItem> clipboard_;
    int batchDepth_ = 0;

    // MIDI 배우기
    bool midiLearn_ = false;
    ParamRef learnTarget_;
    struct LearnWatcher;
    std::unique_ptr<LearnWatcher> learnWatcher_;
    std::deque<FlashEvent> flashback_;
    struct StripCopy { juce::String from; juce::ValueTree instrument; std::vector<juce::ValueTree> effects; } stripCopy_;
    struct MidiTap;
    std::unique_ptr<MidiTap> midiTap_;
    /** 모든 MIDI 입력 장치에 CC 엿듣기를 붙인다 (장치가 바뀔 때마다). */
    void attachMidiTap();
    void detachMidiTap();
    /** (채널·CC) → 조절기. 매핑이나 되돌리기가 바뀌면 다시 만든다. */
    std::map<std::pair<int, int>, std::vector<ParamRef>> mappingCache_;
    bool mappingCacheDirty_ = true;
    std::map<juce::String, std::vector<double>> transientCache_;
    std::map<juce::String, std::vector<pitch::Note>> pitchCache_;
    te::EditItemID lastRegionParamsClip_, lastTrackParamsTrack_;
    double lastRegionParamsMs_ = 0.0, lastTrackParamsMs_ = 0.0;
    struct ExpressionPoint { double beat = 0.0; float value = 0.0f; };
    struct ExpressionState
    {
        bool active = false, startedPlayback = false, wrapped = false;
        int type = 11;
        te::EditItemID trackId;
        double startBeat = 0.0, lastBeat = 0.0;
        float value = 0.0f;
        std::vector<ExpressionPoint> points;
    } expression_;
    void sendExpressionLive (float value01);
    int lastControllerKey_ = -1;
    double lastControllerMs_ = 0.0;
    void rebuildMappingCache();

    static std::unique_ptr<te::UIBehaviour> makeUIBehaviour();
    static std::unique_ptr<te::EngineBehaviour> makeEngineBehaviour();
    te::Engine engine_ { "PocketDAW", makeUIBehaviour(), makeEngineBehaviour() };
    std::unique_ptr<te::Edit> edit_;
    juce::File folder_, file_;
    te::EditItemID selectedTrackId_, selectedClipId_;
    te::MPESourceID previewSource_ = te::createUniqueMPESourceID();
    juce::Array<int> heldPreviewNotes_;
    juce::ListenerList<Listener> listeners_;
    std::unique_ptr<LinkSync> link_;
    std::unique_ptr<articulations::Sync> articulationSync_; // 노트 주법 → 숨은 폴리 애프터터치 (Articulations.h)
    std::unique_ptr<voicescore::Feeder> voiceFeeder_;       // 음에 적은 가사 → 노래하는 악기 (VoiceScore.h)
    int lastMidiDeviceCount_ = -1;

    // 녹음
    struct RecEvent { double timeMs; int pitch, velocity; bool on; int controller = -1; }; // controller >= 0: CC 번호(또는 피치 휠), pitch = 값
    struct MidiRecordListener : juce::MidiKeyboardState::Listener
    {
        explicit MidiRecordListener (Session& s) : session (s) {}
        void handleNoteOn (juce::MidiKeyboardState*, int, int note, float vel) override
        { session.recordEventAt (juce::Time::getMillisecondCounterHiRes(), note, juce::jlimit (1, 127, juce::roundToInt (vel * 127.0f)), true); }
        void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override
        { session.recordEventAt (juce::Time::getMillisecondCounterHiRes(), note, 0, false); }
        Session& session;
    };
    double beatAtTime (double timeMs) const;
    /** 녹음 중. 그동안 엔진은 MIDI 장치를 꽂거나 빼도 목록을 건드리지 않는다 (재생 그래프를 새로 만들면 녹음의 박이 밀린다) */
    struct RecordingFlag
    {
        operator bool() const { return on; }
        RecordingFlag& operator= (bool);
        bool on = false;
    };
    RecordingFlag recording_;
    bool recWrapped_ = false;
    bool recAudio_ = false, recordTestInput_ = false, midiMerge_ = false;
    int recordTestChannels_ = 1;
    juce::String lastRecordError_;
    std::unique_ptr<AudioRecorder> recorder_;
    struct MasterBypass;
    void useMasterPlan (MasterPlan&);
    struct ExportPlan;
    struct ExportJob;
    std::unique_ptr<ExportPlan> planExport (const juce::File&, const ExportOptions&);
    std::unique_ptr<ExportPlan> planStems (const juce::File& folder, const ExportOptions&);
    juce::Array<juce::File> runExport (ExportPlan&);
    std::shared_ptr<ExportJob> exportJob_; // shared_ptr: 모양은 Export.cpp 안에만 있다
    juce::String lastExportError_;

    std::unique_ptr<juce::AudioDeviceManager> recDeviceManager_;
    juce::String inputDevice_;
    juce::StringArray mutedMidi_;
    void enableMidiInputs();
    juce::String inputDeviceToOpen();
    bool autoFreeze_ = true;
    std::map<te::EditItemID, double> trackCpu_;
    struct FreezeJob;
    std::map<te::EditItemID, std::unique_ptr<FreezeJob>> freezeJobs_;
    std::map<te::EditItemID, double> autoFreezeSkipUntilMs_; // 자동 얼림이 안 된 트랙은 한동안 다시 시도하지 않는다 (되풀이 렌더로 기기가 느려지지 않게)
    void cancelAllFreezeJobs();
    bool adoptFreezeFile (te::AudioTrack&, const juce::File& rendered, bool automatic);   // 재생 중 잰 트랙별 CPU (가장 높았던 값, 천천히 내려감)
    double stoppedSinceMs_ = 0.0, lastEditChangeMs_ = 0.0, lastAutoFreezeMs_ = 0.0;
    int lastUndoUnits_ = -1;
    void sampleTrackCpu();
    void prepareFreezeFolder();
    void restoreFreezeFiles (const juce::File& editFile, const te::ProjectItemRef&);
    std::unique_ptr<te::Edit> loadEditOrBackup (const juce::File&);
    double lastSaveMs_ = 0.0, lastBackupMs_ = 0.0;
    std::future<bool> autoSaveJob_;
    int autoSaveWaits_ = 0; // 플러그인 설정이 오기를 기다린 초 (0 이면 안 기다리는 중)
    void pollAutoSave (int ticks);
    std::map<te::EditItemID, std::vector<double>> bridgeRestarts_; // 저절로 다시 켠 때
    static bool writeProjectFile (const juce::ValueTree&, const juce::File&);
    static void writeBackup (const juce::File& project, const juce::File& backupDir);
    static juce::Array<juce::File> backupsIn (const juce::File& backupDir);
    bool backupDue (bool force);
    juce::String recoveryMessage_;
    static te::ProjectItemID stableEditId (const juce::File& editFile);
    int countInBars_ = 0, countInGeneration_ = 0;
    juce::StringArray lastOutputs_;
    bool outputsKnown_ = false, deviceCheckPending_ = false;

    audiostream::BufferRule bufferRule_;
    audiostream::BufferRule::Memory savedBuffer_;
    juce::String streamName_;
    double streamTickMs_ = 0.0;
    std::atomic<double> liveUntilMs_ { 0.0 };
    bool autoBuffer_ = true;
    bool countInForcedClick_ = false;
    te::EditItemID recTrackId_;
    juce::Array<te::EditItemID> recAudioTargets_; // 오디오 녹음이 들어갈 트랙들 (대기한 트랙, 없으면 고른 트랙 하나)
    double recStartBeat_ = 0, recStartMs_ = 0, recBpm_ = 120, recLoopStart_ = 0, recLoopEnd_ = 0;
    bool recLoop_ = false;
    bool recAudioLoop_ = false;
    double recAudioLoopStart_ = 0.0, recAudioLoopEnd_ = 0.0;
    bool punch_ = false, recPunch_ = false;
    double recPunchOutMs_ = 0.0, recPunchOutBeat_ = 0.0;
    /** 펀치 녹음이면 준비한다: 재생 위치를 프리롤 앞으로 옮기고 시작·끝 시각을 정한다. 프리롤 길이(ms), 펀치가 아니면 -1. */
    double beginPunch();
    /** 프리롤 동안: 메트로놈이 꺼져 있어도 울리게 하고, 끝나면 되돌린다. */
    void forceClickFor (double ms);
    double unwrappedBeatAtTime (double timeMs) const;
    bool openInputDevice();
    void closeInputDeviceIfUnused();
    std::vector<RecEvent> recEvents_;
    juce::CriticalSection recLock_;
    MidiRecordListener midiRecordListener_ { *this };
    std::vector<std::shared_ptr<te::MidiInputDevice>> recDevices_;

    // 오토메이션 실시간 쓰기
    struct AutoWriter
    {
        ParamRef param;
        std::vector<AutoPoint> original;   // 이 구간을 쓰기 시작할 때의 곡선 (놓으면 여기로 돌아간다)
        float originalValue = 0.0f;        // 곡선이 없던 파라미터의 원래 값 (0..1)
        double lastBeat = 0.0;             // 마지막으로 본 재생 위치
        float lastValue = 0.0f;            // 그때의 값 (0..1)
        bool holdPending = false;          // 같은 값이 이어지는 중 (끝날 때 한 점만 찍는다)
        bool touching = true;
    };
    struct TickTimer : juce::Timer
    {
        std::function<void()> fn;
        void timerCallback() override { if (fn) fn(); }
    };
    /** 되돌리기 · 다시 실행 뒤에 묶음(트랙 스택)의 출력 연결을 바로 살핀다. */
    struct UndoWatch : juce::ChangeListener
    {
        std::function<void()> onChange;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { if (onChange) onChange(); }
    };
    UndoWatch undoWatch_;
    struct GestureWatch;
    std::vector<std::unique_ptr<GestureWatch>> gestureWatches_;
    std::vector<AutoWriter> autoWriters_;
    AutoWriteMode autoWriteMode_ = AutoWriteMode::read;
    TickTimer autoWriteTimer_;
    void startAutoSegment (AutoWriter&, double beat);
    void closeAutoSegment (AutoWriter&, double endBeat, bool returnToOriginal);
    void writeAutoValue (AutoWriter&, double nowBeat);

    struct MeterClient
    {
        te::LevelMeasurer::Client client;
        te::Plugin::Ptr plugin; // 미터를 읽는 동안 플러그인이 사라지지 않게 붙잡아 둔다
        te::LevelMeasurer* measurer = nullptr;
    };
    std::map<te::EditItemID, std::unique_ptr<MeterClient>> meters_;
    void clearMeters();
};

/** 렌더한 파일을 스테레오로 읽는다 (길어야 20분). 어느 스레드에서나 */
bool readRendered (const juce::File&, juce::AudioBuffer<float>&, double& rate);

inline te::BeatPosition beatPos (double beats) { return te::BeatPosition::fromBeats (beats); }
inline te::BeatDuration beatLen (double beats) { return te::BeatDuration::fromBeats (beats); }

} // namespace pd
