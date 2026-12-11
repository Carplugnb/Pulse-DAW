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
if [ -n "${DISPLAY:-}" ] || ! command -v xvfb-run > /dev/null; then
    "$projucer" --resave "$here/PocketDAW.jucer"
else
    xvfb-run -a "$projucer" --resave "$here/PocketDAW.jucer"
fi

echo "Builds/Android 준비 완료"
