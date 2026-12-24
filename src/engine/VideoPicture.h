#pragma once

#include <array>
#include <cstring>
#include <juce_graphics/juce_graphics.h>

/** 영상 코덱이 메모리에 풀어 준 그림 한 장(YUV 4:2:0)을 화면에 쓸 작은 그림으로.

    같은 "YUV 420" 이라도 기기마다 놓인 모양이 다르다: 줄 사이의 빈칸, 색이 따로 있는지(I420) 번갈아 있는지(NV12), 한 점이
    한 바이트인지 두 바이트인지(10비트 영상). 코덱이 알려 주는 것을 다 믿지 않고, 그릇의 크기를 넘어 읽을 자리는 하나도 없는지
    먼저 본다. 맞지 않으면 그림을 만들지 않는다 (갤럭시 S24 에서는 알려 준 대로 읽다가 앱이 꺼졌다). */
namespace pd::videopicture
{
struct Plane
{
    size_t offset = 0; // 첫 점
    int step = 1;      // 옆 점까지
    int row = 0;       // 아랫줄까지
};

struct Layout
{
    int width = 0, height = 0;       // 코덱이 푼 크기 (줄 사이 빈칸은 뺀)
    juce::Rectangle<int> visible;    // 그 가운데 볼 곳
    int sampleBytes = 1;             // 2 = 10비트 (윗 바이트만 읽는다)
    std::array<Plane, 3> plane {};   // Y U V

