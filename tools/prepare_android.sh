#!/usr/bin/env bash
# 안드로이드 Studio 프로젝트(Builds/Android)를 만든다.
#
#   tools/prepare_android.sh <Projucer 경로> [libbox64.so 경로]
#
# 1. src/·third_party/ 내용으로 PocketDAW.jucer를 다시 만들고
# 2. Projucer로 Builds/Android를 만든 뒤
# 3. (있으면) Wine 브리지용 Box64를 앱의 네이티브 라이브러리로 넣고
# 4. 네이티브 라이브러리를 설치 때 파일로 풀어 두게 한다.
#    안드로이드 10 이상은 앱 데이터 폴더의 파일을 실행할 수 없어서, Box64는 APK의 lib 폴더에서만 실행된다.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
projucer="${1:?Projucer 경로를 주세요}"
box64="${2:-}"

python3 "$here/tools/gen_jucer.py"
if [ -n "${DISPLAY:-}" ] || ! command -v xvfb-run > /dev/null; then
    "$projucer" --resave "$here/PocketDAW.jucer"
else
    xvfb-run -a "$projucer" --resave "$here/PocketDAW.jucer"
fi

app="$here/Builds/Android/app"
if [ -n "$box64" ]; then
    mkdir -p "$app/src/main/jniLibs/arm64-v8a"
    cp "$box64" "$app/src/main/jniLibs/arm64-v8a/libbox64.so"
    echo "Box64 → $app/src/main/jniLibs/arm64-v8a/libbox64.so"
fi

cat >> "$app/build.gradle" <<'GRADLE'

// PocketDAW: Box64 같은 실행 파일을 lib 폴더에 파일로 풀어 두어야 실행할 수 있다.
android {
    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }
}
GRADLE
echo "Builds/Android 준비 완료"
