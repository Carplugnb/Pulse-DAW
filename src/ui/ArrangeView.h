#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "../input/Actions.h"
#include "../input/PointerInput.h"
#include "Icons.h"
#include <set>

namespace pd
{

/** 트랙 헤더 한 줄: 색, 이름, 악기, 뮤트·솔로, 볼륨. */
class TrackHeader : public juce::Component, private PointerInput::Listener
{
public:
    TrackHeader (Session&, te::AudioTrack&);

    /** 트랙이 지워졌으면 nullptr. (포인터를 들고 있지 않고 ID로 찾는다) */
    te::AudioTrack* track() const;
    void refresh();
    void setCompact (bool);
    /** 접힌 헤더: 색 띠와 짧은 이름만 (M·S·볼륨 숨김). */
    void setFolded (bool);

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }

    /** 이름 바꾸기 · 악기 변경 · 삭제 메뉴. */
    void showMenu();

    /** 헤더를 위아래로 끌면 트랙 목록이 스크롤된다 (픽셀). */
    std::function<void (float dy)> onScroll;
    PointerInput& pointer() { return pointer_; }
    /** 길게 눌러 집어 든 뒤 위아래로 끌면 트랙 순서를 바꾼다. dy: 집은 자리에서 움직인 픽셀, phase: 0 집음 · 1 끄는 중 · 2 놓음 */
    std::function<void (TrackHeader&, float dy, int phase)> onReorder;
    bool lifted() const { return lifted_; }

private:
    bool longPressBegan (const PointerEvent&) override;
    bool lifted_ = false, liftMoved_ = false;
    void pointerDown (const PointerEvent&) override;
    void pointerDrag (const PointerEvent&) override;
    void pointerUp (const PointerEvent&) override;
    void contextRequested (const PointerEvent&) override
    {
        if (lifted_)
        {
            // 집어 들었다가 움직이지 않고 뗐다: 제자리에 내려놓고 메뉴
            lifted_ = false;
            if (onReorder != nullptr)
                onReorder (*this, 0.0f, 2);
        }
        showMenu();
    }

    juce::Point<float> downPos_, lastPos_;
    bool scrolled_ = false;

    Session& session_;
    const te::EditItemID id_;
    PointerInput pointer_ { *this };
    juce::Label name_;
    juce::TextButton mute_ { "M" }, solo_ { "S" };
    juce::Slider volume_;
    bool compact_ = false, folded_ = false;
    juce::Rectangle<int> typeIcon_; // 이름 앞 트랙 종류 아이콘 자리 (접힌 헤더에서는 비어 있다)
    juce::String lastState_;
};

/** 어레인지(트랙) 화면: 위 눈금자, 왼쪽 트랙 헤더, 오른쪽 클립 레인.

    마우스: 클립 클릭 = 선택, 드래그 = 이동(다른 트랙으로도), 오른쪽 끝 = 길이, 빈 곳 더블클릭 = 새 클립,
            우클릭 = 메뉴, 눈금자 클릭 = 이동, 눈금자 드래그 = 루프 구간
    터치:   탭 = 선택, 클립 끌기 = 이동, 빈 곳 끌기 = 화면 이동, 두 번 탭 = 새 클립, 길게 누르기 = 메뉴, 핀치 = 확대 */
