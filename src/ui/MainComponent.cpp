#include "../engine/AudioBoost.h"
#include "../engine/StallTrace.h"
#include "RegionParamsSheet.h"
#include "TrackParamsSheet.h"
#include "AddTrackSheet.h"
#include "MenuSheet.h"
#include "TempoSheet.h"
#include "ChordSheet.h"
#include "BusSendsSheet.h"
#include "SessionPlayerSheet.h"
#include "TunerSheet.h"
#include "../engine/PerfLog.h"
#if defined (__ANDROID__)
 #include <sys/resource.h>
 #include <unistd.h>
 #include <android/log.h>
#endif
#include "MainComponent.h"
#include "../ai/AiService.h"
#include "AiPage.h"
#include "ChatView.h"
#include "../engine/DeviceTuning.h"
#include "SystemInfo.h"
#include "PluginAppPage.h"
#include "SettingsSheet.h"
#include "PluginImport.h"
#include "../bridge/RemoteEditor.h"
#include "PcBridgePage.h"
#include "MasteringPage.h"
#include "AppSettings.h"

namespace pd
{

MainComponent::MainComponent (Session& s)
    : session_ (s), controlBar_ (s, *this), viewBar_ (*this), thumbBar_ (s, *this), tracks_ (s), editor_ (s), plugins_ (s), mixer_ (s),
      keyboard_ (s), browser_ (s), inspector_ (s)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (controlBar_);
    addChildComponent (controlBar_.bottomRow()); // 폰 세로: 재생 단추 줄을 엄지 쪽 아래에
    inputMode_.setEnabled (settings::adaptToInput());
    inputMode_.onLayoutChange = [this] { resized(); repaint(); };
    // 플러그인 노브(ParamKnob)를 잡고 놓는 것을 오토메이션 쓰기로 넘긴다
    paramGestureHook() = [this] (te::AutomatableParameter& p, bool begin)
    {
        if (begin)
            session_.beginParamGesture (&p);
        else
            session_.endParamGesture (&p);
    };
    knobTurnedHook() = [this] (te::AutomatableParameter& p, float before) { session_.knobTurned (p, before); };
    addAndMakeVisible (ripple_);
    const auto relayout = [this] { applyShown(); resized(); repaint(); };
    panelOpen_.onUpdate = relayout;
    sideOpen_.onUpdate = relayout;
    panelOpen_.onFinish = [this] { updateCovering(); };
    sideOpen_.onFinish = [this] { updateCovering(); };
    panelFade_.onUpdate = [this] { applyShown(); };
    addAndMakeVisible (viewBar_);
    addChildComponent (thumbBar_);
    addAndMakeVisible (tracks_);
    for (juce::Component* c : { (juce::Component*) &editor_, (juce::Component*) &plugins_, (juce::Component*) &mixer_,
                                (juce::Component*) &keyboard_, (juce::Component*) &browser_, (juce::Component*) &inspectorView_ })
        addChildComponent (c);

