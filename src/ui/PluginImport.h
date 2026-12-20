#pragma once

#include "../bridge/Bridge.h"
#include "../bridge/BinaryArch.h"
#include "../bridge/Installer.h"
#include "../bridge/RuntimeSetup.h"
#include "Components.h"
#include "UrlStream.h"
#include "SystemInfo.h"

namespace pd
{

/** 플러그인 파일을 앱 안 Plugins 폴더로 받아 온다. 안드로이드에는 PC 같은 파일 관리자가 없으니
    파일 고르기로 고른 것을 여기서 복사·풀기 한다. 순수 함수 쪽은 자동 시험으로 확인한다. */
namespace plugin_import
{
    /** 이 폴더(VST3 묶음)가 Windows용인지: Contents 안에 x86_64-win 같은 폴더가 있으면. */
    inline bool isWindowsBundle (const juce::File& bundle)
    {
        for (auto& d : bundle.getChildFile ("Contents").findChildFiles (juce::File::findDirectories, false))
            if (d.getFileName().endsWith ("-win"))
                return true;
        return false;
    }

    /** 이 종류를 돌릴 런타임이 설치돼 있는지 한마디. */
    inline juce::String runtimeNote (bridge::Arch arch)
    {
        if (arch == bridge::Arch::macos || arch == bridge::Arch::unknown || arch == bridge::Arch::linuxOther)
            return {};
        if (auto r = bridge::runtimeForArch (bridge::archKey (arch)))
            return juce::String::fromUTF8 (" (런타임: ") + r->name + ")";
        return juce::String::fromUTF8 (" (이 종류를 돌릴 런타임 묶음이 아직 없어요)");
    }

    /** 결과 한 줄. installers가 있으면 그것들은 런타임 안에서 설치해야 한다 (오래 걸려 뒤에서). */
    struct Result
    {
        bool ok = false;
        juce::String message;
        juce::Array<juce::File> installers;
    };

    /** 설치 프로그램으로 다룰 파일인지 (.exe·.msi) */
    inline bool isInstallerFile (const juce::File& f)
    {
        return f.hasFileExtension ("exe") || f.hasFileExtension ("msi");
    }

    /** 설치 프로그램에서 꺼낸 것들을 둘 곳 (받아 둔 Windows 플러그인 폴더 안이라 늘 검사된다) */
    inline juce::File installerExtractFolder() { return bridge::userPluginsFolder (true).getChildFile ("Installers"); }

    /** 설치 프로그램 하나를 처리하고, 앱 폴더 밖(Wine C: 드라이브)에 설치된 플러그인 자리를 기억한다. */
    inline installer::Result runInstaller (const juce::File& file, std::function<bool()> shouldStop = {})
    {
        const auto runner = bridge::windowsProgramRunner();
        auto r = installer::run (file, installerExtractFolder(), runner ? &*runner : nullptr, std::move (shouldStop));
        juce::Array<juce::File> outside;
        for (const auto& p : r.plugins)
            if (! p.isAChildOf (bridge::userPluginsFolder (true)))
                outside.add (p);
        if (! outside.isEmpty())
            bridge::rememberPluginLocations (outside);
        return r;
    }

