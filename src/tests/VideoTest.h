#pragma once

#include "TestUtils.h"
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

inline void selfTestVideo (test::Checker& check)
{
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
