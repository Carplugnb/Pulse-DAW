#!/usr/bin/env python3
"""순정 악기 소리 묶음(.psnd)을 만든다.

    python3 tools/sounds/build_instruments.py --src <받은 저장소들이 있는 폴더> --out <묶음을 둘 폴더> [--clone] [--jobs 4] [이름 …]

이미 만든 묶음은 만드는 법(이 파일의 그 함수와 함께 쓰는 부분)이 그대로면 건너뛴다 (<이름>.stamp).

저장소는 통째로 받지 않는다: `git clone --filter=blob:none --no-checkout --depth 1 https://github.com/<주소>` 로 목록만 받아 두면
필요한 표본만 꺼낸다 (`--clone` 을 주면 없는 저장소를 알아서 받는다). 출처와 라이선스는 docs/SOUNDS.md."""
import argparse, hashlib, inspect, os, re, subprocess, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from scipy import signal
import sfzread
from dsp import RATE, biquad, db, eq, fade_out, lin, onset
from melodic import Pack, Take, begin, centroid, end, envelope, lay, load, loop, loud, pitch, ring_on, say, start, wav_loop

SRC = OUT = None
CLONE = False
WHERE = {  # 폴더 이름 → GitHub 주소
    "SalamanderGrandPiano": "sfzinstruments/SalamanderGrandPiano",
    "Discord-SFZ-GM-Bank": "sfzinstruments/Discord-SFZ-GM-Bank",
    "GregSullivan.E-Pianos": "sfzinstruments/GregSullivan.E-Pianos",
    "VCSL": "sgossner/VCSL",
    "VSCO-2-CE": "sgossner/VSCO-2-CE",
    "karoryfer.fashionbass": "sfzinstruments/karoryfer.fashionbass",
    "karoryfer.growlybass": "sfzinstruments/karoryfer.growlybass",
    "karoryfer.swagbass": "sfzinstruments/karoryfer.swagbass",
    "karoryfer.meatbass": "sfzinstruments/karoryfer.meatbass",
    "karoryfer.emilyguitar": "sfzinstruments/karoryfer.emilyguitar",
    "karoryfer.black-and-green-guitars": "sfzinstruments/karoryfer.black-and-green-guitars",
    "karoryfer-bigcat.cello": "sfzinstruments/karoryfer-bigcat.cello",
    "MTG.SoloSax": "sfzinstruments/MTG.SoloSax",
    "jlearman.SteelDrum": "sfzinstruments/jlearman.SteelDrum",
    "aliexpress-erhu": "sfzinstruments/aliexpress-erhu",
    "freepats/spanish-classical-guitar": "freepats/spanish-classical-guitar",
    "freepats/electric-guitar-FSBS-direct": "freepats/electric-guitar-FSBS-direct",
    "freepats/ukulele1": "freepats/ukulele1",
    "freepats/button-accordion-HN": "freepats/button-accordion-HN",
}
_repos = {}


def repo(name):
    if name not in _repos:
        path = os.path.join(SRC, name)
        if not os.path.isdir(path) and CLONE:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            subprocess.run(["git", "clone", "-q", "--filter=blob:none", "--no-checkout", "--depth", "1",
                            f"https://github.com/{WHERE[name]}.git", path], check=True)
        _repos[name] = sfzread.Repo(path)
    return _repos[name]


# ---------------------------------------------------------------- 녹음 고르기
def real(x):
    """파형이 되풀이되는 주기로 잰 음높이 (옥타브 표기가 저장소마다 달라서 쓴다)"""
    m = x.mean(axis=1)
    a = m[int(0.12 * RATE): int(0.8 * RATE)]
    if len(a) < 4096:
        a = m
    a = a - a.mean()
    n = 1 << 17
    ac = np.fft.irfft(np.abs(np.fft.rfft(a, 2 * n)) ** 2)[:n]
    ac = ac / (ac[0] + 1e-20)
    first = int(np.argmax(ac < 0.2))  # 처음 언덕(자기 자신)을 내려온 뒤부터
    d = ac[: int(RATE / 24)].copy()
    d[:max(first, int(RATE / 4500))] = -1
    top = d.max()
    for k in range(1, len(d) - 1):
        if d[k] > 0.88 * top and d[k] >= d[k - 1] and d[k] >= d[k + 1]:
            return 69 + 12 * np.log2(RATE / k / 440)
    return 69 + 12 * np.log2(RATE / int(np.argmax(d)) / 440)


def find(name, pattern, vels=None, keep=None):
    """파일 이름에서 음 · 세기 · 번갈아 치기를 읽는다: 이름 붙은 묶음 n(음), v(세기), r(번호). (경로, 음, 층, 번호) 목록"""
    r = repo(name)
    out = []
    for f in sorted(r.files):
        m = re.search(pattern, f)
        if not m:
            continue
        g = m.groupdict()
        v = g.get("v")
        if vels is not None:
            if v not in vels:
                continue
            layer = vels.index(v)
        else:
            layer = 0
        rr = g.get("r")
        out.append((f, sfzread.note(g["n"].replace("♯", "#")), layer, rr))
    # 번갈아 치기 번호는 음마다 0부터 다시 매긴다
    seen, res = {}, []
    for f, n, layer, rr in out:
        k = (n, layer)
        seen[k] = seen.get(k, -1) + 1
        if keep is None or seen[k] < keep:
            res.append((f, n, layer, seen[k]))
    if not res:
        raise SystemExit(f"{name}: {pattern} 에 맞는 파일이 없다")
    r.fetch([f for f, *_ in res])
    return [(os.path.join(r.path, f), n, layer, rr) for f, n, layer, rr in res]


