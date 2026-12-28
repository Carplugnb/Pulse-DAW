#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/SampleLibrary.h"
#include "../engine/Session.h"
#include "../input/Actions.h"
#include "../input/PointerInput.h"
#include "Icons.h"
#include "TouchMargin.h"
#include "Components.h"
#include "TrimHandle.h"
#include <set>

namespace pd
{

/** 트랙 헤더 한 줄: 색, 이름, 악기, 뮤트·솔로, 볼륨. */
/** 오디오 트랙 헤더의 "입력" 단추 (입력 모니터링): 들어오는 소리를 그 트랙의 이펙트를 거쳐 바로 듣는다.
    켜면 주황색, 안쪽 아래에 지금 들어오는 소리 크기. */
class MonitorButton : public juce::Button
{
public:
    MonitorButton() : juce::Button ("Input monitoring")
    {
        setWantsKeyboardFocus (false);
        setTooltip (juce::String::fromUTF8 ("입력 듣기 — 마이크·기타 소리를 이 트랙의 이펙트를 거쳐 바로 들어요 (이어폰 권장)"));
    }

    void setLevel (float level)
    {
        level = juce::jlimit (0.0f, 1.0f, level);
        if (std::abs (level - level_) > 0.01f)
        {
            level_ = level;
            repaint();
        }
    }
    float level() const { return level_; }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto on = getToggleState();
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (juce::jmin (46.0f, (float) getWidth()), juce::jmin (22.0f, (float) getHeight()));
        g.setColour (on ? theme::orange.withMultipliedBrightness (down ? 0.85f : 1.0f) : (down || over ? theme::raisedHi : theme::raised));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        if (on && level_ > 0.0f)
        {
            // 입력 크기: 알약 아래쪽에 얇은 막대
            juce::Graphics::ScopedSaveState s (g);
            juce::Path pill;
            pill.addRoundedRectangle (r, r.getHeight() * 0.5f);
            g.reduceClipRegion (pill);
            g.setColour (theme::onOrange.withAlpha (0.55f));
            g.fillRect (r.getX(), r.getBottom() - 4.0f, r.getWidth() * std::sqrt (level_), 4.0f);
        }
        g.setColour (on ? theme::onOrange : theme::textDim);
        g.setFont (theme::small (11.0f, true));
        g.drawText (juce::String::fromUTF8 ("입력"), r.withTrimmedBottom (on ? 2.0f : 0.0f), juce::Justification::centred, false);
    }

private:
    float level_ = 0.0f;
};

class TrackHeader : public juce::Component, public ui::GestureSurface, private PointerInput::Listener
{
public:
    TrackHeader (Session&, te::AudioTrack&);
    /** 트랙 메뉴의 '트랙 설정 - 조옮김 · 세기 · 건반 범위' (MainComponent 가 시트를 띄운다) */
    static inline std::function<void (te::AudioTrack&)> onShowTrackParams;
    /** 고른 트랙의 종류 아이콘을 톡: 그 트랙의 악기 화면을 연다 (열려 있으면 닫는다. MainComponent) */
    static inline std::function<void (te::AudioTrack&)> onOpenInstrument;
    juce::Rectangle<int> typeIconBounds() const { return typeIcon_; }

    /** 트랙이 지워졌으면 nullptr. (포인터를 들고 있지 않고 ID로 찾는다) */
    te::AudioTrack* track() const;
    /** 이름 · 켜짐 · 볼륨을 모델에 맞춘다. known · selected: 부르는 쪽이 이미 찾아 둔 이 트랙과 고른 트랙
        (헤더마다 곡 전체를 뒤지지 않게. nullptr 이면 직접 찾는다). */
    void refresh (te::AudioTrack* known = nullptr, te::AudioTrack* selected = nullptr);
    te::EditItemID trackId() const { return id_; }
    void setCompact (bool);
    /** 접힌 헤더: 색 띠와 짧은 이름만 (M·S·볼륨 숨김). */
    void setFolded (bool);

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }

    /** 이름 바꾸기 · 악기 변경 · 삭제 메뉴. */
    void showMenu (juce::Component* target = nullptr);

    /** 헤더를 위아래로 끌면 트랙 목록이 스크롤된다 (픽셀). */
    std::function<void (float dy)> onScroll;
    PointerInput& pointer() { return pointer_; }
    /** 오디오 트랙의 "입력" 단추 (입력 모니터링). 좁은 헤더에서는 숨는다 (메뉴에는 늘 있다). */
    MonitorButton& monitorButton() { return monitor_; }
    void toggleInputMonitor();
    /** 묶음 트랙의 접기 단추 (묶음 트랙이 아니면 숨어 있다). */
    IconButton& foldButton() { return fold_; }
    juce::TextButton& muteButton() { return mute_; }
    juce::Label& nameLabel() { return name_; }
    juce::Slider& volumeSlider() { return volume_; }
    /** 트랙이 지워진 뒤에도 남아 있는 마지막 이름·색 (사라지는 헤더를 그릴 때). */
    juce::String lastName() const { return lastName_; }
    juce::Colour lastColour() const { return lastColour_; }
    /** 길게 눌러 집어 든 뒤 위아래로 끌면 트랙 순서를 바꾼다. dy: 집은 자리에서 움직인 픽셀, phase: 0 집음 · 1 끄는 중 · 2 놓음 */
    std::function<void (TrackHeader&, float dy, int phase)> onReorder;
    bool lifted() const { return lifted_; }

    void cancelPointerGesture() override { pointer_.cancelGesture(); }