    /** 이미 기기에 있는 파일·폴더를 받아 온다 (.vst3 파일·묶음, .zip, .dll). */
    inline Result importLocal (const juce::File& source)
    {
        const auto name = source.getFileName();
        const auto ext = source.getFileExtension().toLowerCase();

        if (source.isDirectory() && ext == ".vst3")
        {
           #if JUCE_ANDROID
            const auto windows = true;
           #else
            const auto windows = isWindowsBundle (source);
           #endif
            const auto target = bridge::userPluginsFolder (windows).getChildFile (name);
            target.deleteRecursively();
            target.getParentDirectory().createDirectory();
            const auto arch = bridge::archOfPlugin (source);
            return { source.copyDirectoryTo (target), name + juce::String::fromUTF8 (" 을(를) 받았어요 · ") + bridge::archLabel (arch)
                                                          + " → " + bridge::archRoute (arch) + runtimeNote (arch) };
        }

        if (isInstallerFile (source))
        {
            const auto kind = installer::detect (source);
            if (kind == installer::Kind::notInstaller)
                return { false, name + juce::String::fromUTF8 (": 설치 프로그램으로 읽을 수 없어요") };
            Result r;
            r.ok = true;
            r.message = name + " (" + installer::kindName (kind) + juce::String::fromUTF8 (") 설치를 시작해요");
            r.installers.add (source);
            return r;
        }

        if (ext == ".zip")
        {
            juce::ZipFile zip (source);
            if (zip.getNumEntries() == 0)
                return { false, juce::String::fromUTF8 ("zip을 열 수 없어요") };
            // 플러그인 대신 설치 프로그램만 든 zip (흔함): 풀어서 설치 프로그램을 돌린다
            bool hasPlugin = false;
            juce::StringArray setups;
            for (int i = 0; i < zip.getNumEntries(); ++i)
                if (auto* e = zip.getEntry (i))
                {
                    const auto n = e->filename.toLowerCase();
                    hasPlugin = hasPlugin || n.contains (".vst3") || n.endsWith (".dll");
                    if ((n.endsWith (".exe") || n.endsWith (".msi")) && ! n.contains ("__macosx"))
                        setups.add (e->filename);
                }
            if (! hasPlugin && ! setups.isEmpty())
            {
                const auto temp = folders::cache().getChildFile ("setup")
                                      .getChildFile (source.getFileNameWithoutExtension());
                temp.deleteRecursively();
                temp.createDirectory();
                if (const auto ur = zip.uncompressTo (temp, true); ur.failed())
                    return { false, ur.getErrorMessage() };
                Result r;
                r.ok = true;
                for (const auto& s : setups)
                    if (const auto f = temp.getChildFile (s); f.existsAsFile() && installer::detect (f) != installer::Kind::notInstaller)
                        r.installers.add (f);
                r.message = name + juce::String::fromUTF8 (" 안의 설치 프로그램 ") + juce::String (r.installers.size()) + juce::String::fromUTF8 ("개를 설치해요");
                return r;
            }
            // 압축 안의 .vst3가 Windows용인지 이름으로 본다
            bool windows = false;
            for (int i = 0; i < zip.getNumEntries(); ++i)
                if (auto* e = zip.getEntry (i); e != nullptr && (e->filename.contains ("-win/") || e->filename.endsWithIgnoreCase (".dll")))
                    windows = true;
           #if JUCE_ANDROID
            windows = true;
           #endif
            const auto target = bridge::userPluginsFolder (windows);
            target.createDirectory();
            const auto r = zip.uncompressTo (target, true);
            return { r.wasOk(), r.wasOk() ? name + juce::String::fromUTF8 (" 을(를) 풀었어요") : r.getErrorMessage() };
        }

        if (ext == ".vst3" || ext == ".dll")
        {
            // 한 파일짜리 Windows VST3(옛 형식)·VST2 .dll
            const auto target = bridge::userPluginsFolder (true).getChildFile (name);
            target.getParentDirectory().createDirectory();
            const auto ok = source.copyFileTo (target);
            const auto arch = bridge::archOfFile (source);
            auto msg = name + (ok ? juce::String::fromUTF8 (" 을(를) 받았어요 · ") + bridge::archLabel (arch) : juce::String::fromUTF8 (" 을(를) 복사하지 못했어요"));
            if (ok && ext == ".dll")
                msg << juce::String::fromUTF8 (" · VST2는 Windows 런타임 묶음(브리지)으로 열어요") + runtimeNote (arch);
            return { ok, msg };
        }

        // 그 밖의 파일 (플러그인 라이선스 · 키 파일 등): Windows 의 다운로드 폴더에 넣는다.
        // 플러그인 화면의 '라이선스 찾기'(파일 열기 창)에서 Downloads 로 가면 있다.
        if (source.existsAsFile() && source.getSize() < 64 * 1024 * 1024)
        {
            int copied = 0;
            for (const auto& r : bridge::findRuntimes())
            {
                if (! r.windowsPaths)
                    continue;
                const auto users = r.winePrefix().getChildFile ("drive_c").getChildFile ("users");
                for (const auto& user : users.findChildFiles (juce::File::findDirectories, false))
                {
                    if (user.getFileName() == "Public")
                        continue;
                    const auto downloads = user.getChildFile ("Downloads");
                    downloads.createDirectory();
                    if (source.copyFileTo (downloads.getChildFile (name)))
                        ++copied;
                }
            }
            if (copied > 0)
                return { true, name + juce::String::fromUTF8 (" 을(를) Windows 다운로드 폴더에 넣었어요 · 플러그인 화면에서 파일을 고를 때 Downloads 에 있어요 (라이선스 파일 등)") };
        }

        return { false, name + juce::String::fromUTF8 (": .vst3 · .dll · .zip · 설치 프로그램(.exe · .msi), 그 밖의 파일(라이선스 등)은 Windows 런타임을 먼저 설치하면 받을 수 있어요") };
    }

