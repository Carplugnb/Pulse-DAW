#!/usr/bin/env bash
# 안드로이드용 Windows VST3 런타임 묶음(pocketdaw-wine-runtime.zip)을 만든다. (실험 단계)
#
#   tools/make_wine_runtime.sh <PocketDAWBridge.exe> [출력 zip]
#
# 리눅스 x86_64(우분투)에서 돌린다 (GitHub Actions가 Windows 브리지를 빌드한 뒤 돌림).
# 필요한 패키지: gcc-aarch64-linux-gnu g++-aarch64-linux-gnu patchelf cmake ninja-build zip
# 묶음 안:
#   runtime.json         앱이 읽는 실행 방법 (src/bridge/Bridge.h 의 loadRuntimeManifest)
#   box64/box64          arm64 glibc용 Box64 (x86_64 리눅스 프로그램을 arm64에서 돌림)
#   aarch64-libs/        Box64가 쓰는 arm64 glibc (Termux glibc-packages 빌드, 안드로이드 seccomp 대응)
#   wine/                x86_64 Wine (Kron4ek/Wine-Builds의 옮겨 쓸 수 있는 빌드)
#   x86_64-libs/         Wine이 쓰는 x86_64 glibc와 기본 라이브러리 (우분투 패키지 + Box64의 x64lib)
#   PocketDAWBridge.exe  플러그인을 띄우는 Windows용 브리지
#   dxvk/<판>/*.dll      DXVK (zlib): Direct3D 11 → Vulkan. 플러그인 화면(Direct2D · D3D)을 그린다. 앱이 GPU 에 맞는 판을
#                        PocketDAWBridge.exe 옆으로 옮겨 놓는다
#   vortek/              Vortek 클라이언트 ICD (LGPL-2.1, third_party/winlator/vortek-client): Wine 의 Vulkan 호출을
#                        앱 안 Vortek 서버로 보내 기기 GPU 드라이버로 그린다 (Adreno · Mali · Xclipse 모두)
#   wine/share/wine/fonts/  윈도우 기본 글꼴 대신 쓰는 글꼴 (Liberation · Selawik: OFL-1.1, DejaVu: Bitstream Vera)
#   aarch64-libs/libvulkan.so.1  Khronos Vulkan 로더 (Apache-2.0, arm64 glibc). Box64 가 Wine 의 libvulkan 을 여기로 잇는다
#   gl/, aarch64-libs/libEGL.so.1  Mesa(llvmpipe, arm64 glibc) 와 그리로 잇는 libEGL (bridge/gl/pulse_egl.c):
#                        OpenGL 로만 그리는 플러그인의 화면. CPU 로 그려서 GPU · 드라이버와 상관없이 된다
# Box64의 ELF 인터프리터는 128자 자리표시 경로로 박아 두고, 앱이 설치할 때 실제 경로로 바꾼다
# (runtime.json의 patchRoot). 안드로이드 Box64(bionic) 빌드는 리눅스 프로그램을 못 돌려서 glibc 빌드를 쓴다.
# 플러그인 창: 앱 안 X 서버(WinScreen, Winlator)에 winex11 로 띄운다 (runtime.json "screen"). X 서버를 못 켜면 null 드라이버.
set -euo pipefail
bridge_exe="${1:?PocketDAWBridge.exe 경로를 주세요}"
out="${2:-pocketdaw-wine-runtime.zip}"

work="$(mktemp -d)"
pack="$work/pocketdaw-wine-runtime"
mkdir -p "$pack/x86_64-libs" "$pack/aarch64-libs" "$pack/box64" "$work/debs"
placeholder="/pocketdaw-runtime-root-placeholder_____________________________________________________________________________________________"

# 앱이 스스로 받아 까는 묶음이라, 기기에서 시험한 판에 고정한다 (올릴 때는 여기를 바꾸고 기기 시험 시나리오 2 를 다시 돌린다)
box64_commit="${BOX64_COMMIT:-909383569757d3fcac67df4b38ee9888f08ef5bf}"   # v0.4.5 뒤 (2026-12-21)
wine_ver="${WINE_VERSION:-12.0-rc2}"

