#pragma once

#include "SynthParts.h"

namespace pd
{

/** 내장 신스 4OSC (Tracktion) 의 Pulse 화면. 4OSC 는 자체 화면이 없어서 파라미터 목록만 보였다.
    오실레이터 4 · 필터 · 엔벨로프 · LFO · 이펙트 · 연주를 칸(카드)으로 나누고, 그림(파형 · 필터 곡선 · ADSR)은
    지금 값으로 그린다. 칸은 높이가 되면 두 줄, 낮으면 한 줄로 늘어서고 옆으로 민다. */
class FourOscScreen : public SectionScreen, private juce::Timer
{
public:
    FourOscScreen (Session& s, te::FourOscPlugin& synth)
        : SectionScreen ({ parts::u8 ("오실레이터"), parts::u8 ("필터 · 엔벨로프"), parts::u8 ("모듈레이션"), parts::u8 ("이펙트 · 연주") }, lastPage()), session_ (s), synth_ (&synth)
    {
        using namespace parts;
        const auto st = [] (float v) { const auto i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i) + u8 (" 반음"); };
        const auto cents = [] (float v) { const auto i = juce::roundToInt (v); return (i > 0 ? "+" : "") + juce::String (i) + u8 (" 센트"); };
        const auto pct100 = [] (float v) { return percent (v, 100.0f); };
        const auto pct = [] (float v) { return percent (v); };
        const auto time = [] (float v) { return seconds (v); };

        // 오실레이터 4개: 모양 · 음높이 · 미세 · 음량 · 펄스 폭 · 디튠 · 퍼짐 · 보이스
        for (int i = 0; i < synth.oscParams.size(); ++i)
        {
            auto* o = synth.oscParams[i];
            auto sec = std::make_unique<Section> ("OSC " + juce::String (i + 1), 2);
            sec->setMinWidth (220);
            sec->add (std::make_unique<Knob> (o->tune.get(), u8 ("음높이"), st, true));
            sec->add (std::make_unique<Knob> (o->fineTune.get(), u8 ("미세"), cents, true));
            sec->add (std::make_unique<Knob> (o->level.get(), u8 ("음량"), decibels));
            sec->add (std::make_unique<Knob> (o->pulseWidth.get(), u8 ("펄스 폭"), pct100));
            sec->add (std::make_unique<Knob> (o->detune.get(), u8 ("디튠"), [] (float v) { return percent (v, 200.0f); }));
            sec->add (std::make_unique<Knob> (o->spread.get(), u8 ("퍼짐"), [] (float v) { return signedPercent (v); }, true));
            sec->add (std::make_unique<Knob> (o->pan.get(), u8 ("좌우"), [] (float v) { return signedPercent (v, 100.0f); }, true));
            std::vector<std::pair<float, juce::String>> voiceOptions;
            for (int v = 1; v <= 8; ++v)
                voiceOptions.push_back ({ (float) v, juce::String (v) });
            auto& voices = sec->add (std::make_unique<ChoiceCell> (u8 ("보이스"), voiceOptions));
            voices.onChange = [this, i] (float v) { synth_->oscParams[i]->voicesValue = juce::roundToInt (v); repaintGraphs(); };

            auto picker = std::make_unique<ShapePicker> (std::vector<std::pair<int, Shape>> { { 1, Shape::sine }, { 2, Shape::square }, { 3, Shape::saw },
                                                                                             { 4, Shape::triangle }, { 5, Shape::noise } },
                                                         juce::StringArray { u8 ("사인"), u8 ("사각"), u8 ("톱니"), u8 ("삼각"), u8 ("노이즈") });
            picker->onPick = [this, i] (int w) { setOscWave (i, w); };
            sec->setControls (picker.get());
            auto& power = sec->addPower ([this, i] (bool on) { setOscWave (i, on ? juce::jmax (1, lastWave_[(size_t) i]) : 0); });
            power.setTooltip (u8 ("이 오실레이터 켜기 · 끄기"));

            sec->setGraph (std::make_unique<Graph> ([this, i] (juce::Graphics& g, juce::Rectangle<float> r) { drawOscillator (g, r, i); }));
            pickers_.push_back (std::move (picker));
            oscSections_.push_back (sec.get());
            add (std::move (sec), 0);
            lastWave_.push_back (juce::jmax (1, (int) o->waveShapeValue.get()));
        }

