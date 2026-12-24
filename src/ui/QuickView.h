#pragma once

#include "../engine/Session.h"
#include "../engine/Sounds.h"
#include "../plugins/BuiltIns.h"
#include "Components.h"
#include "Theme.h"

namespace pd
{

/** 노브를 잡았다(true)·놓았다(false)를 알리는 곳. 화면 맨 위(MainComponent)가 채워 두고 Session 의
    오토메이션 쓰기로 넘긴다 (노브는 Session 을 모르므로). */
inline std::function<void (te::AutomatableParameter&, bool)>& paramGestureHook()
{
    static std::function<void (te::AutomatableParameter&, bool)> hook;
    return hook;
}

/** 잡고 놓는 것 없이 돌린 것(단추 · 고르개)을 알리는 곳: 손잡이와 그 앞의 값. 되돌리기에 적힌다 (Session::knobTurned) */
inline std::function<void (te::AutomatableParameter&, float)>& knobTurnedHook()
{
    static std::function<void (te::AutomatableParameter&, float)> hook;
    return hook;
}

/** 악기 '간단히' 화면에 올릴 핵심 파라미터. 악기마다 쓸 만한 것 8개를 한국어 이름으로. */
struct SmartParam
{
    te::AutomatableParameter* param;
    juce::String label;
};

inline juce::Array<SmartParam> smartParameters (te::Plugin& p, int maxCount = 8)
{
    juce::Array<SmartParam> result;
    const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };

    if (auto* synth = dynamic_cast<te::FourOscPlugin*> (&p))
    {
        const std::pair<te::AutomatableParameter*, const char*> map[] = {
            { synth->filterFreq.get(), "밝기" }, { synth->filterResonance.get(), "울림" }, { synth->filterAmount.get(), "필터 움직임" },
            { synth->ampAttack.get(), "어택" }, { synth->ampDecay.get(), "디케이" }, { synth->ampRelease.get(), "릴리즈" },
            { synth->reverbMix.get(), "리버브" }, { synth->masterLevel.get(), "음량" } };
        for (auto& [param, label] : map)
            if (param != nullptr && result.size() < maxCount)
                result.add ({ param, u8 (label) });
        return result;
    }

    using Map = std::vector<std::pair<const char*, const char*>>;
    Map map;
    const auto id = builtInIdOf (p);
    if (id == "pulse-wave")
        map = { { "매크로 1", "매크로 1" }, { "매크로 2", "매크로 2" }, { "매크로 3", "매크로 3" }, { "매크로 4", "매크로 4" },
                { "필터 1 밝기", "밝기" }, { "필터 1 울림", "울림" }, { "음량 어택", "어택" }, { "음량 릴리즈", "릴리즈" } };
    else if (id == "pulse-voice")
        map = { { "굵게 ↔ 어리게", "굵기" }, { "숨", "숨" }, { "부드럽게 ↔ 힘주어", "힘" }, { "꺾기", "꺾기" },
                { "음 잇기", "음 잇기" }, { "떨림", "떨림" }, { "겹쳐 부르기", "겹치기" }, { "음량", "음량" } };
    else if (id == "vial")
        map = { { "Macro 1", "매크로 1" }, { "Macro 2", "매크로 2" }, { "Macro 3", "매크로 3" }, { "Macro 4", "매크로 4" },
                { "Filter 1 Cutoff", "밝기" }, { "Filter 1 Resonance", "울림" }, { "Envelope 1 Attack", "어택" }, { "Envelope 1 Release", "릴리즈" } };
    else if (id == "dexed")
        map = { { "Cutoff", "밝기" }, { "Resonance", "울림" }, { "Algorithm", "알고리즘" }, { "Feedback", "피드백" },
                { "Lfo Rate", "LFO 속도" }, { "Lfo Pm Depth", "비브라토" }, { "Transpose", "조옮김" }, { "Output", "음량" } };
    else if (id == "obxf")
        map = { { "Filter Cutoff", "밝기" }, { "Filter Resonance", "울림" }, { "Filter Env Amount", "필터 움직임" },
                { "Amp Env Attack", "어택" }, { "Amp Env Release", "릴리즈" }, { "Osc 2 Detune", "디튠" }, { "Glide", "글라이드" }, { "Volume", "음량" } };

