#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_opengl/juce_opengl.h>
#include "../engine/PluginCatalog.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"
#include "Icons.h"
#include "Widgets.h"
#include "QuickView.h"
#include "AuditionBar.h"
#include "Components.h"

namespace pd
{

/** 플러그인을 ID로 다시 찾는다 (포인터를 오래 들고 있지 않기 위해). */
inline te::Plugin* findPlugin (te::AudioTrack& track, te::EditItemID id)
{
    for (auto* p : track.pluginList.getPlugins())
        if (p->itemID == id)
            return p;

    return nullptr;
}

/** 4OSC는 수십 개 파라미터 중 자주 쓰는 것을 타일에 먼저 보여 준다. */
inline juce::Array<te::AutomatableParameter*> mainParameters (te::Plugin& p, int maxCount)
{
    juce::Array<te::AutomatableParameter*> result;

    if (auto* synth = dynamic_cast<te::FourOscPlugin*> (&p))
    {
        for (auto* param : { synth->filterFreq.get(), synth->filterResonance.get(), synth->ampAttack.get(), synth->ampRelease.get(),
                             synth->reverbMix.get(), synth->masterLevel.get() })
            if (param != nullptr && result.size() < maxCount)
                result.add (param);
        return result;
    }

    // 내장 신스는 타일에 먼저 보일 파라미터를 고른다 (목록 앞쪽이 늘 쓸 만한 것은 아니므로)
    if (builtInIdOf (p) == "vial")
    {
        for (auto* name : { "Macro 1", "Macro 2", "Macro 3", "Macro 4", "Filter 1 Cutoff", "Volume" })
            for (auto* param : p.getAutomatableParameters())
                if (param->getParameterName() == name && result.size() < maxCount)
                    result.add (param);
        if (! result.isEmpty())
            return result;
    }

    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    for (auto* param : p.getAutomatableParameters())
    {
        // 외부 플러그인에 엔진이 붙이는 Dry/Wet은 타일에서 뺀다 (전체 편집에는 있음).
        if (ext != nullptr && (param == ext->dryGain.get() || param == ext->wetGain.get()))
            continue;

        if (result.size() < maxCount)
            result.add (param);
    }

    return result;
}

/** 파라미터 하나에 붙는 노브. 값은 정규화(0~1)로 주고받는다. */
class ParamKnob : public juce::Component, private juce::Timer
{
public:
    /** ownTimer가 false면 값 따라가기를 부모가 refresh()로 해 준다 (줄이 수백 개인 목록에서 타이머를 줄인다). */
    ParamKnob (te::AutomatableParameter& param, bool horizontal, bool ownTimer = true)
        : param_ (&param)
    {
        addAndMakeVisible (slider_);
        slider_.setSliderStyle (horizontal ? juce::Slider::LinearHorizontal : juce::Slider::RotaryHorizontalVerticalDrag);
        slider_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider_.setRange (0.0, 1.0);
        slider_.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider_.setWantsKeyboardFocus (false);
        slider_.setViewportIgnoreDragFlag (true); // 노브를 돌릴 때 타일 줄이 같이 밀리지 않게
        slider_.setSliderSnapsToMousePosition (false);
        slider_.setValue (param.getCurrentNormalisedValue(), juce::dontSendNotification);
        slider_.setDoubleClickReturnValue (true, param.valueRange.convertTo0to1 (param.getDefaultValue().value_or (param.getCurrentValue())));
        slider_.onValueChange = [this]
        {
            if (param_ != nullptr)
                param_->setNormalisedParameter ((float) slider_.getValue(), juce::sendNotificationSync);
            repaint();
        };

        name_ = param.getParameterName();
        horizontal_ = horizontal;
        if (ownTimer)
            startTimerHz (10);
    }

    /** 파라미터 값이 바뀌었으면 노브를 따라가게 한다. */
    void refresh() { timerCallback(); }

    juce::Slider& slider() { return slider_; }

    void paint (juce::Graphics& g) override
    {
        if (param_ == nullptr)
            return;

        g.setColour (theme::text);
        g.setFont (theme::font (11.5f, true));
        auto r = getLocalBounds();

        if (horizontal_)
        {
            g.drawFittedText (name_, r.removeFromLeft (getWidth() * 2 / 5).reduced (4, 0), juce::Justification::centredLeft, 1, 0.7f);
            g.setColour (theme::textDim);
            g.setFont (theme::small (11.0f));
            g.drawText (param_->getCurrentValueAsString(), r.removeFromRight (70).reduced (4, 0), juce::Justification::centredRight);
        }
        else
        {
            g.drawFittedText (name_, r.removeFromBottom (28).removeFromTop (14), juce::Justification::centred, 1, 0.6f);
            g.setColour (theme::textDim);
            g.setFont (theme::small (10.5f));
            g.drawFittedText (param_->getCurrentValueAsString(), getLocalBounds().removeFromBottom (14), juce::Justification::centred, 1, 0.6f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (horizontal_)
            slider_.setBounds (r.withTrimmedLeft (getWidth() * 2 / 5).withTrimmedRight (74));
        else
            slider_.setBounds (r.withTrimmedBottom (28));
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

    te::AutomatableParameter::Ptr param_;
    juce::Slider slider_;
    juce::String name_;
    bool horizontal_ = false;
};

/** 떠 있는 창의 판: 짙은 바탕, 머리줄, 맨 위 색 띠. */
inline void paintOverlayCard (juce::Graphics& g, juce::Rectangle<int> card, int headerHeight, juce::Colour colour)
{
    theme::drawCard (g, card.toFloat(), theme::surface, 10.0f, theme::raisedHi);
    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (card.reduced (1));
    g.setColour (theme::raised);
    g.fillRect (card.withHeight (headerHeight));
    g.setColour (colour);
    g.fillRect (card.withHeight (3));
}

/** 화면 전체를 덮는 창 (플러그인 편집 등). 닫을 때 onClose를 부른다. */

/** 플러그인 자체 화면을 만든다 (내장 플러그인 또는 화면이 있는 외부 플러그인). 없으면 nullptr. */
inline EditorPtr createNativeEditor (te::Plugin& p)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    auto* instance = ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
    if (instance == nullptr)
        return {};

    if (auto* wrapped = dynamic_cast<WrappedProcessor*> (instance))
        return wrapped->createInnerEditor();

    if (instance->hasEditor() && instance->getActiveEditor() == nullptr)
        return EditorPtr (instance->createEditorAndMakeActive());

    return {};
}

inline bool hasNativeEditor (te::Plugin& p)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    auto* instance = ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
    if (instance == nullptr)
        return false;

    if (auto* wrapped = dynamic_cast<WrappedProcessor*> (instance))
        return wrapped->inner().hasEditor();

    if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (instance))
        return bridged->remoteHasEditor();

