cmake_minimum_required(VERSION 3.22)
project(PocketDAW VERSION 0.24.1 LANGUAGES C CXX)

# JUCE 는 판 번호를 모든 파일의 정의에 넣어, 번호만 바꿔도 전부 다시 짓게 된다. 개발하는 동안에는 앞 번호로 이어 지을 수 있다:
# cmake -DPULSE_DEFINED_VERSION=0.19.0 (앱이 보여 주는 번호는 src/ui/Version.h 라서 달라지지 않는다)
if(NOT PULSE_DEFINED_VERSION)
    set(PULSE_DEFINED_VERSION ${PROJECT_VERSION})
endif()

# 데스크톱(Windows / macOS / Linux) 개발용 빌드.
# JUCE의 CMake는 안드로이드를 지원하지 않으므로 안드로이드는 PocketDAW.jucer(Projucer)로 내보낸다.
#
# 엔진: Tracktion Engine (GPLv3) + 그 엔진이 고정해 둔 버전의 JUCE (AGPLv3)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 판 (src/Edition.h): open = 공개판 (GPL 부품까지) · closed = 소스를 닫고 파는 판 (GPL · LGPL 부품 없이).
# closed 로 빌드하려면 JUCE 와 Tracktion Engine 의 상용 등급에 가입해야 한다 (docs/EDITIONS.md).
set(PULSE_EDITION open CACHE STRING "open 또는 closed")
set_property(CACHE PULSE_EDITION PROPERTY STRINGS open closed)
if(PULSE_EDITION STREQUAL "open")
    set(PULSE_GPL_PARTS 1)
elseif(PULSE_EDITION STREQUAL "closed")
    set(PULSE_GPL_PARTS 0)
else()
    message(FATAL_ERROR "PULSE_EDITION 은 open 이나 closed 여야 해요 (지금: ${PULSE_EDITION})")
endif()

set(TRACKTION_DIR "" CACHE PATH "받아 둔 tracktion_engine 폴더 (modules/juce 포함). 비우면 자동으로 내려받음")

# 검증에 쓴 버전. 올릴 때는 두 값을 같이 올린다 (JUCE 커밋은 tracktion_engine의 서브모듈이 가리키는 값).
set(PD_TRACKTION_COMMIT a0d03c5d7f2c6c24c7c25f6e8ead39e7cccf2d99)
set(PD_JUCE_COMMIT      7ff644f65d7daa1428c34b9738ebb5c449dc9172)

if(TRACKTION_DIR)
    add_subdirectory(${TRACKTION_DIR}/modules/juce juce EXCLUDE_FROM_ALL)
    add_subdirectory(${TRACKTION_DIR}/modules tracktion EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${PD_JUCE_COMMIT})
    # 서브모듈이 SSH 주소라서 끄고, JUCE는 위에서 따로 받는다.
    FetchContent_Declare(tracktion_engine
        GIT_REPOSITORY https://github.com/Tracktion/tracktion_engine.git
        GIT_TAG ${PD_TRACKTION_COMMIT}
        GIT_SUBMODULES ""
        SOURCE_SUBDIR modules)
    FetchContent_MakeAvailable(JUCE tracktion_engine)
endif()

# JUCE 글자 처리 패치 (글자 캐시 키우기, 메모리 글꼴 재사용): 한글 화면을 처음 그릴 때의 멈춤을 없앤다.
# 여러 번 돌려도 같은 결과. 안드로이드 빌드는 워크플로에서 같은 스크립트를 돌린다.
if(TRACKTION_DIR)
    set(PD_JUCE_MODULES ${TRACKTION_DIR}/modules/juce/modules)
else()
    set(PD_JUCE_MODULES ${juce_SOURCE_DIR}/modules)
endif()
if(NOT WIN32)
    execute_process(COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_juce_caches.sh ${PD_JUCE_MODULES}
                    RESULT_VARIABLE PD_PATCH_RESULT)
    if(NOT PD_PATCH_RESULT EQUAL 0)
        message(FATAL_ERROR "JUCE 글자 패치를 적용하지 못했어요 (tools/patch_juce_caches.sh)")
    endif()
    # Tracktion 패치 (Live Loops 의 편곡 ↔ 칸 바꿈에서 MIDI 노트가 걸리지 않게)
    if(TRACKTION_DIR)
        set(PD_TRACKTION_MODULES ${TRACKTION_DIR}/modules)
    else()
        set(PD_TRACKTION_MODULES ${tracktion_engine_SOURCE_DIR}/modules)
    endif()
    execute_process(COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_tracktion.sh ${PD_TRACKTION_MODULES}
                    RESULT_VARIABLE PD_TE_PATCH_RESULT)
    if(NOT PD_TE_PATCH_RESULT EQUAL 0)
        message(FATAL_ERROR "Tracktion 패치를 적용하지 못했어요 (tools/patch_tracktion.sh)")
    endif()
