#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/PluginCatalog.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"
#include "Icons.h"
#include "Widgets.h"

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
    ParamKnob (te::AutomatableParameter& param, bool horizontal)
        : param_ (&param)
    {
        addAndMakeVisible (slider_);
        slider_.setSliderStyle (horizontal ? juce::Slider::LinearHorizontal : juce::Slider::RotaryHorizontalVerticalDrag);
        slider_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider_.setRange (0.0, 1.0);
        slider_.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        slider_.setWantsKeyboardFocus (false);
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
        startTimerHz (10);
    }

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
class OverlayBase : public juce::Component
{
public:
    std::function<void()> onClose;
};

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

/** 플러그인 자체 화면을 카드 안에 화면 크기에 맞춰 줄여서 보여 준다. */
class NativePluginEditor : public OverlayBase, private juce::Timer, private juce::ComponentListener
{
public:
    NativePluginEditor (te::Plugin& plugin, EditorPtr editor, juce::Colour colour)
        : plugin_ (&plugin), editor_ (std::move (editor)), colour_ (colour), name_ (plugin.getName())
    {
        addAndMakeVisible (holder_);
        holder_.addAndMakeVisible (*editor_);
        editor_->addComponentListener (this);
        addAndMakeVisible (close_);
        close_.onClick = [this] { if (onClose) onClose(); };
        startTimerHz (4);
    }

    ~NativePluginEditor() override
    {
        editor_->removeComponentListener (this);
        editor_.reset(); // 플러그인보다 먼저 지운다
    }

    juce::AudioProcessorEditor& editor() { return *editor_; }
    float scale() const { return scale_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.6f));
        paintOverlayCard (g, card_, headerHeight, colour_);
        g.setColour (theme::text);
        g.setFont (theme::font (17.0f, true));
        g.drawText (name_, card_.withHeight (headerHeight).reduced (18, 0).withTrimmedRight (50), juce::Justification::centredLeft);
    }

    void resized() override
    {
        if (fitting_)
            return;

        auto w = juce::jmax (1, editor_->getWidth()), h = juce::jmax (1, editor_->getHeight());
        const auto avail = getLocalBounds().reduced (17).translated (-5, -5);
        const auto availW = avail.getWidth() - 2 * pad, availH = avail.getHeight() - headerHeight - 2 * pad;
        const auto fitScale = [&] { return juce::jlimit (0.2f, 1.5f, juce::jmin ((float) availW / (float) w, (float) availH / (float) h)); };
        scale_ = fitScale();

        // 크기를 바꿀 수 있는 화면은 늘이거나 줄이는 대신 그 크기로 다시 그리게 한다.
        // (OpenGL로 그리는 화면은 변환을 걸면 글자 이미지와 틀이 어긋난다 — Vial 등)
        if (editor_->isResizable() && availW > 0 && availH > 0 && std::abs (scale_ - 1.0f) > 0.01f)
        {
            const juce::ScopedValueSetter<bool> guard (fitting_, true);
            editor_->setTransform ({});
            editor_->setBoundsConstrained ({ 0, 0, juce::roundToInt ((float) w * scale_), juce::roundToInt ((float) h * scale_) });
            w = juce::jmax (1, editor_->getWidth());
            h = juce::jmax (1, editor_->getHeight());
            scale_ = juce::jmin (1.0f, fitScale()); // 최소 크기 때문에 아직 크면 남은 만큼만 줄인다
        }

        const auto shownW = juce::roundToInt ((float) w * scale_), shownH = juce::roundToInt ((float) h * scale_);
        card_ = avail.withSizeKeepingCentre (juce::jmax (260, shownW + 2 * pad), shownH + headerHeight + 2 * pad);
        close_.setBounds (card_.getRight() - 52, card_.getY() + 8, 40, 34);
        holder_.setBounds (card_.getX() + (card_.getWidth() - shownW) / 2, card_.getY() + headerHeight + pad, shownW, shownH);
        editor_->setTopLeftPosition (0, 0);
        editor_->setTransform (juce::AffineTransform::scale (scale_));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! card_.contains (e.getPosition()) && onClose)
            onClose();
    }

