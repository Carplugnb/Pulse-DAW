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

echo "Builds/Android 준비 완료"
