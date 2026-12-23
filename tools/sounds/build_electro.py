#!/usr/bin/env python3
"""전자 드럼 킷을 만든다 (resources/sounds/drums): 회로 흉내 합성 + CC0 녹음을 거칠게 다듬은 것.

  tr808   깊은 킥 · 금속성 하이햇 · 카우벨
  trap    찌그러진 짧은 킥 · 겹친 스네어 · 또렷한 하이햇
  house   단단한 킥 · 넓은 손뼉 · 바삭한 하이햇
  lofi    낡은 샘플러에 담은 것 같은 어두운 킷

쓰는 법: python3 tools/sounds/build_electro.py --src <저장소 폴더> [킷 …]
합성은 모두 여기서 한다 (남의 표본 없음). 녹음을 쓰는 곳은 Big Rusty Drums · body_percussion (둘 다 CC0) 뿐이다.
"""
import argparse, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_drums as bd
from build_drums import Take, Writer, finish, write_index, OUT, QUALITY, side
from dsp import *

SRC = None
rng = np.random.default_rng(808)


def n_of(seconds):
    return int(seconds * RATE)


def t_of(seconds):
    return np.arange(n_of(seconds)) / RATE


def noise(seconds, channels=1):
    return rng.standard_normal((n_of(seconds), channels)) * 0.35


def env(x, decay, attack=0.0, hold=0.0):
    t = np.arange(len(x)) / RATE
    e = np.exp(-np.maximum(0.0, t - hold) / decay)
    if attack > 0:
        e *= 1 - np.exp(-t / attack)
    return x * e[:, None]


def square(seconds, f, phase=0.0):
    """접히지 않는 사각파 (홀수 배음을 23 kHz 까지 더한다)"""
    t = t_of(seconds)
    y = np.zeros_like(t)
    for k in range(1, int(23000 / f) + 1, 2):
        y += np.sin(2 * np.pi * f * k * t + phase * k) / k
    return (y * 4 / np.pi)[:, None]


def metal(seconds, tune=1.0):
    """서로 어긋난 사각파 여섯 (리듬 머신의 심벌 회로)"""
    return sum(square(seconds, f * tune, rng.uniform(0, 6.28)) for f in (205.3, 304.4, 369.6, 522.7, 540.0, 800.0)) / 6


def crush(x, bits=12, rate=24000):
    """낡은 샘플러: 표본을 성기게, 거칠게"""
    step = RATE / rate
    i = (np.floor(np.arange(len(x)) / step) * step).astype(int)
    q = 2.0 ** (bits - 1)
    g = np.abs(x).max() + 1e-9
    return np.round(x[np.clip(i, 0, len(x) - 1)] / g * q) / q * g


def gate(x, seconds, fall=0.02):
    t = np.arange(len(x)) / RATE
    return x * np.where(t < seconds, 1.0, np.exp(-(t - seconds) / fall))[:, None]


_takes = {}


def rusty(art, pre, vl, rr, mics):
    """Big Rusty Drums 의 한 번 친 소리 (CC0)"""
    key = (art, pre, vl, rr)
    if key not in _takes:
        r = bd.repo("rusty", SRC)
        _takes[key] = Take(r, {m: f"Samples/{art}/{m}/{pre}_vl{vl}_rr{rr}.flac" for m in mics}).tight(mics).flipped(True)
    return Take.copy(_takes[key])


def body(name):
    r = bd.repo("body", SRC)
    files = sorted(f for f in r.files if re.search(rf"/{name}.*\.wav$", f))
    r.fetch(files)
    out = []
    for f in files:
        x, sr = bd.sf.read(os.path.join(r.path, f), always_2d=True)
        x = one(resample(x, sr))
        out.append(x[max(0, onset(x) - 30):])
    return out