endif()

juce_add_gui_app(PocketDAW
    VERSION ${PULSE_DEFINED_VERSION}
    PRODUCT_NAME "PocketDAW"
    COMPANY_NAME "PocketDAW"
    BUNDLE_ID "com.pocketdaw.app"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE)

target_sources(PocketDAW PRIVATE
    src/Main.cpp
    src/engine/Session.cpp
    src/engine/SessionProject.cpp
    src/engine/SessionTracks.cpp
    src/engine/SessionBuses.cpp
    src/engine/SessionAutomation.cpp
    src/engine/SessionFreeze.cpp
    src/engine/SessionBridged.cpp
    src/engine/SessionClips.cpp
    src/engine/SessionTransport.cpp
    src/engine/SessionRecording.cpp
    src/engine/SessionDemos.cpp
    src/engine/LmmsImport.cpp
    src/engine/Interchange.cpp
    src/engine/DawProject.cpp
    src/engine/DawProjectImport.cpp
    src/engine/Stacks.cpp
    src/engine/StandIns.cpp
    src/engine/AudioEdit.cpp
    src/engine/TempoDetect.cpp
    src/engine/PitchDetect.cpp
    src/engine/PitchEdit.cpp
    src/engine/Mastering.cpp
    src/engine/LiveLoops.cpp
    src/engine/Chords.cpp
    src/engine/ChordTrack.cpp
    src/engine/MidiLearn.cpp
    src/engine/Sidechain.cpp
    src/engine/PluginUndo.cpp
    src/engine/Flex.cpp
    src/engine/SessionPlayer.cpp
    src/engine/StemSplitter.cpp
    src/engine/AppAssets.cpp
    src/engine/AudioBoost.cpp
    src/engine/AudioDecode.cpp
    src/engine/AudioStream.cpp
    src/engine/StallTrace.cpp
    src/engine/LinkSync.cpp
    src/tests/LinkPeer.cpp
    src/tests/SelfTestMain.cpp
    src/tests/UiTestMain.cpp
    src/tests/BenchMain.cpp
    src/tests/StandInsTest.cpp
    src/tests/OrchestraTest.cpp
    src/tests/ExportTest.cpp
    src/tests/LifetimeTest.cpp
    src/tests/RoundTripTest.cpp
    src/tests/AiTest.cpp
    src/tests/AiLinkTest.cpp
    src/tests/ChatTest.cpp
    src/engine/Export.cpp
    src/engine/PhoneMedia.cpp
    src/engine/DrumKits.cpp
    src/plugins/drums/DrumKit.cpp
    src/engine/Sounds.cpp
    src/plugins/sounds/Patch.cpp
    src/plugins/sounds/SoundPack.cpp
    src/plugins/sounds/PulseSounds.cpp
    src/plugins/wave/PulseWave.cpp
    src/plugins/wave/PresetImport.cpp
    src/plugins/voice/Analysis.cpp
    src/plugins/voice/Bank.cpp
    src/plugins/voice/PulseVoice.cpp
    src/engine/VoiceScore.cpp
    src/engine/ScoreFiles.cpp
    src/engine/ScoreWrite.cpp
    src/engine/TrackSets.cpp
    src/engine/Stems.cpp
    src/engine/Expression.cpp
    src/engine/Flashback.cpp
    src/tests/DeviceScenario.cpp
    src/tests/DeviceScenarioMore.cpp
    src/tests/DeviceScenarioSong.cpp
    src/tests/DeviceScenarioTempo.cpp
    src/tests/DeviceScenarioTurn.cpp
    src/tests/DeviceScenarioBench.cpp
    src/tests/DeviceScenarioStudio.cpp
    src/tests/DeviceScenarioAway.cpp
    src/tests/DeviceScenarioAi.cpp
    src/tests/DeviceScenarioChat.cpp
    src/plugins/BuiltIns.cpp
    src/bridge/Bridge.cpp
    src/bridge/RuntimeSetup.cpp
    src/bridge/WinScreen.cpp
    src/bridge/GpuInfo.cpp
    src/bridge/AddOn.cpp
    src/bridge/HostSide.cpp
    src/ui/ArrangeView.cpp
    src/ui/ArrangePaint.cpp
    src/ui/ArrangePointer.cpp
    src/ui/ArrangeMenus.cpp
    src/ui/ArrangeAutomation.cpp
    src/ui/TrackHeader.cpp
    src/ui/MainComponent.cpp
    src/ui/MixerView.cpp
    src/ui/PianoRoll.cpp
    src/ui/Haptics.cpp
    src/ui/Updater.cpp
    src/ui/Guide.cpp
    src/ui/SystemInfo.cpp
    src/ai/SongText.cpp
    src/ai/SoundBook.cpp
    src/ai/ToolList.cpp
    src/ai/Tools.cpp
    src/ai/Reading.cpp
    src/ai/Notes.cpp
    src/ai/Devices.cpp
    src/ai/Arranging.cpp
    src/ai/Ear.cpp
    src/ai/Listening.cpp
    src/ai/Endpoint.cpp
    src/ai/Relay.cpp
    src/ai/NearbyServer.cpp
    src/ai/AiService.cpp
    src/ai/Link.cpp
    src/ai/Minds.cpp
    src/ai/ChatGptPlan.cpp
    src/ai/Accounts.cpp
    src/ai/Chat.cpp
    src/net/Secrets.cpp
    src/net/Wire.cpp
    src/net/Http.cpp
    src/net/Vault.cpp
    src/net/IdToken.cpp
    src/net/WebSocketClient.cpp
    src/net/Mcp.cpp
    src/net/ApkDelta.cpp
    src/net/SpliceCatalog.cpp
    src/ui/SystemColours.cpp
    src/ui/Theme.cpp
    src/engine/Articulations.cpp
    src/plugins/orchestra/OrchestraLibrary.cpp
    src/plugins/orchestra/OrchestraInstaller.cpp
    src/plugins/orchestra/OrchestraProcessor.cpp
    src/plugins/orchestra/OrchestraEditor.cpp)

