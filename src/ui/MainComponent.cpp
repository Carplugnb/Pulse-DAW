#include "MainComponent.h"
#include "AppSettings.h"

namespace pd
{

MainComponent::MainComponent (Session& s)
    : session_ (s), controlBar_ (s, *this), viewBar_ (*this), tracks_ (s), editor_ (s), plugins_ (s), mixer_ (s),
      keyboard_ (s), browser_ (s), inspector_ (s), projects_ (s)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (controlBar_);
    addAndMakeVisible (viewBar_);
    addAndMakeVisible (tracks_);
    for (juce::Component* c : { (juce::Component*) &editor_, (juce::Component*) &plugins_, (juce::Component*) &mixer_,
                                (juce::Component*) &keyboard_, (juce::Component*) &browser_, (juce::Component*) &inspector_,
                                (juce::Component*) &projects_ })
        addChildComponent (c);

    tracks_.arrange().onOpenEditor = [this] { showPanel (Panel::editor); };
    browser_.onEffectAdded = [this] { showPanel (Panel::plugins); };
    plugins_.onDetailChanged = [this] (bool opened)
    {
        // 플러그인 화면을 열면 아래 영역을 넉넉하게 (Logic처럼 위 트랙은 그대로 보인다)
        if (opened && ! maximized_ && panelFraction_ < 0.56f)
        {
            fractionBeforeDetail_ = panelFraction_;
            panelFraction_ = 0.58f;
            resized();
            repaint();
        }
        else if (! opened && fractionBeforeDetail_ > 0.0f)
        {
            // 화면을 닫으면, 그동안 손잡이를 건드리지 않았다면 원래 높이로 돌아간다
            if (juce::approximatelyEqual (panelFraction_, 0.58f))
                panelFraction_ = fractionBeforeDetail_;
            fractionBeforeDetail_ = 0.0f;
            resized();
            repaint();
        }
        updateCovering();
        // 막 연 화면은 OpenGL을 쓰는지 잠깐 뒤에야 알 수 있어서 한 번 더 본다
        juce::Timer::callAfterDelay (1000, [safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe) safe->updateCovering(); });
    };
    plugins_.onBeforeNativeEditor = [this]
    {
        // 두 OpenGL 화면이 겹치지 않게, 자체 화면을 만들기 전에 앱 화면의 GPU 그리기를 내려놓는다
        if (gl_.isAttached())
            gl_.detach();
    };
    plugins_.onToggleMaximize = [this] { setMaximized (! maximized_); };
    controlBar_.onSettings = [this] { showSettingsMenu(); };
    tracks_.arrange().onImportAudio = [this]
    {
        transfer_.importAudio (session_.positionBeats(), [this] (bool ok, const juce::String& m) { report (ok, m); });
    };
    tracks_.arrange().onImportMidi = [this]
    {
        transfer_.importMidi (0.0, [this] (bool ok, const juce::String& m) { report (ok, m); });
    };
    tracks_.arrange().onExportClipMidi = [this]
    {
        if (auto* clip = session_.selectedClip())
            transfer_.exportMidi (clip, [this] (bool ok, const juce::String& m) { report (ok, m); });
    };
    projects_.onClose = [this]
    {
        projects_.setVisible (false);
        updateCovering();
        grabKeyboardFocus();
    };

    // 어느 영역을 마지막으로 만졌는지 알아야 Delete·Ctrl+D 같은 키를 보낼 곳이 정해진다.
    tracks_.addMouseListener (this, true);
    editor_.addMouseListener (this, true);

    session_.addListener (this);
    setSize (1180, 780);
    updateVisibility();
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe) safe->updateRenderer(); });
}

MainComponent::~MainComponent()
{
    plugins_.closeDetail (false);
    gl_.detach();
    session_.removeListener (this);
    tracks_.removeMouseListener (this);
    editor_.removeMouseListener (this);
}

