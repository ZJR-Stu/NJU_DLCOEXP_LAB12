#!/usr/bin/env python3
"""timbres.tmb（带 [名字]）→ src/config/tonebank.c 的可写 .data 初值。

记录仍由本目录的 mk_timbres.py 编码，名字取同一份文本；只读 TMB1 blob
保持不变。生成物只初始化前 18 槽，其余用户槽为 0。"""
from pathlib import Path
import struct
import sys

from mk_timbres import parse, encode

FMT = "<BBbbBBBBBBBBBBbBBBBbBBbB"
FIELDS = (
    "vol", "osc_idx", "penv_oct", "rsv2", "shift",
    "venv_en", "a", "h", "d", "s", "r",
    "penv_en", "depth", "pa", "ph", "pd", "ps", "pr",
    "vlfo_en", "vamt", "vper", "plfo_en", "pamt", "pper",
)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    src = root / "src" / "config" / "timbres.tmb"
    dst = root / "src" / "config" / "tonebank.c"
    timbres = parse(src)
    if len(timbres) != 18:
        raise SystemExit(f"expected 18 library timbres, got {len(timbres)}")
    lines = [
        "/* 生成物：tools/mk_tonebank.py；请勿手改。",
        " * 32 个槽位均位于可写 .data；前 18 槽为 decoder 原库音色及原名。",
        " * 音频界面的 save/new 只修改这里的 RAM 副本，掉电或复位恢复本表。 */",
        '#include "../dsp/tone.h"',
        "",
        "AsyToneSlot asy_tonebank[ASY_TONE_SLOTS] = {",
    ]
    for name, rec in ((t["name"], encode(t)) for t in timbres):
        if len(name.encode("ascii")) >= 16:
            raise SystemExit("name too long for 16-byte slot: " + name)
        vals = dict(zip(FIELDS, struct.unpack(FMT, rec)))
        body = ", ".join(f".{k} = {vals[k]}" for k in FIELDS)
        lines.append(f'    {{ .timb = {{ {body} }}, .name = "{name}" }},')
    lines += ["};", ""]
    dst.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"{len(timbres)} named timbres -> {dst} (32 writable .data slots)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
