#!/usr/bin/env python3
"""순정 소리 목록 resources/sounds/patches.json 을 만든다: 소리마다 어떤 녹음 · 엔진을 쓰고, 값과 손잡이가 무엇인지.

    python3 tools/sounds/patches.py            # 목록을 만든다
    python3 tools/sounds/levels.py …           # 소리마다 크기를 재서 levels.json 에 적는다 (그다음 이 파일을 다시 돌린다)

값의 이름은 src/plugins/sounds 의 Play · SynthPlay · OrganPlay · Fx 구조체의 이름 그대로다."""
import json, os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "..", "resources", "sounds", "patches.json")
LEVELS = json.load(open(os.path.join(HERE, "levels.json"))) if os.path.exists(os.path.join(HERE, "levels.json")) else {}

CATEGORIES = [("piano", "피아노"), ("epiano", "일렉 피아노"), ("organ", "오르간"), ("bass", "베이스"), ("guitar", "기타"), ("strings", "현악"),
              ("brass", "금관"), ("wind", "목관"), ("mallet", "말렛 · 벨"), ("world", "세계 악기"), ("lead", "신스 리드"), ("pad", "신스 패드"),
              ("pluck", "신스 플럭"), ("synbass", "신스 베이스")]
PATCHES = []


# ---------------------------------------------------------------- 손잡이
def knob(name, start, *targets, unit="%"):
    """knob("밝기", 0.5, ("fx.high", -9, 9)) — 대상은 (값 이름, 0일 때, 1일 때[, 휨])"""
    return dict(name=name, start=start, unit=unit,
                to=[dict(knob=t[0], **{"from": t[1], "to": t[2]}, **({"curve": t[3]} if len(t) > 3 else {})) for t in targets])


def bright(amount=9, at=None, start=0.5):
    return knob("밝기", start, ("fx.high", -amount * 1.4, amount * 0.8))


def verb(start, top=0.7):
    return knob("울림", start, ("fx.reverb", 0, top))


def dynamics(lo=46, hi=10, start=0.36):
    return knob("고르게", start, ("play.range", lo, hi))


def squeeze(start=0.0):
    return knob("누르기", start, ("fx.squeeze", 0, 1))


def width(start=0.5):
    return knob("폭", start, ("fx.width", 0, 2 if start == 0.5 else 1 / start))


def release(lo, hi, start):
    return knob("여운", start, ("play.release", lo, hi, 2), unit="s")


def attack(hi=0.6, start=0.0):
    return knob("부드럽게", start, ("play.attack", 0, hi, 2), unit="s")


# ---------------------------------------------------------------- 소리
def add(id, name, category, engine="sampler", pack=None, arts=None, macros=(), about="", tags="", keys=(21, 108), values=None, **groups):
    v = dict(values or {})
    v["fx.gain"] = round(v.get("fx.gain", 0.0) + LEVELS.get(id, 0.0), 1)
    # 손잡이가 맡은 값은 손잡이의 처음 자리로 정해진다 (여기 적은 값과 어긋나지 않게 지운다)
    for m in macros:
        for t in m["to"]:
            v.pop(t["knob"], None)
    p = dict(id=id, name=name, category=category, engine=engine, about=about, tags=tags, keys=list(keys), values=v, macros=list(macros))
    if pack:
        p["pack"] = pack
    p.update(groups)
    if arts:
        p["articulations"] = arts
    PATCHES.append(p)


def art(id, name, short, *layers, **values):
    return dict(id=id, name=name, short=short, layers=[dict(group=l) if isinstance(l, str) else l for l in layers],
                values={k.replace("__", "."): x for k, x in values.items()})


def layer(group, **about):
    return dict(group=group, **about)


SUS = [art("sus", "기본", "", "sus")]

# ==== 피아노 ====
GRAND = {"play.range": 34, "play.openness": 1.3, "play.release": 0.34, "play.releaseHigh": 0.62, "play.undamped": 89, "play.noise": -30, "play.pedal": -36,
         "play.modVibrato": 0, "fx.room": 1, "fx.reverbTime": 1.9, "fx.preDelay": 0.012, "fx.reverbTone": 0.55}
PIANO_KNOBS = lambda verb_=0.22, tone=0.5, sq=0.0, ring=0.35: [
    knob("밝기", tone, ("fx.high", -11, 7), ("fx.mid", 1.5, -1.5)), verb(verb_), knob("공명", ring, ("fx.strings", 0, 1)),
    knob("고르게", 0.33, ("play.range", 44, 14)), squeeze(sq), knob("건반 소리", 0.5, ("play.noise", -60, -14)), width()]
PIANO_GROUPS = dict(noiseGroup="up", pedalDownGroup="pedal down", pedalUpGroup="pedal up")
add("grand", "콘서트 그랜드", "piano", pack="grand", arts=SUS, macros=PIANO_KNOBS(), values=GRAND, about="연주회장의 큰 피아노 · 세기 8단", tags="grand piano concert 그랜드 클래식", **PIANO_GROUPS)
add("grand-pop", "팝 그랜드", "piano", pack="grand", arts=SUS, macros=PIANO_KNOBS(0.16, 0.72, 0.45, 0.2), about="앞으로 나오는 밝은 소리", tags="pop bright 밝은",
    values={**GRAND, "fx.room": 2, "fx.reverbTime": 1.3, "fx.lowCut": 70, "fx.low": -2.5, "fx.lowAt": 220}, **PIANO_GROUPS)
add("grand-soft", "포근한 그랜드", "piano", pack="grand", arts=SUS, macros=PIANO_KNOBS(0.34, 0.3, 0.2, 0.55), about="뚜껑을 덮은 듯 부드럽게", tags="soft felt warm 발라드 잔잔한",
    values={**GRAND, "play.cutoff": 5200, "play.openness": 2.2, "play.follow": 0.55, "play.attack": 0.004, "fx.reverbTime": 2.6, "fx.low": 1.5, "play.noise": -26}, **PIANO_GROUPS)
add("grand-lofi", "로파이 피아노", "piano", pack="grand", arts=SUS, about="테이프에 담은 듯", tags="lofi tape 로파이",
    macros=[knob("닳은 정도", 0.5, ("fx.highCut", 9000, 2200), ("fx.drive", 2, 13), ("play.human", 0, 1)), verb(0.25), knob("흔들림", 0.35, ("fx.chorus", 0, 0.8)), squeeze(0.4), width(0.5)],
    values={**GRAND, "fx.amp": 5, "fx.lowCut": 110, "fx.chorusRate": 0.45, "fx.chorusDepth": 0.35, "fx.room": 0, "fx.reverbTime": 0.8}, **PIANO_GROUPS)
add("upright", "업라이트 피아노", "piano", pack="upright", arts=SUS, macros=PIANO_KNOBS(0.14, 0.5, 0.15, 0.3)[:6] + [width()], about="거실에 있는 피아노", tags="upright 업라이트 집",
    values={**GRAND, "play.openness": 1.8, "play.range": 30, "fx.room": 0, "fx.reverbTime": 0.7})
add("stagegrand", "80년대 일렉 그랜드", "piano", pack="cp80", arts=SUS, about="줄이 있는 전기 피아노", tags="cp80 electric grand 80s 시티팝",
    macros=[bright(), knob("코러스", 0.45, ("fx.chorus", 0, 1)), verb(0.22), squeeze(0.3), release(0.05, 1.2, 0.42), width()],
    values={"play.range": 28, "play.openness": 2.0, "play.releaseHigh": 0.7, "fx.room": 2, "fx.reverbTime": 1.6, "fx.chorusRate": 0.7, "fx.chorusDepth": 0.4})

# ==== 일렉 피아노 ====
add("tine", "일렉 피아노", "epiano", pack="rhodes", arts=SUS, about="1977년 73건반 · 좌우로 흔들리는 트레몰로", tags="rhodes tine ep 로즈 네오소울",
    macros=[knob("밝기", 0.5, ("fx.high", -8, 9), ("play.cutoff", 5000, 20000, 0.6)), knob("거칠게", 0.32, ("fx.drive", 0, 22)), knob("트레몰로", 0.3, ("fx.tremolo", 0, 0.85)),
            knob("트레몰로 빠르기", 0.45, ("fx.tremoloRate", 1.5, 9), unit="Hz"), knob("코러스", 0.2, ("fx.chorus", 0, 1)), verb(0.16), release(0.05, 1.5, 0.36)],
    values={"play.range": 26, "play.openness": 3.4, "play.follow": 0.35, "play.releaseHigh": 0.7, "play.spread": 0.15, "fx.pan": 1, "fx.amp": 0, "fx.low": 1.5, "fx.lowAt": 160,
            "fx.mid": -1.5, "fx.midAt": 420, "fx.room": 2, "fx.reverbTime": 1.4})
