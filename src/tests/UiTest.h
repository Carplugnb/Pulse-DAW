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
        check.note ("snapshot " + file.getFileName());
    };

    using K = PointerKind;
    const auto ev = [] (juce::Point<float> p, K kind, int clicks = 1, juce::ModifierKeys mods = {})
    {
        return PointerEvent { p, kind, mods, clicks };
    };

    /** 눌러서 여러 단계로 끌고 뗀다. */
    const auto dragPath = [&] (PointerInput& in, juce::Point<float> from, juce::Point<float> to, K kind,
                               juce::ModifierKeys mods = {}, int index = 0)
    {
        in.down (index, ev (from, kind, 1, mods));
        for (int i = 1; i <= 8; ++i)
            in.drag (index, ev (from + (to - from) * ((float) i / 8.0f), kind, 1, mods));
        in.up (index, ev (to, kind, 1, mods));
    };

    const auto tap = [&] (PointerInput& in, juce::Point<float> p, K kind, int clicks = 1, juce::ModifierKeys mods = {})
    {
        in.down (0, ev (p, kind, clicks, mods));
        in.up (0, ev (p, kind, clicks, mods));
    };

    /** 사용자가 에디터를 만진 것처럼 (Delete·Ctrl+A 같은 키가 에디터로 가게) */
    const auto focusEditor = [&]
    {
        auto& r = main->pianoRoll();
        main->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                           &r, &r, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
    };

    te::EditItemID dexedTrackId;
    main->setSize (1280, 820);
    pump (150);
    snapshot ("01-desktop-editor");

    auto& arrange = main->arrange();
    auto& editor = main->editorPanel();
    auto& roll = main->pianoRoll();
    auto tracks = session.tracks();
    check (arrange.numHeaders() == 4, "tracks area shows 4 track headers");
    check (main->currentPanel() == MainComponent::Panel::editor, "editor is open at start (like Logic)");

    //==========================================================================
    // Tracks 영역: 마우스
    {
        auto* keys = tracks[1];
        tap (arrange.pointer(), arrange.pointFor (18.5, 1), K::mouse, 2);
        auto* clip = session.selectedClip();
        check (keys->getClips().size() == 2 && clip != nullptr && std::abs (session.clipStartBeat (*clip) - 16.0) < 1.0e-6,
               "double-click on an empty lane creates a 1-bar clip at the bar");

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

        const auto clipsOnPad = tracks[2]->getClips().size();
        dragPath (arrange.pointer(), arrange.pointFor (25.0, 2), arrange.pointFor (33.0, 2), K::mouse, juce::ModifierKeys::altModifier);
        check (tracks[2]->getClips().size() == clipsOnPad + 1, "Alt+drag copies the clip (Copy modifier)");
        main->perform (Action::undo);
        check (tracks[2]->getClips().size() == clipsOnPad, "undo removes the copy in one step");

        dragPath (arrange.pointer(), arrange.rulerPointFor (5.0), arrange.rulerPointFor (11.0), K::mouse);
        check (std::abs (session.loopStartBeat() - 4.0) < 1.0e-6 && std::abs (session.loopEndBeat() - 12.0) < 1.0e-6 && session.loopEnabled(),
               "dragging on the ruler sets the loop to whole bars");

        tap (arrange.pointer(), arrange.rulerPointFor (9.3), K::mouse);
        check (std::abs (session.positionBeats() - 9.0) < 0.01, "tapping the ruler moves the playhead");

        tap (arrange.pointer(), arrange.rulerPointFor (4.2), K::mouse, 2);
        pump (300);
        check (session.isPlaying(), "double-tapping the ruler starts playback there (Logic gesture)");
        tap (arrange.pointer(), arrange.rulerPointFor (4.2), K::mouse, 2);
        check (! session.isPlaying(), "double-tapping the ruler again stops playback");

        tap (arrange.pointer(), arrange.pointFor (1.0, 0), K::mouse);
        check (session.selectedClip() == tracks[0]->getClips().getFirst(), "clicking a clip selects it");
    }

    //==========================================================================
    // Tracks 영역: Split 모드, Select로 여러 개 고르기
    {
        auto& area = main->tracksArea();
        area.splitButton().setToggleState (true, juce::sendNotificationSync);
        check (arrange.mode() == ArrangeView::Mode::split, "Split button switches the tracks area to split mode");

        const auto before = tracks[3]->getClips().size();
        tap (arrange.pointer(), arrange.pointFor (8.2, 3), K::touch);
        check (tracks[3]->getClips().size() == before + 1, "tapping a clip in split mode cuts it in two");
        area.trimButton().setToggleState (true, juce::sendNotificationSync);

        tap (arrange.pointer(), arrange.pointFor (30.0, 3), K::touch); // 빈 곳: 선택 풀기
        area.selectButton().set (true);
        tap (arrange.pointer(), arrange.pointFor (2.0, 3), K::touch);
        tap (arrange.pointer(), arrange.pointFor (10.0, 3), K::touch);
        check (arrange.selectedClips().size() == 2, "Select modifier picks several clips");
        area.selectButton().set (false);

        main->perform (Action::deleteSelection);
        check (tracks[3]->getClips().size() == before - 1, "Delete removes all selected clips");
        main->perform (Action::undo);
        main->perform (Action::undo);
        check (tracks[3]->getClips().size() == before, "undo restores them and the split");
    }

    //==========================================================================
    // 피아노롤: 편집 모드
    {
        session.select (tracks[0], dynamic_cast<te::MidiClip*> (tracks[0]->getClips().getFirst()));
        pump (50);
        roll.showPitchRange (40, 80); // 테스트에서 쓰는 음이 모두 화면에 들어오게
        auto& seq = session.selectedClip()->getSequence();
        const auto before = seq.getNumNotes();

        check (roll.mode() == PianoRoll::Mode::trim, "piano roll starts in Trim mode (like Logic)");
        tap (roll.pointer(), roll.pointFor (2.3, 66), K::touch);
        check (seq.getNumNotes() == before, "tapping empty space in Trim mode does not add notes");

        tap (roll.pointer(), roll.pointFor (2.3, 66), K::mouse, 2);
        check (seq.getNumNotes() == before + 1, "double-click adds a note in Trim mode");

        dragPath (roll.pointer(), roll.pointFor (2.3, 66), roll.pointFor (3.3, 68), K::mouse);
        bool moved = false;
        for (auto* n : seq.getNotes())
            moved = moved || (n->getNoteNumber() == 68 && std::abs (n->getStartBeat().inBeats() - 3.25) < 1.0e-6);
        check (moved, "dragging a note moves it in time and pitch");

        focusEditor();
        main->perform (Action::deleteSelection);
        check (seq.getNumNotes() == before, "Delete removes the selected note");

        // Pencil
        editor.modeButton (PianoRoll::Mode::pencil).setToggleState (true, juce::sendNotificationSync);
        check (roll.mode() == PianoRoll::Mode::pencil, "Pencil button switches mode");
        tap (roll.pointer(), roll.pointFor (4.3, 70), K::touch);
        check (seq.getNumNotes() == before + 1, "Pencil: tap adds a note");
        tap (roll.pointer(), roll.pointFor (4.3, 70), K::touch);
        check (seq.getNumNotes() == before, "Pencil: tapping a note deletes it");

        // Brush
        editor.modeButton (PianoRoll::Mode::brush).setToggleState (true, juce::sendNotificationSync);
        dragPath (roll.pointer(), roll.pointFor (8.05, 72), roll.pointFor (9.95, 72), K::touch);
        check (seq.getNumNotes() == before + 8, "Brush: dragging paints one note per 1/16 step (" + juce::String (seq.getNumNotes() - before) + ")");
        roll.pointer().down (0, ev (roll.pointFor (8.1, 72), K::touch));
        pump (PointerInput::longPressMs + 200);
        roll.pointer().up (0, ev (roll.pointFor (8.1, 72), K::touch));
        check (seq.getNumNotes() == before + 7, "Brush: long press deletes a note");
        main->perform (Action::undo);
        main->perform (Action::undo);
        check (seq.getNumNotes() == before, "undo removes the painted notes");

        // Velocity
        editor.modeButton (PianoRoll::Mode::velocity).setToggleState (true, juce::sendNotificationSync);
        te::MidiNote* first = nullptr;
        for (auto* n : seq.getNotes())
            if (first == nullptr || n->getStartBeat() < first->getStartBeat())
                first = n;
        const auto vel = first->getVelocity();
        const auto p = roll.pointFor (first->getStartBeat().inBeats() + 0.1, first->getNoteNumber());
        dragPath (roll.pointer(), p, p + juce::Point<float> (0.0f, 30.0f), K::touch);
        check (first->getVelocity() < vel - 10, "Velocity: dragging down lowers the velocity ("
                                                + juce::String (vel) + " -> " + juce::String (first->getVelocity()) + ")");
        main->perform (Action::undo);

        // Trim + Select 보조 버튼 + Copy
        editor.modeButton (PianoRoll::Mode::trim).setToggleState (true, juce::sendNotificationSync);
        dragPath (roll.pointer(), roll.pointFor (0.0, 80) + juce::Point<float> (2.0f, 0.0f), roll.pointFor (1.9, 41), K::mouse);
        check (roll.selectedNotes().size() == 4, "mouse drag on empty space selects notes with a rectangle ("
                                                 + juce::String ((int) roll.selectedNotes().size()) + ")");

        editor.copyButton().set (true);
        dragPath (roll.pointer(), roll.pointFor (0.1, 45), roll.pointFor (4.1, 45), K::touch);
        check (seq.getNumNotes() == before + 4, "Copy modifier: dragging copies the selected notes");
        editor.copyButton().set (false);
        main->perform (Action::undo);
        check (seq.getNumNotes() == before, "undo removes the copies");

        // 길게 누르기 (Trim) = 소리 듣기, 지우지 않음
        roll.pointer().down (0, ev (roll.pointFor (0.1, 45), K::touch));
        pump (PointerInput::longPressMs + 200);
        roll.pointer().up (0, ev (roll.pointFor (0.1, 45), K::touch));
        check (seq.getNumNotes() == before, "Trim: long press previews instead of deleting");

        // 퀀타이즈
        tap (roll.pointer(), roll.pointFor (5.37, 76), K::mouse, 2);
        te::MidiNote* off = nullptr;
        for (auto* n : seq.getNotes())
            if (n->getNoteNumber() == 76)
                off = n;
        if (off != nullptr)
            off->setStartAndLength (beatPos (5.37), off->getLengthBeats(), nullptr);
        main->perform (Action::selectAll);
        main->keyPressed (juce::KeyPress ('q'));
        check (off != nullptr && std::abs (off->getStartBeat().inBeats() - 5.25) < 1.0e-6, "Q quantizes to the snap grid");

        // 터치: 핀치, 끌어서 이동
        const auto y0 = roll.pointFor (0.0, 60).y;
        dragPath (roll.pointer(), roll.pointFor (6.3, 78), roll.pointFor (6.3, 78) + juce::Point<float> (0.0f, 80.0f), K::touch);
        check (std::abs (roll.pointFor (0.0, 60).y - y0 - 80.0f) < 2.0f, "dragging empty space with a finger scrolls");

        const auto ppb = roll.pixelsPerBeat();
        const auto c = roll.getLocalBounds().getCentre().toFloat();
        roll.pointer().down (0, ev (c - juce::Point<float> (60.0f, 0.0f), K::touch));
        roll.pointer().down (1, ev (c + juce::Point<float> (60.0f, 0.0f), K::touch));
        for (int i = 1; i <= 6; ++i)
            roll.pointer().drag (1, ev (c + juce::Point<float> (60.0f + i * 15.0f, 0.0f), K::touch));
        roll.pointer().up (1, ev (c + juce::Point<float> (150.0f, 0.0f), K::touch));
        roll.pointer().up (0, ev (c - juce::Point<float> (60.0f, 0.0f), K::touch));
        check (roll.pixelsPerBeat() > ppb * 1.4, "pinch zooms the piano roll");
    }

    //==========================================================================
    // 보기 막대 · 플러그인 · 브라우저 · 인스펙터
    {
        main->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        pump (300);
        check (session.isPlaying(), "space starts playback");
        main->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        check (! session.isPlaying(), "space stops playback");

        main->keyPressed (juce::KeyPress ('x'));
        check (main->currentPanel() == MainComponent::Panel::mixer, "X opens the mixer");
        snapshot ("02-desktop-mixer");
        auto& mixer = main->mixer();
        check (mixer.numStrips() == 4, "mixer has one strip per track");
        mixer.strip (0)->fader().setValue (-12.0, juce::sendNotificationSync);
        check (std::abs (session.volumeDb (*tracks[0]) + 12.0f) < 0.05f, "mixer fader changes the track volume");

        main->keyPressed (juce::KeyPress ('y'));
        check (main->currentSide() == MainComponent::Side::browser, "Y opens the browser");
        auto& browser = main->browser();
        browser.showInstruments (false);
        int reverbRow = -1;
        for (int i = 0; i < browser.numRows(); ++i)
            if (! browser.row (i).header && browser.row (i).title == "Reverb")
                reverbRow = i;
        session.select (tracks[1], nullptr);
        if (reverbRow >= 0)
            browser.row (reverbRow).apply();
        check (session.effectsOf (*tracks[1]).size() == 1, "tapping an effect in the browser adds it to the selected track");

        pump (300);
        auto& plugins = main->pluginsArea();
        check (main->currentPanel() == MainComponent::Panel::plugins && plugins.numTiles() == 2,
               "adding an effect opens the Plug-ins area with instrument + effect tiles (" + juce::String (plugins.numTiles()) + ")");
        snapshot ("03-desktop-plugins-browser");

        session.addEffect (*tracks[1], "airwindows_purestdrive");
        pump (400);
        check (plugins.numTiles() == 3, "Airwindows effect appears as a new tile");
        auto* drive = session.effectsOf (*tracks[1]).getLast();
        session.movePlugin (*drive, -1);
        check (session.effectsOf (*tracks[1]).getFirst() == drive, "effects can be reordered");
        session.setPluginEnabled (*drive, false);
        check (! drive->isEnabled(), "effects can be bypassed");

        if (auto* t = plugins.tile (0))
        {
            main->showOverlay (std::make_unique<GenericPluginEditor> (*t->plugin(), tracks[1]->getColour()));
            check (main->overlay() != nullptr, "full parameter editor opens over the screen");
            snapshot ("04-desktop-plugin-editor");
            check (main->backPressed() && main->overlay() == nullptr, "back closes the parameter editor");
        }

        // 내장 오픈소스 신스 (Dexed): 브라우저에서 트랙 추가 → 타일의 프로그램·자체 화면
        {
            browser.showInstruments (true);
            int dexedRow = -1;
            for (int i = 0; i < browser.numRows(); ++i)
                if (! browser.row (i).header && browser.row (i).title == "Dexed")
                    dexedRow = i;
            check (dexedRow >= 0, "Dexed is listed in the browser");

            const auto before = session.tracks().size();
            if (dexedRow >= 0)
                browser.row (dexedRow).addTrack();
            pump (300);
            const auto all = session.tracks();
            check (all.size() == before + 1 && session.instrumentLabel (*all.getLast()) == "Dexed"
                       && session.selectedTrack() == all.getLast(),
                   "+ on Dexed adds a selected Dexed track");
            dexedTrackId = all.getLast()->itemID;

            main->showPanel (MainComponent::Panel::plugins);
            pump (400);
            auto* tile = plugins.tile (0);
            check (tile != nullptr && tile->programButton().isVisible() && tile->nativeButton().isVisible()
                       && tile->programButton().getButtonText().startsWith ("01"),
                   "Dexed tile shows its program and a button for its own screen ("
                       + (tile != nullptr ? tile->programButton().getButtonText() : juce::String()) + ")");
            snapshot ("04b-desktop-dexed-tile");

            if (tile != nullptr)
            {
                tile->nativeButton().onClick();
                pump (300);
                auto* native = dynamic_cast<NativePluginEditor*> (main->overlay());
                check (native != nullptr && main->getLocalBounds().contains (native->editor().getScreenBounds()
                                                                                .translated (-main->getScreenX(), -main->getScreenY())),
                       "Dexed's own screen opens and fits the window");
                snapshot ("04c-desktop-dexed-screen");
                check (main->backPressed() && main->overlay() == nullptr, "back closes Dexed's screen");
                tile->nativeButton().onClick();
                pump (100);
                check (dynamic_cast<NativePluginEditor*> (main->overlay()) != nullptr, "Dexed's screen opens again");
                main->showOverlay (nullptr);
            }
        }

        // OB-Xf: 트랙 추가 → 패치 이름 → 자체 화면
        {
            auto* t = session.addBuiltInTrack ("obxf");
            main->showPanel (MainComponent::Panel::plugins);
            pump (400);
            auto* tile = plugins.tile (0);
            check (t != nullptr && tile != nullptr && tile->programButton().isVisible() && tile->nativeButton().isVisible(),
                   "OB-Xf tile shows its patch and screen buttons (" + (tile != nullptr ? tile->programButton().getButtonText() : juce::String()) + ")");
            if (tile != nullptr)
            {
                tile->nativeButton().onClick();
                pump (400);
                check (dynamic_cast<NativePluginEditor*> (main->overlay()) != nullptr, "OB-Xf's own screen opens");
                snapshot ("04e-desktop-obxf-screen");
                main->showOverlay (nullptr);
            }
            if (t != nullptr)
                session.deleteTrack (*t);
            pump (200);
        }

        // Vial: 트랙 추가 → 프리셋 이름 → 자체 화면 (OpenGL로 그려서, 리눅스에서는 X 화면 캡처도 남긴다)
        {
            auto* t = session.addBuiltInTrack ("vial");
            main->showPanel (MainComponent::Panel::plugins);
            pump (400);
            auto* tile = plugins.tile (0);
            check (t != nullptr && tile != nullptr && tile->programButton().isVisible() && tile->nativeButton().isVisible()
                       && tile->programButton().getButtonText().contains ("Init"),
                   "Vial tile shows its preset and screen buttons (" + (tile != nullptr ? tile->programButton().getButtonText() : juce::String()) + ")");
            if (tile != nullptr && t != nullptr)
            {
                if (auto* inst = session.instrumentOf (*t))
                    session.setProgram (*inst, 4); // Pluck
               #if JUCE_LINUX
                // OpenGL 화면은 실제 창에서만 그려지므로 잠깐 화면에 올린다
                main->setTopLeftPosition (0, 0);
                main->addToDesktop (0);
               #endif
                tile->nativeButton().onClick();
                pump (1500);
                check (dynamic_cast<NativePluginEditor*> (main->overlay()) != nullptr, "Vial's own screen opens");
                snapshot ("04f-desktop-vial-screen");
               #if JUCE_LINUX
                if (juce::File ("/usr/bin/import").existsAsFile())
                {
                    juce::ChildProcess grab;
                    if (grab.start (juce::StringArray { "/usr/bin/import", "-window", "root",
                                                        outDir.getChildFile ("04f-desktop-vial-screen-x11.png").getFullPathName() }))
                        grab.waitForProcessToFinish (20000);
                }
                main->removeFromDesktop();
               #endif
                main->showOverlay (nullptr);
                pump (200);
            }
            if (t != nullptr)
                session.deleteTrack (*t);
            pump (200);
        }

        // 브리지: 브라우저에서 VST3 폴더 검사 → 트랙 추가 → 플러그인 창은 브리지 프로세스가 띄운다
        {
            const auto vst = test::bridgeTestPlugin();
            const auto runtime = bridge::findRuntime ("native");
            if (vst.exists() && runtime && runtime->isAvailable())
            {
                browser.showInstruments (true);
                const auto result = browser.scanNow (*runtime, vst.getParentDirectory());
                int row = -1;
                for (int i = 0; i < browser.numRows(); ++i)
                    if (! browser.row (i).header && browser.row (i).title == "PDTestSynth")
                        row = i;
                check (result.found.size() == 1 && row >= 0, "a scanned VST3 appears in the browser");

                if (row >= 0)
                {
                    browser.row (row).addTrack();
                    pump (400);
                    auto* t = session.selectedTrack();
                    check (t != nullptr && session.instrumentLabel (*t) == "PDTestSynth", "+ on a bridged VST3 adds a track with it");
                    main->showPanel (MainComponent::Panel::plugins);
                    pump (400);
                    auto* tile = plugins.tile (0);
                    check (tile != nullptr && tile->nativeButton().isVisible() && tile->programButton().isVisible(),
                           "bridged tile has programs and a plug-in window button");
                    snapshot ("04d-desktop-bridge");
                    if (tile != nullptr)
                    {
                        tile->nativeButton().onClick();
                        pump (200);
                        check (main->overlay() == nullptr, "bridged plug-in window opens outside PocketDAW (no overlay)");
                    }
                    if (t != nullptr)
                        session.deleteTrack (*t);
                    pump (200);
                }
            }
            else
            {
                check.note ("bridge UI test skipped");
            }
        }

        main->keyPressed (juce::KeyPress ('i'));
        check (main->currentSide() == MainComponent::Side::inspector, "I opens the inspector");
        session.select (tracks[0], dynamic_cast<te::MidiClip*> (tracks[0]->getClips().getFirst()));
        auto& seq = session.selectedClip()->getSequence();
        int lowest = 127;
        for (auto* n : seq.getNotes())
            lowest = juce::jmin (lowest, n->getNoteNumber());
        main->inspector().transposeClip (12);
        int lowestAfter = 127;
        for (auto* n : seq.getNotes())
            lowestAfter = juce::jmin (lowestAfter, n->getNoteNumber());
        check (lowestAfter == lowest + 12, "inspector transposes the clip by an octave");
        main->perform (Action::undo);
        main->keyPressed (juce::KeyPress ('e'));
        snapshot ("05-desktop-inspector");

        main->keyPressed (juce::KeyPress ('p'));
        check (main->currentPanel() == MainComponent::Panel::keyboard, "P opens Play Surfaces (keyboard)");
        main->perform (Action::closeAllPanels);
        check (! main->isPanelVisible() && main->currentSide() == MainComponent::Side::none,
               "double-tapping the view bar closes everything but the tracks");
        snapshot ("06-desktop-tracks-only");
        main->keyPressed (juce::KeyPress ('e'));

        main->perform (Action::showProjects);
        check (main->projectBrowser().isVisible(), "project browser opens");
        snapshot ("07-desktop-projects");
        check (main->backPressed() && ! main->projectBrowser().isVisible(), "back closes the project browser");
    }

    //==========================================================================
    // 화면 크기별 배치
    struct Size { const char* name; int w, h; MainComponent::Panel panel; MainComponent::Side side; };
    const Size sizes[] = { { "08-tablet-landscape", 1194, 834, MainComponent::Panel::editor, MainComponent::Side::browser },
                           { "09-tablet-portrait", 834, 1194, MainComponent::Panel::plugins, MainComponent::Side::none },
                           { "10-phone-portrait", 412, 915, MainComponent::Panel::editor, MainComponent::Side::none },
                           { "11-phone-landscape", 915, 412, MainComponent::Panel::editor, MainComponent::Side::none },
                           { "12-phone-browser", 412, 915, MainComponent::Panel::none, MainComponent::Side::browser },
                           { "13-phone-plugins", 412, 915, MainComponent::Panel::plugins, MainComponent::Side::none } };

    const auto fitsWithoutOverlap = [] (juce::Component& parent)
    {
        bool ok = true;
        juce::Array<juce::Rectangle<int>> placed;
        for (auto* c : parent.getChildren())
        {
            if (! c->isVisible())
                continue;
            const auto b = c->getBounds();
            ok = ok && parent.getLocalBounds().contains (b) && b.getWidth() >= 28;
            for (const auto& other : placed)
                ok = ok && ! other.intersects (b);
            placed.add (b);
        }
        return ok;
    };

    for (const auto& s : sizes)
    {
        main->setSize (s.w, s.h);
        main->showPanel (s.panel);
        main->showSide (s.side);
        pump (120);

        check (fitsWithoutOverlap (main->controlBar()), juce::String (s.name) + ": control bar buttons fit");
        check (fitsWithoutOverlap (main->viewBar()), juce::String (s.name) + ": view bar buttons fit");
        if (s.panel == MainComponent::Panel::editor)
        {
            bool menuOk = true;
            for (auto* c : main->editorPanel().getChildren())
                if (c->isVisible() && c != &main->pianoRoll())
                    menuOk = menuOk && main->editorPanel().getLocalBounds().contains (c->getBounds());
            check (menuOk && main->arrange().getHeight() >= 90 && main->pianoRoll().getHeight() >= 100,
                   juce::String (s.name) + ": tracks and editor both get usable space (tracks " + juce::String (main->arrange().getHeight())
                       + ", editor " + juce::String (main->pianoRoll().getHeight()) + ")");
        }
        snapshot (s.name);
    }

    // 휴대폰 가로 화면에서 Dexed 자체 화면이 잘리지 않고 줄어드는지
    if (auto* dexed = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), dexedTrackId)))
    {
        main->setSize (915, 412);
        session.select (dexed, nullptr);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::plugins);
        pump (400);
        if (auto* tile = main->pluginsArea().tile (0))
        {
            tile->nativeButton().onClick();
            pump (200);
            auto* native = dynamic_cast<NativePluginEditor*> (main->overlay());
            const auto shown = native != nullptr ? native->editor().getScreenBounds().translated (-main->getScreenX(), -main->getScreenY())
                                                 : juce::Rectangle<int>();
            check (native != nullptr && native->scale() < 1.0f && main->getLocalBounds().contains (shown),
                   "phone landscape: Dexed's screen is scaled down to fit (x" + juce::String (native != nullptr ? native->scale() : 0.0f, 2) + ")");
            snapshot ("14-phone-dexed-screen");
            main->showOverlay (nullptr);
        }
    }

    main.reset();
    folder.deleteRecursively();
    return check.finish ("UITEST");
}

#endif // JUCE_MODAL_LOOPS_PERMITTED

} // namespace pd