# ---------------------------------------------------------------- 소리 만드는 법
def kick(f0, f1, fall, decay, click=0.3, drive=4.0, seconds=1.0, hard=1.0, second=None, hold=0.0):
    x = ring(seconds, f0, f1, fall, decay)
    if hold:
        x = x * np.exp(np.minimum(t_of(seconds), hold) / decay)[:, None]  # 처음 hold 초는 줄지 않게
    if second:  # 더 느리게 떨어지는 두 번째 자락
        x = x + ring(seconds, f0, f1 * 0.5 + f0 * 0.5, second, decay * 0.8) * 0.4
    tick = env(eq(noise(seconds), ("hp", 1200), ("lp", 7500)), 0.0028) * click * hard * 2.2
    tick += env(ring(seconds, 1100, 3500, 0.002, 0.004), 0.004) * click * hard * 0.5
    x = x / np.abs(x).max()
    y = sat(x + tick, drive * (0.6 + 0.4 * hard), 0.9)
    return eq(y, ("hp", 24), ("peak", f0 * 1.15, 1.5, 1.2))


def snare(f=(185, 330), tone=(0.09, 0.05), hiss=0.16, low=1600, high=9500, mixd=0.0, drive=4.0, seconds=0.8, hard=1.0):
    b = ring(seconds, f[0], f[0] * 1.6, 0.008, tone[0]) * 0.75 + ring(seconds, f[1], f[1] * 1.4, 0.006, tone[1]) * 0.45
    h = eq(noise(seconds), ("hp", low), ("lp", high))
    h = env(h, hiss * (0.7 + 0.3 * hard)) * 1.1 + env(eq(noise(seconds), ("hp", 3000)), 0.006) * 0.8 * hard
    return sat(at(b, -12) + at(h, -11 + mixd - (1 - hard) * 4), drive * (0.6 + 0.4 * hard), 0.8)


def clap(centre=1050, spread=0.011, tail=0.12, wide=0.5, seconds=0.7, hard=1.0, count=3):
    parts = []
    for ch in (-wide, wide):
        x = eq(noise(seconds), ("hp", 500), ("bp", centre, 0, 0.9), ("lp", 9000)) * 2.2 + eq(noise(seconds), ("hp", 2500), ("lp", 11000)) * 0.16
        t = t_of(seconds)
        e = np.zeros_like(t)
        for i in range(count):
            s = i * spread + rng.uniform(-0.0012, 0.0012)
            e = np.maximum(e, np.where(t >= max(0, s), np.exp(-(t - max(0, s)) / 0.0045), 0) * (0.85 + 0.15 * i / count))
        s = count * spread
        e = np.maximum(e, np.where(t >= s, np.exp(-(t - s) / (tail * (0.7 + 0.3 * hard))), 0) * 0.9)
        parts.append((x * e[:, None], 0, ch))
    return sat(at(mix(*parts), -10), 5 * hard, 0.6)


def hat(seconds, decay, tune=1.0, dirt=0.35, low=7000, real=None, hard=1.0):
    m = eq(metal(seconds, tune), ("bp", 7300, 0, 0.8), ("hp", low), ("hp", low * 0.9))
    h = eq(noise(seconds), ("hp", low + 800))
    x = at(m, -12) + at(h, -12 - 8 * (1 - dirt)) * dirt * 2
    if real is not None:
        x = x + at(pad(real, seconds), -11)
    x = env(x, decay * (0.75 + 0.25 * hard), 0.0002)
    return eq(x, ("high", 9500, -4 * (1 - hard)))


def cymbal(seconds, d1, d2, tune=1.0):
    m = metal(seconds, tune)
    lo = env(eq(m, ("bp", 3440, 0, 1.0)), d1)
    hi = env(eq(m, ("bp", 7100, 0, 0.9), ("hp", 5000)), d2)
    return at(lo, -16) + at(hi, -10) + env(at(eq(noise(seconds), ("hp", 6500)), -17), d2 * 0.8)


