#!/usr/bin/env bash
# 한 판의 APK 를 그 판의 릴리스에 올린다 (.github/workflows/android-publish.yml 이 main 빌드마다 부른다).
#   publish_android.sh <태그> <APK> <제목> [조각을 셀 다른 APK]
# 앱은 그 릴리스의 latest.json 을 읽어 스스로 새로 한다 (src/ui/Updater.h 의 Channel).
# 쓰는 것: GH_TOKEN, REPO (주인/이름), SHA (APK 를 만든 커밋). 저장소 맨 위에서, 그 커밋을 받아 둔 채로 부른다.
set -euo pipefail
tag="$1"; apk="$2"; title="$3"; other="${4:-}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
file=Pulse-android-arm64
cp "$apk" "$work/$file.apk"

# 판: CMakeLists.txt 하나에서. versionCode 는 0.14.2 → 1402
version=$(grep -oP 'project\(PocketDAW VERSION \K[0-9.]+' CMakeLists.txt)
IFS=. read -r ma mi pa <<< "$version"
code=$((ma * 10000 + mi * 100 + pa))

# 바뀐 점은 docs/RELEASE_NOTES.md 에서: 이 판의 것, 그리고 지금 올라가 있는 판과 이 판 사이에 건너뛴 판의 것까지 (없으면 커밋 첫 줄)
before=$(gh release download "$tag" -R "$REPO" -p latest.json -O - 2>/dev/null | jq -r '.version // empty' || true)
python3 - "$version" "$before" <<'PY' > "$work/notes.md"
import sys
version, before = sys.argv[1:3]
key = lambda v: [int(n) for n in v.split(".")] if v.replace(".", "").isdigit() else []
on, out = False, []
for line in open("docs/RELEASE_NOTES.md", encoding="utf-8").read().splitlines():
    if line.startswith("## "):
        number = line[3:].strip()
        on = number == version or bool(before and key(before) < key(number) < key(version))
        if on and number != version:
            out += ["", "### " + number, ""]
    elif on:
        out.append(line)
text = "\n".join(out).strip()
sys.stdout.write(text + "\n" if text else "")
PY
[ -s "$work/notes.md" ] || git log -1 --format=%s > "$work/notes.md"

# 조각 업데이트: 앞 판 APK 와 똑같은 큰 파일(소리 · 모델)을 뺀 '바뀐 부분'만 따로 올린다 (앱의 src/net/ApkDelta).
# 처음 올리는 릴리스면 함께 만든 다른 판의 APK 로 센다: 다른 판이 깔린 기기는 그 안의 소리를 다시 받지 않는다
mkdir "$work/before"
gh release download "$tag" -R "$REPO" -p "$file.apk" -D "$work/before" 2>/dev/null || true
base=-
if [ -f "$work/before/$file.apk" ]; then base="$work/before/$file.apk"; elif [ -n "$other" ] && [ -f "$other" ]; then base="$other"; fi
python3 tools/apk_delta.py "$work/$file.apk" "$base" "$work/$file.delta" > "$work/delta.json"
url="https://github.com/$REPO/releases/download/$tag"
jq -n --arg v "$version" --argjson c "$code" --arg b "$url" --argjson s "$(stat -c %s "$work/$file.apk")" --arg n "$(head -1 "$work/notes.md")" --arg f "$file" --slurpfile d "$work/delta.json" \
  '{version: $v, versionCode: $c, apk: ($b + "/" + $f + ".apk"), size: $s, notes: $n, sha256: $d[0].sha256}
   + (if $d[0].delta then {delta: ($d[0].delta + {url: ($b + "/" + $f + ".delta")})} else {} end)' > "$work/latest.json"
echo "== $tag"
jq 'del(.delta.parts)' "$work/latest.json"
# 나누는 조건과 이 APK 의 소스가 있는 곳 (docs/EDITIONS.md). 본판은 상용 등급에 가입해 소스를 닫은 뒤에는 적지 않는다
case "$tag" in
  pulse-latest) terms=$(jq -r 'if ((.agreements | keys) - .signed) == [] then "" else "AGPL-3.0" end' tools/parts.json) ;;
  *) terms="GPL-3.0-or-later" ;;
esac
{
  cat "$work/notes.md"
  printf '\n커밋 %s 에서 자동으로 빌드한 arm64 APK예요. 앱에서는 설정 → 정보 → 업데이트 확인으로 받을 수 있어요.\n' "${SHA:0:7}"
  [ -z "$terms" ] || printf '\n%s 으로 나누는 자유 소프트웨어예요. 이 APK 의 소스: https://github.com/%s/tree/%s\n' "$terms" "$REPO" "$SHA"
} > "$work/body.md"

if [ -n "${DRY_RUN:-}" ]; then
  mkdir -p "$DRY_RUN/$tag" && cp "$work/$file.apk" "$work/latest.json" "$work/body.md" "$DRY_RUN/$tag/" && { [ ! -f "$work/$file.delta" ] || cp "$work/$file.delta" "$DRY_RUN/$tag/"; }
  exit 0
fi
# 지우고 새로 만들면 그사이(또는 중간에 실패하면 계속) 받을 곳이 없다: 있는 릴리스의 파일을 바꾼다.
# APK 먼저, 그다음 latest.json (앱이 새 판이라고 안 뒤에 옛 APK 를 받지 않게)
cd "$work"
if gh release view "$tag" -R "$REPO" > /dev/null 2>&1; then
  gh release upload "$tag" "$file.apk" -R "$REPO" --clobber
  [ ! -f "$file.delta" ] || gh release upload "$tag" "$file.delta" -R "$REPO" --clobber
  gh release upload "$tag" latest.json -R "$REPO" --clobber
  gh api -X PATCH "repos/$REPO/git/refs/tags/$tag" -f sha="$SHA" -F force=true > /dev/null || echo "::warning::태그를 옮기지 못했어요"
  gh release edit "$tag" -R "$REPO" --title "$title" --notes-file body.md --prerelease
else
  files=("$file.apk" latest.json)
  [ ! -f "$file.delta" ] || files+=("$file.delta")
  gh release create "$tag" "${files[@]}" -R "$REPO" --target "$SHA" --prerelease --title "$title" --notes-file body.md
fi