    /** 받아 둔 플러그인 목록 (Windows, 이 기기, 설치 프로그램으로 설치해 기억해 둔 자리). */
    inline juce::Array<juce::File> installed()
    {
        juce::Array<juce::File> all;
        for (auto windows : { true, false })
            for (auto& f : bridge::userPluginsFolder (windows).findChildFiles (juce::File::findFilesAndDirectories, false))
                if (! f.getFileName().startsWithChar ('.') && f != installerExtractFolder())
                    all.add (f);
        // 설치 프로그램에서 꺼낸 것은 묶음별로
        for (auto& f : installerExtractFolder().findChildFiles (juce::File::findDirectories, false))
            all.add (f);
        // 예전에 잘못 기억한 것(Wine 의 LV2 규격 묶음 등)은 목록에서 빼고 잊는다
        for (const auto& f : bridge::rememberedPluginLocations())
        {
            if (installer::isRealPluginBundle (f))
                all.add (f);
            else
                bridge::forgetPluginLocation (f);
        }
        return all;
    }

    /** 이 항목이 앱이 관리하는 사본인지 (아니면 Wine 안에 설치된 것: 지우지 않고 목록에서만 뺀다) */
    inline bool isAppCopy (const juce::File& f)
    {
        return f.isAChildOf (bridge::userPluginsFolder (true)) || f.isAChildOf (bridge::userPluginsFolder (false));
    }
} // namespace plugin_import

/** 플러그인 추가 페이지 (시트 안): 파일 고르기 → 앱 안으로 복사 → 바로 검사. 받아 둔 것 목록과 지우기. */
class PluginImportPage : public juce::Component, public ui::SheetContent, private juce::Timer
{
public:
    PluginImportPage()
    {
        info_.setText (juce::String::fromUTF8 (
                           "1. 설치 파일(.exe · .msi)이나 .vst3 · .zip 을 고르세요. 브라우저 다운로드나 파일 앱에서 그 파일을 눌러 'Pulse' 로 열어도 돼요.\n"
                           "2. Pulse 가 창 없이 설치하고 플러그인을 찾아요. Windows 런타임이 없으면 먼저 받아요.\n"
                           "3. 브라우저 '악기' 에서 골라 트랙에 넣으면 끝. 라이선스 파일도 같은 방법으로 넣으면 플러그인이 찾을 수 있어요 (Downloads)."),
                       juce::dontSendNotification);
        info_.setFont (theme::font (theme::type::label));
        info_.setColour (juce::Label::textColourId, theme::textDim);
        info_.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (info_);

        ui::style (pick_, ui::Variant::primary);
        pick_.onClick = [this] { pickFiles(); };
        addAndMakeVisible (pick_);
       #if ! JUCE_ANDROID
        ui::style (pickFolder_, ui::Variant::secondary);
        pickFolder_.onClick = [this] { pickFolder(); };
        addAndMakeVisible (pickFolder_);
       #endif

        status_.setFont (theme::font (theme::type::label));
        status_.setColour (juce::Label::textColourId, theme::text);
        addAndMakeVisible (status_);

        model_.owner = this; // 목록이 줄 수를 묻기 전에
        list_.setModel (&model_);
        list_.setRowHeight (theme::size::row);
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);
        addAndMakeVisible (list_);
        model_.owner = this;
        refresh();
    }

    /** 받은 뒤 (브라우저가 다시 검사하게). */
    std::function<void()> onImported;

    int preferredHeight (int) override { return 520; }

    void refresh()
    {
        files_ = plugin_import::installed();
        list_.updateContent();
        list_.repaint();
    }

    int numInstalled() const { return files_.size(); }
    juce::String status() const { return status_.getText(); }

