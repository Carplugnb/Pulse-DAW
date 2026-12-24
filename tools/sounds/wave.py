#!/usr/bin/env python3
"""Pulse Wave 의 공장 프리셋 resources/sounds/wave.json 을 만든다.

  python3 tools/sounds/wave.py            목록을 적는다 (음량은 앞에 재 둔 wave_levels.json 으로)
  python3 tools/sounds/wave.py level <wave>   build_wave.sh 로 만든 프로그램으로 모든 소리를 재서 크기를 맞춘다

손잡이의 이름 · 범위는 src/plugins/wave/Params.h. 모듈레이션의 양은 손잡이 전체 폭의 비율이다:
밝기(f1_cut)는 0.1 이 한 옥타브, 전체 음높이(tune)는 0.0125 가 30 센트, 음높이(a_semi)는 0.333 이 두 옥타브."""
import json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")
OUT = os.path.join(ROOT, "resources", "sounds", "wave.json")
LEVELS = os.path.join(HERE, "wave_levels.json")

# 필터 · 비틀기 · LFO 모양 · 박자의 번호
OFF, LP12, LP24, LADDER, HP12, HP24, BP, NOTCH, COMB, COMBI, VOWEL, PHASER = range(12)
NONE, SYNC, BEND, SQUEEZE, LEAN, MIRROR, STEP, FM, RING, AM = range(10)
SINE, TRI, UP, DOWN, SQUARE, HOLD, DRIFT, DRAWN = range(8)
HZ, BAR8, BAR4, BAR2, BAR, HALF, HALFT, Q, QD, QT, E8, E8D, E8T, S16, S16T, T32 = range(16)
NOTE, FREE, ONCE = range(3)
POLY, MONO, LEGATO = range(3)
F1, F2, BOTH, DIRECT = range(4)
WARM, TUBE, HARD, FOLD, CRUSH, FUZZ = range(6)
ROOM, CHAMBER, HALL, CATHEDRAL, PLATE = range(5)
# "basic" 표의 자리
SIN, TRIANGLE, SAW, SQR = 0.0, 0.3334, 0.6667, 1.0

presets = []


def P(name, category, a="basic", b="basic", links=(), macros=(), draw=None, **k):
    """macros: (이름, [(손잡이, 양), …]) 넷까지"""
    all_links = [list(x) for x in links]
    names = []
    for i, (title, targets) in enumerate(macros):
        names.append(title)
        all_links += [[f"m{i + 1}", t, amount] for t, amount in targets]
    p = {"name": name, "category": category, "a": a, "b": b, "k": k, "links": all_links, "macros": names}
    if draw:
        p["draw"] = {str(n): " ".join(f"{x:g},{y:g}" for x, y in pts) for n, pts in draw.items()}
    presets.append(p)


def bright(amount=0.3): return ("밝게", [("f1_cut", amount)])
def space(reverb=0.55, delay=0.0): return ("공간", [("reverb_mix", reverb)] + ([("delay_mix", delay)] if delay else []))
def dirt(amount=0.5): return ("거칠게", [("drive", amount)])
def wide(a=0.2, b=0.2): return ("넓게", [("a_detune", a), ("b_detune", b)])
def press(amount=0.6): return ("꽉 차게", [("squash", amount)])
def gate(pattern, soft=0.02):
    """열여섯 칸 문: x 는 열림, . 는 닫힘 → LFO 그림"""
    n, out = len(pattern), []
    for i, c in enumerate(pattern):
        y = {"x": 1.0, "o": 0.2, ".": -1.0}[c]
        out += [(i / n + (soft / n if i else 0), y), ((i + 1) / n - soft / n, y)]
    return out


VIBRATO = [("lfo1", "tune", 0.0125)]
VIB = dict(l1_rate=5.4, l1_rise=0.5)

# ------------------------------------------------------------------ 리드
C = "리드"
P("슈퍼소우 리드", C, links=[("env2", "f1_cut", 0.12), ("velocity", "f1_cut", 0.08)], macros=[bright(0.12), wide(), space(0.4, 0.25), press()],
  a_pos=SAW, a_voices=9, a_detune=21, a_blend=0.82, a_spread=0.95, a_level=0.8, b_on=1, b_pos=SAW, b_semi=12, b_voices=7, b_detune=17, b_blend=0.8, b_spread=0.8, b_level=0.5,
  sub_level=0.3, sub_shape=3, f1_kind=LP12, f1_cut=7800, f1_reso=0.05, e1_d=0.5, e1_s=0.85, e1_r=0.18, e2_d=0.35, chorus_mix=0.12, delay_mix=0.12, delay_time=E8D, delay_feedback=0.3,
  reverb_kind=PLATE, reverb_decay=1.8, reverb_mix=0.2, eq_low=-2, eq_high=1.5)
P("페스티벌 리드", C, a="saw-stack", links=[("env2", "f1_cut", 0.1), ("env3", "tune", -0.12)], macros=[bright(0.1), wide(), space(0.4, 0.25), press()],
  a_pos=0.35, a_voices=11, a_detune=26, a_blend=0.85, a_spread=1, b_on=1, b_pos=SAW, b_semi=-12, b_voices=5, b_detune=14, b_level=0.55, f1_kind=LP24, f1_cut=11000, noise_level=0.16, noise_tone=0.95, noise_route=DIRECT,
  e1_s=0.9, e1_r=0.22, e2_d=0.25, e3_d=0.05, squash=0.3, delay_mix=0.14, delay_time=E8D, reverb_kind=HALL, reverb_decay=2.4, reverb_mix=0.24, eq_low=-3, eq_high=2)
P("하드 리드", C, a="sync-saw", links=[("env2", "a_pos", 0.5), ("env2", "f1_cut", 0.15)] + VIBRATO, macros=[("날카롭게", [("a_pos", 0.45)]), bright(0.12), space(0.35, 0.3), dirt(0.4)],
  a_pos=0.18, a_voices=3, a_detune=10, a_spread=0.5, b_on=1, b_pos=SAW, b_semi=-12, b_level=0.5, f1_kind=LADDER, f1_cut=5200, f1_reso=0.18, f1_drive=6, e2_d=0.45, e2_s=0.25, e1_s=0.9, e1_r=0.12,
  mode=LEGATO, glide=0.05, drive=0.32, drive_kind=TUBE, delay_mix=0.16, delay_time=E8D, reverb_mix=0.14, reverb_decay=1.4, **VIB)
P("네모 리드", C, a="pulse", links=[("lfo2", "a_pos", 0.18)] + VIBRATO, macros=[bright(0.15), ("코맹맹이", [("a_pos", 0.5)]), space(0.4, 0.3), dirt()],
  a_pos=0.12, a_voices=2, a_detune=7, a_spread=0.4, sub_level=0.35, sub_shape=3, f1_kind=LP24, f1_cut=5200, f1_reso=0.12, e1_s=0.85, e1_r=0.1, mode=LEGATO, glide=0.04, l2_rate=0.35, l2_mode=FREE, delay_mix=0.12, reverb_mix=0.14, **VIB)
P("휘파람", C, links=VIBRATO + [("velocity", "noise_level", 0.1)], macros=[("숨소리", [("noise_level", 0.4)]), ("비브라토", [("l1_rate", 0.1)]), space(0.45, 0.25), bright(0.1)],
  a_pos=0.02, a_level=0.85, noise_level=0.2, noise_tone=0.55, noise_route=F2, f2_kind=BP, f2_cut=2400, f2_reso=0.35, f2_key=1, filter_order=1, f1_cut=9000, e1_a=0.05, e1_s=1, e1_r=0.14, mode=LEGATO, glide=0.07, reverb_mix=0.28, reverb_decay=2.4, delay_mix=0.1, **VIB)
P("트랜스 게이트", C, links=[("lfo2", "a_level", 0.5), ("lfo2", "b_level", 0.4), ("env2", "f1_cut", 0.15)], macros=[bright(0.15), wide(), space(0.4, 0.3), press()], draw={2: gate("x.xx.xx.x.xx.xx.")},
  a_pos=SAW, a_voices=9, a_detune=20, a_spread=0.95, a_level=0.42, b_on=1, b_pos=SAW, b_semi=12, b_voices=5, b_detune=14, b_level=0.34, l2_shape=DRAWN, l2_sync=BAR, l2_mode=FREE,
  f1_cut=6500, f1_kind=LP24, e1_s=1, e1_r=0.25, delay_mix=0.24, delay_time=E8D, reverb_mix=0.28, reverb_kind=HALL, reverb_decay=2.6)
P("레이브 후버", C, a="hoover", b="hoover", links=[("lfo1", "a_pos", 0.35), ("lfo1", "b_pos", -0.35), ("env3", "tune", -0.33)], macros=[bright(0.12), wide(0.15, 0.15), space(0.4), dirt(0.4)],
  a_pos=0.4, a_voices=5, a_detune=24, a_spread=0.9, b_on=1, b_pos=0.5, b_semi=-12, b_voices=3, b_detune=18, b_level=0.6, l1_rate=0.6, l1_mode=FREE, f1_kind=LP12, f1_cut=6200, e3_d=0.18, e1_s=0.95, e1_r=0.16, mode=LEGATO, glide=0.09, chorus_mix=0.4, chorus_rate=0.7, drive=0.2, reverb_mix=0.2)
