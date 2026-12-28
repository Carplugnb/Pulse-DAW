// SPDX-License-Identifier: BSD-2-Clause

// Copyright (c) 2019-2020, Paul Ferrand, Andrea Zanellato
// All rights reserved.

// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:

// 1. Redistributions of source code must retain the above copyright notice, this
//    list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright notice,
//    this list of conditions and the following disclaimer in the documentation
//    and/or other materials provided with the distribution.

// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
// ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
// (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
// LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
// ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
// SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "FilePool.h"
#include "AudioReader.h"
#include "Buffer.h"
#include "AudioBuffer.h"
#include "AudioSpan.h"
#include "Config.h"
#include "utility/SwapAndPop.h"
#include "utility/Debug.h"
#include "utility/U8Strings.h"
#include <absl/types/span.h>
#include <absl/strings/match.h>
#include <absl/memory/memory.h>
#include <algorithm>
#include <condition_variable>
#include <list>
#include <memory>
#include <mutex>
#include <thread>
#include <system_error>
#include <atomic_queue/defs.h>
#if defined(_WIN32)
#include <windows.h>
#elif defined(__ANDROID__)
#include <sys/resource.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#else
#include <pthread.h>
#endif
using namespace std::placeholders;

// PocketDAW: a file that is being read, a part at a time
struct sfz::FilePool::Load
{
    FilePool* pool { nullptr };
    std::shared_ptr<FileId> id;
    FileData* data { nullptr };
    std::chrono::steady_clock::time_point asked { std::chrono::steady_clock::now() };
    AudioReaderPtr reader {};
    size_t frames { 0 }; // read so far

    /** When the note that asked for the file has played all there is of it */
    std::chrono::steady_clock::time_point dry() const noexcept
    {
        const double rate = reader ? max(1.0, static_cast<double>(reader->sampleRate())) : config::defaultSampleRate;
        return asked + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(static_cast<double>(frames) / rate));
    }
};

/**
 * PocketDAW: the threads that read the files of every pool.
 *
 * Upstream reads whole files in the order in which they were asked for. The first chord of a song asks for dozens of
 * long samples at once, and decoding those takes longer than their preloaded parts last: the notes at the back of the
 * queue ended there. Here a file gets a short turn at a time, and the one whose note would run dry first goes first.
 * Files that no note uses any more are finished when there is nothing else to do.
 */
class sfz::FilePool::Loader
{
public:
    static std::shared_ptr<Loader> shared()
    {
        static std::mutex creation;
        static std::weak_ptr<Loader> current;
        std::lock_guard<std::mutex> guard { creation };
        std::shared_ptr<Loader> loader = current.lock();
        if (!loader) {
            loader = std::make_shared<Loader>();
            current = loader;
        }
        return loader;
    }

    Loader()
    {
        const unsigned cores = std::thread::hardware_concurrency();
        for (unsigned i = 0, n = (cores > 2) ? (cores - 2) : 1; i < n; ++i)
            threads.emplace_back([this] { run(); });
    }

    ~Loader()
    {
        {
            std::lock_guard<std::mutex> guard { mutex };
            stopping = true;
        }
        work.notify_all();
        for (std::thread& thread : threads)
            thread.join();
    }

    void add(std::unique_ptr<Load> load)
    {
        {
            std::lock_guard<std::mutex> guard { mutex };
            waiting.push_back(std::move(load));
        }
        work.notify_one();
    }

    /** Wait until all that the pool asked for has been read */
    void waitFor(const FilePool* pool)
    {
        std::unique_lock<std::mutex> lock { mutex };
        done.wait(lock, [&] { return !has(pool); });
    }

    /** Drop what the pool asked for. Nobody touches its files after this */
    void forget(const FilePool* pool)
    {
        std::unique_lock<std::mutex> lock { mutex };
        waiting.erase(std::remove_if(waiting.begin(), waiting.end(),
            [pool](const std::unique_ptr<Load>& load) { return load->pool == pool; }), waiting.end());
        for (Turn& turn : turns)
            turn.dropped = turn.dropped || turn.pool == pool;
        done.wait(lock, [&] { return !has(pool); });
    }

private:
    struct Turn { const FilePool* pool; bool dropped; };

    bool has(const FilePool* pool) const
    {
        return absl::c_any_of(waiting, [pool](const std::unique_ptr<Load>& load) { return load->pool == pool; })
            || absl::c_any_of(turns, [pool](const Turn& turn) { return turn.pool == pool; });
    }

