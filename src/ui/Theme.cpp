#include "Theme.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "BinaryData.h"
#include <map>

namespace pd::theme
{

static juce::Typeface::Ptr load (const void* data, int size)
{
    return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
}

juce::Typeface::Ptr LookAndFeel::regularTypeface()
{
    static auto t = load (BinaryData::PretendardRegular_ttf, BinaryData::PretendardRegular_ttfSize);
    return t;
}

juce::Typeface::Ptr LookAndFeel::semiboldTypeface()
{
    static auto t = load (BinaryData::PretendardSemiBold_ttf, BinaryData::PretendardSemiBold_ttfSize);
    return t;
}

// Nothing 스타일 글꼴 (모두 SIL OFL). 한글이 없으므로 한글은 Pretendard로 이어서 그린다.
static juce::Typeface::Ptr groteskRegular()
{
    static auto t = load (BinaryData::SpaceGroteskRegular_ttf, BinaryData::SpaceGroteskRegular_ttfSize);
    return t;
}

static juce::Typeface::Ptr groteskSemibold()
{
    static auto t = load (BinaryData::SpaceGroteskSemiBold_ttf, BinaryData::SpaceGroteskSemiBold_ttfSize);
    return t;
}

static juce::Typeface::Ptr monoRegular()
{
    static auto t = load (BinaryData::SpaceMonoRegular_ttf, BinaryData::SpaceMonoRegular_ttfSize);
    return t;
}

static juce::Typeface::Ptr monoBold()
{
    static auto t = load (BinaryData::SpaceMonoBold_ttf, BinaryData::SpaceMonoBold_ttfSize);
    return t;
}

static juce::Typeface::Ptr dotMatrix()
{
    static auto t = load (BinaryData::DotoBold_ttf, BinaryData::DotoBold_ttfSize);
    return t;
}

// Material 스타일 글꼴: Google Sans Flex (SIL OFL). 라틴만 넣었으므로 한글은 Pretendard로 이어서 그린다.
static juce::Typeface::Ptr sansRegular()
{
    static auto t = load (BinaryData::GoogleSansFlexRegular_ttf, BinaryData::GoogleSansFlexRegular_ttfSize);
    return t;
}

static juce::Typeface::Ptr sansMedium()
{
    static auto t = load (BinaryData::GoogleSansFlexMedium_ttf, BinaryData::GoogleSansFlexMedium_ttfSize);
    return t;
}

static juce::Typeface::Ptr sansDisplay()
{
    static auto t = load (BinaryData::GoogleSansFlexDisplay_ttf, BinaryData::GoogleSansFlexDisplay_ttfSize);
    return t;
}

static Style currentStyle = Style::material;
static bool useDynamic = true;

Style style() { return currentStyle; }

void setUseDynamicColour (bool on) { useDynamic = on; }
bool usingDynamicColour() { return useDynamic; }

juce::String styleName (Style s)
{
    switch (s)
    {
        case Style::nothing: return juce::String::fromUTF8 ("Nothing (흑백 도트)");
        case Style::logic:   return "Logic";
        case Style::material: break;
    }
    return juce::String::fromUTF8 ("Material (기본)");
}

/** 한글처럼 이 글꼴에 없는 글자는 Pretendard로 그린다. */
static juce::Font withHangul (juce::Typeface::Ptr t, float height)
{
    // Pretendard가 이름으로 찾히려면 한 번은 등록돼 있어야 한다.
    (void) LookAndFeel::regularTypeface();
    (void) LookAndFeel::semiboldTypeface();
    return juce::Font (juce::FontOptions (t).withHeight (height).withFallbacks ({ "Pretendard" }));
}

juce::Font font (float height, bool semibold)
{
    if (currentStyle == Style::material)
        return withHangul (semibold ? sansMedium() : sansRegular(), height);
    if (currentStyle == Style::nothing)
        return withHangul (semibold ? groteskSemibold() : groteskRegular(), height);

    return juce::Font (juce::FontOptions (semibold ? LookAndFeel::semiboldTypeface() : LookAndFeel::regularTypeface())
                           .withHeight (height));
}

juce::Font display (float height)
{
    // Nothing은 LCD 숫자를 도트 매트릭스로 쓴다.
    if (currentStyle == Style::nothing)
        return withHangul (dotMatrix(), height * 1.08f).withExtraKerningFactor (0.04f);
    if (currentStyle == Style::material)
        return withHangul (sansDisplay(), height * 1.04f);

    return font (height, true).withExtraKerningFactor (0.02f);
}

juce::Font small (float height, bool semibold)
{
    // 작은 라벨은 Nothing에서 고정폭 Space Mono (숫자·마디 번호가 기계처럼 정렬된다).
    if (currentStyle == Style::nothing)
        return withHangul (semibold ? monoBold() : monoRegular(), height * 0.94f);

    return font (height, semibold);
}

namespace
{
    juce::Colour mix (juce::Colour a, juce::Colour b, float t) { return a.interpolatedWith (b, t); }

