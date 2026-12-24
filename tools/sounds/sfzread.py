"""SFZ 를 읽어 '소리 조각(region)' 목록으로 편다 (#include · #define · 물려받기). 표본은 읽지 않는다."""
import fcntl, os, re, subprocess

HEADERS = ("control", "global", "master", "group", "region", "curve", "effect", "midi")
LEVEL = {"global": 0, "master": 1, "group": 2, "region": 3}


class Repo:
    """체크아웃하지 않은 저장소에서 필요한 파일만 꺼낸다."""
    def __init__(self, path):
        self.path = path
        out = subprocess.run(["git", "ls-tree", "-r", "-z", "HEAD", "--name-only"], cwd=path, capture_output=True, check=True).stdout
        self.files = set(out.decode("utf-8", "replace").split("\0")) - {""}
        self.lower = {f.lower(): f for f in self.files}

    def find(self, name):
        name = os.path.normpath(name.replace("\\", "/"))
        return name if name in self.files else self.lower.get(name.lower())

    def fetch(self, names):
        with open(os.path.join(self.path, ".git", "pulse.lock"), "w") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)  # 묶음을 여럿 함께 만들 때 한 저장소를 한 번에 하나씩
            need = [n for n in names if not os.path.exists(os.path.join(self.path, n))]
            for i in range(0, len(need), 400):
                subprocess.run(["git", "-c", "gc.auto=0", "checkout", "-q", "HEAD", "--"] + need[i:i + 400], cwd=self.path, check=True)

    def text(self, name):
        found = self.find(name)
        if found is None:
            raise FileNotFoundError(name)
        self.fetch([found])
        with open(os.path.join(self.path, found), encoding="utf-8", errors="replace") as f:
            return f.read()


def _expand(repo, name, base, defines, out, seen=0):
    if seen > 30:
        raise RecursionError(name)
    text = repo.text(name)
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    for line in text.splitlines():
        line = re.sub(r"//.*", "", line)
        # 한 줄에 여러 개가 올 수 있다
        while True:
            m = re.search(r'#include\s+"([^"]+)"|#define\s+(\$\S+)\s+(\S+)', line)
            if not m:
                break
            before = line[:m.start()]
            if before.strip():
                out.append(_sub(before, defines))
            if m.group(1):
                _expand(repo, os.path.join(base, _sub(m.group(1), defines)), base, defines, out, seen + 1)
            else:
                defines[m.group(2)] = _sub(m.group(3), defines)
            line = line[m.end():]
        if line.strip():
            out.append(_sub(line, defines))


def _sub(s, defines):
    if "$" not in s:
        return s
    for k in sorted(defines, key=len, reverse=True):
        if k in s:
            s = s.replace(k, defines[k])
    return s


def regions(repo, sfz):
    lines, defines = [], {}
    _expand(repo, sfz, os.path.dirname(sfz), defines, lines)
    text = "\n".join(lines)
    result, state, control = [], [{}, {}, {}], {}
    where = None
    current = None
    pos = 0
    for m in list(re.finditer(r"<(\w+)>", text)) + [None]:
        chunk = text[pos:(m.start() if m else len(text))]
        ops = _opcodes(chunk)
        if where == "control":
            control.update(ops)
        elif where in LEVEL:
            if where == "region":
                r = dict(control=dict(control))
                for s in state:
                    r.update(s)
                r.update(ops)
                result.append(r)
            else:
                i = LEVEL[where]
                state[i] = ops
                for j in range(i + 1, 3):
                    state[j] = {}
        if m:
            where = m.group(1).lower()
            pos = m.end()
    base = os.path.dirname(sfz)
    for r in result:
        c = r.pop("control")
        sample = r.get("sample")
        if sample and not sample.startswith("*"):
            path = c.get("default_path", "") + sample
            r["path"] = repo.find(os.path.join(base, path.replace("\\", "/")))
            r["asked"] = path
        off = int(float(c.get("note_offset", 0))) + 12 * int(float(c.get("octave_offset", 0)))
        if "key" in r:
            k = note(r["key"]); r["lokey"] = r["hikey"] = k
            r.setdefault("pitch_keycenter", k)
        for k in ("lokey", "hikey", "pitch_keycenter"):
            if k in r:
                r[k] = note(r[k]) + (off if k != "pitch_keycenter" or True else 0)
        r["lovel"] = int(float(r.get("lovel", 0))); r["hivel"] = int(float(r.get("hivel", 127)))
    return result


def _opcodes(chunk):
    ops = {}
    ms = list(re.finditer(r"(?:^|\s)([A-Za-z_][\w]*)=", chunk))
    for i, m in enumerate(ms):
        end = ms[i + 1].start() if i + 1 < len(ms) else len(chunk)
        value = chunk[m.end():end]
        value = value.split("\n")[0] if m.group(1) in ("sample", "default_path") else value
        ops[m.group(1)] = value.strip()
    return ops


_N = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}


def note(v):
    if isinstance(v, int):
        return v
    v = str(v).strip().lower()
    m = re.fullmatch(r"([a-g])([#b♯♭]?)(-?\d+)", v)
    if m:
        return _N[m.group(1)] + {"#": 1, "♯": 1, "b": -1, "♭": -1, "": 0}[m.group(2)] + 12 * (int(m.group(3)) + 1)
    return int(float(v))