add("tine-bark", "거친 일렉 피아노", "epiano", pack="rhodes", arts=SUS, about="세게 치면 으르렁", tags="rhodes suitcase bark 펑크",
    macros=[bright(), knob("거칠게", 0.62, ("fx.drive", 4, 28)), knob("페이저", 0.4, ("fx.phaser", 0, 1)), knob("페이저 빠르기", 0.3, ("fx.phaserRate", 0.08, 1.6, 2), unit="Hz"), squeeze(0.35), verb(0.12)],
    values={"play.range": 24, "play.openness": 3.0, "play.release": 0.16, "play.releaseHigh": 0.7, "fx.amp": 1, "fx.middle": 2, "fx.room": 0, "fx.reverbTime": 0.7})
add("reed", "소울 일렉 피아노", "epiano", pack="wurli", arts=SUS, about="뾰족하고 톡 쏘는 60년대 소리", tags="wurlitzer reed 월리처 소울",
    macros=[bright(), knob("거칠게", 0.4, ("fx.drive", 0, 24)), knob("트레몰로", 0.35, ("fx.tremolo", 0, 0.9)), knob("트레몰로 빠르기", 0.5, ("fx.tremoloRate", 2, 9), unit="Hz"), verb(0.15), release(0.04, 0.9, 0.36)],
    values={"play.range": 24, "play.openness": 1.8, "play.releaseHigh": 0.75, "fx.amp": 1, "fx.room": 0, "fx.reverbTime": 0.9})
add("pianet", "레트로 일렉 피아노", "epiano", pack="pianet", arts=SUS, about="짧게 뜯는 듯한 소리", tags="pianet pluck 레트로",
    macros=[bright(), knob("거칠게", 0.25, ("fx.drive", 0, 20)), knob("코러스", 0.25, ("fx.chorus", 0, 1)), knob("트레몰로", 0.0, ("fx.tremolo", 0, 0.9)), verb(0.16), release(0.03, 0.8, 0.3)],
    values={"play.range": 24, "play.openness": 2.2, "fx.amp": 1, "fx.room": 0, "fx.reverbTime": 0.8})

# ==== 베이스 ====
BASS = {"play.range": 20, "play.openness": 1.4, "play.release": 0.09, "play.releaseHigh": 0.8, "play.noise": -28, "play.human": 0.25, "fx.amp": 4, "fx.width": 1}
BASS_KNOBS = lambda tone=0.5, dirt=0.25, sq=0.5: [
    knob("밝기", tone, ("fx.treble", -12, 9)), knob("묵직하게", 0.5, ("fx.bass", -6, 6)), knob("거칠게", dirt, ("fx.drive", 0, 24)), squeeze(sq),
    release(0.02, 0.5, 0.42), knob("줄 소리", 0.5, ("play.noise", -60, -10))]
add("finger", "핑거 베이스", "bass", pack="finger", arts=SUS, macros=BASS_KNOBS(), values=BASS, keys=(23, 60), about="손가락으로 뜯는 기본 베이스", tags="finger electric bass 손가락", noiseGroup="up")
add("pick", "피크 베이스", "bass", pack="pick", arts=SUS, macros=BASS_KNOBS(0.55, 0.42, 0.55), values={**BASS, "fx.middle": 2}, keys=(23, 60), about="록에 어울리는 단단한 소리", tags="pick rock 록 피크")
add("flat", "빈티지 베이스", "bass", pack="flat", arts=SUS, macros=BASS_KNOBS(0.35, 0.3, 0.6), values={**BASS, "play.release": 0.07}, keys=(23, 60), about="둥글고 짧은 60년대 소리", tags="flatwound motown vintage 모타운")
add("contra", "업라이트 베이스", "bass", pack="contra", arts=SUS, about="재즈 콘트라베이스 뜯기", tags="upright double bass jazz 재즈",
    macros=[knob("밝기", 0.5, ("fx.high", -10, 8)), knob("묵직하게", 0.5, ("fx.low", -6, 6)), squeeze(0.35), verb(0.12), release(0.03, 0.8, 0.4)],
    values={"play.range": 22, "play.openness": 1.2, "play.human": 0.35, "fx.room": 0, "fx.reverbTime": 0.7, "fx.lowAt": 110, "fx.highAt": 2500}, keys=(24, 60))

# ==== 기타 ====
add("nylon", "나일론 기타", "guitar", pack="nylon", arts=SUS, about="부드러운 클래식 기타", tags="nylon classic acoustic 보사노바 클래식",
    macros=[bright(8), knob("몸통", 0.5, ("fx.low", -7, 6)), verb(0.2), knob("고르게", 0.35, ("play.range", 36, 12)), release(0.05, 1.5, 0.45), knob("사람 손", 0.5, ("play.human", 0, 1))],
    values={"play.openness": 2.6, "play.neighbours": 1, "play.releaseHigh": 0.75, "fx.room": 0, "fx.reverbTime": 1.1, "fx.lowAt": 180}, keys=(40, 88))
add("steel", "통기타", "guitar", pack="steel", arts=SUS, about="쇠줄을 맨 통기타", tags="steel acoustic folk 통기타 포크",
    macros=[bright(8), knob("몸통", 0.42, ("fx.low", -8, 6)), verb(0.15), knob("고르게", 0.4, ("play.range", 34, 12)), release(0.04, 1.5, 0.4), knob("사람 손", 0.5, ("play.human", 0, 1))],
    values={"play.openness": 2.6, "play.neighbours": 1, "play.releaseHigh": 0.75, "fx.room": 0, "fx.reverbTime": 0.9, "fx.lowAt": 190}, keys=(40, 88))
EG = {"play.range": 22, "play.openness": 1.5, "play.release": 0.12, "play.releaseHigh": 0.8, "play.noise": -34, "play.human": 0.3}
add("clean", "클린 기타", "guitar", pack="clean", arts=SUS, about="맑은 앰프와 코러스", tags="clean electric chorus 클린 시티팝",
    macros=[knob("밝기", 0.5, ("fx.treble", -9, 9)), knob("거칠게", 0.12, ("fx.drive", 0, 24)), knob("코러스", 0.4, ("fx.chorus", 0, 1)), squeeze(0.45), verb(0.22), release(0.03, 1.2, 0.34), knob("에코", 0.0, ("fx.echo", 0, 0.7))],
    values={**EG, "fx.amp": 1, "fx.room": 2, "fx.reverbTime": 1.5}, keys=(40, 88), noiseGroup="up")
add("crunch", "크런치 기타", "guitar", pack="clean", arts=SUS, about="살짝 갈라지는 앰프", tags="crunch rock blues 록 블루스",
    macros=[knob("밝기", 0.5, ("fx.treble", -9, 9)), knob("거칠게", 0.5, ("fx.drive", 12, 34)), knob("중음", 0.5, ("fx.middle", -6, 6)), verb(0.14), knob("에코", 0.0, ("fx.echo", 0, 0.7)), release(0.03, 1.2, 0.3)],
    values={**EG, "fx.amp": 2, "fx.room": 0, "fx.reverbTime": 0.8, "fx.bass": -2}, keys=(40, 88))
add("heavygtr", "헤비 기타", "guitar", pack="clean", arts=SUS, about="파워 코드를 치는 하이게인", tags="heavy metal distortion power chord 메탈 록 디스토션",
    macros=[knob("밝기", 0.5, ("fx.treble", -9, 9)), knob("거칠게", 0.55, ("fx.drive", 18, 42)), knob("중음", 0.35, ("fx.middle", -8, 6)), knob("낮은 음", 0.6, ("fx.bass", -8, 6)), verb(0.08), release(0.03, 0.8, 0.22), width()],
    values={**EG, "fx.amp": 3, "fx.lowCut": 75, "fx.room": 0, "fx.reverbTime": 0.7}, keys=(38, 84))
add("leadgtr", "리드 기타", "guitar", pack="clean", arts=SUS, about="길게 우는 하이게인", tags="lead solo distortion 솔로 메탈",
    macros=[knob("밝기", 0.5, ("fx.treble", -9, 9)), knob("거칠게", 0.55, ("fx.drive", 18, 42)), knob("중음", 0.6, ("fx.middle", -6, 6)), knob("에코", 0.35, ("fx.echo", 0, 0.7)), verb(0.2), knob("비브라토", 0.35, ("play.vibrato", 0, 45))],
    values={**EG, "play.mono": 1, "play.glide": 0.05, "play.release": 0.2, "play.vibratoDelay": 0.45, "fx.amp": 3, "fx.room": 2, "fx.reverbTime": 1.8, "fx.echoBeats": 0.75, "fx.bass": -2}, keys=(40, 88))