    return instance->hasEditor();
}

/** 프로그램(프리셋) 이름 표시: "폴더 / 이름"이면 이름만, 아니면 "번호  이름". */
inline juce::String programLabel (Session& session, te::Plugin& p)
{
    const auto names = session.programNames (p);
    const auto current = session.currentProgram (p);
    if (! juce::isPositiveAndBelow (current, names.size()))
        return "-";

    const auto name = names[current].trim();
    return name.contains (" / ") ? name.fromFirstOccurrenceOf (" / ", false, false)
                                 : juce::String (current + 1).paddedLeft ('0', 2) + "  " + name;
}

/** 프로그램 고르기 메뉴. "폴더 / 이름" 꼴이면 폴더별 하위 메뉴로 묶는다 (OB-Xf 공장 패치처럼 수백 개일 때). */
inline void showProgramMenu (Session& session, te::Plugin& p, juce::Component& target, std::function<void (int)> choose)
{
    const auto names = session.programNames (p);
    const auto current = session.currentProgram (p);

    juce::PopupMenu m;
    juce::StringArray folders;
    std::map<juce::String, juce::PopupMenu> byFolder;
    for (int i = 0; i < names.size(); ++i)
    {
        const auto name = names[i].trim();
        if (name.contains (" / "))
        {
            const auto folder = name.upToFirstOccurrenceOf (" / ", false, false);
            folders.addIfNotAlreadyThere (folder);
            byFolder[folder].addItem (name.fromFirstOccurrenceOf (" / ", false, false), true, i == current, [choose, i] { choose (i); });
        }
        else
        {
            m.addItem (juce::String (i + 1).paddedLeft ('0', 2) + "  " + name, true, i == current, [choose, i] { choose (i); });
        }
    }
    for (const auto& f : folders)
        m.addSubMenu (f, byFolder[f]);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target)
                         .withStandardItemHeight (40)
                         .withMaximumNumColumns (folders.isEmpty() ? 2 : 1));
}

/** 컴포넌트 아래 어딘가에 자기 OpenGL 화면을 붙인 것이 있는지 (Vial 등). */
inline bool usesOwnOpenGL (juce::Component& c)
{
    if (juce::OpenGLContext::getContextAttachedTo (c) != nullptr)
        return true;

    for (auto* child : c.getChildren())
        if (usesOwnOpenGL (*child))
            return true;

    return false;
}

/** 플러그인 자체 화면을 주어진 칸에 맞춰 넣는다.
    - 크기를 바꿀 수 있는 화면(Vial·OB-Xf 등)은 그 크기로 다시 그리게 하고 (선명하다),
    - 못 바꾸는 화면(Dexed 등)은 비율을 지켜 늘이거나 줄인다.
    칸 크기가 바뀌는 동안(손잡이를 끄는 중)은 잠깐 기다렸다가 한 번만 맞춘다. */
class EmbeddedEditorHolder : public juce::Component, private juce::Timer, private juce::ComponentListener
{
public:
    explicit EmbeddedEditorHolder (EditorPtr editor) : editor_ (std::move (editor))
    {
        naturalW_ = juce::jmax (1, editor_->getWidth());
        naturalH_ = juce::jmax (1, editor_->getHeight());
        addAndMakeVisible (*editor_);
        editor_->addComponentListener (this);
        setOpaque (true);
    }

    ~EmbeddedEditorHolder() override
    {
        editor_->removeComponentListener (this);
        editor_.reset(); // 플러그인보다 먼저 지운다
    }

    juce::AudioProcessorEditor& editor() { return *editor_; }
    /** 원래 크기에 견준 보이는 배율. */
    float scale() const { return shownScale_; }

    void paint (juce::Graphics& g) override { g.fillAll (theme::editorBack); }

    void resized() override
    {
        if (! fittedOnce_)
            fitNow();
        else
            startTimer (140);
    }

