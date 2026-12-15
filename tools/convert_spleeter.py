#!/usr/bin/env python3
"""Spleeter 4stems (Deezer, MIT) 체크포인트를 Pulse 의 Stem Separator 가 읽는 파일로 바꾼다.

    tools/convert_spleeter.py <4stems 체크포인트 폴더> <출력 .bin>

U-Net 하나(악기 하나)마다 순서대로:
  인코더 6층: 커널 [5,5,in,out] · 바이어스 · BN 배율 · BN 더하기
  디코더 6층: 커널 [in][5][5][out] · 바이어스 · BN 배율 · BN 더하기
  마지막 층: 커널 [4,4,1,2] · 바이어스
값은 float16. 머리: b"PSPL", 판 1, 악기 수, 악기 이름(16바이트씩), 텐서마다 원소 수(uint32) + 값.
TensorFlow 가 필요하다 (pip install tensorflow-cpu).
"""
import struct
import sys

import numpy as np
import tensorflow as tf

STEMS = ["vocals", "drums", "bass", "other"]
ENC = [16, 32, 64, 128, 256, 512]
DEC = [256, 128, 64, 32, 16, 1]
BN_EPS = 1e-3  # Keras BatchNormalization 기본값


def suffix(i):
    return "" if i == 0 else f"_{i}"


def main():
    ckpt, out = sys.argv[1], sys.argv[2]
    reader = tf.train.load_checkpoint(ckpt.rstrip("/") + "/model")
    get = reader.get_tensor
    tensors = []

    def bn(index):
        name = "batch_normalization" + suffix(index)
        gamma, beta = get(name + "/gamma"), get(name + "/beta")
        mean, var = get(name + "/moving_mean"), get(name + "/moving_variance")
        scale = gamma / np.sqrt(var + BN_EPS)
        return scale, beta - mean * scale

    for s, stem in enumerate(STEMS):
        cin = 2
        for l, cout in enumerate(ENC):
            k = get("conv2d" + suffix(7 * s + l) + "/kernel")
            b = get("conv2d" + suffix(7 * s + l) + "/bias")
            assert k.shape == (5, 5, cin, cout), (stem, l, k.shape)
            scale, shift = bn(12 * s + l)
            tensors += [k, b, scale, shift]
            cin = cout
        skips = ENC[::-1][1:] + [0]  # 디코더 층 뒤에 이어 붙는 인코더 출력의 채널 수
        cin = 512
        for l, cout in enumerate(DEC):
            k = get("conv2d_transpose" + suffix(6 * s + l) + "/kernel")  # [5,5,out,in]
            b = get("conv2d_transpose" + suffix(6 * s + l) + "/bias")
            assert k.shape == (5, 5, cout, cin), (stem, l, k.shape)
            scale, shift = bn(12 * s + 6 + l)
            tensors += [np.transpose(k, (3, 0, 1, 2)), b, scale, shift]
            cin = cout + skips[l]
        k = get("conv2d" + suffix(7 * s + 6) + "/kernel")
        b = get("conv2d" + suffix(7 * s + 6) + "/bias")
        assert k.shape == (4, 4, 1, 2), k.shape
        tensors += [k, b]

    with open(out, "wb") as f:
        f.write(b"PSPL" + struct.pack("<II", 1, len(STEMS)))
        for stem in STEMS:
            f.write(stem.encode().ljust(16, b"\0"))
        for t in tensors:
            a = np.ascontiguousarray(t, dtype=np.float32).astype("<f2")
            f.write(struct.pack("<I", a.size))
            f.write(a.tobytes())
    print(f"{out}: {len(tensors)} tensors")


if __name__ == "__main__":
    main()
