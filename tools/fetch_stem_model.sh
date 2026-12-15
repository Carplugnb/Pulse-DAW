#!/usr/bin/env bash
# Stem Separator 모델을 받아 Pulse 형식으로 바꾼다 (CI 가 쓴다. 저장소에는 넣지 않는다: 약 80MB).
#
#   tools/fetch_stem_model.sh <출력 파일 (…/spleeter4.bin)>
#
# 모델: Deezer Spleeter 4stems (MIT, https://github.com/deezer/spleeter). 받은 묶음은 sha256 으로 확인한다.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:?출력 파일을 주세요}"
url="https://github.com/deezer/spleeter/releases/download/v1.4.0/4stems.tar.gz"
sha="3adb4a50ad4eb18c7c4d65fcf4cf2367a07d48408a5eb7d03cd20067429dfaa8"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
curl -fsSL --retry 3 -o "$work/4stems.tar.gz" "$url"
echo "$sha  $work/4stems.tar.gz" | sha256sum -c -
mkdir -p "$work/model"
tar xzf "$work/4stems.tar.gz" -C "$work/model"
py=python3
if ! python3 -c "import tensorflow" 2> /dev/null; then
    # 시스템 파이썬은 건드리지 않고 임시 가상 환경에
    python3 -m venv "$work/venv"
    "$work/venv/bin/pip" install --quiet tensorflow-cpu
    py="$work/venv/bin/python"
fi
mkdir -p "$(dirname "$out")"
"$py" "$here/convert_spleeter.py" "$work/model" "$out"
ls -la "$out"