HOLLOW = [art("open", "기본", "", "green"), art("short", "손바닥 뮤트", "Mute", "green short", play__release=0.05)]
add("twang", "트왱 기타", "guitar", pack="hollow", arts=HOLLOW, about="속 빈 기타의 튕기는 소리", tags="twang gretsch rockabilly 서프 컨트리",
    macros=[knob("밝기", 0.55, ("fx.treble", -9, 9)), knob("거칠게", 0.22, ("fx.drive", 0, 26)), knob("트레몰로", 0.3, ("fx.tremolo", 0, 0.9)), knob("트레몰로 빠르기", 0.5, ("fx.tremoloRate", 2, 10), unit="Hz"), verb(0.3), squeeze(0.3)],
    values={**EG, "fx.amp": 1, "fx.room": 2, "fx.reverbTime": 1.9}, keys=(40, 88))
add("jazzgtr", "재즈 기타", "guitar", pack="hollow", arts=[art("open", "기본", "", "black"), art("short", "손바닥 뮤트", "Mute", "black short", play__release=0.05)], about="둥글고 따뜻한 할로우 바디", tags="jazz hollow 재즈",
    macros=[knob("밝기", 0.35, ("fx.treble", -12, 8)), knob("몸통", 0.5, ("fx.bass", -6, 6)), verb(0.14), squeeze(0.25), release(0.04, 1.2, 0.36), knob("사람 손", 0.4, ("play.human", 0, 1))],
    values={**EG, "fx.amp": 1, "fx.room": 0, "fx.reverbTime": 0.9, "play.cutoff": 6000}, keys=(40, 88))

# ==== 오르간 ====
ORGAN = {"fx.amp": 0, "fx.room": 0, "fx.reverbTime": 1.0}
ORGAN_KNOBS = lambda dirt=0.3, spin=1.0, fast=0.0, v=0.12: [
    knob("스피커 빠르게", fast, ("fx.fast", 0, 1), unit="onoff"), knob("거칠게", dirt, ("fx.drive", 0, 26)), knob("스피커", spin, ("fx.rotary", 0, 1)),
    knob("낮은 배음", 1.0, ("organ.bar16", 0, 8), ("organ.bar8", 4, 8))]
add("organ-jazz", "재즈 오르간", "organ", engine="organ", about="낮은 막대 셋과 퍼커션", tags="hammond b3 jazz drawbar 해먼드",
    macros=ORGAN_KNOBS(0.25) + [knob("높은 배음", 0.0, ("organ.bar4", 0, 8), ("organ.bar223", 0, 8), ("organ.bar2", 0, 8)), knob("퍼커션", 0.75, ("organ.percussionLevel", 0, 1)), knob("비브라토", 0.5, ("organ.vibrato", 0, 1)), verb(0.12)],
    values={**ORGAN, "organ.bar513": 8, "organ.percussion": 3, "organ.percussionDecay": 0.18, "organ.click": 0.6})
add("organ-gospel", "가스펠 오르간", "organ", engine="organ", about="막대를 다 뽑은 큰 소리", tags="gospel full drawbar 가스펠 교회",
    macros=ORGAN_KNOBS(0.35, 1.0, 1.0) + [knob("높은 배음", 0.85, ("organ.bar4", 0, 8), ("organ.bar223", 0, 8), ("organ.bar2", 0, 8), ("organ.bar135", 0, 7), ("organ.bar113", 0, 7), ("organ.bar1", 0, 8)), knob("비브라토", 0.4, ("organ.vibrato", 0, 1)), verb(0.2)],
    values={**ORGAN, "organ.bar513": 8, "organ.click": 0.5, "fx.room": 1, "fx.reverbTime": 1.8})
add("organ-rock", "록 오르간", "organ", engine="organ", about="앰프로 으르렁거리게", tags="rock overdrive 록",
    macros=ORGAN_KNOBS(0.75, 1.0, 1.0) + [knob("높은 배음", 0.55, ("organ.bar4", 0, 8), ("organ.bar223", 0, 8), ("organ.bar2", 0, 6)), knob("비브라토", 0.2, ("organ.vibrato", 0, 1)), verb(0.1)],
    values={**ORGAN, "organ.bar513": 6, "organ.click": 0.8, "fx.amp": 2, "fx.middle": 2})
add("organ-soft", "발라드 오르간", "organ", engine="organ", about="뒤에 까는 잔잔한 오르간", tags="ballad soft 발라드 잔잔한",
    macros=ORGAN_KNOBS(0.08, 1.0, 0.0) + [knob("높은 배음", 0.3, ("organ.bar4", 0, 8), ("organ.bar2", 0, 6)), knob("비브라토", 0.6, ("organ.vibrato", 0, 1)), verb(0.3)],
    values={**ORGAN, "organ.bar513": 0, "organ.click": 0.15, "fx.room": 1, "fx.reverbTime": 2.2})

add("pipe", "파이프 오르간", "organ", pack="oldkeys", about="성당의 큰 오르간", tags="pipe church 성당 교회",
    arts=[art("full", "크게", "Full", "pipe loud", layer("pipe pedal", hi=47, fadeHi=6, gain=-3)), art("soft", "잔잔하게", "Soft", "pipe quiet")],
    macros=[bright(8), knob("낮은 음", 0.5, ("fx.low", -8, 8)), knob("울림", 0.55, ("fx.reverb", 0, 0.9)), knob("울림 길이", 0.6, ("fx.reverbTime", 0.8, 6), unit="s"), width()],
    values={"play.range": 6, "play.openness": 0, "play.release": 0.35, "play.releaseHigh": 1, "play.modVibrato": 0, "fx.room": 1, "fx.preDelay": 0.03, "fx.lowAt": 130}, keys=(36, 96))
add("harpsichord", "하프시코드", "piano", pack="oldkeys", arts=[art("sus", "기본", "", "harpsichord")], about="바로크 시대의 뜯는 건반", tags="harpsichord baroque 바로크 쳄발로", noiseGroup="harpsichord up",
    macros=[bright(8), verb(0.25), squeeze(0.1), knob("건반 소리", 0.5, ("play.noise", -50, -4)), width()],
    values={"play.range": 8, "play.openness": 0.5, "play.release": 0.12, "play.modVibrato": 0, "fx.room": 1, "fx.reverbTime": 1.5}, keys=(29, 91))
add("house-piano", "하우스 피아노", "piano", pack="grand", arts=SUS, about="90년대 클럽 코드 연주", tags="house rave 하우스 레이브 개러지",
    macros=[knob("밝기", 0.6, ("fx.high", -4, 12)), knob("누르기", 0.75, ("fx.squeeze", 0, 1)), verb(0.2), release(0.03, 0.6, 0.45), knob("고르게", 0.75, ("play.range", 40, 10)), width(0.6)],
    values={**GRAND, "play.openness": 0.6, "fx.lowCut": 140, "fx.mid": 3, "fx.midAt": 1800, "fx.room": 2, "fx.reverbTime": 1.2, "fx.highAt": 4500, "play.noise": -60}, keys=(36, 96))
add("fm-ep", "FM 일렉 피아노", "epiano", pack="fmkeys", arts=[art("sus", "기본", "", "ep")], about="80년대 발라드의 그 소리", tags="fm dx 80s 발라드 시티팝",
    macros=[bright(), knob("코러스", 0.45, ("fx.chorus", 0, 1)), verb(0.3), release(0.05, 1.5, 0.42), knob("에코", 0.0, ("fx.echo", 0, 0.6)), width()],
    values={"play.range": 24, "play.openness": 1.2, "play.releaseHigh": 0.75, "fx.room": 2, "fx.reverbTime": 2.0, "fx.chorusRate": 0.8})
add("fm-clav", "FM 클라비", "epiano", pack="fmkeys", arts=[art("sus", "기본", "", "clav")], about="짧고 뾰족한 펑크 건반", tags="clav funk 펑크",
    macros=[bright(), knob("거칠게", 0.25, ("fx.drive", 0, 22)), knob("페이저", 0.35, ("fx.phaser", 0, 1)), squeeze(0.4), verb(0.1), release(0.02, 0.4, 0.3)],
    values={"play.range": 20, "play.openness": 1.5, "fx.amp": 1, "fx.phaserRate": 0.5, "fx.room": 0, "fx.reverbTime": 0.6})

# ==== 현악 ====
def section(kind):
    s = "" if kind == "sus" else " " + kind
    return [layer("basses" + s, hi=47, fadeHi=5, pan=0.4, gain=-1), layer("cellos" + s, lo=36, hi=62, fadeLo=3, fadeHi=8, pan=0.25),
            layer("violas" + s, lo=48, hi=76, fadeLo=6, fadeHi=9, pan=0.05, gain=-1), layer("violins" + s, lo=55, hi=103, fadeLo=7, pan=-0.35),
            layer("violins" + s, lo=57, hi=103, fadeLo=7, pan=0.1, cents=7, shift=2, delay=0.014, gain=-3)]
