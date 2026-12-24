"""음높이가 있는 악기의 녹음을 다듬어 소리 묶음(.psnd) 하나로 만든다.

녹음마다 앞 빈 곳을 자르고, 조율과 크기를 재서 고르게 하고, 길게 끄는 악기는 이음매 없는 고리를 찾는다.
묶음 모양은 docs/SOUNDS.md 에 있다 (앱의 src/plugins/sounds/SoundPack.cpp 가 읽는다)."""
import io, json, os, struct, sys
import numpy as np
import soundfile as sf
from scipy import signal
from scipy.ndimage import median_filter
from dsp import RATE, biquad, db, fade_out, lin, onset, resample

MAGIC = b"PULSESND"


# ---------------------------------------------------------------- 읽기와 자르기
def load(path, mono=False):
    x, sr = sf.read(path, always_2d=True, dtype="float64")
    x = resample(x, sr)
    x = signal.sosfilt(biquad("hp", 18.0)[None, :], x, axis=0)
    if mono or x.shape[1] > 2:
        x = x.mean(axis=1, keepdims=True)
    return x


def wav_loop(path):
    """WAV 에 적힌 고리 (smpl): (처음, 끝) 을 RATE 의 표본으로. 없으면 None"""
    b = open(path, "rb").read()
    i, rate, found = 12, RATE, None
    while i + 8 <= len(b):
        k, n = b[i:i + 4], struct.unpack("<I", b[i + 4:i + 8])[0]
        if k == b"fmt ":
            rate = struct.unpack("<I", b[i + 12:i + 16])[0]
        elif k == b"smpl" and struct.unpack("<I", b[i + 36:i + 40])[0] > 0:
            found = struct.unpack("<II", b[i + 52:i + 60])
        i += 8 + n + (n & 1)
    return None if found is None else (int(round(found[0] * RATE / rate)), int(round((found[1] + 1) * RATE / rate)))


def begin(x, share=0.02, before=0.0015):
    return max(0, onset(x, share) - int(before * RATE))


def start(x, share=0.02, before=0.0015):
    """소리가 나기 시작한 자리 앞에서 자른다 (앞 before 초는 남기고 부드럽게 들어온다)"""
    s = begin(x, share, before)
    y = x[s:].copy()
    n = min(len(y), int(before * RATE))
    if n > 1:
        y[:n] *= (0.5 - 0.5 * np.cos(np.linspace(0, np.pi, n)))[:, None]
    return y


def envelope(x, window=0.05):
    m = (x ** 2).mean(axis=1)
    w = max(1, int(window * RATE))
    k = len(m) // w
    return np.sqrt(m[: k * w].reshape(k, w).mean(axis=1) + 1e-20) if k else np.array([np.sqrt(m.mean() + 1e-20)])


def end(x, floor=-62.0, longest=12.0, fade=0.25):
    """봉우리보다 floor dB 아래로 내려간 뒤는 버리고, 끝을 부드럽게 없앤다"""
    e = db(envelope(x))
    over = np.nonzero(e > e.max() + floor)[0]
    n = min(len(x), int(longest * RATE), int((over[-1] + 2) * 0.05 * RATE) if len(over) else len(x))
    return fade_out(x[:n], max(0.02, fade * n / RATE))


# ---------------------------------------------------------------- 재기
def pitch(x, root, lo=0.10, hi=1.2, span=90.0, partials=(1, 2, 3, 4, 5)):
    """평균율에서 벗어난 정도 (센트). 배음마다 재서 크기와 귀가 음높이를 듣는 자리(600 Hz 언저리)로 가중한다. 못 재면 0"""
    m = x.mean(axis=1)
    a = m[int(lo * RATE): int(hi * RATE)]
    if len(a) < int(0.06 * RATE):
        a = m[int(0.01 * RATE):]
    if len(a) < 1024:
        return 0.0
    n = 1 << 19
    f = np.abs(np.fft.rfft(a * np.hanning(len(a)), n))
    base = 440.0 * 2 ** ((root - 69) / 12)
    top = f.max()
    total, weight = 0.0, 0.0
    for k in partials:
        c = base * k
        if c > RATE * 0.45:
            break
        i0, i1 = int(c * 2 ** (-span / 1200) / RATE * n), int(c * 2 ** (span / 1200) / RATE * n) + 2
        i = i0 + int(np.argmax(f[i0:i1]))
        if f[i] < top * 0.02 or i in (i0, i1 - 1):
            continue
        # 봉우리 세 점으로 더 정확하게
        l, c0, r = np.log(f[i - 1] + 1e-20), np.log(f[i] + 1e-20), np.log(f[i + 1] + 1e-20)
        d = l - 2 * c0 + r
        i = i + (0.5 * (l - r) / d if abs(d) > 1e-12 else 0.0)
        w = f[int(round(i))] ** 0.7 / (1 + (np.log2(c / 600) / 1.4) ** 2)
        total += 1200 * np.log2(i * RATE / n / c) * w
        weight += w
    return total / weight if weight else 0.0


