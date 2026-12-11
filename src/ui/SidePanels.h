#pragma once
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

/** 브라우저 (Logic의 Browser): 악기 · 이펙트 목록.
    톡 누르면 선택한 트랙에 넣고, 오른쪽 + 를 누르면 그 악기로 새 트랙을 만든다. */
class BrowserPanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit BrowserPanel (Session& s) : session_ (s)
    {
        for (auto* b : { &instruments_, &effects_ })
        {
            addAndMakeVisible (*b);
            b->setRadioGroupId (4001);
            b->setClickingTogglesState (true);
            b->setWantsKeyboardFocus (false);
            b->onClick = [this] { rebuildRows(); };
        }
        instruments_.setToggleState (true, juce::dontSendNotification);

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

    /** 이펙트를 넣었을 때 (Plug-ins 영역을 열 수 있게). */
    std::function<void()> onEffectAdded;
    /** '플러그인 추가…' (MainComponent가 시트를 연다). */
    std::function<void()> onAddPlugins;
    /** 받아 온 플러그인이 바뀐 뒤: 기본 런타임으로 다시 검사한다. */
    void rescanAfterImport()
    {
        for (auto& r : bridge::findRuntimes())
            if (r.isAvailable())
            {
                startScan (r, r.pluginFolders);
                break;
            }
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
        if (scanThread_ != nullptr && scanThread_->isThreadRunning())
            return;

        scanThread_ = std::make_unique<ScanThread> (session_.engine(), r, folders,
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
        auto tabs = r.removeFromTop (40);
        instruments_.setBounds (tabs.removeFromLeft (tabs.getWidth() / 2 - 3));
        tabs.removeFromLeft (6);
        effects_.setBounds (tabs);
        r.removeFromTop (8);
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
            juce::String lastCategory;
            for (const auto& e : builtInEffects())
            {
                const auto cat = juce::String::fromUTF8 (e.category);
                if (cat != lastCategory)
                {
                    rows_.push_back ({ true, cat, {}, {}, {} });
                    lastCategory = cat;
                }

                rows_.push_back ({ false, e.name, e.source,
                                   [this, type = juce::String (e.type)]
                                   {
                                       if (auto* t = session_.selectedTrack())
                                           if (session_.addEffect (*t, type) != nullptr && onEffectAdded)
                                               onEffectAdded();
                                   },
                                   {} });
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

        rows_.push_back ({ false, juce::String::fromUTF8 ("플러그인 추가…"), juce::String::fromUTF8 (".vst3 · .zip · .dll 파일을 앱 안으로 받기"),
                           [this] { if (onAddPlugins) onAddPlugins(); }, {} });
        rows_.push_back ({ false, installing_ ? juce::String::fromUTF8 ("런타임 설치 중…") : juce::String::fromUTF8 ("런타임 묶음 설치…"),
                           installMessage_.isNotEmpty() ? installMessage_ : juce::String::fromUTF8 ("Wine + Box64 묶음(.zip, runtime.json 포함)"),
                           [this] { chooseRuntimePack(); }, {} });
    }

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
        ScanThread (te::Engine& e, bridge::Runtime r, juce::Array<juce::File> f, std::function<void (bridge::ScanResult)> done)
            : juce::Thread ("PocketDAW plug-in scan"), engine (e), runtime (std::move (r)), folders (std::move (f)), onDone (std::move (done)) {}

        void run() override
        {
            bridge::ScanResult total;
            for (const auto& folder : folders)
            {
                if (threadShouldExit())
                    break;
                if (! folder.exists())
                    continue;
                auto r = bridge::scan (engine, runtime, folder);
                total.found.addArray (r.found);
                total.failed.addArray (r.failed);
            }
            juce::MessageManager::callAsync ([done = onDone, total] { done (total); });
        }

        te::Engine& engine;
        bridge::Runtime runtime;
        juce::Array<juce::File> folders;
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
            auto chevronBox = line.removeFromRight (22).toFloat().withSizeKeepingCentre (18.0f, 18.0f);
            auto chevron = icons::make (folded ? icons::Kind::chevronRight : icons::Kind::chevronDown);
            chevron.applyTransform (juce::AffineTransform::scale (chevronBox.getWidth(), chevronBox.getHeight()).translated (chevronBox.getX(), chevronBox.getY()));
            g.setColour (theme::textDim);
            g.fillPath (chevron);
            if (folded && r.hidden > 0)
            {
                g.setFont (theme::small (12.0f));
                g.drawText (juce::String (r.hidden), line.removeFromRight (30), juce::Justification::centredRight);
            }
            g.setColour (theme::material() ? theme::primary : theme::textDim);
            g.setFont (theme::font (12.0f, true));
            g.drawText (theme::material() ? r.title : r.title.toUpperCase(), line, juce::Justification::centredLeft);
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

        auto text = area.reduced (12, 6);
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
        g.setFont (theme::font (15.0f, true));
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
    juce::TextButton instruments_ { juce::String::fromUTF8 ("악기") }, effects_ { juce::String::fromUTF8 ("이펙트") };
    juce::ListBox list_;
    std::vector<Row> rows_;
    int hoverRow_ = -1;
};

/** 인스펙터 (Logic의 Inspector): 선택한 트랙과 클립의 설정. */
class InspectorPanel : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    explicit InspectorPanel (Session& s) : session_ (s)
    {
        addAndMakeVisible (trackName_);
        trackName_.setFont (theme::font (15.0f, true));
        trackName_.setIndents (10, 6);
        trackName_.onReturnKey = [this] { commitName(); };
        trackName_.onFocusLost = [this] { commitName(); };

        for (int i = 0; i < 8; ++i)
        {
            auto* b = swatches_.add (new juce::TextButton());
            addAndMakeVisible (b);
            b->setColour (juce::TextButton::buttonColourId, trackPaletteColour (i));
            b->setWantsKeyboardFocus (false);
            b->onClick = [this, i]
            {
                if (auto* t = session_.selectedTrack())
                {
                    session_.undoManager().beginNewTransaction ("Track colour");
                    t->setColour (trackPaletteColour (i));
                }
            };
        }

        for (auto* sl : { &volume_, &pan_ })
        {
            addAndMakeVisible (*sl);
            sl->setSliderStyle (juce::Slider::LinearHorizontal);
            sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
            sl->setWantsKeyboardFocus (false);
        }
        volume_.setRange (-60.0, 6.0, 0.1);
        volume_.setSkewFactorFromMidPoint (-12.0);
        volume_.setTextValueSuffix (" dB");
        volume_.setDoubleClickReturnValue (true, 0.0);
        pan_.setRange (-1.0, 1.0, 0.01);
        pan_.setDoubleClickReturnValue (true, 0.0);
        volume_.onDragStart = [this] { firstVolume_ = true; };
        pan_.onDragStart = [this] { firstPan_ = true; };
        volume_.onValueChange = [this] { if (auto* t = session_.selectedTrack()) session_.setVolumeDb (*t, (float) volume_.getValue(), std::exchange (firstVolume_, false)); };
        pan_.onValueChange = [this] { if (auto* t = session_.selectedTrack()) session_.setPan (*t, (float) pan_.getValue(), std::exchange (firstPan_, false)); };

        const std::pair<juce::TextButton*, int> transpose[] = { { &octDown_, -12 }, { &semiDown_, -1 }, { &semiUp_, 1 }, { &octUp_, 12 } };
        for (auto [b, st] : transpose)
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
            b->onClick = [this, st = st] { transposeClip (st); };
        }

        for (auto* b : { &shorter_, &longer_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }
        shorter_.onClick = [this] { resizeClip (-session_.beatsPerBar()); };
        longer_.onClick = [this] { resizeClip (session_.beatsPerBar()); };

        session_.addListener (this);
        refresh();
        startTimerHz (5);
    }

    ~InspectorPanel() override { session_.removeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (getWidth() - 1, 0, 1, getHeight());

        g.setColour (theme::text);
        g.setFont (theme::font (17.0f, true));
        g.drawText (juce::String::fromUTF8 ("인스펙터"), getLocalBounds().reduced (14, 0).removeFromTop (42), juce::Justification::centredLeft);

        // 섹션 제목: 톡 하면 그 섹션을 접는다 (오른쪽 ⌄ / ›)
        const auto label = [&] (juce::Rectangle<int> r, const char* text, bool folded)
        {
            auto chevronBox = r.removeFromRight (22).toFloat().withSizeKeepingCentre (18.0f, 18.0f).translated (0.0f, 2.0f);
            auto chevron = icons::make (folded ? icons::Kind::chevronRight : icons::Kind::chevronDown);
            chevron.applyTransform (juce::AffineTransform::scale (chevronBox.getWidth(), chevronBox.getHeight()).translated (chevronBox.getX(), chevronBox.getY()));
            g.setColour (theme::textDim);
            g.fillPath (chevron);
            g.setColour (theme::material() ? theme::primary : theme::textDim);
            g.setFont (theme::font (12.0f, true));
            g.drawText (theme::material() ? juce::String::fromUTF8 (text) : juce::String::fromUTF8 (text).toUpperCase(), r, juce::Justification::bottomLeft);
        };

        label (trackLabel_, "트랙", trackFolded_);
        label (clipLabel_, "클립", clipFolded_);
        if (clipFolded_)
            return;

        g.setColour (theme::text);
        g.setFont (theme::font (13.0f));
        if (! trackFolded_)
        {
            g.drawText (juce::String::fromUTF8 ("볼륨"), volume_.getBounds().withWidth (40).translated (-44, 0), juce::Justification::centredLeft);
            g.drawText (juce::String::fromUTF8 ("팬"), pan_.getBounds().withWidth (40).translated (-44, 0), juce::Justification::centredLeft);
        }

        auto* clip = session_.selectedAnyClip();
        auto info = clipInfo_;
        g.setFont (theme::font (14.0f, true));
        if (clip != nullptr)
        {
            g.drawText (clip->getName(), info.removeFromTop (22), juce::Justification::centredLeft, true);
            g.setFont (theme::small (11.0f));
            g.setColour (theme::textDim);
            const auto perBar = session_.beatsPerBar();
            juce::String detail = "BAR " + juce::String (session_.clipStartBeat (*clip) / perBar + 1.0, 2) + "  LEN "
                                  + juce::String (session_.clipLengthBeats (*clip) / perBar, 2) + " BAR  ";
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                detail << "NOTES " << midi->getSequence().getNumNotes();
            else if (auto* audio = dynamic_cast<te::AudioClipBase*> (clip))
                detail << "AUDIO  " << juce::String (audio->getGainDB(), 1) << " dB";
            g.drawText (detail, info, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (13.0f));
            g.drawText (juce::String::fromUTF8 ("클립을 고르면 여기서 바꿀 수 있어요."), clipInfo_, juce::Justification::centredLeft, true);
        }
        g.setColour (theme::text);
        g.setFont (theme::font (12.5f));
        g.drawText (isAudioClip() ? juce::String::fromUTF8 ("게인 (dB)") : juce::String::fromUTF8 ("음 옮기기"), transposeLabel_, juce::Justification::centredLeft);
        g.drawText (juce::String::fromUTF8 ("길이"), lengthLabel_, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedRight (2).reduced (14, 0);
        r.removeFromTop (42);
        trackLabel_ = r.removeFromTop (30);
        for (juce::Component* c : { (juce::Component*) &trackName_, (juce::Component*) &volume_, (juce::Component*) &pan_ })
            c->setVisible (! trackFolded_);
        for (auto* s : swatches_)
            s->setVisible (! trackFolded_);
        for (juce::Component* c : { (juce::Component*) &octDown_, (juce::Component*) &semiDown_, (juce::Component*) &semiUp_,
                                    (juce::Component*) &octUp_, (juce::Component*) &shorter_, (juce::Component*) &longer_ })
            c->setVisible (! clipFolded_);
        if (trackFolded_)
        {
            r.removeFromTop (6);
            clipLabel_ = r.removeFromTop (30);
            if (! clipFolded_)
                layoutClip (r);
            return;
        }
        trackName_.setBounds (r.removeFromTop (40));
        r.removeFromTop (8);
        // 색 견본: 손가락으로 누르기 좋게 36px. 한 줄에 안 들어가면 두 줄로.
        const auto perRow = r.getWidth() >= 8 * 36 + 7 * 4 ? 8 : 4;
        const auto swW = juce::jmin (44, (r.getWidth() - (perRow - 1) * 4) / perRow);
        for (int i = 0; i < swatches_.size(); i += perRow)
        {
            auto sw = r.removeFromTop (36);
            for (int j = i; j < juce::jmin (i + perRow, swatches_.size()); ++j)
            {
                swatches_[j]->setBounds (sw.removeFromLeft (swW));
                sw.removeFromLeft (4);
            }
            if (i + perRow < swatches_.size())
                r.removeFromTop (4);
        }
        r.removeFromTop (10);
        volume_.setBounds (r.removeFromTop (34).withTrimmedLeft (44));
        pan_.setBounds (r.removeFromTop (34).withTrimmedLeft (44));

        r.removeFromTop (14);
        clipLabel_ = r.removeFromTop (30);
        if (! clipFolded_)
            layoutClip (r);
    }

    /** 섹션 머리 톡 = 접기 ↔ 펴기. */
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown())
            return;
        if (trackLabel_.contains (e.getPosition()))
            setFolded (true, ! trackFolded_);
        else if (clipLabel_.contains (e.getPosition()))
            setFolded (false, ! clipFolded_);
    }

    void setFolded (bool trackSection, bool folded)
    {
        (trackSection ? trackFolded_ : clipFolded_) = folded;
        settings::setFolded (trackSection ? "inspector.track" : "inspector.clip", folded);
        haptics::tick();
        resized();
        repaint();
    }
    bool sectionFolded (bool trackSection) const { return trackSection ? trackFolded_ : clipFolded_; }

private:
    void layoutClip (juce::Rectangle<int> r)
    {
        clipInfo_ = r.removeFromTop (44);
        transposeLabel_ = r.removeFromTop (22);
        auto row = r.removeFromTop (40);
        const auto bw = (row.getWidth() - 3 * 6) / 4;
        for (auto* b : { &octDown_, &semiDown_, &semiUp_, &octUp_ })
        {
            b->setBounds (row.removeFromLeft (bw));
            row.removeFromLeft (6);
        }
        r.removeFromTop (6);
        lengthLabel_ = r.removeFromTop (22);
        auto lrow = r.removeFromTop (40);
        shorter_.setBounds (lrow.removeFromLeft (lrow.getWidth() / 2 - 3));
        lrow.removeFromLeft (6);
        longer_.setBounds (lrow);
    }

    bool trackFolded_ = settings::folded ("inspector.track"), clipFolded_ = settings::folded ("inspector.clip");

public:
    juce::TextEditor& trackNameEditor() { return trackName_; }
    void transposeClip (int semitones)
    {
        // 오디오 클립이면 같은 단추가 게인(-6, -1, +1, +6 dB)
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()))
        {
            const auto delta = semitones == 12 ? 6.0f : semitones == -12 ? -6.0f : (float) semitones;
            session_.undoManager().beginNewTransaction ("Clip gain");
            audio->setGainDB (juce::jlimit (-60.0f, 24.0f, audio->getGainDB() + delta));
            repaint();
            return;
        }

        auto* clip = session_.selectedClip();
        if (clip == nullptr)
            return;

        auto& um = session_.undoManager();
        um.beginNewTransaction ("Transpose");
        for (auto* n : clip->getSequence().getNotes())
            n->setNoteNumber (juce::jlimit (0, 127, n->getNoteNumber() + semitones), &um);
        repaint();
    }

