#!/usr/bin/env python3
"""앱에 들어가는 진짜 드럼 소리를 만든다 (resources/sounds/drums).

공개된 녹음(CC0 · CC-BY)에서 필요한 것만 받아 → 마이크를 섞고 다듬어 → 세기 층 · 돌려 치기로 묶어
킷마다 파일 넷으로 적는다:
  kit.json   어느 음이 어느 소리인지, 소리마다 자리(시작 · 길이)와 크기
  close.ogg  가까운 마이크 (모노: 킥 · 스네어 · 탐)
  over.ogg   위 마이크 (스테레오: 하이햇 · 심벌 · 타악기)
  room.ogg   방 소리 (스테레오, 앱의 '방' 손잡이로 섞는다)

쓰는 법: python3 tools/sounds/build_drums.py --src <저장소를 받아 둘 폴더> [킷 이름 …]
출처와 라이선스는 docs/SOUNDS.md.
"""
import argparse, collections, json, os, re, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import soundfile as sf
import sfzread
from dsp import *

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "resources", "sounds", "drums")
SOURCES = {
    "naked": "https://github.com/sfzinstruments/WilkinsonAudio.NakedDrums.git",
    "rusty": "https://github.com/sfzinstruments/karoryfer.big-rusty-drums.git",
    "virtuosity": "https://github.com/sfzinstruments/virtuosity_drums.git",
    "body": "https://github.com/sfzinstruments/body_percussion.git",
}
_repos, _regions = {}, {}


def repo(name, src):
    if name not in _repos:
        url = SOURCES[name]
        path = os.path.join(src, os.path.basename(url)[:-4])
        if not os.path.isdir(path):
            subprocess.run(["git", "clone", "-q", "--filter=blob:none", "--no-checkout", "--depth", "1", url, path], check=True)
        r = sfzread.Repo(path)
        r.fetch([f for f in r.files if f.endswith((".sfz", ".txt"))])
        _repos[name] = r
    return _repos[name]


def regions(name, src, sfz):
    if (name, sfz) not in _regions:
        _regions[name, sfz] = [x for x in sfzread.regions(repo(name, src), sfz) if x.get("path")]
    return _regions[name, sfz]


# ---------------------------------------------------------------- 한 번 친 소리들 고르기
def strikes(regs, mic, keep):
    """같은 순간의 마이크들을 묶는다 → [(낮은 세기, 높은 세기, 차례, {마이크: 파일})]"""
    out = collections.OrderedDict()
    for x in regs:
        if not keep(x):
            continue
        seq = int(float(x.get("seq_position", 1)))
        out.setdefault((x["lovel"], x["hivel"], seq), {}).setdefault(mic(x["path"]), x["path"])
    return [(k[0], k[1], k[2], v) for k, v in sorted(out.items())]


def choose(found, layers, turns):
    """세기 층 layers 개 × 돌려 치기 turns 개. 돌려 치기가 없는 녹음은 이웃한 세기에서 빌려 온다."""
    if not found:
        raise RuntimeError("소리를 찾지 못했다")
    vels = sorted({(a, b) for a, b, _, _ in found})
    by = {v: [t for a, b, _, t in found if (a, b) == v] for v in vels}
    result = []
    if max(len(t) for t in by.values()) >= 2 or len(vels) <= layers:
        idx = sorted({round(i) for i in np.linspace(0, len(vels) - 1, min(layers, len(vels)))}) if layers > 1 else [len(vels) - 1]
        for i in idx:
            result.append(by[vels[i]][:turns])
    else:
        flat = [by[v][0] for v in vels]
        for part in np.array_split(np.arange(len(flat)), layers):
            # 가장 센 층은 센 쪽에서, 나머지는 고르게
            want = np.unique(np.linspace(part[0], part[-1], min(turns, len(part))).round().astype(int))
            result.append([flat[i] for i in want])
    return result


