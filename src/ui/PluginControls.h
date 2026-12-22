#pragma once

#include "UrlStream.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_opengl/juce_opengl.h>
#include "../engine/PluginCatalog.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"
#include "../bridge/WinScreen.h"
#include "../engine/Presets.h"
#include "Icons.h"
#include "Widgets.h"
#include "QuickView.h"
#include "AuditionBar.h"
#include "Components.h"
#include "TouchDiagnostics.h"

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

/** 노브를 잡았다(true)·놓았다(false)를 알리는 곳. 화면 맨 위(MainComponent)가 채워 두고 Session 의
    오토메이션 쓰기로 넘긴다 (노브는 Session 을 모르므로). */
inline std::function<void (te::AutomatableParameter&, bool)>& paramGestureHook()
{
    static std::function<void (te::AutomatableParameter&, bool)> hook;
    return hook;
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
        slider_.onDragStart = [this] { if (param_ != nullptr && paramGestureHook()) paramGestureHook() (*param_, true); };
        slider_.onDragEnd = [this] { if (param_ != nullptr && paramGestureHook()) paramGestureHook() (*param_, false); };

        name_ = param.getParameterName();
        horizontal_ = horizontal;
        if (ownTimer)
            startTimerHz (10);
    }

    /** 파라미터 값이 바뀌었으면 노브를 따라가게 한다. */
    void refresh() { timerCallback(); }
    /** 보이는 이름 (내장 신스는 한국어 이름으로). */
    void setDisplayName (const juce::String& n) { name_ = n; repaint(); }
    const juce::String& displayName() const { return name_; }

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

/** 프로그램(프리셋) 이름 표시. 프리셋 파일을 불러왔으면 그 이름, "폴더 / 이름"이면 이름만, 아니면 "번호  이름".
    프로그램도 불러온 프리셋도 없으면 "프리셋". */
inline juce::String programLabel (Session& session, te::Plugin& p)
{
    if (const auto loaded = presets::loadedName (p); loaded.isNotEmpty())
        return loaded;

    const auto names = session.programNames (p);
    const auto current = session.currentProgram (p);
    if (! juce::isPositiveAndBelow (current, names.size()))
        return names.isEmpty() ? juce::String::fromUTF8 ("프리셋") : juce::String ("-");

    const auto name = names[current].trim();
    return name.contains (" / ") ? name.fromFirstOccurrenceOf (" / ", false, false)
                                 : juce::String (current + 1).paddedLeft ('0', 2) + "  " + name;
}

/** 프리셋 저장·가져오기·내보내기 (파일 고르기 창과 이름 묻기). */
namespace preset_ui
{
    inline std::unique_ptr<juce::FileChooser>& chooser()
    {
        static std::unique_ptr<juce::FileChooser> c;
        return c;
    }

    inline void tell (Session& s, const juce::String& text)
    {
        if (s.onAudioNotice)
            s.onAudioNotice (text);
    }

    inline juce::String nameOf (const juce::URL& url)
    {
        juce::String name;
        if (url.isLocalFile())
            name = url.getLocalFile().getFileName();
       #if JUCE_ANDROID
        else
            name = juce::AndroidDocument::fromDocument (url).getInfo().getName();
       #endif
        if (name.isEmpty())
            name = juce::URL::removeEscapeChars (url.getFileName()).fromLastOccurrenceOf ("/", false, false);
        return name;
    }

    inline void saveAs (Session& session, te::Plugin& plugin, juce::Component* near, std::function<void()> done)
    {
        auto* w = new juce::AlertWindow (juce::String::fromUTF8 ("프리셋 저장"),
                                         juce::String::fromUTF8 ("앱의 프리셋 폴더에 저장해요 (") + plugin.getName() + ")",
                                         juce::MessageBoxIconType::NoIcon, near);
        auto suggested = presets::loadedName (plugin);
        if (suggested.isEmpty())
            suggested = plugin.getName() + " " + juce::String (presets::list (plugin).size() + 1);
        w->addTextEditor ("name", suggested);
        w->addButton (juce::String::fromUTF8 ("저장"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (juce::String::fromUTF8 ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([&session, ptr = te::Plugin::Ptr (&plugin), w, done] (int result)
        {
            if (result != 1)
                return;
            juce::String error;
            const auto file = presets::save (*ptr, w->getTextEditorContents ("name"), error);
            tell (session, file.existsAsFile() ? juce::String::fromUTF8 ("프리셋을 저장했어요: ") + file.getFileNameWithoutExtension() : error);
            if (done)
                done();
        }), true);
    }

    inline void importFile (Session& session, te::Plugin& plugin, std::function<void()> done)
    {
        chooser() = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("프리셋 가져오기 · ") + plugin.getName(),
                                                         juce::File(), presets::patternsFor (plugin) + ";*.zip");
        chooser()->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                [&session, ptr = te::Plugin::Ptr (&plugin), done] (const juce::FileChooser& fc)
        {
            const auto url = fc.getURLResult();
            if (url.isEmpty())
                return;
            const auto name = nameOf (url);
            auto in = ui::openUrlStream (url);
            juce::String error;
            if (in != nullptr && name.endsWithIgnoreCase (".zip"))
            {
                // 무료 프리셋 팩(zip): 받은 그대로 골라 넣으면 읽을 수 있는 것만 풀어 넣는다
                const auto tmp = folders::cache().getChildFile ("preset-pack").getChildFile (juce::File::createLegalFileName (name));
                tmp.getParentDirectory().createDirectory();
                {
                    juce::FileOutputStream out (tmp);
                    out.setPosition (0);
                    out.truncate();
                    out.writeFromInputStream (*in, -1);
                }
                const auto n = presets::importPack (*ptr, tmp, error);
                tmp.deleteFile();
                tell (session, n > 0 ? juce::String (n) + juce::String::fromUTF8 ("개 프리셋을 넣었어요 · ") + name.upToLastOccurrenceOf (".", false, false) : error);
                if (done)
                    done();
                return;
            }
            const auto stored = in != nullptr ? presets::importStream (*ptr, *in, name, error) : juce::File();
            if (in == nullptr)
                error = juce::String::fromUTF8 ("파일을 열지 못했어요");
            tell (session, stored.existsAsFile() ? juce::String::fromUTF8 ("프리셋을 불러오고 프리셋 폴더에 넣었어요: ") + stored.getFileNameWithoutExtension()
                                                 : error);
            if (done)
                done();
        });
    }