class ArrangeView : public juce::Component,
                    public juce::DragAndDropTarget,
                    public ActionTarget,
                    private PointerInput::Listener,
                    private Session::Listener,
                    private juce::Timer,
                    private juce::ChangeListener
{
public:
    explicit ArrangeView (Session&);
    ~ArrangeView() override;

    bool perform (Action) override;

    /** 편집 모드 (Logic Tracks 영역의 기능 버튼). Trim: 선택·이동·길이, Split: 톡 누른 자리에서 자르기 */
    /** trim·split 은 리전을 고치고, automation 은 리전 위에 음량·팬 곡선을 그려 점을 찍고 끈다 (Logic 의 오토메이션 보기). */
    enum class Mode { trim, split, automation };
    Session& session() { return session_; }
    void setAutomationParam (Session::AutoParam p) { autoParam_ = p; repaint(); }
    /** 트랙마다 다른 것을 그릴 수 있다 (악기·이펙트 파라미터). nullptr 이면 칩의 음량/팬으로 돌아간다. */
    void setAutomationTarget (te::AudioTrack&, te::AutomatableParameter*);
    te::AutomatableParameter* autoParamFor (te::AudioTrack&) const;
    juce::String automationTargetName (te::AudioTrack&) const;
    Session::AutoParam automationParam() const { return autoParam_; }
    /** 오토메이션 점의 화면 자리 (시험용). */
    juce::Point<float> automationPointPosition (int trackIndex, int pointIndex) const;
    void setMode (Mode m) { mode_ = m; repaint(); }
    Mode mode() const { return mode_; }
    void setSelectModifier (bool on) { selectMod_ = on; }
    void setCopyModifier (bool on) { copyMod_ = on; }
    /** 스냅 (박 단위). 0이면 확대 정도에 따라 박/마디 자동. */
    void setSnap (double beats) { snap_ = beats; }
    /** 자석(박에 맞추기) 켜고 끄기. 끄면 1/64박 단위로 자유롭게. */
    void setSnapEnabled (bool on) { snapOn_ = on; }
    bool snapEnabled() const { return snapOn_; }
    int editCount() const { return editCount_; }

    /** 선택된 클립들 (Session의 주 선택 + Select로 더 고른 것). */
    std::vector<te::Clip*> selectedClips() const;
    bool isSelected (const te::Clip*) const;

    /** 클립을 두 번 눌렀을 때 (에디터 열기). */
    std::function<void()> onOpenEditor;
    /** 트랙 메뉴의 "튜너"를 누르면. */
    std::function<void()> onShowTuner;
    /** 클립 메뉴의 'MIDI 파일로 내보내기'. */
    std::function<void()> onExportClipMidi, onImportAudio, onImportMidi;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }
    void mouseMove (const juce::MouseEvent& e) override { pointer_.mouseMove (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { pointer_.mouseWheelMove (e, w); }
    void mouseMagnify (const juce::MouseEvent& e, float s) override { pointer_.mouseMagnify (e, s); }

    // 샘플 끌어 놓기 (샘플 목록·Splice 작은 창에서): 놓은 트랙(오디오 트랙이 아니면 새 트랙)·박자에 넣는다
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails& d) override { itemDragMove (d); }
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool shouldDrawDragImageWhenOver() override { return true; }
    /** 지금 끌고 있는 샘플이 놓일 곳 (없으면 track == -2). track == -1이면 새 트랙. */
    struct DropTarget { int track = -2; double beat = 0.0; juce::String name; };
    DropTarget dropTarget() const { return drop_; }
    /** 브라우저의 악기·이펙트 줄을 트랙에 놓았을 때 (trackIndex -1 = 빈 곳: 새 트랙). MainComponent가 브라우저에 넘긴다. */
    std::function<void (const juce::var& description, int trackIndex)> onRowDropped;
    /** 이 화면 안 한 점에 놓으면 어디로 가는지 (Splice 웹에서 끌어올 때처럼 JUCE 끌기가 아닌 경우). */
    DropTarget dropTargetAt (juce::Point<float> local, const juce::String& name) const;
    /** 놓일 곳 미리 보기 (track == -2면 지운다). */
    void setDropPreview (DropTarget t) { drop_ = t; repaint(); }

    // ---- 테스트용 ----
    PointerInput& pointer() { return pointer_; }
    juce::Point<float> pointFor (double beat, int trackIndex) const;
    juce::Point<float> rulerPointFor (double beat) const { return { beatToX (beat), rulerHeight * 0.5f }; }
    /** 눈금자 아래쪽(재생헤드 줄) 점 · 위쪽(사이클 띠) 점. */
    juce::Point<float> playheadRowPointFor (double beat) const { return { beatToX (beat), rulerHeight * 0.75f }; }
    juce::Point<float> loopRowPointFor (double beat) const { return { beatToX (beat), rulerHeight * 0.2f }; }
    float rulerHeightForTest() const { return rulerHeight; }
    bool scrubbing() const { return drag_ == Drag::playhead; }
    bool marqueeActive() const { return drag_ == Drag::marquee; }
    TrackHeader* headerForTest (int index) { return headers_[index]; }
    int menusRequestedForTest() const { return menusRequested_; }
    double pixelsPerBeat() const { return pixelsPerBeat_; }
    double scrollBeats() const { return scrollBeats_; }
    int numHeaders() const { return headers_.size(); }
    TrackHeader* header (int i) { return headers_[i]; }
    float trackTopForTest (int index) const { return trackTop (index); }
    void showAddTrackMenu();
    void trackAdded();
    /** 트랙 추가는 기기에서 수백 ms가 걸릴 수 있다 (악기 만들기 + 재생 그래프 다시 짜기).
        누르자마자 "추가하는 중" 줄을 먼저 그리고, 다음 화면 뒤에 실제로 추가한다. */
    void addTrackSoon (const juce::String& name, std::function<void()> add);
    bool isAddingTrack() const { return pendingAdd_.isNotEmpty(); }
    void paintOverChildren (juce::Graphics&) override;

private:
    enum class Drag { none, done, move, resize, ruler, playhead, marquee, touchPending, touchPan, autoPoint, autoPending, fadeIn, fadeOut };

    struct Hit
    {
        te::AudioTrack* track = nullptr;
        te::Clip* clip = nullptr;
        int trackIndex = -1;
        bool onRightEdge = false;
    };

    // PointerInput::Listener
    void pointerDown (const PointerEvent&) override;
    void pointerDrag (const PointerEvent&) override;
    void pointerUp (const PointerEvent&) override;
    void pointerCancel() override;
    void pointerHover (const PointerEvent&) override;
    void contextRequested (const PointerEvent&) override;
    bool longPressBegan (const PointerEvent&) override;
    void selectInMarquee();
    juce::Rectangle<float> marquee_;
    void panZoom (juce::Point<float>, juce::Point<float>, float, float) override;

    // Session::Listener
    void editReplaced() override;
    void selectionChanged() override { repaint(); for (auto* h : headers_) h->refresh(); }

    void timerCallback() override;
    void rebuildHeaders();
    void reorderDrag (TrackHeader&, float dy, int phase);
    int reorderFrom_ = -1, reorderTo_ = -1;
    void layoutHeaders();
    void clampView();

    float lanesLeft() const { return (float) headerWidth_; }
    float beatToX (double beat) const { return lanesLeft() + (float) ((beat - scrollBeats_) * pixelsPerBeat_); }
    double xToBeat (float x) const { return scrollBeats_ + (x - lanesLeft()) / pixelsPerBeat_; }
    juce::String pendingAdd_;

    // ---- 마커 (눈금자 위 깃발) ----
    int markerAt (juce::Point<float>, PointerKind) const;
    void showMarkerMenu (int index, juce::Point<float> at);
    void promptMarkerName (int index);
public:
    /** 마커 깃발의 화면 자리 (시험용). */
    juce::Rectangle<float> markerBounds (int index) const;
private:

    // ---- 페이드 손잡이 (고른 오디오 리전의 위쪽 두 모서리) ----
    /** 0 없음 · 1 페이드 인 손잡이 · 2 페이드 아웃 손잡이 */
    int fadeHandleAt (te::Clip&, int trackIndex, juce::Point<float>, PointerKind) const;
    bool fadeMovedOnce_ = false;
    double fadeStartBeats_ = 0.0;
public:
    /** 페이드 손잡이의 화면 자리 (시험용). which: 1 인 · 2 아웃 */
    juce::Point<float> fadeHandlePosition (te::Clip&, int trackIndex, int which) const;
private:

    // ---- 오토메이션 ----
    Session::AutoParam autoParam_ = Session::AutoParam::volume;
    std::map<te::EditItemID, te::AutomatableParameter::Ptr> autoTargets_;
    te::EditItemID autoTrackId_;
    int autoIndex_ = -1;
    bool autoMovedOnce_ = false;
    juce::String autoReadout_;
    juce::Point<float> autoReadoutAt_;
    juce::Rectangle<float> autoLane (int trackIndex) const;
    float autoValueToY (int trackIndex, float value01) const;
    float autoYToValue (int trackIndex, float y) const;
    int autoPointAt (int trackIndex, juce::Point<float>, PointerKind) const;
    bool autoPointerDown (const PointerEvent&);
    void paintAutomation (juce::Graphics&);
    float trackTop (int index) const { return rulerHeight + (float) (index * trackHeight_ - scrollY_); }
    int trackIndexAt (float y) const { return (int) std::floor ((y - rulerHeight + scrollY_) / trackHeight_); }
    double snapGrid() const
    {
        if (! snapOn_)
            return 1.0 / 64.0;
        // "Bar"(4.0)와 자동의 마디 칸은 박자표를 따른다
        const auto bar = session_.beatsPerBar();
        if (snap_ >= 4.0)
            return bar;
        return snap_ > 0.0 ? snap_ : (pixelsPerBeat_ >= 16.0 ? 1.0 : bar);
    }
    juce::Rectangle<float> clipBounds (const te::Clip&, int trackIndex) const;
    Hit hitTest (juce::Point<float>, PointerKind) const;
    void repaintPlayheadStrip (float oldX, float newX);
    void renameClip (te::EditItemID);
    /** 오디오 리전 파형 (파일마다 하나, 뒤에서 읽는다). */
    juce::AudioThumbnail* thumbnailFor (const juce::File&) const;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }
    mutable juce::AudioFormatManager thumbFormats_;
    mutable juce::AudioThumbnailCache thumbCache_ { 32 };
    mutable std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbs_;
    bool wasRecording_ = false;
    bool wasWritingAutomation_ = false;
    void drawClip (juce::Graphics&, const te::Clip&, juce::Rectangle<float>, juce::Colour, bool selected) const;

    // 눈금자 높이: 손가락은 44, 촘촘한 화면도 36 (태블릿은 큰 화면이라 촘촘해도 손가락으로 재생헤드를 잡는다)
    float rulerHeight = 30.0f;
    /** 재생헤드를 잡을 수 있는 거리 (손가락은 넓게). */
    static float playheadGrab (PointerKind k) { return k == PointerKind::touch ? 28.0f : 10.0f; }
    /** 재생헤드 끌기: 잡은 자리와 헤드 사이 거리 (헤드를 잡으면 튀지 않게), 지나간 마디 (진동). */
    float scrubOffset_ = 0.0f;
    bool scrubGrabbedHead_ = false;
    int scrubLastBar_ = -1;
    void scrubTo (float x);

    Session& session_;
    PointerInput pointer_ { *this };
    juce::OwnedArray<TrackHeader> headers_;
    juce::Array<te::EditItemID> headerIds_;

    double pixelsPerBeat_ = 22.0;
    double scrollBeats_ = 0.0;
    double scrollY_ = 0.0;
    double trackHeight_ = 76.0; // 손가락으로 M·S를 누르기 좋은 높이 (큰 화면은 60)
    bool trackHeightChosen_ = false; // 핀치로 직접 바꿨으면 밀도 기본값을 덮어쓰지 않는다
    int headerWidth_ = 190;
    bool headersFolded_ = false;