STRING_ARTS = [art("sus", "길게", "Sus", *section("sus")), art("spic", "스피카토", "Spic", *section("spic"), play__release=0.35, play__attack=0),
               art("pizz", "피치카토", "Pizz", *section("pizz"), play__release=0.6, play__attack=0), art("trem", "트레몰로", "Trem", *section("trem"))]
STRINGS = {"play.range": 22, "play.openness": 0.9, "play.releaseHigh": 0.85, "play.modVibrato": 0, "play.human": 0.3, "fx.room": 1, "fx.preDelay": 0.02, "fx.reverbTone": 0.45}
STRING_KNOBS = lambda rev, att, tone=0.5: [knob("밝기", tone, ("fx.high", -12, 7)), knob("부드럽게", att, ("play.attack", 0, 1.2, 2), unit="s"), knob("여운", 0.45, ("play.release", 0.08, 2.0, 2), unit="s"),
                                           verb(rev, 0.9), knob("울림 길이", 0.4, ("fx.reverbTime", 0.8, 5), unit="s"), knob("고르게", 0.4, ("play.range", 34, 6)), knob("두껍게", 0.0, ("fx.ensemble", 0, 0.8)), width()]
add("strings", "현악 앙상블", "strings", pack="strings", arts=STRING_ARTS, macros=STRING_KNOBS(0.32, 0.12), values=STRINGS, about="바이올린부터 콘트라베이스까지 한 건반에", tags="string section orchestra 오케스트라", keys=(28, 96))
add("strings-warm", "따뜻한 현악", "strings", pack="strings", arts=STRING_ARTS, macros=STRING_KNOBS(0.42, 0.52, 0.28), values={**STRINGS, "play.cutoff": 6500, "fx.low": 2, "fx.lowAt": 200}, about="발라드 뒤에 천천히 깔려요", tags="warm slow ballad 발라드 잔잔한", keys=(28, 96))
add("strings-pizz", "피치카토", "strings", pack="strings", arts=[STRING_ARTS[2], STRING_ARTS[1], STRING_ARTS[0], STRING_ARTS[3]], macros=STRING_KNOBS(0.3, 0.0, 0.55), values=STRINGS, about="손가락으로 톡톡 뜯는 현악", tags="pizzicato 통통", keys=(28, 96))
add("strings-epic", "시네마틱 현악", "strings", pack="strings", about="한 옥타브 아래까지 겹친 큰 소리", tags="cinematic epic 영화 웅장한", keys=(36, 96),
    arts=[dict(a, layers=a["layers"] + [layer("cellos" + ("" if a["id"] == "sus" else " " + a["id"]), lo=48, hi=88, semis=-12, shift=-12, pan=0.3, gain=-4), layer("basses" + ("" if a["id"] == "sus" else " " + a["id"]), lo=36, hi=59, semis=-12, shift=-12, pan=0.4, gain=-5)]) for a in STRING_ARTS],
    macros=STRING_KNOBS(0.5, 0.05, 0.55), values={**STRINGS, "fx.low": 3, "fx.lowAt": 110, "fx.squeeze": 0.35})
add("violin", "솔로 바이올린", "strings", pack="violin", about="한 음씩 이어지는 독주", tags="solo violin 독주", keys=(55, 96),
    arts=[art("sus", "길게", "Sus", "sus"), art("spic", "스피카토", "Spic", "spic", play__mono=0, play__release=0.3), art("pizz", "피치카토", "Pizz", "pizz", play__mono=0, play__release=0.5), art("trem", "트레몰로", "Trem", "trem", play__mono=0)],
    macros=[knob("밝기", 0.45, ("fx.high", -12, 7)), knob("부드럽게", 0.15, ("play.attack", 0, 0.8, 2), unit="s"), knob("이어지기", 0.4, ("play.glide", 0, 0.25)), verb(0.34, 0.9), knob("비브라토", 0.15, ("play.vibrato", 0, 40)), release(0.05, 1.0, 0.45)],
    values={**STRINGS, "play.mono": 1, "play.vibratoDelay": 0.5, "fx.reverbTime": 2.2, "fx.mid": -2, "fx.midAt": 2800})
add("cello", "솔로 첼로", "strings", pack="cello", about="낮고 깊은 독주", tags="solo cello 독주", keys=(36, 76),
    arts=[art("sus", "길게", "Sus", "sus"), art("stac", "스타카토", "Stac", "stac", play__mono=0, play__release=0.3), art("pizz", "피치카토", "Pizz", "pizz", play__mono=0, play__release=0.6)],
    macros=[knob("밝기", 0.5, ("fx.high", -12, 7)), knob("부드럽게", 0.15, ("play.attack", 0, 0.8, 2), unit="s"), knob("이어지기", 0.4, ("play.glide", 0, 0.25)), verb(0.3, 0.9), knob("비브라토", 0.4, ("play.vibrato", 0, 40)), release(0.05, 1.0, 0.45)],
    values={**STRINGS, "play.mono": 1, "play.vibratoRate": 5.4, "fx.reverbTime": 2.2, "fx.low": 1, "fx.lowAt": 160})
add("contrabass", "솔로 콘트라베이스", "strings", pack="strings", about="활로 켜는 가장 낮은 현", tags="double bass arco 활 저음", keys=(24, 60),
    arts=[art("sus", "길게", "Sus", "basses"), art("spic", "스피카토", "Spic", "basses spic", play__mono=0, play__release=0.3), art("pizz", "피치카토", "Pizz", "basses pizz", play__mono=0, play__release=0.6), art("trem", "트레몰로", "Trem", "basses trem", play__mono=0)],
    macros=[knob("밝기", 0.5, ("fx.high", -12, 7)), knob("부드럽게", 0.15, ("play.attack", 0, 0.8, 2), unit="s"), knob("이어지기", 0.4, ("play.glide", 0, 0.25)), verb(0.26, 0.9), release(0.05, 1.0, 0.45)],
    values={**STRINGS, "play.mono": 1, "fx.reverbTime": 2.0, "fx.low": 1, "fx.lowAt": 90})
add("harp", "하프", "strings", pack="harp", arts=SUS, about="또르르 흐르는 하프", tags="harp 하프 글리산도", keys=(24, 103),
    macros=[bright(8), verb(0.32, 0.9), knob("고르게", 0.4, ("play.range", 34, 8)), release(0.1, 4.0, 0.6), width()],
    values={"play.openness": 1.5, "play.modVibrato": 0, "play.spread": 0.35, "play.releaseHigh": 0.8, "fx.room": 1, "fx.reverbTime": 2.4})

# ==== 금관 ====
BRASS = {"play.range": 20, "play.openness": 1.6, "play.release": 0.12, "play.releaseHigh": 0.95, "play.human": 0.35, "play.vibratoDelay": 0.4, "fx.room": 1, "fx.reverbTime": 1.8, "fx.preDelay": 0.015}
def brasses(kind):
    s = " " + kind if kind else ""
    return [layer("tuba" + s, hi=43, fadeHi=5, pan=0.2), layer("trombone" + s, lo=36, hi=67, fadeLo=4, fadeHi=7, pan=0.3), layer("trombone" + s, lo=40, hi=67, fadeLo=4, fadeHi=7, pan=-0.05, cents=-8, shift=-2, delay=0.011, gain=-2),
            layer("horn" + s, lo=48, hi=74, fadeLo=5, fadeHi=8, pan=-0.45, gain=-3), layer("trumpet" + s, lo=58, hi=88, fadeLo=6, pan=-0.2), layer("trumpet" + s, lo=58, hi=88, fadeLo=6, pan=0.15, cents=9, shift=2, delay=0.009, gain=-2)]