//==============================================================================
bool MainComponent::perform (Action action)
{
    const auto toggle = [this] (Panel p) { showPanel (panel_ == p ? Panel::none : p); };

    switch (action)
    {
        case Action::togglePlay:      session_.togglePlay(); return true;
        case Action::stopAndRewind:   session_.stopAndRewind(); return true;
        case Action::toggleRecord:
            if (! session_.isRecording() && session_.selectedTrack() == nullptr && ! session_.tracks().isEmpty())
                session_.select (session_.tracks().getFirst(), nullptr);
            session_.toggleRecording();
            tracks_.repaint();
            return true;
        case Action::toggleLoop:      session_.setLoopEnabled (! session_.loopEnabled()); tracks_.repaint(); return true;
        case Action::toggleMetronome: session_.setMetronomeEnabled (! session_.metronomeEnabled()); return true;
        case Action::save:            session_.save(); return true;

        case Action::toggleEditor:    toggle (Panel::editor); return true;
        case Action::toggleMixer:     toggle (Panel::mixer); return true;
        case Action::toggleKeyboard:  toggle (Panel::keyboard); return true;
        case Action::togglePlugins:   toggle (Panel::plugins); return true;
        case Action::toggleBrowser:   showSide (side_ == Side::browser ? Side::none : Side::browser); return true;
        case Action::toggleInspector: showSide (side_ == Side::inspector ? Side::none : Side::inspector); return true;

        case Action::closeAllPanels:
            panel_ = Panel::none;
            side_ = Side::none;
            updateVisibility();
            return true;

        case Action::showProjects:
            projects_.refresh();
            projects_.setVisible (true);
            projects_.toFront (true);
            updateCovering();
            return true;

        case Action::undo:
        case Action::redo:
        {
            // 피아노롤이 되돌리기와 함께 노트 선택도 정리한다.
            const auto ok = editor_.roll().perform (action);
            tracks_.repaint();
            return ok;
        }

        default:
            break;
    }

    if (lastArea_ == Area::editor && panel_ == Panel::editor)
        return editor_.roll().perform (action);

    return tracks_.arrange().perform (action);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (const auto action = keyMap_.lookup (key))
        return perform (*action);

    return false;
}

bool MainComponent::backPressed()
{
    if (overlay_ != nullptr)
    {
        showOverlay (nullptr);
        return true;
    }

    if (projects_.isVisible())
    {
        projects_.setVisible (false);
        updateCovering();
        return true;
    }

    if (auto* d = plugins_.detail(); d != nullptr && panel_ == Panel::plugins)
    {
        plugins_.closeDetail();
        return true;
    }

    if (side_ != Side::none)
    {
        showSide (Side::none);
        return true;
    }

    if (panel_ != Panel::none)
    {
        hidePanel();
        return true;
    }

    return false;
}

void MainComponent::showOverlay (std::unique_ptr<juce::Component> c)
{
    overlay_ = std::move (c);
    if (overlay_ != nullptr)
    {
        addAndMakeVisible (*overlay_);
        overlay_->setBounds (getLocalBounds());
        overlay_->toFront (true);

        if (auto* editor = dynamic_cast<OverlayBase*> (overlay_.get()))
            editor->onClose = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
                                                                        { if (safe) safe->showOverlay (nullptr); }); };
    }
    updateCovering();
}

void MainComponent::report (bool ok, const juce::String& message)
{
    // 잘 됐으면 결과가 화면에 보이므로 조용히, 안 됐을 때만 알린다
    tracks_.repaint();
    if (! ok)
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "PocketDAW", message);
}

void MainComponent::showSettingsMenu()
{
    juce::PopupMenu m;
    m.addItem (juce::String::fromUTF8 ("오디오 설정…"), [this] { showAudioSettings(); });
    juce::PopupMenu styles;
    for (auto st : { theme::Style::logic, theme::Style::nothing })
        styles.addItem (theme::styleName (st), true, theme::style() == st, [this, st]
        {
            if (theme::style() == st)
                return;
            settings::setThemeName (st == theme::Style::nothing ? "nothing" : "logic");
            // 이 메뉴를 띄운 화면 자신을 다시 만들므로, 메뉴 콜백이 끝난 다음에 한다.
            if (onRestyle)
                juce::MessageManager::callAsync ([fn = onRestyle, st] { fn (st); });
        });
    m.addSubMenu (juce::String::fromUTF8 ("화면 스타일"), styles);
   #if JUCE_ANDROID
    m.addSeparator();
    m.addItem (juce::String::fromUTF8 ("빠른 화면 그리기 (GPU)"), true, settings::gpuRendering(), [this]
    {
        settings::setGpuRendering (! settings::gpuRendering());
        updateRenderer();
    });
   #endif
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&controlBar_.settingsButton()).withStandardItemHeight (44));
}