    std::unique_ptr<Load> takeMostUrgent()
    {
        const auto isBefore = [](const std::unique_ptr<Load>& a, const std::unique_ptr<Load>& b) {
            const bool heardA = a->data->readerCount > 0, heardB = b->data->readerCount > 0;
            return heardA != heardB ? heardA : a->dry() < b->dry();
        };
        const auto it = absl::c_min_element(waiting, isBefore);
        std::unique_ptr<Load> load = std::move(*it);
        waiting.erase(it);
        return load;
    }

    void run()
    {
        raiseCurrentThreadPriority();
        std::unique_lock<std::mutex> lock { mutex };
        while (true) {
            work.wait(lock, [this] { return stopping || !waiting.empty(); });
            if (stopping)
                return;

            std::unique_ptr<Load> load = takeMostUrgent();
            const auto turn = turns.insert(turns.end(), Turn { load->pool, false });
            lock.unlock();
            const bool more = load->pool->loadPart(*load);
            if (!more)
                load->reader.reset(); // closes the file
            lock.lock();

            const bool again = more && !turn->dropped;
            turns.erase(turn);
            if (again)
                waiting.push_back(std::move(load));
            else
                done.notify_all();
        }
    }

    std::mutex mutex;
    std::condition_variable work, done;
    std::vector<std::unique_ptr<Load>> waiting;
    std::list<Turn> turns; // in progress, one for each busy thread
    bool stopping { false };
    std::vector<std::thread> threads;
};

void readBaseFile(sfz::AudioReader& reader, sfz::FileAudioBuffer& output, uint32_t numFrames)
{
    output.reset();
    output.resize(numFrames);

    const unsigned channels = reader.channels();

    if (channels == 1) {
        output.addChannel();
        output.clear();
        reader.readNextBlock(output.channelWriter(0), numFrames);
    } else if (channels == 2) {
        output.addChannel();
        output.addChannel();
        output.clear();
        sfz::Buffer<float> tempReadBuffer { 2 * numFrames };
        reader.readNextBlock(tempReadBuffer.data(), numFrames);
        sfz::readInterleaved(tempReadBuffer, output.getSpan(0), output.getSpan(1));
    }
}

sfz::FileAudioBuffer readFromFile(sfz::AudioReader& reader, uint32_t numFrames)
{
    sfz::FileAudioBuffer baseBuffer;
    readBaseFile(reader, baseBuffer, numFrames);
    return baseBuffer;
}

sfz::FilePool::FilePool()
    : filesToLoad(alignedNew<FileQueue>()),
      loader(Loader::shared())
{
    lastUsedFiles.reserve(config::maxVoices);
    garbageToCollect.reserve(config::maxVoices);
}

sfz::FilePool::~FilePool()
{
    std::error_code ec;

    garbageFlag = false;
    semGarbageBarrier.post(ec);
    garbageThread.join();

    dispatchFlag = false;
    dispatchBarrier.post(ec);
    dispatchThread.join();

    loader->forget(this);
}

fs::path sfz::FilePool::samplePath(const std::string& filename) const
{
    // rootDirectory already carries the extended-length prefix on Windows, where
    // the OS does not resolve '..' or convert '/'; normalize lexically and use
    // native separators so the joined path is valid for file APIs
    return (rootDirectory / filename).lexically_normal().make_preferred();
}

bool sfz::FilePool::checkSample(std::string& filename) const noexcept
{
    fs::path path { samplePath(filename) };
    std::error_code ec;
    if (fs::exists(path, ec))
        return true;

    fs::path oldPath = std::move(path);
    path = oldPath.root_path();

    static const fs::path dot { "." };
    static const fs::path dotdot { ".." };

    for (const fs::path& part : oldPath.relative_path()) {
        if (part == dot || part == dotdot) {
            path /= part;
            continue;
        }

        if (fs::exists(path / part, ec)) {
            path /= part;
            continue;
        }

        auto it = path.empty() ? fs::directory_iterator { dot, ec } : fs::directory_iterator { path, ec };
        if (ec) {
            DBG("Error creating a directory iterator for " << filename << " (Error code: " << ec.message() << ")");
            return false;
        }

        auto searchPredicate = [&part](const fs::directory_entry &ent) -> bool {
            return absl::EqualsIgnoreCase(
                u8EncodedString(ent.path().filename()), u8EncodedString(part));
        };

        while (it != fs::directory_iterator {} && !searchPredicate(*it))
            it.increment(ec);

        if (it == fs::directory_iterator {}) {
            DBG("File not found, could not resolve " << filename);
            return false;
        }

        path /= it->path().filename();
    }

    const auto newPath = fs::relative(path, rootDirectory, ec);
    if (ec) {
        DBG("Error extracting the new relative path for " << filename << " (Error code: " << ec.message() << ")");
        return false;
    }
    DBG("Updating " << filename << " to " << newPath);
    filename = u8EncodedString(newPath);
    return true;
}