_K = None


def loud(x, seconds=0.4):
    """귀에 들리는 크기 (dB): 라우드니스 잴 때 쓰는 필터를 지나 앞 seconds 초"""
    global _K
    if _K is None:
        _K = np.stack([biquad("high", 1500, 4.0, 0.707), biquad("hp", 38, q=0.5)])
    y = signal.sosfilt(_K, x[: int(seconds * RATE)], axis=0)
    e = envelope(y, 0.02)
    e = np.sort(e)[::-1]
    return float(db(np.sqrt((e[: max(1, int(len(e) * 0.6))] ** 2).mean())))


def centroid(x, seconds=0.4):
    m = x[: int(seconds * RATE)].mean(axis=1)
    f = np.abs(np.fft.rfft(m * np.hanning(len(m)))) ** 2
    return float((f * np.fft.rfftfreq(len(m), 1 / RATE)).sum() / (f.sum() + 1e-20))


def smooth(keys, values, width=9):
    """건반을 따라 부드럽게 이은 값 (튀는 것은 무시한다)"""
    keys, values = np.asarray(keys, float), np.asarray(values, float)
    if len(values) < 4:
        return np.full_like(values, np.median(values))
    med = median_filter(values, size=min(5, len(values) | 1), mode="nearest")
    out = np.empty_like(values)
    for i, k in enumerate(keys):
        w = np.exp(-0.5 * ((keys - k) / width) ** 2) * np.exp(-0.5 * ((values - med) / 6.0) ** 2)
        a = np.vstack([np.ones_like(keys), keys - k]).T
        c = np.linalg.lstsq(a * w[:, None] ** 0.5, values * w ** 0.5, rcond=None)[0]
        out[i] = c[0]
    return out


# ---------------------------------------------------------------- 끄는 소리의 고리
def loop(x, first=0.6, shortest=0.8, longest=4.0, fade=0.12, tries=28, level=True):
    """이음매가 안 들리는 고리를 찾아, 끝이 처음으로 녹아들게 굽는다. (소리, 시작, 끝) 을 돌려준다"""
    m = x.mean(axis=1)
    n = len(m)
    w = int(fade * RATE)
    a0, b1 = int(first * RATE), n - w - 1
    if b1 - a0 < int(shortest * RATE) + 2 * w:
        shortest = max(0.15, (b1 - a0) / RATE - 0.05)
    # 크기가 천천히 변하는 것은 펴 둔다 (고리에서 숨 쉬듯 들리지 않게)
    e = np.sqrt(np.convolve(m ** 2, np.ones(int(0.12 * RATE)) / int(0.12 * RATE), "same") + 1e-14)
    ref = np.median(e[a0:b1])
    keep = np.clip(ref / e, 0.35, 2.8)
    ramp = np.clip((np.arange(n) - a0 * 0.35) / (a0 * 0.65 + 1), 0, 1)
    y = x * (1 + (keep - 1) * ramp)[:, None] if level else x
    m = y.mean(axis=1)
    best = None
    rng = np.random.default_rng(1)
    for _ in range(tries):
        span = rng.uniform(shortest, min(longest, (b1 - a0) / RATE - 0.02))
        s = int(rng.uniform(a0, max(a0 + 1, b1 - span * RATE)))
        head = m[s - w: s]
        if len(head) < w:
            continue
        # 고리 끝을 앞뒤로 조금 옮겨 가며 파형이 가장 겹치는 곳
        c = s + int(span * RATE)
        r = int(0.03 * RATE)
        lo = max(c - r - w, w)
        area = m[lo: min(n, c + r)]
        if len(area) < w + 16:
            continue
        num = signal.fftconvolve(area, head[::-1], mode="valid")
        p = np.cumsum(np.concatenate([[0.0], area ** 2]))
        den = np.sqrt((p[w:] - p[:-w]) * (head ** 2).sum() + 1e-20)
        q = num / den[: len(num)]
        i = int(np.argmax(q))
        cut = lo + i + w
        if cut - s < int(0.1 * RATE):
            continue
        # 음색도 비슷해야 한다
        fa, fb = (np.abs(np.fft.rfft(z * np.hanning(w))) for z in (head, m[cut - w: cut]))
        tone = float((fa * fb).sum() / np.sqrt((fa ** 2).sum() * (fb ** 2).sum() + 1e-20))
        score = 0.65 * q[i] + 0.35 * tone + 0.02 * min(2.0, (cut - s) / RATE)
        if best is None or score > best[0]:
            best = (score, s, cut, float(q[i]))
    if best is None:
        return x, 0, 0, 0.0
    _, s, cut, corr = best
    # 겹치는 정도에 맞춘 이음: 같은 파형이면 곧게, 다른 파형이면 힘을 지키며
    t = np.linspace(0, 1, w)[:, None]
    up, down = t, 1 - t
    g = np.sqrt(up ** 2 + down ** 2 + 2 * max(0.0, corr) * up * down)
    y = y[:cut].copy()
    y[cut - w: cut] = (y[cut - w: cut] * down + y[s - w: s] * up) / g
    return y, s, cut, corr


