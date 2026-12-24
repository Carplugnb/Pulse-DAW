"""소리 다듬기 도구: 필터 · 컴프레서 · 때리는 맛 · 포화 · 방 울림. 모든 소리는 (길이, 채널) 모양의 float64."""
import ctypes, os, subprocess, tempfile
import numpy as np
from scipy import signal

RATE = 48000
_lib = None


def _c():
    global _lib
    if _lib is None:
        here = os.path.dirname(os.path.abspath(__file__))
        out = os.path.join(tempfile.mkdtemp(prefix="pulse-dsp-"), "dsp.so")
        subprocess.run(["gcc", "-O3", "-march=native", "-shared", "-fPIC", os.path.join(here, "dsp.c"), "-o", out, "-lm"], check=True)
        _lib = ctypes.CDLL(out)
        d, l, i = ctypes.c_double, ctypes.c_long, ctypes.c_int
        p = np.ctypeslib.ndpointer(dtype=np.float64, flags="C_CONTIGUOUS")
        _lib.compress.argtypes = [p, l, i, d, d, d, d, d, d]
        _lib.transient.argtypes = [p, l, i, d, d, d]
        _lib.ring.argtypes = [p, l, d, d, d, d, d, d]
        _lib.reverb.argtypes = [p, p, p, l, d, d, d, d]
    return _lib


def db(x):
    return 20 * np.log10(np.maximum(1e-9, x))


def lin(x):
    return 10.0 ** (x / 20.0)


def two(x):
    """모노 → 스테레오"""
    return x if x.shape[1] == 2 else np.repeat(x, 2, axis=1)


def one(x):
    return x.mean(axis=1, keepdims=True)


def resample(x, sr, to=RATE):
    if sr == to:
        return x
    g = np.gcd(int(sr), int(to))
    return signal.resample_poly(x, to // g, sr // g, axis=0, window=("kaiser", 9.0))


def biquad(kind, f, gain=0.0, q=0.707, sr=RATE):
    """RBJ 쿡북 필터 하나 (sos 한 줄)"""
    f = min(f, sr * 0.49)
    w = 2 * np.pi * f / sr
    a = 10 ** (gain / 40)
    cw, sw = np.cos(w), np.sin(w)
    al = sw / (2 * q)
    if kind == "peak":
        b = [1 + al * a, -2 * cw, 1 - al * a]; c = [1 + al / a, -2 * cw, 1 - al / a]
    elif kind == "low":   # 저역 선반
        s = 2 * np.sqrt(a) * al
        b = [a * ((a + 1) - (a - 1) * cw + s), 2 * a * ((a - 1) - (a + 1) * cw), a * ((a + 1) - (a - 1) * cw - s)]
        c = [(a + 1) + (a - 1) * cw + s, -2 * ((a - 1) + (a + 1) * cw), (a + 1) + (a - 1) * cw - s]
    elif kind == "high":  # 고역 선반
        s = 2 * np.sqrt(a) * al
        b = [a * ((a + 1) + (a - 1) * cw + s), -2 * a * ((a - 1) + (a + 1) * cw), a * ((a + 1) + (a - 1) * cw - s)]
        c = [(a + 1) - (a - 1) * cw + s, 2 * ((a - 1) - (a + 1) * cw), (a + 1) - (a - 1) * cw - s]
    elif kind == "hp":
        b = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2]; c = [1 + al, -2 * cw, 1 - al]
    elif kind == "lp":
        b = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2]; c = [1 + al, -2 * cw, 1 - al]
    elif kind == "bp":
        b = [al, 0, -al]; c = [1 + al, -2 * cw, 1 - al]
    else:
        raise ValueError(kind)
    return np.array(b + c) / c[0]


def eq(x, *bands, sr=RATE):
    """eq(x, ("hp", 30), ("peak", 350, -5, 1.0), ("high", 8000, 3)) — 울림이 앞으로 새지 않게 앞에 빈 곳을 두지 않는다"""
    if not bands:
        return x
    sos = np.stack([biquad(b[0], b[1], *(b[2:3] or (0.0,)), *(b[3:4] or (0.707,)), sr=sr) for b in bands])
    return signal.sosfilt(sos, x, axis=0)


def comp(x, thr, ratio=4.0, attack=0.01, release=0.1, knee=6.0, makeup=0.0, sr=RATE):
    y = np.ascontiguousarray(x, dtype=np.float64).copy()
    _c().compress(y, y.shape[0], y.shape[1], sr, thr, ratio, knee, attack, release)
    return y * lin(makeup)


def shape(x, attack=0.0, sustain=0.0, sr=RATE):
    y = np.ascontiguousarray(x, dtype=np.float64).copy()
    _c().transient(y, y.shape[0], y.shape[1], sr, attack, sustain)
    return y


