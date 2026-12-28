#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <set>
#include "../engine/Session.h"
#include "../input/Actions.h"
#include "../input/PointerInput.h"
#include "../plugins/ArticulationSource.h"
#include "TrimHandle.h"

namespace pd
{

/** 피아노롤.

    편집 모드 (위 메뉴 막대의 기능 버튼)
      Trim     기본. 노트 선택·이동·길이 조절. 노트를 꾹 누르면 소리를 들어 본다.
               선택된 노트를 다시 톡 누르면 바로가기 메뉴.
      Pencil   빈 곳을 누르면 노트 추가(끌면 길이), 노트를 톡 누르면 삭제.
      Brush    빈 곳을 문지르면 격자마다 노트가 칠해진다. 노트를 꾹 누르면 삭제.
      Velocity 노트를 위아래로 끌어 세기를 바꾼다.
    보조 버튼
      Select   누른 노트를 여러 개 고른다. 빈 곳을 끌면 사각형으로 고른다. (키보드 Shift)
      Copy     노트를 끌면 복사된다. (키보드 Alt/Option)
    공통
      눈금자 탭 = 재생 위치 이동, 두 번 탭 = 거기서 재생 / 정지
      두 손가락 = 이동, 핀치 = 확대 (가로·세로 따로)
      마우스: 빈 곳 드래그 = 사각형 선택, 더블클릭·Ctrl+클릭 = 노트 추가, 우클릭 = 메뉴 */
class PianoRoll : public juce::Component,
                  public ActionTarget,
                  private PointerInput::Listener,
                  private Session::Listener,
                  private juce::Timer
{
public:
    enum class Mode { trim, pencil, brush, velocity };

    explicit PianoRoll (Session&);
    ~PianoRoll() override;

    bool perform (Action) override;

    void setMode (Mode m) { mode_ = m; repaint(); }
    Mode mode() const { return mode_; }
    void setSelectModifier (bool on) { selectMod_ = on; }
    void setCopyModifier (bool on) { copyMod_ = on; }
    void setGrid (double beats) { grid_ = beats; repaint(); }
    double grid() const { return grid_; }

    /** 편집할 때마다 하나씩 늘어난다 (보조 버튼이 '잠깐 쓰기'였는지 알아내는 데 쓴다). */
    int editCount() const { return editCount_; }
    /** 자석(박에 맞추기) 켜고 끄기. 퀀타이즈는 따로 그대로 동작한다. */
    void setSnapEnabled (bool on) { snapOn_ = on; }
    bool snapEnabled() const { return snapOn_; }
    void quantizeSelection();
    /** 강제 레가토: 고른 노트(없으면 전부)를 같은 음높이와 상관없이 다음 노트가 시작할 때까지 늘인다. */
    void legatoSelection();
    /** 겹침 줄이기: 같은 음높이에서 뒤 노트와 겹치는 앞 노트를 뒤 노트 시작에서 끊는다. */
    void trimOverlaps();
    /** 노트 음소거 켜고 끄기 (자리는 그대로, 소리만 안 난다). */
    void toggleMuteSelection();

    /** 주법: 고른 노트에 번호를 붙인다 (1부터, 0 = 정하지 않음). 되돌리기 한 번. */
    void setSelectionArticulation (int articulation);
    /** 노트들이 같은 주법이면 그 번호, 섞였으면 -1. */
    int commonArticulation (const std::set<te::MidiNote*>&) const;
    /** 지금 클립 트랙의 악기가 주법을 내놓으면 그것 (Pulse Orchestra 등). */
    ArticulationSource* articulationSource() const;
    /** 지금 열린 리전이 노래하는 트랙의 것인가 (음에 가사를 보인다) */
    bool isSinging() const;
    /** 가사 쓰는 창을 연다: 고른 음에, 없으면 리전 전체에 */
    void editLyrics();
    std::function<void (te::MidiClip&, std::vector<te::MidiNote*>)> onLyrics;
    /** 지금 열린 리전이 드럼 트랙의 것인가 (건반 자리에 드럼 이름을 보인다) */
    bool isDrumTrack() const;

    /** 이 음역이 세로로 꽉 차게 보이도록 확대·이동한다. */
    void showPitchRange (int lowPitch, int highPitch)
    {
        const auto rows = juce::jmax (4, highPitch - lowPitch + 1);
        rowHeight_ = juce::jlimit (8.0, 48.0, (getHeight() - rulerHeight) / (double) rows);
        topPitch_ = highPitch + 1.0;
        clampView();
        repaint();
    }

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }
    void mouseMove (const juce::MouseEvent& e) override { pointer_.mouseMove (e); }
    void mouseExit (const juce::MouseEvent&) override { setHovered (nullptr); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { pointer_.mouseWheelMove (e, w); }
    void mouseMagnify (const juce::MouseEvent& e, float s) override { pointer_.mouseMagnify (e, s); }

    // ---- 테스트용 ----
    PointerInput& pointer() { return pointer_; }
    const std::set<te::MidiNote*>& selectedNotes() const { return selection_; }
    /** 옥타브 버튼: 고른 노트가 있으면 한 옥타브 옮기고, 없으면 보는 음역을 한 옥타브 옮긴다. */
    void octave (int direction);
    double topPitch() const { return topPitch_; }
    double pixelsPerBeat() const { return pixelsPerBeat_; }
    /** 화면 왼쪽 끝에 보이는 박 (리전 안에서의 박). 컨트롤러 레인이 같은 가로 보기를 쓴다. */
    double scrollBeats() const { return scrollBeats_; }
    /** 리전이 보여 주는 구간 (리전 안의 박). 앞을 잘라 낸 리전은 0 보다 뒤에서 시작한다. */
    double clipFromBeats() const { return clipFrom(); }
    double clipEndBeats() const { return clipFrom() + clipLength(); }
    /** 길이 손잡이의 자리 (시험용). 보이지 않으면 빈 네모. */
    juce::Rectangle<float> noteHandle (const te::MidiNote&, trimhandle::End) const;
    juce::Rectangle<float> clipEndHandle() const;
    double playheadInClip() const { return localPlayhead(); }
    /** 컨트롤러 레인에서 두 손가락으로 민 것·핀치를 넘겨받는다 (가로만). */
    void panZoomFromLane (juce::Point<float> centre, float deltaX, float scaleX) { panZoom ({ centre.x, rulerHeight + 1.0f }, { deltaX, 0.0f }, scaleX, 1.0f); }
    double rowHeight() const { return rowHeight_; }
    juce::Point<float> pointFor (double beat, int pitch) const { return { beatToX (beat), pitchToY (pitch) + (float) rowHeight_ * 0.5f }; }
    juce::Point<float> rulerPointFor (double beat) const { return { beatToX (beat), rulerHeight * 0.5f }; }

    // 눈금자: 손가락으로 재생헤드를 잡기 좋게 (36, 촘촘하면 28)
    float rulerHeight = 24.0f;
    bool rulerGrabbedHead_ = false;
    float rulerOffset_ = 0.0f;
    static constexpr float keyWidth = 56.0f;

private:
    static void copyExtras (const te::MidiNote& from, te::MidiNote& to, juce::UndoManager*);
    enum class Drag { none, done, ruler, audition, move, trimEnd, trimStart, brush, velocity, marquee, touchPending, touchPan, openClip, clipEnd };
    enum class Edge { none, start, end };

    // PointerInput::Listener
    void pointerDown (const PointerEvent&) override;
    void pointerDrag (const PointerEvent&) override;
    void pointerUp (const PointerEvent&) override;
    void pointerCancel() override;
    void pointerHover (const PointerEvent&) override;
    void pointerFinished() override { stopPreview(); }
    void contextRequested (const PointerEvent&) override;
    bool longPressBegan (const PointerEvent&) override;
    void panZoom (juce::Point<float>, juce::Point<float>, float, float) override;

    void timerCallback() override;
    void editReplaced() override { selectionChanged(); }
    void selectionChanged() override;

    // 좌표 변환
    float beatToX (double beat) const { return keyWidth + (float) ((beat - scrollBeats_) * pixelsPerBeat_); }
    double xToBeat (float x) const { return scrollBeats_ + (x - keyWidth) / pixelsPerBeat_; }
    float pitchToY (int pitch) const { return rulerHeight + (float) ((topPitch_ - pitch) * rowHeight_); }
    int yToPitch (float y) const { return juce::jlimit (0, 127, (int) std::floor (topPitch_ - (y - rulerHeight) / rowHeight_ + 1.0)); }
    double snap (double beat) const { return grid_ > 0.0 && snapOn_ ? std::round (beat / grid_) * grid_ : beat; }
    double snapDown (double beat) const { return grid_ > 0.0 && snapOn_ ? std::floor (beat / grid_) * grid_ : beat; }
    double minLength() const { return grid_ > 0.0 ? grid_ : 1.0 / 32.0; }

    te::MidiList* list() const;
public:
    /** 고른 노트 묶음을 바로 뒤에 times 번 이어 붙인다 (되돌리기 한 번). */
    void repeatSelection (int times);
    /** 고른 노트(없으면 전부)를 그 근음 · 스케일(scaleList 번호)의 가장 가까운 음으로. 옮긴 수. */
    int scaleQuantize (int root, int scaleIndex);
private:
    const juce::Array<te::MidiNote*>& noteArray() const;
    double clipLength() const;
    /** 리전 안의 박 0 의 편곡 자리. */
    double contentStart() const;
    /** 리전이 시작하는 자리 (리전 안의 박). 보통 0, 앞을 잘라 냈으면 그만큼. */
    double clipFrom() const;
    double localPlayhead() const;
    void placeClip();
    void scrollToNotes();
    void fitClipWidth();

    juce::Rectangle<float> noteBounds (const te::MidiNote&) const;
    te::MidiNote* noteAt (juce::Point<float>) const;
    Edge edgeAt (const te::MidiNote&, juce::Point<float>, PointerKind) const;
    /** 길이 손잡이를 보일 노트: 고른 것이 몇 개면 모두, 많으면 마지막에 만진 것 하나 (수십 개에 다 붙이면 노트가 안 보인다). */
    std::vector<te::MidiNote*> notesWithHandles() const;
    te::MidiNote* noteHandleAt (juce::Point<float>, PointerKind, Edge&) const;
    void paintHandles (juce::Graphics&);
    bool exists (const te::MidiNote*) const;
    void pruneSelection();
    void clampView();
    void setHovered (te::MidiNote*);
    void startPreview (int pitch);
    void stopPreview();
    void beginEdit (const char* name);
    te::MidiNote* addNote (int pitch, double start, double length, int velocity = 100);
    void deleteNotes (const std::set<te::MidiNote*>&);
    void duplicateSelection();
    void nudge (double beats, int semitones);
    void rememberOriginals();
    void showNoteMenu (juce::Point<float>, te::MidiNote*);

    Session& session_;
    PointerInput pointer_ { *this };

    // 보기 상태
    double pixelsPerBeat_ = 80.0;
    double rowHeight_ = 20.0;
    double scrollBeats_ = 0.0;
    double topPitch_ = 74.0;
    double grid_ = 0.25;
    double lastLength_ = 0.25;
    double wantedRowHeight_ = 20.0; // 사람이 벌려서 정한 줄 높이. 낮은 화면에서는 이보다 낮게 보일 수 있다 (scrollToNotes)
    /** 지금 보는 자리. 마지막으로 저절로 맞춘 자리(placed_)와 같으면 아직 사람이 옮기지 않은 것이다 */
    std::array<double, 4> view() const { return { pixelsPerBeat_, rowHeight_, scrollBeats_, topPitch_ }; }
    std::array<double, 4> placed_ = view();
    te::EditItemID shownClip_;

    // 편집 상태
    Mode mode_ = Mode::trim;
    bool selectMod_ = false, copyMod_ = false;
    std::set<te::MidiNote*> selection_;
    te::MidiNote* hovered_ = nullptr;
    Drag drag_ = Drag::none;
    PointerEvent downEvent_, lastEvent_;
    bool moved_ = false;
    bool transactionOpen_ = false;
    bool copyOnDrag_ = false, copiesMade_ = false;
    bool pendingDelete_ = false, tapOnSelected_ = false;
    std::set<te::MidiNote*> marqueeBase_;
    juce::Rectangle<float> marquee_;
    double lastBrushCell_ = -1.0;
    int editCount_ = 0;
    bool snapOn_ = true;
    double hapticBeats_ = 0; // 끌 때 칸이 바뀌면 햅틱
    int hapticPitch_ = 0;

    struct Original
    {
        te::MidiNote* note;
        int pitch, velocity;
        double start, length;
    };
    std::vector<Original> originals_;
    te::MidiNote* dragNote_ = nullptr;
    te::MidiNote* lastTouched_ = nullptr; // 많이 골랐을 때 손잡이가 붙는 노트
    bool holdingHandle_ = false;          // 노트 밖으로 나온 손잡이를 잡았다
    double ghostClipEnd_ = 0.0;           // 리전 끝을 끄는 동안의 새 끝 (리전 안의 박)

    int previewPitch_ = -1;
    double lastPlayhead_ = -1.0;
};

/** 세기를 색으로: 약하면 보라·파랑, 중간 초록·노랑, 세면 주황·빨강 (피아노 롤 노트와 세기 레인이 같이 쓴다). */
juce::Colour velocityColour (int velocity);

} // namespace pd
