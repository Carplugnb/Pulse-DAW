#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "MenuRoute.h"

namespace pd::theme
{

// 기본은 어두운 화면.
// 색은 전부 여기서만 정의하고, 화면 코드에서는 역할 이름으로만 쓴다.
// 아래 값은 처음 값이고, apply()가 고른 스타일에 맞게 바꿔 넣는다.
inline juce::Colour background { 0xff1c1c1e }; // 작업 영역 (트랙 레인, 피아노롤)
inline juce::Colour laneSelected { 0xff252528 }; // 선택된 트랙의 레인
inline juce::Colour surface    { 0xff2c2c2e }; // 막대·패널·트랙 헤더
inline juce::Colour raised     { 0xff3a3a3c }; // 버튼·카드
inline juce::Colour raisedHi   { 0xff4a4a4d }; // 눌림·마우스 올림
inline juce::Colour selected   { 0xffe5e5ea }; // 켜진 버튼 바탕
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

// Material 3 색 역할 (https://m3.material.io/styles/color/roles). apply()가 채운다.
// 위의 옛 이름(surface·raised·selected …)은 화면 코드가 쓰는 별명이고, 같은 apply()가 M3 역할로 채운다.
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
inline juce::Colour orange   { 0xffff9f0a }; // 입력 듣기 (모니터링)
inline juce::Colour onOrange { 0xff1c1c1e };

constexpr float radius = 7.0f;

// 디자인 토큰 (docs/DESIGN.md). 화면 코드는 숫자 대신 이 이름을 쓴다.
namespace space  { constexpr int xxs = 2, xs = 4, s = 8, m = 12, l = 16, xl = 24, xxl = 32; }
namespace type   { constexpr float caption = 11.0f, label = 13.0f, body = 15.0f, title = 17.0f, headline = 22.0f; }
// 모서리 (Material 3: 단추는 알약, 카드 16, 시트 28).
namespace corner { constexpr float control = 100.0f, chip = 8.0f, card = 16.0f, sheet = 28.0f; }
namespace size   { constexpr int touch = 44, control = 36, compact = 30, row = 48, header = 52; }

/** 화면 밀도. 큰 화면(태블릿·접는 폰 안쪽·데스크톱)은 촘촘하게 해서 접지 않아도 다 보이게,
    작은 화면(폰)은 손가락 크기를 지키고 대신 접기 쉽게 한다.
    MainComponent가 창 크기가 바뀔 때마다 update()를 부르고, 화면 코드는 pick (손가락용, 촘촘)으로 크기를 고른다.
    설정 "화면 밀도"로 자동·촘촘·넉넉을 고를 수 있다. */
namespace density
{
    enum class Mode { automatic, dense, touch };

    inline Mode& mode() { static Mode m = Mode::automatic; return m; }
    inline bool& largeScreen() { static bool l = false; return l; }

    /** 짧은 변 700 이상, 긴 변 1000 이상이면 큰 화면 (8인치 태블릿 1280×800부터). */
    inline bool isLargeScreen (int width, int height)
    {
        return juce::jmin (width, height) >= 700 && juce::jmax (width, height) >= 1000;
    }

    /** 창 크기로 다시 정한다. 바뀌었으면 true. */
    inline bool update (int width, int height)
    {
        const auto before = largeScreen();
        largeScreen() = isLargeScreen (width, height);
        return before != largeScreen();
    }

    /** 마우스로 쓰는 정도 (0 = 손가락, 1 = 마우스). 입력 방식이 바뀌면 화면이 이 값을 천천히 옮겨 부드럽게 바뀐다. */
    inline float& pointerWeight() { static float w = 0.0f; return w; }

    /** 지금 촘촘한 정도 (0..1). 창 크기는 바로, 마우스는 애니메이션으로. */
    inline float weight()
    {
        if (mode() == Mode::dense)
            return 1.0f;
        if (mode() == Mode::touch)
            return 0.0f;
        return juce::jmax (largeScreen() ? 1.0f : 0.0f, pointerWeight());
    }

    inline bool dense() { return weight() >= 0.5f; }