    tracks_.arrange().onOpenEditor = [this] { showPanel (Panel::editor); };
    tracks_.liveLoops().onOpenEditor = [this] { showPanel (Panel::editor); };
    tracks_.arrange().onEditChord = [this] (double beat, int index) { showChordSheet (beat, index); };
    inspector_.onShowSends = [this] { if (auto* t = session_.selectedTrack()) showBusSends (*t); };
    mixer_.onMastering = [this] { showMastering(); };
    // 채널의 작은 EQ 곡선을 톡: 그 화면. 길게: 이 채널의 이펙트들
    mixer_.onOpenEffect = [this] (te::AudioTrack& t, const juce::String& id) { openEffect (t, id); };
    mixer_.onEffectMenu = [this] (te::AudioTrack& t, juce::Component& target)
    {
        juce::PopupMenu m;
        const auto trackId = t.itemID;
        const auto onTrack = [this, trackId] (std::function<void (te::AudioTrack&)> go)
        {
            return [this, trackId, go = std::move (go)] { if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId))) go (*track); };
        };
        for (auto* p : session_.effectsOf (t))
            m.addItem (p->getName() + (p->isEnabled() ? juce::String() : ui::u8 (" (꺼짐)")), onTrack ([this, id = p->itemID] (te::AudioTrack& track)
            {
                session_.select (&track, nullptr);
                showPanel (Panel::plugins);
                if (auto plugin = te::findPluginForID (session_.edit(), id))
                    plugins_.openEditor (track.itemID, id, hasPulseScreen (*plugin) || hasNativeEditor (*plugin));
            }));
        m.addSeparator();
        for (const auto* id : { "pulse-eq", "pulse-comp" })
            m.addItem (ui::u8 ("+ ") + findBuiltIn (id)->name, onTrack ([this, id = juce::String (id)] (te::AudioTrack& track) { openEffect (track, id); }));
        juce::PopupMenu picks;
        fillSetMenu (picks, [this, trackId] (const sets::Set& s)
        {
            if (auto* track = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId)))
            {
                sets::apply (session_, *track, s);
                if (session_.onRemoved)
                    session_.onRemoved (ui::u8 ("‘") + ui::u8 (s.name) + ui::u8 ("’ 세트를 넣었어요"));
            }
        });
        m.addSubMenu (ui::u8 ("세트 넣기 (이펙트 한 번에)"), picks);
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&target).withStandardItemHeight (44));
    };
    // 믹서 스트립을 길게: 트랙 화면 헤더와 같은 트랙 메뉴를 그 스트립 자리에
    mixer_.onTrackMenu = [this] (te::AudioTrack& t, juce::Component& target)
    {
        if (const auto which = session_.busOfTrack (t))
        {
            // 버스 스트립: 이펙트 · 이름 · 지우기
            const auto b = *which;
            juce::PopupMenu m;
            m.addSectionHeader (t.getName());
            m.addItem (ui::u8 ("이펙트 열기"), [this, b] { openBus (b); });
            m.addItem (ui::u8 ("이름 바꾸기…"), [this, b]
            {
                auto* w = new juce::AlertWindow (ui::u8 ("버스 이름"), {}, juce::MessageBoxIconType::NoIcon);
                w->addTextEditor ("name", session_.busName (b));
                w->addButton (ui::u8 ("확인"), 1, juce::KeyPress (juce::KeyPress::returnKey));
                w->addButton (ui::u8 ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
                w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, b] (int result)
                {
                    if (result == 1)
                        session_.setBusName (b, w->getTextEditorContents ("name"));
                }), true);
            });
            m.addSeparator();
            m.addItem (ui::u8 ("버스 지우기 (보내던 센드도)"), [this, b] { session_.deleteBus (b); });
            ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&target).withStandardItemHeight (44));
            return;
        }
        auto& arrange = tracks_.arrange();
        const auto index = session_.visibleTracks().indexOf (&t);
        if (auto* header = index >= 0 ? arrange.header (index) : nullptr)
            header->showMenu (&target);
    };
    tracks_.arrange().onShowTuner = [this] { perform (Action::showTuner); };
    // 고른 트랙의 아이콘을 톡: 악기 화면을 열고, 다시 톡하면 닫는다 (오디오 트랙은 이펙트 칸)
    TrackHeader::onOpenInstrument = [this] (te::AudioTrack& t)
    {
        const auto shown = panel_ == Panel::plugins;
        showPanel (Panel::plugins);
        if (! plugins_.openInstrument (t) && shown)
        {
            plugins_.closeDetail();
            showPanel (Panel::none);
        }
    };
    plugins_.onPickInstrument = [this]
    {
        showSide (Side::browser);
        browser_.showInstruments (true);
    };
    tracks_.arrange().onPickInstrument = [this]
    {
        // 빈 MIDI 트랙을 만든 뒤: 악기를 바로 고를 수 있게 브라우저 악기 목록을 연다 (톡 = 그 트랙 악기를 바꾼다)
        showSide (Side::browser);
        browser_.showInstruments (true);
    };
    browser_.onEffectAdded = [this] { showPanel (Panel::plugins); };
    plugins_.onBrowseEffects = [this]
    {
        showSide (Side::browser);
        browser_.showInstruments (false);
        browser_.searchBox().grabKeyboardFocus();
    };
    plugins_.onDetailChanged = [this] (bool opened)
    {
        browser_.focusChanged();
        // 플러그인 자체 화면(VitaRM · OB-Xf · Dexed …)은 바로 크게 연다. 닫으면 원래대로
        if (opened && plugins_.detail() != nullptr && plugins_.detail()->isOwnScreen() && ! maximized_)
        {
            autoMaximized_ = true;
            if (side_ != Side::none)
                showSide (Side::none);
            setMaximized (true);
            updateCovering();
            juce::Timer::callAfterDelay (1000, [safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe) safe->updateCovering(); });
            return;
        }
        if (! opened && autoMaximized_)
        {
            autoMaximized_ = false;
            if (maximized_)
                setMaximized (false);
        }
        // 눕힌 휴대폰: 트랙과 나누면 손잡이 한 줄도 안 들어간다. 다 쓰고, 닫으면 다시 나눠서 목록으로
        if (const auto fills = opened && phoneSideways() && ! splitSideways_; panel_ == Panel::plugins && (fills ? ! maximized_ : ! opened && fillsPhone_))
        {
            maximized_ = fillsPhone_ = fills;
            plugins_.setMaximized (fills);
            resized();
            repaint();
        }
        // 플러그인 화면을 열면 아래 영역을 넉넉하게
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
    bridge::RemoteEditorView::onAddFile = [this] { showPluginImport(); }; // Windows 플러그인 화면의 "파일 넣기" (라이선스 등)
    // 손가락으로 길게 눌러 연 메뉴는 큰 세부 창으로 (팝업 메뉴는 손끝 떨림에 닫히거나 항목이 눌려 버린다)
    ui::MenuRoute::sheet = [this] (const juce::PopupMenu& m, const juce::String& title)
    {
        showOverlay (ui::makeMenuSheet (m, title.isNotEmpty() ? title : ui::u8 ("메뉴")));
        return true;
    };
    ui::MenuRoute::closeSheet = [this]
    {
        if (overlay_ != nullptr && overlay_->getName() == "MenuSheet")
            showOverlay (nullptr);
    };
    controlBar_.onSettings = [this] { showSettingsMenu(); };
    browser_.onAddPlugins = [this] { showPluginImport(); };
    browser_.onNotice = [this] (const juce::String& t) { notify (t); };
    arrange().onRowDropped = [this] (const juce::var& d, int trackIndex)
    {
        const auto tracks = session_.visibleTracks(); // 트랙 화면의 줄 번호 (접힌 묶음의 구성원은 줄이 없다)
        if (! browser_.performRowDrop (d, juce::isPositiveAndBelow (trackIndex, tracks.size()) ? tracks[trackIndex] : nullptr))
            notify (ui::u8 ("여기에는 넣을 수 없어요"));
        else if (trackIndex < 0)
            arrange().trackAdded();
    };
    plugins_.onRowDropped = [this] (const juce::var& d)
    {
        if (! browser_.performRowDrop (d, session_.selectedTrack()))
            notify (ui::u8 ("트랙을 먼저 골라 주세요"));
    };
    browser_.splicePane().onPopOut = [this] { popOutSplice(); };
    browser_.splicePane().onImport = [this] (const juce::StringArray& files) { importSharedSounds (files); };
    browser_.splicePane().onDock = [this] { dockSplice(); };
    browser_.splicePane().onDownloaded = [this] (const juce::File& f)
    {
        // 받자마자 '넣기' 한 번이면 재생 위치에 (고른 오디오 트랙, 없으면 새 트랙)
        juce::Component::SafePointer<MainComponent> safe (this);
        snackbar_.show (ui::u8 ("받았어요: ") + f.getFileNameWithoutExtension(), ui::u8 ("넣기"), [safe, f]
        {
            if (safe == nullptr || ! f.existsAsFile())
                return;
            if (samples::isMidiFile (f))
            {
                if (safe->session_.importMidiFile (f, safe->session_.positionBeats()) > 0)
                    safe->arrange().trackAdded();
                return;
            }
            safe->browser_.splicePane().insertFile (f);
        });
    };
    arrange().describeSample = [this] (const juce::File& f) { return browser_.splicePane().describe (f); };
    browser_.onPcBridge = [this] { showPcBridge(); };
    browser_.onGetPluginApp = [this]
    {
        showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("Windows 플러그인"), std::make_unique<ui::Scroller> (std::make_unique<PluginAppPage> ([this] { browser_.rescanAfterImport(); }))));
    };
    // 프리셋 탭: 열린 플러그인 화면이 있으면 그 플러그인, 없으면 고른 트랙의 악기
    browser_.focusedPlugin = [this]() -> te::Plugin*
    {
        if (auto* d = plugins_.detail(); d != nullptr && d->pluginStillExists())
            return &d->plugin();
        if (auto* t = session_.selectedTrack())
            return session_.instrumentOf (*t);
        return nullptr;
    };
    browser_.onSavePreset = [this] (te::Plugin& p) { preset_ui::saveAs (session_, p, this, [this] { browser_.focusChanged(); }); };
    browser_.onImportPreset = [this] (te::Plugin& p) { preset_ui::importFile (session_, p, [this] { browser_.focusChanged(); }); };
    session_.setCountInBars (settings::countInBars());
    thumbFolded_ = settings::folded ("thumb");
    addChildComponent (thumbStrip_);
    thumbStrip_.onOpen = [this] { setThumbFolded (false); };
    session_.setMidiMergeRecording (settings::midiMerge());
    thumbBar_.onFold = [this] { setThumbFolded (true); };
    // 표현 덧입히기: 엄지 막대에서 모드를 켜면 오른쪽 가장자리에 슬라이더, 녹음 단추를 누르고 있는 동안 재생하며 CC 를 다시 쓴다
    addChildComponent (expressionStrip_);
    keyboard_.onCapture = [this] { perform (Action::captureFlashback); };
    thumbBar_.onExpressionMode = [this] (bool on)
    {
        if (! on && session_.isWritingExpression())
            session_.endExpressionWrite();
        expressionStrip_.setWriting (false);
        expressionStrip_.setVisible (on);
        if (on)
            notify (ui::u8 ("녹음 단추를 누르고 있는 동안 오른쪽 슬라이더로 고른 트랙의 표현을 덧입혀요"));
        resized();
    };
    thumbBar_.onExpressionHold = [this] (bool down)
    {
        if (down)
        {
            if (session_.beginExpressionWrite (expressionStrip_.controller(), expressionStrip_.value()))
                expressionStrip_.setWriting (true);
            else
                notify (ui::u8 ("악기(MIDI) 트랙을 먼저 골라 주세요"));
            return;
        }
        if (! session_.isWritingExpression())
            return;
        expressionStrip_.setWriting (false);
        const auto written = session_.endExpressionWrite();
        if (written == 0)
            notify (ui::u8 ("지나간 구간에 MIDI 리전이 없어서 아무것도 쓰지 않았어요"));
        tracks_.repaint();
        editor_.repaint();
    };
    expressionStrip_.onValue = [this] (float v)
    {
        if (session_.isWritingExpression())
            session_.expressionValue (v);
    };
    addChildComponent (snackbar_);
    addChildComponent (stemProgress_); // Stem Separator 로 나누는 동안만
    addChildComponent (installProgress_); // 플러그인을 설치하는 동안만
    installProgress_.onOpen = [this] { showPluginImport(); };
    installProgress_.sheetOpen = [this]
    {
        auto* sheet = dynamic_cast<ui::Sheet*> (overlay_.get());
        return sheet != nullptr && dynamic_cast<PluginImportPage*> (sheet->content()) != nullptr;
    };
    installer_.onImported = [this] (const juce::Array<juce::File>& fresh) { browser_.rescanAfterImport (fresh); };
    browser_.onPluginsReady = [this] (const juce::Array<juce::PluginDescription>& ready) { pluginsReady (ready); };
    stemProgress_.onTick = [this] { tracks_.arrange().repaint(); };
    session_.onStemSplitDone = [safe = juce::Component::SafePointer<MainComponent> (this)] (bool ok, const juce::String& t)
    {
        if (safe == nullptr)
            return;
        safe->tracks_.arrange().repaint();
        if (ok)
        {
            // 새 트랙들이 화면 아래에 생겨 안 보일 수 있다: 트랙 줄이 새로 만들어진 뒤 보이게 스크롤
            juce::Timer::callAfterDelay (200, [safe]
            {
                if (safe == nullptr)
                    return;
                const auto rows = safe->session_.visibleTracks();
                int first = -1, last = -1;
                for (const auto& id : safe->session_.lastStemTracks())
                    for (int i = 0; i < rows.size(); ++i)
                        if (rows[i]->itemID == id)
                        {
                            first = first < 0 ? i : juce::jmin (first, i);
                            last = juce::jmax (last, i);
                        }
                safe->tracks_.arrange().revealRows (first, last);
            });
            haptics::click();
            safe->snackbar_.show (t, ui::u8 ("되돌리기"), [safe] { if (safe != nullptr) safe->perform (Action::undo); });
        }
        else
            safe->snackbar_.show (t);
    };
    addChildComponent (learnBanner_); // MIDI 배우기 중에만 보인다
    session_.onMidiLearnt = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& t)
    {
        haptics::click();
        if (safe != nullptr)
            safe->notify (ui::u8 ("이었어요: ") + t);
    };
    // 기기 부하가 한계에 가까우면 미리 알리고, 가장 무거운 트랙을 바로 얼릴 수 있게
    controlBar_.loadMeter().onWarning = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& text, te::AudioTrack* heaviest)
    {
        if (safe == nullptr)
            return;
        if (heaviest == nullptr)
        {
            safe->notify (text);
            return;
        }
        const auto id = heaviest->itemID;
        safe->snackbar_.show (text, ui::u8 ("얼리기"), [safe, id]
        {
            if (safe != nullptr)
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (safe->session_.edit(), id)))
                    safe->session_.startFreeze (*t);
        });
    };

    // 뒤에서 얼리기가 끝나면
    session_.onFreezeFinished = [safe = juce::Component::SafePointer<MainComponent> (this)] (te::AudioTrack& t, bool ok, const juce::String& message)
    {
        if (safe == nullptr)
            return;
        safe->tracks_.repaint();
        if (! ok)
            safe->notify (t.getName() + ui::u8 (" 얼리기: ") + message);
        else if (safe->session_.isAutoFrozen (t))
            safe->notify (t.getName() + ui::u8 (" 트랙을 얼려 CPU를 아꼈어요 · 고르면 다시 녹아요"));
        else
            safe->notify (t.getName() + ui::u8 (" 트랙을 얼렸어요"));
    };

    // 지우기는 잘못 눌렀을 때 바로 되돌릴 수 있게 알림에 "되돌리기"를 단다
    session_.onRemoved = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& t)
    {
        if (safe != nullptr)
            safe->snackbar_.show (t, ui::u8 ("되돌리기"), [safe] { if (safe != nullptr) safe->perform (Action::undo); });
    };
    session_.onAudioNotice = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& t)
    {
        if (safe != nullptr)
            safe->notify (t);
    };
    // 다른 기기와 맞추기: 연결되고 끊긴 것, 이 곡의 빠르기가 상대를 따라 바뀐 것을 알린다
    if (edition::link)
        controlBar_.lcd().onSync = [this] { showSync(); };
    controlBar_.lcd().onTempo = [this] { showTempoPad(); };
    session_.link().onChange = [safe = juce::Component::SafePointer<MainComponent> (this), before = 0]() mutable
    {
        if (safe == nullptr)
            return;
        const auto now = safe->session_.link().numPeers();
        const auto was = std::exchange (before, now);
        if (now > was)
            safe->notify (juce::String (now) + ui::u8 ("개 앱과 박자를 맞춰요. 재생하면 다음 마디부터 함께 시작해요"));
        else if (now < was && safe->session_.link().isEnabled())
            safe->notify (now == 0 ? ui::u8 ("Link 로 연결된 앱이 없어요") : juce::String (now) + ui::u8 ("개 앱과 연결돼 있어요"));
    };
    session_.link().onTempoFollowed = [safe = juce::Component::SafePointer<MainComponent> (this)] (double from, double to)
    {
        if (safe != nullptr)
            safe->snackbar_.show (ui::u8 ("상대에 맞춰 빠르기를 ") + tempoNumber (from) + ui::u8 (" → ") + tempoNumber (to) + ui::u8 (" BPM 으로 바꿨어요"),
                                  ui::u8 ("되돌리기"), [safe] { if (safe != nullptr) safe->perform (Action::undo); });
    };
    haptics::setEnabled (settings::haptics());

    // 앱이 죽었었거나 깨진 파일을 백업으로 되살렸으면 알린다
    if (const auto recovered = session_.takeRecoveryMessage(); recovered.isNotEmpty())
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), recovered]
                                         { if (safe != nullptr) safe->notify (recovered); });

   #if JUCE_ANDROID
    // 기기 갈래가 많아서: 권장(스냅드래곤 8 Elite급)보다 낮으면 처음 한 번 안내한다
    if (! settings::flag ("deviceNoticeShown"))
    {
        const auto info = tuning::deviceInfo();
        if (info.klass != tuning::DeviceClass::recommended)
        {
            settings::setFlag ("deviceNoticeShown", true);
            juce::String text = ui::u8 ("이 기기는 ") + tuning::className (info.klass) + ui::u8 ("이에요. 이렇게 맞췄어요:\n");
            for (const auto& a : tuning::adviceFor (info.klass))
                text << "\n• " << a;
            juce::MessageManager::callAsync ([text]
            {
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (juce::String::fromUTF8 ("기기 안내"))
                                                  .withMessage (text).withButton ("OK", 1), nullptr);
            });
        }
    }
   #endif
    startTimerHz (30);
    // 버퍼: 출력 장치마다 찾은 값을 기기 설정에 기억한다. 장치를 꽂고 빼는 것은 시스템이 알려 준다
    session_.loadBufferMemory = [] (const juce::String& device) { return settings::bufferMemory (device); };
    session_.saveBufferMemory = [] (const juce::String& device, const juce::String& memory) { settings::setBufferMemory (device, memory); };
    session_.setAutoBuffer (settings::autoBuffer());
    session_.setAudioInputDevice (settings::audioInput());
    session_.setMutedMidiInputs (settings::mutedMidi());
   #if JUCE_ANDROID
    session_.audioDevicesMayHaveChanged = [last = -1]() mutable { const auto n = pd::systeminfo::audioDeviceChanges(); return std::exchange (last, n) != n; };
   #endif
    // 메모리: 시스템의 줄이기 요청을 받고, 메모리가 적은 기기(6GB 미만)는 처음부터 오디오 파일 캐시를 작게
    pd::systeminfo::watchMemory();
    const auto totalMemory = pd::systeminfo::totalMemoryMB();
    if (totalMemory > 0 && totalMemory < 6000)
        session_.engine().getAudioFileManager().cache.setCacheSizeSamples (48000 * 2);
    // 순정 악기가 풀어 둔 소리를 기억해 두는 메모리: 많을수록 같은 음을 다시 풀지 않는다
    sounds::SoundPack::setMemoryBudget (totalMemory <= 0 ? (juce::int64) 256 << 20 : juce::jlimit ((juce::int64) 64 << 20, (juce::int64) 512 << 20, ((juce::int64) totalMemory << 20) / 32));

   #if JUCE_ANDROID
    // 자체 업데이트: 켤 때 하루 한 번, 뒤에서 확인하고 새 버전이면 알린다 (받기·설치는 설정 → 정보)
    // 공개판은 새 앱(본판)이 나왔는지도 함께 본다: 이 판을 처음 켰을 때는 하루를 기다리지 않는다
    const auto firstRunOfThis = edition::gplParts && settings::file().getValue ("newAppAskedBy") != appVersion;
    if (edition::selfUpdate && (updater::dueForAutoCheck() || firstRunOfThis))
        juce::Timer::callAfterDelay (4000, [safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            juce::Thread::launch ([safe]
            {
                juce::String error;
                auto info = updater::fetch (error);
                const auto newApp = edition::gplParts && updater::fetch (error, updater::other).has_value();
                juce::MessageManager::callAsync ([safe, info, newApp]
                {
                    updater::markChecked();
                    settings::file().setValue ("newAppAskedBy", appVersion);
                    if (newApp && ! updater::installed (updater::other))
                    {
                        settings::setFlag ("newAppOut", true);
                        if (safe != nullptr && safe->home_ != nullptr)
                            safe->home_->offerNewApp();
                    }
                    if (safe != nullptr && info && updater::isNewer (*info))
                        safe->notify (juce::String::fromUTF8 ("새 버전 ") + info->version + juce::String::fromUTF8 ("이 있어요 · 설정 → 정보 → 업데이트"));
                });
            });
        });
   #endif

    // 엄지 막대: 자석·보조 버튼은 트랙 영역과 피아노롤 둘 다에 걸린다
    thumbBar_.onMagnet = [this] (bool on)
    {
        tracks_.arrange().setSnapEnabled (on);
        editor_.roll().setSnapEnabled (on);
    };
    thumbBar_.onSelectModifier = [this] (bool on) { tracks_.selectButton().set (on); editor_.selectButton().set (on); };
    thumbBar_.onCopyModifier = [this] (bool on) { tracks_.copyButton().set (on); editor_.copyButton().set (on); };
    thumbBar_.editCounter = [this] { return tracks_.arrange().editCount() + editor_.roll().editCount(); };
    thumbBar_.selectModifierOn = [this] { return tracks_.selectButton().getToggleState() || editor_.selectButton().getToggleState(); };
    thumbBar_.copyModifierOn = [this] { return tracks_.copyButton().getToggleState() || editor_.copyButton().getToggleState(); };
    tracks_.arrange().onAddTrack = [this] { showAddTrack(); };
    tracks_.arrange().onSoundAdded = [this] { addedPreview_.play(); };
    tracks_.arrange().onImportFiles = [this]
    {
        transfer_.importFiles (session_.positionBeats(), [this] (bool ok, const juce::String& m)
        {
            report (ok, m);
            if (ok)
                snackbar_.show (m);
        });
    };
    FileTransfer::showOver = [this] (std::unique_ptr<juce::Component> c) { showOverlay (std::move (c)); };
    FileTransfer::tell = [this] (const juce::String& text) { snackbar_.show (text); };
    transfer_.onWorking = [this] (const juce::String& text)
    {
        if (text.isNotEmpty())
            snackbar_.show (text);
    };
    tracks_.arrange().onShowPlayer = [this] (te::MidiClip& c) { showSessionPlayer (c); };
    tracks_.arrange().onShowRegionParams = [this] (te::Clip& c)
    {
        showOverlay (std::make_unique<ui::Sheet> (c.getName().isNotEmpty() ? c.getName() : ui::u8 ("리전 설정"), std::make_unique<RegionParamsPage> (session_, c)));
    };
    TrackHeader::onShowTrackParams = [this] (te::AudioTrack& t)
    {
        showOverlay (std::make_unique<ui::Sheet> (t.getName(), std::make_unique<TrackParamsPage> (session_, t)));
    };
    tracks_.arrange().onSplitStems = [this] (te::AudioClipBase& c) { showStemSplit (c); };
    tracks_.arrange().onDetectTempo = [this] (te::AudioClipBase& c) { showClipTempo (c); };
    // 오디오를 가져오면 (곡의 첫 오디오이고 8초 넘으면) 빠르기를 짐작해서 맞출지 묻는다
    session_.onAudioImported = [this] (te::WaveAudioClip& clip)
    {
        int audioClips = 0;
        for (auto* t : session_.tracks())
            for (auto* c : t->getClips())
                audioClips += dynamic_cast<te::AudioClipBase*> (c) != nullptr ? 1 : 0;
        if (audioClips != 1 || clip.getPosition().getLength().inSeconds() < 8.0)
            return;
        const auto id = clip.itemID;
        const auto file = clip.getAudioFile().getFile();
        juce::Component::SafePointer<MainComponent> safe (this);
        juce::Thread::launch ([safe, id, file, &engine = session_.engine()]
        {
            std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
            const auto guess = reader != nullptr ? tempo::detect (*reader, 90.0) : tempo::Guess();
            juce::MessageManager::callAsync ([safe, id, guess]
            {
                if (safe == nullptr || ! guess.found() || guess.confidence < 0.3f)
                    return;
                auto& session = safe->session_;
                if (std::abs (guess.bpm - session.bpm()) < 0.5)
                    return;
                const auto bpm = guess.bpm;
                safe->snackbar_.show (ui::u8 ("이 소리는 약 ") + juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.01 ? 0 : 1)
                                          + ui::u8 (" BPM 이에요"),
                                      ui::u8 ("프로젝트를 맞추기"), [safe, id, bpm]
                {
                    if (safe == nullptr)
                        return;
                    if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (safe->session_.edit(), id)))
                        safe->session_.applyClipTempo (*c, bpm, true);
                });
            });
        });
    };
    tracks_.arrange().onScoreItems = [this] (juce::PopupMenu& m, te::EditItemID track)
    {
        transfer_.addScoreItems (m, track, [this] (bool ok, const juce::String& text) { report (ok, text); });
    };
    tracks_.arrange().onExportClipMidi = [this]
    {
        if (auto* clip = session_.selectedClip())
            transfer_.exportMidi (clip, [this] (bool ok, const juce::String& m) { report (ok, m); });
    };

    // 어느 영역을 마지막으로 만졌는지 알아야 Delete·Ctrl+D 같은 키를 보낼 곳이 정해진다.
    tracks_.addMouseListener (this, true);
    editor_.addMouseListener (this, true);

    session_.addListener (this);
    setSize (1180, 780);
    updateVisibility();
    updateTouchDiagnostics();
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe) safe->updateRenderer(); });

    // 아래 영역 위로, 아래 영역이 닫혔으면 아래 막대 위로 비켜 뜬다. 첫 화면은 둘 다 덮으므로 비킬 것이 없다 (홈 가운데에 알림이 뜨던 것)
    snackbar_.avoidBelow = [this]
    {
        if (homeShown())
            return 0;
        // 플러그인 화면 아래의 건반도 비워 둔다
        if (auto* detail = panel_ == Panel::plugins ? plugins_.detail() : nullptr)
            if (auto* keys = detail->keysShown())
                return getLocalArea (keys, keys->getLocalBounds()).getY();
        const auto h = handleArea();
        // 휴대폰 가로처럼 트랙이 한두 줄만 보일 때 그 위에 뜨면 방금 넣은 리전을 가린다: 그때는 화면 맨 아래에.
        // 건반과 패드는 언제나 비워 둔다 (치려던 음이 안 눌린다). 플러그인 목록도: 맨 아래 줄이 화면 · 편집 단추다
        const auto overTracks = ! h.isEmpty() && (arrange().getHeight() >= 220 || panel_ == Panel::keyboard || (panel_ == Panel::plugins && plugins_.detail() == nullptr));
        const auto below = overTracks ? h.getY() : middleArea().getBottom();
        const auto talk = side_ == Side::chat ? chatSheet() : juce::Rectangle<int>(); // 적는 칸도
        return talk.isEmpty() ? below : juce::jmin (below, talk.getY());
    };
    snackbar_.avoidLeftOf = [this] { return side_ == Side::chat && ! homeShown() && chatSheet().isEmpty() ? chatView_->getRight() : 0; };

    // 브리지 플러그인(Wine · Box64 · PC)은 뒤에서 띄운다: 다 뜨거나 실패하면 알린다
    bridge::BridgeFormat::onLoaded = [this] (const juce::String& name, const juce::String& error)
    {
        notify (error.isEmpty() ? name + ui::u8 (" 준비됐어요")
                                : name + ui::u8 ("을(를) 열지 못했어요: ") + error);
        repaint();
        plugins_.refreshTiles();
    };
    // 그 플러그인이 꺼졌거나 답이 없으면: 알리고 다시 켠다
    session_.onBridgedPluginEnded = [this] (te::Plugin& plugin, bool again)
    {
        notify (again ? plugin.getName() + ui::u8 ("이(가) 꺼져서 다시 켜고 있어요")
                      : plugin.getName() + ui::u8 ("이(가) 자꾸 꺼져요. 플러그인 화면의 '다시 켜기' 로 켤 수 있어요"));
        if (again)
            plugins_.restartBridged (plugin);
    };
    bridge::RemoteEditorView::onRestart = [this] (juce::AudioProcessor& processor)
    {
        for (auto* plugin : te::getAllPlugins (session_.edit(), false))
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin); ext != nullptr && ext->getAudioPluginInstance() == &processor)
            {
                notify (plugin->getName() + ui::u8 ("을(를) 다시 켜고 있어요"));
                plugins_.restartBridged (*plugin);
                return;
            }
    };
    setUpAi();
}

