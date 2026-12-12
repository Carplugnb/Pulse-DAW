#pragma once
#include "SampleBrowser.h"
#include "Haptics.h"
#include "AppSettings.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/PluginCatalog.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"
#include "Widgets.h"

namespace pd
{


/** 브라우저 (Logic의 Browser): 악기 · 이펙트 · 샘플 목록.
    톡 누르면 선택한 트랙에 넣고, 오른쪽 + 를 누르면 그 악기로 새 트랙을 만든다. */
class BrowserPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit BrowserPanel (Session& s) : session_ (s)
    {
        for (auto* b : { &instruments_, &effects_, &samplesTab_ })
        {
            addAndMakeVisible (*b);
            b->setRadioGroupId (4001);
            b->setClickingTogglesState (true);
            b->setWantsKeyboardFocus (false);
            b->onClick = [this] { showTab(); };
        }
        instruments_.setToggleState (true, juce::dontSendNotification);
        addChildComponent (samples_);
        samples_.onNotice = [this] (const juce::String& t) { if (onNotice) onNotice (t); };

        addAndMakeVisible (list_);
        list_.setModel (this);
        list_.setRowHeight (52);
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);
        rebuildRows();
    }

    ~BrowserPanel() override
    {
        if (scanThread_ != nullptr)
            scanThread_->stopThread (120000);
    }

    /** 화면 아래 알림 (샘플을 넣었을 때 등). */
    std::function<void (const juce::String&)> onNotice;
    SampleBrowser& sampleBrowser() { return samples_; }
    /** 샘플 탭으로 (시험·단축용). */
    void showSamples() { samplesTab_.setToggleState (true, juce::sendNotificationSync); showTab(); }
    void showInstruments() { instruments_.setToggleState (true, juce::sendNotificationSync); showTab(); }

    /** 이펙트를 넣었을 때 (Plug-ins 영역을 열 수 있게). */
    std::function<void()> onEffectAdded;
    /** '플러그인 추가…' (MainComponent가 시트를 연다). */
    std::function<void()> onAddPlugins;
    /** 받아 온 플러그인이 바뀐 뒤: 기본 런타임으로 다시 검사한다. */
    void rescanAfterImport()
    {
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
                }
            });
        scanThread_->startThread();
        rebuildRows();
    }

    bool isScanning() const { return scanThread_ != nullptr && scanThread_->isThreadRunning(); }

    struct Row
    {
        bool header = false;
        juce::String title, subtitle;
        std::function<void()> apply, addTrack;
        int hidden = 0;      // 접힌 섹션 머리: 숨긴 항목 수
    };

    /** 섹션 머리를 톡 = 그 섹션 접기 ↔ 펴기 (기기에 기억). */
    void toggleSection (const juce::String& title)
    {
        settings::setFolded ("browser." + title, ! settings::folded ("browser." + title));
        haptics::tick();
        rebuildRows();
    }

    int numRows() const { return (int) rows_.size(); }
    const Row& row (int i) const { return rows_[(size_t) i]; }
    void showInstruments (bool instruments)
    {
        (instruments ? instruments_ : effects_).setToggleState (true, juce::sendNotificationSync);
    }

    void paint (juce::Graphics& g) override
    {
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
        const auto tw = (tabs.getWidth() - 12) / 3;
        instruments_.setBounds (tabs.removeFromLeft (tw));
        tabs.removeFromLeft (6);
        effects_.setBounds (tabs.removeFromLeft (tw));
        tabs.removeFromLeft (6);
        samplesTab_.setBounds (tabs);
        r.removeFromTop (8);
        samples_.setBounds (r.withTrimmedBottom (8));
        list_.setBounds (r);
    }