bool sfz::FilePool::checkSampleId(FileId& fileId) const noexcept
{
    if (loadedFiles.contains(fileId))
        return true;

    std::string filename = fileId.filename();
    bool result = checkSample(filename);
    if (result)
        fileId = FileId(std::move(filename), fileId.isReverse());
    return result;
}

absl::optional<sfz::FileInformation> getReaderInformation(sfz::AudioReader* reader) noexcept
{
    const unsigned channels = reader->channels();
    if (channels != 1 && channels != 2)
        return {};

    sfz::FileInformation returnedValue;
    returnedValue.end = static_cast<uint32_t>(reader->frames()) - 1;
    returnedValue.sampleRate = static_cast<double>(reader->sampleRate());
    returnedValue.numChannels = static_cast<int>(channels);

    // Check for instrument info
    sfz::InstrumentInfo instrumentInfo {};
    if (reader->getInstrumentInfo(instrumentInfo)) {
        returnedValue.rootKey = clamp<uint8_t>(instrumentInfo.basenote, 0, 127);
        if (reader->type() == sfz::AudioReaderType::Forward) {
            if (instrumentInfo.loop_count > 0) {
                returnedValue.hasLoop = true;
                returnedValue.loopStart = instrumentInfo.loops[0].start;
                returnedValue.loopEnd =
                    min(returnedValue.end, static_cast<int64_t>(instrumentInfo.loops[0].end - 1));
            }
        } else {
            // TODO loops ignored when reversed
            //   prehaps it can make use of SF_LOOP_BACKWARD?
        }
    }

    // Check for wavetable info
    sfz::WavetableInfo wt {};
    if (reader->getWavetableInfo(wt))
        returnedValue.wavetable = wt;

    return returnedValue;
}

absl::optional<sfz::FileInformation> sfz::FilePool::checkExistingFileInformation(const FileId& fileId) noexcept
{
    const auto loadedFile = loadedFiles.find(fileId);
    if (loadedFile != loadedFiles.end())
        return loadedFile->second.information;

    const auto preloadedFile = preloadedFiles.find(fileId);
    if (preloadedFile != preloadedFiles.end())
        return preloadedFile->second.information;

    return {};
}

absl::optional<sfz::FileInformation> sfz::FilePool::getFileInformation(const FileId& fileId) noexcept
{
    auto existingInformation = checkExistingFileInformation(fileId);
    if (existingInformation)
        return existingInformation;

    const fs::path file { samplePath(fileId.filename()) };

    if (!fs::exists(file))
        return {};

    AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());
    return getReaderInformation(reader.get());
}

bool sfz::FilePool::preloadFile(const FileId& fileId, uint32_t maxOffset) noexcept
{
    const auto loadedFile = loadedFiles.find(fileId);
    if (loadedFile != loadedFiles.end()) {
        loadedFile->second.preloadCallCount++;
        return true;
    }

    auto fileInformation = getFileInformation(fileId);
    if (!fileInformation)
        return false;

    fileInformation->maxOffset = maxOffset;
    const fs::path file { samplePath(fileId.filename()) };
    AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());

    const auto frames = static_cast<uint32_t>(reader->frames());
    const auto framesToLoad = [&]() {
        if (loadInRam)
            return frames;
        else
            return min(frames, maxOffset + preloadSize);
    }();

    const auto existingFile = preloadedFiles.find(fileId);
    if (existingFile != preloadedFiles.end()) {
        auto& fileData = existingFile->second;
        if (framesToLoad > fileData.preloadedData.getNumFrames()) {
            fileData.information.maxOffset = maxOffset;
            fileData.preloadedData = readFromFile(*reader, framesToLoad);
            fileData.fullyLoaded = frames == framesToLoad;
        }
        fileData.preloadCallCount++;
    } else {
        fileInformation->sampleRate = static_cast<double>(reader->sampleRate());
        auto insertedPair = preloadedFiles.insert_or_assign(fileId, {
            readFromFile(*reader, framesToLoad),
            *fileInformation
        });

        insertedPair.first->second.preloadCallCount++;
        insertedPair.first->second.status = FileData::Status::Preloaded;
        insertedPair.first->second.fullyLoaded = framesToLoad == frames;
    }

    return true;
}