MainComponent::~MainComponent()
{
    ai_ = nullptr; // 여기 있는 것들을 부르므로 먼저
    ui::MenuRoute::sheet = nullptr;
    bridge::RemoteEditorView::onAddFile = nullptr;
    bridge::RemoteEditorView::onRestart = nullptr;
    session_.onBridgedPluginEnded = nullptr;
    ui::MenuRoute::closeSheet = nullptr;
    TrackHeader::onShowTrackParams = nullptr;
    TrackHeader::onOpenInstrument = nullptr;
    FileTransfer::showOver = nullptr;
    FileTransfer::tell = nullptr;
    bridge::BridgeFormat::onLoaded = nullptr;
    snackbar_.avoidBelow = nullptr;
    snackbar_.avoidLeftOf = nullptr;
    paramGestureHook() = nullptr;
    knobTurnedHook() = nullptr;
    session_.onAudioNotice = nullptr;
    session_.link().onChange = nullptr;
    session_.link().onTempoFollowed = nullptr;
    session_.onMidiLearnt = nullptr;
    if (touchProbe_ != nullptr)
        juce::Desktop::getInstance().removeGlobalMouseListener (touchProbe_.get());
    plugins_.closeDetail (false);
    gl_.detach();
    session_.removeListener (this);
    tracks_.removeMouseListener (this);
    editor_.removeMouseListener (this);
}

//==============================================================================
bool MainComponent::perform (Action action)
{
    const auto toggle = [this] (Panel p)
    {
        // 좁은 화면에서는 옆 칸이 아래 영역을 덮는다: 고른 것이 보이게 비킨다
        if (side_ != Side::none && getWidth() < 700 && ! (side_ == Side::chat && chatView_->isShort()))
        {
            side_ == Side::chat ? chatView_->setShort (true) : showSide (Side::none);
            showPanel (p);
            return;
        }
        showPanel (panel_ == p ? Panel::none : p);
    };

    switch (action)
    {
        case Action::togglePlay:      session_.togglePlay(); return true;
        case Action::stopAndRewind:   session_.stopAndRewind(); return true;
        case Action::toggleRecord:
           #if JUCE_ANDROID
            // 처음 녹음할 때 한 번: 백그라운드 제한 때문에 녹음·내보내기가 끊기지 않게 풀어 달라고 묻는다
            if (! session_.isRecording() && ! settings::flag ("askedBattery") && ! systeminfo::batteryUnrestricted())
            {
                settings::setFlag ("askedBattery", true);
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (ui::u8 ("백그라운드 제한"))
                                                  .withMessage (ui::u8 ("다른 앱을 잠깐 볼 때 녹음·내보내기가 끊기지 않게, 이 앱을 배터리 최적화에서 빼 주세요.\n"
                                                                        "삼성 기기는 앱 정보 → 배터리 → '제한 없음'도 골라 주세요 (절전 앱 목록에서 빠져요)."))
                                                  .withButton (ui::u8 ("풀기"), 1).withButton (ui::u8 ("나중에"), 0),
                                              [] (int result) { if (result == 1) systeminfo::requestBatteryUnrestricted(); });
            }
           #endif
            if (! session_.isRecording() && session_.selectedTrack() == nullptr && ! session_.tracks().isEmpty())
                session_.select (session_.tracks().getFirst(), nullptr);
            session_.toggleRecording();
            tracks_.repaint();
            return true;
        case Action::toggleLoop:      session_.setLoopEnabled (! session_.loopEnabled()); tracks_.repaint(); return true;
        case Action::togglePunch:
            session_.setPunchEnabled (! session_.punchEnabled());
            tracks_.repaint();
            snackbar_.show (session_.punchEnabled() ? ui::u8 ("펀치 녹음 켬 — 사이클 구간에서만 녹음해요 (눈금자의 빨간 띠)") : ui::u8 ("펀치 녹음 끔"));
            return true;
        case Action::toggleMetronome: session_.setMetronomeEnabled (! session_.metronomeEnabled()); return true;
        case Action::save:            session_.save(); return true;

        case Action::toggleEditor:    toggle (Panel::editor); return true;
        case Action::toggleMixer:     toggle (Panel::mixer); return true;
        case Action::toggleKeyboard:  toggle (Panel::keyboard); return true;
        case Action::togglePlugins:   toggle (Panel::plugins); return true;
        case Action::toggleBrowser:   showSide (side_ == Side::browser ? Side::none : Side::browser); return true;
        case Action::toggleInspector: showSide (side_ == Side::inspector ? Side::none : Side::inspector); return true;
        case Action::toggleChat:
            if (! accounts_->any())
                return false;
            side_ == Side::chat && ! chatView_->isShort() ? showSide (Side::none) : showChat(); // 접혀 있으면 편다
            return true;

        case Action::captureFlashback:
            if (auto* made = session_.captureFlashback())
            {
                notify (ui::u8 ("방금 연주를 리전으로 넣었어요 (") + juce::String (made->getSequence().getNotes().size()) + ui::u8 ("음)"));
                return true;
            }
            notify (ui::u8 ("넣을 연주가 없어요. 녹음 안 하고 친 것만 넣을 수 있어요"));
            return true;

        case Action::closeAllPanels:
            panel_ = Panel::none;
            side_ = Side::none;
            updateVisibility();
            return true;

        case Action::showProjects:
            showHome();
            return true;

        case Action::showTempoTrack:
            showTempoTrack();
            return true;

        case Action::showTuner:
            showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("튜너"), std::make_unique<TunerPage>()));
            return true;

        case Action::undo:
        case Action::redo:
        {
            // 피아노롤이 되돌리기와 함께 노트 선택도 정리한다.
            const auto ok = editor_.roll().perform (action);
            snackbar_.withdraw (ui::u8 ("되돌리기"));
            tracks_.repaint();
            editor_.repaint(); // 컨트롤러 레인도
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
    if (homeShown() || songCover_ != nullptr)
        return false; // 첫 화면에서는 작업 단축키(재생 등)를 쓰지 않는다. AI 가 곡을 듣고 재는 동안에도

    if (const auto action = keyMap_.lookup (key))
    {
        const auto handled = perform (*action);
        if (handled)
            inputMode_.noteKeyboardShortcut(); // 실제 키보드로 쓰는 중 → 퀵바를 접는다
        return handled;
    }

    return false;
}

bool MainComponent::backPressed()
{
    if (auto* listening = dynamic_cast<ProgressCard*> (songCover_.get()))
    {
        listening->cancel(); // AI 가 듣는 중: 멈추고 나서 스스로 닫힌다
        return true;
    }
    if (overlay_ != nullptr)
    {
        if (auto* sheet = dynamic_cast<ui::Sheet*> (overlay_.get()))
            sheet->back(); // 안쪽 페이지면 한 단계, 아니면 닫기
        else if (auto* working = dynamic_cast<ProgressCard*> (overlay_.get()))
            working->cancel(); // 내보내는 중: 멈추고 나서 스스로 닫힌다
        else
            showOverlay (nullptr);
        return true;
    }

    if (homeShown())
        return false; // 첫 화면에서 뒤로 = 앱을 내린다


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

    // 작업 화면에서 더 닫을 것이 없으면 첫 화면으로
    showHome();
    return true;
}

void MainComponent::showOverlay (std::unique_ptr<juce::Component> c)
{
    PD_PERF ("main.showOverlay");
    overlay_ = std::move (c);
    if (overlay_ != nullptr)
    {
        addAndMakeVisible (*overlay_);
        overlay_->setBounds (getLocalBounds());
        overlay_->toFront (true);

        if (auto* editor = dynamic_cast<OverlayBase*> (overlay_.get()))
            editor->onClose = [this, closing = overlay_.get()]
            {
                // 닫히는 그 창일 때만 치운다 (메뉴 창의 항목이 새 창을 연 뒤에 닫힘이 끝나도 새 창은 남게)
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), closing]
                                                 { if (safe && safe->overlay_.get() == closing) safe->showOverlay (nullptr); });
            };
    }
    updateCovering();
    snackbar_.place (true); // 먼저 떠 있던 알림이 새 시트의 아래쪽 줄을 가리지 않게
}

