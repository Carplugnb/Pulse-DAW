#!/usr/bin/env bash
# 안드로이드용 Windows VST3 런타임 묶음(pocketdaw-wine-runtime.zip)을 만든다. (실험 단계)
#
#   tools/make_wine_runtime.sh <PocketDAWBridge.exe> [출력 zip]
#
# 리눅스 x86_64(우분투)에서 돌린다 (GitHub Actions가 Windows 브리지를 빌드한 뒤 돌림).
# 묶음 안:
#   runtime.json         앱이 읽는 실행 방법 (src/bridge/Bridge.h 의 loadRuntimeManifest)
#   wine/                x86_64 Wine (Kron4ek/Wine-Builds의 옮겨 쓸 수 있는 빌드)
#   x86_64-libs/         Wine이 쓰는 x86_64 glibc와 기본 라이브러리 (우분투 패키지에서)
#   PocketDAWBridge.exe  플러그인을 띄우는 Windows용 브리지
# 앱 쪽: Box64(안드로이드 arm64)는 APK의 lib 폴더에 libbox64.so로 들어 있다 (tools/prepare_android.sh).
# 플러그인 창은 아직 띄우지 않는다 (안드로이드에 X 서버가 없어서 Wine 화면 드라이버를 끔).
set -euo pipefail
bridge_exe="${1:?PocketDAWBridge.exe 경로를 주세요}"
out="${2:-pocketdaw-wine-runtime.zip}"

work="$(mktemp -d)"
pack="$work/pocketdaw-wine-runtime"
mkdir -p "$pack/x86_64-libs" "$work/debs"

# WINE_URL을 주지 않으면 Kron4ek/Wine-Builds 최신 배포의 기본 amd64 빌드를 쓴다.
if [ -z "${WINE_URL:-}" ]; then
    WINE_URL="$(curl -fsSL https://api.github.com/repos/Kron4ek/Wine-Builds/releases/latest \
        | python3 -c 'import json,sys; a=[x["browser_download_url"] for x in json.load(sys.stdin)["assets"]]; print(next(u for u in a if u.endswith("-amd64.tar.xz") and "staging" not in u and "wow64" not in u))')"
fi
echo "== Wine: $WINE_URL =="
curl -fsSL -o "$work/wine.tar.xz" "$WINE_URL"
mkdir -p "$work/wine-unpack"
tar -xf "$work/wine.tar.xz" -C "$work/wine-unpack"
mv "$work"/wine-unpack/* "$pack/wine"

echo "== x86_64 라이브러리 =="
pkgs=(libc6 libgcc-s1 libstdc++6 zlib1g libbz2-1.0 libfreetype6 libpng16-16t64 libbrotli1 libunwind8 liblzma5)
(cd "$work/debs" && apt-get download "${pkgs[@]}")
for d in "$work"/debs/*.deb; do dpkg-deb -x "$d" "$work/root"; done
cp -a "$work"/root/usr/lib/x86_64-linux-gnu/*.so* "$pack/x86_64-libs/" 2>/dev/null || true
cp -a "$work"/root/lib/x86_64-linux-gnu/*.so* "$pack/x86_64-libs/" 2>/dev/null || true
cp -aL "$work"/root/usr/lib64/ld-linux-x86-64.so.2 "$pack/x86_64-libs/" 2>/dev/null \
    || cp -aL "$work"/root/lib64/ld-linux-x86-64.so.2 "$pack/x86_64-libs/"

cp "$bridge_exe" "$pack/PocketDAWBridge.exe"
mkdir -p "$pack/prefix" "$pack/home"

cat > "$pack/runtime.json" <<'JSON'
{
  "id": "wine-box64",
  "name": "Windows VST3 (Wine + Box64)",
  "windowsPaths": true,
  "host": "{root}/PocketDAWBridge.exe",
  "launcher": ["{nativeLibs}/libbox64.so", "{root}/wine/bin/wine"],
  "env": {
    "BOX64_LD_LIBRARY_PATH": "{root}/x86_64-libs:{root}/wine/lib/wine/x86_64-unix",
    "BOX64_PATH": "{root}/wine/bin",
    "BOX64_NOBANNER": "1",
    "BOX64_LOG": "0",
    "WINEPREFIX": "{root}/prefix",
    "WINEDEBUG": "-all",
    "WINEDLLOVERRIDES": "winex11.drv=;winewayland.drv=;mscoree=;mshtml=",
    "HOME": "{root}/home",
    "TMPDIR": "{root}/home"
  },
  "pluginFolders": ["{root}/prefix/drive_c/Program Files/Common Files/VST3"],
  "requires": ["{nativeLibs}/libbox64.so", "{root}/wine/bin/wine"]
}
JSON

rm -f "$out"
(cd "$work" && zip -qry -9 "$OLDPWD/$out" pocketdaw-wine-runtime)
ls -la "$out"
rm -rf "$work"
