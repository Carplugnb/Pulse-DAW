#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace pd::theme
{

// 의미부여증 홈페이지(semanti-symptom.org)와 같은 디자인 언어:
// 분홍 바탕, 흰 카드, 2px 검은 테두리, 아래로 떨어지는 딱딱한 그림자, 알약 버튼, 연두 강조.
// 색은 전부 여기서만 정의하고, 화면 코드에서는 이름으로만 쓴다.
inline const juce::Colour pink   { 0xfff1055a }; // --pink
inline const juce::Colour lime   { 0xffd4ff6e }; // --lime
inline const juce::Colour blush  { 0xfffff0f4 }; // --blush
inline const juce::Colour ink    { 0xff000000 }; // --ink
inline const juce::Colour mute   { 0xff5d5560 }; // --mute
inline const juce::Colour yellow { 0xffffe14d }; // 홈페이지 '소리 켜기' 버튼
inline const juce::Colour white  { 0xffffffff };

// 역할 이름 (예전 코드와의 호환을 위해 남겨 둔 이름 포함)
inline const juce::Colour background  = white;                  // 작업 영역
inline const juce::Colour panel       = blush;                  // 헤더·빈 칸
inline const juce::Colour raised      = white;                  // 버튼 바탕
inline const juce::Colour raisedHover = lime;                   // 버튼에 마우스를 올렸을 때
inline const juce::Colour line        { 0xffeee3e8 };           // 옅은 격자
inline const juce::Colour lineMid     { 0xffd9c9d1 };           // 박 격자
inline const juce::Colour lineStrong  = ink;                    // 테두리
inline const juce::Colour text        = ink;
inline const juce::Colour textDim     = mute;
inline const juce::Colour accent      = pink;
inline const juce::Colour muteOn      = yellow;
inline const juce::Colour soloOn      = lime;
inline const juce::Colour meterLow    { 0xff2fbf71 };
inline const juce::Colour meterHigh   { 0xffffb020 };

constexpr float border = 2.0f;      // 홈페이지 border:2px solid #000
constexpr float shadow = 3.0f;      // 버튼 box-shadow:0 3px 0 #000
constexpr float cardShadow = 6.0f;  // 카드 box-shadow:6px 6px 0 #000
constexpr float radius = 12.0f;

/** 손가락으로 누르기 좋은 최소 크기 (Android 권장 48dp에 맞춤). */
constexpr int touchTarget = 44;

/** 본문 글꼴 (Pretendard). */
juce::Font font (float height, bool semibold = false);
/** 로고·큰 숫자 글꼴 (Unbounded ExtraBold, 영문·숫자만). */
juce::Font display (float height);
/** 작은 라벨 글꼴 (Galmuri11, 영문·숫자만). 한글이 섞이면 font()를 쓴다. */
juce::Font pixel (float height, bool bold = false);

/** 홈페이지 카드: 딱딱한 그림자 → 바탕 → 검은 테두리. offset은 그림자를 오른쪽 아래로 미는 정도. */
void drawCard (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, float cornerRadius = radius,
               juce::Point<float> shadowOffset = { cardShadow, cardShadow }, juce::Colour shadowColour = ink);

/** 알약 버튼 모양. 눌렸으면 그림자 없이 아래로 내려간다. */
void drawPill (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, bool down, bool enabled = true);

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    static juce::Typeface::Ptr regularTypeface();
    static juce::Typeface::Ptr semiboldTypeface();
    static juce::Typeface::Ptr displayTypeface();
    static juce::Typeface::Ptr pixelTypeface();
    static juce::Typeface::Ptr pixelBoldTypeface();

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
