// PocketDAW: Projucer가 만들던 JuceHeader.h 대신 Vital 소스가 포함하는 헤더.
#pragma once

#ifndef NO_AUTH
 #define NO_AUTH 1 // 로그인(파이어베이스) 기능은 넣지 않는다
#endif
#if (defined(__ANDROID__) || defined(JUCE_ANDROID)) && ! defined(OPENGL_ES)
 #define OPENGL_ES 1 // 안드로이드는 OpenGL ES 3 셰이더 (Vital의 iOS용 경로)
#endif

#ifndef JucePlugin_Name
 #define JucePlugin_Name "VitaRM"
 #define JucePlugin_IsSynth 1
 #define JucePlugin_WantsMidiInput 1
 #define JucePlugin_ProducesMidiOutput 0
 #define JucePlugin_IsMidiEffect 0
 #define JucePlugin_VersionString "1.0.7"
#endif

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_opengl/juce_opengl.h>
#include "VitalBinaryData.h"

// PocketDAW: Vital의 JUCE 6은 텍스처를 2의 거듭제곱 크기로 늘렸지만, JUCE 9는 이미지 크기 그대로 쓴다.
// 텍스처 좌표를 계산하던 nextPowerOfTwo 자리를 이 함수로 바꿨다.
template <typename T> inline float pocketdawTextureSize (T size) { return (float) size; }

using namespace juce;
using namespace juce::gl; // JUCE 7부터 GL 함수·상수는 juce::gl 안에 있다
#include "VialModalShim.h"

namespace ProjectInfo
{
    const char* const projectName = "VitaRM";
    const char* const companyName = "PocketDAW";
    const char* const versionString = "1.0.7";
    const int versionNumber = 0x10007;
}