    /** 모든 점이 size 바이트 안에 있는지 */
    bool fits (size_t size) const
    {
        if (width <= 0 || height <= 0 || width > 16384 || height > 16384 || visible.isEmpty() || ! juce::Rectangle<int> (width, height).contains (visible))
            return false;
        for (size_t i = 0; i < 3; ++i)
        {
            const auto& p = plane[i];
            const auto w = (size_t) (i == 0 ? width : (width + 1) / 2), h = (size_t) (i == 0 ? height : (height + 1) / 2);
            if (p.step < sampleBytes || (size_t) juce::jmax (0, p.row) < (w - 1) * (size_t) p.step + (size_t) sampleBytes
                || p.offset + (h - 1) * (size_t) p.row + (w - 1) * (size_t) p.step + (size_t) sampleBytes > size)
                return false;
        }
        return true;
    }
};

/** 코덱이 그림마다 붙여 주는 자리 표 ("image-data": 안드로이드의 MediaImage2, 104 바이트). 가장 믿을 만하다. */
inline Layout fromImageData (const void* data, size_t size, juce::Rectangle<int> crop)
{
    Layout l;
    uint32_t v[26];
    if (data == nullptr || size < sizeof (v))
        return l;
    std::memcpy (v, data, sizeof (v));
    // 갈래(1 = YUV), 면의 수, 너비, 높이, 쓰는 비트, 차지하는 비트, 그다음 면마다 {자리, 옆, 아래, 가로 줄임, 세로 줄임}
    if (v[0] != 1 || v[1] != 3 || v[2] > 16384 || v[3] > 16384 || (v[5] != 8 && v[5] != 16) || v[9] != 1 || v[10] != 1
        || v[14] != 2 || v[15] != 2 || v[19] != 2 || v[20] != 2)
        return l;
    l.width = (int) v[2];
    l.height = (int) v[3];
    l.sampleBytes = v[5] == 16 ? 2 : 1;
    for (size_t i = 0; i < 3; ++i)
        l.plane[i] = { v[6 + 5 * i], (int) v[7 + 5 * i], (int) v[8 + 5 * i] };
    l.visible = crop.isEmpty() ? juce::Rectangle<int> (l.width, l.height) : crop;
    return l;
}

/** 자리 표가 없을 때: 색의 모양 번호와 줄의 길이로. 줄 수(slice-height)를 안 알려 주거나 틀리게 알려 주는 코덱이 있어서,
    그릇의 크기에서 거꾸로 센 것도 해 본다. */
inline Layout fromFormat (int colours, int width, int height, int stride, int sliceHeight, juce::Rectangle<int> crop, size_t size)
{
    const auto planar = colours == 19 || colours == 20;
    const auto deep = colours == 54; // P010
    const auto make = [&] (int slice)
    {
        Layout l;
        l.sampleBytes = deep ? 2 : 1;
        l.width = width;
        l.height = height;
        l.visible = crop.isEmpty() ? juce::Rectangle<int> (width, height) : crop;
        const auto row = juce::jmax (stride, width * l.sampleBytes);
        const auto after = (size_t) row * (size_t) slice;
        l.plane[0] = { 0, l.sampleBytes, row };
        if (planar)
        {
            const auto half = (row + 1) / 2;
            l.plane[1] = { after, 1, half };
            l.plane[2] = { after + (size_t) half * (size_t) ((slice + 1) / 2), 1, half };
        }
        else
        {
            l.plane[1] = { after, 2 * l.sampleBytes, row };
            l.plane[2] = { after + (size_t) l.sampleBytes, 2 * l.sampleBytes, row };
        }
        return l;
    };
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
        return {};
    const auto counted = (int) juce::jmin ((size_t) 16384, size * 2 / (3 * (size_t) juce::jmax (stride, width * (deep ? 2 : 1))));
    const auto likely = counted > height && counted <= height + 64 && counted % 2 == 0;
    for (const auto slice : { sliceHeight, likely ? counted : height, height })
        if (slice >= height)
            if (const auto l = make (slice); l.fits (size))
                return l;
    return {};
}

/** 줄인 그림 (가까운 점 하나씩, 돌려 놓으면서). 자리가 맞지 않으면 빈 그림 */
inline juce::Image draw (const uint8_t* data, size_t size, const Layout& l, int turned, int maxSide, bool wideColours)
{
    if (data == nullptr || ! l.fits (size))
        return {};
    const auto w = l.visible.getWidth(), h = l.visible.getHeight();
    const auto sideways = turned == 90 || turned == 270;
    const auto scale = juce::jmin (1.0f, (float) maxSide / (float) juce::jmax (w, h));
    const auto outW = juce::jmax (1, juce::roundToInt ((float) (sideways ? h : w) * scale)), outH = juce::jmax (1, juce::roundToInt ((float) (sideways ? w : h) * scale));
    juce::Image out (juce::Image::RGB, outW, outH, false);
    juce::Image::BitmapData bits (out, juce::Image::BitmapData::writeOnly);
    const uint8_t* plane[3];
    for (size_t i = 0; i < 3; ++i)
        plane[i] = data + l.plane[i].offset + (l.sampleBytes - 1); // 10비트: 작은 쪽이 앞이라 윗 바이트는 다음 칸에 있다
    // BT.601 · BT.709, 좁은 범위(16..235)
    const int rv = wideColours ? 459 : 409, gu = wideColours ? 55 : 100, gv = wideColours ? 136 : 208, bu = wideColours ? 541 : 516;
    for (int y = 0; y < outH; ++y)
    {
        auto* line = bits.getLinePointer (y);
        for (int x = 0; x < outW; ++x)
        {
            const auto u = ((float) x + 0.5f) / (float) outW, v = ((float) y + 0.5f) / (float) outH;
            const auto sx = turned == 90 ? v : turned == 180 ? 1.0f - u : turned == 270 ? 1.0f - v : u;
            const auto sy = turned == 90 ? 1.0f - u : turned == 180 ? 1.0f - v : turned == 270 ? u : v;
            const auto px = (size_t) (l.visible.getX() + juce::jlimit (0, w - 1, (int) (sx * (float) w)));
            const auto py = (size_t) (l.visible.getY() + juce::jlimit (0, h - 1, (int) (sy * (float) h)));
            const auto at = [&] (size_t i, size_t across, size_t down) { return (int) plane[i][down * (size_t) l.plane[i].row + across * (size_t) l.plane[i].step]; };
            const auto c = 298 * (at (0, px, py) - 16);
            const auto d = at (1, px / 2, py / 2) - 128, e = at (2, px / 2, py / 2) - 128;
            reinterpret_cast<juce::PixelRGB*> (line + x * bits.pixelStride)->setARGB (255, (juce::uint8) juce::jlimit (0, 255, (c + rv * e + 128) >> 8),
                                                                                      (juce::uint8) juce::jlimit (0, 255, (c - gu * d - gv * e + 128) >> 8),
                                                                                      (juce::uint8) juce::jlimit (0, 255, (c + bu * d + 128) >> 8));
        }
    }
    return out;
}
} // namespace pd::videopicture