private:
    void componentMovedOrResized (juce::Component&, bool, bool wasResized) override
    {
        if (wasResized)
            resized();
    }

    void timerCallback() override
    {
        // 되돌리기 등으로 플러그인이 트랙에서 빠지면 닫는다.
        if (plugin_->getOwnerTrack() == nullptr && onClose)
            onClose();
    }

    static constexpr int headerHeight = 48, pad = 10;
    te::Plugin::Ptr plugin_; // 화면이 떠 있는 동안 플러그인이 지워지지 않게
    EditorPtr editor_;
    juce::Component holder_;
    juce::Colour colour_;
    juce::String name_;
    juce::Rectangle<int> card_;
    float scale_ = 1.0f;
    bool fitting_ = false;
    IconButton close_ { "Close", icons::Kind::close };
};

/** 모든 파라미터를 세로로 늘어놓는 범용 편집 창 (어떤 플러그인이든 동작). */
class GenericPluginEditor : public OverlayBase
{
public:
    GenericPluginEditor (te::Plugin& plugin, juce::Colour colour) : colour_ (colour), name_ (plugin.getName())
    {
        addAndMakeVisible (viewport_);
        viewport_.setViewedComponent (&content_, false);
        viewport_.setScrollBarsShown (true, false);
        viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);

        for (auto* p : plugin.getAutomatableParameters())
            content_.addAndMakeVisible (knobs_.add (new ParamKnob (*p, true)));

        addAndMakeVisible (close_);
        close_.onClick = [this] { if (onClose) onClose(); };
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.6f));
        paintOverlayCard (g, card_, 48, colour_);
        g.setColour (theme::text);
        g.setFont (theme::font (17.0f, true));
        g.drawText (name_, card_.withHeight (48).reduced (18, 0), juce::Justification::centredLeft);
    }

    void resized() override
    {
        card_ = getLocalBounds().withSizeKeepingCentre (juce::jmin (620, getWidth() - 34), juce::jmin (640, getHeight() - 34)).translated (-5, -5);
        close_.setBounds (card_.getRight() - 52, card_.getY() + 8, 40, 34);
        auto body = card_.reduced (10).withTrimmedTop (44);
        viewport_.setBounds (body);
        const auto rowH = 40;
        content_.setSize (body.getWidth() - viewport_.getScrollBarThickness(), juce::jmax (body.getHeight(), knobs_.size() * rowH));
        for (int i = 0; i < knobs_.size(); ++i)
            knobs_[i]->setBounds (0, i * rowH, content_.getWidth(), rowH);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! card_.contains (e.getPosition()) && onClose)
            onClose();
    }

