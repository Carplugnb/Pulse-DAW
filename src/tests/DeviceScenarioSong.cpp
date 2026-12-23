// 실기기 시나리오 3: 곡 하나를 처음부터 끝까지 만든다.
// "기획한 기능으로 실제로 작곡이 되느냐"를 본다: 기능마다 결과(트랙 · 노트 · 소리 · 파일)를 확인하고,
// 그동안 화면 멈춤 · 소리 끊김 · CPU 를 잰다. 손가락으로 하는 곳(+ 메뉴, 화면 건반)은 실제 터치로.
#include "DeviceScenario.h"
#include "../ui/SessionPlayerSheet.h"

namespace pd
{

namespace
{
    te::AudioTrack* lastTrack (Session& s) { return s.tracks().getLast(); }

    int noteCount (te::AudioTrack& t)
    {
        int n = 0;
        for (auto* c : t.getClips())
            if (auto* mc = dynamic_cast<te::MidiClip*> (c))
                n += mc->getSequence().getNumNotes();
        return n;
    }

    /** 화면에 보이는 크기 (짧은 쪽) */
    int knobSize (juce::Slider& k) { return juce::jmin (k.getScreenBounds().getWidth(), k.getScreenBounds().getHeight()); }

    double songEndBeat (Session& s)
    {
        double end = 0.0;
        for (auto* t : s.tracks())
            for (auto* c : t->getClips())
                end = juce::jmax (end, s.clipStartBeat (*c) + s.clipLengthBeats (*c));
        return end;
    }
}

void DeviceScenario::buildSong()
{
    // 0. 새 빈 프로젝트
    then (500, [this]
    {
        log ("device " + juce::SystemStats::getDeviceManufacturer() + " " + juce::SystemStats::getDeviceDescription() + ", cores "
             + juce::String (juce::SystemStats::getNumCpus()) + ", RAM " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB");
        if (session_.isPlaying())
            session_.togglePlay();
        session_.newProject (false);
        session_.setBpm (120.0);
        // 새 프로젝트는 바로 칠 수 있게 건반 트랙 하나와 빈 리전으로 시작한다
        check (session_.tracks().size() == 1 && session_.instrumentOf (*session_.tracks().getFirst()) != nullptr,
               "a new project starts with one playable keys track");
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            xruns0_ = dev->getXRunCount();
        worstGapMs_ = 0.0;
        lastPoll_ = 0.0;
        startedAt_ = juce::Time::currentTimeMillis();
    });

    // 1. + → 빈 MIDI 트랙 (손가락으로)
    const auto addFromPlus = [this] (const juce::String& item, const juce::String& what)
    {
        then (600, [this]
        {
            tracksBefore_ = session_.tracks().size();
            menus_ = 0;
            auto& add = main_.tracksArea().addButton();
            if (! add.isShowing())
                log ("+ is not showing: " + add.getScreenBounds().toString() + ", overlay " + juce::String (main_.overlay() != nullptr ? "open" : "none"));
            tapOn (add);
            lastPoll_ = juce::Time::getMillisecondCounterHiRes();
        });
        // 앞의 화면이 아직 닫히는 중이면 톡이 그쪽으로 간다: 1초 뒤에 다시 (쓰는 사람도 다시 누른다)
        waitUntil ("+ menu", 3500, [this]
        {
            if (menus_ >= 1)
                return true;
            if (const auto now = juce::Time::getMillisecondCounterHiRes(); now - lastPoll_ > 1000.0)
            {
                lastPoll_ = now;
                log ("the menu did not open, tapping + again");
                tapOn (main_.tracksArea().addButton());
            }
            return false;
        });
        then (800, [this, item, what]
        {
            check (menus_ >= 1, "+ opens the new-track menu (" + what + ")");
            if (auto* c = findByTitle (item))
                pressOn (*c, 120);
            else
            {
                ui::dismissAllMenus();
                check (invokeMenuItem (item), "the + menu has '" + item + "'");
            }
        });
        then (1200, [this, what]
        {
            check (session_.tracks().size() == tracksBefore_ + 1, what + " adds a track");
            // 악기 고르기 · Pulse Band 설정 창이 떴으면 닫는다 (기본값으로 간다)
            if (main_.overlay() != nullptr)
                main_.backPressed();
            main_.showSide (MainComponent::Side::none);
        });
    };

    addFromPlus (juce::String::fromUTF8 ("악기 트랙"), "instrument track");
    then (300, [this]
    {
        auto* t = lastTrack (session_);
        check (t != nullptr && session_.instrumentOf (*t) != nullptr, "the new MIDI track has an instrument to play");
        if (t == nullptr)
            return;
        // 처음 있던 빈 건반 트랙은 지운다 (쓰는 사람이 하듯이): 리드가 맨 위
        if (session_.tracks().size() > 1)
            session_.deleteTrack (*session_.tracks().getFirst());
        // 리드는 VitaRM (무거운 웨이브테이블 신스)
        check (session_.setBuiltInInstrument (*t, "vial"), "VitaRM goes on the lead track");
        t->setName ("Lead");
        session_.select (t, nullptr);
        main_.showPanel (MainComponent::Panel::keyboard);
        main_.keyboardPanel().keysForTesting().setLowestVisibleKey (55);
        session_.setLoopRange (0.0, 8.0);
        session_.seek (0.0);
    });

    // 2. 화면 건반을 손가락으로 쳐서 2마디 녹음
    then (800, [this]
    {
        menuText_ = {};
        check (session_.startRecording(), "recording starts on the lead track");
        beat0_ = session_.positionBeats();
        t0_ = juce::Time::getMillisecondCounterHiRes();
    });
    // 카운트인(한 마디)이 끝나고 녹음 자리가 움직이기 시작할 때까지 (카운트인 동안 친 음은 버리는 것이 맞다)
    waitUntil ("count-in", 8000, [this] { return session_.isPlaying() && ! session_.isCountingIn(); });
    then (50, [this] { log ("count-in took " + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 2) + " s"); });
    {
        static const int melody[] = { 60, 62, 64, 67, 69, 67, 64, 62 };
        for (int i = 0; i < 8; ++i)
        {
            then (220, [this, note = melody[i]]
            {
                auto& keys = main_.keyboardPanel().keysForTesting();
                const auto r = keys.getRectangleForKey (note);
                if (r.isEmpty() || ! keys.getLocalBounds().toFloat().contains (r.getCentre()))
                {
                    log ("key " + juce::String (note) + " not on screen: " + r.toString() + " in " + keys.getLocalBounds().toString() + ", lowest " + juce::String (keys.getLowestVisibleKey()));
                    session_.previewNoteOn (note, 100);
                    return;
                }
                const auto at = toPeer (keys, r.getCentre().withY (r.getY() + r.getHeight() * 0.75f));
                touch (at, true);
                menuText_ << juce::String (note) << "@" << juce::String (session_.positionBeats(), 2) << " ";
            });
            then (260, [this, note = melody[i]]
            {
                if (! main_.keyboardPanel().keyStateForTesting().isNoteOnForChannels (0xffff, note))
                    log ("key " + juce::String (note) + " is not down after the finger went down");
                auto& keys = main_.keyboardPanel().keysForTesting();
                const auto r = keys.getRectangleForKey (note);
                if (r.isEmpty() || ! keys.getLocalBounds().toFloat().contains (r.getCentre()))
                    session_.previewNoteOff (note);
                else
                    touch (toPeer (keys, r.getCentre().withY (r.getY() + r.getHeight() * 0.75f)), false);
            });
        }
    }
    then (600, [this]
    {
        session_.stopRecording();
        if (session_.isPlaying())
            session_.togglePlay();
    });
    then (600, [this]
    {
        auto* t = session_.tracks().getFirst();
        const auto n = t != nullptr ? noteCount (*t) : 0;
        check (n >= 6, "notes played with a finger on the screen keyboard are recorded (" + juce::String (n) + " of 8)");
        if (t != nullptr)
        {
            juce::StringArray got;
            for (auto* c : t->getClips())
                if (auto* mc = dynamic_cast<te::MidiClip*> (c))
                    for (auto* note : mc->getSequence().getNotes())
                        got.add (juce::String (note->getNoteNumber()) + "@" + juce::String (session_.clipStartBeat (*mc) + note->getStartBeat().inBeats(), 2)
                                 + "+" + juce::String (note->getLengthBeats().inBeats(), 2));
            log ("recorded: " + got.joinIntoString (" ") + " (taps: " + menuText_ + ")");
        }
        snap ("s1-recorded");
    });

    // 3. 피아노 롤: 연필로 노트 하나 더 (손가락) · 퀀타이즈
    then (400, [this]
    {
        auto* t = session_.tracks().getFirst();
        auto* clip = t != nullptr ? dynamic_cast<te::MidiClip*> (t->getClips().getFirst()) : nullptr;
        check (clip != nullptr, "the recording made a region");
        if (clip == nullptr)
            return;
        session_.select (t, clip);
        main_.showPanel (MainComponent::Panel::editor);
        tracksBefore_ = clip->getSequence().getNumNotes();
    });
    then (800, [this]
    {
        auto& editor = main_.editorPanel();
        editor.modeButton (PianoRoll::Mode::pencil).setToggleState (true, juce::sendNotificationSync);
        auto& roll = main_.pianoRoll();
        const auto clipStart = session_.selectedClip() != nullptr ? session_.clipStartBeat (*session_.selectedClip()) : 0.0;
        roll.showPitchRange (55, 76);
        const auto p = roll.pointFor (clipStart + 3.5, 72);
        if (roll.getLocalBounds().contains (p.toInt()))
            tapAt (toPeer (roll, p));
    });
    then (700, [this]
    {
        auto* clip = session_.selectedClip();
        check (clip != nullptr && clip->getSequence().getNumNotes() == tracksBefore_ + 1,
               "tapping with the pencil in the piano roll adds a note (" + juce::String (clip != nullptr ? clip->getSequence().getNumNotes() : -1) + ")");
        main_.editorPanel().modeButton (PianoRoll::Mode::trim).setToggleState (true, juce::sendNotificationSync);
        main_.perform (Action::selectAll);
        main_.keyPressed (juce::KeyPress ('q'));
        if (clip != nullptr)
        {
            int offGrid = 0;
            for (auto* n : clip->getSequence().getNotes())
            {
                const auto b = n->getStartBeat().inBeats() * 4.0;
                if (std::abs (b - std::round (b)) > 1.0e-3)
                    ++offGrid;
            }
            check (offGrid == 0, "Q puts every recorded note on the grid (" + juce::String (offGrid) + " off)");
        }
        snap ("s2-edited");
    });

    // 4. Pulse Band: 드러머 · 베이스 · 건반 (+ 메뉴 맨 위에서)
    addFromPlus (juce::String::fromUTF8 ("Pulse Band 드러머"), "Band drummer");
    addFromPlus (juce::String::fromUTF8 ("Pulse Band 베이스"), "Band bass");
    addFromPlus (juce::String::fromUTF8 ("Pulse Band 건반"), "Band keys");
    then (500, [this]
    {
        const auto all = session_.tracks();
        int withNotes = 0;
        for (int i = 1; i < all.size(); ++i)
            if (noteCount (*all[i]) > 8)
                ++withNotes;
        check (withNotes >= 3, "the three Band players wrote parts (" + juce::String (withNotes) + " of 3)");
        // 베이스는 OB-Xf, 건반은 Dexed (무거운 내장 악기를 같이 돌려 본다)
        if (all.size() >= 4)
        {
            check (session_.setBuiltInInstrument (*all[2], "obxf"), "OB-Xf goes on the bass");
            check (session_.setBuiltInInstrument (*all[3], "dexed"), "Dexed goes on the keys");
        }
        snap ("s3-band");
    });

    // 4b. 내장 악기 자체 화면 (OB-Xf · Dexed): 화면이 뜨고, 키워 보면 손가락으로 노브를 끌 수 있는지
    const auto reachable = [] (EmbeddedEditorHolder& holder, int least) -> juce::Slider*
    {
        const auto area = holder.getScreenBounds();
        juce::Slider* found = nullptr;
        std::function<void (juce::Component&)> find = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (found != nullptr)
                    return;
                if (! child->isShowing())
                    continue;
                if (auto* sl = dynamic_cast<juce::Slider*> (child); sl != nullptr && sl->isEnabled() && knobSize (*sl) >= least && area.contains (sl->getScreenBounds().getCentre()))
                    found = sl;
                else
                    find (*child);
            }
        };
        find (holder.editor());
        return found;
    };
    const auto ownScreen = [this, reachable] (int trackIndex, const juce::String& name)
    {
        then (400, [this, trackIndex]
        {
            auto* t = session_.tracks()[trackIndex];
            if (t != nullptr)
                session_.select (t, nullptr);
            main_.showSide (MainComponent::Side::none);
            main_.showPanel (MainComponent::Panel::plugins);
        });
        then (800, [this, name]
        {
            if (auto* tile = main_.pluginsArea().tile (0); tile != nullptr && tile->nativeButton().onClick)
                tile->nativeButton().onClick();
            else
                check (false, name + " shows a tile in the plug-ins panel");
        });
        then (3000, [this, name, reachable]
        {
            auto* d = main_.pluginsArea().detail();
            auto* holder = d != nullptr ? d->nativeHolder() : nullptr;
            check (holder != nullptr, name + "'s own screen opens");
            snap ("s3-" + name.toLowerCase().removeCharacters (" -"));
            vitKnob_ = nullptr;
            if (holder == nullptr)
                return;
            auto* k = reachable (*holder, 1);
            log (name + " fits at x" + juce::String (holder->scale(), 2) + ", a knob is " + juce::String (k != nullptr ? knobSize (*k) * mmPerPixel() : 0.0, 1) + " mm");
            check (d->screenTools() != nullptr, name + " has the tools beside it");
            if (d->screenTools() != nullptr)
                tapOn (d->screenTools()->closerButton());
        });
        then (700, [this, name, reachable]
        {
            auto* d = main_.pluginsArea().detail();
            auto* holder = d != nullptr ? d->nativeHolder() : nullptr;
            if (holder == nullptr)
                return;
            snap ("s3-" + name.toLowerCase().removeCharacters (" -") + "-zoomed");
            vitKnob_ = reachable (*holder, 24);
            check (holder->view().zoom >= 1.55f && vitKnob_ != nullptr,
                   name + " enlarged (x" + juce::String (holder->view().zoom, 2) + ") shows a knob a finger can reach (" + juce::String (vitKnob_ != nullptr ? knobSize (*vitKnob_) * mmPerPixel() : 0.0, 1) + " mm)");
            if (vitKnob_ == nullptr)
                return;
            vitKnobValue_ = vitKnob_->getValue();
            const auto at = toPeer (*vitKnob_, vitKnob_->getLocalBounds().getCentre().toFloat());
            const auto mid = (vitKnob_->getMinimum() + vitKnob_->getMaximum()) * 0.5;
            const auto horizontal = vitKnob_->getSliderStyle() == juce::Slider::LinearHorizontal || vitKnob_->getSliderStyle() == juce::Slider::LinearBar;
            const auto dir = vitKnobValue_ > mid ? 12.0f : -12.0f;
            const auto step = horizontal ? juce::Point<float> (-dir, 0.0f) : juce::Point<float> (0.0f, dir);
            touch (at, true);
            std::vector<Step> seq;
            for (int i = 1; i <= 8; ++i)
                seq.push_back ({ 40, [this, at, i, step] { move (at + step * (float) i); }, {}, 0, "touch" });
            seq.push_back ({ 40, [this, at, step] { touch (at + step * 8.0f, false); }, {}, 0, "touch" });
            for (auto it = seq.rbegin(); it != seq.rend(); ++it)
                steps_.push_front (*it);
        });
        then (600, [this, name]
        {
            if (vitKnob_ != nullptr)
                check (std::abs (vitKnob_->getValue() - vitKnobValue_) > 1.0e-4,
                       "dragging a control on " + name + "'s screen changes it (" + vitKnob_->getName() + " " + juce::String (vitKnobValue_, 3) + " -> "
                           + juce::String (vitKnob_->getValue(), 3) + ")");
            main_.pluginsArea().closeDetail();
            main_.showPanel (MainComponent::Panel::editor);
        });
    };
    ownScreen (2, "OB-Xf");
    ownScreen (3, "Dexed");

    // 5. 곡 늘이기: 리드를 복제해 Band 길이에 맞추고, 이펙트 · 믹서 · 오토메이션
    then (500, [this]
    {
        auto* lead = session_.tracks().getFirst();
        auto* clip = lead != nullptr ? lead->getClips().getFirst() : nullptr;
        const auto before = songEndBeat (session_);
        if (clip != nullptr)
            for (int i = 0; i < 3; ++i)
                if (auto* last = lead->getClips().getLast())
                    session_.duplicateClip (*last);
        check (lead != nullptr && lead->getClips().size() >= 4, "duplicating the lead region repeats it (" + juce::String (lead != nullptr ? lead->getClips().size() : 0) + " regions)");
        log ("song length " + juce::String (before, 1) + " -> " + juce::String (songEndBeat (session_), 1) + " beats");

        const auto all = session_.tracks();
        if (all.size() >= 4)
        {
            check (session_.addEffect (*all[3], "reverb") != nullptr, "a reverb goes on the keys");
            check (session_.addEffect (*all[0], "delay") != nullptr || session_.addEffect (*all[0], "mda-delay") != nullptr, "a delay goes on the lead");
            session_.setVolumeDb (*all[1], -3.0f, true);
            session_.setPan (*all[3], -0.4f, true);
            check (std::abs (session_.volumeDb (*all[1]) + 3.0f) < 0.1f && std::abs (session_.pan (*all[3]) + 0.4f) < 0.01f, "mixer volume and pan stick");
            session_.addAutomationPoint (*all[0], Session::AutoParam::volume, 0.0, 0.2f);
            session_.addAutomationPoint (*all[0], Session::AutoParam::volume, 8.0, 0.8f, false);
            check (session_.automation (*all[0], Session::AutoParam::volume).size() >= 2, "volume automation on the lead fades it in");
        }
        main_.showPanel (MainComponent::Panel::mixer);
        snap ("s4-mixer");
    });

    // 6. 곡 전체 재생: 끊김 · 화면 멈춤 · CPU
    then (500, [this]
    {
        session_.seek (0.0);
        session_.setLoopRange (0.0, juce::jmax (8.0, songEndBeat (session_)));
        if (! session_.isPlaying())
            session_.togglePlay();
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            xruns0_ = dev->getXRunCount();
        peak_ = -100.0f;
        session_.takePeakDb (nullptr);
        worstGapMs_ = 0.0;
        lastPoll_ = 0.0;
        main_.showPanel (MainComponent::Panel::editor);
    });
    for (int i = 0; i < 60; ++i)
        then (250, [this] { peak_ = juce::jmax (peak_, session_.takePeakDb (nullptr)); watchHealth ("playing the song"); });
    then (100, [this]
    {
        check (peak_ > -30.0f, "the whole song is heard (peak " + juce::String (peak_, 1) + " dB)");
        if (auto* dev = session_.deviceManager().getCurrentAudioDevice())
            check (dev->getXRunCount() - xruns0_ <= 3, "no dropouts playing 4 instruments with effects (" + juce::String (dev->getXRunCount() - xruns0_) + " xruns, CPU "
                                                         + juce::String (session_.engine().getDeviceManager().getCpuUsage() * 100.0, 0) + "%)");
        check (worstGapMs_ < 400.0, "the screen keeps moving while the song plays (worst stall " + juce::String (worstGapMs_, 0) + " ms)");
        if (session_.isPlaying())
            session_.togglePlay();
        snap ("s5-played");
    });

    // 7. 오디오로 굳히기 (바운스): 리드 첫 리전 → 오디오 리전
    then (300, [this]
    {
        auto* lead = session_.tracks().getFirst();
        auto* clip = lead != nullptr ? lead->getClips().getFirst() : nullptr;
        t0_ = juce::Time::getMillisecondCounterHiRes();
        auto* wave = clip != nullptr ? session_.bounceInPlace (*clip) : nullptr;
        check (wave != nullptr, "bouncing a region in place makes audio (" + juce::String ((juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0, 1) + " s)");
        if (wave != nullptr)
            session_.undo();
    });

    // 8. 저장 · 다시 열기: 트랙 · 노트가 그대로
    then (300, [this]
    {
        juce::StringArray before;
        for (auto* t : session_.tracks())
            before.add (t->getName() + ":" + juce::String (noteCount (*t)) + ":" + session_.instrumentLabel (*t));
        menuText_ = before.joinIntoString ("|");
        check (session_.saveAs ("Scenario Song " + juce::String (juce::Time::currentTimeMillis() % 100000)), "the song saves");
    });
    then (500, [this]
    {
        const auto file = session_.currentFile();
        session_.newProject (false);
        check (session_.open (file), "the saved song opens again");
    });
    then (2500, [this]
    {
        juce::StringArray after;
        for (auto* t : session_.tracks())
            after.add (t->getName() + ":" + juce::String (noteCount (*t)) + ":" + session_.instrumentLabel (*t));
        check (after.joinIntoString ("|") == menuText_, "after reopening, tracks, notes and instruments are the same");
        if (after.joinIntoString ("|") != menuText_)
            log ("before " + menuText_ + "\nafter  " + after.joinIntoString ("|"));
    });

    // 9. 내보내기 (WAV): 파일 길이 · 소리
    then (300, [this]
    {
        const auto wav = out_.getChildFile ("scenario-export.wav");
        wav.deleteFile();
        t0_ = juce::Time::getMillisecondCounterHiRes();
        const auto ok = session_.exportWav (wav);
        const auto took = (juce::Time::getMillisecondCounterHiRes() - t0_) / 1000.0;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wav));
        const auto seconds = reader != nullptr ? reader->lengthInSamples / reader->sampleRate : 0.0;
        float peak = 0.0f;
        if (reader != nullptr)
        {
            const auto len = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) 48000 * 60);
            juce::AudioBuffer<float> b ((int) reader->numChannels, len);
            reader->read (&b, 0, b.getNumSamples(), 0, true, true);
            peak = b.getMagnitude (0, b.getNumSamples());
        }
        const auto expected = session_.beatsToSeconds (songEndBeat (session_));
        check (ok && seconds > expected * 0.9 && peak > 0.05f, "exporting the song writes a WAV with sound (" + juce::String (seconds, 1) + " s of "
                                                                  + juce::String (expected, 1) + ", peak " + juce::String (peak, 2) + ", took " + juce::String (took, 1) + " s)");
    });

    // 10. 되돌리기 · 다시 하기
    then (300, [this]
    {
        const auto before = session_.tracks().size();
        if (auto* t = lastTrack (session_))
            session_.deleteTrack (*t);
        session_.undo();
        check (session_.tracks().size() == before, "undo brings back a deleted track");
        log ("song scenario took " + juce::String ((juce::Time::currentTimeMillis() - startedAt_) / 1000) + " s");
    });
}

} // namespace pd
