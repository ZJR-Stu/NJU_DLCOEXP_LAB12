#!/usr/bin/env python3
"""生成 src/dsp/wavetable.c 与 src/dsp/pitchtab.c（纯常量，无逻辑）。

  g_sine[256]       u8   正弦波，正弦振荡器与 LFO 共用（I5 的授权例外）
  g_pitch_ratio[256] u16  Q13 音高倍率，下标 m+128，倍率 = 2^(m/192)
                          （m 单位 = 1/16 半音，m ∈ [-128,127]）

用法：python tools/mk_wavetable.py --out src/dsp
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path

SINE_N = 256
PITCH_Q = 13


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="src/dsp")
    args = ap.parse_args()
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)

    sine = [int(round(127.5 + 127.5 * math.sin(2 * math.pi * i / SINE_N))) for i in range(SINE_N)]
    assert min(sine) >= 0 and max(sine) <= 255

    def emit(name: str, decl: str, rows: list[str], comment: str):
        body = "\n".join("    " + " ".join(rows[i:i + 8]) for i in range(0, len(rows), 8))
        (out / name).write_text(
            f"/* 生成物：tools/mk_wavetable.py，勿手改。{comment} */\n\n"
            f"{decl} = {{\n{body}\n}};\n", encoding="utf-8")

    emit("wavetable.c",
         f"const unsigned char g_sine[{SINE_N}]",
         [f"{v}," for v in sine],
         "正弦表：正弦振荡器与 LFO 共用；值为 round(127.5+127.5*sin(2pi*i/256))")

    ratios = [int(round((2.0 ** ((k - 128) / 192.0)) * (1 << PITCH_Q))) for k in range(256)]
    assert min(ratios) > 0 and max(ratios) < 65536, (min(ratios), max(ratios))
    emit("pitchtab.c",
         f"const unsigned short g_pitch_ratio[256]",
         [f"{v}," for v in ratios],
         f"Q13 音高倍率表，下标 m+128，倍率 = 2^(m/192)（m 单位 1/16 半音）")

    print(f"  wavetable.c : sine min/max = {min(sine)}/{max(sine)}")
    print(f"  pitchtab.c  : ratio Q13 min/max = {min(ratios)}/{max(ratios)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
