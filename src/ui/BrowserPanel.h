#pragma once
#include "UrlStream.h"
#include "../engine/PerfLog.h"
#include "../bridge/RuntimeSetup.h"
#include "SampleBrowser.h"
#include "SplicePane.h"
#include "SoundMenu.h"
#include "SoundPreview.h"
#include "Haptics.h"
#include "AppSettings.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/PluginCatalog.h"
#include "../engine/PluginTags.h"
#include "../engine/Presets.h"
#include "../engine/PresetCatalog.h"
#include "../engine/Session.h"
#include "../engine/TrackSets.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/AddOn.h"
#include "../bridge/Bridge.h"
#include "../Edition.h"
#include "Widgets.h"

namespace pd
{


/** 브라우저: 악기 · 이펙트 · 샘플 목록.
    톡 누르면 선택한 트랙에 넣고, 오른쪽 + 를 누르면 그 악기로 새 트랙을 만든다. */
class BrowserPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit BrowserPanel (Session& s) : session_ (s)
    {
        // Windows 런타임 받기 상태가 바뀌면 목록을 새로 (받는 중에는 1초에 한 번만)
        setupChanged_ = [this]
        {
            const auto st = bridge::setup::status();
            const auto now = juce::Time::getMillisecondCounter();
            if (st.stage == lastSetupStage_ && now - lastSetupRebuild_ < 1000)
                return;
            lastSetupStage_ = st.stage;
            lastSetupRebuild_ = now;
            if (isShowing())
                rebuildRows();
        };
        bridge::setup::addListener (&setupChanged_);
        for (auto* b : { &instruments_, &effects_, &presetsTab_, &samplesTab_ })
        {
            addAndMakeVisible (*b);
            b->setRadioGroupId (4001);
            b->setClickingTogglesState (true);
            b->setWantsKeyboardFocus (false);
            b->onClick = [this] { showTab(); };
        }
        instruments_.setToggleState (true, juce::dontSendNotification);

        // 찾기: 이름뿐 아니라 쓰임새·분류·만든 곳으로도 (한국어·영어 둘 다)
        addAndMakeVisible (search_);
        search_.setTextToShowWhenEmpty (juce::String::fromUTF8 ("찾기 (예: 보컬 리버브, 따뜻하게, piano)"), theme::textDim);
        search_.setFont (theme::font (14.0f));
        search_.setJustification (juce::Justification::centredLeft);
        search_.setIndents (12, 0);
        search_.onTextChange = [this] { rebuildRows(); };
        search_.onEscapeKey = [this] { search_.clear(); rebuildRows(); };
        addAndMakeVisible (chipsView_);
        chipsView_.setViewedComponent (&chipsContent_, false);
        chipsView_.setScrollBarsShown (false, false, false, true);
        chipsView_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);

        addChildComponent (samples_);
        samples_.onNotice = [this] (const juce::String& t) { if (onNotice) onNotice (t); };

        // 샘플 탭 안의 출처: 내 샘플 | Splice (마지막에 본 쪽을 기억)
        for (auto* b : { &mySamples_, &spliceSource_ })
        {
            addChildComponent (*b);
            b->setRadioGroupId (4002);
            b->setClickingTogglesState (true);
            b->setWantsKeyboardFocus (false);
            b->onClick = [this] { settings::setFlag ("sampleSourceSplice", spliceSource_.getToggleState()); showTab(); };
        }
        mySamples_.setConnectedEdges (juce::Button::ConnectedOnRight);
        spliceSource_.setConnectedEdges (juce::Button::ConnectedOnLeft);
        (settings::flag ("sampleSourceSplice") ? spliceSource_ : mySamples_).setToggleState (true, juce::dontSendNotification);
        addChildComponent (splice_);
        splice_.onNotice = [this] (const juce::String& t) { if (onNotice) onNotice (t); };
        bringSpliceBack_.setButtonText (juce::String::fromUTF8 ("Splice 창을 여기로 가져오기"));
        ui::style (bringSpliceBack_, ui::Variant::secondary);
        bringSpliceBack_.onClick = [this] { if (splice_.onDock) splice_.onDock(); };
        addChildComponent (bringSpliceBack_);

