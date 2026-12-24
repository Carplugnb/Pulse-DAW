#pragma once
#include "TestUtils.h"
#include "../ui/MainComponent.h"

namespace pd
{

/** 플러그인 화면 옆의 도구 줄 (지금 열려 있는 자체 화면으로): 조작하면 노브만, 옮기면 화면만 움직이고,
    키우면 노브가 손가락에 잡히는 크기가 되는지. */
template <typename Snapshot, typename Pump>
void uiTestPluginZoom (MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump, const juce::String& name, const juce::String& file)
{
    using Tool = EmbeddedEditorHolder::Tool;
    auto* detail = main.pluginsArea().detail();
    auto* holder = detail != nullptr ? detail->nativeHolder() : nullptr;
    auto* tools = detail != nullptr ? detail->screenTools() : nullptr;
    if (! check (holder != nullptr && tools != nullptr && holder->view().zoom == 1.0f && holder->tool() == Tool::operate && ! tools->furtherButton().isEnabled(),
                 name + "'s screen has tools beside it and starts whole"))
        return;

    // 손가락 길(창 → 부품)로 확인하려면 화면에 떠 있어야 한다
    const auto putOnScreen = main.getPeer() == nullptr;
    if (putOnScreen)
    {
        main.setTopLeftPosition (0, 0);
        main.addToDesktop (0);
        pump (300);
    }
    const juce::ScopeGuard offScreen { [&] { if (putOnScreen) main.removeFromDesktop(); } };

    juce::Array<juce::Slider*> knobs;
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        for (auto* child : c.getChildren())
            if (auto* s = dynamic_cast<juce::Slider*> (child); s != nullptr && s->isShowing() && s->isEnabled() && juce::jmin (s->getWidth(), s->getHeight()) > 10)
                knobs.add (s);
            else if (child->isShowing())
                walk (*child);
    };
    walk (holder->editor());
    const auto seen = [&] (juce::Component& c) { return holder->getLocalArea (&c, c.getLocalBounds()); };
    const auto smallest = [&]
    {
        auto size = 1000;
        for (auto* k : knobs)
            size = juce::jmin (size, seen (*k).getWidth(), seen (*k).getHeight());
        return size;
    };
    if (! check (! knobs.isEmpty(), name + " has knobs to measure"))
        return;

    const auto fitted = smallest();
    snapshot (file + "-fitted");
    tools->closerButton().triggerClick();
    pump (400);
    const auto zoom = holder->view().zoom;
    check (zoom >= 1.6f && smallest() >= fitted * 3 / 2 && tools->furtherButton().isEnabled(),
           "one tap makes " + name + "'s smallest knob " + juce::String (smallest()) + " px instead of " + juce::String (fitted) + " (x" + juce::String (zoom, 2) + ")");
    snapshot (file + "-zoomed");

    auto* peer = main.getPeer();
    if (! check (peer != nullptr, "the window is on screen"))
        return;
    const auto drag = [&] (juce::Point<float> from, juce::Point<float> by)
    {
        for (int i = 0; i <= 9; ++i)
        {
            const auto at = from + by * ((float) juce::jmin (i, 8) / 8.0f);
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, peer->globalToLocal (holder->localPointToGlobal (at)),
                                    i <= 8 ? juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys(), 1.0f,
                                    juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, 0);
            pump (15);
        }
    };
    juce::Slider* knob = nullptr;
    for (auto* k : knobs)
        if (knob == nullptr && holder->getLocalBounds().reduced (20).contains (seen (*k)))
            knob = k;
    if (! check (knob != nullptr, "a whole knob is in view"))
        return;

    // 조작: 노브가 돌고 화면은 그대로
    {
        const auto before = knob->getValue();
        const auto where = seen (*knob);
        const auto up = before < (knob->getMinimum() + knob->getMaximum()) * 0.5;
        drag (where.getCentre().toFloat(), { 0.0f, up ? -40.0f : 40.0f });
        check (std::abs (knob->getValue() - before) > 1.0e-6 && seen (*knob) == where,
               "operating turns the knob and the screen stays (" + knob->getName() + " " + juce::String (before, 3) + " -> " + juce::String (knob->getValue(), 3) + ")");
        knob->setValue (before, juce::sendNotificationSync);
    }

    // 옮기기: 노브 위에서 끌어도 화면만 움직인다
    {
        tools->moveButton().triggerClick();
        pump (50);
        check (holder->tool() == Tool::move && tools->moveButton().getToggleState() && ! tools->operateButton().getToggleState() && holder->view().zoom == zoom, "the move tool is picked");
        const auto before = knob->getValue();
        const auto where = seen (*knob);
        drag (where.getCentre().toFloat(), { -50.0f, -30.0f });
        const auto moved = seen (*knob).getPosition() - where.getPosition();
        check (std::abs (knob->getValue() - before) < 1.0e-9 && std::abs (moved.x + 50) <= 2 && std::abs (moved.y + 30) <= 2,
               "moving slides the screen under the finger and leaves the knob alone (" + moved.toString() + ")");
        snapshot (file + "-moved");
        pump (300); // 또렷하게 다시 그린 뒤에도 그 자리
        check ((seen (*knob).getPosition() - where.getPosition() - moved).getDistanceFromOrigin() <= 2, "it stays there when it is redrawn sharp");

        drag (holder->getLocalBounds().getCentre().toFloat(), { -3000.0f, -3000.0f });
        pump (300);
        const auto end = seen (holder->editor()).toFloat();
        const auto gapX = juce::jmax (0.0f, (float) holder->getWidth() - end.getWidth()), gapY = juce::jmax (0.0f, (float) holder->getHeight() - end.getHeight());
        check (end.getRight() >= (float) holder->getWidth() - gapX - 2.0f && end.getBottom() >= (float) holder->getHeight() - gapY - 2.0f, "it stops at the edge (" + end.toString() + ")");
        snapshot (file + "-corner");
    }

    // 다시 열어도 보던 자리
    {
        const auto view = holder->view();
        const auto trackId = detail->trackId(), pluginId = detail->pluginId();
        main.pluginsArea().closeDetail();
        pump (100);
        main.pluginsArea().openView (trackId, pluginId, PluginDetailView::View::native);
        pump (400);
        detail = main.pluginsArea().detail();
        holder = detail != nullptr ? detail->nativeHolder() : nullptr;
        tools = detail != nullptr ? detail->screenTools() : nullptr;
        if (! check (holder != nullptr && tools != nullptr && std::abs (holder->view().zoom - view.zoom) < 0.01f && holder->view().centre.getDistanceFrom (view.centre) < 0.01f
                         && holder->tool() == Tool::operate,
                     "opening it again shows the same place"))
            return;
    }

    for (int i = 0; i < 12 && tools->furtherButton().isEnabled(); ++i)
    {
        tools->furtherButton().triggerClick();
        pump (30);
    }
    pump (300);
    knobs.clear();
    walk (holder->editor());
    check (holder->view().zoom == 1.0f && holder->getLocalBounds().expanded (1).contains (seen (holder->editor())) && std::abs (smallest() - fitted) <= 1,
           "zooming all the way out shows all of " + name + " again (" + juce::String (smallest()) + " px)");
}

} // namespace pd
