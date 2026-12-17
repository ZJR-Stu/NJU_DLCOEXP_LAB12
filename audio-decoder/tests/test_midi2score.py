#!/usr/bin/env python3
"""阶段 3 测试：tools/midi2score.py 的合成用例 + 真实素材回归 + 产物编译检查。

运行：python tests/test_midi2score.py
"""

from __future__ import annotations

import importlib.util
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "midi2score.py"
CONFIG = ROOT / "src" / "config"

_ok = 0


def check(cond: bool, msg: str):
    global _ok
    if not cond:
        raise AssertionError(msg)
    _ok += 1
    print(f"  ok  {msg}")


def load_tool():
    spec = importlib.util.spec_from_file_location("midi2score_under_test", TOOL)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


M = load_tool()


# ----------------------------- MIDI 合成器 -------------------------------- #
def vlq(n: int) -> bytes:
    out = bytearray([n & 0x7F])
    n >>= 7
    while n:
        out.insert(0, 0x80 | (n & 0x7F))
        n >>= 7
    return bytes(out)


def build_midi(ppq: int, tracks: list[tuple[str, list[tuple[int, bytes]]]]) -> bytes:
    out = b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), ppq)
    for name, evs in tracks:
        body = bytearray()
        body += vlq(0) + b"\xff\x03" + vlq(len(name)) + name.encode()
        prev = 0
        for tick, data in sorted(evs, key=lambda e: e[0]):
            body += vlq(tick - prev) + data
            prev = tick
        body += vlq(0) + b"\xff\x2f\x00"
        out += b"MTrk" + struct.pack(">I", len(body)) + bytes(body)
    return out


def tempo(tick: int, us_per_qn: int) -> tuple[int, bytes]:
    return tick, b"\xff\x51\x03" + us_per_qn.to_bytes(3, "big")


def on(tick: int, note: int, vel: int = 100, ch: int = 0) -> tuple[int, bytes]:
    return tick, bytes([0x90 | ch, note, vel])


def off(tick: int, note: int, ch: int = 0) -> tuple[int, bytes]:
    return tick, bytes([0x80 | ch, note, 0])


def run_tool(midis: list[Path], song: str, out: Path, extra=()) -> tuple[int, str]:
    env = dict(os.environ, PYTHONIOENCODING="utf-8")
    r = subprocess.run([sys.executable, str(TOOL), "--song", song, "--out", str(out),
                        *extra, *map(str, midis)],
                       capture_output=True, text=True, encoding="utf-8",
                       errors="replace", env=env)
    return r.returncode, (r.stdout or "") + (r.stderr or "")


def read_blob(c_path: Path) -> bytes:
    words = []
    for line in c_path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or not line.startswith("0x"):
            continue
        for tok in line.rstrip(",").split(","):
            tok = tok.strip()
            if tok:
                words.append(int(tok.rstrip("u"), 16))
    return struct.pack(f"<{len(words)}I", *words)


# -------------------------------- 用例 ------------------------------------ #
def test_tempo_change(tmp: Path):
    print("[1] 中途变速：onset 采样点、dur 毫秒都必须从 onset 积分")
    evs_meta = [tempo(0, 500_000), tempo(96, 250_000)]
    evs_notes = [on(0, 60), off(96, 60), on(192, 62), off(288, 62)]
    midi = tmp / "tempo.mid"
    midi.write_bytes(build_midi(96, [("meta", evs_meta), ("lead", evs_notes)]))
    code, log = run_tool([midi], "t_tempo", tmp)
    check(code == 0, f"工具退出码 0（{log.strip().splitlines()[-1] if log else ''}）")
    blob = read_blob(tmp / "score_t_tempo.c")
    info = M.parse_blob(blob)
    check(info["n_tracks"] == 1, "1 个输入文件 → 1 条轨（纯 meta 轨不建槽）")
    ev = info["tracks"][0]
    check(len(ev) == 2, "2 个音符事件")
    check(ev[0][0] == 0 and ev[0][2] == 500, f"首音 t=0, dur=500ms（得到 {ev[0][:3]}）")
    # tick192 = 96 tick @500000us + 96 tick @250000us = 750000us → 16538 样本
    check(ev[1][0] == 16538, f"变速后 onset=16538 样本（得到 {ev[1][0]}）")
    check(ev[1][2] == 250, f"变速后 dur=250ms（得到 {ev[1][2]}）")
    check(ev[0][1] == M.note_to_phase_inc(60), "phase_inc 与音高一致")


def test_unmatched_and_drum(tmp: Path):
    print("[2] 未配对 note-on / 鼓通道")
    evs_meta = [tempo(0, 500_000)]
    evs_notes = [on(10, 60), on(200, 62), off(300, 62), on(0, 38, ch=9), off(50, 38, ch=9)]
    midi = tmp / "odd.mid"
    midi.write_bytes(build_midi(96, [("meta", evs_meta), ("lead", evs_notes)]))
    code, log = run_tool([midi], "t_odd", tmp)
    check(code == 0, "工具退出码 0")
    check("无配对 off" in log, "对未配对 note-on 告警")
    check("错误" not in log, "未因怪异素材报错退出")
    info = M.parse_blob(read_blob(tmp / "score_t_odd.c"))
    ev = info["tracks"][0]
    check(len(ev) == 2, "鼓通道音符被丢弃（剩 2 个音符）")
    check(ev[0][3] == 60 and ev[0][2] > 0, "未配对的音给了正音长兜底")
    check(all(e[3] != 38 for e in ev), "note 38（鼓）不在产物里")


