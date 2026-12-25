#pragma once

#include "TestUtils.h"
#include "../ui/MainComponent.h"
#include "../ui/PulseScreens.h"

namespace pd
{

/** 믹스 이펙트의 화면: 어느 크기에서나 그림이 보이고 손잡이가 손가락에 맞는지, 그림을 만지면 값이 바뀌는지. PD_UITEST_ONLY=mix */
template <typename Snapshot, typename Pump>
void uiTestMixScreens (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    using juce::String;
    const auto oldBounds = main.getBounds();
    if (main.homeShown())
        main.closeHome();
    // 창이 없어도 그림을 셈하게
    ui::everythingOnScreen() = true;
    const juce::ScopeGuard hidden { [] { ui::everythingOnScreen() = false; } };
    main.setSize (1280, 800);
    pump (100);
    auto* track = session.addBuiltInTrack ("pulse-wave", "Mix");
    if (! check (track != nullptr, "a track for the mixing screens"))
        return;
    session.setProgram (*session.instrumentOf (*track), wave::presetNamed ("슈퍼소우 리드"));
    if (auto* c = session.createClip (*track, 0.0, 8.0))
        for (int i = 0; i < 8; ++i)
            for (const auto n : { 45, 57, 60, 64 })
                c->getSequence().addNote (n + (i % 4) * 2, te::BeatPosition::fromBeats (i), te::BeatDuration::fromBeats (0.7), 100, 0, nullptr);
    session.setLoopRange (0.0, 8.0);
    session.setLoopEnabled (true);

    const auto open = [&] (te::Plugin& p)
    {
        session.select (track, nullptr);
        main.showPanel (MainComponent::Panel::plugins);
        pump (150);
        main.pluginsArea().openEditor (track->itemID, p.itemID, true);
        pump (250);
        return main.pluginsArea().detail() != nullptr ? main.pluginsArea().detail()->graphScreen() : nullptr;
    };
    // 시험 기계에는 소리 장치가 없다: 이펙트에 소리를 직접 흘려 보내며 화면을 돌린다 (낮은음 + 화음 + 박자마다 치는 소리)
    juce::int64 fed = 0;
    const auto hear = [&] (te::Plugin& p, double seconds)
    {
        auto* wrapped = dynamic_cast<WrappedProcessor*> (dynamic_cast<te::ExternalPlugin&> (p).getAudioPluginInstance());
        if (wrapped == nullptr)
            return;
        constexpr double rate = 48000.0;
        if (wrapped->getSampleRate() <= 0.0 || wrapped->getBlockSize() < 480)
        {
            wrapped->setRateAndBufferSizeDetails (rate, 480);
            wrapped->prepareToPlay (rate, 480);
        }
        juce::AudioBuffer<float> b (juce::jmax (2, wrapped->getTotalNumInputChannels()), 480);
        juce::MidiBuffer none;
        juce::Random dice (3);
        for (int n = 0; n < juce::roundToInt (seconds * 100.0); ++n)
        {
            b.clear();
            for (int i = 0; i < 480; ++i, ++fed)
            {
                const auto t = (double) fed / rate, beat = std::fmod (t, 0.5);
                auto x = 0.30 * std::sin (6.2832 * 55.0 * t) * std::exp (-beat * 6.0) + 0.05 * (dice.nextDouble() * 2.0 - 1.0) * std::exp (-std::fmod (t, 0.25) * 30.0);
                for (const auto hz : { 220.0, 277.2, 329.6, 659.3, 1318.5, 2637.0 })
                    x += 0.05 * std::sin (6.2832 * hz * t) * std::sqrt (220.0 / hz);
                b.setSample (0, i, (float) x);
                b.setSample (1, i, (float) (x * 0.9));
            }
            wrapped->processBlock (b, none);
            if (n % 5 == 4)
                pump (15);
        }
        pump (80);
    };
    te::Plugin* current = nullptr;
    const auto everySize = [&] (GraphScreen& screen, const String& name)
    {
        for (const auto& [size, w, h] : { std::tuple<const char*, int, int> { "tablet", 1280, 800 }, { "phone", 880, 400 }, { "upright", 412, 880 } })
        {
            main.setSize (w, h);
            pump (250);
            hear (*current, 0.4);
            auto smallest = 1000;
            auto inside = true;
            for (int i = 0; i < screen.numCells(); ++i)
            {
                const auto b = screen.cell (i).getBounds();
                smallest = juce::jmin (smallest, juce::jmin (b.getWidth(), b.getHeight()));
                inside = inside && screen.cell (i).getParentComponent()->getLocalBounds().contains (b);
            }
            const auto g = screen.graph().getBounds();
            check (inside && smallest >= 60 && g.getHeight() >= 90 && g.getWidth() >= 300 && screen.getLocalBounds().contains (g),
                   name + " on a " + size + ": the picture is " + String (g.getWidth()) + "x" + String (g.getHeight()) + ", the smallest cell " + String (smallest));
            snapshot ("mix-" + name + "-" + size);
        }
        main.setSize (1280, 800);
        pump (200);
    };

    session.seek (0.0);
    session.togglePlay();
    for (const auto* id : { "pulse-eq", "pulse-comp", "pulse-delay", "pulse-shape", "pulse-motion", "pulse-drive" })
    {
        auto* fx = session.addEffectPlugin (*track, describe (*findBuiltIn (id)));
        auto* own = innerOf<own::Processor> (fx);
        if (! check (fx != nullptr && own != nullptr, String (id) + " goes on the track"))
            continue;
        session.setProgram (*fx, String (id) == "pulse-eq" ? 1 : 0);
        current = fx;
        auto* screen = open (*fx);
        if (! check (screen != nullptr, String (id) + " opens its own screen"))
            continue;
        everySize (*screen, String (id).fromFirstOccurrenceOf ("-", false, false));

        if (auto* eq = dynamic_cast<EqScreen*> (screen))
        {
            using P = mix::PulseEqProcessor;
            auto& canvas = eq->canvas();
            const auto source = juce::Desktop::getInstance().getMainMouseSource();
            const auto event = [&] (juce::Point<float> at, juce::Point<float> from, int clicks)
            {
                return juce::MouseEvent (source, at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0, 0, 0, 0, &canvas, &canvas, juce::Time(), from, juce::Time(), clicks, at != from);
            };
            const auto from = canvas.pointOf (4);
            canvas.mouseDown (event (from, from, 1));
            check (eq->chosen() == 4, "touching a point picks its band");
            const auto to = from + juce::Point<float> (120.0f, -60.0f);
            const auto hz = own->get (P::index (4, P::freq)), db = own->get (P::index (4, P::gain));
            canvas.mouseDrag (event (to, from, 1));
            hear (*fx, 0.4);
            snapshot ("mix-eq-dragging");
            check (std::abs (eq->curveAt (own->get (P::index (4, P::freq))) - own->get (P::index (4, P::gain))) < 2.5f,
                   "the drawn curve goes through the point (" + String (eq->curveAt (own->get (P::index (4, P::freq))), 1) + " vs " + String (own->get (P::index (4, P::gain)), 1) + " dB)");
            canvas.mouseUp (event (to, from, 1));
            check (own->get (P::index (4, P::freq)) > hz * 1.3f && own->get (P::index (4, P::gain)) > db + 2.0f,
                   "dragging it moves the band (" + String (hz, 0) + " Hz " + String (db, 1) + " dB -> " + String (own->get (P::index (4, P::freq)), 0) + " Hz " + String (own->get (P::index (4, P::gain)), 1) + " dB)");
            check (canvas.pointOf (4).getDistanceFrom (to) < 8.0f, "and it stays under the finger (" + String (canvas.pointOf (4).getDistanceFrom (to), 1) + " px)");
            const auto empty = juce::Point<float> (canvas.plot().getX() + canvas.plot().getWidth() * Spectrum::xOf (620.0f), canvas.yOf (-8.0f));
            pump (60);
            canvas.mouseDoubleClick (event (empty, empty, 2));
            pump (60);
            const auto made = eq->chosen();
            check (std::abs (own->get (P::index (made, P::freq)) - 620.0f) < 30.0f && std::abs (own->get (P::index (made, P::gain)) + 8.0f) < 0.6f, "a double tap on an empty spot puts a new point there (band " + String (made + 1) + ")");
            canvas.mouseDoubleClick (event (canvas.pointOf (made), canvas.pointOf (made), 2));
            check (std::abs (own->get (P::index (made, P::gain))) < 0.01f, "and on a point sets it back to nothing");
            pump (60);
            session.undo(); // 점을 처음으로 돌린 것
            pump (60);
            const auto again = own->get (P::index (made, P::gain));
            session.undo(); // 새 점
            pump (60);
            const auto gone = own->get (P::index (made, P::on)) < 0.5f || std::abs (own->get (P::index (made, P::freq)) - 620.0f) > 30.0f;
            session.undo(); // 끌어 옮긴 것
            pump (60);
            check (std::abs (again + 8.0f) < 0.6f && gone && std::abs (own->get (P::index (4, P::freq)) - hz) < hz * 0.01f && std::abs (own->get (P::index (4, P::gain)) - db) < 0.1f,
                   "each of these is taken back with one undo (" + String (again, 1) + " dB, " + (gone ? "gone" : "still there") + ", " + String (own->get (P::index (4, P::freq)), 0) + " Hz " + String (own->get (P::index (4, P::gain)), 1) + " dB)");
            check (eq->cellNamed (juce::String::fromUTF8 ("가파름")) == nullptr, "a bell has no slope to choose");
            eq->choose (0);
            pump (60);
            check (eq->cellNamed (juce::String::fromUTF8 ("가파름")) != nullptr && eq->cellNamed (juce::String::fromUTF8 ("크기")) == nullptr, "a cut has a slope, and no gain");
        }
        if (auto* comp = dynamic_cast<CompScreen*> (screen))
        {
            using P = mix::PulseCompProcessor;
            hear (*fx, 3.0);
            snapshot ("mix-comp-playing");
            const auto before = own->get (P::threshold);
            own->set ("threshold", -2);
            pump (80);
            comp->fit();
            pump (80);
            check (own->get (P::threshold) < -4.0f, "'fit to the sound' moves the threshold (" + String (before, 1) + " -> " + String (own->get (P::threshold), 1) + " dB)");
            dynamic_cast<TouchGraph&> (comp->graph()).onDown ({ 0.5f, 0.5f });
            dynamic_cast<TouchGraph&> (comp->graph()).onUp();
            check (std::abs (own->get (P::threshold) + 30.0f) < 0.6f, "the line follows the finger (" + String (own->get (P::threshold), 1) + " dB)");
            pump (60);
            session.undo();
            pump (60);
            const auto fitted = own->get (P::threshold);
            session.undo();
            pump (60);
            check (fitted < -4.0f && std::abs (fitted + 30.0f) > 0.6f && std::abs (own->get (P::threshold) + 2.0f) < 0.1f, "one undo each for the line and for 'fit to the sound' (" + String (fitted, 1) + ", " + String (own->get (P::threshold), 1) + " dB)");
            own->set ("style", 5);
            hear (*fx, 1.5);
            check (comp->cellNamed (juce::String::fromUTF8 ("열어 두기")) != nullptr && comp->cellNamed (juce::String::fromUTF8 ("되키우기")) == nullptr, "the gate shows its own knobs");
            snapshot ("mix-comp-gate");
        }
        if (dynamic_cast<ShapeScreen*> (screen) != nullptr)
        {
            auto* shape = dynamic_cast<mix::PulseShapeProcessor*> (own);
            auto& g = dynamic_cast<TouchGraph&> (screen->graph());
            const auto many = shape->nodes().size();
            g.onDown ({ 0.80f, 0.45f });
            g.onDrag ({ 0.80f, 0.50f });
            g.onUp();
            check (shape->nodes().size() == many + 1 && std::abs (mix::PulseShapeProcessor::curve (shape->nodes(), 0.80f) - 0.5f) < 0.06f, "a tap on the curve's picture puts a point there");
            g.onDown ({ 0.80f, 0.50f });
            g.onUp();
            g.onDoubleTap();
            check (shape->nodes().size() == many, "a double tap takes it out");
            const auto bent = shape->nodes()[1].bend;
            const auto y = 1.0f - mix::PulseShapeProcessor::curve (shape->nodes(), 0.35f);
            g.onDown ({ 0.35f, y });
            g.onDrag ({ 0.35f, y + 0.2f });
            g.onUp();
            check (shape->nodes().size() == many && shape->nodes()[1].bend > bent + 0.2f, "dragging the line bends it (" + String (bent, 2) + " -> " + String (shape->nodes()[1].bend, 2) + ")");
            pump (60);
            session.undo();
            pump (60);
            const auto straight = shape->nodes().size() == many && std::abs (shape->nodes()[1].bend - bent) < 0.01f;
            session.undo();
            pump (60);
            check (straight && shape->nodes().size() == many + 1, "undo straightens it again, and one more brings back the point taken out");
            hear (*fx, 1.0);
            snapshot ("mix-shape-playing");
        }
        if (dynamic_cast<DelayScreen*> (screen) != nullptr)
        {
            auto& g = dynamic_cast<TouchGraph&> (screen->graph());
            const auto f = own->get (mix::PulseDelayProcessor::feedback);
            g.onDown ({ 0.5f, 0.6f });
            g.onDrag ({ 0.5f, 0.4f });
            g.onUp();
            check (own->get (mix::PulseDelayProcessor::feedback) > f + 0.15f, "dragging up repeats longer");
            own->set ("sync", 0);
            pump (250);
            check (screen->cellNamed (juce::String::fromUTF8 ("왼쪽 시간")) != nullptr && screen->cellNamed (juce::String::fromUTF8 ("왼쪽 박자")) == nullptr, "free time shows seconds instead of beats");
        }
        main.backPressed();
        pump (60);
        session.removePlugin (*fx);
        pump (60);
    }
    // 세트: 단추 하나로 이펙트가 줄지어 들어간다
    session.select (track, nullptr);
    main.showPanel (MainComponent::Panel::plugins);
    pump (150);
    check (main.pluginsArea().setsButton().isVisible() && main.pluginsArea().setsButton().getHeight() >= 40, "the sets button is there to tap");
    main.pluginsArea().applySet (sets::all().front());
    pump (300);
    check (main.pluginsArea().numTiles() == 4, "a set fills the row: the instrument and three effects (" + String (main.pluginsArea().numTiles()) + ")");
    snapshot ("mix-set-tiles");
    main.setSize (880, 400);
    pump (250);
    snapshot ("mix-set-tiles-phone");
    main.setSize (1280, 800);
    pump (150);

    // 믹서: 채널마다 작은 EQ 곡선, 톡 하면 그 화면
    main.showPanel (MainComponent::Panel::mixer);
    pump (400);
    ChannelStrip* strip = nullptr;
    for (int i = 0; i < main.mixer().numStrips(); ++i)
        if (main.mixer().strip (i)->track() == track)
            strip = main.mixer().strip (i);
    if (check (strip != nullptr, "the track has a mixer channel"))
    {
        check (strip->eqTile().isVisible() && strip->eqTile().getWidth() >= 32 && strip->eqTile().hasCurve() && ! strip->eqTile().getBounds().intersects (strip->panKnob().getBounds()),
               "its EQ curve shows beside the pan (" + strip->eqTile().getBounds().toString() + ")");
        snapshot ("mix-mixer");
        strip->eqTile().onTap();
        pump (300);
        auto* d = main.pluginsArea().detail();
        check (d != nullptr && dynamic_cast<EqScreen*> (d->graphScreen()) != nullptr && session.effectsOf (*track).size() == 3, "a tap opens the EQ that is already there");
        main.backPressed();
        for (auto* p : session.effectsOf (*track))
            session.removePlugin (*p);
        main.showPanel (MainComponent::Panel::mixer);
        pump (500);
        check (! strip->eqTile().hasCurve(), "without an EQ it is empty");
        strip->eqTile().onTap();
        pump (300);
        check (session.effectsOf (*track).size() == 1 && builtInIdOf (*session.effectsOf (*track)[0]) == "pulse-eq", "and a tap puts one in and opens it");
        main.backPressed();
    }

    // 낮은 믹서 (폰 가로): 페이더가 움직일 자리가 넉넉하고, 팬 · M · S 는 그 옆에 쌓인다
    for (const auto narrow : { false, true })
    {
        main.setSize (780, 360);
        main.showPanel (MainComponent::Panel::mixer);
        main.mixer().setNarrow (narrow);
        pump (300);
        auto* low = main.mixer().strip (0);
        const auto where = String (narrow ? "narrow " : "") + "mixer of a phone held sideways";
        if (! check (low != nullptr && low->isLow(), "the " + where + " is a low one"))
            continue;
        const auto travel = low->fader().travel() + low->fader().getPosition();
        check (main.isMaximized() && travel.getHeight() >= 160 && travel.getWidth() >= (narrow ? 16 : 24), "the " + where + " fills the screen, so a fader has room to move (" + travel.toString() + ")");
        juce::Array<juce::Component*> beside { &low->panKnob(), &low->muteButton() };
        if (check (low->eqTile().isVisible(), "and there is room for the EQ"))
            beside.add (&low->eqTile());
        for (auto* c : low->getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->isVisible() && b != &low->muteButton())
                beside.add (b);
        auto apart = beside.size() == 4, inside = true, reachable = low->getComponentAt (travel.getCentre()) == &low->fader();
        for (int i = 0; i < beside.size(); ++i)
        {
            const auto b = beside[i]->getBounds();
            inside = inside && b.getHeight() >= 28 && b.getWidth() >= 32 && b.getBottom() <= low->nameArea().getBottom() - 24 && b.getX() >= 4;
            apart = apart && ! b.intersects (travel);
            for (int k = 0; k < i; ++k)
                apart = apart && ! b.intersects (beside[k]->getBounds());
            const auto* hit = low->getComponentAt (b.getCentre());
            reachable = reachable && (hit == beside[i] || beside[i]->isParentOf (hit));
        }
        check (apart && inside && reachable, "and pan, EQ, M and S sit beside it, each under its own finger");
        // 끌면 그만큼 움직인다: 자리의 반쯤 내리면 크게 줄어든다
        const auto drag = [low] (juce::Point<float> from, juce::Point<float> to, bool down, bool up)
        {
            auto& f = low->fader();
            const auto e = [&f] (juce::Point<float> p, juce::Point<float> start) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &f, &f, juce::Time::getCurrentTime(), start, juce::Time::getCurrentTime(), 1, true); };
            if (down)
                f.mouseDown (e (from, from));
            f.mouseDrag (e (to, from));
            if (up)
                f.mouseUp (e (to, from));
        };
        low->fader().setValue (0.0, juce::sendNotificationSync);
        const auto from = (travel.getCentre() - low->fader().getPosition()).toFloat();
        drag (from, from.translated (0.0f, (float) travel.getHeight() * 0.5f), true, true);
        const auto dragged = low->fader().getValue();
        check (dragged < -8.0 && dragged > -40.0, "dragging it down half its way turns the track down (" + String (dragged, 1) + " dB)");
        check (low->getBottom() <= low->getParentComponent()->getParentComponent()->getHeight(), "and nothing of the channel is cut off at the bottom");
        low->fader().setValue (0.0, juce::sendNotificationSync);
        const auto& master = main.mixer().masterStrip();
        check (main.mixer().masterStrip().fader().travel().getHeight() >= 32 && ! master.getBounds().isEmpty() && main.mixer().masterStrip().masteringButton().getHeight() >= 30, "the master too ("
                   + main.mixer().masterStrip().fader().travel().toString() + ")");
        snapshot (narrow ? "mix-mixer-low-narrow" : "mix-mixer-low");
    }
    main.mixer().setNarrow (false);
    // 손잡이를 톡 해서 트랙과 나눠 보면: 그래도 페이더를 쓸 만하다
    main.toggleMaximized();
    pump (300);
    {
        auto* shared = main.mixer().strip (0);
        check (! main.isMaximized() && main.tracksArea().getHeight() > 100 && shared->isLow() && shared->fader().travel().getHeight() >= 72 && shared->muteButton().getHeight() >= 28 && ! shared->eqTile().isVisible(),
               "a tap on the handle shares the screen with the tracks, and the faders still have " + String (shared->fader().travel().getHeight()) + " px");
        snapshot ("mix-mixer-shared");
    }
    main.toggleMaximized();
    // 작은 휴대폰을 눕혀도 채널이 옆으로 선다 (줄로 놓으면 하나밖에 안 보였다)
    main.setSize (640, 360);
    pump (300);
    check (! main.mixer().isRows() && main.mixer().strip (0)->isLow() && main.mixer().getWidth() - main.mixer().masterStrip().getWidth() >= 3 * main.mixer().strip (0)->getWidth(),
           "a small phone held sideways shows at least three channels next to each other (" + String (main.mixer().getWidth()) + " px, " + String (main.mixer().strip (0)->getWidth()) + " each)");
    snapshot ("mix-mixer-small-phone");
    main.setSize (780, 360);
    pump (100);

    // 눕힌 휴대폰의 피아노 롤은 처음부터 화면을 다 쓴다. 손잡이를 톡 하면 트랙과 나눠 보고, 다시 열면 다시 크다
    {
        main.setSize (780, 360);
        main.showPanel (MainComponent::Panel::none);
        pump (300);
        session.select (track, track->getClips().getFirst());
        main.showPanel (MainComponent::Panel::editor);
        pump (400);
        auto& roll = main.pianoRoll();
        const auto big = roll.getHeight();
        check (main.isMaximized() && big >= 180, "on a phone held sideways the piano roll opens as big as it can be (" + String (big) + " px)");
        snapshot ("mix-roll-phone");
        main.toggleMaximized();
        pump (300);
        const auto small = roll.getHeight();
        check (small < big - 60 && main.tracksArea().getHeight() > 100, "a tap on the handle shares the screen with the tracks (" + String (small) + " px)");
        main.showPanel (MainComponent::Panel::none);
        pump (300);
        main.showPanel (MainComponent::Panel::editor);
        pump (300);
        check (main.isMaximized(), "and the next time it is big again");
        main.setSize (360, 780);
        pump (200);
        const auto upright = ! main.isMaximized() && main.tracksArea().getHeight() > 150;
        main.setSize (780, 360);
        pump (200);
        check (upright && main.isMaximized() && roll.getHeight() >= 180, "turning the phone upright shares the screen again, and turning it back gives it to the piano roll");
        main.setSize (1280, 800);
        pump (100);
        check (! main.isMaximized(), "a window that grows shares it too");
        main.showPanel (MainComponent::Panel::none);
        pump (300);
        main.showPanel (MainComponent::Panel::editor);
        pump (300);
        check (! main.isMaximized(), "on a tablet it shares from the start");
    }

    main.setSize (412, 880);
    main.showPanel (MainComponent::Panel::mixer);
    pump (400);
    snapshot ("mix-mixer-upright");
    main.setSize (1280, 800);
    pump (150);
    check (! main.mixer().strip (0)->isLow() && main.mixer().strip (0)->fader().hitTest (2, 2), "in a tall mixer the fader has the whole width again");

    session.togglePlay();
    session.setLoopEnabled (false);
    session.deleteTrack (*track);
    main.setBounds (oldBounds);
    pump (100);
}

} // namespace pd
