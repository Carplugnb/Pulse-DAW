#!/usr/bin/env python3
"""src/plugins/voice/ShiftJisTable.h: 일본어 목소리 라이브러리의 글(oto.ini · 파일 이름)을 읽는 표.
Shift_JIS 두 바이트(앞 81–9F · E0–FC, 뒤 40–7E · 80–FC) 의 차례대로 유니코드. 없는 자리는 0."""
import pathlib

rows = []
for lead in list(range(0x81, 0xA0)) + list(range(0xE0, 0xFD)):
    for trail in list(range(0x40, 0x7F)) + list(range(0x80, 0xFD)):
        try:
            c = bytes([lead, trail]).decode("cp932")
            rows.append(ord(c) if len(c) == 1 and ord(c) < 0x10000 else 0)
        except UnicodeDecodeError:
            rows.append(0)
lines = [", ".join(str(x) for x in rows[i:i + 24]) + "," for i in range(0, len(rows), 24)]
out = pathlib.Path(__file__).resolve().parents[2] / "src/plugins/voice/ShiftJisTable.h"
out.write_text("// tools/voice/gen_sjis.py 가 만든다: Shift_JIS 두 바이트 글자의 유니코드 (앞 60줄 × 뒤 188칸, 0 = 없음)\nconst juce::uint16 shiftJisTable[] = {\n" + "\n".join(lines) + "\n};\n")
print(out, len(rows))