void MainComponent::report (bool ok, const juce::String& message)
{
    // 잘 됐으면 결과가 화면에 보이므로 조용히, 안 됐을 때만 알린다
    tracks_.repaint();
    if (! ok)
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Pulse", message);
}

void MainComponent::showAddTrack()
{
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("트랙 추가"), nullptr);
    auto* raw = sheet.get();
    auto& a = tracks_.arrange();
    AddTrackPage::Actions actions;
    actions.record = [raw, &a] { raw->close(); a.addAudioSoon(); };
    actions.drums = [raw, &a] { raw->close(); a.addSoundSoon ("kit:studio", "Drums"); };
    actions.files = [raw, &a] { raw->close(); if (a.onImportFiles) a.onImportFiles(); };
    // 다음 창은 이 단추의 일이 끝난 뒤에 연다 (새 창이 뜨면 이 창과 단추는 사라진다)
    const auto then = [raw, safe = juce::Component::SafePointer<ArrangeView> (&a)] (void (*next) (ArrangeView&))
    {
        return [raw, safe, next]
        {
            raw->close();
            juce::MessageManager::callAsync ([safe, next]
            {
                const ui::MenuRoute::ScopedTouch asSheet;
                if (safe != nullptr)
                    next (*safe);
            });
        };
    };
    actions.band = then ([] (ArrangeView& v) { v.showBandMenu(); });
    actions.more = then ([] (ArrangeView& v) { v.showAddTrackMenu (true); });
    actions.sound = [raw, &a] (const juce::String& id, const juce::String& name) { raw->close(); a.addSoundSoon (id, name); };
    sheet->setContent (std::make_unique<AddTrackPage> (std::move (actions)));
    showOverlay (std::move (sheet));
}

void MainComponent::showTempoTrack()
{
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("템포 · 박자 · 조"), std::make_unique<TempoPage> (session_)));
}

void MainComponent::showWhatsNew()
{
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("새로워진 점"), std::make_unique<WhatsNewPage>()));
}

void MainComponent::offerWhatsNew()
{
    const auto last = settings::lastVersion();
    if (last == appVersion)
        return;
    settings::setLastVersion (appVersion);
    if (last.isEmpty() && ! settings::usedBefore())
        return; // 처음 깔았다: 바뀐 것이 없다
    juce::Timer::callAfterDelay (1200, [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->snackbar_.show (juce::String ("Pulse ") + appVersion + ui::u8 (" 으로 바뀌었어요"), ui::u8 ("새로워진 점"),
                                  [safe] { if (safe != nullptr) safe->showWhatsNew(); });
    });
}

void MainComponent::showTempoPad()
{
    auto pad = std::make_unique<TempoPad> (session_);
    auto* p = pad.get();
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("빠르기"), std::move (pad));
    p->onTempoTrack = [this, &s = *sheet] { s.push (ui::u8 ("템포 · 박자 · 조"), std::make_unique<TempoPage> (session_)); };
    showOverlay (std::move (sheet));
}

void MainComponent::coverSong (const juce::String& title)
{
    songCover_ = nullptr;
    if (title.isNotEmpty())
    {
        songCover_ = std::make_unique<ProgressCard> (title, [this] { return session_.exportProgress(); }, [this] { session_.cancelExport(); });
        songCover_->setAlwaysOnTop (true);
        addAndMakeVisible (*songCover_);
        songCover_->setBounds (getLocalBounds());
    }
    updateCovering();
}

//==============================================================================
// AI 연결

void MainComponent::setUpAi()
{
    ai_ = std::make_unique<ai::Link> (session_, juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PocketDAW/ai.json"));
    auto& screen = ai_->tools().screen;
    screen.picture = [this] { return createComponentSnapshot (getLocalBounds(), true, 1.0f); };
    screen.songHidden = [this] { return homeShown(); };
    screen.songOpened = [this] { closeHome(); };
    screen.handsOn = [] { return juce::Desktop::getInstance().getNumDraggingMouseSources() > 0; };
    screen.show = [this] (const juce::String& what, te::AudioTrack* t, te::Clip* c, double beat) { return showForAi (what, t, c, beat); };
    screen.busy = [this] (bool on) { coverSong (on ? ui::u8 ("AI 가 곡을 듣고 재는 중…") : juce::String()); };
    accounts_ = std::make_unique<ai::Accounts> (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PocketDAW"));
    chat_ = std::make_unique<ai::Chat> (*ai_, *accounts_);
    chatView_ = std::make_unique<ChatView> (*chat_, *accounts_, session_);
    addChildComponent (*chatView_);
    chat_->onChange = [this] { chatView_->refresh(); };
    accounts_->onChange = [this]
    {
        viewBar_.showChat (accounts_->any());
        chatView_->refresh();
        accounts_->isWaitingForBrowser() ? ai::service::want (ai::service::Why::signIn, [this] { accounts_->cancel (ai::Who::chatgpt); }) : ai::service::enough (ai::service::Why::signIn);
    };
    // 알림을 허락해 달라는 창은 여기서 띄우지 않는다: 브라우저 뒤에 깔렸다가 돌아왔을 때 나타난다. 허락이 없어도 돌아올 문은 열려 있다 (AiService.java)
    accounts_->onBrowser = [] (const juce::String& address) { juce::URL::createWithoutParsing (address).launchInDefaultBrowser(); };
    accounts_->onReady = [this] (ai::Who w)
    {
        // 키를 넣던 시트를 닫고 바로 대화로
        if (overlay_ != nullptr)
            showOverlay (nullptr);
        closeHome();
        showChat();
        snackbar_.show (ai::nameOf (w) + (accounts_->of (w).plan ? ui::u8 (" 요금제로 대화해요. 쓴 만큼 요금제의 사용량에서 빠져요") : ui::u8 (" 와 이어졌어요")));
    };
    chatView_->onClose = [this] { showSide (Side::none); };
    chatView_->onSettings = [this] { showAi(); };
    chatView_->onKey = [this] (ai::Who w) { showOverlay (std::make_unique<ui::Sheet> (ai::nameOf (w) + ui::u8 (" 키 넣기"), std::make_unique<AiKeyPage> (*accounts_, w))); };
    chatView_->hasKeyboard = [] { return systeminfo::hasKeyboard(); };
    chatView_->onShortChanged = [this] { resized(); repaint(); updateCovering(); };
    viewBar_.showChat (accounts_->any());

    ai_->onDid = [this] (const ai::Link::Did& d) { tellAiDid (d); };
    ai_->onLinked = [this] (const juce::String& app)
    {
        if (away_) // 주소를 넣는 동안에는 브라우저를 보고 있다
            aiLinkedAway_ = app;
        else
            snackbar_.show (app + ui::u8 (" 와 이어졌어요"));
    };
}

bool MainComponent::showForAi (const juce::String& what, te::AudioTrack* track, te::Clip* clip, double beat)
{
    if (overlay_ != nullptr)
        showOverlay (nullptr);
    closeHome();
    if (what == "piano_roll")
    {
        if (dynamic_cast<te::MidiClip*> (clip) == nullptr)
            return false;
        showPanel (Panel::editor);
    }
    else
        showPanel (what == "mixer" ? Panel::mixer : what == "devices" ? Panel::plugins : Panel::none);
    if (side_ == Side::chat && what != "tracks" && ! chatSheet().isEmpty())
        chatView_->setShort (true); // 띄운 것이 대화에 가리지 않게
    const auto reveal = [safe = juce::Component::SafePointer<MainComponent> (this), id = track != nullptr ? track->itemID : te::EditItemID(), beat]
    {
        if (safe == nullptr)
            return;
        const auto rows = safe->session_.visibleTracks();
        for (int row = 0; row < rows.size(); ++row)
            if (rows[row]->itemID == id)
                safe->tracks_.arrange().revealRows (row, row);
        if (beat >= 0.0)
            safe->tracks_.arrange().revealBeat (beat);
    };
    reveal();
    juce::Timer::callAfterDelay (280, reveal); // 아래 패널이 다 열려 트랙 자리의 높이가 정해진 뒤에 한 번 더
    return true;
}

void MainComponent::tellAiDid (const ai::Link::Did& d)
{
    if (! d.changed)
        return;
    if (d.talked && side_ == Side::chat && ! away_)
        return; // 대화에 적혀 있다
    if (away_)
    {
        ++aiChangesAway_;
        return;
    }
    snackbar_.show (d.client + ui::u8 (" · ") + d.what, ui::u8 ("되돌리기"), [safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->perform (Action::undo); });
}

void MainComponent::showAi()
{
    auto sheet = std::make_unique<ui::Sheet> ("AI", nullptr);
    sheet->setContent (makeAiPage (*sheet));
    showOverlay (std::move (sheet));
}

std::unique_ptr<juce::Component> MainComponent::makeAiPage (ui::Sheet& sheet)
{
    auto page = std::make_unique<AiPage> (*ai_, *accounts_);
    page->onTalk = [this]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe == nullptr)
                return;
            safe->showOverlay (nullptr);
            safe->closeHome();
            safe->showChat();
        });
    };
    page->onApps = [this, &sheet] { sheet.push (ui::u8 ("다른 AI 앱에서 부탁하기"), std::make_unique<AiAppsPage> (*ai_)); };
    page->onKey = [this, &sheet] (ai::Who w) { sheet.push (ai::nameOf (w) + ui::u8 (" 키 넣기"), std::make_unique<AiKeyPage> (*accounts_, w)); };
    return page;
}

void MainComponent::showChat()
{
    chatView_->setShort (false);
    for (const auto w : ai::everyone)
        accounts_->refresh (w);
    if (side_ != Side::chat)
        showSide (Side::chat);
}

void MainComponent::showSync()
{
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("다른 기기와 맞추기"), std::make_unique<SyncPage> (session_)));
}

void MainComponent::showChordSheet (double beat, int index)
{
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("코드"), nullptr);
    auto* raw = sheet.get();
    sheet->setContent (std::make_unique<ChordPage> (session_, beat, index, [raw] { raw->close(); }));
    showOverlay (std::move (sheet));
}

void MainComponent::showStemSplit (te::AudioClipBase& clip)
{
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("Stem Separator · ") + clip.getName(), nullptr);
    auto* raw = sheet.get();
    sheet->setContent (std::make_unique<StemSplitPage> (session_, clip, [raw] { raw->close(); }));
    showOverlay (std::move (sheet));
}

void MainComponent::showSessionPlayer (te::MidiClip& clip)
{
    if (! session_.isSessionPlayer (clip))
        return;
    auto sheet = std::make_unique<ui::Sheet> (clip.getName(), nullptr);
    sheet->setContent (std::make_unique<SessionPlayerPage> (session_, clip));
    showOverlay (std::move (sheet));
}

void MainComponent::showBusSends (te::AudioTrack& track)
{
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("버스 센드 · ") + track.getName(), nullptr);
    auto* raw = sheet.get();
    auto page = std::make_unique<BusSendsPage> (session_, track);
    page->onOpenBus = [this, raw] (Session::Bus b)
    {
        raw->close();
        openBus (b);
    };
    sheet->setContent (std::move (page));
    showOverlay (std::move (sheet));
}

void MainComponent::openBus (Session::Bus which)
{
    if (auto* t = session_.ensureBusForUi (which))
    {
        session_.select (t, nullptr);
        showPanel (Panel::plugins);
    }
}

/** 이 트랙의 이펙트 하나를 연다. 없으면 넣고 연다 (EQ 는 맨 앞에, 나머지는 끝에) */
void MainComponent::openEffect (te::AudioTrack& t, const juce::String& id)
{
    te::Plugin* found = nullptr;
    for (auto* p : session_.effectsOf (t))
        if (found == nullptr && builtInIdOf (*p) == id)
            found = p;
    if (found == nullptr)
        session_.batch ("Add effect", [&]
        {
            found = session_.addEffectPlugin (t, describe (*findBuiltIn (id)));
            if (found != nullptr && id == "pulse-eq")
                for (auto i = session_.effectsOf (t).indexOf (found); i > 0; --i)
                    session_.movePlugin (*found, -1);
        });
    session_.select (&t, nullptr);
    showPanel (Panel::plugins);
    if (found != nullptr)
        plugins_.openEditor (t.itemID, found->itemID, true);
}

void MainComponent::showSettingsMenu()
{
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("설정"), nullptr);
    auto page = std::make_unique<SettingsPage> (session_, *sheet, onRestyle);
    page->onRendererChanged = [this] { updateRenderer(); };
    page->onGuides = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->showGuides(); }); };
    page->onLayoutChanged = [this] { resized(); repaint(); };
    page->onDiagnosticsChanged = [this] { updateTouchDiagnostics(); };
    page->onAi = [this, s = sheet.get()] { s->push ("AI", makeAiPage (*s)); };
    sheet->setContent (std::make_unique<ui::Scroller> (std::move (page)));
    showOverlay (std::move (sheet));
}

void MainComponent::updateTouchDiagnostics()
{
    if (settings::touchDiagnostics() && touchProbe_ == nullptr)
    {
        touchProbe_ = std::make_unique<TouchProbe>();
        addAndMakeVisible (*touchProbe_);
        juce::Desktop::getInstance().addGlobalMouseListener (touchProbe_.get());
        resized();
    }
    else if (! settings::touchDiagnostics() && touchProbe_ != nullptr)
    {
        juce::Desktop::getInstance().removeGlobalMouseListener (touchProbe_.get());
        touchProbe_.reset();
    }
}

