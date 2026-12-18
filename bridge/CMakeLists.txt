# PocketDAWBridge: 플러그인을 대신 띄우는 별도 프로세스 (bridge/Protocol.h 참고).
#
# PocketDAW의 CMakeLists.txt에서 add_subdirectory로 같이 빌드되고(리눅스·맥·윈도우용 호스트),
# 따로 빌드할 수도 있다. Wine에서 돌릴 Windows용 PocketDAWBridge.exe는 JUCE 9가 MinGW를 지원하지 않아
# Windows(MSVC)에서 빌드한다 (.github/workflows/bridge-windows.yml):
#
#   cmake -S bridge -B build-win -DJUCE_DIR=<JUCE 폴더>
#   cmake --build build-win --config Release --target PocketDAWBridge

cmake_minimum_required(VERSION 3.22)

if(NOT COMMAND juce_add_gui_app)
    project(PocketDAWBridge VERSION 0.5.0 LANGUAGES C CXX)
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
    set(PD_BRIDGE_STANDALONE ON)
endif()

juce_add_gui_app(PocketDAWBridge
    PRODUCT_NAME "PocketDAWBridge"
    COMPANY_NAME "PocketDAW"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

target_sources(PocketDAWBridge PRIVATE host/BridgeHostMain.cpp host/RemoteScreen.cpp)
target_include_directories(PocketDAWBridge PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../third_party/fst)

target_compile_definitions(PocketDAWBridge PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_PLUGINHOST_VST3=1
    # VST2(.dll/.so): Steinberg SDK 대신 GPL-3 FST 헤더 (third_party/fst, 역공학 헤더)
    JUCE_PLUGINHOST_VST=1
    # LV2 (.lv2 묶음): JUCE에 든 lilv로
    JUCE_PLUGINHOST_LV2=1
    JUCE_APPLICATION_NAME_STRING="PocketDAWBridge"
    JUCE_APPLICATION_VERSION_STRING="0.5.0")

target_link_libraries(PocketDAWBridge PRIVATE
    juce::juce_audio_processors
    juce::juce_gui_basics
    juce::juce_recommended_config_flags)

if(MSVC)
    # Wine에서 VC++ 재배포 패키지 없이 돌도록 런타임을 정적으로 링크
    set_property(TARGET PocketDAWBridge PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # 플러그인이 만들어지는 메인 스레드 스택을 넉넉히 (box64 + Wine 검증에서 64MB로 돌렸다. 일부 플러그인은 초기화에서 스택을 많이 쓴다)
    target_link_options(PocketDAWBridge PRIVATE "/STACK:67108864")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(PocketDAWBridge PRIVATE "-latomic")
endif()

# PocketDAW와 같이 빌드하면 앱 실행 파일 옆으로 복사한다 (앱이 거기서 찾는다).
if(TARGET PocketDAW)
    add_custom_command(TARGET PocketDAWBridge POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:PocketDAW>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:PocketDAWBridge> $<TARGET_FILE_DIR:PocketDAW>/
        VERBATIM)
endif()