private:
    bool longPressBegan (const PointerEvent&) override;
    void pointerCancel() override
    {
        if (lifted_)
        {
            lifted_ = false;
            if (onReorder != nullptr)
                onReorder (*this, 0.0f, 2); // 제자리에 내려놓는다
        }
    }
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
    MonitorButton monitor_;
    IconButton fold_ { "Fold stack", icons::Kind::chevronDown }; // 묶음 트랙만: 구성원 줄을 접고 편다
    juce::Slider volume_;
    void placeTypeIcon (juce::Rectangle<int>& row);
    static constexpr int memberIndent = 5; // 묶음에 든 트랙은 묶음 색 띠 옆에 제 색 띠가 하나 더 있어서 이만큼 들여 쓴다
    bool compact_ = false, folded_ = false, monitorSlot_ = false, sideLayout_ = false; // monitorSlot_: 지금 배치에 "입력" 단추 자리가 있는지
    bool stack_ = false, member_ = false; // 묶음 트랙인지 · 묶음에 든 트랙인지 (배치가 달라진다)
    juce::Rectangle<int> typeIcon_; // 이름 앞 트랙 종류 아이콘 자리 (접힌 헤더에서는 비어 있다)
    juce::String lastName_;
    juce::Colour lastColour_;
    juce::String lastState_;
    // TalkBack: 헤더 전체 (단추들 뒤): "트랙 Keys, 선택됨" · 두 번 톡 = 고르기 · 메뉴 동작 = 트랙 메뉴
    a11y::Proxy a11y_ { juce::AccessibilityRole::button };