P("태평소 리드", C, a="double-reed", links=VIBRATO + [("env3", "tune", -0.05), ("velocity", "a_pos", 0.4)], macros=[("세게", [("a_pos", 0.5), ("f1_cut", 0.1)]), ("농현", [("l1_rate", 0.05), ("bend", 0.0)]), space(0.45), dirt(0.3)],
  a_pos=0.35, a_voices=2, a_detune=6, a_spread=0.3, noise_level=0.1, noise_kind=4, f1_kind=LP12, f1_cut=6800, e1_a=0.018, e1_s=0.95, e1_r=0.08, e3_d=0.09, mode=LEGATO, glide=0.06, bend=3, drive=0.12, reverb_kind=CHAMBER, reverb_mix=0.18, l1_rate=5.8, l1_rise=0.35)
P("레트로 싱크 리드", C, a="sync-square", links=[("env2", "a_pos", 0.6)] + VIBRATO, macros=[("싱크", [("a_pos", 0.4)]), bright(0.15), space(0.4, 0.3), dirt()],
  a_pos=0.1, a_voices=2, a_detune=8, f1_kind=LADDER, f1_cut=4200, f1_reso=0.2, e2_a=0.01, e2_d=0.8, e1_s=0.9, mode=LEGATO, glide=0.05, chorus_mix=0.2, delay_mix=0.18, delay_time=E8, reverb_mix=0.12, **VIB)
P("8비트 리드", C, a="chip", links=[("lfo1", "tune", 0.015)], macros=[("파형", [("a_pos", 0.5)]), ("비트 줄이기", [("drive", 0.7)]), space(0.3, 0.4), ("비브라토", [("l1_rate", 0.12)])],
  a_pos=0.5, f1_kind=OFF, e1_a=0, e1_d=0.12, e1_s=0.7, e1_r=0.03, mode=MONO, l1_rate=6.5, l1_rise=0.3, drive_kind=CRUSH, drift=0)
P("보컬 찹 리드", C, a="vowels", links=[("env2", "a_pos", -0.35), ("lfo2", "a_pos", 0.12)] + VIBRATO, macros=[("모음", [("a_pos", 0.6)]), bright(0.1), space(0.45, 0.35), press()],
  a_pos=0.45, a_voices=4, a_detune=14, a_spread=0.7, b_on=1, b_pos=TRIANGLE, b_level=0.35, f1_kind=LP12, f1_cut=7500, e2_d=0.16, e1_a=0.004, e1_d=0.6, e1_s=0.7, e1_r=0.1, l2_rate=0.8, mode=LEGATO, glide=0.08, squash=0.3, delay_mix=0.2, delay_time=E8D, reverb_mix=0.24, **VIB)
P("하이퍼 리드", C, a="saw-square", b="fold", links=[("env3", "tune", 0.5), ("env2", "f1_cut", 0.12)], macros=[("삐끗", [("e3_d", 0.25)]), bright(0.12), space(0.3, 0.35), press(0.5)],
  a_pos=0.3, a_voices=7, a_detune=24, a_spread=0.9, b_on=1, b_pos=0.3, b_semi=12, b_level=0.35, f1_kind=LP12, f1_cut=9500, e3_d=0.035, e1_s=0.8, e1_r=0.07, squash=0.55, drive=0.25, drive_kind=HARD, delay_mix=0.12, reverb_mix=0.14, eq_high=2)
P("부드러운 레가토", C, links=VIBRATO + [("velocity", "f1_cut", 0.15)], macros=[bright(0.25), ("비브라토", [("l1_rate", 0.08)]), space(0.5, 0.3), dirt(0.3)],
  a_pos=0.42, a_voices=2, a_detune=6, sub_level=0.3, f1_kind=LADDER, f1_cut=1900, f1_reso=0.12, f1_key=0.5, e1_a=0.02, e1_s=0.9, e1_r=0.22, mode=LEGATO, glide=0.09, chorus_mix=0.18, delay_mix=0.16, delay_time=E8D, reverb_mix=0.26, **VIB)
P("전자 기타 닮은 리드", C, a="warm-saw", links=VIBRATO + [("velocity", "f1_cut", 0.1)], macros=[dirt(0.35), bright(0.15), space(0.35, 0.35), ("울음", [("f2_mix", 0.8)])],
  a_pos=0.5, a_voices=2, a_detune=4, a_spread=0.2, f1_kind=LP24, f1_cut=3200, f2_kind=BP, f2_cut=1500, f2_reso=0.35, f2_mix=0.15, e1_a=0.004, e1_d=2.5, e1_s=0.6, e1_r=0.12, mode=LEGATO, glide=0.045, drive=0.6, drive_kind=FUZZ, drive_tone=0.72, delay_mix=0.2, delay_time=Q, reverb_mix=0.16, **VIB)

# ------------------------------------------------------------------ 플럭
C = "플럭"
P("슈퍼소우 플럭", C, links=[("env2", "f1_cut", 0.34), ("velocity", "f1_cut", 0.12)], macros=[bright(0.25), ("길게", [("e1_d", 0.35), ("e2_d", 0.35)]), space(0.45, 0.35), wide()],
  a_pos=SAW, a_voices=7, a_detune=18, a_spread=0.9, b_on=1, b_pos=SAW, b_semi=12, b_voices=5, b_detune=14, b_level=0.45, f1_kind=LP24, f1_cut=700, f1_reso=0.12, f1_key=0.3, e1_a=0.001, e1_d=0.55, e1_s=0, e1_r=0.3, e2_a=0, e2_d=0.28,
  delay_mix=0.2, delay_time=E8D, reverb_mix=0.24, reverb_kind=PLATE, reverb_decay=1.8)
P("퓨처 플럭", C, a="saw-square", b="digital-vox", links=[("env2", "f1_cut", 0.3), ("env3", "tune", 0.5), ("velocity", "f1_cut", 0.1)], macros=[bright(0.2), ("길게", [("e1_d", 0.35), ("e2_d", 0.3)]), space(0.45, 0.35), press()],
  a_pos=0.35, a_voices=5, a_detune=16, a_spread=0.9, b_on=1, b_pos=0.4, b_semi=12, b_level=0.5, b_voices=2, f1_kind=LP24, f1_cut=1100, f1_reso=0.15, e1_a=0.001, e1_d=0.45, e1_s=0, e1_r=0.25, e2_d=0.2, e3_d=0.02, squash=0.35, delay_mix=0.2, delay_time=E8D, reverb_mix=0.26)
P("트로피컬 플럭", C, a="organ", links=[("env2", "f1_cut", 0.22), ("env2", "a_pos", 0.25)], macros=[bright(0.2), ("길게", [("e1_d", 0.35)]), space(0.5, 0.35), ("통통", [("e3_d", 0.15)])],
  a_pos=0.2, a_voices=3, a_detune=9, a_spread=0.7, b_on=1, b_pos=0.05, b_semi=12, b_level=0.45, f1_kind=LP12, f1_cut=1600, e1_a=0.001, e1_d=0.4, e1_s=0, e1_r=0.25, e2_d=0.12, chorus_mix=0.2, delay_mix=0.22, delay_time=E8D, reverb_mix=0.26)
P("톡톡 뮤트", C, links=[("env2", "f1_cut", 0.3)], macros=[bright(0.25), ("길게", [("e1_d", 0.3), ("e2_d", 0.3)]), space(0.45, 0.35), dirt()],
  a_pos=SAW, a_voices=2, a_detune=7, sub_level=0.35, f1_kind=LADDER, f1_cut=420, f1_reso=0.3, f1_key=0.4, e1_a=0.001, e1_d=0.22, e1_s=0, e1_r=0.12, e2_d=0.07, delay_mix=0.2, delay_time=E8D, reverb_mix=0.16)
P("FM 플럭", C, a="fm-2", links=[("env2", "a_pos", 0.6), ("velocity", "a_pos", 0.2)], macros=[("쇳소리", [("a_pos", 0.35)]), ("길게", [("e1_d", 0.35), ("e2_d", 0.25)]), space(0.5, 0.35), wide(0.2, 0)],
  a_pos=0.06, a_voices=2, a_detune=6, a_spread=0.6, f1_cut=12000, e1_a=0.001, e1_d=0.7, e1_s=0, e1_r=0.4, e2_d=0.14, chorus_mix=0.18, delay_mix=0.2, reverb_mix=0.26)
P("유리 플럭", C, a="glass", b="bell", links=[("env2", "a_pos", 0.4)], macros=[("반짝", [("b_level", 0.4)]), ("길게", [("e1_d", 0.3)]), space(0.5, 0.35), wide(0.15, 0.15)],
  a_pos=0.2, a_voices=2, a_detune=5, a_spread=0.8, b_on=1, b_pos=0.2, b_semi=12, b_level=0.3, f1_cut=14000, e1_a=0.001, e1_d=0.9, e1_s=0, e1_r=0.7, e2_d=0.1, delay_mix=0.22, delay_time=E8D, reverb_mix=0.34, reverb_decay=3)
