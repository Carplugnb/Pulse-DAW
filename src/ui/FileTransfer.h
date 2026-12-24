#pragma once

#include "../engine/ScoreFiles.h"
#include "../engine/ScoreWrite.h"
#include "../engine/VideoTrack.h"
#include "ExportCards.h"
#include "SystemInfo.h"
#include "UrlStream.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/AudioDecode.h"
#include "../engine/DawProject.h"
#include "../engine/SampleLibrary.h"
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

    ~FileTransfer() { *alive_ = false; }

    /** 다음 가져오기에서 파일을 고르고 읽은 뒤, 곡에 넣기 직전에 한 번 부른다 (고르기를 취소하거나 못 읽으면 부르지 않는다). */
    std::function<void()> beforeUse;
    /** 파일을 베끼고 푸는 동안 알릴 한 줄 (끝나면 빈 글자) */
    std::function<void (const juce::String&)> onWorking;

    enum class Kind { audio, midi, lmms, dawproject, score };
    /** 이름으로, 이름에 확장자가 없으면(안드로이드의 어떤 주소들) 내용으로 */
    static Kind kindOf (const juce::String& name, const juce::File& file)
    {
        const auto ext = name.fromLastOccurrenceOf (".", true, false).toLowerCase();
        if (ext == ".mid" || ext == ".midi" || ext == ".smf")
            return Kind::midi;
        if (ext == ".mmp" || ext == ".mmpz")
            return Kind::lmms;
        if (ext == ".dawproject")
            return Kind::dawproject;
        if (scorefile::canRead (ext))
            return Kind::score;
        char head[4] {};
        juce::FileInputStream in (file);
        if (in.openedOk() && in.read (head, 4) == 4)
        {
            if (std::memcmp (head, "MThd", 4) == 0)
                return Kind::midi;
            if (std::memcmp (head, "PK\3\4", 4) == 0)
                return Kind::dawproject;
        }
        return Kind::audio;
    }

    /** 무엇이든 한 번에, 여러 개도: 오디오 · 휴대폰 녹음 · 동영상의 소리 · MIDI · DAWproject · LMMS · 노래와 악보(ScoreFiles.h). 종류는 파일을 보고 안다.
        베끼고 푸는 일은 뒤에서 하므로 화면이 멈추지 않는다. 오디오 여러 개(스템)는 저마다 새 트랙에, 같은 자리에서 시작한다. */
    void importFiles (double atBeat, Done done)
    {
        pick (u8 ("파일 가져오기"), "*", true, [this, atBeat, done] (std::vector<Picked> picked) { importPicked (std::move (picked), atBeat, done); });
    }

    struct Picked
    {
        juce::URL url;
        juce::String name;
    };
    /** 마지막으로 가져온 것 가운데 첫 파일의 이름 (확장자 없이). 새 곡의 이름으로 쓴다. */
    const juce::String& firstName() const { return firstName_; }

    /** 고른 파일들을 넣는다 (시험은 여기로 바로 들어온다). */
    void importPicked (std::vector<Picked> picked, double atBeat, Done done)
    {
        if (onWorking)
            onWorking (picked.size() > 1 ? u8 ("파일 ") + juce::String ((int) picked.size()) + u8 ("개를 가져오는 중…") : u8 ("가져오는 중…"));
        auto before = std::move (beforeUse);
        beforeUse = nullptr;
        juce::Thread::launch ([this, alive = alive_, picked = std::move (picked), atBeat, done, before]
        {
            const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pulse-import", {}, false);
            folder.createDirectory();
            std::vector<Ready> ready;
            for (const auto& p : picked)
            {
                Ready r;
                r.name = p.name;
                r.file = folder.getNonexistentChildFile (samples::legalFileName (juce::File::createLegalFileName (p.name)).upToLastOccurrenceOf (".", false, false),
                                                         p.name.contains (".") ? p.name.fromLastOccurrenceOf (".", true, false).toLowerCase() : juce::String(), false);
                auto in = ui::openUrlStream (p.url);
                juce::FileOutputStream out (r.file);
                if (in == nullptr || ! out.openedOk() || out.writeFromInputStream (*in, -1) <= 0)
                    r.error = u8 ("파일을 열지 못했어요.");
                out.flush();
                in.reset();
                if (r.error.isEmpty())
                {
                    r.kind = kindOf (r.name, r.file);
                    if (r.kind == Kind::audio)
                    {
                        const auto wav = audiofiles::playable (r.file, folder, r.error);
                        // 동영상은 그림도 곡에 붙인다: 보면서 만들고, 다 되면 그 영상에 입혀 내보낸다 (VideoTrack.h). 소리가 없는 영상도 된다
                        if (phonevideo::available() && phonevideo::looksLikeVideo (r.name))
                        {
                            r.film = r.file;
                            r.error = {};
                        }
                        else if (wav != r.file)
                            r.file.deleteFile();
                        r.file = wav;
                    }
                    else if (r.kind == Kind::dawproject)
                        r.song = dawproject::unpack (r.file, folder.getChildFile ("song"), r.error);
                    else if (r.kind == Kind::score)
                        r.score = scorefile::read (r.file, r.error);
                }
                ready.push_back (std::move (r));
            }
            juce::MessageManager::callAsync ([this, alive, ready = std::move (ready), folder, atBeat, done, before]
            {
                if (*alive)
                {
                    if (onWorking)
                        onWorking ({});
                    place (ready, atBeat, done, before);
                }
                folder.deleteRecursively();
            });
        });
    }

    void exportMidi (te::MidiClip* onlyClip, Done done)
    {
        const auto name = onlyClip != nullptr ? onlyClip->getName() : session_.projectName();
        const auto clipId = onlyClip != nullptr ? onlyClip->itemID : te::EditItemID();
        save (name + ".mid", [this, clipId] (juce::OutputStream& out)
        {
            auto* clip = clipId.isValid() ? dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), clipId)) : nullptr;
            return session_.exportMidi (out, clip);
        }, done, u8 ("MIDI 파일로 내보냈어요."));
    }

    /** 노래 파일: 노래하는 트랙들의 음과 가사를 다른 노래 프로그램이 여는 꼴로. only 를 주면 그 트랙만 */
    void exportScore (const juce::String& extension, te::AudioTrack* only, Done done)
    {
        auto song = scorefile::scoreOf (session_, only);
        if (song.tracks.empty())
        {
            done (false, only != nullptr ? u8 ("이 트랙에는 음이 없어요.") : u8 ("노래하는 트랙이 없어요. + → 노래하는 목소리로 만들어요."));
            return;
        }
        auto one = false;
        for (const auto& f : scorefile::writable())
            one = one || (extension == f.extension && f.oneTrack);
        const auto left = one ? (int) song.tracks.size() - 1 : 0;
        const auto name = (only != nullptr || one ? session_.projectName() + " - " + song.tracks.front().name : session_.projectName()) + extension;
        save (name, [song = std::move (song), extension, title = session_.projectName()] (juce::OutputStream& out) { return scorefile::write (song, extension, title, out); },
              done, u8 ("노래 파일로 내보냈어요.") + (left > 0 ? u8 (" 이 형식은 트랙 하나만 담아서 첫 트랙만 넣었어요.") : juce::String()));
    }
    /** 어느 프로그램으로 보낼지 고르는 항목들 */
    void addScoreItems (juce::PopupMenu& m, te::EditItemID only, Done done)
    {
        for (const auto& f : scorefile::writable())
            m.addItem (u8 (f.programs) + " (" + f.extension + ")", [this, extension = juce::String (f.extension), only, done]
            {
                exportScore (extension, only.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), only)) : nullptr, done);
            });
    }

    /** 다른 DAW용 프로젝트 (DAWproject 또는 Reaper zip). */
    void exportForDaw (bool reaper, Done done)
    {
        const auto name = session_.projectName() + (reaper ? juce::String (" Reaper.zip") : juce::String (".dawproject"));
        save (name, [this, reaper] (juce::OutputStream& out) { return reaper ? session_.exportReaperProject (out) : session_.exportDawProject (out); },
              done, reaper ? u8 ("Reaper 프로젝트(zip)로 내보냈어요.") : u8 ("DAWproject로 내보냈어요. Bitwig·Studio One·Cubase에서 열 수 있어요."));
    }

    /** 오디오 내보내기 (형식·범위·노멀라이즈). stems면 트랙마다 한 파일을 .zip 하나로 묶는다.
        뒤에서 만들고 그동안 진행 카드가 화면을 덮는다 (취소할 수 있다). 다 되면 저장하고 공유를 권한다. */
    void exportAudio (const Session::ExportOptions& o, bool stems, Done done)
    {
        const auto ext = Session::extensionFor (o.format);
        const auto name = juce::File::createLegalFileName (session_.projectName() + (stems ? juce::String (" Stems.zip") : ext));
        const auto folder = freshFolder();
        const auto card = showProgress (u8 ("내보내는 중…"), [this] { return session_.exportProgress(); }, [this] { session_.cancelExport(); });
        session_.startExport (stems ? folder.getChildFile ("stems") : folder.getChildFile (name), o, stems,
                              [this, alive = alive_, folder, name, stems, done, card] (juce::Array<juce::File> files, juce::String error)
        {
            if (! *alive || files.isEmpty())
            {
                folder.deleteRecursively();
                hide (card);
                if (*alive && error.isNotEmpty())
                    done (false, u8 ("내보내지 못했어요. ") + error);
                return; // 취소했으면 조용히
            }
            if (card != nullptr)
                card->setTitleText (u8 ("저장하는 중…"));
            deliver (folder, name, stems ? u8 ("트랙별 파일을 zip으로 내보냈어요.") : u8 ("오디오로 내보냈어요."), done, card, [files, stems, target = folder.getChildFile (name)]
            {
                if (! stems)
                    return target.existsAsFile();
                juce::ZipFile::Builder zip;
                for (auto& f : files)
                    zip.addFile (f, 0, f.getFileName()); // 오디오는 이미 압축이 잘 안 되므로 저장만
                juce::FileOutputStream out (target);
                return out.openedOk() && zip.writeToStream (out, nullptr);
            });
        });
    }

    /** 화면이 겹침 화면을 띄우는 길 (MainComponent 가 하나 이어 두면 어느 화면의 FileTransfer 든 쓴다) */
    static inline std::function<void (std::unique_ptr<juce::Component>)> showOver;
    /** 한 줄 알림 (부른 화면이 이미 닫혔을 때) */
    static inline std::function<void (const juce::String&)> tell;