    void fitNow()
    {
        stopTimer();
        if (getWidth() < 20 || getHeight() < 20)
            return;

        const juce::ScopedValueSetter<bool> guard (fitting_, true);
        fittedOnce_ = true;
        const auto availW = (float) getWidth(), availH = (float) getHeight();
        const auto fit = juce::jlimit (0.1f, 2.5f, juce::jmin (availW / (float) naturalW_, availH / (float) naturalH_));

        float transformScale = fit;
        if (editor_->isResizable())
        {
            editor_->setTransform ({});
            editor_->setBoundsConstrained ({ 0, 0, juce::roundToInt ((float) naturalW_ * fit), juce::roundToInt ((float) naturalH_ * fit) });
            // 최소 크기 때문에 아직 크면 남은 만큼만 줄인다
            transformScale = juce::jmin (1.0f, availW / (float) juce::jmax (1, editor_->getWidth()),
                                         availH / (float) juce::jmax (1, editor_->getHeight()));
        }

        const auto shownW = (float) editor_->getWidth() * transformScale, shownH = (float) editor_->getHeight() * transformScale;
        const auto x = (availW - shownW) * 0.5f, y = (availH - shownH) * 0.5f;
        editor_->setTopLeftPosition (0, 0);
        editor_->setTransform (juce::AffineTransform::scale (transformScale).translated (std::round (x), std::round (y)));
        shownScale_ = shownW / (float) naturalW_;
    }

private:
    void timerCallback() override { fitNow(); }

    void componentMovedOrResized (juce::Component&, bool, bool wasResized) override
    {
        // 플러그인이 스스로 크기를 바꾸면 (탭 전환 등) 그 크기를 새 기준으로 삼는다
        if (wasResized && ! fitting_ && ! editor_->isResizable())
        {
            naturalW_ = juce::jmax (1, editor_->getWidth());
            naturalH_ = juce::jmax (1, editor_->getHeight());
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<EmbeddedEditorHolder> (this)]
                                             { if (safe) safe->fitNow(); });
        }
    }

    EditorPtr editor_;
    int naturalW_ = 1, naturalH_ = 1;
    float shownScale_ = 1.0f;
    bool fitting_ = false, fittedOnce_ = false;
};

/** 모든 파라미터를 줄로 늘어놓는 범용 화면 (어떤 플러그인이든 동작). 넓으면 두 줄로 나눈다. */
class GenericParameterView : public juce::Component, private juce::Timer
{
public:
    explicit GenericParameterView (te::Plugin& plugin)
    {
        addAndMakeVisible (viewport_);
        viewport_.setViewedComponent (&content_, false);
        viewport_.setScrollBarsShown (true, false);
        viewport_.setScrollBarThickness (10);
        viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);

        for (auto* p : plugin.getAutomatableParameters())
            content_.addAndMakeVisible (rows_.add (new ParamKnob (*p, true, false)));
        startTimerHz (10);
    }

    int numRows() const { return rows_.size(); }

    void timerCallback() override
    {
        // 화면에 보이는 줄만 값을 따라간다 (Vial처럼 파라미터가 수백 개여도 가볍게)
        const auto visible = viewport_.getViewArea();
        for (auto* row : rows_)
            if (row->getBounds().intersects (visible))
                row->refresh();
    }

    void resized() override
    {
        viewport_.setBounds (getLocalBounds());
        const auto width = getWidth() - viewport_.getScrollBarThickness() - 4;
        const auto columns = width >= 820 ? 2 : 1;
        const auto rowH = 48;
        const auto perColumn = (rows_.size() + columns - 1) / columns;
        const auto colW = width / columns;
        content_.setSize (width, juce::jmax (getHeight(), perColumn * rowH + 8));
        for (int i = 0; i < rows_.size(); ++i)
            rows_[i]->setBounds ((i / perColumn) * colW + 6, 4 + (i % perColumn) * rowH, colW - 12, rowH);
    }

private:
    juce::Viewport viewport_;
    juce::Component content_;
    juce::OwnedArray<ParamKnob> rows_;
};

/** 플러그인 영역 안에 붙여 띄운 플러그인 화면 (Logic for iPad의 Plug-in 보기).
    머리줄: 뒤로 · 이름 · 프리셋(◀ 이름 ▶) · 켜기/끄기 · 자체 화면/파라미터 · 크게 보기 */
class PluginDetailView : public juce::Component, private juce::Timer
{
public:
    /** 보기: 간단히(악기 핵심 노브·프리셋·건반) / 화면(플러그인 자체 화면) / 파라미터(전체 목록). */
    enum class View { quick = 0, native = 1, params = 2 };

