#!/usr/bin/env python3
"""MIDI → SCR1 乐谱资源（格式见 docs/stage2-score-format.md §4）

用法：
    python tools/midi2score.py --song brainiac --out src/config \
        --timbres-map src/config/track_timbres_brainiac.txt \
        data/BrainiacManiac/0-triangle-pluck-main.mid ...

    # 只重生成乐谱、不动 active_score.h（Makefile 里重生成"非当前曲目"时用）
    python tools/midi2score.py --song song --out src/config --no-active data/midi/*.mid

输出：
    <out>/score_<song>.c    uint32_t 字数组（内含 16 B 容器头 + payload）
    <out>/score_<song>.h    常量、数组声明、统一别名 SCORE_BLOB / SCORE_N_TRACKS
    <out>/active_score.h    指向当前曲目的转发头（--no-active 时不写）

约定（与文档一致）：
  * 一个 MIDI 文件 → 一条轨；文件内所有非鼓通道的音符合并、按 onset 排序
  * 每轨单声部；出现重叠时告警但保留事件（DSP 侧抢占）
  * 时间轴：tick 用文件自带 tempo map 精确积分成"采样点"；dur 成毫秒
  * 音高：预计算相位步进 phase_inc = f/FS * 2^32；可整轨移调半音
  * timbre 由 --timbres-map 决定（格式：轨号 = 音色索引[, 移调]）
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from collections import defaultdict
from pathlib import Path

FS = 22050
MAGIC = 0x31524353          # 'SCR1' 小端
VERSION = 1
HDR_BYTES = 16
DEFAULT_US_PER_QN = 500_000  # 没写 tempo 时按 120 BPM


# --------------------------------------------------------------------------- #
# MIDI 解析
# --------------------------------------------------------------------------- #
def read_vlq(buf: bytes, i: int) -> tuple[int, int]:
    v = 0
    while True:
        c = buf[i]
        i += 1
        v = (v << 7) | (c & 0x7F)
        if not (c & 0x80):
            return v, i


def parse_midi(path: Path):
    """返回 (format, ppq, tracks)；tracks[i] 是 (opcode, tick, ...) 元组列表。"""
    buf = path.read_bytes()
    if buf[:4] != b"MThd":
        raise ValueError(f"{path}: 不是 MThd 文件头")
    hlen = struct.unpack(">I", buf[4:8])[0]
    fmt, ntrk, ppq = struct.unpack(">HHH", buf[8:14])
    if ppq & 0x8000:
        raise ValueError(f"{path}: 不支持 SMPTE 时间码（division=0x{ppq:04X}）")
    i = 8 + hlen
    tracks = []
    for _ in range(ntrk):
        if buf[i:i + 4] != b"MTrk":
            raise ValueError(f"{path}: 期望 MTrk @ {i}")
        ln = struct.unpack(">I", buf[i + 4:i + 8])[0]
        j = i + 8
        end = j + ln
        i = end
        tick = 0
        status = 0
        evs = []
        while j < end:
            dt, j = read_vlq(buf, j)
            tick += dt
            c = buf[j]
            if c == 0xFF:
                j += 1
                typ = buf[j]
                j += 1
                ln2, j = read_vlq(buf, j)
                data = buf[j:j + ln2]
                j += ln2
                evs.append(("meta", tick, typ, data))
            elif c in (0xF0, 0xF7):
                j += 1
                ln2, j = read_vlq(buf, j)
                j += ln2
            else:
                if c & 0x80:
                    status = c
                    j += 1
                st = status & 0xF0
                ch = status & 0x0F
                if st in (0xC0, 0xD0):
                    d1 = buf[j]
                    j += 1
                    evs.append((st, tick, ch, d1))
                else:
                    d1, d2 = buf[j], buf[j + 1]
                    j += 2
                    evs.append((st, tick, ch, d1, d2))
        tracks.append(evs)
    return fmt, ppq, tracks


class TempoMap:
    """tick → 微秒的精确积分（整数，numerator / ppq）。"""

    def __init__(self, tempos: list[tuple[int, int]], ppq: int):
        items = sorted(tempos)
        if not items or items[0][0] != 0:
            first = items[0][1] if items else DEFAULT_US_PER_QN
            items.insert(0, (0, first))
        # 去掉同一 tick 上的重复（保留后出现的，即实际上后者覆盖）
        dedup = {}
        for t, u in items:
            dedup[t] = u
        self.items = sorted(dedup.items())
        self.ppq = ppq

    def tick_to_us_num(self, tick: int) -> int:
        total = 0
        n = len(self.items)
        for k, (t0, uspq) in enumerate(self.items):
            t_next = self.items[k + 1][0] if k + 1 < n else None
            hi = tick if t_next is None else min(tick, t_next)
            if hi > t0:
                total += (hi - t0) * uspq
            if t_next is None or tick <= t_next:
                break
        return total


def round_div(num: int, den: int) -> int:
    """非负整数四舍五入除法。"""
    return (num * 2 + den) // (2 * den)


def tick_to_samples(tm: TempoMap, tick: int) -> int:
    return round_div(tm.tick_to_us_num(tick) * FS, tm.ppq * 1_000_000)


def ticks_to_ms(tm: TempoMap, start_tick: int, ticks: int) -> int:
    """从 onset 开始的音长（毫秒）。必须从 onset 积分，否则变速处会算错。"""
    us = tm.tick_to_us_num(start_tick + ticks) - tm.tick_to_us_num(start_tick)
    return round_div(us, tm.ppq * 1000)


def note_to_phase_inc(note: int) -> int:
    freq = 440.0 * (2.0 ** ((note - 69) / 12.0))
    inc = round(freq * (1 << 32) / FS)
    return inc & 0xFFFFFFFF


# --------------------------------------------------------------------------- #
# 乐谱抽取
# --------------------------------------------------------------------------- #
class Warnings:
    def __init__(self):
        self.items: list[str] = []

    def add(self, msg: str):
        self.items.append(msg)


def extract_notes(tracks, warn: Warnings):
    """把一个 MIDI 文件的所有音符轨合并成单声部音符列表。"""
    notes = []  # (tick, dur_ticks, note, vel)
    last_tick = 0
    for evs in tracks:
        if evs:
            last_tick = max(last_tick, evs[-1][1])   # 每轨事件按时间有序
        pending = defaultdict(list)  # (ch, note) -> [(tick, vel)]
        for e in evs:
            if e[0] == 0x90 and e[4] > 0:
                if e[2] == 9:            # GM 鼓通道
                    continue
                pending[(e[2], e[3])].append((e[1], e[4]))
            elif e[0] == 0x80 or (e[0] == 0x90 and e[4] == 0):
                key = (e[2], e[3])
                if pending[key]:
                    st, vel = pending[key].pop(0)
                    if e[1] > st:
                        notes.append((st, e[1] - st, e[3], vel))
                    else:
                        warn.add(f"畸形 note-off（tick {e[1]} ≤ on {st}），已丢弃")
        for key, lst in pending.items():
            for st, vel in lst:
                dur = max(1, last_tick - st)
                warn.add(f"note-on 无配对 off：ch{key[0]} note{key[1]} tick{st}，"
                         f"按 {dur} tick 收尾")
                notes.append((st, dur, key[1], vel))
    notes.sort(key=lambda n: (n[0], n[2]))
    for a, b in zip(notes, notes[1:]):
        if b[0] < a[0] + a[1]:
            warn.add(f"同轨重叠：note{a[2]}@{a[0]}+{a[1]} 与 note{b[2]}@{b[0]}"
                     f"（DSP 侧将抢占）")
    return notes


# --------------------------------------------------------------------------- #
# 资源打包
# --------------------------------------------------------------------------- #
def build_payload(track_events: list[list[tuple]]) -> bytes:
    """track_events[tr] = [(t, phase_inc, dur_ms, note, vel, timbre, flags)]"""
    n_tracks = len(track_events)
    n_total = sum(len(x) for x in track_events)
    head = struct.pack("<BBHII", n_tracks, 0, 0, FS, n_total) + b"\0" * 4
    assert len(head) == 16
    tbl = bytearray()
    events = bytearray()
    ev_base = len(head) + 8 * n_tracks
    for evs in track_events:
        tbl += struct.pack("<HHI", len(evs), 0, ev_base + len(events))
        for (t, inc, dur_ms, note, vel, timbre, flags) in evs:
            events += struct.pack("<IIHBBBBH", t, inc, dur_ms, note, vel, timbre, flags, 0)
    return bytes(head) + bytes(tbl) + bytes(events)


def build_blob(payload: bytes) -> bytes:
    crc = zlib.crc32(payload) & 0xFFFFFFFF
    hdr = struct.pack("<IHHII", MAGIC, VERSION, 0, len(payload), crc)
    assert len(hdr) == HDR_BYTES
    assert len(payload) % 4 == 0
    return hdr + payload


def parse_blob(blob: bytes):
    """按文档 §3/§4 反解，供 --verify 使用。"""
    magic, version, _flags, plen, crc = struct.unpack_from("<IHHII", blob, 0)
    assert magic == MAGIC, f"magic 0x{magic:08X}"
    assert version == VERSION, f"version {version}"
    payload = blob[HDR_BYTES:HDR_BYTES + plen]
    assert len(payload) == plen, "长度截断"
    assert (zlib.crc32(payload) & 0xFFFFFFFF) == crc, "CRC 不符"
    n_tracks, flags, _rsv, fs, n_total = struct.unpack_from("<BBHII", payload, 0)
    assert fs == FS and flags == 0
    table = []
    for k in range(n_tracks):
        n_ev, _r, off = struct.unpack_from("<HHI", payload, 16 + 8 * k)
        table.append((n_ev, off))
    tracks = []
    for n_ev, off in table:
        evs = []
        for i in range(n_ev):
            e = struct.unpack_from("<IIHBBBBH", payload, off + 16 * i)
            evs.append(e[:7])
        tracks.append(evs)
    assert sum(len(t) for t in tracks) == n_total
    return dict(n_tracks=n_tracks, fs=fs, tracks=tracks, crc=crc, plen=plen)


# --------------------------------------------------------------------------- #
# C 代码输出
# --------------------------------------------------------------------------- #
def emit_c(song: str, blob: bytes, meta: dict, out: Path, blob_bytes: int,
           write_active: bool = True):
    words = list(struct.unpack(f"<{blob_bytes // 4}I", blob))
    guard = f"SCORE_{song.upper()}_H"

    out.joinpath(f"score_{song}.h").write_text(
        f"""/* 生成物：tools/midi2score.py，勿手改 */