def tom(f, sweep=1.35, fall=0.035, decay=0.28, hiss=0.12, drive=3, seconds=1.2, hard=1.0):
    x = ring(seconds, f, f * (1 + (sweep - 1) * (0.7 + 0.3 * hard)), fall, decay)
    x = x + env(eq(noise(seconds), ("bp", f * 6, 0, 0.6)), 0.03) * hiss * 3
    return sat(at(x, -9), drive, 0.8)


def rim(seconds=0.25):
    x = ring(seconds, 1667, 1900, 0.002, 0.011) + ring(seconds, 455, 520, 0.003, 0.016) * 0.8
    return eq(sat(at(x, -8), 9, 0.9), ("hp", 350))


def cowbell(seconds=0.8):
    x = eq(square(seconds, 540) + square(seconds, 800), ("bp", 2640, 0, 0.9), ("hp", 500))
    return env(x, 0.018) * 0.7 + env(x, 0.16) * 0.45


def clave(f=2500, seconds=0.2):
    return sat(ring(seconds, f, f * 1.05, 0.002, 0.022), 4, 0.5)


def maraca(seconds=0.2):
    return env(eq(noise(seconds), ("hp", 5200), ("lp", 13000)), 0.018, 0.004)


def plate(x, decay=0.35, size=0.55, low=350, seconds=None):
    y = verb(pad(x, seconds or len(x) / RATE + decay), size, decay, 0.25)
    return eq(y, ("hp", low), ("lp", 9500))


def dry_room(x, amount=-10, decay=0.3, low=200):
    return (plate(x, decay, low=low), amount)


# ---------------------------------------------------------------- 킷
N = {35: "킥 2", 36: "킥", 37: "림", 38: "스네어", 39: "손뼉", 40: "스네어 2", 41: "낮은 탐", 42: "닫힌 하이햇", 43: "낮은 탐 2", 44: "발 하이햇", 45: "가운데 탐",
     46: "열린 하이햇", 47: "가운데 탐 2", 48: "높은 탐", 49: "크래시", 50: "높은 탐 2", 51: "라이드", 53: "라이드 벨", 56: "카우벨", 57: "크래시 2",
     62: "막은 콩가", 63: "높은 콩가", 64: "낮은 콩가", 70: "마라카스", 75: "클라베"}
PAN = {41: 0.35, 43: 0.22, 45: 0.1, 47: -0.05, 48: -0.18, 50: -0.28, 42: -0.12, 44: -0.12, 46: -0.12, 51: 0.25, 49: -0.2, 57: 0.25, 56: 0.2, 62: -0.2, 63: -0.1, 64: 0.1, 70: 0.3, 75: -0.3, 37: 0.08}
LEVEL = {36: -9, 35: -9, 38: -10, 40: -11, 39: -12, 37: -16, 42: -21, 44: -24, 46: -20, 49: -18, 57: -18, 51: -23, 53: -21, 56: -18, 62: -17, 63: -16, 64: -16, 70: -24, 75: -20}
TOM_F = {41: 82, 43: 98, 45: 116, 47: 138, 48: 164, 50: 196}


def eight(note, hard):
    if note == 36: return kick(51, 128, 0.0065, 0.27, 0.10, 3, 1.8, hard)
    if note == 35: return kick(56, 150, 0.0065, 0.11, 0.16, 4, 0.8, hard)
    if note == 38: return snare((182, 330), (0.075, 0.045), 0.13, 1500, 11000, 0, 3, 0.8, hard)
    if note == 40: return snare((215, 390), (0.06, 0.035), 0.08, 2200, 12000, 1, 4, 0.6, hard)
    if note == 39: return clap(1020, 0.0105, 0.13, 0.25, 0.8, hard)
    if note == 37: return rim()
    if note == 42: return hat(0.35, 0.034, 1.0, 0.05, 7000, None, hard)
    if note == 44: return hat(0.3, 0.02, 1.0, 0.05, 7600, None, hard)
    if note == 46: return hat(1.4, 0.23, 1.0, 0.05, 6800, None, hard)
    if note in TOM_F: return tom(TOM_F[note], 1.35, 0.03, 0.26, 0.06, 2, 1.4, hard)
    if note == 49: return cymbal(3.6, 0.35, 0.85)
    if note == 57: return cymbal(3.0, 0.25, 0.6, 1.12)
    if note == 51: return cymbal(1.8, 0.18, 0.34, 1.3)
    if note == 56: return cowbell()
    if note in (62, 63, 64): return tom({62: 370, 63: 250, 64: 165}[note], 1.12, 0.012, {62: 0.07, 63: 0.12, 64: 0.16}[note], 0.0, 2, 0.8, hard)
    if note == 70: return maraca()
    if note == 75: return clave()