P("줄 뜯기 (가야금 닮은)", C, a="pluck", links=[("env2", "f1_cut", 0.25), ("env3", "tune", 0.02), ("velocity", "f1_cut", 0.15)], macros=[bright(0.2), ("뜯는 자리", [("a_pos", 0.5)]), space(0.45), ("길게", [("e1_d", 0.3)])],
  a_pos=0.55, a_level=0.8, noise_level=0.22, noise_tone=0.5, noise_route=F2, f2_kind=COMB, f2_cut=262, f2_key=1, f2_reso=0.75, filter_order=1, f1_kind=LP12, f1_cut=1500, f1_key=0.5, e1_a=0, e1_d=1.4, e1_s=0, e1_r=0.5, e2_d=0.3, e3_d=0.05, bend=3, reverb_kind=CHAMBER, reverb_mix=0.18)
P("귀여운 플럭", C, a="chip", b="bell", links=[("env2", "f1_cut", 0.2), ("env3", "tune", 0.5)], macros=[bright(0.15), ("반짝", [("b_level", 0.4)]), space(0.45, 0.35), press()],
  a_pos=1, a_level=0.6, b_on=1, b_pos=0.35, b_semi=24, b_level=0.35, f1_kind=LP24, f1_cut=2600, e1_a=0.001, e1_d=0.35, e1_s=0, e1_r=0.2, e2_d=0.1, e3_d=0.012, chorus_mix=0.2, delay_mix=0.2, delay_time=E8, reverb_mix=0.22)
P("개러지 오르간 스탭", C, a="organ", links=[("env2", "a_pos", 0.3), ("env2", "f1_cut", 0.15)], macros=[bright(0.2), ("퍼커션", [("b_level", 0.5)]), space(0.4, 0.3), dirt(0.4)],
  a_pos=0.38, a_voices=2, a_detune=5, a_spread=0.5, b_on=1, b_pos=0.0, b_semi=19, b_level=0.35, f1_kind=LP12, f1_cut=3200, e1_a=0.001, e1_d=0.26, e1_s=0.15, e1_r=0.09, e2_d=0.06, drive=0.18, chorus_mix=0.2, delay_mix=0.1, delay_time=E8D, reverb_kind=ROOM, reverb_decay=0.9, reverb_mix=0.2)
P("하우스 스탭", C, a="warm-saw", links=[("env2", "f1_cut", 0.28), ("velocity", "f1_cut", 0.1)], macros=[bright(0.25), ("길게", [("e1_d", 0.3), ("e2_d", 0.3)]), space(0.45, 0.4), dirt(0.4)],
  a_pos=0.6, a_voices=4, a_detune=13, a_spread=0.8, b_on=1, b_pos=SQR, b_semi=-12, b_level=0.35, f1_kind=LADDER, f1_cut=650, f1_reso=0.22, e1_a=0.001, e1_d=0.35, e1_s=0.1, e1_r=0.12, e2_d=0.16, delay_mix=0.24, delay_time=E8D, delay_feedback=0.45, reverb_kind=CHAMBER, reverb_mix=0.24)
P("디스코 스트링 스탭", C, a="string", b="string", links=[("env2", "f1_cut", 0.15)], macros=[bright(0.2), wide(), space(0.5), ("길게", [("e1_d", 0.35)])],
  a_pos=0.6, a_voices=6, a_detune=18, a_spread=1, b_on=1, b_pos=0.4, b_semi=12, b_voices=5, b_detune=16, b_level=0.6, f1_kind=LP12, f1_cut=4500, e1_a=0.008, e1_d=0.5, e1_s=0.2, e1_r=0.2, e2_d=0.2, chorus_mix=0.3, reverb_mix=0.3)
P("물방울", C, a="harmonics", links=[("env2", "a_pos", 0.45), ("env3", "tune", 0.35)], macros=[("높게", [("a_pos", 0.4)]), ("길게", [("e1_d", 0.3)]), space(0.5, 0.45), wide(0.15, 0)],
  a_pos=0.05, a_voices=2, a_detune=5, f1_cut=12000, e1_a=0.001, e1_d=0.35, e1_s=0, e1_r=0.25, e2_d=0.07, e3_d=0.045, delay_mix=0.3, delay_time=E8D, delay_feedback=0.5, reverb_mix=0.35)
P("무작위 시퀀스", C, links=[("random", "f1_cut", 0.18), ("env2", "f1_cut", 0.22), ("random", "a_pan", 0.4)], macros=[bright(0.2), ("울림", [("f1_reso", 0.4)]), space(0.4, 0.4), dirt()],
  a_pos=0.6, sub_level=0.3, f1_kind=LADDER, f1_cut=600, f1_reso=0.4, e1_a=0.001, e1_d=0.2, e1_s=0, e1_r=0.1, e2_d=0.09, delay_mix=0.25, delay_time=E8D, reverb_mix=0.18)

# ------------------------------------------------------------------ 패드
C = "패드"
P("따뜻한 패드", C, a="warm-saw", b="warm-saw", links=[("lfo1", "f1_cut", 0.05), ("lfo2", "a_pos", 0.25)], macros=[bright(0.25), ("움직임", [("l1_rate", 0.2)]), space(0.4), wide()],
  a_pos=0.4, a_voices=5, a_detune=14, a_spread=0.95, b_on=1, b_pos=0.3, b_semi=-12, b_voices=3, b_detune=10, b_level=0.6, f1_kind=LADDER, f1_cut=950, f1_reso=0.08, f1_key=0.3, e1_a=0.6, e1_s=0.9, e1_d=1.5, e1_r=1.4, l1_rate=0.18, l1_mode=FREE, l2_rate=0.11, l2_mode=FREE, chorus_mix=0.35, chorus_rate=0.4, reverb_mix=0.4, reverb_decay=3.5)
P("유리 하늘", C, a="glass", b="air", links=[("lfo1", "a_pos", 0.5), ("lfo2", "b_pos", 0.5), ("lfo2", "f1_cut", 0.05)], macros=[("반짝", [("b_level", 0.4)]), bright(0.15), space(0.4), wide(0.2, 0.2)],
  a_pos=0.5, a_voices=4, a_detune=11, a_spread=1, b_on=1, b_pos=0.5, b_level=0.4, b_voices=2, f1_kind=LP12, f1_cut=6000, e1_a=0.9, e1_s=0.9, e1_r=2.2, l1_rate=0.09, l1_mode=FREE, l1_shape=DRIFT, l2_rate=0.13, l2_mode=FREE, reverb_kind=CATHEDRAL, reverb_decay=6, reverb_size=0.7, reverb_mix=0.5)
P("합창 패드", C, a="choir", b="choir", links=[("lfo1", "a_pos", 0.18), ("lfo2", "tune", 0.004)], macros=[("입 벌리기", [("a_pos", 0.5), ("b_pos", 0.5)]), bright(0.15), space(0.4), wide()],
  a_pos=0.35, a_voices=7, a_detune=18, a_spread=1, b_on=1, b_pos=0.5, b_semi=12, b_voices=5, b_detune=15, b_level=0.45, noise_level=0.12, noise_kind=4, f1_kind=LP12, f1_cut=5200, e1_a=0.45, e1_s=0.95, e1_r=1.1, l1_rate=0.2, l1_shape=DRIFT, l2_rate=4.6, reverb_kind=CATHEDRAL, reverb_decay=4.5, reverb_mix=0.45)
P("어두운 구름", C, a="curved-saw", b="throat", links=[("lfo1", "f1_cut", 0.08), ("lfo2", "b_pos", 0.4)], macros=[bright(0.3), ("거칠게", [("drive", 0.5)]), space(0.4), wide()],
  a_pos=0.3, a_semi=-12, a_voices=5, a_detune=17, a_spread=0.9, b_on=1, b_pos=0.3, b_level=0.45, b_voices=3, f1_kind=LP24, f1_cut=420, f1_reso=0.2, e1_a=1.2, e1_s=0.9, e1_r=2, l1_rate=0.07, l1_mode=FREE, l2_rate=0.05, l2_mode=FREE, reverb_kind=CATHEDRAL, reverb_decay=7, reverb_mix=0.45)
P("별빛 패드", C, a="drift", b="drift", links=[("lfo1", "a_pos", 0.5), ("lfo2", "b_pos", 0.5), ("lfo3", "a_pan", 0.3)], macros=[bright(0.2), ("반짝", [("b_level", 0.4)]), space(0.4), ("울림", [("f1_reso", 0.4)])],
  a_pos=0.5, a_voices=3, a_detune=9, a_spread=0.9, b_on=1, b_pos=0.5, b_semi=12, b_voices=3, b_detune=11, b_level=0.4, f1_kind=LP12, f1_cut=4200, e1_a=0.7, e1_s=0.9, e1_r=2.4, l1_rate=0.12, l1_mode=FREE, l2_rate=0.17, l2_mode=FREE, l3_rate=0.1, chorus_mix=0.25, reverb_kind=CATHEDRAL, reverb_decay=5.5, reverb_mix=0.5)
