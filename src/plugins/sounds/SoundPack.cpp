#include "SoundPack.h"
#include "../../engine/AppAssets.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <numeric>

#if JUCE_LINUX || JUCE_ANDROID
 #include <cerrno>
 #include <ctime>
 #include <semaphore.h>
#endif

namespace pd::sounds
{

namespace
{
constexpr int headLength = 12288;    // 미리 풀어 두는 길이 (0.256초)
constexpr int chunk = 8192;          // 한 번에 푸는 길이
constexpr int ahead = 48000 * 3;     // 소리보다 이만큼 앞질러 푼다

/** 오디오 스레드가 잠그지 않고 뒤 스레드를 깨운다 */
struct Bell
{
   #if JUCE_LINUX || JUCE_ANDROID
    Bell() { sem_init (&sem, 0, 0); }
    ~Bell() { sem_destroy (&sem); }
    void ring() noexcept { sem_post (&sem); }
    void wait (int ms)
    {
        timespec t;
        clock_gettime (CLOCK_REALTIME, &t);
        t.tv_nsec += (long) (ms % 1000) * 1000000L;
        t.tv_sec += ms / 1000 + t.tv_nsec / 1000000000L;
        t.tv_nsec %= 1000000000L;
        while (sem_timedwait (&sem, &t) == -1 && errno == EINTR) {}
        while (sem_trywait (&sem) == 0) {} // 여러 번 울렸으면 한 번으로
    }
    sem_t sem;
   #else
    void ring() noexcept { event.signal(); }
    void wait (int ms) { event.wait (ms); }
    juce::WaitableEvent event;
   #endif
};
} // namespace

//==============================================================================
/** 치고 있는 표본의 나머지를 푸는 뒤 스레드 하나 (앱 전체에 하나). 가장 급한 것부터 조금씩 번갈아 푼다. */
class SoundStreamer : private juce::Thread
{
public:
    static SoundStreamer& get()
    {
        static SoundStreamer s;
        return s;
    }

    void add (SoundPack* p)
    {
        const juce::ScopedLock sl (lock_);
        packs_.addIfNotAlreadyThere (p);
        if (! isThreadRunning())
            startThread (juce::Thread::Priority::highest);
    }

    void remove (SoundPack* p)
    {
        const juce::ScopedLock sl (lock_);
        packs_.removeFirstMatchingValue (p);
        jobs_.erase (std::remove_if (jobs_.begin(), jobs_.end(), [p] (const Job& j) { return j.pack == p; }), jobs_.end());
    }

    void ask() noexcept { bell_.ring(); }

    std::atomic<juce::int64> budget { 192ll << 20 };
    juce::CriticalSection& lock() { return lock_; }

    /** 표본 하나를 끝까지 (부르는 쪽이 lock 을 잡고 있다) */
    void finish (const SoundPack& pack, SoundPack::Sample& s)
    {
        if (s.headFrames >= s.frames || ! makeBody (s))
            return;
        auto at = s.bodyReady.load();
        if (at >= s.frames)
            return;
        if (auto r = pack.reader (s))
            while (at < s.frames && step (*r, s, at)) {}
        s.bodyReady.store (s.frames, std::memory_order_release);
    }

private:
    struct Job
    {
        SoundPack* pack = nullptr;
        SoundPack::Sample* sample = nullptr;
        std::unique_ptr<juce::AudioFormatReader> reader;
    };

    SoundStreamer() : juce::Thread ("Sound streamer") {}
    ~SoundStreamer() override
    {
        signalThreadShouldExit();
        bell_.ring();
        stopThread (4000);
    }

    static bool makeBody (SoundPack::Sample& s)
    {
        if (s.body.load() != nullptr)
            return true;
        auto* m = static_cast<juce::int16*> (std::calloc ((size_t) s.frames * (size_t) s.channels, sizeof (juce::int16)));
        if (m == nullptr)
            return false;
        s.bodyReady.store (0);
        s.body.store (m, std::memory_order_release);
        return true;
    }

