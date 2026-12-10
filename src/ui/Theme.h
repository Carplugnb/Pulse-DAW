#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace pd::theme
{

// Logic Pro for iPad 원판에 맞춘 어두운 화면.
// 색은 전부 여기서만 정의하고, 화면 코드에서는 역할 이름으로만 쓴다.
inline const juce::Colour background { 0xff1c1c1e }; // 작업 영역 (트랙 레인, 피아노롤)
inline const juce::Colour laneSelected { 0xff252528 }; // 선택된 트랙의 레인
inline const juce::Colour surface    { 0xff2c2c2e }; // 막대·패널·트랙 헤더
inline const juce::Colour raised     { 0xff3a3a3c }; // 버튼·카드
inline const juce::Colour raisedHi   { 0xff4a4a4d }; // 눌림·마우스 올림
inline const juce::Colour selected   { 0xffe5e5ea }; // 켜진 버튼 바탕 (Logic의 밝은 회색)
inline const juce::Colour onSelected { 0xff1c1c1e }; // 켜진 버튼의 글자·아이콘
inline const juce::Colour separator  { 0xff0c0c0e }; // 영역 사이 경계선
inline const juce::Colour line       { 0xff27272a }; // 옅은 격자
inline const juce::Colour lineMid    { 0xff313135 }; // 박 격자
inline const juce::Colour lineStrong { 0xff4a4a50 }; // 마디 격자
inline const juce::Colour text       { 0xffececf0 };
inline const juce::Colour textDim    { 0xff98989f };
inline const juce::Colour yellow     { 0xfff4c430 }; // 사이클·솔로
inline const juce::Colour blue       { 0xff3a9cff }; // 뮤트·선택 강조
inline const juce::Colour red        { 0xffff453a }; // 녹음
inline const juce::Colour green      { 0xff4fc15a }; // MIDI 리전 기본색
inline const juce::Colour playhead   { 0xffffffff };
inline const juce::Colour lcd        { 0xff0b0b0c }; // LCD 바탕
inline const juce::Colour lcdText    { 0xfff2f2f2 };

inline const juce::Colour accent      = green;
inline const juce::Colour muteOn      = blue;
inline const juce::Colour soloOn      = yellow;
inline const juce::Colour meterLow    { 0xff3fd068 };
inline const juce::Colour meterHigh   { 0xfff4c430 };

constexpr float radius = 7.0f;

/** 손가락으로 누르기 좋은 최소 크기 (Android 권장 48dp에 맞춤). */
constexpr int touchTarget = 44;

/** 본문 글꼴 (Pretendard, iOS 기본 글꼴과 비슷한 산세리프). */
juce::Font font (float height, bool semibold = false);
/** LCD 숫자 글꼴 (고정폭 숫자). */
juce::Font display (float height);
/** 작은 라벨 글꼴. */
juce::Font small (float height, bool semibold = false);

/** 둥근 판 (패널·카드). outline이 투명이면 테두리 없이 칠하기만 한다. */
void drawCard (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, float cornerRadius = radius,
               juce::Colour outline = juce::Colours::transparentBlack);

/** 버튼 모양 (둥근 사각형). */
void drawButtonShape (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, bool down, bool enabled = true);

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    static juce::Typeface::Ptr regularTypeface();
    static juce::Typeface::Ptr semiboldTypeface();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& background,
                               bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                           float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    juce::Font getLabelFont (juce::Label&) override;

    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                            const juce::String& shortcutKeyText, const juce::Drawable* icon,
                            const juce::Colour* textColour) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override;
    int getPopupMenuBorderSize() override { return 4; }

    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowTitleFont() override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
};

} // namespace pd::theme