    /** 손가락용 크기와 촘촘한 크기 사이 (바뀌는 동안은 그 사이 값). */
    template <typename T>
    inline T pick (T touchSize, T denseSize)
    {
        const auto w = weight();
        if constexpr (std::is_integral_v<T>)
            return (T) juce::roundToInt ((float) touchSize + (float) (denseSize - touchSize) * w);
        else
            return (T) (touchSize + (denseSize - touchSize) * (T) w);
    }
}
namespace motion
{
    constexpr int fast = 120, normal = 180;
    /** 감속 곡선 (0..1 → 0..1). */
    inline float ease (float t) { t = juce::jlimit (0.0f, 1.0f, t); const auto u = 1.0f - t; return 1.0f - u * u * u; }
}

/** 색과 모서리를 Material 3 값으로 채운다 (배경화면 색을 쓰면 그 팔레트로). 이미 만들어진 화면은 다시 만들어야 다 반영된다. */
void apply();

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
/** 글 속의 굵은 말. font (…, true) 는 라틴 글자만 굵어진다 (한글은 늘 보통 굵기) */
juce::Font strong (float height);
/** LCD 숫자 글꼴 (고정폭 숫자). */
juce::Font display (float height);
/** 작은 라벨 글꼴. */
juce::Font small (float height, bool semibold = false);

/** 둥근 판 (패널·카드). outline이 투명이면 테두리 없이 칠하기만 한다. */
void drawCard (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, float cornerRadius = radius,
               juce::Colour outline = juce::Colours::transparentBlack);

/** 세로 격자선 (1px). */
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
    /** 메뉴 제목: JUCE 기본은 메뉴 글꼴을 굵게(boldened) 해서 기기에서 없는 글꼴 스타일을 찾느라 멈춘다. 우리 SemiBold 로. */
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& background,
                               bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                           float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPosProportional,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    /** 속성 gutterLeft · gutterRight 만큼 손잡이가 다니는 자리를 좁힌다 (그 자리에는 다른 것이 놓인다. 값은 폭을 다 쓴다) */
    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    juce::Font getLabelFont (juce::Label&) override;
    /** 속성 "singleLine" 이 켜진 라벨은 한 줄로, 넘치면 끝을 … 로 (단어 중간에서 줄을 바꾸지 않게) */
    void drawLabel (juce::Graphics&, juce::Label&) override;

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
    void preparePopupMenuWindow (juce::Component&) override;
    /** 메뉴를 앱 화면 안의 부품으로 띄울지 (안드로이드·iOS 기본). 검사에서 데스크톱에서도 켠다. */
   #if JUCE_ANDROID || JUCE_IOS
    static inline bool menusInsideWindow = true;
   #else
    static inline bool menusInsideWindow = false;
   #endif

    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowTitleFont() override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;
};

} // namespace pd::theme

namespace pd::ui
{
/** 모든 길게 누르기·메뉴는 이것으로 띄운다. 시험이 어떤 메뉴가 떴는지(항목·동작)를 보고 고를 수 있게. */
struct MenuSpy
{
    static inline std::function<void (const juce::PopupMenu&)> onShow;
};
inline void showMenu (juce::PopupMenu m, const juce::PopupMenu::Options& options)
{
    if (MenuSpy::onShow)
        MenuSpy::onShow (m);
    // 손가락으로 길게 눌러 연 메뉴는 큰 세부 창으로 (MenuRoute.h 참고)
    if (MenuRoute::routesToSheet() && MenuRoute::sheet (m, MenuRoute::titleFor (options.getTargetComponent())))
        return;
    m.showMenuAsync (options);
}

/** 움직임을 끌지 (자동 시험은 끈다). */
inline bool& animationsEnabled()
{
    static bool on = true;
    return on;
}

/** 화면에 떠 있는지: 안 보이는 그림은 셈하지 않는다. 자동 시험은 창을 띄우지 않아서 늘 떠 있는 것으로 친다. */
inline bool& everythingOnScreen()
{
    static bool on = false;
    return on;
}
inline bool onScreen (const juce::Component& c) { return everythingOnScreen() || c.isShowing(); }

/** 부품 안의 작은 움직임 (스위치 손잡이, 버튼 바탕, 고른 칸): 0..1 값을 감속 곡선으로 옮기며 주인을 다시 그린다.
    움직임이 꺼져 있으면 바로 그 값이 된다. */
class Glide : private juce::Timer
{
public:
    explicit Glide (juce::Component& owner, float initial = 0.0f) : owner_ (owner), value_ (initial), from_ (initial), to_ (initial) {}
    ~Glide() override { stopTimer(); }

    float get() const { return value_; }
    float target() const { return to_; }
    bool running() const { return isTimerRunning(); }

    void snap (float v)
    {
        stopTimer();
        value_ = from_ = to_ = v;
    }

    void set (float target, int durationMs = theme::motion::normal)
    {
        if (juce::approximatelyEqual (target, to_))
            return;
        if (! animationsEnabled() || durationMs <= 0)
        {
            snap (target);
            owner_.repaint();
            return;
        }
        from_ = value_;
        to_ = target;
        durationMs_ = durationMs;
        startMs_ = juce::Time::getMillisecondCounterHiRes();
        startTimer (7);
    }

private:
    void timerCallback() override
    {
        const auto t = (float) ((juce::Time::getMillisecondCounterHiRes() - startMs_) / (double) durationMs_);
        value_ = from_ + (to_ - from_) * theme::motion::ease (t);
        if (t >= 1.0f)
        {
            value_ = to_;
            stopTimer();
        }
        owner_.repaint();
    }

    juce::Component& owner_;
    float value_, from_, to_;
    int durationMs_ = theme::motion::normal;
    double startMs_ = 0.0;
};
} // namespace pd::ui