class Take(dict):
    """마이크 이름 → 48 kHz 소리. 없는 마이크는 None."""
    def __init__(self, r, files):
        super().__init__()
        r.fetch(list(files.values()))
        for mic, path in files.items():
            x, sr = sf.read(os.path.join(r.path, path), always_2d=True, dtype="float64")
            self[mic] = resample(x[:, :2], sr)

    def __missing__(self, key):
        return None

    def tight(self, near):
        """때리기 전의 빈 곳을 모든 마이크에서 똑같이 잘라 낸다 (마이크 사이의 시간 차이는 그대로)"""
        lead = next((self[m] for m in near if self[m] is not None and peak(self[m]) > -60), None)
        if lead is not None:
            n = max(0, onset(lead) - int(0.0008 * RATE))
            for k in self:
                self[k] = self[k][n:]
        return self

    def flipped(self, on):
        """드러머가 보는 쪽으로: 하이햇이 왼쪽"""
        if on:
            for k in self:
                if self[k].shape[1] == 2:
                    self[k] = self[k][:, ::-1]
        return self


def pitched(take, semitones):
    if not semitones:
        return take
    ratio = 2 ** (semitones / 12)
    for k, x in take.items():
        n = int(len(x) / ratio)
        pos = np.arange(n) * ratio
        f = np.fft.rfft(x, axis=0)
        if ratio > 1:  # 접히지 않게 먼저 깎는다
            f[int(len(f) / ratio):] = 0
            x = np.fft.irfft(f, len(x), axis=0)
        i = np.clip(pos.astype(int), 1, len(x) - 3); t = (pos - pos.astype(int))[:, None]
        a, b, c, d = x[i - 1], x[i], x[i + 1], x[i + 2]
        take[k] = b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)))
    return take


# ---------------------------------------------------------------- 다듬는 법
def side(x):
    """스테레오에서 소리가 치우친 쪽 (-1 왼쪽 … 1 오른쪽)"""
    l, r = np.sqrt((x[:9600] ** 2).mean(axis=0) + 1e-18)
    return float(np.clip((r - l) / (r + l) * 2.0, -0.8, 0.8))


def calm(x, most=8.0, q=9.0):
    """꼬리에서 혼자 우는 음을 눌러 준다"""
    bands = [("peak", f, -min(most, d * 0.35), q) for f, d in resonances(x)]
    return eq(x, *bands) if bands else x


def glue(x, thr, ratio, attack, release, drive=0.0, blend=0.5, top=4.0):
    """눌러서 몸통을 앞으로 → 살짝 데우고 → 뾰족한 봉우리만 깎는다 (top = 때린 순간 크기보다 몇 dB 위까지 둘지)"""
    x = comp(at(x, -10), thr, ratio, attack, release)
    x = sat(at(x, -10), drive, blend)
    return clip(at(x, -10), -10 + top)


def room_mix(parts, *bands, squash=4.0):
    x = mix(*parts)
    x = eq(x, *bands)
    ref = level(x, 0.15)
    x = x * lin(-14 - ref)
    x = comp(x, -22, squash, 0.004, 0.14, makeup=0)
    return x * lin(ref + 14)  # 가까운 소리와의 크기 관계는 그대로


