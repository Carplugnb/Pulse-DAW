#include "Theme.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "BinaryData.h"

namespace pd::theme
{

juce::Typeface::Ptr LookAndFeel::regularTypeface()
{
    static auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::PretendardRegular_ttf,
                                                             (size_t) BinaryData::PretendardRegular_ttfSize);
    return t;
}

juce::Typeface::Ptr LookAndFeel::semiboldTypeface()
{
    static auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::PretendardSemiBold_ttf,
                                                             (size_t) BinaryData::PretendardSemiBold_ttfSize);
    return t;
}

juce::Font font (float height, bool semibold)
{
    return juce::Font (juce::FontOptions (semibold ? LookAndFeel::semiboldTypeface() : LookAndFeel::regularTypeface())
                           .withHeight (height));
}

LookAndFeel::LookAndFeel()
{
    auto scheme = getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, background);
    scheme.setUIColour (ColourScheme::widgetBackground, raised);
    scheme.setUIColour (ColourScheme::menuBackground, raised);
    scheme.setUIColour (ColourScheme::outline, line);
    scheme.setUIColour (ColourScheme::defaultText, text);
    scheme.setUIColour (ColourScheme::defaultFill, accent);
    scheme.setUIColour (ColourScheme::highlightedText, text);
    scheme.setUIColour (ColourScheme::highlightedFill, accent.withAlpha (0.35f));
    scheme.setUIColour (ColourScheme::menuText, text);
    setColourScheme (scheme);

    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::TextButton::buttonColourId, raised);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::thumbColourId, text);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::backgroundColourId, raised);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::PopupMenu::backgroundColourId, raised);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::TextEditor::backgroundColourId, panel);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::ListBox::backgroundColourId, panel);
    setColour (juce::ScrollBar::thumbColourId, lineStrong);
    setColour (juce::AlertWindow::backgroundColourId, raised);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::TooltipWindow::backgroundColourId, raised);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, raised);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, accent.withAlpha (0.7f));
    setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, accent.withAlpha (0.25f));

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
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : bg;

    if (! b.isEnabled())
        c = c.withMultipliedAlpha (0.4f);
    else if (down)
        c = c.brighter (0.15f);
    else if (highlighted)
        c = b.getToggleState() ? c.brighter (0.08f) : raisedHover;

    g.setColour (c);
    g.fillRoundedRectangle (r, 8.0f);
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return font (juce::jlimit (12.0f, 15.0f, (float) buttonHeight * 0.38f), true);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 2), juce::Justification::centred, 1, 0.7f);
}

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                    float minSliderPos, float maxSliderPos, juce::Slider::SliderStyle style,
                                    juce::Slider& s)
{
    if (style == juce::Slider::LinearBar)
    {
        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
        g.setColour (raised);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (accent.withAlpha (0.25f));
        g.fillRoundedRectangle (r.withRight (sliderPos), 8.0f);
        return;
    }

    const auto vertical = s.isVertical();
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
    const auto trackThickness = 4.0f;

    auto track = vertical ? r.withSizeKeepingCentre (trackThickness, r.getHeight())
                          : r.withSizeKeepingCentre (r.getWidth(), trackThickness);
    g.setColour (raised.brighter (0.1f));
    g.fillRoundedRectangle (track, 2.0f);

    auto filled = vertical ? track.withTop (sliderPos) : track.withRight (sliderPos);
    g.setColour (s.findColour (juce::Slider::trackColourId));
    g.fillRoundedRectangle (filled, 2.0f);

    juce::ignoreUnused (minSliderPos, maxSliderPos);
    const auto thumb = vertical ? juce::Rectangle<float> (0, 0, juce::jmin (r.getWidth(), 28.0f), 12.0f).withCentre ({ r.getCentreX(), sliderPos })
                                : juce::Rectangle<float> (0, 0, 12.0f, juce::jmin (r.getHeight(), 22.0f)).withCentre ({ sliderPos, r.getCentreY() });
    g.setColour (text);
    g.fillRoundedRectangle (thumb, 4.0f);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                    float startAngle, float endAngle, juce::Slider&)
{
    auto r = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (3.0f);
    const auto size = juce::jmin (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (size, size);
    const auto centre = r.getCentre();
    const auto radius = size * 0.5f;
    const auto angle = startAngle + pos * (endAngle - startAngle);
    const auto mid = (startAngle + endAngle) * 0.5f;

    juce::Path bgArc, valueArc;
    bgArc.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, endAngle, true);
    valueArc.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, juce::jmin (mid, angle), juce::jmax (mid, angle), true);

    g.setColour (raised.brighter (0.15f));
    g.strokePath (bgArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (accent);
    g.strokePath (valueArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const auto tip = centre.getPointOnCircumference (radius - 7.0f, angle);
    g.setColour (text);
    g.drawLine ({ centre, tip }, 2.0f);
}

juce::Font LookAndFeel::getLabelFont (juce::Label& l)
{
    return font (l.getFont().getHeight(), l.getFont().isBold());
}

juce::Font LookAndFeel::getPopupMenuFont()
{
    return font (16.0f);
}

void LookAndFeel::getIdealPopupMenuItemSize (const juce::String& itemText, bool isSeparator, int standardHeight,
                                             int& idealWidth, int& idealHeight)
{
    LookAndFeel_V4::getIdealPopupMenuItemSize (itemText, isSeparator, standardHeight, idealWidth, idealHeight);

    if (! isSeparator)
        idealHeight = juce::jmax (idealHeight, 40); // 손가락으로 고르기 쉬운 높이
}

juce::Font LookAndFeel::getAlertWindowMessageFont() { return font (15.0f); }
juce::Font LookAndFeel::getAlertWindowTitleFont()   { return font (18.0f, true); }

} // namespace pd::theme
