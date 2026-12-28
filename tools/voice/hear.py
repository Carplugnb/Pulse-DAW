#!/usr/bin/env python3
"""로봇 목소리를 음성 인식기에 들려주고 얼마나 알아듣는지 잰다. 소리를 고칠 때 귀 대신 쓰는 잣대다 (시험용: 인식기와 모델은 앱에 넣지 않는다).

    pip install sherpa-onnx pykakasi numpy
    # SenseVoice 모델: github.com/k2-fsa/sherpa-onnx 의 asr-models 릴리스에서 sherpa-onnx-sense-voice-…
    python3 tools/voice/hear.py <모델 폴더>

문장(sentences.txt)마다 적은 글과 들은 글을 낱소리로 풀어 다른 만큼을 센다. 0 % = 전부 알아들음."""
import pathlib
import subprocess
import sys
import tempfile
import unicodedata

import numpy as np
import pykakasi
import sherpa_onnx

here = pathlib.Path(__file__).resolve().parent
kana = pykakasi.kakasi()


def sounds(language, text):
    text = "".join(c for c in unicodedata.normalize("NFC", text) if c.isalnum() or c == "ー")
    if language == "ko":
        return unicodedata.normalize("NFD", text)
    return "".join(x["hepburn"] for x in kana.convert(text)).replace(" ", "").replace("ー", "")


def distance(a, b):
    row = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        new = [i]
        for j, y in enumerate(b, 1):
            new.append(min(row[j] + 1, new[-1] + 1, row[j - 1] + (x != y)))
        row = new
    return row[-1]


def main():
    model = pathlib.Path(sys.argv[1])
    lines = [l.strip() for l in (here / "sentences.txt").read_text().splitlines() if l.strip()]
    with tempfile.TemporaryDirectory() as folder:
        folder = pathlib.Path(folder)
        subprocess.run(["g++", "-std=c++20", "-O2", "-fno-char8_t", "-o", folder / "say", here / "say.cpp"], check=True)
        (folder / "lines").write_text("\n".join(lines) + "\n")
        sizes = subprocess.run([folder / "say", folder / "lines", folder / "out"], check=True, capture_output=True, text=True).stdout.split()
        audio = np.fromfile(folder / "out", np.float32)
    ears = {l: sherpa_onnx.OfflineRecognizer.from_sense_voice(model=str(model / "model.int8.onnx"), tokens=str(model / "tokens.txt"), num_threads=2, language=l) for l in ("ko", "ja")}
    wrong, total = {"ko": 0, "ja": 0}, {"ko": 0, "ja": 0}
    at = 0
    for line, size in zip(lines, map(int, sizes)):
        language, text = line[:2], line[3:]
        stream = ears[language].create_stream()
        stream.accept_waveform(16000, audio[at:at + size])
        at += size
        ears[language].decode_stream(stream)
        want, got = sounds(language, text), sounds(language, stream.result.text)
        e = min(len(want), distance(want, got))
        wrong[language] += e
        total[language] += len(want)
        print(f"{language} {text} → {stream.result.text.strip()}  {e}/{len(want)}")
    for l in wrong:
        print(f"{l}: 낱소리 {100 * wrong[l] / total[l]:.1f} % 틀림")


if __name__ == "__main__":
    main()