bool MainComponent::coveredNow() const
{
    // 폰처럼 좁으면 옆 칸이 아래 영역을 덮는다
    const auto sideCovers = side_ != Side::none && getWidth() < 700;
    return projects_.isVisible() || overlay_ != nullptr || sideCovers;
}

/** 안드로이드는 기본으로 GPU로 그린다. 데스크톱은 시험할 때만 (환경 변수 POCKETDAW_GPU_UI=1). */
static bool gpuUiSupported()
{
   #if JUCE_ANDROID
    return true;
   #else
    static const bool on = juce::SystemStats::getEnvironmentVariable ("POCKETDAW_GPU_UI", {}) == "1";
    return on;
   #endif
}

bool MainComponent::wantsGpu()
{
    if (! gpuUiSupported())
        return false;

    const auto pluginGLVisible = panel_ == Panel::plugins && plugins_.hasOpenGLEditor() && ! coveredNow();
    return settings::gpuRendering() && ! pluginGLVisible;
}

void MainComponent::dropGpuIfNeeded()
{
    if (! wantsGpu() && gl_.isAttached())
        gl_.detach();
}

void MainComponent::updateCovering()
{
    dropGpuIfNeeded();
    plugins_.setNativeEditorCovered (coveredNow());

    if (wantsGpu() && ! gl_.isAttached())
    {
        gl_.setComponentPaintingEnabled (true);
        gl_.setContinuousRepainting (false);
        gl_.attachTo (*this);
    }
}