void sfz::FilePool::resetPreloadCallCounts() noexcept
{
    for (auto& preloadedFile: preloadedFiles)
        preloadedFile.second.preloadCallCount = 0;

    for (auto& loadedFile: loadedFiles)
        loadedFile.second.preloadCallCount = 0;
}

void sfz::FilePool::removeUnusedPreloadedData() noexcept
{
    for (auto it = preloadedFiles.begin(), end = preloadedFiles.end(); it != end; ) {
        auto copyIt = it++;
        if (copyIt->second.preloadCallCount == 0) {
            DBG("[sfizz] Removing unused preloaded data: " << copyIt->first.filename());
            preloadedFiles.erase(copyIt);
        }
    }

    for (auto it = loadedFiles.begin(), end = loadedFiles.end(); it != end; ) {
        auto copyIt = it++;
        if (copyIt->second.preloadCallCount == 0) {
            DBG("[sfizz] Removing unused loaded data: " << copyIt->first.filename());
            loadedFiles.erase(copyIt);
        }
    }
}

sfz::FileDataHolder sfz::FilePool::loadFile(const FileId& fileId) noexcept
{
    auto fileInformation = getFileInformation(fileId);
    if (!fileInformation)
        return {};

    const auto existingFile = loadedFiles.find(fileId);
    if (existingFile != loadedFiles.end()) {
        existingFile->second.preloadCallCount++;
        return { &existingFile->second };
    }

    const fs::path file { samplePath(fileId.filename()) };
    AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());

    const auto frames = static_cast<uint32_t>(reader->frames());
    auto insertedPair = loadedFiles.insert_or_assign(fileId, {
        readFromFile(*reader, frames),
        *fileInformation
    });
    insertedPair.first->second.preloadCallCount++;
    insertedPair.first->second.status = FileData::Status::Preloaded;
    insertedPair.first->second.fullyLoaded = true;
    return { &insertedPair.first->second };
}

sfz::FileDataHolder sfz::FilePool::loadFromRam(const FileId& fileId, const std::vector<char>& data) noexcept
{
    const auto loaded = loadedFiles.find(fileId);
    if (loaded != loadedFiles.end())
        return { &loaded->second };

    auto reader = createAudioReaderFromMemory(data.data(), data.size(), fileId.isReverse());
    auto fileInformation = getReaderInformation(reader.get());
    const auto frames = static_cast<uint32_t>(reader->frames());
    auto insertedPair = loadedFiles.insert_or_assign(fileId, {
        readFromFile(*reader, frames),
        *fileInformation
    });
    insertedPair.first->second.preloadCallCount++;
    insertedPair.first->second.status = FileData::Status::Preloaded;
    insertedPair.first->second.fullyLoaded = true;
    DBG("Added a file " << fileId.filename());
    return { &insertedPair.first->second };
}

sfz::FileDataHolder sfz::FilePool::getFilePromise(const std::shared_ptr<FileId>& fileId) noexcept
{
    const auto loaded = loadedFiles.find(*fileId);
    if (loaded != loadedFiles.end())
        return { &loaded->second };

    const auto preloaded = preloadedFiles.find(*fileId);
    if (preloaded == preloadedFiles.end()) {
        DBG("[sfizz] File not found in the preloaded files: " << fileId->filename());
        return {};
    }

    auto& fileData = preloaded->second;
    if (!fileData.fullyLoaded) {
        QueuedFileData queuedData { fileId, &fileData };
        if (!filesToLoad->try_push(queuedData)) {
            DBG("[sfizz] Could not enqueue the file to load for " << fileId << " (queue capacity " << filesToLoad->capacity() << ")");
            return {};
        }

        std::error_code ec;
        dispatchBarrier.post(ec);
        ASSERT(!ec);
    }

    return { &preloaded->second };
}

