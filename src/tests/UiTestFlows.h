#pragma once

#include "TestUtils.h"
#include "../ui/AddTrackSheet.h"
#include "../ui/AudioSettingsSheet.h"
#include "../ui/ExportCards.h"
#include "../ui/MainComponent.h"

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
    juce::ignoreUnused (arrange);
}

} // namespace pd
