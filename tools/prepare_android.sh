#!/usr/bin/env bash
# 안드로이드 Studio 프로젝트(Builds/Android)를 만든다.
#
#   tools/prepare_android.sh <Projucer 경로> [--edition open|closed] [--store direct|play]
#
# 1. src/·third_party/ 내용으로 PocketDAW.jucer를 다시 만들고 (판은 tools/gen_jucer.py 참고)
# 2. Projucer로 Builds/Android를 만든다.
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
projucer="${1:?Projucer 경로를 주세요}"
shift
store=direct
previous=
for a in "$@"; do
    [ "$previous" = --store ] && store="$a"
    previous="$a"
done

python3 "$here/tools/gen_jucer.py" "$@"
# JUCE에 안드로이드 전용 고침(Oboe ADPF 힌트)을 넣는다. 모듈 경로는 .jucer와 같다.
python3 "$here/tools/patch_juce_android.py" "$here/../tracktion_engine/modules/juce/modules"
if [ -n "${DISPLAY:-}" ] || ! command -v xvfb-run > /dev/null; then
    "$projucer" --resave "$here/PocketDAW.jucer"
else
    xvfb-run -a "$projucer" --resave "$here/PocketDAW.jucer"
fi

# Projucer는 compileSdk를 targetSdk(28)와 같게 만드는데, JUCE의 매니페스트·자바 코드는 더 새 SDK가 있어야 컴파일된다.
# (targetSdk는 28로 둔다: Wine 브리지 때문. tools/gen_jucer.py 참고)
sdk=35
[ "$store" = play ] && sdk=36 # 플레이판은 targetSdk 가 36 이다 (구글 플레이가 새 앱에 요구하는 값)
sed -i "s/compileSdk([0-9]*)/compileSdk($sdk)/" "$here/Builds/Android/app/build.gradle"
# 앱의 이름표: 판마다 다르다 (src/Edition.h). 자바 꾸러미 이름(namespace)은 그대로 둔다
app_id="$(grep -o 'android:scheme=&quot;[^&]*' "$here/PocketDAW.jucer" | tail -1 | sed 's/.*&quot;//')"
sed -i "s/applicationId(\"[^\"]*\")/applicationId(\"$app_id\")/" "$here/Builds/Android/app/build.gradle"
grep -n "applicationId\|compileSdk\|targetSdkVersion" "$here/Builds/Android/app/build.gradle"

# 그레이들의 기본 메모리(512 MB)로는 300 MB 넘는 꾸러미(.aab)에 서명하지 못한다
gradle_props="$here/Builds/Android/gradle.properties"
grep -q "org.gradle.jvmargs" "$gradle_props" || printf 'org.gradle.jvmargs=-Xmx6g -XX:MaxMetaspaceSize=1g\n' >> "$gradle_props"

# 악기 소리 묶음(.psnd)은 압축하지 않고 넣는다: APK 안에서 그대로 비춰 읽는다 (src/engine/AppAssets.cpp 의 map)
if ! grep -q noCompress "$here/Builds/Android/app/build.gradle"; then
    sed -i '0,/^android {/s//android {\n    androidResources { noCompress "psnd" }/' "$here/Builds/Android/app/build.gradle"
fi
grep -n "noCompress" "$here/Builds/Android/app/build.gradle"

# 구글 플레이판: 소리 · Stem Separator 모델은 앱과 함께 깔리는 에셋 팩에 담는다 (본체에 넣으면 크기 한도를 넘는다).
# 앱에서는 똑같이 에셋으로 보인다 (AssetManager). CI 가 만든 것을 옮겨 담는다.
if [ "$store" = play ]; then
    pack="$here/Builds/Android/sounds"
    rm -rf "$pack"
    mkdir -p "$pack/src/main/assets"
    if [ -d "$here/Builds/android-assets" ]; then
        cp -al "$here/Builds/android-assets/." "$pack/src/main/assets/" 2> /dev/null || cp -r "$here/Builds/android-assets/." "$pack/src/main/assets/"
    fi
    cat > "$pack/build.gradle" <<'GRADLE'
apply plugin: 'com.android.asset-pack'