        // 필터
        {
            auto sec = std::make_unique<Section> (u8 ("필터"), 3);
            sec->setMinWidth (260);
            sec->add (std::make_unique<Knob> (synth.filterFreq.get(), u8 ("밝기"), [] (float v) { return hertz (noteToHz (v)); }));
            sec->add (std::make_unique<Knob> (synth.filterResonance.get(), u8 ("울림"), pct));
            sec->add (std::make_unique<Knob> (synth.filterAmount.get(), u8 ("엔벨로프 양"), [] (float v) { return signedPercent (v, 100.0f); }, true));
            sec->add (std::make_unique<Knob> (synth.filterKey.get(), u8 ("건반 따라"), pct));
            sec->add (std::make_unique<Knob> (synth.filterVelocity.get(), u8 ("세기 감도"), pct));
            filterType_ = std::make_unique<ui::Segmented> (juce::StringArray { u8 ("끔"), "LP", "HP", "BP", u8 ("노치") });
            filterType_->onChange = [this] (int i)
            {
                synth_->filterTypeValue = i;
                filterSection_->setOn (i != 0);
                repaintGraphs();
            };
            filterSlope_ = std::make_unique<ui::Segmented> (juce::StringArray { "12", "24 dB" });
            filterSlope_->onChange = [this] (int i) { synth_->filterSlopeValue = i == 0 ? 12 : 24; repaintGraphs(); };
            filterRow_.addAndMakeVisible (*filterType_);
            filterRow_.addAndMakeVisible (*filterSlope_);
            filterRow_.onResize = [this]
            {
                auto r = filterRow_.getLocalBounds();
                filterSlope_->setBounds (r.removeFromRight (juce::jlimit (86, 120, r.getWidth() / 3)));
                r.removeFromRight (6);
                filterType_->setBounds (r);
            };
            sec->setControls (&filterRow_);
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r) { drawFilter (g, r); }));
            filterSection_ = sec.get();
            add (std::move (sec), 1);
        }

        // 필터 엔벨로프 · 음량 엔벨로프 (그림은 지금 ADSR)
        {
            auto sec = std::make_unique<Section> (u8 ("필터 엔벨로프"), 4);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (synth.filterAttack.get(), u8 ("어택"), time));
            sec->add (std::make_unique<Knob> (synth.filterDecay.get(), u8 ("디케이"), time));
            sec->add (std::make_unique<Knob> (synth.filterSustain.get(), u8 ("서스테인"), pct));
            sec->add (std::make_unique<Knob> (synth.filterRelease.get(), u8 ("릴리즈"), time));
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                drawEnvelope (g, r, synth_->filterAttack->getCurrentValue(), synth_->filterDecay->getCurrentValue(),
                              synth_->filterSustain->getCurrentValue() / 100.0f, synth_->filterRelease->getCurrentValue());
            }));
            add (std::move (sec), 1);
        }
        {
            auto sec = std::make_unique<Section> (u8 ("음량 엔벨로프"), 4);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (synth.ampAttack.get(), u8 ("어택"), time));
            sec->add (std::make_unique<Knob> (synth.ampDecay.get(), u8 ("디케이"), time));
            sec->add (std::make_unique<Knob> (synth.ampSustain.get(), u8 ("서스테인"), pct));
            sec->add (std::make_unique<Knob> (synth.ampRelease.get(), u8 ("릴리즈"), time));
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                drawEnvelope (g, r, synth_->ampAttack->getCurrentValue(), synth_->ampDecay->getCurrentValue(),
                              synth_->ampSustain->getCurrentValue() / 100.0f, synth_->ampRelease->getCurrentValue());
            }));
            add (std::move (sec), 1);
        }

        // LFO 2개: 모양 · 빠르기 · 깊이 · 보내는 양 + 보낼 곳 (4OSC 모듈레이션 매트릭스)
        for (int i = 0; i < synth.lfoParams.size(); ++i)
        {
            auto* l = synth.lfoParams[i];
            auto sec = std::make_unique<Section> ("LFO " + juce::String (i + 1), 3);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (l->rate.get(), u8 ("빠르기"), [] (float v) { return hertz (v); }));
            sec->add (std::make_unique<Knob> (l->depth.get(), u8 ("깊이"), pct100));
            auto amount = std::make_unique<Knob> (nullptr, u8 ("보내는 양"), [] (float v) { return signedPercent (v, 100.0f); }, true);
            amount->slider().setRange (-1.0, 1.0);
            amount->slider().setValue (0.0, juce::dontSendNotification);
            amount->slider().setDoubleClickReturnValue (true, 0.0);
            amount->onChange = [this, i] { applyLfoAmount (i); };
            lfoAmounts_.push_back (&sec->add (std::move (amount)));

            auto picker = std::make_unique<ShapePicker> (std::vector<std::pair<int, Shape>> { { 1, Shape::sine }, { 2, Shape::triangle }, { 3, Shape::saw },
                                                                                             { 4, Shape::sawDown }, { 5, Shape::square }, { 6, Shape::random } },
                                                         juce::StringArray { u8 ("사인"), u8 ("삼각"), u8 ("톱니 위"), u8 ("톱니 아래"), u8 ("사각"), u8 ("랜덤") });
            picker->onPick = [this, i] (int w) { synth_->lfoParams[i]->waveShapeValue = w; repaintGraphs(); };
            sec->setControls (picker.get());

            auto target = std::make_unique<juce::TextButton>();
            ui::style (*target, ui::Variant::secondary);
            target->onClick = [this, i] { showLfoTargets (i); };
            sec->setFooter (target.get());
            sec->setGraph (std::make_unique<Graph> ([this, i] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                const Shape shapes[] = { Shape::sine, Shape::sine, Shape::triangle, Shape::saw, Shape::sawDown, Shape::square, Shape::random };
                auto* lp = synth_->lfoParams[i];
                const auto depth = juce::jlimit (0.05f, 1.0f, lp->depth->getCurrentValue());
                // 1초에 몇 번 (2초 창): 빠를수록 촘촘히
                const auto cycles = juce::jlimit (1, 24, juce::roundToInt (lp->rate->getCurrentValue() * 2.0f));
                g.setColour (theme::primary);
                g.strokePath (shapePath (shapes[juce::jlimit (0, 6, (int) lp->waveShapeValue.get())], r.withSizeKeepingCentre (r.getWidth(), r.getHeight() * depth), cycles),
                              juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
                g.setColour (theme::textDim);
                g.setFont (theme::small (10.0f));
                g.drawText (u8 ("2초"), r, juce::Justification::bottomRight);
            }));
            lfoTargets_.push_back (std::move (target));
            pickers_.push_back (std::move (picker));
            lfoSections_.push_back (sec.get());
            add (std::move (sec), 2);
        }

        // 모드 엔벨로프 2개: 음을 누를 때마다 도는 ADSR 을 보낼 곳으로 (음높이 내려 찍기 · 필터 쓸기 같은 것)
        for (int e = 0; e < synth.modEnvParams.size(); ++e)
        {
            auto* me = synth.modEnvParams[e];
            const auto index = synth.lfoParams.size() + e; // 보낼 곳 번호: LFO 1 · 2 다음 (4OSC 의 env1 · env2)
            auto sec = std::make_unique<Section> (u8 ("모드 엔벨로프 ") + juce::String (e + 1), 3);
            sec->setMinWidth (250);
            sec->add (std::make_unique<Knob> (me->modAttack.get(), u8 ("어택"), time));
            sec->add (std::make_unique<Knob> (me->modDecay.get(), u8 ("디케이"), time));
            sec->add (std::make_unique<Knob> (me->modSustain.get(), u8 ("서스테인"), pct));
            sec->add (std::make_unique<Knob> (me->modRelease.get(), u8 ("릴리즈"), time));
            auto amount = std::make_unique<Knob> (nullptr, u8 ("보내는 양"), [] (float v) { return signedPercent (v, 100.0f); }, true);
            amount->slider().setRange (-1.0, 1.0);
            amount->slider().setValue (0.0, juce::dontSendNotification);
            amount->slider().setDoubleClickReturnValue (true, 0.0);
            amount->onChange = [this, index] { applyLfoAmount (index); };
            lfoAmounts_.push_back (&sec->add (std::move (amount)));
            auto target = std::make_unique<juce::TextButton>();
            ui::style (*target, ui::Variant::secondary);
            target->onClick = [this, index] { showLfoTargets (index); };
            sec->setFooter (target.get());
            sec->setGraph (std::make_unique<Graph> ([this, e] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                auto* mp = synth_->modEnvParams[e];
                drawEnvelope (g, r, mp->modAttack->getCurrentValue(), mp->modDecay->getCurrentValue(),
                              mp->modSustain->getCurrentValue() / 100.0f, mp->modRelease->getCurrentValue());
            }));
            lfoTargets_.push_back (std::move (target));
            add (std::move (sec), 2);
        }

        // 연주: 보이스 방식 · 글라이드 · 세기 감도 · 전체 음량
        {
            auto sec = std::make_unique<Section> (u8 ("연주"), 3);
            sec->setMinWidth (230);
            sec->add (std::make_unique<Knob> (synth.legato.get(), u8 ("글라이드"), [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
            sec->add (std::make_unique<Knob> (synth.ampVelocity.get(), u8 ("세기 감도"), pct));
            sec->add (std::make_unique<Knob> (synth.masterLevel.get(), u8 ("전체 음량"), decibels));
            voiceMode_ = std::make_unique<ui::Segmented> (juce::StringArray { u8 ("모노"), u8 ("레가토"), u8 ("폴리") });
            voiceMode_->onChange = [this] (int i) { synth_->voiceModeValue = i; };
            sec->setControls (voiceMode_.get());
            // 세기 → 소리 크기 (엔진과 같은 식): 세기 감도를 돌리면 곡선이 바뀐다
            sec->setGraph (std::make_unique<Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r)
            {
                const auto sens = synth_->ampVelocity->getCurrentValue() / 100.0f;
                const auto gainOf = [sens] (float vel) { const auto v = vel * sens + 1.0f - sens; return v * std::pow (25.0f, v) * 0.04f; };
                juce::Path p;
                for (int i = 0; i <= 64; ++i)
                {
                    const auto vel = (float) i / 64.0f;
                    const juce::Point<float> pt { r.getX() + r.getWidth() * vel, r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, gainOf (vel)) };
                    if (i == 0)
                        p.startNewSubPath (pt);
                    else
                        p.lineTo (pt);
                }
                g.setColour (theme::primary);
                g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (theme::textDim);
                g.setFont (theme::small (10.0f));
                g.drawText (u8 ("세기 → 소리 크기"), r, juce::Justification::topLeft);
            }));
            add (std::move (sec), 3);
        }

        // 이펙트: 디스토션 · 코러스 · 딜레이 · 리버브 (칸마다 켜기)
        effect (u8 ("디스토션"), synth.distortionOnValue, { { synth.distortion.get(), u8 ("드라이브"), pct100 } });
        effect (u8 ("코러스"), synth.chorusOnValue,
                { { synth.chorusSpeed.get(), u8 ("빠르기"), [] (float v) { return hertz (v); } },
                  { synth.chorusDepth.get(), u8 ("깊이"), [] (float v) { return juce::String (v, 1) + " ms"; } },
                  { synth.chorusWidth.get(), u8 ("넓이"), pct100 },
                  { synth.chorusMix.get(), u8 ("양"), pct100 } });
        auto& delay = effect (u8 ("딜레이"), synth.delayOnValue,
                              { { synth.delayFeedback.get(), u8 ("되돌림"), decibels },
                                { synth.delayCrossfeed.get(), u8 ("좌우 교차"), decibels },
                                { synth.delayMix.get(), u8 ("양"), pct100 } });
        auto& delayTime = delay.add (std::make_unique<ChoiceCell> (u8 ("길이"), std::vector<std::pair<float, juce::String>> {
                                                                                   { 0.25f, "1/16" }, { 0.5f, "1/8" }, { 0.75f, "1/8." }, { 1.0f, "1/4" },
                                                                                   { 1.5f, "1/4." }, { 2.0f, "1/2" }, { 3.0f, u8 ("3박") }, { 4.0f, u8 ("4박") } }));
        delayTime.onChange = [this] (float v) { synth_->delayValue = v; };
        effect (u8 ("리버브"), synth.reverbOnValue,
                { { synth.reverbSize.get(), u8 ("공간 크기"), pct100 },
                  { synth.reverbDamping.get(), u8 ("먹먹함"), pct100 },
                  { synth.reverbWidth.get(), u8 ("넓이"), pct100 },
                  { synth.reverbMix.get(), u8 ("양"), pct100 } });

        syncFromSynth();
        startTimerHz (15);
    }

    // 테스트에서 쓴다
    parts::ShapePicker& oscWavePicker (int osc) { return *pickers_[(size_t) osc]; }
    ui::Segmented& filterTypeControl() { return *filterType_; }
    juce::TextButton& lfoTargetButton (int i) { return *lfoTargets_[(size_t) i]; }
    parts::Knob& lfoAmountKnob (int i) { return *lfoAmounts_[(size_t) i]; }

    /** LFO 의 보낼 곳 (모듈레이션 대상). */
    struct Target
    {
        juce::String name;
        te::AutomatableParameter* param;
    };
    juce::Array<Target> lfoTargetsList() const
    {
        juce::Array<Target> t;
        t.add ({ parts::u8 ("밝기 (필터)"), synth_->filterFreq.get() });
        t.add ({ parts::u8 ("울림 (필터)"), synth_->filterResonance.get() });
        for (int i = 0; i < synth_->oscParams.size(); ++i)
        {
            t.add ({ parts::u8 ("음높이 · OSC ") + juce::String (i + 1), synth_->oscParams[i]->tune.get() });
            t.add ({ parts::u8 ("펄스 폭 · OSC ") + juce::String (i + 1), synth_->oscParams[i]->pulseWidth.get() });
            t.add ({ parts::u8 ("음량 · OSC ") + juce::String (i + 1), synth_->oscParams[i]->level.get() });
        }
        t.add ({ parts::u8 ("전체 음량"), synth_->masterLevel.get() });
        return t;
    }

    /** 모듈레이션 소스 번호 (0 · 1 = LFO, 2 · 3 = 모드 엔벨로프) 가 지금 보내는 곳들. */
    juce::Array<te::AutomatableParameter*> lfoTargets (int source) const
    {
        juce::Array<te::AutomatableParameter*> found;
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + source);
        for (auto& t : lfoTargetsList())
            if (synth_->getModulationDepth (src, t.param) >= -1.0f)
                found.add (t.param);
        return found;
    }
    /** 첫 보낼 곳 (없으면 nullptr). */
    te::AutomatableParameter* lfoTarget (int source) const { const auto all = lfoTargets (source); return all.isEmpty() ? nullptr : all.getFirst(); }

    /** 보낼 곳 하나를 더하거나 뺀다 (여러 곳에 같은 양으로). */
    void toggleLfoTarget (int source, te::AutomatableParameter* param)
    {
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + source);
        if (synth_->getModulationDepth (src, param) >= -1.0f)
            synth_->clearModulation (src, param);
        else
        {
            const auto amount = (float) lfoAmounts_[(size_t) source]->slider().getValue();
            synth_->setModulationDepth (src, param, std::abs (amount) < 0.01f ? 0.5f : amount);
        }
        static_cast<te::Plugin*> (synth_)->flushPluginStateToValueTree();
        session_.edit().markAsChanged();
        syncLfoTargets();
    }
    juce::String sourceName (int source) const
    {
        const auto lfos = synth_->lfoParams.size();
        return source < lfos ? "LFO " + juce::String (source + 1) : parts::u8 ("모드 엔벨로프 ") + juce::String (source - lfos + 1);
    }

    void setLfoTarget (int lfo, te::AutomatableParameter* param, float amount)
    {
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + lfo);
        for (auto& t : lfoTargetsList())
            if (synth_->getModulationDepth (src, t.param) >= -1.0f)
                synth_->clearModulation (src, t.param);
        if (param != nullptr)
            synth_->setModulationDepth (src, param, juce::jlimit (-1.0f, 1.0f, amount));
        static_cast<te::Plugin*> (synth_)->flushPluginStateToValueTree(); // 매트릭스는 상태 트리에 적어야 저장된다
        session_.edit().markAsChanged();
        syncLfoTargets();
    }

