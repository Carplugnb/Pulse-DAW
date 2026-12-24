#!/bin/sh
# 소리만 뽑는 프로그램을 만든다: 앱의 데스크톱 빌드 폴더에 있는 JUCE 오브젝트를 그대로 쓴다.
#   tools/sounds/render/build.sh <데스크톱 빌드 폴더> <JUCE modules 폴더> <출력 파일>
set -e
here="$(cd "$(dirname "$0")" && pwd)"; root="$here/../../.."; build="$1"; juce="$2"; out="$3"
flags="-std=gnu++20 -O3 -march=x86-64-v2 -DNDEBUG=1 -DLINUX=1 -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_MP3AUDIOFORMAT=1 -DJUCE_USE_CURL=0 -Wall -Wextra -Wno-unused-parameter"
work="$(dirname "$out")/render-obj"; mkdir -p "$work"
for f in tools/sounds/render/render.cpp src/plugins/sounds/Patch.cpp src/plugins/sounds/SoundPack.cpp src/engine/AppAssets.cpp; do
    o="$work/$(basename "$f").o"
    g++ $flags -DPD_RESOURCES_DIR="\"$root/resources\"" -I"$juce" -c "$root/$f" -o "$o" &
done
wait
obj="$build/CMakeFiles/PocketDAW.dir$juce"
g++ -o "$out" "$work"/*.o "$obj/juce_core/juce_core.cpp.o" $(ls "$obj"/juce_core/*.o | grep -v "/juce_core.cpp.o") "$obj/juce_audio_basics/juce_audio_basics.cpp.o" "$obj"/juce_audio_formats/*.o -lpthread -ldl -lrt