# 한글 UI 글꼴 (Pretendard, SIL OFL 1.1)
juce_add_binary_data(PocketDAWData SOURCES
    docs/RELEASE_NOTES.md # 앱의 '새로워진 점' (src/ui/WhatsNew.h)
    resources/licences/${PULSE_EDITION}/licences.json # 앱의 '오픈소스 라이선스' (src/ui/Licences.h, tools/parts.py 가 만든다)
    resources/fonts/Pretendard-Regular.ttf
    resources/fonts/Pretendard-SemiBold.ttf
    resources/fonts/GoogleSansFlex-Regular.ttf
    resources/fonts/GoogleSansFlex-Medium.ttf
    resources/fonts/GoogleSansFlex-Display.ttf)

target_compile_definitions(PocketDAW PRIVATE
    PULSE_GPL_PARTS=${PULSE_GPL_PARTS}
    PD_RESOURCES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/resources"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_PLUGINHOST_VST3=1
    TRACKTION_AIR_WINDOWS=1
    # 루프 템포 맞추기 (Signalsmith Stretch, MIT, 엔진에 들어 있는 헤더 하나)
    TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
    $<$<PLATFORM_ID:Darwin>:JUCE_PLUGINHOST_AU=1>
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:PocketDAW,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:PocketDAW,JUCE_VERSION>")

target_link_libraries(PocketDAW PRIVATE
    PocketDAWData
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_cryptography
    juce::juce_recommended_config_flags)

target_compile_options(PocketDAW PRIVATE
    $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wall -Wextra>)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(PocketDAW PRIVATE "-latomic")
endif()

if(PULSE_GPL_PARTS) # ================ 공개판에만 있는 GPL 부품 ================
# ---- 내장 악기: Dexed (DX7 FM 신스, GPLv3) ----
# 플러그인으로 따로 빌드하지 않고 앱 안에 직접 넣는다 (JUCE가 두 벌 생기지 않도록).
set(DEXED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/dexed)
file(GLOB_RECURSE DEXED_SOURCES CONFIGURE_DEPENDS
    ${DEXED_DIR}/source/*.cpp ${DEXED_DIR}/source/*.cc)
list(APPEND DEXED_SOURCES
    ${DEXED_DIR}/libs/MTS-ESP/Client/libMTSClient.cpp
    ${DEXED_DIR}/libs/surgesynthteam_tuningui/surgesynthteam_tuningui.cpp
    ${DEXED_DIR}/pocketdaw/DexedAdapter.cpp)
target_sources(PocketDAW PRIVATE ${DEXED_SOURCES})
# 다른 신스와 헤더 이름이 섞이지 않도록 포함 경로는 Dexed 파일에만 준다.
set_source_files_properties(${DEXED_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w"
    INCLUDE_DIRECTORIES "${DEXED_DIR}/shim/inc;${DEXED_DIR}/source;${DEXED_DIR}/libs/MTS-ESP/Client;${CMAKE_CURRENT_SOURCE_DIR}/third_party/tuning-library/include;${DEXED_DIR}/libs")

juce_add_binary_data(DexedResources
    NAMESPACE DexedBinaryData
    HEADER_NAME DexedBinaryData.h
    SOURCES
    ${DEXED_DIR}/assets/ui/ButtonUnlabeled_50x30.png
    ${DEXED_DIR}/assets/ui/dexedIcon.png
    ${DEXED_DIR}/assets/ui/dexed-logo.png
    ${DEXED_DIR}/assets/ui/GlobalEditor_1728x288.png
    ${DEXED_DIR}/assets/ui/HelpButton.png
    ${DEXED_DIR}/assets/ui/HelpButton.svg
    ${DEXED_DIR}/assets/ui/Knob_68x68.png
    ${DEXED_DIR}/assets/ui/LFO_36_26.png
    ${DEXED_DIR}/assets/ui/Light_28x28.png
    ${DEXED_DIR}/assets/ui/Meter_140x8.png
    ${DEXED_DIR}/assets/ui/NotoSans-Bold.ttf
    ${DEXED_DIR}/assets/ui/NotoSans-Regular.ttf
    ${DEXED_DIR}/assets/ui/OperatorEditor_574x436.png
    ${DEXED_DIR}/assets/ui/Scaling_36_26.png
    ${DEXED_DIR}/assets/ui/Slider_52x52.png
    ${DEXED_DIR}/assets/ui/Switch_64x64.png
    ${DEXED_DIR}/assets/ui/Switch_96x52.png
    ${DEXED_DIR}/assets/ui/SwitchLighted_48x26.png
    ${DEXED_DIR}/assets/builtin_pgm.zip)
target_link_libraries(PocketDAW PRIVATE DexedResources)

# ---- 내장 악기: OB-Xf (OB-X 계열 아날로그 신스, GPLv3, Surge Synth Team) ----
set(OBXF_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/obxf)
file(GLOB_RECURSE OBXF_SOURCES CONFIGURE_DEPENDS ${OBXF_DIR}/source/*.cpp)
list(APPEND OBXF_SOURCES
    ${OBXF_DIR}/pocketdaw/ObxfAdapter.cpp
    ${OBXF_DIR}/gen/version_information.cpp
    ${OBXF_DIR}/gen/paths_subst.cpp
    ${OBXF_DIR}/libs/sst-plugininfra/src/cpufeatures.cpp
    ${OBXF_DIR}/libs/sst-plugininfra/libs/strnatcmp/strnatcmp.cpp)
if(WIN32)
    list(APPEND OBXF_SOURCES ${OBXF_DIR}/libs/sst-plugininfra/src/paths_windows.cpp ${OBXF_DIR}/libs/sst-plugininfra/src/misc_windows.cpp)
    set(OBXF_PLATFORM_DEF WINDOWS=1)
elseif(APPLE)
    list(APPEND OBXF_SOURCES ${OBXF_DIR}/libs/sst-plugininfra/src/paths_macos.mm ${OBXF_DIR}/libs/sst-plugininfra/src/misc_macos.mm)
    set(OBXF_PLATFORM_DEF MAC=1)
else()
    list(APPEND OBXF_SOURCES ${OBXF_DIR}/libs/sst-plugininfra/src/paths_linux.cpp ${OBXF_DIR}/libs/sst-plugininfra/src/misc_linux.cpp)
    set(OBXF_PLATFORM_DEF LINUX=1)
endif()
target_sources(PocketDAW PRIVATE ${OBXF_SOURCES})

set(OBXF_INCLUDES
    ${OBXF_DIR}/pocketdaw ${OBXF_DIR}/source ${OBXF_DIR}/source/components ${OBXF_DIR}/source/editor ${OBXF_DIR}/source/engine
    ${OBXF_DIR}/source/gui ${OBXF_DIR}/source/interface ${OBXF_DIR}/source/core ${OBXF_DIR}/source/midi
    ${OBXF_DIR}/source/utilities ${OBXF_DIR}/source/parameter ${OBXF_DIR}/source/state
    ${OBXF_DIR}/gen ${OBXF_DIR}/libs/fmt/include ${CMAKE_CURRENT_SOURCE_DIR}/third_party/simde
    ${OBXF_DIR}/libs/sst-basic-blocks/include ${OBXF_DIR}/libs/sst-cpputils/include
    ${OBXF_DIR}/libs/sst-plugininfra/include ${OBXF_DIR}/libs/sst-plugininfra/libs/strnatcmp
    ${DEXED_DIR}/libs/MTS-ESP/Client)
set_source_files_properties(${OBXF_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w;$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-fno-char8_t>"
    INCLUDE_DIRECTORIES "${OBXF_INCLUDES}"
    COMPILE_DEFINITIONS "FMT_HEADER_ONLY=1;SST_COMMAND_CTRL_SAME_KEY=1;SST_PLUGININFRA_HAS_VERSION_INFORMATION=1;${OBXF_PLATFORM_DEF}")

file(GLOB OBXF_THEME CONFIGURE_DEPENDS ${OBXF_DIR}/assets/binary/VectorTheme/*)
juce_add_binary_data(ObxfResources
    NAMESPACE ObxfBinaryData
    HEADER_NAME ObxfBinaryData.h
    SOURCES
    ${OBXF_DIR}/assets/binary/icon.svg
    ${OBXF_DIR}/assets/binary/icon-links.svg
    ${OBXF_DIR}/assets/binary/logo.svg
    ${OBXF_DIR}/assets/binary/Jersey20.ttf
    ${OBXF_DIR}/assets/binary/Trek.ttf
    ${OBXF_THEME}
    ${OBXF_DIR}/assets/Patches.zip)
target_link_libraries(PocketDAW PRIVATE ObxfResources)

# ---- 내장 악기: VitaRM (Vital 소스 포크, 웨이브테이블 신스, GPLv3, Matt Tytel) ----
# 'Vital' 이름은 상표라 쓰지 않는다. 보이는 이름은 VitaRM, 코드 안 id·파일 이름은 예전 이름 vial을 그대로 둔다.
set(VITAL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/vital)
file(GLOB VITAL_SOURCES CONFIGURE_DEPENDS ${VITAL_DIR}/source/unity_build/*.cpp)
list(APPEND VITAL_SOURCES ${VITAL_DIR}/pocketdaw/VialAdapter.cpp)
target_sources(PocketDAW PRIVATE ${VITAL_SOURCES})
set(VITAL_INCLUDES ${VITAL_DIR}/pocketdaw)
foreach(d common common/wavetable interface/editor_components interface/editor_sections interface/look_and_feel
          interface/wavetable interface/wavetable/editors interface/wavetable/overlays plugin
          synthesis/synth_engine synthesis/effects synthesis/filters synthesis/framework synthesis/lookups
          synthesis/modulators synthesis/modules synthesis/producers synthesis/utilities)
    list(APPEND VITAL_INCLUDES ${VITAL_DIR}/source/${d})
endforeach()
list(APPEND VITAL_INCLUDES ${VITAL_DIR}/third_party)
set_source_files_properties(${VITAL_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w;-ffast-math;-ftree-vectorize;-funroll-loops;-ffp-contract=off"
    INCLUDE_DIRECTORIES "${VITAL_INCLUDES}")

file(GLOB VITAL_ICONS CONFIGURE_DEPENDS ${VITAL_DIR}/assets/icons/*.svg)
file(GLOB VITAL_TUNINGS CONFIGURE_DEPENDS ${VITAL_DIR}/assets/tunings/*.scl)
juce_add_binary_data(VitalResources
    NAMESPACE VitalBinaryData
    HEADER_NAME VitalBinaryData.h
    SOURCES
    ${VITAL_DIR}/assets/fonts/DroidSansMono.ttf
    ${VITAL_DIR}/assets/fonts/Lato-Light.ttf
    ${VITAL_DIR}/assets/fonts/Lato-Regular.ttf
    ${VITAL_DIR}/assets/fonts/Montserrat-Light.otf
    ${VITAL_DIR}/assets/fonts/Montserrat-Regular.ttf
    ${VITAL_DIR}/assets/default.vitalskin
    ${VITAL_ICONS}
    ${VITAL_TUNINGS})
target_link_libraries(PocketDAW PRIVATE VitalResources)
endif() # PULSE_GPL_PARTS
target_link_libraries(PocketDAW PRIVATE juce::juce_opengl)

# ---- 내장 악기·이펙트: mda 플러그인 (MIT, Paul Kellett · JUCE 이식 M.I. Hollemans) ----
# 플러그인마다 묶음 파일 하나 (third_party/mda/pocketdaw/Mda*.cpp). 이름이 겹치지 않게 이름공간으로 감싼다.
file(GLOB MDA_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mda/pocketdaw/*.cpp)
target_sources(PocketDAW PRIVATE ${MDA_SOURCES})
set_source_files_properties(${MDA_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w"
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mda/pocketdaw/cmake")

if(PULSE_GPL_PARTS)
# ---- 내장 리버브: Dragonfly (GPLv3) DSP + freeverb3 일부 (GPLv2+). 화면은 앱의 파라미터 보기 ----
set(DRAGONFLY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/dragonfly)
file(GLOB DRAGONFLY_SOURCES CONFIGURE_DEPENDS ${DRAGONFLY_DIR}/pocketdaw/*.cpp ${DRAGONFLY_DIR}/common/freeverb/*.cpp)
target_sources(PocketDAW PRIVATE ${DRAGONFLY_SOURCES})
set_source_files_properties(${DRAGONFLY_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w"
    INCLUDE_DIRECTORIES "${DRAGONFLY_DIR}/common;${DRAGONFLY_DIR}/pocketdaw;${DRAGONFLY_DIR}/pocketdaw/shim"
    COMPILE_DEFINITIONS "LIBFV3_FLOAT=1")
endif() # PULSE_GPL_PARTS

# ---- 내장 앰프: Neural Amp Modeler 코어 (MIT) + Eigen 3.4 헤더 (MPL2) + nlohmann json (MIT) ----
set(NAM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nam)
file(GLOB_RECURSE NAM_SOURCES CONFIGURE_DEPENDS ${NAM_DIR}/NAM/*.cpp)
list(APPEND NAM_SOURCES ${NAM_DIR}/pocketdaw/NamAdapter.cpp)
target_sources(PocketDAW PRIVATE ${NAM_SOURCES})
set_source_files_properties(${NAM_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-w"
    INCLUDE_DIRECTORIES "${NAM_DIR};${NAM_DIR}/NAM;${NAM_DIR}/Dependencies/nlohmann;${NAM_DIR}/eigen"
    COMPILE_DEFINITIONS "NAM_SAMPLE_FLOAT=1;NAM_ENABLE_A2_FAST=1;EIGEN_MPL2_ONLY=1")

# ---- 노래하는 트랙: 받아 온 목소리의 녹음을 나누는 WORLD (수정 BSD, 분석 부분만) ----
set(WORLD_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/world/src)
file(GLOB WORLD_SOURCES CONFIGURE_DEPENDS ${WORLD_DIR}/*.cpp)
target_sources(PocketDAW PRIVATE ${WORLD_SOURCES})
set_source_files_properties(${WORLD_SOURCES} PROPERTIES COMPILE_OPTIONS "-w" INCLUDE_DIRECTORIES "${WORLD_DIR}")
set_source_files_properties(src/plugins/voice/Analysis.cpp PROPERTIES INCLUDE_DIRECTORIES "${WORLD_DIR}")

# ---- 다른 기기와 맞추기: Ableton Link (GPL-2.0-or-later 또는 Ableton 과의 계약) + asio (Boost), 헤더만 ----
if(PULSE_GPL_PARTS)
set_source_files_properties(src/engine/LinkSync.cpp src/tests/LinkPeer.cpp PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/link/include;${CMAKE_CURRENT_SOURCE_DIR}/third_party/link/asio")
endif()

# ---- 내장 악기: Pulse Orchestra의 샘플 엔진 sfizz (SFZ 플레이어, BSD-2) ----
# 실제로 컴파일하는 파일은 third_party/sfizz/pocketdaw/sources.txt 하나에 적는다 (안드로이드 gen_jucer.py도 같은 목록).
# simde(MIT)는 OB-Xf, tuning-library(MIT)는 Dexed 와 같이 쓴다.
set(SFIZZ_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sfizz)
file(STRINGS ${SFIZZ_DIR}/pocketdaw/sources.txt SFIZZ_SOURCE_LIST ENCODING UTF-8 REGEX "^[A-Za-z][A-Za-z0-9_./+-]*$")
list(TRANSFORM SFIZZ_SOURCE_LIST PREPEND ${SFIZZ_DIR}/)
target_sources(PocketDAW PRIVATE ${SFIZZ_SOURCE_LIST})
set(SFIZZ_INCLUDES
    ${SFIZZ_DIR}/pocketdaw ${SFIZZ_DIR}/src ${SFIZZ_DIR}/src/sfizz ${SFIZZ_DIR}/src/sfizz/utility/spin_mutex
    ${SFIZZ_DIR}/src/sfizz/utility/bit_array ${SFIZZ_DIR}/external/st_audiofile/src
    ${SFIZZ_DIR}/external/st_audiofile/thirdparty/stb_vorbis ${SFIZZ_DIR}/libs/dr_libs ${SFIZZ_DIR}/libs/libaiff
    ${SFIZZ_DIR}/libs/pugixml ${SFIZZ_DIR}/libs/abseil ${SFIZZ_DIR}/external/spline ${SFIZZ_DIR}/external/kiss_fft
    ${SFIZZ_DIR}/external/cpuid/src ${SFIZZ_DIR}/external/cpuid/platform/src ${SFIZZ_DIR}/external/atomic_queue/include ${SFIZZ_DIR}/external/hiir
    ${SFIZZ_DIR}/external/jsl/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/simde ${CMAKE_CURRENT_SOURCE_DIR}/third_party/tuning-library/include)
set_source_files_properties(${SFIZZ_SOURCE_LIST} PROPERTIES
    COMPILE_OPTIONS "-w"
    INCLUDE_DIRECTORIES "${SFIZZ_INCLUDES}"
    COMPILE_DEFINITIONS "SFIZZ_MIDI_CC_COUNT=512")
# sfizz 본체는 원래 빌드처럼 빠른 수학으로 (무한대·NaN 검사는 남김)
list(FILTER SFIZZ_SOURCE_LIST INCLUDE REGEX "/src/sfizz/")
set_property(SOURCE ${SFIZZ_SOURCE_LIST} APPEND PROPERTY COMPILE_OPTIONS "-ffast-math;-fno-finite-math-only")
set_source_files_properties(src/plugins/orchestra/OrchestraProcessor.cpp PROPERTIES INCLUDE_DIRECTORIES "${SFIZZ_DIR}/src")

# ---- 플러그인 브리지 (공개판에만: 호스트 프로그램에 GPL 인 VST2 헤더가 든다) ----
# PocketDAWBridge: 플러그인을 대신 띄우는 별도 프로세스. 앱 실행 파일 옆에 둔다.
if(PULSE_GPL_PARTS)
add_subdirectory(bridge)
add_dependencies(PocketDAW PocketDAWBridge)

# 브리지 검사용 VST3 신스 (--selftest가 리눅스용으로 끝까지 검사한다)
option(POCKETDAW_TEST_PLUGIN "브리지 검사용 VST3 신스(PDTestSynth)도 빌드" ON)
if(POCKETDAW_TEST_PLUGIN)
    add_subdirectory(tests/plugin)
    add_dependencies(PocketDAW PDTestSynth_VST3)
    add_subdirectory(tests/vst2)
    add_dependencies(PocketDAW PDTestVst2)
    # 설치 프로그램 시험 파일 (tools/make_installer_fixtures.sh로 만든 것) — 빌드 폴더로 복사
    file(COPY tests/installers DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/tests)
endif()
endif() # PULSE_GPL_PARTS
