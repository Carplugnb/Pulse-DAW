#pragma once

#include "TestUtils.h"
#include "../ui/MainComponent.h"

namespace pd
{

#if JUCE_MODAL_LOOPS_PERMITTED

/** `PocketDAW --paintbench`: 태블릿 크기에서 화면 부분별로 한 번 그리는 데 드는 시간을 잰다.
    안드로이드는 소프트웨어로 실제 화소(보통 배율 2) 크기에 그리므로 같은 조건으로 잰다. */
inline int runPaintBench()
{
    const auto folder = test::freshFolder ("paintbench");
    // POCKETDAW_THEME=nothing 이면 Nothing 스타일로 잰다 (글꼴 대체 비용 비교용)
    if (juce::SystemStats::getEnvironmentVariable ("POCKETDAW_THEME", {}) == "nothing")
    {
        theme::apply (theme::Style::nothing);
        if (auto* lf = dynamic_cast<theme::LookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel()))
            lf->refresh();
        std::cout << "style: Nothing\n";
    }
    Session session (folder, true);
    auto main = std::make_unique<MainComponent> (session);
    main->setVisible (true);

    const auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
    const float scale = 2.0f;

    const auto timePaint = [&] (const juce::String& name, juce::Component& c, juce::Rectangle<int> clip = {})
    {
        bool visible = true;
        for (auto* p = &c; p != nullptr && p != main.get(); p = p->getParentComponent())
            visible = visible && p->isVisible();
        if (! visible || c.getWidth() <= 0)
        {
            std::cout << "  " << name << ": (숨김)\n";
            return;
        }

        const auto area = clip.isEmpty() ? c.getLocalBounds() : clip;
        juce::Image image (juce::Image::ARGB, juce::roundToInt ((float) area.getWidth() * scale),
                           juce::roundToInt ((float) area.getHeight() * scale), true, juce::SoftwareImageType());
        double best = 1.0e9, total = 0.0;
        const int runs = 8;
        for (int i = 0; i < runs; ++i)
        {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::translation ((float) -area.getX(), (float) -area.getY()).scaled (scale));
            g.reduceClipRegion (area);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            c.paintEntireComponent (g, true);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
            best = juce::jmin (best, ms);
            total += ms;
        }
        std::cout << "  " << name << " " << area.getWidth() << "x" << area.getHeight()
                  << ": best " << juce::String (best, 2) << " ms, avg " << juce::String (total / runs, 2) << " ms\n";
    };

    for (auto size : { juce::Point<int> (1280, 800), juce::Point<int> (800, 1280) })
    {
        main->setSize (size.x, size.y);
        std::cout << "== " << size.x << "x" << size.y << " (x" << scale << ")\n";

        for (auto panel : { MainComponent::Panel::editor, MainComponent::Panel::mixer, MainComponent::Panel::plugins })
        {
            main->showPanel (panel);
            pump (200);
            const auto* label = panel == MainComponent::Panel::editor ? "editor" : panel == MainComponent::Panel::mixer ? "mixer" : "plugins";
            std::cout << " panel " << label << "\n";
            timePaint ("whole window", *main);
            timePaint ("control bar", main->controlBar());
            timePaint ("arrange", main->arrange());
            auto& arr = main->arrange();
            timePaint ("arrange 8px playhead strip", arr, arr.getLocalBounds().withWidth (8).withX (arr.getWidth() / 2));
            if (panel == MainComponent::Panel::editor)
            {
                timePaint ("piano roll", main->pianoRoll());
                auto& pr = main->pianoRoll();
                timePaint ("piano roll 8px strip", pr, pr.getLocalBounds().withWidth (8).withX (pr.getWidth() / 2));
            }
            if (panel == MainComponent::Panel::mixer)
                timePaint ("mixer", main->mixer());
            if (panel == MainComponent::Panel::plugins)
                timePaint ("plugins", main->pluginsArea());
        }
    }

    main.reset();
    return 0;
}

#endif // JUCE_MODAL_LOOPS_PERMITTED

} // namespace pd
