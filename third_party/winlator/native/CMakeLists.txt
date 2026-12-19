# Pulse: Winlator 의 X 서버·Vortek 렌더러 네이티브 부분 (LGPL-2.1, ../LICENSE).
# Wine 플러그인 화면을 앱 안에 띄우는 데 쓴다 (bridge/RemoteEditor).
cmake_minimum_required(VERSION 3.22.1)
project(PulseWinScreen C CXX)
if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
    return()   # Wine(Box64) 는 arm64 에서만 돈다 (x86_64 에뮬레이터용 디버그 빌드에서는 뺀다)
endif()
set(BUILD_SHARED_LIBS ON)
add_subdirectory(libadrenotools)
add_subdirectory(winlator)
add_subdirectory(vortekrenderer)