        addAndMakeVisible (list_);
        list_.setModel (this);
        list_.setRowHeight (52);
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);
        rebuildRows();
        updateChips();
    }

    /** 고른 트랙·열린 플러그인이 바뀌었을 때 (프리셋 탭이면 다시 채운다). */
    void focusChanged()
    {
        if (presetsTab_.getToggleState() && isShowing())
            rebuildRows();
    }

    ~BrowserPanel() override
    {
        bridge::setup::removeListener (&setupChanged_);
        if (scanThread_ != nullptr)
            scanThread_->stopThread (120000);
    }

    /** 화면 아래 알림 (샘플을 넣었을 때 등). */
    std::function<void (const juce::String&)> onNotice;
    SampleBrowser& sampleBrowser() { return samples_; }
    SplicePane& splicePane() { return splice_; }
    /** 샘플 탭의 Splice 쪽으로 (시험·단축용). */
    void showSplice() { samplesTab_.setToggleState (true, juce::dontSendNotification); spliceSource_.setToggleState (true, juce::sendNotificationSync); showTab(); }
    bool showingSplice() const { return samplesTab_.getToggleState() && spliceSource_.getToggleState(); }
    juce::Button& spliceSourceButton() { return spliceSource_; }
    juce::Button& mySamplesButton() { return mySamples_; }
    /** 끌어 온 줄을 트랙에 놓았다: 그 트랙을 고르고 톡 누른 것처럼 넣는다 (target이 없으면 새 트랙). */
    bool performRowDrop (const juce::var& description, te::AudioTrack* target)
    {
        const auto index = sampledrag::rowIndexOf (description);
        if (! juce::isPositiveAndBelow (index, (int) rows_.size()) || rows_[(size_t) index].title != sampledrag::rowTitleOf (description))
            return false;
        const auto r = rows_[(size_t) index]; // 넣으면 목록이 다시 만들어질 수 있어 복사해 둔다
        if (target != nullptr && r.apply != nullptr)
        {
            session_.select (target, nullptr);
            r.apply();
            return true;
        }
        if (r.addTrack != nullptr)
        {
            r.addTrack();
            return true;
        }
        if (r.apply != nullptr && session_.selectedTrack() != nullptr)
        {
            r.apply();
            return true;
        }
        return false;
    }
    sampledrag::ListDragStarter& rowDragStarter() { return rowDrag_; }
    /** 줄을 눌렀을 때와 같다 (더하기 · 별 말고 줄 본문). 시험용. */
    void tapRowForTesting (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) rows_.size()) || rows_[(size_t) i].header || rows_[(size_t) i].apply == nullptr)
            return;
        const auto preview = rows_[(size_t) i].preview;
        const auto apply = rows_[(size_t) i].apply; // 하는 일이 목록을 다시 만들어도 괜찮게 베껴 두고 부른다
        apply();
        if (preview)
            previewSound();
    }
    bool rowPreviewsForTesting (int i) const { return juce::isPositiveAndBelow (i, (int) rows_.size()) && rows_[(size_t) i].preview; }
    int rowCountForTesting() const { return (int) rows_.size(); }
    juce::String rowTitleAt (int i) const { return juce::isPositiveAndBelow (i, (int) rows_.size()) ? rows_[(size_t) i].title : juce::String(); }

    /** Splice가 작은 창으로 나간 뒤 탭을 다시 맞춘다. */
    void refreshTab() { showTab(); }
    /** 작은 창에 가 있던 Splice를 다시 받는다. */
    void reclaimSplice()
    {
        addChildComponent (splice_);
        splice_.setFloating (false);
        showTab();
    }
    /** 샘플 탭으로 (시험·단축용). */
    void showSamples() { samplesTab_.setToggleState (true, juce::sendNotificationSync); showTab(); }
    /** 프리셋 탭: 지금 보고 있는 플러그인(없으면 고른 트랙의 악기)의 프리셋. */
    void showPresets() { presetsTab_.setToggleState (true, juce::sendNotificationSync); showTab(); }
    bool showingPresets() const { return presetsTab_.getToggleState(); }
    /** 지금 보고 있는 플러그인 (MainComponent가 정한다: 열린 플러그인 화면, 없으면 고른 트랙의 악기). */
    std::function<te::Plugin*()> focusedPlugin;
    juce::TextEditor& searchBox() { return search_; }
    /** 시험용: 칩을 누른 것처럼 (같은 칩을 다시 누르면 꺼진다) */
    void toggleTag (const juce::String& tag) { activeTag_ = activeTag_ == tag ? juce::String() : tag; updateChips(); rebuildRows(); }
    juce::String activeTag() const { return activeTag_; }
    void showInstruments() { instruments_.setToggleState (true, juce::sendNotificationSync); showTab(); }

    /** 이펙트를 넣었을 때 (Plug-ins 영역을 열 수 있게). */
    std::function<void()> onEffectAdded;
    /** '플러그인 추가…' (MainComponent가 시트를 연다). */
    std::function<void()> onAddPlugins;
    /** 방금 설치한 플러그인을 다 찾았을 때 (MainComponent 가 새 트랙에 넣는다). */
    std::function<void (const juce::Array<juce::PluginDescription>&)> onPluginsReady;
    /** 받아 온 플러그인이 바뀐 뒤: 기본 런타임으로 다시 검사한다.
        fresh = 방금 설치한 자리들. 있으면 검사가 끝난 뒤 새로 생긴 플러그인을 onPluginsReady 로 알린다. */
    void rescanAfterImport (const juce::Array<juce::File>& fresh = {})
    {
        fresh_.addArray (fresh);
        if (isScanning())
        {
            rescanAgain_ = true; // 지금 검사가 끝나면 한 번 더 (방금 설치한 것이 빠지지 않게)
            return;
        }
        knownBefore_.clear();
        for (const auto& d : bridge::knownBridgedPlugins (session_.engine()))
            knownBefore_.add (d.fileOrIdentifier);
        // 쓸 수 있는 런타임 모두 (이 기기용과 Windows용이 다 있으면 둘 다 검사해야 받은 것이 다 보인다)
        std::vector<ScanJob> jobs;
        for (auto& r : bridge::findRuntimes())
            if (r.isAvailable())
                jobs.push_back ({ r, r.pluginFolders });
        startScan (std::move (jobs));
        rebuildRows();
    }
    /** 플러그인을 열지 못했을 때 보여 줄 말 (기본: 알림 창). */
    std::function<void (const juce::String&)> onError;

    /** 브리지 런타임으로 폴더를 검사한다. 끝날 때까지 기다린다 (테스트·작은 폴더용). */
    bridge::ScanResult scanNow (const bridge::Runtime& r, const juce::File& folder)
    {
        auto result = bridge::scan (session_.engine(), r, folder);
        lastScanMessage_ = scanSummary (result);
        rebuildRows();
        return result;
    }

    /** 뒤에서 검사하고 끝나면 목록을 고친다. */
    void startScan (const bridge::Runtime& r, juce::Array<juce::File> folders)
    {
        startScan ({ { r, std::move (folders) } });
    }

    struct ScanJob
    {
        bridge::Runtime runtime;
        juce::Array<juce::File> folders;
    };

    void startScan (std::vector<ScanJob> jobs)
    {
        if (jobs.empty() || (scanThread_ != nullptr && scanThread_->isThreadRunning()))
            return;

        scanThread_ = std::make_unique<ScanThread> (session_.engine(), std::move (jobs),
            [safe = juce::Component::SafePointer<BrowserPanel> (this)] (bridge::ScanResult result)
            {
                if (safe != nullptr)
                {
                    safe->lastScanMessage_ = safe->scanSummary (result);
                    safe->rebuildRows();
                    juce::MessageManager::callAsync ([safe, result] { if (safe != nullptr) safe->scanFinished (result); });
                }
            });
        scanThread_->startThread();
        rebuildRows();
    }

    bool isScanning() const { return scanThread_ != nullptr && scanThread_->isThreadRunning(); }
    const juce::String& lastScanMessage() const { return lastScanMessage_; }

    struct Row
    {
        bool header = false;
        juce::String title, subtitle;
        std::function<void()> apply, addTrack;
        int hidden = 0;      // 접힌 섹션 머리: 숨긴 항목 수
        juce::StringArray tags = {}; // 쓰임새 꼬리표 (찾기·칩)
        bool ticked = false;         // 프리셋 탭: 지금 불러온 것
        juce::String key = {};       // 즐겨찾기 열쇠 (없으면 별이 없다)
        bool preview = false;        // 고르면 그 소리로 짧게 들려준다 (악기 · 프리셋)
    };

    /** 섹션 머리를 톡 = 그 섹션 접기 ↔ 펴기 (기기에 기억). */
    void toggleSection (const juce::String& title)
    {
        settings::setFolded ("browser." + title, ! settings::folded ("browser." + title));
        haptics::tick();
        rebuildRows();
    }

    /** 악기 · 프리셋을 고르면 그 소리로 짧게 들려준다. */
    void previewSound() { preview_.play(); }
    int previewsPlayed() const { return preview_.played(); }

    /** 즐겨찾기 넣기 · 빼기 (별 단추) */
    void toggleFavorite (const juce::String& key)
    {
        settings::setFavorite (key, ! settings::isFavorite (key));
        haptics::tick();
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<BrowserPanel> (this)] { if (safe != nullptr) safe->rebuildRows(); });
    }

    int numRows() const { return (int) rows_.size(); }
    const Row& row (int i) const { return rows_[(size_t) i]; }
    void showInstruments (bool instruments)
    {
        (instruments ? instruments_ : effects_).setToggleState (true, juce::sendNotificationSync);
    }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("browser.paint");
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());
        g.setColour (theme::text);
        g.setFont (theme::font (17.0f, true));
        g.drawText (juce::String::fromUTF8 ("브라우저"), getLocalBounds().reduced (14, 0).removeFromTop (42), juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedRight (2).reduced (10, 0);
        r.removeFromTop (42);
        auto tabs = r.removeFromTop (theme::density::pick (40, 34));
        list_.setRowHeight (theme::density::pick (52, 42));
        const auto tw = (tabs.getWidth() - 3 * 4) / 4;
        for (auto* b : { &instruments_, &effects_, &presetsTab_ })
        {
            b->setBounds (tabs.removeFromLeft (tw));
            tabs.removeFromLeft (4);
        }
        samplesTab_.setBounds (tabs);
        r.removeFromTop (8);
        if (samplesTab_.getToggleState())
        {
            auto src = r.removeFromTop (theme::density::pick (40, 32));
            mySamples_.setBounds (src.removeFromLeft (src.getWidth() / 2));
            spliceSource_.setBounds (src);
            r.removeFromTop (6);
        }
        samples_.setBounds (r.withTrimmedBottom (8));
        if (splice_.getParentComponent() == this)
            splice_.setBounds (r.withTrimmedBottom (8));
        bringSpliceBack_.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth() - 24, 280), 44));

        const auto listMode = ! samplesTab_.getToggleState();
        search_.setVisible (listMode);
        chipsView_.setVisible (listMode && ! chips_.empty());
        if (listMode)
        {
            search_.setBounds (r.removeFromTop (theme::density::pick (40, 34)));
            r.removeFromTop (6);
            if (! chips_.empty())
            {
                chipsView_.setBounds (r.removeFromTop (theme::density::pick (40, 36)));
                layoutChips();
                r.removeFromTop (4);
            }
        }
        list_.setBounds (r);
    }

    /** 다른 프로젝트를 열었다: 프리셋 목록은 그 프로젝트의 플러그인 것이다 */
    void projectReplaced()
    {
        if (presetsTab_.getToggleState())
            rebuildRows();
    }

