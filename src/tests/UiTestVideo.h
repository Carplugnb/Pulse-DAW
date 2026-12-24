#pragma once

#include "VideoTest.h"
#include "../ui/FileTransfer.h"
#include "../ui/MainComponent.h"
#include "../ui/ProjectBrowser.h"

namespace pd
{

/** 영상 보며 만들기: 동영상을 가져오면 창이 뜨고, 재생 위치를 따라가고, 만지면 재생 · 훑기, 내보내기는 그 영상부터 권한다. 영상은 가짜(videotest::Fake).
    PD_UITEST_ONLY=video */
template <typename Snapshot, typename Pump>
void uiTestVideo (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    const auto oldBounds = main.getBounds();
    const videotest::ScopedFake fake;
    if (main.homeShown())
        main.closeHome();
    main.setSize (1280, 800);
    session.newProject (Session::ProjectTemplate::empty);
    main.showPanel (MainComponent::Panel::editor);
    pump (150);
    check (main.videoWindow() == nullptr, "a song without a video has no video window");

    const auto folder = test::freshFolder ("ui-video");
    const auto file = folder.getChildFile ("mv.mp4");
    file.replaceWithText ("not really a video");
    FileTransfer transfer (session);
    juce::String said;
    auto done = false, ok = false;
    transfer.importPicked ({ { juce::URL (file), "mv.mp4" } }, 0.0, [&] (bool good, const juce::String& message) { done = true; ok = good; said = message; });
    for (int i = 0; i < 100 && ! done; ++i)
        pump (30);
    pump (500);
    check (ok && session.video().has() && said.startsWith (u8 ("영상을")), "importing a video file puts its picture on the song (" + said + ")");
    auto* window = main.videoWindow();
    auto* view = main.videoView();
    if (! check (window != nullptr && view != nullptr && window->isVisible(), "and a window with it appears by itself"))
        return;

    const auto shows = [&] (double seconds, int level)
    {
        session.seek (session.secondsToBeats (seconds));
        for (int i = 0; i < 40 && videotest::brightness (view->shown()) != level; ++i)
            pump (30);
        return videotest::brightness (view->shown()) == level;
    };
    check (shows (5.1, 140) && shows (2.2, 80), "the picture follows the playhead, forwards and back (" + juce::String (videotest::brightness (view->shown())) + ")");
    snapshot ("98-video-tablet");

    // 만지기: 톡 = 재생 · 멈춤, 끌기 = 훑기
    const auto touch = [&] (juce::Point<float> from, juce::Point<float> to)
    {
        const auto at = [&] (juce::Point<float> p, bool dragged)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, juce::Time::getCurrentTime(), from,
                                     juce::Time::getCurrentTime(), 1, dragged);
        };
        view->mouseDown (at (from, false));
        if (to != from)
            view->mouseDrag (at (to, true));
        view->mouseUp (at (to, to != from));
    };
    const auto middle = view->getLocalBounds().toFloat().getCentre();
    touch (middle, middle);
    pump (80);
    const auto played = session.isPlaying();
    touch (middle, middle);
    pump (80);
    check (played && ! session.isPlaying(), "a tap plays, another stops");
    session.seek (session.secondsToBeats (2.0));
    touch (middle, middle + juce::Point<float> ((float) view->getWidth() * 0.3f, 0.0f));
    const auto scrubbed = session.beatsToSeconds (session.positionBeats());
    check (std::abs (scrubbed - 5.0) < 0.1, "dragging sideways scrubs through it (" + juce::String (scrubbed, 2) + " s)");

    // 영상이 곡의 중간에서 시작할 때
    session.video().setStart (3.0);
    pump (120);
    session.seek (0.0);
    pump (150);
    check (! view->shown().isValid(), "before the video starts there is no picture");
    snapshot ("98-video-before-start");
    session.undoManager().undo();
    pump (120);

    // 닫기 → 다시 열기, 떼기 → 저절로 닫힘
    window->dockButton().triggerClick();
    pump (500);
    check (main.videoWindow() == nullptr && session.video().has(), "closing the window keeps the video on the song");
    main.arrange().onVideo();
    pump (500);
    view = main.videoView();
    check (main.videoWindow() != nullptr && view != nullptr && shows (1.0, 60), "and it can be opened again from the track menu");

    // 내보내기는 이 영상부터
    {
        ExportPage plain, page ({}, true);
        check (plain.options().format != Session::ExportOptions::Format::mp4 && page.options().format == Session::ExportOptions::Format::mp4, "the export page offers the video first when there is one");
        page.setSize (560, 700);
        pump (30);
        juce::Rectangle<int> whole;
        check (page.formatControl().numOptions() == plain.formatControl().numOptions() + 1, "with every other format still there");
    }
    main.showExport();
    pump (200);
    snapshot ("98-video-export");
    main.showOverlay (nullptr);

    // 폰: 창이 화면 안에, 너무 크지 않게
    for (const auto& [name, w, h] : { std::tuple<const char*, int, int> { "phone", 800, 360 }, { "upright", 412, 880 } })
    {
        main.setSize (w, h);
        pump (300);
        const auto b = main.videoWindow() != nullptr ? main.videoWindow()->getBounds() : juce::Rectangle<int>();
        check (! b.isEmpty() && main.getLocalBounds().contains (b), juce::String ("the window stays inside a ") + name + " (" + b.toString() + ")");
        snapshot (juce::String ("98-video-") + name);
    }
    main.setSize (1280, 800);
    session.video().remove();
    pump (600);
    check (main.videoWindow() == nullptr, "taking the video off closes its window");
    session.undoManager().undo();
    pump (500);
    check (main.videoWindow() != nullptr, "undo brings both back");
    session.newProject (Session::ProjectTemplate::empty);
    pump (600);
    check (main.videoWindow() == nullptr, "another song has no window");
    main.setBounds (oldBounds);
    folder.deleteRecursively();
}

} // namespace pd