void MainComponent::releaseMemory (int level)
{
    PD_PERF ("main.releaseMemory");
    // 다시 만들 수 있는 것만 버린다: 그림 캐시 · 파형 · (재생 중이 아니면) 오디오 파일 캐시
    juce::ImageCache::releaseUnusedImages();
    tracks_.arrange().releaseCaches();
    if (level >= 10 && ! session_.isPlaying())
        session_.engine().getAudioFileManager().releaseAllFiles();
    DBG ("releaseMemory level " << level);
}

void MainComponent::timerCallback()
{
    perf::Log::get().tick();
    stalltrace::beat();
    PD_PERF ("main.timer");
    // 자동 프리즈 (1초마다): 재생을 멈추고 화면을 한동안 안 만졌을 때 무거운 트랙 하나를 얼린다
    // 뒤에서 얼리는 중이면 트랙 머리의 진행률을 자주 고친다
    if (session_.anyFreezing() && freezeTicks_ % 8 == 0)
        tracks_.repaint();
    // 작은 단추 · 슬라이더에 손가락 자리(48dp)를 붙인다 (새로 생긴 부품을 위해 1/3초마다. 터치 화면에서만)
    // Splice 창을 열고 닫으면 GPU 그리기를 내려놓거나 다시 붙인다
    if (freezeTicks_ % 5 == 0 && wantsGpu() != gl_.isAttached())
        updateCovering();
    if (touchMargins_ && freezeTicks_ % 10 == 0)
    {
        PD_PERF ("main.touchMargins");
        ui::TouchMargin::installAll (*this);
    }
    if (freezeTicks_ % 3 == 0)
        session_.tickAudioStream(); // 버퍼: 칠 때는 빠르게, 틀기만 할 때는 넉넉하게
    if (++freezeTicks_ % 30 == 0)
    {
        audioboost::tick();
        if (const auto level = pd::systeminfo::takeMemoryTrimLevel(); level > 0)
            releaseMemory (level);
        watchDropouts();
        // 다른 앱에서 'Pulse로 열기' · '공유' 로 넘어온 것
        if (const auto shared = pd::systeminfo::takeSharedFiles(); ! shared.isEmpty())
            openShared (shared);
        {
            PD_PERF ("timer.settings");
            inputMode_.setEnabled (settings::adaptToInput());
            inputMode_.tick();
            session_.setAutoFreezeEnabled (settings::autoFreeze());
        }
        {
            PD_PERF ("timer.notices");
            checkFirstUseNotices();
        }
        // 녹음을 못 시작했거나(권한·장치) 입력이 없었으면 알려 준다
        if (const auto error = session_.lastRecordError(); error != shownRecordError_)
        {
            shownRecordError_ = error;
            if (error.isNotEmpty())
                snackbar_.show (error);
            tracks_.repaint();
        }
        PD_PERF ("timer.autofreeze");
        const auto lastTouch = juce::Desktop::getInstance().getMainMouseSource().getLastMouseDownTime();
        const auto idle = (juce::Time::getCurrentTime() - lastTouch).inSeconds();
        if (auto* frozen = away_ ? nullptr : session_.autoFreezeTick (idle)) // 뒤에서 AI 가 고치는 중에는 얼리지 않는다
        {
            juce::ignoreUnused (frozen); // 뒤에서 얼리는 중: 끝나면 onFreezeFinished가 알린다
            tracks_.repaint();
        }
    }

    renderProbeTick();

    // 메트로놈 진동: 소리와 같은 조건 (메트로놈 켜짐·카운트인, "녹음할 때만"이면 녹음 중에만)
    PD_PERF ("timer.haptics");
    haptics::MetronomePulse::State st;
    const auto clicking = session_.metronomeEnabled() || session_.isCountingIn();
    const auto allowed = ! session_.metronomeRecordingOnly() || session_.isRecording();
    st.active = settings::metronomeHaptics() && session_.isPlaying() && clicking && allowed;
    if (st.active)
    {
        // 재생 위치의 박자 구간 기준으로 (박자 변화가 있으면 구간마다 다시 센다)
        const auto pos = session_.positionBeats();
        const auto segment = session_.barMap().segmentAt (pos);
        st.beat = pos - segment.beat;
        st.bpm = session_.bpmAt (pos);
        st.unit = segment.unit();
        st.perBar = segment.perBar();
        // 출력 지연은 1초에 한 번만 묻는다 (기기에 따라 오디오 장치에 묻는 것이 느리다)
        if (hapticLatencyMs_ < 0.0 || freezeTicks_ % 30 == 1)
        {
            PD_PERF ("timer.latency");
            hapticLatencyMs_ = 0.0;
            if (auto* d = session_.deviceManager().getCurrentAudioDevice())
            {
                hapticLatencyMs_ = 1000.0 * audiostream::outputDelay (*d);
            }
        }
        st.latencyMs = hapticLatencyMs_;
    }
    pulse_.update (st);
}

/** 이 기기에서 GPU 그리기와 소프트웨어 그리기 중 어느 쪽이 덜 멈추는지 잰다 (안드로이드, 앱을 켠 뒤 한 번).
    화면 전체를 여덟 번씩 다시 그리며 타이머 간격(= 메시지 스레드가 막힌 시간)을 모아 기록에 남긴다.
    GPU 종류(Adreno·Mali·Xclipse)마다 결과가 달라서, 실기기 자동 시험 기록으로 기본값을 정하려는 것. */
void MainComponent::renderProbeTick()
{
   #if JUCE_ANDROID
    constexpr int startTick = 150, warm = 4, shots = 8; // 켜고 5초 뒤
    if (probePhase_ == 0)
    {
        // 두 기기(Pixel Tablet · Galaxy Tab S10+)에서 GPU 와 소프트웨어가 비슷하게 나와 기본은 끔.
        // 다른 기기를 볼 때만 설정 파일의 renderProbe 를 켠다 (재는 동안 화면이 1초쯤 깜빡인다).
        if (! settings::flag ("renderProbe") || freezeTicks_ < startTick || ! settings::gpuRendering())
            return;
        if (overlay_ != nullptr || session_.isPlaying())
            return; // 조용할 때만
        probePhase_ = 1;
        probeStep_ = 0;
        probeSum_[0] = probeSum_[1] = probeMax_[0] = probeMax_[1] = probeFrame_[0] = probeFrame_[1] = 0.0;
    }
    if (probePhase_ == 3)
        return;

    auto& log = perf::Log::get();
    const auto mode = probePhase_ - 1; // 0 GPU, 1 소프트웨어
    if (probeStep_ >= warm)
    {
        probeSum_[mode] += log.lastGapMs;
        probeMax_[mode] = juce::jmax (probeMax_[mode], log.lastGapMs);
        probeFrame_[mode] += log.lastFrameMs;
    }
    if (++probeStep_ < warm + shots + 1)
    {
        repaint();
        return;
    }

    probeStep_ = 0;
    if (probePhase_ == 1)
    {
        probePhase_ = 2;
        probeForceSoftware_ = true;
        updateCovering();
        repaint();
        return;
    }

    probeForceSoftware_ = false;
    probePhase_ = 3;
    updateCovering();
    repaint();
    const auto line = [&] (int m) { return juce::String (juce::roundToInt (probeSum_[m] / shots)) + "/" + juce::String (juce::roundToInt (probeMax_[m]))
                                           + " paint " + juce::String (juce::roundToInt (probeFrame_[m] / shots)); };
    log.log ("PROBE " + juce::String (getWidth()) + "x" + juce::String (getHeight()) + " scale "
             + juce::String (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale, 2)
             + " | gpu gap avg/max " + line (0) + " | sw gap avg/max " + line (1) + " (ms, 30Hz tick = 33)");
   #endif
}

void MainComponent::watchDropouts()
{
    bridge::setup::setBusy (session_.isPlaying() || session_.isRecording()); // 런타임 풀기 같은 무거운 일은 멈춘 뒤에
    // 재생 중 소리 끊김(xrun)이 계속 생기면 한 번 알린다. 미러링 앱(scrcpy 등)이 소리를 가져가거나
    // 화면 녹화가 켜져 있으면 오디오가 빠른 길을 못 써 매 블록이 끊긴다 (태블릿 시험에서 초당 47번).
    auto* d = session_.engine().getDeviceManager().deviceManager.getCurrentAudioDevice();
    if (d == nullptr)
        return;
    const auto xruns = d->getXRunCount();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (xruns < 0)
        return;
    if (lastXruns_ < 0 || ! session_.isPlaying())
    {
        lastXruns_ = xruns;
        dropoutSeconds_ = 0;
        return;
    }
    const auto fresh = xruns - lastXruns_;
    lastXruns_ = xruns;
    if (fresh > 0)
        perf::Log::get().note ("xruns +" + juce::String (fresh) + " while playing");
    dropoutSeconds_ = fresh >= 2 ? dropoutSeconds_ + 1 : juce::jmax (0, dropoutSeconds_ - 1);
    if (dropoutSeconds_ >= 3 && now - lastDropoutNotice_ > 120000.0)
    {
        lastDropoutNotice_ = now;
        dropoutSeconds_ = 0;
        snackbar_.show (session_.autoBuffer() && session_.audioStream().adjustable
                            ? ui::u8 ("소리가 끊기고 있어요 · 화면 미러링 · 녹화 앱을 끄거나 무거운 트랙을 얼려 보세요")
                            : ui::u8 ("소리가 끊기고 있어요 · 화면 미러링 · 녹화 앱을 끄거나 버퍼를 늘려 보세요"), ui::u8 ("오디오"),
                        [safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->showAudioSettings(); });
    }
}

void MainComponent::openShared (const juce::StringArray& shared)
{
    juce::StringArray sounds, others;
    for (const auto& s : shared)
    {
        if (browser_.splicePane().search().catalog().handleRedirect (s))
            continue; // Splice 로그인을 마치고 돌아왔다
        if (s.startsWith (PULSE_APP_ID ":/ai"))
            continue; // ChatGPT 로그인을 마치고 돌아왔다 (답은 이미 받았다: net/Mcp.h 의 LoopbackListener)
        const auto isSound = s.startsWith (systeminfo::sharedSoundPrefix);
        (isSound ? sounds : others).add (isSound ? s.substring (juce::String (systeminfo::sharedSoundPrefix).length()) : s);
    }
    if (! sounds.isEmpty())
        importSharedSounds (sounds);
    if (! others.isEmpty())
    {
        if (edition::windowsHere)
            showPluginImport (others); // 플러그인 파일 (설치 프로그램 · .vst3 · .zip · 라이선스)
        else
            snackbar_.show (ui::u8 ("이 앱은 소리 · MIDI · 곡 파일을 열 수 있어요"));
    }
}

void MainComponent::importSharedSounds (const juce::StringArray& uris)
{
    // 큰 파일일 수 있어 뒤에서 옮긴다. Splice 앱의 '공유'도, 브라우저로 내려받은 파일 가져오기도 이리로 온다.
    // 첫 화면에 있으면 (녹음기 · 메신저의 '공유' 로 막 켰다) 그 파일로 새 곡을 연다. 곡을 만드는 중이면 샘플로 받아 두고 '넣기' 를 권한다
    const auto into = browser_.splicePane().folder();
    const auto asSong = homeShown();
    juce::Thread::launch ([uris, into, asSong, safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        juce::Array<juce::File> got, songs;
        int fromPacks = 0;
        juce::String error;
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pulse-shared", {}, false);
        into.createDirectory();
        temp.createDirectory();
        for (const auto& u : uris)
        {
            const auto local = u.startsWith ("/");
            auto f = local ? juce::File (u) : systeminfo::copyContentUri (u, temp);
            if (! f.existsAsFile())
                continue;
            if (f.hasFileExtension ("zip")) // 샘플 묶음: 풀어서
            {
                fromPacks += samples::importInto (into, f);
                continue;
            }
            const auto kind = FileTransfer::kindOf (f.getFileName(), f);
            if (asSong || kind == FileTransfer::Kind::dawproject || kind == FileTransfer::Kind::lmms || kind == FileTransfer::Kind::score)
            {
                songs.add (f);
                continue;
            }
            // 휴대폰 녹음 · 동영상처럼 샘플 목록이 모르는 형식은 WAV 로 풀어서
            const auto unpacked = samples::isLibraryFile (f) ? f : audiofiles::playable (f, temp, error);
            if (! unpacked.existsAsFile())
                continue;
            if (unpacked.isAChildOf (into))
            {
                got.add (unpacked);
                continue;
            }
            const auto copy = into.getNonexistentChildFile (f.getFileNameWithoutExtension(), unpacked.getFileExtension(), false);
            if (unpacked.copyFileTo (copy))
                got.add (copy);
        }
        juce::MessageManager::callAsync ([safe, got, songs, fromPacks, error, temp]
        {
            if (safe == nullptr || songs.isEmpty())
                temp.deleteRecursively();
            if (safe == nullptr)
                return;
            if (! songs.isEmpty())
                safe->openSongs (songs, [temp] { temp.deleteRecursively(); });
            const auto count = got.size() + fromPacks;
            if (count == 0 && ! songs.isEmpty())
                return;
            auto& pane = safe->browser_.splicePane();
            pane.refreshReceived();
            if (got.size() == 1 && count == 1 && pane.onDownloaded)
                pane.onDownloaded (got[0]); // '넣기' 단추가 달린 알림
            else
                safe->notify (count > 0 ? juce::String (count) + ui::u8 ("개 소리를 받았어요: 브라우저 → 샘플 → Splice")
                              : error.isNotEmpty() ? error : ui::u8 ("넘어온 소리를 읽지 못했어요"));
        });
    });
}