public:
    a11y::Proxy& accessibilityProxy() { return a11y_; }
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
    /** 메모리가 모자랄 때: 파형 그림 캐시를 비운다 (보이면 다시 만든다). */
    void releaseCaches() { thumbCache_.clear(); repaint(); }

    explicit ArrangeView (Session&);
    ~ArrangeView() override;

    bool perform (Action) override;

    /** 편집 모드. Trim: 선택·이동·길이, Split: 톡 누른 자리에서 자르기 */
    /** trim·split 은 리전을 고치고, automation 은 리전 위에 음량·팬 곡선을 그려 점을 찍고 끈다. */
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
    void setMode (Mode m) { mode_ = m; updateAutoTools(); repaint(); }
    /** 오토메이션 그리기 도구: 점 · 붓 · 곡선 (+ 붓을 계단으로). */
    enum class AutoTool { point, brush, curve };
    void setAutoTool (AutoTool t) { autoTool_ = t; autoTools_.setSelected ((int) t); }
    AutoTool autoTool() const { return autoTool_; }
    void setAutoStepped (bool on) { autoStepped_.setToggleState (on, juce::dontSendNotification); }
    const std::set<int>& autoSelectionForTest() const { return autoSelection_; }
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
    std::function<void()> onExportClipMidi;
    /** 노래하는 트랙의 '노래 파일로 내보내기' 에 넣을 항목들 */
    std::function<void (juce::PopupMenu&, te::EditItemID track)> onScoreItems;
    /** 파일 가져오기: 오디오 · MIDI · 휴대폰 녹음 · 동영상 소리 · 다른 DAW 의 곡 (여러 개도) */
    std::function<void()> onImportFiles;
    /** Pulse Band 리전의 설정 화면을 열 때 (만든 직후 · 리전 메뉴). */
    std::function<void (te::MidiClip&)> onShowPlayer;
    /** 리전 설정 시트 (세기 · 조옮김 · 딜레이 · 퀀타이즈 / 미세 조정). */
    std::function<void (te::Clip&)> onShowRegionParams;
    /** 리전 메뉴의 Stem Separator (나눌 넷을 고르는 시트를 연다). */
    std::function<void (te::AudioClipBase&)> onSplitStems;
    /** 리전 메뉴의 "빠르기 찾기". */
    std::function<void (te::AudioClipBase&)> onDetectTempo;

    /** TalkBack: 화면에 보이는 리전마다 보이지 않는 자리 ("Keys 트랙 MIDI 리전 Verse, 5마디부터 4마디"). 0.5초마다 맞춘다. */
    int numRegionProxies() const { return regionProxies_.size(); }
    a11y::Proxy* regionProxy (int i) { return regionProxies_[i]; }
    /** 시험용: 기다리지 않고 지금 맞춘다. */
    void syncRegionProxiesNow() { syncRegionProxies(); }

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
    /** 놓은 샘플의 템포와 옮길 음 (브라우저가 이름보다 잘 알고 있을 때 바꿔 넣는다). */
    std::function<samples::SampleInfo (const juce::File&)> describeSample = [] (const juce::File& f) { return samples::describe (f, f.getParentDirectory()); };
    /** 이 화면 안 한 점에 놓으면 어디로 가는지 (Splice 웹에서 끌어올 때처럼 JUCE 끌기가 아닌 경우). */
    DropTarget dropTargetAt (juce::Point<float> local, const juce::String& name) const;
    /** 놓일 곳 미리 보기 (track == -2면 지운다). */
    void setDropPreview (DropTarget t) { drop_ = t; repaint(); }

    // ---- 테스트용 ----
    PointerInput& pointer() { return pointer_; }
    juce::Point<float> pointFor (double beat, int trackIndex) const;
    juce::Point<float> rulerPointFor (double beat) const { return { beatToX (beat), rulerBand_ * 0.5f }; }
    /** 눈금자 아래쪽(재생헤드 줄) 점 · 위쪽(사이클 띠) 점. */
    juce::Point<float> playheadRowPointFor (double beat) const { return { beatToX (beat), rulerBand_ * 0.75f }; }
    juce::Point<float> loopRowPointFor (double beat) const { return { beatToX (beat), rulerBand_ * 0.2f }; }
    float rulerHeightForTest() const { return rulerBand_; }
    /** 코드 트랙 줄 (보일 때만 높이가 있다)의 그 박 자리 · 코드 상자. */
    juce::Point<float> chordLanePointFor (double beat) const { return { beatToX (beat), rulerBand_ + (rulerHeight - rulerBand_) * 0.5f }; }
    juce::Rectangle<float> chordBounds (int index) const { return chordBounds (session_.chordEvents(), index); }
    juce::Rectangle<float> chordBounds (const std::vector<Session::ChordEvent>&, int index) const;
    bool chordLaneVisible() const { return rulerHeight > rulerBand_ + 1.0f; }
    /** 코드 줄을 톡 했을 때 (index -1 = 빈 곳에 새 코드). 화면이 코드 고르기 시트를 연다. */
    std::function<void (double beat, int index)> onEditChord;
    bool scrubbing() const { return drag_ == Drag::playhead; }
    bool marqueeActive() const { return drag_ == Drag::marquee; }
    TrackHeader* headerForTest (int index) { return headers_[index]; }
    int menusRequestedForTest() const { return menusRequested_; }
    double pixelsPerBeat() const { return pixelsPerBeat_; }
    double scrollBeats() const { return scrollBeats_; }
    void setScrollBeatsForTest (double b) { scrollBeats_ = b; clampView(); layoutHeaders(); repaint(); }
    juce::RectangleList<int> playheadStripsForTest (double fromBeat, double toBeat) const { return playheadStrips (beatToX (fromBeat), beatToX (toBeat)); }
    /** 그 줄들(first..last)이 다 보이게 위아래로 스크롤한다 (이미 보이면 그대로). 새로 생긴 트랙을 보여 줄 때. */
    void revealRows (int first, int last);
    /** 그 자리(박)가 보이게 옆으로 스크롤한다 (이미 보이면 그대로). */
    void revealBeat (double beat);
    /** 이 줄이 보이게 (두 줄이 들어가면 한 줄 위부터). */
    void scrollToTrackForTest (int row)
    {
        const auto above = (double) (getHeight() - rulerHeight) >= 2.0 * trackHeight_ ? trackHeight_ : 0.0;
        scrollY_ = juce::jmax (0.0, row * trackHeight_ - above);
        clampView();
        layoutHeaders();
        repaint();
    }
    int numHeaders() const { return headers_.size(); }
    TrackHeader* header (int i) { return headers_[i]; }
    float trackTopForTest (int index) const { return trackTop (index); }
    /** + 단추 · 빈 곳 길게 누르기: "트랙 추가" 창을 연다 (MainComponent 가 띄운다). 창이 없으면 메뉴. */
    void openAddTrack() { if (onAddTrack) onAddTrack(); else showAddTrackMenu(); }
    std::function<void()> onAddTrack;
    /** 트랙 추가 메뉴. extrasOnly: "트랙 추가" 창의 '더 보기' (창에 이미 있는 것은 뺀다). */
    void showAddTrackMenu (bool extrasOnly = false);
    /** 순정 소리(또는 "kit:<킷>")로 새 트랙 */
    void addSoundSoon (const juce::String& id, const juce::String& name);
    void addAudioSoon();
    /** Pulse Band 연주자들을 넣는다. 여럿이면 코드가 없을 때 기본 코드 진행도 함께 (한 번에 되돌릴 수 있다). */
    void addBandSoon (std::vector<Session::PlayerKind>);
    void showBandMenu();
    /** 새 악기 트랙이 들어온 뒤 (짧게 들려주기) */
    std::function<void()> onSoundAdded;
    /** + 메뉴의 "MIDI 트랙" 뒤: 브라우저의 악기 목록을 연다 (MainComponent) */
    std::function<void()> onPickInstrument;
    void trackAdded();
    /** 맨 아래로. 새 줄(lastRow)은 꼭 보이고, 자리가 남으면 그 아래 + 자리도 보인다. */
    void scrollToEnd (int lastRow);
    /** 트랙 추가는 기기에서 수백 ms가 걸릴 수 있다 (악기 만들기 + 재생 그래프 다시 짜기).
        누르자마자 "추가하는 중" 줄을 먼저 그리고, 다음 화면 뒤에 실제로 추가한다. */
    void addTrackSoon (const juce::String& name, std::function<void()> add);
    bool isAddingTrack() const { return pendingAdd_.isNotEmpty(); }
    void paintOverChildren (juce::Graphics&) override;

