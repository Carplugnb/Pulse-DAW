#!/usr/bin/env python3
"""조각 업데이트 파일을 만든다 (앱 쪽은 src/net/ApkDelta).

    python3 tools/apk_delta.py <새 APK> <앞 판 APK 또는 -> <만들 파일>

새 APK 에서 앞 판에도 똑같이 들어 있는 큰 파일(악기 소리 · 모델)을 빼고 나머지를 gzip 으로 묶는다.
latest.json 에 넣을 내용(sha256 · delta 의 size · parts)을 표준 출력에 JSON 으로 적는다."""
import gzip, hashlib, json, os, struct, sys, zipfile

SMALLEST = 32 * 1024  # 이보다 작은 파일은 그냥 다시 보낸다


def big(path):
    """(내용의 자리, 압축한 크기, crc) 목록"""
    out = []
    with zipfile.ZipFile(path) as z, open(path, "rb") as f:
        for i in z.infolist():
            if i.compress_size < SMALLEST:
                continue
            f.seek(i.header_offset)
            head = f.read(30)
            n, e = struct.unpack("<HH", head[26:30])
            out.append((i.header_offset + 30 + n + e, i.compress_size, i.CRC))
    return sorted(out)


def digest(path, at, size):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        f.seek(at)
        while size > 0:
            b = f.read(min(size, 1 << 20))
            h.update(b); size -= len(b)
    return h.digest()


def main():
    new, old, out = sys.argv[1:4]
    whole = hashlib.sha256()
    with open(new, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            whole.update(b)
    result = dict(sha256=whole.hexdigest())
    if old != "-" and os.path.exists(old):
        before = {(crc, size): at for at, size, crc in big(old)}
        parts = [(at, size, crc) for at, size, crc in big(new)
                 if (crc, size) in before and digest(new, at, size) == digest(old, before[(crc, size)], size)]
        if parts:
            with open(new, "rb") as f, open(out, "wb") as raw, gzip.GzipFile("", "wb", 9, raw, 0) as g:
                at = 0
                for start, size, _ in parts + [(os.path.getsize(new), 0, 0)]:
                    f.seek(at)
                    left = start - at
                    while left > 0:
                        b = f.read(min(left, 1 << 20))
                        g.write(b); left -= len(b)
                    at = start + size
            result["delta"] = dict(size=os.path.getsize(out), parts=[list(p) for p in parts])
    print(json.dumps(result, separators=(",", ":")))
    print(f"APK {os.path.getsize(new) / 1e6:.1f} MB · 바뀐 부분만 "
          + (f"{result['delta']['size'] / 1e6:.1f} MB (그대로인 파일 {len(result['delta']['parts'])}개)" if "delta" in result else "없음 (앞 판과 같은 큰 파일이 없다)"), file=sys.stderr)


if __name__ == "__main__":
    main()
