// 안드로이드는 PulseSocket.java (시스템의 TLS), 데스크톱은 평문 소켓
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include "Wire.h"
#include <csignal>

namespace pd::net
{

namespace
{
    /** 평문: 데스크톱 시험과, 안드로이드에서 이 기기 안의 시험 서버 */
    struct Plain : Wire
    {
        int read (void* to, int most) override
        {
            // waitUntilReady 는 닫힌 소켓에서 -1 을 준다. 긴 기다림도 close 로 깨어나게 짧게 끊어 잔다
            for (int waited = 0; silence == 0 || waited < silence; waited += 200)
            {
                const auto ready = socket.waitUntilReady (true, 200);
                if (ready < 0 || closed)
                    return -1;
                if (ready > 0)
                    return socket.read (to, most, false);
            }
            return -1;
        }
        bool write (const void* data, int size) override
        {
            for (int done = 0; done < size;)
            {
                const auto n = closed ? -1 : socket.write (static_cast<const char*> (data) + done, size - done);
                if (n <= 0)
                    return false;
                done += n;
            }
            return true;
        }
        void close() override
        {
            if (! closed.exchange (true)) // 멈추라고 한 쪽과 다 쓴 쪽이 함께 닫기도 한다: JUCE 의 소켓은 한 스레드에서만 닫을 수 있다
                socket.close();
        }
        void setSilence (int ms) override { silence = ms; }
        int silence = 0;
        juce::StreamingSocket socket;
        std::atomic<bool> closed { false };
    };

   #if JUCE_ANDROID
    struct Java
    {
        jclass cls = nullptr;
        jmethodID open = nullptr, read = nullptr, write = nullptr, close = nullptr, silence = nullptr;
    };
    Java& java()
    {
        static Java j;
        return j;
    }

    struct Secure : Wire
    {
        Secure (JNIEnv* env, jobject s) : socket (env->NewGlobalRef (s)), in (make (env)), out (make (env)) {}
        ~Secure() override
        {
            auto* env = juce::getEnv();
            for (auto o : { socket, (jobject) in, (jobject) out })
                env->DeleteGlobalRef (o);
        }
        int read (void* to, int most) override
        {
            auto* env = juce::getEnv();
            const auto n = env->CallIntMethod (socket, java().read, in, (jint) juce::jmin (most, chunk));
            if (juce::jniCheckHasExceptionOccurredAndClear() || n <= 0)
                return -1;
            env->GetByteArrayRegion (in, 0, n, static_cast<jbyte*> (to));
            return n;
        }
        bool write (const void* data, int size) override
        {
            auto* env = juce::getEnv();
            for (int done = 0; done < size;)
            {
                const auto n = juce::jmin (chunk, size - done);
                env->SetByteArrayRegion (out, 0, n, static_cast<const jbyte*> (data) + done);
                const auto ok = env->CallBooleanMethod (socket, java().write, out, (jint) n);
                if (juce::jniCheckHasExceptionOccurredAndClear() || ! ok)
                    return false;
                done += n;
            }
            return true;
        }
        void close() override
        {
            juce::getEnv()->CallVoidMethod (socket, java().close);
            juce::jniCheckHasExceptionOccurredAndClear();
        }
        void setSilence (int ms) override
        {
            juce::getEnv()->CallVoidMethod (socket, java().silence, (jint) ms);
            juce::jniCheckHasExceptionOccurredAndClear();
        }

        static constexpr int chunk = 16384;
        static jbyteArray make (JNIEnv* env)
        {
            const juce::LocalRef<jbyteArray> a { env->NewByteArray (chunk) };
            return (jbyteArray) env->NewGlobalRef (a.get());
        }
        const jobject socket;
        const jbyteArray in, out;
    };
   #endif
}

bool Wire::canBeSecure()
{
   #if JUCE_ANDROID
    return java().cls != nullptr;
   #else
    return false;
   #endif
}

void Wire::prepare()
{
   #if JUCE_ANDROID
    auto& j = java();
    auto* env = juce::getEnv();
    if (j.cls != nullptr || env == nullptr)
        return;
    if (const juce::LocalRef<jclass> c { env->FindClass ("com/pocketdaw/app/PulseSocket") }; c != nullptr)
    {
        j.open = env->GetStaticMethodID (c, "open", "(Ljava/lang/String;II)Lcom/pocketdaw/app/PulseSocket;");
        j.read = env->GetMethodID (c, "read", "([BI)I");
        j.write = env->GetMethodID (c, "write", "([BI)Z");
        j.close = env->GetMethodID (c, "close", "()V");
        j.silence = env->GetMethodID (c, "silence", "(I)V");
        if (j.open != nullptr && j.read != nullptr && j.write != nullptr && j.close != nullptr && j.silence != nullptr)
            j.cls = (jclass) env->NewGlobalRef (c.get());
    }
    juce::jniCheckHasExceptionOccurredAndClear();
   #elif ! JUCE_WINDOWS
    signal (SIGPIPE, SIG_IGN); // 저쪽이 먼저 끊은 길에 쓰면 앱이 죽지 않고 '못 썼다' 를 받는다 (안드로이드는 처음부터 그렇다)
   #endif
}

std::shared_ptr<Wire> Wire::open (const juce::String& host, int port, bool secure, int timeoutMs)
{
    if (! secure)
    {
        auto w = std::make_shared<Plain>();
        return w->socket.connect (host, port, timeoutMs) ? w : nullptr;
    }
   #if JUCE_ANDROID
    if (java().cls != nullptr)
    {
        auto* env = juce::getEnv();
        const juce::LocalRef<jstring> h { juce::javaString (host) };
        const juce::LocalRef<jobject> s { env->CallStaticObjectMethod (java().cls, java().open, h.get(), (jint) port, (jint) timeoutMs) };
        if (! juce::jniCheckHasExceptionOccurredAndClear() && s != nullptr)
            return std::make_shared<Secure> (env, s.get());
    }
   #endif
    return nullptr;
}

} // namespace pd::net
