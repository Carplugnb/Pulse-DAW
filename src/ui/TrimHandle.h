#pragma once
#include "Theme.h"

/** 고른 리전 · 노트의 양 끝에 보이는 손잡이: "여기를 잡고 당기면 길이가 바뀐다".
    트랙 화면(리전)과 피아노 롤(노트 · 리전 끝)이 같은 모양을 쓴다. */
namespace pd::trimhandle
{
enum class End { start, end };

/** 손잡이의 크기는 물건을 따라간다: 확대하면 커지고, 짧거나 얇으면 작아진다. 잡히는 범위는 grip 이 따로 지킨다. */
inline juce::Point<float> sizeFor (juce::Rectangle<float> item, float largestWidth, float largestHeight)
{
    const auto height = juce::jlimit (10.0f, largestHeight, item.getHeight() * 0.7f + 2.0f);
    return { juce::jlimit (7.0f, largestWidth, juce::jmin (item.getWidth() * 0.2f, height * 0.3f + 4.0f)), height };
}

/** 손가락이나 마우스로 잡히는 범위: 작게 그려도 이보다 좁아지지 않는다. */
inline juce::Rectangle<float> grip (juce::Rectangle<float> handle, float width, float height)
{
    return handle.withSizeKeepingCentre (juce::jmax (width, handle.getWidth()), juce::jmax (height, handle.getHeight()));
}

/** 끝 선에 걸친 손잡이의 자리. 물건이 좁으면 바깥으로 비켜서, 가운데(옮기기)를 middle 만큼 남긴다. */
inline juce::Rectangle<float> boundsFor (juce::Rectangle<float> item, End end, float width, float height, float middle)
{
    const auto inside = juce::jlimit (0.0f, width * 0.5f, (item.getWidth() - middle) * 0.5f);
    const auto x = end == End::start ? item.getX() + inside - width : item.getRight() - inside;
    return { x, item.getCentreY() - height * 0.5f, width, height };
}

/** 흰 알약 안에 양쪽 화살표 (당길 수 있다는 표시). 잡고 있으면 강조색. */
inline void draw (juce::Graphics& g, juce::Rectangle<float> r, bool held)
{
    const auto corner = juce::jmin (r.getWidth(), r.getHeight()) * 0.35f;
    g.setColour (juce::Colours::black.withAlpha (0.7f)); // 밝은 리전 · 노트 위에서도 윤곽이 보이게
    g.fillRoundedRectangle (r.expanded (1.0f), corner + 1.0f);
    g.setColour (held ? theme::primary : juce::Colours::white);
    g.fillRoundedRectangle (r, corner);

    const auto c = r.getCentre();
    const auto s = juce::jlimit (2.0f, 5.0f, juce::jmin (r.getWidth() * 0.26f, r.getHeight() * 0.3f));
    juce::Path arrows;
    for (const auto side : { -1.0f, 1.0f })
    {
        const auto base = c.x + side * 1.5f;
        arrows.addTriangle (base + side * s, c.y, base, c.y - s, base, c.y + s);
    }
    g.setColour (held ? theme::onPrimary : juce::Colours::black.withAlpha (0.85f));
    g.fillPath (arrows);
}

/** 끄는 동안 새 길이를 보이는 이름표. area 밖으로 나가지 않는다. */
inline void drawReadout (juce::Graphics& g, juce::Rectangle<float> handle, const juce::String& text, juce::Rectangle<float> area)
{
    const auto font = theme::font (theme::type::label, true);
    const auto w = juce::GlyphArrangement::getStringWidth (font, text) + 20.0f, h = 26.0f;
    // 손가락에 가리지 않게 손잡이 위, 자리가 없으면 아래
    auto y = handle.getY() - h - 14.0f;
    if (y < area.getY())
        y = handle.getBottom() + 14.0f;
    const auto tag = juce::Rectangle<float> (juce::jlimit (area.getX() + 2.0f, juce::jmax (area.getX() + 2.0f, area.getRight() - w - 2.0f), handle.getCentreX() - w * 0.5f),
                                             juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - h), y), w, h);
    g.setColour (theme::primary);
    g.fillRoundedRectangle (tag, h * 0.5f);
    g.setColour (theme::onPrimary);
    g.setFont (font);
    g.drawText (text, tag, juce::Justification::centred, false);
}

/** 길이를 마디와 박으로: "2마디", "1마디 2박", "¾박" 대신 "0.75박". */
inline juce::String lengthText (double beats, double beatsPerBar)
{
    const auto bars = beatsPerBar > 0.0 ? (int) std::floor (beats / beatsPerBar + 1.0e-6) : 0;
    const auto rest = juce::jmax (0.0, beats - bars * beatsPerBar);
    juce::String t;
    if (bars > 0)
        t << bars << juce::String::fromUTF8 ("마디");
    if (rest > 1.0e-6 || bars == 0)
        t << (t.isEmpty() ? "" : " ") << juce::String (rest, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") << juce::String::fromUTF8 ("박");
    return t;
}
} // namespace pd::trimhandle
