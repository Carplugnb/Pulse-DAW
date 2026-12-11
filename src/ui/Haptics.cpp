// 햅틱: 안드로이드 Vibrator를 JNI로 부른다 (VIBRATE 권한은 .jucer에서 켠다).
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include "Haptics.h"
#include <cmath>

namespace pd::haptics
{

namespace
{
    std::atomic<bool> enabled_ { true };
    std::atomic<int> counts_[3] {};

   #if JUCE_ANDROID
    struct Vibrator
    {
        jobject vibrator = nullptr;          // 전역 참조
        jclass effectClass = nullptr;        // android.os.VibrationEffect (전역 참조)
        jmethodID vibrate = nullptr, createOneShot = nullptr, createPredefined = nullptr;
        int sdk = 0;
        bool amplitude = false, ok = false;

        Vibrator()
        {
            auto* env = juce::getEnv();
            if (env == nullptr)
                return;

            auto clear = [env] { if (env->ExceptionCheck()) { env->ExceptionClear(); return true; } return false; };

            // Build.VERSION.SDK_INT
            if (auto version = env->FindClass ("android/os/Build$VERSION"))
            {
                if (auto field = env->GetStaticFieldID (version, "SDK_INT", "I"))
                    sdk = env->GetStaticIntField (version, field);
                env->DeleteLocalRef (version);
            }
            clear();

            auto context = juce::getAppContext();
            if (context.get() == nullptr)
                return;
            auto contextClass = env->GetObjectClass (context.get());
            auto getService = env->GetMethodID (contextClass, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
            auto name = env->NewStringUTF ("vibrator");
            auto local = env->CallObjectMethod (context.get(), getService, name);
            env->DeleteLocalRef (name);
            env->DeleteLocalRef (contextClass);
            if (clear() || local == nullptr)
                return;
            vibrator = env->NewGlobalRef (local);

            auto vibClass = env->GetObjectClass (local);
            env->DeleteLocalRef (local);
            auto hasVibrator = env->GetMethodID (vibClass, "hasVibrator", "()Z");
            auto hasAmplitude = env->GetMethodID (vibClass, "hasAmplitudeControl", "()Z");
            vibrate = env->GetMethodID (vibClass, "vibrate", "(Landroid/os/VibrationEffect;)V");
            const bool has = hasVibrator != nullptr && env->CallBooleanMethod (vibrator, hasVibrator);
            amplitude = hasAmplitude != nullptr && env->CallBooleanMethod (vibrator, hasAmplitude);
            env->DeleteLocalRef (vibClass);
            if (clear() || ! has || vibrate == nullptr)
                return;

            if (auto effect = env->FindClass ("android/os/VibrationEffect"))
            {
                effectClass = (jclass) env->NewGlobalRef (effect);
                env->DeleteLocalRef (effect);
                createOneShot = env->GetStaticMethodID (effectClass, "createOneShot", "(JI)Landroid/os/VibrationEffect;");
                if (sdk >= 29)
                    createPredefined = env->GetStaticMethodID (effectClass, "createPredefined", "(I)Landroid/os/VibrationEffect;");
            }
            clear();
            ok = effectClass != nullptr && createOneShot != nullptr;
        }

        void play (Kind kind)
        {
            if (! ok)
                return;
            auto* env = juce::getEnv();
            if (env == nullptr)
                return;

            jobject effect = nullptr;
            if (createPredefined != nullptr)
            {
                // EFFECT_TICK 2, EFFECT_CLICK 0, EFFECT_HEAVY_CLICK 5: 기기마다 맞춰 둔 짧고 또렷한 진동
                const int id = kind == Kind::tick ? 2 : kind == Kind::click ? 0 : 5;
                effect = env->CallStaticObjectMethod (effectClass, createPredefined, id);
            }
            if (effect == nullptr)
            {
                env->ExceptionClear();
                const jlong ms = kind == Kind::tick ? 8 : kind == Kind::click ? 14 : 24;
                const jint amp = amplitude ? (kind == Kind::tick ? 70 : kind == Kind::click ? 150 : 255) : -1; // -1 = 기본 세기
                effect = env->CallStaticObjectMethod (effectClass, createOneShot, ms, amp);
            }
            if (effect != nullptr)
            {
                env->CallVoidMethod (vibrator, vibrate, effect);
                env->DeleteLocalRef (effect);
            }
            if (env->ExceptionCheck())
                env->ExceptionClear();
        }
    };

    Vibrator& vibrator()
    {
        static Vibrator v; // 처음 쓸 때 한 번 (스레드 안전한 정적 초기화)
        return v;
    }
   #endif
} // namespace

void play (Kind kind)
{
    ++counts_[(int) kind];
   #if JUCE_ANDROID
    vibrator().play (kind);
   #endif
}

void setEnabled (bool on) { enabled_ = on; }
bool enabled() { return enabled_.load(); }

bool available()
{
   #if JUCE_ANDROID
    return vibrator().ok;
   #else
    return false;
   #endif
}

int count (Kind kind) { return counts_[(int) kind].load(); }
void resetCounts() { for (auto& c : counts_) c = 0; }

//==============================================================================
void MetronomePulse::update (const State& s)
{
    bool start = false, stop = false;
    {
        const juce::SpinLock::ScopedLockType sl (lock_);
        // 위치가 크게 튀면(되감기·루프) 지난 박을 잊는다
        const auto expected = state_.beat + (juce::Time::getMillisecondCounterHiRes() - anchorMs_) * state_.bpm / 60000.0;
        if (! state_.active || std::abs (expected - s.beat) > 0.25)
            lastBeat_ = -1.0e9;
        state_ = s;
        anchorMs_ = juce::Time::getMillisecondCounterHiRes();
        start = s.active && ! running_;
        stop = ! s.active && running_;
        running_ = s.active;
    }
    if (manual_)
        return;
    if (start)
        startTimer (2);
    else if (stop)
        stopTimer();
}

int MetronomePulse::stepAt (double nowMs)
{
    State s;
    double anchor, last;
    {
        const juce::SpinLock::ScopedLockType sl (lock_);
        s = state_;
        anchor = anchorMs_;
        last = lastBeat_;
    }
    if (! s.active || s.unit <= 0.0 || s.bpm <= 0.0)
        return -1;

    // 들리는 위치 = 이어 그린 위치 - 출력 지연
    const auto beat = s.beat + (nowMs - anchor - s.latencyMs) * s.bpm / 60000.0;
    const auto index = std::floor (beat / s.unit + 1.0e-9);
    int fired = -1;
    if (last > -1.0e8 && index > std::floor (last / s.unit + 1.0e-9))
    {
        const auto at = index * s.unit;
        const auto q = at / s.perBar;
        const auto downbeat = std::abs (q - std::round (q)) < 1.0e-6;
        const auto kind = downbeat ? Kind::heavy : Kind::click;
        play (kind);
        fired = (int) kind;
    }
    {
        const juce::SpinLock::ScopedLockType sl (lock_);
        lastBeat_ = beat;
    }
    return fired;
}

} // namespace pd::haptics
