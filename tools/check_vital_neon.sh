#!/usr/bin/env bash
# VitaRM(Vital 소스)의 NEON 경로가 SSE 경로와 같은 값을 내는지 확인한다.
# 필요: g++, aarch64-linux-gnu-g++, qemu-aarch64 (Ubuntu: g++-aarch64-linux-gnu qemu-user)
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
v="$root/third_party/vital/source"
t="$root/third_party/vital/pocketdaw/tests"
out="$(mktemp -d)"
inc=(-I"$t" -I"$v/synthesis/framework" -I"$v/common" -I"$v/synthesis/utilities" -I"$v/synthesis/lookups")
g++ -std=c++17 -O2 -msse2 "${inc[@]}" "$t/neon_semantics.cpp" -o "$out/x86"
aarch64-linux-gnu-g++ -std=c++17 -O2 -ffp-contract=off -static "${inc[@]}" "$t/neon_semantics.cpp" -o "$out/arm64"
a="$("$out/x86")"
b="$(qemu-aarch64 "$out/arm64")"
echo "x86   : $a"
echo "arm64 : $b"
rm -rf "$out"
if [ "$a" != "$b" ]; then
  echo "VitaRM NEON 경로가 SSE와 다른 값을 내요 (toInt · min · max · sum · sqrt 순서)" >&2
  exit 1
fi
echo "VitaRM NEON = SSE"