private:
    /** 세트: 쓰임새를 고르면 이펙트를 한 번에 */
    void addSetRows()
    {
        juce::String last;
        for (const auto& set : sets::all())
        {
            const auto group = juce::String::fromUTF8 ("세트 · ") + juce::String::fromUTF8 (set.group);
            if (group != last)
                rows_.push_back ({ true, last = group, {}, {}, {} });
            rows_.push_back ({ false, juce::String::fromUTF8 (set.name), juce::String::fromUTF8 (set.what),
                               [this, &set]
                               {
                                   auto* t = session_.selectedTrack();
                                   if (t == nullptr)
                                       return;
                                   sets::apply (session_, *t, set);
                                   if (onEffectAdded)
                                       onEffectAdded();
                                   if (session_.onRemoved) // '되돌리기' 가 붙은 알림
                                       session_.onRemoved (juce::String::fromUTF8 ("‘") + juce::String::fromUTF8 (set.name) + juce::String::fromUTF8 ("’ 세트를 넣었어요"));
                               },
                               {} });
            rows_.back().tags = juce::StringArray { juce::String::fromUTF8 ("세트"), juce::String::fromUTF8 (set.group) };
            rows_.back().key = "set:" + juce::String::fromUTF8 (set.name);
        }
    }

    void rebuildRows()
    {
    PD_PERF ("browser.rebuildRows");
        rows_.clear();

        if (instruments_.getToggleState())
        {
            addSoundRows();
            rows_.push_back ({ true, juce::String::fromUTF8 ("내장 신스 · 4OSC"), {}, {}, {} });
            for (int i = 0; i < numPresets; ++i)
            {
                const auto p = (InstrumentPreset) i;
                rows_.push_back ({ false, presetName (p), "Tracktion 4OSC",
                                   [this, p]
                                   {
                                       if (auto* t = session_.selectedTrack())
                                       {
                                           session_.applyPreset (*t, p);
                                       }
                                   },
                                   [this, p] { session_.addInstrumentTrack (p); } });
                rows_.back().tags = tags::tagsFor ("4osc:" + presetName (p));
                rows_.back().key = "4osc:" + presetName (p);
                rows_.back().preview = true;
            }

            for (const auto ours : { true, false })
            {
                rows_.push_back ({ true, juce::String::fromUTF8 (ours ? "Pulse 악기" : "다른 곳에서 만든 신스 (오픈소스)"), {}, {}, {} });
                for (auto& b : builtInPlugins())
                {
                    if (! b.isInstrument || b.ours() != ours)
                        continue;

                    rows_.push_back ({ false, b.name, b.line(),
                                       [this, id = b.id]
                                       {
                                           if (auto* t = session_.selectedTrack())
                                               session_.setBuiltInInstrument (*t, id);
                                       },
                                       [this, id = b.id] { session_.addBuiltInTrack (id); } });
                    rows_.back().tags = tags::tagsFor (b.id);
                    rows_.back().key = "builtin:" + b.id;
                    rows_.back().preview = true;
                }
            }

            addBridgeRows (true);
        }
        else if (presetsTab_.getToggleState())
        {
            buildPresetRows();
        }
        else
        {
            // 우리 것을 먼저, 그 다음은 분류별로: 엔진 이펙트(Tracktion·Airwindows)와 같은 분류의 내장 오픈소스 이펙트(mda 등)
            const auto pulse = juce::String::fromUTF8 ("Pulse 이펙트");
            juce::StringArray categories { pulse };
            std::map<juce::String, std::vector<Row>> byCategory;
            for (const auto& e : builtInEffects())
            {
                const auto cat = juce::String::fromUTF8 (e.category);
                categories.addIfNotAlreadyThere (cat);
                byCategory[cat].push_back ({ false, e.name, e.source,
                                             [this, type = juce::String (e.type)]
                                             {
                                                 if (auto* t = session_.selectedTrack())
                                                     if (session_.addEffect (*t, type) != nullptr)
                                                     {
                                                         settings::noteRecentEffect ("type:" + type);
                                                         if (onEffectAdded)
                                                             onEffectAdded();
                                                     }
                                             },
                                             {} });
                byCategory[cat].back().tags = tags::tagsFor (e.type);
                byCategory[cat].back().key = "type:" + juce::String (e.type);
            }
            auto all = ourEffects();
            for (const auto& b : builtInPlugins())
                if (! b.isInstrument && std::find (all.begin(), all.end(), &b) == all.end())
                    all.push_back (&b);
            for (const auto* p : all)
            {
                const auto& b = *p;
                const auto cat = b.ours() ? pulse : b.category.isNotEmpty() ? b.category : juce::String::fromUTF8 ("기타");
                categories.addIfNotAlreadyThere (cat);
                byCategory[cat].push_back ({ false, b.name, b.line(),
                                             [this, desc = describe (b), id = b.id]
                                             {
                                                 if (auto* t = session_.selectedTrack())
                                                 {
                                                     if (session_.addEffectPlugin (*t, desc) == nullptr)
                                                         showError (desc.name, session_.lastPluginError());
                                                     else
                                                     {
                                                         settings::noteRecentEffect ("builtin:" + id);
                                                         if (onEffectAdded)
                                                             onEffectAdded();
                                                     }
                                                 }
                                             },
                                             {} });
                byCategory[cat].back().tags = tags::tagsFor (b.id);
                byCategory[cat].back().key = "builtin:" + b.id;
            }
            for (const auto& cat : categories)
            {
                rows_.push_back ({ true, cat, {}, {}, {} });
                for (auto& r : byCategory[cat])
                    rows_.push_back (r);
                if (cat == pulse)
                    addSetRows();
            }

            addBridgeRows (false);
        }

        // 즐겨찾기: 별 표시한 것을 맨 위에 한 번 더 (넣은 순서대로)
        if (! presetsTab_.getToggleState())
        {
            std::vector<Row> favs;
            for (const auto& key : settings::favorites())
                for (const auto& r : rows_)
                    if (! r.header && r.key == key)
                    {
                        favs.push_back (r);
                        break;
                    }
            if (! favs.empty())
            {
                favs.insert (favs.begin(), Row { true, juce::String::fromUTF8 ("즐겨찾기"), {}, {}, {} });
                rows_.insert (rows_.begin(), favs.begin(), favs.end());
            }
        }

        // 찾기·칩: 이름·설명·꼬리표로 거르고, 맞는 것이 없는 섹션은 뺀다 (이때는 접기를 무시)
        const auto query = search_.getText().trim();
        if (query.isNotEmpty() || activeTag_.isNotEmpty())
        {
            std::vector<Row> filtered;
            Row header;
            bool headerPending = false;
            for (auto& r : rows_)
            {
                if (r.header)
                {
                    header = r;
                    headerPending = true;
                    continue;
                }
                const auto text = r.title + " " + r.subtitle + " " + header.title + " " + r.tags.joinIntoString (" ");
                const auto tagOk = activeTag_.isEmpty() || r.tags.contains (activeTag_) || tags::matches (activeTag_, text);
                if (r.apply == nullptr || ! tagOk || (query.isNotEmpty() && ! tags::matches (query, text)))
                    continue;
                if (headerPending)
                {
                    filtered.push_back (header);
                    headerPending = false;
                }
                filtered.push_back (r);
            }
            rows_ = std::move (filtered);
            list_.updateContent();
            list_.repaint();
            return;
        }

        // 접힌 섹션의 항목은 빼고, 머리에 숨긴 개수를 적는다
        std::vector<Row> shown;
        bool folded = false;
        for (auto& r : rows_)
        {
            if (r.header)
            {
                folded = settings::folded ("browser." + r.title);
                shown.push_back (r);
                continue;
            }
            if (folded)
                ++shown.back().hidden;
            else
                shown.push_back (r);
        }
        rows_ = std::move (shown);

        list_.updateContent();
        list_.repaint();
    }

    /** 순정 소리: 갈래마다 한 섹션. 드럼은 녹음한 킷 · 전자 킷 */
    void addSoundRows()
    {
        const auto& bank = sounds::PatchBank::get();
        const auto* track = session_.selectedTrack();
        const auto now = track != nullptr ? session_.sound (*session_.selectedTrack()) : juce::String();
        for (const auto& c : bank.categories())
        {
            rows_.push_back ({ true, c.name, {}, {}, {} });
            for (const auto& p : bank.patches())
            {
                if (p.category != c.id)
                    continue;
                rows_.push_back ({ false, p.name, p.about,
                                   [this, id = p.id]
                                   {
                                       if (auto* t = session_.selectedTrack())
                                       {
                                           session_.setSound (*t, id);
                                           soundChosen();
                                       }
                                   },
                                   [this, id = p.id] { session_.addSoundTrack (id); } });
                auto& row = rows_.back();
                row.tags = p.tags;
                row.tags.add (c.name);
                row.key = "sound:" + p.id;
                row.ticked = p.id == now;
                row.preview = true;
            }
        }
        rows_.push_back ({ true, juce::String::fromUTF8 ("드럼 킷"), {}, {}, {} });
        const auto kitNow = track != nullptr ? session_.drumKit (*session_.selectedTrack()) : juce::String();
        for (const auto& k : drums::PulseDrumsProcessor::presets())
        {
            const auto id = juce::String::fromUTF8 (k.id);
            if (id.startsWith ("synth"))
                continue; // 예전 합성 킷은 프리셋 목록에만
            rows_.push_back ({ false, juce::String::fromUTF8 (k.name) + juce::String::fromUTF8 (" 킷"),
                               drums::PulseDrumsProcessor::isRecorded (id) ? juce::String::fromUTF8 ("녹음한 진짜 드럼") : juce::String::fromUTF8 ("전자 드럼"),
                               [this, id]
                               {
                                   if (auto* t = session_.selectedTrack())
                                   {
                                       applySound (session_, *t, "kit:" + id);
                                       soundChosen();
                                   }
                               },
                               [this, id, name = juce::String::fromUTF8 (k.name)] { addTrackWithSound (session_, "kit:" + id, name + juce::String::fromUTF8 (" 킷")); } });
            auto& row = rows_.back();
            row.tags = tags::split ("드럼,drum,kit,킷");
            row.key = "kit:" + id;
            row.ticked = id == kitNow;
            row.preview = true;
        }
    }

    /** 고른 줄의 표시를 옮긴다 (목록을 만든 줄의 일이 끝난 뒤에) */
    void soundChosen()
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<BrowserPanel> (this)]
        {
            if (safe != nullptr && safe->instruments_.getToggleState())
                safe->rebuildRows();
        });
    }

    /** 브리지 (다른 OS용 플러그인) 항목: 런타임 상태, 검사 버튼, 찾은 플러그인들. */
    /** 브리지 플러그인은 뒤에서 뜬다: 기다리는 동안 무엇을 하는지 알린다 */
    void noticeLoading (const juce::PluginDescription& d)
    {
        if (bridge::BridgeFormat::loadingCount.load() > 0 && onNotice)
            onNotice (d.name + juce::String::fromUTF8 (" 띄우는 중… Windows 플러그인은 처음 한 번 몇 분 걸릴 수 있어요. 그동안 다른 작업을 해도 돼요"));
    }

    void addBridgeRows (bool instruments)
    {
        const auto runtimes = bridge::findRuntimes();
        const auto known = bridge::knownBridgedPlugins (session_.engine());

        rows_.push_back ({ true, instruments ? juce::String::fromUTF8 ("VST3 (브리지)") : juce::String::fromUTF8 ("VST3 이펙트 (브리지)"), {}, {}, {} });

       #if JUCE_ANDROID
        if (instruments && edition::windowsHere)
        {
            // Windows 플러그인용 런타임은 앱이 뒤에서 받아 미리 깔아 둔다 (RuntimeSetup). 여기서 상태를 보고, 멈췄으면 다시 시킨다
            using bridge::setup::Stage;
            const auto st = bridge::setup::status();
            const auto busy = st.stage == Stage::checking || st.stage == Stage::downloading || st.stage == Stage::installing || st.stage == Stage::preparing;
            const auto title = st.stage == Stage::ready ? juce::String::fromUTF8 ("Windows 플러그인 준비됨")
                             : busy ? juce::String::fromUTF8 ("Windows 플러그인 준비 중")
                                    : juce::String::fromUTF8 ("Windows 플러그인 준비하기");
            rows_.push_back ({ false, title, bridge::setup::describe (st),
                               busy || st.stage == Stage::ready ? std::function<void()>() : [] { bridge::setup::start (true); }, {} });
        }
       #endif

        for (const auto& d : known)
        {
            if (d.isInstrument != instruments)
                continue;

            juce::String runtimeId;
            juce::File file;
            bridge::parseIdentifier (d.fileOrIdentifier, runtimeId, file);
            juce::String where = runtimeId;
            for (const auto& r : runtimes)
                if (r.id == runtimeId)
                    where = r.name;

            Row row { false, d.name, d.manufacturerName + juce::String::fromUTF8 (" · ") + where, {}, {} };
            row.tags = juce::StringArray::fromTokens (d.category, "|", {});
            row.key = "bridge:" + d.fileOrIdentifier;
            if (instruments)
            {
                row.apply = [this, d]
                {
                    if (auto* t = session_.selectedTrack())
                    {
                        if (! session_.setInstrumentPlugin (*t, d))
                            showError (d.name, session_.lastPluginError());
                        else
                            noticeLoading (d);
                    }
                };
                row.addTrack = [this, d]
                {
                    if (session_.addPluginTrack (d) == nullptr)
                        showError (d.name, session_.lastPluginError());
                    else
                        noticeLoading (d);
                };
            }
            else
            {
                row.apply = [this, d]
                {
                    if (auto* t = session_.selectedTrack())
                    {
                        if (session_.addEffectPlugin (*t, d) == nullptr)
                            showError (d.name, session_.lastPluginError());
                        else
                        {
                            noticeLoading (d);
                            if (onEffectAdded)
                                onEffectAdded();
                        }
                    }
                };
            }
            rows_.push_back (row);
        }

        if (! instruments)
            return;

        // 런타임마다: 쓸 수 있으면 검사 버튼, 아니면 이유
        for (const auto& r : runtimes)
        {
            if (! r.isAvailable())
            {
                rows_.push_back ({ false, r.name, r.problem, {}, {} });
                continue;
            }

            if (r.isRemote())
            {
                rows_.push_back ({ false, r.name + juce::String::fromUTF8 (" 목록 받기"),
                                   pcMessage_.isNotEmpty() ? pcMessage_ : juce::String::fromUTF8 ("PC에 있는 플러그인 (iLok 등 포함)을 가져와요"),
                                   [this] { fetchPcPlugins(); }, {} });
                continue;
            }

            if (isScanning())
            {
                rows_.push_back ({ false, r.name, juce::String::fromUTF8 ("검사 중…"), {}, {} });
                continue;
            }

            juce::StringArray folderNames;
            for (const auto& f : r.pluginFolders)
                folderNames.add (f.getFullPathName());

            rows_.push_back ({ false, r.name + juce::String::fromUTF8 (" 검사"),
                               lastScanMessage_.isNotEmpty() ? lastScanMessage_ : folderNames.joinIntoString (", "),
                               [this, r] { startScan (r, r.pluginFolders); }, {} });
            rows_.push_back ({ false, r.name + juce::String::fromUTF8 (" 폴더 고르기…"), juce::String::fromUTF8 ("다른 곳에 둔 VST3"),
                               [this, r] { chooseFolder (r); }, {} });
        }

        rows_.push_back ({ false, juce::String::fromUTF8 ("PC 브리지 연결…"), juce::String::fromUTF8 ("같은 Wi-Fi의 PC에서 플러그인 돌리기 (iLok·NI·Waves 등)"),
                           [this] { if (onPcBridge) onPcBridge(); }, {} });
        if (! edition::windowsHere)
        {
            addAddOnRows();
            return;
        }
        rows_.push_back ({ false, juce::String::fromUTF8 ("플러그인 추가…"), juce::String::fromUTF8 (".vst3 · .zip · .dll 파일을 앱 안으로 받기"),
                           [this] { if (onAddPlugins) onAddPlugins(); }, {} });
        rows_.push_back ({ false, installing_ ? juce::String::fromUTF8 ("런타임 설치 중…") : juce::String::fromUTF8 ("런타임 묶음 설치…"),
                           installMessage_.isNotEmpty() ? installMessage_ : juce::String::fromUTF8 ("Wine + Box64 묶음(.zip, runtime.json 포함)"),
                           [this] { chooseRuntimePack(); }, {} });
    }

    /** Windows 플러그인을 돌려 주는 따로 까는 앱: 상태 한 줄, 누르면 그 앱이 열린다 (설치 · 허락은 거기서). */
    void addAddOnRows()
    {
        using bridge::addon::Stage;
        const auto s = bridge::addon::status();
        if (s.stage == Stage::missing)
        {
            // 스토어에서 받은 앱은 다른 곳의 앱을 깔게 하지 않는다 (스토어의 규칙): 받는 곳은 앱의 안내 페이지에 있다
            if (edition::selfUpdate)
                rows_.push_back ({ false, juce::String::fromUTF8 ("Windows 플러그인 쓰기…"), juce::String::fromUTF8 ("플러그인을 돌려 주는 앱을 받아요"),
                                   [this] { if (onGetPluginApp) onGetPluginApp(); }, {} });
            return;
        }
        const auto title = s.stage == Stage::ready ? juce::String::fromUTF8 ("Windows 플러그인 앱") : juce::String::fromUTF8 ("Windows 플러그인 앱 열기");
        const auto text = s.stage == Stage::notAllowed ? juce::String::fromUTF8 ("이 앱이 플러그인을 쓰게 허락해 주세요")
                        : s.stage == Stage::ready ? juce::String::fromUTF8 ("플러그인 설치 · 목록은 그 앱에서 해요")
                        : s.text.isNotEmpty() ? s.text : juce::String::fromUTF8 ("연결하는 중…");
        rows_.push_back ({ false, title, text, [] { bridge::addon::openApp(); }, {} });
        // 거기서 새로 깐 것이 있으면 목록을 받아 온다 (뒤에서)
        if (s.stage == Stage::ready && s.listVersion.isNotEmpty() && s.listVersion != addOnList_)
        {
            addOnList_ = s.listVersion;
            juce::Thread::launch ([safe = juce::Component::SafePointer<BrowserPanel> (this)]
            {
                const auto xml = bridge::addon::plugins();
                juce::MessageManager::callAsync ([safe, xml]
                {
                    if (safe == nullptr)
                        return;
                    bridge::registerAddOnPlugins (safe->session_.engine(), xml);
                    safe->rebuildRows();
                });
            });
        }
    }
    juce::String addOnList_;

