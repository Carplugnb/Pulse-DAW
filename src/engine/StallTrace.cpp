#include "StallTrace.h"

#if JUCE_ANDROID || JUCE_LINUX
 #include <cerrno>
 #include <csignal>
 #include <dlfcn.h>
 #include <pthread.h>
 #include <sys/syscall.h>
 #include <sys/uio.h>
 #include <ucontext.h>
 #include <unistd.h>
 #if JUCE_LINUX
  #include <execinfo.h>
 #endif
#endif

namespace pd::stalltrace
{

juce::String (*javaStack)() = nullptr;

double sinceProcessStart()
{
   #if JUCE_LINUX || JUCE_ANDROID
    const auto stat = juce::File ("/proc/self/stat").loadFileAsString().fromLastOccurrenceOf (")", false, false);
    const auto fields = juce::StringArray::fromTokens (stat, " ", {}); // [0] 은 빈 칸, 그 뒤 3번째 항목부터
    timespec now {}; // 기기가 켜진 뒤로 (안드로이드에서는 앱이 /proc/uptime 을 읽을 수 없다)
    if (fields.size() > 20 && clock_gettime (CLOCK_BOOTTIME, &now) == 0)
        return (double) now.tv_sec * 1000.0 + (double) now.tv_nsec / 1.0e6 - fields[20].getDoubleValue() * 1000.0 / (double) sysconf (_SC_CLK_TCK);
   #endif
    return -1.0;
}

#if JUCE_ANDROID || JUCE_LINUX

namespace
{
constexpr int maxFrames = 48;

/** 신호를 받은 화면 스레드가 적고, 지켜보는 스레드가 읽는다 */
struct Shot
{
    std::atomic<int> count { 0 };
    std::atomic<bool> done { false };
    uintptr_t at[maxFrames] {};
};
Shot shot;
uintptr_t stackEnd = 0;
int mainTid = 0;

/** 스택의 두 칸을 읽는다. 다른 스레드는 스택의 끝을 모르므로, 읽을 수 없는 자리여도 죽지 않게 커널에 부탁한다 */
[[maybe_unused]] bool readPair (uintptr_t at, uintptr_t (&pair)[2], bool safe)
{
    if (safe)
    {
        const auto* there = reinterpret_cast<const uintptr_t*> (at);
        pair[0] = there[0];
        pair[1] = there[1];
        return true;
    }
    const iovec mine { pair, sizeof (pair) }, there { reinterpret_cast<void*> (at), sizeof (pair) };
    return syscall (SYS_process_vm_readv, (long) getpid(), &mine, 1L, &there, 1L, 0L) == (long) sizeof (pair);
}

void onSignal (int, siginfo_t*, void* context)
{
    const auto saved = errno;
    int n = 0;
   #if JUCE_ANDROID && defined (__aarch64__)
    // arm64 는 함수마다 (앞 틀, 돌아갈 자리) 를 x29 로 이어 둔다: 그 사슬을 따라간다. 자바 코드에 닿으면 사슬이 끊기고, 거기서 멈춘다
    constexpr uintptr_t address = 0x0000ffffffffffffULL; // 서명된 돌아갈 자리(PAC)의 위쪽 비트를 뺀다
    const auto& m = static_cast<ucontext_t*> (context)->uc_mcontext;
    shot.at[n++] = m.pc & address;
    shot.at[n++] = m.regs[30] & address;
    auto frame = (uintptr_t) m.regs[29];
    const auto low = (uintptr_t) m.sp;
    const auto isMain = (int) syscall (SYS_gettid) == mainTid;
    const auto end = isMain ? stackEnd : low + (1 << 20);
    uintptr_t pair[2] {};
    while (n < maxFrames && frame >= low && frame + 16 <= end && (frame & 15) == 0 && readPair (frame, pair, isMain))
    {
        const auto back = pair[1] & address;
        if (back == 0)
            break;
        shot.at[n++] = back;
        if (pair[0] <= frame)
            break;
        frame = pair[0];
    }
   #elif JUCE_LINUX
    juce::ignoreUnused (context);
    n = backtrace (reinterpret_cast<void**> (shot.at), maxFrames);
   #else
    juce::ignoreUnused (context);
   #endif
    shot.count = n;
    shot.done = true;
    errno = saved;
}

class Watcher : public juce::Thread
{
public:
    explicit Watcher (const juce::File& f) : juce::Thread ("Stall trace"), file_ (f), main_ (pthread_self())
    {
        mainTid = (int) syscall (SYS_gettid);
        file_.deleteFile();
        file_.getParentDirectory().createDirectory();
        pthread_attr_t attr;
        if (pthread_getattr_np (main_, &attr) == 0)
        {
            void* base = nullptr;
            size_t size = 0;
            if (pthread_attr_getstack (&attr, &base, &size) == 0)
                stackEnd = (uintptr_t) base + size;
            pthread_attr_destroy (&attr);
        }
       #if JUCE_LINUX
        backtrace (reinterpret_cast<void**> (shot.at), 2); // 처음 부를 때 라이브러리를 읽어 온다: 신호 안에서 하지 않게
       #endif
        struct sigaction action {};
        action.sa_sigaction = onSignal;
        action.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
        sigemptyset (&action.sa_mask);
        sigaction (SIGPROF, &action, &before_);
        startMs_ = juce::Time::getMillisecondCounterHiRes();
        offset_ = sinceProcessStart() - startMs_;
        write ("START " + juce::String (juce::roundToInt (offset_ + startMs_)) + " ms after the process started");
        startThread (juce::Thread::Priority::high);
    }