    inline void exportFile (Session& session, te::Plugin& plugin, bool native)
    {
        juce::MemoryBlock data;
        const auto ext = presets::write (plugin, data, native);
        auto base = presets::loadedName (plugin);
        if (base.isEmpty())
            base = plugin.getName();
       #if JUCE_ANDROID || JUCE_IOS
        const auto folder = folders::exports();
       #else
        const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
       #endif
        chooser() = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("프리셋 내보내기"),
                                                         folder.getChildFile (juce::File::createLegalFileName (base) + "." + ext), "*." + ext);
        chooser()->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                    | juce::FileBrowserComponent::warnAboutOverwriting,
                                [&session, data] (const juce::FileChooser& fc)
        {
            const auto url = fc.getURLResult();
            if (url.isEmpty())
                return;
            bool ok = false;
            if (url.isLocalFile())
                ok = url.getLocalFile().replaceWithData (data.getData(), data.getSize());
            else if (auto out = url.createOutputStream())
                ok = out->write (data.getData(), data.getSize());
            tell (session, ok ? juce::String::fromUTF8 ("프리셋을 내보냈어요") : juce::String::fromUTF8 ("내보내지 못했어요"));
        });
    }
} // namespace preset_ui

/** 프리셋 메뉴: 저장·가져오기·내보내기, 앱 프리셋 폴더의 파일, 그리고 플러그인 자체 프로그램.
    프로그램이 "폴더 / 이름" 꼴이면 폴더별 하위 메뉴로 묶는다 (OB-Xf 공장 패치처럼 수백 개일 때). */
inline juce::PopupMenu programMenu (Session& session, te::Plugin& p, juce::Component& target, std::function<void (int)> choose,
                                    std::function<void()> changed = {})
{
    const auto names = session.programNames (p);
    const auto current = session.currentProgram (p);
    const auto loaded = presets::loadedName (p);
    const auto ptr = te::Plugin::Ptr (&p);
    auto* near = target.getTopLevelComponent();

    juce::PopupMenu m;
    m.addItem (juce::String::fromUTF8 ("현재 소리를 프리셋으로 저장…"), [&session, ptr, near, changed] { preset_ui::saveAs (session, *ptr, near, changed); });
    m.addItem (juce::String::fromUTF8 ("파일에서 가져오기…"), [&session, ptr, changed] { preset_ui::importFile (session, *ptr, changed); });
    {
        juce::PopupMenu out;
        out.addItem (juce::String::fromUTF8 ("Pulse 프리셋 (.pdpreset)"), [&session, ptr] { preset_ui::exportFile (session, *ptr, false); });
        juce::StringArray native;
        if (auto* inst = presets::instanceOf (p); inst != nullptr && dynamic_cast<WrappedProcessor*> (inst) == nullptr)
        {
            if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (inst))
                native = bridged->presetExtensions();
            else
                native = pdbridge::presetfiles::extensionsFor (*inst);
        }
        if (! native.isEmpty())
            out.addItem (juce::String::fromUTF8 ("플러그인 형식 (.") + native[0] + ")", [&session, ptr] { preset_ui::exportFile (session, *ptr, true); });
        m.addSubMenu (juce::String::fromUTF8 ("내보내기"), out);
    }

    const auto files = presets::list (p);
    if (! files.isEmpty())
    {
        m.addSectionHeader (juce::String::fromUTF8 ("내 프리셋"));
        const auto folder = presets::folderFor (p);
        std::map<juce::String, juce::PopupMenu> sub;
        juce::StringArray subNames;
        for (auto& f : files)
        {
            const auto label = f.getFileNameWithoutExtension();
            auto pick = [&session, ptr, f, changed]
            {
                juce::String error;
                if (! presets::load (*ptr, f, error))
                    preset_ui::tell (session, error);
                if (changed)
                    changed();
            };
            const auto ticked = label == loaded;
            if (f.getParentDirectory() == folder)
                m.addItem (label, true, ticked, pick);
            else
            {
                const auto dir = f.getParentDirectory().getRelativePathFrom (folder);
                subNames.addIfNotAlreadyThere (dir);
                sub[dir].addItem (label, true, ticked, pick);
            }
        }
        for (auto& d : subNames)
            m.addSubMenu (d, sub[d]);
    }

    if (! names.isEmpty())
    {
        m.addSectionHeader (juce::String::fromUTF8 ("플러그인 프로그램"));
        juce::StringArray programFolders;
        std::map<juce::String, juce::PopupMenu> byFolder;
        for (int i = 0; i < names.size(); ++i)
        {
            const auto name = names[i].trim();
            const auto ticked = loaded.isEmpty() && i == current;
            if (name.contains (" / "))
            {
                const auto folder = name.upToFirstOccurrenceOf (" / ", false, false);
                programFolders.addIfNotAlreadyThere (folder);
                byFolder[folder].addItem (name.fromFirstOccurrenceOf (" / ", false, false), true, ticked, [choose, i] { choose (i); });
            }
            else
            {
                m.addItem (juce::String (i + 1).paddedLeft ('0', 2) + "  " + name, true, ticked, [choose, i] { choose (i); });
            }
        }
        for (const auto& f : programFolders)
            m.addSubMenu (f, byFolder[f]);
    }

    return m;
}

