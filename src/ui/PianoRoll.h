#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <set>
#include "../engine/Session.h"
#include "../input/Actions.h"
#include "../input/PointerInput.h"

namespace pd
{

/** 피아노롤.
    마우스/펜: 빈 곳 드래그 = 노트 그리기, 노트 드래그 = 이동, 오른쪽 끝 = 길이, 우클릭 = 삭제
    터치:      빈 곳 탭 = 노트 추가, 빈 곳 드래그 = 화면 이동, 길게 누르기 = 삭제, 두 손가락 = 이동·확대 */
class PianoRoll : public juce::Component,
                  public ActionTarget,
                  private PointerInput::Listener,
                  private Session::Listener,
                  private juce::Timer
{
public:
    explicit PianoRoll (Session&);
    ~PianoRoll() override;

    /** 테스트에서 터치 입력을 흉내 낼 때 쓴다. */
    PointerInput& pointer() { return pointer_; }
    const std::set<te::MidiNote*>& selectedNotes() const { return selection_; }
    double pixelsPerBeat() const { return pixelsPerBeat_; }
    double rowHeight() const { return rowHeight_; }
    juce::Point<float> pointFor (double beat, int pitch) const { return { beatToX (beat), pitchToY (pitch) + (float) rowHeight_ * 0.5f }; }

    bool perform (Action) override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }
    void mouseMove (const juce::MouseEvent& e) override { pointer_.mouseMove (e); }
    void mouseExit (const juce::MouseEvent&) override { setHovered (nullptr); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { pointer_.mouseWheelMove (e, w); }
    void mouseMagnify (const juce::MouseEvent& e, float s) override { pointer_.mouseMagnify (e, s); }

private:
    enum class Mode { none, move, resize, audition, touchPending, touchPan };

    // PointerInput::Listener
    void pointerDown (const PointerEvent&) override;
    void pointerDrag (const PointerEvent&) override;
    void pointerUp (const PointerEvent&) override;
    void pointerCancel() override;
    void pointerHover (const PointerEvent&) override;
    void contextRequested (const PointerEvent&) override;
    void panZoom (juce::Point<float>, juce::Point<float>, float, float) override;

    void timerCallback() override;
    void editReplaced() override { selectionChanged(); }
    void selectionChanged() override;

    te::MidiList* list() const;
    const juce::Array<te::MidiNote*>& noteArray() const;
    double clipLength() const;
    double localPlayhead() const;
    void scrollToNotes();

    // 좌표 변환
    float beatToX (double beat) const { return keyWidth + (float) ((beat - scrollBeats_) * pixelsPerBeat_); }
    double xToBeat (float x) const { return scrollBeats_ + (x - keyWidth) / pixelsPerBeat_; }
    float pitchToY (int pitch) const { return (float) ((topPitch_ - pitch) * rowHeight_); }
    int yToPitch (float y) const { return juce::jlimit (0, 127, (int) std::floor (topPitch_ - y / rowHeight_ + 1.0)); }
    double snap (double beat) const { return std::round (beat / grid_) * grid_; }
    juce::Rectangle<float> noteBounds (const te::MidiNote&) const;
    te::MidiNote* noteAt (juce::Point<float>) const;
    bool exists (const te::MidiNote*) const;

    void clampView();
    void setHovered (te::MidiNote*);
    void startPreview (int pitch);
    void stopPreview();
    te::MidiNote* addNote (int pitch, double start, double length);
    void deleteNotes (const std::set<te::MidiNote*>&);
    void pruneSelection();
    void nudge (double beats, int semitones);

    static constexpr float keyWidth = 56.0f;

    /** 드래그를 시작할 때의 노트 상태. 끄는 동안은 항상 이 값에서 다시 계산한다. */
    struct Original
    {
        te::MidiNote* note;
        int pitch;
        double start, length;
    };

    Session& session_;
    PointerInput pointer_ { *this };

    // 보기 상태
    double pixelsPerBeat_ = 80.0;
    double rowHeight_ = 20.0;
    double scrollBeats_ = 0.0;
    double topPitch_ = 74.0; // 맨 윗줄에 보이는 음 (실수: 부드러운 스크롤용)
    double grid_ = 0.25;     // 16분음표
    double lastLength_ = 1.0;

    // 편집 상태
    // 노트는 포인터로 가리키되, 되돌리기 뒤에는 exists()로 걸러 낸 것만 쓴다.
    std::set<te::MidiNote*> selection_;
    te::MidiNote* hovered_ = nullptr;
    Mode mode_ = Mode::none;
    PointerEvent downEvent_, lastEvent_;
    std::vector<Original> dragOriginal_;
    te::MidiNote* dragNote_ = nullptr;
    bool dragEdited_ = false;
    bool movedBeyondSlop_ = false;
    int previewPitch_ = -1;
    double lastPlayhead_ = -1.0;
    te::EditItemID shownClip_;
    bool sizedOnce_ = false;
};

} // namespace pd