def trap(note, hard):
    if note == 36: return kick(47, 260, 0.017, 0.115, 0.5, 9, 0.8, hard, hold=0.05)
    if note == 35: return kick(43, 170, 0.02, 0.36, 0.25, 6, 1.8, hard)
    if note in (38, 40):
        t = rusty("snare_14/center", "sn_center", 10 if hard > 0.8 else 7, int(rng.integers(1, 5)), ("top", "oh"))
        real = eq(mix((t["top"], 0), (one(t["oh"]), -3)), ("hp", 160), ("peak", 420, -8, 0.8), ("high", 5000, 6))
        s = snare((205, 372) if note == 38 else (245, 440), (0.06, 0.03), 0.10 if note == 38 else 0.055, 2300, 14000, 2, 6, 0.7, hard)
        x = mix((at(gate(real, 0.09, 0.05), -10), 0), (at(s, -10), 0), (at(clap(1500, 0.008, 0.07, 0.6, 0.5, hard, 2), -10), -5 if note == 38 else -9))
        return clip(sat(at(x, -10), 6, 0.7), -6)
    if note == 39: return mix((at(clap(1250, 0.009, 0.08, 0.75, 0.6, hard, 3), -10), 0), (at(clap(2100, 0.012, 0.05, 0.4, 0.5, hard, 2), -10), -6))
    if note == 37:
        x = body("snap_l")[int(rng.integers(0, 4))]
        return eq(sat(at(pad(x, 0.35), -10), 5, 0.5), ("hp", 600), ("high", 6000, 4))
    if note in (42, 44, 46):
        t = rusty("hihat_14/" + ("open" if note == 46 else "tc"), "ht_open" if note == 46 else "ht_tc", 6, int(rng.integers(1, 5)), ("cl", "oh"))
        real = eq(one(t["cl"]), ("hp", 5500), ("high", 9000, 4))
        return sat(hat({42: 0.25, 44: 0.18, 46: 0.7}[note], {42: 0.022, 44: 0.013, 46: 0.13}[note], 1.35, 0.35, 8200, real, hard), 5, 0.5)
    if note in TOM_F: return tom(TOM_F[note] * 0.92, 2.2, 0.05, 0.19, 0.1, 6, 1.2, hard)
    if note in (49, 57):
        t = rusty("crash_17/cr", "cr", 5, 1 if note == 49 else 2, ("oh",))
        return eq(sat(at(t["oh"], -12), 6, 0.5), ("hp", 700), ("high", 7000, 4))
    if note == 51:
        t = rusty("ride_22/rd", "rd", 8, 1, ("oh",)); return env(eq(two(t["oh"]), ("hp", 1200), ("high", 7000, 3)), 0.5)
    if note == 56: return sat(at(cowbell(), -10), 6, 0.6)
    return None


