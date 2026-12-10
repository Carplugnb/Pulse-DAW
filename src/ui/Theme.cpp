#include "Theme.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "BinaryData.h"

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

juce::Typeface::Ptr LookAndFeel::displayTypeface()
{
    static auto t = load (BinaryData::UnboundedExtraBold_ttf, BinaryData::UnboundedExtraBold_ttfSize);
    return t;
}

juce::Typeface::Ptr LookAndFeel::pixelTypeface()
{
    static auto t = load (BinaryData::Galmuri11Latin_ttf, BinaryData::Galmuri11Latin_ttfSize);
    return t;
}

juce::Typeface::Ptr LookAndFeel::pixelBoldTypeface()
{
    static auto t = load (BinaryData::Galmuri11BoldLatin_ttf, BinaryData::Galmuri11BoldLatin_ttfSize);
    return t;
}

juce::Font font (float height, bool semibold)
{
    return juce::Font (juce::FontOptions (semibold ? LookAndFeel::semiboldTypeface() : LookAndFeel::regularTypeface())
                           .withHeight (height));
}

juce::Font display (float height)
{
    return juce::Font (juce::FontOptions (LookAndFeel::displayTypeface()).withHeight (height));
}

juce::Font pixel (float height, bool bold)
{
    return juce::Font (juce::FontOptions (bold ? LookAndFeel::pixelBoldTypeface() : LookAndFeel::pixelTypeface())
                           .withHeight (height));
}

void drawCard (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, float cornerRadius,
               juce::Point<float> shadowOffset, juce::Colour shadowColour)
{
    if (shadowOffset != juce::Point<float>())
    {
        g.setColour (shadowColour);
        g.fillRoundedRectangle (r.translated (shadowOffset.x, shadowOffset.y), cornerRadius);
    }

    g.setColour (fill);
    g.fillRoundedRectangle (r, cornerRadius);
    g.setColour (ink);
    g.drawRoundedRectangle (r.reduced (border * 0.5f), cornerRadius - border * 0.5f, border);
}