# ---- 스튜디오 (Naked Drums): 앞으로 나오고 밝은 요즘 소리
def studio(kind, t):
    if kind == "kick":
        c = mix((eq(t["Bottom"], ("hp", 32), ("peak", 330, -7, 0.9), ("peak", 4200, 5, 0.8), ("high", 9000, 3)), 0),
                (eq(t["TopOne"], ("hp", 28), ("lp", 170), ("peak", 62, 3, 1.2)), 1))
        c = glue(shape(c, 3, 0), -24, 4, 0.012, 0.09, 4, top=4)
        r = room_mix([(t["OH"], 6), (t["CloseRoom"], 0), (t["FarRooms"], 4), (t["MS"], -2)], ("hp", 45), ("peak", 420, -4, 1), ("high", 7000, 2))
        return c, None, (r, -13)
    if kind in ("snare", "snare2"):
        top = mix((t["TopOne"], 0), (t["TopTwo"], -5 if kind == "snare" else -2))
        c = mix((eq(top, ("hp", 85), ("peak", 205, 3, 1.0), ("peak", 480, -4, 1.1), ("peak", 5200, 4, 0.7), ("high", 9000, 3)), 0),
                (eq(t["Bottom"], ("hp", 260), ("high", 6000, 3)), -5))
        c = glue(shape(calm(c), 2, 1), -26, 4, 0.009, 0.1, 5, top=3.5)
        r = room_mix([(t["OH"], 0), (t["CloseRoom"], 0), (t["FarRooms"], 4), (t["MS"], -2)], ("hp", 130), ("peak", 520, -3, 1), ("high", 8000, 2.5), squash=5)
        return c, None, (r, -9)
    if kind == "side":
        c = mix((t["TopOne"], 0), (t["TopTwo"], -3), (t["Bottom"], -9))
        c = glue(eq(c, ("hp", 140), ("peak", 1900, 2, 0.8), ("high", 8000, 2)), -16, 3, 0.006, 0.08, 2)
        return c, None, (room_mix([(t["OH"], 0), (t["CloseRoom"], 0), (t["FarRooms"], 4)], ("hp", 160)), -9)
    if kind == "tom":
        c = eq(t["TopOne"], ("hp", 42), ("peak", 420, -7, 0.8), ("peak", 110, 2, 0.9), ("peak", 4500, 5, 0.8), ("high", 9000, 2))
        c = glue(shape(calm(c, 5), 3, -1), -22, 3, 0.012, 0.12, 3, top=4)
        r = room_mix([(t["OH"], 0), (t["CloseRoom"], -1), (t["FarRooms"], 4), (t["MidSide"], -3)], ("hp", 60), ("peak", 450, -4, 0.9), ("high", 7000, 2))
        return c, None, (r, -9)
    if kind in ("hat", "open", "pedal"):
        oh = eq(t["OH"], ("hp", 330), ("high", 11000, 1))
        parts = [(at(oh, -10), 0)]
        if t["HatMic"] is not None and peak(t["HatMic"]) > -60:
            parts.append((at(eq(t["HatMic"], ("hp", 420), ("peak", 800, -3, 1)), -10), -5, side(oh)))
        r = room_mix([(t["CloseRoom"], 0), (t["FarRooms"], 4), (t["MidSide"], 0)], ("hp", 300))
        return None, mix(*parts), (r, -13)
    # 심벌
    oh = eq(t["OH"], ("hp", 220), ("high", 10000, 1))
    parts = [(at(oh, -10), 0)]
    if t["RideMic"] is not None:
        parts.append((at(eq(t["RideMic"], ("hp", 350)), -10), -6, side(oh)))
    elif t["TopOne"] is not None:
        parts.append((at(eq(t["TopOne"], ("hp", 300)), -10), -9))
    r = room_mix([(t["CloseRoom"], 0), (t["FarRooms"], 4), (t["MidSide"], 0)], ("hp", 250), ("high", 9000, 1), squash=2.5)
    return None, comp(mix(*parts), -26, 2, 0.03, 0.4), (r, -12)