P("쓸어 올리는 패드", C, links=[("env2", "f1_cut", 0.45)], macros=[("더 밝게", [("f1_cut", 0.2)]), ("빠르게", [("e2_a", -0.5)]), space(0.4), wide()],
  a_pos=SAW, a_voices=7, a_detune=20, a_spread=1, b_on=1, b_pos=SAW, b_semi=-12, b_voices=5, b_detune=14, b_level=0.6, f1_kind=LADDER, f1_cut=180, f1_reso=0.28, e1_a=0.2, e1_s=1, e1_r=1.2, e2_a=4, e2_d=4, e2_s=0.6, e2_r=1.5, phaser_mix=0.3, phaser_rate=0.15, reverb_mix=0.4, reverb_decay=3.5)
P("로파이 패드", C, a="worn-square", links=[("lfo1", "tune", 0.008), ("lfo2", "tune", 0.004)], macros=[bright(0.2), ("흔들림", [("l1_rate", 0.1)]), ("먼지", [("noise_level", 0.4)]), space(0.35)],
  a_pos=0.5, a_voices=3, a_detune=9, a_spread=0.7, noise_kind=3, noise_level=0.3, noise_tone=0.6, noise_route=DIRECT, f1_kind=LP24, f1_cut=1300, e1_a=0.12, e1_s=0.85, e1_r=0.7, l1_rate=0.7, l1_shape=DRIFT, l2_rate=6.2, drift=0.6, drive=0.2, drive_tone=0.55, reverb_kind=ROOM, reverb_decay=1.3, reverb_mix=0.25)
P("시네마틱 현", C, a="string", b="string", links=[("lfo1", "tune", 0.005), ("wheel", "f1_cut", 0.25)], macros=[bright(0.25), ("부풀리기", [("a_level", 0.25), ("b_level", 0.25)]), space(0.4), wide()],
  a_pos=0.4, a_voices=8, a_detune=17, a_spread=1, a_level=0.7, b_on=1, b_pos=0.25, b_semi=-12, b_voices=6, b_detune=13, b_level=0.65, f1_kind=LP12, f1_cut=2600, e1_a=0.35, e1_s=0.95, e1_r=0.9, l1_rate=5.1, l1_rise=0.8, reverb_kind=HALL, reverb_decay=3.6, reverb_mix=0.42)
P("거꾸로 패드", C, a="digital-vox", links=[("env2", "f1_cut", 0.3), ("env2", "a_pos", 0.4)], macros=[bright(0.2), ("빠르게", [("e1_a", -0.35), ("e2_a", -0.35)]), space(0.4, 0.3), wide()],
  a_pos=0.1, a_voices=5, a_detune=15, a_spread=1, b_on=1, b_pos=TRIANGLE, b_level=0.4, f1_kind=LP24, f1_cut=600, e1_a=1.8, e1_d=0.1, e1_s=0, e1_r=0.2, e1_curve=0.1, e2_a=1.8, e2_d=0.1, reverb_mix=0.4, reverb_decay=3)
P("넓은 소우 패드", C, links=[("lfo1", "f1_cut", 0.04)], macros=[bright(0.2), wide(), space(0.4), press()],
  a_pos=SAW, a_voices=12, a_detune=25, a_blend=0.9, a_spread=1, b_on=1, b_pos=SAW, b_semi=12, b_voices=8, b_detune=20, b_level=0.4, sub_level=0.3, f1_kind=LP12, f1_cut=3200, e1_a=0.25, e1_s=0.95, e1_r=0.8, l1_rate=0.2, l1_mode=FREE, reverb_mix=0.36, reverb_decay=3, eq_low=-2)
P("안개 종", C, a="bell", b="air", links=[("lfo1", "a_pos", 0.3)], macros=[("종", [("a_level", 0.3)]), ("안개", [("b_level", 0.4)]), space(0.35, 0.3), bright(0.15)],
  a_pos=0.3, a_voices=3, a_detune=8, a_spread=1, a_level=0.6, b_on=1, b_pos=0.4, b_level=0.45, b_voices=2, f1_kind=LP12, f1_cut=4800, e1_a=0.05, e1_d=5, e1_s=0.5, e1_r=3, l1_rate=0.08, l1_mode=FREE, delay_mix=0.2, delay_time=QD, reverb_kind=CATHEDRAL, reverb_decay=7, reverb_mix=0.5)
P("숨쉬는 패드 (사이드체인)", C, links=[("lfo1", "volume", 0.32)], macros=[("더 깊게", [("l1_rate", 0.0)]), bright(0.2), space(0.4), wide()], draw={1: [(0, -1), (0.08, -0.9), (0.45, 0.6), (0.7, 1), (1, 1)]},
  a_pos=SAW, a_voices=9, a_detune=20, a_spread=1, b_on=1, b_pos=0.8, b_semi=-12, b_voices=4, b_level=0.5, f1_kind=LP24, f1_cut=3500, e1_a=0.05, e1_s=1, e1_r=0.6, l1_shape=DRAWN, l1_sync=Q, l1_mode=FREE, reverb_mix=0.3, reverb_decay=2.8)

# ------------------------------------------------------------------ 베이스
C = "베이스"
P("깨끗한 서브", C, macros=[("배음", [("a_pos", 0.3)]), dirt(0.5), ("길게", [("e1_r", 0.2)]), press(0.4)], a_pos=0.02, a_random=0, f1_kind=LP12, f1_cut=900, e1_a=0.004, e1_s=1, e1_r=0.06, mode=LEGATO, glide=0.04, velocity=0.2, drift=0)
P("808", C, links=[("env2", "a_semi", 0.35)], macros=[dirt(0.4), ("딱", [("e2_d", 0.12), ("noise_level", 0.4)]), ("길게", [("e1_d", 0.25)]), ("배음", [("a_pos", 0.25)])],
  a_pos=0.03, a_random=0, noise_tone=0.4, noise_level=0.0, f1_kind=LP12, f1_cut=2200, e1_a=0.001, e1_d=2.6, e1_s=0, e1_r=0.25, e1_curve=0.35, e2_d=0.05, e2_curve=0.9, mode=LEGATO, glide=0.09, velocity=0.25, drive=0.34, drive_kind=WARM, drive_tone=0.6, drift=0)
P("리스 베이스", C, a="basic", b="basic", links=[("lfo1", "f1_cut", 0.06)], macros=[bright(0.25), ("벌어짐", [("a_detune", 0.3), ("b_detune", 0.3)]), dirt(0.5), ("울림", [("f1_reso", 0.4)])],
  a_pos=SAW, a_voices=2, a_detune=22, a_spread=0.25, b_on=1, b_pos=SAW, b_fine=9, b_voices=2, b_detune=30, b_spread=0.7, sub_level=0.6, sub_octave=0, f1_kind=LP24, f1_cut=650, f1_reso=0.15, e1_s=1, e1_r=0.08, l1_rate=0.12, l1_mode=FREE, mode=LEGATO, glide=0.05, drive=0.25, velocity=0.2)
P("워블 베이스", C, a="growl-1", links=[("lfo1", "f1_cut", 0.26), ("lfo1", "a_pos", 0.25)], macros=[("빠르기 두 배", [("l1_rate", 0.5)]), bright(0.2), dirt(0.4), press()],
  a_pos=0.35, a_voices=3, a_detune=12, a_spread=0.6, sub_level=0.7, sub_octave=-1, f1_kind=LADDER, f1_cut=700, f1_reso=0.35, l1_sync=E8, l1_shape=SINE, e1_s=1, e1_r=0.06, mode=LEGATO, glide=0.03, drive=0.35, drive_kind=TUBE, squash=0.45, velocity=0.15)
P("으르렁 베이스", C, a="growl-2", b="talk", links=[("lfo1", "a_pos", 0.45), ("lfo1", "f1_cut", 0.12), ("lfo1", "b_pos", 0.3)], macros=[("목소리", [("b_level", 0.5)]), ("빠르기", [("l1_rate", 0.3)]), dirt(0.4), press(0.4)],
  a_pos=0.4, a_voices=3, a_detune=9, a_spread=0.7, b_on=1, b_pos=0.4, b_level=0.4, sub_level=0.65, f1_kind=VOWEL, f1_cut=900, f1_reso=0.4, f1_mix=0.55, l1_sync=E8D, l1_shape=TRI, e1_s=1, e1_r=0.05, mode=LEGATO, drive=0.45, drive_kind=HARD, squash=0.6, velocity=0.1)
P("금속 으르렁", C, a="growl-3", links=[("lfo1", "a_pos", 0.5), ("lfo2", "f1_cut", 0.2)], macros=[("쇳소리", [("a_pos", 0.4)]), bright(0.2), dirt(0.4), press(0.4)],
  a_pos=0.35, a_voices=1, sub_level=0.65, f1_kind=COMB, f1_cut=320, f1_reso=0.4, f1_mix=0.45, f2_kind=LP12, f2_cut=7000, l1_sync=Q, l1_shape=DOWN, l2_sync=E8, l2_shape=TRI, e1_s=1, e1_r=0.05, mode=LEGATO, drive=0.28, drive_kind=TUBE, squash=0.5, velocity=0.1)
