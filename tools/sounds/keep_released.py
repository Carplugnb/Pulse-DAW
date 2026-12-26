#!/usr/bin/env python3
"""올라가 있는 판과 소리가 같은 묶음은 그 판의 파일을 그대로 쓴다.

  tools/sounds/keep_released.py <올라가 있는 APK> <sound-packs 폴더>

묶음 속의 소리는 Ogg Vorbis 이고, 만들 때마다 흐름 번호(와 그에 따른 검사합)가 제비뽑기로 달라진다. 소리는 같은데 파일이 달라서, 업데이트를 받는
사람이 200 MB 를 다시 받게 된다 (src/net/ApkDelta 는 똑같은 파일만 건너뛴다). 그 자리만 다르고 나머지가 같으면 앞 판의 것으로 바꿔 둔다.
"""
import os
import re
import sys
import zipfile

PAGE = 27  # Ogg 쪽머리: 14..17 흐름 번호, 22..25 검사합


def without_numbers(data):
    """흐름 번호와 검사합을 0 으로 채운 것"""
    out = bytearray(data)
    for m in re.finditer(b"OggS\x00", data):
        at = m.start()
        if at + PAGE <= len(out):
            out[at + 14:at + 18] = bytes(4)
            out[at + 22:at + 26] = bytes(4)
    return out


def main():
    apk, folder = sys.argv[1:3]
    kept = same = other = 0
    with zipfile.ZipFile(apk) as z:
        released = {os.path.basename(n): n for n in z.namelist() if n.startswith("assets/sounds/packs/") and n.endswith(".psnd")}
        for name in sorted(f for f in os.listdir(folder) if f.endswith(".psnd")):
            path = os.path.join(folder, name)
            mine = open(path, "rb").read()
            if name not in released or z.getinfo(released[name]).file_size != len(mine):
                other += 1
                continue
            theirs = z.read(released[name])
            if theirs == mine:
                same += 1
            elif without_numbers(theirs) == without_numbers(mine):
                with open(path, "wb") as f:
                    f.write(theirs)
                kept += 1
            else:
                other += 1
    print(f"악기 묶음: 올라가 있는 판과 이미 같은 것 {same}개, 그 판의 파일로 바꾼 것 {kept}개, 소리가 다른 것 {other}개")


if __name__ == "__main__":
    main()