BRASS_KNOBS = lambda rev: [knob("밝기", 0.5, ("fx.high", -12, 8), ("play.cutoff", 4000, 20000, 0.5)), knob("부드럽게", 0.08, ("play.attack", 0, 0.8, 2), unit="s"), release(0.03, 0.8, 0.35), verb(rev, 0.8), squeeze(0.25), knob("거칠게", 0.0, ("fx.drive", 0, 18))]
add("brass", "브라스 섹션", "brass", pack="brass", arts=[art("sus", "길게", "Sus", *brasses("")), art("stac", "짧게", "Stac", *brasses("stac"), play__release=0.25)], macros=BRASS_KNOBS(0.22) + [width()], values=BRASS, about="트럼펫 · 호른 · 트롬본 · 튜바", tags="brass section 관악 펑크 빅밴드", keys=(28, 84))
SOLO = {**BRASS, "play.mono": 1, "play.glide": 0.04}
SOLO_KNOBS = lambda rev, vib=0.35: [knob("밝기", 0.5, ("fx.high", -12, 8)), knob("부드럽게", 0.1, ("play.attack", 0, 0.8, 2), unit="s"), knob("이어지기", 0.35, ("play.glide", 0, 0.25)), knob("비브라토", vib, ("play.vibrato", 0, 45)), verb(rev, 0.8), release(0.03, 0.8, 0.35)]
add("trumpet", "트럼펫", "brass", pack="brass", arts=[art("sus", "길게", "Sus", "trumpet"), art("vib", "비브라토", "Vib", "trumpet vib"), art("stac", "짧게", "Stac", "trumpet stac", play__mono=0, play__release=0.2)], macros=SOLO_KNOBS(0.22, 0.0), values=SOLO, about="시원하게 뻗는 독주", tags="trumpet solo", keys=(54, 84))
add("trumpet-mute", "뮤트 트럼펫", "brass", pack="brass", arts=[art("sus", "길게", "Sus", "trumpet mute")], macros=SOLO_KNOBS(0.26, 0.3), values=SOLO, about="속삭이는 재즈 트럼펫", tags="mute miles jazz 재즈", keys=(54, 84))
add("horn", "프렌치 호른", "brass", pack="brass", arts=[art("sus", "길게", "Sus", "horn", layer("horn", cents=-7, shift=2, delay=0.012, pan=-0.3, gain=-3), play__mono=0), art("stac", "짧게", "Stac", "horn stac", play__mono=0, play__release=0.3)], macros=SOLO_KNOBS(0.4, 0.0), values={**SOLO, "fx.reverbTime": 2.6}, about="둥글고 웅장한", tags="horn 웅장한 영화", keys=(34, 77))
add("trombone", "트롬본", "brass", pack="brass", arts=[art("sus", "길게", "Sus", "trombone"), art("stac", "짧게", "Stac", "trombone stac", play__mono=0, play__release=0.25)], macros=SOLO_KNOBS(0.2, 0.15), values={**SOLO, "play.glide": 0.08}, about="미끄러지듯 이어지는", tags="trombone 스카 재즈", keys=(34, 72))
add("tuba", "튜바", "brass", pack="brass", arts=[art("sus", "길게", "Sus", "tuba"), art("stac", "짧게", "Stac", "tuba stac", play__mono=0, play__release=0.25)], macros=SOLO_KNOBS(0.16, 0.0), values=SOLO, about="쿵작거리는 저음", tags="tuba 행진곡 서커스", keys=(24, 58))

# ==== 목관 ====
WIND = {**SOLO, "play.range": 18, "fx.reverbTime": 1.9}
add("flute", "플루트", "wind", pack="woodwind", arts=[art("sus", "길게", "Sus", "flute"), art("exp", "깊은 비브라토", "Exp", "flute exp"), art("stac", "짧게", "Stac", "flute stac", play__mono=0, play__release=0.2)], macros=SOLO_KNOBS(0.3, 0.0), values=WIND, about="맑고 가벼운", tags="flute 플룻", keys=(60, 96))
add("oboe", "오보에", "wind", pack="woodwind", arts=[art("sus", "길게", "Sus", "oboe"), art("stac", "짧게", "Stac", "oboe stac", play__mono=0, play__release=0.2)], macros=SOLO_KNOBS(0.3, 0.0), values=WIND, about="애절한 목소리", tags="oboe", keys=(58, 90))
add("clarinet", "클라리넷", "wind", pack="woodwind", arts=[art("sus", "길게", "Sus", "clarinet"), art("stac", "짧게", "Stac", "clarinet stac", play__mono=0, play__release=0.2)], macros=SOLO_KNOBS(0.26, 0.15), values=WIND, about="둥근 나무 소리", tags="clarinet swing 스윙", keys=(50, 90))
add("bassoon", "바순", "wind", pack="woodwind", arts=[art("sus", "길게", "Sus", "bassoon"), art("stac", "짧게", "Stac", "bassoon stac", play__mono=0, play__release=0.2)], macros=SOLO_KNOBS(0.24, 0.0), values=WIND, about="익살스러운 저음", tags="bassoon", keys=(34, 72))
SAX = {**SOLO, "play.range": 18, "fx.room": 2, "fx.reverbTime": 1.6, "fx.mid": 1.5, "fx.midAt": 1200}
for i, n, k, t in (("alto", "알토 색소폰", (49, 82), "city pop 시티팝 발라드"), ("tenor", "테너 색소폰", (44, 77), "jazz 재즈"), ("soprano", "소프라노 색소폰", (56, 89), "smooth 스무스 재즈"), ("baritone", "바리톤 색소폰", (36, 70), "funk low 펑크 빅밴드")):
    add("sax-" + i, n, "wind", pack="sax", arts=[art("sus", "길게", "Sus", i)], macros=SOLO_KNOBS(0.24, 0.45) + [knob("거칠게", 0.1, ("fx.drive", 0, 20)), knob("에코", 0.0, ("fx.echo", 0, 0.6))], values=SAX, tags="sax " + t, keys=k,
        about={"alto": "80년대 발라드의 주인공", "tenor": "굵고 진한", "soprano": "가늘고 달콤한", "baritone": "낮게 으르렁"}[i])
add("recorder", "리코더", "wind", pack="world", arts=[art("sus", "길게", "Sus", "recorder")], macros=SOLO_KNOBS(0.24, 0.0), values=WIND, about="학교에서 불던 그 소리", tags="recorder 동요", keys=(62, 93))
add("ocarina", "오카리나", "wind", pack="world", arts=[art("sus", "길게", "Sus", "ocarina")], macros=SOLO_KNOBS(0.34, 0.0), values=WIND, about="흙피리", tags="ocarina 게임", keys=(66, 96))

# ==== 말렛 · 벨 ====
MALLET = {"play.range": 26, "play.openness": 1.6, "play.modVibrato": 0, "play.spread": 0.3, "play.neighbours": 1, "play.human": 0.3, "play.releaseHigh": 0.8, "fx.room": 0, "fx.reverbTime": 1.2}
MALLET_KNOBS = lambda rev, rel=0.5: [bright(8), verb(rev, 0.9), release(0.05, 3.0, rel), knob("고르게", 0.4, ("play.range", 38, 10)), squeeze(0.1), width()]
add("marimba", "마림바", "mallet", pack="mallets", arts=[art("sus", "기본", "", "marimba")], macros=MALLET_KNOBS(0.16, 0.55), values=MALLET, about="따뜻한 나무 건반", tags="marimba 나무 트로피컬", keys=(36, 96))
add("vibes", "비브라폰", "mallet", pack="mallets", arts=[art("soft", "부드러운 채", "Soft", "vibes"), art("hard", "단단한 채", "Hard", "vibes hard")], about="천천히 흔들리는 금속 건반", tags="vibraphone jazz 재즈",
    macros=[bright(8), knob("흔들림", 0.45, ("fx.tremolo", 0, 0.7)), knob("흔들림 빠르기", 0.5, ("fx.tremoloRate", 1.5, 8), unit="Hz"), verb(0.22, 0.9), release(0.1, 5.0, 0.6), width()], values={**MALLET, "fx.pan": 1, "fx.room": 1, "fx.reverbTime": 1.8}, keys=(53, 89))
add("xylophone", "실로폰", "mallet", pack="mallets", arts=[art("sus", "기본", "", "xylophone")], macros=MALLET_KNOBS(0.18), values=MALLET, about="또각또각 경쾌한", tags="xylophone 동요 만화", keys=(60, 108))
add("glock", "글로켄슈필", "mallet", pack="mallets", arts=[art("sus", "기본", "", "glock")], macros=MALLET_KNOBS(0.28, 0.7), values=MALLET, about="반짝이는 작은 종", tags="glockenspiel bell 반짝 크리스마스", keys=(72, 108))
add("musicbox", "오르골", "mallet", pack="mallets", arts=[art("sus", "기본", "", layer("glock", lo=60, gain=-2), layer("kalimba", gain=-4, cents=4), layer("glock", lo=60, semis=12, shift=12, gain=-16, delay=0.004))], macros=[bright(8), verb(0.32, 0.9), release(0.1, 3.0, 0.65), knob("낡은 정도", 0.3, ("play.human", 0.2, 1), ("fx.highCut", 16000, 4000)), width()], values={**MALLET, "fx.room": 2, "fx.reverbTime": 1.8, "fx.lowCut": 250}, about="태엽을 감아 돌리는", tags="music box orgel 오르골 자장가", keys=(60, 100))
add("tubular", "튜블러 벨", "mallet", pack="mallets", arts=[art("sus", "기본", "", "tubular")], macros=MALLET_KNOBS(0.38, 0.8), values={**MALLET, "fx.room": 1, "fx.reverbTime": 3}, about="교회 종처럼 크게 울리는", tags="tubular bells chime 교회 크리스마스", keys=(55, 79))
add("kalimba", "칼림바", "mallet", pack="mallets", arts=[art("sus", "기본", "", "kalimba")], macros=MALLET_KNOBS(0.24, 0.6), values=MALLET, about="엄지로 튕기는 엄지 피아노", tags="kalimba thumb piano 힐링", keys=(52, 92))
add("handchime", "핸드 차임", "mallet", pack="mallets", arts=[art("sus", "기본", "", "chimes")], macros=MALLET_KNOBS(0.35, 0.8), values={**MALLET, "fx.room": 1, "fx.reverbTime": 2.6}, about="맑고 둥근 손종", tags="hand chime bell 잔잔한", keys=(55, 96))
add("timpani", "팀파니", "mallet", pack="timpani", arts=[art("hit", "치기", "Hit", "hit"), art("roll", "굴리기", "Roll", "roll", play__release=0.4)], about="오케스트라의 큰북 다섯 개", tags="timpani kettle drum 오케스트라 웅장한 영화", keys=(36, 60),
    macros=[bright(8), knob("묵직하게", 0.5, ("fx.low", -6, 7)), verb(0.34, 0.9), release(0.1, 4.0, 0.7), knob("고르게", 0.4, ("play.range", 38, 10)), width()],
    values={**MALLET, "play.neighbours": 0, "fx.lowAt": 100, "fx.room": 1, "fx.reverbTime": 2.4})
