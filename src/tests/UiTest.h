#pragma once

#include "TestUtils.h"
#include "../ui/MainComponent.h"

namespace pd
{

#if JUCE_MODAL_LOOPS_PERMITTED

/** `PocketDAW --uitest`: 화면을 실제로 만들고 마우스·터치·키보드 조작을 흉내 내서 결과를 확인한다.
    여러 화면 크기의 캡처를 uitest-output 폴더에 PNG로 남긴다. 성공하면 0. */
inline int runUiTest (const juce::File& outDir)
{
    test::Checker check;
    outDir.deleteRecursively();
    outDir.createDirectory();

    const auto folder = test::freshFolder ("uitest");
    Session session (folder, true);
    auto main = std::make_unique<MainComponent> (session);
    main->setVisible (true);

    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    const auto snapshot = [&] (const juce::String& name)
    {
        pump (80);
        const auto image = main->createComponentSnapshot (main->getLocalBounds(), true, 1.0f);
        const auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (image, out);
        check.note ("snapshot " + file.getFileName() + " " + juce::String (image.getWidth()) + "x" + juce::String (image.getHeight()));
    };

    using K = PointerKind;
    const auto ev = [] (juce::Point<float> p, K kind, int clicks = 1, juce::ModifierKeys mods = {})
    {
        return PointerEvent { p, kind, mods, clicks };
    };

    /** 눌러서 여러 단계로 끌고 뗀다. */
    const auto dragPath = [&] (PointerInput& in, juce::Point<float> from, juce::Point<float> to, K kind, int index = 0)
    {
        in.down (index, ev (from, kind));
        for (int i = 1; i <= 8; ++i)
            in.drag (index, ev (from + (to - from) * ((float) i / 8.0f), kind));
        in.up (index, ev (to, kind));
    };

    const auto tap = [&] (PointerInput& in, juce::Point<float> p, K kind, int clicks = 1, juce::ModifierKeys mods = {})
    {
        in.down (0, ev (p, kind, clicks, mods));
        in.up (0, ev (p, kind, clicks, mods));
    };

    main->setSize (1280, 800);
    pump (150);
    snapshot ("01-desktop-editor");

    auto& arrange = main->arrange();
    auto& roll = main->pianoRoll();
    auto tracks = session.tracks();
    check (arrange.numHeaders() == 4, "arrange shows 4 track headers");

    //==========================================================================
    // 어레인지: 마우스
    {
        auto* keys = tracks[1];
        tap (arrange.pointer(), arrange.pointFor (18.5, 1), K::mouse, 2);
        auto* clip = session.selectedClip();
        check (keys->getClips().size() == 2 && clip != nullptr && std::abs (session.clipStartBeat (*clip) - 16.0) < 1.0e-6,
               "double-click on empty lane creates a 1-bar clip at the bar");

        dragPath (arrange.pointer(), arrange.pointFor (17.0, 1), arrange.pointFor (25.0, 2), K::mouse);
        clip = session.selectedClip();
        check (clip != nullptr && clip->getTrack() == tracks[2] && std::abs (session.clipStartBeat (*clip) - 24.0) < 1.0e-6,
               "dragging a clip moves it to another track and snaps to the beat");

        const auto edge = arrange.pointFor (28.0, 2) - juce::Point<float> (3.0f, 0.0f);
        dragPath (arrange.pointer(), edge, edge + juce::Point<float> ((float) (2.0 * arrange.pixelsPerBeat()), 0.0f), K::mouse);
        clip = session.selectedClip();
        check (clip != nullptr && std::abs (session.clipLengthBeats (*clip) - 6.0) < 1.0e-6, "dragging the right edge resizes the clip");

        main->perform (Action::undo);
        clip = session.selectedClip();
        check (clip != nullptr && std::abs (session.clipLengthBeats (*clip) - 4.0) < 1.0e-6, "undo reverts the resize");

        dragPath (arrange.pointer(), arrange.rulerPointFor (5.0), arrange.rulerPointFor (11.0), K::mouse);
        check (std::abs (session.loopStartBeat() - 4.0) < 1.0e-6 && std::abs (session.loopEndBeat() - 12.0) < 1.0e-6 && session.loopEnabled(),
               "dragging on the ruler sets the loop to whole bars");

        tap (arrange.pointer(), arrange.rulerPointFor (9.3), K::mouse);
        check (std::abs (session.positionBeats() - 9.0) < 0.01, "clicking the ruler moves the playhead");

        tap (arrange.pointer(), arrange.pointFor (1.0, 0), K::mouse);
        check (session.selectedClip() == tracks[0]->getClips().getFirst(), "clicking a clip selects it");
    }

    //==========================================================================
    // 피아노롤: 마우스
    {
        auto* clip = session.selectedClip();
        auto& seq = clip->getSequence();
        const auto before = seq.getNumNotes();

        tap (roll.pointer(), roll.pointFor (2.3, 70), K::mouse);
        check (seq.getNumNotes() == before + 1, "clicking an empty spot adds a note");

        te::MidiNote* added = nullptr;
        for (auto* n : seq.getNotes())
            if (n->getNoteNumber() == 70)
                added = n;
        check (added != nullptr && std::abs (added->getStartBeat().inBeats() - 2.25) < 1.0e-6, "new note snaps to the 1/16 grid");

        dragPath (roll.pointer(), roll.pointFor (2.3, 70), roll.pointFor (3.3, 72), K::mouse);
        bool moved = false;
        for (auto* n : seq.getNotes())
            moved = moved || (n->getNoteNumber() == 72 && std::abs (n->getStartBeat().inBeats() - 3.25) < 1.0e-6);
        check (moved, "dragging a note moves it in time and pitch");

        tap (roll.pointer(), roll.pointFor (3.3, 72), K::mouse, 1, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
        check (seq.getNumNotes() == before, "right-click deletes the note");

        main->perform (Action::undo);
        check (seq.getNumNotes() == before + 1, "undo restores the deleted note");
        main->perform (Action::undo);
        main->perform (Action::undo);
        check (seq.getNumNotes() == before, "undo removes the added note");
    }

    //==========================================================================
    // 피아노롤: 터치
    {
        auto& seq = session.selectedClip()->getSequence();
        const auto before = seq.getNumNotes();

        tap (roll.pointer(), roll.pointFor (4.3, 74), K::touch);
        check (seq.getNumNotes() == before + 1, "tap adds a note");

        roll.pointer().down (0, ev (roll.pointFor (4.3, 74), K::touch));
        pump (PointerInput::longPressMs + 200);
        roll.pointer().up (0, ev (roll.pointFor (4.3, 74), K::touch));
        check (seq.getNumNotes() == before, "long press deletes the note");

        const auto y0 = roll.pointFor (0.0, 60).y;
        dragPath (roll.pointer(), roll.pointFor (6.3, 90), roll.pointFor (6.3, 90) + juce::Point<float> (0.0f, 80.0f), K::touch);
        check (seq.getNumNotes() == before && std::abs (roll.pointFor (0.0, 60).y - y0 - 80.0f) < 2.0f,
               "dragging on empty space scrolls instead of adding notes");

        const auto ppb = roll.pixelsPerBeat();
        const auto c = roll.getLocalBounds().getCentre().toFloat();
        roll.pointer().down (0, ev (c - juce::Point<float> (60.0f, 0.0f), K::touch));
        roll.pointer().down (1, ev (c + juce::Point<float> (60.0f, 0.0f), K::touch));
        for (int i = 1; i <= 6; ++i)
            roll.pointer().drag (1, ev (c + juce::Point<float> (60.0f + i * 15.0f, 0.0f), K::touch));
        roll.pointer().up (1, ev (c + juce::Point<float> (150.0f, 0.0f), K::touch));
        roll.pointer().up (0, ev (c - juce::Point<float> (60.0f, 0.0f), K::touch));
        check (roll.pixelsPerBeat() > ppb * 1.4 && seq.getNumNotes() == before, "pinch zooms the piano roll without editing");
    }

    //==========================================================================
    // 어레인지: 터치
    {
        tap (arrange.pointer(), arrange.pointFor (2.0, 3), K::touch);
        check (session.selectedClip() == tracks[3]->getClips().getFirst(), "tap selects a clip");

        const auto ppb = arrange.pixelsPerBeat();
        const auto c = arrange.pointFor (8.0, 1);
        arrange.pointer().down (0, ev (c - juce::Point<float> (50.0f, 0.0f), K::touch));
        arrange.pointer().down (1, ev (c + juce::Point<float> (50.0f, 0.0f), K::touch));
        for (int i = 1; i <= 6; ++i)
            arrange.pointer().drag (1, ev (c + juce::Point<float> (50.0f + i * 25.0f, 0.0f), K::touch));
        arrange.pointer().up (1, ev (c, K::touch));
        arrange.pointer().up (0, ev (c, K::touch));
        check (arrange.pixelsPerBeat() > ppb * 1.5, "pinch zooms the arrangement");

        const auto scroll = arrange.scrollBeats();
        dragPath (arrange.pointer(), arrange.pointFor (30.0, 3), arrange.pointFor (30.0, 3) - juce::Point<float> (200.0f, 0.0f), K::touch);
        check (arrange.scrollBeats() > scroll + 1.0, "dragging empty lane space scrolls the arrangement");

        arrange.pointer().down (0, ev (arrange.pointFor (41.0, 0), K::touch, 2));
        arrange.pointer().up (0, ev (arrange.pointFor (41.0, 0), K::touch, 2));
        auto* created = session.selectedClip();
        check (tracks[0]->getClips().size() == 2 && created != nullptr && std::abs (session.clipStartBeat (*created) - 40.0) < 1.0e-6,
               "double tap on an empty lane creates a clip");
        main->perform (Action::undo);
    }

    //==========================================================================
    // 키보드 단축키와 패널
    {
        main->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        pump (400);
        check (session.isPlaying(), "space starts playback");
        main->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        check (! session.isPlaying(), "space stops playback");

        const auto loop = session.loopEnabled();
        main->keyPressed (juce::KeyPress ('c'));
        check (session.loopEnabled() != loop, "C toggles the loop");
        main->keyPressed (juce::KeyPress ('k'));
        check (session.metronomeEnabled(), "K toggles the metronome");
        main->keyPressed (juce::KeyPress ('k'));

        main->keyPressed (juce::KeyPress ('x'));
        check (main->isPanelVisible() && main->currentPanel() == MainComponent::Panel::mixer, "X opens the mixer");
        snapshot ("02-desktop-mixer");

        auto& mixer = main->mixer();
        check (mixer.numStrips() == 4, "mixer has one strip per track");
        mixer.strip (0)->fader().setValue (-12.0, juce::sendNotificationSync);
        check (std::abs (session.volumeDb (*tracks[0]) + 12.0f) < 0.05f, "mixer fader changes the track volume");
        mixer.strip (1)->panKnob().setValue (0.4, juce::sendNotificationSync);
        check (std::abs (session.pan (*tracks[1]) - 0.4f) < 0.01f, "mixer pan knob changes the track pan");

        main->keyPressed (juce::KeyPress ('p'));
        check (main->currentPanel() == MainComponent::Panel::keyboard, "P opens the on-screen keyboard");
        snapshot ("03-desktop-keyboard");

        main->keyPressed (juce::KeyPress ('p'));
        check (! main->isPanelVisible(), "pressing P again hides the bottom panel");
        snapshot ("04-desktop-no-panel");

        main->keyPressed (juce::KeyPress ('e'));
        check (main->currentPanel() == MainComponent::Panel::editor && main->isPanelVisible(), "E opens the editor");

        session.select (tracks[1], dynamic_cast<te::MidiClip*> (tracks[1]->getClips().getFirst()));
        main->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                           &roll, &roll, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
        const auto notes = session.selectedClip()->getSequence().getNumNotes();
        main->keyPressed (juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0));
        main->keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
        check (session.selectedClip()->getSequence().getNumNotes() == 0, "Ctrl+A, Delete in the editor removes all notes");
        main->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0));
        check (session.selectedClip()->getSequence().getNumNotes() == notes, "Ctrl+Z brings them back");