# ---- 빈티지 (Big Rusty Drums): 어둡고 두툼한 옛날 소리. 방 마이크가 없어 위 마이크에 방 울림을 더한다
def vintage(kind, t):
    def r(parts, low, amount, *bands):
        x = mix(*parts)
        x = mix((x, 0), (verb(pad(x, len(x) / RATE + 0.35), 1.25, 0.55, 0.45), -11))
        return (room_mix([(x, 0)], ("hp", low), ("peak", 420, -2, 1), ("high", 8500, -2), *bands, squash=5), amount)
    if kind == "kick":
        c = mix((eq(t["kick"], ("hp", 30), ("peak", 70, 3, 1.1), ("peak", 340, -7, 0.8), ("peak", 3200, 7, 0.8), ("high", 7000, 3)), 0), (eq(t["sn"], ("hp", 150)), -12))
        return glue(shape(c, 2, 1), -24, 4, 0.014, 0.11, 7, 0.6), None, r([(t["oh"], 0)], 40, -9)
    if kind in ("snare", "snare2"):
        c = mix((eq(t["top"], ("hp", 80), ("peak", 190, 3, 1.0), ("peak", 480, -5, 0.9), ("peak", 4200, 6, 0.7), ("high", 8000, 3)), 0), (eq(t["btm"], ("hp", 260), ("high", 6000, 3)), -4))
        return glue(shape(calm(c, 13, 6), 2, 2), -26, 4, 0.01, 0.12, 7, 0.6), None, r([(t["oh"], 0)], 110, -7)
    if kind == "side":
        c = mix((eq(t["top"], ("hp", 130), ("peak", 1700, 2, 0.8)), 0), (t["oh"], -8))
        return glue(one(c), -16, 3, 0.006, 0.08, 4, 0.5), None, r([(t["oh"], 0)], 160, -8)
    if kind == "tom":
        c = eq(t["cl"], ("hp", 40), ("peak", 95, 2, 0.9), ("peak", 400, -7, 0.8), ("peak", 3800, 6, 0.8), ("high", 8000, 2))
        return glue(shape(calm(c, 5), 2, 0), -22, 3, 0.012, 0.13, 6, 0.6), None, r([(t["oh"], 0)], 55, -8)
    if kind in ("hat", "open", "pedal"):
        oh = eq(t["oh"], ("hp", 280), ("high", 9000, -1))
        o = mix((at(oh, -10), 0), (at(eq(t["cl"], ("hp", 380)), -10), -4, side(oh)))
        return None, sat(o, 3, 0.5), r([(t["oh"], 0)], 280, -12)
    oh = eq(t["oh"], ("hp", 260), ("peak", 520, -5, 1.0), ("high", 9000, 1))
    o = mix((at(oh, -10), 0), (at(eq(t["cl"], ("hp", 300)), -10), -7, side(oh)))
    return None, comp(sat(o, 2, 0.5), -26, 1.7, 0.03, 0.4), r([(t["oh"], 0)], 220, -14)


# ---- 재즈 (Virtuosity Drums): 거의 손대지 않은 작은 방 소리
def jazz(kind, t):
    rm = lambda low, amount: (room_mix([(t["mid"], 0), (t["room"], 2)], ("hp", low), squash=2), amount)
    if kind == "kick":
        c = mix((eq(t["kickmic"], ("hp", 30), ("peak", 350, -3, 0.9), ("peak", 2800, 2, 0.8)), 0), (one(t["oh"]), -2))
        return glue(c, -16, 2, 0.02, 0.15, 1.5, 0.4), None, rm(40, -9)
    if kind in ("snare", "snare2", "side"):
        c = mix((eq(t["snaremic"], ("hp", 90), ("peak", 500, -2, 1.0), ("high", 8000, 2)), 0), (one(t["oh"]), -4))
        return glue(calm(c, 5), -16, 2, 0.012, 0.13, 1.5, 0.4), None, rm(110, -8)
    if kind == "tom":
        c = mix((eq(one(t["oh"]), ("hp", 60)), 0), (one(t["snaremic"]), -6))
        return glue(calm(c, 4), -16, 2, 0.015, 0.15, 1.5, 0.4), None, rm(55, -8)
    if kind in ("hat", "open", "pedal"):
        oh = eq(t["oh"], ("hp", 260))
        return None, mix((at(oh, -10), 0), (at(eq(t["snaremic"], ("hp", 500)), -10), -8, side(oh))), rm(250, -11)
    return None, at(eq(t["oh"], ("hp", 180)), -10), rm(200, -12)


def perc(kind, t):
    parts = [(at(eq(t["oh"], ("hp", 90)), -10), 0)] if t["oh"] is not None else []
    if t["close"] is not None:
        parts.append((at(eq(one(t["close"]), ("hp", 90)), -10), 1 if parts else 0, 0.0))
    o = mix(*parts)
    r = (room_mix([(t["room"], 0)], ("hp", 120), squash=2), -10) if t["room"] is not None else None
    return None, two(o), r


# ---------------------------------------------------------------- 킷
P = collections.namedtuple("P", "note name kind key layers turns longest level choke pitch pan only", defaults=(0, 0, 0.0, None))