    ~PluginImportPage() override
    {
        if (installThread_ != nullptr)
            installThread_->stopThread (5000);
    }

    /** 설치 프로그램을 돌리는 중인지 */
    bool isInstalling() const { return installThread_ != nullptr && installThread_->isThreadRunning(); }

    /** 설치 프로그램들을 뒤에서 차례로 처리한다. 끝나면 목록을 고치고 브라우저가 다시 검사하게 한다. */
    void runInstallers (juce::Array<juce::File> files, juce::StringArray messagesSoFar = {})
    {
        if (files.isEmpty() || isInstalling())
            return;
       #if JUCE_ANDROID
        // Windows 런타임이 아직 없으면 먼저 받아 깔고 이어서 설치한다 (따로 '런타임 받기' 를 찾아 누르지 않게)
        if (! bridge::windowsProgramRunner().has_value() && bridge::setup::status().stage != bridge::setup::Stage::failed)
        {
            waitingFiles_ = std::move (files);
            waitingMessages_ = std::move (messagesSoFar);
            bridge::setup::start (true);
            startTimer (500);
            timerCallback();
            return;
        }
       #endif
        installingMessages_ = messagesSoFar;
        installStartMs_ = juce::Time::getMillisecondCounterHiRes();
        messagesSoFar.add (juce::String::fromUTF8 ("설치하는 중… (창 없이, 몇 분 걸릴 수 있어요)"));
        status_.setText (messagesSoFar.joinIntoString ("\n"), juce::dontSendNotification);
        messagesSoFar.removeRange (messagesSoFar.size() - 1, 1);
        startTimer (1000); // 지난 시간을 보여 준다 (멈춘 것처럼 보이지 않게)
        installThread_ = std::make_unique<InstallThread> (std::move (files),
            [safe = juce::Component::SafePointer<PluginImportPage> (this), messagesSoFar] (juce::StringArray results) mutable
            {
                if (safe == nullptr)
                    return;
                messagesSoFar.addArray (results);
                safe->status_.setText (messagesSoFar.joinIntoString ("\n"), juce::dontSendNotification);
                safe->refresh();
                if (safe->onImported)
                    safe->onImported();
                if (safe->onInstallersDone)
                    safe->onInstallersDone();
            });
        installThread_->startThread();
    }

    /** 런타임을 기다리는 중인지 */
    bool isWaitingForRuntime() const { return ! waitingFiles_.isEmpty(); }

    /** 설치 프로그램 처리가 끝났을 때 (테스트용) */
    std::function<void()> onInstallersDone;

    /** 고른 파일들을 받는다 (안드로이드는 content:// 주소라 먼저 임시 파일로 복사). */
    void importUrls (const juce::Array<juce::URL>& urls)
    {
        juce::StringArray messages;
        juce::Array<juce::File> installers;
        for (auto& url : urls)
        {
            // content:// 는 실제 경로로 풀려도 (다운로드 폴더 등) 앱이 그 경로를 직접 못 읽을 수 있어 늘 스트림으로 복사한다
            const auto direct = url.getScheme() == "file";
            auto local = direct ? url.getLocalFile() : juce::File();
            if (local.existsAsFile() && ! juce::FileInputStream (local).openedOk())
                local = juce::File();
            const auto copied = local == juce::File();
           #if JUCE_ANDROID
            // content:// 는 ContentResolver 로 바로 복사한다 (미디어 저장소 · 파일 앱의 공유 주소도 열린다)
            if (copied && url.getScheme() == "content")
                if (const auto c = pd::systeminfo::copyContentUri (url.toString (false), juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("shared")); c.existsAsFile())
                    local = c;
           #endif
            if (copied && local == juce::File())
            {
                auto name = displayName (url);
                if (name.isEmpty())
                    name = juce::String::fromUTF8 ("받은 파일");
                local = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
                if (auto in = ui::openUrlStream (url))
                {
                    local.deleteFile();
                    juce::FileOutputStream out (local);
                    if (out.openedOk())
                        out.writeFromInputStream (*in, -1);
                }
                if (! local.existsAsFile() || local.getSize() == 0)
                {
                    local.deleteFile();
                    messages.add (name + juce::String::fromUTF8 (": 파일을 읽지 못했어요 · 파일 앱에서 그 파일을 'Pulse' 로 다시 열거나 '파일 고르기' 로 골라 주세요"));
                    continue;
                }
            }
            const auto r = plugin_import::importLocal (local);
            messages.add (r.message);
            for (const auto& f : r.installers)
            {
                // 뒤에서 돌리는 동안 지워지지 않게 따로 둔다
                if (f == local && copied)
                {
                    const auto keep = folders::cache().getChildFile ("setup").getChildFile (f.getFileName());
                    keep.getParentDirectory().createDirectory();
                    f.copyFileTo (keep);
                    installers.add (keep);
                }
                else
                    installers.add (f);
            }
            if (copied)
                local.deleteFile();
        }
        status_.setText (messages.joinIntoString ("\n"), juce::dontSendNotification);
        refresh();
        if (onImported)
            onImported();
        runInstallers (installers, messages);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::textDim);
        g.setFont (theme::font (theme::type::label, true));
        g.drawText (juce::String::fromUTF8 ("받아 둔 플러그인"), listTitle_, juce::Justification::bottomLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::l, theme::space::m);
        info_.setBounds (r.removeFromTop (78));
        r.removeFromTop (theme::space::s);
        auto buttons = r.removeFromTop (theme::size::control);
        if (pickFolder_.isVisible())
        {
            pickFolder_.setBounds (buttons.removeFromRight (buttons.getWidth() / 2 - theme::space::xs));
            buttons.removeFromRight (theme::space::s);
        }
        pick_.setBounds (buttons);
        r.removeFromTop (theme::space::s);
        status_.setBounds (r.removeFromTop (44));
        listTitle_ = r.removeFromTop (theme::space::xl);
        list_.setBounds (r);
    }

