#pragma once

#include <juce_core/juce_core.h>

namespace pd::assets
{

/** 앱에 함께 들어 있는 파일을 연다 (안드로이드: APK 에셋, 데스크톱: 저장소의 resources 폴더나 실행 파일 옆).
    path 는 "sounds/drums/studio/kit.json" 처럼 '/' 로 잇는다. 없으면 nullptr.
    안드로이드의 스트림은 앞에서부터 차례로만 읽을 수 있고 길이도 모른다: 되감아야 하면 load() 를 쓴다. */
std::unique_ptr<juce::InputStream> open (const juce::String& path);

/** 통째로 메모리에 읽는다 (Ogg 처럼 자리를 옮겨 다니며 읽는 것). */
bool load (const juce::String& path, juce::MemoryBlock& into);

} // namespace pd::assets
