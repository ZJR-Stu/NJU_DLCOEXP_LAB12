#!/usr/bin/env python3
"""synth 工具/资源自检（只访问 synth 目录内的副本）。

验证：
  * 唯一 MIDI 是当前上传的 demo_midi.mid（SHA-256 固定）；
  * 用本目录 tools/midi2score.py 从该副本重建的单轨 SCR1 与生成物 C 数组一致；
  * 1 条轨、110 事件、22050 Hz、单遍 264611 样本（约 12.00 s），不移调；
  * 源码、工具和 Makefile 不包含指向 decoder 的相对/绝对运行路径。
"""
from __future__ import annotations

import hashlib
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import midi2score as m2s  # noqa: E402

MIDI = ROOT / "data" / "melody" / "demo_midi.mid"
EXPECTED_SHA = "31e8682d9d1d633837dfea7107de16e05816bca0631dfa1141d8a48e1f32f184"
EXPECTED_LEN = 264611
EXPECTED_EVENTS = 110
EXPECTED_CRC = 0x39C10BDA


def c_words(path: Path) -> list[int]:
    text = path.read_text(encoding="utf-8")
    words = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{8})u", text)]
    assert words, f"{path} 中没找到 C 数组字"
    return words


def main() -> int:
    checks = 0

    def ok(cond: bool, what: str) -> None:
        nonlocal checks
        checks += 1
        assert cond, what

    midis = sorted(ROOT.rglob("*.mid"))
    ok(midis == [MIDI], "synth 目录中只应保存那一支旋律 MIDI（含副本素材）")
    raw = MIDI.read_bytes()
    ok(len(raw) == 944, "MIDI 副本长度 944 B")
    ok(hashlib.sha256(raw).hexdigest() == EXPECTED_SHA, "MIDI 是上传 demo_midi 的原样副本")
    ok(raw[:4] == b"MThd", "MIDI 头有效")

    words = c_words(ROOT / "src/config/score_melody.c")
    blob = struct.pack(f"<{len(words)}I", *words)
    info = m2s.parse_blob(blob)
    ok(info["n_tracks"] == 1, "SCR1 只含 1 条旋律轨")
    ok(info["fs"] == m2s.FS == 22050, "SCR1 采样率 22050 Hz")
    ok(len(info["tracks"][0]) == EXPECTED_EVENTS == 110, "实际音符 110 个")
    ok(info["crc"] == EXPECTED_CRC, "SCR1 payload CRC32 与独立工具一致")
    ok(len(blob) == 1800, "单旋律 C 数据 1800 B（4 B 对齐）")

    fmt, ppq, tracks = m2s.parse_midi(MIDI)
    ok(fmt == 1 and ppq == 96, "格式 1 / PPQ 96")
    tempos = [(e[1], int.from_bytes(e[3], "big")) for evs in tracks
              for e in evs if e[0] == "meta" and e[2] == 0x51]
    tm = m2s.TempoMap(tempos, ppq)
    warn = m2s.Warnings()
    notes = m2s.extract_notes(tracks, warn)
    ok(len(notes) == EXPECTED_EVENTS, "独立 MIDI 解析得到 110 音符")
    ok(len(warn.items) == 57 and all("同轨重叠" in w for w in warn.items),
       "原样素材有 57 条同轨重叠告警，由单声部抢占语义处理")
    tmap = m2s.load_track_timbres(ROOT / "src/config/track_timbres_melody.txt")
    ok(tmap == {0: (0, 0)}, "唯一轨映射为音色 0，原调不移调")
    timbre, tpose = tmap[0]
    expected = []
    for tick, dur_ticks, note, vel in notes:
        t = m2s.tick_to_samples(tm, tick)
        dur_ms = max(1, m2s.ticks_to_ms(tm, tick, dur_ticks))
        out_note = note + tpose
        expected.append((t, m2s.note_to_phase_inc(out_note), dur_ms,
                         out_note, vel, timbre, 0))
    ok(info["tracks"][0] == expected, "C 数组逐事件等于副本 MIDI 的转换结果")
    ok(all(e[5] == 0 and e[6] == 0 for e in expected), "所有事件只用 timbre 0、flags 0")
    end = max(e[0] + e[2] * m2s.FS // 1000 for e in expected)
    ok(end == EXPECTED_LEN, "单遍长度 = 最后事件结束采样点 264611")

    timbres_words = c_words(ROOT / "src/config/timbres.c")
    tb = struct.pack(f"<{len(timbres_words)}I", *timbres_words)
    magic, ver, _flags, plen, crc = struct.unpack_from("<IHHII", tb)
    ok(magic == 0x31424D54 and ver == 1 and plen == 436, "TMB1 容器头正确")
    ok(16 + plen == len(tb), "TMB1 长度自洽")
    ok((zlib.crc32(tb[16:]) & 0xFFFFFFFF) == crc, "TMB1 CRC32 正确")
    ok(tb[16] == 18, "TMB1 含 18 条音色（首条 lead-sine 为旋律所用）")

    # 检查实际参与构建的代码/工具/脚本；文档可说明历史来源，但运行期不能访问。
    text_files = list((ROOT / "src").rglob("*.[ch]")) + \
                 list((ROOT / "tools").glob("*.py")) + \
                 [ROOT / "Makefile", ROOT / "Makefile.board", ROOT / "tools/rvsim.c"]
    for path in text_files:
        if not path.is_file():
            continue
        s = path.read_text(encoding="utf-8", errors="replace")
        bad = ("audio-decoder", "data/BrainiacManiac", "data\\\\BrainiacManiac",
               "../audio-", "..\\\\audio-")
        ok(not any(x in s for x in bad), f"运行文件不引用原 decoder 路径：{path.name}")
        # 生成器/源码中的相对 include 不得逃出 synth 根目录。
        ok('include "../audio' not in s and 'include "../../audio' not in s,
           f"没有逃逸的 include：{path.name}")

    print(f"工具/资源自检通过：{checks} 项；demo_midi 1 轨 / 110 事件 / "
          f"{EXPECTED_LEN} 样本 / {EXPECTED_LEN / 22050:.2f} s / CRC 0x{info['crc']:08X}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
