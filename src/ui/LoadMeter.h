#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"
#include "SystemInfo.h"
#include "Theme.h"

namespace pd
{

/** 기기 부하 표시 (Logic의 CPU 미터처럼, 위 막대). 오디오 CPU 막대 + 발열 점.
    누르면 자세히: CPU · 남은 메모리 · 발열 · 무거운 트랙, 그리고 '가장 무거운 트랙 얼리기'.
    한계에 가까워지면(CPU 85% 넘게 몇 초, 발열 '심함' 이상) 미리 알린다. */
class LoadMeter : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit LoadMeter (Session& s) : session_ (s)
    {
        setTooltip (juce::String::fromUTF8 ("기기 부하 (눌러서 자세히)"));
        startTimerHz (4);
    }

    /** 부하가 높을 때 알림 (화면이 "얼리기" 동작이 있는 알림을 띄운다). */
    std::function<void (const juce::String& text, te::AudioTrack* heaviest)> onWarning;

    float cpu() const { return cpu_; }
    int thermal() const { return thermal_; }

    /** 시험용: 값을 넣고 경고 판단을 돌린다. */
    void feedForTesting (float cpu, int thermal) { cpu_ = cpu; thermal_ = thermal; evaluate (true); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (4.0f, 8.0f);
        const auto bar = r.removeFromLeft (r.getWidth() - 8.0f);
        g.setColour (theme::meterBack);
        g.fillRoundedRectangle (bar, 3.0f);
        const auto level = juce::jlimit (0.0f, 1.0f, cpu_);
        const auto colour = level > 0.85f ? theme::red : level > 0.6f ? theme::yellow : theme::meterLow;
        g.setColour (colour);
        g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * juce::jmax (0.06f, level)), 3.0f);

        // 발열 점: 없음·모름 = 안 그림, 가벼움·보통 = 노랑, 심함 이상 = 빨강
        if (thermal_ >= 1)
        {
            g.setColour (thermal_ >= 3 ? theme::red : theme::yellow);
            g.fillEllipse (r.withSizeKeepingCentre (6.0f, 6.0f).withY (bar.getY()));
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked())
            showDetails();
    }

    juce::String detailsText() const
    {
        juce::String t;
        t << juce::String::fromUTF8 ("오디오 CPU ") << juce::roundToInt (cpu_ * 100.0f) << "%";
        if (const auto mem = systeminfo::availableMemoryMB(); mem != 0)
            t << juce::String::fromUTF8 (" · 남은 메모리 ") << juce::String (std::abs (mem) / 1024.0, 1) << " GB"
              << (mem < 0 ? juce::String::fromUTF8 (" (부족)") : juce::String());
        static const char* heat[] = { "없음", "가벼움", "보통", "심함", "매우 심함", "비상", "꺼짐 직전" };
        if (juce::isPositiveAndBelow (thermal_, 7))
            t << juce::String::fromUTF8 (" · 발열 ") << juce::String::fromUTF8 (heat[thermal_]);
        return t;
    }

private:
    void timerCallback() override
    {
        const auto now = (float) session_.engine().getDeviceManager().getCpuUsage();
        cpu_ = now > cpu_ ? now : cpu_ * 0.8f + now * 0.2f; // 오를 땐 바로, 내릴 땐 천천히
        if (++ticks_ % 20 == 0) // 5초마다 (JNI)
            thermal_ = systeminfo::thermalStatus();
        evaluate (false);
        // 보이는 것이 바뀐 때만 그린다 (멈춰 있을 때 화면을 깨우지 않게)
        if (const auto shown = juce::roundToInt (cpu_ * 100.0f) * 10 + thermal_; shown != shown_)
        {
            shown_ = shown;
            repaint();
        }
    }

    void evaluate (bool immediately)
    {
        overloadTicks_ = cpu_ > 0.85f ? overloadTicks_ + 1 : 0;
        const auto overloaded = overloadTicks_ >= 12 || (immediately && cpu_ > 0.85f);
        const auto hot = thermal_ >= 3;
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (! (overloaded || hot) || (lastWarningMs_ > 0.0 && now - lastWarningMs_ < 120000.0 && ! immediately))
            return;
        lastWarningMs_ = now;

        auto* heaviest = heaviestTrack();
        const auto text = hot ? juce::String::fromUTF8 ("기기가 뜨거워요. 무거운 트랙을 얼리면 열과 끊김이 줄어요")
                              : juce::String::fromUTF8 ("오디오 CPU가 한계에 가까워요. 무거운 트랙을 얼리면 끊김이 줄어요");
        if (onWarning)
            onWarning (text, heaviest);
    }

    te::AudioTrack* heaviestTrack() const
    {
        te::AudioTrack* best = nullptr;
        double bestCpu = 0.0;
        for (auto* t : session_.tracks())
            if (! session_.isTrackFrozen (*t) && session_.measuredTrackCpu (*t) > bestCpu)
            {
                best = t;
                bestCpu = session_.measuredTrackCpu (*t);
            }
        return best;
    }

    void showDetails()
    {
        juce::PopupMenu m;
        m.addSectionHeader (detailsText());
        juce::Array<std::pair<double, te::AudioTrack*>> heavy;
        for (auto* t : session_.tracks())
            if (session_.measuredTrackCpu (*t) > 0.005)
                heavy.add ({ session_.measuredTrackCpu (*t), t });
        std::sort (heavy.begin(), heavy.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        if (! heavy.isEmpty())
            m.addSectionHeader (juce::String::fromUTF8 ("무거운 트랙 (재생 중 잰 값)"));
        for (int i = 0; i < juce::jmin (5, heavy.size()); ++i)
        {
            auto* t = heavy[i].second;
            const auto frozen = session_.isTrackFrozen (*t);
            const auto id = t->itemID;
            m.addItem (t->getName() + "  " + juce::String (juce::roundToInt (heavy[i].first * 100.0)) + "%"
                           + (frozen ? juce::String::fromUTF8 ("  (얼림)") : juce::String::fromUTF8 ("  → 얼리기")),
                       ! frozen, false, [this, id]
                       {
                           if (auto* tr = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                               session_.startFreeze (*tr);
                       });
        }
        if (heavy.isEmpty())
            m.addItem (juce::String::fromUTF8 ("한 번 재생하면 트랙마다 부하를 재요"), false, false, [] {});
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40));
    }

    int shown_ = -1;
    Session& session_;
    float cpu_ = 0.0f;
    int thermal_ = -1, ticks_ = 0, overloadTicks_ = 0;
    double lastWarningMs_ = 0.0;
};

} // namespace pd