echo "== Box64 (arm64 glibc): $box64_commit =="
git init -q "$work/box64-src"
git -C "$work/box64-src" fetch -q --depth 1 https://github.com/ptitSeb/box64.git "$box64_commit"
git -C "$work/box64-src" checkout -q FETCH_HEAD
cmake -S "$work/box64-src" -B "$work/box64-build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_ASM_COMPILER=aarch64-linux-gnu-gcc \
    -DARM64=1 -DARM_DYNAREC=ON -DBAD_SIGNAL=ON
cmake --build "$work/box64-build" --target box64
# 순서 중요: strip 먼저, 그다음 인터프리터만 바꾼다 (patchelf 뒤 strip이나 --set-rpath는 Box64를 깨뜨린다.
# 라이브러리 경로는 runtime.json의 LD_LIBRARY_PATH로 준다)
aarch64-linux-gnu-strip -o "$pack/box64/box64" "$work/box64-build/box64"
cp -a "$work"/box64-src/x64lib/*.so* "$pack/x86_64-libs/" 2>/dev/null || true
# arm64 glibc는 Termux의 glibc-packages(gpkg) 빌드를 쓴다. 보통 glibc는 안드로이드 앱 seccomp가 막는
# 시스템 호출(clone3, faccessat2 등)을 불러서 바로 "Bad system call"(SIGSYS)로 죽는다 (TB370FU 실기기에서 확인).
# Termux 빌드는 그런 호출을 허용된 호출로 바꿔 둔 glibc다 (LGPL). 못 받으면 교차 컴파일러의 glibc로 물러선다.
gpkg="https://sync.termux-pacman.dev/gpkg/aarch64"
gpkg_pick() { # 패키지 이름 → "파일이름 sha256"
    local d; d=$(ls -d "$work/gpkg-db/$1"-[0-9]* 2>/dev/null | head -1) || return 1
    [ -n "$d" ] || return 1
    awk '/%FILENAME%/{getline; f=$0} /%SHA256SUM%/{getline; h=$0} END{print f, h}' "$d/desc"
}
gpkg_get() { # 패키지 이름 → 받아서 $work/gpkg 에 푼다
    local file sum
    read -r file sum < <(gpkg_pick "$1") || return 1
    curl -fsSL --retry 3 -o "$work/gpkg/$file" "$gpkg/$file" && echo "$sum  $work/gpkg/$file" | sha256sum -c - > /dev/null || return 1
    tar -xJf "$work/gpkg/$file" -C "$work/gpkg" && echo "Termux $file"
}
termux_glibc=0
mkdir -p "$work/gpkg-db" "$work/gpkg"
if curl -fsSL --retry 3 -o "$work/gpkg.db" "$gpkg/gpkg.db" && tar -xzf "$work/gpkg.db" -C "$work/gpkg-db"; then
    termux_glibc=1
    for pkg in glibc gcc-libs-glibc; do gpkg_get "$pkg" || { termux_glibc=0; break; }; done
fi
tglibc="$work/gpkg/data/data/com.termux/files/usr/glibc/lib"
for lib in ld-linux-aarch64.so.1 libc.so.6 libm.so.6 libdl.so.2 libpthread.so.0 librt.so.1 libresolv.so.2 libutil.so.1 libgcc_s.so.1; do
    if [ "$termux_glibc" = 1 ] && [ -e "$tglibc/$lib" ]; then
        cp -aL "$tglibc/$lib" "$pack/aarch64-libs/"
    else
        cp -aL "/usr/aarch64-linux-gnu/lib/$lib" "$pack/aarch64-libs/" 2>/dev/null || echo "($lib 없음)"
    fi
done
chmod 755 "$pack"/aarch64-libs/*
[ "$termux_glibc" = 1 ] || echo "!! Termux glibc를 못 받아 보통 glibc를 넣었어요 (안드로이드에서 SIGSYS로 죽을 수 있어요)"
patchelf --set-interpreter "$placeholder/aarch64-libs/ld-linux-aarch64.so.1" "$pack/box64/box64"

echo "== OpenGL (Mesa llvmpipe, arm64 glibc) =="
# Direct2D · Direct3D 는 DXVK 가 기기 GPU 로 그리지만, OpenGL 로만 그리는 플러그인(Vital 등)은 길이 없어 까맸다.
# Mesa 가 CPU 로 그려 앱 안 X 서버에 보내게 한다 (까닭은 bridge/gl/pulse_egl.c). 앱이 접두에 "UseEGL" 을 켠다 (src/bridge/Bridge.cpp).
# 기대는 라이브러리까지 gl/ 에 따로 둔다: aarch64-libs 에 섞으면 Box64 가 libX11 · libxcb 도 arm64 판으로 이어서 Wine 의 화면 전체가 달라진다.
here="$(cd "$(dirname "$0")/.." && pwd)"
gl_add() { # 라이브러리 이름 → gl/ 에, 기대는 것까지
    local name="$1" need
    if [ -e "$pack/gl/$name" ] || [ -e "$pack/aarch64-libs/$name" ]; then return 0; fi
    if [ -e "$tglibc/$name" ]; then
        aarch64-linux-gnu-strip --strip-unneeded -o "$pack/gl/$name" "$(readlink -f "$tglibc/$name")" || return 1
    elif [ "$name" = libxml2.so.2 ]; then
        aarch64-linux-gnu-gcc -O2 -fPIC -shared -w -o "$pack/gl/$name" "$here/bridge/gl/xml2_stub.c" \
            -Wl,-soname,libxml2.so.2 -Wl,--version-script="$here/bridge/gl/xml2_stub.map" || return 1
    else
        echo "!! OpenGL 이 찾는 $name 가 없어요"; return 1
    fi
    for need in $(readelf -d "$pack/gl/$name" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do gl_add "$need" || return 1; done
}
make_gl() {
    [ "$termux_glibc" = 1 ] || return 1
    local pkg f
    for pkg in mesa-glibc libllvm-glibc libglvnd-glibc libdrm-glibc libexpat-glibc zlib-glibc zstd-glibc libx11-glibc libxcb-glibc \
               libxau-glibc libxdmcp-glibc libxshmfence-glibc libwayland-glibc libelf-glibc libbz2-glibc libffi-glibc libedit-glibc \
               ncurses-glibc liblzma-glibc; do
        gpkg_get "$pkg" || { echo "!! $pkg 를 못 받았어요"; return 1; }
    done
    # 헤더는 glvnd 묶음의 것 (EGL · KHR 만 따로: 같은 폴더에 glibc 헤더도 있어 통째로 넣으면 교차 컴파일러의 것과 섞인다)
    mkdir -p "$work/egl" "$pack/gl" && cp -a "$tglibc/../include/EGL" "$tglibc/../include/KHR" "$work/egl/" || return 1
    gl_add libEGL_mesa.so.0 && gl_add libEGL.so.1 || return 1
    # glvnd 의 libEGL 은 이름을 바꾼다: libEGL.so.1 이라는 이름은 아래 pulse_egl 의 것이다
    mv "$pack/gl/libEGL.so.1" "$pack/gl/libEGL_glvnd.so.1" && patchelf --set-soname libEGL_glvnd.so.1 "$pack/gl/libEGL_glvnd.so.1" || return 1
    for f in "$pack"/gl/*.so*; do patchelf --set-rpath '$ORIGIN' "$f" || return 1; done
    printf '{ "file_format_version": "1.0.0", "ICD": { "library_path": "libEGL_mesa.so.0" } }\n' > "$pack/gl/50_mesa.json"
    aarch64-linux-gnu-gcc -O2 -fPIC -shared -Wall -DEGL_NO_X11 -I"$work/egl" -o "$pack/aarch64-libs/libEGL.so.1" "$here/bridge/gl/pulse_egl.c" \
        -Wl,-soname,libEGL.so.1 -Wl,-rpath,'$ORIGIN/../gl' -Wl,--no-as-needed -L"$pack/gl" -l:libEGL_glvnd.so.1 -Wl,--allow-shlib-undefined -ldl || return 1
    aarch64-linux-gnu-strip "$pack/aarch64-libs/libEGL.so.1"
    chmod 755 "$pack"/gl/*.so* "$pack/aarch64-libs/libEGL.so.1"
    du -sh "$pack/gl"
}
if ! make_gl; then
    echo "::warning::OpenGL(Mesa) 를 못 넣었어요: OpenGL 로만 그리는 플러그인은 화면이 비어요"
    rm -rf "$pack/gl" "$pack/aarch64-libs/libEGL.so.1"
fi

# WINE_URL을 주지 않으면 Kron4ek/Wine-Builds 의 $wine_ver amd64 "wow64" 빌드를 쓴다.
# 새 WoW64 빌드는 32비트 프로그램도 64비트 프로세스 안에서 돌린다 (lib/wine/i386-unix 가 없다).
# 예전 방식 빌드는 접두를 만들 때(wineboot) 32비트 wine(i386-unix)을 띄우는데, Box64 는 32비트를 못 돌려
# ("BOX32 ... i386-unix/wine is not an executable") 안드로이드에서 접두가 안 만들어졌다.
WINE_URL="${WINE_URL:-https://github.com/Kron4ek/Wine-Builds/releases/download/$wine_ver/wine-$wine_ver-amd64-wow64.tar.xz}"
echo "== Vulkan 로더 · Vortek 클라이언트 (arm64 glibc) =="
# 헤더만 쓴다 (X11 · xcb · Vulkan 헤더는 아키텍처와 상관없다). 라이브러리는 런타임의 것을 쓴다.
vkver="v1.3.296"
git clone -q --depth 1 -b "$vkver" https://github.com/KhronosGroup/Vulkan-Headers.git "$work/vk-headers"
git clone -q --depth 1 -b "$vkver" https://github.com/KhronosGroup/Vulkan-Loader.git "$work/vk-loader"
cmake -S "$work/vk-headers" -B "$work/vk-headers-build" -G Ninja -DCMAKE_INSTALL_PREFIX="$work/vk-hdr" > /dev/null
cmake --install "$work/vk-headers-build" > /dev/null
mkdir -p "$work/xdev-debs" "$work/xdev" "$work/xpc"
(cd "$work/xdev-debs" && apt-get download libx11-dev x11proto-dev libxcb1-dev libxrandr-dev libxrender-dev \
    || { sudo apt-get update -q && apt-get download libx11-dev x11proto-dev libxcb1-dev libxrandr-dev libxrender-dev; })
for d in "$work"/xdev-debs/*.deb; do dpkg-deb -x "$d" "$work/xdev"; done
xinc="$work/xdev/usr/include"
for m in xcb x11; do
    printf 'includedir=%s\nName: %s\nDescription: headers\nVersion: 1.8\nCflags: -I${includedir}\n' "$xinc" "$m" > "$work/xpc/$m.pc"
done
PKG_CONFIG_LIBDIR="$work/xpc" cmake -S "$work/vk-loader" -B "$work/vk-loader-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
    -DVULKAN_HEADERS_INSTALL_DIR="$work/vk-hdr" -DCMAKE_PREFIX_PATH="$work/vk-hdr" \
    -DBUILD_WSI_WAYLAND_SUPPORT=OFF -DUSE_GAS=OFF > /dev/null
cmake --build "$work/vk-loader-build"
aarch64-linux-gnu-strip -o "$pack/aarch64-libs/libvulkan.so.1" "$work/vk-loader-build/loader/libvulkan.so.1"
cmake -S "$here/third_party/winlator/vortek-client" -B "$work/vortek-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc \
    -DCMAKE_C_FLAGS="-I$work/vk-hdr/include -I$xinc" > /dev/null
cmake --build "$work/vortek-build"
mkdir -p "$pack/vortek"
aarch64-linux-gnu-strip -o "$pack/vortek/libvulkan_vortek.so" "$work/vortek-build/libvulkan_vortek.so"
# library_path 는 이 json 자리를 기준으로 한다 (앱이 어디에 풀든 맞다)
cat > "$pack/vortek/vortek_icd.json" <<'JSON'
{
    "file_format_version": "1.0.1",
    "ICD": {
        "library_path": "./libvulkan_vortek.so",
        "library_arch": "64",
        "api_version": "1.3.296"
    }
}
JSON
cp "$here/third_party/winlator/LICENSE" "$pack/vortek/LICENSE-LGPL-2.1"

echo "== DXVK =="
# 두 판을 넣고 앱이 GPU 를 보고 고른다 (src/bridge/GpuInfo.h): 2.4.1 은 Vulkan 1.3 과 VK_EXT_robustness2 가 있어야 한다.
# Mali 드라이버(미디어텍 · 구글 텐서 · 삼성 일부)에는 그 확장이 없어서 1.10.3 으로 그린다 (Winlator 도 이 두 판을 쓴다).
dxvk_ver="2.4.1"
dxvk_old="1.10.3"
dxvk_old_commit="e4fd5e9e8d335e8a2c0814829207cbd421f7e40e"   # v1.10.3
mkdir -p "$pack/dxvk/$dxvk_ver" "$pack/dxvk/$dxvk_old"
curl -fsSL --retry 3 -o "$work/dxvk.tar.gz" "https://github.com/doitsujin/dxvk/releases/download/v$dxvk_ver/dxvk-$dxvk_ver.tar.gz"
tar -xzf "$work/dxvk.tar.gz" -C "$work"
for dll in dxgi d3d11 d3d10core; do cp "$work/dxvk-$dxvk_ver/x64/$dll.dll" "$pack/dxvk/$dxvk_ver/"; done
cp "$pack/dxvk/$dxvk_ver"/*.dll "$pack/"   # 예전 앱은 호스트 옆의 것을 그대로 쓴다
# 1.10.3 은 플러그인 창을 여닫을 때마다 GPU 메모리를 320 MB 씩 흘려서, 열 몇 번 뒤에는 화면이 안 나왔다.
# 2.0 에서 고쳐진 것이라 그 부분만 옮겨 직접 빌드한다 (까닭과 내용: tools/patches/dxvk-1.10.3.patch)
git init -q "$work/dxvk-src"
git -C "$work/dxvk-src" fetch -q --depth 1 https://github.com/doitsujin/dxvk.git "$dxvk_old_commit"
git -C "$work/dxvk-src" checkout -q FETCH_HEAD
git -C "$work/dxvk-src" apply "$here/tools/patches/dxvk-$dxvk_old.patch"
cat > "$work/dxvk-cross.txt" <<'MESON'
[binaries]
c = 'x86_64-w64-mingw32-gcc-posix'
cpp = 'x86_64-w64-mingw32-g++-posix'
ar = 'x86_64-w64-mingw32-ar'
strip = 'x86_64-w64-mingw32-strip'
windres = 'x86_64-w64-mingw32-windres'
[properties]
needs_exe_wrapper = true
[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
MESON
# 요즘 GCC 는 표준 헤더를 덜 끌어온다: 1.10.3 이 적지 않은 것을 넣어 준다
meson setup "$work/dxvk-build" "$work/dxvk-src" --cross-file "$work/dxvk-cross.txt" --buildtype release \
    -Denable_d3d9=false -Denable_tests=false "-Dcpp_args=-include cstdint -include cstring -include algorithm -include utility" > "$work/dxvk-meson.log" \
    || { tail -40 "$work/dxvk-meson.log"; exit 1; }
ninja -C "$work/dxvk-build" src/dxgi/dxgi.dll src/d3d11/d3d11.dll src/d3d10/d3d10core.dll > "$work/dxvk-build.log" 2>&1 \
    || { grep -A6 -E "error|FAILED" "$work/dxvk-build.log" | head -60; exit 1; }
for dll in dxgi/dxgi d3d11/d3d11 d3d10/d3d10core; do
    x86_64-w64-mingw32-strip -o "$pack/dxvk/$dxvk_old/$(basename "$dll").dll" "$work/dxvk-build/src/$dll.dll"
done
# 시스템 것이 아닌 DLL(libstdc++ 등)을 찾으면 Wine 에서 안 올라간다
if objdump -p "$pack/dxvk/$dxvk_old"/*.dll | grep "DLL Name" | grep -iE "libstdc|libgcc|winpthread"; then echo "!! DXVK 가 묶음에 없는 DLL 을 찾아요"; exit 1; fi
ls -l "$pack"/dxvk/*/
curl -fsSL --retry 3 -o "$pack/LICENSE-DXVK" "https://raw.githubusercontent.com/doitsujin/dxvk/v$dxvk_ver/LICENSE"