def sat(x, drive, mix=1.0, bias=0.0):
    """부드러운 포화 (4배로 올려서 하므로 접힘이 거의 없다)"""
    if drive <= 0:
        return x
    up = signal.resample_poly(x, 4, 1, axis=0)
    g = lin(drive)
    y = np.tanh(up * g + bias) - np.tanh(bias)
    y = signal.resample_poly(y / np.tanh(g), 1, 4, axis=0)[: x.shape[0]]
    return x * (1 - mix) + y * mix


def clip(x, ceiling):
    """봉우리만 둥글게 깎는다: ceiling dB 의 70% 까지는 그대로, 그 위는 천장으로 부드럽게 눌린다 (4배로 올려서)"""
    c = lin(ceiling)
    up = signal.resample_poly(x, 4, 1, axis=0)
    a = np.abs(up); knee = 0.7 * c
    y = np.where(a <= knee, up, np.sign(up) * (knee + (c - knee) * np.tanh((a - knee) / (c - knee))))
    return signal.resample_poly(y, 1, 4, axis=0)[: x.shape[0]]


def onset(x, share=0.1, sr=RATE):
    """때리기 시작한 자리 (표본): 봉우리의 share 배를 처음 넘는 곳"""
    m = np.abs(x[: int(0.25 * sr)]).max(axis=1)
    return int(np.argmax(m > m.max() * share))


def ring(seconds, f0, f1=None, fall=0.02, decay=0.2, phase=0.0, sr=RATE):
    y = np.zeros(int(seconds * sr))
    _c().ring(y, len(y), sr, f0, f0 if f1 is None else f1, fall, decay, phase)
    return y[:, None]


def verb(x, size=1.0, decay=0.8, damp=0.3, sr=RATE):
    m = np.ascontiguousarray(one(x)[:, 0])
    l, r = np.zeros_like(m), np.zeros_like(m)
    _c().reverb(m, l, r, len(m), sr, size, decay, damp)
    return np.stack([l, r], axis=1)


def pad(x, seconds, sr=RATE):
    n = int(seconds * sr)
    return x[:n] if len(x) >= n else np.vstack([x, np.zeros((n - len(x), x.shape[1]))])


def mix(*parts):
    """길이와 채널이 달라도 더한다: (소리, 크기 dB) 또는 (소리, 크기, 왼쪽-오른쪽 -1…1)"""
    parts = [p for p in parts if p is not None]
    n = max(len(p[0]) for p in parts)
    stereo = any(p[0].shape[1] == 2 or len(p) > 2 for p in parts)
    out = np.zeros((n, 2 if stereo else 1))
    for p in parts:
        y = p[0] * lin(p[1])
        if stereo:
            y = two(y)
            if len(p) > 2:
                y = y * np.array([[np.cos((p[2] + 1) * np.pi / 4), np.sin((p[2] + 1) * np.pi / 4)]]) * np.sqrt(2)
        out[: len(y)] += y
    return out


def fade_out(x, seconds, sr=RATE):
    n = min(len(x), int(seconds * sr))
    if n > 1:
        x = x.copy()
        x[-n:] *= (0.5 + 0.5 * np.cos(np.linspace(0, np.pi, n)))[:, None]
    return x


def level(x, seconds=0.06, window=0.005, sr=RATE):
    """때린 순간의 크기 (dB): 앞부분에서 5 ms 씩 잰 RMS 의 가장 큰 값"""
    m = (x[: int(seconds * sr)] ** 2).mean(axis=1)
    w = max(1, int(window * sr))
    if len(m) <= w:
        return float(db(np.sqrt(m.mean() + 1e-18)))
    c = np.cumsum(np.concatenate([[0.0], m]))
    return float(db(np.sqrt(((c[w:] - c[:-w]) / w).max() + 1e-18)))


def at(x, to):
    """때린 순간 크기를 to dB 로"""
    return x * lin(to - level(x))


def peak(x):
    return float(db(np.abs(x).max()))


def resonances(x, start=0.08, length=0.35, lo=150, hi=2500, count=2, sr=RATE):
    """꼬리에서 혼자 튀는 울림 (Hz, 얼마나 튀는지 dB)"""
    m = one(x)[int(start * sr): int((start + length) * sr), 0]
    if len(m) < 2048:
        return []
    n = 1 << 16
    f = np.abs(np.fft.rfft(m * np.hanning(len(m)), n)) ** 2
    fr = np.fft.rfftfreq(n, 1 / sr)
    sm = signal.medfilt(10 * np.log10(f[::4] + 1e-20), 301)
    d = 10 * np.log10(f[::4] + 1e-20) - sm
    fr = fr[::4]
    ok = (fr > lo) & (fr < hi)
    out = []
    d = np.where(ok, d, -99)
    for _ in range(count):
        i = int(np.argmax(d))
        if d[i] < 14:
            break
        out.append((float(fr[i]), float(d[i])))
        d[(fr > fr[i] * 0.9) & (fr < fr[i] * 1.1)] = -99
    return out