    /** 한 토막 풀고 at 을 옮긴다 */
    bool step (juce::AudioFormatReader& r, SoundPack::Sample& s, int& at)
    {
        const auto n = juce::jmin (chunk, s.frames - at);
        if (n <= 0 || ! r.read (&buffer_, 0, n, at, true, s.channels > 1))
            return false;
        auto* out = s.body.load() + (size_t) at * (size_t) s.channels;
        for (int c = 0; c < s.channels; ++c)
        {
            const auto* in = buffer_.getReadPointer (c);
            for (int i = 0; i < n; ++i)
                out[i * s.channels + c] = (juce::int16) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, in[i]) * 32767.0f);
        }
        at += n;
        s.bodyReady.store (at, std::memory_order_release);
        return true;
    }

    void run() override
    {
        while (! threadShouldExit())
        {
            bool busy = false, soon = false;
            {
                const juce::ScopedLock sl (lock_);
                collect();
                busy = work();
                tidy();
                soon = ! jobs_.empty();
            }
            if (! busy)
                bell_.wait (soon ? 15 : 500);
        }
    }

    /** 새로 치기 시작한 표본을 일감에 넣는다 */
    void collect()
    {
        for (auto* p : packs_)
            for (auto& s : p->samples_)
                if (s->asked.exchange (false, std::memory_order_acq_rel))
                    if (s->headFrames < s->frames
                        && std::none_of (jobs_.begin(), jobs_.end(), [&] (const Job& j) { return j.sample == s.get(); }))
                    {
                        s->lastUse = juce::Time::getMillisecondCounter();
                        if (makeBody (*s))
                            jobs_.push_back ({ p, s.get(), nullptr });
                    }
    }

    /** 가장 급한 (소리가 곧 따라잡을) 표본의 한 토막을 푼다. 할 일이 없으면 false */
    bool work()
    {
        Job* next = nullptr;
        int least = std::numeric_limits<int>::max();
        for (auto& j : jobs_)
        {
            const auto done = j.sample->bodyReady.load (std::memory_order_relaxed);
            if (done >= j.sample->frames)
                continue;
            // 앞부분은 이미 있으므로 그 뒤부터 급하다
            const auto margin = juce::jmax (done, 0) - j.sample->want.load (std::memory_order_relaxed);
            if (margin < ahead && margin < least)
            {
                least = margin;
                next = &j;
            }
        }
        if (next == nullptr)
            return false;
        if (next->reader == nullptr)
            next->reader = next->pack->reader (*next->sample);
        auto at = next->sample->bodyReady.load();
        if (next->reader == nullptr || ! step (*next->reader, *next->sample, at))
            next->sample->bodyReady.store (next->sample->frames, std::memory_order_release); // 못 읽는 것은 조용히 둔다
        return true;
    }

    /** 다 풀었거나 아무도 안 쓰는 일감을 치우고, 메모리가 넘치면 오래 안 쓴 것부터 지운다 */
    void tidy()
    {
        const auto now = juce::Time::getMillisecondCounter();
        jobs_.erase (std::remove_if (jobs_.begin(), jobs_.end(), [now] (const Job& j)
        {
            if (j.sample->users.load() > 0)
                j.sample->lastUse = now;
            return j.sample->bodyReady.load() >= j.sample->frames || j.sample->users.load() <= 0;
        }), jobs_.end());

        if (now - lastTidy_ < 250)
            return;
        lastTidy_ = now;
        juce::int64 used = 0;
        struct Old { SoundPack::Sample* s; juce::uint32 age; };
        std::vector<Old> idle;
        for (auto* p : packs_)
            for (auto& s : p->samples_)
                if (s->body.load() != nullptr)
                {
                    used += bytesOf (*s);
                    if (s->users.load() == 0)
                        idle.push_back ({ s.get(), now - s->lastUse });
                    else
                        s->lastUse = now;
                }
        const auto limit = budget.load();
        if (used <= limit)
            return;
        std::sort (idle.begin(), idle.end(), [] (const Old& a, const Old& b) { return a.age > b.age; });
        for (auto& o : idle)
        {
            if (used <= limit * 3 / 4)
                break;
            int none = 0;
            if (! o.s->users.compare_exchange_strong (none, -1000000))
                continue; // 막 다시 치기 시작했다
            used -= bytesOf (*o.s);
            auto* m = o.s->body.exchange (nullptr);
            o.s->bodyReady.store (0);
            o.s->want.store (0);
            std::free (m);
            if (o.s->users.fetch_add (1000000) + 1000000 > 0)
                o.s->asked.store (true); // 지우는 사이에 친 소리가 기다린다
        }
    }

    static juce::int64 bytesOf (const SoundPack::Sample& s)
    {
        return (juce::int64) juce::jmin (s.frames, s.bodyReady.load() + chunk) * s.channels * 2;
    }

    juce::CriticalSection lock_;
    juce::Array<SoundPack*> packs_;
    std::vector<Job> jobs_;
    juce::AudioBuffer<float> buffer_ { 2, chunk };
    Bell bell_;
    juce::uint32 lastTidy_ = 0;
};