public:
    /** 트랙 헤더를 좁게 접는다 (왼쪽 위 칸의 ‹ › 로도). 기기에 기억한다. */
    void setHeadersFolded (bool);
    bool headersFolded() const { return headersFolded_; }
    /** 왼쪽 위 칸 (프로젝트 이름 + 접기 꺾쇠). */
    juce::Rectangle<float> cornerArea() const { return { 0.0f, 0.0f, lanesLeft(), rulerHeight }; }
private:

    Drag drag_ = Drag::none;
    PointerEvent downEvent_, lastEvent_;
    bool moved_ = false;
    te::EditItemID dragClipId_;

    struct Original
    {
        te::EditItemID id;
        double start, length;
        int track;
    };
    std::vector<Original> originals_;
    double ghostDeltaBeats_ = 0.0, ghostLength_ = 0.0;
    int ghostDeltaTracks_ = 0;
    double lastPlayhead_ = -1.0;

    Mode mode_ = Mode::trim;
    bool selectMod_ = false, copyMod_ = false;
    double snap_ = 0.0;
    bool snapOn_ = true;
    std::set<te::EditItemID> extraSelection_;
    int editCount_ = 0;
    DropTarget drop_;
    int menusRequested_ = 0;
    DropTarget dropFor (const SourceDetails&) const;
};

} // namespace pd