private:
    juce::Colour colour_;
    juce::String name_;
    juce::Rectangle<int> card_;
    juce::Viewport viewport_;
    juce::Component content_;
    juce::OwnedArray<ParamKnob> knobs_;
    IconButton close_ { "Close", icons::Kind::close };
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
        power_.setBounds (card.getRight() - 40, card.getY() + 5, 34, (int) headerHeight - 8);

        auto body = card.withTrimmedTop ((int) headerHeight + 20).reduced (8, 4);
        auto footer = body.removeFromBottom (36);
        edit_.setBounds (footer.removeFromRight (native_.isVisible() ? 52 : 64));
        if (native_.isVisible())
        {
            footer.removeFromRight (4);
            native_.setBounds (footer.removeFromRight (52));
        }
        if (program_.isVisible())
        {
            auto row = body.removeFromBottom (34);
            body.removeFromBottom (4);
            program_.setBounds (row);
        }
        if (! instrument_)
        {
            left_.setBounds (footer.removeFromLeft (34));
            footer.removeFromLeft (4);
            right_.setBounds (footer.removeFromLeft (34));
            footer.removeFromLeft (4);
            remove_.setBounds (footer.removeFromLeft (34));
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

    static constexpr float headerHeight = 34.0f;

private:
    void updateProgramText()
    {
        if (auto* p = plugin())
        {
            const auto names = session_.programNames (*p);
            const auto current = session_.currentProgram (*p);
            const auto name = names[current].trim();
            const auto text = juce::isPositiveAndBelow (current, names.size())
                                  ? (name.contains (" / ") ? name.fromFirstOccurrenceOf (" / ", false, false)
                                                           : juce::String (current + 1).paddedLeft ('0', 2) + "  " + name)
                                  : juce::String ("-");
            if (program_.getButtonText() != text)
                program_.setButtonText (text);
        }
    }

    void timerCallback() override { updateProgramText(); }

    void showProgramMenu()
    {
        auto* p = plugin();
        if (p == nullptr)
            return;

        const auto names = session_.programNames (*p);
        const auto current = session_.currentProgram (*p);
        const auto choose = [this] (int i)
        {
            if (auto* pl = plugin())
                session_.setProgram (*pl, i);
            updateProgramText();
        };

        // "폴더 / 이름" 꼴이면 폴더별 하위 메뉴로 묶는다 (OB-Xf 공장 패치처럼 수백 개일 때).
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

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&program_)
                             .withMaximumNumColumns (folders.isEmpty() ? 2 : 1));
    }

    Session& session_;
    const te::EditItemID trackId_, pluginId_;
    const bool instrument_;
    juce::String name_, source_;
    juce::OwnedArray<ParamKnob> knobs_;
    IconButton power_ { "Bypass", icons::Kind::power, true };
    IconButton left_ { "Move left", icons::Kind::left }, right_ { "Move right", icons::Kind::right },
               remove_ { "Remove", icons::Kind::close };
    juce::TextButton edit_ { juce::String::fromUTF8 ("전체") };
    juce::TextButton native_ { juce::String::fromUTF8 ("화면") };
    juce::TextButton program_;
};

/** Plug-ins 영역: 선택한 트랙의 악기 + 이펙트 타일을 가로로 늘어놓고, 끝에 '이펙트 추가'. */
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

    ~PluginsArea() override { session_.removeListener (this); }

    /** 범용 편집 창을 어디에 띄울지 (보통 MainComponent). */
    std::function<void (std::unique_ptr<juce::Component>)> onShowOverlay;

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

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&add_));
    }

    int numTiles() const { return tiles_.size(); }
    PluginTile* tile (int i) { return tiles_[i]; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        if (session_.selectedTrack() == nullptr)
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
    }

private:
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
        add_.setBounds (x + 4, 8, 96, juce::jmin (h - 16, 120));
        content_.setSize (juce::jmax (viewport_.getWidth(), x + 110), h);
    }

    static int tileWidth (int height) { return juce::jlimit (170, 230, height); }

    void selectionChanged() override { rebuildIfNeeded(); }
    void editReplaced() override { rebuild(); }
    void timerCallback() override { rebuildIfNeeded(); }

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
                tile->onOpenEditor = [this, trackId = t->itemID] (te::EditItemID id) { openEditor (trackId, id, false); };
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

public:
    /** 플러그인 편집 창을 연다. native면 플러그인 자체 화면, 없으면 범용 창. */
    void openEditor (te::EditItemID trackId, te::EditItemID pluginId, bool native)
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId));
        auto* p = t != nullptr ? findPlugin (*t, pluginId) : nullptr;
        if (p == nullptr || onShowOverlay == nullptr)
            return;

        if (native)
        {
            // 브리지 너머의 플러그인은 브리지 프로세스가 자기 창으로 띄운다 (Wine 창 등).
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p))
                if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()))
                    if (bridged->showRemoteEditor())
                        return;

            // 이미 떠 있는 화면을 먼저 닫아야 새로 만들 수 있다.
            onShowOverlay (nullptr);
            if (auto editor = createNativeEditor (*p))
            {
                onShowOverlay (std::make_unique<NativePluginEditor> (*p, std::move (editor), t->getColour()));
                return;
            }
        }

        onShowOverlay (std::make_unique<GenericPluginEditor> (*p, t->getColour()));
    }

private:

    Session& session_;
    juce::Viewport viewport_;
    juce::Component content_;
    juce::OwnedArray<PluginTile> tiles_;
    juce::TextButton add_ { juce::String::fromUTF8 ("+ 이펙트") };
    juce::Array<te::EditItemID> shownIds_;
};

} // namespace pd