    /** M3 어두운 색 구성: 배경화면 색(있으면) 또는 구글 앱 기본(파랑). */
    void applyMaterial()
    {
        DynamicPalette p;
        juce::Colour surfaceTone6, surfaceTone12;
        juce::Colour onSurface, onSurfaceVariant;
        if (useDynamic && readDynamicPalette (p))
        {
            // 안드로이드 단계 N = M3 톤 (1000-N)/10. 인덱스: 0:0 1:10 2:50 3:100 4:200 … 11:900 12:1000
            primary              = p.accent1[4];   // 톤 80
            onPrimary            = p.accent1[10];  // 톤 20
            primaryContainer     = p.accent1[9];   // 톤 30
            onPrimaryContainer   = p.accent1[3];   // 톤 90
            secondaryContainer   = p.accent2[9];
            onSecondaryContainer = p.accent2[3];
            tertiaryContainer    = p.accent3[9];
            onTertiaryContainer  = p.accent3[3];
            surfaceLowest  = mix (p.neutral1[12], p.neutral1[11], 0.4f); // 톤 4
            surfaceTone6   = mix (p.neutral1[12], p.neutral1[11], 0.6f);
            surfaceLow     = p.neutral1[11];                              // 톤 10
            surfaceTone12  = mix (p.neutral1[11], p.neutral1[10], 0.2f);
            surfaceHigh    = mix (p.neutral1[11], p.neutral1[10], 0.7f);  // 톤 17
            surfaceHighest = mix (p.neutral1[10], p.neutral1[9], 0.2f);   // 톤 22
            onSurface        = p.neutral1[3];
            onSurfaceVariant = p.neutral2[4];
            outline          = p.neutral2[6];
            outlineVariant   = p.neutral2[9];
        }
        else
        {
            // 구글 앱(Gmail·Drive) 어두운 화면의 기본값
            primary              = juce::Colour (0xffa8c7fa);
            onPrimary            = juce::Colour (0xff062e6f);
            primaryContainer     = juce::Colour (0xff0842a0);
            onPrimaryContainer   = juce::Colour (0xffd3e3fd);
            secondaryContainer   = juce::Colour (0xff004a77);
            onSecondaryContainer = juce::Colour (0xffc2e7ff);
            tertiaryContainer    = juce::Colour (0xff0f5223);
            onTertiaryContainer  = juce::Colour (0xffc4eed0);
            surfaceLowest  = juce::Colour (0xff0e0e0e);
            surfaceTone6   = juce::Colour (0xff131314);
            surfaceLow     = juce::Colour (0xff1b1b1b);
            surfaceTone12  = juce::Colour (0xff1e1f20);
            surfaceHigh    = juce::Colour (0xff282a2c);
            surfaceHighest = juce::Colour (0xff333537);
            onSurface        = juce::Colour (0xffe3e3e3);
            onSurfaceVariant = juce::Colour (0xffc4c7c5);
            outline          = juce::Colour (0xff8e918f);
            outlineVariant   = juce::Colour (0xff444746);
        }

        background   = surfaceTone6;
        laneSelected = surfaceLow;
        surface      = surfaceTone12;
        raised       = surfaceHighest;
        raisedHi     = mix (surfaceHighest, onSurface, 0.12f);
        selected     = secondaryContainer;
        onSelected   = onSecondaryContainer;
        separator    = surfaceTone6;
        line         = mix (surfaceTone6, outlineVariant, 0.35f);
        lineMid      = mix (surfaceTone6, outlineVariant, 0.6f);
        lineStrong   = outlineVariant;
        text         = onSurface;
        textDim      = onSurfaceVariant.interpolatedWith (outline, 0.35f);
        yellow       = juce::Colour (0xfffdd663); // Google Yellow 300
        onYellow     = juce::Colour (0xff3c2f00);
        blue         = primary;
        onBlue       = onPrimary;
        red          = juce::Colour (0xfff28b82); // Google Red 300
        onRed        = juce::Colour (0xff601410);
        green        = juce::Colour (0xff81c995); // Google Green 300
        playhead     = onSurface;
        lcd          = surfaceHigh;
        lcdText      = onSurface;
        lcdEdge      = surfaceHigh;
        lcdField     = surfaceHighest;
        lcdFieldHi   = secondaryContainer;
        rollWhite    = surfaceLow;
        rollBlack    = surfaceTone6;
        meterBack    = surfaceLowest;
        meterLow     = green;
        meterHigh    = yellow;
        editorBack   = surfaceLowest;
        muteOn       = primary;
        onMute       = onPrimary;
        soloOn       = yellow;

        corner::control = 100.0f; // 알약 (높이의 절반으로 잘린다)
        corner::card    = 16.0f;
        corner::sheet   = 28.0f;
    }

