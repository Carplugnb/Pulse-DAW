#!/usr/bin/env python3
"""앱에 들어가는 남의 부품 (tools/parts.json) 을 다룬다.

  parts.py check --edition open|closed --build <빌드 폴더> [--te <tracktion modules>] [--juce <JUCE modules>]
      컴파일러가 실제로 읽은 파일(ninja 가 적어 둔 의존 목록)을 전부 부품에 맞춰 본다. 어느 부품인지 모르는 파일이 있거나,
      그 판에 넣을 수 없는 라이선스가 있거나, 괜찮다고 적은 부품 안에 GPL 이라고 적힌 파일이 있으면 실패한다.
  parts.py notices --edition open|closed --build <빌드 폴더> … --out <파일> [--same]
      --same 이면 쓰지 않고 이미 있는 파일과 같은지만 본다 (다르면 실패).
      앱의 '오픈소스 라이선스' 화면이 읽는 것 (resources/licences/<판>/licences.json): 부품 목록과, 바이너리와 함께 실어야 하는 라이선스 전문.

공개판(open)은 GPL-3.0-or-later 와 함께 쓸 수 있는 것이면 된다. 소스를 닫고 파는 판(closed)은 parts.json 의 allowed 와 agreements 만 된다."""
import argparse, collections, json, os, re, subprocess, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
GPL_FAMILY = {"GPL-2.0-or-later", "GPL-3.0-or-later", "GPL-3.0-only", "LGPL-2.1-or-later", "AGPL-3.0-only"}
GPL_WORDS = re.compile(r"GNU (?:Affero |Lesser |Library )?General Public|\b[AL]?GPL(?:v?\d|-\d)")
# 안드로이드에서만 들어가서 데스크톱 빌드에는 보이지 않는 것
ANDROID_ONLY = ["Oboe"]


class Parts:
    def __init__(self, te, juce):
        self.data = json.load(open(os.path.join(ROOT, "tools/parts.json"), encoding="utf-8"))
        self.parts = list(self.data["parts"])
        self.dirs = {"@te": os.path.normpath(te), "@juce": os.path.normpath(juce)}
        self._juce_bundled()
        self.prefixes = sorted(((self.path(f), p) for p in self.parts for f in p["files"]), key=lambda x: -len(x[0]))

    def path(self, f):
        for key, folder in self.dirs.items():
            if f.startswith(key + "/"):
                return os.path.join(folder, f[len(key) + 1:])
        return os.path.join(ROOT, f)

    def _juce_bundled(self):
        """JUCE 가 스스로 적어 둔 목록 (JUCE.spdx.json) 에서 JUCE 안에 든 남의 부품들"""
        spdx = os.path.join(self.dirs["@juce"], "..", "JUCE.spdx.json")
        for p in json.load(open(spdx, encoding="utf-8"))["packages"]:
            m = re.match(r"Vendored at modules/(\S+) in the JUCE", p.get("sourceInfo", ""))
            if not m or "JUCE" in p["licenseConcluded"]:
                continue
            place = "@juce/" + m.group(1)
            full = self.path(place)
            folder = os.path.isdir(full)
            texts = []
            if folder:
                for name in sorted(os.listdir(full)):
                    if re.match(r"(?i)(licen[sc]e|copying|flac licence)", name) or (name == "README" and p["name"] == "jpeglib"):
                        texts.append(os.path.join(place, name))
            self.parts.append({"id": "juce:" + p["name"], "name": p["name"], "by": str(p.get("supplier", "")).replace("Organization: ", "").replace("Person: ", "").replace("NOASSERTION", ""),
                               "licence": p["licenseConcluded"], "files": [place + ("/" if folder else "")], "text": texts, "gplWordOk": "GPL" in p["licenseConcluded"]})

    def of(self, path):
        for prefix, part in self.prefixes:
            if path == prefix or (prefix.endswith("/") and path.startswith(prefix)):
                return part
        return None

    def chosen(self, part, edition):
        """이 판에서 따르는 라이선스 (못 넣으면 None). 'A OR B' 는 고를 수 있고 'A AND B' 는 모두 지켜야 한다"""
        ok = set(self.data["allowed"]) | (set(self.data["agreements"]) if edition == "closed" else GPL_FAMILY)
        choices = part["licence"].split(" OR ")
        if edition == "closed":
            choices.sort(key=lambda c: c in GPL_FAMILY)
        for choice in choices:
            if all(x.strip("() ") in ok for x in choice.split(" AND ")):
                return choice
        return None


def compiled(build):
    """컴파일러가 읽은 파일 → 그것을 읽은 오브젝트 하나"""
    out = subprocess.run(["ninja", "-t", "deps"], cwd=build, capture_output=True, text=True, check=True).stdout
    files, target = {}, None
    for line in out.splitlines():
        if line and not line[0].isspace():
            target = line.split(":")[0]
        elif line.strip():
            files.setdefault(os.path.realpath(os.path.join(build, line.strip())), target)
    return files


