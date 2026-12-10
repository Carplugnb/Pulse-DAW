#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"

namespace pd
{

/** 글꼴에 기호가 없어도 깨지지 않게 아이콘은 전부 Path로 그린다.
    좌표는 0~1 사각형 기준이고 그릴 때 버튼 크기에 맞춰 늘린다. */
namespace icons
{
    enum class Kind { play, pause, stop, cycle, metronome, undo, redo, menu, piano, mixer, keyboard, plus, record };

    inline juce::Path make (Kind kind)
    {
        juce::Path p;
        switch (kind)
        {
            case Kind::play:
                p.addTriangle (0.28f, 0.18f, 0.28f, 0.82f, 0.82f, 0.5f);
                break;
            case Kind::pause:
                p.addRoundedRectangle (0.26f, 0.2f, 0.16f, 0.6f, 0.03f);
                p.addRoundedRectangle (0.58f, 0.2f, 0.16f, 0.6f, 0.03f);
                break;
            case Kind::stop:
                p.addRoundedRectangle (0.24f, 0.24f, 0.52f, 0.52f, 0.06f);
                break;
            case Kind::record:
                p.addEllipse (0.24f, 0.24f, 0.52f, 0.52f);
                break;
            case Kind::cycle:
            {
                juce::Path arc;
                arc.addCentredArc (0.5f, 0.5f, 0.3f, 0.3f, 0.0f, 0.5f, juce::MathConstants<float>::twoPi - 0.2f, true);
                juce::PathStrokeType (0.1f).createStrokedPath (p, arc);
                const auto tip = juce::Point<float> (0.5f, 0.5f).getPointOnCircumference (0.3f, juce::MathConstants<float>::twoPi - 0.2f);
                p.addTriangle (tip.x - 0.14f, tip.y - 0.12f, tip.x + 0.1f, tip.y - 0.12f, tip.x - 0.02f, tip.y + 0.12f);
                break;
            }
            case Kind::metronome:
                p.startNewSubPath (0.38f, 0.16f);
                p.lineTo (0.62f, 0.16f);
                p.lineTo (0.8f, 0.86f);
                p.lineTo (0.2f, 0.86f);
                p.closeSubPath();
                {
                    juce::Path arm;
                    arm.startNewSubPath (0.5f, 0.72f);
                    arm.lineTo (0.78f, 0.28f);
                    juce::Path stroked;
                    juce::PathStrokeType (0.08f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded).createStrokedPath (stroked, arm);
                    p.setUsingNonZeroWinding (false);
                    p.addPath (stroked);
                }
                break;
            case Kind::undo:
            case Kind::redo:
            {
                juce::Path arc;
                arc.addCentredArc (0.52f, 0.58f, 0.26f, 0.22f, 0.0f, -1.9f, 1.2f, true);
                juce::PathStrokeType (0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, arc);
                p.addTriangle (0.1f, 0.44f, 0.36f, 0.26f, 0.36f, 0.62f);
                if (kind == Kind::redo)
                    p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, 0.5f, 0.5f));
                break;
            }
            case Kind::menu:
                for (int i = 0; i < 3; ++i)
                    p.addRoundedRectangle (0.2f, 0.26f + i * 0.2f, 0.6f, 0.08f, 0.04f);
                break;
            case Kind::piano:
                p.addRoundedRectangle (0.16f, 0.22f, 0.68f, 0.56f, 0.06f);
                {
                    juce::Path keys;
                    for (int i = 0; i < 3; ++i)
                        keys.addRectangle (0.27f + i * 0.17f, 0.22f, 0.1f, 0.32f);
                    p.setUsingNonZeroWinding (false);
                    p.addPath (keys);
                }
                break;
            case Kind::mixer:
                for (int i = 0; i < 3; ++i)
                {
                    const auto x = 0.24f + i * 0.22f;
                    p.addRectangle (x, 0.16f, 0.06f, 0.68f);
                    const auto y = i == 1 ? 0.28f : (i == 0 ? 0.56f : 0.44f);
                    p.addRoundedRectangle (x - 0.07f, y, 0.2f, 0.12f, 0.03f);
                }
                break;
            case Kind::keyboard:
                p.addRoundedRectangle (0.12f, 0.3f, 0.76f, 0.44f, 0.06f);
                {
                    juce::Path gaps;
                    for (int i = 1; i < 5; ++i)
                        gaps.addRectangle (0.12f + i * 0.152f - 0.012f, 0.3f, 0.024f, 0.44f);
                    p.setUsingNonZeroWinding (false);
                    p.addPath (gaps);
                }
                break;
            case Kind::plus:
                p.addRoundedRectangle (0.45f, 0.2f, 0.1f, 0.6f, 0.04f);
                p.addRoundedRectangle (0.2f, 0.45f, 0.6f, 0.1f, 0.04f);
                break;
        }
        return p;
    }
}

/** 아이콘 하나짜리 버튼. 토글이면 켜졌을 때 포인트 컬러로 칠한다. */
class IconButton : public juce::Button
{
public:
    IconButton (const juce::String& name, icons::Kind kind, bool isToggle = false)
        : juce::Button (name), kind_ (kind)
    {
        setClickingTogglesState (isToggle);
        setTooltip (name);
        setWantsKeyboardFocus (false);
    }

    void setIcon (icons::Kind kind)
    {
        if (kind != kind_)
        {
            kind_ = kind;
            repaint();
        }
    }

    /** 켜졌을 때 바탕 대신 아이콘만 색을 바꿀지 (재생 버튼 등). */
    void setTintOnly (bool tintOnly) { tintOnly_ = tintOnly; }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const auto on = getToggleState();

        auto bg = theme::raised;
        if (on && ! tintOnly_)
            bg = theme::accent;
        else if (highlighted)
            bg = theme::raisedHover;
        if (down)
            bg = bg.brighter (0.12f);

        g.setColour (bg);
        g.fillRoundedRectangle (r, 8.0f);

        const auto size = juce::jmin (r.getWidth(), r.getHeight()) * 0.62f;
        const auto iconArea = r.withSizeKeepingCentre (size, size);
        auto path = icons::make (kind_);
        path.applyTransform (juce::AffineTransform::scale (size, size).translated (iconArea.getX(), iconArea.getY()));

        g.setColour (on ? (tintOnly_ ? theme::accent : juce::Colours::white) : theme::text);
        if (! isEnabled())
            g.setColour (theme::textDim.withAlpha (0.5f));
        g.fillPath (path);
    }

private:
    icons::Kind kind_;
    bool tintOnly_ = false;
};

} // namespace pd