TOMS = {41: 0.45, 43: 0.3, 45: 0.12, 47: -0.08, 48: -0.22, 50: -0.32}  # 드러머가 보는 자리 (높은 탐이 왼쪽)

KITS = {
    "studio": dict(
        name="스튜디오", source="naked", sfz="Wilkinson Audio/Naked Drums/Stereo/Naked Drums.sfz", make=studio, near=("TopOne", "HatMic", "RideMic", "OH"), flip=False,
        mic=lambda p: p.split("/")[-1].split("_")[0].lstrip("-"),
        keep=lambda x: x.get("group_label") != "Choke" and x.get("sw_last") in (None, "12"),
        credit="Naked Drums © Wilkinson Audio (CC BY 4.0)",
        pads=[
            P(36, "킥", "kick", 36, 5, 4, 0.9, -9), P(37, "림", "side", 37, 1, 3, 0.4, -17),
            P(38, "스네어", "snare", 38, 5, 4, 1.0, -10), P(40, "스네어 2", "snare2", 40, 4, 3, 1.0, -10),
            P(41, "낮은 탐", "tom", 41, 3, 2, 1.7, -12), P(43, "낮은 탐 2", "tom", 43, 3, 2, 1.6, -12),
            P(45, "가운데 탐", "tom", 45, 3, 2, 1.5, -12), P(47, "가운데 탐 2", "tom", 47, 3, 2, 1.4, -12),
            P(48, "높은 탐", "tom", 48, 3, 2, 1.3, -12), P(50, "높은 탐 2", "tom", 48, 2, 2, 1.2, -12, pitch=3),
            P(42, "닫힌 하이햇", "hat", 42, 3, 4, 0.5, -22, choke=1), P(44, "발 하이햇", "pedal", 44, 1, 3, 0.4, -30, choke=1),
            P(46, "열린 하이햇", "open", 49, 3, 2, 2.6, -20.5, choke=1),
            P(49, "크래시", "cymbal", 55, 3, 1, 4.2, -17), P(57, "크래시 2", "cymbal", 57, 2, 1, 4.2, -17),
            P(51, "라이드", "cymbal", 51, 3, 2, 3.2, -23.5), P(53, "라이드 벨", "cymbal", 53, 1, 2, 3.2, -22),
            P(52, "차이나", "cymbal", 52, 2, 1, 2.6, -18), P(55, "스플래시", "cymbal", 54, 1, 2, 1.8, -20),
        ]),
    "vintage": dict(
        name="빈티지", source="rusty", sfz="Programs/02-basic.sfz", make=vintage, near=("kick", "top", "cl", "oh"), flip=True,
        mic=lambda p: p.split("/")[-2], keep=lambda x: True,
        credit="Big Rusty Drums · Karoryfer Samples (CC0)",
        pads=[
            P(36, "킥", "kick", 36, 5, 3, 1.0, -9), P(37, "림", "side", 37, 2, 3, 0.4, -17),
            P(38, "스네어", "snare", 38, 5, 4, 1.0, -10), P(40, "림 샷", "snare2", 40, 3, 3, 1.0, -9.5),
            P(41, "낮은 탐", "tom", 43, 3, 2, 1.7, -12, pitch=-2), P(43, "낮은 탐 2", "tom", 43, 3, 2, 1.6, -12),
            P(45, "가운데 탐", "tom", 45, 3, 2, 1.5, -12), P(47, "가운데 탐 2", "tom", 47, 3, 2, 1.3, -12),
            P(48, "높은 탐", "tom", 47, 3, 2, 1.2, -12, pitch=2), P(50, "높은 탐 2", "tom", 47, 2, 2, 1.1, -12, pitch=4),
            P(42, "닫힌 하이햇", "hat", 42, 4, 4, 0.5, -22, choke=1), P(44, "발 하이햇", "pedal", 44, 2, 2, 0.4, -30, choke=1),
            P(46, "열린 하이햇", "open", 46, 3, 2, 2.4, -20.5, choke=1, only="hihat_14/open/"),
            P(49, "크래시", "cymbal", 49, 3, 1, 4.2, -17), P(57, "크래시 2", "cymbal", 49, 2, 1, 3.8, -17, pitch=2),
            P(51, "라이드", "cymbal", 51, 4, 2, 3.0, -23.5), P(53, "라이드 벨", "cymbal", 53, 2, 1, 3.0, -22),
        ]),
    "jazz": dict(
        name="재즈", source="virtuosity", sfz="Programs/02-full-kit.sfz", make=jazz, near=("kickmic", "snaremic", "oh"), flip=True,
        mic=lambda p: p.split("/")[1], keep=lambda x: "snareoff" not in x["path"] and "/perc/" not in x["path"],
        credit="Virtuosity Drums · Versilian Studios · Karoryfer Samples (CC0)",
        pads=[
            P(36, "킥", "kick", 36, 4, 3, 1.0, -11), P(37, "림", "side", 37, 3, 2, 0.5, -18, only="stickshot"),
            P(38, "스네어", "snare", 38, 5, 4, 1.0, -11), P(40, "림 샷", "snare2", 40, 3, 3, 1.0, -10),
            P(41, "낮은 탐", "tom", 41, 3, 2, 1.8, -13, pitch=-2), P(43, "낮은 탐 2", "tom", 41, 3, 2, 1.7, -13),
            P(45, "가운데 탐", "tom", 41, 2, 2, 1.5, -13, pitch=3), P(47, "가운데 탐 2", "tom", 48, 2, 2, 1.4, -13, pitch=-2),
            P(48, "높은 탐", "tom", 48, 3, 2, 1.3, -13), P(50, "높은 탐 2", "tom", 48, 2, 2, 1.2, -13, pitch=3),
            P(42, "닫힌 하이햇", "hat", 42, 4, 3, 0.6, -22, choke=1, only="hh_closed"), P(44, "발 하이햇", "pedal", 44, 2, 2, 0.5, -28, choke=1),
            P(46, "열린 하이햇", "open", 42, 3, 2, 2.4, -22, choke=1, only="hh_open"),
            P(49, "크래시", "cymbal", 49, 2, 1, 4.2, -18), P(57, "시즐", "cymbal", 57, 2, 1, 4.2, -19),
            P(51, "라이드", "cymbal", 51, 3, 3, 3.4, -23), P(53, "라이드 벨", "cymbal", 53, 2, 1, 3.4, -21),
            P(59, "라이드 2", "cymbal", 59, 2, 2, 3.0, -23),
        ]),
    "perc": dict(
        name="타악기", source="virtuosity", sfz="Programs/02-full-kit.sfz", make=perc, near=("close", "oh"), flip=False,
        mic=lambda p: p.split("/")[2] if "/perc/" in p else "", keep=lambda x: "/perc/" in x["path"],
        credit="Virtuosity Drums · VCSL · Versilian Studios (CC0)",
        pads=[
            P(54, "탬버린", "perc", 54, 1, 4, 0.7, -22), P(56, "카우벨", "perc", 56, 2, 2, 0.8, -19),
            P(58, "비브라슬랩", "perc", 58, 1, 1, 1.8, -20),
            P(60, "높은 봉고", "perc", 60, 2, 3, 0.6, -17), P(61, "낮은 봉고", "perc", 61, 2, 3, 0.8, -17),
            P(62, "막은 콩가", "perc", 62, 2, 2, 0.6, -17), P(63, "높은 콩가", "perc", 63, 2, 3, 1.0, -16),
            P(64, "낮은 콩가", "perc", 64, 2, 3, 1.1, -16), P(65, "높은 팀발레", "perc", 65, 2, 2, 1.2, -16),
            P(66, "낮은 팀발레", "perc", 66, 2, 2, 1.3, -16), P(67, "높은 아고고", "perc", 67, 2, 1, 0.9, -20),
            P(68, "낮은 아고고", "perc", 68, 2, 1, 1.0, -20), P(69, "카바사", "perc", 69, 1, 3, 0.5, -25),
            P(70, "셰이커", "perc", 70, 1, 4, 0.4, -26), P(71, "짧은 호루라기", "perc", 71, 1, 1, 0.7, -22),
            P(72, "긴 호루라기", "perc", 72, 1, 1, 1.4, -22), P(73, "짧은 귀로", "perc", 74, 1, 2, 0.5, -22),
            P(74, "긴 귀로", "perc", 73, 1, 2, 1.0, -22), P(75, "클라베", "perc", 75, 2, 2, 0.5, -20),
            P(76, "높은 우드블록", "perc", 76, 2, 2, 0.5, -19), P(77, "낮은 우드블록", "perc", 77, 2, 2, 0.6, -19),
            P(78, "막은 쿠이카", "perc", 78, 1, 1, 0.6, -20), P(79, "열린 쿠이카", "perc", 79, 1, 1, 0.8, -20),
            P(80, "막은 트라이앵글", "perc", 80, 1, 2, 0.6, -25, choke=2), P(81, "트라이앵글", "perc", 81, 2, 1, 3.0, -25, choke=2),
            P(83, "징글벨", "perc", 83, 1, 2, 1.0, -23), P(84, "윈드 차임", "perc", 84, 1, 1, 3.5, -22),
        ]),
}