    PluginDetailView (Session& s, te::AudioTrack& track, te::Plugin& plugin, EditorPtr nativeEditor, bool quick = false)
        : session_ (s), plugin_ (&plugin), trackId_ (track.itemID), colour_ (track.getColour()), name_ (plugin.getName())
    {
        setOpaque (true);
        native_ = nativeEditor != nullptr;
        canShowNative_ = hasNativeEditor (plugin) && dynamic_cast<bridge::BridgedInstance*> (instanceOf (plugin)) == nullptr;
        isInstrument_ = s.instrumentOf (track) == &plugin;
        view_ = native_ ? View::native : (quick && isInstrument_ ? View::quick : View::params);

        if (native_)
            body_ = std::make_unique<EmbeddedEditorHolder> (std::move (nativeEditor));
        else if (view_ == View::quick)
            body_ = std::make_unique<QuickView> (s, plugin);
        else
            body_ = std::make_unique<GenericParameterView> (plugin);
        addAndMakeVisible (*body_);

        addAndMakeVisible (back_);
        back_.setTooltip (juce::String::fromUTF8 ("플러그인 목록으로"));
        back_.onClick = [this] { if (onBack) onBack(); };

        addAndMakeVisible (power_);
        power_.setClickingTogglesState (true);
        power_.setToggleState (plugin.isEnabled(), juce::dontSendNotification);
        power_.onClick = [this] { session_.setPluginEnabled (*plugin_, power_.getToggleState()); repaint(); };

        if (! session_.programNames (plugin).isEmpty())
        {
            for (auto* b : { (juce::Component*) &program_, (juce::Component*) &prev_, (juce::Component*) &next_ })
                addAndMakeVisible (b);
            program_.onClick = [this]
            {
                showProgramMenu (session_, *plugin_, program_, [this] (int i) { session_.setProgram (*plugin_, i); updateProgram(); });
            };
            prev_.onClick = [this] { stepProgram (-1); };
            next_.onClick = [this] { stepProgram (1); };
            updateProgram();
        }

        // 보기 바꾸기: 있는 것만 칸으로
        if (isInstrument_)
            views_.add (View::quick);
        if (canShowNative_)
            views_.add (View::native);
        views_.add (View::params);
        if (views_.size() > 1)
        {
            juce::StringArray names;
            for (auto v : views_)
                names.add (v == View::quick ? juce::String::fromUTF8 ("간단히") : v == View::native ? juce::String::fromUTF8 ("화면")
                                                                                                      : juce::String::fromUTF8 ("파라미터"));
            mode_ = std::make_unique<ui::Segmented> (names);
            mode_->setSelected (views_.indexOf (view_));
            mode_->onChange = [this] (int i) { if (onSwitchView) onSwitchView (views_[i]); };
            addAndMakeVisible (*mode_);
        }

        // 악기 자체 화면·파라미터 보기 아래: 루프로 듣고 건반으로 소리 잡기 (간단히 보기에는 건반이 이미 있다)
        if (isInstrument_ && view_ != View::quick)
        {
            audition_ = std::make_unique<AuditionBar> (s);
            audition_->onHeightChanged = [this] { resized(); };
            addAndMakeVisible (*audition_);
        }

        addAndMakeVisible (maximize_);
        maximize_.setTooltip (juce::String::fromUTF8 ("크게 보기"));
        maximize_.onClick = [this] { if (onToggleMaximize) onToggleMaximize(); };

        startTimerHz (4);
    }

    ~PluginDetailView() override
    {
        body_.reset(); // 자체 화면을 플러그인보다 먼저 지운다
    }

    std::function<void()> onBack, onToggleMaximize;
    std::function<void (View)> onSwitchView;
    View view() const { return view_; }
    ui::Segmented* viewControl() { return mode_.get(); }
    QuickView* quickView() { return view_ == View::quick ? static_cast<QuickView*> (body_.get()) : nullptr; }

    te::EditItemID pluginId() const { return plugin_->itemID; }
    te::EditItemID trackId() const { return trackId_; }
    te::Plugin& plugin() { return *plugin_; }
    bool isNative() const { return native_; }
    bool pluginStillExists() const { return plugin_->getOwnerTrack() != nullptr; }

    EmbeddedEditorHolder* nativeHolder() { return native_ ? static_cast<EmbeddedEditorHolder*> (body_.get()) : nullptr; }

    /** 자체 화면이 OpenGL로 그리는지. 숨기면 OpenGL 문맥이 떨어지므로 한 번 본 것은 기억하고,
        막 연 뒤 잠깐(문맥이 붙기 전)은 그렇다고 본다. */
    bool editorUsesOpenGL()
    {
        auto* holder = nativeHolder();
        if (holder == nullptr)
            return false;
        if (! usesGL_ && usesOwnOpenGL (holder->editor()))
            usesGL_ = true;
        return usesGL_ || juce::Time::getMillisecondCounter() - createdAt_ < 800;
    }
    GenericParameterView* parameterView() { return view_ == View::params ? static_cast<GenericParameterView*> (body_.get()) : nullptr; }
    juce::Button& programButton() { return program_; }
    juce::Button& maximizeButton() { return maximize_; }
    juce::Button& backButton() { return back_; }

    void setMaximized (bool m)
    {
        maximize_.setIcon (m ? icons::Kind::collapse : icons::Kind::expand);
        maximize_.setTooltip (m ? juce::String::fromUTF8 ("원래 크기") : juce::String::fromUTF8 ("크게 보기"));
    }

