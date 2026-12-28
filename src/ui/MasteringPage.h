#pragma once

#include "Components.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/master/PulseMaster.h"

namespace pd
{

/** 마스터링 도우미 화면: 목표 음량을 고르고 "듣고 맞추기" → 곡을 렌더해 듣고 마스터에 Pulse Master 를 넣는다.
    결과: 음량 전후 · 피크 · 옥타브별로 보통 곡보다 많은/적은 정도와 고친 톤 · 글루 · 넓이. */
class MasteringPage : public ui::FormList
{
public:
    explicit MasteringPage (Session& s) : session_ (s)
    {
        addSection (ui::u8 ("목표"));
        addRow (ui::u8 ("음량"), target_, 360, ui::u8 ("스트리밍 -14 · 크게 -9 · 조용히 -16 LUFS"));
        addRow (ui::u8 ("천장"), ceiling_, 220, ui::u8 ("트루 피크가 넘지 않을 높이"));
        ui::style (run_, ui::Variant::primary);
        run_.onClick = [this] { start(); };
        addWide (run_);
        addSection (ui::u8 ("결과"));
        for (auto* l : { &loudness_, &peak_, &tone_, &dynamics_ })
        {
            l->setFont (theme::font (theme::type::body));
            l->setColour (juce::Label::textColourId, theme::text);
            l->setJustificationType (juce::Justification::centredLeft);
            l->setMinimumHorizontalScale (0.7f);
        }
        addRow (ui::u8 ("음량"), loudness_);
        addRow (ui::u8 ("피크"), peak_);
        addRow (ui::u8 ("톤"), tone_);
        addRow (ui::u8 ("다이내믹"), dynamics_);
        addTall (graph_, 120);
        loudness_.setText (session_.masterChainPlugin() != nullptr ? ui::u8 ("이미 넣어 두었어요 · 다시 들으면 값을 새로 정해요")
                                                                    : ui::u8 ("아직 듣지 않았어요"), juce::dontSendNotification);

        // 손보기: 마스터의 Pulse Master 값을 바로 움직인다
        addSection (ui::u8 ("손보기"));
        static const char* names[] = { "입력", "저음", "가운데", "존재감", "공기", "글루", "넓이" };
        static const char* hints[] = { "dB · 음량", "dB · 90 Hz 아래", "dB · 700 Hz 둘레", "dB · 3.5 kHz 둘레", "dB · 10 kHz 위", "% · 살짝 눌러 붙이기", "% · 좌우 퍼짐" };
        for (int i = 0; i < numKnobs; ++i)
        {
            auto& sl = knobs_[(size_t) i];
            sl.setSliderStyle (juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
            sl.setWantsKeyboardFocus (false);
            sl.setRange (i == 0 ? -12.0 : i < 5 ? -6.0 : i == 5 ? 0.0 : 50.0, i == 0 ? 24.0 : i < 5 ? 6.0 : i == 5 ? 100.0 : 150.0, i < 5 ? 0.1 : 1.0);
            sl.onValueChange = [this, i] { knobChanged (i); };
            addRow (ui::u8 (names[i]), sl, 0, ui::u8 (hints[i]));
        }
        readKnobs();
    }

    std::function<void (const juce::String&)> onMessage;
    /** 듣는 동안 곡을 만지지 못하게 덮는다 (true) · 걷는다 */
    std::function<void (bool)> onBusy;
    static constexpr int numKnobs = 7;
    juce::Slider& knob (int i) { return knobs_[(size_t) i]; }

    /** 마스터의 Pulse Master (없으면 nullptr). */
    static master::PulseMasterProcessor* processorOf (te::Plugin* plugin)
    {
        if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
            if (auto* wrapped = dynamic_cast<WrappedProcessor*> (ext->getAudioPluginInstance()))
                return dynamic_cast<master::PulseMasterProcessor*> (&wrapped->inner());
        return nullptr;
    }

    float targetLufs() const { static const float t[] = { -14.0f, -9.0f, -16.0f }; return t[target_.selected()]; }
    ui::Segmented& targetControl() { return target_; }
    juce::TextButton& runButton() { return run_; }
    const Session::MasterPlan& lastPlan() const { return plan_; }
    juce::String loudnessText() const { return loudness_.getText(); }

private:
    /** 옥타브별: 보통 곡보다 많은(위) · 적은(아래) 정도. 고친 쪽은 주황 점선. */
    class Graph : public juce::Component
    {
    public:
        std::array<float, 9> deviation {};
        std::array<float, 4> moves {};
        bool hasData = false;

        void paint (juce::Graphics& g) override
        {
            if (! hasData)
                return;
            auto r = getLocalBounds().toFloat().reduced (2.0f, 4.0f);
            auto labels = r.removeFromBottom (16.0f);
            const auto mid = r.getCentreY();
            const auto scale = r.getHeight() / 2.0f / 9.0f; // ±9 dB
            g.setColour (theme::lineMid);
            g.drawHorizontalLine ((int) mid, r.getX(), r.getRight());
            static const char* names[] = { "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
            const auto w = r.getWidth() / 9.0f;
            g.setFont (theme::font (theme::type::caption));
            for (int b = 0; b < 9; ++b)
            {
                const auto v = juce::jlimit (-9.0f, 9.0f, deviation[(size_t) b]);
                const auto x = r.getX() + w * (float) b;
                auto bar = juce::Rectangle<float> (x + w * 0.25f, v > 0 ? mid - v * scale : mid, w * 0.5f, std::abs (v) * scale);
                g.setColour (theme::primary.withAlpha (0.8f));
                g.fillRect (bar);
                g.setColour (theme::textDim);
                g.drawText (names[b], juce::Rectangle<float> (x, labels.getY(), w, labels.getHeight()), juce::Justification::centred);
            }
            // 고친 양: 저음(63·125) · 가운데(500·1k) · 존재감(2k·4k) · 공기(8k·16k)
            const int spans[4][2] = { { 0, 1 }, { 3, 4 }, { 5, 6 }, { 7, 8 } };
            g.setColour (theme::orange);
            for (int k = 0; k < 4; ++k)
            {
                if (std::abs (moves[(size_t) k]) < 0.01f)
                    continue;
                const auto y = mid - moves[(size_t) k] * scale;
                const auto x1 = r.getX() + w * (float) spans[k][0] + 4.0f, x2 = r.getX() + w * (float) (spans[k][1] + 1) - 4.0f;
                const float dash[] = { 5.0f, 4.0f };
                g.drawDashedLine ({ x1, y, x2, y }, dash, 2, 2.0f);
            }
        }
    };

    void start()
    {
        run_.setEnabled (false);
        run_.setButtonText (ui::u8 ("곡을 듣는 중이에요…"));
        loudness_.setText (ui::u8 ("렌더하고 재는 중…"), juce::dontSendNotification);
        if (onBusy)
            onBusy (true);
        session_.startMasterAssist (targetLufs(), ceiling_.selected() == 0 ? -1.0f : ceiling_.selected() == 1 ? -0.3f : -2.0f,
                                    [safe = juce::Component::SafePointer<MasteringPage> (this), busy = onBusy] (Session::MasterPlan plan)
        {
            if (busy)
                busy (false);
            if (safe == nullptr)
                return;
            safe->plan_ = plan;
            safe->show();
        });
    }

    void show()
    {
        run_.setEnabled (true);
        run_.setButtonText (ui::u8 ("다시 듣고 맞추기"));
        if (! plan_.ok)
        {
            loudness_.setText (plan_.error.isNotEmpty() ? plan_.error : ui::u8 ("맞추지 못했어요."), juce::dontSendNotification);
            return;
        }
        const auto db = [] (float v) { return (v >= 0 ? "+" : "") + juce::String (v, 1); };
        loudness_.setText (juce::String (plan_.beforeLufs, 1) + " → " + juce::String (plan_.afterLufs, 1) + " LUFS  (" + ui::u8 ("입력 ") + db (plan_.input) + " dB)",
                           juce::dontSendNotification);
        peak_.setText (juce::String (plan_.beforePeakDb, 1) + " → " + juce::String (plan_.afterPeakDb, 1) + " dBTP", juce::dontSendNotification);
        tone_.setText (ui::u8 ("저음 ") + db (plan_.low) + ui::u8 (" · 가운데 ") + db (plan_.mid) + ui::u8 (" · 존재감 ") + db (plan_.presence)
                           + ui::u8 (" · 공기 ") + db (plan_.air) + " dB", juce::dontSendNotification);
        dynamics_.setText (ui::u8 ("글루 ") + juce::String (juce::roundToInt (plan_.glue * 100)) + ui::u8 ("% · 넓이 ") + juce::String (juce::roundToInt (plan_.width * 100)) + "%",
                           juce::dontSendNotification);
        graph_.deviation = plan_.bandDeviation;
        graph_.moves = { plan_.low, plan_.mid, plan_.presence, plan_.air };
        graph_.hasData = true;
        graph_.repaint();
        readKnobs();
        if (onMessage)
            onMessage (ui::u8 ("마스터에 Pulse Master 를 넣었어요 · ") + juce::String (plan_.afterLufs, 1) + " LUFS");
    }

    juce::AudioParameterFloat* param (master::PulseMasterProcessor& p, int i)
    {
        juce::AudioParameterFloat* list[] = { &p.input(), &p.low(), &p.mid(), &p.presence(), &p.air(), &p.glue(), &p.width() };
        return list[i];
    }

    void readKnobs()
    {
        auto* p = processorOf (session_.masterChainPlugin());
        reading_ = true;
        for (int i = 0; i < numKnobs; ++i)
        {
            knobs_[(size_t) i].setEnabled (p != nullptr);
            if (p != nullptr)
                knobs_[(size_t) i].setValue (param (*p, i)->get() * (i >= 5 ? 100.0f : 1.0f), juce::dontSendNotification);
        }
        reading_ = false;
    }

    void knobChanged (int i)
    {
        if (reading_)
            return;
        if (auto* p = processorOf (session_.masterChainPlugin()))
            *param (*p, i) = (float) knobs_[(size_t) i].getValue() / (i >= 5 ? 100.0f : 1.0f);
    }

    Session& session_;
    ui::Segmented target_ { juce::StringArray { ui::u8 ("스트리밍 -14"), ui::u8 ("크게 -9"), ui::u8 ("조용히 -16") } };
    ui::Segmented ceiling_ { juce::StringArray { "-1 dB", "-0.3 dB", "-2 dB" } };
    juce::TextButton run_ { ui::u8 ("듣고 맞추기") };
    std::array<juce::Slider, numKnobs> knobs_;
    bool reading_ = false;
    juce::Label loudness_, peak_, tone_, dynamics_;
    Graph graph_;
    Session::MasterPlan plan_;
};

} // namespace pd