    for (auto& [name, label] : map)
        for (auto* param : p.getAutomatableParameters())
            if (param->getParameterName() == u8 (name) && result.size() < maxCount)
            {
                const auto own = parameterName (*param); // 프리셋이 이름을 붙인 매크로
                result.add ({ param, own != param->getParameterName() ? own : u8 (label) });
            }

    if (result.isEmpty())
    {
        // 모르는 악기: 엔진이 붙인 Dry/Wet을 빼고 앞에서부터
        auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
        for (auto* param : p.getAutomatableParameters())
        {
            if (ext != nullptr && (param == ext->dryGain.get() || param == ext->wetGain.get()))
                continue;
            if (result.size() < maxCount && ! isUnusedParameter (*param))
                result.add ({ param, parameterName (*param) });
        }
    }
    return result;
}

/** 큰 노브 하나: 위아래로 끌기, 두 번 톡 = 기본값, 이름과 값. */
class QuickKnob : public juce::Component, private juce::Timer
{
public:
    QuickKnob (te::AutomatableParameter& p, const juce::String& label) : param_ (&p), label_ (label)
    {
        addAndMakeVisible (slider_);
        slider_.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        slider_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider_.setRange (0.0, 1.0);
        slider_.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider_.setMouseDragSensitivity (220);
        slider_.setSliderSnapsToMousePosition (false);
        slider_.setWantsKeyboardFocus (false);
        slider_.setValue (p.getCurrentNormalisedValue(), juce::dontSendNotification);
        slider_.setDoubleClickReturnValue (true, p.valueRange.convertTo0to1 (p.getDefaultValue().value_or (p.getCurrentValue())));
        slider_.onValueChange = [this] { if (param_ != nullptr) param_->setNormalisedParameter ((float) slider_.getValue(), juce::sendNotificationSync); repaint(); };
        slider_.onDragStart = [this] { if (param_ != nullptr && paramGestureHook()) paramGestureHook() (*param_, true); };
        slider_.onDragEnd = [this] { if (param_ != nullptr && paramGestureHook()) paramGestureHook() (*param_, false); };
        slider_.setTitle (label);
        startTimerHz (12);
    }

    juce::Slider& slider() { return slider_; }
    const juce::String& label() const { return label_; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label, true));
        g.drawFittedText (label_, r.removeFromBottom (36).removeFromTop (18), juce::Justification::centred, 1, 0.7f);
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        g.drawFittedText (param_ != nullptr ? param_->getCurrentValueAsString() : juce::String(), getLocalBounds().removeFromBottom (18),
                          juce::Justification::centred, 1, 0.6f);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedBottom (36);
        const auto side = juce::jmin (r.getWidth(), r.getHeight());
        slider_.setBounds (r.withSizeKeepingCentre (side, side));
    }

private:
    void timerCallback() override
    {
        if (param_ != nullptr && ! slider_.isMouseButtonDown())
        {
            const auto v = param_->getCurrentNormalisedValue();
            if (std::abs (v - slider_.getValue()) > 1.0e-4)
            {
                slider_.setValue (v, juce::dontSendNotification);
                repaint();
            }
        }
    }

    ParamRef param_;
    juce::String label_;
    juce::Slider slider_;
};

/** 악기 '간단히' 화면: 왼쪽 프리셋 목록(톡 = 바로 바꾸기), 오른쪽 큰 노브 8개, 아래 바로 칠 수 있는 건반.
    악기를 열면 이 화면이 먼저 뜬다. 깊게 만질 때만 '화면'(악기 자체 화면)이나 '파라미터'로. */
class QuickView : public juce::Component, private juce::ListBoxModel, private juce::MidiKeyboardState::Listener, private juce::Timer
{
public:
    QuickView (Session& s, te::Plugin& p) : session_ (s), plugin_ (&p)
    {
        programs_ = session_.programNames (p);
        if (! programs_.isEmpty())
        {
            list_.setModel (this);
            list_.setRowHeight (theme::size::row - theme::space::xs);
            list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
            list_.setOutlineThickness (0);
            addAndMakeVisible (list_);
            list_.selectRow (session_.currentProgram (p), false, true);
            lastProgram_ = session_.currentProgram (p);
        }

        for (auto& sp : smartParameters (p))
            addAndMakeVisible (knobs_.add (new QuickKnob (*sp.param, sp.label)));

        keyboard_.setKeyWidth (34.0f);
        keyboard_.setOctaveForMiddleC (3);
        keyboard_.setAvailableRange (24, 108);
        keyboard_.setLowestVisibleKey (48);
        keyboard_.setScrollButtonsVisible (true);
        keyboard_.setWantsKeyboardFocus (false);
        addAndMakeVisible (keyboard_);
        state_.addListener (this);
        startTimerHz (4);
    }

