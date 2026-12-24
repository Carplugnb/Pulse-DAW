#pragma once

#include "../Edition.h"
#include "LinkPeer.h"
#include "TestUtils.h"
#include "../ui/AddTrackSheet.h"
#include "../ui/AudioSettingsSheet.h"
#include "../ui/ExportCards.h"
#include "../ui/MainComponent.h"
#include "../ui/SyncSheet.h"
#include "../ui/TempoPad.h"
#include "../ui/WhatsNew.h"

namespace pd
{

/** 자주 하는 일의 길: 트랙 추가 창 · 오디오 설정 · 내보내기 카드. PD_UITEST_ONLY=flows */
template <typename Snapshot, typename Pump>
void uiTestFlows (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    main.setSize (1280, 800);
    session.newProject (Session::ProjectTemplate::empty);
    if (main.homeShown())
        main.closeHome();
    main.showSide (MainComponent::Side::none);
    pump (120);
    auto& arrange = main.arrange();
    auto& add = main.tracksArea().addButton();
    const auto page = [&]() -> AddTrackPage*
    {
        auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        return sheet != nullptr ? dynamic_cast<AddTrackPage*> (sheet->content()) : nullptr;
    };
    const auto open = [&]
    {
        add.onClick();
        pump (120);
        return page();
    };
    /** + 메뉴 창에서 이 글자로 시작하는 줄을 누른다 */
    const auto pressRow = [&] (const juce::String& text)
    {
        juce::Button* found = nullptr;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto* b = dynamic_cast<juce::Button*> (&c); found == nullptr && b != nullptr && (b->getButtonText().startsWith (text) || b->getTitle().startsWith (text) || b->getName().startsWith (text)))
                found = b;
            for (auto* child : c.getChildren())
                walk (*child);
        };
        if (main.overlay() != nullptr)
            walk (*main.overlay());
        if (found != nullptr && found->onClick)
            found->onClick();
        pump (200);
        return found != nullptr;
    };

    //==============================================================================
    // 1. 트랙 추가: + 한 번, 소리 한 번
    const auto recentsBefore = settings::recentSounds();
    settings::file().setValue ("recentSounds", juce::String());
    auto* p = open();
    check (p != nullptr && p->numTiles() == 4 && p->numRows() >= 8, "+ opens the add-track sheet with four big tiles and sounds to pick ("
                                                                    + juce::String (p != nullptr ? p->numRows() : 0) + ")");
    if (p == nullptr)
        return;
    check (p->soundList().getRowPosition (0, true).getY() >= 0, "the list starts at its first sound");
    snapshot ("94-add-track");
    int empty = 0, total = 0;
    for (const auto& c : sounds::PatchBank::get().categories())
    {
        p->showGroup (c.id);
        total += p->numRows();
        empty += p->numRows() == 0 ? 1 : 0;
    }
    check (empty == 0 && total == (int) sounds::PatchBank::get().patches().size(), "every sound is in one of its groups (" + juce::String (total) + ")");
    p->showGroup ("kits");
    check (p->numRows() >= 5, "drum kits have a group of their own (" + juce::String (p->numRows()) + ")");
    p->showGroup (sounds::PatchBank::get().categories()[2].id);
    snapshot ("94b-add-track-group");
    const auto tracks0 = session.tracks().size();
    const auto chosenName = p->rowName (1);
    p->chooseRow (1);
    pump (400);
    auto* t = session.tracks().getLast();
    check (session.tracks().size() == tracks0 + 1 && t != nullptr && t->getName() == chosenName && session.sound (*t).isNotEmpty() && session.selectedTrack() == t,
           "one tap on a sound adds a track with it: " + chosenName);
    check (main.overlay() == nullptr, "and the sheet is gone");
    const auto sound = t != nullptr ? session.sound (*t) : juce::String();
    check (settings::recentSounds()[0] == sound, "the sound is remembered as the latest");
    p = open();
    check (p != nullptr && p->rowName (0) == chosenName, "so next time it is the first one offered");

    // 큰 칸들
    if (p != nullptr)
        p->tile (1)->onClick();
    pump (400);
    t = session.tracks().getLast();
    check (t != nullptr && session.drumKit (*t) == "studio", "the drum tile adds a real kit");
    if ((p = open()) != nullptr)
        p->tile (0)->onClick();
    pump (400);
    t = session.tracks().getLast();
    check (t != nullptr && session.isAudioTrack (*t), "the record tile adds an audio track");

    // 밴드를 한꺼번에: 코드가 없으면 코드도, 되돌리기 한 번에 모두
    const auto beforeBand = session.tracks().size();
    session.clearChords (0.0, 1.0e9);
    if ((p = open()) != nullptr)
        p->tile (3)->onClick();
    pump (300);
    snapshot ("94c-band-menu");
    check (pressRow (u8 ("모두 한꺼번에")), "the band tile offers the whole band");
    pump (600);
    int withNotes = 0;
    for (int i = beforeBand; i < session.tracks().size(); ++i)
        for (auto* c : session.tracks()[i]->getClips())
            if (auto* mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && mc->getSequence().getNumNotes() > 8)
                ++withNotes;
    const auto& written = session.chordEvents();
    auto* newest = session.tracks().getLast();
    const auto together = ! written.empty() && newest != nullptr && ! newest->getClips().isEmpty()
                       && std::abs (session.clipLengthBeats (*newest->getClips()[0]) - 4.0 * (double) written.size()) < 0.01;
    check (session.tracks().size() == beforeBand + 3 && withNotes == 3 && written.size() >= 4 && together && session.chordTrackShown(),
           "one tap brings drums, bass and keys, and as many bars of chords as they play (" + juce::String (withNotes) + ", " + juce::String ((int) written.size()) + ")");
    check (main.overlay() == nullptr, "nothing covers the new band");
    snapshot ("94d-band-added");
    session.undo();
    pump (120);
    check (session.tracks().size() == beforeBand && session.chordEvents().empty(), "one undo takes the whole band away");
    snapshot ("94f-band-undone");

    // 더 보기: 창에 없는 것만
    if ((p = open()) != nullptr)
        p->moreButton().onClick();
    pump (300);
    snapshot ("94e-add-track-more");
    check (main.overlay() != nullptr && main.overlay()->getName() == "MenuSheet", "'more' lists the synths, stacks and the chord track");
    main.showOverlay (nullptr);

    // 휴대폰: 세로 · 가로에서도 큰 칸 · 갈래 · 소리 두 줄은 보인다
    for (const auto& [w, h, name] : { std::tuple<int, int, const char*> { 390, 844, "95-add-track-phone" }, { 800, 360, "95b-add-track-phone-landscape" } })
    {
        main.setSize (w, h);
        pump (150);
        p = open();
        const auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        auto ok = p != nullptr && sheet != nullptr;
        for (int i = 0; ok && i < p->numTiles(); ++i)
            ok = main.getLocalArea (p, p->tile (i)->getBounds()).getBottom() <= h && p->tile (i)->getHeight() >= 44 && p->tile (i)->getWidth() >= 110;
        check (ok && p->soundList().getHeight() >= 96 && p->moreButton().getHeight() >= 40,
               juce::String (w) + "x" + juce::String (h) + ": the tiles and at least two sounds fit (list " + juce::String (p != nullptr ? p->soundList().getHeight() : 0) + ")");
        snapshot (name);
        main.showOverlay (nullptr);
    }
    main.setSize (1280, 800);
    pump (120);
    settings::file().setValue ("recentSounds", recentsBefore.joinIntoString ("\n"));

    //==============================================================================
    // 2. 오디오 설정
    main.showAudioSettings();
    pump (200);
    {
        auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        auto* audio = sheet != nullptr ? dynamic_cast<AudioSettingsPage*> (sheet->content()) : nullptr;
        check (audio != nullptr && audio->latencyText().isNotEmpty(), "the audio page says how late the sound is" + (audio != nullptr ? ": " + audio->latencyText() : juce::String()));
        snapshot ("96-audio-settings");
        main.showOverlay (nullptr);
    }

    //==============================================================================
    // 3. 내보내기: 지난 설정 그대로 · 진행 카드 · 다 된 창
    {
        const auto last = settings::lastExport();
        {
            ExportPage first;
            first.formatControl().setSelected (first.formatControl().numOptions() - 1);
            (void) first.chosen();
        }
        ExportPage again;
        check (again.options().format == Session::ExportOptions::Format::aiff, "the export page starts with the format used last time");
        settings::setLastExport (last);

        float at = 0.0f;
        bool cancelled = false;
        auto card = std::make_unique<ProgressCard> (u8 ("내보내는 중…"), [&at] { return at; }, [&cancelled] { cancelled = true; });
        auto* c = card.get();
        main.showOverlay (std::move (card));
        at = 0.42f;
        pump (300);
        check (std::abs (c->shown() - 0.42f) < 0.01f, "the progress card follows the export (" + juce::String (c->shown(), 2) + ")");
        snapshot ("97-export-progress");
        main.backPressed();
        pump (100);
        check (cancelled, "going back while exporting cancels it");
        main.showOverlay (nullptr);

        bool shared = false;
        auto done = std::make_unique<ExportDonePage> ("Untitled.m4a", u8 ("휴대폰의 음악 폴더(Music/Pulse)에 저장했어요"), [&shared] { shared = true; }, [] {});
        auto* d = done.get();
        main.showOverlay (std::make_unique<ui::Sheet> (u8 ("다 됐어요"), std::move (done)));
        pump (200);
        snapshot ("98-export-done");
        d->shareButton().onClick();
        check (shared, "a finished file can be shared at once");
        main.showOverlay (nullptr);
    }

    //==============================================================================
    // 4. 다른 앱에서 '공유': 첫 화면이면 새 곡으로 열고, 만드는 중이면 받아 두고 '넣기' 를 권한다
    {
        const auto dir = test::freshFolder ("ui-shared-song");
        const auto until = [&] (const std::function<bool()>& done) { return test::pumpUntil (done, 15000); };
        const auto wav = dir.getChildFile ("tone.wav"), memo = dir.getChildFile ("Voice memo 3.flac");
        test::writeSineWav (wav, 1.5, 330.0);
        {
            juce::WavAudioFormat in;
            const std::unique_ptr<juce::AudioFormatReader> reader (in.createReaderFor (wav.createInputStream().release(), true));
            std::unique_ptr<juce::OutputStream> out = memo.createOutputStream();
            const auto writer = juce::FlacAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (16));
            if (reader != nullptr && writer != nullptr)
                writer->writeFromAudioReader (*reader, 0, reader->lengthInSamples);
        }
        main.showHome();
        pump (200);
        const auto open0 = session.currentFile();
        systeminfo::pretendShared (systeminfo::sharedSoundPrefix + memo.getFullPathName());
        const auto opened = until ([&] { return ! main.homeShown(); });
        auto* only = session.tracks().getFirst();
        check (opened && session.currentFile() != open0 && session.projectName().startsWith ("Voice memo 3") && session.tracks().size() == 1 && session.isAudioTrack (*only) && only->getClips().size() == 1,
               "a recording shared while the home screen is open becomes a new song named after it: " + session.projectName());
        const auto made = session.currentFile();
        const auto tracks = session.tracks().size();
        systeminfo::pretendShared (systeminfo::sharedSoundPrefix + memo.getFullPathName());
        check (until ([&] { return main.snackbar().isVisible() && main.snackbar().actionLabel() == u8 ("넣기"); }) && session.tracks().size() == tracks,
               "shared while working on a song, it waits in the samples and is offered");
        main.snackbar().setVisible (false);
        for (const auto& f : main.browser().splicePane().folder().findChildFiles (juce::File::findFiles, true, "Voice memo*"))
            f.deleteFile();
        main.browser().splicePane().refreshReceived();
        session.newProject (Session::ProjectTemplate::empty);
        session.deleteProject (made);
        pump (100);
        dir.deleteRecursively();
    }

    //==============================================================================
    // 5. 다른 기기와 맞추기: 창에서 켜고, 상대가 나타나면 알림과 위 막대에 보이고, 재생을 누르면 남은 박을 센다
    if (! edition::link)
        check (main.controlBar().lcd().onSync == nullptr, "without Link the time signature menu doesn't offer it");
    else
    {
        auto& link = session.link();
        auto& lcd = main.controlBar().lcd();
        const auto before = session.bpm();
        lcd.onSync();
        pump (250);
        auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        auto* sync = sheet != nullptr ? dynamic_cast<SyncPage*> (sheet->content()) : nullptr;
        if (check (sync != nullptr && ! link.isEnabled() && sync->statusText() == u8 ("꺼짐"), "the time signature menu leads to the sync page, with Link off"))
        {
            sync->onSwitch().setToggleState (true, juce::sendNotificationSync);
            pump (400);
            check (link.isEnabled() && sync->statusText() == u8 ("찾는 중이에요"), "one switch turns Link on: " + sync->statusText());
            snapshot ("99-sync-looking");
            test::LinkPeer peer (100.0);
            peer.enable (true);
            if (test::pumpUntil ([&] { return link.numPeers() == 1 && peer.peers() == 1; }, 6000))
            {
                pump (400);
                check (sync->statusText().startsWith (u8 ("1개 앱과 연결됨")), "the page says who is there: " + sync->statusText());
                peer.setTempo (91.5);
                check (test::pumpUntil ([&] { return std::abs (session.bpm() - 91.5) < 0.01; }, 2000), "the song takes the other app's tempo");
                pump (150);
                check (main.snackbar().isVisible() && main.snackbar().actionLabel() == u8 ("되돌리기"), "and says so, with a way back");
                snapshot ("99b-sync-connected");
                main.showOverlay (nullptr);
                pump (300);
                session.togglePlay();
                pump (150);
                check (link.isWaiting() && lcd.positionShown().startsWith ("- "), "after play the display counts the beats left: " + lcd.positionShown());
                snapshot ("99c-sync-waiting");
                session.togglePlay();
                pump (80);
                check (! session.isPlaying() && ! link.isWaiting(), "pressing it again gives up");
            }
            else
                check.note ("Link peers can't reach each other on this machine");
            link.setEnabled (false);
        }
        main.showOverlay (nullptr);
        main.snackbar().setVisible (false);
        session.setBpm (before);
        pump (100);
    }

    //==============================================================================
    // 6. 빠르기: 위 막대에서 끌고, 톡 해서 적고, 박자에 맞춰 두드려 잰다
    {
        TapTempo taps;
        const double late[] = { 0.0, 14.0, -11.0, 6.0, -15.0, 9.0, 3.0, -8.0 }; // 사람이 두드리면 이만큼 흔들린다 (ms)
        double measured = 0.0;
        bool early = false;
        for (int i = 0; i < 8; ++i)
        {
            measured = taps.tap (1000.0 + i * 60000.0 / 128.0 + late[i]);
            early = early || (i < 2 && measured > 0.0);
        }
        check (! early && std::abs (measured - 128.0) < 1.01, "eight uneven taps at 128 give " + juce::String (measured, 0));
        taps.tap (20000.0);
        taps.tap (20600.0);
        check (taps.count() == 2 && juce::approximatelyEqual (taps.tap (21200.0), 100.0), "after a pause the taps start over");
        check (tempoNumber (128.0) == "128" && tempoNumber (91.5) == "91.5" && tempoNumber (127.96) == "127.96" && tempoNumber (100.0) == "100", "tempos are shown to the digits they need");

        auto& lcd = main.controlBar().lcd();
        auto& field = lcd.bpmSlider();
        const auto before = session.bpm();
        session.setBpm (91.5);
        lcd.refresh();
        check (field.getTextFromValue (field.getValue()) == "91.5 BPM", "a tempo between two numbers is shown as it is: " + field.getTextFromValue (field.getValue()));

        session.setLoopRange (0.0, 16.0);
        session.seek (8.0);
        const auto now = juce::Time::getCurrentTime();
        const auto at = [&] (float x, bool down, bool moved)
        {
            const juce::Point<float> from ((float) field.getWidth() * 0.5f, (float) field.getHeight() * 0.5f);
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), from + juce::Point<float> (x, 0.0f), down ? juce::ModifierKeys::leftButtonModifier : 0,
                                     0.5f, 0.0f, 0.0f, 0.0f, 0.0f, &field, &field, now, from, now, 1, moved);
        };
        field.mouseDown (at (0.0f, true, false));
        const auto touched = session.bpm();
        field.mouseDrag (at (25.0f, true, true)); // 8dp 는 미끄러진 것으로 치고 거기서부터 2dp 에 1 BPM
        field.mouseUp (at (25.0f, false, true));
        check (juce::approximatelyEqual (touched, 91.5) && juce::approximatelyEqual (session.bpm(), 100.0), "dragging the tempo moves it from where it is (91.5 to " + tempoNumber (session.bpm()) + ")");
        check (main.overlay() == nullptr, "and opens nothing");
        session.undo();
        check (juce::approximatelyEqual (session.bpm(), 91.5) && std::abs (session.loopEndBeat() - 16.0) < 0.001 && std::abs (session.positionBeats() - 8.0) < 0.001,
               "one undo takes the drag back, and the cycle and the playhead stay on their bars (" + juce::String (session.loopEndBeat(), 2) + ", " + juce::String (session.positionBeats(), 2) + ")");
        session.redo();
        check (juce::approximatelyEqual (session.bpm(), 100.0) && std::abs (session.loopEndBeat() - 16.0) < 0.001, "the same with redo");
        session.undo();
        session.seek (0.0);

        field.mouseDown (at (0.0f, true, false));
        field.mouseDrag (at (6.0f, true, true)); // 톡 하면서 조금 미끄러졌다
        field.mouseUp (at (6.0f, false, true));
        pump (250);
        check (juce::approximatelyEqual (session.bpm(), 91.5), "a finger that slips while tapping changes nothing");
        auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        auto* pad = sheet != nullptr ? dynamic_cast<TempoPad*> (sheet->content()) : nullptr;
        if (check (pad != nullptr, "a tap on it opens the tempo window"))
        {
            snapshot ("99d-tempo");
            check (pad->number().getText() == "91.5", "with the tempo of the song");
            pad->number().setText ("127,96", juce::sendNotificationSync);
            check (juce::approximatelyEqual (session.bpm(), 127.96), "a typed tempo is taken to the digit: " + tempoNumber (session.bpm()));
            pad->plusButton().onClick();
            pad->plusButton().onClick();
            const auto stepped = session.bpm();
            session.undo();
            check (juce::approximatelyEqual (stepped, 129.0) && juce::approximatelyEqual (session.bpm(), 127.96), "steps go to whole numbers and are undone together");
            pad->halfButton().onClick();
            check (std::abs (session.bpm() - 63.98) < 0.001, "half the tempo");
            pad->twiceButton().onClick();
            for (int i = 0; i < 6; ++i)
                pad->tapped (50000.0 + i * 500.0);
            check (juce::approximatelyEqual (session.bpm(), 120.0), "tapping along sets the tempo (" + tempoNumber (session.bpm()) + ")");
            pump (250);
            snapshot ("99e-tempo-tapped");
            main.setSize (780, 360);
            pump (200);
            snapshot ("99f-tempo-phone-landscape");
            const auto fits = sheet->panelBounds().getBottom() <= main.getHeight() && pad->getHeight() >= pad->preferredHeight (pad->getWidth()) - 2;
            main.setSize (1280, 800);
            pump (150);
            check (fits, "the whole window fits a phone held sideways");

            // 곡 중간에 빠르기가 바뀌는 곡: 재생 위치에 걸린 것만
            main.showOverlay (nullptr);
            const auto point = session.addTempoPoint (session.barStartBeat (4), 90.0);
            session.seek (session.barStartBeat (5));
            session.setBpmHere (95.0);
            const auto points = session.tempoPoints();
            check (point == 1 && points.size() == 2 && juce::approximatelyEqual (points[0].bpm, 120.0) && juce::approximatelyEqual (points[1].bpm, 95.0),
                   "in a song whose tempo changes, the tempo at the playhead is the one that is set");
            session.removeTempoPoint (1);
            session.seek (0.0);
        }
        main.showOverlay (nullptr);
        session.setBpm (before);
        pump (100);
    }

    //==============================================================================
    // 7. 새로워진 점: 새 판으로 바꾸고 처음 켜면 한 번 권하고, 릴리스 노트를 그대로 보여 준다
    {
        const auto& notes = releasenotes::all();
        bool tidy = notes.size() >= 4;
        for (const auto& v : notes)
        {
            tidy = tidy && v.headline.isNotEmpty() && ! v.items.empty();
            for (const auto& item : v.items)
                tidy = tidy && item.text.length() > 5 && ! (item.lead + item.text).contains ("**");
        }
        check (tidy && notes.front().number == appVersion, "the release notes in the app are whole and start with this version (" + (notes.empty() ? juce::String() : notes.front().number) + ")");
        const auto last = settings::lastVersion();
        settings::setLastVersion ("0.15.2");
        main.snackbar().setVisible (false);
        main.offerWhatsNew();
        pump (1500);
        check (main.snackbar().isVisible() && main.snackbar().actionLabel() == u8 ("새로워진 점"), "after an update the app offers to show what's new: " + main.snackbar().text());
        main.snackbar().triggerAction();
        pump (300);
        auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        auto* news = sheet != nullptr ? dynamic_cast<WhatsNewPage*> (sheet->content()) : nullptr;
        if (check (news != nullptr, "and shows it"))
        {
            snapshot ("99g-whats-new");
            main.setSize (400, 780);
            pump (200);
            check (news->viewport().getViewedComponent()->getHeight() > news->getHeight(), "on a phone it scrolls");
            snapshot ("99h-whats-new-phone");
            main.setSize (1280, 800);
            pump (150);
        }
        main.showOverlay (nullptr);
        main.offerWhatsNew();
        pump (1500);
        check (! main.snackbar().isVisible() && settings::lastVersion() == appVersion, "only once");
        settings::setLastVersion (last);
    }
    juce::ignoreUnused (arrange);
}

} // namespace pd
