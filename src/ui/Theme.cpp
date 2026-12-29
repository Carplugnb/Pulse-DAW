#include "Theme.h"
#include "Components.h"
#include "Motion.h"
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

// 화면 글꼴: Google Sans Flex (SIL OFL). 라틴만 넣었으므로 한글은 Pretendard로 이어서 그린다.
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

static bool useDynamic = true;

void setUseDynamicColour (bool on) { useDynamic = on; }
bool usingDynamicColour() { return useDynamic; }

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
    return withHangul (semibold ? sansMedium() : sansRegular(), height);
}

juce::Font strong (float height)
{
    return juce::Font (juce::FontOptions (LookAndFeel::semiboldTypeface()).withHeight (height));
}

juce::Font display (float height)
{
    return withHangul (sansDisplay(), height * 1.04f);
}

juce::Font small (float height, bool semibold)
{
    // 설명 글은 손에 든 태블릿에서도 읽히게 12보다 작게 하지 않는다
    return font (juce::jmax (12.0f, height), semibold);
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

    }

}

void apply()
{
    applyMaterial();
    accent = green;
}

void drawCard (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, float cornerRadius, juce::Colour outline)
{
    cornerRadius = juce::jmin (cornerRadius, r.getHeight() * 0.5f, r.getWidth() * 0.5f); // 높이보다 큰 모서리는 알약 모양으로 (타원으로 찌그러지지 않게)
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
    g.setColour (c);
    g.fillRect (x, top, 1.0f, bottom - top);
}

void drawButtonShape (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, bool down, bool enabled)
{
    // M3: 알약 모양, 누르면 글자색 10% 상태 레이어, 꺼지면 12% 불투명도
    auto c = down ? stateLayer (fill, text, false, true) : fill;
    if (! enabled)
        c = text.withAlpha (0.12f);
    g.setColour (c);
    g.fillRoundedRectangle (r.reduced (1.0f), r.reduced (1.0f).getHeight() * 0.5f);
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

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
    {
        // 기본 글꼴은 한글이 있는 Pretendard (Google Sans Flex는 theme::font()로 한글 대체와 함께 쓴다)
        return f.isBold() ? semiboldTypeface() : regularTypeface();
    }

    return LookAndFeel_V4::getTypefaceForFont (f);
}

void LookAndFeel::preparePopupMenuWindow (juce::Component& window)
{
    // 메뉴는 뚝 나타나지 않고 위쪽을 축으로 살짝 커지며 뜬다 (화면 안에 띄울 때만: 따로 뜬 창은 창 관리자가 맡는다)
    if (window.getParentComponent() != nullptr)
        ui::popIn (window);
}

juce::Component* LookAndFeel::getParentComponentForMenuOptions (const juce::PopupMenu::Options& o)
{
    // 안드로이드에서 메뉴를 따로 창으로 띄우면 창을 만드는 데 눈에 띄게 걸린다 (메뉴 뒤 동작이 굼떠 보임).
    // 앱 화면 안의 부품으로 띄워 바로 열리게 한다. (데스크톱 검사에서도 같은 길을 켜 볼 수 있다)
    if (menusInsideWindow)
    {
        if (auto* p = o.getParentComponent())
            return p;
        if (auto* t = o.getTargetComponent())
            return t->getTopLevelComponent();
    }
    return o.getParentComponent();
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                        bool highlighted, bool down)
{
    auto fill = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : bg;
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
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return font (juce::jlimit (12.5f, 15.0f, (float) buttonHeight * 0.38f), true); // M3 Label Large: 14 Medium
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    juce::ignoreUnused (down);
    auto area = b.getLocalBounds();

    g.setFont (getTextButtonFont (b, b.getHeight()));
    // M3: 꺼진 단추는 바탕도 글자도 회색 (채운 단추의 어두운 글자를 옅게만 하면 회색 바탕에서 안 보인다)
    g.setColour (b.isEnabled() ? b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                               : text.withAlpha (0.38f));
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
        const auto rad = r.getHeight() * 0.5f;
        g.setColour (s.findColour (juce::Slider::backgroundColourId));
        g.fillRoundedRectangle (r, rad);
        g.setColour (s.findColour (juce::Slider::trackColourId));
        g.fillRoundedRectangle (r.withRight (sliderPos), rad);
        return;
    }

    const auto vertical = s.isVertical();
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);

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
}

