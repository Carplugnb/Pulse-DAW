#!/usr/bin/env python3
"""JUCE 의 OpenGL 을 닫는 일을 화면 스레드가 아니라 그리던 스레드에서 하게 한다. 표시: pulseClosing

    python3 tools/patch_juce_opengl.py <JUCE modules 폴더>      (tools/patch_juce_caches.sh 가 부른다. 여러 번 돌려도 된다)

원래 JUCE 는 화면이 사라질 때 화면 스레드가 GL 컨텍스트를 제 것으로 잡고 치운다. 픽셀 8 (Mali G715) 에서 곡을 틀어 놓은 채 앱을 닫으면 드라이버가
돌아오지 않거나 (화면 스레드가 eglDestroy… 안의 sem_wait 에 멈춘 채로) 드라이버의 스레드가 null 을 읽고 앱이 꺼졌다: 열두 번에 두 번 (2026-12-27).
남은 기록을 보면 드라이버는 기다리는 쪽의 스택에 신호표를 두고, 제 스레드가 그것을 울린 **다음에도** 만진다. 울리는 순간 기다리던 스레드가 그 코어를
빼앗으면 신호표가 먼저 사라진다. 화면 스레드는 우선순위가 높아서 잘 빼앗고, 앱이 뒤로 가면 코어가 몇 개로 줄어 같은 코어에 앉기 쉽다. 그래서

1. 그리던 스레드에서 치운다. GLSurfaceView 가 그렇게 한다: 드라이버가 늘 겪는 길이다. 치우는 차례도 같다 (놓기 → 화면 → 컨텍스트)
2. 치우는 동안은 SCHED_BATCH: 깨어나면서 남의 코어를 빼앗지 않는다. 한 코어에서 재면 (리눅스 6.18, 2만 번) 깨운 쪽이 다음 명령을 하기 전에 기다리던
   쪽이 먼저 지나간 것이 nice −10 (화면 스레드) 은 99.8 %, SCHED_BATCH 는 0 % 다
3. 그래도 드라이버가 돌아오지 않으면 화면 스레드는 3초만 기다리고 간다. 돌아올 때까지 앱은 GPU 없이 그린다 (OpenGLContext::pulseClosingIsStuck).
   그때는 logcat 에 "PulseClosing: the graphics driver didn't come back" 이 남고, 기기 시험은 그것을 실패로 친다
"""
import sys
root = sys.argv[1]

def edit(path, pairs, mark):
    s = open(path).read()
    if mark in s:
        return
    for a, b in pairs:
        assert s.count(a) == 1, (path, s.count(a), a[:90])
        s = s.replace(a, b)
    open(path, 'w').write(s)

edit(root + '/juce_opengl/opengl/juce_OpenGLContext.h', [("""    /** If the given component has an OpenGLContext attached, then this will return it. */
    static OpenGLContext* getContextAttachedTo (Component& component) noexcept;
""", """    /** If the given component has an OpenGLContext attached, then this will return it. */
    static OpenGLContext* getContextAttachedTo (Component& component) noexcept;

    /** [Pulse] pulseClosing: true while the driver hasn't come back from closing a context. Nothing can be drawn with OpenGL until it does. */
    static bool pulseClosingIsStuck() noexcept;

    /** [Pulse] For tests: the next context to be closed takes this much longer, as if the driver didn't come back. */
    static std::atomic<int> pulseClosingTestDelayMs;
""")], 'pulseClosing')

