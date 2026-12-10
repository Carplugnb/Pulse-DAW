// PocketDAW 안드로이드(Projucer) 빌드용: Dexed 자원은 앱의 BinaryData에 함께 들어간다.
// (데스크톱 CMake 빌드에서는 juce_add_binary_data가 진짜 DexedBinaryData.h를 만들어서 이 폴더는 쓰지 않는다.)
#pragma once
#include "BinaryData.h"
namespace DexedBinaryData = BinaryData;
