#!/usr/bin/env bash
# 안드로이드 Studio 프로젝트(Builds/Android)를 만든다.
#
#   tools/prepare_android.sh <Projucer 경로>
#
# 1. src/·third_party/ 내용으로 PocketDAW.jucer를 다시 만들고
# 2. Projucer로 Builds/Android를 만든다.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
projucer="${1:?Projucer 경로를 주세요}"

python3 "$here/tools/gen_jucer.py"
# JUCE에 안드로이드 전용 고침(Oboe ADPF 힌트)을 넣는다. 모듈 경로는 .jucer와 같다.
python3 "$here/tools/patch_juce_android.py" "$here/../tracktion_engine/modules/juce/modules"
if [ -n "${DISPLAY:-}" ] || ! command -v xvfb-run > /dev/null; then
    "$projucer" --resave "$here/PocketDAW.jucer"
else
    xvfb-run -a "$projucer" --resave "$here/PocketDAW.jucer"
fi

# Projucer는 compileSdk를 targetSdk(28)와 같게 만드는데, JUCE의 매니페스트·자바 코드는 더 새 SDK가 있어야 컴파일된다.
# (targetSdk는 28로 둔다: Wine 브리지 때문. tools/gen_jucer.py 참고)
sed -i 's/compileSdk([0-9]*)/compileSdk(35)/' "$here/Builds/Android/app/build.gradle"
grep -n "compileSdk\|targetSdkVersion" "$here/Builds/Android/app/build.gradle"

# 악기 소리 묶음(.psnd)은 압축하지 않고 넣는다: APK 안에서 그대로 비춰 읽는다 (src/engine/AppAssets.cpp 의 map)
if ! grep -q noCompress "$here/Builds/Android/app/build.gradle"; then
    sed -i '0,/^android {/s//android {\n    androidResources { noCompress "psnd" }/' "$here/Builds/Android/app/build.gradle"
fi
grep -n "noCompress" "$here/Builds/Android/app/build.gradle"

# Wine 플러그인 화면용 Winlator X 서버·Vortek 네이티브 라이브러리 (third_party/winlator, LGPL-2.1).
# Projucer는 네이티브 하위 프로젝트를 모르니 만들어진 CMakeLists.txt 끝에 붙인다. gradle은 만든 .so를 모두 담는다.
cmake_app="$here/Builds/Android/app/CMakeLists.txt"
if ! grep -q "third_party/winlator/native" "$cmake_app"; then
    printf '\n# Pulse: Wine 플러그인 화면 (X 서버·Vortek)\nadd_subdirectory("%s" winlator-native)\n' \
        "$here/third_party/winlator/native" >> "$cmake_app"
fi

echo "Builds/Android 준비 완료"