void drawPill (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, bool down, bool enabled)
{
    // 그림자 자리를 비워 두고, 누르면 그 자리로 내려앉는다 (홈페이지 .btn:active).
    auto body = r.withTrimmedBottom (shadow);
    const auto corner = juce::jmin (body.getHeight() * 0.5f, 14.0f);

    if (! enabled)
    {
        g.setColour (fill.withAlpha (0.5f));
        g.fillRoundedRectangle (body, corner);
        g.setColour (ink.withAlpha (0.3f));
        g.drawRoundedRectangle (body.reduced (border * 0.5f), corner, border);
        return;
    }

    if (down)
        body = body.translated (0.0f, shadow - 1.0f);

    drawCard (g, body, fill, corner, { 0.0f, down ? 1.0f : shadow });
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    auto scheme = getLightColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, white);
    scheme.setUIColour (ColourScheme::widgetBackground, white);
    scheme.setUIColour (ColourScheme::menuBackground, white);
    scheme.setUIColour (ColourScheme::outline, ink);
    scheme.setUIColour (ColourScheme::defaultText, ink);
    scheme.setUIColour (ColourScheme::defaultFill, pink);
    scheme.setUIColour (ColourScheme::highlightedText, ink);
    scheme.setUIColour (ColourScheme::highlightedFill, lime);
    scheme.setUIColour (ColourScheme::menuText, ink);
    setColourScheme (scheme);

    setColour (juce::ResizableWindow::backgroundColourId, white);
    setColour (juce::TextButton::buttonColourId, white);
    setColour (juce::TextButton::buttonOnColourId, ink);
    setColour (juce::TextButton::textColourOffId, ink);
    setColour (juce::TextButton::textColourOnId, white);
    setColour (juce::Label::textColourId, ink);
    setColour (juce::Slider::thumbColourId, white);
    setColour (juce::Slider::trackColourId, pink);
    setColour (juce::Slider::backgroundColourId, line);
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::BubbleComponent::backgroundColourId, white);
    setColour (juce::BubbleComponent::outlineColourId, ink);
    setColour (juce::PopupMenu::backgroundColourId, white);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, lime);
    setColour (juce::PopupMenu::highlightedTextColourId, ink);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::headerTextColourId, mute);
    setColour (juce::TextEditor::backgroundColourId, white);
    setColour (juce::TextEditor::textColourId, ink);
    setColour (juce::TextEditor::outlineColourId, ink);
    setColour (juce::TextEditor::focusedOutlineColourId, pink);
    setColour (juce::TextEditor::highlightColourId, lime);
    setColour (juce::TextEditor::highlightedTextColourId, ink);
    setColour (juce::CaretComponent::caretColourId, pink);
    setColour (juce::ListBox::backgroundColourId, white);
    setColour (juce::ScrollBar::thumbColourId, ink);
    setColour (juce::AlertWindow::backgroundColourId, white);
    setColour (juce::AlertWindow::textColourId, ink);
    setColour (juce::AlertWindow::outlineColourId, ink);
    setColour (juce::TooltipWindow::backgroundColourId, ink);
    setColour (juce::TooltipWindow::textColourId, white);
    setColour (juce::ComboBox::backgroundColourId, white);
    setColour (juce::ComboBox::outlineColourId, ink);
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::ComboBox::arrowColourId, ink);
    setColour (juce::ToggleButton::textColourId, ink);
    setColour (juce::ToggleButton::tickColourId, ink);
    setColour (juce::ToggleButton::tickDisabledColourId, mute);
    setColour (juce::GroupComponent::outlineColourId, ink);
    setColour (juce::GroupComponent::textColourId, ink);
    setColour (juce::MidiKeyboardComponent::whiteNoteColourId, white);
    setColour (juce::MidiKeyboardComponent::blackNoteColourId, ink);
    setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, ink);
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, pink.withAlpha (0.85f));
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, lime.withAlpha (0.6f));
    setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);

    setDefaultSansSerifTypeface (regularTypeface());
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
        return f.isBold() ? semiboldTypeface() : regularTypeface();

    return LookAndFeel_V4::getTypefaceForFont (f);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                        bool highlighted, bool down)
{
    auto fill = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : bg;
    if (highlighted && ! b.getToggleState() && b.isEnabled() && fill == white)
        fill = lime;

    drawPill (g, b.getLocalBounds().toFloat(), fill, down, b.isEnabled());
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return font (juce::jlimit (12.0f, 15.0f, (float) buttonHeight * 0.36f), true);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    auto area = b.getLocalBounds().withTrimmedBottom ((int) shadow);
    if (down)
        area = area.translated (0, (int) shadow - 1);

    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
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
        g.setColour (s.findColour (juce::Slider::backgroundColourId));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (s.findColour (juce::Slider::trackColourId));
        g.fillRoundedRectangle (r.withRight (sliderPos), 6.0f);
        return;
    }

    const auto vertical = s.isVertical();
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
    const auto thickness = 6.0f;

    auto track = vertical ? r.withSizeKeepingCentre (thickness, r.getHeight())
                          : r.withSizeKeepingCentre (r.getWidth(), thickness);
    g.setColour (white);
    g.fillRoundedRectangle (track, 3.0f);
    auto filled = vertical ? track.withTop (sliderPos) : track.withRight (sliderPos);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.fillRoundedRectangle (filled, 3.0f);
    g.setColour (ink);
    g.drawRoundedRectangle (track, 3.0f, 1.5f);

    const auto thumb = vertical ? juce::Rectangle<float> (0, 0, juce::jmin (r.getWidth() - 2.0f, 32.0f), 16.0f).withCentre ({ r.getCentreX(), sliderPos })
                                : juce::Rectangle<float> (0, 0, 16.0f, juce::jmin (r.getHeight() - 4.0f, 22.0f)).withCentre ({ sliderPos, r.getCentreY() - 1.0f });
    drawCard (g, thumb, white, 5.0f, { 0.0f, 2.0f });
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

    g.setColour (ink);
    g.fillEllipse (r.translated (0.0f, 2.0f));
    g.setColour (white);
    g.fillEllipse (r);

    juce::Path valueArc;
    valueArc.addCentredArc (centre.x, centre.y, radius - 5.0f, radius - 5.0f, 0.0f,
                            s.isSymmetricSkew() || s.getMinimum() < 0.0 ? juce::jmin (mid, angle) : startAngle,
                            s.isSymmetricSkew() || s.getMinimum() < 0.0 ? juce::jmax (mid, angle) : angle, true);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.strokePath (valueArc, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    g.setColour (ink);
    g.drawEllipse (r.reduced (1.0f), border);
    g.drawLine ({ centre, centre.getPointOnCircumference (radius - 4.0f, angle) }, 2.5f);
}

juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (pixel (12.0f));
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
    return font (16.0f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (white);
    g.setColour (ink);
    g.drawRect (0, 0, width, height, 2);
}

void LookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                     bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& itemText,
                                     const juce::String& shortcutKeyText, const juce::Drawable* icon,
                                     const juce::Colour* textColour)
{
    if (isSeparator)
    {
        g.setColour (line);
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 2));
        return;
    }

    auto r = area.reduced (4, 2);
    if (isHighlighted && isActive)
    {
        g.setColour (lime);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (ink);
        g.drawRoundedRectangle (r.toFloat().reduced (1.0f), 8.0f, 2.0f);
    }

    juce::ignoreUnused (icon);
    g.setColour (textColour != nullptr ? *textColour : (isActive ? ink : mute.withAlpha (0.6f)));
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
        g.setFont (pixel (12.0f));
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
        idealHeight = 10;
    else
        idealHeight = juce::jmax (idealHeight, 42); // 손가락으로 고르기 쉬운 높이

    idealWidth += 24;
}

juce::Font LookAndFeel::getAlertWindowMessageFont() { return font (15.0f); }
juce::Font LookAndFeel::getAlertWindowTitleFont()   { return font (18.0f, true); }

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                 bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    const auto thumb = vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize)
                                : juce::Rectangle<int> (thumbStart, y, thumbSize, height);
    g.setColour (over || down ? pink : ink);
    g.fillRoundedRectangle (thumb.toFloat().reduced (3.0f), 3.0f);
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour (white);
    g.fillRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height), 8.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& e)
{
    g.setColour (e.hasKeyboardFocus (true) ? pink : ink);
    g.drawRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height).reduced (1.0f), 8.0f, 2.0f);
}

} // namespace pd::theme