private:
    static juce::String displayName (const juce::URL& url)
    {
       #if JUCE_ANDROID
        if (auto doc = juce::AndroidDocument::fromDocument (url); doc.hasValue())
            return doc.getInfo().getName();
       #endif
        return url.getFileName();
    }

    void pickFiles()
    {
        chooser_ = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("플러그인 파일"), juce::File(), "*");
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::canSelectMultipleItems,
                               [safe = juce::Component::SafePointer<PluginImportPage> (this)] (const juce::FileChooser& fc)
                               {
                                   if (safe != nullptr && ! fc.getURLResults().isEmpty())
                                       safe->importUrls (fc.getURLResults());
                               });
    }

    void pickFolder()
    {
        chooser_ = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("VST3 묶음 폴더"));
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                               [safe = juce::Component::SafePointer<PluginImportPage> (this)] (const juce::FileChooser& fc)
                               {
                                   if (safe != nullptr && ! fc.getURLResults().isEmpty())
                                       safe->importUrls (fc.getURLResults());
                               });
    }

    struct Model : public juce::ListBoxModel
    {
        PluginImportPage* owner = nullptr;
        int getNumRows() override { return owner != nullptr ? owner->files_.size() : 0; }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
        {
            // ListBox 는 목록보다 많은 빈 줄도 그리라고 부른다 (줄 수보다 큰 번호)
            if (owner == nullptr || ! juce::isPositiveAndBelow (row, owner->files_.size()))
                return;
            const auto f = owner->files_[row];
            g.setColour (theme::text);
            g.setFont (theme::font (theme::type::body));
            g.drawText (f.getFileName(), theme::space::m, 0, w - 120, h, juce::Justification::centredLeft, true);
            g.setColour (theme::textDim);
            g.setFont (theme::small (theme::type::caption));
            g.drawText (bridge::archLabel (bridge::archOfPlugin (f)), w - 230, 0, 120, h, juce::Justification::centredRight);
            g.setColour (theme::red);
            g.setFont (theme::font (theme::type::label, true));
            // Wine 안에 설치된 것은 지우지 않고 목록에서만 뺀다
            g.drawText (plugin_import::isAppCopy (f) ? juce::String::fromUTF8 ("지우기") : juce::String::fromUTF8 ("빼기"),
                        w - 96, 0, 84, h, juce::Justification::centredRight);
            g.setColour (theme::separator);
            g.fillRect (theme::space::m, h - 1, w - theme::space::m * 2, 1);
        }
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override
        {
            if (owner == nullptr || ! juce::isPositiveAndBelow (row, owner->files_.size()) || e.x < owner->list_.getWidth() - 110)
                return;
            const auto f = owner->files_[row];
            if (plugin_import::isAppCopy (f))
            {
                f.isDirectory() ? f.deleteRecursively() : f.deleteFile();
                owner->status_.setText (f.getFileName() + juce::String::fromUTF8 (" 을(를) 지웠어요"), juce::dontSendNotification);
            }
            else
            {
                bridge::forgetPluginLocation (f);
                owner->status_.setText (f.getFileName() + juce::String::fromUTF8 (" 을(를) 목록에서 뺐어요 (설치된 파일은 그대로)"), juce::dontSendNotification);
            }
            owner->refresh();
            if (owner->onImported)
                owner->onImported();
        }
    };

    struct InstallThread : public juce::Thread
    {
        InstallThread (juce::Array<juce::File> f, std::function<void (juce::StringArray)> done)
            : juce::Thread ("PocketDAW installer"), files (std::move (f)), onDone (std::move (done)) {}

        void run() override
        {
            juce::StringArray results;
            for (const auto& f : files)
            {
                if (threadShouldExit())
                    break;
                const auto r = plugin_import::runInstaller (f, [this] { return threadShouldExit(); });
                results.add (r.message);
               #if JUCE_ANDROID
                // 시험 · 문의용 기록 (앱의 바깥 파일 폴더: adb 로 가져갈 수 있다)
                if (const juce::File ext ("/storage/emulated/0/Android/data/com.pocketdaw.app/files"); ext.isDirectory())
                    ext.getChildFile ("installer-" + juce::Time::getCurrentTime().formatted ("%H%M%S") + ".txt")
                        .replaceWithText (r.message + "\n" + r.log.joinIntoString ("\n"));
               #endif
                if (! r.ok)
                    for (const auto& line : r.log)
                        DBG (line);
                if (f.isAChildOf (folders::cache().getChildFile ("setup")))
                    f.deleteFile();
            }
            juce::MessageManager::callAsync ([done = onDone, results] { done (results); });
        }

        juce::Array<juce::File> files;
        std::function<void (juce::StringArray)> onDone;
    };

    void timerCallback() override
    {
        if (waitingFiles_.isEmpty())
        {
            if (! isInstalling())
            {
                stopTimer();
                return;
            }
            const auto secs = (int) ((juce::Time::getMillisecondCounterHiRes() - installStartMs_) / 1000.0);
            auto lines = installingMessages_;
            lines.add (juce::String::fromUTF8 ("설치하는 중… (창 없이, 몇 분 걸릴 수 있어요) · ") + juce::String (secs / 60) + ":"
                       + juce::String (secs % 60).paddedLeft ('0', 2) + juce::String::fromUTF8 (" 지남"));
            status_.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);
            return;
        }
        const auto st = bridge::setup::status();
        if (bridge::windowsProgramRunner().has_value() || st.stage == bridge::setup::Stage::ready || st.stage == bridge::setup::Stage::failed)
        {
            stopTimer();
            auto files = std::move (waitingFiles_);
            auto messages = std::move (waitingMessages_);
            waitingFiles_.clear();
            if (st.stage == bridge::setup::Stage::failed)
                messages.add (juce::String::fromUTF8 ("Windows 런타임을 받지 못했어요: ") + st.message + juce::String::fromUTF8 (" · 풀 수 있는 것만 풀어 볼게요"));
            runInstallers (std::move (files), std::move (messages));
            return;
        }
        auto lines = waitingMessages_;
        lines.add (juce::String::fromUTF8 ("Windows 플러그인을 돌릴 런타임을 먼저 받는 중 · 끝나면 이어서 설치해요 — ") + bridge::setup::describe (st));
        status_.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);
    }

    juce::Array<juce::File> waitingFiles_;
    juce::StringArray waitingMessages_, installingMessages_;
    double installStartMs_ = 0.0;
    juce::Label info_, status_;
    std::unique_ptr<InstallThread> installThread_;
    juce::TextButton pick_ { juce::String::fromUTF8 ("파일 고르기 (.vst3 · .dll · .zip · .exe · .msi)") }, pickFolder_ { juce::String::fromUTF8 ("VST3 폴더 고르기") };
    juce::ListBox list_;
    juce::Rectangle<int> listTitle_;
    juce::Array<juce::File> files_;
    Model model_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace pd