public:
    /** PC 브리지 설정 열기 */
    std::function<void()> onPcBridge;
    /** Windows 플러그인을 돌려 주는 앱을 받는 화면 (닫힌 판) */
    std::function<void()> onGetPluginApp;
    /** PC의 플러그인 목록을 받아 엔진 목록에 넣는다 (뒤에서). */
    void fetchPcPlugins()
    {
        pcMessage_ = juce::String::fromUTF8 ("받는 중…");
        rebuildRows();
        juce::Thread::launch ([safe = juce::Component::SafePointer<BrowserPanel> (this)]
        {
            bool scanning = false;
            juce::String error;
            const auto list = bridge::pcList (bridge::loadPcConfig(), scanning, error);
            juce::MessageManager::callAsync ([safe, list, scanning, error]
            {
                if (safe == nullptr)
                    return;
                if (error.isNotEmpty())
                    safe->pcMessage_ = error;
                else
                {
                    bridge::registerPcPlugins (safe->session_.engine(), list);
                    safe->pcMessage_ = juce::String::fromUTF8 ("PC 플러그인 ") + juce::String (list.size()) + juce::String::fromUTF8 ("개")
                                       + (scanning ? juce::String::fromUTF8 (" (PC가 아직 검사 중: 잠시 뒤 다시)") : juce::String());
                }
                safe->rebuildRows();
            });
        });
    }

