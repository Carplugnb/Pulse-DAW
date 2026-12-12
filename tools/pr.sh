#!/usr/bin/env bash
# AI가 만든 패치(unified diff)를 브랜치로 올리고 PR을 만든다. 태블릿(Termux)·Codespaces 어디서나.
#
#   tools/pr.sh <패치.diff> <브랜치 이름> "<PR 제목>" [PR 본문.md]
#
#   LOCAL_TEST=1 tools/pr.sh …   올리기 전에 이 기계에서도 빌드·테스트한다 (리눅스, 첫 빌드는 오래 걸림)
#
# 순서: main 최신으로 새 브랜치 → 패치 적용 → gen_jucer.py → (LOCAL_TEST) 빌드·테스트 → 커밋·푸시 → PR → CI 결과 기다리기.
# 빌드·테스트는 PR에서 GitHub Actions("Desktop tests", "Android")가 돈다. 결과 숫자는 그 실행의 Summary에 나온다.
# 필요: git, gh(로그인됨), python3. Termux: pkg install git gh python
set -euo pipefail

patch="$(realpath "${1:?패치 파일을 주세요}")"
branch="${2:?브랜치 이름을 주세요 (예: feature/app-folders)}"
title="${3:?PR 제목을 주세요}"
body="${4:-}"

root="$(git rev-parse --show-toplevel)"
cd "$root"

if [ -n "$(git status --porcelain)" ]; then
    echo "작업 폴더에 커밋하지 않은 변경이 있어요. 먼저 정리해 주세요 (git stash 등)." >&2
    exit 1
fi

echo "== 1. main 최신으로 새 브랜치 $branch"
git fetch -q origin main
git switch -c "$branch" origin/main

echo "== 2. 패치 적용"
if ! git apply --3way --whitespace=nowarn "$patch"; then
    echo "패치가 깨끗이 맞지 않아요. 충돌 표시(<<<<<<<)가 있는 파일을 고친 뒤 다시 git add 해 주세요." >&2
    git status --short
    exit 2
fi

echo "== 3. tools/gen_jucer.py"
python3 tools/gen_jucer.py

if [ "${LOCAL_TEST:-0}" = "1" ]; then
    echo "== 4. 빌드·테스트 (이 기계)"
    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/tmp/xdg}"; mkdir -p "$XDG_RUNTIME_DIR"
    run() { if [ -n "${DISPLAY:-}" ]; then "$@"; else xvfb-run -a -s "-screen 0 1920x1080x24" "$@"; fi; }
    run build/PocketDAW_artefacts/Release/PocketDAW --selftest | tee /tmp/selftest.log | grep -E "^\[FAIL\]|SELFTEST"
    run build/PocketDAW_artefacts/Release/PocketDAW --uitest   | tee /tmp/uitest.log   | grep -E "^\[FAIL\]|UITEST"
else
    echo "== 4. 빌드·테스트는 PR의 GitHub Actions가 해요 (LOCAL_TEST=1 이면 여기서도)"
fi

echo "== 5. 커밋·푸시"
git add -A
git commit -q -m "$title"
git push -u origin "$branch"

echo "== 6. PR"
if [ -n "$body" ]; then
    url="$(gh pr create --base main --head "$branch" --title "$title" --body-file "$body")"
else
    url="$(gh pr create --base main --head "$branch" --title "$title" --body "AI 패치. 테스트 결과는 Desktop tests 실행의 Summary를 보세요.")"
fi
echo "$url"

echo "== 7. CI 결과 기다리기 (Ctrl+C로 그만 봐도 CI는 계속 돌아요)"
sleep 20
gh pr checks "$url" --watch || true