#ifndef {guard}
#define {guard}

#include <stdint.h>

#define SCORE_{song.upper()}_N_TRACKS   {meta['n_tracks']}u
#define SCORE_{song.upper()}_N_EVENTS   {meta['n_events']}u
#define SCORE_{song.upper()}_FS         {meta['fs']}u
#define SCORE_{song.upper()}_BLOB_BYTES {blob_bytes}u
#define SCORE_{song.upper()}_BLOB_WORDS (SCORE_{song.upper()}_BLOB_BYTES / 4u)

/* 与曲目名无关的统一别名：active_score.h 只需 #include 本文件即可切曲 */
#define SCORE_BLOB        score_{song}_blob
#define SCORE_N_TRACKS    SCORE_{song.upper()}_N_TRACKS
#define SCORE_BLOB_WORDS  SCORE_{song.upper()}_BLOB_WORDS

/* 4 B 对齐（I4）；内容 = 16 B 容器头 + payload */
extern const uint32_t score_{song}_blob[SCORE_{song.upper()}_BLOB_WORDS];

#endif /* {guard} */
""", encoding="utf-8")

    lines = []
    for i in range(0, len(words), 8):
        chunk = ", ".join(f"0x{w:08X}u" for w in words[i:i + 8])
        lines.append("    " + chunk + ",")
    out.joinpath(f"score_{song}.c").write_text(
        f"""/* 生成物：tools/midi2score.py，勿手改。
 * 曲目：{meta['title']}
 * 轨数：{meta['n_tracks']}  事件：{meta['n_events']}  时长：{meta['seconds']:.2f} s
 * payload CRC32：0x{meta['crc']:08X}   字节数：{blob_bytes}
 */