private:
    juce::String pcMessage_;
    std::function<void()> setupChanged_;
    bridge::setup::Stage lastSetupStage_ = bridge::setup::Stage::idle;
    juce::uint32 lastSetupRebuild_ = 0;

    /** Wine + Box64 같은 런타임 묶음(.zip)을 골라 앱 데이터 폴더에 푼다 (뒤에서). */
    void chooseRuntimePack()
    {
        if (installing_)
            return;

        chooser_ = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("런타임 묶음 (.zip)"), juce::File(), "*.zip");
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [this] (const juce::FileChooser& fc)
                               {
                                   const auto url = fc.getURLResult();
                                   if (url.isEmpty())
                                       return;

                                   installing_ = true;
                                   rebuildRows();
                                   const auto name = url.getFileName().upToLastOccurrenceOf (".", false, false);
                                   juce::Thread::launch ([url, name, safe = juce::Component::SafePointer<BrowserPanel> (this)]
                                   {
                                       juce::String error, id;
                                       if (auto in = ui::openUrlStream (url))
                                       {
                                           // zip은 앞뒤로 읽어야 해서 임시 파일에 먼저 받는다 (content:// 도 됨)
                                           const auto temp = juce::File::createTempFile (".zip");
                                           {
                                               juce::FileOutputStream out (temp);
                                               out.writeFromInputStream (*in, -1);
                                           }
                                           juce::FileInputStream zipIn (temp);
                                           id = bridge::installRuntime (zipIn, name.isNotEmpty() ? name : juce::String ("runtime"), error);
                                           temp.deleteFile();
                                       }
                                       else
                                       {
                                           error = juce::String::fromUTF8 ("파일을 열지 못했어요");
                                       }

                                       juce::MessageManager::callAsync ([safe, id, error]
                                       {
                                           if (safe == nullptr)
                                               return;
                                           safe->installing_ = false;
                                           safe->installMessage_ = id.isNotEmpty() ? juce::String::fromUTF8 ("설치됨: ") + id : error;
                                           safe->rebuildRows();
                                       });
                                   });
                               });
    }

    /** 검사가 끝난 뒤: 밀린 검사가 있으면 한 번 더, 방금 설치한 플러그인이 있으면 알린다. */
    void scanFinished (const bridge::ScanResult& result)
    {
        if (scanThread_ != nullptr && scanThread_->isThreadRunning())
            scanThread_->waitForThreadToExit (2000); // 알림을 보내고 막 끝나는 중
        if (std::exchange (rescanAgain_, false))
        {
            rescanAfterImport();
            return;
        }
        const auto fresh = std::exchange (fresh_, {});
        if (fresh.isEmpty() || onPluginsReady == nullptr)
            return;
        juce::Array<juce::PluginDescription> ready;
        for (const auto& d : result.found)
        {
            juce::String runtime;
            juce::File file;
            bridge::parseIdentifier (d.fileOrIdentifier, runtime, file);
            const auto installedNow = std::any_of (fresh.begin(), fresh.end(), [&] (const juce::File& f) { return f == file || file.isAChildOf (f) || f.isAChildOf (file); });
            if (installedNow || ! knownBefore_.contains (d.fileOrIdentifier))
                ready.addIfNotAlreadyThere (d);
        }
        if (! ready.isEmpty())
            onPluginsReady (ready);
    }

    juce::String scanSummary (const bridge::ScanResult& result) const
    {
        auto text = juce::String (result.found.size()) + juce::String::fromUTF8 ("개 찾음");
        if (! result.failed.isEmpty())
            text << juce::String::fromUTF8 (" · 실패 ") << result.failed.size();
        return text;
    }

    void chooseFolder (const bridge::Runtime& r)
    {
        chooser_ = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("VST3 폴더"),
                                                        r.pluginFolders.isEmpty() ? juce::File() : r.pluginFolders.getFirst());
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                               [this, r] (const juce::FileChooser& fc)
                               {
                                   const auto folder = fc.getResult();
                                   if (folder.isDirectory() || folder.hasFileExtension ("vst3"))
                                       startScan (r, { folder });
                               });
    }

    void showError (const juce::String& name, const juce::String& error)
    {
        const auto text = name + juce::String::fromUTF8 ("을(를) 열지 못했어요.\n") + error;
        if (onError)
            onError (text);
        else
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (juce::String::fromUTF8 ("플러그인"))
                                              .withMessage (text).withButton ("OK", 1), nullptr);
    }

    struct ScanThread : public juce::Thread
    {
        ScanThread (te::Engine& e, std::vector<ScanJob> j, std::function<void (bridge::ScanResult)> done)
            : juce::Thread ("PocketDAW plug-in scan"), engine (e), jobs (std::move (j)), onDone (std::move (done)) {}

        void run() override
        {
            bridge::ScanResult total;
            for (const auto& job : jobs)
                for (const auto& folder : job.folders)
                {
                    if (threadShouldExit())
                        break;
                    if (! folder.exists())
                        continue;
                    auto r = bridge::scan (engine, job.runtime, folder);
                    total.found.addArray (r.found);
                    total.failed.addArray (r.failed);
                }
            juce::MessageManager::callAsync ([done = onDone, total] { done (total); });
        }

        te::Engine& engine;
        std::vector<ScanJob> jobs;
        std::function<void (bridge::ScanResult)> onDone;
    };

    std::unique_ptr<ScanThread> scanThread_;
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::String lastScanMessage_, installMessage_;
    bool installing_ = false;

    juce::Array<juce::File> fresh_;      // 방금 설치한 플러그인 자리
    juce::StringArray knownBefore_;      // 검사하기 전에 알던 플러그인
    bool rescanAgain_ = false;
    int getNumRows() override { return (int) rows_.size(); }

    void paintListBoxItem (int index, juce::Graphics& g, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (index, (int) rows_.size()))
            return;

        const auto& r = rows_[(size_t) index];
        if (r.header)
        {
            // 섹션 머리: 이름 + 오른쪽 꺾쇠 (⌄ 펼침 / › 접힘, 접히면 개수)
            const auto folded = settings::folded ("browser." + r.title);
            auto line = juce::Rectangle<int> (6, height - 26, width - 12, 24);
            icons::drawFoldChevron (g, line.removeFromRight (22).toFloat().withSizeKeepingCentre (18.0f, 18.0f), folded);
            g.setColour (theme::textDim);
            if (folded && r.hidden > 0)
            {
                g.setFont (theme::small (12.0f));
                g.drawText (juce::String (r.hidden), line.removeFromRight (30), juce::Justification::centredRight);
            }
            g.setColour (theme::primary);
            g.setFont (theme::font (12.0f, true));
            g.drawText (r.title, line, juce::Justification::centredLeft);
            return;
        }

        // 평평한 줄 + 아래 구분선, 고른 줄은 밝게
        auto area = juce::Rectangle<int> (width, height);
        if (index == hoverRow_ || r.ticked)
        {
            g.setColour (r.ticked ? theme::primary.withAlpha (0.18f) : theme::raised);
            g.fillRoundedRectangle (area.reduced (2, 1).toFloat(), 6.0f);
        }
        if (r.ticked)
        {
            g.setColour (theme::primary);
            g.fillRoundedRectangle (juce::Rectangle<float> (2.0f, 6.0f, 3.0f, (float) height - 12.0f), 1.5f);
        }
        g.setColour (theme::separator);
        g.fillRect (area.removeFromBottom (1).withTrimmedLeft (12));

        auto text = area.reduced (12, theme::density::pick (6, 4));
        if (r.addTrack != nullptr)
        {
            const auto plus = text.removeFromRight (30).toFloat().withSizeKeepingCentre (24.0f, 24.0f);
            g.setColour (theme::textDim);
            g.drawEllipse (plus.reduced (0.75f), 1.5f);
            g.setColour (theme::text);
            g.fillRect (plus.withSizeKeepingCentre (10.0f, 1.5f));
            g.fillRect (plus.withSizeKeepingCentre (1.5f, 10.0f));
        }
        if (r.key.isNotEmpty())
        {
            // 즐겨찾기 별 (톡 = 넣기 · 빼기)
            const auto box = text.removeFromRight (34).toFloat().withSizeKeepingCentre (20.0f, 20.0f);
            juce::Path star;
            star.addStar (box.getCentre(), 5, 4.2f, 9.5f, 0.0f);
            if (settings::isFavorite (r.key))
            {
                g.setColour (theme::yellow);
                g.fillPath (star);
            }
            else
            {
                g.setColour (theme::textDim);
                g.strokePath (star, juce::PathStrokeType (1.3f));
            }
        }

        g.setColour (theme::text);
        g.setFont (theme::font (theme::density::pick (15.0f, 14.0f), true));
        g.drawText (r.title, text.removeFromTop (text.getHeight() / 2 + 2), juce::Justification::bottomLeft, true);
        g.setColour (theme::textDim);
        g.setFont (theme::small (11.0f));
        g.drawText (r.subtitle, text, juce::Justification::topLeft, true);
    }

    void listBoxItemClicked (int index, const juce::MouseEvent& e) override
    {
        if (! juce::isPositiveAndBelow (index, (int) rows_.size()))
            return;
        if (rows_[(size_t) index].header)
        {
            const auto title = rows_[(size_t) index].title;
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<BrowserPanel> (this), title]
                                             { if (safe != nullptr) safe->toggleSection (title); });
            return;
        }

        const auto& r = rows_[(size_t) index];
        const auto onPlus = r.addTrack != nullptr && e.x > list_.getVisibleRowWidth() - 48;
        const auto starRight = list_.getVisibleRowWidth() - 12 - (r.addTrack != nullptr ? 30 : 0);
        if (! onPlus && r.key.isNotEmpty() && e.x > starRight - 40 && e.x <= starRight + 4)
        {
            toggleFavorite (r.key);
            return;
        }
        const auto preview = r.preview;
        const auto run = onPlus ? r.addTrack : r.apply; // 하는 일이 목록을 다시 만들어도 괜찮게 베껴 두고 부른다
        if (run != nullptr)
        {
            run();
            if (preview && ! onPlus)
                previewSound();
        }

        hoverRow_ = index;
        list_.repaint();
    }

    Session& session_;
    SoundPreview preview_ { session_ }; // session_ 다음에 (먼저 만들면 아직 이어지지 않은 참조를 들고 있게 된다)
    juce::TextButton instruments_ { juce::String::fromUTF8 ("악기") }, effects_ { juce::String::fromUTF8 ("이펙트") },
                     presetsTab_ { juce::String::fromUTF8 ("프리셋") }, samplesTab_ { juce::String::fromUTF8 ("샘플") };
    juce::TextEditor search_;
    juce::Viewport chipsView_;
    juce::Component chipsContent_;
    std::vector<std::unique_ptr<juce::TextButton>> chips_;
    juce::String activeTag_;
    SampleBrowser samples_ { session_ };
    juce::TextButton mySamples_ { juce::String::fromUTF8 ("내 샘플") }, spliceSource_ { "Splice" }, bringSpliceBack_;
    SplicePane splice_ { session_, samples_.preview() };

    /** 프리셋 탭: 보고 있는 플러그인의 내 프리셋(앱 폴더) + 플러그인 자체 프로그램. 톡 = 불러오기. */
    void buildPresetRows()
    {
        auto* p = focusedPlugin != nullptr ? focusedPlugin() : nullptr;
        if (p == nullptr)
        {
            rows_.push_back ({ false, juce::String::fromUTF8 ("플러그인을 골라 주세요"),
                               juce::String::fromUTF8 ("트랙을 고르거나 플러그인 화면을 열면 그 프리셋이 여기 보여요"), {}, {} });
            return;
        }

        // 줄은 플러그인을 붙들지 않는다: 붙들고 있으면, 다른 프로젝트를 연 뒤 이 줄이 지워질 때 없어진 프로젝트를 건드려 꺼진다
        const te::SafeSelectable<te::Plugin> which (p);
        const auto loaded = presets::loadedName (*p);
        rows_.push_back ({ true, p->getName() + juce::String::fromUTF8 (" · 내 프리셋"), {}, {}, {} });
        rows_.push_back ({ false, juce::String::fromUTF8 ("지금 소리를 저장…"), juce::String::fromUTF8 ("앱의 프리셋 폴더에"),
                           [this, which] { if (auto* q = which.get()) preset_ui_saveAs (*q); }, {} });
        rows_.push_back ({ false, juce::String::fromUTF8 ("파일에서 가져오기…"), presets::patternsFor (*p).replace ("*", "") + juce::String::fromUTF8 (" · 프리셋 팩 zip"),
                           [this, which] { if (auto* q = which.get()) preset_ui_import (*q); }, {} });

        // 무료 프리셋 받는 곳: 만든 이의 페이지를 열고, 받은 zip을 위 '파일에서 가져오기'로 고르면 한 번에 들어간다
        if (auto* inst = presets::instanceOf (*p))
            if (auto* wrapped = dynamic_cast<WrappedProcessor*> (inst); wrapped != nullptr && wrapped->info() != nullptr)
            {
                const auto sources = presetcatalog::sourcesFor (wrapped->info()->id);
                const auto downloads = presetcatalog::downloadsFor (wrapped->info()->id);
                if (! sources.empty() || ! downloads.empty())
                    rows_.push_back ({ true, juce::String::fromUTF8 ("무료 프리셋 받기"), {}, {}, {} });
                for (const auto& d : downloads)
                {
                    const auto have = presets::folderFor (*p).getChildFile (juce::File::createLegalFileName (d.packName)).isDirectory();
                    // 기본으로 넣는 묶음: 이 악기의 프리셋을 처음 볼 때 한 번 저절로 받는다 (실패하면 줄을 눌러 다시)
                    if (! have && download_ == nullptr && ! settings::flag ("autoPack." + d.packName))
                    {
                        settings::setFlag ("autoPack." + d.packName, true);
                        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<BrowserPanel> (this), d]
                        {
                            if (auto* now = safe != nullptr && safe->focusedPlugin != nullptr ? safe->focusedPlugin() : nullptr)
                                safe->startPresetDownload (*now, d);
                        });
                    }
                    rows_.push_back ({ false, have ? d.name.replace (juce::String::fromUTF8 ("받기"), juce::String::fromUTF8 ("다시 받기")) : d.name,
                                       download_ != nullptr ? juce::String::fromUTF8 ("받는 중…") : d.terms,
                                       [this, which, d] { if (auto* q = which.get()) startPresetDownload (*q, d); }, {} });
                    rows_.back().ticked = have;
                }
                for (const auto& src : sources)
                    rows_.push_back ({ false, src.name + juce::String::fromUTF8 (" ↗"), src.terms,
                                       [url = src.url] { juce::URL (url).launchInDefaultBrowser(); }, {} });
            }
        for (auto& f : presets::list (*p))
        {
            const auto name = f.getFileNameWithoutExtension();
            const auto folder = f.getParentDirectory() == presets::folderFor (*p) ? juce::String() : f.getParentDirectory().getFileName() + juce::String::fromUTF8 (" · ");
            rows_.push_back ({ false, name, folder + f.getFileExtension().substring (1),
                               [this, which, f]
                               {
                                   juce::String error;
                                   auto ok = true;
                                   if (auto* q = which.get())
                                       session_.changePlugin (*q, "Load a preset", [&] { ok = presets::load (*q, f, error); });
                                   if (! ok && onNotice)
                                       onNotice (error);
                                   rebuildRows();
                               }, {} });
            rows_.back().ticked = name == loaded;
            rows_.back().tags = tags::tagsFor (presets::keyOf (*p));
            rows_.back().preview = ! p->isSynth() ? false : true;
        }

        const auto names = session_.programNames (*p);
        const auto current = session_.currentProgram (*p);
        juce::String lastFolder;
        for (int i = 0; i < names.size(); ++i)
        {
            const auto name = names[i].trim();
            const auto folder = name.contains (" / ") ? name.upToFirstOccurrenceOf (" / ", false, false) : juce::String::fromUTF8 ("플러그인 프로그램");
            if (folder != lastFolder)
            {
                rows_.push_back ({ true, folder, {}, {}, {} });
                lastFolder = folder;
            }
            rows_.push_back ({ false, name.contains (" / ") ? name.fromFirstOccurrenceOf (" / ", false, false) : name, p->getName(),
                               [this, which, i]
                               {
                                   if (auto* q = which.get())
                                       session_.setProgram (*q, i);
                                   rebuildRows();
                               }, {} });
            rows_.back().ticked = loaded.isEmpty() && i == current;
            rows_.back().preview = p->isSynth();
        }
    }

    /** 앱이 원래 배포처에서 바로 받아 프리셋 폴더에 풀어 넣는다 (받는 동안 다른 작업 가능). */
    struct PresetDownload : juce::URL::DownloadTaskListener
    {
        std::unique_ptr<juce::URL::DownloadTask> task;
        std::function<void (bool ok)> onDone;
        void finished (juce::URL::DownloadTask*, bool ok) override
        {
            juce::MessageManager::callAsync ([cb = onDone, ok] { if (cb) cb (ok); });
        }
    };
    std::unique_ptr<PresetDownload> download_;

    void startPresetDownload (te::Plugin& p, const presetcatalog::Download& d)
    {
        if (download_ != nullptr)
            return;
        const auto zip = folders::cache().getChildFile ("preset-download.zip");
        zip.getParentDirectory().createDirectory();
        zip.deleteFile();
        download_ = std::make_unique<PresetDownload>();
        juce::Component::SafePointer<BrowserPanel> safe (this);
        // 받는 동안 다른 프로젝트를 열 수 있다: 플러그인을 붙들지 않고 넣을 곳만 적어 둔다
        download_->onDone = [safe, target = presets::PackTarget (p), d, zip] (bool ok)
        {
            if (safe == nullptr)
                return;
            juce::String error;
            const auto n = ok ? presets::importPack (target, zip, error, d.skip, d.packName) : 0;
            zip.deleteFile();
            if (safe->onNotice)
                safe->onNotice (n > 0 ? juce::String (n) + juce::String::fromUTF8 ("개 뱅크를 넣었어요 · ") + d.packName
                                      : (ok ? error : juce::String::fromUTF8 ("받지 못했어요. 인터넷 연결을 확인해 주세요")));
            safe->download_.reset();
            safe->rebuildRows();
        };
        download_->task = juce::URL (d.url).downloadToFile (zip, juce::URL::DownloadTaskOptions().withListener (download_.get()));
        if (download_->task == nullptr)
        {
            download_.reset();
            if (onNotice)
                onNotice (juce::String::fromUTF8 ("받기를 시작하지 못했어요"));
            return;
        }
        if (onNotice)
            onNotice (juce::String::fromUTF8 ("받는 중… ") + d.packName);
        rebuildRows();
    }

    // 프리셋 저장·가져오기는 PluginControls의 preset_ui를 쓴다 (MainComponent가 이어 준다)
