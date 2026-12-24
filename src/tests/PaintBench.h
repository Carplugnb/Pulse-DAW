#pragma once

#include "TestUtils.h"
#include <typeinfo>
#include "../ui/MainComponent.h"

namespace pd
{

#if JUCE_MODAL_LOOPS_PERMITTED

/** `PocketDAW --paintbench`: 태블릿 크기에서 화면 부분별로 한 번 그리는 데 드는 시간을 잰다.
    안드로이드는 소프트웨어로 실제 화소(보통 배율 2) 크기에 그리므로 같은 조건으로 잰다. */
inline int runPaintBench()
{
    const auto folder = test::freshFolder ("paintbench");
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
        double best = 1.0e9, total = 0.0, first = 0.0;
        const int runs = 8;
        for (int i = 0; i < runs; ++i)
        {
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::translation ((float) -area.getX(), (float) -area.getY()).scaled (scale));
            g.reduceClipRegion (area);
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            c.paintEntireComponent (g, true);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
            if (i == 0) first = ms;
            best = juce::jmin (best, ms);
            total += ms;
        }
        std::cout << "  " << name << " " << area.getWidth() << "x" << area.getHeight()
                  << ": first " << juce::String (first, 2) << ", best " << juce::String (best, 2) << " ms, avg " << juce::String (total / runs, 2) << " ms\n";
    };

    // 실제 쓰는 모습: 트랙 8개에 리전·노트가 있고, 옆 패널(브라우저·인스펙터)이 열려 있을 때.
    // 가로 전용: 11인치 태블릿, 8.8인치(Y700), 폴드 안쪽 화면.
    const auto populate = [&]
    {
        const char* ids[] = { "obxf", "dexed", "obxf", "dexed" };
        for (int i = 0; i < 8; ++i)
        {
            auto* t = i < 4 ? session.addBuiltInTrack (ids[i]) : nullptr;
            if (t == nullptr) // 나머지, 그리고 그 신스가 없는 판
                t = session.addInstrumentTrack (InstrumentPreset::keys);
            if (t == nullptr)
                continue;
            for (int c = 0; c < 6; ++c)
                if (auto* clip = session.createClip (*t, c * 8.0, 8.0))
                    for (int n = 0; n < 32; ++n)
                        clip->getSequence().addNote (48 + (n * 7 + i * 3) % 30, te::BeatPosition::fromBeats (n * 0.25),
                                                     te::BeatDuration::fromBeats (0.25), 100, 0, nullptr);
        }
        if (auto* t = session.tracks().getFirst())
            if (auto* clip = dynamic_cast<te::MidiClip*> (t->getClips().getFirst()))
                session.select (t, clip);
        pump (300);
    };

    const auto breakdown = [&] (const juce::String& title)
    {
        std::cout << " " << title << "\n";
        timePaint ("whole window", *main);
        for (auto* child : main->getChildren())
            if (child->isVisible() && child->getWidth() > 0 && child->getHeight() > 0)
                timePaint (juce::String ("- ") + typeid (*child).name(), *child);
    };

    // 프로파일용: PD_PAINT_LOOP=초 를 주면 트랙을 채운 화면을 그 시간 동안 계속 그린다 (gdb 로 스택을 떠 본다)
    if (const auto secs = juce::SystemStats::getEnvironmentVariable ("PD_PAINT_LOOP", {}).getIntValue(); secs > 0)
    {
        populate();
        main->setSize (1280, 800);
        main->showSide (MainComponent::Side::browser);
        main->showPanel (MainComponent::Panel::editor);
        if (juce::SystemStats::getEnvironmentVariable ("PD_PAINT_SHEET", {}) == "1")
            main->showSettingsMenu(); // 글자 많은 시트를 위에 띄운 채로
        pump (600);
        juce::Image image (juce::Image::ARGB, 2560, 1600, true, juce::SoftwareImageType());
        const auto end = juce::Time::getMillisecondCounterHiRes() + secs * 1000.0;
        int n = 0;
        const auto cold = juce::SystemStats::getEnvironmentVariable ("PD_PAINT_COLD", {}) == "1";
        while (juce::Time::getMillisecondCounterHiRes() < end)
        {
            if (cold)
                juce::Typeface::clearTypefaceCache(); // 매번 처음 그리는 것처럼 (글자 캐시를 비운다)
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (2.0f));
            main->paintEntireComponent (g, true);
            ++n;
        }
        std::cout << "painted " << n << " frames in " << secs << " s\n";
        main.reset();
        return 0;
    }

    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass == 1)
            populate();
        std::cout << (pass == 0 ? "#### 빈 프로젝트\n" : "#### 트랙 8 · 리전 48\n");

        for (auto size : { juce::Point<int> (1280, 800), juce::Point<int> (1024, 640), juce::Point<int> (840, 756) })
        {
            main->setSize (size.x, size.y);
            std::cout << "== " << size.x << "x" << size.y << " (x" << scale << ")\n";

            for (auto side : { MainComponent::Side::none, MainComponent::Side::browser, MainComponent::Side::inspector })
            {
                main->showSide (side);
                for (auto panel : { MainComponent::Panel::editor, MainComponent::Panel::mixer, MainComponent::Panel::plugins })
                {
                    if (side != MainComponent::Side::none && panel != MainComponent::Panel::editor)
                        continue;
                    main->showPanel (panel);
                    pump (200);
                    breakdown (juce::String ("side ") + juce::String ((int) side) + " panel " + juce::String ((int) panel));
                }
            }

            auto& arr = main->arrange();
            timePaint ("arrange 8px playhead strip", arr, arr.getLocalBounds().withWidth (8).withX (arr.getWidth() / 2));
        }
    }

    main.reset();
    return 0;
}

#endif // JUCE_MODAL_LOOPS_PERMITTED

} // namespace pd