private:
    struct KnobSpec
    {
        te::AutomatableParameter* param;
        juce::String label;
        parts::Format format;
    };

    parts::Section& effect (const juce::String& name, juce::CachedValue<bool>& on, std::vector<KnobSpec> knobs)
    {
        auto sec = std::make_unique<parts::Section> (name, juce::jmin (2, (int) knobs.size()));
        sec->setMinWidth (knobs.size() > 1 ? 200 : 130);
        for (auto& k : knobs)
            sec->add (std::make_unique<parts::Knob> (k.param, k.label, k.format));
        auto* value = &on;
        sec->addPower ([this, value] (bool v) { *value = v; });
        effects_.push_back ({ sec.get(), value });
        return add (std::move (sec), 3);
    }

    static int& lastPage() { static int p = 0; return p; }

    void setOscWave (int osc, int wave)
    {
        auto* o = synth_->oscParams[osc];
        if (wave > 0)
            lastWave_[(size_t) osc] = wave;
        o->waveShapeValue = wave;
        // 켜는데 음량이 바닥이면 들리게 올린다
        if (wave > 0 && o->level->getCurrentValue() <= -99.0f)
            o->level->setParameter (-6.0f, juce::sendNotificationSync);
        syncFromSynth();
        repaintGraphs();
    }

    void applyLfoAmount (int lfo)
    {
        const auto targets = lfoTargets (lfo);
        const auto amount = (float) lfoAmounts_[(size_t) lfo]->slider().getValue();
        if (targets.isEmpty())
        {
            // 보낼 곳 없이 양을 돌리면 밝기로 보낸다 (가장 흔한 쓰임)
            if (std::abs (amount) > 0.01f)
                setLfoTarget (lfo, synth_->filterFreq.get(), amount);
            return;
        }
        const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + lfo);
        for (auto* p : targets)
            synth_->setModulationDepth (src, p, amount);
        amountDirty_ = true;
    }

    void showLfoTargets (int lfo)
    {
        juce::PopupMenu m;
        m.addSectionHeader (sourceName (lfo) + parts::u8 (" 보낼 곳 (여러 곳 고르기)"));
        const auto current = lfoTargets (lfo);
        m.addItem (parts::u8 ("없음 (모두 끊기)"), true, current.isEmpty(), [this, lfo] { setLfoTarget (lfo, nullptr, 0.0f); });
        for (auto& t : lfoTargetsList())
            m.addItem (t.name, true, current.contains (t.param), [this, lfo, p = t.param] { toggleLfoTarget (lfo, p); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (lfoTargets_[(size_t) lfo].get()).withStandardItemHeight (44));
    }

    void syncLfoTargets()
    {
        const auto targets = lfoTargetsList();
        for (int i = 0; i < (int) lfoTargets_.size(); ++i)
        {
            const auto all = lfoTargets (i);
            auto* p = all.isEmpty() ? nullptr : all.getFirst();
            juce::String name = parts::u8 ("없음");
            for (auto& t : targets)
                if (t.param == p)
                    name = t.name;
            if (all.size() > 1)
                name << parts::u8 (" 외 ") << (all.size() - 1);
            const auto text = parts::u8 ("보낼 곳: ") + name;
            if (lfoTargets_[(size_t) i]->getButtonText() != text)
                lfoTargets_[(size_t) i]->setButtonText (text);
            auto& amount = *lfoAmounts_[(size_t) i];
            amount.setDimmed (p == nullptr);
            if (p != nullptr && ! amount.slider().isMouseButtonDown())
            {
                const auto src = (te::FourOscPlugin::ModSource) (te::FourOscPlugin::lfo1 + i);
                const auto d = synth_->getModulationDepth (src, p);
                if (std::abs (d - amount.slider().getValue()) > 1.0e-4)
                {
                    amount.slider().setValue (d, juce::dontSendNotification);
                    amount.repaint();
                }
            }
        }
    }

    /** 신스 쪽 값(되돌리기 · 프리셋으로 바뀐 것까지)을 화면에 맞춘다. */
    void syncFromSynth()
    {
        for (size_t i = 0; i < oscSections_.size(); ++i)
        {
            auto* o = synth_->oscParams[(int) i];
            const auto wave = o->waveShapeValue.get();
            pickers_[i]->setValue (wave);
            oscSections_[i]->setOn (wave > 0);
            oscSections_[i]->choice (0).setValue ((float) o->voicesValue.get());
        }
        for (size_t i = 0; i < lfoSections_.size(); ++i)
            pickers_[oscSections_.size() + i]->setValue (synth_->lfoParams[(int) i]->waveShapeValue.get());
        const auto type = juce::jlimit (0, 4, synth_->filterTypeValue.get());
        if (filterType_->selected() != type)
            filterType_->setSelected (type);
        const auto slope = synth_->filterSlopeValue.get() == 24 ? 1 : 0;
        if (filterSlope_->selected() != slope)
            filterSlope_->setSelected (slope);
        filterSection_->setOn (type != 0);
        const auto mode = juce::jlimit (0, 2, synth_->voiceModeValue.get());
        if (voiceMode_->selected() != mode)
            voiceMode_->setSelected (mode);
        for (auto& [sec, value] : effects_)
            sec->setOn (value->get());
        if (auto* delay = findSection (parts::u8 ("딜레이")))
            delay->choice (0).setValue (synth_->delayValue.get());
        syncLfoTargets();
    }

    void repaintGraphs()
    {
        for (auto& s : sections_)
            if (auto* gr = s->graph())
                gr->repaint();
    }

    void timerCallback() override
    {
        refreshSections();
        // 매트릭스 양은 손을 뗀 뒤 상태에 적는다 (저장되게)
        if (amountDirty_ && ! anyLfoAmountDown())
        {
            amountDirty_ = false;
            static_cast<te::Plugin*> (synth_)->flushPluginStateToValueTree();
            session_.edit().markAsChanged();
        }
        // 되돌리기 · 프리셋은 4번에 1번 (값 몇 개라 가볍다)
        if (++tick_ % 4 == 0)
            syncFromSynth();
    }

    bool anyLfoAmountDown() const
    {
        for (auto* k : lfoAmounts_)
            if (k->slider().isMouseButtonDown())
                return true;
        return false;
    }

    void drawOscillator (juce::Graphics& g, juce::Rectangle<float> r, int i)
    {
        using namespace parts;
        auto* op = synth_->oscParams[i];
        const auto wave = op->waveShapeValue.get();
        if (wave <= 0)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::small (11.0f));
            g.drawText (u8 ("꺼짐"), r, juce::Justification::centred);
            return;
        }
        const Shape shapes[] = { Shape::sine, Shape::sine, Shape::square, Shape::saw, Shape::triangle, Shape::noise };
        // 높이 = 음량, 펄스 폭은 사각파에 그대로, 겹친 보이스는 디튠만큼 다른 주기로 흐리게
        const auto gain = juce::Decibels::decibelsToGain (op->level->getCurrentValue(), -100.0f);
        const auto h = r.getHeight() * juce::jlimit (0.06f, 1.0f, gain);
        const auto voices = juce::jlimit (1, 8, op->voicesValue.get());
        const auto detune = op->detune->getCurrentValue();
        for (int v = voices - 1; v >= 0; --v)
        {
            const auto off = voices > 1 ? ((float) v / (float) (voices - 1) - 0.5f) * detune * 0.6f : 0.0f;
            auto path = shapePath (shapes[juce::jlimit (0, 5, wave)], r.withSizeKeepingCentre (r.getWidth() * (1.0f + off), h), 2, op->pulseWidth->getCurrentValue());
            g.setColour (v == 0 ? theme::primary : theme::primary.withAlpha (0.3f));
            g.strokePath (path, juce::PathStrokeType (v == 0 ? 2.0f : 1.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
        const auto tune = juce::roundToInt (op->tune->getCurrentValue());
        if (tune != 0)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::small (10.0f));
            g.drawText ((tune > 0 ? "+" : "") + juce::String (tune), r, juce::Justification::topRight);
        }
    }

    /** 필터 곡선: 엔진과 같은 계수 (IIR, 같은 Q 식) 로 크기 응답을 그린다. */
    void drawFilter (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto type = synth_->filterTypeValue.get();
        const auto sr = 48000.0;
        const auto cutoff = juce::jlimit (8.0f, 20000.0f, parts::noteToHz (synth_->filterFreq->getCurrentValue()));
        const auto q = 0.70710678118655f / (1.0f - (synth_->filterResonance->getCurrentValue() / 100.0f) * 0.99f);
        const auto make = [&] (float qq)
        {
            switch (type)
            {
                case 1: return juce::IIRCoefficients::makeLowPass (sr, cutoff, qq);
                case 2: return juce::IIRCoefficients::makeHighPass (sr, cutoff, qq);
                case 3: return juce::IIRCoefficients::makeBandPass (sr, cutoff, qq);
                case 4: return juce::IIRCoefficients::makeNotchFilter (sr, cutoff, qq);
                default: return juce::IIRCoefficients();
            }
        };
        const auto c1 = make (q), c2 = make (0.70710678118655f);
        const auto mag = [] (const juce::IIRCoefficients& c, double f, double fs)
        {
            const auto w = juce::MathConstants<double>::twoPi * f / fs;
            const std::complex<double> z1 = std::polar (1.0, -w), z2 = std::polar (1.0, -2.0 * w);
            const auto* k = c.coefficients;
            const auto num = (double) k[0] + (double) k[1] * z1 + (double) k[2] * z2;
            const auto den = 1.0 + (double) k[3] * z1 + (double) k[4] * z2;
            return std::abs (num / den);
        };
        const auto lo = std::log (20.0), hi = std::log (20000.0);
        const auto xOf = [&] (double f) { return r.getX() + r.getWidth() * (float) ((std::log (f) - lo) / (hi - lo)); };
        constexpr double topDb = 18.0, bottomDb = -36.0;
        const auto yOf = [&] (double db) { return r.getY() + r.getHeight() * (float) ((topDb - juce::jlimit (bottomDb, topDb, db)) / (topDb - bottomDb)); };

        g.setColour (theme::lineMid);
        g.drawHorizontalLine ((int) yOf (0.0), r.getX(), r.getRight());
        for (auto f : { 100.0, 1000.0, 10000.0 })
            g.drawVerticalLine ((int) xOf (f), r.getY(), r.getBottom());

        juce::Path p;
        for (int i = 0; i <= 120; ++i)
        {
            const auto f = std::exp (lo + (hi - lo) * i / 120.0);
            double db = 0.0;
            if (type != 0)
            {
                auto m = mag (c1, f, sr);
                if (synth_->filterSlopeValue.get() == 24)
                    m *= mag (c2, f, sr);
                db = juce::Decibels::gainToDecibels (m, -100.0);
            }
            const auto px = xOf (f), py = yOf (db);
            if (i == 0)
                p.startNewSubPath (px, py);
            else
                p.lineTo (px, py);
        }
        auto fill = p;
        fill.lineTo (r.getRight(), r.getBottom());
        fill.lineTo (r.getX(), r.getBottom());
        fill.closeSubPath();
        g.setColour (theme::primary.withAlpha (type != 0 ? 0.16f : 0.06f));
        g.fillPath (fill);
        g.setColour (type != 0 ? theme::primary : theme::textDim);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setFont (theme::small (10.0f));
        if (type != 0)
        {
            g.setColour (theme::text);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ xOf (cutoff), yOf (juce::Decibels::gainToDecibels (mag (c1, cutoff, sr), -100.0)) }));
            g.setColour (theme::textDim);
            g.drawText (parts::hertz (cutoff), r, juce::Justification::topRight);
        }
        else
        {
            g.setColour (theme::textDim);
            g.drawFittedText (parts::u8 ("필터 꺼짐 · LP 를 고르면 밝기가 들려요"), r.toNearestInt(), juce::Justification::centredTop, 2, 0.7f);
        }
    }

    Session& session_;
    te::FourOscPlugin* synth_;
    std::vector<parts::Section*> oscSections_, lfoSections_;
    std::vector<std::pair<parts::Section*, juce::CachedValue<bool>*>> effects_;
    parts::Section* filterSection_ = nullptr;
    std::vector<std::unique_ptr<parts::ShapePicker>> pickers_;
    std::vector<std::unique_ptr<juce::TextButton>> lfoTargets_;
    std::vector<parts::Knob*> lfoAmounts_;
    std::vector<int> lastWave_;
    std::unique_ptr<ui::Segmented> filterType_, filterSlope_, voiceMode_;
    ResizeRow filterRow_;
    int tick_ = 0;
    bool amountDirty_ = false;
};

} // namespace pd
