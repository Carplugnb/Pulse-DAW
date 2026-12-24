#pragma once

#include "TestUtils.h"
#include "../engine/VideoPicture.h"
#include "../engine/VideoTrack.h"

namespace pd
{

/** 붙여 둔 영상: 재생 위치의 그림 · 놓는 자리 · 되돌리기 · 저장. 진짜 코덱은 기기에서 본다 (DeviceScenarioMore 의 '영상').
    PD_SELFTEST_ONLY=video */
namespace videotest
{
    /** 밝기가 시각을 말해 주는 가짜 영상 (초마다 20씩 밝아진다) */
    struct Fake final : public phonevideo::Reader
    {
        explicit Fake (int* opened) { ++*opened; info_.seconds = 8.0; info_.fps = 30.0; info_.width = 640; info_.height = 360; info_.codec = "video/avc"; }
        juce::Image frameAt (double t) override
        {
            juce::Image i (juce::Image::RGB, 64, 36, false);
            juce::Graphics g (i);
            const auto level = (juce::uint8) juce::jlimit (0, 255, 40 + 20 * (int) t);
            g.fillAll (juce::Colour (level, level, level));
            return i;
        }
    };
    inline int brightness (const juce::Image& i) { return i.isValid() ? (int) i.getPixelAt (i.getWidth() / 2, i.getHeight() / 2).getGreen() : -1; }
    struct ScopedFake
    {
        ScopedFake()
        {
            phonevideo::Reader::madeUp = [this] (const juce::File& f) -> std::unique_ptr<phonevideo::Reader>
            {
                if (! f.existsAsFile() || f.getFileName().contains ("broken"))
                    return {};
                return std::make_unique<Fake> (&opened);
            };
        }
        ~ScopedFake() { phonevideo::Reader::madeUp = nullptr; }
        int opened = 0;
    };
}

/** 코덱이 메모리에 풀어 준 그림: 기기마다 다른 모양을 같은 그림으로 읽고, 그릇 밖은 읽지 않는다 */
inline void selfTestVideoPicture (test::Checker& check)
{
    namespace vp = videopicture;
    constexpr int w = 96, h = 64;
    // 왼쪽 위 빨강 · 오른쪽 위 초록 · 왼쪽 아래 파랑 · 오른쪽 아래 회색 (BT.601 좁은 범위)
    const auto yuv = [] (int x, int y) -> std::array<int, 3>
    {
        return y < h / 2 ? (x < w / 2 ? std::array<int, 3> { 82, 90, 240 } : std::array<int, 3> { 145, 54, 34 })
                         : (x < w / 2 ? std::array<int, 3> { 41, 240, 110 } : std::array<int, 3> { 126, 128, 128 });
    };
    const auto fill = [&] (const vp::Layout& l, size_t size)
    {
        std::vector<uint8_t> to (size, 7);
        const auto put = [&] (size_t plane, int across, int down, int value)
        {
            auto* p = to.data() + l.plane[plane].offset + (size_t) down * (size_t) l.plane[plane].row + (size_t) across * (size_t) l.plane[plane].step;
            if (l.sampleBytes == 2)
                *p++ = 0;
            *p = (uint8_t) value;
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const auto c = yuv (x, y);
                put (0, x, y, c[0]);
                if (x % 2 == 0 && y % 2 == 0)
                    for (size_t i = 1; i < 3; ++i)
                        put (i, x / 2, y / 2, c[i]);
            }
        return to;
    };
    const auto right = [] (const juce::Image& i, int turned)
    {
        if (! i.isValid())
            return false;
        const auto near = [&] (float x, float y, juce::Colour want)
        {
            const auto c = i.getPixelAt ((int) (x * (float) i.getWidth()), (int) (y * (float) i.getHeight()));
            return std::abs (c.getRed() - want.getRed()) < 12 && std::abs (c.getGreen() - want.getGreen()) < 12 && std::abs (c.getBlue() - want.getBlue()) < 12;
        };
        const juce::Colour red (255, 0, 0), green (0, 255, 0), blue (0, 0, 255), grey (128, 128, 128);
        return turned == 90 ? near (0.2f, 0.2f, blue) && near (0.8f, 0.2f, red) && near (0.2f, 0.8f, grey) && near (0.8f, 0.8f, green)
                            : near (0.2f, 0.2f, red) && near (0.8f, 0.2f, green) && near (0.2f, 0.8f, blue) && near (0.8f, 0.8f, grey);
    };
    struct Shape { const char* name; int colours, stride, slice; size_t size; };
    juce::StringArray wrong;
    for (const auto& s : { Shape { "I420", 19, 96, 64, 96 * 64 * 3 / 2 }, Shape { "I420 with gaps", 19, 128, 80, 128 * 80 * 3 / 2 }, Shape { "NV12", 21, 96, 64, 96 * 64 * 3 / 2 },
                           Shape { "NV12 with gaps", 21, 128, 96, 128 * 96 * 3 / 2 }, Shape { "P010", 54, 256, 64, 256 * 64 * 3 / 2 } })
    {
        const auto l = vp::fromFormat (s.colours, w, h, s.stride, s.slice, {}, s.size);
        const auto data = fill (l, s.size);
        for (const auto turned : { 0, 90 })
            if (const auto i = vp::draw (data.data(), data.size(), l, turned, 48, false); ! right (i, turned) || juce::jmax (i.getWidth(), i.getHeight()) != 48)
                wrong.add (juce::String (s.name) + " turned " + juce::String (turned));
        // 줄 수를 알려 주지 않는 코덱: 그릇의 크기에서 센다
        if (! right (vp::draw (data.data(), data.size(), vp::fromFormat (s.colours, w, h, s.stride, 0, {}, s.size), 0, 48, false), 0))
            wrong.add (juce::String (s.name) + " without a slice height");
        // 자리 표(image-data)로도 같은 그림
        std::array<uint32_t, 26> table { 1, 3, (uint32_t) w, (uint32_t) h, l.sampleBytes == 2 ? 10u : 8u, l.sampleBytes == 2 ? 16u : 8u };
        for (size_t i = 0; i < 3; ++i)
        {
            const std::array<uint32_t, 5> p { (uint32_t) l.plane[i].offset, (uint32_t) l.plane[i].step, (uint32_t) l.plane[i].row, i == 0 ? 1u : 2u, i == 0 ? 1u : 2u };
            std::copy (p.begin(), p.end(), table.begin() + 6 + (int) (5 * i));
        }
        if (! right (vp::draw (data.data(), data.size(), vp::fromImageData (table.data(), sizeof (table), {}), 0, 48, false), 0))
            wrong.add (juce::String (s.name) + " by its table");
        // 틀린 말을 하는 코덱: 그릇을 넘으면 그리지 않는다 (S24 에서 꺼지던 자리)
        table[8] = 5120;
        if (vp::draw (data.data(), data.size(), vp::fromImageData (table.data(), sizeof (table), {}), 0, 48, false).isValid() || vp::draw (data.data(), 100, l, 0, 48, false).isValid()
            || vp::draw (nullptr, data.size(), l, 0, 48, false).isValid() || vp::fromFormat (s.colours, w, h, s.stride, s.slice, {}, 200).fits (200))
            wrong.add (juce::String (s.name) + " reads past its end");
    }
    check (wrong.isEmpty(), "a decoded picture looks the same however the phone lays it out, and nothing is read past its end" + (wrong.isEmpty() ? juce::String() : ": " + wrong.joinIntoString (", ")));
    // 볼 곳만 잘라서 (1080 줄 영상은 1088 줄로 풀린다)
    const auto l = vp::fromFormat (21, w, h, 96, 64, { 0, 0, w / 2, h / 2 }, 96 * 64 * 3 / 2);
    const auto part = vp::draw (fill (l, 96 * 64 * 3 / 2).data(), 96 * 64 * 3 / 2, l, 0, 200, false);
    check (part.getWidth() == w / 2 && part.getHeight() == h / 2 && part.getPixelAt (40, 28).getRed() > 240 && part.getPixelAt (40, 28).getGreen() < 12, "only the visible part of it is shown");
}

inline void selfTestVideo (test::Checker& check)
{
    selfTestVideoPicture (check);
    using videotest::brightness;
    videotest::ScopedFake fake;
    const auto folder = test::freshFolder ("video");
    Session session (folder, false);
    session.newProject (Session::ProjectTemplate::empty);
    auto& v = session.video();
    check (! v.has() && ! v.at (1.0).isValid(), "a new song has no video");
    session.audioFolder().createDirectory();
    const auto file = session.audioFolder().getChildFile ("clip.mp4");
    file.replaceWithText ("not really a video");
    v.set (file, "clip.mp4");
    test::pumpUntil ([&] { return v.has(); }, 1000);
    check (v.has() && v.name() == "clip.mp4" && v.start() == 0.0, "a video goes on the song");
    const auto a = brightness (v.waitFor (2.5, 3000)), b = brightness (v.waitFor (5.1, 3000)), c = brightness (v.waitFor (0.2, 3000));
    check (a == 80 && b == 140 && c == 40 && v.info().seconds == 8.0, "it shows the picture of each moment, forwards and back (" + juce::String (a) + ", " + juce::String (b) + ", " + juce::String (c) + ")");
    v.setStart (3.0);
    test::pumpMessages (60);
    check (v.start() == 3.0 && ! v.at (1.0).isValid() && brightness (v.waitFor (5.5, 3000)) == 80 && ! v.at (12.0).isValid(), "moving it moves the picture, and outside it there is none");
    session.undoManager().undo();
    test::pumpMessages (60);
    check (v.has() && v.start() == 0.0, "undo puts it back");
    const auto openedBefore = fake.opened;
    v.rest();
    test::pumpMessages (100);
    check (brightness (v.waitFor (4.0, 3000)) == 120 && fake.opened == openedBefore + 1, "a closed window lets the decoder go, and opens it again when needed");

    check (session.save(), "it is saved with the song");
    const auto saved = session.currentFile();
    session.newProject (Session::ProjectTemplate::empty);
    test::pumpMessages (60);
    check (! v.has(), "another song doesn't have it");
    check (session.open (saved), "the song opens again");
    test::pumpUntil ([&] { return v.has(); }, 1000);
    check (v.has() && v.file().existsAsFile() && brightness (v.waitFor (1.5, 3000)) == 60, "with its video");
    v.remove();
    test::pumpMessages (60);
    check (! v.has() && file.existsAsFile(), "taking it off keeps the file, so undo can bring it back");
    session.undoManager().undo();
    test::pumpMessages (60);
    check (v.has(), "and does");
    {
        const auto bad = session.audioFolder().getChildFile ("broken.mp4");
        bad.replaceWithText ("x");
        v.set (bad, "broken.mp4");
        test::pumpUntil ([&] { return v.file() == bad; }, 1000);
        v.waitFor (0.5, 2000);
        check (v.problem().isNotEmpty(), "a video that can't be opened says why (" + v.problem() + ")");
    }
    folder.deleteRecursively();
}

} // namespace pd