def fall(x, a, b):
    """a 초에서 b 초 사이에 1초마다 몇 dB 씩 작아지는지"""
    e = db(envelope(x, 0.05))
    i, j = int(a / 0.05), max(int(a / 0.05) + 3, int(b / 0.05))
    e = e[i:j]
    if len(e) < 3:
        return 6.0
    return float(np.clip(-np.polyfit(np.arange(len(e)) * 0.05, e, 1)[0], 0.3, 60.0))


def ring_on(x, keep, length=1.2, fade=0.12):
    """치고 나면 사라지는 악기의 꼬리: keep 초까지는 녹음 그대로, 그 뒤는 고리를 돌리며 원래 빠르기로 작아지게 한다.
    (소리, (시작, 끝), 1초마다 dB) 를 돌려준다. 녹음이 짧거나 고리가 거칠면 있는 만큼 그대로"""
    if len(x) / RATE < keep + length + 0.3:
        return x, None, 0.0
    d = fall(x, max(0.2, keep - 1.0), keep + length)
    t = np.arange(len(x)) / RATE
    flat = x * (10 ** (d * np.clip(t - keep, -0.5, None) / 20))[:, None]
    flat = flat[: int((keep + length + 0.25) * RATE)]
    _, s, c, corr = loop(flat, keep, length * 0.5, length, fade, 60, level=False)
    if c == 0 or corr < 0.8:
        return x, None, 0.0
    # 고리에 들어서기 전은 녹음 그대로. 고리 안은 크기를 펴 두고 앱이 다시 줄인다
    w = int(fade * RATE)
    y = x[:c] * (10 ** (d * np.maximum(0.0, t[:c] - s / RATE) / 20))[:, None]
    head = x[s - w: s] * (10 ** (d * (t[s - w: s] - s / RATE) / 20))[:, None]
    up = np.linspace(0, 1, w)[:, None]
    g = np.sqrt(up ** 2 + (1 - up) ** 2 + 2 * corr * up * (1 - up))
    y[c - w: c] = (y[c - w: c] * (1 - up) + head * up) / g
    return y, (s, c), d


