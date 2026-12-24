#!/usr/bin/env python3
"""소리마다 같은 크기로 들리게 한다: 갈래에 맞는 짧은 악보를 치게 하고 잰 크기(LUFS)와 봉우리로 levels.json 을 고친다.

    python3 tools/sounds/levels.py --render <render 프로그램> --packs <묶음 폴더> [소리 id …]
그다음 patches.py 를 다시 돌리면 목록에 들어간다."""
import argparse, json, os, subprocess, sys, tempfile
import numpy as np
import soundfile as sf
from scipy import signal

HERE = os.path.dirname(os.path.abspath(__file__))
PATCHES = os.path.join(HERE, "..", "..", "resources", "sounds", "patches.json")
FILE = os.path.join(HERE, "levels.json")

# 갈래마다 목표 크기 (LUFS). 드럼(-16 안팎)과 함께 섞었을 때 바로 어울리는 정도
GOAL = dict(piano=-20, epiano=-20, organ=-21, bass=-18, guitar=-20, strings=-21, brass=-20, wind=-20, mallet=-21, world=-20,
            lead=-19, pad=-22, pluck=-20, synbass=-18)
CEILING = -3.0  # 세게 친 화음의 봉우리 (dBFS). 이 위는 앱이 둥글게 누른다
DOWN = 18.0
STRIKE = 1.5    # 치고 나면 사라지는 소리는 봉우리가 높다: 그만큼 더 허락한다 (안 그러면 혼자 작게 들린다)


def phrase(p):
    """갈래에 맞는 악보: (사건들, 길이)"""
    lo, hi = p["keys"]
    c = p["category"]
    mid = min(max(60, lo + 12), hi - 7)
    out, t = [], 0.1
    def note(at, n, v, d):
        out.append((at, "on", n, v)); out.append((at + d, "off", n, 0))
    if c in ("bass", "synbass"):
        root = max(lo, 28)
        for i in range(16):
            note(t + i * 0.25, root + [0, 0, 12, 0, 7, 0, 10, 12, 5, 5, 17, 5, 3, 3, 10, 12][i], 92 + (i % 4 == 0) * 16, 0.21)
        return out, t + 4.6
    if c in ("pad", "strings") or "sus" in p.get("tags", ""):
        for i, ch in enumerate(([0, 7, 12, 16], [-3, 4, 9, 12])):
            for k in ch:
                note(t + i * 2.4, min(hi, max(lo, mid - 5 + k)), 86, 2.3)
        return out, t + 6.0
    if c in ("lead", "wind", "brass", "world") or p["values"].get("play.mono") or p["values"].get("synth.mono"):
        for i in range(8):
            note(t + i * 0.5, min(hi, max(lo, mid + 5 + [0, 2, 4, 7, 9, 7, 4, 2][i])), 92, 0.46)
        return out, t + 5.0
    for i, ch in enumerate(([-12, 0, 4, 7, 12], [-17, -3, 0, 4, 9], [-19, -5, 0, 5, 9], [-17, -5, -1, 2, 7])):
        for j, k in enumerate(ch):
            note(t + i * 1.0 + j * 0.004, min(hi, max(lo, mid + k)), 88 - 6 * (j == 0), 0.9)
            if j:
                note(t + i * 1.0 + 0.5 + j * 0.004, min(hi, max(lo, mid + k)), 74, 0.42)
    return out, t + 5.0


def loudness(x, sr=48000):
    """통합 라우드니스 (BS.1770, 게이트 포함)"""
    b1, a1 = [1.53512485958697, -2.69169618940638, 1.19839281085285], [1.0, -1.69065929318241, 0.73248077421585]
    b2, a2 = [1.0, -2.0, 1.0], [1.0, -1.99004745483398, 0.99007225036621]
    y = signal.lfilter(b2, a2, signal.lfilter(b1, a1, x, axis=0), axis=0)
    w, h = int(0.4 * sr), int(0.1 * sr)
    if len(y) < w:
        return -99.0
    p = np.array([(y[i: i + w] ** 2).mean(axis=0).sum() for i in range(0, len(y) - w + 1, h)])
    l = -0.691 + 10 * np.log10(p + 1e-12)
    g = p[l > -70]
    if not len(g):
        return -99.0
    g = p[(l > -70) & (l > -0.691 + 10 * np.log10(g.mean()) - 10)]
    return float(-0.691 + 10 * np.log10(g.mean()))


def render(tool, packs, id, events, seconds, knobs=(), trim=0):
    text = "\n".join(f"{t} {k} {a} {b}" for t, k, a, b in events) + f"\n{seconds} end\n"
    with tempfile.NamedTemporaryFile(suffix=".wav") as f:
        r = subprocess.run([tool, PATCHES, packs, id, f.name, *knobs], input=text, capture_output=True, text=True, env={**os.environ, "TRIM": str(trim)})
        if r.returncode:
            raise SystemExit(f"{id}: {r.stderr}")
        return sf.read(f.name, always_2d=True)[0], r.stdout.strip(), r.stderr.strip()


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--render", required=True)
    a.add_argument("--packs", required=True)
    a.add_argument("names", nargs="*")
    o = a.parse_args()
    levels = json.load(open(FILE)) if os.path.exists(FILE) else {}
    for p in json.load(open(PATCHES))["patches"]:
        if (o.names and p["id"] not in o.names) or (p.get("pack") and not os.path.exists(os.path.join(o.packs, p["pack"] + ".psnd"))):
            continue
        ev, n = phrase(p)
        # 천장에 눌린 소리로는 크기도 봉우리도 바로 잴 수 없다: 낮춰서 치게 하고 그만큼 더한다
        x, said, err = render(o.render, o.packs, p["id"], ev, n, trim=-DOWN)
        now = loudness(x) + DOWN
        loudest, _, _ = render(o.render, o.packs, p["id"], [(t, k, a, 124 if k == "on" else b) for t, k, a, b in ev], n, trim=-DOWN)
        top = 20 * np.log10(np.abs(loudest).max() + 1e-9) + DOWN
        sharp = p["category"] in ("pluck", "guitar", "mallet", "bass", "synbass", "piano") or p["id"] in ("dantranh", "harp", "strings-pizz")
        change = min(GOAL[p["category"]] - now, (STRIKE if sharp else CEILING) - top)
        levels[p["id"]] = round(levels.get(p["id"], 0.0) + change, 1)
        print(f"{p['id']:14s} {now:6.1f} LUFS  센 화음 봉우리 {top:6.1f} dB  → {change:+5.1f} dB   {said.split(chr(9), 1)[1]} {err}", flush=True)
    json.dump(levels, open(FILE, "w"), indent=1, sort_keys=True)


if __name__ == "__main__":
    main()