    /** 다른 창이 위를 덮을 때 자체 화면을 숨긴다 (OpenGL 화면은 위에 그린 것을 뚫고 보이므로). */
    void setBodyHidden (bool hidden)
    {
        if (body_ != nullptr)
            body_->setVisible (! hidden);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        auto header = getLocalBounds().removeFromTop (headerHeight);
        paintMenuBarLike (g, header);

        g.setColour (colour_);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) nameArea_.getX(), (float) nameArea_.getCentreY() - 5.0f, 10.0f, 10.0f), 3.0f);
        g.setColour (plugin_->isEnabled() ? theme::text : theme::textDim);
        g.setFont (theme::font (16.0f, true));
        g.drawFittedText (name_, nameArea_.withTrimmedLeft (18), juce::Justification::centredLeft, 1, 0.75f);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto header = r.removeFromTop (headerHeight).reduced (6, 5);
        const auto button = header.getHeight();

        back_.setBounds (header.removeFromLeft (button + 8));
        header.removeFromLeft (6);
        maximize_.setBounds (header.removeFromRight (button + 4));
        header.removeFromRight (6);
        power_.setBounds (header.removeFromRight (button + 4));
        header.removeFromRight (6);
        if (mode_ != nullptr)
        {
            mode_->setBounds (header.removeFromRight ((getWidth() < 620 ? 62 : 80) * views_.size()).reduced (0, 2));
            header.removeFromRight (8);
        }

        if (program_.isVisible())
        {
            // 좁으면 이름 칸을 줄이고 프리셋을 넓게
            const auto programWidth = juce::jlimit (150, 380, header.getWidth() - juce::jmin (220, header.getWidth() / 3));
            auto programArea = header.removeFromRight (programWidth);
            next_.setBounds (programArea.removeFromRight (button));
            programArea.removeFromRight (4);
            prev_.setBounds (programArea.removeFromLeft (button));
            programArea.removeFromLeft (4);
            program_.setBounds (programArea);
            header.removeFromRight (8);
        }

        nameArea_ = header;
        if (audition_ != nullptr)
        {
            audition_->setForcedFold (getHeight() < 400);
            audition_->setBounds (r.removeFromBottom (audition_->preferredHeight()));
        }
        body_->setBounds (r);
    }

    AuditionBar* auditionBar() { return audition_.get(); }

    static constexpr int headerHeight = 52;

private:
    static juce::AudioPluginInstance* instanceOf (te::Plugin& p)
    {
        auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
        return ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
    }

    static void paintMenuBarLike (juce::Graphics& g, juce::Rectangle<int> r)
    {
        g.setColour (theme::surface);
        g.fillRect (r);
        g.setColour (theme::separator);
        g.fillRect (r.removeFromBottom (1));
    }

    void stepProgram (int delta)
    {
        const auto count = session_.programNames (*plugin_).size();
        if (count <= 0)
            return;
        const auto next = (session_.currentProgram (*plugin_) + delta + count) % count;
        session_.setProgram (*plugin_, next);
        updateProgram();
    }

    void updateProgram()
    {
        if (! program_.isVisible())
            return;
        const auto text = programLabel (session_, *plugin_);
        if (program_.getButtonText() != text)
            program_.setButtonText (text);
    }

    void timerCallback() override
    {
        updateProgram();
        if (power_.getToggleState() != plugin_->isEnabled())
        {
            power_.setToggleState (plugin_->isEnabled(), juce::dontSendNotification);
            repaint();
        }
    }

    Session& session_;
    te::Plugin::Ptr plugin_; // 화면이 떠 있는 동안 플러그인이 지워지지 않게
    const te::EditItemID trackId_;
    juce::Colour colour_;
    juce::String name_;
    bool native_ = false, canShowNative_ = false, usesGL_ = false, isInstrument_ = false;
    View view_ = View::params;
    juce::Array<View> views_;
    std::unique_ptr<ui::Segmented> mode_;
    std::unique_ptr<AuditionBar> audition_;
    const juce::uint32 createdAt_ = juce::Time::getMillisecondCounter();
    std::unique_ptr<juce::Component> body_;
    juce::Rectangle<int> nameArea_;
    IconButton back_ { "Back", icons::Kind::back }, power_ { "Bypass", icons::Kind::power, true },
               prev_ { "Previous preset", icons::Kind::left }, next_ { "Next preset", icons::Kind::right },
               maximize_ { "Maximize", icons::Kind::expand };
    juce::TextButton program_;
};

/** 플러그인 타일 하나 (Logic의 Plug-in Tile): 이름 · 켜기/끄기 · 노브 몇 개 · 순서 · 빼기 · 전체 편집. */
class PluginTile : public juce::Component, private juce::Timer
{
public:
    PluginTile (Session& s, te::AudioTrack& track, te::Plugin& p, bool isInstrument)
        : session_ (s), trackId_ (track.itemID), pluginId_ (p.itemID), instrument_ (isInstrument)
    {
        name_ = p.getName();
        if (const auto* info = findEffect (p.getPluginType()))
            source_ = info->source;
        else if (dynamic_cast<te::FourOscPlugin*> (&p) != nullptr)
            source_ = "Tracktion 4OSC";
        else if (auto id = builtInIdOf (p); id.isNotEmpty())
            source_ = findBuiltIn (id)->licence + juce::String::fromUTF8 (" · ") + findBuiltIn (id)->manufacturer;
        else if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
            source_ = (ext->desc.pluginFormatName == bridge::formatName ? juce::String::fromUTF8 ("VST3 브리지") : ext->desc.pluginFormatName)
                      + juce::String::fromUTF8 (" · ") + ext->desc.manufacturerName;

        if (! session_.programNames (p).isEmpty())
        {
            addAndMakeVisible (program_);
            program_.onClick = [this] { showProgramMenu(); };
            updateProgramText();
            startTimerHz (2);
        }

        if (hasNativeEditor (p))
        {
            addAndMakeVisible (native_);
            native_.onClick = [this] { if (onOpenNativeEditor) onOpenNativeEditor (pluginId_); };
        }

        for (auto* param : mainParameters (p, instrument_ ? 6 : 4))
            addAndMakeVisible (knobs_.add (new ParamKnob (*param, false)));

        addAndMakeVisible (power_);
        power_.setClickingTogglesState (true);
        power_.setToggleState (p.isEnabled(), juce::dontSendNotification);
        power_.onClick = [this]
        {
            if (auto* pl = plugin())
                session_.setPluginEnabled (*pl, power_.getToggleState());
            repaint();
        };

        for (auto* b : { &left_, &right_, &remove_ })
        {
            addAndMakeVisible (*b);
            b->setVisible (! instrument_);
        }
        left_.onClick = [this] { if (auto* pl = plugin()) session_.movePlugin (*pl, -1); if (onChanged) onChanged(); };
        right_.onClick = [this] { if (auto* pl = plugin()) session_.movePlugin (*pl, 1); if (onChanged) onChanged(); };
        remove_.onClick = [this] { if (auto* pl = plugin()) session_.removePlugin (*pl); if (onChanged) onChanged(); };

        addAndMakeVisible (edit_);
        edit_.onClick = [this] { if (onOpenEditor) onOpenEditor (pluginId_); };
    }