void MainComponent::openSongs (const juce::Array<juce::File>& files, std::function<void()> after)
{
    std::vector<FileTransfer::Picked> picked;
    for (const auto& f : files)
        picked.push_back ({ juce::URL (f), f.getFileName() });
    if (homeShown())
    {
        home_->openFiles (std::move (picked), std::move (after));
        return;
    }
    transfer_.importPicked (std::move (picked), 0.0, [this, after] (bool ok, const juce::String& m)
    {
        if (after)
            after();
        report (ok, m);
        if (ok)
            snackbar_.show (m);
    });
}

void MainComponent::pluginsReady (const juce::Array<juce::PluginDescription>& ready)
{
    juce::Array<juce::PluginDescription> instruments;
    for (const auto& d : ready)
        if (d.isInstrument)
            instruments.add (d);
    // 녹음 중이면 건드리지 않고 알리기만 한다
    if (instruments.size() == 1 && ! session_.isRecording())
    {
        const auto d = instruments[0];
        if (auto* sheet = dynamic_cast<ui::Sheet*> (overlay_.get()); sheet != nullptr && dynamic_cast<PluginImportPage*> (sheet->content()) != nullptr)
            showOverlay (nullptr); // 넣은 트랙이 보이게
        if (homeShown())
            closeHome();
        if (session_.addPluginTrack (d) != nullptr)
        {
            arrange().trackAdded();
            showPanel (Panel::plugins);
            notify (d.name + ui::u8 (" 설치가 끝나 새 트랙에 넣었어요 · 화면이 뜰 때까지 잠깐 걸려요"));
        }
        else
            notify (d.name + ui::u8 ("을(를) 열지 못했어요: ") + session_.lastPluginError());
        return;
    }
    snackbar_.show (juce::String (ready.size()) + ui::u8 ("개 플러그인이 준비됐어요"), ui::u8 ("보기"), [safe = juce::Component::SafePointer<MainComponent> (this), any = ! instruments.isEmpty()]
    {
        if (safe == nullptr)
            return;
        if (safe->homeShown())
            safe->closeHome();
        safe->showOverlay (nullptr);
        safe->showSide (Side::browser);
        if (any)
            safe->browser_.showInstruments();
    });
}

void MainComponent::showPluginImport (const juce::StringArray& sharedFiles)
{
    auto page = std::make_unique<PluginImportPage> (&installer_);
    auto* raw = page.get();
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("플러그인 추가"), std::move (page)));
    // 다른 앱(다운로드 · 파일 앱)에서 'Pulse로 열기' 로 넘어온 파일은 고르기 없이 바로 받는다
    if (! sharedFiles.isEmpty())
    {
        juce::Array<juce::URL> urls;
        for (const auto& s : sharedFiles)
            urls.add (s.startsWith ("/") ? juce::URL (juce::File (s)) : juce::URL (s));
        raw->importUrls (urls);
    }
}

void MainComponent::showPcBridge()
{
    auto page = std::make_unique<PcBridgePage> (session_.engine());
    page->onConnected = [this] { browser_.rescanAfterImport(); };
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("PC 브리지"), std::move (page)));
}

void MainComponent::showMastering()
{
    auto page = std::make_unique<MasteringPage> (session_);
    page->onMessage = [this] (const juce::String& msg) { snackbar_.show (msg); };
    page->onBusy = [safe = juce::Component::SafePointer<MainComponent> (this)] (bool on)
    {
        if (safe != nullptr)
            safe->coverSong (on ? ui::u8 ("곡을 듣고 맞추는 중…") : juce::String());
    };
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("마스터링 도우미"), std::make_unique<ui::Scroller> (std::move (page))));
}

void MainComponent::showExport()
{
    auto page = std::make_unique<ExportPage> (notices::forSession (session_));
    auto* p = page.get();
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("오디오 내보내기"), std::move (page));
    auto* s = sheet.get();
    p->onShowNotices = [s] (const std::vector<notices::Item>& items)
    {
        s->push (ui::u8 ("악기 라이선스 고지"), std::make_unique<notices::NoticePage> (items));
    };
    sheet->setAction (ui::u8 ("내보내기"), [this, p, s]
    {
        const auto o = p->chosen();
        const auto stems = p->stems();
        s->close();
        transfer_.exportAudio (o, stems, [this] (bool, const juce::String& msg) { if (msg.isNotEmpty()) notify (msg); });
    });
    showOverlay (std::move (sheet));
}

void MainComponent::showGuides()
{
    auto page = std::make_unique<GuideListPage>();
    page->onStart = [this] (const juce::String& id)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), id]
        {
            if (safe == nullptr)
                return;
            safe->showOverlay (nullptr);
            safe->startGuide (id);
        });
    };
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("따라 하기"), std::move (page)));
}

void MainComponent::startGuide (const juce::String& id)
{
    const auto* lesson = guide::find (id);
    if (lesson == nullptr)
        return;
    endGuide();
    if (session_.isRecording())
        return;
    if (session_.hasUnsavedChanges())
        session_.save(); // 새 곡으로 하는 것도 있다: 하던 곡은 그대로 남는다
    snackbar_.setVisible (false); // 앞의 알림이 가리킬 단추를 덮지 않게
    guide_ = std::make_unique<GuideOverlay> (*this, *lesson);
    guide_->onEnd = [this, name = ui::u8 (lesson->title)] (bool completed)
    {
        // endGuide() 가 이 함수도 함께 지운다: 쓸 것은 먼저 옮겨 둔다
        auto* self = this;
        const auto title = name;
        self->endGuide();
        if (completed)
            self->notify (title + ui::u8 (" 끝! 다른 따라 하기는 첫 화면이나 설정에 있어요"));
    };
    addAndMakeVisible (*guide_);
    guide_->setBounds (getLocalBounds());
}

void MainComponent::endGuide()
{
    guide_.reset();
    repaint();
}

void MainComponent::showProjects()
{
    if (session_.currentFile() != juce::File() && ! session_.currentFile().existsAsFile() && ! session_.edit().isSaveInhibited())
        session_.save(); // 막 만든 프로젝트는 아직 파일이 없다: 지금 하는 곡이 목록에 없으면 이상하다
    auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("프로젝트"), nullptr);
    auto browser = std::make_unique<ProjectBrowser> (session_);
    browser->sheet = sheet.get();
    browser->shared = &transfer_;
    browser->refresh();
    sheet->setWide (true);
    browser->onClose = [s = sheet.get()] { s->close(); };
    browser->onAudioSettings = [this, s = sheet.get()] { s->push (ui::u8 ("오디오"), std::make_unique<AudioSettingsPage> (session_)); };
    sheet->setContent (std::move (browser));
    showOverlay (std::move (sheet));
}

void MainComponent::captureThumbnail()
{
    // 작업 화면에 한 번이라도 들어간 뒤에만 (켜자마자 첫 화면일 때는 아직 그릴 것이 없다)
    if (! workSeen_ || session_.currentFile() == juce::File() || tracks_.getWidth() < 100 || tracks_.getHeight() < 60)
        return;
    // 도구 줄은 빼고 눈금 · 트랙 · 리전만 (작업 화면을 알아볼 수 있는 부분)
    auto area = tracks_.getLocalBounds();
    const auto arrangeTop = tracks_.getLocalPoint (&arrange(), juce::Point<int>()).y;
    if (arrangeTop > 0 && arrangeTop < area.getHeight() / 2)
        area.removeFromTop (arrangeTop);
    thumbs::save (session_.currentFile(), tracks_.createComponentSnapshot (area, true, 1.0f));
}

void MainComponent::showHome()
{
    endGuide();
    if (session_.isPlaying())
        session_.togglePlay();
    if (session_.hasUnsavedChanges())
        session_.save();
    captureThumbnail();

    if (home_ == nullptr)
    {
        home_ = std::make_unique<HomeScreen> (session_);
        home_->onEnter = [this] { closeHome(); };
        home_->onSettings = [this] { showSettingsMenu(); };
        home_->onAudioSettings = [this] { showAudioSettings(); };
        home_->onGuides = [this] { showGuides(); };
        home_->onFirstSong = [this] { startGuide ("song"); };
        home_->showSheet = [this] (std::unique_ptr<ui::Sheet> sheet) { showOverlay (std::move (sheet)); };
        home_->notify = [this] (const juce::String& text) { notify (text); };
        // 공개판: 새 앱(닫힌 판)이 나와 있고 아직 안 깔았으면 카드로 알린다
        if (edition::gplParts && edition::selfUpdate && settings::flag ("newAppOut") && ! updater::installed (updater::other))
            home_->offerNewApp();
        addChildComponent (*home_);
    }
    if (overlay_ != nullptr)
        showOverlay (nullptr);
    if (spliceWindow_ != nullptr)
        spliceWindow_->setVisible (false);

    snackbar_.setVisible (false); // 작업 화면의 알림(되돌리기 등)은 첫 화면에서 뜻이 없다
    home_->setBounds (getLocalBounds());
    home_->setVisible (true);
    home_->toFront (false);
    home_->refresh();
    updateCovering();
}

void MainComponent::closeHome()
{
    if (home_ == nullptr || ! home_->isVisible())
        return;
    // 첫 화면의 단추가 부르므로 지우지 않고 숨긴다 (다시 열 때 그대로 쓴다)
    home_->setVisible (false);
    workSeen_ = true;
    if (spliceWindow_ != nullptr)
        spliceWindow_->setVisible (true);
    resized();
    updateCovering();
    repaint();
    grabKeyboardFocus();
}

bool MainComponent::coveredNow() const
{
    // 폰처럼 좁으면 옆 칸이 아래 영역을 덮는다
    const auto sideCovers = side_ != Side::none && getWidth() < 700 && ! (side_ == Side::chat && chatView_->isShort());
    return overlay_ != nullptr || songCover_ != nullptr || sideCovers || homeShown();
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

void MainComponent::RenderPriority::renderOpenGL()
{
    if (raised)
        return;
    raised = true;
   #if JUCE_ANDROID
    // android.os.Process.THREAD_PRIORITY_DISPLAY (-4) 와 URGENT_DISPLAY (-8) 사이. 오디오 스레드(-16 이하)보다는 낮게.
    const auto tid = (id_t) gettid();
    const auto before = getpriority (PRIO_PROCESS, tid);
    const auto ok = setpriority (PRIO_PROCESS, tid, -6) == 0;
    // 그리는 스레드에서 부르므로 기록(메시지 스레드 것)은 건드리지 않고 logcat 에만 남긴다
    __android_log_print (ANDROID_LOG_WARN, "PulsePerf", "GL render thread nice %d -> %d%s", before,
                         getpriority (PRIO_PROCESS, tid), ok ? "" : " (failed)");
   #endif
}

bool MainComponent::wantsGpu()
{
    if (! gpuUiSupported())
        return false;

    const auto pluginGLVisible = panel_ == Panel::plugins && plugins_.hasOpenGLEditor() && ! coveredNow();
    return settings::gpuRendering() && ! pluginGLVisible && ! probeForceSoftware_ && ! (away_ && ! keepGpuWhenAway)
           && ! juce::OpenGLContext::pulseClosingIsStuck(); // 드라이버가 닫다가 돌아오지 않는 동안 (tools/patch_juce_opengl.py)
}

bool MainComponent::keepGpuWhenAway = false;

void MainComponent::setAway (bool away)
{
    if (std::exchange (away_, away) == away)
        return;
    updateCovering();
    ai_->setAway (away);
    ai::service::setAway (away);
    if (const auto n = away ? 0 : std::exchange (aiChangesAway_, 0); n > 0)
        snackbar_.show (ui::u8 ("그동안 AI 가 ") + juce::String (n) + ui::u8 ("가지를 바꿨어요"), ui::u8 ("보기"), [safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->showAi(); });
    else if (const auto app = away ? juce::String() : std::exchange (aiLinkedAway_, {}); app.isNotEmpty())
        snackbar_.show (app + ui::u8 (" 와 이어졌어요"));
}

void MainComponent::dropGpuIfNeeded()
{
    if (! wantsGpu() && gl_.isAttached())
        gl_.detach();
}

void MainComponent::updateCovering()
{
    PD_PERF ("main.updateCovering");
    dropGpuIfNeeded();
    plugins_.setNativeEditorCovered (coveredNow());

    if (wantsGpu() && ! gl_.isAttached())
    {
        gl_.setRenderer (&renderPriority_);
        gl_.setComponentPaintingEnabled (true);
        gl_.setContinuousRepainting (false);
        gl_.attachTo (*this);
    }
}

/** 눕히면 피아노 롤과 믹서가 화면을 다 쓰고, 세우면 (또는 창이 커지면) 다시 트랙과 나눈다 */
void MainComponent::fitPanelToPhone()
{
    const auto sideways = phoneSideways();
    if (std::exchange (wasSideways_, sideways) == sideways || ! wantsWholePhone (panel_))
        return;
    if (sideways && ! maximized_ && ! splitSideways_)
        maximized_ = fillsPhone_ = true;
    else if (! sideways && std::exchange (fillsPhone_, false))
    {
        // 악기 자체 화면은 세워도 크게 (세운 채로 열 때와 같다)
        maximized_ = panel_ == Panel::plugins && plugins_.detail()->isOwnScreen();
        autoMaximized_ = autoMaximized_ || maximized_;
    }
    plugins_.setMaximized (maximized_);
}

void MainComponent::setMaximized (bool m)
{
    maximized_ = m;
    fillsPhone_ = false;
    splitSideways_ = ! m && phoneSideways() && wantsWholePhone (panel_);
    plugins_.setMaximized (m);
    resized();
    repaint();
}

void MainComponent::showAudioSettings()
{
    showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("오디오"), std::make_unique<AudioSettingsPage> (session_)));
}

