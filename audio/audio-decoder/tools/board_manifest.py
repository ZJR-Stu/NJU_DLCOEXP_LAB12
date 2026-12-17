"""board_manifest.py —— 生成 build/board/manifest.txt（产物自检 + 周期预算）

做四件事，全部基于实测而不是估算：
  1. 解析 synth.elf 的 section 头，报 .text/.rodata/.data/.bss 的大小与地址；
  2. 数两份 .mem 的行数、字节数、SHA-256；
  3. 调 tools/rvsim 把固件按 RV32IM 指令级跑一遍，取【每样本周期数】的最大值；
  4. 把三者拼成 manifest.txt。

用法：
  python tools/board_manifest.py --dir build/board --elf build/board/synth.elf \
      --sim build/rvsim.exe
"""
import argparse
import hashlib
import pathlib
import re
import struct
import subprocess
import sys

BUDGET = 2268          # 50 MHz / 22050 Hz = 2267.6 → 整数预算 2268
CPU_MHZ = 50.0


def sections(elf):
    """返回 [(name, addr, size, type)]，按链接顺序。"""
    data = pathlib.Path(elf).read_bytes()
    assert data[:4] == b"\x7fELF" and data[4] == 1 and data[5] == 1, "不是 ELF32 小端"
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)
    stroff, = struct.unpack_from("<I", data, shoff + shstrndx * shentsize + 0x10)
    out = []
    for i in range(shnum):
        base = shoff + i * shentsize
        name_off, sh_type = struct.unpack_from("<II", data, base)
        addr, off, size = struct.unpack_from("<III", data, base + 0x0C)
        end = data.index(b"\0", stroff + name_off)
        name = data[stroff + name_off:end].decode()
        if sh_type == 8:            # SHT_NOBITS
            name = name or ".bss"
        out.append((name, addr, size, sh_type, off))
    return out


def mem_stats(path, expected_lines):
    raw = pathlib.Path(path).read_bytes()
    lines = raw.decode("ascii").splitlines()
    bad = [i for i, l in enumerate(lines, 1) if not re.fullmatch(r"[0-9a-f]{8}", l)]
    return {
        "path": path,
        "lines": len(lines),
        "expected": expected_lines,
        "bytes": len(raw),
        "sha": hashlib.sha256(raw).hexdigest(),
        "bad": bad,
    }


