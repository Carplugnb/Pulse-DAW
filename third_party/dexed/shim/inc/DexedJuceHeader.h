// PocketDAW: Projucer가 만들던 JuceHeader.h 대신 Dexed 소스가 포함하는 헤더.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "DexedBinaryData.h"
#include <surgesynthteam_tuningui/surgesynthteam_tuningui.h>

#if ! DONT_SET_USING_JUCE_NAMESPACE
using namespace juce;
#endif

namespace ProjectInfo
{
    const char* const projectName = "Dexed";
    const char* const companyName = "Digital Suburban";
    const char* const versionString = "0.9.8";
    const int versionNumber = 0x908;
}