#include <stdint.h>
#include "score_{song}.h"

const uint32_t score_{song}_blob[SCORE_{song.upper()}_BLOB_WORDS] = {{
{chr(10).join(lines)}
}};
""", encoding="utf-8")

    if write_active:
        out.joinpath("active_score.h").write_text(
            f"""/* 选曲：只改下面这一行 #include —— 每个 score_<曲名>.h 都提供统一的
 * SCORE_BLOB / SCORE_N_TRACKS / SCORE_BLOB_WORDS 别名，不需要同步其他宏。 */
#ifndef ACTIVE_SCORE_H
#define ACTIVE_SCORE_H

#include "score_{song}.h"      /* ← 换曲子只改这一行 */

#endif /* ACTIVE_SCORE_H */
""", encoding="utf-8")


# --------------------------------------------------------------------------- #
def load_track_timbres(path: Path | None) -> dict[int, tuple[int, int]]:
    """轨道号 → (音色索引, 移调半音)。

    文件格式（每行 `轨号 = 音色索引[, 移调]`，# 之后为注释）：
        0 = 0          # 0-lead-main → lead-sine，不移调
        2 = 2, +12     # 2-pluck-main → pluck，抬升一个八度
        2 = 2, -12     # 也可以降一个八度（范围 ±48）
    """
    m: dict[int, tuple[int, int]] = {}
    if path is None or not path.exists():
        return m
    for lineno, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        k, sep, v = line.partition("=")
        if not sep:
            raise ValueError(f"{path}:{lineno}: 需要 `轨号 = 音色索引[, 移调]`，"
                             f"得到 {line!r}")
        parts = [p.strip() for p in v.split(",")]
        try:
            tr = int(k)
            tb = int(parts[0])
            tpose = int(parts[1]) if len(parts) > 1 and parts[1] else 0
        except ValueError:
            raise ValueError(f"{path}:{lineno}: 数值不合法：{line!r}") from None
        if len(parts) > 2:
            raise ValueError(f"{path}:{lineno}: 只允许 `音色[, 移调]`：{line!r}")
        if not 0 <= tr <= 255:
            raise ValueError(f"{path}:{lineno}: 轨号越界 {tr}")
        if not 0 <= tb <= 255:
            raise ValueError(f"{path}:{lineno}: 音色索引越界 {tb}")
        if not -48 <= tpose <= 48:
            raise ValueError(f"{path}:{lineno}: 移调超出 ±48 半音：{tpose}")
        m[tr] = (tb, tpose)
    return m


def main() -> int:
    ap = argparse.ArgumentParser(description="MIDI → SCR1 乐谱资源")
    ap.add_argument("--song", required=True, help="曲目名（生成 score_<song>.c）")
    ap.add_argument("--out", required=True, help="输出目录，通常是 src/config")
    ap.add_argument("--title", default="", help="写入 .c 注释的曲目标题")
    ap.add_argument("--timbres-map", default="src/config/track_timbres.txt",
                    help="轨号→音色索引/移调映射文件；缺省时全部填 0")
    ap.add_argument("--no-active", action="store_true",
                    help="不写 active_score.h（重生成非当前曲目时用）")
    ap.add_argument("--no-verify", action="store_true", help="跳过反解校验")
    ap.add_argument("midis", nargs="+", help="按轨道顺序给出 MIDI 文件")
    args = ap.parse_args()

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    tmap = load_track_timbres(Path(args.timbres_map))
    print(f"  映射：{args.timbres_map}（{len(tmap)} 条）")

    warn = Warnings()
    track_events = []
    ref_ppq = None
    track_stats = []
    max_end_samples = 0

    for path_s in args.midis:
        path = Path(path_s)
        fmt, ppq, tracks = parse_midi(path)
        if ref_ppq is None:
            ref_ppq = ppq
        elif ppq != ref_ppq:
            print(f"错误：{path} 的 PPQ={ppq} 与首个文件 {ref_ppq} 不一致，"
                  "时间轴无法共用", file=sys.stderr)
            return 2
        tempos = [(e[1], int.from_bytes(e[3], "big"))
                  for evs in tracks for e in evs
                  if e[0] == "meta" and e[2] == 0x51]
        tm = TempoMap(tempos, ppq)
        notes = extract_notes(tracks, warn)
        tr = len(track_events)
        timbre, tpose = tmap.get(tr, (0, 0))
        evs = []
        for (tick, dur_ticks, note, vel) in notes:
            t = tick_to_samples(tm, tick)
            dur_ms = ticks_to_ms(tm, tick, dur_ticks)
            if dur_ms > 65535:
                warn.add(f"{path.name}: 音长 {dur_ms} ms 超 u16，饱和")
                dur_ms = 65535
            out_note = note + tpose
            if out_note < 0 or out_note > 127:
                warn.add(f"{path.name}: 移调后音高 {out_note} 越界，已夹到 0..127")
                out_note = 0 if out_note < 0 else 127
            evs.append((t, note_to_phase_inc(out_note), max(1, dur_ms),
                        out_note, vel, timbre, 0))
            max_end_samples = max(max_end_samples, t + max(1, dur_ms) * FS // 1000)
        track_events.append(evs)
        bpm = 60e6 / tm.items[0][1]
        track_stats.append((path.name, len(evs), bpm, fmt, ppq))
        print(f"  轨 {tr}: {path.name}  fmt={fmt} ppq={ppq} "
              f"bpm≈{bpm:.1f} 音符={len(evs)} timbre={timbre} "
              f"移调={tpose:+d} 首音={evs[0][0] if evs else '-'}样本")

    missing = sorted(set(tmap) - set(range(len(track_events))))
    if missing:
        warn.add(f"映射文件里有不存在的轨号 {missing}（只有 "
                 f"{len(track_events)} 条轨）")

    if len(track_events) > 255:
        print("错误：轨数超过 255", file=sys.stderr)
        return 2

    payload = build_payload(track_events)
    blob = build_blob(payload)
    meta = dict(n_tracks=len(track_events),
                n_events=sum(len(t) for t in track_events),
                fs=FS,
                crc=zlib.crc32(payload) & 0xFFFFFFFF,
                seconds=max_end_samples / FS,
                title=args.title or args.song)
    emit_c(args.song, blob, meta, out, len(blob), write_active=not args.no_active)

    if not args.no_verify:
        back = parse_blob(blob)
        assert back["n_tracks"] == meta["n_tracks"]
        assert [len(t) for t in back["tracks"]] == [len(t) for t in track_events]
        for got, want in zip(back["tracks"], track_events):
            assert len(got) == len(want)
            for g, w in zip(got, want):
                assert g[:2] == (w[0], w[1]), f"事件反解不符 {g} vs {w}"
                assert g[2] == w[2] and g[3] == w[3] and g[4] == w[4]
        print(f"  反解校验：通过（{len(blob)} B，CRC=0x{meta['crc']:08X}）")

    for w in warn.items[:20]:
        print(f"  警告：{w}")
    if len(warn.items) > 20:
        print(f"  警告：另有 {len(warn.items) - 20} 条未显示")

    print(f"  输出：{out / f'score_{args.song}.c'} ({len(blob)} B, "
          f"{meta['n_events']} 事件, {meta['seconds']:.2f} s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