    ~QuickView() override
    {
        state_.removeListener (this);
        session_.allPreviewNotesOff();
    }

    int numKnobs() const { return knobs_.size(); }
    QuickKnob* knob (int i) const { return knobs_[i]; }
    juce::ListBox& presetList() { return list_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        if (! programs_.isEmpty())
        {
            g.setColour (theme::separator);
            g.fillRect (listArea_.getRight(), listArea_.getY(), 1, listArea_.getHeight());
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const auto keysH = juce::jlimit (64, 120, getHeight() / 4);
        keyboard_.setBounds (r.removeFromBottom (keysH));
        keyboard_.setKeyWidth (juce::jlimit (26.0f, 44.0f, (float) getWidth() / 22.0f));

        if (! programs_.isEmpty())
        {
            listArea_ = r.removeFromLeft (juce::jlimit (160, 300, getWidth() / 4));
            list_.setBounds (listArea_);
        }

        // 노브 8개: 넓으면 4 x 2, 좁으면 2 x 4 (손가락 하나 크기보다 작아지지 않게)
        auto knobs = r.reduced (theme::space::l, theme::space::m);
        const auto n = knobs_.size();
        if (n == 0)
            return;
        const auto cols = knobs.getWidth() >= 4 * 96 ? juce::jmin (4, n) : juce::jmin (2, n);
        const auto rows = (n + cols - 1) / cols;
        const auto cw = knobs.getWidth() / cols, ch = juce::jmin (knobs.getHeight() / rows, cw + 36);
        for (int i = 0; i < n; ++i)
            knobs_[i]->setBounds (knobs.getX() + (i % cols) * cw, knobs.getY() + (i / cols) * ch, cw, ch);
    }

private:
    int getNumRows() override { return programs_.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        auto r = juce::Rectangle<int> (width, height).reduced (theme::space::xs, theme::space::xxs);
        if (selected)
            theme::drawCard (g, r.toFloat(), theme::raisedHi, theme::corner::control);
        g.setColour (selected ? theme::text : theme::text.withAlpha (0.85f));
        g.setFont (theme::font (theme::type::label, selected));
        auto name = programs_[row];
        if (name.contains (" / "))
            name = name.fromLastOccurrenceOf (" / ", false, false); // 폴더는 빼고 이름만
        g.drawFittedText (name, r.reduced (theme::space::s, 0), juce::Justification::centredLeft, 1, 0.8f);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        session_.setProgram (*plugin_, row);
        lastProgram_ = row;
    }

    void handleNoteOn (juce::MidiKeyboardState*, int, int note, float velocity) override
    {
        session_.previewNoteOn (note, juce::jlimit (1, 127, (int) (velocity * 127.0f)));
    }

    void handleNoteOff (juce::MidiKeyboardState*, int, int note, float) override { session_.previewNoteOff (note); }

    void timerCallback() override
    {
        // 머리줄의 ◀ ▶ 로 프리셋을 바꾸면 목록도 따라간다
        const auto now = session_.currentProgram (*plugin_);
        if (now != lastProgram_ && ! programs_.isEmpty())
        {
            lastProgram_ = now;
            list_.selectRow (now, false, true);
        }
    }

    Session& session_;
    te::Plugin::Ptr plugin_;
    juce::StringArray programs_;
    int lastProgram_ = -1;
    juce::ListBox list_;
    juce::Rectangle<int> listArea_;
    juce::OwnedArray<QuickKnob> knobs_;
    juce::MidiKeyboardState state_;
    juce::MidiKeyboardComponent keyboard_ { state_, juce::MidiKeyboardComponent::horizontalKeyboard };
};

} // namespace pd
