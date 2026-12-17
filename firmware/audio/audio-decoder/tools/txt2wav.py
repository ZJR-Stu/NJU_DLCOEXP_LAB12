#!/usr/bin/env python3
"""阶段 5 工具：C 渲染出的 txt（每行一个 0..255）→ 8-bit 无符号 PCM WAV。

用法：
    python tools/txt2wav.py build/out.txt build/out.wav

WAV 规格：RIFF/WAVE，PCM，单声道，8 bit，22 050 Hz（与 I1/I7 一致）。
8 bit PCM 的 WAV 是**无符号**的，中点 128，正好对上 DSP 的输出约定。
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

FS = 22050


def read_samples(path: Path) -> bytes:
    out = bytearray()
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = line.strip()
        if not line:
            continue
        try:
            v = int(line)
        except ValueError:
            raise ValueError(f"{path}:{lineno}: 不是整数：{line!r}") from None
        if not 0 <= v <= 255:
            raise ValueError(f"{path}:{lineno}: 超出 8 位：{v}")
        out.append(v)
    return bytes(out)


def write_wav(path: Path, pcm: bytes, fs: int = FS) -> Path:
    """写入 WAV；若目标被播放器/预览占用（Windows 独占锁），自动换名并返回实际路径。"""
    n = len(pcm)
    byte_rate = fs * 1            # 单声道 8 bit
    block_align = 1
    hdr = b"RIFF" + struct.pack("<I", 36 + n) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, fs, byte_rate, block_align, 8)
    hdr += b"data" + struct.pack("<I", n)
    data = hdr + pcm

    for k in range(1, 10):
        target = path if k == 1 else path.with_name(f"{path.stem}-{k}{path.suffix}")
        try:
            target.write_bytes(data)
            if k > 1:
                print(f"  ！{path} 被占用（播放器/预览锁），改写到 {target}")
            return target
        except PermissionError:
            continue
    raise SystemExit(f"无法写入 {path}（及 9 个备用名）：请关闭正在播放它的程序")


def main() -> int:
    ap = argparse.ArgumentParser(description="txt → 8-bit WAV")
    ap.add_argument("txt")
    ap.add_argument("wav")
    ap.add_argument("--fs", type=int, default=FS)
    args = ap.parse_args()

    pcm = read_samples(Path(args.txt))
    if not pcm:
        print("错误：输入为空", file=sys.stderr)
        return 2
    out = Path(args.wav)
    out.parent.mkdir(parents=True, exist_ok=True)
    written = write_wav(out, pcm, args.fs)

    secs = len(pcm) / args.fs
    print(f"  {written}: {len(pcm)} 样本 / {secs:.2f} s / {written.stat().st_size} B "
          f"(8 bit unsigned mono {args.fs} Hz)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