juce::Slider::SliderLayout LookAndFeel::getSliderLayout (juce::Slider& s)
{
    static const juce::Identifier left ("gutterLeft"), right ("gutterRight");
    auto layout = LookAndFeel_V4::getSliderLayout (s);
    const auto& p = s.getProperties();
    layout.sliderBounds = layout.sliderBounds.withTrimmedLeft (p.getWithDefault (left, 0)).withTrimmedRight (p.getWithDefault (right, 0));
    return layout;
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
    return font (15.0f);
}

void LookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& name)
{
    g.setFont (font (13.0f, true));
    g.setColour (textDim);
    g.drawFittedText (name, area.getX() + 16, area.getY(), area.getWidth() - 24, (int) ((float) area.getHeight() * 0.85f),
                      juce::Justification::bottomLeft, 1);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (surfaceHigh); // M3 메뉴: surface container, 모서리 4
    g.setColour (outlineVariant.withAlpha (0.5f));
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
}

void LookAndFeel::getIdealPopupMenuItemSize (const juce::String& itemText, bool isSeparator, int standardHeight,
                                             int& idealWidth, int& idealHeight)
{
    LookAndFeel_V4::getIdealPopupMenuItemSize (itemText, isSeparator, standardHeight, idealWidth, idealHeight);

    if (isSeparator)
        idealHeight = 17;
    else
        idealHeight = juce::jmax (idealHeight, 48); // 손가락으로 고르기 쉬운 높이 (M3 48dp)

    idealWidth += 24;
}

juce::Font LookAndFeel::getAlertWindowMessageFont() { return font (15.0f); }
juce::Font LookAndFeel::getAlertWindowTitleFont()   { return font (18.0f, true); }

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                 bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    const auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                                : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    g.setColour ((over || down ? outline : outlineVariant));
    // 얇은 막대(6)도 보이게: 3 씩 들이면 남는 것이 없어서, 시트가 밀린다는 것을 알 수 없었다
    const auto inset = juce::jmin (3.0f, (float) (vertical ? width : height) * 0.2f);
    g.fillRoundedRectangle (thumb.toFloat().reduced (inset), 3.0f);
}

/** 한 줄은 구글 앱의 검색 막대처럼 알약, 여러 줄은 글자가 모서리에 걸리지 않게 조금만 둥글게 */
static float editorCorner (const juce::TextEditor& e, int height) { return e.isMultiLine() ? juce::jmin (16.0f, (float) height * 0.5f) : (float) height * 0.5f; }

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& e)
{
    if ((bool) e.getProperties()["bare"]) // 둘러싼 쪽이 바탕을 그린다 (AI 대화 칸)
        return;
    g.setColour (e.findParentComponentOfClass<ui::Sheet>() != nullptr ? surfaceHighest : surfaceHigh); // 대화상자는 바탕이 surfaceHigh 라 칸이 안 보였다
    g.fillRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height), editorCorner (e, height));
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& e)
{
    if (e.hasKeyboardFocus (true) && ! (bool) e.getProperties()["bare"])
    {
        g.setColour (primary);
        g.drawRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height).reduced (1.0f), editorCorner (e, height) - 1.0f, 2.0f);
    }
}

} // namespace pd::theme


namespace pd::theme
{
void LookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    if (! (bool) label.getProperties().getWithDefault ("singleLine", false) || label.isBeingEdited())
    {
        juce::LookAndFeel_V4::drawLabel (g, label);
        return;
    }
    g.fillAll (label.findColour (juce::Label::backgroundColourId));
    const auto alpha = label.isEnabled() ? 1.0f : 0.5f;
    g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (alpha));
    const auto font = getLabelFont (label);
    auto area = getLabelBorderSize (label).subtractedFrom (label.getLocalBounds());
    // 조금 좁히는 것까지는 괜찮고, 그래도 넘치면 … 로
    auto f = font;
    const auto width = juce::GlyphArrangement::getStringWidth (font, label.getText());
    if (width > (float) area.getWidth())
        f.setHorizontalScale (juce::jmax (0.85f, (float) area.getWidth() / juce::jmax (1.0f, width)));
    g.setFont (f);
    g.drawText (label.getText(), area, label.getJustificationType().getOnlyHorizontalFlags() | juce::Justification::verticallyCentred, true);
}
} // namespace pd::theme
