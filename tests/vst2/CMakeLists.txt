# 브리지 VST2 검사용 신스 (PDTestVst2.so). FST 헤더(GPL-3)로 빌드한다.
add_library(PDTestVst2 MODULE PDTestVst2.cpp)
target_include_directories(PDTestVst2 PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../third_party/fst)
set_target_properties(PDTestVst2 PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests/vst2/out)
