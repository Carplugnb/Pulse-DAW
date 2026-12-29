#pragma once

#include "TestUtils.h"
#include "LayoutCheck.h"
#include "../ui/ChordSheet.h"
#include "../ui/LyricsPage.h"
#include "../ui/MidiLearnUi.h"
#include "../ui/RegionParamsSheet.h"
#include "../ui/TrackParamsSheet.h"
#include "../ui/TunerSheet.h"

namespace pd
{

/** 휴대폰: 모든 화면과 시트를 여러 크기로 열어, 삐져나가거나 눌린 것이 없는지 보고 그림을 남긴다.
    turning 이면 화면마다 열어 둔 채로 돌려도 보고, 다시 되돌리면 처음 모습 그대로인지도 본다.
    PD_UITEST_ONLY=upright (세워서) · sideways (눕혀서) */
template <typename Snapshot, typename Pump>
void uiTestPhones (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump, bool sideways, bool turning)
{
    using juce::String;
    using Panel = MainComponent::Panel;
    using Side = MainComponent::Side;
    struct Phone { const char* name; int w, h; };
    const std::vector<Phone> upright { { "412", 412, 880 }, { "360", 360, 748 }, { "800", 800, 1232 } }, lying { { "832", 832, 384 }, { "748", 748, 360 }, { "640", 640, 360 } };
    const auto& phones = sideways ? lying : upright; // 픽셀 8 · 갤럭시 S (카메라 구멍을 뺀 자리) · 태블릿 | 픽셀 8 · 갤럭시 A · 작은 휴대폰
    const Phone turned = sideways ? upright[0] : lying[0];
    const String way = sideways ? "side-" : "up-";
    const auto oldBounds = main.getBounds();
    const auto started = juce::Time::getMillisecondCounter();

    const auto faults = [&]
    {
        juce::StringArray bad;
        test::outside (main, bad);
        test::squeezed (main, bad);
        test::cutChoices (main, bad);
        test::barelyScrolls (main, bad);
        return bad.joinIntoString ("; ").substring (0, 400);
    };
    /** 보이는 부품마다 어디에 있는지 */
    const auto places = [&]
    {
        juce::StringArray out;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
                if (child->isVisible() && dynamic_cast<ui::TouchMargin*> (child) == nullptr && dynamic_cast<TrackHeader*> (child) == nullptr // 트랙은 밀어 둔 자리가 다를 수 있다
                    && ! child->getBounds().isEmpty()
                    && ! test::typeName (*child).contains ("a11y")) // 읽어 주기용 대역은 조금 늦게 따라온다
                {
                    out.add (test::typeName (*child) + " " + child->getName() + " " + main.getLocalArea (child, child->getLocalBounds()).toString());
                    walk (*child);
                }
        };
        walk (main);
        return out;
    };
    /** 지금 열린 것을 휴대폰 크기마다, 그리고 돌려서 */
    const auto look = [&] (const String& what)
    {
        const String held (sideways ? "sideways " : "upright ");
        juce::StringArray before;
        for (const auto& p : phones)
        {
            main.setSize (p.w, p.h);
            pump (280);
            snapshot (way + what + "-" + p.name);
            const auto bad = faults();
            check (bad.isEmpty(), held + what + " at " + p.name + " wide: nothing sticks out or is squeezed" + (bad.isEmpty() ? String() : " (" + bad + ")"));
            if (&p == &phones.front())
                before = places();
        }
        if (! turning)
            return;
        main.setSize (turned.w, turned.h);
        pump (280);
        snapshot (way + what + "-turned");
        const auto bad = faults();
        check (bad.isEmpty(), held + what + ", then turned: nothing sticks out or is squeezed" + (bad.isEmpty() ? String() : " (" + bad + ")"));
        main.setSize (phones[0].w, phones[0].h);
        pump (280);
        auto after = places();
        auto lost = before;
        for (const auto& line : after)
            lost.removeString (line);
        for (const auto& line : before)
            after.removeString (line);
        check (lost.isEmpty() && after.isEmpty(), held + what + ", turned and turned back: everything is where it was"
                                                      + (lost.isEmpty() && after.isEmpty() ? String() : " (was: " + lost.joinIntoString ("; ").substring (0, 220) + " | now: " + after.joinIntoString ("; ").substring (0, 220) + ")"));
    };
    const auto sheet = [&] (const String& what, const std::function<void()>& open)
    {
        main.setSize (phones[0].w, phones[0].h);
        pump (60);
        open();
        pump (250);
        if (check (main.overlay() != nullptr, "(" + way + what + " opens)"))
            look (what);
        main.showOverlay (nullptr);
        ui::dismissAllMenus();
        pump (60);
    };
    const auto press = [&] (juce::Component& where, const char* text) -> bool
    {
        std::function<juce::Button* (juce::Component&)> find = [&] (juce::Component& c) -> juce::Button*
        {
            for (auto* child : c.getChildren())
            {
                if (! child->isVisible())
                    continue;
                if (auto* b = dynamic_cast<juce::Button*> (child); b != nullptr && b->getButtonText() == String::fromUTF8 (text))
                    return b;
                if (auto* b = find (*child))
                    return b;
            }
            return nullptr;
        };
        if (auto* b = find (where))
        {
            if (b->getClickingTogglesState())
                b->setToggleState (true, juce::sendNotificationSync);
            else if (b->onClick)
                b->onClick();
            pump (200);
            return true;
        }
        return false;
    };

