#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"

namespace pd
{

/** 파일 고르기 창을 거쳐 가져오기·내보내기를 한다 (MIDI·오디오·WAV).
    안드로이드의 파일 고르기는 content:// 주소를 주므로 경로 대신 스트림으로 읽고 쓴다. */
class FileTransfer
{
public:
    explicit FileTransfer (Session& s) : session_ (s) {}

    using Done = std::function<void (bool ok, const juce::String& message)>;

    /** 다음 가져오기에서 파일을 고른 뒤, 읽기 직전에 한 번 부른다 (고르기를 취소하면 부르지 않는다). */
    std::function<void()> beforeUse;

    void importMidi (double atBeat, Done done)
    {
        open (u8 ("MIDI 파일 가져오기"), "*.mid;*.midi;*.smf", [this, atBeat, done] (const juce::URL& url, const juce::String& name)
        {
            auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress));
            const auto n = in != nullptr ? session_.importMidi (*in, name, atBeat) : 0;
            done (n > 0, n > 0 ? u8 ("MIDI 트랙 ") + juce::String (n) + u8 ("개를 가져왔어요.") : u8 ("MIDI 파일을 읽지 못했어요."));
        });
    }

    void importLmms (Done done)
    {
        open (u8 ("LMMS 프로젝트 가져오기"), "*.mmp;*.mmpz", [this, done] (const juce::URL& url, const juce::String& name)
        {
            auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress));
            juce::String report;
            const auto n = in != nullptr ? session_.importLmms (*in, name, report) : 0;
            done (n > 0, n > 0 ? report : (report.isNotEmpty() ? report : u8 ("LMMS 프로젝트를 읽지 못했어요.")));
        });
    }

    void importAudio (double atBeat, Done done)
    {
        open (u8 ("오디오 파일 가져오기"), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3", [this, atBeat, done] (const juce::URL& url, const juce::String& name)
        {
            auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress));
            auto* clip = in != nullptr ? session_.importAudio (*in, name, atBeat) : nullptr;
            done (clip != nullptr, clip != nullptr ? u8 ("오디오를 가져왔어요.")
                                                   : (session_.lastImportError().isNotEmpty() ? session_.lastImportError() : u8 ("파일을 열지 못했어요.")));
        });
    }

    void exportMidi (te::MidiClip* onlyClip, Done done)
    {
        const auto name = onlyClip != nullptr ? onlyClip->getName() : session_.projectName();
        const auto clipId = onlyClip != nullptr ? onlyClip->itemID : te::EditItemID();
        save (u8 ("MIDI 파일로 내보내기"), name + ".mid", "*.mid", [this, clipId] (juce::OutputStream& out)
        {
            auto* clip = clipId.isValid() ? dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), clipId)) : nullptr;
            return session_.exportMidi (out, clip);
        }, done, u8 ("MIDI 파일로 내보냈어요."));
    }

    void exportWav (Done done)
    {
        save (u8 ("WAV로 내보내기"), session_.projectName() + ".wav", "*.wav", [this] (juce::OutputStream& out)
        {
            // 렌더러는 파일에 쓰므로 임시 파일에 만든 뒤 옮긴다
            const auto temp = juce::File::createTempFile (".wav");
            bool ok = session_.exportWav (temp);
            if (ok)
            {
                juce::FileInputStream in (temp);
                ok = in.openedOk() && out.writeFromInputStream (in, -1) > 0;
            }
            temp.deleteFile();
            return ok;
        }, done, u8 ("WAV로 내보냈어요."));
    }

    /** 다른 DAW용 프로젝트 (DAWproject 또는 Reaper zip). */
    void exportForDaw (bool reaper, Done done)
    {
        const auto name = session_.projectName() + (reaper ? juce::String (" Reaper.zip") : juce::String (".dawproject"));
        save (reaper ? u8 ("Reaper 프로젝트로 내보내기") : u8 ("DAWproject로 내보내기"), name, reaper ? "*.zip" : "*.dawproject",
              [this, reaper] (juce::OutputStream& out) { return reaper ? session_.exportReaperProject (out) : session_.exportDawProject (out); },
              done, reaper ? u8 ("Reaper 프로젝트(zip)로 내보냈어요.") : u8 ("DAWproject로 내보냈어요. Bitwig·Studio One·Cubase에서 열 수 있어요."));
    }

    /** 오디오 내보내기 (형식·범위·노멀라이즈). stems면 트랙마다 한 파일을 .zip 하나로 묶어 저장한다. */
    void exportAudio (const Session::ExportOptions& o, bool stems, Done done)
    {
        const auto ext = Session::extensionFor (o.format);
        const auto name = session_.projectName() + (stems ? juce::String (" Stems.zip") : ext);
        save (stems ? u8 ("스템 내보내기") : u8 ("오디오 내보내기"), name, stems ? juce::String ("*.zip") : "*" + ext, [this, o, stems, ext] (juce::OutputStream& out)
        {
            if (! stems)
            {
                const auto temp = juce::File::createTempFile (ext);
                bool ok = session_.exportAudio (temp, o);
                if (ok)
                {
                    juce::FileInputStream in (temp);
                    ok = in.openedOk() && out.writeFromInputStream (in, -1) > 0;
                }
                temp.deleteFile();
                return ok;
            }

            const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pocketdaw-stems", {});
            const auto files = session_.exportStems (folder, o);
            juce::ZipFile::Builder zip;
            for (auto& f : files)
                zip.addFile (f, 0, f.getFileName()); // 오디오는 이미 압축이 잘 안 되므로 저장만
            const auto ok = ! files.isEmpty() && zip.writeToStream (out, nullptr);
            folder.deleteRecursively();
            return ok;
        }, done, stems ? u8 ("트랙별 파일을 zip으로 내보냈어요.") : u8 ("오디오로 내보냈어요."));
    }