assetPack {
    packName = "sounds"
    dynamicDelivery { deliveryType = "install-time" }
}
GRADLE
    grep -q "':sounds'" "$here/Builds/Android/settings.gradle" || printf "\ninclude ':sounds'\n" >> "$here/Builds/Android/settings.gradle"
    grep -q "assetPacks" "$here/Builds/Android/app/build.gradle" || sed -i '0,/^android {/s//android {\n    assetPacks = [":sounds"]/' "$here/Builds/Android/app/build.gradle"
    grep -n "assetPacks" "$here/Builds/Android/app/build.gradle"
fi

# Wine 플러그인 화면용 Winlator X 서버·Vortek 네이티브 라이브러리 (third_party/winlator, LGPL-2.1).
# Projucer는 네이티브 하위 프로젝트를 모르니 만들어진 CMakeLists.txt 끝에 붙인다. gradle은 만든 .so를 모두 담는다.
# (Windows 플러그인을 이 앱에서 돌리지 않는 판에는 자바 쪽도 없으므로 붙이지 않는다)
cmake_app="$here/Builds/Android/app/CMakeLists.txt"

# 한꺼번에 컴파일할 파일 수: ninja 는 코어 수 + 2 개를 함께 돌리는데, 큰 파일은 하나에 3 GB 까지 쓴다.
# 메모리가 모자라면 CI 의 기계가 통째로 꺼졌다("The runner has received a shutdown signal"). 메모리 3.5 GB 에 하나, 코어 수까지만 돌린다.
if ! grep -q "JOB_POOLS" "$cmake_app"; then
    memory_kb="$(awk '/^MemTotal/ { print $2 }' /proc/meminfo 2> /dev/null || echo 16000000)"
    jobs=$((memory_kb / 3500000))
    cores="$(nproc 2> /dev/null || echo 4)"
    [ "$jobs" -gt "$cores" ] && jobs="$cores"
    [ "$jobs" -lt 1 ] && jobs=1
    sed -i "s/^project(juce_jni_project)/project(juce_jni_project)\nset_property(GLOBAL PROPERTY JOB_POOLS pulse_compile=$jobs)\nset(CMAKE_JOB_POOL_COMPILE pulse_compile)/" "$cmake_app"
    grep -n "JOB_POOL" "$cmake_app"
fi
if grep -q "third_party/winlator/java" "$here/PocketDAW.jucer" && ! grep -q "third_party/winlator/native" "$cmake_app"; then
    printf '\n# Pulse: Wine 플러그인 화면 (X 서버·Vortek)\nadd_subdirectory("%s" winlator-native)\n' \
        "$here/third_party/winlator/native" >> "$cmake_app"
fi

# 앱 라이브러리에서 밖에 보일 것은 둘이다: 자바가 찾는 JNI_OnLoad (나머지는 JNI_OnLoad 가 직접 등록한다) 와, JUCE 가 제 라이브러리에서
# 이름으로 찾아 앱을 만드는 juce_CreateApplication (juce_Messaging_android.cpp). 뒤의 것을 빠뜨리면 앱 전체가 쓰이지 않는 코드로 보여 빠진다.
# 그대로 두면 C++ 기호 8만 개가 모두 밖에 보여서, 앱을 켤 때마다 시스템이 14만 8천 곳을 이름으로 찾아 잇는다 (S24 에서 0.23초).
# 안으로 감추면 그 일이 사라지고, 우리끼리 부르는 함수도 표(PLT)를 거치지 않는다. 라이브러리도 12 MB 쯤 작아진다.
if ! grep -q "exports.map" "$cmake_app"; then
    cat > "$here/Builds/Android/app/exports.map" <<'MAP'
{
    global:
        JNI_On*;
        Java_*;
        juce_CreateApplication;
    local:
        *;
};
MAP
    cat >> "$cmake_app" <<'CMAKE'

# Pulse: 밖에 보이는 기호를 줄이고 서로는 바로 부르게 (tools/prepare_android.sh)
target_link_options(${BINARY_NAME} PRIVATE
    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map"
    "-Wl,-Bsymbolic" "-Wl,--gc-sections" "-Wl,--icf=safe" "-Wl,--pack-dyn-relocs=android")
set_target_properties(${BINARY_NAME} PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
CMAKE
fi
grep -n "BINARY_NAME" "$cmake_app" | head -3

echo "Builds/Android 준비 완료"