def test_overlap(tmp: Path):
    print("[3] 同轨重叠：告警但保留（DSP 侧抢占）")
    evs = [tempo(0, 500_000), on(0, 60), off(100, 60), on(50, 62), off(150, 62)]
    midi = tmp / "overlap.mid"
    midi.write_bytes(build_midi(96, [("meta", evs[:1]), ("lead", evs[1:])]))
    code, log = run_tool([midi], "t_overlap", tmp)
    check(code == 0, "工具退出码 0")
    check("重叠" in log, "重叠被告警")
    info = M.parse_blob(read_blob(tmp / "score_t_overlap.c"))
    check(len(info["tracks"][0]) == 2, "两个事件都保留")


def test_determinism_and_real(tmp: Path):
    print("[4] 真实素材回归 + 确定性（同输入两次逐字节一致）")
    midis = [ROOT / "data/midi/0-lead-main.mid", ROOT / "data/midi/1-lead-delay.mid"]
    d1, d2 = tmp / "d1", tmp / "d2"
    d1.mkdir(); d2.mkdir()
    check(run_tool(midis, "song", d1)[0] == 0, "第一次生成成功")
    check(run_tool(midis, "song", d2)[0] == 0, "第二次生成成功")
    for name in ("score_song.c", "score_song.h", "active_score.h"):
        check((d1 / name).read_bytes() == (d2 / name).read_bytes(),
              f"{name} 两次渲染逐字节一致（I9）")
    info = M.parse_blob(read_blob(d1 / "score_song.c"))
    check(info["n_tracks"] == 2, "2 个文件 → 2 条轨")
    check([len(t) for t in info["tracks"]] == [684, 684], "每轨 684 音符")
    check(info["tracks"][0][0][0] == 0, "轨 0 首音在样本 0")
    check(info["tracks"][1][0][0] == 7517, "轨 1 首音在样本 7517（72 tick ≈ 340.9 ms 延迟）")
    check(info["tracks"][1][0][3] == info["tracks"][0][0][3] == 56, "两轨首音同高（同旋律）")


def test_timbres_map(tmp: Path):
    print("[5] 轨道 → 音色 映射文件")
    midis = [ROOT / "data/midi/0-lead-main.mid", ROOT / "data/midi/1-lead-delay.mid"]
    mp = tmp / "map.txt"
    mp.write_text("# 注释\n0 = 5\n1 = 7\n", encoding="utf-8")
    d = tmp / "mapout"
    d.mkdir()
    code, log = run_tool(midis, "t_map", d, extra=("--timbres-map", str(mp)))
    check(code == 0, "带映射文件生成成功")
    info = M.parse_blob(read_blob(d / "score_t_map.c"))
    check([t[0][5] for t in info["tracks"]] == [5, 7], "两个轨的 timbre 字段 = 5/7")
    check(len({e[5] for tr in info["tracks"] for e in tr}) == 2, "同轨内音色一致")

    mp.write_text("0 = 5\n9 = 1\n", encoding="utf-8")
    code, log = run_tool(midis, "t_map2", d, extra=("--timbres-map", str(mp)))
    check(code == 0 and "不存在的轨号" in log, "映射里有越界轨号时告警")

    mp.write_text("0 = 0\n1 = 1, +12\n", encoding="utf-8")
    code, log = run_tool(midis, "t_tp", d, extra=("--timbres-map", str(mp)))
    check(code == 0, "带移调列生成成功")
    info = M.parse_blob(read_blob(d / "score_t_tp.c"))
    a, b = info["tracks"][0][0], info["tracks"][1][0]
    check(b[3] == a[3] + 12, f"移调后 note +12（{a[3]} → {b[3]}）")
    check(abs(b[1] - 2 * a[1]) <= 2, f"八度移调后 phase_inc 翻倍（{a[1]} → {b[1]}）")


def test_compile(tmp: Path):
    print("[5] 生成物可编译（gcc）")
    gcc = shutil.which("gcc")
    if not gcc:
        print("  skip  无 gcc")
        return
    obj = tmp / "score.o"
    r = subprocess.run([gcc, "-std=c99", "-Wall", "-Wextra", "-c",
                        str(CONFIG / "score_song.c"), "-o", str(obj),
                        "-I", str(CONFIG)], capture_output=True, text=True)
    check(r.returncode == 0, f"score_song.c 编译无错（{r.stderr.strip()[:200]}）")


def main() -> int:
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        test_tempo_change(tmp)
        test_unmatched_and_drum(tmp)
        test_overlap(tmp)
        test_determinism_and_real(tmp)
        test_timbres_map(tmp)
        test_compile(tmp)
    print(f"\n全部通过：{_ok} 项断言")
    return 0


if __name__ == "__main__":
    sys.exit(main())


