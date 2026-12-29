#pragma once

#include "../engine/Session.h"
#include "../engine/Sounds.h"
#include "../plugins/BuiltIns.h"
#include "Components.h"
#include "Theme.h"
#include "ValueText.h"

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

    /** 이름과 값, 두 줄의 높이. 칸이 낮으면 줄 사이를 줄여 손잡이에 준다 */
    static int textHeight (int cellHeight) { return cellHeight < 84 ? 30 : 36; }
    /** 이 크기의 칸에서 손잡이의 지름 */
    static int sideIn (int width, int height) { return juce::jmin (width, height - textHeight (height)); }

    void paint (juce::Graphics& g) override
    {
        auto text = getLocalBounds().removeFromBottom (textHeight (getHeight()));
        const auto line = text.getHeight() / 2;
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label, true));
        g.drawFittedText (label_, text.removeFromTop (line), juce::Justification::centred, 1, 0.7f);
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        g.drawFittedText (param_ != nullptr ? valueText (*param_) : juce::String(), text, juce::Justification::centred, 1, 0.6f);
    }

    void resized() override
    {
        const auto r = getLocalBounds().withTrimmedBottom (textHeight (getHeight()));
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
        keyboard_.setScrollButtonWidth (28); // 손가락으로 (처음 값은 12)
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

    /** 아래의 건반 (낮은 화면을 트랙과 나눠 보면 없다) */
    const juce::Component& keys() const { return keyboard_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        if (! listArea_.isEmpty())
        {
            g.setColour (theme::separator);
            g.fillRect (listArea_.getRight(), listArea_.getY(), 1, listArea_.getHeight());
        }
    }

    void resized() override
    {
        const auto best = choosePlan();
        keyboard_.setVisible (best.keys);
        if (best.keys)
        {
            keyboard_.setBounds (getLocalBounds().removeFromBottom (keysHeight()));
            keyboard_.setKeyWidth (juce::jlimit (26.0f, 44.0f, (float) getWidth() / 22.0f));
        }
        listArea_ = best.list;
        list_.setVisible (! listArea_.isEmpty());
        list_.setBounds (listArea_);
        for (int i = 0; i < knobs_.size(); ++i)
            knobs_[i]->setBounds (best.knobs.getX() + (i % best.cols) * best.cw, best.knobs.getY() + (i / best.cols) * best.ch, best.cw, best.ch);
        repaint();
    }

private:
    struct Plan
    {
        bool keys = true;
        juce::Rectangle<int> list, knobs;
        int cols = 1, cw = 0, ch = 0;
        int side() const { return QuickKnob::sideIn (cw, ch); }
        bool usable() const { return side() >= 44 && cw >= 64; } // 손가락 크기, 이름이 읽히는 폭
    };
    int keysHeight() const { return juce::jlimit (64, 120, getHeight() / 4); }

    /** 손잡이가 손가락 크기는 되게. 자리가 모자라면 목록을 빼고 (머리줄의 ◀ ▶ 와 이름으로도 고른다), 그래도 모자라면 건반을 뺀다.
        (휴대폰에서 목록과 건반을 다 두고 남는 자리에 놓았더니 손잡이가 점만 하거나 아예 안 보였다) */
    Plan choosePlan() const
    {
        Plan best;
        for (const auto keys : { true, false })
            for (const auto list : { true, false })
            {
                if (list && programs_.isEmpty())
                    continue;
                Plan p;
                p.keys = keys;
                auto r = getLocalBounds();
                if (keys)
                    r.removeFromBottom (keysHeight());
                if (list)
                    p.list = r.removeFromLeft (juce::jlimit (160, 300, getWidth() / 4));
                p.knobs = r.reduced (theme::space::l, theme::space::m);
                if (knobs_.isEmpty())
                    return p;
                grid (p);
                if (p.usable())
                    return p;
                if (best.cw == 0 || p.side() > best.side())
                    best = p;
            }
        return best;
    }
    /** 손잡이 8개: 넓으면 4 x 2, 좁으면 2 x 4. 그래서 손가락보다 작아지면 가장 커지는 줄 수로 */
    void grid (Plan& p) const
    {
        const auto n = knobs_.size();
        const auto with = [&] (int cols)
        {
            auto q = p;
            q.cols = juce::jlimit (1, n, cols);
            const auto rows = (n + q.cols - 1) / q.cols;
            q.cw = p.knobs.getWidth() / q.cols;
            q.ch = juce::jmin (p.knobs.getHeight() / rows, q.cw + 36);
            return q;
        };
        auto best = with (p.knobs.getWidth() >= 4 * 96 ? 4 : 2);
        if (! best.usable())
            for (int cols = 1; cols <= n; ++cols)
                if (const auto q = with (cols); q.usable() == best.usable() ? q.side() > best.side() : q.usable())
                    best = q;
        p = best;
    }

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