# ---------------------------------------------------------------- 적기
class Writer:
    def __init__(self, folder):
        self.folder, self.rows = folder, {"close": [], "over": [], "room": []}
        self.at = {k: 0 for k in self.rows}

    def add(self, where, x, longest, gain_ref):
        """소리 하나를 적고 [시작, 길이, 크기] 를 돌려준다. 저장은 봉우리 -1 dB 로 키워서 (작은 소리도 잡음 없이)."""
        x = one(x) if where == "close" else two(x)
        # 꼬리: 봉우리보다 58 dB 작아지면 자르고 부드럽게 끝낸다
        env = np.sqrt(np.convolve((x ** 2).mean(axis=1), np.ones(960) / 960, "same"))
        loud = np.nonzero(env > env.max() * lin(-58))[0]
        n = min(len(x), int(longest * RATE), (int(loud[-1]) if len(loud) else 0) + 960)
        x = fade_out(x[:n], min(n * 0.45, 1.6 * RATE) / RATE)
        g = np.abs(x).max() / lin(-1.0)
        start = self.at[where]
        gap = np.zeros((512, x.shape[1]))
        self.rows[where] += [x / g, gap]
        self.at[where] += n + 512
        return [start, n, float(f"{g * gain_ref:.6g}")]

    def write(self, quality):
        os.makedirs(self.folder, exist_ok=True)
        size = 0
        for k, rows in self.rows.items():
            path = os.path.join(self.folder, k + ".ogg")
            if os.path.exists(path):
                os.remove(path)
            if not rows:
                continue
            x = np.vstack(rows)
            with sf.SoundFile(path, "w", RATE, x.shape[1], format="OGG", subtype="VORBIS", compression_level=1.0 - quality[k]) as f:
                for i in range(0, len(x), 8192):
                    f.write(x[i: i + 8192])
            size += os.path.getsize(path)
            print(f"   {k}: {len(x) / RATE:.1f} 초, {os.path.getsize(path) / 1e6:.2f} MB")
        return size