//==============================================================================
void MainComponent::showPanel (Panel p)
{
    PD_PERF ("main.showPanel");
    if (p != panel_)
    {
        maximized_ = fillsPhone_ = wantsWholePhone (p) && phoneSideways();
        splitSideways_ = false;
    }

    panel_ = p;
    updateVisibility();
}

void MainComponent::showSide (Side s)
{
    PD_PERF ("main.showSide");
    // 플러그인 화면을 보는 중에 브라우저를 열면 그 플러그인의 프리셋부터
    if (s == Side::browser && side_ != Side::browser && panel_ == Panel::plugins && plugins_.detail() != nullptr)
        browser_.showPresets();
    side_ = s;
    updateVisibility();
}

void MainComponent::updateVisibility()
{
    PD_PERF ("main.updateVisibility");
    dropGpuIfNeeded(); // OpenGL 플러그인 화면이 다시 보이기 전에 내려놓는다

    // 아래 패널: 열리면 밀려 올라오고 닫히면 내려간다. 다른 패널로 바꾸면 새 패널이 짧게 또렷해진다
    if (panel_ != Panel::none)
    {
        if (panel_ != shownPanel_ && panelOpen_.get() > 0.5f)
        {
            panelFade_.snap (0.0f);
            panelFade_.set (1.0f, theme::motion::fast);
        }
        shownPanel_ = panel_;
    }
    panelOpen_.set (panel_ != Panel::none ? 1.0f : 0.0f, panel_ != Panel::none ? 240 : 170);

    // 옆 칸(브라우저·인스펙터): 옆에서 밀려 나온다
    if (side_ != Side::none)
        shownSide_ = side_;
    sideOpen_.set (side_ != Side::none ? 1.0f : 0.0f, side_ != Side::none ? 240 : 170);
    applyShown();

    viewBar_.setState (side_ == Side::browser, side_ == Side::inspector, side_ == Side::chat, panel_ == Panel::editor,
                       panel_ == Panel::plugins, panel_ == Panel::mixer, panel_ == Panel::keyboard);
    plugins_.setMaximized (maximized_);
    resized();
    repaint();
    updateCovering();
}

void MainComponent::applyShown()
{
    const auto panel = panel_ != Panel::none || panelOpen_.get() > 0.0f ? shownPanel_ : Panel::none;
    editor_.setVisible (panel == Panel::editor);
    plugins_.setVisible (panel == Panel::plugins);
    mixer_.setVisible (panel == Panel::mixer);
    keyboard_.setVisible (panel == Panel::keyboard);
    const auto side = side_ != Side::none || sideOpen_.get() > 0.0f ? shownSide_ : Side::none;
    browser_.setVisible (side == Side::browser);
    inspectorView_.setVisible (side == Side::inspector);
    if (chatView_ != nullptr)
        chatView_->setVisible (side == Side::chat);

    const auto fade = panelFade_.get();
    for (juce::Component* c : { (juce::Component*) &editor_, (juce::Component*) &plugins_, (juce::Component*) &mixer_, (juce::Component*) &keyboard_ })
        if (! juce::approximatelyEqual (c->getAlpha(), c->isVisible() ? fade : 1.0f))
            c->setAlpha (c->isVisible() ? fade : 1.0f);
}

int MainComponent::fullSideWidth() const
{
    // 폰 세로처럼 좁으면 트랙 위를 덮고, 넓으면 옆에 붙인다.
    if (getWidth() < 700)
        return middleArea().getWidth();
    if ((side_ != Side::none ? side_ : shownSide_) == Side::chat)
        return juce::jlimit (300, 380, getWidth() / 3); // 글을 읽고 적는 칸이라 조금 넓게
    return juce::jlimit (260, 320, getWidth() / 4);
}

juce::Rectangle<int> MainComponent::chatSheet() const
{
    if (chatView_ == nullptr || getWidth() >= 700 || (side_ != Side::none ? side_ : shownSide_) != Side::chat)
        return {};
    const auto r = middleArea();
    const auto height = chatHeight();
    if (chatBottom_ <= 0 || chatBottom_ >= r.getBottom())
        return r.withTop (r.getBottom() - height);
    // 자판 바로 위에 (아래 막대들은 자판 밑에 있다). 도구 줄 · 눈금자와 트랙 한 줄은 남기되, 말이 두세 줄은 보이게
    const auto top = juce::jmax (r.getY(), chatBottom_ - height, juce::jmin (r.getY() + 165, chatBottom_ - 234));
    return { r.getX(), top, r.getWidth(), chatBottom_ - top };
}

/** 위로 트랙이 몇 줄은 보이게 */
int MainComponent::chatHeight() const
{
    const auto h = middleArea().getHeight();
    return chatView_->isShort() ? ChatView::shortHeight : juce::jmax (h * 62 / 100, juce::jmin (300, h));
}

bool MainComponent::fitChat (juce::Component* field, int visible)
{
    const auto mine = field != nullptr && field == &chatView_->field() && side_ == Side::chat && overlay_ == nullptr && visible > 0 && visible < getHeight();
    if (const auto bottom = mine ? visible : 0; std::exchange (chatBottom_, bottom) != bottom)
        resized();
    return mine;
}

int MainComponent::sideWidth() const
{
    const auto open = side_ != Side::none ? juce::jmax (sideOpen_.get(), 0.001f) : sideOpen_.get();
    if (open <= 0.0f)
        return 0;

    return juce::jmax (1, juce::roundToInt ((float) fullSideWidth() * open));
}

int MainComponent::thumbWidth() const
{
    // 폰 세로처럼 좁으면 위 막대의 재생 버튼으로 충분하고, 가로 공간이 더 귀하다
    if (settings::thumbSide() == "off" || getWidth() < 600)
        return 0;
    // 키보드로 쓰는 중이면 퀵바를 접는다 (슬쩍 밀려 들어가게, 손가락으로 만지면 다시 나온다)
    const auto full = thumbFolded_ ? 22 : ThumbBar::widthFor (getHeight()); // 접혔으면 가장자리 띠
    return juce::roundToInt ((float) full * (1.0f - inputMode_.quickBarHide()));
}

int MainComponent::bottomRowHeight() const
{
    if (railMode())
        return 0;
    return juce::roundToInt ((float) ControlBar::bottomRowHeightFor (getWidth()) * (1.0f - inputMode_.quickBarHide()));
}

void MainComponent::setThumbFolded (bool f)
{
    haptics::tick();
    thumbFolded_ = f;
    settings::setFolded ("thumb", f);
    resized();
    repaint();
}

bool MainComponent::thumbOnRight() const { return settings::thumbSide() == "right"; }

juce::Rectangle<int> MainComponent::middleArea() const
{
    auto r = getLocalBounds();
    r.removeFromTop (ControlBar::heightFor (getWidth(), getHeight()));
    if (const auto tw = thumbWidth(); tw > 0)
        thumbOnRight() ? r.removeFromRight (tw) : r.removeFromLeft (tw);
    if (railMode())
        r.removeFromLeft (ViewBar::railWidth);
    else
        r.removeFromBottom (ViewBar::heightFor (getHeight()) + bottomRowHeight());
    return r;
}

bool MainComponent::soloPlugin() const
{
    auto* detail = plugins_.detail();
    return maximized_ && panel_ == Panel::plugins && side_ == Side::none && getHeight() < 520 && getWidth() > getHeight()
           && detail != nullptr && detail->isOwnScreen();
}

juce::Rectangle<int> MainComponent::handleArea() const
{
    const auto open = panel_ != Panel::none ? juce::jmax (panelOpen_.get(), 0.001f) : panelOpen_.get();
    if (open <= 0.0f || soloPlugin())
        return {};

    auto r = middleArea();
    if (getWidth() >= 700)
        r.removeFromLeft (sideWidth());
    else if (side_ == Side::chat && chatView_->isShort())
        r.removeFromBottom (chatSheet().getHeight()); // 접어 둔 대화 칸은 그 위에 자리를 내준다

    const auto available = r.getHeight();
    // 낮은 화면(폰 가로)에서는 아래 영역을 조금 더 크게
    const auto fraction = maximized_ ? 0.86f : (getHeight() < 520 ? juce::jmax (panelFraction_, 0.5f) : panelFraction_);
    const auto minPanel = getHeight() < 520 ? 140 : 180;
    // 플러그인 하나를 크게 보면 트랙을 다 덮는다 (VitaRM 같은 큰 화면은 칸이 작으면 글자·노브가 너무 작다).
    // 화면 · 간단히 · 파라미터를 오가도 높이는 그대로다. 눕힌 휴대폰의 피아노 롤과 믹서도 그렇게 한다: 나눠 보면 음은 네 줄, 페이더는 손톱만큼만 보인다
    const auto full = maximized_ && ((panel_ == Panel::plugins && plugins_.detail() != nullptr) || (wantsWholePhone (panel_) && phoneSideways()));
    auto panelHeight = full ? juce::jmax (minPanel, available - handleHeight())
                            : juce::jlimit (juce::jmin (minPanel, available - 60), juce::jmax (minPanel, available - 70),
                                            (int) (available * fraction));
    // 믹서는 페이더가 움직일 길이가 있어야 한다 (8인치 태블릿 가로에서 페이더가 손가락 한 마디만 했다)
    if ((panel_ == Panel::mixer || panel_ == Panel::plugins) && ! maximized_)
        panelHeight = juce::jmax (panelHeight, juce::jmin (330, available - 130));
    // 열리는 중이면 그만큼만 올라와 있다 (패널 자체는 제 크기 그대로, 아래로 밀려나 있다)
    const auto risen = juce::roundToInt ((float) (panelHeight + handleHeight()) * open);
    return { r.getX(), r.getBottom() - risen, r.getWidth(), handleHeight() };
}