    ~Watcher() override
    {
        stopThread (2000);
        sigaction (SIGPROF, &before_, nullptr);
    }

    void beat() { lastBeat_ = juce::Time::getMillisecondCounterHiRes(); }
    void expectQuick (int ms)
    {
        beat(); // 여기부터 잰다
        quickMs_ = ms;
    }
    void mark (const char* what) { write ("MARK " + juce::String (juce::roundToInt (offset_ + juce::Time::getMillisecondCounterHiRes())) + " " + what); }

private:
    void run() override
    {
        juce::StringArray lines;
        auto from = 0.0;
        auto shots = 0;
        auto told = false;
        while (! threadShouldExit())
        {
            wait (5);
            const auto now = juce::Time::getMillisecondCounterHiRes();
            const auto beat = lastBeat_.load();
            const auto busy = beat <= 0.0 || now - beat > 90.0; // 처음 돌기 전까지는 켜지는 중
            if (busy)
            {
                if (lines.isEmpty())
                    from = beat > 0.0 ? beat : startMs_;
                if (shots < 1500) // 8초 가까이: 그보다 긴 것은 앞부분이면 충분하다
                    lines.add (sample (now - from));
                if (javaStack != nullptr && shots % 10 == 5)
                    lines.add ("J " + javaStack());
                ++shots;
                if (const auto quick = quickMs_.load(); quick > 0 && beat > 0.0 && now - beat > quick)
                {
                    if (! std::exchange (told, true))
                        reportStuck (now - beat, lines);
                    else if (now - beat > quick + 20000)
                    {
                        juce::Logger::writeToLog ("PulseScenario: SCENARIO FAILED (the app was stuck)");
                        _exit (3);
                    }
                }
                continue;
            }
            told = false;
            if (! lines.isEmpty())
            {
                write ("STALL " + whole (offset_ + from) + " " + whole (beat - from) + "ms\n" + lines.joinIntoString ("\n"));
                lines.clearQuick();
                shots = 0;
            }
        }
    }

    static juce::String whole (double ms) { return juce::String (juce::roundToInt (ms)); }

