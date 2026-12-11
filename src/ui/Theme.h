#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace pd::theme
{

// 기본은 Logic Pro for iPad 원판에 맞춘 어두운 화면.
// 색은 전부 여기서만 정의하고, 화면 코드에서는 역할 이름으로만 쓴다.
// 아래 값은 Logic 스타일이고, apply()가 고른 스타일에 맞게 바꿔 넣는다.
inline juce::Colour background { 0xff1c1c1e }; // 작업 영역 (트랙 레인, 피아노롤)
inline juce::Colour laneSelected { 0xff252528 }; // 선택된 트랙의 레인
inline juce::Colour surface    { 0xff2c2c2e }; // 막대·패널·트랙 헤더
inline juce::Colour raised     { 0xff3a3a3c }; // 버튼·카드
inline juce::Colour raisedHi   { 0xff4a4a4d }; // 눌림·마우스 올림
inline juce::Colour selected   { 0xffe5e5ea }; // 켜진 버튼 바탕 (Logic의 밝은 회색)
inline juce::Colour onSelected { 0xff1c1c1e }; // 켜진 버튼의 글자·아이콘
inline juce::Colour separator  { 0xff0c0c0e }; // 영역 사이 경계선
inline juce::Colour line       { 0xff27272a }; // 옅은 격자
inline juce::Colour lineMid    { 0xff313135 }; // 박 격자
inline juce::Colour lineStrong { 0xff4a4a50 }; // 마디 격자
inline juce::Colour text       { 0xffececf0 };
inline juce::Colour textDim    { 0xff98989f };
inline juce::Colour yellow     { 0xfff4c430 }; // 사이클·솔로
inline juce::Colour blue       { 0xff3a9cff }; // 뮤트·선택 강조
inline juce::Colour red        { 0xffff453a }; // 녹음
inline juce::Colour green      { 0xff4fc15a }; // MIDI 리전 기본색
inline juce::Colour playhead   { 0xffffffff };
inline juce::Colour lcd        { 0xff0b0b0c }; // LCD 바탕
inline juce::Colour lcdText    { 0xfff2f2f2 };
inline juce::Colour lcdEdge    { 0xff2a2a2e }; // LCD 테두리
inline juce::Colour lcdField   { 0xff1d1d20 }; // LCD 안 BPM 칸
inline juce::Colour lcdFieldHi { 0xff2b2b30 };
inline juce::Colour rollWhite  { 0xff242427 }; // 피아노롤 흰 건반 줄
inline juce::Colour rollBlack  { 0xff1c1c1e }; // 피아노롤 검은 건반 줄
inline juce::Colour meterBack  { 0xff0e0e10 };
inline juce::Colour editorBack { 0xff121214 }; // 플러그인 자체 화면 뒤

inline juce::Colour accent      = green;
inline juce::Colour muteOn      = blue;
inline juce::Colour onMute      { 0xffffffff };
inline juce::Colour soloOn      = yellow;
inline juce::Colour meterLow    { 0xff3fd068 };
inline juce::Colour meterHigh   { 0xfff4c430 };

// Material 3 색 역할 (https://m3.material.io/styles/color/roles). Material 스타일에서 컴포넌트가 쓴다.
// 다른 스타일에서는 위의 Logic 색으로 비슷하게 채워 둔다.
inline juce::Colour primary            { 0xffa8c7fa };
inline juce::Colour onPrimary          { 0xff062e6f };
inline juce::Colour primaryContainer   { 0xff0842a0 };
inline juce::Colour onPrimaryContainer { 0xffd3e3fd };
inline juce::Colour secondaryContainer   { 0xff004a77 };
inline juce::Colour onSecondaryContainer { 0xffc2e7ff };
inline juce::Colour tertiaryContainer    { 0xff0f5223 };
inline juce::Colour onTertiaryContainer  { 0xffc4eed0 };
inline juce::Colour surfaceLowest  { 0xff0e0e0e };
inline juce::Colour surfaceLow     { 0xff1b1b1b };
inline juce::Colour surfaceHigh    { 0xff282a2c };
inline juce::Colour surfaceHighest { 0xff333537 };
inline juce::Colour outline        { 0xff8e918f };
inline juce::Colour outlineVariant { 0xff444746 };
inline juce::Colour onBlue   { 0xffffffff }; // blue 위 글자
inline juce::Colour onYellow { 0xff1c1c1e }; // yellow 위 글자
inline juce::Colour onRed    { 0xffffffff }; // red 위 글자

constexpr float radius = 7.0f;

// 디자인 토큰 (docs/DESIGN.md). 화면 코드는 숫자 대신 이 이름을 쓴다.
namespace space  { constexpr int xxs = 2, xs = 4, s = 8, m = 12, l = 16, xl = 24, xxl = 32; }
namespace type   { constexpr float caption = 11.0f, label = 13.0f, body = 15.0f, title = 17.0f, headline = 22.0f; }
// 모서리는 스타일마다 다르다 (Material: 단추는 알약, 카드 16, 시트 28).
namespace corner { inline float control = 6.0f, card = 10.0f, sheet = 14.0f; }
namespace size   { constexpr int touch = 44, control = 36, compact = 30, row = 48, header = 52; }
namespace motion
{
    constexpr int fast = 120, normal = 180;
    /** 감속 곡선 (0..1 → 0..1). */
    inline float ease (float t) { t = juce::jlimit (0.0f, 1.0f, t); const auto u = 1.0f - t; return 1.0f - u * u * u; }
}

/** 화면 스타일. Material(구글 앱 같은 Material 3)이 기본, Logic(아이패드 Logic 느낌), Nothing(흑백 도트). */
enum class Style { material, logic, nothing };

/** 지금 쓰는 스타일. */
Style style();
/** 색과 글꼴을 이 스타일로 바꾼다. 이미 만들어진 화면은 다시 만들어야 다 반영된다. */
void apply (Style);
/** 설정 화면에 보일 이름. */
juce::String styleName (Style);
/** Material 스타일인지 (컴포넌트가 M3 모양으로 그릴지). */
inline bool material() { return style() == Style::material; }

/** Material You: 기기 배경화면에서 뽑은 색 (안드로이드 12+). 톤 값으로 받는다 (0=검정 … 1000=흰색 순서가 아니라
    안드로이드 system_accent1_0..1000 순서: 0이 가장 밝고 1000이 가장 어둡다). 없으면 false. */
struct DynamicPalette
{
    // 각각 [0,10,50,100,200,...,900,1000] 13단계
    juce::Colour accent1[13], accent2[13], accent3[13], neutral1[13], neutral2[13];
};
bool readDynamicPalette (DynamicPalette&);
/** 배경화면 색을 쓸지 (설정). apply 전에 정한다. */
void setUseDynamicColour (bool);
bool usingDynamicColour();

/** M3 상태 레이어: 바탕 위에 글자색을 겹친다 (마우스 올림 8%, 누름 10%). */
inline juce::Colour stateLayer (juce::Colour base, juce::Colour content, bool hover, bool down)
{
    return down ? base.interpolatedWith (content, 0.10f) : hover ? base.interpolatedWith (content, 0.08f) : base;
}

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

/** 세로 격자선. Nothing 스타일에서는 도트 매트릭스처럼 점선으로 그린다. */
void gridLine (juce::Graphics&, float x, float top, float bottom, juce::Colour);

/** 버튼 모양 (둥근 사각형). */
void drawButtonShape (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, bool down, bool enabled = true);

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    /** 테마 색을 다시 읽어 JUCE 기본 위젯 색에 넣는다. (apply() 다음에 부른다) */
    void refresh();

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
    juce::Component* getParentComponentForMenuOptions (const juce::PopupMenu::Options&) override;

    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowTitleFont() override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
};

} // namespace pd::theme