add("steeldrum", "스틸 드럼", "mallet", pack="steeldrum", arts=SUS, macros=MALLET_KNOBS(0.18, 0.5), values={**MALLET, "play.neighbours": 0}, about="카리브해 바닷가", tags="steel drum tropical 트로피컬 여름", keys=(55, 88))

# ==== 세계 악기 ====
add("dantranh", "단짜인", "world", pack="world", arts=[art("sus", "기본", "", "dantranh")], about="가야금을 닮은 베트남 쟁", tags="zither dan tranh koto 가야금 동양", keys=(43, 88),
    macros=[bright(8), knob("비브라토", 0.3, ("play.vibrato", 0, 60)), verb(0.22, 0.9), release(0.1, 3.0, 0.55), knob("고르게", 0.4, ("play.range", 34, 8)), knob("에코", 0.0, ("fx.echo", 0, 0.6))],
    values={"play.openness": 1.4, "play.bendRange": 3, "play.neighbours": 1, "play.human": 0.35, "play.vibratoRate": 5.8, "play.vibratoDelay": 0.25, "fx.room": 0, "fx.reverbTime": 1.3})
add("erhu", "얼후", "world", pack="world", arts=[art("sus", "길게", "Sus", "erhu"), art("stac", "짧게", "Stac", "erhu stac", play__mono=0, play__release=0.2)], macros=SOLO_KNOBS(0.3, 0.35), values={**WIND, "play.glide": 0.07}, about="해금을 닮은 중국의 두 줄 악기", tags="erhu haegeum 해금 동양", keys=(57, 88))
add("harmonica", "하모니카", "world", pack="world", arts=[art("sus", "길게", "Sus", "harmonica", play__mono=0)], macros=SOLO_KNOBS(0.2, 0.0) + [knob("거칠게", 0.15, ("fx.drive", 0, 22))], values=WIND, about="포크송의 하모니카", tags="harmonica folk blues 포크 블루스", keys=(60, 96))
add("accordion", "아코디언", "world", pack="world", arts=[art("sus", "기본", "", "accordion")], about="항구의 술집 같은", tags="accordion tango 탱고 트로트", keys=(53, 93),
    macros=[bright(8), knob("떨림", 0.35, ("fx.chorus", 0, 1)), knob("부드럽게", 0.1, ("play.attack", 0, 0.5, 2), unit="s"), verb(0.16), release(0.03, 0.5, 0.35), width()],
    values={"play.range": 14, "play.openness": 0.6, "play.modVibrato": 15, "fx.chorusRate": 5.2, "fx.chorusDepth": 0.08, "fx.room": 0, "fx.reverbTime": 1.0})
add("ukulele", "우쿨렐레", "guitar", pack="world", arts=[art("sus", "기본", "", "ukulele")], macros=[bright(8), verb(0.16), knob("고르게", 0.4, ("play.range", 34, 10)), release(0.05, 1.5, 0.45), knob("사람 손", 0.5, ("play.human", 0, 1)), width()],
    values={"play.openness": 2.4, "play.neighbours": 1, "play.spread": 0.1, "fx.room": 0, "fx.reverbTime": 0.8}, about="바닷가의 작은 기타", tags="ukulele hawaii 여름", keys=(57, 88))


# ==== 신스 ====
def synth(id, name, category, macros, about, tags="", keys=(24, 100), **v):
    add(id, name, category, engine="synth", macros=macros, about=about, tags=tags, keys=keys, values={k.replace("__", "."): x for k, x in v.items()})


CUT = lambda start, lo=200, hi=18000: knob("필터", start, ("synth.cutoff", lo, hi, 2.5), unit="Hz")
RES = lambda start=0.1: knob("울음", start, ("synth.reso", 0, 0.95))
REL = lambda start=0.4, hi=3.0: knob("여운", start, ("synth.release", 0.02, hi, 2.2), unit="s")
ATT = lambda start=0.0, hi=2.0: knob("부드럽게", start, ("synth.attack", 0.002, hi, 2.2), unit="s")
WIDE = lambda start=0.5, hi=40: knob("퍼지기", start, ("synth.detune", 0, hi))
ECHO = lambda start=0.2: knob("에코", start, ("fx.echo", 0, 0.75))
DIRT = lambda start=0.0, hi=24: knob("거칠게", start, ("fx.drive", 0, hi))
BODY = lambda start, lo=0.05, hi=1.5: knob("길이", start, ("synth.decay", lo, hi, 2), ("synth.fDecay", lo * 0.6, hi * 0.7, 2), unit="s")

synth("supersaw", "슈퍼소우 리드", "lead", [CUT(0.78), WIDE(0.5), REL(0.38), ATT(0.0), verb(0.3), ECHO(0.18), squeeze(0.35), width()], "일곱 겹 톱니가 활짝 펼쳐져요", "supersaw edm trance 트랜스", (48, 96),
      synth__unison=7, synth__spread=0.95, synth__wave2=0, synth__level2=0.55, synth__semis2=12, synth__envCut=0.6, synth__fDecay=0.3, synth__sustain=0.9, fx__lowCut=130, fx__room=2, fx__reverbTime=2.2, fx__echoBeats=0.75)
synth("hardlead", "하드 리드", "lead", [CUT(0.8), WIDE(0.45), DIRT(0.6, 30), REL(0.3), verb(0.3), ECHO(0.2), knob("미끄러지기", 0.25, ("synth.glide", 0, 0.3)), squeeze(0.55)], "하드스타일과 하드하우스의 찢어지는 리드", "hardstyle hardhouse rave gabber 하드하우스 개버", (48, 91),
      synth__unison=7, synth__spread=0.7, synth__wave2=1, synth__level2=0.7, synth__semis2=0, synth__mono=1, synth__lfoPitch=9, synth__lfoDelay=0.3, synth__lfoRate=5.6, fx__amp=0, fx__mid=4, fx__midAt=1700, fx__midQ=0.7, fx__lowCut=180, fx__room=2, fx__reverbTime=1.9, fx__echoBeats=0.5)
synth("sawlead", "톱니 리드", "lead", [CUT(0.62), RES(0.15), knob("미끄러지기", 0.3, ("synth.glide", 0, 0.3)), knob("비브라토", 0.35, ("synth.lfoPitch", 0, 40)), WIDE(0.25), verb(0.22), ECHO(0.28), DIRT(0.1)], "한 음씩 치는 기본 리드", "saw mono lead 솔로", (48, 96),
      synth__unison=2, synth__spread=0.35, synth__wave2=0, synth__level2=0.6, synth__cents2=7, synth__mono=1, synth__envCut=1.4, synth__fDecay=0.4, synth__lfoDelay=0.45, synth__lfoRate=5.4, synth__release=0.15, fx__room=2, fx__reverbTime=1.7)
synth("squarelead", "네모 리드", "lead", [CUT(0.72), knob("폭 흔들기", 0.25, ("synth.sweep", 0, 1)), knob("미끄러지기", 0.2, ("synth.glide", 0, 0.3)), knob("비브라토", 0.3, ("synth.lfoPitch", 0, 40)), verb(0.18), ECHO(0.25), REL(0.25)], "속이 빈 게임기 같은 리드", "square chip game 게임 레트로", (48, 100),
      synth__wave1=1, synth__mono=1, synth__lfoDelay=0.35, synth__lfoRate=6, synth__sub=0.15, fx__room=2, fx__reverbTime=1.4)