    /** 굳은 채로 있다: 누가 누구를 기다리는지 보이게 모든 스레드의 자리를 적는다 (logcat 에도: 앱이 끝내 닫히지 않으면 파일은 가져가지 못할 수 있다) */
    void reportStuck (double ms, const juce::StringArray& lines)
    {
        juce::StringArray out;
        out.add ("STUCK " + whole (ms) + "ms");
        out.add (lines[0]);
        for (int i = juce::jmax (1, lines.size() - 3); i < lines.size(); ++i)
            out.add (lines[i]);
        if (javaStack != nullptr)
            out.add ("J " + javaStack());
        const auto me = (int) syscall (SYS_gettid);
        for (const auto& task : juce::File ("/proc/self/task").findChildFiles (juce::File::findDirectories, false))
        {
            const auto tid = task.getFileName().getIntValue();
            if (tid == me)
                continue;
            const auto stat = task.getChildFile ("stat").loadFileAsString();
            auto line = "T " + juce::String (tid) + " " + task.getChildFile ("comm").loadFileAsString().trim().replaceCharacter (' ', '_') + " " + stat.fromLastOccurrenceOf (")", false, false).trim().substring (0, 1);
            shot.done = false;
            if (syscall (SYS_tgkill, (long) getpid(), (long) tid, (long) SIGPROF) == 0)
                for (int i = 0; i < 40 && ! shot.done; ++i)
                    juce::Thread::sleep (1);
            if (! shot.done)
                line << " (no answer)";
            else
                for (int i = 0; i < shot.count; ++i)
                    line << " " << place (shot.at[i]);
            out.add (line);
        }
        write (out.joinIntoString ("\n"));
        for (const auto& line : out)
            for (int at = 0; at < line.length(); at += 900) // logcat 의 한 줄은 4 KB 까지다
                juce::Logger::writeToLog ("PulseStuck: " + juce::String (at > 0 ? "+ " : "") + line.substring (at, at + 900));
    }

    /** 화면 스레드의 지금 자리 한 줄: "시각 라이브러리+자리 라이브러리+자리 …" */
    juce::String sample (double at)
    {
        shot.done = false;
        if (pthread_kill (main_, SIGPROF) != 0)
            return "S " + whole (at);
        for (int i = 0; i < 40 && ! shot.done; ++i)
            juce::Thread::sleep (1);
        auto line = "S " + whole (at);
        if (! shot.done)
            return line + " (no answer)";
        for (int i = 0; i < shot.count; ++i)
            line << " " << place (shot.at[i]);
        return line;
    }

    juce::String place (uintptr_t address)
    {
        Dl_info info {};
        if (dladdr (reinterpret_cast<void*> (address), &info) == 0 || info.dli_fname == nullptr)
            return "?";
        const auto library = juce::String::fromUTF8 (info.dli_fname).fromLastOccurrenceOf ("/", false, false);
        auto text = library + "+" + juce::String::toHexString ((juce::int64) (address - (uintptr_t) info.dli_fbase));
        // 시스템 라이브러리는 기호 목록이 없으니 보이는 이름을 함께
        if (info.dli_sname != nullptr && ! library.contains ("juce_jni") && ! library.contains ("PocketDAW"))
            text << "(" << juce::String::fromUTF8 (info.dli_sname).substring (0, 60) << ")";
        return text;
    }

    void write (const juce::String& text)
    {
        const juce::ScopedLock sl (lock_);
        if (juce::FileOutputStream out (file_); out.openedOk())
            out << text << "\n";
    }

    const juce::File file_;
    const pthread_t main_;
    struct sigaction before_ {};
    std::atomic<double> lastBeat_ { 0.0 };
    std::atomic<int> quickMs_ { 0 };
    double startMs_ = 0.0, offset_ = 0.0;
    juce::CriticalSection lock_;
};

std::unique_ptr<Watcher> watcher;
}

void start (const juce::File& file)
{
    if (watcher == nullptr)
        watcher = std::make_unique<Watcher> (file);
}

void stop() { watcher.reset(); }
bool running() { return watcher != nullptr; }

void beat()
{
    if (watcher != nullptr)
        watcher->beat();
}

void mark (const char* what)
{
    if (watcher != nullptr)
        watcher->mark (what);
}

void expectQuick (int ms)
{
    if (watcher != nullptr)
        watcher->expectQuick (ms);
}

#else

void start (const juce::File&) {}
void stop() {}
bool running() { return false; }
void beat() {}
void mark (const char*) {}
void expectQuick (int) {}

#endif

} // namespace pd::stalltrace