void sfz::FilePool::setPreloadSize(uint32_t preloadSize) noexcept
{
    this->preloadSize = preloadSize;
    if (loadInRam)
        return;

    // Update all the preloaded sizes
    for (auto& preloadedFile : preloadedFiles) {
        auto& fileId = preloadedFile.first;
        auto& fileData = preloadedFile.second;
        const auto maxOffset = fileData.information.maxOffset;
        fs::path file { samplePath(fileId.filename()) };
        AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());
        const auto frames = reader->frames();
        const auto framesToLoad = min(frames, maxOffset + preloadSize);
        fileData.preloadedData = readFromFile(*reader, static_cast<uint32_t>(framesToLoad));
        fileData.fullyLoaded = frames == framesToLoad;
    }
}

// PocketDAW: reads the next part of a file. True while there is more
bool sfz::FilePool::loadPart(Load& load) noexcept
{
    constexpr size_t firstPart { 24576 }; // beyond the preloaded part: half a second
    constexpr size_t nextPart { 65536 };
    constexpr size_t chunkSize { static_cast<size_t>(config::fileChunkSize) };
    FileData& data = *load.data;

    const auto finish = [&] {
        data.status = FileData::Status::Done;
        std::lock_guard<SpinMutex> guard { garbageAndLastUsedMutex };
        if (absl::c_find(lastUsedFiles, *load.id) == lastUsedFiles.end())
            lastUsedFiles.push_back(*load.id);
        return false;
    };

    if (!load.reader) {
        // The first one to get here reads the file; for the others it is on its way or there already
        FileData::Status status = FileData::Status::Preloaded;
        while (!data.status.compare_exchange_weak(status, FileData::Status::Streaming)) {
            if (status == FileData::Status::GarbageCollecting)
                atomic_queue::spin_loop_pause(); // being put away: a moment
            else if (status != FileData::Status::Preloaded)
                return false;
            status = FileData::Status::Preloaded;
        }

        std::error_code readError;
        load.reader = createAudioReader(samplePath(load.id->filename()), load.id->isReverse(), &readError);
        if (readError) {
            DBG("[sfizz] reading the file errored for " << *load.id << " with code " << readError << ": " << readError.message());
            return finish(); // the preloaded part is all there is
        }

        data.fileData.reset();
        data.fileData.addChannels(load.reader->channels());
        data.fileData.resize(static_cast<size_t>(load.reader->frames()));
        data.fileData.clear();
    }

    const size_t numFrames = static_cast<size_t>(load.reader->frames());
    const size_t numChannels = load.reader->channels();
    const size_t until = min(numFrames,
        load.frames == 0 ? data.preloadedData.getNumFrames() + firstPart : load.frames + nextPart);
    Buffer<float> fileBlock { chunkSize * numChannels };

    while (load.frames < until) {
        const size_t wanted = min(chunkSize, until - load.frames);
        const size_t numRead = static_cast<size_t>(load.reader->readNextBlock(fileBlock.data(), wanted));
        for (size_t chanIdx = 0; chanIdx < numChannels; chanIdx++) {
            const auto output = data.fileData.getSpan(chanIdx).subspan(load.frames, numRead);
            for (size_t i = 0; i < numRead; ++i)
                output[i] = fileBlock[i * numChannels + chanIdx];
        }
        load.frames += numRead;
        data.availableFrames.fetch_add(numRead);
        if (numRead < wanted)
            return finish(); // the file is shorter than it says
    }

    return load.frames < numFrames ? true : finish();
}

void sfz::FilePool::clear()
{
    std::lock_guard<SpinMutex> guard { garbageAndLastUsedMutex };
    emptyFileLoadingQueues();
    garbageToCollect.clear();
    lastUsedFiles.clear();
    preloadedFiles.clear();
    loadedFiles.clear();
}

uint32_t sfz::FilePool::getPreloadSize() const noexcept
{
    return preloadSize;
}

// PocketDAW: hands over what has been asked for. Under the lock, so that nothing is ever between the queue and the loader
void sfz::FilePool::startQueuedLoads() noexcept
{
    std::lock_guard<std::mutex> guard { startingMutex };

    QueuedFileData queuedData;
    while (filesToLoad->try_pop(queuedData)) {
        std::shared_ptr<FileId> id = queuedData.id.lock();
        if (!id)
            continue; // file ID was nulled, it means the region was deleted, ignore

        std::unique_ptr<Load> load { new Load() };
        load->pool = this;
        load->id = std::move(id);
        load->data = queuedData.data;
        loader->add(std::move(load));
    }
}

void sfz::FilePool::dispatchingJob() noexcept
{
    while (dispatchBarrier.wait(), dispatchFlag)
        startQueuedLoads();
}

