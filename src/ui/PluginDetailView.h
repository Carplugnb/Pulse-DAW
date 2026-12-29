#pragma once

#include "PluginControls.h"
#include "ScreenTools.h"
#include "PulseScreens.h"
#include "SoundsView.h"

namespace pd
{

/** 플러그인 영역 안에 붙여 띄운 플러그인 화면.
    머리줄: 뒤로 · 이름 · 프리셋(◀ 이름 ▶) · 켜기/끄기 · 자체 화면/파라미터 · 크게 보기 */
class PluginDetailView : public juce::Component, private juce::Timer
{
public:
    /** 보기: 간단히(악기 핵심 노브·프리셋·건반) / 화면(플러그인 자체 화면) / 파라미터(전체 목록). */
    enum class View { quick = 0, native = 1, params = 2 };

    PluginDetailView (Session& s, te::AudioTrack& track, te::Plugin& plugin, EditorPtr nativeEditor, View requested = View::params)
        : session_ (s), plugin_ (&plugin), trackId_ (track.itemID), colour_ (track.getColour()), name_ (plugin.getName())
    {
        setOpaque (true);
        // 이 플러그인 화면(자체 GUI 포함)에서 손잡이를 잡고 놓는 것을 오토메이션 쓰기가 알 수 있게
        session_.watchPluginGestures (plugin);
        native_ = nativeEditor != nullptr;
        // 자체 화면이 없는 4OSC 와 우리 악기 · 이펙트는 Pulse 가 그린 화면을 '화면' 으로 쓴다
        const auto pulseScreen = hasPulseScreen (plugin);
        canShowNative_ = pulseScreen || hasNativeEditor (plugin); // Wine 너머 플러그인도 (앱 안 그림 화면)
        isInstrument_ = s.instrumentOf (track) == &plugin;
        pulseScreen_ = ! native_ && pulseScreen && requested == View::native;
        view_ = native_ || pulseScreen_ ? View::native : (requested == View::quick && isInstrument_ ? View::quick : View::params);

        if (native_)
            body_ = std::make_unique<EmbeddedEditorHolder> (std::move (nativeEditor));
        else if (pulseScreen_)
            body_ = makePulseScreen (s, plugin);
        else if (view_ == View::quick && soundsOf (&plugin) != nullptr)
            body_ = std::make_unique<SoundsView> (s, plugin);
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

        // 프리셋 버튼은 늘 둔다 (저장·가져오기·내보내기). 플러그인 자체 프로그램이 있으면 ◀ ▶도.
        addAndMakeVisible (program_);
        program_.onClick = [this]
        {
            showProgramMenu (session_, *plugin_, program_, [this] (int i) { session_.setProgram (*plugin_, i); updateProgram(); },
                             [safe = juce::Component::SafePointer<PluginDetailView> (this)] { if (safe != nullptr) safe->updateProgram(); });
        };
        updateProgram();
        hasPrograms_ = ! session_.programNames (plugin).isEmpty();
        if (hasPrograms_)
        {
            for (auto* b : { (juce::Component*) &prev_, (juce::Component*) &next_ })
                addAndMakeVisible (b);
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

        // 사이드체인: 받을 수 있는 플러그인(컴프레서 등)만. 고른 트랙의 소리로 이 플러그인을 움직인다
        if (session_.canSidechain (*plugin_))
        {
            ui::style (sidechain_, ui::Variant::secondary);
            sidechain_.setTooltip (juce::String::fromUTF8 ("사이드체인 — 다른 트랙(킥 같은)의 소리로 이 플러그인을 움직여요"));
            sidechain_.onClick = [this] { showSidechainMenu(); };
            addAndMakeVisible (sidechain_);
            refreshSidechain();
        }

        if (auto* holder = nativeHolder())
        {
            tools_ = std::make_unique<ScreenTools> (*holder, session_);
            addAndMakeVisible (*tools_);
        }

        addAndMakeVisible (maximize_);
        maximize_.setTooltip (juce::String::fromUTF8 ("크게 보기"));
        maximize_.onClick = [this] { if (onToggleMaximize) onToggleMaximize(); };

        startTimerHz (4);
    }

    ~PluginDetailView() override
    {
        tools_.reset();
        body_.reset(); // 자체 화면을 플러그인보다 먼저 지운다
        session_.unwatchPluginGestures (*plugin_);
    }

    std::function<void()> onBack, onToggleMaximize;
    std::function<void (View)> onSwitchView;
    View view() const { return view_; }
    ui::Segmented* viewControl() { return mode_.get(); }
    QuickView* quickView() { return dynamic_cast<QuickView*> (body_.get()); }
    SoundsView* soundsView() { return dynamic_cast<SoundsView*> (body_.get()); }

    te::EditItemID pluginId() const { return plugin_->itemID; }
    te::EditItemID trackId() const { return trackId_; }
    te::Plugin& plugin() { return *plugin_; }
    bool isNative() const { return native_; }
    /** 플러그인 화면 (자체 화면이거나 Pulse 가 그린 신스 화면): 크게 연다. */
    bool isOwnScreen() const { return native_ || pulseScreen_; }
    FourOscScreen* fourOscScreen() { return dynamic_cast<FourOscScreen*> (body_.get()); }
    WaveScreen* waveScreen() { return dynamic_cast<WaveScreen*> (body_.get()); }
    ReverbScreen* reverbScreen() { return dynamic_cast<ReverbScreen*> (body_.get()); }
    TuneScreen* tuneScreen() { return dynamic_cast<TuneScreen*> (body_.get()); }
    VoiceScreen* voiceScreen() { return dynamic_cast<VoiceScreen*> (body_.get()); }
    GraphScreen* graphScreen() { return dynamic_cast<GraphScreen*> (body_.get()); }
    bool pluginStillExists() const { return plugin_->getOwnerTrack() != nullptr; }

    EmbeddedEditorHolder* nativeHolder() { return native_ ? static_cast<EmbeddedEditorHolder*> (body_.get()) : nullptr; }

    /** 자체 화면이 앱 화면과 따로인 Surface 에 그리는지 (OpenGL 플러그인 · Windows 플러그인 화면). OpenGL 은 숨기면 문맥이
        떨어지므로 한 번 본 것은 기억하고, 막 연 뒤 잠깐(문맥이 붙기 전)은 그렇다고 본다. */
    bool editorUsesOpenGL()
    {
        auto* holder = nativeHolder();
        if (holder == nullptr)
            return false;
        if (holder->editor().getProperties().contains (winscreen::nativeSurface))
            return true;
        if (! usesGL_ && usesOwnOpenGL (holder->editor()))
            usesGL_ = true;
        return usesGL_ || juce::Time::getMillisecondCounter() - createdAt_ < 800;
    }
    /** 아직 뜨는 중인 Windows 플러그인: 자체 화면이 생기면 그 화면으로 바꾼다. */
    void switchToScreenWhenReady() { screenWhenReady_ = true; }
    GenericParameterView* parameterView() { return view_ == View::params ? static_cast<GenericParameterView*> (body_.get()) : nullptr; }
    juce::Button& programButton() { return program_; }
    juce::Button& maximizeButton() { return maximize_; }
    /** 자체 화면 옆의 도구 줄 (조작 · 옮기기 · 크게 · 작게). 키워 볼 수 없는 화면이면 nullptr. */
    ScreenTools* screenTools() { return tools_ != nullptr && tools_->isVisible() ? tools_.get() : nullptr; }
    juce::Button& backButton() { return back_; }

    void setMaximized (bool m)
    {
        maximize_.setIcon (m ? icons::Kind::collapse : icons::Kind::expand);
        maximize_.setTooltip (m ? juce::String::fromUTF8 ("원래 크기") : juce::String::fromUTF8 ("크게 보기"));
    }

    /** 창 전체를 혼자 쓰는 중인지 (MainComponent::soloPlugin). */
    void setAlone (bool alone)
    {
        if (std::exchange (alone_, alone) != alone && tools_ != nullptr)
            tools_->setPlayShown (alone);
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
        auto header = getLocalBounds().removeFromTop (narrow() ? 2 * headerHeight - 6 : headerHeight);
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
        const auto first = header;
        if (narrow()) // 세워 든 폰: 이름 · 켜기는 위에, 프리셋 · 보기는 아래 줄에
            header = r.removeFromTop (headerHeight - 6).reduced (8, 2);
        if (mode_ != nullptr)
        {
            mode_->setBounds (header.removeFromRight ((getWidth() < 760 ? 62 : 80) * views_.size()).reduced (0, 2));
            header.removeFromRight (8);
        }
        if (sidechain_.isVisible())
        {
            sidechain_.setBounds (header.removeFromRight (juce::jlimit (90, 170, header.getWidth() / 4)).reduced (0, 2));
            header.removeFromRight (8);
        }

        {
            // 좁으면 이름 칸을 줄이고 프리셋을 넓게. 그래도 모자라면 ◀ ▶ 를 빼고, 이름이 읽힐 자리도 없으면 다 숨긴다 (◀ ▶ 만 남으면 무엇을 넘기는지 모른다)
            const auto shown = header.getWidth() >= 70;
            const auto arrows = hasPrograms_ && header.getWidth() >= 2 * (button + 4) + 64;
            program_.setVisible (shown);
            prev_.setVisible (arrows);
            next_.setVisible (arrows);
            if (shown)
            {
                const auto programWidth = narrow() ? header.getWidth() : juce::jlimit (150, 380, header.getWidth() - juce::jmin (220, header.getWidth() / 3));
                auto programArea = header.removeFromRight (programWidth);
                if (arrows)
                {
                    next_.setBounds (programArea.removeFromRight (button));
                    programArea.removeFromRight (4);
                    prev_.setBounds (programArea.removeFromLeft (button));
                    programArea.removeFromLeft (4);
                }
                program_.setBounds (programArea);
                header.removeFromRight (8);
            }
        }

        nameArea_ = narrow() ? first : header;
        if (audition_ != nullptr)
        {
            audition_->setForcedFold (getHeight() < (getWidth() < 540 ? 480 : 400)); // 세운 작은 폰은 머리줄이 둘이라 더 모자라다
            audition_->setBounds (r.removeFromBottom (audition_->preferredHeight()));
        }
        if (screenTools() != nullptr)
            tools_->setBounds (r.removeFromRight (ScreenTools::width));
        body_->setBounds (r);
    }

    AuditionBar* auditionBar() { return audition_.get(); }
    /** 이 화면 아래에 펴 놓은 건반 (없거나 접혀 있으면 nullptr). 알림이 이 위로 비켜 뜬다 */
    const juce::Component* keysShown()
    {
        if (audition_ != nullptr)
            return audition_->isVisible() && audition_->getHeight() > ui::FoldStrip::thickness ? audition_.get() : nullptr;
        const juce::Component* keys = nullptr;
        if (auto* quick = quickView())
            keys = &quick->keys();
        else if (auto* sounds = soundsView())
            keys = &sounds->keyboard();
        return keys != nullptr && keys->isVisible() ? keys : nullptr;
    }
    juce::TextButton& sidechainButton() { return sidechain_; }

    void refreshSidechain()
    {
        auto* source = session_.sidechainSource (*plugin_);
        sidechain_.setButtonText (source != nullptr ? juce::String::fromUTF8 ("SC: ") + source->getName() : juce::String::fromUTF8 ("사이드체인"));
        ui::style (sidechain_, source != nullptr ? ui::Variant::primary : ui::Variant::secondary);
    }

    void showSidechainMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("사이드체인 소스"));
        auto* current = session_.sidechainSource (*plugin_);
        m.addItem (juce::String::fromUTF8 ("끄기"), current != nullptr, current == nullptr, [this] { session_.setSidechainSource (*plugin_, nullptr); refreshSidechain(); });
        for (auto* t : session_.tracks())
            if (t != plugin_->getOwnerTrack())
                m.addItem (t->getName(), true, t == current, [this, id = t->itemID]
                {
                    if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                        session_.setSidechainSource (*plugin_, track);
                    refreshSidechain();
                });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (sidechain_).withStandardItemHeight (44));
    }

    static constexpr int headerHeight = 52;
    /** 세워 든 휴대폰: 머리줄을 둘로 (트랙과 나눠 볼 때도. 아주 낮을 때만 한 줄) */
    bool narrow() const { return getWidth() < 480 && getHeight() > 340; }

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

    void refreshTools()
    {
        auto* holder = nativeHolder();
        if (holder == nullptr)
            return;
        holder->refresh();
        if (holder->canZoom() != tools_->isVisible())
        {
            tools_->setVisible (holder->canZoom());
            resized();
        }
        tools_->refresh();
    }

    void timerCallback() override
    {
        refreshTools();
        // 열 때는 플러그인이 아직 뜨는 중이라 '화면' 칸이 없었다: 생기면 다시 만든다 (원하면 바로 그 화면으로)
        if (! canShowNative_ && onSwitchView != nullptr && hasNativeEditor (*plugin_))
        {
            canShowNative_ = true;
            onSwitchView (screenWhenReady_ ? View::native : view_);
            return;
        }
        updateProgram();
        if (sidechain_.isVisible())
            refreshSidechain(); // 되돌리기 등으로 바뀌었을 수 있다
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
    bool native_ = false, canShowNative_ = false, usesGL_ = false, isInstrument_ = false, pulseScreen_ = false;
    bool hasPrograms_ = false; // 플러그인이 가진 프리셋 (◀ ▶)
    View view_ = View::params;
    bool screenWhenReady_ = false;
    juce::Array<View> views_;
    std::unique_ptr<ui::Segmented> mode_;
    std::unique_ptr<AuditionBar> audition_;
    const juce::uint32 createdAt_ = juce::Time::getMillisecondCounter();
    std::unique_ptr<juce::Component> body_;
    juce::Rectangle<int> nameArea_;
    IconButton back_ { "Back", icons::Kind::back }, power_ { "Bypass", icons::Kind::power, true },
               prev_ { "Previous preset", icons::Kind::left }, next_ { "Next preset", icons::Kind::right },
               maximize_ { "Maximize", icons::Kind::expand };
    juce::TextButton program_, sidechain_;
    std::unique_ptr<ScreenTools> tools_;
    bool alone_ = false;
};

} // namespace pd
