#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace pd
{

namespace te = tracktion;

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

/** 새 트랙에 차례대로 주는 색 (Logic의 리전 색 팔레트와 비슷하게, MIDI 기본색 초록부터). */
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
    juce::AudioDeviceManager& deviceManager() { return engine_.getDeviceManager().deviceManager; }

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
    bool open (const juce::File&);
    bool save();
    /** 같은 폴더 안에서 이름만 바꿔 저장한다. 같은 이름이 있으면 덮어쓰지 않고 false. */
    bool saveAs (const juce::String& name);
    bool deleteProject (const juce::File&);
    /** 최근에 수정한 것부터. */
    juce::Array<juce::File> listProjects() const;
    /** 노래 전체(또는 루프 구간)를 WAV로 렌더링한다. 메시지 스레드에서 끝날 때까지 기다린다. */
    bool exportWav (const juce::File&, bool loopRangeOnly = false);

    static constexpr const char* fileExtension = ".tracktionedit";

    //==============================================================================
    // 트랙
    juce::Array<te::AudioTrack*> tracks() const { return te::getAudioTracks (*edit_); }
    te::AudioTrack* addInstrumentTrack (InstrumentPreset, const juce::String& name = {});
    void deleteTrack (te::AudioTrack&);
    void applyPreset (te::AudioTrack&, InstrumentPreset);
    std::optional<InstrumentPreset> presetOf (const te::AudioTrack&) const;
    te::FourOscPlugin* synthOf (te::AudioTrack&) const;
    /** 트랙 헤더에 보일 악기 이름 ("Bass", "Dexed" …). */
    juce::String instrumentLabel (te::AudioTrack&) const;
    /** 내장 악기(Dexed 등, plugins/BuiltIns.h)로 트랙을 만든다. */
    te::AudioTrack* addBuiltInTrack (const juce::String& builtInId, const juce::String& name = {});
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

    //==============================================================================
    // 플러그인 (트랙 신호 순서: 악기 → 이펙트들 → 볼륨·팬 → 미터)
    te::Plugin* instrumentOf (te::AudioTrack&) const;
    /** 악기·볼륨·미터를 뺀 이펙트들 (신호 순서대로). */
    juce::Array<te::Plugin*> effectsOf (te::AudioTrack&) const;
    /** 내장 이펙트를 체인 끝(볼륨 앞)에 넣는다. 실패하면 nullptr. */
    te::Plugin* addEffect (te::AudioTrack&, const juce::String& type);
    void removePlugin (te::Plugin&);
    /** 이펙트 순서를 앞(-1)이나 뒤(+1)로 옮긴다. */
    void movePlugin (te::Plugin&, int delta);
    void setPluginEnabled (te::Plugin&, bool);

    /** 외부·내장 플러그인의 프로그램(프리셋) 목록. 프로그램이 없으면 비어 있다. */
    juce::StringArray programNames (te::Plugin&) const;
    int currentProgram (te::Plugin&) const;
    void setProgram (te::Plugin&, int index);

    //==============================================================================
    // 선택
    te::AudioTrack* selectedTrack() const;
    te::MidiClip* selectedClip() const;
    void select (te::AudioTrack*, te::MidiClip*);

    //==============================================================================
    // 클립 (위치·길이는 전부 박 단위)
    te::MidiClip* createClip (te::AudioTrack&, double startBeat, double lengthBeats);
    void moveClip (te::Clip&, double startBeat, te::AudioTrack* targetTrack);
    void resizeClip (te::Clip&, double lengthBeats);
    te::MidiClip* duplicateClip (te::MidiClip&);
    void deleteClip (te::Clip&);
    /** 클립을 그 박에서 둘로 나눈다. 뒤쪽 새 클립을 돌려준다. */
    te::Clip* splitClip (te::Clip&, double beat);

    /** 여러 동작을 되돌리기 한 번으로 묶는다. */
    void batch (const char* name, const std::function<void()>& fn);
    double clipStartBeat (const te::Clip&) const;
    double clipLengthBeats (const te::Clip&) const;
    /** 클립들이 끝나는 지점을 마디 단위로 올림한 값. 최소 4마디. */
    double songLengthBeats() const;

    //==============================================================================
    // 트랜스포트
    void togglePlay();
    void stopAndRewind();
    bool isPlaying() const;
    void seek (double beat);
    double positionBeats() const;
    void setBpm (double);
    double bpm() const;
    bool loopEnabled() const;
    void setLoopEnabled (bool);
    void setLoopRange (double startBeat, double endBeat);
    double loopStartBeat() const;
    double loopEndBeat() const;
    bool metronomeEnabled() const;
    void setMetronomeEnabled (bool);

    double beatsToSeconds (double beat) const { return edit_->tempoSequence.toTime (te::BeatPosition::fromBeats (beat)).inSeconds(); }
    double secondsToBeats (double s) const { return edit_->tempoSequence.toBeats (te::TimePosition::fromSeconds (s)).inBeats(); }

    //==============================================================================
    // 미리듣기 (선택된 트랙으로 보낸다)
    void previewNoteOn (int pitch, int velocity = 100);
    void previewNoteOff (int pitch);
    void allPreviewNotesOff();

    /** 버퍼 + 장치가 보고한 출력 지연(ms). 실제 체감 지연은 기기마다 더 클 수 있다. */
    double outputLatencyMs() const;

    /** 트랙(또는 nullptr이면 마스터)의 최근 피크 레벨(dB). 미터 표시용, 메시지 스레드에서만. */
    float takePeakDb (te::AudioTrack*);

private:
    void timerCallback() override;
    void installEdit (std::unique_ptr<te::Edit>, const juce::File&);
    void configureNewEdit();
    void seedDemo();
    void routeMidiInputsToSelectedTrack();
    juce::File uniqueProjectFile (const juce::String& baseName) const;
    void notifySelection();
    void newTransaction (const char* name);
    void removeInstruments (te::AudioTrack&);
    te::Plugin::Ptr createExternal (const juce::PluginDescription&);
    juce::String lastPluginError_;
    int batchDepth_ = 0;

    static std::unique_ptr<te::UIBehaviour> makeUIBehaviour();
    te::Engine engine_ { "PocketDAW", makeUIBehaviour(), std::make_unique<te::EngineBehaviour>() };
    std::unique_ptr<te::Edit> edit_;
    juce::File folder_, file_;
    te::EditItemID selectedTrackId_, selectedClipId_;
    te::MPESourceID previewSource_ = te::createUniqueMPESourceID();
    juce::Array<int> heldPreviewNotes_;
    juce::ListenerList<Listener> listeners_;
    int lastMidiDeviceCount_ = -1;

    struct MeterClient
    {
        te::LevelMeasurer::Client client;
        te::Plugin::Ptr plugin; // 미터를 읽는 동안 플러그인이 사라지지 않게 붙잡아 둔다
        te::LevelMeasurer* measurer = nullptr;
    };
    std::map<te::EditItemID, std::unique_ptr<MeterClient>> meters_;
    void clearMeters();
};

inline te::BeatPosition beatPos (double beats) { return te::BeatPosition::fromBeats (beats); }
inline te::BeatDuration beatLen (double beats) { return te::BeatDuration::fromBeats (beats); }

} // namespace pd