void sfz::FilePool::garbageJob() noexcept
{
    while (semGarbageBarrier.wait(), garbageFlag) {
        std::lock_guard<SpinMutex> guard { garbageAndLastUsedMutex };
        garbageToCollect.clear();
    }
}

void sfz::FilePool::waitForBackgroundLoading() noexcept
{
    // PocketDAW: what was asked for a moment ago may still be in the queue, because the dispatching thread has not run yet.
    // An offline render is over long before that: notes ended where their preloaded part did
    startQueuedLoads();
    loader->waitFor(this);
}

void sfz::FilePool::raiseCurrentThreadPriority() noexcept
{
#if defined(_WIN32)
    HANDLE thread = GetCurrentThread();
    const int priority = THREAD_PRIORITY_ABOVE_NORMAL; /*THREAD_PRIORITY_HIGHEST*/
    if (!SetThreadPriority(thread, priority)) {
        std::system_error error(GetLastError(), std::system_category());
        DBG("[sfizz] Cannot set current thread priority: " << error.what());
    }
#elif defined(__ANDROID__)
    int tid = gettid(); // Android specific function to get thread ID
    int priority = -2;  // android.os.Process.THREAD_PRIORITY_FOREGROUND
    if (setpriority(PRIO_PROCESS, tid, priority) != 0) {
        // setpriority sets errno on failure
        DBG("[sfizz] Cannot set current thread priority: " << std::strerror(errno));
    }
#else
    pthread_t thread = pthread_self();
    int policy;
    sched_param param;

    if (pthread_getschedparam(thread, &policy, &param) != 0) {
        DBG("[sfizz] Cannot get current thread scheduling parameters");
        return;
    }

    policy = SCHED_RR;
    const int minprio = sched_get_priority_min(policy);
    const int maxprio = sched_get_priority_max(policy);
    param.sched_priority = minprio + config::backgroundLoaderPthreadPriority * (maxprio - minprio) / 100;

    if (pthread_setschedparam(thread, policy, &param) != 0) {
        DBG("[sfizz] Cannot set current thread scheduling parameters");
        return;
    }
#endif
}

void sfz::FilePool::setRamLoading(bool loadInRam) noexcept
{
    if (loadInRam == this->loadInRam)
        return;

    this->loadInRam = loadInRam;

    if (loadInRam) {
        for (auto& preloadedFile : preloadedFiles) {
            fs::path file { samplePath(preloadedFile.first.filename()) };
            AudioReaderPtr reader = createAudioReader(file, preloadedFile.first.isReverse());
            auto& fileData = preloadedFile.second;
            fileData.preloadedData = readFromFile(
                *reader,
                fileData.information.end
            );
            fileData.fullyLoaded = true;
        }
    } else {
        setPreloadSize(preloadSize);
    }
}

void sfz::FilePool::triggerGarbageCollection() noexcept
{
    const std::unique_lock<SpinMutex> guard { garbageAndLastUsedMutex, std::try_to_lock };
    if (!guard.owns_lock())
        return;

    const auto now = std::chrono::high_resolution_clock::now();
    swapAndPopAll(lastUsedFiles, [&](const FileId& id) {
        if (garbageToCollect.size() == garbageToCollect.capacity())
           return false;

        auto it = preloadedFiles.find(id);
        if (it == preloadedFiles.end()) {
            // Getting here means that the preloadedFiles got changed (probably cleared)
            // while the lastUsedFiles were untouched.
            return true;
        }

        sfz::FileData& data = it->second;

        if (data.readerCount != 0)
            return false;

        const auto secondsIdle = std::chrono::duration_cast<std::chrono::seconds>(now - data.lastViewerLeftAt).count();
        if (secondsIdle < config::fileClearingPeriod)
            return false;

        auto status = data.status.load();
        if (status == FileData::Status::Preloaded) {
            // do the garbage collection when availableFrames != 0
            if (data.availableFrames == 0) {
                return true;
            }
        }
        else if (status != FileData::Status::Done) {
            return false;
        }

        // do garbage collection when changing the status is success
        if (data.status.compare_exchange_strong(status, FileData::Status::GarbageCollecting)) {
            // recheck readerCount
            auto readerCount = data.readerCount.load();
            if (readerCount == 0) {
                data.availableFrames = 0;
                garbageToCollect.push_back(std::move(data.fileData));
                data.status = FileData::Status::Preloaded;
                return true;
            }
            data.status = status;
        }
        return false;
    });

    std::error_code ec;
    semGarbageBarrier.post(ec);
    ASSERT(!ec);
}