private:
    void rebuildRows()
    {
        rows_.clear();

        if (instruments_.getToggleState())
        {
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
            }

            rows_.push_back ({ true, juce::String::fromUTF8 ("오픈소스 신스"), {}, {}, {} });
            for (auto& b : builtInPlugins())
            {
                if (! b.isInstrument)
                    continue;

                rows_.push_back ({ false, b.name, b.description + juce::String::fromUTF8 (" · ") + b.licence,
                                   [this, id = b.id]
                                   {
                                       if (auto* t = session_.selectedTrack())
                                           session_.setBuiltInInstrument (*t, id);
                                   },
                                   [this, id = b.id] { session_.addBuiltInTrack (id); } });
            }

            addBridgeRows (true);
        }
        else
        {
            // 분류별로: 엔진 이펙트(Tracktion·Airwindows) 다음에 같은 분류의 내장 오픈소스 이펙트(mda 등)
            juce::StringArray categories;
            std::map<juce::String, std::vector<Row>> byCategory;
            for (const auto& e : builtInEffects())
            {
                const auto cat = juce::String::fromUTF8 (e.category);
                categories.addIfNotAlreadyThere (cat);
                byCategory[cat].push_back ({ false, e.name, e.source,
                                             [this, type = juce::String (e.type)]
                                             {
                                                 if (auto* t = session_.selectedTrack())
                                                     if (session_.addEffect (*t, type) != nullptr && onEffectAdded)
                                                         onEffectAdded();
                                             },
                                             {} });
            }
            for (const auto& b : builtInPlugins())
            {
                if (b.isInstrument)
                    continue;
                const auto cat = b.category.isNotEmpty() ? b.category : juce::String::fromUTF8 ("기타");
                categories.addIfNotAlreadyThere (cat);
                byCategory[cat].push_back ({ false, b.name, b.description + juce::String::fromUTF8 (" · ") + b.licence,
                                             [this, desc = describe (b)]
                                             {
                                                 if (auto* t = session_.selectedTrack())
                                                 {
                                                     if (session_.addEffectPlugin (*t, desc) == nullptr)
                                                         showError (desc.name, session_.lastPluginError());
                                                     else if (onEffectAdded)
                                                         onEffectAdded();
                                                 }
                                             },
                                             {} });
            }
            for (const auto& cat : categories)
            {
                rows_.push_back ({ true, cat, {}, {}, {} });
                for (auto& r : byCategory[cat])
                    rows_.push_back (r);
            }

            addBridgeRows (false);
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

    /** 브리지 (다른 OS용 플러그인) 항목: 런타임 상태, 검사 버튼, 찾은 플러그인들. */
    void addBridgeRows (bool instruments)
    {
        const auto runtimes = bridge::findRuntimes();
        const auto known = bridge::knownBridgedPlugins (session_.engine());

        rows_.push_back ({ true, instruments ? juce::String::fromUTF8 ("VST3 (브리지)") : juce::String::fromUTF8 ("VST3 이펙트 (브리지)"), {}, {}, {} });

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
            if (instruments)
            {
                row.apply = [this, d]
                {
                    if (auto* t = session_.selectedTrack())
                        if (! session_.setInstrumentPlugin (*t, d))
                            showError (d.name, session_.lastPluginError());
                };
                row.addTrack = [this, d]
                {
                    if (session_.addPluginTrack (d) == nullptr)
                        showError (d.name, session_.lastPluginError());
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
                        else if (onEffectAdded)
                            onEffectAdded();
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
        rows_.push_back ({ false, juce::String::fromUTF8 ("플러그인 추가…"), juce::String::fromUTF8 (".vst3 · .zip · .dll 파일을 앱 안으로 받기"),
                           [this] { if (onAddPlugins) onAddPlugins(); }, {} });
        rows_.push_back ({ false, installing_ ? juce::String::fromUTF8 ("런타임 설치 중…") : juce::String::fromUTF8 ("런타임 묶음 설치…"),
                           installMessage_.isNotEmpty() ? installMessage_ : juce::String::fromUTF8 ("Wine + Box64 묶음(.zip, runtime.json 포함)"),
                           [this] { chooseRuntimePack(); }, {} });
    }

public:
    /** PC 브리지 설정 열기 */
    std::function<void()> onPcBridge;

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
                                       if (auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)))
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

        // Logic 목록: 평평한 줄 + 아래 구분선, 고른 줄은 밝게
        auto area = juce::Rectangle<int> (width, height);
        if (index == hoverRow_)
        {
            g.setColour (theme::raised);
            g.fillRoundedRectangle (area.reduced (2, 1).toFloat(), 6.0f);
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
        if (onPlus)
            r.addTrack();
        else if (r.apply != nullptr)
            r.apply();

        hoverRow_ = index;
        list_.repaint();
    }

    Session& session_;
    juce::TextButton instruments_ { juce::String::fromUTF8 ("악기") }, effects_ { juce::String::fromUTF8 ("이펙트") },
                     samplesTab_ { juce::String::fromUTF8 ("샘플") };
    SampleBrowser samples_ { session_ };

    void showTab()
    {
        const auto samples = samplesTab_.getToggleState();
        samples_.setVisible (samples);
        list_.setVisible (! samples);
        if (samples)
            samples_.rescan();
        else
        {
            samples_.preview().stop();
            rebuildRows();
        }
    }
    juce::ListBox list_;
    std::vector<Row> rows_;
    int hoverRow_ = -1;
};

} // namespace pd
