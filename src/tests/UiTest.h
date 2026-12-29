#pragma once

#include "TestUtils.h"
#include "UiTestSplice.h"
#include "UiTestPluginZoom.h"
#include "UiTestGuide.h"
#include "UiTestSounds.h"
#include "LayoutCheck.h"
#include "UiTestMix.h"
#include "UiTestMoving.h"
#include "UiTestPhones.h"
#include "UiTestScreens.h"
#include "UiTestTouch.h"
#include "UiTestTyping.h"
#include "UiTestOwn.h"
#include "../Edition.h"
#include "UiTestAi.h"
#include "UiTestChat.h"
#include "UiTestFlows.h"
#include "../ui/MainComponent.h"
#include "../ui/MenuSheet.h"
#include "../ui/ChordSheet.h"
#include "../ui/BusSendsSheet.h"
#include "../ui/SessionPlayerSheet.h"
#include "../ui/StemSplitSheet.h"
#include "../engine/StemSplitter.h"
#include "../ui/MidiLearnUi.h"
#include "../ui/PluginDetailView.h"
#include "../ui/TempoSheet.h"
#include "../ui/SettingsSheet.h"
#include "../ui/MasteringPage.h"
#include "../ui/PluginImport.h"
#include "../bridge/RemoteEditor.h"
#include "../ui/SystemInfo.h"
#include "../engine/Articulations.h"
#include "../plugins/orchestra/OrchestraProcessor.h"
#include <regex>

namespace pd
{

#if JUCE_MODAL_LOOPS_PERMITTED

/** `PocketDAW --uitest`: 화면을 실제로 만들고 마우스·터치·키보드 조작을 흉내 내서 결과를 확인한다.
    여러 화면 크기의 캡처를 uitest-output 폴더에 PNG로 남긴다. 성공하면 0. */
inline int runUiTest (const juce::File& outDir)
{
    test::Checker check;
    // 손가락 톡 메뉴를 세부 창으로 보내는 것은 기기 시나리오에서 본다 (여기서는 메뉴를 JUCE 팝업으로 받아 항목을 고른다)
    ui::MenuRoute::touchTapsToSheet = false;
    // 기기처럼 화면 배율을 올려 본다 (PD_UI_SCALE=2.125: 안드로이드 태블릿). Vial 처럼 배율에 따라 그리는 부품을 PC 에서 보려고
    if (const auto scale = juce::SystemStats::getEnvironmentVariable ("PD_UI_SCALE", {}).getFloatValue(); scale > 0.5f)
        juce::Desktop::getInstance().setGlobalScaleFactor (scale);
    ui::animationsEnabled() = false; // 시트가 바로 열리고 닫히게
    // 접어 둔 상태는 기기에 남으므로, 시험은 다 펼친 상태에서 시작한다
    for (auto* key : { "tracksTools", "editorTools", "trackHeaders", "thumb", "inspector.track", "inspector.clip", "mixerNarrow" })
        settings::setFolded (key, false);
    settings::setFlag ("controllerLane", false); // 컨트롤러 레인도 접힌 상태에서
    settings::setFlag ("liveLoops", false);      // 트랙 화면에서 시작
    settings::setFlag ("welcomeClosed", true);   // 첫 화면의 첫인사는 따라 하기 시험에서 본다
    outDir.deleteRecursively();
    outDir.createDirectory();

    const auto folder = test::freshFolder ("uitest");
    Session session (folder, true);
    auto main = std::make_unique<MainComponent> (session);
    main->setVisible (true);

    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };

    // 메뉴 엿보기: 시험 내내 뜬 메뉴를 모두 모아, 눌러도 아무 일도 안 하는 항목이 없는지 끝에서 본다
    struct SeenMenu { juce::PopupMenu menu; };
    std::vector<SeenMenu> seenMenus;
    ui::MenuSpy::onShow = [&seenMenus] (const juce::PopupMenu& m)
    {
        seenMenus.push_back ({ m });
    };
    struct MenuEntry { juce::String text; bool enabled = false; std::function<void()> action; bool hasSub = false, custom = false; };
    const auto entriesOf = [] (const juce::PopupMenu& menu)
    {
        std::vector<MenuEntry> out;
        for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
        {
            const auto& item = it.getItem();
            if (item.isSeparator || item.isSectionHeader)
                continue;
            out.push_back ({ item.text, item.isEnabled, item.action, item.subMenu != nullptr, item.customComponent != nullptr });
        }
        return out;
    };
    const auto lastMenu = [&seenMenus] { return seenMenus.empty() ? juce::PopupMenu() : seenMenus.back().menu; };
    /** 마지막으로 뜬 메뉴에서 text 가 들어간 항목을 고른다 (메뉴는 닫는다). */
    const auto pickFromMenu = [&] (const juce::String& text)
    {
        auto menu = lastMenu();
        ui::dismissAllMenus();
        for (const auto whole : { true, false }) // 똑같은 이름이 먼저다 ("Delay" 를 찾는데 "Pulse Delay" 를 누르지 않게)
            for (auto& e : entriesOf (menu))
                if ((whole ? e.text == text : e.text.contains (text)) && e.enabled && e.action != nullptr)
                {
                    e.action();
                    return true;
                }
        return false;
    };
    // 화면에 뜬 숫자가 42.6667 처럼 늘어지지 않는지: 찍는 화면마다 글자를 훑어 끝에서 본다
    juce::StringArray longNumbers;
    const auto noteLongNumber = [&longNumbers] (const juce::String& where, const juce::String& text)
    {
        static const std::regex tail ("[0-9]\\.[0-9]{3,}|[0-9]e[+-][0-9]");
        if (std::regex_search (text.toStdString(), tail))
            longNumbers.addIfNotAlreadyThere (where + ": " + text.substring (0, 60));
    };
    const std::function<void (const juce::String&, juce::Component&)> scanNumbers = [&] (const juce::String& where, juce::Component& c)
    {
        if (auto* l = dynamic_cast<juce::Label*> (&c))
            noteLongNumber (where, l->getText());
        else if (auto* b = dynamic_cast<juce::Button*> (&c))
            noteLongNumber (where, b->getButtonText());
        for (auto* child : c.getChildren())
            if (child->isVisible())
                scanNumbers (where, *child);
    };
    const auto snapshot = [&] (const juce::String& name)
    {
        pump (80);
        scanNumbers (name, *main);
        juce::Image image (juce::Image::RGB, juce::jmax (1, main->getWidth()), juce::jmax (1, main->getHeight()), true, juce::SoftwareImageType());
        for (const auto& cut : test::drawAndFindCutText (*main, image))
            check.note ("cut text in " + name + ": " + cut);
        const auto file = outDir.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (image, out);
        check.note ("snapshot " + file.getFileName());
    };