def run_sim(sim, elf, cap):
    # 不能用 capture_output：子进程管道会被沙箱挡成挂死，改成文件重定向
    with open("build/sim_stdout.txt", "w") as fo, open("build/sim_stderr.txt", "w") as fe:
        rc = subprocess.run([sim, str(elf), "--max-samples", str(cap)],
                            stdout=fo, stderr=fe).returncode
    if rc != 0:
        print(pathlib.Path("build/sim_stderr.txt").read_text(encoding="utf-8", errors="replace"),
              file=sys.stderr)
        raise SystemExit(f"rvsim 失败（returncode={rc}）")
    text = pathlib.Path("build/sim_stdout.txt").read_text(encoding="utf-8", errors="replace")
    stats = {}
    for line in text.splitlines():
        parts = line.split()
        if parts and parts[0] == "HIST":
            stats.setdefault("HIST", []).append((parts[1], int(parts[2])))
            continue
        if len(parts) == 2:
            stats[parts[0]] = parts[1]
        elif parts and parts[0].startswith("TOP"):
            stats[parts[0]] = (int(parts[1]), int(parts[2]))
    return stats


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", default="build/board")
    ap.add_argument("--elf", default="build/board/synth.elf")
    ap.add_argument("--sim", default="build/rvsim.exe")
    ap.add_argument("--out", default="build/board/manifest.txt")
    ap.add_argument("--cap", type=int, default=2712150,
                    help="模拟样本上限；固件是无限循环，必须给上限（默认 = 当前曲目全长）")
    args = ap.parse_args()

    secs = sections(args.elf)
    prog = mem_stats(pathlib.Path(args.dir) / "program.mem", 65536)
    data = mem_stats(pathlib.Path(args.dir) / "data.mem", 32768)
    st = run_sim(args.sim, args.elf, args.cap)

    max_cyc = int(st["MAXCYC"])
    max_idx = int(st["MAXIDX"])
    n_samples = int(st["SAMPLES"])
    insn = int(st.get("INSN", 0))
    cycles = int(st.get("CYCLES", 0))
    slack = BUDGET - max_cyc

    L = []
    w = L.append
    w("lab12 SoC 音频固件 manifest")
    w("=" * 68)
    w("")
    w("[产物]")
    for m, label in ((prog, "program.mem"), (data, "data.mem")):
        w(f"  {label:<12} {m['path']}")
        w(f"              行数     {m['lines']}  (要求 {m['expected']}, "
          f"{'OK' if m['lines'] == m['expected'] else '不符'})")
        w(f"              字节数   {m['bytes']}")
        w(f"              SHA-256  {m['sha']}")
        w(f"              格式     {'全为 %08x 小写十六进制，无空行' if not m['bad'] else 'BAD'}")
    w("")
    w("[section]（来自 synth.elf 的 section 头）")
    total_alloc = 0
    for name, addr, size, stype, _off in secs:
        if not name.startswith((".text", ".rodata", ".data", ".bss")):
            continue
        if name == ".bss":
            w(f"  {name:<10} 0x{addr:08x}  {size:>8} B  (NOLOAD)")
        else:
            w(f"  {name:<10} 0x{addr:08x}  {size:>8} B")
            total_alloc += size
    w("")
    w("[容量检查]")
    tsize = sum(s for n, a, s, t, o in secs if n.startswith(".text"))
    rsize = sum(s for n, a, s, t, o in secs if n.startswith(".rodata"))
    dsize = sum(s for n, a, s, t, o in secs if n.startswith(".data"))
    bsize = sum(s for n, a, s, t, o in secs if n.startswith(".bss"))
    w(f"  .text              {tsize:>7} B / 262144 B (256 KiB ROM)")
    w(f"  .rodata+.data+.bss {rsize + dsize + bsize:>7} B / 131072 B (128 KiB RAM)")
    w(f"  + 1 KiB 栈 →       {rsize + dsize + bsize + 1024:>7} B / 131072 B")
    w("")
    w("[单样本周期]（tools/rvsim.c 指令级实测，非估算）")
    w(f"  预算                  {BUDGET} 周期 (CPU {CPU_MHZ:.0f} MHz / 22050 Hz = "
      f"{CPU_MHZ * 1e6 / 22050:.1f})")
    w(f"  实测最坏样本          {max_cyc} 周期（第 {max_idx} 个样本，"
      f"{max_idx / 22050:.3f} s）")
    w(f"  余量                  {slack} 周期 ({100.0 * slack / BUDGET:.1f}%)")
    w(f"  结论                  {'通过' if max_cyc < BUDGET else '超预算'}")
    w("")
    w("  次坏样本（前 8 个）：")
    for i in range(1, 9):
        key = f"TOP{i}"
        if key in st:
            c, idx = st[key]
            w(f"    #{i}  {c:>5} 周期  @ 样本 {idx}")
    w("")
    w(f"  模拟总样本            {n_samples}（{n_samples / 22050:.2f} s）")
    w(f"  模拟总指令            {insn}")
    w(f"  模拟总周期            {cycles}")
    w(f"  平均 CPI（含罚时）    {cycles / insn if insn else 0:.3f}")
    w("")
    w("[周期分布]（整曲逐样本）")
    over2268 = int(st.get("OVER2268", 0))
    over4535 = int(st.get("OVER4535", 0))
    w(f"  超过 2268 的样本      {over2268}（{100.0 * over2268 / n_samples:.4f}%）")
    w(f"  超过 4535 的样本      {over4535}（{100.0 * over4535 / n_samples:.4f}%）")
    w("  直方图（周期下限 → 样本数）：")
    hb = st.get("HIST", [])
    hmax = max((c for _l, c in hb), default=1)
    for lo, cnt in hb:
        w(f"    {lo:>5}  {cnt:>9}  {'#' * int(60 * cnt / hmax)}")
    w("  说明：第 0 个样本里含 synth_init() 的解析开销，不代表稳态负载。")
    w("")
    w("[周期模型]（rvsim.c，全部按上界取）")
    w("  1 周期   每条指令；乘法 mul/mulh/mulhu/mulhsu（4 个 DSP48E1，单周期）")
    w("  33 周期  div/divu/rem/remu（题目：除法 33 个时钟硬件阻塞）")
    w("  +2 周期  跳转与取到的分支（5 级流水无预测，按清流水罚时上界）")
    w("  1 周期   LW/SW/LB/LBU/SB（BRAM 单周期；未额外计 load-use 罚时）")
    w("  说明：最坏样本取【全曲逐样本实测的最大值】，不是典型值。")
    w("")
    pathlib.Path(args.out).write_text("\n".join(L) + "\n", encoding="utf-8")
    print("\n".join(L))


if __name__ == "__main__":
    main()
