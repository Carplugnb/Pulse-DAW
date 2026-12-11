#pragma once

#include "../bridge/Bridge.h"
#include "../bridge/BinaryArch.h"
#include "Components.h"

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

    /** 결과 한 줄. */
    struct Result
    {
        bool ok = false;
        juce::String message;
    };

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

        if (ext == ".zip")
        {
            juce::ZipFile zip (source);
            if (zip.getNumEntries() == 0)
                return { false, juce::String::fromUTF8 ("zip을 열 수 없어요") };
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

        return { false, name + juce::String::fromUTF8 (": .vst3 · .zip · .dll 파일만 받을 수 있어요") };
    }

    /** 받아 둔 플러그인 목록 (Windows, 이 기기). */
    inline juce::Array<juce::File> installed()
    {
        juce::Array<juce::File> all;
        for (auto windows : { true, false })
            for (auto& f : bridge::userPluginsFolder (windows).findChildFiles (juce::File::findFilesAndDirectories, false))
                if (! f.getFileName().startsWithChar ('.'))
                    all.add (f);
        return all;
    }
} // namespace plugin_import

/** 플러그인 추가 페이지 (시트 안): 파일 고르기 → 앱 안으로 복사 → 바로 검사. 받아 둔 것 목록과 지우기. */
class PluginImportPage : public juce::Component, public ui::SheetContent
{
public:
    PluginImportPage()
    {
        info_.setText (juce::String::fromUTF8 (
                           "Windows용 VST3 플러그인(.vst3 파일이나 묶음을 압축한 .zip)을 골라 앱 안으로 받아요. "
                           "받은 뒤 브라우저의 VST3 항목에서 '검사'를 누르면 나타나요. "
                           "Windows 플러그인을 돌리려면 Wine 런타임 묶음이 설치돼 있어야 해요."),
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

    /** 고른 파일들을 받는다 (안드로이드는 content:// 주소라 먼저 임시 파일로 복사). */
    void importUrls (const juce::Array<juce::URL>& urls)
    {
        juce::StringArray messages;
        for (auto& url : urls)
        {
            auto local = url.isLocalFile() ? url.getLocalFile() : juce::File();
            juce::TemporaryFile temp;
            if (local == juce::File())
            {
                const auto name = displayName (url);
                local = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
                if (auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)))
                {
                    local.deleteFile();
                    juce::FileOutputStream out (local);
                    if (out.openedOk())
                        out.writeFromInputStream (*in, -1);
                }
            }
            const auto r = plugin_import::importLocal (local);
            messages.add (r.message);
            if (! url.isLocalFile())
                local.deleteFile();
        }
        status_.setText (messages.joinIntoString ("\n"), juce::dontSendNotification);
        refresh();
        if (onImported)
            onImported();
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
        info_.setBounds (r.removeFromTop (60));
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
        chooser_ = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("플러그인 파일"), juce::File(), "*.vst3;*.zip;*.dll");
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
        int getNumRows() override { return owner->files_.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
        {
            const auto& f = owner->files_.getReference (row);
            g.setColour (theme::text);
            g.setFont (theme::font (theme::type::body));
            g.drawText (f.getFileName(), theme::space::m, 0, w - 120, h, juce::Justification::centredLeft, true);
            g.setColour (theme::textDim);
            g.setFont (theme::small (theme::type::caption));
            g.drawText (bridge::archLabel (bridge::archOfPlugin (f)), w - 230, 0, 120, h, juce::Justification::centredRight);
            g.setColour (theme::red);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (juce::String::fromUTF8 ("지우기"), w - 96, 0, 84, h, juce::Justification::centredRight);
            g.setColour (theme::separator);
            g.fillRect (theme::space::m, h - 1, w - theme::space::m * 2, 1);
        }
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override
        {
            if (e.x < owner->list_.getWidth() - 110)
                return;
            const auto f = owner->files_[row];
            f.isDirectory() ? f.deleteRecursively() : f.deleteFile();
            owner->status_.setText (f.getFileName() + juce::String::fromUTF8 (" 을(를) 지웠어요"), juce::dontSendNotification);
            owner->refresh();
            if (owner->onImported)
                owner->onImported();
        }
    };

    juce::Label info_, status_;
    juce::TextButton pick_ { juce::String::fromUTF8 ("파일 고르기 (.vst3 · .zip · .dll)") }, pickFolder_ { juce::String::fromUTF8 ("VST3 폴더 고르기") };
    juce::ListBox list_;
    juce::Rectangle<int> listTitle_;
    juce::Array<juce::File> files_;
    Model model_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace pd