    // `PD_UITEST_ONLY=guide PocketDAW --uitest` 로 따라 하기만 본다
    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "guide")
    {
        uiTestGuide (session, *main, check, snapshot, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(guide)");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "sounds")
    {
        uiTestSounds (session, *main, check, snapshot, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(sounds)");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "moving")
    {
        uiTestMoving (session, *main, check, snapshot, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(moving)");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "own")
    {
        uiTestOwnScreens (session, *main, check, snapshot, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(own)");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "mix")
    {
        uiTestMixScreens (session, *main, check, snapshot, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(mix)");
    }

    if (const auto only = juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}); only == "upright" || only == "sideways")
    {
        uiTestPhones (session, *main, check, snapshot, pump, only == "sideways", true);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(phones)");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "screens")
    {
        uiTestScreens (session, *main, check, snapshot, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(screens)");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "touch")
    {
        uiTestTouch (session, *main, check, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(touch)");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "typing")
    {
        uiTestTyping (session, *main, check, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(typing)");
    }

    if (juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}) == "flows")
    {
        uiTestFlows (session, *main, check, snapshot, pump);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(flows)");
    }
    if (const auto only = juce::SystemStats::getEnvironmentVariable ("PD_UITEST_ONLY", {}); only == "ai" || only == "flows+ai")
    {
        if (only != "ai")
            uiTestFlows (session, *main, check, snapshot, pump); // 앞의 것이 남긴 것이 있어도 되는지
        uiTestAi (session, *main, check, snapshot, pump);
        uiTestChat (session, *main, check, snapshot, pump, lastMenu);
        main.reset();
        folder.deleteRecursively();
        return check.finish ("UITEST(ai)");
    }

    /** 창이 화면에 올라가 있지 않아도 (시험) 보이는지: 자기와 조상이 모두 보이면 참. */
    const auto visibleIn = [&] (juce::Component& c)
    {
        for (auto* p = &c; p != nullptr; p = p->getParentComponent())
        {
            if (! p->isVisible())
                return false;
            if (p == main.get())
                return true;
        }
        return false;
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
    // 시험은 마우스 이벤트로 흉내 내므로, 입력 방식 맞추기는 그 시험에서만 켠다
    settings::setAdaptToInput (false);
    main->firstUseNoticesEnabled_ = false; // 처음 쓰는 악기 고지는 아래에서 따로 시험한다 (다른 시험 중에 시트가 뜨지 않게)
    main->setTouchMargins (true); // 안드로이드처럼: 작은 단추 둘레 손가락 자리를 켠 채로 모든 시험을 돈다
    main->inputMode().setEnabled (false);
    main->inputMode().finishAnimationForTesting();
    main->setSize (1280, 820);
    pump (150);
    snapshot ("01-desktop-editor");

    auto& arrange = main->arrange();
    auto& editor = main->editorPanel();
    auto& roll = main->pianoRoll();
    auto tracks = session.tracks();
    check (arrange.numHeaders() == 4, "tracks area shows 4 track headers");
    check (main->currentPanel() == MainComponent::Panel::editor, "editor is open at start");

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

        // 길이 손잡이: 고르면 양 끝에 보이고, 잡고 당기면 길이가 바뀐다 (리전 밖으로 나온 부분을 잡아도)
        {
            using E = trimhandle::End;
            auto* region = session.createClip (*tracks[1], 22.0, 4.0);
            region->getSequence().addNote (60, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (1.0), 100, 0, &session.undoManager());
            region->getSequence().addNote (64, te::BeatPosition::fromBeats (3.0), te::BeatDuration::fromBeats (1.0), 100, 0, &session.undoManager());
            const auto id = region->itemID;
            const auto now = [&] { return dynamic_cast<te::MidiClip*> (te::findClipForID (session.edit(), id)); };
            const auto spans = [&] { return juce::String (session.clipStartBeat (*now()), 2) + "+" + juce::String (session.clipLengthBeats (*now()), 2); };
            const auto isAt = [&] (double start, double length) { return std::abs (session.clipStartBeat (*now()) - start) < 1.0e-6 && std::abs (session.clipLengthBeats (*now()) - length) < 1.0e-6; };
            /** 높은 음(처음에 25박)이 편곡에서 어디 있나 */
            const auto highNote = [&] { for (auto* n : now()->getSequence().getNotes()) if (n->getNoteNumber() == 64) return session.clipContentStart (*now()) + n->getStartBeat().inBeats(); return -1.0; };
            const auto beats = [&] (double b) { return juce::Point<float> ((float) (b * arrange.pixelsPerBeat()), 0.0f); };
            const auto left = arrange.trimHandleBounds (*region, 1, E::start), right = arrange.trimHandleBounds (*region, 1, E::end);
            const auto body = arrange.pointFor (24.0, 1);
            check (right.getWidth() >= 14.0f && left.getWidth() >= 14.0f && right.getCentreX() > body.x && left.getCentreX() < body.x,
                   "a selected region shows a handle to pull at each end (" + right.toString() + ")");
            snapshot ("01b-trim-handles");

            // 오른쪽 손잡이의 바깥 절반을 잡고 당긴다
            const auto outside = juce::Point<float> (arrange.pointFor (26.0, 1).x + right.getWidth() * 0.4f, right.getCentreY());
            arrange.pointer().down (0, ev (outside, K::touch));
            for (int i = 1; i <= 8; ++i)
                arrange.pointer().drag (0, ev (outside + beats (2.0 * i / 8.0), K::touch));
            snapshot ("01c-trim-pulling");
            arrange.pointer().up (0, ev (outside + beats (2.0), K::touch));
            check (isAt (22.0, 6.0), "pulling the right handle makes the region longer (" + spans() + ")");

            // 왼쪽: 뒤로 밀면 앞이 가려지고(지워지지 않고), 앞으로 당기면 다시 나오고 그 앞은 빈다. 노트는 제자리에 있다
            const auto pullLeft = [&] (double by)
            {
                const auto from = arrange.trimHandleBounds (*now(), 1, E::start).getCentre();
                dragPath (arrange.pointer(), from, from + beats (by), K::touch);
            };
            pullLeft (2.0);
            check (isAt (24.0, 4.0) && std::abs (highNote() - 25.0) < 1.0e-6 && now()->getSequence().getNumNotes() == 2,
                   "pushing the left handle in hides the front and keeps the rest in place (" + spans() + ", note at " + juce::String (highNote(), 2) + ")");
            juce::MemoryOutputStream exported;
            session.exportMidi (exported, now());
            juce::MemoryInputStream exportedIn (exported.getData(), exported.getDataSize(), false);
            juce::MidiFile file;
            file.readFrom (exportedIn);
            int notesOut = 0;
            double noteAt = -1.0;
            for (int t = 0; t < file.getNumTracks(); ++t)
                for (const auto* e : *file.getTrack (t))
                    if (e->message.isNoteOn())
                    {
                        ++notesOut;
                        noteAt = e->message.getTimeStamp() / file.getTimeFormat();
                    }
            check (notesOut == 1 && std::abs (noteAt - 1.0) < 0.01, "a trimmed region exports only what is inside it, where it sounds ("
                                                                       + juce::String (notesOut) + " note at " + juce::String (noteAt, 2) + ")");
            pullLeft (-4.0);
            check (isAt (20.0, 8.0) && std::abs (highNote() - 25.0) < 1.0e-6 && now()->getSequence().getNumNotes() == 2,
                   "pulling it out brings the front back and adds room before it (" + spans() + ", note at " + juce::String (highNote(), 2) + ")");
            main->perform (Action::undo);
            main->perform (Action::undo);
            check (isAt (22.0, 6.0) && std::abs (highNote() - 25.0) < 1.0e-6, "undo gives both back (" + spans() + ")");

            // 손잡이를 잡은 채 가만히 있다 당겨도 메뉴나 범위 선택으로 바뀌지 않는다
            const auto menus = arrange.menusRequestedForTest();
            const auto held = arrange.trimHandleBounds (*now(), 1, E::end).getCentre().translated (6.0f, 0.0f);
            arrange.pointer().down (0, ev (held, K::touch));
            pump (PointerInput::longPressMs + 150);
            for (int i = 1; i <= 6; ++i)
                arrange.pointer().drag (0, ev (held + beats (-2.0 * i / 6.0), K::touch));
            arrange.pointer().up (0, ev (held + beats (-2.0), K::touch));
            check (isAt (22.0, 4.0) && arrange.menusRequestedForTest() == menus && ! arrange.marqueeActive(), "holding a handle for a while before pulling still pulls (" + spans() + ")");

            // 손잡이 자리를 두 번 톡 하면 그 자리에 하던 대로 새 리전
            const auto before = tracks[1]->getClips().size();
            const auto beside = arrange.pointFor (26.0, 1).translated (8.0f, 0.0f);
            tap (arrange.pointer(), beside, K::touch);
            check (session.selectedClip() == nullptr && isAt (22.0, 4.0) && arrange.trimHandleBounds (*now(), 1, E::end).isEmpty(),
                   "a tap just outside a region puts it down, also where its handle was");
            const auto gone = [&] (juce::Point<float> where)
            {
                tap (arrange.pointer(), arrange.pointFor (24.0, 1), K::touch);
                const auto shown = ! arrange.trimHandleBounds (*now(), 1, E::end).isEmpty();
                tap (arrange.pointer(), where, K::touch);
                return shown && session.selectedAnyClip() != now() && arrange.trimHandleBounds (*now(), 1, E::end).isEmpty();
            };
            tap (arrange.pointer(), arrange.pointFor (24.0, 1), K::touch);
            tap (arrange.pointer(), arrange.trimHandleBounds (*now(), 1, E::end).getCentre().translated (-3.0f, 0.0f), K::touch);
            check (session.selectedClip() == now(), "a tap on the part of a handle inside the region keeps it");
            const auto headWas = session.positionBeats();
            check (gone (arrange.pointFor (30.0, 1)) && gone (arrange.pointFor (30.0, 2)), "the handles go away with a tap on an empty place or another track");
            session.seek (30.0);
            check (gone (arrange.pointFor (30.0, 1).translated (3.0f, 0.0f)), "also right next to the playhead");
            session.seek (headWas);
            check (gone ({ arrange.pointFor (30.0, 0).x, arrange.pointFor (30.0, tracks.size() - 1).y + 80.0f }), "and below the last track");
            tap (arrange.pointer(), beside, K::touch, 2);
            check (tracks[1]->getClips().size() == before + 1 && session.selectedClip() != now(), "double-tapping next to a region still makes a new one there");
            check (arrange.trimHandleBounds (*now(), 1, E::end).isEmpty(), "only the selected region has handles");
            for (auto* c : std::vector<te::Clip*> { session.selectedClip(), now() })
                if (c != nullptr)
                    c->removeFromParent();
        }

        const auto clipsOnPad = tracks[2]->getClips().size();
        dragPath (arrange.pointer(), arrange.pointFor (25.0, 2), arrange.pointFor (33.0, 2), K::mouse, juce::ModifierKeys::altModifier);
        check (tracks[2]->getClips().size() == clipsOnPad + 1, "Alt+drag copies the clip (Copy modifier)");
        main->perform (Action::undo);
        check (tracks[2]->getClips().size() == clipsOnPad, "undo removes the copy in one step");

        session.seek (0.0);
        dragPath (arrange.pointer(), arrange.loopRowPointFor (5.0), arrange.loopRowPointFor (11.0), K::mouse);
        check (std::abs (session.loopStartBeat() - 4.0) < 1.0e-6 && std::abs (session.loopEndBeat() - 12.0) < 1.0e-6 && session.loopEnabled(),
               "dragging on the ruler's top (cycle) row sets the loop to whole bars");

        // 재생헤드: 손가락으로 헤드를 조금 비껴 잡아도 잡히고, 튀지 않고 따라오고, 끄는 중엔 사이클이 안 바뀐다
        {
            const auto loopStart = session.loopStartBeat(), loopEnd = session.loopEndBeat();
            session.seek (8.0);
            check (arrange.rulerHeightForTest() >= 30.0f, "the ruler is tall enough to grab (" + juce::String (arrange.rulerHeightForTest()) + ")");
            const auto grabbed = arrange.playheadRowPointFor (8.0).translated (14.0f, 0.0f); // 손가락이 헤드 오른쪽 14px을 눌렀다
            arrange.pointer().down (0, ev (grabbed, K::touch));
            check (arrange.scrubbing() && std::abs (session.positionBeats() - 8.0) < 0.01, "touching near the playhead grabs it without jumping");
            arrange.pointer().drag (0, ev (grabbed.translated ((float) arrange.pixelsPerBeat() * 6.0f, 0.0f), K::touch));
            check (std::abs (session.positionBeats() - 14.0) < 0.05, "the grabbed playhead follows the finger (" + juce::String (session.positionBeats(), 2) + ")");
            snapshot ("48-playhead-scrub");
            arrange.pointer().up (0, ev (grabbed.translated ((float) arrange.pixelsPerBeat() * 6.0f, 0.0f), K::touch));
            check (! arrange.scrubbing() && std::abs (session.positionBeats() - 14.0) < 0.05
                       && session.loopStartBeat() == loopStart && session.loopEndBeat() == loopEnd,
                   "letting go leaves the playhead there and the cycle untouched");

            // 재생 중에는 재생헤드가 지나간 좁은 줄만 다시 그린다: 그렇게 그린 것이 전체를 다시 그린 것과 같아야 한다 (자국이 남지 않게)
            for (const auto mode : { theme::density::Mode::touch, theme::density::Mode::dense })
            {
                const auto before = theme::density::mode();
                theme::density::mode() = mode;
                const auto area = arrange.getLocalBounds();
                session.seek (4.0);
                auto partial = arrange.createComponentSnapshot (area, false, 1.0f);
                double at = 4.0;
                for (const auto next : { 4.13, 4.31, 4.52, 5.9 })
                {
                    session.seek (next);
                    juce::Graphics g (partial);
                    g.reduceClipRegion (arrange.playheadStripsForTest (at, next));
                    arrange.paintEntireComponent (g, false);
                    at = next;
                }
                const auto whole = arrange.createComponentSnapshot (area, false, 1.0f);
                int different = 0;
                for (int y = 0; y < whole.getHeight(); ++y)
                    for (int x = 0; x < whole.getWidth(); ++x)
                        different += partial.getPixelAt (x, y) != whole.getPixelAt (x, y) ? 1 : 0;
                check (different == 0, juce::String ("the moving playhead leaves nothing behind (") + (mode == theme::density::Mode::touch ? "touch" : "dense")
                                           + " sizes, " + juce::String (different) + " pixels)");
                theme::density::mode() = before;
            }

            // 눈금자 아래쪽 어디서나 끌면 재생헤드가 손가락을 따라간다 (헤드까지 찾아가지 않아도)
            dragPath (arrange.pointer(), arrange.playheadRowPointFor (2.0), arrange.playheadRowPointFor (6.0), K::touch);
            check (std::abs (session.positionBeats() - 6.0) < 0.1 && session.loopStartBeat() == loopStart,
                   "sliding along the ruler scrubs the playhead (" + juce::String (session.positionBeats(), 2) + ")");

            // 빈 레인의 재생헤드 선을 잡아도 끈다
            session.seek (20.0);
            const auto onLine = arrange.pointFor (20.0, 4).translated (6.0f, 0.0f);
            const auto clipUnder = session.tracks().size() > 4 ? session.tracks()[4]->getClips().size() : 0;
            dragPath (arrange.pointer(), onLine, onLine.translated ((float) arrange.pixelsPerBeat() * 4.0f, 0.0f), K::touch);
            check (std::abs (session.positionBeats() - 24.0) < 0.1 && (session.tracks().size() <= 4 || session.tracks()[4]->getClips().size() == clipUnder),
                   "grabbing the playhead line in an empty lane drags it (" + juce::String (session.positionBeats(), 2) + ")");
        }

        // 터치가 씹히지 않게: 떼는 신호를 잃은 손가락은 다음 터치 전에 지운다 (아니면 다음 탭이 핀치로 세어져 사라진다)
        {
            arrange.pointer().forgetToReleaseForTesting (5, arrange.pointFor (30.0, 1));
            check (arrange.pointer().touchCount() == 1, "a lost finger is remembered before the fix kicks in");
            arrange.pointer().pruneStaleTouchesForTesting (0);
            check (arrange.pointer().touchCount() == 0, "fingers that are not really down are forgotten before the next touch");
            session.select (nullptr, nullptr);
            tap (arrange.pointer(), arrange.pointFor (1.0, 0), K::touch);
            check (session.selectedClip() == session.tracks()[0]->getClips().getFirst(), "the next tap lands normally");

            // 리전을 길게 누르면 바로 메뉴 (삭제 등), 빈 레인을 길게 누른 채 끌면 범위 선택, 그대로 떼면 메뉴
            auto* first = session.tracks()[0]->getClips().getFirst();
            const auto start = session.clipStartBeat (*first);
            const auto from = arrange.pointFor (start + 3.0, 0); // 끝의 길이 손잡이가 아닌 가운데
            const auto menusBefore = arrange.menusRequestedForTest();
            arrange.pointer().down (0, ev (from, K::touch));
            pump (PointerInput::longPressMs + 150);
            // 손가락 메뉴는 JUCE 팝업이 아니라 큰 세부 창으로 (팝업은 손끝 떨림에 닫히거나 항목이 눌려 버린다)
            check (arrange.menusRequestedForTest() == menusBefore + 1 && main->overlay() != nullptr && main->overlay()->getName() == "MenuSheet",
                   "holding a region opens its detail sheet while the finger is still down");
            arrange.pointer().drag (0, ev (from.translated (9.0f, 7.0f), K::touch)); // 손끝이 떨리고
            arrange.pointer().up (0, ev (from.translated (9.0f, 7.0f), K::touch));   // 떼도
            pump (100);
            {
                auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
                auto* page = sheet != nullptr ? dynamic_cast<ui::MenuSheetPage*> (sheet->content()) : nullptr;
                bool hasDelete = false;
                for (int i = 0; page != nullptr && i < page->numRows(); ++i)
                    hasDelete = hasDelete || page->row (i)->getButtonText() == juce::String::fromUTF8 ("삭제");
                check (page != nullptr && hasDelete && arrange.menusRequestedForTest() == menusBefore + 1,
                       "the sheet stays open after the finger lifts and offers delete (" + juce::String (page != nullptr ? page->numRows() : 0) + " rows)");
                snapshot ("49-region-detail-sheet");
                if (sheet != nullptr && page != nullptr && ! sheet->isCompact())
                {
                    // 태블릿에서는 가장 긴 항목만큼의 창 (짧은 메뉴가 640px 큰 창에 덩그러니 뜨지 않게)
                    int widestText = 0;
                    for (int i = 0; i < page->numRows(); ++i)
                        widestText = juce::jmax (widestText, juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::body, false), page->row (i)->getButtonText())));
                    const auto panelW = sheet->panelBounds().getWidth();
                    check (panelW < 600 && panelW >= widestText + theme::space::l + theme::space::m,
                           "a finger menu on a tablet is only as wide as its longest item (" + juce::String (panelW) + " px for " + juce::String (widestText) + " px of text)");
                }
                // 삭제를 누르면 리전이 지워진다 (되돌린다)
                for (int i = 0; page != nullptr && i < page->numRows(); ++i)
                    if (page->row (i)->getButtonText() == juce::String::fromUTF8 ("삭제"))
                    {
                        const auto clipsBefore = session.tracks()[0]->getClips().size();
                        page->row (i)->triggerClick();
                        pump (500);
                        check (session.tracks()[0]->getClips().size() == clipsBefore - 1 && main->overlay() == nullptr,
                               "tapping delete in the sheet deletes the region and closes the sheet");
                        session.undoManager().undo();
                        first = session.tracks()[0]->getClips().getFirst();
                        break;
                    }
            }
            pump (200);
            ui::dismissAllMenus();
            pump (300);
            check (std::abs (session.clipStartBeat (*first) - start) < 1.0e-6, "the held region did not move");

            // 빈 곳(마지막 트랙 아래쪽 빈 레인)에서 시작해 위로 끌어 여러 리전을 고른다
            const auto emptyBeat = 40.0;
            const auto a = arrange.pointFor (emptyBeat, 2);
            arrange.pointer().down (0, ev (a, K::touch));
            pump (PointerInput::longPressMs + 150);
            check (arrange.marqueeActive() && arrange.menusRequestedForTest() == menusBefore + 1,
                   "holding an empty lane starts a range selection instead of a menu");
            const auto b = arrange.pointFor (0.5, 0);
            for (int i = 1; i <= 8; ++i)
                arrange.pointer().drag (0, ev (a + (b - a) * ((float) i / 8.0f), K::touch));
            snapshot ("50-marquee");
            arrange.pointer().up (0, ev (b, K::touch));
            check ((int) arrange.selectedClips().size() >= 3 && ! arrange.marqueeActive(),
                   "dragging after the hold selects the regions inside the box (" + juce::String ((int) arrange.selectedClips().size()) + ")");

            arrange.pointer().down (0, ev (a, K::touch));
            pump (PointerInput::longPressMs + 150);
            arrange.pointer().up (0, ev (a, K::touch));
            pump (100);
            check (arrange.menusRequestedForTest() == menusBefore + 2, "hold and lift on an empty lane opens the track menu");
            pump (200);
            ui::dismissAllMenus();
            pump (300);
            check (juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0, "menus close again");

            // 템포 · 조 시트: 재생 위치에 템포 변화를 넣고, BPM을 고치고, 지운다
            {
                TempoPage page (session);
                page.setSize (520, 400);
                session.seek (16.0);
                page.addButton().triggerClick();
                pump (60);
                check (page.rowCountForTest() == 2 && session.tempoPoints().size() == 2 && std::abs (session.tempoPoints()[1].beat - 16.0) < 1.0e-6,
                       "tempo sheet: add a change at the playhead bar");
                page.bpmStepperForTest (1).setValue (90, juce::sendNotification);
                check (std::abs (session.bpmAt (20.0) - 90.0) < 1.0e-6 && std::abs (session.bpmAt (4.0) - session.bpm()) < 1.0e-6,
                       "its BPM applies from that bar only");
                main->perform (Action::showTempoTrack);
                pump (120);
                snapshot ("05-tempo-sheet");
                main->showOverlay (nullptr);
                pump (120);
                page.removeButtonForTest (1).triggerClick();
                pump (80);
                check (page.rowCountForTest() == 1 && session.tempoPoints().size() == 1, "and it can be removed again");

                // 박자 변화: 재생 위치(5마디)부터 3/4, 분자·분모를 고치고, 눈금자에 꼬리표가 보이고, 지운다
                check (page.sigRowCountForTest() == 1, "the sheet lists the song's time signature");
                page.addSigButton().triggerClick();
                pump (80);
                auto sigs = session.timeSignatures();
                check (page.sigRowCountForTest() == 2 && sigs.size() == 2 && sigs[1].bar == 4 && sigs[1].numerator == 3 && sigs[1].denominator == 4,
                       "tempo sheet: add a time signature change at the playhead bar");
                page.numeratorStepperForTest (1).setValue (7, juce::sendNotification);
                page.denominatorButtonForTest (1).triggerClick();
                pump (60);
                sigs = session.timeSignatures();
                check (sigs.size() == 2 && sigs[1].numerator == 7 && sigs[1].denominator == 8 && session.beatsPerBarAt (20.0) == 3.5,
                       "its numerator and denominator can be changed (" + juce::String (sigs[1].numerator) + "/" + juce::String (sigs[1].denominator) + ")");
                page.sigBarStepperForTest (1).setValue (4, juce::sendNotification); // 4 마디부터 (0부터 세면 3)
                pump (60);
                check (session.timeSignatures()[1].bar == 3 && session.timeSignatures()[1].beat == 12.0, "and it can be moved to another bar");
                main->perform (Action::showTempoTrack);
                pump (120);
                snapshot ("05b-time-signature-sheet");
                main->showOverlay (nullptr);
                main->showPanel (MainComponent::Panel::none);
                pump (200);
                snapshot ("05c-time-signature-ruler");
                // 눈금자 위쪽(사이클 줄)을 끌면 바뀐 박자의 마디 선에 붙는다: 12박부터 3.5박짜리 마디
                dragPath (arrange.pointer(), arrange.loopRowPointFor (12.5), arrange.loopRowPointFor (17.0), K::mouse);
                check (std::abs (session.loopStartBeat() - 12.0) < 1.0e-6 && std::abs (session.loopEndBeat() - 19.0) < 1.0e-6,
                       "the cycle snaps to the bar lines of the new signature (" + juce::String (session.loopStartBeat(), 2) + "~" + juce::String (session.loopEndBeat(), 2) + ")");
                main->showPanel (MainComponent::Panel::editor);
                pump (200);
                page.sigRemoveButtonForTest (1).triggerClick();
                pump (80);
                check (page.sigRowCountForTest() == 1 && session.timeSignatures().size() == 1, "and the change can be removed again");
                session.setLoopRange (4.0, 12.0);
                session.seek (0.0);
            }

            // 트랙 헤더를 길게 눌러 집어 든 뒤 끌면 순서가 바뀐다 (되돌리기 한 번)
            {
                const auto firstName = session.tracks()[0]->getName();
                const auto secondName = session.tracks()[1]->getName();
                auto* header = arrange.headerForTest (0);
                const juce::Point<float> grab (30.0f, 20.0f);
                header->pointer().down (0, ev (grab, K::touch));
                pump (PointerInput::longPressMs + 150);
                check (header->lifted(), "holding a track header picks it up");
                header->pointer().drag (0, ev (grab.translated (0.0f, (float) header->getHeight() * 1.1f), K::touch));
                pump (30);
                header->pointer().up (0, ev (grab.translated (0.0f, (float) header->getHeight() * 1.1f), K::touch));
                pump (150);
                check (session.tracks()[0]->getName() == secondName && session.tracks()[1]->getName() == firstName,
                       "dragging it one row down swaps the two tracks (" + session.tracks()[0]->getName() + ", " + session.tracks()[1]->getName() + ")");
                session.undoManager().undo();
                pump (150);
                check (session.tracks()[0]->getName() == firstName, "one undo puts the track back");
            }

            // 펀치 녹음: 사이클 단추를 길게 누르면 메뉴가 뜨고 (그 누름은 클릭으로 치지 않는다), 켜면 단추에 빨간 점
            {
                auto& cycle = main->controlBar().cycleButton();
                const auto loopWas = session.loopEnabled();
                const auto mouse = [&] (juce::Point<float> p, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                             &cycle, &cycle, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1, false);
                };
                const juce::Point<float> centre (cycle.getWidth() * 0.5f, cycle.getHeight() * 0.5f);
                // 메뉴는 안드로이드처럼 앱 화면 안에 띄운다 (창 관리자가 없는 시험 화면에서는 따로 뜬 메뉴 창이 포커스를 잃고 닫히기도 한다)
                theme::LookAndFeel::menusInsideWindow = true;
                cycle.mouseDown (mouse (centre));
                pump (IconButton::holdMs + 250);
                check (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0, "holding the cycle button opens its menu");
                cycle.mouseUp (mouse (centre));
                pump (60);
                check (session.loopEnabled() == loopWas, "and that press does not toggle the cycle");
                ui::dismissAllMenus();
                pump (250);

                // 짧게 눌렀다 떼면 메뉴는 뜨지 않는다
                cycle.mouseDown (mouse (centre));
                pump (120);
                cycle.mouseUp (mouse (centre));
                pump (IconButton::holdMs + 150);
                check (juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0, "a short press opens no menu");
                theme::LookAndFeel::menusInsideWindow = false;
                session.setLoopEnabled (loopWas);

                // 메뉴의 "펀치 녹음"
                auto menu = main->controlBar().cycleMenu();
                juce::PopupMenu::MenuItemIterator it (menu);
                int items = 0;
                bool punchTicked = false;
                std::function<void()> punchAction;
                while (it.next())
                {
                    ++items;
                    if (items == 2)
                    {
                        punchTicked = it.getItem().isTicked;
                        punchAction = it.getItem().action;
                    }
                }
                check (items == 2 && ! punchTicked && punchAction != nullptr, "the menu offers cycle and punch recording");
                if (punchAction != nullptr)
                    punchAction();
                pump (120);
                check (session.punchEnabled() && cycle.badge() == theme::red, "punch on: the cycle button gets a red dot");
                snapshot ("49-punch-on");
                main->perform (Action::togglePunch);
                pump (120);
                check (! session.punchEnabled() && cycle.badge().isTransparent(), "and off again");
                main->snackbar().setVisible (false);
            }

            // 입력 듣기: 오디오 트랙 헤더의 "입력" 단추 (악기 트랙에는 없다)
            {
                session.setRecordTestInput (true); // 실제 입력 장치는 열지 않는다
                auto* audio = session.addAudioTrack();
                pump (250);
                TrackHeader* header = nullptr;
                for (int i = 0; i < arrange.numHeaders(); ++i)
                    if (arrange.headerForTest (i)->track() == audio)
                        header = arrange.headerForTest (i);
                if (check (header != nullptr && audio != nullptr, "the new audio track has a header"))
                {
                    main->showPanel (MainComponent::Panel::none); // 다섯째 트랙까지 화면에 보이게
                    pump (200);
                    auto& button = header->monitorButton();
                    check (button.isVisible() && button.getWidth() >= 44 && button.getHeight() >= 28 && ! button.getToggleState(),
                           "an audio track header shows the input button, big enough for a finger (" + button.getBounds().toString() + ")");
                    check (! arrange.headerForTest (0)->monitorButton().isVisible(), "instrument tracks have no input button");
                    button.triggerClick();
                    pump (200);
                    check (session.isInputMonitoring (*audio) && button.getToggleState(), "tapping it turns input monitoring on");
                    juce::AudioBuffer<float> block (1, 512);
                    for (int i = 0; i < 512; ++i)
                        block.setSample (0, i, 0.6f * std::sin ((float) i * 0.05f));
                    session.feedRecordTestInput (block);
                    pump (400);
                    check (button.level() > 0.05f, "and the button shows the input level (" + juce::String (button.level(), 2) + ")");
                    snapshot ("50-input-monitor");
                    main->snackbar().setVisible (false);
                    button.triggerClick();
                    pump (200);
                    check (! session.isInputMonitoring (*audio) && ! button.getToggleState(), "tapping again turns it off");
                }
                if (audio != nullptr)
                    session.deleteTrack (*audio);
                session.setRecordTestInput (false);
                main->showPanel (MainComponent::Panel::editor);
                pump (250);
                check (arrange.numHeaders() == 4, "the test track is gone again");
            }

            // 트랙 스택 (묶음): 묶음 트랙 헤더의 접기 단추, 접으면 구성원 줄이 사라지고 줄 번호가 당겨진다
            {
                const auto before = session.tracks();
                main->showPanel (MainComponent::Panel::none);
                auto* stack = session.createStack ({ before[1], before[2] }, "Group");
                pump (300);
                const auto headerOf = [&] (te::AudioTrack* t) -> TrackHeader*
                {
                    for (int i = 0; i < arrange.numHeaders(); ++i)
                        if (arrange.headerForTest (i)->track() == t)
                            return arrange.headerForTest (i);
                    return nullptr;
                };
                if (check (stack != nullptr && arrange.numHeaders() == 5 && headerOf (stack) == arrange.headerForTest (1), "a new stack shows as a row above its members"))
                {
                    auto* sh = headerOf (stack);
                    auto* mh = headerOf (before[1]);
                    check (sh->foldButton().isVisible() && sh->foldButton().getWidth() >= 30 && ! mh->foldButton().isVisible()
                               && ! arrange.headerForTest (0)->foldButton().isVisible(),
                           "only the stack header has the fold button (" + sh->foldButton().getBounds().toString() + ")");
                    snapshot ("51-stack-open");

                    sh->foldButton().triggerClick();
                    pump (300);
                    check (session.stackFolded (*stack) && arrange.numHeaders() == 3 && headerOf (before[1]) == nullptr && headerOf (before[3]) == arrange.headerForTest (2),
                           "folding hides the member rows (" + juce::String (arrange.numHeaders()) + " rows)");
                    snapshot ("52-stack-folded");
                    // 줄 번호는 보이는 줄 기준: 셋째 줄을 누르면 넷째 트랙(Lead)이 골라진다
                    tap (arrange.pointer(), arrange.pointFor (30.0, 2), K::mouse);
                    check (session.selectedTrack() == before[3], "rows below a folded stack still map to the right track");
                    // 묶음 줄을 두 번 눌러도 리전이 생기지 않는다
                    tap (arrange.pointer(), arrange.pointFor (30.0, 1), K::mouse, 2);
                    pump (60);
                    check (stack->getClips().isEmpty() && session.selectedTrack() == stack, "double-tapping the stack row selects it but makes no region");

                    headerOf (stack)->foldButton().triggerClick();
                    pump (300);
                    check (! session.stackFolded (*stack) && arrange.numHeaders() == 5, "unfolding brings the rows back");

                    // 맨 위 트랙을 한 줄 조금 넘게 끌어 내리면 묶음 한가운데가 아니라 묶음 전체를 넘어간다
                    auto* header = arrange.headerForTest (0);
                    const juce::Point<float> grab (30.0f, 20.0f);
                    const auto dy = (float) header->getHeight() * 1.2f;
                    header->pointer().down (0, ev (grab, K::touch));
                    pump (PointerInput::longPressMs + 150);
                    header->pointer().drag (0, ev (grab.translated (0.0f, dy), K::touch));
                    pump (30);
                    header->pointer().up (0, ev (grab.translated (0.0f, dy), K::touch));
                    pump (300);
                    const auto now = session.tracks();
                    check (now.size() == 5 && now[0] == stack && now[1] == before[1] && now[2] == before[2] && now[3] == before[0] && now[4] == before[3],
                           "a track dragged onto a stack jumps over the whole stack");
                    session.undoManager().undo();
                    pump (300);
                    check (session.tracks()[0] == before[0] && session.tracks()[1] == stack, "undo puts it back above the stack");

                    // 구성원은 제 묶음 안에서만: 둘째 구성원을 한참 아래로 끌어도 묶음 맨 아래까지만 간다 (이미 맨 아래라 그대로)
                    auto* last = headerOf (before[2]);
                    last->pointer().down (0, ev (grab, K::touch));
                    pump (PointerInput::longPressMs + 150);
                    last->pointer().drag (0, ev (grab.translated (0.0f, dy * 2.0f), K::touch));
                    pump (30);
                    last->pointer().up (0, ev (grab.translated (0.0f, dy * 2.0f), K::touch));
                    pump (300);
                    check (session.tracks()[3] == before[2] && session.stackOf (*before[2]) == stack, "a member cannot be dragged out of its stack");

                    session.dissolveStack (*stack);
                    pump (300);
                    check (arrange.numHeaders() == 4 && session.tracks() == before, "dissolving the stack leaves the four tracks as they were");
                }
                main->snackbar().setVisible (false);
                main->showPanel (MainComponent::Panel::editor);
                pump (250);
                session.select (session.tracks()[0], first);
            }

            // 움직임: 스위치 · 고르기 칸 · 아이콘 단추 · 도구 바탕 · 리전 고르기·지우기 · 트랙 지우기
            {
                ui::animationsEnabled() = true;

                ui::Toggle toggle;
                toggle.setSize (60, 40);
                toggle.setToggleState (true, juce::sendNotification);
                pump (60);
                const auto mid = toggle.knobPositionForTest();
                pump (300);
                check (mid > 0.05f && mid < 0.95f && toggle.knobPositionForTest() == 1.0f,
                       "a switch knob slides across (" + juce::String (mid, 2) + " after 60 ms)");

                ui::Segmented seg ({ "A", "B", "C" });
                seg.setSize (240, 40);
                seg.setSelected (2);
                pump (60);
                const auto segMid = seg.slidePositionForTest();
                pump (320);
                check (segMid > 0.1f && segMid < 1.95f && seg.slidePositionForTest() == 2.0f,
                       "a segmented control slides its selection (" + juce::String (segMid, 2) + ")");

                IconButton icon ("t", icons::Kind::cycle, true);
                icon.setSize (40, 40);
                icon.setToggleState (true, juce::dontSendNotification);
                pump (50);
                const auto iconMid = icon.onAmountForTest();
                pump (250);
                check (iconMid > 0.05f && iconMid < 0.98f && icon.onAmountForTest() == 1.0f, "an icon button's fill grows in (" + juce::String (iconMid, 2) + ")");

                // 도구 바탕: Trim → Split 으로 미끄러진다
                auto& tools = main->tracksArea();
                auto& pill = tools.toolPill();
                const auto trimArea = tools.getLocalArea (&tools.trimButton(), tools.trimButton().getLocalBounds()).toFloat();
                const auto splitArea = tools.getLocalArea (&tools.splitButton(), tools.splitButton().getLocalBounds()).toFloat();
                check (pill.current() == trimArea, "the tool pill sits behind the chosen tool");
                tools.splitButton().triggerClick();
                pump (70);
                const auto pillMid = pill.current();
                pump (300);
                check (pill.moving() == false && pill.current() == splitArea && pillMid.getX() > trimArea.getX() + 1.0f && pillMid.getX() < splitArea.getX() - 1.0f,
                       "and slides to the next tool (" + juce::String (pillMid.getX(), 1) + " between " + juce::String (trimArea.getX(), 1) + " and " + juce::String (splitArea.getX(), 1) + ")");
                tools.trimButton().triggerClick();
                pump (300);

                // 리전·트랙 움직임은 복제한 트랙으로 본다 (다른 시험이 잡고 있는 트랙·리전은 지우지 않는다)
                arrange.finishMotionForTest();
                const auto trackCount = session.tracks().size();
                auto* temp = session.duplicateTrack (*session.tracks()[0]); // 첫 트랙 바로 아래에 생긴다
                pump (450);
                if (check (temp != nullptr && session.tracks()[1] == temp && temp->getClips().size() > 0, "(a copy of the first track to play with)"))
                {
                    // 리전을 고르면 테두리가 한 번 퍼지고, 지우면 그 자리에서 사라진다
                    arrange.finishMotionForTest();
                    session.select (temp, temp->getClips().getFirst());
                    pump (20);
                    check (arrange.selectFlashCountForTest() == 1, "choosing a region flashes it");
                    snapshot ("53-region-flash");
                    pump (400);
                    check (arrange.selectFlashCountForTest() == 0, "and the flash is gone after a moment");

                    const auto clipsBefore = temp->getClips().size();
                    main->createComponentSnapshot (main->getLocalBounds()); // 그려 두어야 지운 리전의 자리를 안다
                    session.deleteClip (*temp->getClips().getFirst());
                    pump (80);
                    check (temp->getClips().size() == clipsBefore - 1 && arrange.clipGhostCountForTest() >= 1, "a deleted region fades out where it was");
                    pump (300);
                    check (arrange.clipGhostCountForTest() == 0, "and is gone");

                    // 트랙을 지우면 그 헤더는 사라지고 아래 줄들이 미끄러져 올라온다. 되돌리면 다시 내려간다
                    arrange.finishMotionForTest();
                    session.deleteTrack (*temp);
                    pump (70);
                    const auto shift = arrange.rowShiftForTest (1);
                    check (arrange.numHeaders() == trackCount && arrange.headerGhostCountForTest() == 1 && shift > 1.0f,
                           "deleting a track: its header fades and the rows below slide up (" + juce::String (shift, 1) + " px to go)");
                    snapshot ("54-track-delete-motion");
                    pump (400);
                    check (std::abs (arrange.rowShiftForTest (1)) < 0.01f && arrange.headerGhostCountForTest() == 0, "and they settle");
                    session.undoManager().undo(); // 트랙 지우기를 되돌린다
                    pump (70);
                    check (arrange.numHeaders() == trackCount + 1 && arrange.rowShiftForTest (2) < -1.0f, "undo slides them back down");
                    pump (400);
                    session.undoManager().undo(); // 리전 지우기
                    session.undoManager().undo(); // 트랙 복제
                    pump (450);
                    check (session.tracks().size() == trackCount, "(the copy is gone again)");
                    main->snackbar().setVisible (false);
                }
                ui::animationsEnabled() = false;
            }

            // 움직임: 아래 패널과 옆 칸은 뚝 바뀌지 않고 밀려 열리고 닫힌다
            {
                ui::animationsEnabled() = true;
                main->showPanel (MainComponent::Panel::editor);
                main->showSide (MainComponent::Side::none);
                pump (500);
                const auto fullTracks = main->tracksArea().getHeight();
                main->showPanel (MainComponent::Panel::none);
                pump (60);
                const auto mid = main->tracksArea().getHeight();
                check (mid > fullTracks && main->editorPanel().isVisible(), "closing the panel slides: part way after 60 ms (" + juce::String (fullTracks) + " -> " + juce::String (mid) + ")");
                snapshot ("motion-panel-closing");
                pump (400);
                check (! main->editorPanel().isVisible() && main->tracksArea().getHeight() > mid, "and it is gone when the slide ends");
                main->showSide (MainComponent::Side::browser);
                pump (70);
                const auto sideMid = main->tracksArea().getX();
                snapshot ("motion-side-opening");
                pump (400);
                check (main->tracksArea().getX() > sideMid, "the browser slides in from the side (" + juce::String (sideMid) + " -> " + juce::String (main->tracksArea().getX()) + ")");
                main->showSide (MainComponent::Side::none);
                main->showPanel (MainComponent::Panel::editor);
                pump (500);
                check (main->tracksArea().getHeight() == fullTracks, "and everything returns to the same layout");
                ui::animationsEnabled() = false;
            }

            // 안드로이드처럼 메뉴를 앱 화면 안에 띄울 때도, 뜬 메뉴가 저절로 닫히지 않고 남아 있어야 한다
            {
                theme::LookAndFeel::menusInsideWindow = true;
                arrange.showAddTrackMenu();
                pump (700);
                const auto modal = juce::ModalComponentManager::getInstance()->getNumModalComponents();
                check (modal > 0, "a menu shown inside the window stays open until something is picked (" + juce::String (modal) + ")");
                const auto tracksBefore = session.tracks().size();
                pump (300);
                check (session.tracks().size() == tracksBefore, "an open menu picks nothing by itself");
                ui::dismissAllMenus();
                pump (300);
                theme::LookAndFeel::menusInsideWindow = false;
            }
            // (따로 창으로 뜨는 메뉴는 PC 에서만이고 앱에서는 쓰지 않는다: 안드로이드는 위처럼 앱 화면 안, 손가락은 세부 창)
            session.select (session.tracks()[0], first);
        }

        tap (arrange.pointer(), arrange.playheadRowPointFor (9.3), K::mouse);
        check (std::abs (session.positionBeats() - 9.0) < 0.01, "tapping the ruler moves the playhead");

        tap (arrange.pointer(), arrange.rulerPointFor (4.2), K::mouse, 2);
        pump (300);
        check (session.isPlaying(), "double-tapping the ruler starts playback there");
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
    // 주법: 노트를 고르고 주법 단추·메뉴로 정한다
    {
        const auto lib = test::freshFolder ("ui-orchestra");
        test::writeSineWav (lib.getChildFile ("tone.wav"), 0.5, 262.0);
        for (auto* name : { "UiStrSus.sfz", "UiStrStac.sfz", "UiStrPizz.sfz" })
            lib.getChildFile (name).replaceWithText ("<region> sample=tone.wav pitch_keycenter=60\n");
        const auto scanned = orchestra::Library::scanFolder (lib, "user");

        auto* t = session.addBuiltInTrack ("orchestra");
        auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
        auto* wrapped = inst != nullptr ? dynamic_cast<WrappedProcessor*> (dynamic_cast<te::ExternalPlugin*> (inst)->getAudioPluginInstance()) : nullptr;
        auto* orch = wrapped != nullptr ? dynamic_cast<orchestra::OrchestraProcessor*> (&wrapped->inner()) : nullptr;
        if (check (orch != nullptr && scanned.size() == 1, "orchestra track for the articulation test"))
        {
            orch->loadInstrumentDirect (scanned[0]);
            orch->waitUntilLoaded (20000);
            auto* clip = session.createClip (*t, 0.0, 4.0);
            for (int i = 0; i < 3; ++i)
                clip->getSequence().addNote (60 + i * 2, beatPos (i * 1.0), beatLen (0.5), 100, 0, nullptr);
            session.select (t, clip);
            pump (80);
            editor.refreshArticulations();
            pump (30);
            check (editor.articulationButton().isVisible() && editor.articulationButton().getButtonText() == juce::String::fromUTF8 ("서스테인"),
                   "the articulation button shows when the instrument has articulations (" + editor.articulationButton().getButtonText() + ")");

            focusEditor();
            main->perform (Action::selectAll);
            check (roll.selectedNotes().size() == 3 && roll.commonArticulation (roll.selectedNotes()) == 0, "notes start without an articulation");
            roll.setSelectionArticulation (3); // 피치카토
            bool allPizz = true;
            for (auto* n : clip->getSequence().getNotes())
                allPizz = allPizz && articulations::get (*n) == 3;
            editor.refreshArticulations();
            check (allPizz && editor.articulationButton().getButtonText() == juce::String::fromUTF8 ("피치카토"),
                   "selected notes get the chosen articulation and the button shows it");
            main->perform (Action::undo);
            check (articulations::get (*clip->getSequence().getNotes()[0]) == 0, "undo clears the articulation in one step");
            main->perform (Action::redo);

            orch->setCurrentArticulation (1); // 스타카토
            focusEditor();
            main->perform (Action::selectAll); // 되돌리기가 선택을 비운다
            main->perform (Action::duplicateSelection);
            int pizzCopies = 0;
            for (auto* n : clip->getSequence().getNotes())
                pizzCopies += articulations::get (*n) == 3 ? 1 : 0;
            check (pizzCopies == 6, "duplicated notes keep their articulation (" + juce::String (pizzCopies) + " of " + juce::String (clip->getSequence().getNumNotes()) + " notes, selected " + juce::String ((int) roll.selectedNotes().size()) + ")");

            editor.modeButton (PianoRoll::Mode::pencil).setToggleState (true, juce::sendNotificationSync);
            roll.showPitchRange (50, 80);
            const auto beforeNotes = clip->getSequence().getNumNotes();
            tap (roll.pointer(), roll.pointFor (3.6, 72), K::touch);
            te::MidiNote* added = nullptr;
            for (auto* n : clip->getSequence().getNotes())
                if (n->getNoteNumber() == 72)
                    added = n;
            check (clip->getSequence().getNumNotes() == beforeNotes + 1 && added != nullptr && articulations::get (*added) == 2,
                   "a new note gets the current articulation (staccato)");
            editor.modeButton (PianoRoll::Mode::trim).setToggleState (true, juce::sendNotificationSync);
            roll.showPitchRange (56, 76);
            snapshot ("articulations-piano-roll");

            // Pulse Orchestra 자체 화면
            if (auto ed = wrapped->createInnerEditor())
            {
                ed->setSize (720, 440);
                pump (30);
                const auto image = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
                juce::FileOutputStream out (outDir.getChildFile ("orchestra-editor.png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (image, out);
            }
        }
        if (t != nullptr)
            session.deleteTrack (*t);
        session.undoManager().clearUndoHistory();
        pump (50);
    }

    //==========================================================================
    // 피아노롤: 편집 모드
    {
        session.select (tracks[0], dynamic_cast<te::MidiClip*> (tracks[0]->getClips().getFirst()));
        pump (50);
        roll.showPitchRange (40, 80); // 테스트에서 쓰는 음이 모두 화면에 들어오게
        auto& seq = session.selectedClip()->getSequence();
        const auto before = seq.getNumNotes();

        check (roll.mode() == PianoRoll::Mode::trim, "piano roll starts in Trim mode");
        tap (roll.pointer(), roll.pointFor (2.3, 66), K::touch);
        check (seq.getNumNotes() == before, "tapping empty space in Trim mode does not add notes");

        tap (roll.pointer(), roll.pointFor (2.3, 66), K::mouse, 2);
        check (seq.getNumNotes() == before + 1, "double-click adds a note in Trim mode");
        tap (roll.pointer(), roll.pointFor (6.3, 50), K::touch, 2);
        check (seq.getNumNotes() == before + 2, "double-tap with a finger adds a note too");
        main->perform (Action::undo);
        check (seq.getNumNotes() == before + 1, "undo removes the double-tapped note");

        dragPath (roll.pointer(), roll.pointFor (2.3, 66), roll.pointFor (3.3, 68), K::mouse);
        bool moved = false;
        for (auto* n : seq.getNotes())
            moved = moved || (n->getNoteNumber() == 68 && std::abs (n->getStartBeat().inBeats() - 3.25) < 1.0e-6);
        check (moved, "dragging a note moves it in time and pitch");

        focusEditor();
        main->perform (Action::deleteSelection);
        check (seq.getNumNotes() == before, "Delete removes the selected note");

        // Pencil
        // 노트의 길이 손잡이: 고른 노트의 끝을 잡고 당긴다 (노트 밖으로 나온 부분을 잡아도). 리전 끝도 눈금자에서 당긴다
        {
            using E = trimhandle::End;
            auto* region = session.selectedClip();
            auto& seq = region->getSequence();
            const auto notesBefore = seq.getNumNotes();
            session.undoManager().beginNewTransaction ("test notes");
            auto* a = seq.addNote (75, te::BeatPosition::fromBeats (8.0), te::BeatDuration::fromBeats (1.0), 100, 0, &session.undoManager());
            auto* b = seq.addNote (75, te::BeatPosition::fromBeats (9.0), te::BeatDuration::fromBeats (0.25), 100, 0, &session.undoManager());
            const auto lengthOfNote = [] (te::MidiNote* n) { return n->getLengthBeats().inBeats(); };
            tap (roll.pointer(), roll.pointFor (8.5, 75), K::touch);
            const auto end = roll.noteHandle (*a, E::end), start = roll.noteHandle (*a, E::start);
            check (roll.selectedNotes().count (a) == 1 && end.getWidth() >= 7.0f && start.getWidth() >= 7.0f && end.getHeight() >= 10.0f,
                   "a selected note shows a handle at each end (" + end.toString() + ")");
            snapshot ("05b-note-handles");
            {
                const auto size = [] (float w, float h) { return trimhandle::sizeFor ({ 0.0f, 0.0f, w, h }, 22.0f, 40.0f); };
                check (size (20.0f, 7.0f).x < size (72.0f, 20.0f).x && size (72.0f, 20.0f).x < size (300.0f, 40.0f).x && size (72.0f, 7.0f).y < size (72.0f, 40.0f).y
                           && trimhandle::grip ({ 0.0f, 0.0f, 7.0f, 10.0f }, 16.0f, 14.0f).getWidth() >= 16.0f,
                       "handles grow and shrink with what they belong to, but stay as easy to grab");
            }

            // 손잡이가 옆 노트 위로 나와 있다: 톡 하면 옆 노트를 고르고, 당기면 이 노트가 길어진다
            const auto grip = juce::Point<float> (roll.pointFor (9.0, 75).x + 5.0f, end.getCentreY());
            tap (roll.pointer(), grip, K::touch);
            check (roll.selectedNotes().count (b) == 1 && roll.selectedNotes().size() == 1 && std::abs (lengthOfNote (a) - 1.0) < 1.0e-6,
                   "tapping a handle that covers the next note picks that note");
            tap (roll.pointer(), roll.pointFor (8.5, 75), K::touch);
            roll.pointer().down (0, ev (grip, K::touch));
            const auto step = (float) roll.pixelsPerBeat();
            for (int i = 1; i <= 8; ++i)
                roll.pointer().drag (0, ev (grip.translated (step * (float) i / 8.0f, 0.0f), K::touch));
            snapshot ("05c-note-pulling");
            roll.pointer().up (0, ev (grip.translated (step, 0.0f), K::touch));
            check (std::abs (lengthOfNote (a) - 2.0) < 0.01 && std::abs (lengthOfNote (b) - 0.25) < 1.0e-6,
                   "pulling the handle makes the selected note longer (" + juce::String (lengthOfNote (a), 2) + ")");
            const auto front = roll.noteHandle (*a, E::start).getCentre();
            dragPath (roll.pointer(), front, front.translated (-step, 0.0f), K::touch);
            check (std::abs (a->getStartBeat().inBeats() - 7.0) < 0.01 && std::abs (a->getEndBeat().inBeats() - 10.0) < 0.01, "the front handle pulls the start");

            const auto back = roll.noteHandle (*a, E::end).getCentre();
            dragPath (roll.pointer(), back, back.translated (step * -2.75f, 0.0f), K::touch);
            check (std::abs (lengthOfNote (a) - 0.25) < 0.01, "and the end handle makes it short again (" + juce::String (lengthOfNote (a), 2) + ")");

            // 되돌리면 노트 자체가 없어진다: 고른 목록에 남은 노트에 손잡이를 그리려다 죽지 않는다
            for (int i = 0; i < 12 && seq.getNumNotes() > notesBefore; ++i)
                session.undoManager().undo();
            snapshot ("05d-after-undo");
            check (seq.getNumNotes() == notesBefore, "undoing the notes away leaves no handles behind");

            // 많이 고르면 손잡이는 마지막에 만진 것 하나에만 (노트를 다 가리지 않게)
            focusEditor();
            main->perform (Action::selectAll);
            const auto highest = (int) roll.topPitch() - 1;
            auto lowest = highest;
            while (lowest > 0 && roll.pointFor (0.0, lowest - 1).y < (float) roll.getHeight())
                --lowest;
            roll.showPitchRange (36, 60); // 데모의 베이스가 보이는 자리로
            int shown = 0;
            for (auto* n : seq.getNotes())
                shown += roll.noteHandle (*n, E::end).isEmpty() ? 0 : 1;
            check (roll.selectedNotes().size() == (size_t) seq.getNumNotes() && shown > 0, "select-all works with handles around");
            roll.showPitchRange (lowest, highest);

            const auto length = session.clipLengthBeats (*region);
            roll.panZoomFromLane ({ 400.0f, 0.0f }, (float) (-(length - 12.0) * roll.pixelsPerBeat()), 1.0f);
            const auto clipEnd = roll.clipEndHandle();
            check (! clipEnd.isEmpty(), "the region's end can be grabbed in the ruler (" + clipEnd.toString() + ")");
            if (! clipEnd.isEmpty())
            {
                const auto to = clipEnd.getCentre().translated (2.0f * (float) roll.pixelsPerBeat(), 0.0f);
                roll.pointer().down (0, ev (clipEnd.getCentre(), K::touch));
                for (int i = 1; i <= 8; ++i)
                    roll.pointer().drag (0, ev (clipEnd.getCentre() + (to - clipEnd.getCentre()) * ((float) i / 8.0f), K::touch));
                snapshot ("05e-region-end-pulling");
                roll.pointer().up (0, ev (to, K::touch));
                check (std::abs (session.clipLengthBeats (*region) - length - 2.0) < 0.01,
                       "pulling the region's end in the piano roll makes the region longer (" + juce::String (session.clipLengthBeats (*region), 2) + ")");
                session.undoManager().undo();
            }
            roll.panZoomFromLane ({ 400.0f, 0.0f }, 100000.0f, 1.0f);
            tap (roll.pointer(), roll.pointFor (0.3, 90), K::touch); // 고른 것 풀기
        }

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
        ui::dismissAllMenus(); // 길게 누른 노트의 세부 창
        pump (300);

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
        const auto wasPlaying = session.isPlaying();
        main->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        pump (300);
        check (session.isPlaying(), "space starts playback" + juce::String (wasPlaying ? " (was playing)" : ""));
        main->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        check (! session.isPlaying(), "space stops playback");

        main->keyPressed (juce::KeyPress ('x'));
        check (main->currentPanel() == MainComponent::Panel::mixer, "X opens the mixer");
        // 믹서 스트립의 센드: 스트립이 충분히 높으면 팬 아래에 리버브·딜레이 센드가 보이고, 움직이면 그 트랙의 센드가 바뀐다
        {
            auto* track = session.tracks()[0];
            ChannelStrip tall (session, track);
            tall.setSize (100, 420);
            check (tall.hasSends() && tall.sendSlider (0).isVisible() && tall.sendSlider (1).isVisible() && tall.sendSlider (0).getHeight() >= 20,
                   "a tall mixer strip shows reverb and delay sends");
            tall.sendSlider (1).setValue (40.0, juce::sendNotificationSync);
            pump (100);
            check (std::abs (session.busSend (*track, Session::Bus::delay) - 0.4f) < 0.01f, "moving the send changes that track's delay send");
            tall.setSize (100, 250);
            check (! tall.sendSlider (0).isVisible(), "a short strip hides them (the inspector has them too)");
            session.setBusSend (*track, Session::Bus::delay, 0.0f, true);
        }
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
        {
            // 즐겨찾기: 별을 톡 → 맨 위 '즐겨찾기' 칸에 한 번 더, 다시 톡 → 빠진다
            settings::setFavorite ("type:reverb", false);
            browser.toggleFavorite ("type:reverb");
            pump (60);
            check (browser.numRows() > 1 && browser.row (0).header && browser.row (0).title == juce::String::fromUTF8 ("즐겨찾기")
                       && browser.row (1).title == "Reverb" && browser.row (1).apply != nullptr,
                   "a starred effect shows at the top under Favourites");
            browser.toggleFavorite ("type:reverb");
            pump (60);
            check (browser.numRows() > 0 && browser.row (0).title != juce::String::fromUTF8 ("즐겨찾기"), "unstarring removes it from Favourites");
        }

        pump (300);
        auto& plugins = main->pluginsArea();
        check (main->currentPanel() == MainComponent::Panel::plugins && plugins.numTiles() == 2,
               "adding an effect opens the Plug-ins area with instrument + effect tiles (" + juce::String (plugins.numTiles()) + ")");
        snapshot ("03-desktop-plugins-browser");

        session.addEffect (*tracks[1], "airwindows_purestdrive");
        pump (400);
        check (plugins.numTiles() == 3, "Airwindows effect appears as a new tile");

        // 프로그램이 없는 이펙트도 프리셋 버튼이 있고, 누르면 저장·가져오기·내보내기 메뉴가 뜬다
        if (auto* fxTile = plugins.tile (2))
        {
            check (fxTile->programButton().isVisible() && fxTile->programButton().getButtonText() == juce::String::fromUTF8 ("프리셋"),
                   "an effect tile has a preset button (" + fxTile->programButton().getButtonText() + ")");
            juce::StringArray items;
            if (auto* fx = session.effectsOf (*tracks[1]).getLast())
            {
                auto menu = programMenu (session, *fx, fxTile->programButton(), [] (int) {});
                for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
                    items.add (it.getItem().text);
            }
            check (items.contains (juce::String::fromUTF8 ("현재 소리를 프리셋으로 저장…")) && items.contains (juce::String::fromUTF8 ("파일에서 가져오기…"))
                       && items.contains (juce::String::fromUTF8 ("Pulse 프리셋 (.pdpreset)")),
                   "the preset menu offers save, import and export (" + juce::String (items.size()) + " items)");
            pump (200);
        }
        // 타일 머리의 ⋯ 단추: 바꾸기 · 옮기기 · 빼기가 바로 보인다
        if (auto* first = plugins.tile (1))
        {
            check (first->moreButton().isVisible() && first->moreButton().getWidth() >= 34, "each effect tile shows a ⋯ button");
            first->moreButton().triggerClick();
            pump (100);
            juce::StringArray items;
            {
                const auto menu = lastMenu();
                for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
                    items.add (it.getItem().text);
            }
            check (items.joinIntoString ("|").contains (juce::String::fromUTF8 ("바꾸기")) && items.contains (juce::String::fromUTF8 ("빼기"))
                       && items.contains (juce::String::fromUTF8 ("왼쪽으로 옮기기")),
                   "the ⋯ menu offers replace, move and remove");
            juce::PopupMenu::dismissAllActiveMenus();
            pump (100);
        }
        // 이펙트 바꾸기: 첫 이펙트(Reverb) 타일 → 바꾸기 → Delay → 같은 자리(첫째)에 Delay, 개수 그대로, 되돌리기 한 번
        if (auto* first = plugins.tile (1); first != nullptr && first->onReplace)
        {
            const auto before = session.effectsOf (*tracks[1]).size();
            first->onReplace (first->pluginId());
            pump (120);
            check (pickFromMenu ("Delay"), "the replace menu lists effects (Delay)");
            pump (300);
            auto fx = session.effectsOf (*tracks[1]);
            check (fx.size() == before && fx[0]->getPluginType() == "delay",
                   "replacing an effect puts the new one in the same slot (" + (fx.isEmpty() ? juce::String() : fx[0]->getPluginType()) + ")");
            main->perform (Action::undo);
            pump (300);
            fx = session.effectsOf (*tracks[1]);
            check (fx.size() == before && fx[0]->getPluginType() == "reverb", "one undo brings the old effect back");
        }
        auto* drive = session.effectsOf (*tracks[1]).getLast();
        session.movePlugin (*drive, -1);
        check (session.effectsOf (*tracks[1]).getFirst() == drive, "effects can be reordered");
        session.setPluginEnabled (*drive, false);
        check (! drive->isEnabled(), "effects can be bypassed");

        if (auto* t = plugins.tile (0))
        {
            plugins.openEditor (tracks[1]->itemID, t->pluginId(), false);
            pump (200);
            auto* d = plugins.detail();
            check (d != nullptr && d->parameterView() != nullptr && d->parameterView()->numRows() > 3 && visibleIn (*d)
                       && visibleIn (main->arrange()),
                   "parameter view opens inside the plug-ins area (tracks stay visible)");
            check (main->overlay() == nullptr, "no window covers the screen for a plug-in"
                       + (main->overlay() != nullptr ? " (" + main->overlay()->getName() + " " + (dynamic_cast<ui::Sheet*> (main->overlay()) != nullptr ? static_cast<ui::Sheet*> (main->overlay())->title() : juce::String()) + ")" : juce::String()));
            snapshot ("04-desktop-plugin-editor");
            check (main->backPressed() && plugins.detail() == nullptr, "back returns to the plug-in tiles");
        }

        // 4OSC: 자체 화면이 없는 내장 신스 → Pulse 가 그린 신스 화면 (오실레이터 · 필터 · 엔벨로프 · LFO · 이펙트)
        if (auto* fourOsc = dynamic_cast<te::FourOscPlugin*> (session.instrumentOf (*tracks[1])))
        {
            auto* tile = plugins.tile (0);
            check (tile != nullptr && tile->nativeButton().isVisible(), "the 4OSC tile has a button for its screen");
            plugins.openEditor (tracks[1]->itemID, fourOsc->itemID, true);
            pump (500);
            auto* d = plugins.detail();
            auto* screen = d != nullptr ? d->fourOscScreen() : nullptr;
            check (screen != nullptr && d->isOwnScreen() && d->view() == PluginDetailView::View::native, "4OSC opens Pulse's synth screen");
            check (main->isMaximized(), "the synth screen opens big (like other plug-in screens)");
            if (screen != nullptr)
            {
                check (screen->numSections() == 16, "the screen has 4 oscillators, filter, 2 envelopes, 2 LFOs, 2 mod envelopes, play and 4 effects ("
                                                        + juce::String (screen->numSections()) + ")");
                // 보이는 칸은 화면 안에, 서로 안 겹치고, 노브는 손가락 크기
                const auto layoutOk = [&] (const juce::String& where)
                {
                    juce::Array<juce::Rectangle<int>> boxes;
                    int smallest = 1000;
                    bool inside = true, overlap = false, graphs = true;
                    for (int i = 0; i < screen->numSections(); ++i)
                    {
                        auto& sec = screen->section (i);
                        if (! sec.isVisible())
                            continue;
                        const auto b = sec.getBoundsInParent();
                        for (auto& o : boxes)
                            overlap = overlap || o.intersects (b);
                        boxes.add (b);
                        inside = inside && sec.getParentComponent()->getLocalBounds().contains (b);
                        for (int c = 0; c < sec.numCells(); ++c)
                        {
                            const auto cb = sec.cell (c).getBounds();
                            smallest = juce::jmin (smallest, juce::jmin (cb.getWidth(), cb.getHeight()));
                            inside = inside && sec.getLocalBounds().contains (cb);
                        }
                        for (int k = 0; k < sec.numKnobs(); ++k)
                            smallest = juce::jmin (smallest, juce::jmin (sec.knob (k).slider().getWidth(), sec.knob (k).slider().getHeight()) + 0);
                        if (auto* gr = sec.graph(); gr != nullptr && gr->isVisible())
                            graphs = graphs && gr->getHeight() >= parts::Section::graphMin && sec.getLocalBounds().contains (gr->getBounds());
                    }
                    check (! boxes.isEmpty() && inside && ! overlap && graphs, where + ": sections sit inside the screen without overlapping ("
                                                                                 + juce::String (boxes.size()) + " shown, " + juce::String (screen->rowsUsed()) + " rows"
                                                                                 + (inside ? "" : ", outside") + (overlap ? ", overlap" : "") + (graphs ? "" : ", small graph") + ")");
                    check (smallest >= 40, where + ": knobs stay finger-sized (smallest " + juce::String (smallest) + " px)");
                };
                layoutOk ("desktop");
                snapshot ("04i-desktop-4osc-screen");

                // 오실레이터 2 를 톱니로 켜기 (파형 단추를 톡)
                auto* osc2 = screen->findSection ("OSC 2");
                auto& picker = screen->oscWavePicker (1);
                screen->showPage (0);
                pump (60);
                const auto sawAt = picker.optionBounds (2).getCentre();
                picker.mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), sawAt.toFloat(), {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                  &picker, &picker, juce::Time::getCurrentTime(), sawAt.toFloat(), juce::Time::getCurrentTime(), 1, false));
                pump (60);
                check (fourOsc->oscParams[1]->waveShapeValue.get() == 3 && osc2 != nullptr && osc2->isOn(), "tapping the saw button turns oscillator 2 on as a saw");
                main->perform (Action::undo);
                pump (300);
                check (fourOsc->oscParams[1]->waveShapeValue.get() != 3, "undo takes the wave change back");

                // 필터: LP 를 고르면 켜지고, 밝기 노브가 필터 값을 바꾼다
                auto* filter = screen->findSection (juce::String::fromUTF8 ("필터"));
                screen->showPage (1);
                pump (60);
                screen->filterTypeControl().setSelected (1, juce::sendNotification);
                pump (60);
                check (fourOsc->filterTypeValue.get() == 1 && filter != nullptr && filter->isOn(), "choosing LP turns the filter on");
                if (filter != nullptr)
                {
                    const auto before = fourOsc->filterFreq->getCurrentValue();
                    filter->knob (0).slider().setValue (0.35, juce::sendNotificationSync);
                    check (std::abs (fourOsc->filterFreq->getCurrentValue() - before) > 0.5f && filter->knob (0).valueText().contains ("Hz"),
                           "the brightness knob moves the filter and shows Hz (" + filter->knob (0).valueText() + ")");
                    check (filter->graph() != nullptr && filter->graph()->isVisible(), "the filter curve is drawn");
                }
                layoutOk ("filter page");
                snapshot ("04i2-desktop-4osc-filter");

                // LFO 1 → 밝기: 보낼 곳과 양이 4OSC 모듈레이션에 들어간다
                screen->showPage (2);
                pump (60);
                screen->setLfoTarget (0, fourOsc->filterFreq.get(), 0.4f);
                pump (100);
                check (screen->lfoTarget (0) == fourOsc->filterFreq.get()
                           && std::abs (fourOsc->getModulationDepth (te::FourOscPlugin::lfo1, fourOsc->filterFreq) - 0.4f) < 1.0e-3
                           && screen->lfoTargetButton (0).getButtonText().contains (juce::String::fromUTF8 ("밝기")),
                       "LFO 1 can be sent to the filter (" + screen->lfoTargetButton (0).getButtonText() + ")");
                screen->lfoAmountKnob (0).slider().setValue (-0.25, juce::sendNotificationSync);
                check (std::abs (fourOsc->getModulationDepth (te::FourOscPlugin::lfo1, fourOsc->filterFreq) + 0.25f) < 1.0e-3, "the amount knob changes how much");
                // 한 LFO 를 여러 곳에: 펄스 폭도 더하면 두 곳에 같은 양
                screen->toggleLfoTarget (0, fourOsc->oscParams[0]->pulseWidth.get());
                check (screen->lfoTargets (0).size() == 2 && screen->lfoTargetButton (0).getButtonText().contains (juce::String::fromUTF8 ("외 1"))
                           && std::abs (fourOsc->getModulationDepth (te::FourOscPlugin::lfo1, fourOsc->oscParams[0]->pulseWidth) + 0.25f) < 1.0e-3,
                       "an LFO can go to two places at once (" + screen->lfoTargetButton (0).getButtonText() + ")");
                // 모드 엔벨로프 1 → 음높이 (내려 찍는 킥 · 베이스)
                screen->setLfoTarget (2, fourOsc->oscParams[0]->tune.get(), 0.6f);
                check (std::abs (fourOsc->getModulationDepth (te::FourOscPlugin::env1, fourOsc->oscParams[0]->tune) - 0.6f) < 1.0e-3
                           && screen->findSection (juce::String::fromUTF8 ("모드 엔벨로프 1")) != nullptr,
                       "mod envelope 1 can bend the pitch of oscillator 1");
                screen->setLfoTarget (2, nullptr, 0.0f);
                layoutOk ("LFO page");
                snapshot ("04i3-desktop-4osc-lfo");
                screen->setLfoTarget (0, nullptr, 0.0f);
                check (screen->lfoTarget (0) == nullptr, "and the LFO can be sent nowhere again");

                // 이펙트: 리버브 켜기
                screen->showPage (3);
                pump (60);
                if (auto* reverb = screen->findSection (juce::String::fromUTF8 ("리버브")); reverb != nullptr && reverb->power() != nullptr)
                {
                    const auto was = fourOsc->reverbOnValue.get();
                    reverb->power()->triggerClick();
                    pump (80);
                    check (fourOsc->reverbOnValue.get() != was, "the reverb power button switches 4OSC's reverb");
                    reverb->power()->triggerClick();
                    pump (80);
                }
                layoutOk ("effects page");
                snapshot ("04i4-desktop-4osc-effects");

                // 탭 · 폰 크기에서도 칸이 들어간다 (넘치면 쪽으로 나눈다)
                const auto oldBounds = main->getBounds();
                for (auto [w, h, name] : { std::tuple<int, int, const char*> { 1024, 640, "y700" }, { 1105, 692, "tb322" }, { 900, 400, "phone-landscape" } })
                {
                    main->setSize (w, h);
                    pump (300);
                    screen->showPage (0);
                    pump (100);
                    layoutOk (name);
                    if (w > 1100)
                    {
                        // 실기기 탭(TB322, 1105×692)에서는 오실레이터 넷이 옆으로 밀지 않고 다 보인다
                        auto* viewed = screen->viewport().getViewedComponent();
                        check (viewed != nullptr && viewed->getWidth() <= screen->viewport().getWidth(),
                               juce::String (name) + ": all four oscillators fit without scrolling sideways");
                    }
                    snapshot (juce::String ("04i5-4osc-") + name);
                }
                main->setBounds (oldBounds);
                pump (200);
            }
            check (main->backPressed() && plugins.detail() == nullptr, "back closes the synth screen");
            if (main->isMaximized())
                main->toggleMaximized();
            pump (200);
        }

        // 내장 오픈소스 신스 (Dexed, 공개판에만): 브라우저에서 트랙 추가 → 타일의 프로그램·자체 화면
        if (edition::gplParts)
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
                pump (400);
                auto* d = plugins.detail();
                auto* holder = d != nullptr ? d->nativeHolder() : nullptr;
                const auto shown = holder != nullptr ? holder->getLocalArea (&holder->editor(), holder->editor().getLocalBounds()) : juce::Rectangle<int>();
                check (holder != nullptr && holder->getLocalBounds().expanded (1).contains (shown) && main->overlay() == nullptr,
                       "Dexed's own screen opens inside the plug-ins area and fits it (x" + juce::String (holder != nullptr ? holder->scale() : 0.0f, 2) + ")");
                check (main->isMaximized() && main->arrange().getHeight() < 40, "a plug-in's own screen opens full size over the tracks");
                check (d != nullptr && d->programButton().getButtonText().startsWith ("01"), "the embedded view shows the preset");
                snapshot ("04c-desktop-dexed-screen");

                if (d != nullptr)
                {
                    // 작게 (트랙이 다시 보인다) → 다시 크게
                    d->maximizeButton().onClick();
                    pump (400);
                    check (! main->isMaximized() && visibleIn (main->arrange()) && main->arrange().getHeight() > 60,
                           "the size button shrinks it so the tracks show again");
                    const auto before = plugins.detail()->nativeHolder()->scale();
                    plugins.detail()->maximizeButton().onClick();
                    pump (400);
                    check (main->isMaximized() && plugins.detail()->nativeHolder()->scale() > before + 0.05f,
                           "maximize makes the plug-in screen bigger (x" + juce::String (plugins.detail()->nativeHolder()->scale(), 2) + ")");
                    snapshot ("04c2-desktop-dexed-maximized");

                    // 소리 잡기 줄: 크게 본 악기 화면 아래에서 루프 재생 + 건반
                    if (auto* au = plugins.detail()->auditionBar(); check (au != nullptr && au->isVisible() && au->getHeight() >= 80,
                                                                          "instrument screen has the loop-and-keys bar"))
                    {
                        {
                            const auto shown = au->firstShownKeyForTest();
                            au->shiftOctaveForTest (1);
                            check (au->firstShownKeyForTest() == shown + 12, "the octave button moves the keys that are shown (" + juce::String (shown) + " -> " + juce::String (au->firstShownKeyForTest()) + ")");
                            au->shiftOctaveForTest (-1);
                            check (au->firstShownKeyForTest() == shown && shown >= 36, "and back again, starting around C2 (" + juce::String (shown) + ")");
                        }
                        if (session.isPlaying())
                            session.togglePlay();
                        au->loopPlayButton().triggerClick();
                        pump (100);
                        check (session.isPlaying() && session.loopEnabled(), "loop play starts the loop from the instrument screen");
                        au->loopPlayButton().triggerClick();
                        pump (50);
                        check (! session.isPlaying(), "loop play stops again");
                        au->setFolded (true);
                        pump (30);
                        check (au->getHeight() <= ui::FoldStrip::thickness + 1 && plugins.detail()->nativeHolder()->getHeight() > 100,
                               "the bar folds and the plug-in screen gets the space");
                        au->setFolded (false);
                    }
                    plugins.detail()->maximizeButton().onClick();
                    pump (200);
                    check (! main->isMaximized(), "maximize toggles back");
                }

                check (main->backPressed() && plugins.detail() == nullptr, "back closes Dexed's screen");
                tile = plugins.tile (0);
                tile->nativeButton().onClick();
                pump (100);
                check (plugins.detail() != nullptr && plugins.detail()->nativeHolder() != nullptr, "Dexed's screen opens again");
                {
                    // 폰 크기에서 키워 보기
                    const auto was = main->getBounds();
                    main->setSize (800, 360);
                    main->showPanel (MainComponent::Panel::plugins);
                    pump (400);
                    uiTestPluginZoom (*main, check, snapshot, pump, "Dexed", "04i-phone-dexed");
                    main->setBounds (was);
                    pump (400);
                }
                // 보기 칸: 간단히 | 화면 | 파라미터 (Dexed는 악기라 셋 다)
                auto* seg = plugins.detail()->viewControl();
                check (seg != nullptr && seg->numOptions() == 3 && seg->selected() == 1, "instrument view switch has quick, screen and parameters");
                if (seg != nullptr)
                {
                    seg->setSelected (2, juce::sendNotification);
                    pump (200);
                    check (plugins.detail() != nullptr && plugins.detail()->parameterView() != nullptr, "switch to the parameter list");
                    plugins.detail()->viewControl()->setSelected (0, juce::sendNotification);
                    pump (200);
                    auto* quick = plugins.detail() != nullptr ? plugins.detail()->quickView() : nullptr;
                    check (quick != nullptr && quick->numKnobs() == 8 && quick->knob (0)->label() == juce::String::fromUTF8 ("밝기"),
                           "quick view shows 8 smart knobs with Korean names");
                    if (quick != nullptr)
                    {
                        auto* inst = session.instrumentOf (*dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), plugins.detail()->trackId())));
                        const auto before = inst != nullptr ? session.currentProgram (*inst) : -1;
                        quick->presetList().selectRow (3);
                        quick->presetList().getListBoxModel()->listBoxItemClicked (3, juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0, 0, 0, 0, 0,
                                                                                               quick, quick, juce::Time(), {}, juce::Time(), 1, false));
                        check (inst != nullptr && session.currentProgram (*inst) == 3 && before != 3, "tapping a preset in the quick view loads it");
                        const auto v = quick->knob (0)->slider().getValue();
                        quick->knob (0)->slider().setValue (v > 0.5 ? 0.2 : 0.8, juce::sendNotificationSync);
                        check (std::abs (quick->knob (0)->slider().getValue() - v) > 0.1, "quick knob changes the parameter");
                        snapshot ("04h-desktop-dexed-quick");
                    }
                    plugins.detail()->viewControl()->setSelected (1, juce::sendNotification);
                    pump (200);
                    check (plugins.detail() != nullptr && plugins.detail()->nativeHolder() != nullptr, "and back to Dexed's own screen");
                }
                plugins.closeDetail();
            }
        }

        // OB-Xf: 트랙 추가 → 패치 이름 → 자체 화면
        if (edition::gplParts)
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
                check (plugins.detail() != nullptr && plugins.detail()->nativeHolder() != nullptr, "OB-Xf's own screen opens in the plug-ins area");
                snapshot ("04e-desktop-obxf-screen");
                {
                    const auto was = main->getBounds();
                    main->setSize (800, 360);
                    pump (400);
                    uiTestPluginZoom (*main, check, snapshot, pump, "OB-Xf", "04i-phone-obxf");
                    main->setBounds (was);
                    pump (400);
                }
                plugins.closeDetail();
            }
            if (t != nullptr)
                session.deleteTrack (*t);
            pump (200);
        }

        // Vial: 트랙 추가 → 프리셋 이름 → 자체 화면 (OpenGL로 그려서, 리눅스에서는 X 화면 캡처도 남긴다)
        if (edition::gplParts)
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
                const auto gpuTest = juce::SystemStats::getEnvironmentVariable ("POCKETDAW_GPU_UI", {}) == "1";
                const auto grabScreen = [&] (const juce::String& name)
                {
                   #if JUCE_LINUX
                    if (juce::File ("/usr/bin/import").existsAsFile())
                    {
                        juce::ChildProcess grab;
                        if (grab.start (juce::StringArray { "/usr/bin/import", "-window", "root", outDir.getChildFile (name + ".png").getFullPathName() }))
                            grab.waitForProcessToFinish (20000);
                    }
                   #endif
                };
               #if JUCE_LINUX
                // OpenGL 화면은 실제 창에서만 그려지므로 잠깐 화면에 올린다
                main->setTopLeftPosition (0, 0);
                main->addToDesktop (0);
                pump (600);
                if (gpuTest)
                {
                    check (main->isRenderingWithGpu(), "GPU drawing is on while no OpenGL plug-in screen is shown");
                    grabScreen ("04g-gpu-app-before-vial-x11");
                }
               #endif
                tile->nativeButton().onClick();
                pump (1500);
                if (gpuTest)
                    check (! main->isRenderingWithGpu(), "GPU drawing is dropped while Vial's OpenGL screen is shown");
                auto* d = plugins.detail();
                check (d != nullptr && d->nativeHolder() != nullptr && visibleIn (main->arrange()),
                       "Vial's own screen opens in the plug-ins area under the tracks");
                check (d != nullptr && plugins.showsOpenGLEditor(), "Vial is detected as an OpenGL screen (app drops GPU drawing meanwhile)");
                check (d != nullptr && d->programButton().getButtonText() == "Pluck", "embedded Vial shows its preset");
               #if JUCE_LINUX
                // Vial 노브를 끌면 값이 바뀌는지: 실제 창의 입력 경로(피어 → 크기 변환 → Vial)를 그대로 탄다
                if (auto* holder = d != nullptr ? d->nativeHolder() : nullptr)
                {
                    juce::Slider* knob = nullptr;
                    std::function<void (juce::Component&)> find = [&] (juce::Component& c)
                    {
                        for (auto* child : c.getChildren())
                        {
                            if (knob != nullptr)
                                return;
                            if (auto* sl = dynamic_cast<juce::Slider*> (child); sl != nullptr && sl->isShowing()
                                && sl->getWidth() > 10 && sl->getHeight() > 10 && sl->isRotary() && sl->getName() == "osc_1_level")
                                knob = sl;
                            else
                                find (*child);
                        }
                    };
                    find (holder->editor());
                    auto* peer = main->getPeer();
                    check (knob != nullptr && peer != nullptr, "found a Vial knob to touch");
                    if (knob != nullptr && peer != nullptr)
                    {
                        const auto before = knob->getValue();
                        const auto centre = peer->globalToLocal (knob->getScreenBounds().getCentre().toFloat());
                        const auto send = [&] (juce::Point<float> p, bool down)
                        {
                            // 리눅스에는 터치 입력 소스가 없어서 마우스로 같은 입력 경로(피어 → 변환 → Vial)를 확인한다
                            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p,
                                                    down ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys(), 1.0f,
                                                    juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, 0);
                            pump (30);
                        };
                        send (centre, true);
                        // 아래로 끌어 값 내리기 (최소면 위로)
                        const auto dir = before > knob->getMinimum() + 1.0e-3 ? 12.0f : -12.0f;
                        for (int i = 1; i <= 8; ++i)
                            send (centre.translated (0.0f, dir * (float) i), true);
                        send (centre.translated (0.0f, dir * 8.0f), false);
                        check (std::abs (knob->getValue() - before) > 1.0e-6,
                               "dragging a Vial knob through the window input path changes it (" + knob->getName() + " " + juce::String (before) + " -> "
                                   + juce::String (knob->getValue()) + ")");

                        // #64: Vial은 하위 부품을 실제 화소 단위로 배치하고 그 화소로 그린다. 화면 배율이 1이 아니면
                        // (안드로이드는 늘 2~3배, 여기서는 칸을 줄여 0.6배) JUCE가 보는 위치와 그려진 위치가 어긋난다.
                        // 그려진 노브 자리를 눌러 그 노브가 움직여야 한다.
                        auto* gl = touchdiag::glComponentIn (holder->editor());
                        check (gl != nullptr, "found Vial's OpenGL interface");
                        if (gl != nullptr)
                        {
                            const auto oldBounds = holder->getBounds();
                            holder->setBounds (oldBounds.withSize (210, 123)); // 최소 350×205보다 작게 → 0.6배로 줄여 보임
                            holder->fitNow();
                            pump (1500); // 배율이 바뀐 것을 Vial이 알아채고 다시 배치할 때까지
                            const auto drawnCentre = [&]
                            {
                                // Vial이 그리는 자리: GL 부품까지 위치를 더한 화소 좌표 ÷ 화소 배율
                                juce::Point<int> p;
                                for (auto* c = (juce::Component*) knob; c != nullptr && c != gl; c = c->getParentComponent())
                                    p += c->getPosition();
                                const auto scale = touchdiag::pixelScaleLikeVial (*gl);
                                const auto local = (p.toFloat() + knob->getLocalBounds().getCentre().toFloat()) / scale;
                                return gl->localPointToGlobal (local);
                            }();
                            const auto before2 = knob->getValue();
                            const auto at = peer->globalToLocal (drawnCentre);
                            touchdiag::Logger log (*holder, holder->editor(), true); // 안드로이드에서 쓰는 진단 줄을 여기서도 만들어 본다
                            const auto dir2 = before2 > knob->getMinimum() + 1.0e-3 ? 10.0f : -10.0f;
                            send (at, true);
                            for (int i = 1; i <= 8; ++i)
                                send (at.translated (0.0f, dir2 * (float) i), true);
                            send (at.translated (0.0f, dir2 * 8.0f), false);
                            check (std::abs (knob->getValue() - before2) > 1.0e-6,
                                   "touching where a Vial knob is drawn moves that knob at 0.6x (scale "
                                       + juce::String (touchdiag::pixelScaleLikeVial (*gl), 2) + ", " + juce::String (before2) + " -> " + juce::String (knob->getValue()) + ")");
                            check (log.lineCount() >= 3 && log.lastLine().startsWith ("up mouse#0") && log.lastLine().contains (" | hit=")
                                       && log.lastLine().contains (" | drawn@") && log.lastLine().contains ("vialScale="),
                                   "touch diagnostics write one line per event with hit and drawn parts (" + log.lastLine().substring (0, 160) + ")");
                            {
                                // 그려진 노브 가운데에서: JUCE가 고르는 부품 = Vial이 그 자리에 그린 부품 (또는 그것을 품은 부품,
                                // 클릭을 받지 않는 장식은 JUCE가 건너뛰므로)
                                auto& ed = holder->editor();
                                auto* hit = ed.getComponentAt (ed.getLocalPoint (nullptr, drawnCentre).roundToInt());
                                const auto px = (gl->getLocalPoint (nullptr, drawnCentre) * touchdiag::pixelScaleLikeVial (*gl)).roundToInt();
                                auto* drawn = touchdiag::drawnComponentAt (*gl, px);
                                check (hit != nullptr && drawn != nullptr && (hit == drawn || hit->isParentOf (drawn)),
                                       "the part JUCE hits is the part Vial draws there (hit " + touchdiag::describe (hit).upToFirstOccurrenceOf (" b=", false, false)
                                           + ", drawn " + touchdiag::describe (drawn).upToFirstOccurrenceOf (" b=", false, false) + ")");
                            }
                            holder->setBounds (oldBounds);
                            holder->fitNow();
                            pump (300);
                        }
                    }
                }
               #endif
                if (d != nullptr)
                {
                   #if JUCE_LINUX
                    check (main->isMaximized(), "VitaRM's own screen opens maximized");
                    grabScreen ("04f0-desktop-vial-maximized-x11");
                   #endif
                    d->maximizeButton().onClick();
                    pump (800);
                }
                snapshot ("04f-desktop-vial-screen");
               #if JUCE_LINUX
                if (juce::File ("/usr/bin/import").existsAsFile())
                {
                    juce::ChildProcess grab;
                    if (grab.start (juce::StringArray { "/usr/bin/import", "-window", "root",
                                                        outDir.getChildFile ("04f-desktop-vial-screen-x11.png").getFullPathName() }))
                        grab.waitForProcessToFinish (20000);
                }
                // 프로젝트 목록 같은 창이 덮으면 OpenGL 화면을 숨긴다
                main->perform (Action::showProjects);
                pump (100);
                check (plugins.detail() != nullptr && ! plugins.detail()->nativeHolder()->isVisible(), "covering window hides the embedded OpenGL screen");
                main->closeHome();
                pump (100);
                check (plugins.detail() != nullptr && plugins.detail()->nativeHolder()->isVisible(), "and shows it again when closed");
                // 가려졌다 다시 보이면 OpenGL 컨텍스트가 새로 만들어진다 (안드로이드는 화면이 바뀔 때마다).
                // 그때 글자 이미지가 다시 올라가는지 실제 창에서 본다.
                pump (1500);
                grabScreen ("04f2-desktop-vial-after-cover-x11");
                {
                    // 가려지기 전과 뒤에 Vial 화면의 새까만 화소 비율이 같아야 한다 (글자 텍스처가 사라지면 검은 상자가 생긴다)
                    const auto area = plugins.detail()->nativeHolder()->getScreenBounds();
                    const auto blackShare = [&] (const juce::String& name)
                    {
                        const auto img = juce::ImageFileFormat::loadFrom (outDir.getChildFile (name + ".png"));
                        if (! img.isValid())
                            return -1.0;
                        int black = 0, total = 0;
                        for (int y = area.getY(); y < area.getBottom(); y += 3)
                            for (int x = area.getX(); x < area.getRight(); x += 3, ++total)
                                black += img.getPixelAt (x, y).getBrightness() < 0.02f ? 1 : 0;
                        return total > 0 ? (double) black / total : -1.0;
                    };
                    const auto before = blackShare ("04f-desktop-vial-screen-x11");
                    const auto after = blackShare ("04f2-desktop-vial-after-cover-x11");
                    if (before >= 0.0 && after >= 0.0)
                        check (after <= before + 0.02, "Vial text survives its OpenGL context being recreated (black "
                                                           + juce::String (before * 100.0, 1) + "% -> " + juce::String (after * 100.0, 1) + "%)");
                }
                // 옆 브라우저를 열면 Vial 화면이 옆으로 밀린다: 밀린 자리에 그대로 그려지는지 (기기에서 오른쪽이 잘렸다)
                main->showSide (MainComponent::Side::browser);
                pump (1500);
                grabScreen ("04f3-desktop-vial-with-browser-x11");
                main->showSide (MainComponent::Side::none);
                pump (300);
                {
                    // 폰 크기에서 화면 옆의 도구: VitaRM 은 스스로 일부만 그린다
                    const auto was = main->getBounds();
                    if (! main->isMaximized())
                        main->toggleMaximized();
                    main->setSize (800, 360);
                    pump (800);
                    uiTestPluginZoom (*main, check, [&] (const juce::String& name) { pump (700); grabScreen (name); }, pump, "VitaRM", "04i-phone-vitarm");
                    main->setBounds (was);
                    pump (500);
                }
                main->removeFromDesktop();
               #endif
                if (main->isMaximized())
                    main->toggleMaximized();
                plugins.closeDetail();
                pump (600);
                if (gpuTest)
                {
                   #if JUCE_LINUX
                    main->setTopLeftPosition (0, 0);
                    main->addToDesktop (0);
                    pump (600);
                    check (main->isRenderingWithGpu(), "GPU drawing comes back after Vial's screen closes");
                    grabScreen ("04h-gpu-app-after-vial-x11");
                    main->removeFromDesktop();
                   #endif
                }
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
                // 예전 실행이 남긴 다른 런타임의 같은 플러그인은 지우고 시작한다 (기기에 저장된 목록)
                {
                    auto& known = session.engine().getPluginManager().knownPluginList;
                    for (auto& type : known.getTypes())
                        if (type.fileOrIdentifier.startsWith ("bridge:") && ! type.fileOrIdentifier.startsWith ("bridge:native|"))
                            known.removeType (type);
                }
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
                        // 타일 '편집' (이름 톡) 도 Windows 플러그인은 파라미터가 아니라 자기 화면으로 연다 (Serum 처럼)
                        if (tile->onOpenEditor != nullptr)
                        {
                            plugins.closeDetail (false);
                            tile->onOpenEditor (session.instrumentOf (*t)->itemID);
                            pump (200);
                            check (plugins.detail() == nullptr || plugins.detail()->view() == PluginDetailView::View::native,
                                   "tapping a Windows plug-in opens its own screen, not the parameter list");
                        }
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
        check (main->currentPanel() == MainComponent::Panel::keyboard, "P opens Play Panel (keyboard)");
        main->perform (Action::closeAllPanels);
        check (! main->isPanelVisible() && main->currentSide() == MainComponent::Side::none,
               "double-tapping the view bar closes everything but the tracks");
        snapshot ("06-desktop-tracks-only");
        main->keyPressed (juce::KeyPress ('e'));

        main->showProjects();
        pump (50);
        auto* projectsSheet = dynamic_cast<ui::Sheet*> (main->overlay());
        check (projectsSheet != nullptr && projectsSheet->title() == juce::String::fromUTF8 ("프로젝트")
                   && dynamic_cast<ProjectBrowser*> (projectsSheet->content()) != nullptr,
               "project browser opens as a sheet");
        snapshot ("07-desktop-projects");
        if (auto* home = projectsSheet != nullptr ? dynamic_cast<ProjectBrowser*> (projectsSheet->content()) : nullptr)
        {
            check (home->numCards() == session.listProjects().size() && home->numCards() > 0, "project home shows a card per project");
            check (projectsSheet->panelBounds().getWidth() > 640, "project home uses a wide sheet on tablets");
            home->searchBox().setText ("zzz-no-match", true);
            pump (50);
            check (home->numCards() == 0, "search filters project cards");
            home->searchBox().setText ({}, true);
            pump (50);
            home->sortControl().setSelected (1, juce::sendNotification);
            check (home->numCards() == session.listProjects().size(), "sort by name keeps every card");
            home->openExportPage();
            pump (50);
            auto* exportPage = dynamic_cast<ExportPage*> (projectsSheet->content());
            if (check (exportPage != nullptr, "export page opens inside the project sheet"))
            {
                exportPage->formatControl().setSelected (2, juce::sendNotification);
                exportPage->whatControl().setSelected (2, juce::sendNotification);
                const auto o = exportPage->options();
                check (o.format == Session::ExportOptions::Format::ogg && exportPage->stems(), "export page builds the options");
                {
                    auto& loud = exportPage->normaliseControl();
                    const auto was = loud.getToggleState();
                    loud.setToggleState (true, juce::dontSendNotification);
                    check (! loud.isEnabled() && ! exportPage->options().normalise, "track by track keeps the levels between the tracks, so there is no normalising");
                    exportPage->whatControl().setSelected (0, juce::sendNotification);
                    check (loud.isEnabled() && exportPage->options().normalise, "the whole song can still be normalised");
                    exportPage->whatControl().setSelected (2, juce::sendNotification);
                    loud.setToggleState (was, juce::dontSendNotification);
                }
                // 이 곡에 쓰인 악기 고지 (데모 곡의 Dexed 등)
                const auto& used = exportPage->usedInstruments();
                check (! used.empty() && exportPage->noticeButton().isVisible(),
                       "the export page lists the instruments this song uses with their licences (" + juce::String ((int) used.size()) + ")");
                exportPage->noticeButton().triggerClick();
                pump (50);
                auto* noticePage = dynamic_cast<notices::NoticePage*> (projectsSheet->content());
                check (noticePage != nullptr && noticePage->text().contains (used.front().licence), "'고지 보기' opens the notices");
                check (noticePage != nullptr && ! noticePage->text().containsChar ((juce::juce_wchar) 0xc2), "and none of its letters are broken");
                check (notices::songTerms ("CC BY 4.0", "Naked Drums").contains ("Naked Drums (CC BY 4.0)") && ! notices::songTerms ("CC0 1.0", "VCSL").contains ("VCSL"),
                       "a song made with a CC BY recording is told what to write, one with CC0 is not");
                projectsSheet->back();
                pump (50);
                snapshot ("38-export-page");
                projectsSheet->back();
                pump (50);
                check (dynamic_cast<ProjectBrowser*> (projectsSheet->content()) != nullptr, "back returns from the export page to the project home");
            }
        }
        check (main->backPressed(), "back is handled while the project sheet is open");
        pump (50);
        check (main->overlay() == nullptr, "back closes the project sheet");
    }

    //==========================================================================
    // 알림 · 알림창은 글자에 맞는 크기로 (짧은 알림이 화면 가운데 넓은 띠로 뜨지 않게)
    {
        main->setSize (1105, 692); // TB322 가로
        pump (80);
        auto& bar = main->snackbar();
        bar.show (ui::u8 ("Serum 2 준비됐어요"));
        pump (50);
        const auto shortW = bar.getWidth();
        bar.show (ui::u8 ("PDTestSynth 트랙을 지웠어요"), ui::u8 ("되돌리기"), [] {});
        pump (50);
        const auto actionW = bar.getWidth();
        snapshot ("63-snackbar-fits-text");
        bar.show (ui::u8 ("이 소리는 약 128 BPM 이에요. 곡 빠르기를 맞출까요? 아니면 이 소리의 빠르기를 곡에 맞춰 늘이거나 줄일 수 있어요."));
        pump (50);
        const auto longW = bar.getWidth();
        check (shortW < 320 && actionW > shortW && actionW < 480 && longW >= 520,
               "a notice is only as wide as its text (" + juce::String (shortW) + " / " + juce::String (actionW) + " with undo / " + juce::String (longW) + " long)");
        bar.setVisible (false);

        // 그리고 일하는 자리를 비켜 뜬다: 건반 위도, 피아노 롤 한가운데도, 아래 막대 위도 아니다
        using Panel = MainComponent::Panel;
        const auto noticeAt = [&] (int w, int h, Panel panel)
        {
            main->setSize (w, h);
            main->showPanel (Panel::none); // 눕힌 휴대폰에서는 여는 방식에 따라 크기가 다르다: 늘 새로 연다
            pump (300);
            main->showPanel (panel);
            pump (350);
            bar.show (ui::u8 ("PDTestSynth 트랙을 지웠어요"), ui::u8 ("되돌리기"), [] {});
            pump (50);
            const auto where = bar.getBounds();
            check (main->getLocalBounds().contains (where) && where.getY() > main->controlBar().getBounds().getY() + 40, "(the notice is on the screen: " + where.toString() + ")");
            return where;
        };
        const auto rollNotice = noticeAt (780, 360, Panel::editor);
        snapshot ("63b-notice-over-phone-roll");
        check (rollNotice.getBottom() >= 340, "on a phone held sideways a notice sits at the very bottom of the piano roll, not in the middle of its notes (" + rollNotice.toString() + ")");
        const auto keysNotice = noticeAt (780, 360, Panel::keyboard);
        snapshot ("63c-notice-over-phone-keys");
        check (keysNotice.getBottom() <= main->keyboardPanel().getY(), "but never on the keys (" + keysNotice.toString() + ", keys from " + juce::String (main->keyboardPanel().getY()) + ")");
        const auto uprightNotice = noticeAt (412, 880, Panel::none);
        snapshot ("63d-notice-over-phone-upright");
        const auto playButtons = main->controlBar().bottomRow().getBounds();
        check (main->controlBar().bottomRow().isVisible() && uprightNotice.getBottom() <= playButtons.getY() && uprightNotice.getBottom() <= main->viewBar().getY() && uprightNotice.getBottom() > 600,
               "and on a phone held upright it stays off the play buttons (" + uprightNotice.toString() + ", buttons from " + juce::String (playButtons.getY()) + ")");
        bar.setVisible (false);
        main->showPanel (Panel::none);
        main->setSize (1105, 692);
        pump (300);

        // JUCE 알림창 (기기 안내 · 삭제 확인) 을 그대로 그려 본다
        const auto drawAlert = [&] (const juce::String& title, const juce::String& message, juce::StringArray buttons, const juce::String& name)
        {
            juce::AlertWindow w (title, message, juce::MessageBoxIconType::NoIcon);
            for (int i = 0; i < buttons.size(); ++i)
                w.addButton (buttons[i], i);
            const auto img = w.createComponentSnapshot (w.getLocalBounds(), true, 1.0f);
            juce::FileOutputStream out (outDir.getChildFile (name + ".png"));
            out.setPosition (0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream (img, out);
            return w.getWidth();
        };
        const auto smallW = drawAlert (ui::u8 ("프로젝트 삭제"), ui::u8 ("Demo 을(를) 지울까요? 되돌릴 수 없어요."), { ui::u8 ("삭제"), ui::u8 ("취소") }, "64-alert-delete");
        drawAlert (ui::u8 ("기기 안내"), ui::u8 ("이 기기는 보통 기기예요. 이렇게 맞췄어요:\n\n• 버퍼를 조금 늘렸어요\n• 무거운 이펙트는 미리 렌더해요"), { "OK" }, "65-alert-device");
        check (smallW <= 460, "a short confirm alert stays small (" + juce::String (smallW) + " px)");
    }

    //==========================================================================
    // 다른 앱에서 'Pulse로 열기' 로 넘어온 파일은 '플러그인 추가' 창이 저절로 열려 바로 받는다
    if constexpr (edition::windowsHere)
    {
        main->showOverlay (nullptr);
        const auto shared = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pd-shared-test").getChildFile ("Licence Key.txt");
        shared.getParentDirectory().createDirectory();
        shared.replaceWithText ("test licence");
        pd::systeminfo::pretendShared (shared.getFullPathName());
        pump (1300); // 1초마다 확인한다
        auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        auto* page = sheet != nullptr ? dynamic_cast<PluginImportPage*> (sheet->content()) : nullptr;
        check (page != nullptr, "a file opened with Pulse from another app opens 'add plug-in' by itself");
        check (page != nullptr && page->status().contains ("Licence Key.txt"),
               "the shared file is taken in without picking it again (" + (page != nullptr ? page->status().upToFirstOccurrenceOf ("\n", false, false) : juce::String()) + ")");
        snapshot ("62-shared-file-import");
        main->showOverlay (nullptr);
        pump (200);
        // Windows 플러그인 화면 위 띠의 "파일 넣기" (라이선스 파일) 도 같은 창을 연다
        if (check (bridge::RemoteEditorView::onAddFile != nullptr, "a Windows plug-in's screen can take files in"))
        {
            bridge::RemoteEditorView::onAddFile();
            pump (200);
            sheet = dynamic_cast<ui::Sheet*> (main->overlay());
            check (sheet != nullptr && dynamic_cast<PluginImportPage*> (sheet->content()) != nullptr, "'add file' on a plug-in's screen opens the import sheet");
            main->showOverlay (nullptr);
            pump (200);
        }
        shared.getParentDirectory().deleteRecursively();
    }

    //==========================================================================
    // 첫 화면 (프로젝트 목록): 켜면 여기서 시작, 틀로 새 곡, 작업 화면 ↔ 첫 화면
    {
        main->setSize (1024, 640); // Y700 가로
        const auto original = session.currentFile(); // 끝나면 이 곡으로 돌아온다 (뒤 시험이 이 곡을 쓴다)
        main->showHome();
        pump (80);
        auto* home = main->home();
        if (check (home != nullptr && main->homeShown(), "the home screen opens"))
        {
            check (home->numTemplates() == 7, "home offers seven ways to start (empty, beat, band, recording, demo, synth demo, from a file)");
            // 빈 곳(틀 칸 사이)을 눌러도 '프로젝트 찾기' 가 포커스를 받지 않는다 (받으면 화면 키보드가 올라온다)
            const auto putOnScreen = main->getPeer() == nullptr; // 진짜 창 입력 경로(피어)로 누르려고 잠깐 화면에 올린다
            if (putOnScreen)
            {
                main->setTopLeftPosition (0, 0);
                main->addToDesktop (0);
                pump (300);
            }
            if (auto* peer = main->getPeer(); peer != nullptr && home->templateTile (0) != nullptr && home->templateTile (1) != nullptr)
            {
                const auto a = home->templateTile (0)->getScreenBounds(), b = home->templateTile (1)->getScreenBounds();
                const auto gap = peer->globalToLocal (juce::Point<float> ((float) (a.getRight() + b.getX()) * 0.5f, (float) a.getCentreY()));
                const auto press = [&] (juce::Point<float> at)
                {
                    peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at, juce::ModifierKeys::leftButtonModifier, 1.0f,
                                            juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, 0);
                    pump (20);
                    peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at, juce::ModifierKeys(), 1.0f,
                                            juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, 0);
                    pump (30);
                };
                press (gap);
                check (! home->searchBox().hasKeyboardFocus (true), "tapping an empty spot on home does not focus the search box (no surprise keyboard)");
                home->liftSearchForKeyboard = true; // 화면 키보드가 있는 기기처럼
                press (peer->globalToLocal (home->searchBox().getScreenBounds().getCentre().toFloat()));
                check (home->searchBox().hasKeyboardFocus (true), "tapping the search box itself still focuses it");
                pump (100);
                {
                    const auto view = home->viewport().getScreenBounds();
                    const auto box = home->searchBox().getScreenBounds();
                    check (box.getY() >= view.getY() && box.getBottom() <= view.getY() + view.getHeight() * 2 / 5,
                           "the focused search box moves up above where the on-screen keyboard opens (" + juce::String (box.getY() - view.getY()) + " of " + juce::String (view.getHeight()) + " px)");
                    snapshot ("07f-home-search-lifted");
                }
                press (peer->globalToLocal (home->viewport().getScreenBounds().getCentre().toFloat().withY ((float) home->viewport().getScreenY() + 8.0f)));
                check (! home->searchBox().hasKeyboardFocus (true), "tapping an empty spot takes focus off the search box again (keyboard goes away)");
                pump (100);
                home->liftSearchForKeyboard = false;
                home->viewport().setViewPosition (0, 0);
            }
            if (putOnScreen)
                main->removeFromDesktop();
            check (home->numCards() == session.listProjects().size() && home->numCards() > 0, "home lists every project");
            check (! main->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)), "work shortcuts (space = play) do nothing on the home screen");
            check (home->continueCard().getWidth() > 600 && home->continueCard().getHeight() >= 100, "the continue card is wide on a tablet");
            snapshot ("07b-home-y700");
            home->viewport().setViewPosition (0, 10000);
            pump (30);
            snapshot ("07c-home-y700-scrolled");
            home->viewport().setViewPosition (0, 0);

            const auto before = session.listProjects().size();
            // 프리셋 목록과 플러그인 화면을 연 채 다른 프로젝트로: 둘 다 옛 플러그인을 놓아야 한다. 붙들고 있으면 나중에
            // 그 플러그인이 지워질 때 이미 없어진 프로젝트를 건드려, 멈추거나 꺼졌다
            struct Gone : te::SelectableListener
            {
                void selectableObjectChanged (te::Selectable*) override {}
                void selectableObjectAboutToBeDeleted (te::Selectable*) override { gone = true; }
                bool gone = false;
            } old;
            if (auto* t = session.tracks().getFirst())
                if (auto* instrument = session.instrumentOf (*t))
                {
                    session.select (t, nullptr);
                    main->browser().showPresets();
                    main->pluginsArea().openEditor (t->itemID, instrument->itemID, false);
                    instrument->addSelectableListener (&old);
                }
            home->templateTile (1)->triggerClick(); // 비트
            pump (80);
            check (old.gone, "opening another project lets go of the old project's plug-ins (preset list and plug-in screen open)");
            juce::StringArray names;
            for (auto* t : session.tracks())
                names.add (t->getName());
            check (! main->homeShown() && session.listProjects().size() == before + 1, "a template makes a new project and opens it");
            check (names.joinIntoString (",") == "Drums,Bass,Keys", "the beat template has drums, bass and keys (" + names.joinIntoString (",") + ")");
            snapshot ("07d-beat-template");

            int backs = 0;
            while (! main->homeShown() && backs < 6 && main->backPressed())
                ++backs;
            check (main->homeShown(), "back from the work screen returns to the home screen (" + juce::String (backs) + " presses)");
            check (! main->backPressed(), "back on the home screen leaves the app");
            pump (100);
            check (thumbs::fileFor (session.currentFile()).existsAsFile() && home->continueCard().hasPreview(),
                   "leaving the work screen keeps a screenshot of the project for its card");

            home->templateTile (2)->triggerClick(); // 밴드 반주
            pump (80);
            int players = 0;
            for (auto* t : session.tracks())
                for (auto* c : t->getClips())
                    if (session.isSessionPlayer (*c))
                        ++players;
            check (session.tracks().size() == 3 && players == 3, "the band template adds three Pulse Band players (" + juce::String (players) + ")");

            main->showHome();
            pump (50);
            home->templateTile (3)->triggerClick(); // 녹음
            pump (80);
            bool hasVocal = false;
            for (auto* t : session.tracks())
                hasVocal = hasVocal || (t->getName() == "Vocal" && session.isAudioTrack (*t));
            check (hasVocal, "the recording template has an audio track for the voice");

            main->showHome();
            pump (50);
            home->continueCard().openButton().triggerClick();
            pump (50);
            check (! main->homeShown(), "'이어서 하기' goes back to the open project");

            main->setSize (360, 800); // 폰 세로
            main->showHome();
            pump (80);
            check (home->continueCard().getRight() <= 360 && home->templateTile (0)->getWidth() >= 140, "home fits a phone");
            snapshot ("07e-home-phone");
            main->closeHome();
            main->setSize (1280, 800);
            session.open (original);
            pump (50);
        }
    }

    //==========================================================================
    // 샘플 브라우저: 가져오기 → 목록 → 톡 = 미리듣기 → + = 트랙에 넣기
    {
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::browser);
        main->showPanel (MainComponent::Panel::editor);
        main->browser().showSamples();
        main->browser().mySamplesButton().triggerClick(); // 앞서 기기 시나리오가 Splice 쪽을 남겨 두었어도
        pump (100);
        auto& sb = main->browser().sampleBrowser();
        const auto src = test::freshFolder ("ui-samples");
        test::writeSineWav (src.getChildFile ("Kick_Punchy_01.wav"), 0.3, 60.0);
        test::writeSineWav (src.getChildFile ("Keys Loop 120 BPM Cm.wav"), 2.0, 262.0);
        check (sb.isVisible() && sb.importFiles ({ src.getChildFile ("Kick_Punchy_01.wav"), src.getChildFile ("Keys Loop 120 BPM Cm.wav") }) == 2
                   && sb.numShown() == 2,
               "samples tab imports and lists samples");
        snapshot ("43-sample-browser");
        sb.setQuery ("loop");
        check (sb.numShown() == 1 && sb.shown (0).bpm == 120.0 && sb.shown (0).key == "Cm", "sample search finds the loop with its BPM and key");
        sb.preview().play (sb.shown (0), true);
        pump (50);
        check (sb.preview().isPlaying (sb.shown (0).file), "tapping a sample previews it");
        sb.preview().stop();
        const auto tracksBefore = session.tracks().size();
        session.select (nullptr, nullptr);
        auto* clip = sb.insert (0);
        pump (50);
        check (clip != nullptr && session.tracks().size() == tracksBefore + 1 && main->snackbar().isVisible(),
               "+ puts the sample on a new audio track and says so");
        while (session.tracks().size() > tracksBefore)
            session.deleteTrack (*session.tracks().getLast());
        sb.setQuery ({});
        session.samplesFolder().deleteRecursively();
        src.deleteRecursively();
        main->browser().showInstruments();
        {
            // 악기 줄을 누르면 그 소리로 짧게 들려준다 (도-미-솔-도)
            auto& br = main->browser();
            int row = -1;
            for (int i = 0; i < br.rowCountForTesting() && row < 0; ++i)
                if (br.rowPreviewsForTesting (i))
                    row = i;
            const auto before = br.previewsPlayed();
            if (check (row >= 0, "instrument rows in the browser have a preview"))
            {
                const auto wasPlaying = session.isPlaying();
                br.tapRowForTesting (row);
                check (wasPlaying || br.previewsPlayed() == before + 1, "tapping an instrument plays a short preview (" + br.rowTitleAt (row) + ")");
            }
        }
        main->showSide (MainComponent::Side::none);
        check (main->snackbar().isVisible() && main->snackbar().isAlwaysOnTop(), "the snackbar stays above panels opened after it");
        main->snackbar().setVisible (false); // 다음 스냅샷에 남지 않게
    }

    //==========================================================================
    // Splice: 샘플 탭 안에서 '내 샘플 | Splice' 전환 → 받은 샘플이 아래 줄에 → 알림의 '넣기' → 작게 띄우기 ↔ 붙이기
    {
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::browser);
        main->showPanel (MainComponent::Panel::editor);
        main->browser().showSplice();
        pump (100);
        main->resized();
        auto& sp = main->browser().splicePane();
        uiTestSpliceSearch (session, *main, check, snapshot, pump);
        main->resized();
        check (visibleIn (sp) && ! main->browser().sampleBrowser().isVisible() && main->browser().showingSplice()
                   && main->browser().spliceSourceButton().getHeight() >= 30,
               "the samples tab switches to Splice inside the browser");
        check (sp.receivedList().isVisible() && visibleIn (sp.popOutButton()) && sp.popOutButton().getHeight() >= 30,
               "Splice shows its received samples and a pop-out button");

        // 사이트는 기기의 브라우저로 열고, 거기서 내려받은 파일은 가져온다: wav 하나, zip 팩 하나
        sp.folder().createDirectory();
        const auto downloads = test::freshFolder ("ui-splice-downloads");
        const auto wav = downloads.getChildFile ("Splice_Bass_Loop_140_Fm.wav");
        test::writeSineWav (wav, 1.0, 55.0);
        sp.onImport ({ wav.getFullPathName() });
        test::pumpUntil ([&] { return sp.numReceived() == 1; }, 4000);
        pump (50);
        check (sp.numReceived() == 1 && sp.receivedAt (0).bpm == 140.0 && main->snackbar().isVisible()
                   && main->snackbar().actionLabel() == juce::String::fromUTF8 ("넣기"),
               "a Splice download shows up in the list and the notice offers to put it in");
        const auto tracksBefore = session.tracks().size();
        session.select (nullptr, nullptr);
        main->snackbar().triggerAction();
        pump (50);
        check (session.tracks().size() == tracksBefore + 1, "'넣기' puts the downloaded sample on a track");
        while (session.tracks().size() > tracksBefore)
            session.deleteTrack (*session.tracks().getLast());

        const auto packSrc = test::freshFolder ("ui-splice-pack");
        test::writeSineWav (packSrc.getChildFile ("Snare_Tight.wav"), 0.3, 200.0);
        const auto zip = downloads.getChildFile ("Pulse Pack.zip");
        {
            juce::ZipFile::Builder builder;
            builder.addFile (packSrc.getChildFile ("Snare_Tight.wav"), 0, "Snare_Tight.wav");
            juce::FileOutputStream out (zip);
            builder.writeToStream (out, nullptr);
        }
        sp.onImport ({ zip.getFullPathName() });
        test::pumpUntil ([&] { return sp.numReceived() == 2; }, 4000);
        check (zip.existsAsFile() && wav.existsAsFile() && sp.numReceived() == 2, "a downloaded pack is unpacked into the Splice folder, and the downloads themselves stay");
        packSrc.deleteRecursively();
        downloads.deleteRecursively();
        main->snackbar().setVisible (false);
        snapshot ("44-splice-panel");

        // 작게 띄우기: 브라우저에서 빠져나와 위에 뜨는 창으로, 화면 안에, 손가락에 맞는 크기
        sp.popOutButton().triggerClick();
        pump (400);
        auto* w = main->spliceWindow();
        check (w != nullptr && sp.getParentComponent() == w && sp.isFloating() && visibleIn (sp) && ! w->animating()
                   && main->getLocalBounds().contains (w->getBounds()) && w->getWidth() >= 300 && w->getHeight() >= 300,
               "Splice pops out into a small floating window" + (w != nullptr ? " " + w->getBounds().toString() : juce::String()));
        if (w != nullptr)
        {
            check (main->browser().showingSplice() && sp.getParentComponent() != &main->browser(),
                   "the browser keeps a 'bring it back' card while Splice floats");
            check (w->dockButton().getHeight() >= 28 && w->collapseButton().getHeight() >= 28, "floating window buttons are big enough to tap");
            snapshot ("45-splice-floating");

            // 작은 창에서 받은 샘플을 끌어 트랙 화면에 놓기 (Splice 데스크톱 작은 창 → DAW처럼)
            check (juce::DragAndDropContainer::findParentDragContainerFor (&sp.receivedList()) == main.get(),
                   "received samples can be dragged out of the floating window");
            auto& av = main->arrange();
            const auto before = session.tracks().size();
            using SD = juce::DragAndDropTarget::SourceDetails;
            const SD onMidi (sampledrag::describe (sp.receivedAt (0).file), &sp.receivedList(), av.pointFor (8.0, 0).toInt());
            // (시험에는 실제 손가락이 없어 JUCE가 끌기를 시작하지 않으므로, 시작·끝 알림을 직접 보낸다)
            main->dragOperationStarted (onMidi);
            bool clicks = true, childClicks = true;
            w->getInterceptsMouseClicks (clicks, childClicks);
            check (w->getAlpha() < 0.5f && ! clicks && ! childClicks,
                   "dragging a sample makes the floating window see-through so tracks under it take the drop");
            av.itemDragEnter (onMidi);
            check (av.isInterestedInDragSource (onMidi) && av.dropTarget().track == -1 && std::abs (av.dropTarget().beat - 8.0) < 0.01,
                   "over an instrument track the drop goes to a new audio track at the snapped beat");
            snapshot ("47-sample-drop-preview");
            av.itemDropped (onMidi);
            const auto after = session.tracks().size();
            auto* newTrack = after == before + 1 ? session.tracks().getLast() : nullptr;
            check (newTrack != nullptr && newTrack->getClips().size() == 1
                       && std::abs (session.secondsToBeats (newTrack->getClips()[0]->getPosition().getStart().inSeconds()) - 8.0) < 0.01,
                   "dropping puts the sample on a new audio track at beat 9 (8.0)");
            if (newTrack != nullptr)
            {
                const SD onAudio (sampledrag::describe (sp.receivedAt (1).file), &sp.receivedList(), av.pointFor (16.0, after - 1).toInt());
                av.itemDragMove (onAudio);
                check (av.dropTarget().track == after - 1, "over an audio track the drop goes into that track");
                av.itemDropped (onAudio);
                check (session.tracks().size() == after && newTrack->getClips().size() == 2, "the second sample lands on the same audio track");
            }
            main->dragOperationEnded (onMidi);
            w->getInterceptsMouseClicks (clicks, childClicks);
            check (w->getAlpha() == 1.0f && clicks && childClicks, "the floating window comes back after the drag");
            while (session.tracks().size() > before)
                session.deleteTrack (*session.tracks().getLast());

            w->collapseButton().triggerClick();
            pump (400);
            check (w->collapsed() && w->getHeight() == ui::FloatingWindow::titleHeight() && ! sp.isVisible(),
                   "collapsing leaves only the title bar");
            w->collapseButton().triggerClick();
            pump (400);
            check (! w->collapsed() && w->getHeight() >= 300 && sp.isVisible(), "expanding brings the window back to its size");

            w->setBounds (w->getBounds().translated (2000, 2000));
            main->setSize (420, 880); // 폰 세로로 돌린 것처럼
            pump (100);
            check (main->getLocalBounds().contains (w->getBounds()), "the floating window stays on screen after a resize " + w->getBounds().toString());
            main->setSize (1280, 800);
            pump (100);

            w->dockButton().triggerClick();
            pump (600);
            check (main->spliceWindow() == nullptr && sp.getParentComponent() == &main->browser() && ! sp.isFloating() && visibleIn (sp),
                   "docking flies Splice back into the browser");
        }

        // 폰: 띄우면 브라우저 칸이 닫히고 창은 가로를 거의 다 쓴다
        main->setSize (420, 880);
        main->showSide (MainComponent::Side::browser);
        main->browser().showSplice();
        pump (100);
        sp.popOutButton().triggerClick();
        pump (400);
        if (auto* pw = main->spliceWindow())
        {
            check (! main->sideShown (MainComponent::Side::browser) && pw->getWidth() >= 380 && main->getLocalBounds().contains (pw->getBounds()),
                   "on a phone the floating Splice window spans the width and the timeline shows behind it " + pw->getBounds().toString());
            snapshot ("46-splice-floating-phone");
            pw->dockButton().triggerClick();
            pump (600);
        }
        else
            check (false, "on a phone Splice pops out too");
        check (main->spliceWindow() == nullptr && sp.getParentComponent() == &main->browser(), "phone dock returns Splice to the browser");

        main->setSize (1280, 800);
        sp.folder().deleteRecursively();
        main->browser().mySamplesButton().triggerClick();
        main->browser().showInstruments();
        main->showSide (MainComponent::Side::none);
        main->snackbar().setVisible (false);
        pump (50);
    }

    //==========================================================================
    // 리전별 편집 (인스펙터): 퀀타이즈 + 스윙, 세기
    {
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::inspector);
        pump (100);
        auto* t = session.tracks()[0];
        auto* clip = session.createClip (*t, 60.0, 4.0);
        clip->getSequence().addNote (60, te::BeatPosition::fromBeats (0.03), te::BeatDuration::fromBeats (0.2), 100, 0, nullptr);
        clip->getSequence().addNote (62, te::BeatPosition::fromBeats (0.28), te::BeatDuration::fromBeats (0.2), 100, 0, nullptr);
        session.select (t, clip);
        pump (300);
        auto& insp = main->inspector();
        check (insp.extraButton (0).isVisible() && insp.extraButton (0).getHeight() >= 34 && insp.extraButton (0).getButtonText().startsWith ("Q"),
               "the inspector offers quantize, swing and velocity for the selected MIDI region");
        insp.quantizeClip();
        const auto starts = [&] { juce::Array<double> a; for (auto* n : clip->getSequence().getNotes()) a.add (n->getStartBeat().inBeats()); a.sort(); return a; };
        check (std::abs (starts()[0]) < 1.0e-6 && std::abs (starts()[1] - 0.25) < 1.0e-6, "quantize snaps the region's notes to 1/16");
        while (insp.swing() != 66)
            insp.extraButton (1).triggerClick(), pump (20);
        check (std::abs (starts()[1] - (0.25 + 0.25 * 0.32)) < 1.0e-6, "swing 66% pushes the off-beats later (" + juce::String (starts()[1], 3) + ")");
        insp.velocityClip (-10);
        check (clip->getSequence().getNotes()[0]->getVelocity() == 90, "velocity -10 lowers every note in the region");
        session.deleteClip (*clip);
        main->showSide (MainComponent::Side::none);
        pump (50);
    }

    //==========================================================================
    // 이펙트: 브라우저에서 끌어 트랙에 놓기, 타일을 길게 눌러 메뉴·끌어서 순서 바꾸기
    {
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::browser);
        main->showPanel (MainComponent::Panel::plugins);
        main->browser().showInstruments (false);
        pump (100);
        auto& br = main->browser();
        auto& av = main->arrange();
        int row = -1;
        for (int i = 0; i < br.numRows(); ++i)
            if (! br.row (i).header && br.row (i).apply != nullptr)
            {
                row = i;
                break;
            }
        auto* target = session.tracks()[1];
        const auto before = session.effectsOf (*target).size();
        using SD = juce::DragAndDropTarget::SourceDetails;
        av.pointer().wheel (av.getLocalBounds().getCentre().toFloat(), {}, 0.0f, 20.0f); // 맨 위로
        pump (50);
        const SD drag (sampledrag::describeRow (row, br.rowTitleAt (row)), &br, juce::Point<int> (40, (int) av.trackTopForTest (1) + 20));
        check (row >= 0 && av.isInterestedInDragSource (drag), "browser effect rows can be dragged onto the tracks");
        av.itemDragEnter (drag);
        check (av.dropTarget().track == 1, "the track under the finger (header or lane) is highlighted");
        av.itemDropped (drag);
        pump (100);
        check (session.effectsOf (*target).size() == before + 1 && session.selectedTrack() == target,
               "dropping an effect on a track adds it there (" + br.rowTitleAt (row) + ")");

        // 하나 더 넣고 (플러그인 영역에 놓기 = 고른 트랙), 타일을 끌어 순서를 바꾼다
        main->pluginsArea().itemDropped (SD (sampledrag::describeRow (row + 1, br.rowTitleAt (row + 1)), &br, {}));
        pump (300);
        auto fx = session.effectsOf (*target);
        if (check (fx.size() == before + 2, "dropping on the plug-ins area adds to the selected track"))
        {
            auto& area = main->pluginsArea();
            PluginTile* lastTile = area.tile (area.numTiles() - 1);
            const auto lastId = fx.getLast()->itemID;
            const auto mk = [&] (juce::Point<float> p, juce::Point<float> down, bool isDown)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, isDown ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys(),
                                         1.0f, 0.0f, 0.0f, 0.0f, 0.0f, lastTile, lastTile, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, true);
            };
            const juce::Point<float> p0 (30.0f, 12.0f);
            static_cast<juce::Component*> (lastTile)->mouseDown (mk (p0, p0, true));
            lastTile->fireHoldForTesting();
            check (lastTile->lifted(), "holding a plug-in tile lifts it");
            const auto p1 = p0 - juce::Point<float> ((float) lastTile->getWidth(), 0.0f);
            static_cast<juce::Component*> (lastTile)->mouseDrag (mk (p1, p0, true));
            static_cast<juce::Component*> (lastTile)->mouseUp (mk (p1, p0, false));
            pump (300);
            fx = session.effectsOf (*target);
            check (fx.size() >= 2 && fx[fx.size() - 2]->itemID == lastId, "dragging the lifted tile one slot left reorders the effects");
        }
        while (session.effectsOf (*target).size() > before)
            session.removePlugin (*session.effectsOf (*target).getLast());
        main->browser().showInstruments();
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        main->snackbar().setVisible (false);
        pump (100);
    }

    //==========================================================================
    // 처음 쓰는 악기 고지: 한 번 뜨고, '다시 보지 않기'면 다음에도 안 뜬다
    {
        main->setSize (1280, 800);
        pump (50);
        main->firstUseNoticesEnabled_ = true;
        for (auto& item : notices::forSession (session))
            settings::setFlag ("notice." + item.key, false);
        const auto noted = main->checkFirstUseNotices();
        if constexpr (edition::gplParts)
        {
            check (noted && main->overlay() == nullptr && main->snackbar().isVisible() && main->snackbar().actionLabel() == ui::u8 ("고지 보기"),
                   "the first time an instrument is used one line says so, without covering the work");
            snapshot ("49-instrument-notice-line");
            main->snackbar().triggerAction();
            pump (100);
        }
        else
            check (! noted && main->overlay() == nullptr, "with only our own instruments there is nothing to give notice of");
        if (auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay()))
        {
            auto* page = dynamic_cast<notices::NoticePage*> (sheet->content());
            check (page != nullptr && page->text().contains ("GPLv3"), "the notice names the licence");
            snapshot ("49-instrument-notice");
            sheet->close();
            pump (400);
        }
        else
            check (! edition::gplParts, "its button opens the whole notice");
        bool allSeen = true;
        for (auto& item : notices::forSession (session))
            allSeen = allSeen && (item.quiet || notices::seen (item.key)); // 앱에 든 소리의 출처는 알림 없이 라이선스 화면에만
        check (allSeen && main->overlay() == nullptr && ! main->checkFirstUseNotices(), "and it does not come back");
        main->firstUseNoticesEnabled_ = false;
    }

    //==========================================================================
    // 접기: ⌃·꺾쇠로 접고, 얇은 띠·같은 자리를 눌러 편다. 접은 만큼 작업 영역이 넓어진다.
    {
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::inspector);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        auto& ta = main->tracksArea();
        const auto arrangeTop = main->arrange().getY();
        ta.foldButton().triggerClick();
        pump (50);
        check (ta.toolsFolded() && ta.foldStrip().isVisible() && main->arrange().getY() < arrangeTop - 20,
               "tracks toolbar folds into a strip and the lanes grow (" + juce::String (arrangeTop) + " -> " + juce::String (main->arrange().getY()) + ")");
        ta.foldStrip().mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 5.0f, 5.0f }, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                   &ta.foldStrip(), &ta.foldStrip(), juce::Time::getCurrentTime(), { 5.0f, 5.0f }, juce::Time::getCurrentTime(), 1, false));
        pump (50);
        check (! ta.toolsFolded() && main->arrange().getY() == arrangeTop, "tapping the strip unfolds the toolbar");

        auto& ep = main->editorPanel();
        const auto rollTop = main->pianoRoll().getY();
        ep.foldButton().triggerClick();
        pump (50);
        check (ep.toolsFolded() && main->pianoRoll().getY() < rollTop - 20, "editor toolbar folds");
        snapshot ("40-folded-tools");
        ep.setToolsFolded (false);

        const auto lanesLeft = main->arrange().cornerArea().getWidth();
        main->arrange().setHeadersFolded (true);
        pump (50);
        check (main->arrange().cornerArea().getWidth() < lanesLeft - 60, "track headers fold to a narrow strip of names");
        snapshot ("41-folded-headers");
        main->arrange().setHeadersFolded (false);

        if (main->thumbBar().isVisible())
        {
            const auto contentLeft = main->tracksArea().getScreenX();
            main->thumbBar().foldButton().triggerClick();
            pump (50);
            check (main->thumbFolded() && main->thumbStrip().isVisible() && main->tracksArea().getScreenX() < contentLeft - 30,
                   "thumb bar folds to an edge strip");
            main->setThumbFolded (false);
        }

        auto& insp = main->inspector();
        insp.setFolded (true, true);
        pump (30);
        check (insp.sectionFolded (true) && ! insp.trackNameEditor().isVisible(), "inspector track section folds");
        insp.setFolded (true, false);

        main->showPanel (MainComponent::Panel::mixer);
        pump (50);
        const auto w0 = main->mixer().strip (0)->getWidth();
        main->mixer().narrowButton().triggerClick();
        pump (50);
        check (main->mixer().isNarrow() && main->mixer().strip (0)->getWidth() < w0 - 20, "mixer channels go narrow");
        snapshot ("42-mixer-narrow");
        main->mixer().setNarrow (false);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        pump (50);
    }

    //==========================================================================
    // 화면 크기별 배치
    struct Size { const char* name; int w, h; MainComponent::Panel panel; MainComponent::Side side; };
    // 안드로이드 태블릿은 대부분 16:10 (갤럭시 탭 S 시리즈 1280x800dp 안팎, 큰 것 1480x925 등)
    const Size sizes[] = { { "08-tablet-landscape", 1280, 800, MainComponent::Panel::editor, MainComponent::Side::browser },
                           { "08b-tablet-landscape-mixer", 1280, 800, MainComponent::Panel::mixer, MainComponent::Side::none },
                           { "08c-tablet-large-landscape", 1480, 925, MainComponent::Panel::plugins, MainComponent::Side::inspector },
                           { "09-tablet-portrait", 800, 1280, MainComponent::Panel::editor, MainComponent::Side::none },
                           { "09b-tablet-portrait-plugins", 800, 1280, MainComponent::Panel::plugins, MainComponent::Side::none },
                           { "10-phone-portrait", 412, 915, MainComponent::Panel::editor, MainComponent::Side::none },
                           { "11-phone-landscape", 915, 412, MainComponent::Panel::editor, MainComponent::Side::none },
                           { "12-phone-browser", 412, 915, MainComponent::Panel::none, MainComponent::Side::browser },
                           { "13-phone-plugins", 412, 915, MainComponent::Panel::plugins, MainComponent::Side::none },
                           // 가로 전용 (2026-12): 폴더블 안쪽 화면은 거의 정사각형(약 20:18), 바깥 화면은 아주 길쭉한 가로 (약 21:9)
                           { "14-fold-inner", 840, 756, MainComponent::Panel::editor, MainComponent::Side::browser },
                           { "14b-fold-inner-mixer", 840, 756, MainComponent::Panel::mixer, MainComponent::Side::none },
                           { "14c-fold-inner-plugins", 840, 756, MainComponent::Panel::plugins, MainComponent::Side::inspector },
                           { "15-fold-cover-landscape", 968, 414, MainComponent::Panel::editor, MainComponent::Side::none },
                           { "15b-fold-cover-browser", 968, 414, MainComponent::Panel::none, MainComponent::Side::browser } };

    // 화면 밀도: 태블릿은 촘촘하게(접지 않아도 다 보이게), 폰은 손가락 크기 + 손잡이 두 번 눌러 접기
    {
        main->setSize (1280, 800);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        const auto tabletDense = theme::density::dense();
        const auto tabletBar = ViewBar::heightFor (800);
        main->setSize (412, 915);
        pump (100);
        const auto phoneDense = theme::density::dense();
        check (tabletDense && ! phoneDense && tabletBar < ViewBar::heightFor (915),
               "tablets get the dense layout, phones keep finger-sized controls (bars " + juce::String (tabletBar) + " vs "
                   + juce::String (ViewBar::heightFor (915)) + ")");

        const auto handle = main->handleArea().getCentre();
        main->mouseDoubleClick (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), handle.toFloat(), {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                                  main.get(), main.get(), juce::Time::getCurrentTime(), handle.toFloat(), juce::Time::getCurrentTime(), 2, false));
        pump (50);
        check (main->currentPanel() == MainComponent::Panel::none, "double-tapping the panel handle folds the lower area away on a phone");
        main->showPanel (MainComponent::Panel::editor);
        main->setSize (1280, 800);
        pump (100);
    }

    // 브라우저: 쓰임새 칩·찾기 (이름만으로 찾기 어려우니), 플러그인을 보는 중이면 그 플러그인의 프리셋
    {
        auto& b = main->browser();
        main->showSide (MainComponent::Side::browser);
        b.showInstruments (false); // 이펙트 탭
        pump (100);
        b.toggleTag (juce::String::fromUTF8 ("보컬"));
        juce::StringArray titles;
        for (int i = 0; i < b.numRows(); ++i)
            if (! b.row (i).header)
                titles.add (b.row (i).title);
        check (titles.contains (edition::gplParts ? "Dragonfly Plate" : "Pulse Reverb") && titles.contains ("DeEss") && ! titles.contains ("Bass Kit"),
               juce::String::fromUTF8 ("the 보컬 chip shows vocal effects only (") + juce::String (titles.size()) + ")");
        b.toggleTag (juce::String::fromUTF8 ("보컬"));
        b.searchBox().setText ("reverb", true);
        pump (50);
        titles.clear();
        for (int i = 0; i < b.numRows(); ++i)
            if (! b.row (i).header)
                titles.add (b.row (i).title);
        check (titles.contains (edition::gplParts ? "Dragonfly Hall" : "Pulse Reverb") && titles.contains ("Reverb") && ! titles.contains ("Compressor"),
               "searching in English finds reverbs tagged in Korean too (" + titles.joinIntoString (", ").substring (0, 80) + ")");
        b.searchBox().setText ({}, true);

        // 악기 트랙의 플러그인 화면을 열고 브라우저를 열면 프리셋 탭
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::plugins);
        pump (100);
        if (auto* t = session.selectedTrack())
            if (auto* inst = session.instrumentOf (*t))
            {
                main->pluginsArea().openEditor (t->itemID, inst->itemID, false);
                pump (100);
                main->showSide (MainComponent::Side::browser);
                pump (100);
                int programRows = 0;
                for (int i = 0; i < b.numRows(); ++i)
                    if (! b.row (i).header && b.row (i).apply != nullptr)
                        ++programRows;
                check (b.showingPresets() && programRows >= 2,
                       "opening the browser while a plug-in is shown lists that plug-in's presets (" + juce::String (programRows) + ")");
                main->backPressed();
            }
        b.showInstruments();
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
    }

    // 입력 방식에 맞추기: 키보드 단축키 → 퀵바 접기, 손가락 → 다시 펼치기 / 마우스만 오래 → 촘촘하게, 손가락 → 다시 넉넉하게
    {
        settings::setAdaptToInput (true);
        settings::setThumbSide ("left");
        auto& im = main->inputMode();
        im.setEnabled (true);
        main->setSize (1180, 820);
        pump (100);
        const auto thumbBefore = main->thumbBar().isVisible();
        main->keyPressed (juce::KeyPress ('k')); // 메트로놈 단축키
        main->keyPressed (juce::KeyPress ('k'));
        im.finishAnimationForTesting();
        const auto hidden = ! main->thumbBar().isVisible();
        im.simulateTouch();
        im.finishAnimationForTesting();
        check (thumbBefore && hidden && main->thumbBar().isVisible(),
               "keyboard shortcuts fold the thumb bar away and a touch brings it back (" + juce::String ((int) thumbBefore)
                   + juce::String ((int) hidden) + juce::String ((int) main->thumbBar().isVisible()) + ")");

        main->setSize (412, 915);
        pump (100);
        const auto touchBar = ViewBar::heightFor (915);
        im.simulateMouse();
        im.forgetTouchForTesting();
        im.tick();
        im.finishAnimationForTesting();
        const auto mouseBar = ViewBar::heightFor (915);
        const auto mouseDense = theme::density::dense();
        im.simulateTouch();
        im.finishAnimationForTesting();
        check (mouseDense && mouseBar < touchBar && ! theme::density::dense() && ViewBar::heightFor (915) == touchBar,
               "using only a mouse makes a phone layout dense; touching makes it finger-sized again ("
                   + juce::String (touchBar) + " → " + juce::String (mouseBar) + ")");
        settings::setAdaptToInput (false);
        im.setEnabled (false);
        im.finishAnimationForTesting();
        main->setSize (1280, 800);
        pump (100);

        // 이 설정을 꺼 두면 전에는 매초 전환을 새로 시작해, 가만히 있어도 화면 전체를 1초에 12번 다시 배치했다
        const auto layouts = [] { return perf::Log::get().stats["main.resized"].count; };
        const auto before = layouts();
        pump (2300);
        check (layouts() - before <= 1, "an idle screen is not laid out again and again (" + juce::String (layouts() - before) + " in 2.3 s)");
    }

    // 클립을 고르지 않았으면: 편집창 빈 자리를 톡 누르면 고른 트랙의 클립이 열린다
    {
        main->showPanel (MainComponent::Panel::editor);
        te::AudioTrack* withClips = nullptr;
        for (auto* t : session.visibleTracks())
            if (withClips == nullptr && ! t->getClips().isEmpty() && dynamic_cast<te::MidiClip*> (t->getClips().getFirst()) != nullptr)
                withClips = t;
        session.select (withClips, nullptr);
        pump (400);
        check (withClips != nullptr && session.selectedAnyClip() == nullptr, "a track can be chosen without a clip");
        auto& r = main->pianoRoll();
        tap (r.pointer(), { (float) r.getWidth() * 0.6f, (float) r.getHeight() * 0.6f }, K::touch);
        pump (200);
        auto* opened = session.selectedAnyClip();
        check (opened != nullptr && opened->getTrack() == withClips, "tapping the empty editor opens a clip of the chosen track");
        check (session.selectedTrack() == withClips, "opening a clip keeps the chosen track");
    }

    // 고른 채널의 M·S 가 바탕에 묻히지 않는다 · 짧은 트랙 이름은 잘리지 않는다
    {
        main->showPanel (MainComponent::Panel::mixer);
        pump (400);
        auto* chosen = session.selectedTrack();
        juce::Colour onChosen, onOther;
        for (int i = 0; i < main->mixer().numStrips(); ++i)
            (main->mixer().strip (i)->track() == chosen ? onChosen : onOther) = main->mixer().strip (i)->muteButton().findColour (juce::TextButton::buttonColourId);
        check (onChosen == theme::raisedHi && onOther == theme::raised, "M and S stay visible on the selected mixer channel");
        if (auto* last = main->mixer().strip (main->mixer().numStrips() - 1); last != nullptr && last->track() != nullptr)
        {
            session.select (last->track(), nullptr); // 기다리지 않고 바로: 바탕만 먼저 바뀌면 단추가 잠깐 사라져 보인다
            check (last->muteButton().findColour (juce::TextButton::buttonColourId) == theme::raisedHi, "M and S change together with the selected channel");
            session.select (chosen, nullptr);
        }
        juce::StringArray cut;
        for (int i = 0; i < main->arrange().numHeaders(); ++i)
        {
            auto& label = main->arrange().header (i)->nameLabel();
            const auto text = label.getText();
            const auto room = (float) label.getBorderSize().subtractedFrom (label.getLocalBounds()).getWidth();
            if (text.length() <= 6 && juce::GlyphArrangement::getStringWidth (label.getFont(), text) * 0.85f > room)
                cut.add (text);
        }
        check (cut.isEmpty(), "short track names fit in the track header (" + cut.joinIntoString (", ") + ")");
    }

    // 안 보이는 패널은 쉬고, 보이게 되면 지금 고른 트랙으로 맞춘다
    {
        main->showPanel (MainComponent::Panel::none);
        const auto rebuilds = [] { return perf::Log::get().stats["plugins.rebuild"].count; };
        const auto all = session.tracks();
        auto* wasTrack = session.selectedTrack();
        auto* wasClip = session.selectedAnyClip();
        const auto before = rebuilds();
        for (auto* t : all)
            session.select (t, nullptr);
        const auto hidden = rebuilds() - before;
        main->showPanel (MainComponent::Panel::plugins);
        pump (100);
        check (hidden == 0 && (all.size() < 2 || rebuilds() > before),
               "a hidden plug-ins panel does no work while tracks are selected, and catches up when shown");
        session.select (wasTrack, wasClip);
        pump (100);
    }

    // 기기 부하: CPU가 한계에 가까우면 미리 알리고 가장 무거운 트랙을 얼릴 수 있게
    {
        auto& load = main->controlBar().loadMeter();
        check (load.isVisible() && load.getWidth() >= 24, "the top bar shows the device load meter");
        if (auto* t = session.tracks().getFirst())
        {
            session.setMeasuredTrackCpuForTesting (*t, 0.4);
            load.feedForTesting (0.95f, 0);
            pump (50);
            auto& bar = main->snackbar();
            check (bar.isVisible() && bar.actionLabel() == juce::String::fromUTF8 ("얼리기"),
                   "near the CPU limit a notice offers to freeze the heaviest track (" + bar.text() + ")");
            bar.setVisible (false);
            session.setMeasuredTrackCpuForTesting (*t, 0.0);
        }
    }

    // 도구 단추는 기호로 그리고, 꾹 누르면 이름·설명 말풍선
    {
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        auto& pen = editor.modeButton (PianoRoll::Mode::pencil);
        const auto hint = pen.holdHint().showNow();
        pump (50);
        check (pen.iconShown() && hint.startsWith ("Pencil") && pen.getWidth() < 64,
               "tool buttons show symbols and a long press explains them (" + hint + ", " + juce::String (pen.getWidth()) + " px)");
    }

    // 폰 세로 믹서: 채널을 가로 줄로 쌓아 긴 세로를 쓴다 (페이더는 폭 거의 전체)
    {
        main->setSize (412, 915);
        main->showPanel (MainComponent::Panel::mixer);
        pump (150);
        auto& mixer = main->mixer();
        auto* first = mixer.numStrips() > 0 ? mixer.strip (0) : nullptr;
        check (mixer.isRows() && first != nullptr && first->isHorizontal()
                   && first->fader().getSliderStyle() == juce::Slider::LinearHorizontal
                   && first->fader().getWidth() > mixer.getWidth() * 2 / 3
                   && mixer.masterStrip().getBottom() <= mixer.getHeight(),
               "a portrait phone mixer stacks channels as rows with wide horizontal faders ("
                   + (first != nullptr ? juce::String (first->fader().getWidth()) : juce::String()) + " px)");
        snapshot ("21-phone-mixer-rows");
        main->setSize (1280, 800);
        pump (150);
        check (! mixer.isRows() && (first == nullptr || ! first->isHorizontal()), "tablets keep vertical channel strips");
        main->showPanel (MainComponent::Panel::editor);
    }

    // 인체공학: 폰 세로는 재생 단추가 엄지 쪽(아래)에, 지우기는 "되돌리기" 알림으로 바로 살린다
    {
        main->setSize (412, 915);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        auto& row = main->controlBar().bottomRow();
        check (row.isVisible() && row.getY() > main->getHeight() * 3 / 4 && row.getNumChildComponents() == 6,
               "on a phone the transport row sits at the bottom, within thumb reach (" + row.getBounds().toString() + ")");
        main->setSize (1280, 800);
        pump (100);
        check (! row.isVisible(), "on a tablet the transport stays in the top bar");

        if (auto* t = session.selectedTrack())
            if (auto* fx = session.addEffect (*t, te::ReverbPlugin::xmlTypeName))
            {
                const auto before = session.effectsOf (*t).size();
                session.removePlugin (*fx);
                pump (50);
                auto& bar = main->snackbar();
                const auto offered = bar.isVisible() && bar.actionLabel() == juce::String::fromUTF8 ("되돌리기");
                bar.triggerAction();
                pump (100);
                check (offered && session.effectsOf (*t).size() == before,
                       "removing a plug-in offers undo in the notice and undo brings it back");
                if (auto* back = session.effectsOf (*t).getLast())
                    session.removePlugin (*back);
                pump (50);
                const auto again = bar.isVisible() && bar.actionLabel() == juce::String::fromUTF8 ("되돌리기");
                main->perform (Action::undo);
                check (again && ! bar.isVisible() && session.effectsOf (*t).size() == before,
                       "undoing with the toolbar takes the notice's undo button away (it would undo something else)");
                if (auto* back = session.effectsOf (*t).getLast())
                    session.removePlugin (*back);
                main->snackbar().setVisible (false);
            }
    }

    // 녹음 단추: 화면 건반으로 친 것이 빨간 리전으로 자라다가 멈추면 클립이 된다
    {
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::keyboard);
        auto* track = session.tracks()[1];
        session.select (track, nullptr);
        session.setLoopEnabled (false);
        session.setCountInBars (0); // 카운트인은 셀프테스트에서 따로
        session.seek (16.0);
        const auto clipsBefore = track->getClips().size();
        main->perform (Action::toggleRecord);
        pump (100);
        check (session.isRecording(), "R starts recording on the selected track");
        for (int i = 0; i < 4; ++i)
        {
            session.previewNoteOn (60 + i * 2, 100);
            pump (120);
            session.previewNoteOff (60 + i * 2);
            pump (60);
        }
        main->arrange().repaint();
        pump (60);
        snapshot ("05-recording");
        main->perform (Action::toggleRecord);
        pump (100);
        session.stopAndRewind();
        auto* recorded = session.selectedClip();
        check (! session.isRecording() && track->getClips().size() == clipsBefore + 1 && recorded != nullptr
                   && recorded->getSequence().getNumNotes() == 4,
               "pressing R again turns the notes into a clip (" + juce::String (recorded != nullptr ? recorded->getSequence().getNumNotes() : -1) + " notes)");
        main->perform (Action::undo);
        check (track->getClips().size() == clipsBefore, "undo removes the recording");

        // 복사·붙여넣기 단축키
        if (auto* c = track->getClips().getFirst())
        {
            session.select (track, c);
            session.seek (48.0);
            main->perform (Action::copy);
            main->perform (Action::paste);
            check (track->getClips().size() == clipsBefore + 1 && session.selectedAnyClip() != nullptr
                       && std::abs (session.clipStartBeat (*session.selectedAnyClip()) - 48.0) < 1.0e-6,
                   "Ctrl+C / Ctrl+V pastes the clip at the playhead");
            main->perform (Action::undo);
            session.seek (0.0);
        }
    }

    // 트랙 헤더를 손가락으로 위아래로 밀면 트랙 목록이 스크롤되고, 그때는 트랙 선택이 바뀌지 않는다
    {
        main->setSize (1280, 560);
        main->showPanel (MainComponent::Panel::editor);
        pump (120);
        auto& arr = main->arrange();
        if (auto* h = arr.header (0))
        {
            session.select (session.tracks()[1], nullptr);
            const auto top0 = arr.trackTopForTest (0);
            const auto start = juce::Point<float> (40.0f, (float) h->getHeight() - 10.0f);
            dragPath (h->pointer(), start, start.translated (0.0f, -60.0f), K::touch);
            pump (50);
            check (arr.trackTopForTest (0) < top0 - 20.0f && session.selectedTrack() == session.tracks()[1],
                   "dragging a track header scrolls the tracks (" + juce::String (top0) + " -> " + juce::String (arr.trackTopForTest (0)) + ")");
            dragPath (h->pointer(), start, start.translated (0.0f, 80.0f), K::touch);
        }
    }

    const auto fitsWithoutOverlap = [] (juce::Component& parent)
    {
        bool ok = true;
        juce::Array<juce::Rectangle<int>> placed;
        for (auto* c : parent.getChildren())
        {
            if (! c->isVisible() || dynamic_cast<ui::TouchMargin*> (c) != nullptr) // 손가락 자리는 보이지 않는다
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
        // 프로젝트 이름은 늘 보인다: 위 막대에 자리가 있으면 거기, 없으면 LCD 아래 글자로
        check ((main->controlBar().projectTitle().isVisible() && main->controlBar().projectTitleText() == session.projectName()
                    && main->controlBar().projectTitle().getWidth() >= 72)
                   || (! main->controlBar().projectTitle().isVisible() && main->controlBar().lcd().caption() == session.projectName()),
                   juce::String (s.name) + ": the project name shows in the top bar (" + main->controlBar().projectTitleText() + ")");

        // 태블릿에서는 손가락으로 누르는 단추가 너무 작지 않아야 한다
        if (s.w >= 760 && s.h >= 760)
        {
            juce::StringArray small;
            std::function<void (juce::Component&)> scan = [&] (juce::Component& c)
            {
                for (auto* child : c.getChildren())
                {
                    if (! child->isVisible())
                        continue;
                    if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getWidth() > 0)
                        if (juce::jmin (b->getWidth(), b->getHeight()) < 34)
                            small.add ((b->getName().isNotEmpty() ? b->getName() : b->getButtonText()) + " " + juce::String (b->getWidth()) + "x" + juce::String (b->getHeight()));
                    scan (*child);
                }
            };
            scan (*main);
            small.removeDuplicates (false);
            check (small.isEmpty(), juce::String (s.name) + ": touch targets are at least 34px (" + small.joinIntoString (", ").substring (0, 200) + ")");
        }
        check (fitsWithoutOverlap (main->viewBar()), juce::String (s.name) + ": view bar buttons fit");
        if (s.panel == MainComponent::Panel::editor)
        {
            bool menuOk = true;
            for (auto* c : main->editorPanel().getChildren())
                if (c->isVisible() && c != &main->pianoRoll())
                    menuOk = menuOk && main->editorPanel().getLocalBounds().contains (c->getBounds());
            if (main->isMaximized()) // 눕힌 휴대폰: 피아노 롤이 화면을 다 쓰고, 손잡이를 톡 하면 나눠 본다
            {
                check (s.h < 420 && main->pianoRoll().getHeight() >= 180, juce::String (s.name) + ": the editor fills the screen of a phone held sideways (" + juce::String (main->pianoRoll().getHeight()) + ")");
                snapshot (juce::String (s.name) + "-roll");
                main->toggleMaximized();
                pump (120);
            }
            check (menuOk && main->arrange().getHeight() >= 90 && main->pianoRoll().getHeight() >= 100,
                   juce::String (s.name) + ": tracks and editor both get usable space (tracks " + juce::String (main->arrange().getHeight())
                       + ", editor " + juce::String (main->pianoRoll().getHeight()) + ")");
        }
        snapshot (s.name);
    }

    // 여러 화면 비율: 폰(20:9, 좁은 폰, 접는 폰 바깥), 접는 폰 안쪽(거의 정사각형), 4:3·3:2·16:10 태블릿,
    // 화면 분할(반쪽), 작은 창, 데스크톱 16:9, 울트라와이드 21:9. 모든 아래 영역을 다 띄워 본다.
    {
        struct Ratio { const char* name; int w, h; };
        const Ratio ratios[] = { { "phone-20x9-portrait", 360, 800 }, { "phone-20x9-landscape", 800, 360 },
                                 { "phone-small-portrait", 320, 640 }, { "phone-small-landscape", 640, 320 },
                                 { "fold-cover", 344, 882 }, { "fold-inner-portrait", 884, 1104 }, { "fold-inner-landscape", 1104, 884 },
                                 { "tablet-4x3-landscape", 1024, 768 }, { "tablet-4x3-portrait", 768, 1024 },
                                 { "tablet-3x2-landscape", 1200, 800 }, { "tablet-16x10-landscape", 1280, 800 },
                                 { "tablet-8in-landscape", 962, 601 }, { "y700-landscape", 1024, 640 }, { "tablet-8in-portrait", 601, 962 },
                                 { "tablet-8.7in-landscape", 893, 535 }, { "tablet-8.7in-portrait", 535, 893 },
                                 { "tablet-11in-portrait", 800, 1280 },
                                 { "split-half-landscape", 640, 800 }, { "split-top-half", 1280, 400 },
                                 { "window-small", 520, 420 }, { "desktop-16x9", 1920, 1080 }, { "ultrawide-21x9", 2560, 1080 } };
        const MainComponent::Panel panels[] = { MainComponent::Panel::editor, MainComponent::Panel::plugins,
                                                MainComponent::Panel::mixer, MainComponent::Panel::keyboard };
        const char* panelNames[] = { "editor", "plugins", "mixer", "keyboard" };

        const auto outside = [] (juce::Component& c, juce::StringArray& bad) { test::outside (c, bad); };
        const auto squeezed = [] (juce::Component& c, juce::StringArray& bad) { test::squeezed (c, bad); };
        const auto tablet = [] (const Ratio& r) { return juce::jmin (r.w, r.h) >= 740; };
        for (const auto& r : ratios)
        {
            int panelIndex = 0;
            juce::StringArray problems;
            for (auto panel : panels)
            {
                main->setSize (r.w, r.h);
                main->showSide (MainComponent::Side::none);
                main->showPanel (panel);
                pump (60);

                juce::StringArray bad;
                outside (*main, bad);
                squeezed (*main, bad);
                bad.removeDuplicates (false);
                if (! fitsWithoutOverlap (main->controlBar()))
                    bad.add ("control bar overlaps");
                if (! fitsWithoutOverlap (main->viewBar()))
                    bad.add ("view bar overlaps");
                // 낮은 화면의 피아노 롤과 믹서는 화면을 다 쓴다 (손잡이를 톡 하면 트랙과 나눈다)
                const auto filled = main->isMaximized() && r.h < 420;
                if (filled && panel == MainComponent::Panel::editor && main->pianoRoll().getHeight() < 150)
                    bad.add ("piano roll only " + juce::String (main->pianoRoll().getHeight()) + "px");
                if (! filled && main->arrange().getHeight() < 60)
                    bad.add ("tracks only " + juce::String (main->arrange().getHeight()) + "px");
                if (bad.size() > 0)
                    problems.add (juce::String (panelNames[panelIndex]) + ": " + bad.joinIntoString ("; ").substring (0, 300));

                snapshot (juce::String ("20-") + r.name + "-" + panelNames[panelIndex]);
                ++panelIndex;
            }

            // 옆 칸(브라우저)을 열어도 망가지지 않는지
            main->showPanel (MainComponent::Panel::editor);
            main->showSide (MainComponent::Side::browser);
            pump (60);
            juce::StringArray bad;
            outside (*main, bad);
            if (! bad.isEmpty())
                problems.add ("browser: " + bad.joinIntoString ("; ").substring (0, 300));
            snapshot (juce::String ("20-") + r.name + "-browser");
            main->showSide (MainComponent::Side::none);
            if (juce::String (r.name) == "y700-landscape")
            {
                // 사용자 기기 크기: 리전을 연 피아노 롤
                if (auto* t0 = session.tracks().getFirst(); t0 != nullptr && ! t0->getClips().isEmpty())
                {
                    session.select (t0, t0->getClips().getFirst());
                    main->showPanel (MainComponent::Panel::editor);
                    pump (80);
                    snapshot ("20-y700-landscape-editor-notes");
                    session.select (nullptr, nullptr);
                }
            }

            check (problems.isEmpty(), juce::String ("ratio ") + r.name + " " + juce::String (r.w) + "x" + juce::String (r.h)
                                           + ": layout fits" + (problems.isEmpty() ? juce::String() : " — " + problems.joinIntoString (" | ")));

            if (tablet (r))
            {
                main->showPanel (MainComponent::Panel::editor);
                pump (40);
                juce::StringArray small;
                std::function<void (juce::Component&)> scan = [&] (juce::Component& c)
                {
                    for (auto* child : c.getChildren())
                    {
                        if (! child->isVisible())
                            continue;
                        if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getWidth() > 0)
                            if (juce::jmin (b->getWidth(), b->getHeight()) < 34)
                                small.add ((b->getName().isNotEmpty() ? b->getName() : b->getButtonText()) + " " + juce::String (b->getWidth()) + "x" + juce::String (b->getHeight()));
                        scan (*child);
                    }
                };
                scan (*main);
                small.removeDuplicates (false);
                check (small.isEmpty(), juce::String ("ratio ") + r.name + ": touch targets >= 34px " + small.joinIntoString (", ").substring (0, 200));
            }
        }
    }

    // 좁은 도구 줄: 다 안 들어가는 도구는 '다른 도구' (⋯) 안에 있고, 거기서 켠 것은 줄로 나온다
    {
        auto& editor = main->editorPanel();
        auto& tracks = main->tracksArea();
        const auto entry = [&] (MoreTools& more, const char* text) -> std::function<void()>
        {
            for (auto& e : entriesOf (more.menu()))
                if (e.text.startsWith (juce::String::fromUTF8 (text)))
                    return e.action != nullptr ? e.action : [] {};
            return nullptr;
        };
        if (auto* t0 = session.tracks().getFirst(); t0 != nullptr && ! t0->getClips().isEmpty())
            session.select (t0, t0->getClips().getFirst());
        main->showSide (MainComponent::Side::none);
        main->setSize (360, 800);
        main->showPanel (MainComponent::Panel::editor);
        pump (200);
        juce::StringArray missing;
        for (auto* name : { "스냅", "퀀타이즈", "한 옥타브 위로", "한 옥타브 아래로", "끌어서 복사하기", "컨트롤러", "악보로 보기", "스텝 시퀀서로 보기", "1/16" })
            if (entry (editor.moreTools(), name) == nullptr)
                missing.add (juce::String::fromUTF8 (name));
        check (editor.moreTools().isVisible() && missing.isEmpty(), "on a phone held upright every piano roll tool that has no room is in the ⋯ menu (missing: " + missing.joinIntoString (", ") + ")");
        check (editor.selectButton().isVisible() && editor.selectButton().getWidth() >= 40 && editor.modeButton (PianoRoll::Mode::velocity).getWidth() >= 40
                   && ! editor.copyButton().isVisible(), "and the ones that are shown have their full size");
        // 손가락으로 누르면 큰 줄로 뜬다
        if (check (ui::MenuRoute::sheet (editor.moreTools().menu(), ui::MenuRoute::titleFor (&editor.moreTools())), "the ⋯ menu opens as a sheet for fingers"))
        {
            pump (400);
            snapshot ("20c-phone-more-tools");
            ui::dismissAllMenus();
            pump (300);
        }
        entry (editor.moreTools(), "끌어서 복사하기")();
        check (editor.copyButton().getToggleState() && editor.copyButton().isVisible() && editor.copyButton().getWidth() >= 40,
               "a tool turned on in the menu comes out, so that it can be turned off again");
        editor.copyButton().set (false);
        entry (editor.moreTools(), "악보로 보기")();
        pump (50);
        check (editor.scoreMode() && ! editor.moreTools().isVisible() && editor.scoreModeButton().isVisible(), "the score opens from the menu too, with its way back on the bar");
        editor.setScoreMode (false);
        pump (50);
        entry (editor.moreTools(), "1/8")();
        check (entry (editor.moreTools(), "스냅 · 1/8") != nullptr, "and the grid can be chosen there");
        entry (editor.moreTools(), "1/16")();

        // 세워 든 휴대폰의 트랙 헤더: 이름이 다 보인다 (전에는 단추 옆에 '.' 만 남았다)
        juce::String cut;
        for (int i = 0; i < main->arrange().numHeaders(); ++i)
        {
            auto& h = *main->arrange().headerForTest (i);
            const auto& name = h.nameLabel();
            const auto needs = juce::jmin (90.0f, juce::GlyphArrangement::getStringWidth (name.getFont(), name.getText()));
            if ((float) name.getWidth() < needs || name.getHeight() < 16 || name.getBounds().intersects (h.muteButton().getBounds()) || h.muteButton().getHeight() < 28)
                cut << name.getText() << " " << name.getBounds().toString() << " / M " << h.muteButton().getBounds().toString() << "; ";
        }
        check (cut.isEmpty() && main->arrange().numHeaders() > 0, "every track header shows the track's name on a phone held upright " + cut);

        missing.clear();
        for (auto* name : { "스냅", "Loop Grid", "끌어서 복사하기" })
            if (entry (tracks.moreTools(), name) == nullptr)
                missing.add (juce::String::fromUTF8 (name));
        check (tracks.moreTools().isVisible() && missing.isEmpty() && tracks.selectButton().getWidth() >= 40, "the same for the tools above the tracks (missing: " + missing.joinIntoString (", ") + ")");
        tracks.automationButton().setToggleState (true, juce::sendNotificationSync);
        pump (50);
        check (tracks.automationParamButton().isVisible() && tracks.automationParamButton().getWidth() >= 64
                   && (tracks.automationWriteButton().isVisible() || entry (tracks.moreTools(), "오토메이션 쓰기") != nullptr),
               "drawing automation on a phone: what is drawn can be chosen (" + tracks.automationParamButton().getBounds().toString() + ")");
        snapshot ("20b-phone-automation-tools");
        tracks.trimButton().setToggleState (true, juce::sendNotificationSync);
        main->setSize (1180, 820);
        pump (100);
        check (! editor.moreTools().isVisible() && ! tracks.moreTools().isVisible() && editor.copyButton().isVisible() && tracks.copyButton().isVisible(), "on a tablet nothing is hidden");
        session.select (nullptr, nullptr);
        main->showPanel (MainComponent::Panel::none);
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
            pump (300);
            auto* holder = main->pluginsArea().detail() != nullptr ? main->pluginsArea().detail()->nativeHolder() : nullptr;
            const auto shown = holder != nullptr ? holder->getLocalArea (&holder->editor(), holder->editor().getLocalBounds()) : juce::Rectangle<int>();
            check (holder != nullptr && holder->scale() < 1.0f && holder->getLocalBounds().expanded (1).contains (shown),
                   "phone landscape: Dexed's screen is scaled down to fit (x" + juce::String (holder != nullptr ? holder->scale() : 0.0f, 2) + ")");
            snapshot ("14-phone-dexed-screen");
            main->pluginsArea().closeDetail();
        }
    }

    //==========================================================================
    // 트랙 추가가 늦지 않은지 (사용자 보고: 트랙 추가에 딜레이)
    {
        main->setSize (1180, 820);
        pump (100);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto* added = session.addInstrumentTrack (InstrumentPreset::keys);
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        int frames = 0;
        while (main->arrange().numHeaders() < (int) session.tracks().size() && frames < 200)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            ++frames;
        }
        const auto t2 = juce::Time::getMillisecondCounterHiRes();
        check.note ("add track: session " + juce::String (t1 - t0, 1) + " ms, until shown " + juce::String (t2 - t0, 1) + " ms");
        check (added != nullptr && t2 - t0 < 400.0, "adding a track shows it quickly (" + juce::String (t2 - t0, 0) + " ms)");
        if (added != nullptr)
            session.deleteTrack (*added);
        pump (50);
    }

    //==========================================================================
    // 엄지 막대: 태블릿 가장자리의 큰 재생·녹음 버튼 (스페이스바 대신)
    {
        settings::setThumbSide ("left");
        main->setSize (1180, 820);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        auto& thumb = main->thumbBar();
        const auto play = thumb.playButton().getBounds() + thumb.getPosition();
        // 큰 화면은 촘촘하게 (막대 60, 재생 48) — 그래도 엄지로 누르기 좋은 크기
        const auto denseNow = theme::density::dense();
        check (thumb.isVisible() && thumb.getX() == 0 && thumb.getWidth() >= (denseNow ? 56 : 72) && play.getWidth() >= (denseNow ? 44 : 60)
                   && play.getCentreY() > main->getHeight() / 2,
               "thumb bar sits on the left edge with a big play button in the lower half (" + play.toString() + ")");
        check (main->arrange().getScreenX() - main->getScreenX() >= thumb.getWidth(), "tracks start right of the thumb bar");
        snapshot ("40-thumb-bar-tablet");

        const auto wasPlaying = session.isPlaying();
        thumb.playButton().onClick();
        pump (60);
        check (session.isPlaying() != wasPlaying, "thumb play button starts/stops playback");
        if (session.isPlaying())
            session.togglePlay();

        session.seek (4.0);
        thumb.forwardButton().onClick();
        check (std::abs (session.positionBeats() - 8.0) < 0.01, "thumb ▶ moves the playhead to the next bar");
        thumb.backButton().onClick();
        thumb.backButton().onClick();
        check (std::abs (session.positionBeats()) < 0.01, "thumb ◀ moves back a bar at a time");

        thumb.magnetButton().setToggleState (false, juce::sendNotification);
        thumb.magnetButton().onClick();
        check (! main->arrange().snapEnabled() && ! main->editorPanel().roll().snapEnabled(), "magnet off turns snapping off in tracks and piano roll");
        session.seek (0.0);
        thumb.forwardButton().onClick();
        check (std::abs (session.positionBeats() - 1.0) < 0.01, "with the magnet off ◀ ▶ move one beat");
        thumb.magnetButton().setToggleState (true, juce::sendNotification);
        thumb.magnetButton().onClick();
        check (main->arrange().snapEnabled(), "magnet on again");

        // Select 보조 버튼: 엄지로 톡 = 고정, 트랙 영역과 피아노롤 둘 다
        {
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      &thumb.selectButton(), &thumb.selectButton(), juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false);
            static_cast<juce::Component&> (thumb.selectButton()).mouseDown (e);
            static_cast<juce::Component&> (thumb.selectButton()).mouseUp (e);
            check (main->tracksArea().selectButton().getToggleState() && main->editorPanel().selectButton().getToggleState(),
                   "thumb Select tap latches Select in tracks and piano roll");
            static_cast<juce::Component&> (thumb.selectButton()).mouseDown (e);
            static_cast<juce::Component&> (thumb.selectButton()).mouseUp (e);
            check (! main->tracksArea().selectButton().getToggleState(), "second tap releases it");
        }
        // 표현 덧입히기 모드: 엄지 막대 단추로 켜면 오른쪽 가장자리에 슬라이더, 끄면 사라진다
        {
            thumb.expressionButton().setToggleState (true, juce::dontSendNotification);
            thumb.expressionButton().onClick();
            pump (100);
            auto& strip = main->expressionStrip();
            check (strip.isVisible() && strip.getRight() >= main->getWidth() - 2 && strip.getWidth() == ExpressionStrip::width
                       && strip.getHeight() > 300 && thumb.expressionMode(),
                   "the expression button shows a slider on the right edge (" + strip.getBounds().toString() + ")");
            snapshot ("41-expression-strip");
            thumb.expressionButton().setToggleState (false, juce::dontSendNotification);
            thumb.expressionButton().onClick();
            pump (100);
            check (! strip.isVisible() && ! thumb.expressionMode(), "turning it off hides the slider");
        }
        const auto thumbPlay = thumb.playButton().getBounds();
        check (thumbPlay.getCentreY() < (int) (thumb.getHeight() * 0.56f) && thumbPlay.getCentreY() > (int) (thumb.getHeight() * 0.40f),
               "play button sits near the middle where the holding thumb rests (" + juce::String (thumbPlay.getCentreY() * 100 / juce::jmax (1, thumb.getHeight())) + "%)");
        {
            // Y700 가로 (약 1138×711 dp, 위 막대 아래 ~650): 단추가 아래로 몰리지 않는다 - 재생은 절반쯤, 맨 아래 단추도 화면 안
            const auto saved = thumb.getBounds();
            for (const auto h : { 650, 560, 900 })
            {
                thumb.setSize (saved.getWidth(), h);
                int lowest = 0, highest = h;
                for (auto* c : thumb.getChildren())
                    if (c->isVisible() && c->getWidth() > 20)
                    {
                        lowest = juce::jmax (lowest, c->getBottom());
                        highest = juce::jmin (highest, c->getY());
                    }
                const auto playY = thumb.playButton().getBounds().getCentreY();
                check (playY < (int) (h * 0.55f) && playY > (int) (h * 0.35f) && lowest <= h && thumb.recordButton().getBottom() < thumb.playButton().getY(),
                       "thumb bar " + juce::String (h) + " tall: play at " + juce::String (playY * 100 / h) + "%, buttons " + juce::String (highest) + ".." + juce::String (lowest));
            }
            thumb.setBounds (saved);
        }

        // 피아노롤 옥타브 버튼: 고른 노트가 없으면 보는 음역을 한 옥타브 옮긴다
        {
            auto& roll = main->editorPanel().roll();
            const auto top = roll.topPitch();
            roll.octave (-1);
            check (std::abs (roll.topPitch() - (top - 12.0)) < 0.01 || roll.topPitch() < top, "piano roll octave button scrolls the view without a selection");
            roll.octave (1);

            // 레가토 · 겹침 줄이기 · 노트 음소거
            if (auto* clip = session.createClip (*session.tracks()[0], 64.0, 8.0))
            {
                auto& seq = clip->getSequence();
                seq.addNote (60, beatPos (0.0), beatLen (0.5), 100, 0, nullptr);
                seq.addNote (64, beatPos (2.0), beatLen (0.5), 100, 0, nullptr);
                seq.addNote (67, beatPos (3.0), beatLen (0.5), 100, 0, nullptr);
                pump (50);
                roll.legatoSelection();
                check (std::abs (seq.getNote (0)->getLengthBeats().inBeats() - 2.0) < 1.0e-6
                           && std::abs (seq.getNote (1)->getLengthBeats().inBeats() - 1.0) < 1.0e-6
                           && std::abs (seq.getNote (2)->getLengthBeats().inBeats() - 0.5) < 1.0e-6,
                       "legato stretches each note to the next one and leaves the last alone");
                session.undoManager().undo();
                check (std::abs (seq.getNote (0)->getLengthBeats().inBeats() - 0.5) < 1.0e-6, "one undo restores the lengths");

                seq.addNote (60, beatPos (0.25), beatLen (1.0), 100, 0, nullptr);
                roll.trimOverlaps();
                check (std::abs (seq.getNote (0)->getLengthBeats().inBeats() - 0.25) < 1.0e-6, "trimming overlaps cuts the earlier note where the later one of the same pitch starts");

                roll.perform (Action::selectAll);
                roll.toggleMuteSelection();
                check (seq.getNote (0)->isMute() && seq.getNote (1)->isMute(), "mute the chosen notes");
                roll.toggleMuteSelection();
                check (! seq.getNote (0)->isMute(), "and unmute them again");
                session.deleteClip (*clip);
            }
        }

        // 컨트롤러 레인: 피아노 롤 아래에서 세기·CC·피치 벤드를 손가락으로 그린다
        {
            const auto panelWas = main->currentPanel();
            const auto sideWas = main->currentSide();
            const auto sizeWas = main->getBounds();
            main->setSize (1280, 820);
            main->showSide (MainComponent::Side::none);
            main->showPanel (MainComponent::Panel::editor);
            auto& panel = main->editorPanel();
            auto& roll = panel.roll();
            auto& lane = panel.controllerLane();
            panel.setLaneShown (false);
            pump (60);
            const auto rollFull = roll.getHeight();
            check (! lane.isVisible() && panel.laneButton().isVisible(), "the controller lane starts folded, with its button in the editor tools");

            if (auto* clip = session.createClip (*session.tracks()[0], 96.0, 8.0))
            {
                auto& seq = clip->getSequence();
                seq.addNote (60, beatPos (0.0), beatLen (0.5), 100, 0, nullptr);
                seq.addNote (64, beatPos (1.0), beatLen (0.5), 100, 0, nullptr);
                seq.addNote (67, beatPos (2.0), beatLen (0.5), 100, 0, nullptr);
                pump (60);

                panel.laneButton().triggerClick();
                pump (60);
                check (lane.isVisible() && lane.getHeight() >= 84 && lane.getY() >= roll.getBottom() - 1 && roll.getHeight() < rollFull,
                       "the button opens the lane under the piano roll (" + juce::String (lane.getHeight()) + " px)");
                check (lane.type() == ControllerLane::velocityType && lane.eventCount() == 3, "it opens on note velocities");

                // 세기: 막대 위를 쓸면 그 노트들의 세기가 손가락 높이를 따라간다
                dragPath (lane.pointer(), lane.pointFor (0.02, 0.25f), lane.pointFor (1.1, 0.25f), K::touch);
                check (std::abs (seq.getNote (0)->getVelocity() - 32) <= 3 && std::abs (seq.getNote (1)->getVelocity() - 32) <= 3 && seq.getNote (2)->getVelocity() == 100,
                       "sweeping across two note stems sets their velocity (" + juce::String (seq.getNote (0)->getVelocity()) + ", " + juce::String (seq.getNote (1)->getVelocity()) + ")");
                session.undoManager().undo();
                check (seq.getNote (0)->getVelocity() == 100 && seq.getNote (1)->getVelocity() == 100, "one undo takes the whole sweep back");

                // 모듈레이션(CC1): 왼쪽 아래에서 오른쪽 위로 쓸면 값이 계단으로 올라간다
                lane.setType (1);
                check (lane.typeChip().getButtonText() == ControllerLane::nameOf (1, true) && lane.eventCount() == 0, "the chip shows the chosen controller");
                dragPath (lane.pointer(), lane.pointFor (0.0, 0.2f), lane.pointFor (2.0, 0.8f), K::touch);
                const auto drawn = lane.eventCount();
                check (drawn >= 4 && lane.valueAt (0.0) > 0.1f && lane.valueAt (0.0) < 0.35f && lane.valueAt (1.99) > 0.65f && lane.valueAt (1.0) > lane.valueAt (0.0),
                       "drawing a ramp writes rising CC values (" + juce::String (drawn) + " events, " + juce::String (lane.valueAt (0.0), 2) + " -> " + juce::String (lane.valueAt (1.99), 2) + ")");
                int stored = -1;
                for (auto* e : seq.getControllerEvents())
                    if (e->getType() == 1)
                        stored = juce::jmax (stored, e->getControllerValue());
                check (stored > 0 && (stored & 0x7f) == 0 && (stored >> 7) <= 127, "CC values are stored the way the engine plays them (7-bit << 7)");
                snapshot ("42-controller-lane-cc");

                // 같은 자리를 다시 그리면 그 칸의 값이 바뀔 뿐 이벤트가 쌓이지 않는다
                dragPath (lane.pointer(), lane.pointFor (0.0, 0.5f), lane.pointFor (2.0, 0.5f), K::touch);
                check (lane.eventCount() == drawn && std::abs (lane.valueAt (1.0) - 0.5f) < 0.03f, "drawing over it replaces the values instead of piling up");
                session.undoManager().undo();
                check (std::abs (lane.valueAt (1.99) - 0.8f) < 0.16f, "undo brings the ramp back");

                // 두 번 톡 = 그 칸 지우기
                const auto before = lane.eventCount();
                tap (lane.pointer(), lane.pointFor (1.0 + lane.cellBeats() * 0.5, 0.5f), K::touch, 2);
                check (lane.eventCount() == before - 1, "a double tap erases that cell");

                // 피치 벤드: 가운데 근처는 딱 가운데(0)로 붙는다
                lane.setType (ControllerLane::pitchBendType);
                tap (lane.pointer(), lane.pointFor (3.0, 0.51f), K::touch);
                int bend = -1;
                for (auto* e : seq.getControllerEvents())
                    if (e->getType() == ControllerLane::pitchBendType)
                        bend = e->getControllerValue();
                check (bend == 8192, "pitch bend snaps to centre near the middle (" + juce::String (bend) + ")");
                tap (lane.pointer(), lane.pointFor (3.5, 1.0f), K::touch);
                check (lane.valueAt (3.6) > 0.98f, "and reaches full bend at the top");

                // 서스테인: 켬/끔 두 값뿐
                lane.setType (64);
                tap (lane.pointer(), lane.pointFor (4.0, 0.7f), K::touch);
                tap (lane.pointer(), lane.pointFor (5.0, 0.3f), K::touch);
                check (lane.valueAt (4.1) > 0.99f && lane.valueAt (5.1) < 0.01f, "the sustain pedal is either down or up");

                // 두 손가락으로 밀면 피아노 롤과 같이 움직인다
                const auto scrollBefore = roll.scrollBeats();
                lane.pointer().wheel (lane.pointFor (2.0, 0.5f), juce::ModifierKeys (juce::ModifierKeys::shiftModifier), 0.0f, -0.5f);
                check (roll.scrollBeats() > scrollBefore, "scrolling the lane scrolls the piano roll with it");
                lane.pointer().wheel (lane.pointFor (2.0, 0.5f), juce::ModifierKeys (juce::ModifierKeys::shiftModifier), 0.0f, 0.5f);

                // 낮은 화면에서는 펴 두었어도 숨는다 (피아노 롤 자리가 먼저)
                main->setSize (800, 360);
                pump (60);
                check (! lane.isVisible() && panel.laneShown(), "on a short screen the lane steps aside for the piano roll");
                main->setSize (1280, 820);
                pump (60);
                check (lane.isVisible(), "and comes back when there is room");

                panel.laneButton().triggerClick();
                pump (60);
                check (! lane.isVisible() && roll.getHeight() == rollFull, "the button folds it away again");
                lane.setType (ControllerLane::velocityType);
                session.deleteClip (*clip);
            }
            main->setBounds (sizeWas);
            main->showSide (sideWas);
            main->showPanel (panelWas);
            pump (60);
        }

        settings::setThumbSide ("right");
        main->resized();
        check (thumb.isVisible() && thumb.getRight() == main->getWidth(), "thumb bar can sit on the right edge");
        main->setSize (800, 360); // 폰 가로: 막대는 좁게, 보기 막대는 왼쪽 레일
        pump (80);
        check (thumb.isVisible() && thumb.getWidth() == ThumbBar::widthFor (360) && thumb.getRight() == main->getWidth(),
               "phone landscape keeps a narrower thumb bar");
        snapshot ("41-thumb-bar-phone-landscape");
        main->setSize (390, 844);
        pump (50);
        check (! thumb.isVisible(), "narrow portrait phones hide the thumb bar (top bar has transport)");
        settings::setThumbSide ("off");
        main->setSize (1180, 820);
        check (! thumb.isVisible(), "thumb bar can be turned off");
        settings::setThumbSide ("left");
        main->resized();
    }

    //==========================================================================
    // 시트: 설정·오디오·프로젝트는 모두 같은 틀. 닫는 법 넷(×·바깥 톡·제목줄 끌기·뒤로), 페이지 쌓기
    {
        const auto mouse = [&] (juce::Component& c, juce::Point<int> p, int kind) // 0 down, 1 drag, 2 up
        {
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      &c, &c, juce::Time::getCurrentTime(), p.toFloat(), juce::Time::getCurrentTime(), 1, false);
            if (kind == 0) c.mouseDown (e);
            else if (kind == 1) c.mouseDrag (e);
            else c.mouseUp (e);
        };

        main->setSize (1180, 820);
        main->showSettingsMenu();
        pump (100);
        auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        check (sheet != nullptr && sheet->title() == juce::String::fromUTF8 ("설정") && main->getLocalBounds().contains (sheet->panelBounds())
                   && sheet->panelBounds().getWidth() <= 640,
               "settings open as a centred sheet on tablets");
        snapshot ("35-settings");
        auto* settingsPage = sheet != nullptr ? dynamic_cast<ui::Scroller*> (sheet->content()) : nullptr;
        auto* page = settingsPage != nullptr ? dynamic_cast<SettingsPage*> (&settingsPage->form()) : nullptr;
        check (page != nullptr, "settings page is a form inside the sheet");
        if (page != nullptr)
        {
            page->audioButton().onClick();
            pump (100);
            check (sheet->depth() == 2 && dynamic_cast<AudioSettingsPage*> (sheet->content()) != nullptr, "audio settings open as an inner page");
            snapshot ("36-settings-audio");
            main->backPressed();
            pump (50);
            check (main->overlay() == sheet && sheet->depth() == 1, "back from an inner page returns to settings");
        }
        if (sheet != nullptr)
        {
            mouse (*sheet, { 4, 4 }, 0); // 바깥 톡
            pump (50);
        }
        check (main->overlay() == nullptr, "tapping outside closes the sheet");

        // 폰: 아래에서 올라오는 시트, 제목줄을 아래로 끌면 닫힌다
        main->setSize (390, 844);
        main->showSettingsMenu();
        pump (100);
        sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        check (sheet != nullptr && sheet->isCompact() && sheet->panelBounds().getBottom() == main->getHeight()
                   && sheet->panelBounds().getWidth() == main->getWidth(),
               "phones get a bottom sheet");
        snapshot ("37-settings-phone");
        if (sheet != nullptr)
        {
            const auto top = sheet->panelBounds().getY() + 10;
            mouse (*sheet, { 200, top }, 0);
            mouse (*sheet, { 200, top + 60 }, 1);
            mouse (*sheet, { 200, top + 200 }, 1);
            mouse (*sheet, { 200, top + 200 }, 2);
            pump (50);
        }
        check (main->overlay() == nullptr, "dragging the sheet header down closes it");

        main->showProjects();
        pump (100);
        snapshot ("38-projects-phone");
        if (auto* s3 = dynamic_cast<ui::Sheet*> (main->overlay()))
            s3->close(); // × 버튼과 같은 동작
        pump (50);
        check (main->overlay() == nullptr, "the close button closes the sheet");

        main->showAudioSettings();
        pump (100);
        snapshot ("39-audio-settings-phone");
        main->backPressed();
        pump (50);
        check (main->overlay() == nullptr, "back closes the audio sheet");
        main->setSize (1180, 820);
    }

    //==========================================================================
    // Material 3 글꼴: 본문 Google Sans Flex, 한글은 Pretendard로 이어서, LCD는 표시용 인스턴스
    {
        const auto f = theme::font (15.0f);
        check (f.getTypefacePtr() != nullptr && f.getTypefacePtr()->getName().startsWith ("Google Sans Flex"),
               "body font is Google Sans Flex (" + (f.getTypefacePtr() != nullptr ? f.getTypefacePtr()->getName() : juce::String ("none")) + ")");
        const auto hangul = f.findSuitableFontForText (juce::String::fromUTF8 ("트랙"));
        check (hangul.getTypefacePtr() != nullptr && hangul.getTypefacePtr()->getName() == "Pretendard",
               "Hangul falls back to Pretendard (" + (hangul.getTypefacePtr() != nullptr ? hangul.getTypefacePtr()->getName() : juce::String ("none")) + ")");
    }

    // 스텝 시퀀서: 드럼 킷 리전을 칸으로 찍는다 (같은 노트를 피아노 롤에서도 본다)
    {
        main->setSize (1280, 820);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        const auto tracksBefore = session.tracks().size();
        auto* dt = session.addBuiltInTrack ("drums");
        auto* clip = dt != nullptr ? session.createClip (*dt, 0.0, 8.0) : nullptr;
        if (check (clip != nullptr, "drum clip for the step sequencer test"))
        {
            session.select (dt, clip);
            pump (150);
            auto& ep = main->editorPanel();
            auto& grid = ep.stepGrid();
            check (! ep.stepMode() && ! grid.isVisible(), "the editor starts as a piano roll");
            ep.stepModeButton().triggerClick();
            pump (100);
            check (ep.stepMode() && visibleIn (grid) && ! ep.roll().isVisible(), "the step button switches to the step sequencer");
            check (grid.basePitch() == 36 && grid.rowName (0) == ui::u8 ("킥") && grid.rowName (6) == ui::u8 ("하이햇") && grid.totalSteps() == 32,
                   "a drum kit shows drum names from the kick up, 16 steps per bar");

            // 톡 = 켜기, 다시 톡 = 끄기
            grid.pressAt (grid.cellBounds (0, 0).getCentre());
            grid.release();
            check (grid.isOn (0, 0) && clip->getSequence().getNumNotes() == 1, "tapping a step adds a note");
            auto* n = clip->getSequence().getNotes().getFirst();
            check (n != nullptr && n->getNoteNumber() == 36 && std::abs (n->getStartBeat().inBeats()) < 1.0e-6
                       && std::abs (n->getLengthBeats().inBeats() - 0.25) < 1.0e-6, "it is a sixteenth-note kick at the start");
            grid.pressAt (grid.cellBounds (0, 0).getCentre());
            grid.release();
            check (! grid.isOn (0, 0) && clip->getSequence().getNumNotes() == 0, "tapping it again removes the note");

            // 끌기 = 죽 칠하기 (하이햇 8칸)
            grid.pressAt (grid.cellBounds (6, 0).getCentre());
            for (int sIdx = 1; sIdx < 8; ++sIdx)
                grid.dragTo (grid.cellBounds (6, sIdx).getCentre());
            grid.release();
            check (clip->getSequence().getNumNotes() == 8 && grid.isOn (6, 7) && ! grid.isOn (6, 8), "dragging paints a run of steps");
            session.undoManager().undo();
            check (clip->getSequence().getNumNotes() == 0, "one undo takes back the whole stroke");
            session.undoManager().redo();

            // 켜진 칸에서 끌면 지우며 간다
            grid.pressAt (grid.cellBounds (6, 0).getCentre());
            grid.dragTo (grid.cellBounds (6, 1).getCentre());
            grid.dragTo (grid.cellBounds (6, 2).getCentre());
            grid.release();
            check (clip->getSequence().getNumNotes() == 5 && ! grid.isOn (6, 0) && ! grid.isOn (6, 2) && grid.isOn (6, 3), "dragging from a lit step erases");

            // 길게 누르면 세기
            grid.longPress (6, 3);
            check (grid.noteAt (6, 3) != nullptr && grid.noteAt (6, 3)->getVelocity() == 127 && grid.isOn (6, 3), "holding a lit step makes it an accent");

            // 킥·스네어를 찍고, 피아노 롤로 돌아가도 같은 노트
            for (int sIdx : { 0, 8, 16, 24 })
                grid.setStep (0, sIdx, true);
            for (int sIdx : { 4, 12, 20, 28 })
                grid.setStep (2, sIdx, true);
            pump (120);
            snapshot ("step-sequencer");
            check (grid.cellBounds (0, 16).getX() > grid.cellBounds (0, 15).getX() || grid.numPages() == 2, "the second bar is on the grid or on a second page");

            // 편집 모드: 세기 (켜진 칸을 위로 끌면 세게) · 확률 · 반복 · 타이
            {
                const auto oldBounds = grid.getBounds();
                grid.setSize (grid.getWidth(), juce::jmax (420, grid.getHeight())); // 모드 줄은 높은 화면에서만
                grid.setMode (StepGrid::EditMode::velocity);
                const auto c0 = grid.cellBounds (0, 0).getCentre();
                const auto vBefore = grid.valueAt (0, 0, StepGrid::EditMode::velocity);
                grid.pressAt (c0);
                grid.dragTo (c0.translated (0.0f, 40.0f));
                grid.release();
                check (grid.valueAt (0, 0, StepGrid::EditMode::velocity) < vBefore - 10.0f && grid.isOn (0, 0),
                       "in velocity mode dragging a step down makes it softer (" + juce::String (vBefore) + " -> "
                           + juce::String (grid.valueAt (0, 0, StepGrid::EditMode::velocity)) + ")");
                grid.setMode (StepGrid::EditMode::chance);
                grid.setValue (0, 8, StepGrid::EditMode::chance, 0.5f);
                grid.setMode (StepGrid::EditMode::repeat);
                grid.setValue (0, 16, StepGrid::EditMode::repeat, 3.0f / 7.0f);
                check (std::abs (grid.valueAt (0, 8, StepGrid::EditMode::chance) - 50.0f) < 1.0f && std::abs (grid.valueAt (0, 16, StepGrid::EditMode::repeat) - 4.0f) < 0.5f,
                       "chance and repeat are set per step");
                snapshot ("step-sequencer-repeat");
                grid.setMode (StepGrid::EditMode::tie);
                grid.pressAt (grid.cellBounds (2, 4).getCentre());
                grid.release();
                check (grid.valueAt (2, 4, StepGrid::EditMode::tie) > 1.5f, "tie mode joins a step to the next one");
                grid.pressAt (grid.cellBounds (2, 4).getCentre());
                grid.release();
                check (grid.valueAt (2, 4, StepGrid::EditMode::tie) < 1.5f, "and a second tap unties it");
                grid.setMode (StepGrid::EditMode::onOff);
                grid.setBounds (oldBounds);
                session.undoManager().beginNewTransaction();
            }
            const auto notes = clip->getSequence().getNumNotes();
            ep.stepModeButton().triggerClick();
            pump (100);
            check (! ep.stepMode() && ep.roll().isVisible() && clip->getSequence().getNumNotes() == notes && notes == 13,
                   "back in the piano roll the same notes are there");
        }
        if (dt != nullptr)
            session.deleteTrack (*dt);
        pump (150);
        check (session.tracks().size() == tracksBefore, "step sequencer test track removed");
        if (auto* first = session.tracks().getFirst())
            session.select (first, nullptr);
        main->arrange().pointer().wheel (main->arrange().getLocalBounds().getCentre().toFloat(), {}, 20.0f, 20.0f);
        pump (50);
    }

    // 페이드: 고른 오디오 리전의 위쪽 모서리 손잡이를 안쪽으로 끌면 페이드 인·아웃이 생긴다
    {
        main->setSize (1280, 820);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        juce::MemoryBlock wavData;
        {
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::MemoryOutputStream> (wavData, false);
            auto w = fmt.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
            juce::AudioBuffer<float> b (1, 44100 * 4);
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (0, i, 0.4f * std::sin (juce::MathConstants<float>::twoPi * 220.0f * (float) i / 44100.0f));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        juce::MemoryInputStream in (wavData.getData(), wavData.getSize(), false);
        auto* clip = session.importAudio (in, "fade-test.wav", 0.0);
        auto& arr = main->arrange();
        if (check (clip != nullptr, "audio clip for the fade test"))
        {
            arr.trackAdded();
            pump (200);
            const auto index = session.tracks().indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            session.select (session.tracks()[index], clip);
            pump (100);
            const auto length = session.clipLengthBeats (*clip);
            const auto inHandle = arr.fadeHandlePosition (*clip, index, 1);
            dragPath (arr.pointer(), inHandle, inHandle.translated ((float) (2.0 * arr.pixelsPerBeat()), 0.0f), K::touch);
            check (std::abs (session.clipFadeInBeats (*clip) - 2.0) < 0.3, "dragging the left handle inwards makes a fade-in ("
                       + juce::String (session.clipFadeInBeats (*clip), 2) + " beats)");
            const auto outHandle = arr.fadeHandlePosition (*clip, index, 2);
            dragPath (arr.pointer(), outHandle, outHandle.translated ((float) (-1.0 * arr.pixelsPerBeat()), 0.0f), K::mouse);
            check (std::abs (session.clipFadeOutBeats (*clip) - 1.0) < 0.3 && std::abs (session.clipLengthBeats (*clip) - length) < 1.0e-6,
                   "dragging the right handle makes a fade-out without resizing the region (" + juce::String (session.clipFadeOutBeats (*clip), 2)
                       + " beats, length " + juce::String (session.clipLengthBeats (*clip), 2) + " vs " + juce::String (length, 2) + ")");
            snapshot ("audio-fades");
            // 손잡이 밖(리전 가운데)을 끌면 평소처럼 리전이 움직인다
            const auto startBefore = session.clipStartBeat (*clip);
            const auto middle = arr.pointFor (startBefore + length * 0.5, index).translated (0.0f, 12.0f);
            dragPath (arr.pointer(), middle, middle.translated ((float) (4.0 * arr.pixelsPerBeat()), 0.0f), K::mouse);
            check (session.clipStartBeat (*clip) > startBefore + 1.0, "dragging the body still moves the region");
            session.deleteTrack (*session.tracks()[index]);
            pump (150);
        }
        arr.pointer().wheel (arr.getLocalBounds().getCentre().toFloat(), {}, 20.0f, 20.0f);
        pump (50);
    }

    // 리버브 센드: 인스펙터의 리버브 슬라이더로 보내고, 버스 트랙은 트랙 목록에 안 보인다
    {
        main->setSize (1280, 820);
        main->showSide (MainComponent::Side::inspector);
        auto all = session.tracks();
        session.select (all[0], nullptr);
        pump (300);
        auto& slider = main->inspector().reverbSlider();
        const auto headers = main->arrange().numHeaders();
        check (visibleIn (slider) && slider.getValue() == 0.0, "the inspector shows a reverb send at zero");
        slider.setValue (40.0, juce::sendNotificationSync);
        pump (300);
        check (std::abs (session.reverbSend (*all[0]) - 0.4f) < 0.02f && session.reverbBus() != nullptr, "moving the slider sends the track to the reverb bus");
        check (main->arrange().numHeaders() == headers && session.tracks().size() == all.size(), "the reverb bus does not appear as a track");
        session.select (all[1], nullptr);
        pump (300);
        check (slider.getValue() == 0.0, "another track shows its own send amount");
        session.select (all[0], nullptr);
        pump (300);
        check (std::abs (slider.getValue() - 40.0) < 1.01, "and the first track still shows 40%");
        snapshot ("inspector-reverb-send");

        // 믹서: 마스터 옆에 버스 스트립이 생기고, 누르면 플러그인 화면에 버스의 리버브가 보인다
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::mixer);
        pump (300);
        auto* bus = main->mixer().busStrip();
        if (check (bus != nullptr && visibleIn (*bus) && main->mixer().numStrips() == all.size(), "the mixer shows a reverb bus strip next to the master"))
        {
            check (bus->getRight() <= main->mixer().masterStrip().getX() + 1, "the bus strip sits left of the master");
            bus->fader().setValue (-6.0, juce::sendNotificationSync);
            check (std::abs (session.reverbReturnDb() + 6.0f) < 0.2f, "the bus fader sets the reverb return level");
            bus->fader().setValue (0.0, juce::sendNotificationSync);
            bus->mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                            bus, bus, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
            pump (100);
            check (session.selectedTrack() == session.reverbBus() && session.effectsOf (*session.reverbBus()).size() == 1,
                   "tapping the bus strip selects the bus so its reverb can be opened and swapped");
            snapshot ("mixer-reverb-bus");
        }
        session.select (all[0], nullptr);
        main->showPanel (MainComponent::Panel::editor);
        main->showSide (MainComponent::Side::inspector);
        pump (300);
        slider.setValue (0.0, juce::sendNotificationSync);
        main->showSide (MainComponent::Side::none);
        pump (100);
    }

    // 드럼 패드: 건반 패널에서 패드로 바꾸면 4×4 패드가 뜨고, 여러 손가락으로 동시에 칠 수 있다
    {
        main->setSize (1280, 820);
        main->showPanel (MainComponent::Panel::keyboard);
        pump (100);
        auto& kp = main->keyboardPanel();
        check (! kp.padsShown(), "the keyboard panel starts with keys");
        kp.modeButton().triggerClick();
        pump (60);
        auto& pads = kp.pads();
        check (kp.padsShown() && visibleIn (pads) && pads.getWidth() > 200, "the mode button switches to drum pads");

        std::vector<std::pair<int, int>> on;
        std::vector<int> off;
        const auto oldOn = pads.onNoteOn;
        const auto oldOff = pads.onNoteOff;
        pads.onNoteOn = [&] (int n, int v) { on.push_back ({ n, v }); };
        pads.onNoteOff = [&] (int n) { off.push_back (n); };

        const auto kick = pads.padBounds (0), snare = pads.padBounds (2);
        check (kick.getY() > pads.padBounds (12).getY() && pads.padName (0) == juce::String::fromUTF8 ("킥") && pads.padName (2) == juce::String::fromUTF8 ("스네어"),
               "the lowest pad is bottom-left and pads carry GM drum names");
        pads.press (0, { kick.getCentreX(), kick.getBottom() - 3.0f });
        pads.press (1, { snare.getCentreX(), snare.getY() + 3.0f });
        check (on.size() == 2 && on[0].first == 36 && on[1].first == 38 && off.empty(), "two fingers play two pads at once (C1 kick, D1 snare)");
        check (on[1].second > on[0].second + 30, "hitting the top of a pad plays harder than the bottom");
        snapshot ("drum-pads");
        pads.release (0);
        pads.release (1);
        check (off.size() == 2, "lifting the fingers ends both notes");

        // 미끄러뜨리면 옆 패드로 넘어간다
        pads.press (0, kick.getCentre());
        const auto next = pads.padBounds (1).getCentre();
        pads.mouseDrag (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), next, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                          &pads, &pads, juce::Time::getCurrentTime(), next, juce::Time::getCurrentTime(), 1, true));
        check (on.size() == 4 && on.back().first == 37 && off.size() == 3 && off.back() == 36, "sliding onto the next pad retriggers there");
        pads.allOff();
        pads.onNoteOn = oldOn;
        pads.onNoteOff = oldOff;

        // 한 번 더 누르면 코드 스트립: 조에 맞는 일곱 화음, 위 칸일수록 높은 자리바꿈, 맨 아래는 베이스
        kp.modeButton().triggerClick();
        pump (60);
        auto& chords = kp.chords();
        check (kp.surface() == KeyboardPanel::Surface::chords && visibleIn (chords) && ! pads.isVisible() && visibleIn (kp.keyButton()),
               "the next press shows chord strips with a key button");
        check (chords.chordName (0) == "C" && chords.chordName (1) == "Dm" && chords.chordName (4) == "G" && chords.chordName (6) == "Bdim",
               "C major gives C Dm Em F G Am Bdim");
        check (chords.notesFor (0, 1) == std::vector<int> ({ 48, 52, 55 }) && chords.notesFor (0, 2) == std::vector<int> ({ 52, 55, 60 })
                   && chords.notesFor (4, 0) == std::vector<int> ({ 43 }),
               "zones play the triad, its inversions, and a bass note");
        {
            std::vector<int> played, released;
            const auto oldChordOn = chords.onNoteOn;
            const auto oldChordOff = chords.onNoteOff;
            chords.onNoteOn = [&] (int n, int) { played.push_back (n); };
            chords.onNoteOff = [&] (int n) { released.push_back (n); };
            chords.press (0, chords.zoneBounds (5, 1).getCentre()); // Am
            check (played == std::vector<int> ({ 57, 60, 64 }), "touching the sixth strip plays A minor");
            chords.press (1, chords.zoneBounds (5, 0).getCentre()); // 베이스 A
            check (played.size() == 4 && played.back() == 45, "a second finger adds the bass note");
            snapshot ("chord-strips");
            chords.release (0);
            chords.release (1);
            check (released.size() == 4, "lifting ends every note");
            chords.setKey (9, true); // A minor
            check (chords.keyName() == "Am" && chords.chordName (0) == "Am" && chords.chordName (2) == "C" && chords.chordName (1) == "Bdim",
                   "A minor gives Am Bdim C …");
            chords.setKey (0, false);
            chords.onNoteOn = oldChordOn;
            chords.onNoteOff = oldChordOff;
        }
        // 아르페지오: 코드를 누르고 있으면 음이 하나씩 차례로 난다
        {
            check (visibleIn (kp.arpButton()) && ! kp.arpeggio(), "chord strips offer an arpeggio switch");
            kp.setArpeggio (true);
            const auto before = kp.arpNotesPlayed();
            chords.press (0, chords.zoneBounds (0, 1).getCentre()); // C 화음 세 음
            check (kp.arpNotesPlayed() == before + 1, "with the arpeggio on, a chord starts with a single note");
            kp.arpAdvanceForTesting();
            kp.arpAdvanceForTesting();
            kp.arpAdvanceForTesting();
            check (kp.arpNotesPlayed() == before + 4, "and steps through the held notes");
            pump (700); // 140 BPM 의 16분음표는 약 107ms. 위에서 세 걸음을 미리 당겨 썼으니 0.7초 동안 서너 번 더 난다
            check (kp.arpNotesPlayed() >= before + 6 && kp.arpNotesPlayed() <= before + 9, "it keeps time with the tempo ("
                       + juce::String (kp.arpNotesPlayed() - before - 4) + " notes in 0.7 s at " + juce::String (session.bpm(), 0) + " BPM)");
            chords.release (0);
            const auto after = kp.arpNotesPlayed();
            pump (300);
            check (kp.arpNotesPlayed() == after, "lifting the finger stops it");
            kp.setArpeggio (false);
        }
        // 사이드 컨트롤: 노트 리피트 · 세기 고정 · 서스테인 · 벤드 · 모드
        {
            check (visibleIn (kp.bendStrip()) && visibleIn (kp.modStrip()) && visibleIn (kp.sustainButton()) && visibleIn (kp.repeatButton())
                       && visibleIn (kp.velocityButton()),
                   "the play panel shows bend, mod, sustain, repeat and velocity side controls");
            std::vector<int> played;
            auto oldOn = chords.onNoteOn;
            chords.onNoteOn = [&] (int, int v) { played.push_back (v); };
            kp.setVelocityMode (2);
            check (kp.velocityButton().getButtonText().contains ("100"), "velocity can be fixed (" + kp.velocityButton().getButtonText() + ")");
            kp.setRepeat (true);
            const auto before = kp.repeatsPlayed();
            chords.onNoteOn = oldOn;
            chords.press (0, chords.zoneBounds (0, 1).getCentre());
            const auto first = kp.repeatsPlayed() - before;
            kp.repeatAdvanceForTesting();
            check (first == 3 && kp.repeatsPlayed() - before == 6, "note repeat retriggers every held note (" + juce::String (first) + ", "
                                                                     + juce::String (kp.repeatsPlayed() - before) + ")");
            chords.release (0);
            kp.setRepeat (false);
            kp.setVelocityMode (0);
            kp.bendStrip().setValue (0.9f, true);
            kp.modStrip().setValue (0.4f, true);
            kp.setSustain (true);
            check (kp.sustainOn() && kp.bendStrip().value() > 0.8f && kp.modStrip().value() > 0.3f, "sustain, bend and mod send their controllers");
            kp.setSustain (false);
            kp.bendStrip().setValue (0.5f, true);
            kp.modStrip().setValue (0.0f, true);
            snapshot ("62-play-panel-side");
        }
        kp.modeButton().triggerClick();
        pump (60);
        check (! kp.padsShown() && ! pads.isVisible() && ! chords.isVisible() && kp.surface() == KeyboardPanel::Surface::keys, "and the next press goes back to keys");
        main->showPanel (MainComponent::Panel::editor);
        pump (60);

        // 드럼 킷 트랙을 고르고 건반 패널을 열면 패드가 먼저 뜬다
        const auto before = session.tracks().size();
        auto* drumTrack = session.addBuiltInTrack ("drums");
        if (check (drumTrack != nullptr, "Pulse Drums track for the pads test"))
        {
            session.select (drumTrack, nullptr);
            main->showPanel (MainComponent::Panel::keyboard);
            pump (80);
            check (kp.padsShown(), "opening the keyboard panel on a drum kit track shows the pads");
            main->showPanel (MainComponent::Panel::editor);
            session.deleteTrack (*drumTrack);
            pump (80);
            check (session.tracks().size() == before, "drum test track removed");
            if (auto* first = session.tracks().getFirst())
                session.select (first, nullptr);
            main->showPanel (MainComponent::Panel::keyboard);
            pump (80);
            check (! kp.padsShown(), "and a synth track shows the keys again");
            main->showPanel (MainComponent::Panel::editor);
            pump (60);
        }
    }

    // 오토메이션: 도구를 고르면 리전 위에 곡선이 보이고, 톡 = 점 · 끌기 = 옮기기 · 두 번 톡/길게 = 지우기
    {
        using AP = Session::AutoParam;
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        main->setSize (1280, 820);
        pump (100);
        auto& area = main->tracksArea();
        auto& arr = main->arrange();
        arr.pointer().wheel (arr.getLocalBounds().getCentre().toFloat(), {}, 20.0f, 20.0f); // 맨 위·맨 앞으로
        pump (30);
        auto all = session.tracks();
        auto& t = *all[0];
        session.clearAutomation (t, AP::volume);
        area.automationButton().setToggleState (true, juce::sendNotificationSync);
        check (arr.mode() == ArrangeView::Mode::automation && area.automationParamButton().isVisible(),
               "the automation tool switches the tracks area to automation and shows the parameter chip");

        const auto clipsBefore = t.getClips().size();
        const auto lane = arr.pointFor (2.0, 0);
        tap (arr.pointer(), lane, K::touch);
        auto pts = session.automation (t, AP::volume);
        check (pts.size() == 2 && std::abs (pts[1].beat - 2.0) < 0.26, "tapping a lane in automation adds a point (plus the start anchor)");
        check (t.getClips().size() == clipsBefore, "regions are left alone in automation");

        tap (arr.pointer(), arr.pointFor (6.0, 0).translated (0.0f, 12.0f), K::touch);
        pts = session.automation (t, AP::volume);
        check (pts.size() == 3, "a second tap adds another point");

        const auto from = arr.automationPointPosition (0, 2);
        dragPath (arr.pointer(), from, from.translated (60.0f, -14.0f), K::touch);
        const auto after = session.automation (t, AP::volume);
        check (after.size() == 3 && after[2].beat > pts[2].beat + 0.2 && after[2].value > pts[2].value + 0.05f,
               "dragging a point moves it in time and value");
        snapshot ("automation-volume");

        // 빈 곳을 손가락으로 끌면 점이 생기지 않고 화면이 움직인다
        dragPath (arr.pointer(), arr.pointFor (10.0, 0), arr.pointFor (10.0, 0).translated (-80.0f, 0.0f), K::touch);
        check (session.automation (t, AP::volume).size() == 3, "dragging an empty lane scrolls instead of adding points");
        arr.pointer().wheel (arr.getLocalBounds().getCentre().toFloat(), {}, 20.0f, 20.0f);
        pump (30);

        tap (arr.pointer(), arr.automationPointPosition (0, 2), K::touch, 2);
        check (session.automation (t, AP::volume).size() == 2, "double-tapping a point removes it");

        area.chooseAutomation (AP::pan);
        pump (50);
        check (arr.automationParam() == AP::pan && session.automation (t, AP::pan).empty(), "the chip switches to pan automation");
        tap (arr.pointer(), arr.pointFor (3.0, 0), K::mouse);
        check (session.automation (t, AP::pan).size() == 2 && session.automation (t, AP::volume).size() == 2, "pan points are separate from volume points");
        session.clearAutomation (t, AP::pan);
        session.clearAutomation (t, AP::volume);
        area.chooseAutomation (AP::volume);
        pump (50);

        // 악기 파라미터도 같은 방식으로: 고른 트랙만 그 파라미터를 그린다
        te::AutomatableParameter* synthParam = nullptr;
        juce::String synthName;
        for (auto& target : session.automationTargets (t))
            if (target.plugin.isNotEmpty() && synthParam == nullptr)
            {
                synthParam = target.param;
                synthName = target.plugin + juce::String::fromUTF8 (" · ") + target.name;
            }
        if (check (synthParam != nullptr && session.automationTargets (t).size() > 2, "the track offers its instrument parameters for automation"))
        {
            session.select (&t, nullptr);
            arr.setAutomationTarget (t, synthParam);
            area.refreshAutomationChip();
            check (arr.autoParamFor (t) == synthParam && arr.automationTargetName (t) == synthName && area.automationParamButton().getButtonText() == synthName,
                   "choosing a plug-in parameter shows its name on the chip (" + synthName + ")");
            check (arr.autoParamFor (*all[1]) == session.volumeOrPanParam (*all[1], AP::volume), "other tracks keep showing volume");
            tap (arr.pointer(), arr.pointFor (2.0, 0), K::touch);
            check (session.automationFor (synthParam).size() == 2 && session.automation (t, AP::volume).empty() && synthParam->getCurve().getNumPoints() == 2,
                   "tapping the lane now adds points to that parameter, not to volume");
            check (session.automationTextFor (synthParam, 0.5f).isNotEmpty(), "the plug-in reads out the value (" + session.automationTextFor (synthParam, 0.5f) + ")");
            snapshot ("automation-plugin-param");
            session.clearAutomationFor (synthParam);
            area.chooseAutomation (AP::volume);
            check (arr.autoParamFor (t) == session.volumeOrPanParam (t, AP::volume), "choosing volume goes back to the fader for that track too");
        }

        // 쓰기 모드 칩: 읽기 / 터치 / 래치. 터치로 두고 재생 중에 믹서 페이더를 끌면 그 움직임이 곡선으로 남는다
        {
            using Mode = Session::AutoWriteMode;
            session.clearAutomation (t, AP::volume);
            area.resized();
            check (area.automationWriteButton().isVisible() && area.automationWriteButton().getButtonText() == juce::String::fromUTF8 ("읽기"),
                   "automation shows the write-mode chip, on Read to begin with");
            area.setAutomationWriteMode (Mode::touch);
            check (session.automationWriteMode() == Mode::touch && area.automationWriteButton().getButtonText() == juce::String::fromUTF8 ("터치"),
                   "choosing Touch sets the session's write mode");

            const auto loopWas = session.loopEnabled();
            session.setLoopEnabled (false);
            session.seek (4.0);
            session.togglePlay();
            auto* strip = main->mixer().strip (0);
            auto& fader = strip->fader();
            fader.onDragStart();
            check (session.isWritingAutomation (strip->volumeParam()), "grabbing a mixer fader while playing in Touch starts writing");
            // 지금 값에서 확실히 다른 값으로 (앞 시험이 남긴 값과 같으면 움직임이 아니므로)
            const auto target = (float) (fader.getValue() > -20.0 ? fader.getValue() - 12.0 : fader.getValue() + 12.0);
            const auto beforeMove = session.automationValueAt (t, AP::volume, 5.0);
            fader.setValue (target, juce::sendNotificationSync);
            session.seek (4.1);
            session.automationWriteTick();
            session.seek (6.0);
            session.automationWriteTick();
            fader.onDragEnd();
            check (! session.isWritingAnyAutomation(), "letting the fader go ends it");
            const auto written = session.automationValueAt (t, AP::volume, 5.0);
            const auto expected = strip->volumeParam()->valueRange.convertTo0to1 (te::decibelsToVolumeFaderPosition (target));
            check (std::abs (written - expected) < 0.01f && std::abs (written - beforeMove) > 0.05f && session.automation (t, AP::volume).size() >= 4
                       && std::abs (session.automationValueAt (t, AP::volume, 12.0) - beforeMove) < 0.01f,
                   "the fader move is on the volume curve (" + juce::String (written, 3) + " vs " + juce::String (expected, 3) + ")");
            snapshot ("automation-written");
            session.togglePlay();
            session.seek (0.0);
            session.setLoopEnabled (loopWas);

            area.trimButton().setToggleState (true, juce::sendNotificationSync);
            area.resized();
            check (area.automationWriteButton().isVisible(), "while a write mode is on, the chip stays visible in other tools too");
            area.setAutomationWriteMode (Mode::read);
            check (! area.automationWriteButton().isVisible(), "back on Read it hides outside automation");
            session.clearAutomation (t, AP::volume);
            area.automationButton().setToggleState (true, juce::sendNotificationSync);
        }
        area.trimButton().setToggleState (true, juce::sendNotificationSync);
        check (arr.mode() == ArrangeView::Mode::trim && ! area.automationParamButton().isVisible(), "back to trim hides the automation chip");
    }

    // 마커: 곡의 자리에 이름을 붙이고, 깃발을 톡하면 그 자리로 간다
    {
        main->setSize (1280, 820);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        auto& arr = main->arrange();
        arr.pointer().wheel (arr.getLocalBounds().getCentre().toFloat(), {}, 20.0f, 20.0f);
        pump (50);
        check (session.markers().empty() && ! session.seekToMarker (1), "a new project has no markers");
        const auto chorus = session.addMarker (8.0, "Chorus");
        const auto intro = session.addMarker (0.0, "Intro");
        const auto all = session.markers();
        check (all.size() == 2 && chorus == 0 && intro == 0 && all[0].name == "Intro" && all[1].name == "Chorus" && std::abs (all[1].beat - 8.0) < 1.0e-9,
               "markers are listed in song order");
        pump (60);
        const auto flag = arr.markerBounds (1);
        check (flag.getWidth() > 20.0f && flag.getY() < 20.0f && std::abs (flag.getX() - arr.pointFor (8.0, 0).x) < 1.5f, "a marker shows as a flag on the ruler at its bar");
        session.seek (2.0);
        tap (arr.pointer(), flag.getCentre(), K::touch);
        check (std::abs (session.positionBeats() - 8.0) < 0.01, "tapping a marker flag jumps there");
        check (session.seekToMarker (-1) && std::abs (session.positionBeats()) < 0.01 && session.seekToMarker (1) && std::abs (session.positionBeats() - 8.0) < 0.01,
               "previous / next marker moves the playhead between them");
        session.renameMarker (1, "Hook");
        session.moveMarker (1, 12.0);
        check (session.markers()[1].name == "Hook" && std::abs (session.markers()[1].beat - 12.0) < 1.0e-9, "markers can be renamed and moved");
        snapshot ("markers");
        session.undoManager().undo();
        check (std::abs (session.markers()[1].beat - 8.0) < 1.0e-9, "moving a marker can be undone");
        session.removeMarker (0);
        session.removeMarker (0);
        check (session.markers().empty(), "markers can be removed");
        session.seek (0.0);
    }

    // 낮은 화면 (폴드 커버 968x414, 가로 전용): 새 화면들이 들어가고 손가락이 닿는 크기를 지키는지
    {
        main->setSize (968, 414);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::keyboard);
        pump (150);
        auto& kp = main->keyboardPanel();
        kp.setSurface (KeyboardPanel::Surface::pads);
        pump (80);
        check (kp.pads().padBounds (0).getHeight() >= 20.0f && kp.modeButton().getBottom() <= kp.getHeight() && kp.modeButton().getHeight() >= 28,
               "drum pads and the mode button fit the fold cover screen (pad height " + juce::String (kp.pads().padBounds (0).getHeight(), 0) + ")");
        snapshot ("cover-drum-pads");
        kp.setSurface (KeyboardPanel::Surface::chords);
        pump (80);
        check (kp.chords().zoneBounds (0, 0).getHeight() >= 20.0f && kp.chords().zoneBounds (0, 1).getHeight() >= 24.0f,
               "chord strips keep touchable zones on the cover screen (" + juce::String (kp.chords().zoneBounds (0, 1).getHeight(), 0) + ")");
        snapshot ("cover-chord-strips");
        kp.setSurface (KeyboardPanel::Surface::keys);

        auto* dt = session.addBuiltInTrack ("drums");
        auto* clip = dt != nullptr ? session.createClip (*dt, 0.0, 4.0) : nullptr;
        if (clip != nullptr)
        {
            session.select (dt, clip);
            main->showPanel (MainComponent::Panel::editor);
            auto& ep = main->editorPanel();
            ep.setStepMode (true);
            pump (150);
            auto& grid = ep.stepGrid();
            check (grid.cellBounds (0, 0).getHeight() >= 24.0f && grid.visibleRows() >= 4 && grid.cellBounds (0, 15).getRight() <= (float) grid.getWidth() + 1.0f,
                   "the step grid keeps finger-sized rows on the cover screen (" + juce::String (grid.visibleRows()) + " rows of "
                       + juce::String (grid.cellBounds (0, 0).getHeight(), 0) + ")");
            grid.setStep (0, 0, true);
            grid.setStep (2, 4, true);
            snapshot ("cover-step-sequencer");
            ep.setStepMode (false);
        }
        if (dt != nullptr)
            session.deleteTrack (*dt);
        if (auto* first = session.tracks().getFirst())
            session.select (first, nullptr);
        main->setSize (1280, 820);
        main->showPanel (MainComponent::Panel::editor);
        pump (150);
    }

    //==========================================================================
    // Loop Grid: 트랙 화면 ↔ 격자. 빈 칸 두 번 톡 = 빈 루프, 칸 톡 = 틀기/멈추기, 장면 단추, 트랙 멈춤 단추
    {
        auto& area = main->tracksArea();
        auto& ll = area.liveLoops();
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        area.liveLoopsButton().setToggleState (true, juce::sendNotificationSync);
        pump (250);
        check (area.liveLoopsShown() && ll.isVisible() && ! main->arrange().isVisible() && settings::flag ("liveLoops")
                   && area.launchQuantisationButton().isVisible() && area.stopAllCellsButton().isVisible() && ! area.splitButton().isVisible(),
               "the Loop Grid button swaps the tracks area for the loop grid and its own tools");
        const auto rows = session.liveLoopTracks();
        int row = -1;
        for (int i = 0; i < rows.size(); ++i)
            if (! session.isAudioTrack (*rows[i]))
            {
                row = i;
                break;
            }
        check (rows.size() == session.tracks().size() && ll.cellBounds (0, 0).getWidth() >= 80.0f && ll.cellBounds (0, 0).getHeight() >= 56.0f,
               "every track has a row of finger-sized cells (" + juce::String (ll.cellBounds (0, 0).getWidth(), 0) + "x" + juce::String (ll.cellBounds (0, 0).getHeight(), 0) + ")");
        if (check (row >= 0, "an instrument track row in the grid"))
        {
            auto* t = rows[row];
            const auto wasSelected = session.selectedAnyClip();
            tap (ll.pointer(), ll.cellCentre (row, 1), K::touch, 2);
            auto* loop = dynamic_cast<te::MidiClip*> (session.cellClip (*t, 1));
            check (loop != nullptr && session.cellState (*t, 1) == Session::CellState::stopped && session.selectedAnyClip() == loop,
                   "double-tapping an empty cell makes an empty loop and opens it in the editor");
            if (loop != nullptr)
            {
                loop->getSequence().addNote (60, te::BeatPosition(), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
                loop->getSequence().addNote (64, te::BeatPosition::fromBeats (2.0), te::BeatDuration::fromBeats (1.0), 100, 0, nullptr);
            }
            pump (60);
            snapshot ("live-loops-grid");

            tap (ll.pointer(), ll.cellCentre (row, 1), K::touch);
            const auto launched = session.cellState (*t, 1);
            check (session.isPlaying() && (launched == Session::CellState::queued || launched == Session::CellState::playing) && session.selectedAnyClip() == loop,
                   "tapping a loop starts playback, queues it for the next bar and opens it in the editor");
            check (main->pianoRoll().playheadInClip() >= 0.0 && main->pianoRoll().playheadInClip() < 4.0, "the editor follows the loop, not the arrangement");
            snapshot ("live-loops-queued");
            tap (ll.pointer(), ll.cellCentre (row, 1), K::touch);
            check (session.cellState (*t, 1) == Session::CellState::stopped, "tapping it again before it starts cancels it");

            tap (ll.pointer(), ll.sceneButton (1).getCentre(), K::touch);
            const auto scene = session.cellState (*t, 1);
            check (scene == Session::CellState::queued || scene == Session::CellState::playing, "the scene button launches the scene's loops");
            tap (ll.pointer(), ll.trackStopButton (row).getCentre(), K::touch);
            check (session.cellState (*t, 1) == Session::CellState::stopped, "the track's stop button stops its loops");

            tap (ll.pointer(), ll.cellCentre (row, 1), K::touch);
            area.stopAllCellsButton().triggerClick();
            pump (50);
            check (session.cellState (*t, 1) == Session::CellState::stopped, "stop all stops every loop");
            area.backToArrangementButton().triggerClick();
            pump (60);
            check (! session.trackFollowsCells (*t), "back to the arrangement hands the tracks back to their regions");
            if (session.isPlaying())
                session.togglePlay();
            pump (30);

            // 끌면 격자가 움직인다 (장면이 많아 화면을 넘을 때)
            if (loop != nullptr)
                session.copyCellToCell (*loop, *t, 12);
            pump (40);
            const auto before = ll.cellBounds (0, 0);
            dragPath (ll.pointer(), ll.cellCentre (0, 3), ll.cellCentre (0, 3) - juce::Point<float> (200.0f, 0.0f), K::touch);
            check (session.liveLoopColumns() >= 14 && ll.cellBounds (0, 0).getX() < before.getX() - 100.0f && session.cellState (*rows[0], 3) == Session::CellState::empty
                       && ! session.isPlaying(),
                   "dragging scrolls the grid instead of launching (" + juce::String (before.getX() - ll.cellBounds (0, 0).getX(), 0) + " px)");
            dragPath (ll.pointer(), ll.cellCentre (0, 1), ll.cellCentre (0, 1) + juce::Point<float> (400.0f, 0.0f), K::touch);
            check (std::abs (ll.cellBounds (0, 0).getX() - before.getX()) < 0.5f, "and back");

            main->perform (Action::undo);
            main->perform (Action::undo);
            check (session.cellClip (*t, 1) == nullptr && session.cellClip (*t, 12) == nullptr, "undo takes the new loops back out");
            session.select (t, wasSelected);
        }
        area.liveLoopsButton().setToggleState (false, juce::sendNotificationSync);
        pump (200);
        check (! area.liveLoopsShown() && ! ll.isVisible() && main->arrange().isVisible() && ! settings::flag ("liveLoops") && area.splitButton().isVisible(),
               "and the same button goes back to the tracks view");
    }

    //==========================================================================
    // 코드 트랙: 눈금자 아래 줄. 빈 곳 톡 = 코드 고르기 시트, 코드 끌기 = 옮기기, 코드 톡 = 바꾸기·지우기
    {
        auto& arr = main->arrange();
        session.clearChords (0.0, 1.0e9);
        const auto top = arr.trackTopForTest (0);
        session.setChordTrackShown (true);
        pump (60);
        const auto laneH = arr.trackTopForTest (0) - top;
        check (arr.chordLaneVisible() && laneH >= 26.0f && arr.rulerHeightForTest() >= 30.0f,
               "the chord track shows as a lane under the ruler (" + juce::String (laneH, 0) + " px) and the tracks move down");

        tap (arr.pointer(), arr.chordLanePointFor (4.3), K::touch);
        pump (120);
        auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        auto* page = sheet != nullptr ? dynamic_cast<ChordPage*> (sheet->content()) : nullptr;
        if (check (page != nullptr, "tapping the empty lane opens the chord picker"))
        {
            page->rootButton (9).triggerClick();
            page->kindButton (chords::Quality::min7).triggerClick();
            page->bassButton (7).triggerClick();
            pump (40);
            const auto events = session.chordEvents();
            check (events.size() == 1 && std::abs (events[0].beat - 4.0) < 1.0e-6 && session.chordName (events[0].chord) == "Am7/G"
                       && page->soundingNotesForTest() >= 4,
                   "picking the root, kind and bass writes the chord at once and plays it (" + (events.empty() ? juce::String ("-") : session.chordName (events[0].chord)) + ")");
            page->rootBassButton().triggerClick();
            pump (20);
            snapshot ("chord-picker");
            page->doneButton().triggerClick();
            pump (400);
            check (main->overlay() == nullptr && session.chordEvents().size() == 1 && session.chordName (session.chordEvents()[0].chord) == "Am7", "done closes the picker");
            main->perform (Action::undo);
            check (session.chordEvents().empty(), "one undo takes back everything picked in that sheet");
            main->perform (Action::redo);
        }

        session.setChord (0.0, *chords::parse ("C"));
        session.setChord (8.0, *chords::parse ("F"));
        pump (40);
        snapshot ("chord-track");

        // 끌어서 옮기기
        dragPath (arr.pointer(), arr.chordLanePointFor (4.5), arr.chordLanePointFor (12.5), K::touch);
        pump (30);
        auto events = session.chordEvents();
        check (events.size() == 3 && std::abs (events[2].beat - 12.0) < 1.0e-6 && session.chordName (events[2].chord) == "Am7"
                   && session.chordName (events[1].chord) == "F",
               "dragging a chord moves it along the bars");
        main->perform (Action::undo);

        // 코드를 톡 = 바꾸기 시트 (지우기 단추가 있다)
        tap (arr.pointer(), arr.chordLanePointFor (0.5), K::touch);
        pump (120);
        sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        page = sheet != nullptr ? dynamic_cast<ChordPage*> (sheet->content()) : nullptr;
        if (check (page != nullptr && page->removeButton().isVisible() && page->chord() == *chords::parse ("C"), "tapping a chord opens it for changes"))
        {
            page->removeButton().triggerClick();
            pump (400);
            check (main->overlay() == nullptr && session.chordEvents().size() == 2 && session.chordIndexAt (0.5) == -1, "and it can be deleted there");
            main->perform (Action::undo);
        }

        // 길게 누르면 코드 트랙 메뉴
        const auto menus = arr.menusRequestedForTest();
        arr.pointer().down (0, ev (arr.chordLanePointFor (8.5), K::mouse, 1, juce::ModifierKeys (juce::ModifierKeys::popupMenuClickModifier)));
        arr.pointer().up (0, ev (arr.chordLanePointFor (8.5), K::mouse, 1, juce::ModifierKeys (juce::ModifierKeys::popupMenuClickModifier)));
        pump (60);
        check (arr.menusRequestedForTest() == menus + 1, "a long press on the lane opens the chord track menu");
        ui::dismissAllMenus();
        pump (60);

        session.clearChords (0.0, 1.0e9);
        session.setChordTrackShown (false);
        pump (60);
        check (! arr.chordLaneVisible() && std::abs (arr.trackTopForTest (0) - top) < 0.5f, "hiding the chord track gives the space back");
    }

    //==========================================================================
    // MIDI 배우기: 설정 → MIDI 컨트롤러 → 배우기 시작 → 위쪽 띠 → 화면의 페이더를 움직이고 CC → 이어짐 → 끝
    {
        session.clearMidiMappings();
        main->showSettingsMenu();
        pump (250);
        auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        if (check (sheet != nullptr, "(settings open)"))
        {
            sheet->push ("MIDI", std::make_unique<MidiAssignmentsPage> (session, [sheet] { sheet->close(); }));
            pump (120);
            auto* page = dynamic_cast<MidiAssignmentsPage*> (sheet->content());
            check (page != nullptr && page->rowsForTest() == 0, "the assignments page lists none yet");
            if (page != nullptr)
                page->learnButton().triggerClick();
            pump (450);
        }
        check (session.midiLearnActive() && main->overlay() == nullptr && main->midiLearnBanner().isVisible(),
               "learn closes the settings and shows a banner while the rest of the screen stays usable");
        auto* first = session.tracks()[0];
        const auto before = first->getVolumePlugin()->volParam->getCurrentNormalisedValue();
        session.setVolumeDb (*first, -9.0f, true); // 화면의 페이더처럼
        pump (200);
        snapshot ("midi-learn-banner");
        session.handleControllerMessage (juce::MidiMessage::controllerEvent (1, 74, 100));
        pump (80);
        check (session.midiMappings().size() == 1 && session.midiMappings()[0].controller == 74 && main->midiLearnBanner().isVisible(),
               "moving a fader and then a controller assigns it, and learning goes on for the next");
        main->midiLearnBanner().doneButton().triggerClick();
        pump (150);
        check (! session.midiLearnActive() && ! main->midiLearnBanner().isVisible(), "done ends learning");
        session.handleControllerMessage (juce::MidiMessage::controllerEvent (1, 74, 0));
        session.handleControllerMessage (juce::MidiMessage::controllerEvent (1, 74, 5));
        check (std::abs (first->getVolumePlugin()->volParam->getCurrentNormalisedValue() - 5.0f / 127.0f) < 0.01f, "the controller now moves that fader");
        main->perform (Action::undo); // 손잡이를 돌린 것 (한 단계)
        main->perform (Action::undo); // 할당
        check (session.midiMappings().empty(), "undo takes back the turn and then the assignment");
        main->perform (Action::undo); // 페이더
        check (std::abs (first->getVolumePlugin()->volParam->getCurrentNormalisedValue() - before) < 0.01f, "(and the fader)");
    }

    //==========================================================================
    // 사이드체인: 컴프레서 화면의 머리줄에 "사이드체인" 칩, 고르면 "SC: 트랙"
    {
        auto* target = session.tracks()[0];
        auto* source = session.tracks()[1];
        if (auto* comp = session.addEffect (*target, te::CompressorPlugin::xmlTypeName))
        {
            PluginDetailView view (session, *target, *comp, nullptr);
            view.setSize (900, 520);
            pump (40);
            check (view.sidechainButton().isVisible() && view.sidechainButton().getWidth() >= 90 && view.sidechainButton().getButtonText() == ui::u8 ("사이드체인"),
                   "a compressor shows a sidechain chip in its header");
            session.setSidechainSource (*comp, source);
            pump (400);
            check (view.sidechainButton().getButtonText() == ui::u8 ("SC: ") + source->getName(), "and it names the source track once chosen");
            main->perform (Action::undo);
            main->perform (Action::undo);
            pump (400);
            check (session.sidechainSource (*comp) == nullptr, "(undone)");
        }
        else
            check (false, "(a compressor on the first track)");
    }

    //==========================================================================
    // 흐름 점검: 사람이 손가락으로 하는 그대로 — + 로 트랙 추가, 헤더·리전·빈 레인·노트·칸·코드를 길게 눌러 메뉴에서 지우기,
    // 패널·시트를 들어갔다 뒤로 가기로 나오기. 하나하나 되돌리기까지.
    {
        auto& area = main->tracksArea();
        auto& arr = main->arrange();
        main->showPanel (MainComponent::Panel::editor);
        pump (150);
        const auto hold = [&] (PointerInput& in, juce::Point<float> p)
        {
            in.down (0, ev (p, K::touch));
            pump (PointerInput::longPressMs + 120);
            in.up (0, ev (p, K::touch));
            pump (60);
        };
        const auto menusNow = [&] { return (int) seenMenus.size(); };

        // + 단추: 트랙 추가 창이 뜨고, 소리를 고르면 폴더(묶음)가 아니라 트랙이 하나 생긴다 (창의 나머지는 UiTestFlows.h)
        {
            const auto before = session.tracks().size();
            area.addButton().triggerClick();
            pump (300);
            auto* addSheet = dynamic_cast<ui::Sheet*> (main->overlay());
            auto* addPage = addSheet != nullptr ? dynamic_cast<AddTrackPage*> (addSheet->content()) : nullptr;
            check (addPage != nullptr && addPage->numRows() > 0, "+ opens the add-track sheet");
            if (addPage != nullptr)
            {
                addPage->showGroup (sounds::PatchBank::get().categories()[0].id); // '최근' 의 맨 위는 앞 시험이 쓴 드럼 킷일 수 있다
                addPage->chooseRow (0);
            }
            pump (500);
            check (session.tracks().size() == before + 1 && ! session.isStack (*session.tracks().getLast()) && session.sound (*session.tracks().getLast()).isNotEmpty(),
                   "and it adds one ordinary track with a stock sound, not a folder");
            main->perform (Action::undo);
            pump (200);
            check (session.tracks().size() == before, "undo takes it away");
        }

        // 트랙 헤더를 길게: 메뉴 → 트랙 삭제 → 되돌리기
        {
            auto* t = session.duplicateTrack (*session.tracks()[0]); // 다른 시험이 붙잡은 트랙은 건드리지 않게 복제본으로
            pump (300);
            const auto rows = session.visibleTracks();
            const auto index = rows.indexOf (t);
            auto* header = index >= 0 ? arr.header (index) : nullptr;
            if (check (header != nullptr, "(a duplicated track's header)"))
            {
                const auto before = session.tracks().size();
                const auto shown = menusNow();
                hold (header->pointer(), header->getLocalBounds().toFloat().getCentre().withX (30.0f));
                check (menusNow() == shown + 1, "holding a track header opens its menu");
                check (pickFromMenu (ui::u8 ("트랙 삭제")), "the menu has 'delete track'");
                pump (300);
                check (session.tracks().size() == before - 1, "and it deletes the track");
                main->perform (Action::undo);
                pump (300);
                check (session.tracks().size() == before, "undo brings it back");
                if (auto* again = session.tracks().getLast())
                    session.deleteTrack (*again);
                pump (300);
            }
        }

        // 화면에 보이는 줄 하나 (앞 시험이 위아래로 굴려 두었을 수 있다)
        int visibleRow = -1;
        {
            const auto rows = session.visibleTracks();
            for (int i = 0; i < rows.size() && visibleRow < 0; ++i)
                if (! session.isStack (*rows[i]) && ! session.isAudioTrack (*rows[i]) && arr.trackTopForTest (i) > arr.rulerHeightForTest() + 4.0f
                    && arr.trackTopForTest (i) + 40.0f < (float) arr.getHeight())
                    visibleRow = i;
        }

        // 리전을 길게: 메뉴 → 삭제 → 되돌리기
        if (check (visibleRow >= 0, "(a track row on screen)"))
        {
            auto* t = session.visibleTracks()[visibleRow];
            const auto viewStart = arr.scrollBeats();
            auto* c = session.createClip (*t, std::ceil (viewStart) + 1.0, 2.0);
            pump (60);
            arr.finishMotionForTest();
            if (check (c != nullptr, "(a region in view)"))
            {
                const auto before = t->getClips().size();
                const auto shown = menusNow();
                hold (arr.pointer(), arr.pointFor (session.clipStartBeat (*c) + 0.5, visibleRow));
                check (menusNow() == shown + 1, "holding a region opens its menu");
                juce::StringArray texts;
                for (auto& e : entriesOf (lastMenu()))
                    texts.add (e.text);
                check (texts.contains (ui::u8 ("삭제")) && texts.contains (ui::u8 ("이름 바꾸기…")), "the region menu offers rename and delete (" + juce::String (texts.size()) + " items)");
                check (pickFromMenu (ui::u8 ("삭제")), "(pick delete)");
                pump (100);
                check (t->getClips().size() == before - 1, "and it deletes the region");
                main->perform (Action::undo);
                pump (100);
                check (t->getClips().size() == before, "undo brings it back");
                main->perform (Action::undo); // 만든 리전도
                pump (60);
            }

            // 빈 레인을 길게 눌렀다 떼면: 트랙 메뉴 → 여기에 새 리전
            const auto before = t->getClips().size();
            const auto shown = menusNow();
            const auto emptyAt = arr.pointFor (0.0, visibleRow).withX ((float) arr.getWidth() - 30.0f); // 화면 오른쪽 끝 (곡이 끝난 뒤)
            arr.setScrollBeatsForTest (session.songLengthBeats() + 4.0);
            pump (40);
            hold (arr.pointer(), emptyAt);
            juce::StringArray texts;
            for (auto& e : entriesOf (lastMenu()))
                texts.add (e.text);
            if (menusNow() == shown + 1 && texts.contains (ui::u8 ("삭제")))
                check (false, "(the empty-lane hold landed on a region)");
            else
            {
                check (menusNow() == shown + 1 && pickFromMenu (ui::u8 ("여기에 새 리전")),
                       "holding an empty lane offers a new region there (" + texts.joinIntoString (" | ") + ")");
                pump (100);
                check (t->getClips().size() == before + 1, "and makes one");
                main->perform (Action::undo);
                pump (100);
            }
        }

        // 피아노 롤의 노트를 길게: 메뉴 → 삭제
        {
            auto* t = session.tracks()[1];
            auto* clip = dynamic_cast<te::MidiClip*> (t->getClips().getFirst());
            if (check (clip != nullptr && clip->getSequence().getNumNotes() > 0, "(a region with notes in the editor)"))
            {
                session.select (t, clip);
                main->showPanel (MainComponent::Panel::editor);
                pump (200);
                auto* n = clip->getSequence().getNotes().getFirst();
                const auto notes = clip->getSequence().getNumNotes();
                const auto shown = menusNow();
                hold (roll.pointer(), roll.pointFor (n->getStartBeat().inBeats() + n->getLengthBeats().inBeats() * 0.4, n->getNoteNumber()));
                check (menusNow() == shown + 1, "holding a note opens its menu");
                check (pickFromMenu (ui::u8 ("삭제")) && clip->getSequence().getNumNotes() == notes - 1, "and delete there removes the note");
                main->perform (Action::undo);
                check (clip->getSequence().getNumNotes() == notes, "undo puts it back");
            }
        }

        // Loop Grid 칸을 길게: 메뉴 → 지우기, 그리고 트랙 화면으로 나오기
        {
            area.liveLoopsButton().setToggleState (true, juce::sendNotificationSync);
            pump (200);
            auto& ll = area.liveLoops();
            const auto rows = session.liveLoopTracks();
            int row = -1;
            for (int i = 0; i < rows.size() && row < 0; ++i)
                if (! session.isAudioTrack (*rows[i]))
                    row = i;
            if (check (row >= 0, "(an instrument row in the grid)"))
            {
                session.createCellLoop (*rows[row], 2, 4.0);
                pump (60);
                const auto shown = menusNow();
                hold (ll.pointer(), ll.cellCentre (row, 2));
                check (menusNow() == shown + 1 && pickFromMenu (ui::u8 ("지우기")) && session.cellClip (*rows[row], 2) == nullptr,
                       "holding a loop cell offers delete and it works");
                main->perform (Action::undo);
                check (session.cellClip (*rows[row], 2) != nullptr, "undo puts the loop back");
                main->perform (Action::undo);
            }
            area.liveLoopsButton().setToggleState (false, juce::sendNotificationSync);
            pump (200);
            check (arr.isVisible() && ! ll.isVisible(), "and the tracks view comes back");
        }

        // 코드 줄의 코드를 길게: 메뉴 → 지우기
        {
            session.setChord (0.0, *chords::parse ("C"));
            pump (80);
            const auto shown = menusNow();
            hold (arr.pointer(), arr.chordLanePointFor (0.5));
            check (menusNow() == shown + 1 && pickFromMenu (ui::u8 ("지우기")) && session.chordEvents().empty(), "holding a chord offers delete and it works");
            main->perform (Action::undo);
            session.clearChords (0.0, 1.0e9);
            session.setChordTrackShown (false);
            pump (80);
        }

        // 믹서 스트립 이름을 길게: 트랙 메뉴 (삭제까지)
        {
            main->showPanel (MainComponent::Panel::mixer);
            pump (300);
            auto& mixer = main->mixer();
            auto* strip = mixer.numStrips() > 0 ? mixer.strip (0) : nullptr;
            if (check (strip != nullptr, "(a mixer strip)"))
            {
                const auto shown = menusNow();
                const auto p = strip->nameArea().getCentre().toFloat();
                const auto me = [&] (juce::Point<float> at)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                             strip, strip, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
                };
                strip->mouseDown (me (p));
                pump (PointerInput::longPressMs + 150);
                strip->mouseUp (me (p));
                juce::StringArray texts;
                for (auto& e : entriesOf (lastMenu()))
                    texts.add (e.text);
                check (menusNow() == shown + 1 && texts.contains (ui::u8 ("트랙 삭제")) && texts.contains (ui::u8 ("트랙 복제")),
                       "holding a mixer strip's name opens the track menu (" + juce::String (menusNow() - shown) + ": " + texts.joinIntoString (" | ") + ")");
                ui::dismissAllMenus();
                pump (100);
            }
        }

        // 패널·옆 칸: 들어갔다가 뒤로 가기로 하나씩 나오면 처음 화면
        {
            while (main->backPressed())
                pump (250);
            check (main->homeShown(), "backing out of everything ends on the home screen");
            main->closeHome(); // 작업 화면으로 돌아와서 패널을 하나씩
            pump (250);
            const auto fullTracks = main->tracksArea().getBounds();
            for (auto panel : { MainComponent::Panel::editor, MainComponent::Panel::plugins, MainComponent::Panel::mixer, MainComponent::Panel::keyboard })
            {
                main->showPanel (panel);
                pump (300);
                const auto opened = main->currentPanel() == panel;
                main->backPressed();
                pump (350);
                check (opened && main->currentPanel() == MainComponent::Panel::none && main->tracksArea().getBounds() == fullTracks,
                       "panel " + juce::String ((int) panel) + " opens and back closes it, leaving the same layout");
            }
            for (auto side : { MainComponent::Side::browser, MainComponent::Side::inspector })
            {
                main->showSide (side);
                pump (300);
                main->backPressed();
                pump (350);
                check (main->tracksArea().getBounds() == fullTracks, "side " + juce::String ((int) side) + " opens and back closes it");
            }
        }

        // 시트: 설정 → 안쪽 페이지 → 뒤로 → 뒤로 = 닫힘. 코드 고르기·템포 시트도
        {
            main->showSettingsMenu();
            pump (250);
            if (auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay()))
            {
                sheet->push ("MIDI", std::make_unique<MidiAssignmentsPage> (session, [sheet] { sheet->close(); }));
                pump (150);
                main->backPressed();
                pump (250);
                check (main->overlay() != nullptr && dynamic_cast<MidiAssignmentsPage*> (sheet->content()) == nullptr, "back from an inner settings page returns to settings");
                main->backPressed();
                pump (400);
            }
            check (main->overlay() == nullptr, "and back again closes settings");
            for (int which = 0; which < 2; ++which)
            {
                if (which == 0)
                    main->showTempoTrack();
                else
                    main->showChordSheet (0.0, -1);
                pump (250);
                const auto opened = main->overlay() != nullptr;
                main->backPressed();
                pump (400);
                check (opened && main->overlay() == nullptr && session.chordEvents().empty(),
                       juce::String (which == 0 ? "tempo" : "chord") + " sheet opens and back closes it without changing anything");
            }
        }
        main->showPanel (MainComponent::Panel::editor);
        pump (200);
    }

    //==========================================================================
    // 자유 버스: 인스펙터 → 버스 센드 시트 → + 새 버스 → 보내기 → 이펙트 열기 (플러그인 화면), 믹서에 버스 스트립, 길게 눌러 지우기
    {
        auto* t = session.tracks()[0];
        session.select (t, nullptr);
        main->showSide (MainComponent::Side::inspector);
        pump (250);
        check (main->inspector().moreSendsButton().isVisible(), "the inspector has a bus sends button");
        main->inspector().moreSendsButton().triggerClick();
        pump (250);
        auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        auto* page = sheet != nullptr ? dynamic_cast<BusSendsPage*> (sheet->content()) : nullptr;
        if (check (page != nullptr && page->rowCount() >= 2, "it opens the sends sheet with reverb and delay"))
        {
            const auto rowsBefore = page->rowCount();
            const auto busesBefore = session.buses().size();
            page->addButton().triggerClick();
            pump (350);
            check (page->rowCount() == rowsBefore + 1 && session.buses().size() == busesBefore + 1, "+ new bus adds a row");
            const auto row = page->rowCount() - 1;
            const auto made = page->busOfRow (row);
            page->sendSlider (row).setValue (40.0, juce::sendNotificationSync);
            check (std::abs (session.busSend (*t, made) - 0.4f) < 0.01f, "the slider sends the track to it");
            snapshot ("bus-sends");
            page->openButton (row).triggerClick();
            pump (450);
            check (main->overlay() == nullptr && main->currentPanel() == MainComponent::Panel::plugins && session.selectedTrack() == session.bus (made),
                   "its effects button opens the bus in the plug-ins area");
            main->showPanel (MainComponent::Panel::mixer);
            pump (300);
            auto& mixer = main->mixer();
            ChannelStrip* strip = nullptr;
            for (int i = 0; i < mixer.numBusStrips(); ++i)
                if (mixer.busStrip (i)->track() == session.bus (made))
                    strip = mixer.busStrip (i);
            if (check (strip != nullptr, "the mixer shows the new bus strip"))
            {
                snapshot ("mixer-buses");
                const auto shown = (int) seenMenus.size();
                const auto p = strip->nameArea().getCentre().toFloat();
                const auto me = [&] (juce::Point<float> at)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                             strip, strip, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
                };
                strip->mouseDown (me (p));
                pump (PointerInput::longPressMs + 150);
                strip->mouseUp (me (p));
                check ((int) seenMenus.size() == shown + 1 && pickFromMenu (ui::u8 ("버스 지우기")) && session.bus (made) == nullptr
                           && session.busSend (*t, made) == 0.0f,
                       "holding the bus strip offers delete, which removes the bus and its sends");
                main->perform (Action::undo);
                pump (300);
                check (session.bus (made) != nullptr, "undo brings it back");
                session.deleteBus (made);
                pump (300);
            }
        }
        main->showPanel (MainComponent::Panel::editor);
        main->showSide (MainComponent::Side::none);
        pump (250);
    }

    //==========================================================================
    // 손가락 자리 (TouchMargin): 작은 M 단추 바로 왼쪽을 눌러도 M 이 눌리고, 옆의 진짜 부품(볼륨)은 가로채지 않는다
    {
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::none);
        main->showPanel (MainComponent::Panel::editor);
        main->tracksArea().setLiveLoopsShown (false); // 트랙 화면으로 (Loop Grid 가 열려 있으면 트랙 머리가 숨는다)
        main->arrange().setHeadersFolded (false);
        main->arrange().scrollToTrackForTest (0);
        main->arrange().finishMotionForTest();
        pump (500); // 1/3초마다 붙는다
        auto* header = main->arrange().header (0);
        auto* track = session.visibleTracks()[0];
        juce::String why;
        for (juce::Component* c = header != nullptr ? (juce::Component*) &header->muteButton() : nullptr; c != nullptr; c = c->getParentComponent())
            if (! c->isVisible())
                why << juce::String (typeid (*c).name()).fromLastOccurrenceOf ("pd", false, false) << " hidden; ";
        if (check (header != nullptr && track != nullptr && why.isEmpty() && header->muteButton().getWidth() > 0,
                   "(a track header with M on screen " + why + ")"))
        {
            auto& mute = header->muteButton();
            const auto left = header->getLocalPoint (&mute, juce::Point<int> (-5, mute.getHeight() / 2));
            auto* hit = header->getComponentAt (left);
            auto* margin = dynamic_cast<ui::TouchMargin*> (hit);
            check (margin != nullptr && margin->target() == &mute, "5px left of M lands on M's finger margin");
            const auto touchArea = ui::TouchMargin::touchBoundsOf (mute);
            check (touchArea.getWidth() >= 44 && touchArea.getHeight() >= 40,
                   "M's touch area is finger sized (" + juce::String (touchArea.getWidth()) + "x" + juce::String (touchArea.getHeight()) + " for a "
                       + juce::String (mute.getWidth()) + "x" + juce::String (mute.getHeight()) + " button)");
            if (margin != nullptr)
            {
                const auto wasMuted = track->isMuted (false);
                const auto p = margin->getLocalPoint (header, left).toFloat();
                const auto& src = juce::Desktop::getInstance().getMainMouseSource();
                const auto now = juce::Time::getCurrentTime();
                const juce::MouseEvent down (src, p, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, margin, margin, now, p, now, 1, false);
                const juce::MouseEvent up (src, p, juce::ModifierKeys(), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, margin, margin, now, p, now, 1, false);
                margin->mouseDown (down);
                margin->mouseUp (up);
                pump (100);
                check (track->isMuted (false) != wasMuted, "a tap on the margin toggles M");
                session.setMute (*track, wasMuted);
            }
            // 볼륨 슬라이더 위는 볼륨 (M 의 손가락 자리가 덮어도)
            auto& volume = header->volumeSlider();
            if (volume.isVisible() && volume.getWidth() > 0)
            {
                const auto onVolume = header->getLocalPoint (&volume, juce::Point<int> (volume.getWidth() / 2, volume.getHeight() / 2));
                check (header->getComponentAt (onVolume) == &volume, "touching the volume slider still gets the slider");
            }
        }
    }

    //==========================================================================
    // Pulse Band: + → 밴드 → 드러머를 고르면 드럼 트랙과 연주한 리전이 생기고 설정 시트가 열린다.
    // 스타일 · 복잡도 · 필인 · 다르게 연주가 리전을 바로 바꾸고, 리전 메뉴에서 다시 열린다
    {
        main->showPanel (MainComponent::Panel::editor);
        pump (200);
        auto& area = main->tracksArea();
        const auto tracksBefore = session.tracks().size();
        const auto shown = (int) seenMenus.size();
        area.addButton().triggerClick();
        pump (300);
        if (auto* addSheet = dynamic_cast<ui::Sheet*> (main->overlay()))
            if (auto* addPage = dynamic_cast<AddTrackPage*> (addSheet->content()))
                addPage->tile (3)->onClick();
        pump (400);
        bool pickedDrummer = false;
        if ((int) seenMenus.size() == shown + 1)
        {
            auto menu = lastMenu();
            ui::dismissAllMenus();
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next() && ! pickedDrummer;)
                if (it.getItem().text.startsWith (ui::u8 ("Pulse Band 드러머")) && it.getItem().action != nullptr)
                {
                    it.getItem().action();
                    pickedDrummer = true;
                }
        }
        check (pickedDrummer, "the band tile offers the Pulse Band drummer");
        pump (700);
        auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
        auto* page = sheet != nullptr ? dynamic_cast<SessionPlayerPage*> (sheet->content()) : nullptr;
        te::MidiClip* clip = nullptr;
        if (session.tracks().size() == tracksBefore + 1)
            for (auto* c : session.tracks().getLast()->getClips())
                if (session.isSessionPlayer (*c))
                    clip = dynamic_cast<te::MidiClip*> (c);
        if (check (page != nullptr && clip != nullptr && clip->getSequence().getNumNotes() > 20,
                   "it adds a drum track with a played region and opens the player sheet"))
        {
            snapshot ("session-player");
            const auto notes = [&] { return clip->getSequence().getNumNotes(); };
            const auto simpleCount = [&] { page->complexitySlider().setValue (0.1, juce::sendNotificationSync); return notes(); }();
            page->complexitySlider().setValue (0.95, juce::sendNotificationSync);
            check (notes() > simpleCount, "the complexity slider plays more notes (" + juce::String (simpleCount) + " → " + juce::String (notes()) + ")");
            page->styleControl().setSelected (4, juce::sendNotification);
            pump (100);
            check (session.playerSettings (*clip)->style == 4 && clip->getName().contains ("House"), "picking a style replays it in that style");
            const auto before = session.playerSettings (*clip)->seed;
            page->againButton().triggerClick();
            pump (100);
            check (session.playerSettings (*clip)->seed != before, "play differently changes the take");
            page->fillsToggle().triggerClick();
            pump (100);
            check (! session.playerSettings (*clip)->fills, "the fills switch turns fills off");
            main->perform (Action::undo);
            pump (500);
            check (session.playerSettings (*clip)->fills && page->fillsToggle().getToggleState(), "undo turns them back on and the sheet follows");
            main->backPressed();
            pump (400);

            // 리전을 길게 누른 메뉴에서 다시 연다
            const auto menus = (int) seenMenus.size();
            auto& arrange = main->arrange();
            const auto row = session.visibleTracks().indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            arrange.setScrollBeatsForTest (juce::jmax (0.0, session.clipStartBeat (*clip) - 1.0));
            arrange.scrollToTrackForTest (row);
            pump (100);
            arrange.finishMotionForTest();
            {
                const auto p = arrange.pointFor (session.clipStartBeat (*clip) + 1.5, row);
                arrange.pointer().down (0, ev (p, K::touch));
                pump (PointerInput::longPressMs + 120);
                arrange.pointer().up (0, ev (p, K::touch));
                pump (100);
            }
            check ((int) seenMenus.size() == menus + 1 && pickFromMenu (ui::u8 ("플레이어 설정")), "the region menu has player settings");
            pump (300);
            sheet = dynamic_cast<ui::Sheet*> (main->overlay());
            check (sheet != nullptr && dynamic_cast<SessionPlayerPage*> (sheet->content()) != nullptr, "which opens the sheet again");
            main->backPressed();
            pump (400);

            // 리전을 늘리면 이어서 연주한다
            const auto len = session.clipLengthBeats (*clip);
            const auto beforeNotes = notes();
            session.resizeClip (*clip, len + 8.0);
            check (notes() > beforeNotes, "lengthening the region plays on into the new bars");
        }
        while (session.tracks().size() > tracksBefore)
            session.deleteTrack (*session.tracks().getLast());
        pump (300);
    }

    //==========================================================================
    // 오디오 리전 편집기 + Flex: 오디오 리전을 고르면 에디터가 파형으로 바뀌고, Flex 를 켜고 트랜지언트를 끌면 옮겨진다
    {
        const auto wav = folder.getChildFile ("ui-clicks.wav");
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
            auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
            juce::AudioBuffer<float> b (1, 44100 * 4);
            b.clear();
            for (int k = 1; k < 8; ++k)
                for (int i = 0; i < 441; ++i)
                    b.setSample (0, k * 22050 + i, 0.8f * std::sin (juce::MathConstants<float>::twoPi * 1000.0f * (float) i / 44100.0f));
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        juce::FileInputStream in (wav);
        auto* clip = session.importAudio (in, "ui-clicks.wav", 0.0, nullptr);
        if (check (clip != nullptr, "(an audio region of clicks)"))
        {
            session.setClipFollowsTempo (*clip, false);
            session.select (dynamic_cast<te::AudioTrack*> (clip->getTrack()), clip);
            main->showPanel (MainComponent::Panel::editor);
            pump (300);
            auto& ep = main->editorPanel();
            auto& ae = ep.audioEditor();
            check (ep.audioMode() && ae.isVisible() && ! main->pianoRoll().isVisible() && ae.clip() == clip,
                   "selecting an audio region turns the editor into its waveform");
            snapshot ("audio-editor");
            ae.flexButton().triggerClick();
            pump (60);
            check (session.clipFlexOn (*clip), "the TimeBend button turns flex on");
            const auto from = ae.transientPoint (2); // 1.5초의 딸깍
            const auto to = from.translated (60.0f, 0.0f);
            dragPath (ae.pointer(), from, to, K::touch);
            pump (60);
            const auto markers = session.flexMarkers (*clip);
            check (markers.size() == 3 && std::abs (markers[1].sourceSeconds - 1.5) < 0.02 && markers[1].warpSeconds > 1.6,
                   "dragging a transient makes a marker and moves it ("
                       + (markers.size() == 3 ? juce::String (markers[1].sourceSeconds, 2) + " -> " + juce::String (markers[1].warpSeconds, 2) : juce::String ((int) markers.size())) + ")");
            snapshot ("audio-editor-flex");
            main->perform (Action::undo);
            check (session.flexMarkers (*clip).size() == 2, "one undo takes the drag and the new marker back");
            tap (ae.pointer(), ae.transientPoint (4).translated (5.0f, 0.0f), K::touch);
            check (session.flexMarkers (*clip).size() == 3 && std::abs (session.flexMarkers (*clip)[1].warpSeconds - 2.5) < 0.02,
                   "tapping near a transient puts a marker right on it");
            const auto shown = (int) seenMenus.size();
            const auto handle = ae.markerHandle (1);
            ae.pointer().down (0, ev (handle, K::touch));
            pump (PointerInput::longPressMs + 120);
            ae.pointer().up (0, ev (handle, K::touch));
            check ((int) seenMenus.size() == shown + 1 && pickFromMenu (ui::u8 ("마커 지우기")) && session.flexMarkers (*clip).size() == 2,
                   "holding a marker offers delete");
            session.deleteClip (*clip);
            pump (200);
            check (! ep.audioMode(), "and the editor goes back to the piano roll");
        }
    }

    // 음높이 편집: 노래한 줄 (A3 · C4+30센트 · E4) → 음높이 단추 → 음 막대 셋 → 가운데 막대를 끌어 2 반음 위로 → 되돌리기 → 반음에 맞추기
    {
        const auto wav = folder.getChildFile ("ui-voice.wav");
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
            auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
            juce::AudioBuffer<float> b (1, (int) (44100 * 2.2));
            b.clear();
            for (auto [start, length, midi] : { std::tuple<double, double, double> { 0.2, 0.5, 57.0 }, { 0.75, 0.5, 60.3 }, { 1.3, 0.6, 64.0 } })
            {
                double phase = 0.0;
                const auto f0 = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
                for (int i = 0; i < (int) (length * 44100); ++i)
                {
                    const auto t = i / 44100.0;
                    phase += juce::MathConstants<double>::twoPi * f0 / 44100.0;
                    const auto env = juce::jmin (1.0, t / 0.02) * juce::jmin (1.0, (length - t) / 0.03);
                    b.setSample (0, (int) (start * 44100) + i, (float) (env * 0.3 * (std::sin (phase) + 0.5 * std::sin (2 * phase))));
                }
            }
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        juce::FileInputStream in (wav);
        auto* clip = session.importAudio (in, "ui-voice.wav", 0.0, nullptr);
        if (check (clip != nullptr, "(a sung line)"))
        {
            session.setClipFollowsTempo (*clip, false);
            session.select (dynamic_cast<te::AudioTrack*> (clip->getTrack()), clip);
            main->showPanel (MainComponent::Panel::editor);
            pump (300);
            auto& ae = main->editorPanel().audioEditor();
            ae.pitchButton().triggerClick();
            for (int i = 0; i < 100 && ! ae.notesReady(); ++i)
                pump (50);
            check (ae.pitchMode() && ae.notesReady() && ae.numNotes() == 3, "the pitch button shows the three sung notes as bars (" + juce::String (ae.numNotes()) + ")");
            snapshot ("audio-editor-pitch");
            if (ae.numNotes() == 3)
            {
                const auto original = clip->getAudioFile().getFile();
                const auto from = ae.noteBounds (1).getCentre();
                const auto to = from.translated (0.0f, -ae.pixelsPerSemitone() * 1.8f);
                dragPath (ae.pointer(), from, to, K::touch);
                pump (100);
                check (clip->getAudioFile().getFile() != original && std::abs (ae.note (1).midi - 62.0f) < 0.1f,
                       "dragging the middle note up lands it right on D4 (" + juce::String (ae.note (1).midi, 2) + ")");
                for (int i = 0; i < 100 && ! ae.notesReady(); ++i)
                    pump (50);
                snapshot ("audio-editor-pitch-moved");
                main->perform (Action::undo);
                pump (100);
                check (clip->getAudioFile().getFile() == original, "one undo puts the recording back");
                ae.correctButton().triggerClick();
                for (int i = 0; i < 100 && ! ae.notesReady(); ++i)
                    pump (50);
                check (ae.numNotes() == 3 && std::abs (ae.note (1).cents()) < 6.0f, "'반음에 맞추기' pulls the sharp note onto C4 (" + juce::String (ae.numNotes() == 3 ? ae.note (1).cents() : 99.0f, 0) + " cents)");
            }
            ae.pitchButton().triggerClick();
            session.deleteClip (*clip);
            pump (200);
        }
    }

    // 테이크 쓸어 고르기: 테이크 셋 녹음 → 편집기 '테이크' → 줄 셋 → 테이크 1 줄을 2~3박 쓸기 → 그 구간만 테이크 1
    {
        const auto wav = folder.getChildFile ("ui-takes.wav");
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
            auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16));
            juce::AudioBuffer<float> b (1, 44100 * 6);
            for (int k = 0; k < 3; ++k)
                for (int i = 0; i < 88200; ++i)
                    b.setSample (0, k * 88200 + i, (0.2f + 0.2f * (float) k) * std::sin (juce::MathConstants<float>::twoPi * (220.0f + 110.0f * (float) k) * (float) i / 44100.0f)
                                                       * (0.6f + 0.4f * std::sin ((float) i / 2000.0f * (float) (k + 1))));
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        juce::FileInputStream in (wav);
        auto* clip = session.importAudio (in, "ui-takes.wav", 0.0, nullptr);
        if (check (clip != nullptr, "(a recording with three takes)"))
        {
            session.setClipFollowsTempo (*clip, false);
            const auto spb = 60.0 / session.bpm();
            clip->state.setProperty ("pdTakeBase", 0.0, nullptr);
            clip->state.setProperty ("pdTakeLen", 2.0, nullptr);
            clip->state.setProperty ("pdTakeCount", 3, nullptr);
            clip->state.setProperty ("pdTake", 2, nullptr);
            clip->setPosition ({ { te::TimePosition(), te::TimePosition::fromSeconds (2.0) }, te::TimeDuration::fromSeconds (4.0) });
            // 녹음이 끝나 테이크가 생기면 리전을 다시 고른다 (시험 창은 화면에 안 떠서 편집기의 0.5초 다시 보기가 돌지 않는다)
            session.select (dynamic_cast<te::AudioTrack*> (clip->getTrack()), nullptr);
            session.select (dynamic_cast<te::AudioTrack*> (clip->getTrack()), clip);
            auto& ae = main->editorPanel().audioEditor();
            main->showPanel (MainComponent::Panel::editor);
            pump (200);
            check (ae.takesButton().isVisible(), "a region with takes shows the takes button");
            ae.takesButton().triggerClick();
            pump (100);
            snapshot ("audio-editor-takes");
            const auto lane = ae.laneBounds (0);
            const auto beats = 2.0 / spb;
            const auto from = juce::Point<float> (ae.beatToX (beats * 0.25), lane.getCentreY());
            const auto to = juce::Point<float> (ae.beatToX (beats * 0.5), lane.getCentreY());
            dragPath (ae.pointer(), from, to, K::touch);
            pump (100);
            juce::StringArray takes;
            for (auto* p : session.takeGroup (*clip))
                takes.add (juce::String (session.clipTake (*p) + 1));
            check (takes.joinIntoString (" ") == "3 1 3", "sweeping the take 1 lane picks take 1 for that stretch only (" + takes.joinIntoString (" ") + ")");
            snapshot ("audio-editor-takes-comped");
            main->perform (Action::undo);
            pump (100);
            check (session.takeGroup (*clip).size() == 1, "one undo puts the region back whole");
            ae.takesButton().triggerClick();
            session.deleteClip (*clip);
            pump (200);
        }
    }

    // 마스터링 도우미: 믹서 마스터의 "마스터링" → 시트 → 듣고 맞추기 → 마스터에 Pulse Master, 결과 · 손보기 슬라이더
    {
        const auto wav = folder.getChildFile ("ui-mix.wav");
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
            auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (16));
            juce::AudioBuffer<float> b (2, 44100 * 8);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const auto t = (float) i / 44100.0f;
                const auto beat = std::fmod (t, 0.5f);
                const auto kick = std::sin (juce::MathConstants<float>::twoPi * 60.0f * beat) * std::exp (-beat * 8.0f);
                const auto pad = 0.15f * (std::sin (juce::MathConstants<float>::twoPi * 220.0f * t) + std::sin (juce::MathConstants<float>::twoPi * 330.0f * t));
                b.setSample (0, i, 0.08f * (kick + pad));
                b.setSample (1, i, 0.08f * (kick + pad * 0.8f));
            }
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        juce::FileInputStream in (wav);
        auto* clip = session.importAudio (in, "ui-mix.wav", 0.0, nullptr);
        if (check (clip != nullptr, "(a quiet mix for mastering)"))
        {
            main->showPanel (MainComponent::Panel::mixer);
            pump (200);
            auto& button = main->mixer().masterStrip().masteringButton();
            check (button.isVisible() && button.getWidth() >= 44 && button.getHeight() >= 32, "the master strip has a Mastering button (" + juce::String (button.getWidth()) + "x" + juce::String (button.getHeight()) + ")");
            button.triggerClick();
            pump (150);
            auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
            ui::Scroller* scroller = nullptr;
            if (sheet != nullptr)
                for (auto* c : sheet->getChildren())
                    if (auto* sc = dynamic_cast<ui::Scroller*> (c); sc != nullptr && sc->isVisible())
                        scroller = sc;
            auto* page = scroller != nullptr ? dynamic_cast<MasteringPage*> (&scroller->form()) : nullptr;
            check (page != nullptr && sheet->title() == juce::String::fromUTF8 ("마스터링 도우미"), "it opens the mastering assistant");
            if (page != nullptr)
            {
                check (! page->knob (1).isEnabled(), "before listening there is nothing to tweak");
                snapshot ("mastering-before");
                // 멈추면 곡은 그대로다
                const auto covered = [&]
                {
                    for (auto* c : main->getChildren())
                        if (dynamic_cast<ProgressCard*> (c) != nullptr)
                            return true;
                    return false;
                };
                const auto untilDone = [&]
                {
                    for (int i = 0; i < 1200 && ! page->runButton().isEnabled(); ++i)
                        pump (25);
                };
                page->runButton().onClick();
                const auto coveredThen = covered();
                main->backPressed();
                untilDone();
                check (coveredThen && ! covered() && page->lastPlan().stopped && session.masterChainPlugin() == nullptr && main->overlay() == sheet, "back stops the listening, and nothing is changed: " + page->loudnessText());
                page->runButton().onClick();
                untilDone();
                pump (100);
                const auto& plan = page->lastPlan();
                check (plan.ok && std::abs (plan.afterLufs + 14.0f) < 0.8f && plan.afterPeakDb <= -0.8f,
                       "listen & match: " + page->loudnessText());
                auto* proc = MasteringPage::processorOf (session.masterChainPlugin());
                check (proc != nullptr && page->knob (0).isEnabled() && std::abs ((float) page->knob (0).getValue() - proc->input().get()) < 0.1f,
                       "Pulse Master is on the master and the sliders show its values");
                page->knob (1).setValue (2.0, juce::sendNotificationSync);
                check (proc != nullptr && std::abs (proc->low().get() - 2.0f) < 0.05f, "moving the bass slider changes the master's bass");
                snapshot ("mastering-after");
                sheet->close();
                pump (100);
                main->perform (Action::undo);
                pump (50);
                check (session.masterChainPlugin() == nullptr, "one undo takes the assistant's master off");
            }
            session.deleteClip (*clip);
            main->showPanel (MainComponent::Panel::editor);
            pump (100);
        }
    }

    // 악보 보기: MIDI 리전 → 편집기 "악보" → 오선보 (마디 · 음표), 다시 누르면 피아노 롤
    {
        auto* midiClip = [&]() -> te::MidiClip*
        {
            for (auto* t : session.tracks())
                for (auto* c : t->getClips())
                    if (auto* mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && mc->getSequence().getNumNotes() > 3)
                        return mc;
            return nullptr;
        }();
        if (check (midiClip != nullptr, "(a MIDI region with notes)"))
        {
            session.select (dynamic_cast<te::AudioTrack*> (midiClip->getTrack()), midiClip);
            main->showPanel (MainComponent::Panel::editor);
            pump (100);
            auto& ed = main->editorPanel();
            check (ed.scoreModeButton().isVisible(), "the editor has a Score button");
            ed.scoreModeButton().triggerClick();
            pump (200);
            auto& sv = ed.scoreView();
            sv.refreshNow();
            int notesShown = 0;
            for (auto& m : sv.currentScore().measures)
                for (auto& st : m.staves)
                    for (auto& it : st)
                        notesShown += it.rest ? 0 : (int) it.pitches.size();
            check (ed.scoreMode() && sv.isVisible() && ! ed.roll().isVisible() && sv.numSystems() > 0 && notesShown >= midiClip->getSequence().getNumNotes(),
                   "the region shows as a score (" + juce::String ((int) sv.currentScore().measures.size()) + " bars, " + juce::String (notesShown) + " notes)");
            snapshot ("score-view");
            const auto target = session.clipStartBeat (*midiClip) + 1.0;
            const auto pt = sv.pointForBeat (target);
            check (pt.x > 0.0f, "beats have a place on the page");
            ed.scoreModeButton().triggerClick();
            pump (100);
            check (! ed.scoreMode() && ed.roll().isVisible(), "pressing it again goes back to the piano roll");
        }
    }

    // TalkBack: 리전 · 트랙 헤더 · 칸 고르기 · 이름 없는 단추가 없는지
    {
        main->showPanel (MainComponent::Panel::editor);
        pump (100);
        auto& arr = main->arrange();
        arr.syncRegionProxiesNow();
        check (arr.numRegionProxies() > 0, "every region on screen gets a TalkBack spot (" + juce::String (arr.numRegionProxies()) + ")");
        if (auto* p = arr.regionProxy (0))
        {
            check (p->getTitle().contains (juce::String::fromUTF8 ("마디부터")) && p->getTitle().contains (juce::String::fromUTF8 ("리전")),
                   "it reads track, region and bars: " + p->getTitle());
            session.select (nullptr, nullptr);
            const auto title = p->getTitle();
            p->perform (juce::AccessibilityActionType::press);
            pump (50); // 그사이 자리들이 새로 만들어질 수 있다
            auto* sel = session.selectedAnyClip();
            check (sel != nullptr && title.contains (sel->getName()), "double-tap selects that region");
            arr.syncRegionProxiesNow();
            bool saysSelected = false;
            for (int i = 0; i < arr.numRegionProxies(); ++i)
                saysSelected = saysSelected || arr.regionProxy (i)->getTitle().endsWith (juce::String::fromUTF8 ("선택됨"));
            check (saysSelected, "and then it reads as selected");
            const auto menusBefore = arr.menusRequestedForTest();
            if (auto* p2 = arr.regionProxy (0))
                p2->perform (juce::AccessibilityActionType::showMenu);
            pump (150);
            check (arr.menusRequestedForTest() == menusBefore + 1, "the menu action opens the region menu");
            if (auto* sh = dynamic_cast<ui::Sheet*> (main->overlay()))
                sh->close();
            juce::PopupMenu::dismissAllActiveMenus();
            pump (100);
        }
        // 트랙 헤더
        std::function<void (juce::Component&, std::function<void (juce::Component&)>)> walk = [&] (juce::Component& c, std::function<void (juce::Component&)> fn)
        {
            fn (c);
            for (auto* ch : c.getChildren())
                walk (*ch, fn);
        };
        juce::StringArray headerTitles;
        walk (arr, [&] (juce::Component& c) { if (auto* h = dynamic_cast<TrackHeader*> (&c)) headerTitles.add (h->accessibilityProxy().getTitle()); });
        check (! headerTitles.isEmpty() && headerTitles[0].startsWith (juce::String::fromUTF8 ("트랙 ")), "track headers read as \"" + headerTitles[0] + "\"");
        // 칸 고르기
        ui::Segmented seg (juce::StringArray { "A", "B", "C" });
        seg.setBounds (0, 0, 300, 40);
        seg.optionProxy (2)->perform (juce::AccessibilityActionType::press);
        auto* op = seg.optionProxy (2);
        check (seg.selected() == 2 && op->role() == juce::AccessibilityRole::radioButton && op->isChecked != nullptr && op->isChecked() && ! seg.optionProxy (0)->isChecked(),
               "segmented choices are radio buttons TalkBack can pick and read as checked");
        // 보이는 단추 · 슬라이더에 모두 읽을 이름이 있다 (편집기 · 믹서 · 악보)
        for (auto panel : { MainComponent::Panel::editor, MainComponent::Panel::mixer })
        {
        main->showPanel (panel);
        pump (150);
        juce::StringArray unnamed;
        walk (*main, [&] (juce::Component& c)
        {
            if (! c.isShowing() && ! c.isVisible())
                return;
            for (auto* p = c.getParentComponent(); p != nullptr; p = p->getParentComponent())
                if (! p->isVisible())
                    return;
            if (auto* b = dynamic_cast<juce::Button*> (&c))
            {
                if (b->getTitle().isEmpty() && b->getButtonText().trim().isEmpty())
                    unnamed.add ("button " + juce::String (typeid (*b).name()) + " @" + b->getBounds().toString() + " in " + juce::String (b->getParentComponent() != nullptr ? typeid (*b->getParentComponent()).name() : ""));
            }
            else if (auto* sl = dynamic_cast<juce::Slider*> (&c))
            {
                if (sl->getTitle().isEmpty())
                    unnamed.add ("slider @" + sl->getBounds().toString() + " in " + juce::String (sl->getParentComponent() != nullptr ? typeid (*sl->getParentComponent()).name() : ""));
            }
        });
        check (unnamed.isEmpty(), juce::String (panel == MainComponent::Panel::mixer ? "mixer: " : "editor: ") + "every visible button and slider has a name TalkBack can read" + (unnamed.isEmpty() ? juce::String() : " (" + juce::String (unnamed.size()) + ": " + unnamed.joinIntoString (" | ").substring (0, 1500) + ")"));
        }
        main->showPanel (MainComponent::Panel::editor);
    }

    // Stem Separator: 오디오 리전을 길게 → "Stem Separator" → 시트에서 셋만 골라 나누기 → 리전 위 진행 · 아래 띠 → 끝나면 새 트랙 셋
    if (stems::findModelFile().existsAsFile())
    {
        const auto wav = folder.getChildFile ("ui-song.wav");
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);
            auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (16));
            juce::AudioBuffer<float> b (2, 44100 * 6);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const auto t = (float) i / 44100.0f, beat = std::fmod (t, 0.5f);
                const auto v = 0.5f * std::sin (juce::MathConstants<float>::twoPi * 55.0f * t) * 0.5f
                               + 0.6f * std::sin (juce::MathConstants<float>::twoPi * 60.0f * beat) * std::exp (-beat / 0.08f);
                b.setSample (0, i, v);
                b.setSample (1, i, v);
            }
            if (writer != nullptr)
                writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
        juce::FileInputStream in (wav);
        auto* clip = session.importAudio (in, "ui-song.wav", 0.0, nullptr);
        if (check (clip != nullptr, "(an audio region to split)"))
        {
            clip->setName ("Song");
            main->showPanel (MainComponent::Panel::editor);
            pump (200);
            auto& arrange = main->arrange();
            const auto row = session.visibleTracks().indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            arrange.setScrollBeatsForTest (0.0);
            arrange.scrollToTrackForTest (row);
            pump (100);
            arrange.finishMotionForTest();
            const auto menus = (int) seenMenus.size();
            const auto p = arrange.pointFor (session.clipStartBeat (*clip) + 1.0, row);
            arrange.pointer().down (0, ev (p, K::touch));
            pump (PointerInput::longPressMs + 120);
            arrange.pointer().up (0, ev (p, K::touch));
            pump (100);
            check ((int) seenMenus.size() == menus + 1 && pickFromMenu ("Stem Separator"), "the audio region menu has Stem Separator");
            pump (300);
            auto* sheet = dynamic_cast<ui::Sheet*> (main->overlay());
            auto* page = sheet != nullptr ? dynamic_cast<StemSplitPage*> (sheet->content()) : nullptr;
            if (check (page != nullptr && page->splitButton().isEnabled(), "it opens the stem sheet with all four picked"))
            {
                snapshot ("stem-splitter");
                page->toggle (3).triggerClick(); // 나머지는 빼고
                pump (50);
                check (page->splitButton().getButtonText().contains ("3"), "unpicking one says it will make three");
                const auto before = session.tracks().size();
                page->splitButton().triggerClick();
                pump (400);
                check (main->overlay() == nullptr && session.stemSplitProgress() >= 0.0f, "split closes the sheet and starts in the background");
                bool barShown = false;
                for (int i = 0; i < 1200 && session.stemSplitProgress() >= 0.0f; ++i)
                {
                    pump (100);
                    barShown = barShown || main->stemProgressBar().isVisible();
                    if (i == 10)
                        snapshot ("stem-splitting");
                }
                pump (1300); // 세션이 1초마다 끝났는지 본다
                check (barShown && ! main->stemProgressBar().isVisible(), "a progress strip shows while it works and goes away after");
                check (session.tracks().size() == before + 3 && clip->isMuted(), "three stem tracks appear and the original is muted");
                snapshot ("stem-split-done");
                const auto undoList = session.undoManager().getUndoDescriptions().joinIntoString (" | ").substring (0, 200);
                juce::String topKinds;
                {
                    juce::Array<const juce::UndoableAction*> acts;
                    session.undoManager().getActionsInCurrentTransaction (acts);
                    std::map<std::string, int> kinds;
                    for (auto* a : acts)
                        ++kinds[typeid (*a).name()];
                    for (auto& [k, n] : kinds)
                        topKinds << k << " x" << n << " ";
                }
                main->perform (Action::undo);
                pump (200);
                check (session.tracks().size() == before && ! clip->isMuted(), "one undo takes them away (" + juce::String (session.tracks().size() - before)
                                                                                      + " extra tracks, muted " + juce::String ((int) clip->isMuted()) + ", undo: "
                                                                                      + session.undoManager().getUndoDescription() + "; top: " + topKinds + "; before: " + undoList + ")");
            }
            session.deleteClip (*clip);
            pump (200);
        }
    }

    // 트랙 추가: 누르자마자 "추가하는 중" 줄이 먼저 보이고, 곧이어 실제 트랙이 생긴다
    {
        auto& arr = main->arrange();
        const auto before = session.tracks().size();
        arr.addTrackSoon ("Keys", [&session] { session.addInstrumentTrack (InstrumentPreset::keys); });
        check (arr.isAddingTrack() && session.tracks().size() == before, "adding a track shows a placeholder row first");
        arr.addTrackSoon ("Keys", [&session] { session.addInstrumentTrack (InstrumentPreset::keys); }); // 연타는 무시
        {
            // 여기서는 기다리지 않고 바로 찍는다 (기다리면 그 사이에 트랙이 생긴다)
            const auto image = main->createComponentSnapshot (main->getLocalBounds(), true, 1.0f);
            juce::FileOutputStream out (outDir.getChildFile ("track-adding.png"));
            out.setPosition (0);
            out.truncate();
            juce::PNGImageFormat().writeImageToStream (image, out);
        }
        pump (200);
        check (! arr.isAddingTrack() && session.tracks().size() == before + 1, "the track is added right after (double taps add one)");

        // 휴대폰 가로로 에디터를 열어 두면 트랙 자리가 한두 줄뿐이다: 새 트랙이 맨 아래 + 자리에 밀려나지 않고 보여야 한다
        const auto was = main->getBounds();
        main->setSize (914, 411);
        main->showPanel (MainComponent::Panel::editor);
        pump (200);
        if (main->isMaximized())
            main->toggleMaximized(); // 손잡이를 톡: 트랙과 나눠 본다
        pump (100);
        arr.addTrackSoon ("Keys", [&session] { session.addInstrumentTrack (InstrumentPreset::keys); });
        pump (300);
        const auto row = arr.numHeaders() - 1;
        const auto head = arr.header (row)->getBounds();
        const auto rowHeight = juce::roundToInt (arr.trackTopForTest (row + 1) - arr.trackTopForTest (row));
        const auto shown = juce::jmin (head.getBottom(), arr.getHeight()) - head.getY(); // 눈금자 위로 넘어간 만큼은 이미 잘려 있다
        const auto room = arr.getHeight() - juce::roundToInt (arr.rulerHeightForTest());
        check (session.tracks().size() == before + 2 && shown >= juce::roundToInt (0.9 * juce::jmin (rowHeight, room)),
               "a track added on a phone is on screen, not pushed out by the empty space below (" + juce::String (shown) + " of " + juce::String (rowHeight)
                   + " px, room for " + juce::String (room) + ")");
        snapshot ("48-phone-track-added");
        main->setBounds (was);
        pump (200);
    }

    uiTestGuide (session, *main, check, snapshot, pump);
    uiTestSounds (session, *main, check, snapshot, pump);
    uiTestOwnScreens (session, *main, check, snapshot, pump);
    uiTestMixScreens (session, *main, check, snapshot, pump);
    uiTestMoving (session, *main, check, snapshot, pump);
    uiTestFlows (session, *main, check, snapshot, pump);
    uiTestAi (session, *main, check, snapshot, pump);
    uiTestChat (session, *main, check, snapshot, pump, lastMenu);
    for (const auto sideways : { true, false })
        uiTestPhones (session, *main, check, snapshot, pump, sideways, true);
    uiTestScreens (session, *main, check, snapshot, pump);
    uiTestTouch (session, *main, check, pump);
    uiTestTyping (session, *main, check, pump);

    // 지금까지 뜬 모든 메뉴: 눌러도 아무 일도 안 하는 항목이 없는지 (글자 없는 항목도)
    {
        juce::StringArray dead;
        for (auto& seen : seenMenus)
            for (auto& e : entriesOf (seen.menu))
            {
                if (! e.custom && ((e.enabled && e.action == nullptr && ! e.hasSub) || e.text.trim().isEmpty()))
                    dead.addIfNotAlreadyThere (e.text.isEmpty() ? juce::String ("(no text)") : e.text);
                noteLongNumber ("menu", e.text);
            }
        check (dead.isEmpty(), "every item in the " + juce::String ((int) seenMenus.size()) + " menus shown does something ("
                                   + dead.joinIntoString (" | ") + ")");
        ui::MenuSpy::onShow = nullptr;
    }
    check (longNumbers.isEmpty(), "no number on the screens trails off into decimals (" + longNumbers.joinIntoString (" | ") + ")");

    main.reset();
    folder.deleteRecursively();
    std::cout << perf::Log::get().report() << std::endl;
    return check.finish ("UITEST");
}

#endif // JUCE_MODAL_LOOPS_PERMITTED

} // namespace pd