    std::function<void()> onChanged;
    std::function<void (te::EditItemID)> onOpenEditor, onOpenNativeEditor;
    juce::Button& programButton() { return program_; }
    juce::Button& nativeButton() { return native_; }
    te::EditItemID pluginId() const { return pluginId_; }

    te::Plugin* plugin() const
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId_)))
            return findPlugin (*t, pluginId_);
        return nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        auto* p = plugin();
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId_));
        const auto enabled = p != nullptr && p->isEnabled();
        auto card = getLocalBounds().toFloat().reduced (2.0f).withTrimmedRight (5.0f).withTrimmedBottom (5.0f);

        // Logic 플러그인 타일: 짙은 판 + 머리줄, 맨 위에 가는 색 띠 (악기는 트랙 색, 꺼지면 회색)
        theme::drawCard (g, card, theme::surface, 6.0f, theme::raised);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (card.toNearestInt());
            g.setColour (theme::raised);
            g.fillRect (card.withHeight (headerHeight));
            g.setColour (! enabled ? theme::textDim : (instrument_ && t != nullptr ? t->getColour() : theme::blue));
            g.fillRect (card.withHeight (3.0f));
        }

        g.setColour (enabled ? theme::text : theme::textDim);
        g.setFont (theme::font (14.0f, true));
        g.drawFittedText (name_, card.toNearestInt().withHeight ((int) headerHeight).reduced (10, 0).withTrimmedRight (40),
                          juce::Justification::centredLeft, 1, 0.7f);
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.5f));
        g.drawText (instrument_ ? juce::String::fromUTF8 ("INSTRUMENT · ") + source_ : source_.toUpperCase(),
                    card.toNearestInt().withTop ((int) card.getY() + (int) headerHeight + 4).withHeight (14).reduced (10, 0),
                    juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto card = getLocalBounds().reduced (2).withTrimmedRight (5).withTrimmedBottom (5);
        power_.setBounds (card.getRight() - 42, card.getY() + 4, 38, (int) headerHeight - 6);

        auto body = card.withTrimmedTop ((int) headerHeight + 20).reduced (8, 4);
        auto footer = body.removeFromBottom (40);
        edit_.setBounds (footer.removeFromRight (native_.isVisible() ? 52 : 64));
        if (native_.isVisible())
        {
            footer.removeFromRight (4);
            native_.setBounds (footer.removeFromRight (52));
        }
        if (program_.isVisible())
        {
            auto row = body.removeFromBottom (38);
            body.removeFromBottom (4);
            program_.setBounds (row);
        }
        if (! instrument_)
        {
            left_.setBounds (footer.removeFromLeft (36));
            footer.removeFromLeft (3);
            right_.setBounds (footer.removeFromLeft (36));
            footer.removeFromLeft (3);
            remove_.setBounds (footer.removeFromLeft (36));
        }

        const auto columns = 2;
        const auto rows = (knobs_.size() + columns - 1) / columns;
        if (rows == 0)
            return;

        const auto cellW = body.getWidth() / columns;
        const auto cellH = juce::jmin (96, body.getHeight() / rows);
        for (int i = 0; i < knobs_.size(); ++i)
            knobs_[i]->setBounds (body.getX() + (i % columns) * cellW, body.getY() + (i / columns) * cellH, cellW, cellH);
    }

    static constexpr float headerHeight = 42.0f;

private:
    void updateProgramText()
    {
        if (auto* p = plugin())
        {
            const auto text = programLabel (session_, *p);
            if (program_.getButtonText() != text)
                program_.setButtonText (text);
        }
    }

    void timerCallback() override { updateProgramText(); }

    void showProgramMenu()
    {
        if (auto* p = plugin())
            pd::showProgramMenu (session_, *p, program_, [this] (int i)
            {
                if (auto* pl = plugin())
                    session_.setProgram (*pl, i);
                updateProgramText();
            });
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        // 타일 머리(이름)를 톡 누르면 플러그인 화면을 연다 (Logic과 같음)
        if (e.mouseWasClicked() && e.getPosition().y < (int) headerHeight + 6 && onOpenNativeEditor != nullptr && onOpenEditor != nullptr)
        {
            if (native_.isVisible())
                onOpenNativeEditor (pluginId_);
            else
                onOpenEditor (pluginId_);
        }
    }

    Session& session_;
    const te::EditItemID trackId_, pluginId_;
    const bool instrument_;
    juce::String name_, source_;
    juce::OwnedArray<ParamKnob> knobs_;
    IconButton power_ { "Bypass", icons::Kind::power, true };
    IconButton left_ { "Move left", icons::Kind::left }, right_ { "Move right", icons::Kind::right },
               remove_ { "Remove", icons::Kind::close };
    juce::TextButton edit_ { juce::String::fromUTF8 ("편집") };
    juce::TextButton native_ { juce::String::fromUTF8 ("화면") };
    juce::TextButton program_;
};