        main->perform (Action::showProjects);
        check (main->projectBrowser().isVisible(), "project browser opens");
        snapshot ("05-desktop-projects");
        check (main->backPressed() && ! main->projectBrowser().isVisible(), "back closes the project browser");
    }

    //==========================================================================
    // 화면 크기별 배치
    struct Size { const char* name; int w, h; };
    const Size sizes[] = { { "06-tablet-landscape", 1194, 834 }, { "07-tablet-portrait", 834, 1194 },
                           { "08-phone-portrait", 412, 915 }, { "09-phone-landscape", 915, 412 } };

    for (const auto& s : sizes)
    {
        main->setSize (s.w, s.h);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);

        // 상단 바 버튼끼리 겹치거나 바깥으로 나가지 않는지
        auto& bar = main->controlBar();
        bool ok = true;
        juce::Array<juce::Rectangle<int>> placed;
        for (auto* c : bar.getChildren())
        {
            if (! c->isVisible())
                continue;
            const auto b = c->getBounds();
            ok = ok && bar.getLocalBounds().contains (b) && b.getWidth() >= 30;
            for (const auto& other : placed)
                ok = ok && ! other.intersects (b);
            placed.add (b);
        }
        check (ok, juce::String (s.name) + ": control bar buttons fit without overlapping");
        check (main->arrange().getHeight() >= 100 && main->pianoRoll().getHeight() >= 120,
               juce::String (s.name) + ": tracks and editor both get usable space");
        snapshot (s.name);
    }

    main->setSize (412, 915);
    main->showPanel (MainComponent::Panel::mixer);
    snapshot ("10-phone-mixer");
    main->perform (Action::showProjects);
    snapshot ("11-phone-projects");

    main.reset();
    folder.deleteRecursively();
    return check.finish ("UITEST");
}

#endif // JUCE_MODAL_LOOPS_PERMITTED

} // namespace pd