QUALITY = {"close": 0.5, "over": 0.45, "room": 0.3}


def write_index(folder, index):
    with open(os.path.join(folder, "kit.json"), "w", encoding="utf-8") as f:
        text = json.dumps(index, ensure_ascii=False, separators=(",", ":"))
        f.write(text.replace('{"note"', '\n{"note"') + "\n")


def finish(w, target, made, longest):
    """(가까운, 위, (방, 방 크기)) → 색인 한 줄. target = 세기 127 에서 때린 순간의 크기 (dB)."""
    c, o, r = made
    main = c if c is not None else o
    ref = lin(target - level(main))
    hit = {}
    if c is not None:
        hit["c"] = w.add("close", c, longest, ref)
    if o is not None:
        hit["o"] = w.add("over", o, longest, ref)
    if r is not None:
        x, amount = r
        # 방 소리: 때린 순간이 본 소리보다 amount dB 작게 (방 손잡이가 1 일 때)
        ref2 = lin(target + amount - level(x, 0.12))
        hit["r"] = w.add("room", x, min(longest, 2.6), ref2)
    return hit


def clap(w, src, layers=((0.6, 3), (1.0, 4))):
    """손뼉: 몸 타악기 녹음의 손뼉 몇 개를 조금씩 어긋나게 겹쳐 여럿이 치는 것처럼"""
    r = repo("body", src)
    files = sorted(f for f in r.files if re.search(r"/handclap_vl\d+_rr\d+\.wav$", f))
    takes = [resample(*sf.read(os.path.join(r.path, f), always_2d=True)) for f in (r.fetch(files) or files)]
    rng = np.random.default_rng(39)
    result = []
    for (hard, turns), to in zip(layers, (70, 127)):
        hits = []
        for _ in range(turns):
            picks = rng.choice(len(takes), 5, replace=False)
            parts = []
            for i, p in enumerate(picks):
                d = int(RATE * (0.0 if i == 0 else rng.uniform(0.003, 0.022)))
                x = at(eq(one(takes[p]), ("hp", 350), ("peak", 1300, 3, 0.7), ("high", 7000, 2)), -10)
                parts.append((np.vstack([np.zeros((d, 1)), x]), -abs(rng.normal(0, 2.5)), rng.uniform(-0.7, 0.7)))
            x = sat(at(mix(*parts), -10), 4 * hard, 0.5)
            room = verb(pad(x, 0.9), 1.1, 0.5, 0.35)
            hits.append(finish(w, -15, (None, x, (eq(room, ("hp", 300)), -9)), 0.6))
        result.append({"to": to, "hits": hits})
    return result