def house(note, hard):
    if note == 36: return kick(50, 235, 0.0105, 0.105, 0.75, 8, 0.7, hard, second=0.045, hold=0.03)
    if note == 35: return kick(47, 190, 0.012, 0.19, 0.4, 6, 1.0, hard, second=0.05)
    if note == 38: return snare((172, 318), (0.085, 0.05), 0.15, 1900, 8200, 2, 6, 0.8, hard)
    if note == 40: return snare((205, 370), (0.055, 0.035), 0.085, 2500, 9500, 3, 7, 0.6, hard)
    if note == 39:
        x = clap(1150, 0.0105, 0.10, 0.6, 0.9, hard, 4)
        return mix((x, 0), (plate(x, 0.45, 0.5, 700, 0.9), -10))
    if note == 37: return eq(sat(at(ring(0.2, 500, 560, 0.003, 0.012) + ring(0.2, 220, 240, 0.003, 0.012) + ring(0.2, 1000, 1100, 0.003, 0.01), -8), 10, 0.9), ("hp", 300))
    if note in (42, 44, 46, 49, 51, 57):
        art, pre, vl, sec, dec, low = {42: ("hihat_14/tc", "ht_tc", 7, 0.3, 0.05, 5200), 44: ("hihat_14/tc", "ht_tc", 4, 0.25, 0.028, 6000), 46: ("hihat_14/open", "ht_open", 6, 1.0, 0.24, 4800),
                                       49: ("crash_17/cr", "cr", 5, 3.2, 1.1, 1500), 57: ("crash_17/cr", "cr", 4, 2.6, 0.8, 1800), 51: ("ride_22/rd", "rd", 9, 2.0, 0.45, 2600)}[note]
        t = rusty(art, pre, vl, int(rng.integers(1, 4)), ("cl", "oh"))
        x = eq(mix((t["oh"], 0), (one(t["cl"]), -4)), ("hp", low), ("peak", 9000, 3, 0.8))
        x = crush(sat(at(pad(x, sec), -9), 8, 0.7), 8, 32000)
        return env(eq(x, ("lp", 15500)), dec * (0.75 + 0.25 * hard))
    if note in TOM_F: return tom(TOM_F[note] * 1.05, 1.75, 0.045, 0.18, 0.15, 5, 1.2, hard)
    if note == 56: return sat(at(cowbell(), -10), 4, 0.5)
    return None


def lofi(note, hard):
    vl = lambda top: max(1, round(top * (0.45 + 0.55 * hard)))
    rr = int(rng.integers(1, 4))
    if note in (36, 35):
        t = rusty("kick_24/kick", "k", vl(13), rr, ("kick", "oh"))
        x = eq(mix((t["kick"], 0), (one(t["oh"]), -8)), ("peak", 75, 4, 1.0), ("peak", 350, -5, 0.8))
        x = env(x, 0.16 if note == 36 else 0.3)
    elif note in (38, 40):
        art, pre = ("center", "sn_center") if note == 38 else ("rimshot", "sn_rims")
        t = rusty("snare_14/" + art, pre, vl(9 if note == 38 else 6), rr, ("top", "oh"))
        x = env(eq(mix((one(t["oh"]), 0), (t["top"], -2)), ("hp", 120), ("peak", 220, 4, 1)), 0.13)
    elif note == 39: x = clap(900, 0.013, 0.12, 0.3, 0.6, hard)
    elif note == 37:
        t = rusty("snare_14/sidestick", "sn_ss", vl(4), rr, ("top", "oh")); x = mix((one(t["oh"]), 0), (t["top"], -3))
    elif note in (42, 44, 46):
        t = rusty("hihat_14/" + ("open" if note == 46 else "tc"), "ht_open" if note == 46 else "ht_tc", vl(6), rr, ("oh",))
        x = env(eq(one(t["oh"]), ("hp", 900)), {42: 0.05, 44: 0.03, 46: 0.35}[note])
    elif note in TOM_F:
        k = {41: ("tom_18", "t18"), 43: ("tom_18", "t18"), 45: ("tom_15", "t15"), 47: ("tom_15", "t15"), 48: ("tom_14", "t14"), 50: ("tom_14", "t14")}[note]
        t = rusty(k[0] + "/center", k[1], vl(6), min(rr, 4), ("cl", "oh")); x = env(mix((t["cl"], 0), (one(t["oh"]), -4)), 0.3)
    elif note in (49, 57):
        t = rusty("crash_17/cr", "cr", 4, 1 if note == 49 else 2, ("oh",)); x = env(eq(one(t["oh"]), ("hp", 300)), 0.9)
    elif note == 51:
        t = rusty("ride_22/rd", "rd", vl(8), rr, ("oh",)); x = env(eq(one(t["oh"]), ("hp", 400)), 0.5)
    else:
        return None
    x = bd.pitched({"x": x}, -2 if note not in (49, 51, 57) else -1)["x"]
    x = crush(sat(at(x, -10), 9, 0.8), 10, 22050)
    dust = env(eq(rng.standard_normal((len(x), 1)) * 0.35, ("bp", 2500, 0, 0.4)), 0.25) * lin(-34)
    return eq(x + dust, ("lp", 6200, 0, 0.8), ("lp", 9000), ("low", 120, 2))


