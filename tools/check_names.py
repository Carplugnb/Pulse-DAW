#!/usr/bin/env python3
"""사용자에게 보이는 글에 남의 기능 이름이나 상표가 섞였는지 본다 (CI 가 돌린다).

  python3 tools/check_names.py

- NEVER: 다른 회사가 제품의 기능에 붙인 이름. 우리 기능을 이 이름으로 부르지 않는다. 어디에도 나오면 안 된다.
- FACTS: 다른 회사 · 제품 이름. "가져오기 지원" 처럼 사실을 알릴 때만 쓴다: 쓰는 자리를 아래에 적어 둔다.
보는 곳: src (시험 제외) 의 문자열, resources 의 이름과 설명, 릴리스 노트."""
import json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
NEVER = r"\b(Session Player|Drummer|Flex Time|Flex Pitch|Smart Tempo|Live Loops|Quick Sampler|Alchemy|Beat Breaker|ChromaGlow|Remix FX|Drum Machine Designer|Chord Trigger|Step FX|Drum Synth|GarageBand|Smart Controls|Logic Pro)\b"
FACTS = (r"\b(Logic|Moog|Minimoog|Roland|Juno|Jupiter|Rhodes|Wurlitzer|Hammond|Leslie|Fender|Stratocaster|Telecaster|Gibson|Les Paul|Steinway|Yamaha|Bosendorfer|"
         r"Mellotron|Marshall|Vox|Korg|Oberheim|OB-X|Prophet|DX7|SSL|Neve|Pultec|Lexicon|Ableton|FL Studio|Cubase|Bitwig|Studio One|Kontakt|Serum|Massive|Omnisphere|"
         r"Vital|Splice|Maschine|Launchpad|Akai|MPC|Steinberg|Apple)\b|로직|에이블턴|큐베이스")
# 사실을 알리는 자리: 파일 → 거기서 써도 되는 이름
ALLOWED = {
    "src/bridge/Bridge.cpp": "Serum",                                   # 설치된 프리셋 폴더를 찾는다
    "src/engine/PresetCatalog.h": "DX7|Vital",                          # 남의 공개 프리셋 모음의 이름
    "src/engine/ScoreWrite.cpp": "Yamaha",                              # 보컬로이드 파일 형식의 칸 (화면에는 안 보인다)
    "src/net/SpliceCatalog.cpp": "Splice", "src/net/SpliceCatalog.h": "Splice",
    "src/plugins/BuiltIns.cpp": "DX7|OB-X",                             # 그 신스가 흉내 내는 악기
    "src/ui/BrowserPanel.h": "Splice", "src/ui/SplicePane.h": "Splice", "src/ui/SpliceSearch.h": "Splice",
    "src/ui/Guide.cpp": "Serum|Splice",
    "src/ui/HomeScreen.h": "Bitwig|Studio One|Cubase", "src/ui/ProjectBrowser.h": "Bitwig|Studio One|Cubase",  # 주고받기 지원
    "src/ui/FileTransfer.h": "Bitwig|Studio One|Cubase",
    "src/ui/MainComponent.cpp": "Splice",
    "src/ui/SettingsSheet.h": "Vital|Ableton|Splice|로직",               # 오픈소스 고지 · Link 로 연결되는 앱
    "src/ui/SyncSheet.h": "Ableton|로직|에이블턴",
    "docs/RELEASE_NOTES.md": "Splice|Serum|Vital|Ableton|로직|에이블턴|Bitwig|Studio One|Cubase",
}


def cpp_strings(src):
    """(줄, 문자열) — 주석은 빼고"""
    out, i, n, line = [], 0, len(src), 1
    while i < n:
        if src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j < 0 else j
        elif src.startswith("/*", i):
            j = src.find("*/", i + 2)
            j = n if j < 0 else j + 2
            line += src.count("\n", i, j)
            i = j
        elif src[i] in "\"'":
            quote, j = src[i], i + 1
            while j < n and src[j] != quote:
                j += 2 if src[j] == "\\" else 1
            if quote == '"':
                out.append((line, src[i + 1:j]))
            i = j + 1
        else:
            line += src[i] == "\n"
            i += 1
    return out


def visible():
    for folder, _, files in os.walk(os.path.join(ROOT, "src")):
        if os.path.basename(folder) == "tests":
            continue
        for name in sorted(files):
            if name.endswith((".h", ".cpp")):
                path = os.path.join(folder, name)
                for line, text in cpp_strings(open(path, encoding="utf-8").read()):
                    yield os.path.relpath(path, ROOT), line, text
    for folder, _, files in os.walk(os.path.join(ROOT, "resources")):
        for name in sorted(files):
            if name.endswith(".json") and name != "licences.json":  # 라이선스 고지는 남의 이름을 적는 곳이다
                path = os.path.join(folder, name)
                stack = [json.load(open(path, encoding="utf-8"))]
                while stack:
                    x = stack.pop()
                    if isinstance(x, dict):
                        for key in ("name", "about", "category"):  # tags 는 검색어라 보이지 않는다
                            if isinstance(x.get(key), str):
                                yield os.path.relpath(path, ROOT), 0, x[key]
                        stack += list(x.values())
                    elif isinstance(x, list):
                        stack += x
    for number, text in enumerate(open(os.path.join(ROOT, "docs/RELEASE_NOTES.md"), encoding="utf-8"), 1):
        yield "docs/RELEASE_NOTES.md", number, text


def main():
    bad, seen = [], 0
    for path, line, text in visible():
        seen += 1
        text = re.sub(r"#include.*", "", text)
        for m in re.finditer(NEVER, text):
            bad.append(f"{path}:{line}: '{m.group(0)}' 은 다른 회사가 붙인 기능 이름이다: {text.strip()[:90]}")
        for m in re.finditer(FACTS, text):
            if not re.fullmatch(ALLOWED.get(path, "(?!)"), m.group(0)):
                bad.append(f"{path}:{line}: '{m.group(0)}' 을 쓰는 까닭을 tools/check_names.py 의 ALLOWED 에 적거나 지운다: {text.strip()[:90]}")
    print("\n".join(bad) if bad else f"보이는 글 {seen}개에 남의 기능 이름이 없다")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