P("말하는 베이스", C, a="talk", links=[("lfo1", "a_pos", 0.5), ("lfo1", "f1_cut", 0.08)], macros=[("입 모양", [("a_pos", 0.4)]), ("빠르기", [("l1_rate", 0.3)]), dirt(0.4), press(0.4)],
  a_pos=0.45, a_voices=2, a_detune=7, sub_level=0.6, f1_kind=LP24, f1_cut=3500, f1_reso=0.2, l1_sync=Q, l1_shape=TRI, e1_s=1, e1_r=0.06, mode=LEGATO, glide=0.04, drive=0.3, squash=0.45, velocity=0.1)
P("FM 베이스", C, a="fm-1", links=[("env2", "a_pos", 0.4), ("velocity", "a_pos", 0.2)], macros=[("세게", [("a_pos", 0.35)]), ("길게", [("e2_d", 0.3)]), dirt(0.4), press(0.4)],
  a_pos=0.12, a_random=0, sub_level=0.45, sub_octave=0, f1_cut=7000, e1_a=0.001, e1_d=0.8, e1_s=0.55, e1_r=0.07, e2_d=0.16, mode=MONO, drive=0.15)
P("애시드", C, links=[("env2", "f1_cut", 0.34), ("velocity", "f1_cut", 0.16)], macros=[bright(0.25), ("울림", [("f1_reso", 0.25)]), ("깊이", [("e2_d", 0.25)]), dirt(0.45)],
  a_pos=SAW, a_random=0, f1_kind=LADDER, f1_cut=260, f1_reso=0.72, f1_drive=6, e1_a=0.001, e1_d=0.6, e1_s=0.4, e1_r=0.04, e2_d=0.17, e2_curve=0.6, mode=LEGATO, glide=0.06, velocity=0.35, drive=0.35, drive_kind=TUBE, delay_mix=0.08, delay_time=E8D)
P("동크", C, a="fm-2", links=[("env2", "a_pos", 0.55), ("env3", "a_semi", 0.34)], macros=[("통통", [("a_pos", 0.3)]), ("길게", [("e1_d", 0.25)]), dirt(0.4), space(0.3)],
  a_pos=0.05, a_random=0, sub_level=0.3, f1_cut=9000, e1_a=0, e1_d=0.28, e1_s=0, e1_r=0.08, e2_d=0.07, e3_d=0.02, mode=MONO, drive=0.2, velocity=0.3)
P("오르간 베이스 (90년대)", C, a="organ", links=[("env2", "a_pos", 0.3)], macros=[bright(0.2), ("퍼커션", [("b_level", 0.5)]), dirt(0.4), ("길게", [("e1_d", 0.3)])],
  a_pos=0.22, a_random=0, b_on=1, b_pos=0, b_semi=12, b_level=0.35, sub_level=0.35, f1_kind=LP12, f1_cut=3000, e1_a=0.001, e1_d=0.35, e1_s=0.25, e1_r=0.05, e2_d=0.05, mode=MONO, drive=0.18, velocity=0.3)
P("개러지 워프 베이스", C, a="sine-saw", links=[("env3", "tune", 0.42), ("env2", "f1_cut", 0.2)], macros=[bright(0.25), ("휘청", [("e3_d", 0.25)]), dirt(0.4), press(0.4)],
  a_pos=0.35, a_random=0, a_voices=1, sub_level=0.7, sub_octave=0, f1_kind=LP24, f1_cut=500, f1_reso=0.3, e1_a=0.001, e1_d=0.5, e1_s=0.6, e1_r=0.06, e2_d=0.2, e3_d=0.07, mode=LEGATO, glide=0.07, drive=0.2, velocity=0.2)
P("뽕짝 베이스", C, a="worn-square", links=[("env2", "f1_cut", 0.22), ("velocity", "f1_cut", 0.1)], macros=[bright(0.25), ("튕김", [("e2_d", 0.2)]), dirt(0.4), ("서브", [("sub_level", 0.4)])],
  a_pos=0.25, a_random=0, b_on=1, b_pos=SAW, b_level=0.35, sub_level=0.4, sub_octave=0, f1_kind=LADDER, f1_cut=700, f1_reso=0.15, e1_a=0.001, e1_d=0.24, e1_s=0.2, e1_r=0.04, e2_d=0.08, mode=MONO, velocity=0.3)
P("신스웨이브 베이스", C, a="warm-saw", links=[("env2", "f1_cut", 0.24)], macros=[bright(0.2), ("길게", [("e1_d", 0.3), ("e2_d", 0.3)]), dirt(0.4), wide(0.2, 0)],
  a_pos=0.5, a_voices=2, a_detune=8, a_spread=0.3, b_on=1, b_pos=SQR, b_semi=-12, b_level=0.5, f1_kind=LADDER, f1_cut=420, f1_reso=0.22, e1_a=0.001, e1_d=0.35, e1_s=0.35, e1_r=0.06, e2_d=0.18, chorus_mix=0.12, velocity=0.35)
P("하우스 뭉툭 베이스", C, links=[("env2", "f1_cut", 0.16)], macros=[bright(0.2), ("길게", [("e1_d", 0.25)]), dirt(0.4), press(0.4)],
  a_pos=0.3, a_random=0, sub_level=0.5, sub_octave=0, f1_kind=LADDER, f1_cut=320, f1_reso=0.1, e1_a=0.001, e1_d=0.25, e1_s=0.3, e1_r=0.05, e2_d=0.09, mode=MONO, drive=0.15, velocity=0.25)
P("튕기는 베이스", C, a="pluck", links=[("env2", "f1_cut", 0.3), ("velocity", "f1_cut", 0.2)], macros=[bright(0.2), ("딱", [("noise_level", 0.35)]), dirt(0.35), press(0.5)],
  a_pos=0.35, a_random=0, noise_level=0.12, noise_tone=0.6, sub_level=0.35, sub_octave=0, f1_kind=LP24, f1_cut=900, f1_reso=0.12, e1_a=0, e1_d=0.9, e1_s=0.15, e1_r=0.06, e2_d=0.1, mode=MONO, squash=0.3, velocity=0.45)
P("뉴로 베이스", C, a="growl-1", b="growl-3", links=[("lfo1", "a_pos", 0.4), ("lfo2", "f2_cut", 0.25), ("lfo1", "b_pos", 0.4)], macros=[("움직임", [("l1_rate", 0.25)]), bright(0.15), dirt(0.4), press(0.4)],
  a_pos=0.5, a_voices=4, a_detune=16, a_spread=0.8, b_on=1, b_pos=0.5, b_level=0.45, sub_level=0.65, f1_kind=LP24, f1_cut=4000, f2_kind=NOTCH, f2_cut=900, f2_reso=0.5, l1_rate=0.35, l1_mode=FREE, l1_shape=DRIFT, l2_rate=0.5, l2_mode=FREE, e1_s=1, e1_r=0.05, mode=LEGATO, drive=0.4, drive_kind=TUBE, squash=0.6, velocity=0.1)
P("테크노 울렁 베이스", C, links=[("lfo1", "a_level", 0.35), ("lfo1", "f1_cut", 0.12)], macros=[bright(0.2), ("울림", [("f1_reso", 0.4)]), dirt(0.5), space(0.4)], draw={1: gate(".xxx.xxx.xxx.xxx", 0.3)},
  a_pos=0.25, a_random=0, a_level=0.5, f1_kind=LADDER, f1_cut=240, f1_reso=0.25, l1_shape=DRAWN, l1_sync=BAR, l1_mode=FREE, e1_s=1, e1_r=0.05, mode=MONO, drive=0.35, reverb_kind=ROOM, reverb_mix=0.18, reverb_decay=1.2, velocity=0.1)
P("퓨처 베이스 저음", C, a="saw-square", links=[("env2", "f1_cut", 0.15)], macros=[bright(0.2), wide(0.2, 0), dirt(0.4), press(0.4)],
  a_pos=0.2, a_voices=5, a_detune=14, a_spread=0.8, a_route=F1, sub_level=0.75, sub_octave=0, f1_kind=LP24, f1_cut=1800, e1_s=0.9, e1_r=0.08, e2_d=0.2, squash=0.5, velocity=0.2)
P("게임 베이스", C, a="chip-triangle", macros=[("파형", [("a_pos", 0.6)]), ("비트 줄이기", [("drive", 0.6)]), ("길게", [("e1_r", 0.2)]), dirt(0.0)], a_pos=0, a_random=0, f1_kind=OFF, e1_a=0, e1_s=1, e1_r=0.02, mode=MONO, drive_kind=CRUSH, velocity=0, drift=0)

# ------------------------------------------------------------------ 건반
C = "건반"
P("FM 일렉 피아노", C, a="epiano", b="fm-3", links=[("velocity", "a_pos", 0.5), ("env2", "b_level", 0.35), ("velocity", "b_level", 0.2)], macros=[("세게", [("a_pos", 0.3)]), ("종소리", [("b_level", 0.3)]), space(0.45), ("흔들림", [("chorus_mix", 0.5)])],
  a_pos=0.12, a_voices=2, a_detune=4, a_spread=0.5, b_on=1, b_pos=0.18, b_semi=12, b_level=0.0, f1_kind=LP12, f1_cut=9000, e1_a=0.001, e1_d=3.5, e1_s=0, e1_r=0.25, e2_d=0.5, velocity=0.6, chorus_mix=0.3, reverb_mix=0.22)