void SoundPack::setMemoryBudget (juce::int64 bytes) { SoundStreamer::get().budget = juce::jmax ((juce::int64) 16 << 20, bytes); }
juce::int64 SoundPack::memoryBudget() { return SoundStreamer::get().budget; }

//==============================================================================
namespace
{
/** 묶음을 켤 때 표본의 앞부분을 푸는 일꾼들 */
juce::ThreadPool& headPool()
{
    static juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Sound heads").withNumberOfThreads (juce::jlimit (1, 3, juce::SystemStats::getNumCpus() / 2)) };
    return pool;
}
} // namespace

SoundPack::~SoundPack() { SoundStreamer::get().remove (this); }

int SoundPack::groupIndex (const juce::String& groupName) const
{
    for (size_t i = 0; i < groups.size(); ++i)
        if (groups[i].name == groupName)
            return (int) i;
    return -1;
}

std::shared_ptr<SoundPack> SoundPack::open (std::shared_ptr<void> owner, const char* data, size_t size, juce::String& error)
{
    std::shared_ptr<SoundPack> p (new SoundPack());
    p->owner_ = std::move (owner);
    p->data_ = data;
    p->size_ = size;
    if (data == nullptr)
    {
        error = juce::String::fromUTF8 ("소리 파일을 열지 못했어요");
        return {};
    }
    if (! p->parse (error))
        return {};
    startLoading (p);
    return p;
}

std::shared_ptr<SoundPack> SoundPack::open (const juce::File& f, juce::String& error)
{
    auto file = std::make_shared<juce::MemoryMappedFile> (f, juce::MemoryMappedFile::readOnly);
    const auto* data = static_cast<const char*> (file->getData());
    const auto size = file->getSize();
    return open (std::move (file), data, size, error);
}

std::shared_ptr<SoundPack> SoundPack::get (const juce::String& id, juce::String& error)
{
    static juce::CriticalSection lock;
    static std::map<juce::String, std::weak_ptr<SoundPack>> shelf;
    const juce::ScopedLock sl (lock);
    if (auto existing = shelf[id].lock())
        return existing;
    auto m = assets::map ("sounds/packs/" + id + ".psnd");
    auto pack = open (std::move (m.owner), m.data, m.size, error);
    shelf[id] = pack;
    return pack;
}