    /** Logic·Nothing에서도 M3 역할을 비슷한 색으로 채운다. */
    void fillMaterialRolesFromLegacy()
    {
        primary = blue; onPrimary = juce::Colours::white;
        primaryContainer = blue.darker (0.6f); onPrimaryContainer = text;
        secondaryContainer = selected; onSecondaryContainer = onSelected;
        tertiaryContainer = green.darker (0.6f); onTertiaryContainer = text;
        surfaceLowest = background.darker (0.3f); surfaceLow = background; surfaceHigh = raised; surfaceHighest = raisedHi;
        outline = textDim; outlineVariant = lineStrong;
        onBlue = juce::Colours::white; onRed = juce::Colours::white; onYellow = onSelected;
        corner::control = 6.0f; corner::card = 10.0f; corner::sheet = 14.0f;
    }
}

void apply (Style s)
{
    currentStyle = s;

    if (s == Style::material)
    {
        applyMaterial();
        accent = green;
        return;
    }

    if (s == Style::nothing)
    {
        // OLED 검정 바탕, 얇은 밝은 선으로 나누고, 강조는 빨강 하나만.
        background   = juce::Colour (0xff000000);
        laneSelected = juce::Colour (0xff0e0e0e);
        surface      = juce::Colour (0xff0a0a0a);
        raised       = juce::Colour (0xff1c1c1c);
        raisedHi     = juce::Colour (0xff2c2c2c);
        selected     = juce::Colour (0xffffffff);
        onSelected   = juce::Colour (0xff000000);
        separator    = juce::Colour (0xff262626);
        line         = juce::Colour (0xff1e1e1e);
        lineMid      = juce::Colour (0xff383838);
        lineStrong   = juce::Colour (0xff4a4a4a);
        text         = juce::Colour (0xffffffff);
        textDim      = juce::Colour (0xff8c8c8c);
        yellow       = juce::Colour (0xffe8e8e8);
        blue         = juce::Colour (0xffd71921);
        red          = juce::Colour (0xffd71921);
        green        = juce::Colour (0xff4fc15a);
        playhead     = juce::Colour (0xffd71921);
        lcd          = juce::Colour (0xff000000);
        lcdText      = juce::Colour (0xffffffff);
        muteOn       = juce::Colour (0xff4a4a4a);
        onMute       = juce::Colour (0xffffffff);
        soloOn       = juce::Colour (0xffffffff);
        meterLow     = juce::Colour (0xffe8e8e8);
        meterHigh    = juce::Colour (0xffd71921);
        lcdEdge      = juce::Colour (0xff333333);
        lcdField     = juce::Colour (0xff111111);
        lcdFieldHi   = juce::Colour (0xff262626);
        rollWhite    = juce::Colour (0xff0b0b0b);
        rollBlack    = juce::Colour (0xff000000);
        meterBack    = juce::Colour (0xff141414);
        editorBack   = juce::Colour (0xff000000);
    }
    else
    {
        background   = juce::Colour (0xff1c1c1e);
        laneSelected = juce::Colour (0xff252528);
        surface      = juce::Colour (0xff2c2c2e);
        raised       = juce::Colour (0xff3a3a3c);
        raisedHi     = juce::Colour (0xff4a4a4d);
        selected     = juce::Colour (0xffe5e5ea);
        onSelected   = juce::Colour (0xff1c1c1e);
        separator    = juce::Colour (0xff0c0c0e);
        line         = juce::Colour (0xff27272a);
        lineMid      = juce::Colour (0xff313135);
        lineStrong   = juce::Colour (0xff4a4a50);
        text         = juce::Colour (0xffececf0);
        textDim      = juce::Colour (0xff98989f);
        yellow       = juce::Colour (0xfff4c430);
        blue         = juce::Colour (0xff3a9cff);
        red          = juce::Colour (0xffff453a);
        green        = juce::Colour (0xff4fc15a);
        playhead     = juce::Colour (0xffffffff);
        lcd          = juce::Colour (0xff0b0b0c);
        lcdText      = juce::Colour (0xfff2f2f2);
        muteOn       = blue;
        onMute       = juce::Colour (0xffffffff);
        soloOn       = yellow;
        meterLow     = juce::Colour (0xff3fd068);
        meterHigh    = juce::Colour (0xfff4c430);
        lcdEdge      = juce::Colour (0xff2a2a2e);
        lcdField     = juce::Colour (0xff1d1d20);
        lcdFieldHi   = juce::Colour (0xff2b2b30);
        rollWhite    = juce::Colour (0xff242427);
        rollBlack    = juce::Colour (0xff1c1c1e);
        meterBack    = juce::Colour (0xff0e0e10);
        editorBack   = juce::Colour (0xff121214);
    }

    accent = green;
    fillMaterialRolesFromLegacy();
}

void drawCard (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, float cornerRadius, juce::Colour outline)
{
    g.setColour (fill);
    g.fillRoundedRectangle (r, cornerRadius);
    if (! outline.isTransparent())
    {
        g.setColour (outline);
        g.drawRoundedRectangle (r.reduced (0.5f), cornerRadius, 1.0f);
    }
}

void gridLine (juce::Graphics& g, float x, float top, float bottom, juce::Colour c)
{
    if (currentStyle != Style::nothing)
    {
        g.setColour (c);
        g.fillRect (x, top, 1.0f, bottom - top);
        return;
    }

    // 점 1px + 빈칸 4px. 점을 한 목록으로 모아 한 번에 채운다 (점마다 그리기보다 빠르다).
    constexpr float pitch = 5.0f;
    const auto px = std::round (x);
    const auto clip = g.getClipBounds().toFloat();
    if (px + 1.0f <= clip.getX() || px >= clip.getRight())
        return; // 다시 그리는 영역 밖 (재생 막대만 다시 그릴 때 등)
    top = juce::jmax (top, clip.getY() - pitch);
    bottom = juce::jmin (bottom, clip.getBottom() + pitch);
    juce::RectangleList<float> dots;
    dots.ensureStorageAllocated ((int) ((bottom - top) / pitch) + 2);
    for (auto y = std::ceil (top / pitch) * pitch; y < bottom; y += pitch)
        dots.addWithoutMerging ({ px, y, 1.0f, 1.0f });
    g.setColour (c);
    g.fillRectList (dots);
}

void drawButtonShape (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, bool down, bool enabled)
{
    if (currentStyle == Style::material)
    {
        // M3: 알약 모양, 누르면 글자색 10% 상태 레이어, 꺼지면 12% 불투명도
        auto c = down ? stateLayer (fill, text, false, true) : fill;
        if (! enabled)
            c = text.withAlpha (0.12f);
        g.setColour (c);
        g.fillRoundedRectangle (r.reduced (1.0f), r.reduced (1.0f).getHeight() * 0.5f);
        return;
    }
    const auto corner = juce::jmin (r.getHeight() * 0.5f, 8.0f);
    auto c = down ? fill.brighter (0.12f) : fill;
    if (! enabled)
        c = c.withMultipliedAlpha (0.5f);
    g.setColour (c);
    g.fillRoundedRectangle (r.reduced (1.0f), corner);
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    refresh();
    setDefaultSansSerifTypeface (regularTypeface());
}

void LookAndFeel::refresh()
{
    auto scheme = getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, background);
    scheme.setUIColour (ColourScheme::widgetBackground, raised);
    scheme.setUIColour (ColourScheme::menuBackground, surface);
    scheme.setUIColour (ColourScheme::outline, lineStrong);
    scheme.setUIColour (ColourScheme::defaultText, text);
    scheme.setUIColour (ColourScheme::defaultFill, blue);
    scheme.setUIColour (ColourScheme::highlightedText, juce::Colours::white);
    scheme.setUIColour (ColourScheme::highlightedFill, blue);
    scheme.setUIColour (ColourScheme::menuText, text);
    setColourScheme (scheme);

    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::DocumentWindow::backgroundColourId, background);
    setColour (juce::TextButton::buttonColourId, raised);
    setColour (juce::TextButton::buttonOnColourId, selected);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, onSelected);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::thumbColourId, selected);
    setColour (juce::Slider::trackColourId, textDim);
    setColour (juce::Slider::backgroundColourId, raised);
    setColour (juce::Slider::rotarySliderFillColourId, blue);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::BubbleComponent::backgroundColourId, surface);
    setColour (juce::BubbleComponent::outlineColourId, lineStrong);
    setColour (juce::PopupMenu::backgroundColourId, surface);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, blue);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::headerTextColourId, textDim);
    setColour (juce::TextEditor::backgroundColourId, raised);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, blue);
    setColour (juce::TextEditor::highlightColourId, blue.withAlpha (0.5f));
    setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    setColour (juce::CaretComponent::caretColourId, blue);
    setColour (juce::ListBox::backgroundColourId, surface);
    setColour (juce::ScrollBar::thumbColourId, raisedHi);
    setColour (juce::AlertWindow::backgroundColourId, surface);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::AlertWindow::outlineColourId, lineStrong);
    setColour (juce::TooltipWindow::backgroundColourId, raised);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, raised);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, textDim);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::ToggleButton::tickColourId, text);
    setColour (juce::ToggleButton::tickDisabledColourId, textDim);
    setColour (juce::GroupComponent::outlineColourId, lineStrong);
    setColour (juce::GroupComponent::textColourId, text);
    setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffe9e9ec));
    setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff18181a));
    setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff8a8a90));
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, blue.withAlpha (0.8f));
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, blue.withAlpha (0.25f));
    setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);

    if (style() == Style::material)
    {
        setColour (juce::PopupMenu::backgroundColourId, surfaceHigh);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, text.withAlpha (0.10f));
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::TextEditor::backgroundColourId, surfaceHigh);
        setColour (juce::TextEditor::highlightColourId, primary.withAlpha (0.4f));
        setColour (juce::TextEditor::highlightedTextColourId, text);
        setColour (juce::CaretComponent::caretColourId, primary);
        setColour (juce::TextEditor::focusedOutlineColourId, primary);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xffe3e3e3)); // M3 plain tooltip: inverse surface
        setColour (juce::TooltipWindow::textColourId, juce::Colour (0xff303030));
        setColour (juce::Slider::thumbColourId, primary);
        setColour (juce::Slider::backgroundColourId, secondaryContainer);
        setColour (juce::Slider::rotarySliderFillColourId, primary);
        setColour (juce::AlertWindow::backgroundColourId, surfaceHigh);
        setColour (juce::ListBox::backgroundColourId, surface);
        setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffe3e3e3));
        setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff1f1f1f));
        setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff8e918f));
        setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, primary.withAlpha (0.85f));
        setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, primary.withAlpha (0.25f));
    }

    if (style() == Style::nothing)
    {
        // 빨강 위 흰 글자 / 흰 건반 대신 밝은 회색
        setColour (juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour (0xffe6e6e6));
        setColour (juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour (0xff000000));
        setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour (0xff5a5a5a));
    }
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
    {
        // 기본 글꼴은 한글이 있는 Pretendard (Google Sans Flex는 theme::font()로 한글 대체와 함께 쓴다)
        return f.isBold() ? semiboldTypeface() : regularTypeface();
    }

    return LookAndFeel_V4::getTypefaceForFont (f);
}

