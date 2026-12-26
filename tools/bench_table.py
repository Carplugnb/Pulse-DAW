#!/usr/bin/env python3
"""기기에서 잰 것(시나리오 4 의 summary.txt)을 표로 견준다. 방식(old · new · own · chairs · fixed …)은 src/tests/DeviceScenarioBench.cpp 의 modes.

    python3 tools/bench_table.py [--shares] <summary.txt> …      폴더를 주면 그 안의 summary.txt 를 모두 찾는다

칸은 '끊긴 번 (늦은 블록 %, 가장 오래 걸린 블록 ms)'. 같은 방식을 여러 번 쟀으면 (소란한 때를 고루 나누려고 번갈아 잰다) 더한 것이다.
--shares 면 트랙 수마다 누가 얼마나 일했는지도 적는다."""
import argparse, os, re

LINE = re.compile(r"BENCH (\d+) tracks (\w+): (\d+) dropouts in ([\d.]+) s, load ([\d.]+)% \(worst block ([\d.]+)%, (\d+) of (\d+) late\), buffer (\d+), late samples (\d+)")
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
            n, mode, seconds, blocks = int(m[1]), m[2], float(m[4]), int(m[8])
            c = rows.setdefault(n, {}).setdefault(mode, dict(drop=0, load=0.0, worst=0.0, lateblocks=0, blocks=0, samples=0))
            c["drop"] += int(m[3]); c["load"] += float(m[5]) * blocks; c["lateblocks"] += int(m[7]); c["blocks"] += blocks; c["samples"] += int(m[10])
            c["worst"] = max(c["worst"], float(m[6]) / 100.0 * seconds * 1000.0 / max(1, blocks))
            c["late"] = c["lateblocks"] * 100.0 / max(1, c["blocks"])
            if mode not in modes:
                modes.append(mode)
        if not rows:
            continue
        print(f"\n== {path}")
        for key in ("BENCH audio buffer", "BENCH audio threads", "BENCH stream", "BENCH most tracks", "BENCH automatic buffer", "BENCH orchestra"):
            print("\n".join("   " + l[l.index("BENCH ") + 6:][:200] for l in text.splitlines() if key in l))
        print(table(rows, modes, lambda c: f"{c['drop']} ({c['late']:.0f}%, {c['worst']:.0f})"))
        print("\n   평균 부하 (%)")
        print(table(rows, modes, lambda c: f"{c['load'] / max(1, c['blocks']):.0f}"))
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
            print(f"   {mode:12s} " + "  ".join(f"{d:4d}" for d, _ in by.values()) + f"   모두 {sum(d for d, _ in by.values())}")


if __name__ == "__main__":
    main()