P("포근한 일렉 피아노", C, a="epiano", links=[("velocity", "a_pos", 0.45), ("env2", "a_pos", 0.2), ("lfo1", "a_pan", 0.25)], macros=[bright(0.2), ("좌우로", [("l1_rate", 0.1)]), space(0.4), dirt(0.35)],
  a_pos=0.02, sub_level=0.2, sub_octave=0, f1_kind=LP24, f1_cut=3200, e1_a=0.002, e1_d=3, e1_s=0.05, e1_r=0.3, e2_d=0.25, l1_rate=4.2, l1_mode=FREE, velocity=0.6, drive=0.14, chorus_mix=0.18, reverb_mix=0.2)
P("클라비 닮은", C, a="pluck", links=[("env2", "f1_cut", 0.2), ("velocity", "f1_cut", 0.2)], macros=[("와우", [("f2_mix", 0.8)]), bright(0.2), dirt(0.4), space(0.3)],
  a_pos=0.75, a_warp=SQUEEZE, a_warpamt=0.1, f1_kind=LP12, f1_cut=2600, f2_kind=BP, f2_cut=1100, f2_reso=0.45, f2_mix=0.0, e1_a=0, e1_d=0.7, e1_s=0.1, e1_r=0.05, e2_d=0.12, velocity=0.6, squash=0.2)
P("하우스 오르간", C, a="organ", links=[("env2", "a_pos", 0.2)], macros=[("막대", [("a_pos", 0.6)]), ("퍼커션", [("b_level", 0.5)]), space(0.4), dirt(0.4)],
  a_pos=0.45, b_on=1, b_pos=0, b_semi=19, b_level=0.25, f1_kind=LP12, f1_cut=6000, e1_a=0.001, e1_s=0.85, e1_d=0.3, e1_r=0.05, e2_d=0.06, velocity=0.2, chorus_mix=0.35, chorus_rate=5.5, chorus_depth=0.15, drive=0.15, reverb_mix=0.18)
P("장난감 피아노", C, a="metal", b="bell", links=[("env2", "a_pos", 0.3)], macros=[("쇳소리", [("a_pos", 0.4)]), ("길게", [("e1_d", 0.25)]), space(0.4), bright(0.1)],
  a_pos=0.1, b_on=1, b_pos=0.1, b_semi=12, b_level=0.3, f1_cut=9000, e1_a=0, e1_d=0.8, e1_s=0, e1_r=0.25, e2_d=0.06, velocity=0.6, reverb_kind=ROOM, reverb_mix=0.2)
P("90년대 하우스 건반", C, a="brass", b="metal", links=[("env2", "a_pos", 0.35), ("velocity", "a_pos", 0.2)], macros=[bright(0.15), ("길게", [("e1_d", 0.3)]), space(0.4), press(0.5)],
  a_pos=0.25, a_voices=2, a_detune=5, a_spread=0.6, b_on=1, b_pos=0.0, b_semi=12, b_level=0.2, f1_kind=LP12, f1_cut=8000, e1_a=0.001, e1_d=1.1, e1_s=0, e1_r=0.12, e2_d=0.1, velocity=0.45, squash=0.25, reverb_kind=ROOM, reverb_mix=0.18)
P("챔발로 닮은", C, a="razor", b="pluck", links=[("env2", "f1_cut", 0.15)], macros=[bright(0.15), ("옥타브", [("b_level", 0.4)]), space(0.45), ("길게", [("e1_d", 0.3)])],
  a_pos=0.7, a_level=0.5, b_on=1, b_pos=0.85, b_semi=12, b_level=0.5, f1_kind=HP12, f1_cut=300, e1_a=0, e1_d=1.4, e1_s=0, e1_r=0.1, e2_d=0.1, velocity=0.15, reverb_kind=CHAMBER, reverb_mix=0.2)

# ------------------------------------------------------------------ 종 · 말렛
C = "종 · 말렛"
P("맑은 종", C, a="fm-3", b="bell", links=[("env2", "a_pos", 0.35)], macros=[("쇳소리", [("a_pos", 0.3)]), ("길게", [("e1_d", 0.3), ("e1_r", 0.3)]), space(0.4, 0.3), wide(0.1, 0.1)],
  a_pos=0.12, a_voices=2, a_detune=4, a_spread=0.7, b_on=1, b_pos=0.25, b_semi=12, b_level=0.35, f1_cut=14000, e1_a=0, e1_d=2.6, e1_s=0, e1_r=1.6, e2_d=0.5, velocity=0.55, reverb_mix=0.34, reverb_decay=3)
P("오르골", C, a="bell", links=[("random", "tune", 0.002)], macros=[("태엽", [("noise_level", 0.35)]), ("길게", [("e1_d", 0.25)]), space(0.4), bright(0.1)],
  a_pos=0.05, a_semi=12, noise_level=0.1, noise_kind=3, noise_tone=0.7, f1_kind=LP12, f1_cut=9000, e1_a=0, e1_d=1.3, e1_s=0, e1_r=0.9, velocity=0.5, reverb_mix=0.25)
P("칼림바 닮은", C, b="metal", links=[("env2", "b_level", 0.5)], macros=[("통", [("sub_level", 0.4)]), ("톡", [("e2_d", 0.15)]), space(0.4, 0.25), bright(0.1)],
  a_pos=0.05, b_on=1, b_pos=0.3, b_semi=17, b_level=0.0, f1_kind=LP12, f1_cut=6000, e1_a=0, e1_d=0.9, e1_s=0, e1_r=0.4, e2_d=0.06, velocity=0.6, reverb_mix=0.24)
P("스틸 드럼 닮은", C, a="metal", links=[("env2", "a_pos", 0.4), ("env3", "tune", 0.04)], macros=[("세게", [("a_pos", 0.3)]), ("길게", [("e1_d", 0.25)]), space(0.4), wide(0.1, 0)],
  a_pos=0.05, a_voices=2, a_detune=7, a_spread=0.6, f1_kind=LP12, f1_cut=6500, e1_a=0.001, e1_d=0.9, e1_s=0, e1_r=0.4, e2_a=0.01, e2_d=0.25, e3_d=0.04, velocity=0.6, chorus_mix=0.2, reverb_mix=0.25)
P("마림바 닮은", C, links=[("env2", "a_pos", 0.12), ("env2", "f1_cut", 0.15)], macros=[("나무", [("noise_level", 0.35)]), ("길게", [("e1_d", 0.2)]), space(0.4), bright(0.2)],
  a_pos=0.02, a_random=0, b_on=1, b_pos=0.0, b_semi=24, b_level=0.22, noise_level=0.12, noise_kind=2, f1_kind=LP24, f1_cut=1800, f1_key=0.5, e1_a=0, e1_d=0.5, e1_s=0, e1_r=0.25, e2_d=0.03, velocity=0.6, reverb_kind=ROOM, reverb_mix=0.18)
P("수정 종", C, a="glass", b="fm-2", links=[("lfo1", "a_pos", 0.2), ("env2", "b_pos", 0.4)], macros=[("반짝", [("b_level", 0.3)]), ("길게", [("e1_r", 0.3)]), space(0.4, 0.3), wide(0.15, 0.15)],
  a_pos=0.3, a_voices=3, a_detune=7, a_spread=1, b_on=1, b_pos=0.05, b_semi=24, b_level=0.35, f1_cut=15000, e1_a=0.001, e1_d=2, e1_s=0.1, e1_r=2, e2_d=0.1, l1_rate=0.3, delay_mix=0.25, delay_time=E8D, reverb_mix=0.42, reverb_kind=CATHEDRAL, reverb_decay=4.5)

# ------------------------------------------------------------------ 현 · 관
C = "현 · 관"
P("스트링 머신", C, a="warm-saw", b="warm-saw", macros=[bright(0.2), wide(), space(0.4), ("페이저", [("phaser_mix", 0.7)])],
  a_pos=0.7, a_voices=3, a_detune=9, a_spread=0.7, b_on=1, b_pos=0.7, b_semi=12, b_level=0.6, b_voices=3, b_detune=8, f1_kind=LP12, f1_cut=4200, f2_kind=HP12, f2_cut=180, e1_a=0.12, e1_s=1, e1_r=0.5, velocity=0.1, chorus_mix=0.6, chorus_rate=0.8, chorus_depth=0.8, reverb_mix=0.24)
P("80년대 브라스", C, a="basic", b="basic", links=[("env2", "f1_cut", 0.26), ("velocity", "f1_cut", 0.1)], macros=[bright(0.2), ("와앙", [("e2_a", 0.25)]), space(0.4), wide()],
  a_pos=SAW, a_voices=2, a_detune=11, a_spread=0.7, b_on=1, b_pos=SAW, b_fine=7, b_voices=2, b_detune=9, b_spread=0.7, f1_kind=LADDER, f1_cut=500, f1_reso=0.08, e1_a=0.02, e1_d=0.5, e1_s=0.85, e1_r=0.25, e2_a=0.05, e2_d=0.6, e2_s=0.6, e2_r=0.3, chorus_mix=0.3, reverb_kind=PLATE, reverb_mix=0.22)
