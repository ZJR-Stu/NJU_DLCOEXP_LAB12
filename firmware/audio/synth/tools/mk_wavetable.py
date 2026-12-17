#!/usr/bin/env python3
"""生成 synth 专用的纯常量表（是 decoder 同名工具的独立扩展副本）。

  asy_sine[256]       u8   正弦波，正弦振荡器与 LFO 共用（I5 的授权例外）
  asy_pitch_ratio[256] u16 Q13 音高倍率，下标 m+128，倍率 = 2^(m/192)
                          （m 单位 = 1/16 半音，m ∈ [-128,127]）
  asy_detune_up/down[51] u16 Q15 音分倍率，倍率 = 2^(±cents/1200)
                          仅供 detune 功能在音符开始/参数改变时使用。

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
         f"const unsigned char asy_sine[{SINE_N}]",
         [f"{v}," for v in sine],
         "正弦表：正弦振荡器与 LFO 共用；值为 round(127.5+127.5*sin(2pi*i/256))")

    ratios = [int(round((2.0 ** ((k - 128) / 192.0)) * (1 << PITCH_Q))) for k in range(256)]
    assert min(ratios) > 0 and max(ratios) < 65536, (min(ratios), max(ratios))
    emit("pitchtab.c",
         f"const unsigned short asy_pitch_ratio[256]",
         [f"{v}," for v in ratios],
         f"Q13 音高倍率表，下标 m+128，倍率 = 2^(m/192)（m 单位 1/16 半音）")

    detune_q = 15
    up = [int(round((2.0 ** (c / 1200.0)) * (1 << detune_q))) for c in range(51)]
    down = [int(round((2.0 ** (-c / 1200.0)) * (1 << detune_q))) for c in range(51)]
    assert 0 < min(down) and max(up) < 65536
    (out / "detunetab.c").write_text(
        "/* 生成物：tools/mk_wavetable.py，勿手改。\n"
        " * Q15 音分倍率：up=2^(c/1200)，down=2^(-c/1200)，c=0..50。 */\n\n"
        "const unsigned short asy_detune_up[51] = {\n"
        + "".join(f"    {v},\n" for v in up)
        + "};\n\n"
        "const unsigned short asy_detune_down[51] = {\n"
        + "".join(f"    {v},\n" for v in down)
        + "};\n", encoding="utf-8")

    print(f"  wavetable.c : sine min/max = {min(sine)}/{max(sine)}")
    print(f"  pitchtab.c  : ratio Q13 min/max = {min(ratios)}/{max(ratios)}")
    print(f"  detunetab.c : ratio Q15 down/up @50c = {down[50]}/{up[50]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