echo "== Wine: $WINE_URL =="
curl -fsSL -o "$work/wine.tar.xz" "$WINE_URL"
mkdir -p "$work/wine-unpack"
tar -xf "$work/wine.tar.xz" -C "$work/wine-unpack"
mv "$work"/wine-unpack/* "$pack/wine"

echo "== x86_64 라이브러리 =="
# libfreetype6 은 harfbuzz 를 NEEDED 로 가진다. 빠지면 Wine 의 글꼴 초기화가 빈 함수 포인터를 불러 죽고
# (Box64 "Ask to run at NULL"), 그 바람에 window station/데스크톱이 안 만들어져 wineboot 가 끝없이 돈다
# (TB322FC 실기기에서 확인). 리눅스 PC에서는 시스템 라이브러리가 대신 쓰여 드러나지 않았다.
# X11 (winex11 이 앱 X 서버에 붙는다): Box64 가 arm64 판을 못 찾으면 이 x86_64 판을 에뮬레이션으로 쓴다
pkgs=(libc6 libgcc-s1 libstdc++6 zlib1g libbz2-1.0 libfreetype6 libpng16-16t64 libbrotli1 liblzma5
      libharfbuzz0b libglib2.0-0t64 libgraphite2-3 libpcre2-8-0 libfontconfig1 libexpat1
      libx11-6 libx11-xcb1 libxcb1 libxau6 libxdmcp6 libbsd0 libmd0 libxext6 libxrender1 libxrandr2 libxi6
      libxfixes3 libxcursor1 libxinerama1 libxcomposite1 libxxf86vm1 libxkbcommon0)
(cd "$work/debs" && apt-get download "${pkgs[@]}" || { sudo apt-get update -q && apt-get download "${pkgs[@]}"; })
for d in "$work"/debs/*.deb; do dpkg-deb -x "$d" "$work/root"; done
cp -a "$work"/root/usr/lib/x86_64-linux-gnu/*.so* "$pack/x86_64-libs/" 2>/dev/null || true
cp -a "$work"/root/lib/x86_64-linux-gnu/*.so* "$pack/x86_64-libs/" 2>/dev/null || true
cp -aL "$work"/root/usr/lib64/ld-linux-x86-64.so.2 "$pack/x86_64-libs/" 2>/dev/null \
    || cp -aL "$work"/root/lib64/ld-linux-x86-64.so.2 "$pack/x86_64-libs/"

echo "== 글꼴 =="
# Wine 에는 Tahoma 하나뿐이라 Verdana · Arial · Segoe UI 를 찾는 플러그인은 글자가 안 나오거나 엉뚱한 글꼴로 나왔다.
# 글자 너비가 같은 글꼴을 넣고, 이름은 앱이 접두에 이어 준다 (src/bridge/Bridge.cpp windowsSettings: 파일 이름을 보고 고른다).
fonts="$pack/wine/share/wine/fonts"
(cd "$work/debs" && apt-get download fonts-liberation fonts-dejavu-core)
for d in "$work"/debs/fonts-*.deb; do dpkg-deb -x "$d" "$work/fontroot"; done
for f in LiberationSans-{Regular,Bold,Italic,BoldItalic} LiberationSerif-{Regular,Bold} LiberationMono-{Regular,Bold}; do
    cp "$work/fontroot/usr/share/fonts/truetype/liberation/$f.ttf" "$fonts/"
done
cp "$work"/fontroot/usr/share/fonts/truetype/dejavu/DejaVuSans{,-Bold}.ttf "$fonts/"
cp "$work/fontroot/usr/share/doc/fonts-liberation/copyright" "$pack/LICENSE-fonts-Liberation"
cp "$work/fontroot/usr/share/doc/fonts-dejavu-core/copyright" "$pack/LICENSE-fonts-DejaVu"
# Selawik: 마이크로소프트가 낸 Segoe UI 와 너비가 같은 글꼴 (OFL-1.1). 못 받으면 앱이 Tahoma 로 잇는다
if curl -fsSL --retry 3 -o "$work/selawik.zip" "https://github.com/microsoft/Selawik/releases/download/1.01/Selawik_Release.zip" \
   && echo "3f62c51e05e3b5a1e6241cf92a371f0be2ea1183aa87b30718bbd40832a8d423  $work/selawik.zip" | sha256sum -c - > /dev/null; then
    unzip -q -o -j "$work/selawik.zip" 'selawk.ttf' 'selawkb.ttf' 'selawksb.ttf' 'selawkl.ttf' -d "$fonts"
    cp "$here/tools/licenses/OFL-Selawik.txt" "$pack/LICENSE-fonts-Selawik"
else
    echo "!! Selawik 글꼴을 못 받았어요 (Segoe UI 는 Tahoma 로 보여요)"
fi
ls "$fonts"/*.ttf

# 빠진 x86_64 라이브러리가 없는지 확인 (Wine 의 unix 쪽 .so 와 x86_64-libs 의 NEEDED)
missing=0
for so in "$pack"/x86_64-libs/*.so* "$pack"/wine/lib/wine/x86_64-unix/*.so; do
    [ -f "$so" ] || continue
    for need in $(readelf -d "$so" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
        if [ ! -e "$pack/x86_64-libs/$need" ] && [ ! -e "$pack/wine/lib/wine/x86_64-unix/$need" ]; then
            echo "!! $(basename "$so") 가 찾는 $need 가 없어요"; missing=1
        fi
    done
done
[ "$missing" = 0 ] && echo "x86_64 라이브러리: 빠진 것 없음"

cp "$bridge_exe" "$pack/PocketDAWBridge.exe"
mkdir -p "$pack/prefix" "$pack/home"

cat > "$pack/runtime.json" <<'JSON'
{
  "id": "wine-box64",
  "name": "Windows VST3 (Wine + Box64)",
  "windowsPaths": true,
  "host": "{root}/PocketDAWBridge.exe",
  "launcher": ["{root}/box64/box64", "{root}/wine/bin/wine"],
  "env": {
    "LD_LIBRARY_PATH": "{root}/aarch64-libs",
    "BOX64_LD_LIBRARY_PATH": "{root}/x86_64-libs:{root}/wine/lib/wine/x86_64-unix",
    "BOX64_PATH": "{root}/wine/bin",
    "BOX64_NOBANNER": "1",
    "BOX64_LOG": "0",
    "WINEPREFIX": "{root}/prefix",
    "WINEARCH": "win64",
    "WINEDEBUG": "-all",
    "WINEDLLOVERRIDES": "winex11.drv=;winewayland.drv=;mscoree=;mshtml=;plugplay.exe=d;iexplore.exe=d;winemenubuilder.exe=d;winedevice.exe=d;svchost.exe=d",
    "HOME": "{root}/home",
    "TMPDIR": "{root}/home"
  },
  "screen": {
    "env": {
      "VK_ICD_FILENAMES": "{root}/vortek/vortek_icd.json",
      "VORTEK_SERVER_PATH": "@pulse.vortek",
      "DXVK_LOG_LEVEL": "none",
      "DXVK_STATE_CACHE": "1",
      "__EGL_VENDOR_LIBRARY_FILENAMES": "{root}/gl/50_mesa.json",
      "LIBGL_ALWAYS_SOFTWARE": "1",
      "GALLIUM_DRIVER": "llvmpipe",
      "LP_NUM_THREADS": "2",
      "WINEDLLOVERRIDES": "dxgi,d3d11,d3d10core=n,b"
    }
  },
  "pluginFolders": ["{root}/prefix/drive_c/Program Files/Common Files/VST3"],
  "requires": ["{root}/box64/box64", "{root}/wine/bin/wine"],
  "patchRoot": ["box64/box64"]
}
JSON

echo "== 고지 =="
mkdir -p "$pack/licenses"
mv "$pack"/LICENSE-* "$pack/licenses/"
cp "$here/third_party/winlator/LICENSE" "$pack/licenses/LICENSE-LGPL-2.1"
cp "$here/LICENSE" "$pack/licenses/LICENSE-Pulse-GPL-3.0"
cp "$work/box64-src/LICENSE" "$pack/licenses/LICENSE-Box64"
cp "$work/vk-loader/LICENSE.txt" "$pack/licenses/LICENSE-Vulkan-Loader"
for p in "$work"/root/usr/share/doc/*/copyright; do
    cp -L "$p" "$pack/licenses/ubuntu-$(basename "$(dirname "$p")").txt" 2>/dev/null || true