ELECTRO = {
    "tr808": dict(name="808", make=eight, notes=(36, 38, 42, 46, 39, 37, 40, 44, 35, 41, 43, 45, 47, 48, 50, 49, 51, 57, 56, 62, 63, 64, 70, 75), room=0.35),
    "trap": dict(name="트랩", make=trap, notes=(36, 38, 42, 46, 39, 37, 40, 44, 35, 41, 43, 45, 47, 48, 50, 49, 51, 57, 56), room=0.3),
    "house": dict(name="하우스", make=house, notes=(36, 38, 42, 46, 39, 37, 40, 44, 35, 41, 43, 45, 47, 48, 50, 49, 51, 57, 56), room=0.45),
    "lofi": dict(name="로파이", make=lofi, notes=(36, 38, 42, 46, 39, 37, 40, 44, 35, 41, 43, 45, 47, 48, 50, 49, 51, 57), room=0.4),
}
CREDIT = {"tr808": "Semanti Labs", "trap": "Semanti Labs · Big Rusty Drums · body_percussion (CC0)", "house": "Semanti Labs · Big Rusty Drums (CC0)", "lofi": "Semanti Labs · Big Rusty Drums (CC0)"}


def build(name):
    global rng
    kit = ELECTRO[name]
    rng = np.random.default_rng([ord(c) for c in name])
    w = Writer(os.path.join(OUT, name))
    pads = []
    for note in kit["notes"]:
        long = note in (49, 51, 57)
        turns = {36: 1, 35: 1, 42: 4, 44: 2, 38: 3, 40: 2, 39: 3, 37: 2, 70: 3}.get(note, 1)
        steps = [(127, 1.0)] if long or note in (56, 62, 63, 64, 70, 75) else [(60, 0.35), (100, 0.7), (127, 1.0)]
        layers = []
        for to, hard in steps:
            hits = []
            for _ in range(turns if to > 60 else max(1, turns - 1)):
                x = kit["make"](note, hard)
                level_to = LEVEL.get(note, -13)
                stereo = x.shape[1] == 2
                hits.append(finish(w, level_to, (None if stereo else x, x if stereo else None, dry_room(x, -9, kit["room"], 60 if note in (35, 36) else 220)), 3.2 if long else 2.2))
            layers.append({"to": to, "hits": hits})
        pads.append({"note": note, "name": N[note], "choke": 1 if note in (42, 44, 46) else 0, "ring": long, "pan": PAN.get(note, 0.0), "layers": layers})
    print("==", name)
    size = w.write(QUALITY)
    write_index(os.path.join(OUT, name), {"format": 1, "id": name, "name": kit["name"], "rate": RATE, "credit": CREDIT[name], "pads": pads})
    print(f"   모두 {size / 1e6:.2f} MB")


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("--src", required=True)
    a.add_argument("kits", nargs="*")
    args = a.parse_args()
    SRC = args.src
    for k in args.kits or list(ELECTRO):
        build(k)