P("날카로운 신스 브라스", C, a="brass", b="saw-stack", links=[("env2", "a_pos", 0.4), ("env2", "f1_cut", 0.12), ("env3", "tune", -0.06)], macros=[bright(0.15), ("세게", [("a_pos", 0.3)]), space(0.35), press()],
  a_pos=0.45, a_voices=4, a_detune=13, a_spread=0.9, b_on=1, b_pos=0.2, b_level=0.4, b_voices=3, f1_kind=LP24, f1_cut=4500, e1_a=0.006, e1_d=0.4, e1_s=0.75, e1_r=0.12, e2_d=0.2, e2_s=0.4, e3_d=0.05, squash=0.3, reverb_kind=PLATE, reverb_mix=0.18)
P("외로운 현", C, a="string", links=VIBRATO + [("velocity", "a_pos", 0.4), ("wheel", "a_pos", 0.4)], macros=[bright(0.2), ("활 소리", [("noise_level", 0.35)]), space(0.45), ("비브라토", [("l1_rate", 0.05)])],
  a_pos=0.4, a_voices=2, a_detune=5, noise_level=0.1, noise_kind=4, f1_kind=LP12, f1_cut=4800, f2_kind=NOTCH, f2_cut=1900, f2_reso=0.2, e1_a=0.07, e1_s=0.95, e1_r=0.2, mode=LEGATO, glide=0.06, reverb_kind=CHAMBER, reverb_mix=0.26, **VIB)
P("피리 닮은", C, a="reed", links=VIBRATO + [("env2", "noise_level", 0.4)], macros=[("숨", [("noise_level", 0.4)]), bright(0.2), space(0.45), ("농음", [("l1_rate", 0.05)])],
  a_pos=0.15, noise_level=0.14, noise_kind=1, noise_route=F1, f1_kind=LP12, f1_cut=3800, e1_a=0.03, e1_s=0.95, e1_r=0.12, e2_d=0.08, mode=LEGATO, glide=0.05, bend=3, reverb_mix=0.24, **VIB)

# ------------------------------------------------------------------ 목소리
C = "목소리"
P("아 합창", C, a="vowels", b="choir", links=[("lfo1", "tune", 0.005), ("lfo2", "a_pos", 0.06)], macros=[("모음", [("a_pos", 0.7)]), bright(0.15), space(0.4), wide()],
  a_pos=0.02, a_voices=8, a_detune=20, a_spread=1, b_on=1, b_pos=0.8, b_semi=12, b_voices=5, b_detune=16, b_level=0.35, noise_level=0.1, noise_kind=4, f1_kind=LP12, f1_cut=5500, e1_a=0.18, e1_s=0.95, e1_r=0.6, l1_rate=5, l1_rise=0.6, l2_rate=0.25, l2_shape=DRIFT, reverb_kind=HALL, reverb_decay=3.2, reverb_mix=0.38)
P("로봇 합창", C, a="talk", links=[("lfo1", "a_pos", 0.4)], macros=[("입 모양", [("a_pos", 0.4)]), ("비트 줄이기", [("drive", 0.6)]), space(0.4), wide()],
  a_pos=0.4, a_voices=4, a_detune=10, a_spread=0.9, b_on=1, b_pos=SQR, b_level=0.2, f1_kind=VOWEL, f1_cut=1200, f1_reso=0.4, f1_mix=0.5, l1_sync=HALF, l1_shape=HOLD, e1_a=0.01, e1_s=1, e1_r=0.1, drive_kind=CRUSH, reverb_mix=0.18)
P("목 노래", C, a="throat", links=[("lfo1", "a_pos", 0.45)], macros=[("배음", [("a_pos", 0.4)]), bright(0.15), space(0.4), dirt(0.4)],
  a_pos=0.4, a_semi=-12, a_voices=2, a_detune=5, b_on=1, b_pos=0.6, b_semi=-12, b_level=0.3, f1_kind=LP12, f1_cut=4200, l1_rate=0.25, l1_mode=FREE, e1_a=0.15, e1_s=1, e1_r=0.4, mode=LEGATO, glide=0.1, reverb_mix=0.28)
P("흥얼거림", C, a="choir", links=VIBRATO + [("env3", "tune", -0.05)], macros=[("입 벌리기", [("a_pos", 0.5)]), ("숨", [("noise_level", 0.35)]), space(0.45), wide(0.2, 0)],
  a_pos=0.1, a_voices=2, a_detune=7, noise_level=0.12, noise_kind=4, f1_kind=LP24, f1_cut=2600, e1_a=0.06, e1_s=0.95, e1_r=0.2, e3_d=0.1, mode=LEGATO, glide=0.08, reverb_mix=0.3, **VIB)

# ------------------------------------------------------------------ 움직임
C = "움직임"
P("리듬 코드", C, a="saw-square", links=[("lfo1", "a_level", 0.45), ("lfo1", "b_level", 0.35), ("lfo1", "f1_cut", 0.12)], macros=[bright(0.2), wide(), space(0.4, 0.3), press()], draw={1: gate("x..x..x.x..x.x.x", 0.25)},
  a_pos=0.2, a_voices=7, a_detune=18, a_spread=1, a_level=0.42, b_on=1, b_pos=SAW, b_semi=12, b_voices=5, b_level=0.3, f1_kind=LP24, f1_cut=2600, l1_shape=DRAWN, l1_sync=BAR, l1_mode=FREE, e1_s=1, e1_r=0.15, squash=0.35, reverb_mix=0.26)
P("걷는 필터", C, links=[("lfo1", "f1_cut", 0.25), ("lfo2", "f1_reso", 0.2)], macros=[bright(0.2), ("울림", [("f1_reso", 0.3)]), space(0.4, 0.4), dirt()],
  a_pos=SAW, a_voices=4, a_detune=12, a_spread=0.8, sub_level=0.3, f1_kind=LADDER, f1_cut=900, f1_reso=0.35, l1_shape=HOLD, l1_sync=S16, l1_mode=FREE, l2_sync=BAR, l2_mode=FREE, e1_s=1, e1_r=0.2, delay_mix=0.24, delay_time=E8D, reverb_mix=0.22)
P("흔들리는 퓨처 코드", C, links=[("lfo1", "f1_cut", 0.22), ("lfo1", "volume", 0.12)], macros=[("빠르기", [("l1_rate", 0.3)]), bright(0.2), space(0.4), press()], draw={1: [(0, 1), (0.5, -0.4), (0.95, -1), (1, 1)]},
  a_pos=SAW, a_voices=9, a_detune=22, a_spread=1, b_on=1, b_pos=0.8, b_semi=12, b_voices=7, b_detune=18, b_level=0.45, sub_level=0.35, f1_kind=LP24, f1_cut=2200, f1_reso=0.1, l1_shape=DRAWN, l1_sync=E8, l1_mode=FREE, e1_a=0.01, e1_s=1, e1_r=0.15, squash=0.5, reverb_mix=0.24)
P("퍼지는 물결", C, a="drift", links=[("lfo1", "a_pos", 0.5), ("lfo2", "f1_cut", 0.2), ("lfo3", "a_pan", 0.5)], macros=[bright(0.2), ("빠르게", [("l2_rate", 0.3)]), space(0.4, 0.3), wide(0.2, 0)],
  a_pos=0.5, a_voices=4, a_detune=10, a_spread=0.8, f1_kind=BP, f1_cut=1200, f1_reso=0.3, l1_rate=0.2, l1_mode=FREE, l2_sync=E8T, l2_mode=FREE, l2_shape=TRI, l3_sync=Q, l3_mode=FREE, e1_a=0.05, e1_s=1, e1_r=0.8, delay_mix=0.3, delay_time=QD, reverb_mix=0.36)
P("기계 심장", C, a="comb", links=[("lfo1", "a_level", 0.5), ("lfo2", "a_pos", 0.4), ("lfo1", "f1_cut", 0.1)], macros=[bright(0.2), dirt(0.5), space(0.4, 0.3), press()], draw={1: gate("x.x...x.x.x...x.", 0.35)},
  a_pos=0.4, a_semi=-12, a_level=0.5, a_voices=2, sub_level=0.3, f1_kind=LP24, f1_cut=1600, f1_reso=0.3, l1_shape=DRAWN, l1_sync=BAR, l1_mode=FREE, l2_sync=BAR2, l2_mode=FREE, e1_s=1, e1_r=0.1, drive=0.25, delay_mix=0.16, reverb_mix=0.18)

# ------------------------------------------------------------------ 효과음
C = "효과음"
P("올라가는 바람", C, links=[("env2", "f1_cut", 0.75), ("env2", "a_semi", 0.33)], macros=[("음 섞기", [("a_level", 0.5)]), ("빠르게", [("e2_a", -0.3)]), space(0.4), dirt(0.4)],
  a_pos=SAW, a_level=0.25, a_voices=7, a_detune=30, noise_level=0.8, noise_tone=1, f1_kind=BP, f1_cut=150, f1_reso=0.25, e1_a=3.5, e1_s=1, e1_r=0.2, e1_curve=0, e2_a=6, e2_s=1, e2_curve=0, reverb_mix=0.35, velocity=0)