private:
    enum class Drag { none, done, move, resize, ruler, playhead, marquee, touchPending, touchPan, autoPoint, autoPending, autoBrush, autoCurve, fadeIn, fadeOut, chord, trimStart };

    struct Hit
    {
        te::AudioTrack* track = nullptr;
        te::Clip* clip = nullptr;
        int trackIndex = -1;
        bool onRightEdge = false;
        bool onLeftEdge = false; // 고른 리전의 왼쪽 손잡이를 잡았을 때만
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
    void selectionChanged() override { syncChordLane(); noteSelection(); repaint(); refreshHeaders(); }
    void refreshHeaders();

    void timerCallback() override;
    /** animate: 트랙이 생기고 지워질 때 줄을 미끄러지게 (프로젝트를 바꿀 때는 아니다). */
    void rebuildHeaders (bool animate = false);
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
    juce::Rectangle<float> markerBounds (int index) const { return markerBounds (session_.markers(), index); }
    juce::Rectangle<float> markerBounds (const std::vector<Session::Marker>&, int index) const;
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

    // ---- 길이 손잡이 (고른 리전의 양 끝: 잡고 당긴다) ----
    bool trimHandlesShown() const { return mode_ == Mode::trim && ! selectMod_ && ! copyMod_ && ! session_.isRecording(); }
    /** 고른 리전의 손잡이 위인가 (손가락은 조금 넉넉하게). 아니면 false. */
    bool trimHandleAt (juce::Point<float>, PointerKind, Hit&) const;
    void selectAt (const PointerEvent&);
    juce::Rectangle<float> trimHandleIn (juce::Rectangle<float> clip, bool isAudio, trimhandle::End) const;
    void paintTrimHandles (juce::Graphics&);
    double ghostStart_ = 0.0; // 왼쪽 손잡이를 끄는 동안의 새 시작 박
    bool holdingHandle_ = false;
public:
    /** 길이 손잡이의 화면 자리 (시험용). 보이지 않으면 빈 네모. */
    juce::Rectangle<float> trimHandleBounds (te::Clip&, int trackIndex, trimhandle::End) const;
private:

    // ---- 오토메이션 ----
    Session::AutoParam autoParam_ = Session::AutoParam::volume;
    std::map<te::EditItemID, ParamRef> autoTargets_;
    /** 트랙에서 뺀 플러그인의 조절기는 놓는다 (붙잡고 있는 동안 그 플러그인이 지워지지 못한다) */
    void dropGoneAutoTargets();
    te::EditItemID autoTrackId_;
    int autoIndex_ = -1;
    AutoTool autoTool_ = AutoTool::point;
    ui::Segmented autoTools_ { juce::StringArray { juce::String::fromUTF8 ("점"), juce::String::fromUTF8 ("붓"), juce::String::fromUTF8 ("곡선") } };
    juce::TextButton autoStepped_ { juce::String::fromUTF8 ("계단") };
    std::vector<Session::AutoPoint> brushPoints_;
    std::set<int> autoSelection_;
    float curveStart_ = 0.0f;
    juce::Point<float> autoDownPos_;
    void updateAutoTools();
    void finishBrush();
    bool autoMovedOnce_ = false;
    juce::String autoReadout_;
    juce::Point<float> autoReadoutAt_;
    juce::Rectangle<float> autoLane (int trackIndex) const;
    float autoValueToY (int trackIndex, float value01) const;
    float autoYToValue (int trackIndex, float y) const;
    int autoPointAt (int trackIndex, juce::Point<float>, PointerKind) const;
    bool autoPointerDown (const PointerEvent&);
    void paintAutomation (juce::Graphics&);
    /** 화면에 줄로 보이는 트랙 (접힌 묶음의 구성원은 빠진다). 줄 번호는 모두 이 목록의 번호다. */
    juce::Array<te::AudioTrack*> rows() const { return session_.visibleTracks(); }
    float trackTop (int index) const
    {
        // 트랙이 생기고 지워지고 순서가 바뀔 때 줄들이 새 자리로 미끄러진다 (rowRemain_ 가 1 → 0)
        const auto shift = rowRemain_ > 0.0f && juce::isPositiveAndBelow (index, (int) rowFrom_.size()) ? rowFrom_[(size_t) index] * rowRemain_ : 0.0f;
        return rulerHeight + (float) (index * trackHeight_ - scrollY_) + shift;
    }
    int trackIndexAt (float y) const { return (int) std::floor ((y - rulerHeight + scrollY_) / trackHeight_); }
    double snapGrid() const
    {
        if (! snapOn_)
            return 1.0 / 64.0;
        // "Bar"(4.0)와 자동의 마디 칸은 박자표를 따른다 (박자 변화가 있는 곡은 화면 왼쪽 끝의 박자로)
        const auto bar = session_.beatsPerBarAt (scrollBeats_);
        if (snap_ >= 4.0)
            return bar;
        return snap_ > 0.0 ? snap_ : (pixelsPerBeat_ >= 16.0 ? 1.0 : bar);
    }
    juce::Rectangle<float> clipBounds (const te::Clip&, int trackIndex) const;
    void syncRegionProxies();
    juce::OwnedArray<a11y::Proxy> regionProxies_;
    juce::uint64 regionProxyKey_ = 0; // 보이는 리전들의 자리 · 이름 · 고름을 섞은 값
    Hit hitTest (juce::Point<float>, PointerKind) const;
    juce::RectangleList<int> playheadStrips (float oldX, float newX) const; // 재생 위치가 옮겨 가면 다시 그릴 자리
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
    /** trimmedStart: 왼쪽 끝을 끄는 중이면 그만큼(박) 앞이 가려진 모양으로 (음수면 앞이 늘어난 모양). length: 끄는 중인 길이 (박, 음수면 지금 길이) */
    void drawClip (juce::Graphics&, const te::Clip&, juce::Rectangle<float>, juce::Colour, bool selected, double trimmedStart = 0.0, double length = -1.0) const;

    // 눈금자 높이: 손가락은 44, 촘촘한 화면도 36 (태블릿은 큰 화면이라 촘촘해도 손가락으로 재생헤드를 잡는다)
    // rulerBand_ 는 눈금자 자체, rulerHeight 는 트랙 줄이 시작하는 자리 (= 눈금자 + 보이면 코드 트랙 줄)
    float rulerBand_ = 30.0f;
    float rulerHeight = 30.0f;

    // ---- 코드 트랙 줄 (눈금자 바로 아래) ----
    float chordLaneHeightNow() const { return session_.chordTrackShown() ? theme::density::pick (34.0f, 28.0f) : 0.0f; }
    /** 코드 트랙을 보이고 숨긴 것을 배치에 반영한다. */
    void syncChordLane();
    int chordAt (juce::Point<float>) const;
    void chordLaneDown (const PointerEvent&);
    void showChordLaneMenu (int index, double beat, juce::Point<float> at);
    void paintChordLane (juce::Graphics&);
    int chordDragIndex_ = -1, lastChordIndex_ = -2;
    double chordGrabOffset_ = 0.0, chordDragBeat_ = 0.0;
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

    // ---- 움직임: 줄 미끄러지기, 지운 트랙 헤더·리전이 사라지기, 고른 리전 반짝임 ----
    std::vector<float> rowFrom_;   // 줄마다 옛 자리와의 거리 (픽셀)
    float rowRemain_ = 0.0f;       // 1 → 0
    double rowStartMs_ = 0.0;
    struct HeaderGhost { juce::Rectangle<float> bounds; juce::String name; juce::Colour colour; double startMs; };
    std::vector<HeaderGhost> headerGhosts_;
    struct DrawnClip { te::EditItemID id; juce::Rectangle<float> bounds; juce::Colour colour; };
    std::vector<DrawnClip> drawnClips_;  // 지난번에 그린 리전 (지워진 것을 알아채고 그 자리에서 사라지게)
    struct ClipGhost { juce::Rectangle<float> bounds; juce::Colour colour; double startMs; };
    std::vector<ClipGhost> clipGhosts_;
    int lastClipCount_ = -1;
    std::vector<te::EditItemID> lastSelectedIds_;
    std::vector<std::pair<te::EditItemID, double>> selectFlash_; // 새로 고른 리전과 고른 시각
    struct MotionTimer : juce::Timer
    {
        std::function<void()> tick;
        void timerCallback() override { tick(); }
    } motion_;
    void motionTick();
    void startMotion();
    void detectRemovedClips();
    void noteSelection();
    void paintMotion (juce::Graphics&);
public:
    /** 시험용. */
    int clipGhostCountForTest() const { return (int) clipGhosts_.size(); }
    int headerGhostCountForTest() const { return (int) headerGhosts_.size(); }
    int selectFlashCountForTest() const { return (int) selectFlash_.size(); }
    float rowShiftForTest (int row) const { return trackTop (row) - (rulerHeight + (float) (row * trackHeight_ - scrollY_)); }
    void finishMotionForTest() { rowRemain_ = 0.0f; clipGhosts_.clear(); headerGhosts_.clear(); selectFlash_.clear(); motion_.stopTimer(); layoutHeaders(); }
private:

    double pixelsPerBeat_ = 22.0;
    double scrollBeats_ = 0.0;
    double scrollY_ = 0.0;
    double lastViewHeight_ = 0.0;               // 지난번에 놓을 때 트랙이 보이던 높이
    bool chosenSeen_ = false;                   // 그때 고른 트랙(lastChosen_)이 보이고 있었는지 (트랙이 다 덮여 있으면 덮이기 전)
    te::EditItemID lastChosen_;
    double pushedFrom_ = -1.0, pushedTo_ = 0.0; // 고른 트랙이 보이게 밀어 두었으면: 밀기 전 자리 (-1 = 안 밀었다), 민 자리
    double trackHeight_ = 76.0; // 손가락으로 M·S를 누르기 좋은 높이 (큰 화면은 60)
    bool trackHeightChosen_ = false; // 핀치로 직접 바꿨으면 밀도 기본값을 덮어쓰지 않는다
    int headerWidth_ = 190;
    bool headersFolded_ = false;
public:
    /** 트랙 헤더를 좁게 접는다 (왼쪽 위 칸의 ‹ › 로도). 기기에 기억한다. */
    void setHeadersFolded (bool);
    bool headersFolded() const { return headersFolded_; }
    /** 왼쪽 위 칸 (프로젝트 이름 + 접기 꺾쇠). */
    juce::Rectangle<float> cornerArea() const { return { 0.0f, 0.0f, lanesLeft(), rulerBand_ }; }
    /** 코드 트랙 줄의 왼쪽 머리 칸 (톡 = 코드 트랙 메뉴). */
    juce::Rectangle<float> chordHeaderArea() const { return { 0.0f, rulerBand_, lanesLeft(), rulerHeight - rulerBand_ }; }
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