void MainComponent::resized()
{
    PD_PERF ("main.resized");
    const juce::ScopeGuard placeNotice { [this] { snackbar_.place(); } }; // 아래 영역이 열리고 닫히거나 기기를 돌리면 알림 자리도 따라간다
    theme::density::update (getWidth(), getHeight()); // 큰 화면이면 촘촘하게 (아래 크기 계산이 모두 이것을 본다)
    // 기기를 돌리면 열려 있던 메뉴는 엉뚱한 자리(화면 밖)에 남으므로 닫는다
    if (const auto wide = getWidth() > getHeight(); std::exchange (wasWide_, wide) != wide && isShowing())
        juce::PopupMenu::dismissAllActiveMenus();
    fitPanelToPhone();
    const auto solo = soloPlugin();
    for (juce::Component* c : { (juce::Component*) &controlBar_, (juce::Component*) &viewBar_, (juce::Component*) &tracks_ })
        c->setVisible (! solo);
    if (auto* detail = plugins_.detail())
        detail->setAlone (solo);
    auto r = getLocalBounds();
    if (guide_ != nullptr)
        guide_->setBounds (r);
    if (songCover_ != nullptr)
        songCover_->setBounds (r);
    controlBar_.setBounds (r.removeFromTop (ControlBar::heightFor (getWidth(), getHeight())));
    learnBanner_.setBounds (juce::Rectangle<int> (juce::jmin (640, getWidth() - 24), 56).withCentre ({ getWidth() / 2, controlBar_.getBottom() + 40 }));
    // 엄지 막대는 맨 바깥 가장자리에, 위 막대 아래부터 화면 끝까지
    const auto tw = thumbWidth();
    thumbBar_.setVisible (tw > 0 && ! thumbFolded_);
    thumbStrip_.setVisible (tw > 0 && thumbFolded_);
    if (tw > 0)
    {
        thumbBar_.setOnRight (thumbOnRight());
        auto area = thumbOnRight() ? r.removeFromRight (tw) : r.removeFromLeft (tw);
        // 접히는 동안에도 단추 배치는 그대로, 가장자리 밖으로 미끄러져 들어간다
        const auto full = thumbFolded_ ? 22 : ThumbBar::widthFor (getHeight());
        area = thumbOnRight() ? area.withWidth (full) : area.withLeft (area.getRight() - full);
        thumbStrip_.setChevron (thumbOnRight() ? icons::Kind::chevronLeft : icons::Kind::chevronRight);
        if (thumbFolded_)
            thumbStrip_.setBounds (area);
        else
            thumbBar_.setBounds (area);
    }
    viewBar_.setVertical (railMode());
    viewBar_.setBounds (railMode() ? r.removeFromLeft (ViewBar::railWidth) : r.removeFromBottom (ViewBar::heightFor (getHeight())));
    if (const auto bh = bottomRowHeight(); bh > 0)
    {
        // 접히는 동안: 높이는 그대로 두고 아래 보기 막대 뒤로 미끄러져 들어간다
        controlBar_.bottomRow().setVisible (true);
        controlBar_.bottomRow().setBounds (r.removeFromBottom (bh).withHeight (ControlBar::bottomRowHeightFor (getWidth())));
    }
    else
    {
        controlBar_.bottomRow().setVisible (false);
    }
    if (overlay_ != nullptr)
        overlay_->setBounds (getLocalBounds());
    if (touchProbe_ != nullptr)
        touchProbe_->setBounds (getLocalBounds().removeFromTop (110).removeFromRight (juce::jmin (560, getWidth())).translated (0, 60));

    const auto side = sideWidth();
    if (side > 0)
    {
        // 열리는 동안에도 안쪽 배치는 다 열린 폭 그대로 두고, 왼쪽 밖에서 밀려 들어오게 한다 (내용이 찌그러지지 않게)
        const auto full = fullSideWidth();
        const auto sideBounds = r.withWidth (full).translated (side - full, 0);
        browser_.setBounds (sideBounds);
        inspectorView_.setBounds (sideBounds);
        if (const auto sheet = chatSheet(); chatView_ != nullptr)
        {
            chatView_->setSheet (! sheet.isEmpty(), middleArea().getHeight() - chatHeight() < 120);
            chatView_->setBounds (sheet.isEmpty() ? sideBounds.withBottom (chatBottom_ > 0 ? juce::jmin (chatBottom_, sideBounds.getBottom()) : sideBounds.getBottom()) : sheet.translated (0, juce::roundToInt ((float) sheet.getHeight() * (1.0f - sideOpen_.get()))));
            if (side_ == Side::chat && ! sheet.isEmpty() && chatView_->isShort())
                r.removeFromBottom (sheet.getHeight());
        }
        if (getWidth() >= 700)
            r.removeFromLeft (side);
    }

    const auto raiseBars = [this]
    {
        if (expressionStrip_.isVisible())
        {
            // 오른쪽 가장자리 (오른손), 위 막대 아래부터 아래 막대 위까지 트랙 · 패널 위에 덮는다
            auto m = middleArea();
            expressionStrip_.setBounds (m.removeFromRight (ExpressionStrip::width));
        }
        if (home_ != nullptr)
            home_->setBounds (getLocalBounds());
        ripple_.setBounds (getLocalBounds());

        // 밀려 들어오는 칸이 가장자리 막대 위로 지나가지 않게 막대를 그 위에 둔다. 아래 것부터 위로:
        // 옆 칸 → 막대 → 뜬 창 → 첫 화면 → 시트 → 물결.
        // 앞으로 꺼낼 때마다 그 부품 전체를 다시 그리므로, 순서가 이미 맞으면 건드리지 않는다
        std::vector<juce::Component*> order { &browser_, &inspectorView_ };
        if (chatView_ != nullptr)
            order.push_back (chatView_.get());
        order.insert (order.end(), { &thumbBar_, &thumbStrip_ });
        if (expressionStrip_.isVisible())
            order.push_back (&expressionStrip_);
        order.push_back (&controlBar_.bottomRow());
        order.push_back (&viewBar_);
        order.push_back (&controlBar_);
        if (spliceWindow_ != nullptr)
        {
            spliceWindow_->keepInside();
            order.push_back (spliceWindow_.get());
        }
        if (home_ != nullptr)
            order.push_back (home_.get());
        if (overlay_ != nullptr)
            order.push_back (overlay_.get());
        order.push_back (&ripple_);

        // 트랙 · 아래 패널들은 모두 그 밑에
        int last = -1;
        for (juce::Component* c : { (juce::Component*) &tracks_, (juce::Component*) &editor_, (juce::Component*) &plugins_,
                                    (juce::Component*) &mixer_, (juce::Component*) &keyboard_ })
            last = juce::jmax (last, getIndexOfChildComponent (c));
        bool inOrder = true;
        for (auto* c : order)
        {
            const auto index = getIndexOfChildComponent (c);
            inOrder = inOrder && index > last;
            last = index;
        }
        if (! inOrder)
            for (auto* c : order)
                c->toFront (false);
    };

    if (solo)
    {
        thumbBar_.setVisible (false);
        thumbStrip_.setVisible (false);
        controlBar_.bottomRow().setVisible (false);
        plugins_.setBounds (getLocalBounds());
        raiseBars();
        return;
    }

    const auto handle = handleArea();
    if (handle.isEmpty())
    {
        tracks_.setBounds (r);
        raiseBars();
        return;
    }

    tracks_.setBounds (r.withBottom (handle.getY()));
    // 패널은 다 열렸을 때의 높이 그대로: 닫히는 동안에는 아래 막대 뒤로 내려간다
    const auto panelHeightFull = panelOpen_.get() > 0.0f && panelOpen_.get() < 1.0f
                                     ? juce::roundToInt ((float) (r.getBottom() - handle.getY()) / panelOpen_.get()) - handle.getHeight()
                                     : r.getBottom() - handle.getBottom();
    const auto panel = juce::Rectangle<int> (r.getX(), handle.getBottom(), r.getWidth(), juce::jmax (1, panelHeightFull));

    for (juce::Component* c : { (juce::Component*) &editor_, (juce::Component*) &plugins_, (juce::Component*) &mixer_, (juce::Component*) &keyboard_ })
        c->setBounds (panel);

    // 좁은 화면에서 옆 칸은 맨 위에 덮는다.
    raiseBars();
}

bool MainComponent::checkFirstUseNotices()
{
    if (! firstUseNoticesEnabled_ || overlay_ != nullptr || guide_ != nullptr || snackbar_.isVisible())
        return false; // 다른 화면 · 따라 하기 · 다른 알림이 먼저다
    std::vector<notices::Item> fresh;
    for (auto& item : notices::forSession (session_))
        if (! item.quiet && ! notices::seen (item.key))
            fresh.push_back (item);
    if (fresh.empty())
        return false;

    // 하던 일을 가로막지 않게 아래에 한 줄로 알린다. 글 전체는 누르면 열리고, 내보낼 때와 설정 → 정보에도 있다
    for (auto& i : fresh)
        notices::markSeen (i.key);
    auto line = ui::u8 ("처음 쓰는 악기예요: ") + fresh.front().title + " (" + fresh.front().licence + ")";
    if (fresh.size() > 1)
        line << ui::u8 (" 외 ") << (int) fresh.size() - 1 << ui::u8 ("개");
    snackbar_.show (line, ui::u8 ("고지 보기"), [safe = juce::Component::SafePointer<MainComponent> (this), fresh]
    {
        if (safe != nullptr)
            safe->showOverlay (std::make_unique<ui::Sheet> (ui::u8 ("악기 라이선스 고지"),
                                                            std::make_unique<notices::NoticePage> (fresh, ui::u8 ("만든 이가 정한 조건이에요. 이 악기로 만든 곡은 내 것이에요."))));
    });
    return true;
}

void MainComponent::raiseFloating()
{
    if (spliceWindow_ != nullptr)
    {
        spliceWindow_->keepInside();
        spliceWindow_->toFront (false);
    }
}

juce::Rectangle<int> MainComponent::floatingSpliceBounds() const
{
    // 아래 막대들 위, 엄지 반대쪽 아래 모서리. 폰은 가로를 거의 다 쓰고 높이는 절반 가까이.
    auto area = getLocalBounds().withTrimmedTop (ControlBar::heightFor (getWidth(), getHeight()))
                                .withTrimmedBottom (bottomRowHeight() + (railMode() ? 0 : ViewBar::heightFor (getHeight())))
                                .reduced (theme::space::s);
    if (getWidth() < 600)
        return area.removeFromBottom ((int) (area.getHeight() * 0.5f));
    const auto w = juce::jlimit (300, 440, (int) (getWidth() * 0.34f));
    const auto h = juce::jlimit (320, 600, (int) (area.getHeight() * 0.7f));
    // 엄지 막대가 오른쪽이면 창은 왼쪽에 (단추를 가리지 않게)
    auto box = area.removeFromBottom (h);
    return thumbWidth() > 0 && thumbOnRight() ? box.removeFromLeft (w) : box.removeFromRight (w);
}

void MainComponent::popOutSplice()
{
    auto& pane = browser_.splicePane();
    if (spliceWindow_ != nullptr || pane.getParentComponent() != &browser_)
        return;
    const auto from = getLocalArea (&browser_, pane.getBounds());
    spliceWindow_ = std::make_unique<ui::FloatingWindow> ("Splice");
    spliceWindow_->onDock = [this] { dockSplice(); };
    addChildComponent (*spliceWindow_);
    pane.setFloating (true);
    spliceWindow_->setContent (&pane);
    browser_.refreshTab();
    // 좁은 화면은 브라우저 칸을 닫아 타임라인이 보이게 (큰 화면은 그대로)
    if (getWidth() < 700)
        showSide (Side::none);
    spliceWindow_->open (from, floatingSpliceBounds());
    raiseFloating();
}

void MainComponent::dockSplice()
{
    if (spliceWindow_ == nullptr || spliceWindow_->animating())
        return;
    // 브라우저의 Splice 자리로 날아가 돌아간다
    if (side_ != Side::browser)
        showSide (Side::browser);
    browser_.showSplice();
    const auto target = getLocalArea (&browser_, browser_.getLocalBounds().reduced (10, 90));
    juce::Component::SafePointer<MainComponent> safe (this);
    spliceWindow_->close (target, [safe]
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (safe == nullptr || safe->spliceWindow_ == nullptr)
                return;
            safe->spliceWindow_->setContent (nullptr);
            safe->browser_.reclaimSplice();
            safe->spliceWindow_.reset();
        });
    });
}

void MainComponent::paintOverChildren (juce::Graphics&)
{
    perf::Log::get().frameEnd();
    if (perf::Log::get().frames == 1)
        stalltrace::mark ("first frame drawn");
}

void MainComponent::paint (juce::Graphics& g)
{
    perf::Log::get().frameBegin();
    {
        const auto clip = g.getClipBounds();
        auto& ctx = perf::Log::get().frameContext;
        ctx.clear();
        ctx << getWidth() << "x" << getHeight() << " clip " << clip.getWidth() << "x" << clip.getHeight()
            << " panel " << (int) panel_ << " side " << (int) side_ << (overlay_ != nullptr ? " overlay" : "");
    }
    g.fillAll (theme::background);

    if (auto handle = handleArea(); panel_ != Panel::none && ! handle.isEmpty())
    {
        // 크기 조절 손잡이: 얇은 막대 + 가운데 작은 손잡이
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
        // 지금 보이는 높이에서부터 (화면이 낮거나 믹서면 정한 몫보다 크게 떠 있다)
        dragStartFraction_ = (float) (middleArea().getBottom() - handleArea().getBottom()) / (float) juce::jmax (1, middleArea().getHeight());
        return;
    }

    if (e.eventComponent == &tracks_ || tracks_.isParentOf (e.eventComponent))
        lastArea_ = Area::arrange;
    else if (e.eventComponent == &editor_ || editor_.isParentOf (e.eventComponent))
        lastArea_ = Area::editor;

    if (! hasKeyboardFocus (true))
        grabKeyboardFocus();
}

void MainComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    // 손잡이를 두 번 누르면 아래 영역을 접는다 (폰에서 트랙을 넓게 보려고). 다시 열기는 아래 막대 버튼으로.
    if (e.eventComponent == this && handleArea().expanded (0, 10).contains (e.getPosition()))
    {
        draggingHandle_ = false;
        haptics::tick();
        hidePanel();
    }
}

void MainComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (e.eventComponent != this || ! draggingHandle_)
        return;

    const auto available = (float) middleArea().getHeight();
    const auto f = dragStartFraction_ - (float) e.getDistanceFromDragStartY() / available;

    // 끝까지 내리면 닫는다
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
    // 손잡이를 톡 = 최대화 ↔ 원래 크기
    if (e.eventComponent == this && draggingHandle_ && ! e.mouseWasDraggedSinceMouseDown())
        setMaximized (! maximized_);

    draggingHandle_ = false;
}

} // namespace pd

namespace pd
{
void MainComponent::showClipTempo (te::AudioClipBase& clip)
{
    const auto guess = session_.detectClipTempo (clip);
    if (! guess.found())
    {
        snackbar_.show (ui::u8 ("빠르기를 찾지 못했어요 (박이 뚜렷한 소리가 아니에요)"));
        return;
    }
    const auto id = clip.itemID;
    const auto text = [] (double b) { return juce::String (b, std::abs (b - std::round (b)) < 0.01 ? 0 : 1) + " BPM"; };
    juce::PopupMenu m;
    m.addSectionHeader (ui::u8 ("이 소리: 약 ") + text (guess.bpm) + (guess.confidence < 0.35f ? ui::u8 (" (확실하지 않아요)") : juce::String()));
    juce::Component::SafePointer<MainComponent> safe (this);
    const auto apply = [safe, id] (double bpm, bool project)
    {
        if (safe == nullptr)
            return;
        if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (safe->session_.edit(), id)))
            safe->session_.applyClipTempo (*c, bpm, project);
    };
    for (auto bpm : { guess.bpm, guess.bpm * 0.5, guess.bpm * 2.0 })
    {
        if (bpm < 40.0 || bpm > 260.0)
            continue;
        const auto main = bpm == guess.bpm;
        juce::PopupMenu sub;
        sub.addItem (ui::u8 ("프로젝트 템포를 ") + text (bpm) + ui::u8 (" 으로 (리전은 그대로 들린다)"), [apply, bpm] { apply (bpm, true); });
        sub.addItem (ui::u8 ("리전이 지금 템포 ") + text (session_.bpm()) + ui::u8 (" 를 따라가게"), [apply, bpm] { apply (bpm, false); });
        if (main)
        {
            m.addItem (ui::u8 ("프로젝트 템포를 ") + text (bpm) + ui::u8 (" 으로"), [apply, bpm] { apply (bpm, true); });
            m.addItem (ui::u8 ("리전이 지금 템포 ") + text (session_.bpm()) + ui::u8 (" 를 따라가게"), [apply, bpm] { apply (bpm, false); });
        }
        else
            m.addSubMenu (ui::u8 ("사실은 ") + text (bpm) + ui::u8 (" 이면"), sub);
    }
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&tracks_.arrange()).withStandardItemHeight (theme::size::row));
}
} // namespace pd
