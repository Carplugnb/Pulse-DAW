# 브리지 검사용 VST3 신스 (PDTestSynth). PocketDAW 빌드에 같이 들어가고, 따로 빌드할 수도 있다.
cmake_minimum_required(VERSION 3.22)

if(NOT COMMAND juce_add_plugin)
    project(PDTestSynth VERSION 0.5.0 LANGUAGES C CXX)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(JUCE_DIR "" CACHE PATH "JUCE 폴더 (tracktion_engine/modules/juce)")
    if(JUCE_DIR)
        add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                                  GIT_TAG 7ff644f65d7daa1428c34b9738ebb5c449dc9172)
        FetchContent_MakeAvailable(JUCE)
    endif()
endif()

juce_add_plugin(PDTestSynth
    PRODUCT_NAME "PDTestSynth"
    COMPANY_NAME "PocketDAW"
    PLUGIN_MANUFACTURER_CODE Pdaw
    PLUGIN_CODE Pdts
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    FORMATS VST3)

target_sources(PDTestSynth PRIVATE TestSynth.cpp GpuPanel.cpp GlPanel.cpp)

target_compile_definitions(PDTestSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(PDTestSynth PRIVATE
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)

if(MSVC)
    set_property(TARGET PDTestSynth PDTestSynth_VST3 PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
