#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"
#include "../input/Actions.h"
#include "../input/PointerInput.h"
#include "Icons.h"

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

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }

    /** 이름 바꾸기 · 악기 변경 · 삭제 메뉴. */
    void showMenu();

private:
    void pointerUp (const PointerEvent&) override;
    void contextRequested (const PointerEvent&) override { showMenu(); }

    Session& session_;
    const te::EditItemID id_;
    PointerInput pointer_ { *this };
    juce::Label name_;
    juce::TextButton mute_ { "M" }, solo_ { "S" };
    juce::Slider volume_;
    bool compact_ = false;
};

/** 어레인지(트랙) 화면: 위 눈금자, 왼쪽 트랙 헤더, 오른쪽 클립 레인.

    마우스: 클립 클릭 = 선택, 드래그 = 이동(다른 트랙으로도), 오른쪽 끝 = 길이, 빈 곳 더블클릭 = 새 클립,
            우클릭 = 메뉴, 눈금자 클릭 = 이동, 눈금자 드래그 = 루프 구간
    터치:   탭 = 선택, 클립 끌기 = 이동, 빈 곳 끌기 = 화면 이동, 두 번 탭 = 새 클립, 길게 누르기 = 메뉴, 핀치 = 확대 */
class ArrangeView : public juce::Component,
                    public ActionTarget,
                    private PointerInput::Listener,
                    private Session::Listener,
                    private juce::Timer
{
public:
    explicit ArrangeView (Session&);
    ~ArrangeView() override;

    bool perform (Action) override;

    /** 클립을 두 번 눌렀을 때 (에디터 열기). */
    std::function<void()> onOpenEditor;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }
    void mouseMove (const juce::MouseEvent& e) override { pointer_.mouseMove (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { pointer_.mouseWheelMove (e, w); }
    void mouseMagnify (const juce::MouseEvent& e, float s) override { pointer_.mouseMagnify (e, s); }

    // ---- 테스트용 ----
    PointerInput& pointer() { return pointer_; }
    juce::Point<float> pointFor (double beat, int trackIndex) const;
    juce::Point<float> rulerPointFor (double beat) const { return { beatToX (beat), rulerHeight * 0.5f }; }
    double pixelsPerBeat() const { return pixelsPerBeat_; }
    double scrollBeats() const { return scrollBeats_; }
    int numHeaders() const { return headers_.size(); }
    TrackHeader* header (int i) { return headers_[i]; }
    void showAddTrackMenu();

private:
    enum class Mode { none, done, move, resize, ruler, touchPending, touchPan };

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
    void panZoom (juce::Point<float>, juce::Point<float>, float, float) override;

    // Session::Listener
    void editReplaced() override;
    void selectionChanged() override { repaint(); }

    void timerCallback() override;
    void rebuildHeaders();
    void layoutHeaders();
    void clampView();

    float lanesLeft() const { return (float) headerWidth_; }
    float beatToX (double beat) const { return lanesLeft() + (float) ((beat - scrollBeats_) * pixelsPerBeat_); }
    double xToBeat (float x) const { return scrollBeats_ + (x - lanesLeft()) / pixelsPerBeat_; }
    float trackTop (int index) const { return rulerHeight + (float) (index * trackHeight_ - scrollY_); }
    int trackIndexAt (float y) const { return (int) std::floor ((y - rulerHeight + scrollY_) / trackHeight_); }
    double snapGrid() const { return pixelsPerBeat_ >= 16.0 ? 1.0 : 4.0; }
    juce::Rectangle<float> clipBounds (const te::Clip&, int trackIndex) const;
    Hit hitTest (juce::Point<float>, PointerKind) const;
    void drawClip (juce::Graphics&, const te::Clip&, juce::Rectangle<float>, juce::Colour, bool selected) const;

    static constexpr float rulerHeight = 30.0f;

    Session& session_;
    PointerInput pointer_ { *this };
    juce::OwnedArray<TrackHeader> headers_;
    IconButton addTrack_ { "Add track", icons::Kind::plus };
    juce::Array<te::EditItemID> headerIds_;

    double pixelsPerBeat_ = 22.0;
    double scrollBeats_ = 0.0;
    double scrollY_ = 0.0;
    double trackHeight_ = 68.0;
    int headerWidth_ = 190;

    Mode mode_ = Mode::none;
    PointerEvent downEvent_, lastEvent_;
    bool moved_ = false;
    te::EditItemID dragClipId_;
    double dragOrigStart_ = 0.0, dragOrigLength_ = 0.0;
    int dragOrigTrack_ = 0;
    double ghostStart_ = 0.0, ghostLength_ = 0.0;
    int ghostTrack_ = 0;
    double lastPlayhead_ = -1.0;
};

} // namespace pd
