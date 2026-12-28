#!/bin/sh
# Pulse Wave 를 파일로 뽑는 프로그램을 만든다: 앱의 데스크톱 빌드 폴더에 있는 JUCE 오브젝트를 그대로 쓴다.
#   tools/sounds/render/build_wave.sh <데스크톱 빌드 폴더> <JUCE modules 폴더> <출력 파일>
set -e
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../../.."; build="$1"; juce="$2"; out="$3"
flags="-std=gnu++20 -O3 -march=x86-64-v2 -DNDEBUG=1 -DLINUX=1 -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_MP3AUDIOFORMAT=1 -DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0 -DJUCE_STRICT_REFCOUNTEDPOINTER=1 -Wall -Wextra -Wno-unused-parameter"
work="$(dirname "$out")/wave-obj"; mkdir -p "$work"
for f in tools/sounds/render/wave.cpp src/plugins/wave/PulseWave.cpp src/engine/AppAssets.cpp; do
    o="$work/$(basename "$f").o"
    g++ $flags -DPD_RESOURCES_DIR="\"$root/resources\"" -I"$juce" $(pkg-config --cflags freetype2) -c "$root/$f" -o "$o" &
done
wait
obj="$build/CMakeFiles/PocketDAW.dir$juce"
mods="juce_core juce_events juce_data_structures juce_graphics juce_gui_basics juce_audio_basics juce_audio_formats juce_audio_processors juce_audio_processors_headless juce_gui_extra"
list=""; for m in $mods; do list="$list $(find "$obj/$m" -name '*.o' | tr '\n' ' ')"; done
g++ -o "$out" "$work"/*.o $list -lpthread -ldl -lrt $(pkg-config --libs freetype2 fontconfig) -latomic