bool SoundPack::parse (juce::String& error)
{
    const auto bad = [&error] (const char* why)
    {
        error = juce::String::fromUTF8 (why);
        return false;
    };
    if (size_ < 16 || std::memcmp (data_, "PULSESND", 8) != 0)
        return bad ("소리 묶음 파일이 아니에요");
    const auto version = juce::ByteOrder::littleEndianInt (data_ + 8);
    const auto length = (size_t) juce::ByteOrder::littleEndianInt (data_ + 12);
    if (version != 1)
        return bad ("앱을 새 판으로 바꿔야 열 수 있는 소리예요");
    if (16 + length > size_)
        return bad ("소리 파일이 덜 받아졌어요");
    const auto json = juce::JSON::parse (juce::String::fromUTF8 (data_ + 16, (int) length));
    const auto* sampleList = json["samples"].getArray();
    const auto* zoneList = json["zones"].getArray();
    if (sampleList == nullptr || zoneList == nullptr || sampleList->isEmpty())
        return bad ("소리 파일이 깨졌어요");

    id = json["id"].toString();
    name = json["name"].toString();
    licence = json["licence"].toString();
    credit = json["credit"].toString();
    url = json["url"].toString();
    rate = juce::jlimit (8000.0, 192000.0, (double) json["rate"]);
    if (const auto* list = json["groups"].getArray())
        for (const auto& g : *list)
        {
            const auto t = g["trigger"].toString();
            groups.push_back ({ g["name"].toString(), t == "release" ? Trigger::release : t == "pedaldown" ? Trigger::pedalDown
                                                      : t == "pedalup" ? Trigger::pedalUp : Trigger::attack });
        }

    const auto base = (juce::int64) ((16 + length + 15) / 16 * 16);
    const auto num = [] (const juce::Array<juce::var>& a, int i, double fallback = 0.0) { return i < a.size() ? (double) a.getReference (i) : fallback; };
    for (const auto& v : *sampleList)
    {
        const auto* a = v.getArray();
        if (a == nullptr || a->size() < 4)
            return bad ("소리 파일이 깨졌어요");
        auto s = std::make_unique<Sample>();
        s->at = base + (juce::int64) num (*a, 0);
        s->bytes = (int) num (*a, 1);
        s->frames = (int) num (*a, 2);
        s->channels = juce::jlimit (1, 2, (int) num (*a, 3));
        s->loopStart = (int) num (*a, 4);
        s->loopEnd = juce::jmin (s->frames, (int) num (*a, 5));
        s->fall = (float) num (*a, 6);
        if (s->loopEnd - s->loopStart < 16)
            s->loopStart = s->loopEnd = 0;
        if (s->frames <= 0 || s->bytes <= 0 || s->at + s->bytes > (juce::int64) size_)
            return bad ("소리 파일이 덜 받아졌어요");
        s->headFrames = s->frames <= headLength * 3 / 2 ? s->frames : headLength;
        samples_.push_back (std::move (s));
    }
    for (const auto& v : *zoneList)
    {
        const auto* a = v.getArray();
        if (a == nullptr || a->size() < 12)
            return bad ("소리 파일이 깨졌어요");
        Zone z;
        z.group = juce::jlimit (0, juce::jmax (0, (int) groups.size() - 1), (int) num (*a, 0));
        z.sample = juce::jlimit (0, (int) samples_.size() - 1, (int) num (*a, 1));
        z.lo = (int) num (*a, 2);
        z.hi = (int) num (*a, 3);
        z.vlo = (int) num (*a, 4);
        z.vhi = (int) num (*a, 5);
        z.root = (float) num (*a, 6);
        z.gain = (float) num (*a, 7);
        z.vel = (int) num (*a, 8);
        z.turn = (int) num (*a, 9);
        z.turns = juce::jmax (1, (int) num (*a, 10));
        z.pan = (float) num (*a, 11);
        zones.push_back (z);
    }
    return true;
}

std::unique_ptr<juce::AudioFormatReader> SoundPack::reader (const Sample& s) const
{
    juce::OggVorbisAudioFormat ogg;
    std::unique_ptr<juce::AudioFormatReader> r (ogg.createReaderFor (new juce::MemoryInputStream (data_ + s.at, (size_t) s.bytes, false), true));
    if (r == nullptr || (int) r->numChannels != s.channels || r->lengthInSamples < s.frames)
        return {};
    return r;
}

bool SoundPack::decodeHead (Sample& s) const
{
    auto r = reader (s);
    if (r == nullptr)
        return false;
    s.head.malloc ((size_t) s.headFrames * (size_t) s.channels);
    juce::AudioBuffer<float> block (2, juce::jmin (chunk, s.headFrames));
    for (int at = 0; at < s.headFrames;)
    {
        const auto n = juce::jmin (block.getNumSamples(), s.headFrames - at);
        if (! r->read (&block, 0, n, at, true, s.channels > 1))
            return false;
        for (int c = 0; c < s.channels; ++c)
        {
            const auto* in = block.getReadPointer (c);
            auto* out = s.head + (size_t) at * (size_t) s.channels;
            for (int i = 0; i < n; ++i)
                out[i * s.channels + c] = (juce::int16) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, in[i]) * 32767.0f);
        }
        at += n;
        s.headReady.store (at, std::memory_order_release);
    }
    return true;
}

