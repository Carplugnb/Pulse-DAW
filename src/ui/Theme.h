#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace pd::theme
{

// 의미부여증(Semanti) 포인트 컬러 #f1055a 를 중심으로 한 어두운 테마.
// 색은 전부 여기서만 정의하고, 화면 코드에서는 이름으로만 쓴다.
inline const juce::Colour background   { 0xff121014 };
inline const juce::Colour panel        { 0xff19161c };
inline const juce::Colour raised       { 0xff241f28 };
inline const juce::Colour raisedHover  { 0xff2e2833 };
inline const juce::Colour line         { 0xff2d2832 };
inline const juce::Colour lineStrong   { 0xff4a4350 };
inline const juce::Colour text         { 0xffefe9f1 };
inline const juce::Colour textDim      { 0xff948b9b };
inline const juce::Colour accent       { 0xfff1055a };
inline const juce::Colour mute         { 0xffffb020 };
inline const juce::Colour solo         { 0xff35c7e8 };
inline const juce::Colour meterLow     { 0xff38d39f };
inline const juce::Colour meterHigh    { 0xffffb020 };

/** 손가락으로 누르기 좋은 최소 크기 (Android 권장 48dp에 맞춤). */
constexpr int touchTarget = 44;

juce::Font font (float height, bool semibold = false);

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
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowTitleFont() override;
};

} // namespace pd::theme