    // 갖출 것을 갖춘 곡: 악기 · 드럼 · 목소리 · 녹음 · 밴드 · 코드
    main.showOverlay (nullptr);
    main.showSide (Side::none);
    main.showPanel (Panel::none);
    session.newProject (true);
    main.setSize (phones[0].w, phones[0].h);
    main.showHome();
    pump (500);
    look ("home");
    main.closeHome();
    pump (300);
    const auto notes = [&] (te::AudioTrack& t, std::initializer_list<int> chord, double beats = 8.0)
    {
        auto* c = session.createClip (t, 0.0, beats);
        if (c != nullptr)
            for (int i = 0; i < (int) beats; ++i)
                for (const auto n : chord)
                    c->getSequence().addNote (n + (i % 3) * 2, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.7), 100, 0, nullptr);
        return c;
    };
    auto* wave = session.addBuiltInTrack ("pulse-wave", "Lead");
    auto* drums = session.addBuiltInTrack ("drums");
    auto* voice = session.addBuiltInTrack ("pulse-voice", "Voice");
    if (! check (wave != nullptr && drums != nullptr && voice != nullptr, "(tracks for the phone)"))
        return;
    auto* waveClip = notes (*wave, { 57, 60, 64 });
    auto* drumClip = notes (*drums, { 36, 42 });
    auto* voiceClip = notes (*voice, { 60 });
    const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("pocketdaw-upright.wav");
    test::writeSineWav (wav, 4.0, 220.0);
    te::WaveAudioClip* audioClip = nullptr;
    {
        juce::FileInputStream in (wav);
        audioClip = dynamic_cast<te::WaveAudioClip*> (session.importAudio (in, "upright-voice.wav", 0.0, nullptr));
    }
    wav.deleteFile();
    check (audioClip != nullptr, "(a recording for the phone)");
    if (auto* fx = session.addEffectPlugin (*wave, describe (*findBuiltIn ("pulse-reverb"))); fx == nullptr)
        check (false, "(an effect for the phone)");
    main.arrange().trackAdded();
    pump (200);

    // 트랙과 아래 영역
    session.select (wave, waveClip);
    main.showPanel (Panel::none);
    look ("tracks");
    const std::pair<const char*, Panel> panels[] = { { "roll", Panel::editor }, { "plugins", Panel::plugins }, { "mixer", Panel::mixer }, { "keys", Panel::keyboard } };
    for (const auto& [name, panel] : panels)
    {
        main.showPanel (panel);
        look (name);
    }
    // 악기 · 이펙트의 화면
    session.select (wave, waveClip);
    main.showPanel (Panel::plugins);
    pump (200);
    if (auto* instrument = session.instrumentOf (*wave))
    {
        main.pluginsArea().openEditor (wave->itemID, instrument->itemID, true);
        look ("synth-screen");
        main.pluginsArea().closeDetail();
    }
    if (const auto effects = session.effectsOf (*wave); ! effects.isEmpty())
    {
        main.pluginsArea().openEditor (wave->itemID, effects.getFirst()->itemID, true);
        look ("effect-screen");
        main.pluginsArea().closeDetail();
    }
    main.showPanel (Panel::keyboard);
    main.toggleMaximized();
    look ("keys-big");
    main.toggleMaximized();
    main.showPanel (Panel::editor);
    main.toggleMaximized();
    look ("roll-big");
    main.toggleMaximized();
    main.editorPanel().setScoreMode (true);
    look ("score");
    main.editorPanel().setScoreMode (false);
    session.select (drums, drumClip);
    pump (100);
    main.editorPanel().setStepMode (true);
    look ("steps");
    main.editorPanel().setStepMode (false);
    main.showPanel (Panel::keyboard);
    look ("pads");
    if (audioClip != nullptr)
    {
        session.select (dynamic_cast<te::AudioTrack*> (audioClip->getTrack()), audioClip);
        main.showPanel (Panel::editor);
        look ("audio-region");
    }
    session.select (voice, voiceClip);
    main.showPanel (Panel::editor);
    look ("lyrics-roll");
    main.showPanel (Panel::none);
    main.tracksArea().setLiveLoopsShown (true);
    look ("loop-grid");
    main.tracksArea().setLiveLoopsShown (false);

    if (turning)
    {
        // 고른 트랙은 아래 칸이 올라와도 보이고, 닫으면 보던 자리로 돌아온다
        auto& arr = main.arrange();
        main.setSize (lying[0].w, lying[0].h);
        pump (300);
        arr.scrollToTrackForTest (0);
        pump (60);
        const auto row = 3;
        const auto view = [&] { return juce::Range<float> (arr.trackTopForTest (row), arr.trackTopForTest (row + 1)); };
        const auto whole = [&] { return view().getStart() >= arr.rulerHeightForTest() - 0.5f && view().getEnd() <= (float) arr.getHeight() + 0.5f; };
        const auto top = arr.trackTopForTest (0);
        auto* chosen = session.tracks()[row];
        session.select (chosen, nullptr);
        pump (60);
        const auto before = whole();
        main.showPanel (Panel::plugins);
        pump (500);
        const auto header = view();
        const auto seen = juce::jmin (header.getEnd(), (float) arr.getHeight()) - juce::jmax (header.getStart(), arr.rulerHeightForTest());
        const auto room = (float) arr.getHeight() - arr.rulerHeightForTest();
        main.showPanel (Panel::none);
        pump (500);
        check (before && seen >= juce::jmin (room, header.getLength()) - 1.0f && std::abs (arr.trackTopForTest (0) - top) < 1.0f,
               "on a phone held sideways the chosen track stays in view when a panel comes up, and the tracks go back where they were (" + String (seen, 0) + " px of it, room for "
                   + String (room, 0) + ")");
        main.setSize (upright[0].w, upright[0].h);
        pump (300);
        main.setSize (lying[0].w, lying[0].h);
        pump (300);
        check (whole(), "and when the phone is turned");

        // 피아노 롤이 휴대폰을 다 쓰다가 트랙과 나누는 칸으로 옮기면, 고른 트랙이 보인다. 사람이 밀어 내보낸 것은 그대로 둔다
        const auto partly = [&] { return view().getEnd() > arr.rulerHeightForTest() + 12.0f && view().getStart() < (float) arr.getHeight() - 12.0f; };
        main.showPanel (Panel::editor);
        pump (500);
        const auto covered = (float) arr.getHeight() - arr.rulerHeightForTest() < 20.0f;
        main.showPanel (Panel::keyboard);
        pump (500);
        const auto shown = partly();
        arr.scrollToTrackForTest (0);
        pump (60);
        const auto away = ! partly();
        main.showPanel (Panel::editor);
        pump (500);
        main.showPanel (Panel::keyboard);
        pump (500);
        check (covered && shown && away && ! partly(), "coming from the piano roll that filled the phone, the chosen track is in view, unless it was scrolled away before (" + String ((int) covered) + String ((int) shown) + String ((int) away) + String ((int) partly()) + ")");
        main.showPanel (Panel::none);
        pump (300);
    }

    // 옆 칸
    session.select (wave, waveClip);
    main.showSide (Side::inspector);
    look ("inspector");
    main.showSide (Side::browser);
    main.browser().showInstruments (true); // 앞에서 보던 쪽을 기억한다
    look ("browser-sounds");
    for (const auto& [name, tab] : { std::pair ("effects", "이펙트"), std::pair ("presets", "프리셋"), std::pair ("samples", "샘플") })
        if (check (press (main, tab), String ("(the browser's ") + name + " tab)"))
            look (String ("browser-") + name);
    main.showSide (Side::none);

    // 시트
    sheet ("add-track", [&] { main.showAddTrack(); });
    sheet ("settings", [&] { main.showSettingsMenu(); });
    sheet ("audio-settings", [&] { main.showAudioSettings(); });
    sheet ("projects", [&] { main.showProjects(); });
    sheet ("tempo-pad", [&] { main.showTempoPad(); });
    sheet ("tempo-track", [&] { main.showTempoTrack(); });
    session.addTempoPoint (8.0, 91.5);
    session.addTimeSignature (16.0, 3, 4);
    sheet ("tempo-changes", [&] { main.showTempoTrack(); });
    sheet ("chords", [&] { main.showChordSheet (0.0, -1); });
    sheet ("export", [&] { main.showExport(); });
    sheet ("mastering", [&] { main.showMastering(); });
    sheet ("guides", [&] { main.showGuides(); });
    sheet ("news", [&] { main.showWhatsNew(); });
    sheet ("import-plugin", [&] { main.showPluginImport(); });
    sheet ("pc-bridge", [&] { main.showPcBridge(); });
    if (edition::link)
        sheet ("sync", [&] { main.showSync(); });
    sheet ("sends", [&] { main.showBusSends (*wave); });
    sheet ("midi-map", [&] { main.showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("MIDI 컨트롤러 할당"), std::make_unique<MidiAssignmentsPage> (session, nullptr))); });
    if (audioClip != nullptr)
        sheet ("stems", [&] { main.showStemSplit (*audioClip); });
    if (waveClip != nullptr)
        sheet ("region", [&] { main.showOverlay (std::make_unique<ui::Sheet> (waveClip->getName(), std::make_unique<RegionParamsPage> (session, *waveClip))); });
    sheet ("track", [&] { main.showOverlay (std::make_unique<ui::Sheet> (wave->getName(), std::make_unique<TrackParamsPage> (session, *wave))); });
    sheet ("tuner", [&] { main.showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("튜너"), std::make_unique<TunerPage>())); });
    if (voiceClip != nullptr)
        sheet ("lyrics", [&] { main.showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("가사"), std::make_unique<LyricsPage> (session, *voiceClip, std::vector<te::MidiNote*>()))); });
    {
        // 밴드 연주자
        const auto before = session.tracks().size();
        main.arrange().addBandSoon ({ Session::PlayerKind::drums });
        pump (900);
        te::MidiClip* played = nullptr;
        for (int i = before; i < session.tracks().size(); ++i)
            for (auto* c : session.tracks()[i]->getClips())
                if (auto* mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && session.isSessionPlayer (*mc))
                    played = mc;
        if (check (played != nullptr, "(a band player for the phone)"))
            sheet ("player", [&] { main.showSessionPlayer (*played); });
    }
    // 메뉴: 손가락으로 열면 아래에서 올라오는 시트
    {
        const ui::MenuRoute::ScopedTouch asSheet;
        sheet ("menu-add", [&] { main.arrange().showAddTrackMenu (true); });
        sheet ("menu-band", [&] { main.arrange().showBandMenu(); });
        sheet ("menu-tools", [&] { main.showPanel (Panel::editor); pump (100); ui::showMenu (main.editorPanel().moreTools().menu(), juce::PopupMenu::Options()); });
    }

    main.setBounds (oldBounds);
    main.showPanel (Panel::none);
    pump (100);
    std::cout << "phones (" << way << "): " << (juce::Time::getMillisecondCounter() - started) / 1000 << " s" << std::endl;
}

} // namespace pd