void MainComponent::setMaximized (bool m)
{
    maximized_ = m;
    plugins_.setMaximized (m);
    resized();
    repaint();
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent (session_.deviceManager(), 0, 2, 2, 2, true, false, true, false);
    selector->setSize (480, 420);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (selector);
    options.dialogTitle = juce::String::fromUTF8 ("오디오 설정");
    options.dialogBackgroundColour = theme::surface;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

//==============================================================================
void MainComponent::showPanel (Panel p)
{
    if (p != panel_)
        maximized_ = false;

    panel_ = p;
    updateVisibility();
}

void MainComponent::showSide (Side s)
{
    side_ = s;
    updateVisibility();
}

void MainComponent::updateVisibility()
{
    dropGpuIfNeeded(); // OpenGL 플러그인 화면이 다시 보이기 전에 내려놓는다
    editor_.setVisible (panel_ == Panel::editor);
    plugins_.setVisible (panel_ == Panel::plugins);
    mixer_.setVisible (panel_ == Panel::mixer);
    keyboard_.setVisible (panel_ == Panel::keyboard);
    browser_.setVisible (side_ == Side::browser);
    inspector_.setVisible (side_ == Side::inspector);

    viewBar_.setState (side_ == Side::browser, side_ == Side::inspector, panel_ == Panel::editor,
                       panel_ == Panel::plugins, panel_ == Panel::mixer, panel_ == Panel::keyboard);
    plugins_.setMaximized (maximized_);
    resized();
    repaint();
    updateCovering();
}

int MainComponent::sideWidth() const
{
    if (side_ == Side::none)
        return 0;

    // 폰 세로처럼 좁으면 트랙 위를 덮고, 넓으면 옆에 붙인다.
    return getWidth() < 700 ? middleArea().getWidth() : juce::jlimit (260, 320, getWidth() / 4);
}

juce::Rectangle<int> MainComponent::middleArea() const
{
    auto r = getLocalBounds();
    r.removeFromTop (ControlBar::heightFor (getWidth(), getHeight()));
    if (railMode())
        r.removeFromLeft (ViewBar::railWidth);
    else
        r.removeFromBottom (ViewBar::heightFor (getHeight()));
    return r;
}

juce::Rectangle<int> MainComponent::handleArea() const
{
    if (panel_ == Panel::none)
        return {};

    auto r = middleArea();
    if (getWidth() >= 700)
        r.removeFromLeft (sideWidth());

    const auto available = r.getHeight();
    // 낮은 화면(폰 가로)에서는 아래 영역을 조금 더 크게
    const auto fraction = maximized_ ? 0.86f : (getHeight() < 520 ? juce::jmax (panelFraction_, 0.5f) : panelFraction_);
    const auto minPanel = getHeight() < 520 ? 140 : 180;
    const auto panelHeight = juce::jlimit (juce::jmin (minPanel, available - 60), juce::jmax (minPanel, available - 70),
                                           (int) (available * fraction));
    return { r.getX(), r.getBottom() - panelHeight - handleHeight, r.getWidth(), handleHeight };
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    controlBar_.setBounds (r.removeFromTop (ControlBar::heightFor (getWidth(), getHeight())));
    viewBar_.setVertical (railMode());
    viewBar_.setBounds (railMode() ? r.removeFromLeft (ViewBar::railWidth) : r.removeFromBottom (ViewBar::heightFor (getHeight())));
    projects_.setBounds (getLocalBounds());
    if (overlay_ != nullptr)
        overlay_->setBounds (getLocalBounds());

    const auto side = sideWidth();
    if (side > 0)
    {
        const auto sideBounds = r.withWidth (side);
        browser_.setBounds (sideBounds);
        inspector_.setBounds (sideBounds);
        if (getWidth() >= 700)
            r.removeFromLeft (side);
    }

    if (panel_ == Panel::none)
    {
        tracks_.setBounds (r);
        return;
    }

    const auto handle = handleArea();
    tracks_.setBounds (r.withBottom (handle.getY()));
    const auto panel = r.withTop (handle.getBottom());

    for (juce::Component* c : { (juce::Component*) &editor_, (juce::Component*) &plugins_, (juce::Component*) &mixer_, (juce::Component*) &keyboard_ })
        c->setBounds (panel);

    // 좁은 화면에서 옆 칸은 맨 위에 덮는다.
    browser_.toFront (false);
    inspector_.toFront (false);
    projects_.toFront (false);
    if (overlay_ != nullptr)
        overlay_->toFront (false);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    if (panel_ != Panel::none)
    {
        // Logic의 크기 조절 손잡이: 얇은 막대 + 가운데 작은 손잡이
        auto handle = handleArea();
        g.setColour (theme::surface);
        g.fillRect (handle);
        g.setColour (theme::separator);
        g.fillRect (handle.removeFromTop (1));
        g.fillRect (handle.removeFromBottom (1));
        g.setColour (theme::textDim);
        g.fillRoundedRectangle (handleArea().toFloat().withSizeKeepingCentre (52.0f, 5.0f), 2.5f);
    }
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == this)
    {
        draggingHandle_ = handleArea().expanded (0, 10).contains (e.getPosition());
        dragStartFraction_ = maximized_ ? 0.86f : panelFraction_;
        return;
    }

    if (e.eventComponent == &tracks_ || tracks_.isParentOf (e.eventComponent))
        lastArea_ = Area::arrange;
    else if (e.eventComponent == &editor_ || editor_.isParentOf (e.eventComponent))
        lastArea_ = Area::editor;

    if (! hasKeyboardFocus (true))
        grabKeyboardFocus();
}

void MainComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (e.eventComponent != this || ! draggingHandle_)
        return;

    const auto available = (float) middleArea().getHeight();
    const auto f = dragStartFraction_ - (float) e.getDistanceFromDragStartY() / available;

    // 끝까지 내리면 닫는다 (Logic과 같음)
    if (f < 0.12f)
    {
        draggingHandle_ = false;
        hidePanel();
        return;
    }

    if (maximized_)
        setMaximized (false);
    panelFraction_ = juce::jlimit (0.2f, 0.86f, f);
    resized();
    repaint();
}

void MainComponent::mouseUp (const juce::MouseEvent& e)
{
    // 손잡이를 톡 = 최대화 ↔ 원래 크기 (Logic과 같음)
    if (e.eventComponent == this && draggingHandle_ && ! e.mouseWasDraggedSinceMouseDown())
        setMaximized (! maximized_);

    draggingHandle_ = false;
}

} // namespace pd
