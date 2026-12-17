#!/usr/bin/env python3
"""synth 独立副本：音色库文本表 → TMB1 资源（布局与 decoder 兼容）。

格式（每段 = 一条 24 B 音色记录，段顺序即 timbre 索引）：
    [名字]                       # 名字只给人看
    vol       = 0..255
    osc       = none | sine | square | triangle | pulse | noise
    vol_env   = enable, a, h, d, s, r     # AHDSR，时间量单位 4 ms
    pitch_env = enable, depth, [oct], a, h, d, s, r
                # depth 单位 1/16 半音（-128..127 → ±7.9 半音）
                # oct 可选，-3..3：深度再乘 2^oct，总范围 ±43.9 半音
    vol_lfo   = enable, amt, period       # amt 单位 1/128 满量程；period 单位 16 ms
    pitch_lfo = enable, amt, period

用法：python tools/mk_timbres.py src/config/timbres.tmb --out src/config
"""

from __future__ import annotations

import argparse
import re
import struct
import sys
import zlib
from pathlib import Path

FS = 22050
MAGIC = 0x31424D54          # 'TMB1'
VERSION = 1
REC = 24
OSC_IDX = {"none": 0, "sine": 1, "square": 2, "triangle": 3, "pulse": 4, "noise": 5,
           "saw": 6}
KEYS = ("vol", "osc", "vol_env", "pitch_env", "vol_lfo", "pitch_lfo")


def parse(path: Path) -> list[dict]:
    timbres = []
    cur = None
    for lineno, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        m = re.fullmatch(r"\[(.+)\]", line)
        if m:
            cur = {"name": m.group(1), "line": lineno}
            timbres.append(cur)
            continue
        if cur is None:
            raise ValueError(f"{path}:{lineno}: 值必须写在 [段] 之后")
        k, _, v = line.partition("=")
        k = k.strip()
        if k not in KEYS:
            raise ValueError(f"{path}:{lineno}: 未知键 {k!r}")
        vals = [x.strip() for x in v.split(",")]
        try:
            cur[k] = [int(x) for x in vals] if k != "osc" else vals[0]
        except ValueError:
            raise ValueError(f"{path}:{lineno}: {k} 需要整数，得到 {v!r}") from None
    for t in timbres:
        miss = [k for k in KEYS if k not in t]
        if miss:
            raise ValueError(f"{path}: [{t['name']}] 缺少 {', '.join(miss)}")
        need = {"vol": 1, "vol_env": 6, "vol_lfo": 3, "pitch_lfo": 3}
        for k, n in need.items():
            if len(t[k]) != n:
                raise ValueError(f"{path}: [{t['name']}] {k} 需要 {n} 个值，"
                                 f"得到 {len(t[k])}")
        # pitch_env: enable, depth, [oct], a, h, d, s, r —— 7 或 8 个值
        if len(t["pitch_env"]) not in (7, 8):
            raise ValueError(f"{path}: [{t['name']}] pitch_env 需要 7 或 8 个值"
                             f"（enable, depth, [oct], a, h, d, s, r），"
                             f"得到 {len(t['pitch_env'])}")
        oct_ = t["pitch_env"][2] if len(t["pitch_env"]) == 8 else 0
        if not -3 <= oct_ <= 3:
            raise ValueError(f"{path}: [{t['name']}] pitch_env 的 oct 必须在 -3..3"
                             f"（深度会乘以 2^oct），得到 {oct_}")
        if t["osc"] not in OSC_IDX:
            raise ValueError(f"{path}: [{t['name']}] osc 必须是 {list(OSC_IDX)}")
    return timbres


def clamp8(v: int) -> int:
    return max(-128, min(255, v))


