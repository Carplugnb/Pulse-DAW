#pragma once

#include "TestUtils.h"
#include "../ui/MainComponent.h"
#include "../ui/LyricsPage.h"
#include "../ui/PulseScreens.h"

namespace pd
{

/** 우리가 만든 악기 · 이펙트의 화면: Pulse Wave · Pulse Reverb · Pulse Tune. 큰 화면 · 태블릿 · 폰에서 칸이 안 겹치고 손가락에 맞는지,
    그림을 만지면 값이 바뀌는지. PD_UITEST_ONLY=own */
template <typename Snapshot, typename Pump>
void uiTestOwnScreens (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
    const auto oldBounds = main.getBounds();
    if (main.homeShown())
        main.closeHome();
    main.setSize (1280, 800);
    pump (100);

    /** 보이는 칸이 화면 안에, 서로 안 겹치고, 노브는 손가락 크기 */
    const auto layoutOk = [&] (SectionScreen& screen, const juce::String& where)
    {
        for (int page = 0; page < (screen.showsPages() ? screen.numPages() : 1); ++page)
        {
            if (screen.showsPages())
                screen.showPage (page);
            pump (40);
            juce::Array<juce::Rectangle<int>> boxes;
            int smallest = 1000;
            bool inside = true, overlap = false;
            for (int i = 0; i < screen.numSections(); ++i)
            {
                auto& sec = screen.section (i);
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
                if (auto* gr = sec.graph(); gr != nullptr && gr->isVisible())
                    inside = inside && sec.getLocalBounds().contains (gr->getBounds());
            }
            check (! boxes.isEmpty() && inside && ! overlap && (smallest == 1000 || smallest >= 44),
                   where + (screen.showsPages() ? ", page " + juce::String (page + 1) : juce::String()) + ": " + juce::String (boxes.size()) + " sections fit without overlapping (smallest cell " + juce::String (smallest) + ")");
            snapshot (where + (screen.showsPages() ? "-" + juce::String (page + 1) : juce::String()));
        }
    };
    const auto everySize = [&] (SectionScreen& screen, const juce::String& name)
    {
        for (const auto& [size, w, h] : { std::tuple<const char*, int, int> { "desktop", 1600, 1000 }, { "tablet", 1280, 800 }, { "phone", 880, 400 }, { "upright", 412, 880 } })
        {
            main.setSize (w, h);
            pump (250);
            layoutOk (screen, "95-" + name + "-" + size);
        }
        // 세워 든 휴대폰: 알림은 소리 잡기 건반을 덮지 않는다
        if (auto* detail = main.pluginsArea().detail(); detail != nullptr && detail->auditionBar() != nullptr && detail->auditionBar()->getHeight() > ui::FoldStrip::thickness)
        {
            main.snackbar().show ("test");
            const auto notice = main.snackbar().getBounds(), keys = main.getLocalArea (detail->auditionBar(), detail->auditionBar()->getLocalBounds());
            check (! notice.intersects (keys) && notice.getY() > main.getHeight() / 2, name + ": a notice stays off the keys under the plug-in's screen (" + notice.toString() + " / " + keys.toString() + ")");
            main.snackbar().setVisible (false);
        }
        main.setSize (1280, 800);
        pump (200);
    };
    const auto openScreen = [&] (te::AudioTrack& t, te::Plugin& p)
    {
        session.select (&t, nullptr);
        main.showPanel (MainComponent::Panel::plugins);
        pump (200);
        main.pluginsArea().openEditor (t.itemID, p.itemID, true);
        pump (300);
        return main.pluginsArea().detail();
    };

    auto* track = session.addBuiltInTrack ("pulse-wave", "Wave");
    auto* inst = track != nullptr ? session.instrumentOf (*track) : nullptr;
    auto* synth = innerOf<wave::PulseWaveProcessor> (inst);
    if (! check (synth != nullptr, "a Pulse Wave track for its screen"))
        return;

    //==============================================================================
    // Pulse Wave
    {
        session.setProgram (*inst, wave::presetNamed ("슈퍼소우 리드"));
        auto* d = openScreen (*track, *inst);
        auto* screen = d != nullptr ? d->waveScreen() : nullptr;
        if (check (screen != nullptr && main.isMaximized(), "Pulse Wave opens its own screen, big"))
        {
            everySize (*screen, "wave");

            // 움직이는 것 고르기: 노브가 '그것이 흔드는 양' 이 된다
            auto* cut = screen->knobFor (wave::f1Cut);
            const auto cutBefore = synth->get (wave::f1Cut);
            dynamic_cast<juce::Button&> (screen->chipFor (wave::lfo2)).onClick();
            pump (60);
            check (screen->source() == wave::lfo2 && cut->source() == wave::lfo2 && cut->amountSlider().isVisible() && ! cut->slider().isVisible(), "choosing LFO 2 turns the knobs into how much it moves them");
            cut->amountSlider().setValue (0.35, juce::sendNotificationSync);
            pump (60);
            check (std::abs (synth->linkAmount (wave::lfo2, wave::f1Cut) - 0.35f) < 0.01f && synth->get (wave::f1Cut) == cutBefore, "turning one links them, and leaves the knob's own value alone");
            screen->showPage (1);
            pump (60);
            snapshot ("95-wave-links");
            screen->chooseSource (wave::off);
            pump (60);
            check (cut->source() == 0 && cut->slider().isVisible() && ! cut->amountSlider().isVisible(), u8 ("'값' brings the knobs back"));
            // 이펙트의 손잡이는 엔벨로프(음마다 있는 것)로 움직일 수 없다: 흐려지고 돌지 않는다
            screen->chooseSource (wave::env2);
            auto* mix = screen->knobFor (wave::reverbMix);
            check (mix != nullptr && mix->source() == 0 && ! mix->slider().isEnabled(), "a knob that can't be moved by an envelope is dimmed, not misleading");
            screen->chooseSource (wave::off);
            check (mix->slider().isEnabled(), "and comes back");

            // 그림 만지기
            const auto graph = [&] (const juce::String& title) { auto* s = screen->findSection (title); return s != nullptr ? dynamic_cast<TouchGraph*> (s->graph()) : nullptr; };
            if (auto* g = graph (u8 ("필터 1")); check (g != nullptr, "the filter curve can be touched"))
            {
                synth->set ("f1_cut", 1000.0f);
                pump (60);
                g->onDown ({ 0.5f, 0.5f });
                g->onDrag ({ 0.7f, 0.3f });
                g->onUp();
                check (synth->get (wave::f1Cut) > 2000.0f && synth->get (wave::f1Reso) > 0.15f, "dragging it opens the filter and raises the resonance (" + juce::String (synth->get (wave::f1Cut), 0) + " Hz)");
            }
            if (auto* g = graph ("LFO 1"); check (g != nullptr, "the LFO's shape can be touched"))
            {
                g->onDown ({ 0.31f, 0.1f });
                g->onUp();
                const auto& points = synth->design().points[0];
                check ((int) std::round (synth->get (wave::l1Shape)) == 7 && points.size() >= 3 && std::any_of (points.begin(), points.end(), [] (const auto& p) { return std::abs (p.y - 0.8f) < 0.02f; }),
                       "a tap on it starts drawing, with a point where the finger was (" + juce::String (points.size()) + " points)");
                screen->showPage (3);
                pump (80);
                snapshot ("95-wave-lfo-drawn");
            }
            if (auto* g = graph (u8 ("음량 엔벨로프")); check (g != nullptr, "the envelope can be touched"))
            {
                synth->set ("e1_a", 0.01f);
                pump (60);
                const auto was = synth->get (wave::e1A);
                g->onDown ({ 0.02f, 0.1f });
                g->onDrag ({ 0.3f, 0.1f });
                g->onUp();
                check (synth->get (wave::e1A) > was + 0.05f, "dragging its first corner makes the attack longer (" + juce::String (synth->get (wave::e1A), 2) + " s)");
            }
            // 표 넘기기: 이름이 바뀌고 저장된다
            const auto nameBefore = screen->tableButton (0).getButtonText();
            const auto idBefore = synth->design().table[0];
            screen->stepTable (0, 1);
            pump (60);
            check (synth->design().table[0] != idBefore && screen->tableButton (0).getButtonText() != nameBefore && nameBefore.isNotEmpty(),
                   "the arrow picks the next wavetable (" + nameBefore + " -> " + screen->tableButton (0).getButtonText() + ")");

            // 다른 프리셋을 골라도 화면이 따라온다
            session.setProgram (*inst, wave::presetNamed ("넓은 소우 패드"));
            pump (300);
            check (screen->tableButton (0).getButtonText() == synth->tableName (0), "choosing another preset updates the screen");

            // 거꾸로 하나씩: 프리셋 → 표 → 엔벨로프를 끈 것 → LFO 를 그린 것 → 필터를 끈 것
            const auto back = [&] { session.undo(); pump (80); };
            back();
            const auto preset = synth->design().table[0] != idBefore && std::abs (synth->get (wave::e1A) - 0.01f) > 0.05f;
            back();
            const auto table = synth->design().table[0] == idBefore && screen->tableButton (0).getButtonText() == nameBefore;
            back();
            const auto envelope = std::abs (synth->get (wave::e1A) - 0.01f) < 0.002f && (int) std::round (synth->get (wave::l1Shape)) == 7;
            back();
            const auto drawn = (int) std::round (synth->get (wave::l1Shape)) != 7 && synth->design().points[0].empty();
            back();
            const auto filter = std::abs (synth->get (wave::f1Cut) - 1000.0f) < 5.0f;
            check (preset && table && envelope && drawn && filter, juce::String ("undo takes back the preset, the table, the envelope, the drawn LFO and the filter, one at a time (")
                                                                       + (preset ? "1" : "0") + (table ? "1" : "0") + (envelope ? "1" : "0") + (drawn ? "1" : "0") + (filter ? "1" : "0") + ")");
        }
        check (main.backPressed() && main.pluginsArea().detail() == nullptr, "back closes it");
    }

    //==============================================================================
    // Pulse Reverb · Pulse Tune
    auto* room = session.addEffectPlugin (*track, describe (*findBuiltIn ("pulse-reverb")));
    auto* tuner = session.addEffectPlugin (*track, describe (*findBuiltIn ("pulse-tune")));
    if (check (room != nullptr && tuner != nullptr, "the reverb and the tuner go on the track"))
    {
        auto* d = openScreen (*track, *room);
        auto* p = innerOf<reverb::PulseReverbProcessor> (room);
        if (auto* screen = d != nullptr ? d->reverbScreen() : nullptr; check (screen != nullptr && p != nullptr, "Pulse Reverb opens its own screen"))
        {
            everySize (*screen, "reverb");
            auto* g = dynamic_cast<TouchGraph*> (screen->section (0).graph());
            if (check (g != nullptr, "the tail can be touched"))
            {
                p->set ("decay", 1.0f);
                p->set ("size", 0.3f);
                pump (100); // 엔진의 파라미터가 따라올 때까지
                g->onDown ({ 0.4f, 0.6f });
                g->onDrag ({ 0.65f, 0.4f });
                g->onUp();
                check (p->get (reverb::PulseReverbProcessor::decay) > 1.8f && p->get (reverb::PulseReverbProcessor::size) > 0.4f,
                       "dragging it makes the room longer and bigger (" + juce::String (p->get (reverb::PulseReverbProcessor::decay), 2) + " s, " + juce::String (p->get (reverb::PulseReverbProcessor::size), 2) + ")");
            }
        }
        main.backPressed();

        d = openScreen (*track, *tuner);
        auto* t = innerOf<tune::PulseTuneProcessor> (tuner);
        if (auto* screen = d != nullptr ? d->tuneScreen() : nullptr; check (screen != nullptr && t != nullptr, "Pulse Tune opens its own screen"))
        {
            everySize (*screen, "tune");
            session.setKey (4, true);
            screen->songKeyButton().onClick();
            check ((int) std::round (t->get (tune::PulseTuneProcessor::root)) == 4 && (int) std::round (t->get (tune::PulseTuneProcessor::scale)) == 2, "one button takes the song's key (E minor)");
            const auto before = t->notes();
            screen->toggleNote (1); // C#: E 단조에 없는 음
            check ((int) std::round (t->get (tune::PulseTuneProcessor::scale)) == tune::PulseTuneProcessor::ownNotes && t->notes() == (before | 2), "tapping a key adds just that note");
            screen->toggleNote (1);
            check (t->notes() == before, "and takes it out again");
        }
        main.backPressed();
    }
    session.deleteTrack (*track);

    //==============================================================================
    // Pulse Voice: 피아노 롤의 '가사' 단추 → 가사 창 → 음 위의 글자, 그리고 목소리의 화면
    if (auto* singer = session.addBuiltInTrack ("pulse-voice", "Song"); check (singer != nullptr, "a singing track for its screen"))
    {
        auto* plugin = session.instrumentOf (*singer);
        auto* v = innerOf<voice::PulseVoiceProcessor> (plugin);
        auto* clip = session.createClip (*singer, 0.0, 8.0);
        static const int tune[] = { 64, 67, 69, 67, 64, 62, 60 };
        std::vector<te::MidiNote*> notes;
        for (int i = 0; i < 7; ++i)
            notes.push_back (clip->getSequence().addNote (tune[i], te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (i == 6 ? 2.0 : 1.0), 100, 0, nullptr));
        session.select (singer, clip);
        main.showPanel (MainComponent::Panel::editor);
        main.editorPanel().setStepMode (false);
        pump (600);
        auto& button = main.editorPanel().articulationButton();
        check (button.isVisible() && button.getButtonText() == u8 ("가사"), "a singing track has a lyrics button in the piano roll (" + button.getButtonText() + ")");
        button.onClick();
        pump (300);
        auto* sheet = dynamic_cast<ui::Sheet*> (main.overlay());
        if (auto* page = sheet != nullptr ? dynamic_cast<LyricsPage*> (sheet->content()) : nullptr; check (page != nullptr, "it opens a page to write them on"))
        {
            page->textBox().setText (u8 ("오늘 밤은 노래해 さくら"), true);
            pump (500);
            check (voicescore::get (*notes[0]) == u8 ("오") && voicescore::get (*notes[6]) == u8 ("해") && page->info().contains (u8 ("3개는 음이 모자라")), "one syllable goes to each note as it is typed, and it says when there are too many (" + page->info() + ")");
            snapshot ("95-voice-lyrics");
            main.showOverlay (nullptr);
        }
        pump (300);
        snapshot ("95-voice-roll");
        session.voiceFeeder().flush();
        v->waitUntilReady (10000);
        if (auto* d = openScreen (*singer, *plugin); check (d != nullptr && d->voiceScreen() != nullptr, "Pulse Voice opens its own screen"))
        {
            everySize (*d->voiceScreen(), "voice");
            check (d->voiceScreen()->voiceButton().getButtonText().contains (u8 ("로봇")), "with the voice it sings with");
        }
        main.backPressed();
        session.deleteTrack (*singer);
    }

    if (main.isMaximized())
        main.toggleMaximized();
    main.setBounds (oldBounds);
    pump (200);
}

} // namespace pd
