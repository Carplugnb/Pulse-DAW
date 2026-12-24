#!/usr/bin/env bash
# 브라우저 → 앱 돌아오기 시험 앱(tests/android-return)을 만든다. Gradle · AndroidX 없이 SDK 도구만 쓴다.
#   사용: tools/build_return_test.sh <나올 APK>      (ANDROID_HOME 이 있어야 한다)
set -euo pipefail
out=$(realpath -m "${1:?나올 APK 경로}")
here=$(cd "$(dirname "$0")/../tests/android-return" && pwd)
sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:?ANDROID_HOME 이 없어요}}"
tools=$(find "$sdk/build-tools" -mindepth 1 -maxdepth 1 -type d | grep -E '/[0-9.]+$' | sort -V | tail -1)
jar=$(find "$sdk/platforms" -mindepth 1 -maxdepth 1 -type d | grep -E 'android-[0-9]+$' | sort -V | tail -1)/android.jar
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
mkdir classes
javac -encoding UTF-8 -source 11 -target 11 -Xlint:-options -classpath "$jar" -d classes "$here/ReturnTest.java"
"$tools/d8" --lib "$jar" --min-api 26 --output . $(find classes -name '*.class')
"$tools/aapt2" link -o base.apk -I "$jar" --manifest "$here/AndroidManifest.xml"
zip -q -j base.apk classes.dex
"$tools/zipalign" -f 4 base.apk aligned.apk
keytool -genkeypair -keystore test.jks -storepass android -keypass android -alias test -keyalg RSA -validity 3650 -dname "CN=Pulse return test" 2> /dev/null
"$tools/apksigner" sign --ks test.jks --ks-pass pass:android --out "$out" aligned.apk
echo "$out ($(stat -c %s "$out") bytes, $(basename "$tools"), $(basename "$(dirname "$jar")"))"