void SoundPack::startLoading (const std::shared_ptr<SoundPack>& self)
{
    SoundStreamer::get().add (self.get());
    // 가운데 건반 · 보통 세기부터 (가장 먼저 칠 만한 것)
    std::vector<float> far (self->samples_.size(), 1.0e6f);
    for (const auto& z : self->zones)
    {
        const auto d = std::abs ((float) (z.lo + z.hi) * 0.5f - 60.0f) + 0.25f * std::abs ((float) z.vel - 90.0f) + 6.0f * (float) z.turn
                       + (self->groups.empty() || self->groups[(size_t) z.group].trigger == Trigger::attack ? 0.0f : 60.0f);
        far[(size_t) z.sample] = juce::jmin (far[(size_t) z.sample], d);
    }
    std::vector<int> order (far.size());
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&far] (int a, int b) { return far[(size_t) a] < far[(size_t) b]; });

    // 약한 참조로 넘긴다: 다 읽기 전에 악기를 바꾸면 남은 일은 그냥 지나간다. 열여섯 개씩 묶어 일감 수를 줄인다
    for (size_t from = 0; from < order.size(); from += 16)
        headPool().addJob ([weak = std::weak_ptr<SoundPack> (self),
                            part = std::vector<int> (order.begin() + (std::ptrdiff_t) from, order.begin() + (std::ptrdiff_t) juce::jmin (order.size(), from + 16))]
        {
            for (auto i : part)
            {
                const auto pack = weak.lock();
                if (pack == nullptr)
                    return;
                pack->decodeHead (*pack->samples_[(size_t) i]);
                pack->headsDone_.fetch_add (1);
            }
        });
}

bool SoundPack::waitUntilReady (int timeoutMs) const
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (! ready())
    {
        if (juce::Time::getMillisecondCounter() > until)
            return false;
        juce::Thread::sleep (2);
    }
    return true;
}

void SoundPack::decodeAll (Sample& s) const
{
    const juce::ScopedLock sl (SoundStreamer::get().lock());
    SoundStreamer::get().finish (*this, s);
}

juce::int64 SoundPack::memoryUsed() const
{
    juce::int64 n = 0;
    for (const auto& s : samples_)
    {
        n += (juce::int64) s->headReady.load() * s->channels * 2;
        if (s->body.load() != nullptr)
            n += (juce::int64) juce::jmin (s->frames, s->bodyReady.load()) * s->channels * 2;
    }
    return n;
}

//==============================================================================
void SoundPack::hold (Sample& s) const
{
    s.users.fetch_add (1, std::memory_order_acq_rel);
    if (s.headFrames < s.frames && s.bodyReady.load (std::memory_order_acquire) < s.frames)
    {
        s.asked.store (true, std::memory_order_release);
        SoundStreamer::get().ask();
    }
}

void SoundPack::letGo (Sample& s) { s.users.fetch_sub (1, std::memory_order_acq_rel); }

bool SoundPack::read (const Sample& s, juce::int64 pos, int n, float* left, float* right)
{
    constexpr float scale = 1.0f / 32768.0f;
    bool all = true;
    while (n > 0)
    {
        // 고리를 지나면 처음으로 돌아온다. 한 번에 이어진 토막만큼
        auto at = pos;
        juce::int64 last = s.frames;
        if (s.loopEnd > 0)
        {
            if (at >= s.loopEnd)
                at = s.loopStart + (at - s.loopStart) % (s.loopEnd - s.loopStart);
            last = s.loopEnd;
        }
        if (at >= last || at < 0)
        {
            juce::FloatVectorOperations::clear (left, n);
            juce::FloatVectorOperations::clear (right, n);
            return all;
        }
        const auto headReady = s.headReady.load (std::memory_order_acquire);
        const juce::int16* from = nullptr;
        int run = 0;
        if (at < headReady)
        {
            from = s.head + (size_t) at * (size_t) s.channels;
            run = (int) juce::jmin ((juce::int64) n, last - at, headReady - at);
        }
        else if (s.users.load (std::memory_order_acquire) > 0)
        {
            const auto* body = s.body.load (std::memory_order_acquire);
            const auto done = body != nullptr ? s.bodyReady.load (std::memory_order_acquire) : 0;
            if (at < done)
            {
                from = body + (size_t) at * (size_t) s.channels;
                run = (int) juce::jmin ((juce::int64) n, last - at, done - at);
            }
        }
        if (from == nullptr)
        {
            run = (int) juce::jmin ((juce::int64) n, last - at);
            juce::FloatVectorOperations::clear (left, run);
            juce::FloatVectorOperations::clear (right, run);
            all = false;
        }
        else if (s.channels == 1)
            for (int i = 0; i < run; ++i)
                left[i] = right[i] = (float) from[i] * scale;
        else
            for (int i = 0; i < run; ++i)
            {
                left[i] = (float) from[2 * i] * scale;
                right[i] = (float) from[2 * i + 1] * scale;
            }
        left += run;
        right += run;
        pos += run;
        n -= run;
    }
    return all;
}

} // namespace pd::sounds
