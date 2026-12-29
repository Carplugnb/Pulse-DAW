#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "A11y.h"

namespace pd
{

/** 글꼴에 기호가 없어도 깨지지 않게 아이콘은 전부 Path로 그린다.
    좌표는 0~1 사각형 기준이고 그릴 때 버튼 크기에 맞춰 늘린다. */
namespace icons
{
    enum class Kind { play, pause, stop, cycle, metronome, undo, redo, menu, piano, mixer, keyboard, plus, record, browser, inspector, plugins, settings, power, close, left, right, rewind, expand, collapse, back, magnet, selectMod, copyMod,
                      trimTool, pencilTool, brushTool, velocityTool, splitTool, automationTool,
                      chevronUp, chevronDown, chevronLeft, chevronRight,
                      home, refresh, popOut, dock, liveLoops, tracksView, more, download, zoomIn, zoomOut, hand, pointer, chat };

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
            case Kind::more:
                // 더 보기: 가로 점 세 개
                for (int i = 0; i < 3; ++i)
                    p.addEllipse (0.18f + (float) i * 0.25f, 0.42f, 0.15f, 0.15f);
                break;
            case Kind::liveLoops:
                // Loop Grid: 칸 격자 (3 × 3, 둥근 칸)
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 3; ++c)
                        p.addRoundedRectangle (0.17f + (float) c * 0.23f, 0.17f + (float) r * 0.23f, 0.19f, 0.19f, 0.04f);
                break;
            case Kind::tracksView:
                // 트랙 화면: 가로로 놓인 리전 줄
                p.addRoundedRectangle (0.14f, 0.2f, 0.5f, 0.15f, 0.04f);
                p.addRoundedRectangle (0.36f, 0.43f, 0.5f, 0.15f, 0.04f);
                p.addRoundedRectangle (0.22f, 0.66f, 0.42f, 0.15f, 0.04f);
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
            case Kind::browser: // 왼쪽 칸이 있는 창
                p.addRoundedRectangle (0.14f, 0.2f, 0.72f, 0.6f, 0.06f);
                {
                    juce::Path inner;
                    inner.addRectangle (0.36f, 0.28f, 0.42f, 0.44f);
                    p.setUsingNonZeroWinding (false);
                    p.addPath (inner);
                }
                break;
            case Kind::inspector: // i
                p.addEllipse (0.43f, 0.16f, 0.14f, 0.14f);
                p.addRoundedRectangle (0.43f, 0.38f, 0.14f, 0.46f, 0.04f);
                p.addRoundedRectangle (0.34f, 0.38f, 0.16f, 0.08f, 0.02f);
                p.addRoundedRectangle (0.34f, 0.78f, 0.32f, 0.08f, 0.02f);
                break;
            case Kind::plugins: // 타일 세 개
                for (int i = 0; i < 3; ++i)
                    p.addRoundedRectangle (0.12f + i * 0.27f, 0.28f, 0.22f, 0.44f, 0.04f);
                break;
            case Kind::settings: // 톱니
            {
                const auto c = juce::Point<float> (0.5f, 0.5f);
                for (int i = 0; i < 8; ++i)
                {
                    const auto a = i * juce::MathConstants<float>::twoPi / 8.0f;
                    const auto tip = c.getPointOnCircumference (0.36f, a);
                    p.addEllipse (tip.x - 0.07f, tip.y - 0.07f, 0.14f, 0.14f);
                }
                p.addEllipse (0.22f, 0.22f, 0.56f, 0.56f);
                juce::Path hole;
                hole.addEllipse (0.38f, 0.38f, 0.24f, 0.24f);
                p.setUsingNonZeroWinding (false);
                p.addPath (hole);
                break;
            }
            case Kind::power:
            {
                juce::Path arc;
                arc.addCentredArc (0.5f, 0.54f, 0.28f, 0.28f, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.6f, true);
                juce::PathStrokeType (0.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, arc);
                p.addRoundedRectangle (0.45f, 0.14f, 0.1f, 0.38f, 0.05f);
                break;
            }
            case Kind::close:
            {
                juce::Path x;
                x.startNewSubPath (0.28f, 0.28f); x.lineTo (0.72f, 0.72f);
                x.startNewSubPath (0.72f, 0.28f); x.lineTo (0.28f, 0.72f);
                juce::PathStrokeType (0.11f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, x);
                break;
            }
            case Kind::magnet:   // 말굽자석 (스냅)
            {
                juce::Path u;
                // 왼쪽 다리 → 아래로 둥글게 → 오른쪽 다리 (JUCE 각도: 0 = 위, 시계 방향)
                u.startNewSubPath (0.3f, 0.24f);
                u.lineTo (0.3f, 0.52f);
                u.addCentredArc (0.5f, 0.52f, 0.2f, 0.2f, 0.0f, 1.5f * juce::MathConstants<float>::pi,
                                 0.5f * juce::MathConstants<float>::pi, false);
                u.lineTo (0.7f, 0.24f);
                juce::PathStrokeType (0.13f).createStrokedPath (p, u);
                p.addRectangle (0.235f, 0.16f, 0.13f, 0.1f);
                p.addRectangle (0.635f, 0.16f, 0.13f, 0.1f);
                break;
            }
            case Kind::trimTool: // 화살표 (고르기·옮기기·길이)
                p.startNewSubPath (0.3f, 0.16f);
                p.lineTo (0.3f, 0.78f);
                p.lineTo (0.45f, 0.64f);
                p.lineTo (0.56f, 0.86f);
                p.lineTo (0.66f, 0.81f);
                p.lineTo (0.55f, 0.6f);
                p.lineTo (0.74f, 0.6f);
                p.closeSubPath();
                break;
            case Kind::pencilTool: // 연필 (빗금 막대 + 뾰족한 끝)
            {
                juce::Path body;
                body.addRectangle (0.0f, -0.07f, 0.5f, 0.14f);
                body.addTriangle (0.5f, -0.07f, 0.5f, 0.07f, 0.64f, 0.0f);
                body.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::pi * 0.75f).translated (0.72f, 0.28f));
                p.addPath (body);
                break;
            }
            case Kind::brushTool: // 붓 (손잡이 + 둥근 털)
            {
                juce::Path b;
                b.addRectangle (0.0f, -0.05f, 0.38f, 0.1f);
                b.addEllipse (0.36f, -0.11f, 0.3f, 0.22f);
                b.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::pi * 0.75f).translated (0.74f, 0.26f));
                p.addPath (b);
                p.addEllipse (0.16f, 0.7f, 0.14f, 0.1f);
                break;
            }
            case Kind::velocityTool: // 높이가 다른 막대 (세기)
                p.addRectangle (0.2f, 0.6f, 0.12f, 0.22f);
                p.addRectangle (0.44f, 0.4f, 0.12f, 0.42f);
                p.addRectangle (0.68f, 0.2f, 0.12f, 0.62f);
                break;
            case Kind::automationTool: // 꺾은선과 점 (오토메이션 곡선)
            {
                juce::Path line;
                line.startNewSubPath (0.14f, 0.7f);
                line.lineTo (0.38f, 0.34f);
                line.lineTo (0.62f, 0.6f);
                line.lineTo (0.86f, 0.26f);
                juce::PathStrokeType (0.07f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, line);
                for (auto c : { juce::Point<float> (0.38f, 0.34f), juce::Point<float> (0.62f, 0.6f) })
                    p.addEllipse (c.x - 0.09f, c.y - 0.09f, 0.18f, 0.18f);
                break;
            }
            case Kind::splitTool: // 가위
            {
                juce::Path blades;
                blades.startNewSubPath (0.3f, 0.18f);
                blades.lineTo (0.62f, 0.62f);
                blades.startNewSubPath (0.7f, 0.18f);
                blades.lineTo (0.38f, 0.62f);
                juce::PathStrokeType (0.08f).createStrokedPath (p, blades);
                juce::Path rings;
                rings.addEllipse (0.2f, 0.62f, 0.2f, 0.2f);
                rings.addEllipse (0.6f, 0.62f, 0.2f, 0.2f);
                juce::Path rs;
                juce::PathStrokeType (0.07f).createStrokedPath (rs, rings);
                p.addPath (rs);
                break;
            }
            case Kind::selectMod: // 점선 사각형 (여러 개 고르기)
            {
                juce::Path box;
                box.addRoundedRectangle (0.22f, 0.22f, 0.56f, 0.56f, 0.06f);
                juce::Path dashed;
                const float dashes[] = { 0.1f, 0.07f };
                juce::PathStrokeType (0.08f).createDashedStroke (dashed, box, dashes, 2);
                p.addPath (dashed);
                p.addTriangle (0.5f, 0.5f, 0.5f, 0.86f, 0.76f, 0.72f);
                break;
            }
            case Kind::copyMod:  // 겹친 두 사각형 (끌어서 복사)
            {
                juce::Path a, b;
                a.addRoundedRectangle (0.2f, 0.2f, 0.42f, 0.42f, 0.06f);
                b.addRoundedRectangle (0.38f, 0.38f, 0.42f, 0.42f, 0.06f);
                juce::PathStrokeType (0.08f).createStrokedPath (p, a);
                juce::Path bs;
                juce::PathStrokeType (0.08f).createStrokedPath (bs, b);
                p.addPath (bs);
                break;
            }
            case Kind::left:
                p.addTriangle (0.64f, 0.24f, 0.64f, 0.76f, 0.3f, 0.5f);
                break;
            case Kind::right:
                p.addTriangle (0.36f, 0.24f, 0.36f, 0.76f, 0.7f, 0.5f);
                break;
            case Kind::rewind:
                p.addRoundedRectangle (0.22f, 0.24f, 0.08f, 0.52f, 0.02f);
                p.addTriangle (0.74f, 0.24f, 0.74f, 0.76f, 0.34f, 0.5f);
                break;
            case Kind::expand:   // 바깥 모서리로 벌어지는 화살표 두 개 (크게 보기)
            case Kind::collapse: // 안으로 모이는 화살표 두 개 (원래 크기)
            {
                juce::Path s;
                const auto out = kind == Kind::expand;
                const auto corner = [&] (float cx, float cy, float dx, float dy)
                {
                    // 모서리 꺾쇠: (cx,cy)가 꺾이는 점, dx·dy는 팔 방향
                    s.startNewSubPath (cx + dx * 0.22f, cy);
                    s.lineTo (cx, cy);
                    s.lineTo (cx, cy + dy * 0.22f);
                };
                if (out)
                {
                    corner (0.2f, 0.2f, 1.0f, 1.0f);
                    corner (0.8f, 0.8f, -1.0f, -1.0f);
                    s.startNewSubPath (0.22f, 0.22f); s.lineTo (0.42f, 0.42f);
                    s.startNewSubPath (0.78f, 0.78f); s.lineTo (0.58f, 0.58f);
                }
                else
                {
                    corner (0.44f, 0.44f, -1.0f, -1.0f);
                    corner (0.56f, 0.56f, 1.0f, 1.0f);
                    s.startNewSubPath (0.2f, 0.2f); s.lineTo (0.42f, 0.42f);
                    s.startNewSubPath (0.8f, 0.8f); s.lineTo (0.58f, 0.58f);
                }
                juce::PathStrokeType (0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                break;
            }
            case Kind::hand: // 편 손 (화면 옮기기)
            {
                const float tops[] = { 0.25f, 0.16f, 0.18f, 0.27f };
                for (int i = 0; i < 4; ++i)
                    p.addRoundedRectangle (0.33f + (float) i * 0.125f, tops[i], 0.092f, 0.62f - tops[i], 0.046f);
                p.addRoundedRectangle (0.33f, 0.5f, 0.467f, 0.36f, 0.14f);
                juce::Path thumb;
                thumb.addRoundedRectangle (-0.05f, 0.0f, 0.1f, 0.34f, 0.05f);
                p.addPath (thumb, juce::AffineTransform::rotation (-0.72f).translated (0.17f, 0.46f));
                break;
            }
            case Kind::chat: // 말풍선 (AI 와 대화)
            {
                juce::Path b;
                b.startNewSubPath (0.3f, 0.2f);
                b.lineTo (0.7f, 0.2f);
                b.quadraticTo (0.84f, 0.2f, 0.84f, 0.34f);
                b.lineTo (0.84f, 0.52f);
                b.quadraticTo (0.84f, 0.66f, 0.7f, 0.66f);
                b.lineTo (0.46f, 0.66f);
                b.lineTo (0.28f, 0.82f);
                b.lineTo (0.28f, 0.66f);
                b.quadraticTo (0.16f, 0.64f, 0.16f, 0.52f);
                b.lineTo (0.16f, 0.34f);
                b.quadraticTo (0.16f, 0.2f, 0.3f, 0.2f);
                b.closeSubPath();
                juce::PathStrokeType (0.085f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, b);
                for (int i = 0; i < 3; ++i)
                    p.addEllipse (0.32f + (float) i * 0.145f, 0.395f, 0.075f, 0.075f);
                break;
            }
            case Kind::pointer: // 화살표 (조작)
                p.startNewSubPath (0.28f, 0.14f);
                p.lineTo (0.28f, 0.78f);
                p.lineTo (0.43f, 0.64f);
                p.lineTo (0.53f, 0.86f);
                p.lineTo (0.64f, 0.81f);
                p.lineTo (0.545f, 0.6f);
                p.lineTo (0.75f, 0.58f);
                p.closeSubPath();
                break;
            case Kind::zoomIn:  // 돋보기 (+ / −)
            case Kind::zoomOut:
            {
                juce::Path s;
                s.addEllipse (0.18f, 0.18f, 0.46f, 0.46f);
                s.startNewSubPath (0.58f, 0.58f); s.lineTo (0.82f, 0.82f);
                s.startNewSubPath (0.31f, 0.41f); s.lineTo (0.51f, 0.41f);
                if (kind == Kind::zoomIn)
                {
                    s.startNewSubPath (0.41f, 0.31f); s.lineTo (0.41f, 0.51f);
                }
                juce::PathStrokeType (0.08f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                break;
            }
            case Kind::chevronUp:
            case Kind::chevronDown:
            case Kind::chevronLeft:
            case Kind::chevronRight:
            {
                // 접기·펼치기 꺾쇠 (M3 expand_less / expand_more)
                juce::Path s;
                if (kind == Kind::chevronUp)        { s.startNewSubPath (0.22f, 0.62f); s.lineTo (0.5f, 0.34f); s.lineTo (0.78f, 0.62f); }
                else if (kind == Kind::chevronDown) { s.startNewSubPath (0.22f, 0.38f); s.lineTo (0.5f, 0.66f); s.lineTo (0.78f, 0.38f); }
                else if (kind == Kind::chevronLeft) { s.startNewSubPath (0.62f, 0.22f); s.lineTo (0.34f, 0.5f); s.lineTo (0.62f, 0.78f); }
                else                                { s.startNewSubPath (0.38f, 0.22f); s.lineTo (0.66f, 0.5f); s.lineTo (0.38f, 0.78f); }
                juce::PathStrokeType (0.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                break;
            }
            case Kind::home: // 지붕 있는 집
            {
                juce::Path s;
                s.startNewSubPath (0.2f, 0.48f); s.lineTo (0.5f, 0.22f); s.lineTo (0.8f, 0.48f);
                s.startNewSubPath (0.3f, 0.42f); s.lineTo (0.3f, 0.78f); s.lineTo (0.7f, 0.78f); s.lineTo (0.7f, 0.42f);
                juce::PathStrokeType (0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                break;
            }
            case Kind::refresh: // 돌아가는 화살표
            {
                juce::Path s;
                s.addCentredArc (0.5f, 0.52f, 0.25f, 0.25f, 0.0f, 0.5f, juce::MathConstants<float>::twoPi - 0.2f, true);
                juce::PathStrokeType (0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                p.addTriangle (0.5f, 0.15f, 0.5f, 0.39f, 0.68f, 0.27f);
                break;
            }
            case Kind::popOut: // 작은 창으로 띄우기: 네모 + 오른쪽 위로 나가는 화살표
            case Kind::dock:   // 다시 붙이기: 네모 + 안으로 들어오는 화살표
            {
                juce::Path s;
                s.startNewSubPath (0.46f, 0.22f); s.lineTo (0.24f, 0.22f); s.lineTo (0.24f, 0.78f);
                s.lineTo (0.78f, 0.78f); s.lineTo (0.78f, 0.56f);
                if (kind == Kind::popOut)
                {
                    s.startNewSubPath (0.5f, 0.52f); s.lineTo (0.8f, 0.22f);
                    s.startNewSubPath (0.6f, 0.2f); s.lineTo (0.8f, 0.2f); s.lineTo (0.8f, 0.4f);
                }
                else
                {
                    s.startNewSubPath (0.8f, 0.2f); s.lineTo (0.52f, 0.48f);
                    s.startNewSubPath (0.52f, 0.3f); s.lineTo (0.52f, 0.48f); s.lineTo (0.7f, 0.48f);
                }
                juce::PathStrokeType (0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                break;
            }
            case Kind::download: // 아래로 받기: 화살표 + 받침
            {
                juce::Path s;
                s.startNewSubPath (0.5f, 0.18f); s.lineTo (0.5f, 0.6f);
                s.startNewSubPath (0.31f, 0.43f); s.lineTo (0.5f, 0.62f); s.lineTo (0.69f, 0.43f);
                s.startNewSubPath (0.22f, 0.8f); s.lineTo (0.78f, 0.8f);
                juce::PathStrokeType (0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                break;
            }
            case Kind::back: // < 꺾쇠
            {
                juce::Path s;
                s.startNewSubPath (0.62f, 0.2f); s.lineTo (0.34f, 0.5f); s.lineTo (0.62f, 0.8f);
                juce::PathStrokeType (0.11f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (p, s);
                break;
            }
        }
        return p;
    }

    /** 아이콘을 상자에 맞춰 한 색으로 그린다 */
    inline void draw (juce::Graphics& g, Kind kind, juce::Rectangle<float> box, juce::Colour colour)
    {
        auto p = make (kind);
        p.applyTransform (juce::AffineTransform::scale (box.getWidth(), box.getHeight()).translated (box.getX(), box.getY()));
        g.setColour (colour);
        g.fillPath (p);
    }

    /** 트랙 종류 그림: 트랙 머리와 "트랙 추가" 창이 같은 그림을 쓴다 (파형 · 패드 · 건반 · 파일 · 음표) */
    enum class Track { audio, drums, keys, file, band };
    inline void drawTrack (juce::Graphics& g, juce::Rectangle<float> b, Track kind, juce::Colour colour)
    {
        const auto u = b.getWidth() / 18.0f;
        g.setColour (colour);
        switch (kind)
        {
            case Track::audio:
            {
                static constexpr float heights[] = { 0.35f, 0.8f, 0.5f, 1.0f, 0.45f };
                const auto w = b.getWidth() / 5.0f;
                for (int i = 0; i < 5; ++i)
                {
                    const auto h = b.getHeight() * heights[i];
                    g.fillRoundedRectangle (b.getX() + w * (float) i + 0.75f * u, b.getCentreY() - h * 0.5f, w - 1.5f * u, h, u);
                }
                break;
            }
            case Track::drums:
            {
                const auto c = (b.getWidth() - 2.0f * u) * 0.5f;
                for (int i = 0; i < 4; ++i)
                    g.fillRoundedRectangle (b.getX() + (float) (i % 2) * (c + 2.0f * u), b.getY() + (float) (i / 2) * (c + 2.0f * u), c, c, 2.0f * u);
                break;
            }
            case Track::keys:
            {
                g.drawRoundedRectangle (b.reduced (0.75f * u, 2.0f * u), 2.0f * u, 1.5f * u);
                const auto w = b.getWidth() / 3.0f;
                for (int i = 1; i < 3; ++i)
                {
                    g.fillRect (b.getX() + w * (float) i - 0.5f * u, b.getY() + 2.0f * u, u, b.getHeight() - 4.0f * u);
                    g.fillRect (b.getX() + w * (float) i - 2.0f * u, b.getY() + 2.0f * u, 4.0f * u, (b.getHeight() - 4.0f * u) * 0.55f);
                }
                break;
            }
            case Track::file:
            {
                // 모서리가 접힌 종이
                const auto r = b.reduced (3.0f * u, 1.0f * u);
                const auto fold = 5.0f * u;
                juce::Path p;
                p.startNewSubPath (r.getX(), r.getY());
                p.lineTo (r.getRight() - fold, r.getY());
                p.lineTo (r.getRight(), r.getY() + fold);
                p.lineTo (r.getRight(), r.getBottom());
                p.lineTo (r.getX(), r.getBottom());
                p.closeSubPath();
                p.startNewSubPath (r.getRight() - fold, r.getY());
                p.lineTo (r.getRight() - fold, r.getY() + fold);
                p.lineTo (r.getRight(), r.getY() + fold);
                g.strokePath (p, juce::PathStrokeType (1.6f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                break;
            }
            case Track::band:
            {
                // 이어진 두 음표
                const auto head = [&] (float x, float y) { g.fillEllipse (juce::Rectangle<float> (6.4f * u, 5.0f * u).withCentre ({ b.getX() + x * u, b.getY() + y * u })); };
                head (4.4f, 14.6f);
                head (13.6f, 13.0f);
                g.fillRect (b.getX() + 6.0f * u, b.getY() + 3.0f * u, 1.7f * u, 11.8f * u);
                g.fillRect (b.getX() + 15.2f * u, b.getY() + 1.4f * u, 1.7f * u, 11.8f * u);
                juce::Path beam;
                beam.addQuadrilateral (b.getX() + 6.0f * u, b.getY() + 3.0f * u, b.getX() + 16.9f * u, b.getY() + 1.2f * u,
                                       b.getX() + 16.9f * u, b.getY() + 4.8f * u, b.getX() + 6.0f * u, b.getY() + 6.6f * u);
                g.fillPath (beam);
                break;
            }
        }
    }

    /** 접기 규칙의 꺾쇠: 펼쳐져 있으면 ⌄, 접혀 있으면 › */
    inline void drawFoldChevron (juce::Graphics& g, juce::Rectangle<float> box, bool folded)
    {
        draw (g, folded ? Kind::chevronRight : Kind::chevronDown, box, theme::textDim);
    }
}

/** 아이콘 하나짜리 버튼. 토글이면 켜졌을 때 포인트 컬러로 칠한다.
    onHold 를 주면 길게 누르거나(0.45초) 마우스 오른쪽 단추로 누를 때 그것을 부르고, 그 누름은 클릭으로 치지 않는다. */
class IconButton : public juce::Button, private juce::Timer
{
public:
    IconButton (const juce::String& name, icons::Kind kind, bool isToggle = false)
        : juce::Button (name), kind_ (kind)
    {
        setClickingTogglesState (isToggle);
        setTooltip (name);
        setTitle (a11y::titleFor (name)); // TalkBack 은 한국어 이름을 읽는다
        setWantsKeyboardFocus (false);
    }

    /** 길게 누르기 · 오른쪽 클릭 (더 많은 선택지 메뉴 등). */
    std::function<void()> onHold;
    static constexpr int holdMs = 450;

    /** 오른쪽 위 작은 점 (딸린 모드가 켜져 있다는 표시). 투명색이면 없음. */
    void setBadge (juce::Colour c)
    {
        if (c != badge_)
        {
            badge_ = c;
            repaint();
        }
    }
    juce::Colour badge() const { return badge_; }

    void buttonStateChanged() override
    {
        // 켜지면 바탕이 가운데서 커지며 나타나고, 꺼지면 줄며 사라진다
        on_.set (getToggleState() ? 1.0f : 0.0f, 160);
    }

    /** 검사용: 켜짐 바탕이 얼마나 나와 있는지 (0..1). */
    float onAmountForTest() const { return on_.get(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        held_ = false;
        if (onHold != nullptr && e.mods.isPopupMenu())
        {
            held_ = true;
            onHold();
            return;
        }
        juce::Button::mouseDown (e);
        if (onHold != nullptr && ! getTriggeredOnMouseDown())
        {
            pressed_ = true;
            startTimer (holdMs);
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (held_)
            return;
        if (isTimerRunning() && (e.getDistanceFromDragStart() > 12 || ! getLocalBounds().expanded (8).contains (e.getPosition())))
            stopTimer(); // 밀고 있거나 단추 밖으로 나갔으면 길게 누르기가 아니다
        juce::Button::mouseDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        stopTimer();
        pressed_ = false;
        if (held_)
        {
            // 길게 눌러 메뉴를 띄웠으면 손을 뗄 때 클릭이 따라 나가지 않게
            held_ = false;
            setState (buttonNormal);
            return;
        }
        juce::Button::mouseUp (e);
    }

    void setIcon (icons::Kind kind)
    {
        if (kind != kind_)
        {
            kind_ = kind;
            // 재생 단추는 멈춤 모양이 되면 "일시 정지"로 읽는다
            if (kind == icons::Kind::pause)
                setTitle (juce::String::fromUTF8 ("일시 정지"));
            else if (kind == icons::Kind::play)
                setTitle (juce::String::fromUTF8 ("재생"));
            repaint();
        }
    }

    icons::Kind kind() const { return kind_; }
    juce::Colour onFill() const { return onFill_; }
    juce::Colour onIcon() const { return onIcon_; }
    juce::Colour offIcon() const { return offIcon_; }

    /** 켜졌을 때 바탕 대신 아이콘만 색을 바꿀지 (재생 버튼 등). */
    void setTintOnly (bool tintOnly) { tintOnly_ = tintOnly; }
    /** 켜졌을 때 바탕·아이콘 색 (사이클은 노란색). */
    void setOnColours (juce::Colour fill, juce::Colour icon) { onFill_ = fill; onIcon_ = icon; }
    /** 꺼졌을 때 아이콘 색 (녹음 단추는 늘 빨간 원). */
    void setIconColour (juce::Colour c) { offIcon_ = c; }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        // M3 아이콘 버튼: 평소엔 바탕 없이 아이콘만, 켜지면 tonal 바탕, 누르면 상태 레이어.
        // 켜고 꺼질 때 바탕은 가운데서 커지거나 줄고, 아이콘 색은 그사이를 지난다
        const auto k = on_.get();
        auto fill = juce::Colours::transparentBlack;
        const auto iconColour = offIcon_.interpolatedWith (tintOnly_ ? theme::primary : onIcon_, k);

        if (k > 0.0f && ! tintOnly_)
            fill = onFill_;

        auto r = getLocalBounds().toFloat();
        if (! fill.isTransparent())
        {
            const auto scale = 0.7f + 0.3f * k;
            const auto grown = r.withSizeKeepingCentre (r.getWidth() * scale, r.getHeight() * scale);
            if (k < 1.0f && (down || (highlighted && isEnabled())))
            {
                g.setColour (iconColour.withAlpha (down ? 0.10f : 0.08f));
                g.fillRoundedRectangle (r.reduced (1.0f), r.getHeight() * 0.5f - 1.0f);
            }
            theme::drawButtonShape (g, grown, fill.withMultipliedAlpha (juce::jmin (1.0f, k * 1.4f)), down, isEnabled());
        }
        else if (down || (highlighted && isEnabled()))
        {
            // M3 아이콘 버튼: 바탕 없이 상태 레이어만 (원)
            g.setColour (iconColour.withAlpha (down ? 0.10f : 0.08f));
            if (r.getWidth() > r.getHeight() * 1.2f)
                g.fillRoundedRectangle (r.reduced (1.0f), r.getHeight() * 0.5f - 1.0f);
            else
            {
                const auto d = juce::jmin (r.getWidth(), r.getHeight()) - 2.0f;
                g.fillEllipse (r.withSizeKeepingCentre (d, d));
            }
        }

        const auto body = r;
        const auto size = juce::jmin (body.getWidth(), body.getHeight()) * 0.5f;
        const auto iconArea = body.withSizeKeepingCentre (size, size);
        auto path = icons::make (kind_);
        path.applyTransform (juce::AffineTransform::scale (size, size).translated (iconArea.getX(), iconArea.getY()));

        g.setColour (isEnabled() ? iconColour : theme::textDim.withAlpha (0.5f));
        g.fillPath (path);

        if (! badge_.isTransparent())
        {
            const auto d = juce::jlimit (6.0f, 9.0f, body.getHeight() * 0.2f);
            const auto dot = juce::Rectangle<float> (d, d).withCentre ({ iconArea.getRight() + d * 0.3f, iconArea.getY() - d * 0.1f });
            g.setColour (theme::surface);
            g.fillEllipse (dot.expanded (1.5f));
            g.setColour (badge_);
            g.fillEllipse (dot);
        }
    }

private:
    void timerCallback() override
    {
        stopTimer();
        if (onHold == nullptr || ! pressed_)
            return;
        held_ = true;
        setState (buttonNormal);
        onHold();
    }

    icons::Kind kind_;
    ui::Glide on_ { *this };
    bool tintOnly_ = false, held_ = false, pressed_ = false;
    juce::Colour onFill_ = theme::selected, onIcon_ = theme::onSelected, offIcon_ = theme::text, badge_;
};

} // namespace pd
