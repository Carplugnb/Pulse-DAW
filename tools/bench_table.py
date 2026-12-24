#!/usr/bin/env python3
"""기기에서 잰 것(시나리오 4 의 summary.txt)을 표로 견준다. 방식(old · new · apart · awake · both · auto)은 src/tests/DeviceScenarioBench.cpp 의 modes.

    python3 tools/bench_table.py [--shares] <summary.txt> …      폴더를 주면 그 안의 summary.txt 를 모두 찾는다

칸은 '4초 동안 끊긴 번 (늦은 블록 %)'. --shares 면 트랙 수마다 누가 얼마나 일했는지도 적는다."""
import argparse, os, re

LINE = re.compile(r"BENCH (\d+) tracks (\w+): (\d+) dropouts in 4 s, load ([\d.]+)% \(worst block ([\d.]+)%, (\d+) of (\d+) late\), buffer (\d+), late samples (\d+)")
SHARES = re.compile(r"BENCH shares, (\d+) (\w+): (.*)")


def files(paths):
    for p in paths:
        if os.path.isdir(p):
            for folder, _, names in sorted(os.walk(p)):
                yield from (os.path.join(folder, n) for n in sorted(names) if n == "summary.txt")
        else:
            yield p


def table(rows, modes, cell):
    lines = [["트랙"] + modes] + [[str(n)] + [cell(rows[n][m]) if m in rows[n] else "-" for m in modes] for n in sorted(rows)]
    wide = [max(len(r[i]) for r in lines) for i in range(len(lines[0]))]
    return "\n".join("  ".join(c.rjust(w) for c, w in zip(r, wide)) for r in lines)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="+")
    ap.add_argument("--shares", action="store_true")
    a = ap.parse_args()
    totals = {}
    for path in files(a.paths):
        text = open(path, encoding="utf-8", errors="replace").read()
        rows, modes, shares = {}, [], []
        for m in LINE.finditer(text):
            n, mode = int(m[1]), m[2]
            rows.setdefault(n, {})[mode] = dict(drop=int(m[3]), load=float(m[4]), worst=float(m[5]), late=int(m[6]) * 100.0 / max(1, int(m[7])), buffer=int(m[8]), samples=int(m[9]))
            if mode not in modes:
                modes.append(mode)
        if not rows:
            continue
        print(f"\n== {path}")
        for key in ("BENCH audio buffer", "BENCH audio threads", "BENCH stream", "BENCH most tracks", "BENCH automatic buffer", "BENCH orchestra"):
            print("\n".join("   " + l[l.index("BENCH ") + 6:][:200] for l in text.splitlines() if key in l))
        print(table(rows, modes, lambda c: f"{c['drop']} ({c['late']:.0f}%)"))
        for n in rows:
            for mode, c in rows[n].items():
                t = totals.setdefault(mode, {}).setdefault(path, [0, 0.0])
                t[0] += c["drop"]; t[1] += c["late"]
        if a.shares:
            for m in SHARES.finditer(text):
                print(f"   {m[1]} {m[2]}: {m[3]}")
    if totals:
        print("\n== 모든 트랙 수를 더한 끊김 (기기마다)")
        for mode, by in totals.items():
            print(f"   {mode:6s} " + "  ".join(f"{d:4d}" for d, _ in by.values()) + f"   모두 {sum(d for d, _ in by.values())}")


if __name__ == "__main__":
    main()