public:
    std::function<void (te::Plugin&)> onSavePreset, onImportPreset;
private:
    void preset_ui_saveAs (te::Plugin& p) { if (onSavePreset) onSavePreset (p); }
    void preset_ui_import (te::Plugin& p) { if (onImportPreset) onImportPreset (p); }

    /** 탭마다 쓰임새 칩 (악기·이펙트). 하나를 누르면 그것만, 다시 누르면 다 보인다. */
    void updateChips()
    {
        const auto wanted = instruments_.getToggleState() ? tags::instrumentChips()
                          : effects_.getToggleState()     ? tags::effectChips() : juce::StringArray();
        juce::StringArray have;
        for (auto& c : chips_)
            have.add (c->getButtonText());
        if (have != wanted)
        {
            chips_.clear();
            for (const auto& t : wanted)
            {
                auto b = std::make_unique<juce::TextButton> (t);
                b->setClickingTogglesState (false);
                b->setWantsKeyboardFocus (false);
                b->onClick = [this, t] { haptics::tick(); toggleTag (t); };
                chipsContent_.addAndMakeVisible (*b);
                chips_.push_back (std::move (b));
            }
            if (! wanted.contains (activeTag_))
                activeTag_.clear();
        }
        for (auto& c : chips_)
            c->setToggleState (c->getButtonText() == activeTag_, juce::dontSendNotification);
        resized();
    }

    void layoutChips()
    {
        int x = 0;
        const auto h = chipsView_.getHeight();
        for (auto& c : chips_)
        {
            const auto w = juce::jmax (48, (int) juce::GlyphArrangement::getStringWidth (theme::font (13.0f), c->getButtonText()) + 28);
            c->setBounds (x, 1, w, h - 2);
            x += w + 6;
        }
        chipsContent_.setSize (juce::jmax (x, chipsView_.getWidth()), h);
    }

    void showTab()
    {
        updateChips();
        const auto samples = samplesTab_.getToggleState();
        const auto useSplice = samples && spliceSource_.getToggleState();
        const auto spliceHere = splice_.getParentComponent() == this;
        mySamples_.setVisible (samples);
        spliceSource_.setVisible (samples);
        samples_.setVisible (samples && ! useSplice);
        if (spliceHere)
            splice_.setVisible (useSplice);
        bringSpliceBack_.setVisible (useSplice && ! spliceHere);
        list_.setVisible (! samples);
        resized();
        if (useSplice)
            splice_.activate();
        else if (samples)
            samples_.rescan();
        else
        {
            samples_.preview().stop();
            rebuildRows();
        }
    }
    juce::ListBox list_;
    std::vector<Row> rows_;
    // 악기·이펙트 줄을 잡아 트랙에 끌어 놓기
    sampledrag::ListDragStarter rowDrag_ { list_, [this] (int row) -> sampledrag::ListDragStarter::Item
    {
        if (! juce::isPositiveAndBelow (row, (int) rows_.size()) || presetsTab_.getToggleState())
            return {};
        const auto& r = rows_[(size_t) row];
        if (r.header || (r.apply == nullptr && r.addTrack == nullptr))
            return {};
        return { sampledrag::describeRow (row, r.title), r.title };
    } };
    int hoverRow_ = -1;
};

} // namespace pd
