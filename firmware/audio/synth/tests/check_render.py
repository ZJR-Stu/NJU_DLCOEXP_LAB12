#!/usr/bin/env python3
"""检查默认 `make wav` 产物：两整遍连续渲染、循环同值、合法 8-bit WAV。"""
from __future__ import annotations

import hashlib
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LEN = 2712150
TOTAL = 2 * LEN


def main() -> int:
    txt = ROOT / "build/out.txt"
    wav = ROOT / "build/out.wav"
    assert txt.is_file() and wav.is_file(), "先运行 make wav"
    vals = [int(x) for x in txt.read_text(encoding="utf-8").splitlines() if x.strip()]
    assert len(vals) == TOTAL, f"默认应渲染两整遍：{len(vals)} != {TOTAL}"
    assert all(0 <= x <= 255 for x in vals), "样本必须是 0..255"
    assert min(vals) < 128 < max(vals), "输出包含真实音频而非静音"
    assert vals[:LEN] == vals[LEN:], "默认旁路下第二遍应逐字节等于第一遍"
    assert any(x != 128 for x in vals[:512]), "起音有效"

    pcm = bytes(vals)
    raw = wav.read_bytes()
    assert raw[:4] == b"RIFF" and raw[8:12] == b"WAVE", "RIFF/WAVE 头"
    riff_size, = struct.unpack_from("<I", raw, 4)
    assert riff_size == len(raw) - 8, "RIFF 总长"
    fmt, ch, rate, byte_rate, align, bits = struct.unpack_from("<HHIIHH", raw, 20)
    assert (fmt, ch, rate, byte_rate, align, bits) == (1, 1, 22050, 22050, 1, 8), "PCM 格式"
    data_len, = struct.unpack_from("<I", raw, 40)
    assert data_len == TOTAL == len(raw) - 44, "WAV 数据长度"
    assert raw[44:] == pcm, "WAV PCM 与渲染 txt 逐字节一致"

    deviation = sum(abs(x - 128) for x in vals)
    clipped = sum(x == 0 or x == 255 for x in vals)
    print(f"连续循环渲染检查通过：2 × {LEN} = {TOTAL} 样本 / {TOTAL / 22050:.2f} s；"
          f"样本范围 {min(vals)}..{max(vals)}，平均绝对偏移 {deviation / TOTAL:.3f}，"
          f"满幅 {clipped} 样本；PCM SHA-256 {hashlib.sha256(pcm).hexdigest()[:16]}…")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