def gpl_text(path):
    """파일 머리에 GPL 이라고 적혀 있다 (JUCE 가 남의 것에 자기 머리글을 붙인 파일은 'GPL 또는 상용' 이라 괜찮다)"""
    head = open(path, encoding="utf-8", errors="replace").read(8000)
    return GPL_WORDS.search(head) is not None and "JUCE End User Licence" not in head


def system(path, build):
    """컴파일러 · 시스템의 헤더와 빌드가 만들어 낸 파일 (빌드 폴더 안에 받아 둔 엔진 소스 _deps 는 아니다)"""
    here = os.path.realpath(build) + "/"
    return path.startswith(("/usr/", "/opt/")) or (path.startswith(here) and not path.startswith(here + "_deps/")) \
        or "/ndk/" in path or "/android-ndk" in path or "/toolchains/llvm/" in path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("what", choices=["check", "notices"])
    ap.add_argument("--edition", choices=["open", "closed"], required=True)
    ap.add_argument("--build", action="append", default=[], help="여러 번 적을 수 있다")
    ap.add_argument("--like", help="notices: 빌드 대신 이 licences.json 에 적힌 부품들로 (라이선스 표기만 바뀌었을 때)")
    ap.add_argument("--te", default=os.path.join(ROOT, "../deps/tracktion_engine/modules"))
    ap.add_argument("--juce")
    ap.add_argument("--out")
    ap.add_argument("--same", action="store_true")
    ap.add_argument("--skip", action="append", default=[], help="이 글자가 든 오브젝트는 보지 않는다 (시험용 플러그인 등)")
    a = ap.parse_args()
    te = os.path.realpath(a.te)
    parts = Parts(te, os.path.realpath(a.juce or os.path.join(te, "juce/modules")))

    bad, used = [], collections.OrderedDict()
    total = 0
    for build in a.build:
        for path, target in sorted(compiled(build).items()):
            if system(path, build) or any(s in target for s in a.skip):
                continue
            total += 1
            part = parts.of(path)
            if part is None:
                bad.append(f"어느 부품인지 모르는 파일: {path} ({target})")
                continue
            used.setdefault(part["id"], (part, path, target))
            if a.edition == "closed" and not part.get("own") and not part.get("gplWordOk") and part["id"] not in ("juce", "tracktion") \
                    and parts.chosen(part, "closed") and gpl_text(path):
                bad.append(f"{part['name']} 은 {part['licence']} 라고 적었는데 GPL 이라고 적힌 파일이 있다: {path}")
    if a.like:
        # 이름이 같은 부품이 여럿이면 (두 곳에서 들어온 같은 라이브러리) 그 파일에 적힌 전문과 같은 것
        before = json.load(open(a.like, encoding="utf-8"))
        rows = [p for g in before["groups"] for p in g["parts"] if p["name"] != "Pulse"]
        flat = lambda s: re.sub(r"\s+", " ", s.strip())
        for row in rows:
            same = [p for p in parts.parts if p["name"] == row["name"]]
            wanted = {flat(before["texts"][i]) for i in row.get("texts", [])}
            pick = next((p for p in same if {flat(open(parts.path(t), encoding="utf-8", errors="replace").read()) for t in p.get("text", [])} & wanted), same[0])
            used[pick["id"]] = (pick, a.like, "")
    elif total < 1000:
        bad.append(f"읽은 파일이 {total}개뿐이다: 빌드 폴더가 맞는지, ninja 로 빌드했는지 본다")
    for part, path, target in used.values():
        if parts.chosen(part, a.edition) is None:
            bad.append(f"{part['name']} ({part['licence']}) 은 {a.edition} 판에 넣을 수 없다. 읽은 곳: {target} ← {path}")

    if a.what == "check":
        if bad:
            print("\n".join(bad))
            return 1
        need = sorted({parts.chosen(p, a.edition) for p, _, _ in used.values()} & set(parts.data["agreements"]))
        print(f"{a.edition}: 컴파일러가 읽은 파일 {total}개가 모두 넣어도 되는 부품 {len(used)}개에 든다"
              + "".join(f"\n  가입이 필요한 것: {parts.data['agreements'][n]}" for n in need))
        return 0

    # 앱에 보이는 것 (src/ui/Licences.h 가 읽는다): 부품마다 한 줄, 누르면 그 전문
    shown = [p for p in parts.parts if not p.get("own") and (p["id"] in used or p.get("asset") or p["name"] in ANDROID_ONLY)
             and parts.chosen(p, a.edition) is not None]
    texts, index = [], {}

    def text(path):
        body = open(path, encoding="utf-8", errors="replace").read().strip().replace("\r\n", "\n").replace("\f", "\n")
        key = re.sub(r"\s+", " ", body)
        if key not in index:
            index[key] = len(texts)
            texts.append(body)
        return index[key]

    whole = {"GPL-2.0-or-later": "docs/licences/GPL-2.0.txt", "GPL-3.0-or-later": "LICENSE", "GPL-3.0-only": "LICENSE", "AGPL-3.0-only": "docs/licences/AGPL-3.0.txt", "LGPL-2.1-or-later": "docs/licences/LGPL-2.1.txt"}
    links = {"CC-BY-3.0": "https://creativecommons.org/licenses/by/3.0", "CC-BY-4.0": "https://creativecommons.org/licenses/by/4.0", "CC0-1.0": "https://creativecommons.org/publicdomain/zero/1.0"}
    names = {"LicenseRef-JUCE-Commercial": "상용 라이선스", "LicenseRef-Tracktion-Commercial": "상용 라이선스", "LicenseRef-Public-Domain": "퍼블릭 도메인",
             "CC0-1.0": "CC0", "CC-BY-3.0": "CC BY 3.0", "CC-BY-4.0": "CC BY 4.0"}
    # 닫힌 판: JUCE 와 Tracktion 의 상용 등급에 가입하기 전에는 그 둘의 열린 라이선스로만 나눌 수 있다 (소스를 함께). 가입하면 parts.json 의 signed 에 적는다
    waiting = a.edition == "closed" and not set(parts.data["agreements"]) <= set(parts.data["signed"])
    if waiting:
        out = {"intro": "Powered by Tracktion Engine · Made with JUCE\n지금은 AGPL-3.0 으로 나누는 자유 소프트웨어예요. 소스 코드: https://github.com/Carplugnb/Pulse-DAW\n아래는 함께 들어 있는 다른 사람들의 작업이에요. 누르면 라이선스 전문이 보여요."}
    elif a.edition == "closed":
        out = {"intro": "Powered by Tracktion Engine · Made with JUCE\n아래는 Pulse 에 함께 들어 있는 다른 사람들의 작업이에요. 누르면 라이선스 전문이 보여요."}
    else:
        out = {"intro": "Pulse 는 GPL-3.0-or-later 로 나누는 자유 소프트웨어예요. 소스 코드: https://github.com/Carplugnb/Pulse-DAW\n아래는 함께 들어 있는 다른 사람들의 작업이에요. 누르면 라이선스 전문이 보여요."}
    out["groups"], seen = [], set()
    for title, note, sounds in (("프로그램 · 글꼴 · 모델", "", False),
                                ("앱에 든 소리", "골라서 다듬고, 이어지게 만들고, 줄였어요. 이 소리로 만든 곡에는 아무 조건도 붙지 않아요: 만든 곡은 사용자의 것이에요.", True)):
        rows = []
        for p in shown:
            if bool(p.get("sound")) != sounds or (p["name"], p["licence"]) in seen:
                continue
            seen.add((p["name"], p["licence"]))
            licence = parts.chosen(p, "open" if waiting and p["id"] in ("juce", "tracktion") else a.edition)
            each = [x.strip("() ") for x in licence.split(" AND ")]
            row = {"name": p["name"], "licence": " · ".join(names.get(x, x) for x in each)}
            row.update({k: p[k] for k in ("by", "url", "note") if p.get(k)})
            row["links"] = [links[x] for x in each if x in links]
            row["texts"] = [text(os.path.join(ROOT, whole[x])) for x in each if x in whole] + [text(parts.path(t)) for t in p.get("text", [])]
            rows.append({k: v for k, v in row.items() if v})
        out["groups"].append({"title": title, "note": note, "parts": rows})
    if a.edition == "open" or waiting:
        # 이 앱 자신의 라이선스도 맨 앞에
        own = "AGPL-3.0-only" if waiting else "GPL-3.0-or-later"
        out["groups"][0]["parts"].insert(0, {"name": "Pulse", "licence": own, "by": "Semanti Labs", "url": "https://github.com/Carplugnb/Pulse-DAW", "texts": [text(os.path.join(ROOT, whole[own]))]})
    out["texts"] = texts
    if a.same:
        have = json.load(open(a.out, encoding="utf-8"))
        listed = lambda d: {(p["name"], p["licence"]) for g in d["groups"] for p in g["parts"]}
        if have == out:
            print(f"{a.out}: 지금 빌드와 같다")
            return 0
        print(f"{a.out} 이 지금 빌드와 다르다. parts.py notices 로 다시 만든다.\n  더 든 것: {sorted(listed(out) - listed(have))}\n  빠진 것: {sorted(listed(have) - listed(out))}")
        return 1
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
        f.write("\n")
    print(f"{a.out}: 부품 {len(seen)}개 · 전문 {len(texts)}개 · {os.path.getsize(a.out) // 1024} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
