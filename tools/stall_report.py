#!/usr/bin/env python3
"""기기 시험이 남긴 멈춤 기록(stalls-*.txt, src/engine/StallTrace.h)에 함수 이름을 붙여 보여 준다.

  tools/stall_report.py <stalls-1.txt> <symbols.txt.gz | libjuce_jni.so | 데스크톱 실행 파일> [--top 25] [--min 120]

symbols 는 안드로이드 빌드가 APK 와 함께 올리는 기호 목록(PocketDAW-symbols)이다. 멈춤마다 그동안 있던 함수를
안쪽 함수까지 더한 비율(전체)과 맨 안쪽만 센 비율(자기)로 보여 준다.
"""
import argparse
import bisect
import collections
import gzip
import re
import subprocess

ap = argparse.ArgumentParser()
ap.add_argument("stalls")
ap.add_argument("symbols")
ap.add_argument("--top", type=int, default=25)
ap.add_argument("--min", type=float, default=120.0)
args = ap.parse_args()

if args.symbols.endswith((".txt", ".gz")):
    opener = gzip.open if args.symbols.endswith(".gz") else open
    with opener(args.symbols, "rt", encoding="utf-8", errors="replace") as f:
        lines = f.read().split("\n")
else:
    lines = subprocess.run(["nm", "-C", "--defined-only", args.symbols], capture_output=True, text=True, check=True).stdout.split("\n")

table = []
for line in lines:
    m = re.match(r"([0-9a-f]+) [tTwWuV] (.*)", line)
    if m:
        table.append((int(m.group(1), 16), m.group(2)))
table.sort()
starts = [a for a, _ in table]


def short(name):
    """인자와 템플릿 속은 뺀다: 사람이 읽을 만큼만"""
    out, depth = [], 0
    for c in name:
        if c in "<(":
            depth += 1
        elif c in ">)":
            depth -= 1
        elif depth == 0:
            out.append(c)
    return re.sub(r"\s+", " ", "".join(out)).strip()[:110]


def name(place):
    if "juce_jni" not in place and "PocketDAW" not in place:
        return place
    offset = int(place.rsplit("+", 1)[1].split("(")[0], 16)
    i = bisect.bisect_right(starts, offset - 1) - 1 # 돌아갈 자리는 부른 다음 명령이다
    return short(table[i][1]) if i >= 0 else place


stalls, marks = [], []
for line in open(args.stalls, encoding="utf-8", errors="replace"):
    line = line.rstrip("\n")
    if line.startswith(("START", "MARK")):
        marks.append(line)
    elif line.startswith("STALL"):
        _, at, length = line.split()[:3]
        stalls.append((float(at), float(length[:-2]), [], []))
    elif line.startswith("S ") and stalls:
        stalls[-1][2].append(line.split()[2:])
    elif line.startswith("J ") and stalls:
        stalls[-1][3].append(line[2:])

print("\n".join(marks))
for at, length, shots, java in stalls:
    if length < args.min:
        continue
    whole, own = collections.Counter(), collections.Counter()
    for shot in shots:
        names = [name(p) for p in shot]
        if not names:
            continue
        own[names[0]] += 1
        whole.update(set(names))
    n = max(1, len(shots))
    print(f"\n==== {at:.0f} ms 에 {length:.0f} ms 동안 ({len(shots)}번)")
    for f, c in whole.most_common(args.top):
        print(f"  {c * 100 / n:5.1f}%  자기 {own[f] * 100 / n:5.1f}%  {f}")
    for j, c in collections.Counter(java).most_common(4):
        print(f"  자바 {c}/{len(java)}: {j[:300]}")