private:
    static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    void open (const juce::String& title, const juce::String& patterns,
               std::function<void (const juce::URL&, const juce::String& fileName)> use)
    {
        chooser_ = std::make_unique<juce::FileChooser> (title, juce::File(), patterns);
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [this, use] (const juce::FileChooser& fc)
                               {
                                   const auto url = fc.getURLResult();
                                   auto before = std::move (beforeUse);
                                   beforeUse = nullptr;
                                   if (url.isEmpty())
                                       return;
                                   if (before)
                                       before();
                                   juce::String name;
                                   if (url.isLocalFile())
                                       name = url.getLocalFile().getFileName();
                                  #if JUCE_ANDROID
                                   else
                                       name = juce::AndroidDocument::fromDocument (url).getInfo().getName(); // content:// 주소의 보이는 이름
                                  #endif
                                   if (name.isEmpty())
                                       name = juce::URL::removeEscapeChars (url.getFileName()).fromLastOccurrenceOf ("/", false, false);
                                   use (url, name);
                               });
    }

    void save (const juce::String& title, const juce::String& suggestedName, const juce::String& pattern,
               std::function<bool (juce::OutputStream&)> write, Done done, const juce::String& okMessage)
    {
       #if JUCE_ANDROID || JUCE_IOS
        const auto folder = folders::exports();
       #else
        const auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
       #endif
        const auto suggested = folder.getChildFile (juce::File::createLegalFileName (suggestedName));
        chooser_ = std::make_unique<juce::FileChooser> (title, suggested, pattern);
        chooser_->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [write, done, okMessage] (const juce::FileChooser& fc)
                               {
                                   const auto url = fc.getURLResult();
                                   if (url.isEmpty())
                                       return;

                                   bool ok = false;
                                   if (url.isLocalFile())
                                   {
                                       auto f = url.getLocalFile();
                                       f.deleteFile();
                                       juce::FileOutputStream out (f);
                                       ok = out.openedOk() && write (out);
                                       out.flush();
                                   }
                                   else if (auto out = url.createOutputStream())
                                   {
                                       ok = write (*out);
                                   }
                                   done (ok, ok ? okMessage : juce::String::fromUTF8 ("내보내지 못했어요."));
                               });
    }

    Session& session_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace pd