done
for d in "$work"/gpkg/data/data/com.termux/files/usr/glibc/share/doc/*-glibc; do
    cat "$d"/copyright* "$d"/LICENSE* "$d"/COPYING* > "$pack/licenses/arm64-$(basename "$d").txt" 2>/dev/null || true
done
find "$pack/licenses" -name 'arm64-*' -empty -delete
[ ! -d "$pack/gl" ] || cp "$here/tools/licenses/MIT-Mesa.txt" "$here/tools/licenses/Apache-2.0-LLVM.txt" "$pack/licenses/"
{
    cat <<TXT
Pulse Windows plug-in runtime
=============================
This pack lets the Pulse app (https://github.com/Carplugnb/Pulse-DAW) run Windows VST3 plug-ins on Android.
It is built by tools/make_wine_runtime.sh in that repository, from unmodified upstream builds unless noted.
Licence texts are in the licenses folder. While installing, the app itself changes two paths: the program loader of
box64, and the folder in which wineserver and ntdll.so keep their socket (Android has no /tmp).

Component (where)                              Licence                      Source
PocketDAWBridge.exe                            GPL-3.0-or-later             https://github.com/Carplugnb/Pulse-DAW (bridge/)
Wine $wine_ver (wine/)                         LGPL-2.1-or-later            https://gitlab.winehq.org/wine/wine/-/tree/wine-$wine_ver
                                                                            built by https://github.com/Kron4ek/Wine-Builds
                                                                            $WINE_URL
Box64 (box64/)                                 MIT                          https://github.com/ptitSeb/box64/tree/$box64_commit
DXVK $dxvk_ver, $dxvk_old (dxgi, d3d11, d3d10core)  zlib                    https://github.com/doitsujin/dxvk/tree/v$dxvk_ver
                                                                            https://github.com/doitsujin/dxvk/tree/v$dxvk_old
                                                                            $dxvk_old is a modified build: tools/patches/dxvk-$dxvk_old.patch
Vortek client (vortek/)                        LGPL-2.1                     https://github.com/Carplugnb/Pulse-DAW (third_party/winlator/vortek-client),
                                                                            from https://github.com/brunodev85/winlator
Vulkan loader $vkver (aarch64-libs)            Apache-2.0                   https://github.com/KhronosGroup/Vulkan-Loader/tree/$vkver
glibc, gcc libraries for arm64 (aarch64-libs)  LGPL-2.1-or-later,           https://github.com/termux-pacman/glibc-packages
                                               GPL-3.0 with GCC exception
Pulse EGL bridge (aarch64-libs/libEGL.so.1)    GPL-3.0-or-later             https://github.com/Carplugnb/Pulse-DAW (bridge/gl)
Mesa (gl/)                                     MIT                          https://www.mesa3d.org, https://github.com/termux-pacman/glibc-packages
LLVM (gl/)                                     Apache-2.0 with LLVM exception  https://llvm.org, https://github.com/termux-pacman/glibc-packages
libglvnd, libdrm, X.Org and other small        MIT, BSD, zlib, 0BSD,        https://github.com/termux-pacman/glibc-packages
libraries next to them (gl/)                   LGPL-3.0-or-later (libelf)
Liberation Sans/Serif/Mono (wine/share/wine/fonts)  OFL-1.1                 https://github.com/liberationfonts/liberation-fonts
DejaVu Sans                                    Bitstream Vera               https://github.com/dejavu-fonts/dejavu-fonts
Selawik                                        OFL-1.1                      https://github.com/microsoft/Selawik

arm64 packages:
TXT
    (cd "$work/gpkg" && ls ./*.pkg.tar.* 2>/dev/null | sed 's|^\./|  |') || true
    echo
    echo "x86_64 libraries (x86_64-libs), Ubuntu packages; source: https://launchpad.net/ubuntu/+source/<source package>/<version>"
    for d in "$work"/debs/*.deb; do
        dpkg-deb -W --showformat='  ${Package} ${Version} (source: ${source:Package})\n' "$d"
    done
} > "$pack/NOTICE.txt"
cat "$pack/NOTICE.txt"

rm -f "$out"
(cd "$work" && zip -qry -9 "$OLDPWD/$out" pocketdaw-wine-runtime)
ls -la "$out"
rm -rf "$work"