edit(root + '/juce_opengl/opengl/juce_OpenGLContext.cpp', [("""    void pause()
    {
        renderThread->remove (this);

        if ((state.fetch_and (~StateFlags::initialised) & StateFlags::initialised) == 0)
            return;
""", """    void pause()
    {
        /*  [Pulse] pulseClosing: everything is closed on the render thread, not here on the message thread.

            Mali's driver waits for its own command thread with a fence on the stack of whoever closes. The command thread still touches the
            fence just after it has woken the waiting thread, so a waiting thread that takes over the core at that moment (the message thread
            has a high priority) leaves it with a dead fence: the driver crashes, or never comes back. Seen on a Pixel 8, closing the app
            while a song plays. GLSurfaceView, which is what drivers are tested with, never calls EGL on the message thread either.
        */
        [[maybe_unused]] const auto closing = renderThread->remove (this, [this] (const std::function<void()>& letGo)
        {
            closeOnThisThread();

           #if JUCE_ANDROID
            const auto handles = nativeContext != nullptr ? nativeContext->takeHandles() : nullptr;
           #endif

            letGo(); // the message thread may delete this object from here on

            if (const auto ms = OpenGLContext::pulseClosingTestDelayMs.load(); ms > 0)
            {
                Thread::sleep (ms);
                OpenGLContext::pulseClosingTestDelayMs = 0;
            }

           #if JUCE_ANDROID
            if (handles != nullptr)
                handles->destroy();
           #endif
        });

       #if JUCE_ANDROID
        // The driver is still busy closing another context: leave this one as it is, closing it here would only wait as well
        if (! closing && nativeContext != nullptr)
            [[maybe_unused]] const auto* left = nativeContext->takeHandles().release();
       #endif
    }

    void closeOnThisThread()
    {
        if ((state.fetch_and (~StateFlags::initialised) & StateFlags::initialised) == 0)
            return;
"""), ("""        void remove (CachedImage* x)
        {
            JUCE_ASSERT_MESSAGE_THREAD;

            flags.setSafe (false);
            abortLock();

            {
                const std::scoped_lock lock { callbackMutex, listMutex };
                images.remove (x);
            }

            flags.setSafe (true);
        }
""", """        /*  [Pulse] pulseClosing: something to run on the render thread before anything else is drawn. It gets a function to call
            as soon as it no longer needs the image: from then on a driver that doesn't come back can only delay the message thread. */
        struct Closing
        {
            void run()
            {
                {
                    // A thread with this policy never takes the core from the thread that wakes it (see CachedImage::pause)
                    const ScopedBatchPolicy policy;
                    work ([this] { set (letGo); });
                }

                const std::scoped_lock lock { mutex };
                letGo = done = true;

                if (std::exchange (givenUp, false))
                    --stuck;

                changed.notify_all();
            }

            /*  Returns false if the driver didn't come back in time. */
            template <typename Nudge>
            bool wait (Nudge&& nudge)
            {
                std::unique_lock lock { mutex };

                while (! changed.wait_for (lock, std::chrono::milliseconds { 2 }, [this] { return letGo; }))
                {
                    lock.unlock();
                    nudge();
                    lock.lock();
                }

                if (changed.wait_for (lock, std::chrono::seconds { 3 }, [this] { return done; }))
                    return true;

                givenUp = true;
                ++stuck;
                Logger::writeToLog (OpenGLContext::pulseClosingTestDelayMs > 0 ? "PulseClosing: a test, as if the graphics driver didn't come back"
                                                                               : "PulseClosing: the graphics driver didn't come back in 3 s");
                return false;
            }

            std::function<void (const std::function<void()>&)> work;
            static inline std::atomic<int> stuck { 0 };

        private:
            struct ScopedBatchPolicy
            {
               #if JUCE_ANDROID || JUCE_LINUX
                ScopedBatchPolicy()     { set (SCHED_BATCH); }
                ~ScopedBatchPolicy()    { set (SCHED_OTHER); }

                static void set (int policy)
                {
                    const sched_param none{};
                    sched_setscheduler (0, policy, &none);
                }
               #endif
            };

            void set (bool& flag)
            {
                const std::scoped_lock lock { mutex };
                flag = true;
                changed.notify_all();
            }

            std::mutex mutex;
            std::condition_variable changed;
            bool letGo = false, done = false, givenUp = false;
        };

        bool remove (CachedImage* x, std::function<void (const std::function<void()>&)> work)
        {
            JUCE_ASSERT_MESSAGE_THREAD;

            flags.setSafe (false);
            abortLock();

            {
                const std::scoped_lock lock { callbackMutex, listMutex };
                images.remove (x);
            }

            const auto canClose = Closing::stuck == 0;

            if (canClose)
            {
                const auto closing = std::make_shared<Closing>();
                closing->work = std::move (work);
                flags.setClosing (closing);

                // The thread mustn't be deleted while it's stuck
                if (! closing->wait ([this] { abortLock(); }))
                    [[maybe_unused]] const auto* kept = new SharedResourcePointer<RenderThread>();
            }

            flags.setSafe (true);
            return canClose;
        }
"""), ("""            bool isSafe()
            {
                const std::scoped_lock lock { mutex };
                return (flags & listSafe) != 0;
            }
""", """            bool isSafe()
            {
                const std::scoped_lock lock { mutex };
                return (flags & listSafe) != 0;
            }

            void setClosing (std::shared_ptr<Closing> toRun)
            {
                update ([&] (auto&) { closing = std::move (toRun); });
            }
"""), ("""                flags |= (requestRender ? renderRequested : 0);
                condvar.wait (lock, [this] { return flags > listSafe; });
                flags &= ~renderRequested;
""", """                flags |= (requestRender ? renderRequested : 0);

                for (;;)
                {
                    condvar.wait (lock, [this] { return closing != nullptr || flags > listSafe; });

                    if (closing == nullptr)
                        break;

                    const auto toRun = std::exchange (closing, nullptr);
                    lock.unlock();
                    toRun->run();
                    lock.lock();
                }

                flags &= ~renderRequested;
"""), ("""            std::mutex mutex;
            std::condition_variable condvar;
            int flags = listSafe;
        };
""", """            std::mutex mutex;
            std::condition_variable condvar;
            std::shared_ptr<Closing> closing;
            int flags = listSafe;
        };
"""), ("""OpenGLContext* OpenGLContext::getContextAttachedTo (Component& c) noexcept
""", """std::atomic<int> OpenGLContext::pulseClosingTestDelayMs { 0 };

bool OpenGLContext::pulseClosingIsStuck() noexcept
{
    return CachedImage::RenderThread::Closing::stuck > 0;
}

OpenGLContext* OpenGLContext::getContextAttachedTo (Component& c) noexcept
""")], 'pulseClosing')

edit(root + '/juce_opengl/native/juce_OpenGL_android.h', [("""    void shutdownOnRenderThread()
    {
        const std::lock_guard lock { nativeHandleMutex };
        juceContext = nullptr;
    }
""", """    void shutdownOnRenderThread()
    {
        const std::lock_guard lock { nativeHandleMutex };
        juceContext = nullptr;
    }

    /*  [Pulse] pulseClosing: the surface and the context, to be closed on the render thread (CachedImage::pause) in the same order as GLSurfaceView does */
    struct Handles
    {
        void destroy()
        {
            deactivateCurrentContext();
            surface.reset();
            context.reset();
        }

        EGLHelpers::PtrEGLSurface surface;
        EGLHelpers::PtrEGLContext context;
    };

    std::unique_ptr<Handles> takeHandles()
    {
        const std::lock_guard lock { nativeHandleMutex };

        if (surface.get() == EGL_NO_SURFACE && context.get() == EGL_NO_CONTEXT)
            return nullptr;

        return std::make_unique<Handles> (Handles { std::move (surface), std::move (context) });
    }
""")], 'pulseClosing')