synth("softlead", "휘파람 리드", "lead", [CUT(0.55), knob("숨소리", 0.25, ("synth.noise", 0, 0.25)), knob("미끄러지기", 0.45, ("synth.glide", 0, 0.35)), knob("비브라토", 0.4, ("synth.lfoPitch", 0, 40)), verb(0.36), ECHO(0.3), ATT(0.12)], "동그란 사인파에 숨소리를 얹었어요", "sine whistle lofi 로파이 잔잔한", (55, 100),
      synth__wave1=3, synth__wave2=2, synth__level2=0.35, synth__mono=1, synth__lfoDelay=0.3, synth__lfoRate=5.1, synth__release=0.25, fx__room=1, fx__reverbTime=2.4)
synth("voxlead", "보컬 리드", "lead", [CUT(0.6), knob("입 모양", 0.4, ("fx.midAt", 600, 2600, 1.4)), knob("미끄러지기", 0.4, ("synth.glide", 0, 0.35)), knob("비브라토", 0.4, ("synth.lfoPitch", 0, 40)), verb(0.3), ECHO(0.28), WIDE(0.3)], "사람 목소리를 닮은 리드", "vocal formant 퓨처베이스", (50, 91),
      synth__wave1=5, synth__unison=3, synth__spread=0.5, synth__mono=1, synth__lfoDelay=0.3, synth__lfoRate=5.3, synth__release=0.2, fx__mid=8, fx__midQ=1.6, fx__room=2, fx__reverbTime=2.0)
synth("hoover", "레이브 후버", "lead", [CUT(0.7), WIDE(0.6, 50), knob("떨어지기", 0.5, ("synth.drop", 0, 14)), knob("폭 흔들기", 0.7, ("synth.sweep", 0, 1)), knob("미끄러지기", 0.4, ("synth.glide", 0, 0.35)), verb(0.28), DIRT(0.35), ECHO(0.15)], "90년대 레이브의 청소기 소리", "hoover rave hardcore 하드코어 정글", (36, 84),
      synth__wave1=1, synth__wave2=0, synth__level2=0.8, synth__semis2=-12, synth__unison=5, synth__spread=0.8, synth__sweepRate=3.4, synth__dropTime=0.16, synth__mono=1, synth__alwaysGlide=1, synth__release=0.2, fx__chorus=0.5, fx__chorusRate=0.9, fx__room=2, fx__reverbTime=1.6, fx__mid=2, fx__midAt=1100)

synth("synthbrass", "신스 브라스", "pad", [CUT(0.5), knob("터지기", 0.55, ("synth.envCut", 0, 4)), ATT(0.12), REL(0.35), WIDE(0.35), knob("코러스", 0.45, ("fx.chorus", 0, 1)), verb(0.24), squeeze(0.3)], "80년대 팝의 빵빵한 화음", "synth brass jump 80s 시티팝 레트로", (36, 91),
      synth__unison=2, synth__spread=0.6, synth__wave2=0, synth__level2=0.8, synth__cents2=9, synth__fAttack=0.05, synth__fDecay=0.5, synth__fSustain=0.55, synth__sustain=0.9, synth__velCut=0.8, fx__room=2, fx__reverbTime=1.8, fx__chorusRate=0.6, fx__lowCut=80)
synth("warmpad", "따뜻한 패드", "pad", [CUT(0.42), ATT(0.62), REL(0.7, 5), WIDE(0.35), knob("두껍게", 0.5, ("fx.ensemble", 0, 1)), verb(0.42, 0.9), knob("움직임", 0.3, ("synth.lfoCut", 0, 1.6))], "포근하게 깔리는 아날로그 패드", "warm analog 잔잔한 발라드", (36, 91),
      synth__unison=5, synth__spread=0.9, synth__wave2=0, synth__level2=0.5, synth__cents2=-8, synth__sub=0.15, synth__lfoRate=0.18, synth__velCut=0.3, fx__room=1, fx__reverbTime=3.4, fx__lowCut=60)
synth("stringmachine", "스트링 머신", "pad", [CUT(0.66), ATT(0.38), REL(0.55, 4), knob("두껍게", 0.9, ("fx.ensemble", 0, 1)), knob("페이저", 0.0, ("fx.phaser", 0, 1)), verb(0.32, 0.9), knob("옥타브 위", 0.5, ("synth.level2", 0, 1))], "70년대 합주기의 떨리는 현악", "string machine disco 디스코 시티팝", (36, 96),
      synth__wave1=0, synth__wave2=0, synth__semis2=12, synth__drift=0.5, synth__velCut=0, synth__velocity=0.2, fx__room=1, fx__reverbTime=2.4, fx__lowCut=160, fx__phaserRate=0.2)
synth("choirpad", "목소리 패드", "pad", [CUT(0.55), ATT(0.55), REL(0.65, 5), knob("입 모양", 0.35, ("fx.midAt", 450, 2400, 1.4)), knob("두껍게", 0.55, ("fx.ensemble", 0, 1)), verb(0.5, 0.95), knob("숨소리", 0.2, ("synth.noise", 0, 0.2))], "아- 하고 길게 끄는 합창 같은", "choir vocal 합창 몽환", (41, 86),
      synth__wave1=5, synth__unison=5, synth__spread=0.9, synth__detune=16, synth__lfoPitch=6, synth__lfoRate=4.6, fx__mid=6, fx__midQ=1.3, fx__room=1, fx__reverbTime=3.6, fx__lowCut=120)
synth("glasspad", "유리 패드", "pad", [CUT(0.7), ATT(0.5), REL(0.75, 6), knob("반짝임", 0.45, ("synth.fm", 0, 2.4)), verb(0.55, 0.95), ECHO(0.3), WIDE(0.3)], "차갑고 투명하게 번지는", "glass crystal ambient 몽환 앰비언트", (48, 100),
      synth__wave1=3, synth__fmRatio=7, synth__fmHold=0.35, synth__fmDecay=1.6, synth__wave2=6, synth__level2=0.35, synth__semis2=12, synth__unison=3, synth__spread=0.9, fx__room=1, fx__reverbTime=5, fx__lowCut=150, fx__echoBeats=1.5, fx__echoFeedback=0.5)
synth("sweeppad", "스윕 패드", "pad", [CUT(0.28), knob("쓸어 올리기", 0.6, ("synth.envCut", 0, 6)), knob("걸리는 시간", 0.5, ("synth.fAttack", 0.2, 6, 1.6), unit="s"), RES(0.35), REL(0.7, 5), verb(0.42, 0.9), WIDE(0.4)], "필터가 천천히 열려요", "sweep trance 트랜스 빌드업", (36, 88),
      synth__unison=7, synth__spread=0.95, synth__fSustain=0.7, synth__fDecay=3, synth__attack=0.4, fx__phaser=0.3, fx__phaserRate=0.12, fx__room=1, fx__reverbTime=3.2, fx__lowCut=80)
synth("darkpad", "어두운 패드", "pad", [CUT(0.3), ATT(0.66), REL(0.75, 6), knob("일그러짐", 0.3, ("synth.fm", 0, 3)), knob("움직임", 0.5, ("synth.lfoCut", 0, 2)), verb(0.5, 0.95), DIRT(0.2)], "무겁고 불길하게 깔리는", "dark drone horror 공포 백룸 앰비언트", (24, 72),
      synth__wave1=2, synth__fmRatio=0.5, synth__fmHold=0.8, synth__wave2=0, synth__level2=0.35, synth__cents2=-14, synth__unison=3, synth__spread=0.8, synth__sub=0.3, synth__lfoRate=0.11, synth__drift=0.8, fx__room=1, fx__reverbTime=5.5, fx__reverbTone=0.25)

synth("pluck", "플럭", "pluck", [CUT(0.3, 120, 6000), knob("튕기기", 0.6, ("synth.envCut", 0, 6)), BODY(0.45), RES(0.15), WIDE(0.3), verb(0.3), ECHO(0.3), REL(0.3, 1.5)], "톡 하고 튕기는 기본 플럭", "pluck edm 통통", (40, 96),
      synth__unison=3, synth__spread=0.7, synth__wave2=1, synth__level2=0.4, synth__sustain=0, fx__room=2, fx__reverbTime=1.8, fx__echoBeats=0.75)
synth("tranceplk", "트랜스 플럭", "pluck", [CUT(0.42, 200, 9000), knob("튕기기", 0.6, ("synth.envCut", 0, 6)), BODY(0.38), WIDE(0.55), verb(0.36), ECHO(0.42), squeeze(0.3), width()], "겹겹이 펼쳐지는 아르페지오용", "trance arp uplifting 트랜스 아르페지오", (45, 100),
      synth__unison=7, synth__spread=0.95, synth__wave2=0, synth__level2=0.5, synth__semis2=12, synth__sustain=0, synth__release=0.25, fx__lowCut=150, fx__room=2, fx__reverbTime=2.4, fx__echoBeats=0.75, fx__echoFeedback=0.45)
