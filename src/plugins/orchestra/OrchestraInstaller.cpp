#include "OrchestraInstaller.h"

namespace pd::orchestra
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

Installer& Installer::get()
{
    static Installer installer;
    return installer;
}

Installer::Status Installer::status() const
{
    const juce::ScopedLock sl (lock_);
    return status_;
}

void Installer::set (Status s)
{
    {
        const juce::ScopedLock sl (lock_);
        status_ = std::move (s);
    }
    triggerAsyncUpdate();
}

void Installer::handleAsyncUpdate()
{
    const auto s = status();
    if (! s.busy && ! s.failed && s.packId.isNotEmpty())
        Library::get().rescan();
    sendChangeMessage();
}

bool Installer::extract (const juce::File& zipFile, const juce::File& destination, std::function<bool (float)> progress, juce::String& error)
{
    juce::ZipFile zip (zipFile);
    const auto total = zip.getNumEntries();
    if (total == 0)
    {
        error = u8 ("zip을 열지 못했어요 (비었거나 깨졌거나, 4GB가 넘는 zip64일 수 있어요)");
        return false;
    }

    destination.createDirectory();
    const auto root = destination.getFullPathName();
    for (int i = 0; i < total; ++i)
    {
        const auto* entry = zip.getEntry (i);
        const auto target = destination.getChildFile (entry->filename);
        // "../" 같은 이름으로 폴더 밖에 쓰지 않게 한다
        if (! target.isAChildOf (destination))
            continue;
        if (entry->filename.endsWithChar ('/') || entry->filename.endsWithChar ('\\'))
        {
            target.createDirectory();
            continue;
        }
        const auto r = zip.uncompressEntry (i, destination, true);
        if (r.failed())
        {
            error = r.getErrorMessage();
            return false;
        }
        if (progress != nullptr && ! progress ((float) (i + 1) / (float) total))
        {
            error = u8 ("멈췄어요");
            return false;
        }
    }
    juce::ignoreUnused (root);
    return true;
}

void Installer::importZip (const juce::String& packId, const juce::File& zip, bool deleteAfter)
{
    if (status().busy)
        return;
    set ({ true, packId, u8 ("푸는 중…"), 0.0f, false });

    pool_.addJob ([this, packId, zip, deleteAfter]
    {
        juce::String error;
        const auto ok = extract (zip, packFolder (packId), [this, packId] (float p)
        {
            set ({ true, packId, u8 ("푸는 중 ") + juce::String (juce::roundToInt (p * 100.0f)) + "%", p, false });
            return true;
        }, error);
        if (deleteAfter)
            zip.deleteFile();
        set ({ false, packId, ok ? u8 ("다 됐어요") : u8 ("풀지 못했어요: ") + error, 1.0f, ! ok });
    });
}

void Installer::importUrl (const juce::String& packId, const juce::URL& url)
{
    if (url.isLocalFile())
    {
        importZip (packId, url.getLocalFile(), false);
        return;
    }
    if (status().busy)
        return;
    set ({ true, packId, u8 ("파일을 옮기는 중…"), -1.0f, false });

    pool_.addJob ([this, packId, url]
    {
        const auto temp = libraryFolder().getChildFile ("_import-" + packId + ".zip");
        temp.deleteFile();
        bool copied = false;
        if (auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)))
        {
            juce::FileOutputStream out (temp);
            copied = out.openedOk() && out.writeFromInputStream (*in, -1) > 0;
            out.flush();
        }
        if (! copied)
        {
            temp.deleteFile();
            set ({ false, packId, u8 ("파일을 읽지 못했어요"), 0.0f, true });
            return;
        }
        juce::String error;
        const auto ok = extract (temp, packFolder (packId), [this, packId] (float p)
        {
            set ({ true, packId, u8 ("푸는 중 ") + juce::String (juce::roundToInt (p * 100.0f)) + "%", p, false });
            return true;
        }, error);
        temp.deleteFile();
        set ({ false, packId, ok ? u8 ("다 됐어요") : u8 ("풀지 못했어요: ") + error, 1.0f, ! ok });
    });
}

void Installer::download (const juce::String& packId)
{
    auto* pack = findPack (packId);
    if (pack == nullptr || pack->downloadUrl.isEmpty() || status().busy)
        return;
    set ({ true, packId, u8 ("연결하는 중…"), -1.0f, false });

    pool_.addJob ([this, packId, url = pack->downloadUrl]
    {
        const auto temp = libraryFolder().getChildFile ("_download-" + packId + ".zip");
        temp.deleteFile();

        int status = 0;
        juce::StringPairArray headers;
        auto in = juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                         .withConnectionTimeoutMs (20000)
                                                         .withNumRedirectsToFollow (8)
                                                         .withStatusCode (&status)
                                                         .withResponseHeaders (&headers));
        if (in == nullptr || (status != 0 && status >= 400))
        {
            set ({ false, packId, u8 ("받지 못했어요. 인터넷 연결을 확인하거나, 배포 페이지에서 zip을 받아 '가져오기'로 넣어 주세요."), 0.0f, true });
            return;
        }

        const auto total = in->getTotalLength();
        {
            juce::FileOutputStream out (temp);
            if (! out.openedOk())
            {
                set ({ false, packId, u8 ("저장 공간에 쓰지 못했어요"), 0.0f, true });
                return;
            }
            juce::HeapBlock<char> buf (1 << 16);
            juce::int64 done = 0, lastReport = 0;
            for (;;)
            {
                if (auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob(); job != nullptr && job->shouldExit())
                {
                    temp.deleteFile();
                    return; // 앱이 끝나는 중
                }
                const auto n = in->read (buf, 1 << 16);
                if (n <= 0)
                    break;
                if (! out.write (buf, (size_t) n))
                {
                    set ({ false, packId, u8 ("저장 공간이 모자라요"), 0.0f, true });
                    temp.deleteFile();
                    return;
                }
                done += n;
                if (done - lastReport > (1 << 20))
                {
                    lastReport = done;
                    const auto mb = juce::String (juce::roundToInt ((double) done / (1024.0 * 1024.0))) + " MB";
                    set ({ true, packId, u8 ("받는 중 ") + (total > 0 ? juce::String (juce::roundToInt (100.0 * (double) done / (double) total)) + "% · " : juce::String()) + mb,
                           total > 0 ? (float) ((double) done / (double) total) : -1.0f, false });
                }
            }
            out.flush();
        }

        juce::String error;
        const auto ok = extract (temp, packFolder (packId), [this, packId] (float p)
        {
            set ({ true, packId, u8 ("푸는 중 ") + juce::String (juce::roundToInt (p * 100.0f)) + "%", p, false });
            return true;
        }, error);
        temp.deleteFile();
        set ({ false, packId, ok ? u8 ("다 됐어요") : u8 ("풀지 못했어요: ") + error, 1.0f, ! ok });
    });
}

bool Installer::remove (const juce::String& packId)
{
    if (status().busy || findPack (packId) == nullptr)
        return false;
    const auto ok = packFolder (packId).deleteRecursively();
    Library::get().rescan();
    sendChangeMessage();
    return ok;
}

} // namespace pd::orchestra
