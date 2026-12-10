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

juce::Font font (float height, bool semibold)
{
    return juce::Font (juce::FontOptions (semibold ? LookAndFeel::semiboldTypeface() : LookAndFeel::regularTypeface())
                           .withHeight (height));
}

juce::Font display (float height)
{
    return font (height, true).withExtraKerningFactor (0.02f);
}

juce::Font small (float height, bool semibold)
{
    return font (height, semibold);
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

void drawButtonShape (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour fill, bool down, bool enabled)
{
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
    if (highlighted && ! b.getToggleState() && b.isEnabled() && fill == raised)
        fill = raisedHi;

    drawButtonShape (g, b.getLocalBounds().toFloat(), fill, down, b.isEnabled());
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return font (juce::jlimit (12.0f, 15.0f, (float) buttonHeight * 0.38f), true);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    juce::ignoreUnused (down);
    auto area = b.getLocalBounds();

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
    return font (16.0f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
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
    g.setColour (over || down ? textDim : raisedHi);
    g.fillRoundedRectangle (thumb.toFloat().reduced (3.0f), 3.0f);
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour (raised);
    g.fillRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height), 7.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& e)
{
    if (e.hasKeyboardFocus (true))
    {
        g.setColour (blue);
        g.drawRoundedRectangle (juce::Rectangle<float> ((float) width, (float) height).reduced (1.0f), 7.0f, 2.0f);
    }
}

} // namespace pd::theme