def encode(t: dict) -> bytes:
    vol, = t["vol"]
    venv = t["vol_env"]
    penv = t["pitch_env"]
    vlfo = t["vol_lfo"]
    plfo = t["pitch_lfo"]
    # 24 字段，顺序即二进制布局（见 docs/stage2-score-format.md §5.2）：
    #   vol B | osc B | penv_oct b | rsv2 b | shift B
    #   | venv_en B | a B h B d B s B r B
    #   | penv_en B | depth b | a B h B d B s B r B
    #   | vlfo_en B | amt b | per B | plfo_en B | amt b | per B
    types = "BBbbB" + "B" * 6 + "Bb" + "B" * 5 + "BbBBbB"
    assert len(types) == REC, (len(types), types)
    oct_ = penv[2] if len(penv) == 8 else 0
    ptimes = penv[2:] if len(penv) == 7 else penv[3:]
    vals = [clamp8(vol) & 0xFF, OSC_IDX[t["osc"]], oct_, 0, 0,
            venv[0] & 0xFF, *(x & 0xFF for x in venv[1:]),
            penv[0] & 0xFF, clamp8(penv[1]), *(x & 0xFF for x in ptimes),
            vlfo[0] & 0xFF, clamp8(vlfo[1]), vlfo[2] & 0xFF,
            plfo[0] & 0xFF, clamp8(plfo[1]), plfo[2] & 0xFF]
    assert len(vals) == REC, (len(vals), len(types))
    return struct.pack("<" + types, *vals)


def main() -> int:
    ap = argparse.ArgumentParser(description="音色库文本表 → TMB1 资源")
    ap.add_argument("tmb", help="音色文本表")
    ap.add_argument("--out", default="src/config")
    args = ap.parse_args()

    timbres = parse(Path(args.tmb))
    payload = struct.pack("<BBH", len(timbres), 0, 0) + b"".join(encode(t) for t in timbres)
    assert len(payload) % 4 == 0, "payload 必须 4 B 对齐"
    crc = zlib.crc32(payload) & 0xFFFFFFFF
    blob = struct.pack("<IHHII", MAGIC, VERSION, 0, len(payload), crc) + payload

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    rows = [", ".join(f"0x{w:08X}u" for w in words[i:i + 8]) for i in range(0, len(words), 8)]
    n = len(timbres)
    guard = "ASY_TIMBRES_H"
    out.joinpath("timbres.h").write_text(f"""/* 生成物：tools/mk_timbres.py，勿手改 */
#ifndef {guard}
#define {guard}

#include <stdint.h>

#define ASY_TIMBRES_N          {n}u
#define ASY_TIMBRES_REC_BYTES  {REC}u
#define ASY_TIMBRES_BLOB_BYTES {len(blob)}u
#define ASY_TIMBRES_BLOB_WORDS (ASY_TIMBRES_BLOB_BYTES / 4u)

extern const uint32_t asy_timbres_blob[ASY_TIMBRES_BLOB_WORDS];

#endif /* {guard} */
""", encoding="utf-8")
    out.joinpath("timbres.c").write_text(f"""/* 生成物：tools/mk_timbres.py，勿手改。
 * 音色条数：{n}    payload CRC32：0x{crc:08X}    字节数：{len(blob)}
 */
#include <stdint.h>
#include "timbres.h"

const uint32_t asy_timbres_blob[ASY_TIMBRES_BLOB_WORDS] = {{
{chr(10).join("    " + r + "," for r in rows)}
}};
""", encoding="utf-8")

    print(f"  音色 {n} 条 → {out / 'timbres.c'} ({len(blob)} B, CRC=0x{crc:08X})")
    for i, t in enumerate(timbres):
        print(f"    [{i:2d}] {t['name']:<16s} vol={t['vol'][0]:3d} osc={t['osc']:<9s} "
              f"venv={'on ' if t['vol_env'][0] else 'off'} "
              f"penv={'on ' if t['pitch_env'][0] else 'off'} "
              f"vlfo={'on ' if t['vol_lfo'][0] else 'off'} "
              f"plfo={'on ' if t['pitch_lfo'][0] else 'off'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