inline void showProgramMenu (Session& session, te::Plugin& p, juce::Component& target, std::function<void (int)> choose,
                             std::function<void()> changed = {})
{
    const auto many = session.programNames (p).size() > 40 && presets::list (p).size() < 20;
    ui::showMenu (programMenu (session, p, target, std::move (choose), std::move (changed)),
                  juce::PopupMenu::Options().withTargetComponent (&target)
                            .withStandardItemHeight (40)
                            .withMaximumNumColumns (many ? 2 : 1));
}

/** 컴포넌트 아래 어딘가에 자기 화면(안드로이드 Surface)을 붙인 것이 있는지: OpenGL 을 붙인 것(Vial 등)이나
    Windows 플러그인 화면. 앱 화면의 OpenGL 이 함께 붙어 있으면 나중에 붙은 쪽이 앞선 것을 통째로 덮는다. */
inline bool usesOwnOpenGL (juce::Component& c)
{
    if (juce::OpenGLContext::getContextAttachedTo (c) != nullptr || c.getProperties().contains (winscreen::nativeSurface))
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
        touchLog_ = std::make_unique<touchdiag::Logger> (*this, *editor_); // 안드로이드: adb logcat -s PocketDAW_Touch
    }

    ~EmbeddedEditorHolder() override
    {
        touchLog_.reset();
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
        const auto newTransform = juce::AffineTransform::scale (transformScale).translated (std::round (x), std::round (y));
        // 배율뿐 아니라 가운데 맞춤 자리(옮김)만 바뀌어도 다시 놓는다: 안 그러면 OpenGL 화면이 옛 자리에 그려진다
        // (옆 브라우저를 열면 Vial 이 오른쪽으로 밀려 잘리고, 크게 하면 왼쪽에 붙던 문제)
        const auto scaleChanged = std::abs (transformScale - lastTransformScale_) > 1.0e-4f
                                  || editor_->getTransform() != newTransform;
        lastTransformScale_ = transformScale;
        editor_->setTransform (newTransform);
        // JUCE 는 변환이 바뀔 때 '옮겨짐'을 알리지 않아 OpenGL 화면(안드로이드 Surface)이 옛 자리에 남는다.
        // 한 화소 밀었다 되돌려 OpenGL 붙임이 새 자리를 다시 재게 한다.
        if (scaleChanged)
        {
            editor_->setTopLeftPosition (1, 0);
            editor_->setTopLeftPosition (0, 0);
        }

        // 자체 OpenGL 화면(Vial 등)은 보이는 배율로 하위 부품을 화소 단위로 다시 놓는다. 변환만 바뀌면 크기 변화
        // 알림이 가지 않아 다음 프레임까지 옛 배율로 남으므로 (누른 자리와 그려진 자리가 어긋남) 바로 다시 놓게 한다.
        if (scaleChanged)
            if (auto* gl = touchdiag::glComponentIn (*editor_))
                gl->resized();
        shownScale_ = shownW / (float) naturalW_;
        if (touchLog_ != nullptr)
            touchLog_->noteLayout();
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
    std::unique_ptr<touchdiag::Logger> touchLog_;
    int naturalW_ = 1, naturalH_ = 1;
    float shownScale_ = 1.0f, lastTransformScale_ = 1.0f;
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

} // namespace pd