juce::Component* LookAndFeel::getParentComponentForMenuOptions (const juce::PopupMenu::Options& o)
{
   #if JUCE_ANDROID || JUCE_IOS
    // 안드로이드에서 메뉴를 따로 창으로 띄우면 창을 만드는 데 눈에 띄게 걸린다 (메뉴 뒤 동작이 굼떠 보임).
    // 앱 화면 안의 부품으로 띄워 바로 열리게 한다.
    if (auto* p = o.getParentComponent())
        return p;
    if (auto* t = o.getTargetComponent())
        return t->getTopLevelComponent();
   #endif
    return o.getParentComponent();
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                        bool highlighted, bool down)
{
    auto fill = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : bg;
    if (currentStyle == Style::material)
    {
        // 글자 버튼(바탕 없음)은 상태 레이어만, 나머지는 바탕 위에 상태 레이어
        if (fill.isTransparent())
        {
            if ((down || highlighted) && b.isEnabled())
            {
                g.setColour (text.withAlpha (down ? 0.10f : 0.08f));
                const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            }
            return;
        }
        if (highlighted && ! down && b.isEnabled())
            fill = stateLayer (fill, text, true, false);
        drawButtonShape (g, b.getLocalBounds().toFloat(), fill, down, b.isEnabled());
        return;
    }
    if (highlighted && ! b.getToggleState() && b.isEnabled() && fill == raised)
        fill = raisedHi;
    // 바탕 없는 버튼(ghost)은 누를 때만 판이 보인다
    if (fill.isTransparent() && (down || highlighted) && b.isEnabled())
        fill = raised;

    drawButtonShape (g, b.getLocalBounds().toFloat(), fill, down, b.isEnabled());
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    if (currentStyle == Style::material)
        return font (juce::jlimit (12.5f, 15.0f, (float) buttonHeight * 0.38f), true); // M3 Label Large: 14 Medium
    return font (juce::jlimit (12.0f, 15.0f, (float) buttonHeight * 0.38f), true);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    juce::ignoreUnused (down);
    auto area = b.getLocalBounds();

    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : (currentStyle == Style::material ? 0.38f : 0.4f)));
    g.drawFittedText (b.getButtonText(), area.reduced (6, 1), juce::Justification::centred, 1, 0.7f);
}

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                    float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style,
                                    juce::Slider& s)
{
    juce::ignoreUnused (minSliderPos, maxSliderPos);

    if (style == juce::Slider::LinearBar)
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        const auto rad = currentStyle == Style::material ? r.getHeight() * 0.5f : 6.0f;
        g.setColour (s.findColour (juce::Slider::backgroundColourId));
        g.fillRoundedRectangle (r, rad);
        g.setColour (s.findColour (juce::Slider::trackColourId));
        g.fillRoundedRectangle (r.withRight (sliderPos), rad);
        return;
    }

    const auto vertical = s.isVertical();
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);

    if (currentStyle == Style::material)
    {
        // M3 Expressive 슬라이더: 굵은 둥근 트랙 두 토막 + 세로 막대 손잡이, 손잡이 양옆은 6px 띄운다
        const auto across = vertical ? r.getWidth() : r.getHeight();
        const auto thick = juce::jlimit (4.0f, 16.0f, across * 0.4f);
        const auto gap = 6.0f, handleW = 4.0f;
        const auto handleLen = juce::jmin (across - 2.0f, thick + 20.0f);
        auto track = vertical ? r.withSizeKeepingCentre (thick, r.getHeight()) : r.withSizeKeepingCentre (r.getWidth(), thick);
        const auto rad = thick * 0.5f;
        const auto activeColour = s.findColour (juce::Slider::trackColourId) == textDim ? primary : s.findColour (juce::Slider::trackColourId);
        if (vertical)
        {
            auto active = track.withTop (juce::jmin (track.getBottom(), sliderPos + gap));
            auto inactive = track.withBottom (juce::jmax (track.getY(), sliderPos - gap));
            g.setColour (secondaryContainer);
            if (inactive.getHeight() > 0.0f) g.fillRoundedRectangle (inactive, juce::jmin (rad, inactive.getHeight() * 0.5f));
            g.setColour (activeColour);
            if (active.getHeight() > 0.0f) g.fillRoundedRectangle (active, juce::jmin (rad, active.getHeight() * 0.5f));
            g.fillRoundedRectangle (juce::Rectangle<float> (handleLen, handleW).withCentre ({ r.getCentreX(), sliderPos }), 2.0f);
        }
        else
        {
            auto active = track.withRight (juce::jmax (track.getX(), sliderPos - gap));
            auto inactive = track.withLeft (juce::jmin (track.getRight(), sliderPos + gap));
            g.setColour (secondaryContainer);
            if (inactive.getWidth() > 0.0f) g.fillRoundedRectangle (inactive, juce::jmin (rad, inactive.getWidth() * 0.5f));
            g.setColour (activeColour);
            if (active.getWidth() > 0.0f) g.fillRoundedRectangle (active, juce::jmin (rad, active.getWidth() * 0.5f));
            g.fillRoundedRectangle (juce::Rectangle<float> (handleW, handleLen).withCentre ({ sliderPos, r.getCentreY() }), 2.0f);
        }
        return;
    }

    const auto thickness = 4.0f;

    auto track = vertical ? r.withSizeKeepingCentre (thickness, r.getHeight())
                          : r.withSizeKeepingCentre (r.getWidth(), thickness);
    g.setColour (s.findColour (juce::Slider::backgroundColourId));
    g.fillRoundedRectangle (track, 2.0f);
    auto filled = vertical ? track.withTop (sliderPos) : track.withRight (sliderPos);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.fillRoundedRectangle (filled, 2.0f);

    // Logic 페이더처럼 납작한 손잡이
    const auto thumb = vertical ? juce::Rectangle<float> (0, 0, juce::jmin (r.getWidth() - 2.0f, 30.0f), 12.0f).withCentre ({ r.getCentreX(), sliderPos })
                                : juce::Rectangle<float> (0, 0, 12.0f, juce::jmin (r.getHeight() - 4.0f, 20.0f)).withCentre ({ sliderPos, r.getCentreY() });
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (thumb.translated (0.0f, 1.0f), 3.0f);
    g.setColour (s.findColour (juce::Slider::thumbColourId));
    g.fillRoundedRectangle (thumb, 3.0f);
    g.setColour (raised);
    if (vertical)
        g.fillRect (thumb.withSizeKeepingCentre (thumb.getWidth() - 8.0f, 1.5f));
    else
        g.fillRect (thumb.withSizeKeepingCentre (1.5f, thumb.getHeight() - 8.0f));
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                    float startAngle, float endAngle, juce::Slider& s)
{
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (4.0f);
    const auto size = juce::jmin (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (size, size).translated (0.0f, -1.0f);
    const auto centre = r.getCentre();
    const auto radius = size * 0.5f;
    const auto angle = startAngle + pos * (endAngle - startAngle);
    const auto mid = (startAngle + endAngle) * 0.5f;

    if (currentStyle == Style::material)
    {
        // M3: 굵은 둥근 끝 고리 (트랙 secondaryContainer, 값 primary) + 가운데 판과 점
        const auto stroke = juce::jlimit (3.0f, 6.0f, size * 0.09f);
        juce::Path track, value;
        track.addCentredArc (centre.x, centre.y, radius - stroke, radius - stroke, 0.0f, startAngle, endAngle, true);
        g.setColour (secondaryContainer);
        g.strokePath (track, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const auto bipolar = s.isSymmetricSkew() || s.getMinimum() < 0.0;
        value.addCentredArc (centre.x, centre.y, radius - stroke, radius - stroke, 0.0f,
                             bipolar ? juce::jmin (mid, angle) : startAngle, bipolar ? juce::jmax (mid, angle) : angle, true);
        const auto fillColour = s.findColour (juce::Slider::rotarySliderFillColourId);
        g.setColour (fillColour == blue ? primary : fillColour);
        g.strokePath (value, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const auto inner = r.reduced (stroke * 2.0f + 2.0f);
        g.setColour (surfaceHighest);
        g.fillEllipse (inner);
        g.setColour (text);
        const auto dot = centre.getPointOnCircumference (inner.getWidth() * 0.5f - 5.0f, angle);
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (dot));
        return;
    }

    // 바깥 고리 (값 표시) + 안쪽 손잡이
    juce::Path ring;
    ring.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, endAngle, true);
    g.setColour (raised);
    g.strokePath (ring, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valueArc;
    valueArc.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f,
                            s.isSymmetricSkew() || s.getMinimum() < 0.0 ? juce::jmin (mid, angle) : startAngle,
                            s.isSymmetricSkew() || s.getMinimum() < 0.0 ? juce::jmax (mid, angle) : angle, true);
    g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
    g.strokePath (valueArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto knob = r.reduced (6.0f);
    g.setColour (juce::Colour (0xff505055));
    g.fillEllipse (knob);
    g.setColour (juce::Colour (0xff3a3a3e));
    g.fillEllipse (knob.reduced (2.0f));
    g.setColour (text);
    g.drawLine ({ centre.getPointOnCircumference (knob.getWidth() * 0.12f, angle),
                  centre.getPointOnCircumference (knob.getWidth() * 0.5f - 3.0f, angle) }, 2.0f);
}

juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (small (12.0f));
    l->setColour (juce::Label::textColourId, s.findColour (juce::Slider::textBoxTextColourId));
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return l;
}

juce::Font LookAndFeel::getLabelFont (juce::Label& l)
{
    const auto& f = l.getFont();
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
        return font (f.getHeight(), f.isBold());

    return f;
}

juce::Font LookAndFeel::getPopupMenuFont()
{
    return font (currentStyle == Style::material ? 15.0f : 16.0f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    if (currentStyle == Style::material)
    {
        g.fillAll (surfaceHigh); // M3 메뉴: surface container, 모서리 4
        g.setColour (outlineVariant.withAlpha (0.5f));
        g.drawRect (0, 0, width, height, 1);
        return;
    }
    g.fillAll (surface);
    g.setColour (lineStrong);
    g.drawRect (0, 0, width, height, 1);
}

void LookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                     bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& itemText,
                                     const juce::String& shortcutKeyText, const juce::Drawable* icon,
                                     const juce::Colour* textColour)
{
    if (isSeparator)
    {
        g.setColour (lineStrong);
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 1));
        return;
    }

    auto r = area.reduced (4, 2);
    if (currentStyle == Style::material)
    {
        // M3 메뉴 항목: 누름·올림은 상태 레이어, 고른 항목은 secondaryContainer + 체크
        if (isTicked)
        {
            g.setColour (secondaryContainer);
            g.fillRoundedRectangle (r.toFloat(), 12.0f);
        }
        if (isHighlighted && isActive)
        {
            g.setColour (text.withAlpha (0.10f));
            g.fillRoundedRectangle (r.toFloat(), 12.0f);
        }
        g.setColour (textColour != nullptr ? *textColour
                                           : (! isActive ? text.withAlpha (0.38f) : isTicked ? onSecondaryContainer : text));
        g.setFont (getPopupMenuFont());
        auto textArea = r.reduced (12, 0);
        if (isTicked)
        {
            auto box = textArea.removeFromLeft (20).toFloat().withSizeKeepingCentre (14.0f, 14.0f);
            juce::Path tick;
            tick.startNewSubPath (box.getX() + 1.0f, box.getCentreY());
            tick.lineTo (box.getX() + 5.5f, box.getBottom() - 2.0f);
            tick.lineTo (box.getRight(), box.getY() + 2.0f);
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            textArea.removeFromLeft (6);
        }
        if (hasSubMenu)
        {
            const auto arrow = textArea.removeFromRight (14).toFloat().withSizeKeepingCentre (6.0f, 10.0f);
            juce::Path p;
            p.startNewSubPath (arrow.getX(), arrow.getY());
            p.lineTo (arrow.getRight(), arrow.getCentreY());
            p.lineTo (arrow.getX(), arrow.getBottom());
            g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        if (shortcutKeyText.isNotEmpty())
        {
            g.setColour (textDim);
            g.setFont (small (12.0f));
            g.drawText (shortcutKeyText, textArea, juce::Justification::centredRight);
            g.setFont (getPopupMenuFont());
            g.setColour (isTicked ? onSecondaryContainer : text);
        }
        juce::ignoreUnused (icon);
        g.drawFittedText (itemText, textArea, juce::Justification::centredLeft, 1);
        return;
    }
    if (isHighlighted && isActive)
    {
        g.setColour (blue);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
    }

    juce::ignoreUnused (icon);
    g.setColour (textColour != nullptr ? *textColour
                                       : (isHighlighted && isActive ? juce::Colours::white : (isActive ? text : textDim.withAlpha (0.6f))));
    g.setFont (getPopupMenuFont());

    auto textArea = r.reduced (12, 0);
    if (isTicked)
    {
        const auto tick = textArea.removeFromLeft (18).toFloat().withSizeKeepingCentre (10.0f, 10.0f);
        g.fillEllipse (tick);
        textArea.removeFromLeft (4);
    }

    if (hasSubMenu)
    {
        const auto arrow = textArea.removeFromRight (14).toFloat();
        juce::Path p;
        p.addTriangle (arrow.getX() + 3.0f, arrow.getCentreY() - 5.0f, arrow.getX() + 3.0f, arrow.getCentreY() + 5.0f,
                       arrow.getRight() - 2.0f, arrow.getCentreY());
        g.fillPath (p);
    }

    if (shortcutKeyText.isNotEmpty())
    {
        g.setFont (small (12.0f));
        g.drawText (shortcutKeyText, textArea, juce::Justification::centredRight);
        g.setFont (getPopupMenuFont());
    }

    g.drawFittedText (itemText, textArea, juce::Justification::centredLeft, 1);
}