/** Plug-ins 영역: 선택한 트랙의 악기 + 이펙트 타일을 가로로 늘어놓고, 끝에 '이펙트 추가'.
    타일에서 플러그인을 열면 이 영역 안에 그 플러그인 화면이 붙어서 뜬다 (Logic for iPad처럼).
    위의 트랙·재생은 그대로 쓸 수 있고, 크게 보기를 누르면 아래 영역이 커진다. */
class PluginsArea : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    explicit PluginsArea (Session& s) : session_ (s)
    {
        setOpaque (true);
        addAndMakeVisible (viewport_);
        viewport_.setViewedComponent (&content_, false);
        viewport_.setScrollBarsShown (false, true);
        viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
        content_.addAndMakeVisible (add_);
        add_.onClick = [this] { showAddMenu(); };
        session_.addListener (this);
        rebuild();
        startTimerHz (4);
    }

    ~PluginsArea() override
    {
        closeDetail();
        session_.removeListener (this);
    }

    /** 플러그인 화면을 열거나 닫았을 때 (MainComponent가 아래 영역 크기·화면 그리기 방식을 맞춘다). */
    std::function<void (bool opened)> onDetailChanged;
    /** 자체 화면을 만들기 직전 (MainComponent가 OpenGL 그리기를 잠깐 내려놓는다). */
    std::function<void()> onBeforeNativeEditor;
    /** 크게 보기 단추. */
    std::function<void()> onToggleMaximize;

    void showAddMenu()
    {
        auto* track = session_.selectedTrack();
        if (track == nullptr)
            return;

        juce::PopupMenu menu;
        std::map<juce::String, juce::PopupMenu> byCategory;
        juce::StringArray order;
        for (const auto& e : builtInEffects())
        {
            const auto cat = juce::String::fromUTF8 (e.category);
            order.addIfNotAlreadyThere (cat);
            byCategory[cat].addItem (juce::String (e.name) + "  (" + e.source + ")", [this, type = juce::String (e.type)]
            {
                if (auto* t = session_.selectedTrack())
                    session_.addEffect (*t, type);
                rebuild();
            });
        }
        for (const auto& cat : order)
            menu.addSubMenu (cat, byCategory[cat]);

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&add_).withStandardItemHeight (40));
    }

    int numTiles() const { return tiles_.size(); }
    PluginTile* tile (int i) { return tiles_[i]; }
    PluginDetailView* detail() { return detail_.get(); }

    /** 붙여 띄운 플러그인 자체 화면이 OpenGL로 그리는지 (보이든 안 보이든). */
    bool hasOpenGLEditor() { return detail_ != nullptr && detail_->editorUsesOpenGL(); }

    /** 그 화면이 지금 보이고 있는지 (덮인 것도 아니고). */
    bool showsOpenGLEditor()
    {
        if (! hasOpenGLEditor() || covered_)
            return false;
        for (juce::Component* c = detail_->nativeHolder(); c != nullptr; c = c->getParentComponent())
            if (! c->isVisible())
                return false;
        return true;
    }

    void setMaximized (bool m)
    {
        maximized_ = m;
        if (detail_ != nullptr)
            detail_->setMaximized (m);
    }

    /** 다른 창이 이 영역을 덮을 때 자체 화면을 숨긴다. */
    void setNativeEditorCovered (bool covered)
    {
        covered_ = covered;
        if (detail_ != nullptr)
            detail_->setBodyHidden (covered);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        if (detail_ == nullptr && session_.selectedTrack() == nullptr)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (15.0f));
            g.drawText (juce::String::fromUTF8 ("트랙을 고르면 악기와 이펙트가 여기 보여요."), getLocalBounds(), juce::Justification::centred);
        }
    }

    void resized() override
    {
        viewport_.setBounds (getLocalBounds().reduced (8, 8));
        layoutTiles();
        if (detail_ != nullptr)
            detail_->setBounds (getLocalBounds());
    }

    /** 플러그인 화면을 이 영역 안에 연다. native면 플러그인 자체 화면, 없거나 false면 파라미터 목록. */
    void openEditor (te::EditItemID trackId, te::EditItemID pluginId, bool native)
    {
        openView (trackId, pluginId, native ? PluginDetailView::View::native : PluginDetailView::View::params);
    }

    /** 악기면 '간단히', 이펙트면 파라미터로 연다 (타일 이름·편집 단추). */
    void openDefault (te::EditItemID trackId, te::EditItemID pluginId)
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId));
        auto* p = t != nullptr ? findPlugin (*t, pluginId) : nullptr;
        const auto instrument = p != nullptr && session_.instrumentOf (*t) == p;
        openView (trackId, pluginId, instrument ? PluginDetailView::View::quick : PluginDetailView::View::params);
    }

    void openView (te::EditItemID trackId, te::EditItemID pluginId, PluginDetailView::View view)
    {
        const auto native = view == PluginDetailView::View::native;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId));
        auto* p = t != nullptr ? findPlugin (*t, pluginId) : nullptr;
        if (p == nullptr)
            return;

        if (native)
        {
            // 브리지 너머의 플러그인은 브리지 프로세스가 자기 창으로 띄운다 (Wine 창 등).
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p))
                if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()))
                    if (bridged->showRemoteEditor())
                        return;
        }

        // 자체 화면은 하나만 만들 수 있는 플러그인이 있으므로 먼저 닫는다.
        closeDetail (false);

        EditorPtr editor;
        if (native && hasNativeEditor (*p))
        {
            if (onBeforeNativeEditor != nullptr)
                onBeforeNativeEditor();
            editor = createNativeEditor (*p);
        }

        detail_ = std::make_unique<PluginDetailView> (session_, *t, *p, std::move (editor), view == PluginDetailView::View::quick);
        detail_->onBack = [this] { closeDetailAsync(); };
        detail_->onToggleMaximize = [this] { if (onToggleMaximize) onToggleMaximize(); };
        detail_->onSwitchView = [this, trackId, pluginId] (PluginDetailView::View v)
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PluginsArea> (this), trackId, pluginId, v]
                                             { if (safe) safe->openView (trackId, pluginId, v); });
        };
        detail_->setMaximized (maximized_);
        addAndMakeVisible (*detail_);
        detail_->setBounds (getLocalBounds());
        detail_->setBodyHidden (covered_);
        viewport_.setVisible (false);

        if (onDetailChanged != nullptr)
            onDetailChanged (true);
    }

    void closeDetail (bool notify = true)
    {
        if (detail_ == nullptr)
            return;

        detail_.reset();
        viewport_.setVisible (true);
        rebuildIfNeeded();
        repaint();

        if (notify && onDetailChanged != nullptr)
            onDetailChanged (false);
    }