private:
    void commitName()
    {
        if (auto* t = session_.selectedTrack())
            session_.setTrackName (*t, trackName_.getText());
    }

    bool isAudioClip() const { return dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()) != nullptr; }

    void resizeClip (double delta)
    {
        if (auto* clip = session_.selectedAnyClip())
            session_.resizeClip (*clip, juce::jmax (session_.beatsPerBar(), session_.clipLengthBeats (*clip) + delta));
        repaint();
    }

    void refresh()
    {
        auto* t = session_.selectedTrack();
        if (t != nullptr && ! trackName_.hasKeyboardFocus (true))
            trackName_.setText (t->getName(), false);

        if (t != nullptr)
        {
            if (! volume_.isMouseButtonDown())
                volume_.setValue (session_.volumeDb (*t), juce::dontSendNotification);
            if (! pan_.isMouseButtonDown())
                pan_.setValue (session_.pan (*t), juce::dontSendNotification);
            if (volume_.findColour (juce::Slider::trackColourId) != t->getColour())
                volume_.setColour (juce::Slider::trackColourId, t->getColour());
        }

        auto* clip = session_.selectedAnyClip();
        const auto hasClip = clip != nullptr;
        for (auto* b : { &octDown_, &semiDown_, &semiUp_, &octUp_, &shorter_, &longer_ })
            b->setEnabled (hasClip);

        const auto audio = isAudioClip();
        const char* labels[] = { "-12", "-1", "+1", "+12" };
        const char* gains[] = { "-6", "-1", "+1", "+6" };
        int i = 0;
        for (auto* b : { &octDown_, &semiDown_, &semiUp_, &octUp_ })
        {
            const juce::String text (audio ? gains[i] : labels[i]);
            if (b->getButtonText() != text)
                b->setButtonText (text);
            ++i;
        }

        // 주기적으로 불리므로 보이는 내용이 바뀐 때만 다시 그린다
        juce::String state;
        if (clip != nullptr)
        {
            state << clip->getName() << session_.clipStartBeat (*clip) << session_.clipLengthBeats (*clip);
            if (auto* midi = dynamic_cast<te::MidiClip*> (clip))
                state << midi->getSequence().getNumNotes();
            else if (auto* a = dynamic_cast<te::AudioClipBase*> (clip))
                state << a->getGainDB();
        }
        if (state != lastState_)
        {
            lastState_ = state;
            repaint();
        }
    }

    void selectionChanged() override { refresh(); }
    void editReplaced() override { refresh(); }
    void timerCallback() override { refresh(); }

    Session& session_;
    juce::TextEditor trackName_;
    juce::OwnedArray<juce::TextButton> swatches_;
    juce::Slider volume_, pan_;
    bool firstVolume_ = true, firstPan_ = true;
    juce::TextButton octDown_ { "-12" }, semiDown_ { "-1" }, semiUp_ { "+1" }, octUp_ { "+12" };
    juce::TextButton shorter_ { juce::String::fromUTF8 ("- 1마디") }, longer_ { juce::String::fromUTF8 ("+ 1마디") };
    juce::Rectangle<int> trackLabel_, clipLabel_, clipInfo_, transposeLabel_, lengthLabel_;
    juce::String lastState_ = "-";
};

} // namespace pd
