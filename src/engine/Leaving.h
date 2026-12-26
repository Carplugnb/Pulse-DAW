#pragma once

#include <juce_core/juce_core.h>

#if JUCE_ANDROID
 #include <android/log.h>
 #include <atomic>
 #include <chrono>
 #include <thread>
 #include <unistd.h>
#endif

/** 앱을 닫는 일이 끝나지 않으면 프로세스를 끝낸다 (안드로이드에서만).

    곡과 설정은 앱이 뒤로 갈 때(App::suspended) 이미 저장했다. 그 뒤에 창 · 오디오 · 플러그인을 치우다가 어딘가에 걸리면 프로세스가 남고,
    안드로이드는 다시 켠 앱을 그 프로세스에 넣는다: 화면이 뜨지 않는다. 픽셀 8 에서 앱을 닫다가 그렇게 됐다 (2026-12-26, 기기 시험).
    까닭으로 보이는 것은 고쳤지만 (tools/patch_tracktion.sh 의 15), 무엇에 걸리든 남지는 않게 한다. */
namespace pd::leaving
{

/** 이제부터 ms 안에 프로세스가 끝나야 한다. 한 번만 듣는다. */
inline void guard ([[maybe_unused]] int ms)
{
   #if JUCE_ANDROID
    static std::atomic<bool> on { false };
    if (on.exchange (true))
        return;
    std::thread ([ms]
    {
        // 안드로이드가 뒤로 간 앱을 얼려 두면 시계는 가도 이 스레드는 돌지 않는다: 돈 만큼만 센다
        for (int waited = 0; waited < ms; waited += 100)
            std::this_thread::sleep_for (std::chrono::milliseconds (100));
        __android_log_print (ANDROID_LOG_ERROR, "PulsePerf", "closing did not finish in %d ms: leaving", ms);
        _exit (0);
    }).detach();
   #endif
}

} // namespace pd::leaving