private:
    static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }
    /** 뒤에 을 · 를 */
    static juce::String withObject (const juce::String& word)
    {
        const auto last = word.getLastCharacter();
        return word + (last >= 0xac00 && last <= 0xd7a3 && (last - 0xac00) % 28 != 0 ? u8 ("을") : u8 ("를"));
    }

    struct Ready
    {
        juce::File file;
        juce::String name, error;
        Kind kind = Kind::audio;
        std::optional<dawproject::Bundle> song; // DAWproject 이면 풀어 둔 곡
        juce::File film;                        // 동영상이면 그 파일
        std::optional<scorefile::Song> score;   // 보컬로이드 · UTAU · Synthesizer V · MusicXML 이면 읽어 둔 음과 가사
    };

    /** 풀어 둔 파일을 곡에 넣는다 (메시지 스레드) */
    void place (const std::vector<Ready>& ready, double atBeat, const Done& done, const std::function<void()>& before)
    {
        firstName_ = ready.empty() ? juce::String() : ready.front().name.contains (".") ? ready.front().name.upToLastOccurrenceOf (".", false, false) : ready.front().name;
        // DAWproject 는 곡 하나라서 새 프로젝트로 연다
        for (const auto& r : ready)
            if (r.song.has_value())
            {
                juce::String report;
                const auto ok = session_.importDawProject (*r.song, firstName_, report) > 0;
                done (ok, report);
                return;
            }

        juce::StringArray good, bad;
        for (const auto& r : ready)
            if (r.error.isNotEmpty())
                bad.addIfNotAlreadyThere (ready.size() > 1 ? r.name + ": " + r.error : r.error);
        if (bad.size() < (int) ready.size() && before)
            before();

        int audio = 0, midi = 0, films = 0;
        juce::String lmms;
        for (const auto& r : ready)
        {
            if (r.error.isNotEmpty())
                continue;
            if (r.film.existsAsFile() && films == 0)
            {
                const auto media = session_.audioFolder();
                media.createDirectory();
                const auto kept = media.getNonexistentChildFile (r.film.getFileNameWithoutExtension(), r.film.getFileExtension(), false);
                if (r.film.moveFileTo (kept))
                {
                    session_.video().set (kept, r.name, session_.beatsToSeconds (atBeat)); // 소리와 같은 자리에서
                    ++films;
                }
                if (! r.file.existsAsFile()) // 소리가 없는 영상
                    continue;
            }
            if (r.kind == Kind::audio)
            {
                if (session_.importAudioFile (r.file, r.name, atBeat) != nullptr)
                    ++audio;
                else
                    bad.addIfNotAlreadyThere (session_.lastImportError());
            }
            else if (r.kind == Kind::midi)
            {
                if (const auto n = session_.importMidiFile (r.file, 0.0); n > 0)
                    midi += n;
                else
                    bad.addIfNotAlreadyThere (u8 ("MIDI 파일을 읽지 못했어요."));
            }
            else if (r.score.has_value())
            {
                juce::String text;
                if (session_.importScore (*r.score, 0.0, text) > 0)
                    lmms = text;
                else
                    bad.addIfNotAlreadyThere (u8 ("이 파일에는 음이 없어요"));
            }
            else
            {
                juce::FileInputStream in (r.file);
                juce::String text;
                if (session_.importLmms (in, r.name, text) > 0)
                    lmms = text;
                else
                    bad.addIfNotAlreadyThere (text.isNotEmpty() ? text : u8 ("LMMS 프로젝트를 읽지 못했어요."));
            }
        }
        if (films > 0)
            good.add (u8 ("영상"));
        if (audio > 0)
            good.add (audio == 1 ? u8 ("오디오") : u8 ("오디오 ") + juce::String (audio) + u8 ("개"));
        if (midi > 0)
            good.add (u8 ("MIDI 트랙 ") + juce::String (midi) + u8 ("개"));
        auto report = lmms;
        if (! good.isEmpty())
            report = withObject (good.joinIntoString (u8 (" · "))) + u8 (" 가져왔어요.") + (lmms.isNotEmpty() ? " " + lmms : juce::String());
        done (report.isNotEmpty(), (report + " " + bad.joinIntoString (" ")).trim());
    }

    void pick (const juce::String& title, const juce::String& patterns, bool several, std::function<void (std::vector<Picked>)> use)
    {
        chooser_ = std::make_unique<juce::FileChooser> (title, juce::File(), patterns);
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                   | (several ? juce::FileBrowserComponent::canSelectMultipleItems : 0),
                               [use] (const juce::FileChooser& fc)
                               {
                                   std::vector<Picked> picked;
                                   for (const auto& url : fc.getURLResults())
                                   {
                                       if (url.isEmpty())
                                           continue;
                                       juce::String name;
                                       if (url.isLocalFile())
                                           name = url.getLocalFile().getFileName();
                                      #if JUCE_ANDROID
                                       else
                                           name = juce::AndroidDocument::fromDocument (url).getInfo().getName(); // content:// 주소의 보이는 이름
                                      #endif
                                       if (name.isEmpty())
                                           name = juce::URL::removeEscapeChars (url.getFileName()).fromLastOccurrenceOf ("/", false, false);
                                       picked.push_back ({ url, name });
                                   }
                                   if (! picked.empty())
                                       use (std::move (picked));
                               });
    }

    static juce::File freshFolder()
    {
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("pulse-export", {}, false);
        folder.createDirectory();
        return folder;
    }

    using Card = juce::Component::SafePointer<ProgressCard>;
    static Card showProgress (const juce::String& title, std::function<float()> progress, std::function<void()> cancel)
    {
        if (! showOver)
            return {};
        auto card = std::make_unique<ProgressCard> (title, std::move (progress), std::move (cancel));
        Card weak (card.get());
        showOver (std::move (card));
        return weak;
    }
    static void hide (const Card& card)
    {
        if (card != nullptr && card->onClose)
            card->onClose();
    }

    /** folder/name 을 make 로 마저 만들어(뒤의 스레드) 사람에게 준다. 안드로이드 10+ 는 음악 · 다운로드 폴더에 저장하고 공유를 권한다.
        다른 곳에서는 저장할 곳을 묻는다. 끝나면 folder 를 지운다. */
    void deliver (const juce::File& folder, const juce::String& name, const juce::String& okMessage, Done done, Card card, std::function<bool()> make)
    {
        juce::Thread::launch ([this, alive = alive_, folder, name, okMessage, done, card, make]
        {
            const auto file = folder.getChildFile (name);
            const auto ok = make();
            const auto mime = systeminfo::mimeOf (name);
            const auto uri = ok ? systeminfo::saveToShared (file, name, mime) : juce::String();
            juce::MessageManager::callAsync ([this, alive, folder, file, name, okMessage, done, card, ok, uri, mime]
            {
                hide (card);
                if (! *alive || ! ok)
                {
                    folder.deleteRecursively();
                    if (*alive)
                        done (false, u8 ("내보내지 못했어요. 저장 공간이 모자라지 않은지 봐 주세요."));
                    return;
                }
                if (uri.isEmpty() || ! showOver)
                {
                    askWhere (folder, file, name, done, okMessage);
                    return;
                }
                auto page = std::make_unique<ExportDonePage> (name, mime.startsWith ("audio/") ? u8 ("휴대폰의 음악 폴더(Music/Pulse)에 저장했어요") : mime.startsWith ("video/") ? u8 ("휴대폰의 동영상 폴더(Movies/Pulse)에 저장했어요. 갤러리에서도 보여요") : u8 ("휴대폰의 다운로드 폴더(Download/Pulse)에 저장했어요"),
                                                              [uri, mime, name] { systeminfo::shareUri (uri, mime, name); },
                                                              [this, alive, folder, file, name, okMessage, done] { if (*alive) askWhere (folder, file, name, done, okMessage); });
                showOver (std::make_unique<ui::Sheet> (u8 ("다 됐어요"), std::move (page)));
                done (true, {});
            });
        });
    }

    /** 만들어 둔 파일을 고른 자리에 베낀다 */
    void askWhere (const juce::File& folder, const juce::File& file, const juce::String& name, Done done, const juce::String& okMessage)
    {
       #if JUCE_ANDROID || JUCE_IOS
        const auto start = folders::exports();
       #else
        const auto start = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
       #endif
        chooser_ = std::make_unique<juce::FileChooser> (u8 ("저장할 곳"), start.getChildFile (name), "*" + file.getFileExtension());
        chooser_->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [folder, file, done, okMessage] (const juce::FileChooser& fc)
                               {
                                   const auto url = fc.getURLResult();
                                   if (url.isEmpty())
                                       return; // 임시 파일은 다음에 켤 때 정리된다 (다시 고를 수 있게 지금은 둔다)
                                   juce::FileInputStream in (file);
                                   bool ok = false;
                                   if (url.isLocalFile())
                                   {
                                       auto f = url.getLocalFile();
                                       f.deleteFile();
                                       juce::FileOutputStream out (f);
                                       ok = in.openedOk() && out.openedOk() && out.writeFromInputStream (in, -1) > 0;
                                       out.flush();
                                   }
                                   else if (auto out = url.createOutputStream())
                                       ok = in.openedOk() && out->writeFromInputStream (in, -1) > 0;
                                   if (ok)
                                       folder.deleteRecursively();
                                   done (ok, ok ? okMessage : juce::String::fromUTF8 ("내보내지 못했어요."));
                               });
    }

    /** 바로 쓸 수 있는 것(MIDI · 다른 DAW 의 곡): 임시 파일에 쓴 다음 deliver 와 같은 길로 */
    void save (const juce::String& suggestedName, std::function<bool (juce::OutputStream&)> write, Done done, const juce::String& okMessage)
    {
        const auto name = juce::File::createLegalFileName (suggestedName);
        const auto folder = freshFolder();
        bool ok = false;
        {
            juce::FileOutputStream out (folder.getChildFile (name));
            ok = out.openedOk() && write (out);
            out.flush();
        }
        deliver (folder, name, okMessage, done, {}, [ok] { return ok; });
    }

    Session& session_;
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::String firstName_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool> (true);
};

} // namespace pd