def octave(found):
    """이름에 적힌 옥타브와 실제 음높이의 차이 (12의 배수). 악기마다 표기가 달라 몇 개를 재서 정한다"""
    some = found[:: max(1, len(found) // 11)]
    d = [real(load(p)) - n for p, n, *_ in some]
    off = int(round(np.median(d) / 12.0)) * 12
    if off:
        say(f"  음 이름을 {off:+d} 옮긴다")
    return off


def move(found, off):
    return [(p, n + off, l, r) for p, n, l, r in found]


def shift(found):
    return move(found, octave(found))


def ringing(found, floor=-60, longest=8.0, before=0.0015, work=None, share=0.02, fade=0.25, mono=False, keep=None, turn=1.2):
    """치고 나면 저절로 사라지는 악기. keep 초를 주면 그 뒤는 고리로 이어 간다 (녹음이 짧거나 묶음을 줄이고 싶을 때)"""
    out, rough = [], 0
    for p, n, layer, rr in found:
        x = start(load(p, mono), share, before)
        x = work(x, n, layer) if work else x
        cents = pitch(x, n)
        most = longest(n) if callable(longest) else longest
        k = keep(n) if callable(keep) else keep
        if k and k + turn < most:
            y, lp, d = ring_on(x, k, turn)
            if lp:
                out.append(Take(y, n, layer, rr, lp, cents, d))
                continue
            rough += 1
        out.append(Take(end(x, floor, most, fade), n, layer, rr, None, cents))
    if rough:
        say(f"  고리 없이 그대로 둔 것 {rough}/{len(found)}")
    return out


def given_loop(found, falls, mono=True):
    """녹음에 고리가 적혀 있는 악기 (고리 안은 크기가 일정하다). falls: 음 → 고리에 든 뒤 1초마다 몇 dB"""
    out = []
    for p, n, layer, rr in found:
        x, lp = load(p, mono), wav_loop(p)
        cut = begin(x)
        y = start(x)
        s, c = lp[0] - cut, min(lp[1] - cut, len(y))
        out.append(Take(y[:c], n, layer, rr, (s, c), pitch(y, n), falls(n)))
    return out


def held(found, first=0.6, shortest=0.9, longest=3.5, fade=0.14, before=0.002, work=None, share=0.03, most=9.0, mono=False):
    """계속 부는 · 켜는 악기: 고리를 굽는다"""
    out = []
    for p, n, layer, rr in found:
        x = start(load(p, mono), share, before)
        e = db(envelope(x))
        over = np.nonzero(e > np.median(e[: max(1, int(len(e) * 0.7))]) - 9)[0]  # 끝에서 소리가 꺼지기 전까지만
        x = x[: min(len(x), int(most * RATE), int(over[-1] * 0.05 * RATE))]
        if work:
            x = work(x, n, layer)
        cents = pitch(x, n, 0.25, 1.6)
        y, s, c, corr = loop(x, min(first, len(x) / RATE * 0.3), shortest, longest, fade)
        if c == 0:
            say(f"  고리를 못 찾음: {os.path.basename(p)}")
        elif corr < 0.55:
            say(f"  고리가 거칠다 ({corr:.2f}): {os.path.basename(p)}")
        out.append(Take(y, n, layer, rr, (s, c) if c else None, cents))
    return out


def every(found, step=3, first=None):
    """음을 step 반음 간격으로 솎는다"""
    notes = sorted({n for _, n, *_ in found})
    use, last = set(), -99
    for n in notes:
        if n - last >= step:
            use.add(n); last = n
    return [f for f in found if f[1] in use]


# ---------------------------------------------------------------- 건반
def grand():
    """콘서트 그랜드: Salamander Grand Piano V3 (야마하 C5, 세기 16층 가운데 8층)"""
    p = Pack("grand", "콘서트 그랜드", "CC BY 3.0", "Salamander Grand Piano V3 — Alexander Holm", "https://archive.org/details/SalamanderGrandPianoV3", 0.45)
    long = lambda n: float(np.interp(n, [21, 45, 60, 72, 84, 96, 108], [16, 15, 12, 9, 5.5, 3, 1.6]))
    takes = ringing(find("SalamanderGrandPiano", r"/(?P<n>[A-G]#?\d)v(?P<v>\d+)\.flac$", ["1", "3", "5", "7", "9", "11", "13", "15"]), -64, long)
    lay(p, p.group("sus"), takes, 21, 108, stretch=True, reach=4,
        cuts=[(0, 24), (25, 42), (43, 57), (58, 71), (72, 84), (85, 98), (99, 112), (113, 127)], vels=[16, 34, 50, 64, 78, 92, 106, 121])
    # 건반을 놓을 때 나는 소리 (댐퍼와 기계 소리)
    g = p.group("up", trigger="release")
    r = repo("SalamanderGrandPiano")
    rel = sorted((f for f in r.files if re.search(r"/rel\d+\.flac$", f)), key=lambda f: int(re.search(r"rel(\d+)", f).group(1)))
    rel = rel[1::4]
    r.fetch(rel)
    keys = [int(re.search(r"rel(\d+)", f).group(1)) + 20 for f in rel]
    for i, (f, k) in enumerate(zip(rel, keys)):
        x = end(start(load(os.path.join(r.path, f), True), 0.05), -40, 0.6, 0.4)
        index, up = p.sample(x, quality=0.3)
        lo = 21 if i == 0 else (keys[i - 1] + k) // 2 + 1
        hi = 108 if i == len(keys) - 1 else (k + keys[i + 1]) // 2
        p.zone(g, index, k, 0, lo, hi, 0, 127, 64, up)
    for name, group, trigger in (("pedalD", "pedal down", "pedaldown"), ("pedalU", "pedal up", "pedalup")):
        fs = sorted(f for f in r.files if re.search(rf"/{name}\d+\.flac$", f))
        if fs:
            r.fetch(fs)
            g = p.group(group, trigger=trigger)
            for i, f in enumerate(fs):
                index, up = p.sample(end(start(load(os.path.join(r.path, f)), 0.05), -40, 1.6, 0.5), quality=0.3)
                p.zone(g, index, 60, 0, 0, 127, 0, 127, 64, up, i, len(fs))
    return p


def rhodes():
    """타인 일렉 피아노: jRhodes GM 판 (1977 Mark I Stage 73). 이 판은 만든 이가 CC0 로 냈다"""
    p = Pack("rhodes", "일렉 피아노 73", "CC0 1.0", "jRhodes GM version — Jeff Learman", "https://github.com/sfzinstruments/Discord-SFZ-GM-Bank", 0.8)
    return gm(p, "005-Electric Piano 1", r"/A_\d+__(?P<n>[A-G]b?\d)_\d\.wav$", 21, 108)


def gm(p, folder, pattern, lowest, highest, slope=1.0):
    """Discord SFZ GM Bank 의 악기: 녹음마다 고리가 있고, 고리에 든 뒤 줄어드는 빠르기는 SFZ 에 적혀 있다"""
    name = "Discord-SFZ-GM-Bank"
    r = repo(name)
    rs = [x for x in sfzread.regions(r, f"Discord GM/Melodic/{folder}.sfz") if x.get("path")]
    fall = {x["pitch_keycenter"]: 78.0 / float(x["ampeg_decay"]) for x in rs}
    found = find(name, re.escape(folder) + pattern)
    lay(p, p.group("sus"), given_loop(found, lambda n: fall[n]), lowest, highest, reach=14, slope=slope)
    return p


def wurli():
    """리드 일렉 피아노: Wurlitzer EP200 (Greg Sullivan)"""
    p = Pack("wurli", "리드 일렉 피아노", "CC BY 3.0", "Greg Sullivan's E-Pianos (Wurlitzer EP200) — Greg Sullivan", "https://github.com/sfzinstruments/GregSullivan.E-Pianos", 0.5)
    return mapped(p, "GregSullivan.E-Pianos", "Wurlitzer EP200/Wurlitzer EP200.sfz", 7.0)


def cp80():
    p = Pack("cp80", "일렉 그랜드 80", "CC BY 3.0", "Greg Sullivan's E-Pianos (Yamaha CP80) — Greg Sullivan", "https://github.com/sfzinstruments/GregSullivan.E-Pianos", 0.45)
    return mapped(p, "GregSullivan.E-Pianos", "CP80/CP80.sfz", 9.0)


def pianet():
    p = Pack("pianet", "플럭 일렉 피아노", "CC BY 3.0", "Greg Sullivan's E-Pianos (Hohner Pianet T) — Greg Sullivan", "https://github.com/sfzinstruments/GregSullivan.E-Pianos", 0.5)
    return mapped(p, "GregSullivan.E-Pianos", "Pianet T/Pianet T.sfz", 5.0)


def mapped(p, name, sfz, longest, floor=-60, lowest=21, highest=108):
    """SFZ 에 적힌 대로 세기 층을 나눈다 (한 녹음이 층마다 하나씩인 악기)"""
    r = repo(name)
    rs = [x for x in sfzread.regions(r, sfz) if x.get("path") and x.get("trigger", "attack") == "attack"]
    bands = sorted({(x["lovel"], x["hivel"]) for x in rs})
    # 음마다 층 경계가 조금씩 다른 것은 가까운 층으로 모은다
    mids = sorted({(a + b) // 2 for a, b in bands})
    groups = []
    for m in mids:
        if groups and m - groups[-1][-1] < 12:
            groups[-1].append(m)
        else:
            groups.append([m])
    layer_of = lambda x: next(i for i, g in enumerate(groups) if (x["lovel"] + x["hivel"]) // 2 in g)
    seen, found = set(), []
    for x in rs:
        k = (x["path"], layer_of(x))
        if k not in seen:
            seen.add(k)
            found.append((x["path"], x["pitch_keycenter"], k[1], 0))
    r.fetch([f for f, *_ in found])
    found = [(os.path.join(r.path, f), n, l, rr) for f, n, l, rr in found]
    off = [n for _, n, *_ in shift(found)][0] - found[0][1]
    if off:
        found = [(a, n + off, l, rr) for a, n, l, rr in found]
    centre = [int(np.median(g)) for g in groups]
    cuts = [(0 if i == 0 else (centre[i - 1] + centre[i]) // 2 + 1, 127 if i == len(centre) - 1 else (centre[i] + centre[i + 1]) // 2) for i in range(len(centre))]
    say(f"  {sfz}: 층 {cuts}, 음 {len({n for _, n, *_ in found})}개")
    lay(p, p.group("sus"), ringing(found, floor, longest), lowest, highest, cuts=cuts, vels=centre)
    return p


def upright():
    """업라이트 피아노: Knight (VCSL)"""
    p = Pack("upright", "업라이트 피아노", "CC0 1.0", "VCSL — Versilian Studios", "https://github.com/sgossner/VCSL", 0.45)
    found = shift(find("VCSL", r"Upright Piano, Knight/Sustains/Player_vl(?P<v>\d)_rr(?P<r>\d)_(?P<n>[A-G]#?-?\d)\.wav$", ["1", "2", "3"], keep=1))
    lay(p, p.group("sus"), ringing(found, -60, lambda n: float(np.interp(n, [21, 60, 84, 108], [13, 10, 5, 1.6]))), 21, 108, stretch=True, reach=5,
        cuts=[(0, 52), (53, 96), (97, 127)], vels=[36, 76, 112])
    return p


# ---------------------------------------------------------------- 베이스
def _bass(p, found, layers, cuts, vels, longest=6.0, lowest=23, highest=67, release=None):
    lay(p, p.group("sus"), ringing(found, -56, longest, mono=True), lowest, highest, cuts=cuts, vels=vels, reach=7)
    if release:
        g = p.group("up", trigger="release")
        lay(p, g, ringing(release, -36, 0.5, mono=True), lowest, highest, quality=0.3, reach=12)
    return p


def finger():
    p = Pack("finger", "핑거 베이스", "CC0 1.0", "Fashionbass — D. Smolken, Karoryfer Lecolds", "https://github.com/sfzinstruments/karoryfer.fashionbass", 0.5)
    v = ["pp", "p", "mf", "f", "ff"]
    found = find("karoryfer.fashionbass", r"notes/(?P<n>[a-g]b?\d)_(?P<v>pp|p|mf|f|ff)_rr(?P<r>\d)\.wav$", v)
    off = octave(found)
    found = move(found, off)
    rel = move(find("karoryfer.fashionbass", r"release/(?P<n>[a-g]b?\d)_release_rr(?P<r>\d)\.wav$", keep=2), off)
    return _bass(p, found, v, [(0, 30), (31, 58), (59, 86), (87, 110), (111, 127)], [20, 46, 74, 98, 120], release=rel)


def pick():
    p = Pack("pick", "피크 베이스", "CC0 1.0", "Growlybass — D. Smolken, Karoryfer Lecolds", "https://github.com/sfzinstruments/karoryfer.growlybass", 0.5)
    v = ["p", "mf", "f", "ff"]
    found = shift(find("karoryfer.growlybass", r"sustain/(?P<n>[a-g]b?\d)_(?P<v>p|mf|f|ff)_rr(?P<r>\d)\.wav$", v, keep=3))
    return _bass(p, found, v, [(0, 60), (61, 95), (96, 120), (121, 127)], [44, 80, 108, 124])


def flat():
    p = Pack("flat", "빈티지 베이스", "CC0 1.0", "Swagbass — D. Smolken, Karoryfer Lecolds", "https://github.com/sfzinstruments/karoryfer.swagbass", 0.45)
    v = ["p", "f", "fff"]
    found = shift(find("karoryfer.swagbass", r"notes/(?P<n>[a-g]b?\d)_(?P<v>p|f|fff)_rr(?P<r>\d)\.wav$", v, keep=3))
    return _bass(p, found, v, [(0, 56), (57, 100), (101, 127)], [40, 82, 116])


def contra():
    p = Pack("contra", "업라이트 베이스", "CC0 1.0", "Meatbass — D. Smolken, Karoryfer Lecolds", "https://github.com/sfzinstruments/karoryfer.meatbass", 0.5)
    v = ["1", "2", "3", "4"]
    found = shift(find("karoryfer.meatbass", r"Samples/pizz/(?:pizz_)?(?P<n>[a-g]b?\d)_vl(?P<v>\d)_rr(?P<r>\d)\.wav$", v, keep=3))
    return _bass(p, found, v, [(0, 44), (45, 76), (77, 106), (107, 127)], [30, 62, 92, 117], highest=62)


# ---------------------------------------------------------------- 기타
def nylon():
    p = Pack("nylon", "나일론 기타", "CC0 1.0", "Spanish Classical Guitar — FreePats project", "https://github.com/freepats/spanish-classical-guitar", 0.6)
    return mapped(p, "freepats/spanish-classical-guitar", "SpanishClassicalGuitar-20190618.sfz", 7.0, -56, 36, 91)


def steel():
    p = Pack("steel", "통기타", "CC0 1.0", "GM Acoustic Guitar (Martin HD28) — Jeff Learman", "https://github.com/sfzinstruments/Discord-SFZ-GM-Bank", 0.8)
    return gm(p, "026-Acoustic Guitar (steel)", r"/MartinGM2_\d+_+(?P<n>[A-G]b?\d)_\d\.wav$", 36, 91, 0.35)


def clean():
    """일렉 기타 원음 (앰프는 앱에서): Emilyguitar"""
    p = Pack("clean", "일렉 기타", "CC0 1.0", "Emilyguitar — D. Smolken, Karoryfer Lecolds", "https://github.com/sfzinstruments/karoryfer.emilyguitar", 0.5)
    v = ["p", "mp", "mf", "f"]
    found = find("karoryfer.emilyguitar", r"notes/(?P<n>[a-g]b?\d)_(?P<v>p|mp|mf|f)_rr(?P<r>\d)\.wav$", v)
    off = octave(found)
    found = move(found, off)
    lay(p, p.group("sus"), ringing(found, -58, 8.0, mono=True), 36, 91, cuts=[(0, 40), (41, 74), (75, 104), (105, 127)], vels=[28, 58, 90, 117], reach=8)
    rel = move(find("karoryfer.emilyguitar", r"release/(?P<n>[a-g]b?\d)_release_rr(?P<r>\d)\.wav$", keep=2), off)
    lay(p, p.group("up", trigger="release"), ringing(rel, -36, 0.4, mono=True), 36, 91, quality=0.3, reach=12)
    return p


def hollow():
    """할로우 바디 두 대: 초록(밝고 튕기는) · 검정(둥근 재즈). 줄을 손바닥으로 막은 짧은 음도"""
    p = Pack("hollow", "할로우 바디 기타", "CC0 1.0", "Black And Green Guitars — Brian Wood, Karoryfer Lecolds", "https://github.com/sfzinstruments/karoryfer.black-and-green-guitars", 0.45)
    v = ["p", "mf", "f"]
    off = octave(find("karoryfer.black-and-green-guitars", r"Samples/green/ord/twang_(?P<n>[a-g]b?\d)_f_rr1\.wav$"))
    for colour in ("green", "black"):
        found = every(move(find("karoryfer.black-and-green-guitars", rf"Samples/{colour}/ord/twang_(?P<n>[a-g]b?\d)_(?P<v>p|mf|f)_rr(?P<r>\d)\.wav$", v, keep=2), off), 3)
        lay(p, p.group(colour), ringing(found, -56, 6.0, mono=True), 36, 88, cuts=[(0, 48), (49, 96), (97, 127)], vels=[34, 74, 113], reach=6)
        stac = every(move(find("karoryfer.black-and-green-guitars", rf"Samples/{colour}/stac/staccato_(?P<n>[a-g]b?\d)_rr(?P<r>\d)\.wav$", keep=2), off), 3)
        lay(p, p.group(colour + " short"), ringing(stac, -46, 1.2, mono=True), 36, 88, reach=6)
    return p


# ---------------------------------------------------------------- 현악
VSCO = ("CC0 1.0", "VSCO 2 Community Edition — Versilian Studios", "https://github.com/sgossner/VSCO-2-CE")
N = r"(?P<n>[A-G][#b]?\d)"


def strings():
    """현악 섹션: 바이올린 · 비올라 · 첼로 · 콘트라베이스, 주법 넷 (길게 · 스피카토 · 피치카토 · 트레몰로)"""
    p = Pack("strings", "현악 섹션", *VSCO, 0.5)
    sections = [  # 이름, 길게, 스피카토, 피치카토, 트레몰로, 음역
        ("violins", rf"Violin Section/susVib/.*_{N}_v(?P<v>\d)", rf"Violin Section/Spic/.*_{N}_v(?P<v>\d)_rr", rf"Violin Section/Pizz/.*_{N}_v(?P<v>\d)_rr", rf"Violin Section/Trem/.*_{N}_v(?P<v>\d)", ["1", "2"], 53, 100),
        ("violas", rf"Viola Section/susvib/.*_{N}_v(?P<v>\d)", rf"Viola Section/spic/.*_{N}_v(?P<v>\d)", rf"Viola Section/pizz/.*_{N}_v(?P<v>\d)", rf"Viola Section/trem/.*_{N}_v(?P<v>\d)", ["1", "2"], 46, 91),
        ("cellos", rf"Cello Section/susvib/.*_{N}_v(?P<v>\d)", rf"Cello Section/spic/.*_{N}_v(?P<v>\d)", rf"Cello Section/pizzT/.*_{N}_v(?P<v>\d)", rf"Cello Section/trem/.*_{N}_v(?P<v>\d)", None, 34, 81),
        ("basses", rf"Solo Contrabass/SusVib/.*_{N}_v(?P<v>\d)", rf"Solo Contrabass/Spic/.*_{N}_v(?P<v>\d)", rf"Solo Contrabass/Pizz/.*_{N}_v(?P<v>\d)", rf"Solo Contrabass/Trem/.*_{N}_v(?P<v>\d)", None, 24, 60),
    ]
    for name, sus, spic, pizz, trem, vels, lowest, highest in sections:
        def pickup(pattern, keep=None):
            have = sorted({re.search(pattern, f).group("v") for f in repo("VSCO-2-CE").files if re.search(pattern, f) and f.endswith(".wav")})
            return find("VSCO-2-CE", pattern + r".*\.wav$", vels or [have[0], have[-1]], keep)
        long = pickup(sus, 1)
        off = octave(long)
        lay(p, p.group(name), held(move(long, off), 0.7, 1.2, 4.0, 0.25, 0.004), lowest, highest, cuts=[(0, 72), (73, 127)], vels=[50, 100], reach=7, slope=0.6)
        lay(p, p.group(name + " spic"), ringing(move(pickup(spic, 2), off), -46, 1.6, 0.003), lowest, highest, cuts=[(0, 72), (73, 127)], vels=[50, 100], reach=7, slope=0.6)
        lay(p, p.group(name + " pizz"), ringing(move(pickup(pizz, 2), off), -50, 2.2, 0.002), lowest, highest, cuts=[(0, 72), (73, 127)], vels=[50, 100], reach=7, slope=0.6)
        lay(p, p.group(name + " trem"), held(move(pickup(trem, 1), off), 0.5, 1.2, 3.5, 0.2, 0.004), lowest, highest, cuts=[(0, 72), (73, 127)], vels=[50, 100], reach=7, slope=0.6)
    return p


def violin():
    p = Pack("violin", "솔로 바이올린", *VSCO, 0.55)
    long = find("VSCO-2-CE", rf"Solo Violin/Arco Vib/.*_{N}_(?P<v>[pf])\.wav$", ["p", "f"], 1)
    off = octave(long)
    two = dict(cuts=[(0, 76), (77, 127)], vels=[52, 104], reach=7, slope=0.5)
    lay(p, p.group("sus"), held(move(long, off), 0.7, 1.0, 3.5, 0.2, 0.004), 53, 100, **two)
    lay(p, p.group("spic"), ringing(move(find("VSCO-2-CE", rf"Solo Violin/spic/.*_{N}_v(?P<v>\d)_rr\d\.wav$", ["1", "2"], 2), off), -46, 1.4, 0.003), 53, 100, **two)
    lay(p, p.group("pizz"), ringing(move(find("VSCO-2-CE", rf"Solo Violin/Pizz/.*_{N}_(?P<v>[pf])_RR\d\.wav$", ["p", "f"], 2), off), -50, 2.0, 0.002), 53, 100, **two)
    lay(p, p.group("trem"), held(move(find("VSCO-2-CE", rf"Solo Violin/Trem/.*_{N}_v(?P<v>\d)_rr\d\.wav$", None, 1), off), 0.5, 1.0, 3.0, 0.2, 0.004), 53, 100, reach=7, slope=0.5)
    return p


def cello():
    p = Pack("cello", "솔로 첼로", "CC0 1.0", "Karoryfer x bigcat cello — Kamila Borowiak, Karoryfer Lecolds, bigcat instruments", "https://github.com/sfzinstruments/karoryfer-bigcat.cello", 0.55)
    name = "karoryfer-bigcat.cello"
    v = ["p", "mp", "mf", "f"]
    long = find(name, r"Samples/sus/(?P<n>[A-G]b?\d)_(?P<v>p|mp|mf|f)_[a-z]\.wav$", v, 1)
    off = octave(long)
    lay(p, p.group("sus"), held(move(long, off), 0.8, 1.0, 3.5, 0.2, 0.004), 34, 79, cuts=[(0, 36), (37, 68), (69, 100), (101, 127)], vels=[24, 54, 86, 116], reach=5, slope=0.5)
    lay(p, p.group("stac"), ringing(move(find(name, r"Samples/staccato/(?P<n>[A-G]b?\d)_(?P<v>p|mf|f)_?\d\.wav$", ["p", "mf", "f"], 2), off), -46, 1.4, 0.003), 34, 79,
        cuts=[(0, 48), (49, 96), (97, 127)], vels=[32, 74, 114], reach=5, slope=0.5)
    lay(p, p.group("pizz"), ringing(move(find(name, r"Samples/pizzcato/(?P<n>[A-G]b?\d)_\d\.wav$", keep=2), off), -50, 2.4, 0.002), 34, 79, reach=6, slope=0.5)
    return p


# ---------------------------------------------------------------- 금관 · 목관
def brass():
    p = Pack("brass", "금관", *VSCO, 0.5)
    def add(group, pattern, vels, lowest, highest, short=False, off=None, keep=1):
        found = find("VSCO-2-CE", pattern, vels, keep)
        off = octave(found) if off is None else off
        found = move(found, off)
        n = len(vels)
        edges = {1: [(0, 127)], 2: [(0, 78), (79, 127)], 3: [(0, 52), (53, 96), (97, 127)]}[n]
        mids = {1: [80], 2: [54, 106], 3: [36, 76, 114]}[n]
        takes = ringing(found, -46, 1.3, 0.003) if short else held(found, 0.6, 0.9, 3.0, 0.16, 0.004)
        have = sorted({t.layer for t in takes})
        lay(p, p.group(group), takes, lowest, highest, cuts=[edges[i] for i in have], vels=[mids[i] for i in have], reach=6, slope=0.5)
        return off
    o = add("trumpet", rf"Trumpet/sus/.*_{N}_v(?P<v>\d)_rr1\.wav$", ["1", "3"], 52, 86)
    add("trumpet vib", rf"Trumpet/susvib/.*_{N}_v(?P<v>\d)_rr1\.wav$", ["1", "2"], 52, 86, off=o)
    add("trumpet stac", rf"Trumpet/stac/.*_{N}_v(?P<v>\d)_rr\d\.wav$", ["1", "2", "3"], 52, 86, True, o, 2)
    add("trumpet mute", rf"Trumpet/harmonM-sus/.*_{N}_v(?P<v>\d)_rr1\.wav$", ["1", "3"], 52, 86, off=o)
    o = add("horn", rf"F Horn/sus/.*_{N}_v(?P<v>\d)_1\.wav$", ["1", "2", "3"], 34, 78)
    add("horn stac", rf"F Horn/stac/.*_{N}_v(?P<v>\d)_rr\d\.wav$", ["1", "2", "3"], 34, 78, True, o, 2)
    o = add("trombone", rf"Tenor Trombone/sus/.*_{N}_v(?P<v>\d)_1\.wav$", ["1", "2", "3"], 32, 74)
    add("trombone stac", rf"Tenor Trombone/stac/.*_{N}_v(?P<v>\d).*\.wav$", ["1", "2", "3"], 32, 74, True, o, 2)
    o = add("tuba", rf"Tuba/sus/.*_{N}_v(?P<v>\d)_rr1.*\.wav$", ["1", "2", "3"], 24, 60)
    add("tuba stac", rf"Tuba/stac/.*_{N}_v(?P<v>\d)_rr\d.*\.wav$", ["1", "2", "3"], 24, 60, True, o, 2)
    return p


def woodwind():
    p = Pack("woodwind", "목관", *VSCO, 0.5)
    def add(group, pattern, vels, lowest, highest, short=False, off=None, keep=1):
        found = find("VSCO-2-CE", pattern, vels, keep)
        off = octave(found) if off is None else off
        takes = ringing(move(found, off), -46, 1.2, 0.003) if short else held(move(found, off), 0.6, 0.9, 3.0, 0.16, 0.004)
        n = len({t.layer for t in takes})
        edges = {1: [(0, 127)], 2: [(0, 78), (79, 127)], 3: [(0, 52), (53, 96), (97, 127)]}[n]
        lay(p, p.group(group), takes, lowest, highest, cuts=edges, vels=[(a + b) // 2 + 8 for a, b in edges], reach=6, slope=0.5)
        return off
    o = add("flute", rf"Flute/susvib/.*_{N}_v(?P<v>\d)_1\.wav$", ["1"], 58, 98)
    add("flute exp", rf"Flute/expvib/.*_{N}_v(?P<v>\d)_1\.wav$", ["1"], 58, 98, off=o)
    add("flute stac", rf"Flute/stac/.*_{N}_v(?P<v>\d).*\.wav$", ["1", "2"], 58, 98, True, o, 2)
    o = add("oboe", rf"Oboe/Vib/.*_{N}_v(?P<v>\d)_Main\.wav$", ["1", "3"], 56, 92)
    add("oboe stac", rf"Oboe/Stacc/.*_{N}_v(?P<v>\d).*\.wav$", ["1", "2"], 56, 92, True, o, 2)
    o = add("clarinet", rf"Clarinet/susLong/.*_{N}_v(?P<v>\d)_rr1_sum\.wav$", ["1", "2", "3"], 48, 92)
    add("clarinet stac", rf"Clarinet/stac/.*_{N}_v(?P<v>\d).*\.wav$", ["1", "2"], 48, 92, True, o, 2)
    o = add("bassoon", rf"Bassoon/vib/.*_{N}_v(?P<v>\d)_1\.wav$", ["1", "2"], 32, 74)
    add("bassoon stac", rf"Bassoon/stac/.*_{N}_v(?P<v>\d).*\.wav$", ["1", "2"], 32, 74, True, o, 2)
    return p


def sax():
    """색소폰 넷 (음악기술연구소 MTG): 음마다 여리게 · 세게"""
    p = Pack("sax", "색소폰", "CC BY 4.0", "MTG Solo Saxophones — Music Technology Group, UPF · kinwie", "https://github.com/sfzinstruments/MTG.SoloSax", 0.5)
    name = "MTG.SoloSax"
    r = repo(name)
    for group, file, code in (("soprano", "MTG Soprano Sax (NL)", "sop"), ("alto", "MTG Alto Sax (NL)", "alt"), ("tenor", "MTG Tenor Sax (NL)", "ten"), ("baritone", "MTG Baritone Sax (NL)", "bar")):
        rs = [x for x in sfzread.regions(r, f"MTG Solo Saxophones/{file}.sfz") if x.get("path") and re.search(rf"/{code}_[pf]_\d+\.flac$", x["path"])]
        notes = {(x["path"], x["pitch_keycenter"], 0 if f"{code}_p_" in x["path"] else 1) for x in rs}
        found = sorted((f, n, l, 0) for f, n, l in notes)
        keep = {n for i, n in enumerate(sorted({n for _, n, *_ in found})) if i % 2 == 0}
        found = [f for f in found if f[1] in keep]
        r.fetch([f for f, *_ in found])
        found = shift([(os.path.join(r.path, f), n, l, rr) for f, n, l, rr in found])
        roots = [n for _, n, *_ in found]
        lay(p, p.group(group), held(found, 0.6, 0.8, 2.6, 0.14, 0.004), min(roots) - 2, max(roots) + 4, cuts=[(0, 92), (93, 127)], vels=[64, 112], reach=6, slope=0.5)
    return p


# ---------------------------------------------------------------- 말렛 · 벨
VC = ("CC0 1.0", "VCSL — Versilian Studios", "https://github.com/sgossner/VCSL")


def mallets():
    p = Pack("mallets", "말렛과 벨", *VC, 0.55)
    def add(group, pattern, vels, lowest, highest, longest=6.0, keep=2, slope=0.5, reach=8, floor=-56, off=None):
        found = find("VCSL", pattern, vels, keep)
        off = octave(found) if off is None else off
        takes = ringing(move(found, off), floor, longest, 0.001)
        n = len({t.layer for t in takes})
        edges = [(int(a), int(b) - 1) for a, b in zip(np.linspace(0, 128, n + 1)[:-1], np.linspace(0, 128, n + 1)[1:])]
        lay(p, p.group(group), takes, lowest, highest, cuts=edges, vels=[(a + b) // 2 + 6 for a, b in edges], reach=reach, slope=slope)
        return off
    add("marimba", rf"/Marimba/Marimba_hit_Outrigger_{N}_(?P<v>soft|med|loud)_\d+\.wav$", ["soft", "med", "loud"], 36, 100, 4.0)
    add("vibes", rf"Vibraphone/Soft Mallets/Vibes_soft_{N}_v(?P<v>\d)_rr\d_Main\.wav$", ["1", "2"], 48, 91, 9.0)
    add("vibes hard", rf"Vibraphone/Hard Mallets/Vibes_hard_{N}_v(?P<v>\d)_rr\d_Main\.wav$", ["1", "2"], 48, 91, 9.0)
    add("xylophone", rf"Xylophone/Medium Mallets/Xylo_Medium_{N}_(?P<v>pp|ff)_\d+_far\.wav$", ["pp", "ff"], 60, 108, 2.0)
    add("glock", rf"/Glockenspiel/glock_(?P<v>medium|loud)_{N}_\d+\.wav$", ["medium", "loud"], 72, 110, 6.0)
    add("tubular", rf"Tubular Bells 1/chimes_{N}_(?P<v>pp|ff)_rr\d\.wav$", ["pp", "ff"], 48, 84, 9.0)
    add("kalimba", rf"Kalimba, Kenya/.*_{N}_k\d+_vl3_rr\d\.wav$", None, 48, 96, 3.0)
    add("chimes", rf"Hand Chimes/sus_{N}_r01_main\.wav$", None, 55, 100, 7.0)
    return p


def timpani():
    """북 다섯 개. 북은 배음이 어긋나 있어 음높이를 재지 않고, 귀에 들리는 (1,1) 진동의 음을 적어 둔다"""
    p = Pack("timpani", "팀파니", *VSCO, 0.5)
    tuned = {1: 41.47, 2: 46.77, 3: 49.48, 4: 52.41, 5: 54.60}
    r = repo("VSCO-2-CE")
    for group, pattern, layers in (("hit", r"Percussion/Timpani/Timpani(\d)_Hit_v(\d)_rr(\d)_Sum\.wav$", "34"), ("roll", r"Percussion/Timpani/Rolls/Timpani(\d)_Roll_v(\d)_rr(\d)_Sum\.wav$", "345")):
        files = [(f, *map(int, re.search(pattern, f).groups())) for f in sorted(r.files) if re.search(pattern, f)]
        files = [x for x in files if str(x[2]) in layers]
        r.fetch([f for f, *_ in files])
        takes = []
        for f, drum, v, rr in files:
            path = os.path.join(r.path, f)
            soft = v == 3
            root = int(round(tuned[drum]))
            if group == "hit":
                x = end(start(load(path), 0.03, 0.001), -56, 6.0)
                lp = None
            else:
                x, s, c, _ = loop(start(load(path), 0.06, 0.004), 1.2, 1.4, 4.0, 0.25)
                lp = (s, c) if c else None
            takes.append(Take(x, root, 0 if soft else 1, rr - 1, lp, 100 * (tuned[drum] - root)))
        # 가장 낮은 북은 센 녹음이 없다: 약한 것을 센 층에도 쓴다
        if not any(t.root == 41 and t.layer == 1 for t in takes):
            takes += [Take(t.x, t.root, 1, t.rr, t.looped, t.cents) for t in takes if t.root == 41]
        lay(p, p.group(group), takes, 34, 62, cuts=[(0, 84), (85, 127)], vels=[62, 110], reach=8, slope=0.7)
    return p


def steeldrum():
    p = Pack("steeldrum", "스틸 드럼", "Unlicense (퍼블릭 도메인)", "jSteelDrum — Jeff Learman", "https://github.com/sfzinstruments/jlearman.SteelDrum", 0.5)
    name = "jlearman.SteelDrum"
    r = repo(name)
    rs = [x for x in sfzread.regions(r, "jSteelDrum-noxfade.sfz") if x.get("path")]
    bands = sorted({(x["lovel"], x["hivel"]) for x in rs})
    found, count = [], {}
    for x in rs:
        k = (x["pitch_keycenter"], bands.index((x["lovel"], x["hivel"])))
        if k[0] % 2 == 0 and count.get(k, 0) < 2 and not any(f[0] == x["path"] for f in found):
            found.append((x["path"], k[0], k[1], count.get(k, 0)))
            count[k] = count.get(k, 0) + 1
    r.fetch([f for f, *_ in found])
    found = [(os.path.join(r.path, f), n, l, rr) for f, n, l, rr in found]
    lay(p, p.group("sus"), ringing(found, -54, 3.0), 52, 91, cuts=[(max(0, a - 1) if a == 1 else a, b) for a, b in bands], vels=[(a + b) // 2 for a, b in bands], reach=8, slope=0.6)
    return p


# ---------------------------------------------------------------- 세계 악기 · 옛 건반
def harp():
    p = Pack("harp", "하프", *VC, 0.55)
    found = shift(find("VCSL", rf"Concert Harp/KSHarp_{N}_(?P<v>mf|f)\d\.wav$", ["mf", "f"], 1))
    lay(p, p.group("sus"), ringing(found, -56, 7.0), 24, 104, cuts=[(0, 84), (85, 127)], vels=[60, 108], reach=6, slope=0.6)
    return p


def world():
    p = Pack("world", "세계 악기", "CC0 1.0", "VCSL — Versilian Studios · Aliexpress Erhu — Karoryfer Lecolds · Button Accordion HN · Ukulele — FreePats project", "https://github.com/sgossner/VCSL", 0.5)
    found = find("VCSL", rf"Dan Tranh/Normal/{N}_(?P<v>mf|f|ff)_1\.wav$", ["mf", "f", "ff"], 1)
    lay(p, p.group("dantranh"), ringing(shift(found), -56, 5.0), 40, 90, cuts=[(0, 60), (61, 100), (101, 127)], vels=[44, 82, 114], reach=7, slope=0.6)
    lay(p, p.group("harmonica"), held(shift(find("VCSL", rf"Special20-C/Sustains/Vib/.*_{N}\.wav$")), 0.5, 0.6, 2.2, 0.12, 0.004), 55, 98, reach=6, slope=0.5)
    lay(p, p.group("recorder"), held(shift(find("VCSL", rf"Baroque Alto Recorder/SusVib/.*_{N}.*\.wav$", keep=1)), 0.5, 0.6, 2.2, 0.12, 0.004), 60, 96, reach=6, slope=0.5)
    lay(p, p.group("ocarina"), held(shift(find("VCSL", rf"Ocarina, Typical/Sustains/SusVib/.*_{N}.*\.wav$", keep=1)), 0.5, 0.6, 2.2, 0.12, 0.004), 60, 98, reach=8, slope=0.5)
    long = find("aliexpress-erhu", r"Samples/sus/erhu_(?P<n>[a-g]b?\d)_sus_rr1\.wav$")
    off = octave(long)
    lay(p, p.group("erhu"), held(every(move(long, off), 2), 0.7, 0.8, 3.0, 0.16, 0.004), 57, 92, reach=5, slope=0.5)
    lay(p, p.group("erhu stac"), ringing(every(move(find("aliexpress-erhu", r"Samples/stac/erhu_(?P<n>[a-g]b?\d)_stac_rr[12]\.wav$", keep=2), off), 2), -46, 1.2, 0.003), 57, 92, reach=5, slope=0.5)
    lay(p, p.group("accordion"), held(shift(find("freepats/button-accordion-HN", r"^Button Accordion HN (?P<n>[A-G]#?\d)\.flac$")), 0.5, 0.7, 2.4, 0.12, 0.003), 50, 98, reach=6, slope=0.5)
    lay(p, p.group("ukulele"), ringing(shift(find("freepats/ukulele1", r"samples/(?P<n>[A-G]#?\d)\.flac$")), -52, 4.0), 55, 91, reach=7, slope=0.6)
    return p


def oldkeys():
    p = Pack("oldkeys", "옛 건반", *VC, 0.5)
    lay(p, p.group("harpsichord"), ringing(shift(find("VCSL", rf"Harpsichord, French/Sustains/Harpsi2_Normal_{N}_rr\d_Main\.wav$", keep=1)), -56, 6.0), 29, 91, reach=6, slope=0.5)
    rel = shift(find("VCSL", rf"Harpsichord, French/Sustains/Harpsi2_Normal_{N}_rr\d_Main\.wav$", keep=1))
    off = rel[0][1] - find("VCSL", rf"Harpsichord, French/Sustains/Harpsi2_Normal_{N}_rr\d_Main\.wav$", keep=1)[0][1]
    lay(p, p.group("harpsichord up", trigger="release"), ringing(move(find("VCSL", rf"Harpsichord, French/Releases/.*_{N}_rr\d.*\.wav$", keep=1), off), -40, 0.5), 29, 91, reach=8, quality=0.3)
    loudpipe = shift(find("VCSL", rf"/Pipe Organ/Loud/.*_{N}.*\.wav$", keep=1))
    lay(p, p.group("pipe loud"), held(loudpipe, 0.8, 1.2, 3.0, 0.2, 0.01, most=8.0), 36, 96, reach=6, slope=0.4)
    lay(p, p.group("pipe quiet"), held(shift(find("VCSL", rf"/Pipe Organ/Quiet/.*_{N}.*\.wav$", keep=1)), 0.8, 1.2, 3.0, 0.2, 0.01, most=8.0), 36, 96, reach=6, slope=0.4)
    lay(p, p.group("pipe pedal"), held(shift(find("VCSL", rf"/Pipe Organ/Loud Pedal/.*_{N}.*\.wav$", keep=1)), 0.8, 1.2, 3.0, 0.2, 0.01, most=8.0), 24, 60, reach=6, slope=0.4)
    return p


def fmkeys():
    """TX81Z 로 만든 FM 건반 둘"""
    p = Pack("fmkeys", "FM 건반", *VC, 0.6)
    for group, folder, word in (("ep", "FM Piano", "FMPiano"), ("clav", "Clavisynth", "Clavisynth")):
        found = shift(find("VCSL", rf"TX81Z/{folder}/{word}_{N}_vl(?P<v>\d)\.wav$", ["1", "2", "3"], 1))
        lay(p, p.group(group), ringing(found, -58, 6.0), 21, 108, cuts=[(0, 52), (53, 96), (97, 127)], vels=[36, 76, 114], reach=8, slope=0.5)
    return p


RECIPES = {f.__name__: f for f in (grand, rhodes, wurli, cp80, pianet, upright, finger, pick, flat, contra, nylon, steel, clean, hollow,
                                   strings, violin, cello, brass, woodwind, sax, mallets, timpani, steeldrum, harp, world, oldkeys, fmkeys)}


def stamp(name):
    """이 묶음을 만드는 법의 지문: 그 함수 + 묶음끼리 함께 쓰는 코드"""
    here = os.path.dirname(os.path.abspath(__file__))
    whole = open(os.path.abspath(__file__), encoding="utf-8").read()
    shared = whole
    for f in RECIPES.values():
        shared = shared.replace(inspect.getsource(f), "")
    shared = re.sub(r"RECIPES = .*", "", shared, flags=re.S)
    text = inspect.getsource(RECIPES[name]) + shared + "".join(open(os.path.join(here, f), encoding="utf-8").read() for f in ("melodic.py", "dsp.py", "sfzread.py"))
    return hashlib.sha256(text.encode("utf-8")).hexdigest()


def make(job):
    global SRC, OUT, CLONE
    name, SRC, OUT, CLONE = job
    mark, now = os.path.join(OUT, name + ".stamp"), stamp(name)
    if os.path.exists(os.path.join(OUT, name + ".psnd")) and os.path.exists(mark) and open(mark).read() == now:
        say(f"{name}: 그대로")
        return
    say(name)
    RECIPES[name]().write(OUT)
    open(mark, "w").write(now)


def main():
    global SRC, OUT, CLONE
    a = argparse.ArgumentParser()
    a.add_argument("--src", required=True)
    a.add_argument("--out", required=True)
    a.add_argument("--clone", action="store_true")
    a.add_argument("--jobs", type=int, default=1)
    a.add_argument("names", nargs="*")
    o = a.parse_args()
    SRC, OUT, CLONE = o.src, o.out, o.clone
    names = o.names or list(RECIPES)
    os.makedirs(OUT, exist_ok=True)
    if CLONE:
        for n in WHERE:
            repo(n)  # 여러 일이 같은 저장소를 함께 받지 않게 먼저 (목록만)
    jobs = [(n, SRC, OUT, CLONE) for n in names]
    if o.jobs <= 1:
        for j in jobs:
            make(j)
    else:
        with ProcessPoolExecutor(o.jobs) as pool:
            list(pool.map(make, jobs))


if __name__ == "__main__":
    main()