synth("housestab", "하우스 스탭", "pluck", [CUT(0.4, 150, 9000), knob("튕기기", 0.5, ("synth.envCut", 0, 6)), BODY(0.42), RES(0.3), DIRT(0.2), verb(0.28), ECHO(0.2), squeeze(0.5)], "코드 하나로 치는 짧은 스탭", "house stab garage 개러지 하우스 딥하우스", (40, 88),
      synth__wave1=0, synth__wave2=1, synth__level2=0.7, synth__semis2=0, synth__cents2=8, synth__unison=2, synth__spread=0.6, synth__sustain=0, synth__release=0.12, fx__chorus=0.35, fx__chorusRate=0.5, fx__room=2, fx__reverbTime=1.3, fx__lowCut=120)
synth("organstab", "개러지 오르간", "pluck", [knob("단단하게", 0.5, ("synth.fm", 0, 4)), BODY(0.42, 0.06, 1.2), CUT(0.62), DIRT(0.25), verb(0.2), ECHO(0.12), squeeze(0.45), REL(0.12, 1.0)], "90년대 하우스의 톡톡 튀는 오르간", "organ garage house speed 스피드 개러지 하우스", (36, 88),
      synth__wave1=7, synth__fmRatio=2, synth__fmDecay=0.05, synth__wave2=3, synth__level2=0.6, synth__semis2=-12, synth__sustain=0, fx__room=2, fx__reverbTime=1.0)
synth("fmbell", "FM 벨", "pluck", [knob("쇳소리", 0.45, ("synth.fm", 0, 7)), BODY(0.62, 0.2, 4), knob("종류", 0.5, ("synth.fmRatio", 1.4, 5.6)), verb(0.4, 0.9), ECHO(0.3), REL(0.6, 4), knob("코러스", 0.3, ("fx.chorus", 0, 1))], "맑고 차가운 디지털 종", "bell fm digital 반짝 크리스마스", (55, 103),
      synth__wave1=3, synth__fmDecay=0.9, synth__fmHold=0.1, synth__sustain=0, synth__velCut=0.2, fx__room=1, fx__reverbTime=3, fx__echoBeats=0.75)
synth("chiplead", "8비트", "pluck", [knob("폭", 0.25, ("synth.width", 0.5, 0.1)), BODY(0.5, 0.05, 2), knob("비브라토", 0.2, ("synth.lfoPitch", 0, 60)), knob("거친 노이즈", 0.0, ("synth.noise", 0, 0.8)), ECHO(0.2), verb(0.08)], "옛날 게임기 소리", "8bit chiptune nes 칩튠 키젠", (48, 100),
      synth__wave1=1, synth__drift=0, synth__velCut=0, synth__sustain=0.35, synth__release=0.03, synth__lfoRate=7, synth__lfoDelay=0.2, fx__room=0, fx__reverbTime=0.5)

synth("sub", "서브 베이스", "synbass", [knob("배음", 0.2, ("synth.level2", 0, 0.6)), DIRT(0.12), knob("미끄러지기", 0.2, ("synth.glide", 0, 0.3)), REL(0.2, 1.0), squeeze(0.3)], "몸으로 느끼는 가장 낮은 소리", "sub deep 808 딥", (24, 55),
      synth__wave1=3, synth__wave2=2, synth__mono=1, synth__drift=0, synth__velCut=0, synth__attack=0.006, fx__highCut=2500)
synth("bass808", "808 베이스", "synbass", [knob("때리기", 0.5, ("synth.drop", 0, 24)), BODY(0.6, 0.2, 4), DIRT(0.4), knob("미끄러지기", 0.35, ("synth.glide", 0, 0.3)), squeeze(0.3), knob("밝기", 0.5, ("fx.high", -12, 12))], "킥처럼 때리고 길게 끌어요", "808 trap hiphop 트랩 힙합", (24, 55),
      synth__wave1=3, synth__sustain=0, synth__dropTime=0.035, synth__mono=1, synth__alwaysGlide=0, synth__drift=0, synth__velCut=0, synth__attack=0.001, synth__release=0.12, fx__highAt=1200)
synth("reese", "리스 베이스", "synbass", [CUT(0.36, 80, 6000), WIDE(0.55, 60), DIRT(0.45), knob("움직임", 0.4, ("synth.lfoCut", 0, 2)), knob("서브", 0.6, ("synth.sub", 0, 0.8)), knob("미끄러지기", 0.2, ("synth.glide", 0, 0.3)), squeeze(0.4)], "어긋난 톱니가 으르렁거려요", "reese dnb jungle 드럼앤베이스 정글", (24, 60),
      synth__unison=3, synth__spread=0.45, synth__wave2=0, synth__level2=0.9, synth__cents2=-18, synth__mono=1, synth__lfoRate=0.3, synth__release=0.1, synth__follow=0.2)
synth("acid", "애시드 베이스", "synbass", [CUT(0.32, 90, 5000), RES(0.8), knob("찌르기", 0.55, ("synth.envCut", 0, 6)), knob("줄어들기", 0.4, ("synth.fDecay", 0.05, 1.4, 2), unit="s"), DIRT(0.45), knob("미끄러지기", 0.3, ("synth.glide", 0, 0.25)), ECHO(0.0)], "삐용거리는 은색 상자", "acid 303 techno 테크노", (28, 67),
      synth__wave1=0, synth__mono=1, synth__drift=0, synth__velCut=1.2, synth__sustain=0.8, synth__decay=0.6, synth__release=0.05, synth__follow=0.1)
synth("analogbass", "아날로그 베이스", "synbass", [CUT(0.36, 80, 5000), knob("튕기기", 0.42, ("synth.envCut", 0, 5)), BODY(0.5), RES(0.2), DIRT(0.2), knob("서브", 0.4, ("synth.sub", 0, 0.8)), knob("미끄러지기", 0.1, ("synth.glide", 0, 0.3)), squeeze(0.35)], "두툼하고 둥근 신스 베이스", "analog funk synthwave 신스웨이브 디스코", (24, 60),
      synth__wave1=0, synth__wave2=1, synth__level2=0.7, synth__cents2=6, synth__mono=1, synth__sustain=0.55, synth__release=0.06, synth__follow=0.25)
synth("fmbass", "FM 베이스", "synbass", [knob("쇳소리", 0.5, ("synth.fm", 0, 8)), knob("줄어들기", 0.4, ("synth.fmDecay", 0.03, 1.2, 2), unit="s"), BODY(0.6, 0.1, 3), DIRT(0.2), squeeze(0.4), knob("서브", 0.3, ("synth.sub", 0, 0.8))], "80년대 디지털의 단단한 베이스", "fm slap 80s 시티팝 퓨처펑크", (24, 60),
      synth__wave1=3, synth__fmRatio=1, synth__fmHold=0.12, synth__sustain=0.25, synth__release=0.06, synth__velCut=0.3, synth__drift=0.05)
synth("donk", "동크 베이스", "synbass", [knob("딱딱하게", 0.55, ("synth.fm", 0, 14)), knob("줄어들기", 0.35, ("synth.fmDecay", 0.02, 0.4, 2), unit="s"), BODY(0.42, 0.05, 1), knob("때리기", 0.3, ("synth.drop", 0, 24)), DIRT(0.25), squeeze(0.5)], "엇박에 넣는 통통 튀는 베이스", "donk bounce hardhouse 하드하우스 바운스 뽕짝", (28, 67),
      synth__wave1=3, synth__fmRatio=2, synth__sustain=0, synth__dropTime=0.02, synth__release=0.05, synth__velCut=0, synth__drift=0)
synth("wobble", "워블 베이스", "synbass", [CUT(0.34, 80, 6000), knob("울렁임", 0.65, ("synth.lfoCut", 0, 4)), knob("빠르기", 0.5, ("synth.lfoBeats", 1.0, 0.17)), RES(0.4), DIRT(0.5), knob("서브", 0.5, ("synth.sub", 0, 0.8)), WIDE(0.3), squeeze(0.4)], "박자에 맞춰 울렁거려요", "wobble dubstep 덥스텝 UKG", (24, 60),
      synth__wave1=0, synth__wave2=1, synth__level2=0.8, synth__unison=3, synth__spread=0.4, synth__mono=1, synth__lfoShape=1, synth__release=0.06, synth__follow=0.1)


def main():
    ids = [p["id"] for p in PATCHES]
    assert len(ids) == len(set(ids)), "같은 id 가 둘"
    order = {c: i for i, (c, _) in enumerate(CATEGORIES)}
    PATCHES.sort(key=lambda p: order[p["category"]])
    used = {p["category"] for p in PATCHES}
    out = dict(categories=[dict(id=i, name=n) for i, n in CATEGORIES if i in used], patches=PATCHES)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
        f.write("\n")
    print(f"소리 {len(PATCHES)}가지 → {os.path.relpath(OUT)}")


if __name__ == "__main__":
    main()
