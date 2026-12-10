#include "MainComponent.h"

namespace pd
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

MainComponent::MainComponent (Session& s)
    : session_ (s), controlBar_ (s, *this), arrange_ (s), pianoRoll_ (s), mixer_ (s), keyboard_ (s), browser_ (s)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (controlBar_);
    addAndMakeVisible (arrange_);
    addChildComponent (pianoRoll_);
    addChildComponent (mixer_);
    addChildComponent (keyboard_);
    addChildComponent (browser_);

    const std::pair<juce::TextButton*, const char*> tabs[] = { { &editorTab_, "에디터" }, { &mixerTab_, "믹서" }, { &keysTab_, "건반" } };
    for (auto [b, text] : tabs)
    {
        addAndMakeVisible (*b);
        b->setButtonText (u8 (text));
        b->setWantsKeyboardFocus (false);
        b->setRadioGroupId (1001);
    }
    editorTab_.onClick = [this] { showPanel (Panel::editor); };
    mixerTab_.onClick = [this] { showPanel (Panel::mixer); };
    keysTab_.onClick = [this] { showPanel (Panel::keyboard); };

    addAndMakeVisible (editorTitle_);
    editorTitle_.setFont (theme::font (13.0f, true));
    editorTitle_.setColour (juce::Label::textColourId, theme::textDim);
    editorTitle_.setJustificationType (juce::Justification::centredRight);
    editorTitle_.setInterceptsMouseClicks (false, false);

    arrange_.onOpenEditor = [this] { showPanel (Panel::editor); };
    browser_.onClose = [this]
    {
        browser_.setVisible (false);
        grabKeyboardFocus();
    };

    // 어느 영역을 마지막으로 만졌는지 알아야 Delete·Ctrl+D 같은 키를 보낼 곳이 정해진다.
    arrange_.addMouseListener (this, true);
    pianoRoll_.addMouseListener (this, true);

    session_.addListener (this);
    setSize (1180, 760);
    showPanel (Panel::editor);
    selectionChanged();
}

MainComponent::~MainComponent()
{
    session_.removeListener (this);
    arrange_.removeMouseListener (this);
    pianoRoll_.removeMouseListener (this);
}

//==============================================================================
bool MainComponent::perform (Action action)
{
    switch (action)
    {
        case Action::togglePlay:      session_.togglePlay(); return true;
        case Action::stopAndRewind:   session_.stopAndRewind(); return true;
        case Action::toggleLoop:      session_.setLoopEnabled (! session_.loopEnabled()); arrange_.repaint(); return true;
        case Action::toggleMetronome: session_.setMetronomeEnabled (! session_.metronomeEnabled()); return true;
        case Action::save:            session_.save(); return true;

        case Action::toggleEditor:
        case Action::toggleMixer:
        case Action::toggleKeyboard:
        {
            const auto wanted = action == Action::toggleEditor ? Panel::editor
                              : action == Action::toggleMixer  ? Panel::mixer
                                                               : Panel::keyboard;
            if (panelVisible_ && panel_ == wanted)
                hidePanel();
            else
                showPanel (wanted);
            return true;
        }

        case Action::showProjects:
            browser_.refresh();
            browser_.setVisible (true);
            browser_.toFront (true);
            return true;

        case Action::undo:
        case Action::redo:
        {
            // 피아노롤이 되돌리기와 함께 노트 선택도 정리한다.
            const auto ok = pianoRoll_.perform (action);
            arrange_.repaint();
            return ok;
        }

        default:
            break;
    }

    if (lastArea_ == Area::editor && panelVisible_ && panel_ == Panel::editor)
        return pianoRoll_.perform (action);

    return arrange_.perform (action);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (const auto action = keyMap_.lookup (key))
        return perform (*action);

    return false;
}

bool MainComponent::backPressed()
{
    if (browser_.isVisible())
    {
        browser_.setVisible (false);
        return true;
    }

    if (panelVisible_)
    {
        hidePanel();
        return true;
    }

    return false;
}

//==============================================================================
void MainComponent::showPanel (Panel p)
{
    panelVisible_ = true;
    panel_ = p;
    updatePanelTabs();
    resized();
}

void MainComponent::hidePanel()
{
    panelVisible_ = false;
    updatePanelTabs();
    resized();
}