def build(name, src):
    kit = KITS[name]
    print("==", name)
    r = repo(kit["source"], src)
    regs = regions(kit["source"], src, kit["sfz"])
    folder = os.path.join(OUT, name)
    w = Writer(folder)
    pads = []
    # 자주 쓰는 소리부터 적는다: 앱이 앞에서부터 읽어 킥 · 스네어 · 하이햇이 먼저 난다
    for p in sorted(kit["pads"], key=lambda p: [36, 38, 42, 46, 37, 44, 40, 49, 51].index(p.note) if p.note in (36, 38, 42, 46, 37, 44, 40, 49, 51) else 20 + p.note):
        found = strikes(regs, kit["mic"], lambda x: x.get("lokey") == p.key and kit["keep"](x) and (p.only is None or p.only in x["path"]))
        chosen = choose(found, p.layers, p.turns)
        r.fetch([f for layer in chosen for t in layer for f in t.values()])
        layers = []
        for i, layer in enumerate(chosen):
            hits = []
            for t in layer:
                made = kit["make"](p.kind, pitched(Take(r, t).tight(kit["near"]).flipped(kit["flip"]), p.pitch))
                hits.append(finish(w, p.level, made, p.longest))
            layers.append({"to": round(127 * (i + 1) / len(chosen)), "hits": hits})
        pads.append({"note": p.note, "name": p.name, "choke": p.choke, "ring": p.kind in ("cymbal",), "pan": TOMS.get(p.note, 0.0) if p.kind == "tom" else p.pan, "layers": layers})
        print("  ", p.note, p.name, [len(l["hits"]) for l in layers], flush=True)
        if name != "perc" and p.note == 38:
            pads.append({"note": 39, "name": "손뼉", "choke": 0, "ring": False, "pan": 0.0, "layers": clap(w, src)})
    size = w.write(QUALITY)
    write_index(folder, {"format": 1, "id": name, "name": kit["name"], "rate": RATE, "credit": kit["credit"], "pads": pads})
    print(f"   모두 {size / 1e6:.2f} MB")


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("--src", required=True)
    a.add_argument("kits", nargs="*")
    args = a.parse_args()
    for k in args.kits or list(KITS):
        build(k, args.src)
