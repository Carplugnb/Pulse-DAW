#!/usr/bin/env python3
"""구글 플레이에 올릴 꾸러미(.aab)가 규칙에 맞는지 본다.

  check_bundle.py <app.aab> --bundletool <bundletool.jar> --work <빈 폴더> [--keystore ~/.android/debug.keystore]

bundletool 로 실제 기기에 깔릴 APK 들을 만들어 본다:
- 본체를 내려받는 크기, 에셋 팩의 크기
- 소리 묶음(.psnd)이 압축되지 않고 들어갔는지 (앱은 꺼내지 않고 그 자리에서 비춰 읽는다: src/engine/AppAssets.cpp)
- 네이티브 라이브러리가 16 KB 쪽에 맞는지 (안드로이드 15 부터 새 기기)
- 매니페스트: targetSdk, 플레이가 막는 권한(다른 앱 깔기 · 모든 파일 · 배터리 예외)이 없는지, 스스로 업데이트하는 부분이 없는지"""
import argparse, io, os, re, struct, subprocess, sys, zipfile

MB = 1024 * 1024
BASE_LIMIT = 200 * MB          # 본체 (압축해서 내려받는 크기)
PACK_LIMIT = 1024 * MB         # 함께 깔리는 에셋 팩 모두
WANT_SDK = 36
FORBIDDEN = ["REQUEST_INSTALL_PACKAGES", "MANAGE_EXTERNAL_STORAGE", "REQUEST_IGNORE_BATTERY_OPTIMIZATIONS", "QUERY_ALL_PACKAGES", "PocketUpdate"]


def run(*cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{' '.join(map(str, cmd[:4]))} … 실패:\n{r.stdout[-2000:]}{r.stderr[-3000:]}")
    return r.stdout


def load_alignment(data):
    """ELF 의 LOAD 조각들이 맞춘 크기 중 가장 작은 것"""
    assert data[:4] == b"\x7fELF" and data[4] == 2, "64비트 ELF 가 아니다"
    phoff, = struct.unpack_from("<Q", data, 32)
    size, count = struct.unpack_from("<HH", data, 54)
    return min(struct.unpack_from("<Q", data, phoff + i * size + 48)[0] for i in range(count) if struct.unpack_from("<I", data, phoff + i * size)[0] == 1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("aab")
    ap.add_argument("--bundletool", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--keystore", default=os.path.expanduser("~/.android/debug.keystore"))
    a = ap.parse_args()
    tool = ["java", "-jar", a.bundletool]
    bad = []

    manifest = run(*tool, "dump", "manifest", "--bundle", a.aab)
    sdk = re.search(r'targetSdkVersion="(\d+)"', manifest)
    print("targetSdk", sdk and sdk.group(1), "· 패키지", re.search(r'package="([^"]+)"', manifest).group(1))
    if not sdk or int(sdk.group(1)) < WANT_SDK:
        bad.append(f"targetSdk 가 {WANT_SDK} 보다 낮다")
    bad += [f"매니페스트에 {word} 가 있다" for word in FORBIDDEN if word in manifest]
    print("권한:", ", ".join(sorted(set(re.findall(r'android\.permission\.(\w+)', manifest)))))

    apks = os.path.join(a.work, "app.apks")
    run(*tool, "build-apks", "--bundle", a.aab, "--output", apks, "--overwrite", "--ks", a.keystore, "--ks-pass", "pass:android", "--ks-key-alias", "androiddebugkey", "--key-pass", "pass:android")
    base = packs = 0
    sounds = 0
    with zipfile.ZipFile(apks) as z:
        for info in z.infolist():
            if not info.filename.endswith(".apk") or not info.filename.startswith(("splits/", "asset-slices/")):
                continue
            data = z.read(info)
            inner = zipfile.ZipFile(io.BytesIO(data))
            squeezed = sum(min(i.compress_size, i.file_size) for i in inner.infolist())
            is_pack = info.filename.startswith("asset-slices/")
            print(f"  {info.filename}: {len(data) / MB:.1f} MB")
            packs += len(data) if is_pack else 0
            base += 0 if is_pack else squeezed
            for i in inner.infolist():
                if i.filename.endswith(".psnd"):
                    sounds += 1
                    if i.compress_type != zipfile.ZIP_STORED:
                        bad.append(f"{i.filename} 이 압축돼 있다 ({info.filename})")
                if i.filename.endswith(".so"):
                    so = inner.read(i)
                    align = load_alignment(so)
                    print(f"    {i.filename}: {len(so) / MB:.1f} MB, 조각 맞춤 {align}, {'그대로' if i.compress_type == zipfile.ZIP_STORED else '압축'}")
                    if align < 16384:
                        bad.append(f"{i.filename} 의 LOAD 조각이 {align} 에 맞춰져 있다 (16384 여야 한다)")
    print(f"본체 {base / MB:.0f} MB (한도 {BASE_LIMIT // MB}), 에셋 팩 {packs / MB:.0f} MB (한도 {PACK_LIMIT // MB}), 소리 묶음 {sounds}개")
    if base > BASE_LIMIT:
        bad.append("본체가 너무 크다")
    if packs > PACK_LIMIT:
        bad.append("에셋 팩이 너무 크다")
    if sounds < 20:
        bad.append(f"소리 묶음이 {sounds}개뿐이다")
    if bad:
        print("\n".join("ERROR: " + b for b in bad))
        return 1
    print("구글 플레이 꾸러미 확인: 괜찮다")
    return 0


if __name__ == "__main__":
    sys.exit(main())