private:
    void closeDetailAsync()
    {
        // 단추 콜백 안에서 그 단추를 가진 화면을 지우지 않도록 한 박자 늦춘다
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PluginsArea> (this)] { if (safe) safe->closeDetail(); });
    }

    void layoutTiles()
    {
        const auto h = juce::jmax (150, viewport_.getHeight() - viewport_.getScrollBarThickness());
        const auto w = tileWidth (h);
        int x = 0;
        for (auto* t : tiles_)
        {
            t->setBounds (x, 0, w, h);
            x += w + 6;
        }
        add_.setBounds (x + 4, 8, 110, juce::jmin (h - 16, 120));
        content_.setSize (juce::jmax (viewport_.getWidth(), x + 124), h);
    }

    static int tileWidth (int height) { return juce::jlimit (190, 250, height); }

    void selectionChanged() override { rebuildIfNeeded(); }
    void editReplaced() override { closeDetail(); rebuild(); }

    void timerCallback() override
    {
        // 열린 화면의 플러그인이 지워졌거나(되돌리기 등) 다른 트랙을 골랐으면 목록으로 돌아간다
        if (detail_ != nullptr)
        {
            auto* sel = session_.selectedTrack();
            if (! detail_->pluginStillExists() || sel == nullptr || sel->itemID != detail_->trackId())
                closeDetail();
        }
        rebuildIfNeeded();
    }

    juce::Array<te::EditItemID> currentIds() const
    {
        juce::Array<te::EditItemID> ids;
        if (auto* t = session_.selectedTrack())
        {
            ids.add (t->itemID);
            if (auto* inst = session_.instrumentOf (*t))
                ids.add (inst->itemID);
            for (auto* p : session_.effectsOf (*t))
                ids.add (p->itemID);
        }
        return ids;
    }

    void rebuildIfNeeded()
    {
        if (detail_ != nullptr)
        {
            auto* sel = session_.selectedTrack();
            if (sel == nullptr || sel->itemID != detail_->trackId())
                closeDetail();
        }

        if (currentIds() != shownIds_)
            rebuild();
    }

    void rebuild()
    {
        tiles_.clear();
        shownIds_ = currentIds();

        if (auto* t = session_.selectedTrack())
        {
            const auto addTile = [&] (te::Plugin& p, bool instrument)
            {
                auto* tile = tiles_.add (new PluginTile (session_, *t, p, instrument));
                tile->onChanged = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PluginsArea> (this)]
                                                                            { if (safe) safe->rebuild(); }); };
                tile->onOpenEditor = [this, trackId = t->itemID] (te::EditItemID id) { openDefault (trackId, id); };
                tile->onOpenNativeEditor = [this, trackId = t->itemID] (te::EditItemID id) { openEditor (trackId, id, true); };
                content_.addAndMakeVisible (tile);
            };

            if (auto* inst = session_.instrumentOf (*t))
                addTile (*inst, true);
            for (auto* p : session_.effectsOf (*t))
                addTile (*p, false);
        }

        add_.setVisible (session_.selectedTrack() != nullptr);
        layoutTiles();
        repaint();
    }

    Session& session_;
    juce::Viewport viewport_;
    juce::Component content_;
    juce::OwnedArray<PluginTile> tiles_;
    juce::TextButton add_ { juce::String::fromUTF8 ("+ 이펙트") };
    juce::Array<te::EditItemID> shownIds_;
    std::unique_ptr<PluginDetailView> detail_;
    bool maximized_ = false, covered_ = false;
};

} // namespace pd