void MainComponent::updatePanelTabs()
{
    pianoRoll_.setVisible (panelVisible_ && panel_ == Panel::editor);
    mixer_.setVisible (panelVisible_ && panel_ == Panel::mixer);
    keyboard_.setVisible (panelVisible_ && panel_ == Panel::keyboard);

    for (auto* b : { &editorTab_, &mixerTab_, &keysTab_ })
        b->setVisible (panelVisible_);
    editorTitle_.setVisible (panelVisible_ && panel_ == Panel::editor);

    editorTab_.setToggleState (panel_ == Panel::editor, juce::dontSendNotification);
    mixerTab_.setToggleState (panel_ == Panel::mixer, juce::dontSendNotification);
    keysTab_.setToggleState (panel_ == Panel::keyboard, juce::dontSendNotification);

    controlBar_.setPanelState (panelVisible_ && panel_ == Panel::editor,
                               panelVisible_ && panel_ == Panel::mixer,
                               panelVisible_ && panel_ == Panel::keyboard);
}

void MainComponent::selectionChanged()
{
    auto* clip = session_.selectedClip();
    auto* track = session_.selectedTrack();
    juce::String title;

    if (clip != nullptr)
        title = clip->getName() + "  ·  " + juce::String (session_.clipStartBeat (*clip) / 4.0 + 1.0, 0)
                + u8 ("마디부터 ") + juce::String (session_.clipLengthBeats (*clip) / 4.0, 0) + u8 ("마디");
    else if (track != nullptr)
        title = track->getName();

    editorTitle_.setText (title, juce::dontSendNotification);
}

void MainComponent::editReplaced()
{
    selectionChanged();
    repaint();
}

//==============================================================================
juce::Rectangle<int> MainComponent::handleArea() const
{
    if (! panelVisible_)
        return {};

    const auto available = getHeight() - barHeight();
    const auto panelHeight = juce::jlimit (tabsHeight + 120, juce::jmax (tabsHeight + 120, available - 110),
                                           (int) (available * panelFraction_));
    return { 0, getHeight() - panelHeight - handleHeight, getWidth(), handleHeight };
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    controlBar_.setBounds (r.removeFromTop (barHeight()));
    browser_.setBounds (getLocalBounds());

    if (! panelVisible_)
    {
        arrange_.setBounds (r);
        return;
    }

    const auto handle = handleArea();
    arrange_.setBounds (r.withBottom (handle.getY()));
    auto panel = r.withTop (handle.getBottom());

    auto tabs = panel.removeFromTop (tabsHeight).reduced (8, 4);
    const auto tabWidth = juce::jmin (96, (tabs.getWidth() - 16) / 3);
    editorTab_.setBounds (tabs.removeFromLeft (tabWidth));
    tabs.removeFromLeft (4);
    mixerTab_.setBounds (tabs.removeFromLeft (tabWidth));
    tabs.removeFromLeft (4);
    keysTab_.setBounds (tabs.removeFromLeft (tabWidth));
    tabs.removeFromLeft (8);
    editorTitle_.setBounds (tabs);

    pianoRoll_.setBounds (panel);
    mixer_.setBounds (panel);
    keyboard_.setBounds (panel);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::background);

    if (panelVisible_)
    {
        const auto handle = handleArea();
        g.setColour (theme::panel);
        g.fillRect (handle.getX(), handle.getY(), handle.getWidth(), handle.getHeight() + tabsHeight);
        g.setColour (theme::line);
        g.fillRect (handle.getX(), handle.getY(), handle.getWidth(), 1);
        g.setColour (theme::lineStrong);
        g.fillRoundedRectangle (handle.toFloat().withSizeKeepingCentre (48.0f, 4.0f), 2.0f);
    }
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == this)
    {
        draggingHandle_ = handleArea().expanded (0, 10).contains (e.getPosition());
        dragStartFraction_ = panelFraction_;
        return;
    }

    if (e.eventComponent == &arrange_ || arrange_.isParentOf (e.eventComponent))
        lastArea_ = Area::arrange;
    else if (e.eventComponent == &pianoRoll_ || pianoRoll_.isParentOf (e.eventComponent))
        lastArea_ = Area::editor;

    if (! hasKeyboardFocus (true))
        grabKeyboardFocus();
}

void MainComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (e.eventComponent != this || ! draggingHandle_)
        return;

    const auto available = (float) (getHeight() - barHeight());
    panelFraction_ = juce::jlimit (0.22f, 0.8f, dragStartFraction_ - (float) e.getDistanceFromDragStartY() / available);
    resized();
    repaint();
}

} // namespace pd