P("떨어지는 바람", C, links=[("env2", "f1_cut", 0.7), ("env2", "a_semi", 0.33)], macros=[("음 섞기", [("a_level", 0.5)]), ("길게", [("e1_d", 0.25), ("e2_d", 0.25)]), space(0.4), dirt(0.4)],
  a_pos=SAW, a_level=0.2, a_voices=5, a_detune=30, noise_level=0.8, noise_tone=1, f1_kind=LP12, f1_cut=90, f1_reso=0.2, e1_a=0.001, e1_d=4, e1_s=0, e1_r=2, e1_curve=0.3, e2_a=0, e2_d=4, e2_curve=0.35, reverb_mix=0.4, reverb_decay=4, velocity=0)
P("쿵 (임팩트)", C, links=[("env2", "a_semi", 0.5)], macros=[dirt(0.5), ("길게", [("e1_d", 0.3)]), space(0.4), ("잡음", [("noise_level", 0.4)])],
  a_pos=0.02, a_semi=-12, a_random=0, noise_level=0.45, noise_tone=0.6, noise_kind=1, f1_kind=LP24, f1_cut=1800, e1_a=0, e1_d=1.8, e1_s=0, e1_r=1.2, e2_d=0.14, drive=0.4, reverb_kind=CATHEDRAL, reverb_decay=5, reverb_mix=0.45, velocity=0.1)
P("레이저", C, a="sine-saw", links=[("env2", "a_semi", 0.75)], macros=[("길게", [("e2_d", 0.2), ("e1_d", 0.2)]), bright(0.1), space(0.4, 0.4), ("비트 줄이기", [("drive", 0.7)])],
  a_pos=0.4, a_semi=-6, a_random=0, f1_cut=12000, e1_a=0, e1_d=0.35, e1_s=0, e1_r=0.1, e2_d=0.16, e2_curve=0.7, drive_kind=CRUSH, delay_mix=0.2, reverb_mix=0.2, velocity=0)
P("사이렌", C, a="basic", links=[("lfo1", "tune", 0.45)], macros=[("빠르게", [("l1_rate", 0.4)]), bright(0.2), space(0.4, 0.4), dirt()],
  a_pos=0.85, a_voices=2, a_detune=8, f1_kind=LP24, f1_cut=3000, l1_rate=0.5, l1_shape=TRI, e1_a=0.05, e1_s=1, e1_r=0.4, delay_mix=0.35, delay_time=QD, delay_feedback=0.6, reverb_mix=0.3, velocity=0)
P("고장 난 라디오", C, a="dust", links=[("lfo1", "a_pos", 0.5), ("lfo2", "f1_cut", 0.4), ("lfo1", "tune", 0.2)], macros=[("망가짐", [("drive", 0.6)]), ("빠르게", [("l1_rate", 0.3)]), space(0.4), ("잡음", [("noise_level", 0.4)])],
  a_pos=0.5, noise_level=0.3, noise_kind=5, f1_kind=BP, f1_cut=1500, f1_reso=0.4, l1_rate=7, l1_shape=HOLD, l1_mode=FREE, l2_rate=2.3, l2_shape=DRIFT, l2_mode=FREE, e1_s=1, e1_r=0.05, drive=0.35, drive_kind=CRUSH, reverb_kind=ROOM, reverb_mix=0.15, velocity=0)
P("우주 바람", C, a="air", links=[("lfo1", "f1_cut", 0.25), ("lfo2", "f1_reso", 0.3), ("lfo3", "a_pan", 0.5)], macros=[bright(0.2), ("음", [("b_level", 0.4)]), space(0.4), ("빠르게", [("l1_rate", 0.2)])],
  a_pos=0.6, a_level=0.7, a_voices=3, b_on=1, b_pos=0.05, b_level=0.15, noise_level=0.4, noise_kind=1, f1_kind=BP, f1_cut=800, f1_reso=0.5, l1_rate=0.12, l1_mode=FREE, l1_shape=DRIFT, l2_rate=0.2, l2_mode=FREE, l3_rate=0.09, l3_mode=FREE, e1_a=1.5, e1_s=1, e1_r=3, reverb_kind=CATHEDRAL, reverb_decay=9, reverb_mix=0.55, velocity=0)

# ------------------------------------------------------------------ 처음부터 만들기
C = "처음부터"
P("톱니 하나", C, a_pos=SAW, f1_cut=20000, f1_reso=0)
P("네모 하나", C, a_pos=SQR, f1_cut=20000, f1_reso=0)
P("사인 하나", C, a_pos=SIN, f1_cut=20000, f1_reso=0)
P("톱니 둘과 필터", C, links=[("env2", "f1_cut", 0.3)], a_pos=SAW, b_on=1, b_pos=SAW, b_fine=8, f1_kind=LADDER, f1_cut=900, f1_reso=0.2, e2_d=0.5, e2_s=0.3)


def table():
    """Params.h 에서 손잡이의 이름과 범위"""
    src = open(os.path.join(ROOT, "src/plugins/wave/Params.h"), encoding="utf-8").read()
    ids = set(re.findall(r'"([a-z0-9]+(?:_[a-z0-9]+)*)"', src))
    return ids


def check():
    ids = table()
    tables = set(re.findall(r'\{ "([a-z0-9-]+)", "', open(os.path.join(ROOT, "src/plugins/wave/Tables.h"), encoding="utf-8").read()))
    names = set()
    for p in presets:
        where = f"{p['category']} / {p['name']}"
        assert where not in names, where
        names.add(where)
        assert p["a"] in tables and p["b"] in tables, (where, p["a"], p["b"])
        for k in p["k"]:
            assert k in ids, (where, k)
        for source, target, amount in p["links"]:
            assert target in ids and source in ids and -1 <= amount <= 1, (where, source, target, amount)


def write(levels):
    out = []
    for p in presets:
        q = dict(p, k=dict(p["k"]))
        q["k"]["volume"] = levels.get(f"{p['category']} / {p['name']}", 0.0)
        if not q["macros"]:
            del q["macros"]
        out.append(q)
    with open(OUT, "w", encoding="utf-8") as f:
        f.write('{\n"presets": [\n' + ",\n".join(json.dumps(q, ensure_ascii=False, separators=(",", ":")) for q in out) + "\n]\n}\n")
    print(f"{OUT}: 프리셋 {len(out)}개")


SCORES = {  # 갈래마다 재는 악보: (음들, 길이, 쉼)
    "리드": [([72], 0.5), ([74], 0.5), ([76], 0.5), ([79], 1.2)], "베이스": [([36], 0.5), ([36], 0.25), ([43], 0.25), ([41], 0.8)],
    "효과음": [([60], 4.0)], "패드": [([48, 60, 64, 67], 3.2)], "움직임": [([48, 60, 64, 67], 4.0)], "처음부터": [([60, 64, 67], 1.0)],
}


def score(category):
    t, lines = 0.05, []
    for notes, length in SCORES.get(category, [([60, 64, 67], 0.6), ([57, 60, 64], 0.6), ([72], 0.4), ([76], 0.4), ([79], 0.8)]):
        for n in notes:
            lines += [f"{t:.3f} on {n} 100", f"{t + length * 0.92:.3f} off {n}"]
        t += length
    return "\n".join(lines) + f"\n{t + 0.4:.3f} end\n"


# 갈래마다 목표 크기 (LUFS). 순정 소리(levels.py)와 같게: 소리를 바꿔도 크기가 튀지 않는다
GOAL = {"리드": -19, "플럭": -20, "패드": -22, "베이스": -18, "건반": -20, "종 · 말렛": -21, "현 · 관": -20, "목소리": -21, "움직임": -21, "효과음": -21, "처음부터": -21}
CEILING, STRIKE = -3.0, 1.5  # 봉우리 (dBFS). 치고 사라지는 소리는 조금 더


def level(program):
    import numpy as np
    import soundfile as sf
    from levels import loudness
    levels = {}
    for turn in range(3):
        write(levels)
        worst = 0.0
        for i, p in enumerate(presets):
            r = subprocess.run([program, str(i), "/tmp/wave-level.wav"], input=score(p["category"]), capture_output=True, text=True)
            x, rate = sf.read("/tmp/wave-level.wav")
            key = f"{p['category']} / {p['name']}"
            peak = 20 * np.log10(abs(x).max() + 1e-9)
            top = CEILING + (STRIKE if p["category"] in ("플럭", "종 · 말렛", "효과음") else 0)
            change = min(GOAL[p["category"]] - loudness(x, rate), top - peak)
            worst = max(worst, abs(change))
            levels[key] = round(max(-24.0, min(12.0, levels.get(key, 0.0) + change)), 1)
            if turn == 2:
                print(f"{key}: {levels[key]:+.1f} dB, 크기 {loudness(x, rate):.1f}, 봉우리 {peak:.1f}, {r.stdout.split(chr(9))[2] if r.stdout else r.stderr}")
        print(f"{turn + 1}번째: 가장 크게 고친 것 {worst:.1f} dB")
    json.dump(levels, open(LEVELS, "w", encoding="utf-8"), ensure_ascii=False, indent=0, sort_keys=True)
    write(levels)


if __name__ == "__main__":
    check()
    if len(sys.argv) > 2 and sys.argv[1] == "level":
        level(sys.argv[2])
    else:
        write(json.load(open(LEVELS, encoding="utf-8")) if os.path.exists(LEVELS) else {})