void LookAndFeel::getIdealPopupMenuItemSize (const juce::String& itemText, bool isSeparator, int standardHeight,
                                             int& idealWidth, int& idealHeight)
{
    LookAndFeel_V4::getIdealPopupMenuItemSize (itemText, isSeparator, standardHeight, idealWidth, idealHeight);

    if (isSeparator)
        idealHeight = currentStyle == Style::material ? 17 : 10;
    else
        idealHeight = juce::jmax (idealHeight, currentStyle == Style::material ? 48 : 42); // 손가락으로 고르기 쉬운 높이 (M3 48dp)

    idealWidth += 24;
}

juce::Font LookAndFeel::getAlertWindowMessageFont() { return font (15.0f); }
juce::Font LookAndFeel::getAlertWindowTitleFont()   { return font (18.0f, true); }

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                 bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    const auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                                : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    g.setColour (currentStyle == Style::material ? (over || down ? outline : outlineVariant) : (over || down ? textDim : raisedHi));
    g.fillRoundedRectangle (thumb.toFloat().reduced (3.0f), 3.0f);
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    if (currentStyle == Style::material)
    {
        // 구글 앱의 검색 막대처럼 알약 모양 surface container high
        g.setColour (surfaceHigh);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height), (float) height * 0.5f);
        return;
    }
    g.setColour (raised);
    g.fillRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height), 7.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& e)
{
    if (e.hasKeyboardFocus (true))
    {
        g.setColour (currentStyle == Style::material ? primary : blue);
        g.drawRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height).reduced (1.0f),
                                currentStyle == Style::material ? (float) height * 0.5f - 1.0f : 7.0f, 2.0f);
    }
}

} // namespace pd::theme