# ---------------------------------------------------------------- 묶음 쓰기
class Pack:
    def __init__(self, id, name, licence, credit, url, quality=0.5):
        self.meta = dict(id=id, name=name, licence=licence, credit=credit, url=url)
        self.quality = quality
        self.groups, self.samples, self.zones, self.data = [], [], [], io.BytesIO()
        self.seconds = 0.0

    def group(self, name, **about):
        self.groups.append(dict(name=name, **about))
        return len(self.groups) - 1

    def sample(self, x, looped=None, quality=None, fall=0.0):
        """표본 하나를 넣고 번호를 돌려준다. 크기는 -1 dBFS 로 맞춰 담고 (되돌리는 값은 돌려준다)"""
        x = np.asarray(x)
        if x.shape[1] == 2 and np.abs(x[:, 0] - x[:, 1]).max() < 1e-4 * np.abs(x).max():
            x = x[:, :1]
        g = lin(-1.0) / (np.abs(x).max() + 1e-12)
        b = io.BytesIO()
        with sf.SoundFile(b, "w", RATE, x.shape[1], format="OGG", subtype="VORBIS",
                          compression_level=1.0 - (quality if quality is not None else self.quality)) as f:
            for i in range(0, len(x), 65536):  # 한 번에 길게 쓰면 libsndfile 이 스택을 넘긴다
                f.write(x[i: i + 65536] * g)
        raw = b.getvalue()
        at = self.data.tell()
        self.data.write(raw)
        self.samples.append([at, len(raw), len(x), x.shape[1]] + ([int(looped[0]), int(looped[1]), round(fall, 2)] if looped and looped[1] > looped[0] else []))
        self.seconds += len(x) / RATE
        return len(self.samples) - 1, -float(db(g))

    def zone(self, group, sample, root, cents, lo, hi, vlo, vhi, vel, gain, rr=0, rrs=1, pan=0.0):
        """gain: 이 표본을 세기 vel 로 쳤을 때 기준 크기(0 dB)가 되게 하는 값"""
        self.zones.append([group, sample, lo, hi, vlo, vhi, round(root + cents / 100.0, 4), round(gain, 2), int(vel), rr, rrs, round(pan, 2)])

    def write(self, folder):
        os.makedirs(folder, exist_ok=True)
        head = json.dumps(dict(self.meta, version=1, rate=RATE, groups=self.groups, samples=self.samples, zones=self.zones),
                          ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        path = os.path.join(folder, self.meta["id"] + ".psnd")
        with open(path, "wb") as f:
            f.write(MAGIC + struct.pack("<II", 1, len(head)) + head)
            f.write(b"\0" * (-f.tell() % 16))
            f.write(self.data.getvalue())
        print(f"{self.meta['id']}: 표본 {len(self.samples)}개 · {self.seconds:.0f}초 · {os.path.getsize(path) / 1e6:.1f} MB", flush=True)
        return path


# ---------------------------------------------------------------- 건반에 펴기
class Take:
    """다듬은 녹음 하나"""
    def __init__(self, x, root, layer=0, rr=0, looped=None, cents=None, fall=0.0, **more):
        self.x, self.root, self.layer, self.rr, self.looped, self.fall = x, int(root), layer, rr, looped, fall
        self.cents = pitch(x, root) if cents is None else cents
        self.loud = loud(x)
        self.more = more


def spread(roots, lowest, highest, reach=99):
    """녹음한 음들이 맡을 건반 (가까운 쪽으로 나눈다). 끝은 reach 음까지만 늘인다"""
    roots = sorted(set(roots))
    out = {}
    for i, r in enumerate(roots):
        lo = lowest if i == 0 else (roots[i - 1] + r) // 2 + 1
        hi = highest if i == len(roots) - 1 else (r + roots[i + 1]) // 2
        out[r] = (max(lowest, lo, r - reach), min(highest, hi, r + reach))
    return out


def lay(pack, group, takes, lowest, highest, cuts=None, stretch=False, even=0.85, reach=99, vels=None, quality=None, slope=1.0, report=None):
    """녹음들을 건반과 세기에 펴서 묶음에 넣는다.

    cuts: 세기 층의 경계 [(처음, 끝), …] (층 번호 순서). 없으면 층을 고르게 나눈다.
    stretch: 참이면 원래 악기의 늘임 조율(피아노)을 남기고 튀는 것만 바로잡는다.
    even: 이웃 음과 크기 차이를 얼마나 고르게 할지 (1 = 완전히).
    slope: 건반을 따라 커지고 작아지는 원래 기울기를 얼마나 남길지 (1 = 그대로, 0 = 모든 음이 같은 크기)."""
    layers = sorted({t.layer for t in takes})
    if cuts is None:
        edges = np.round(np.linspace(0, 128, len(layers) + 1)).astype(int)
        cuts = [(int(a), int(b) - 1) for a, b in zip(edges[:-1], edges[1:])]
    for n, layer in enumerate(layers):
        mine = [t for t in takes if t.layer == layer]
        roots = sorted({t.root for t in mine})
        zone = spread(roots, lowest, highest, reach)
        per = {r: [t for t in mine if t.root == r] for r in roots}
        louds = [np.mean([t.loud for t in per[r]]) for r in roots]
        cents = [np.median([t.cents for t in per[r]]) for r in roots]
        line = smooth(roots, louds)
        bend = smooth(roots, cents, 12) if stretch else np.zeros(len(roots))
        bend = np.clip(bend, -20, 20)
        vlo, vhi = cuts[n]
        nominal = (vels[n] if vels else (vlo + vhi) // 2)
        for i, r in enumerate(roots):
            for j, t in enumerate(per[r]):
                target = t.loud + even * (line[i] - t.loud) - (1 - slope) * (line[i] - np.median(line))  # 이웃과 고르게 한 크기
                index, up = pack.sample(t.x, t.looped, quality, t.fall)
                # 층마다 가운데 크기를 0 dB 로: 엔진이 세기 곡선대로 다시 키운다
                gain = up + (target - t.loud) - np.median(line)
                off = t.cents - (bend[i] if stretch else 0.0)
                pack.zone(group, index, r, off, zone[r][0], zone[r][1], vlo, vhi, nominal, gain, j, len(per[r]))
                if report is not None:
                    report.append((layer, r, j, round(t.loud, 1), round(target, 1), round(t.cents, 1), round(off, 1), len(t.x) / RATE))
    return pack


def say(*a):
    print(*a, file=sys.stderr, flush=True)
