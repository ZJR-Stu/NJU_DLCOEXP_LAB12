# NJU DLCOEXP Lab 12 · RV32I 终端

在 Nexys A7-100T 上运行的五级流水线 RISC-V 计算机。通过 USB 键盘输入命令，CPU 执行裸机 C 程序，结果显示在 VGA 屏幕上。终端现已集成实时音频：输入 `audio` 后可以完整播放多轨曲目，或进入单旋律循环合成器编辑全部音色参数并管理 RAM 音色库。仓库包含完整 RTL、字模、固件镜像、仿真模型和编译得到的位流。

[上板位流](build/lab12_top.bit) · [Vivado 工程](lab12.xpr) · [命令实现](firmware/main.c) · [系统测试](sim/lab12_top_test.v)

![640×480 VGA 输出仿真，展示 hello、time、fib 和 help](build/terminal.png)

## 快速上板

1. 将显示器接到 VGA 口，键盘接到 USB HOST 口，编程线接到 PROG/UART 口。
2. 在 Vivado Hardware Manager 中依次选择 **Open Target → Auto Connect → Program Device**，加载 [lab12_top.bit](build/lab12_top.bit)。
3. 将 SW0 拨到 1 再拨回 0。LED0 亮起后，等待屏幕出现 `> `，输入 `help` 并按 Enter。

| 命令 | 结果 |
| --- | --- |
| `help` | 列出命令、参数和说明 |
| `hello` | 输出 `Hello World!` |
| `time` | 显示从最近一次复位起经过的整秒数 |
| `fib 10` | 输出 `55`。采用 F(0) = 0 和 F(1) = 1，参数范围为 0–47 |
| `fib 48` | 提示 `Usage: fib n (0..47)` |
| `audio` | 进入音频界面：`play` 整曲播一遍，`synth` 进入单旋律合成器；`quit` 或 Ctrl+C 退出并重建普通 terminal |
| 未知命令 | 输出 `Unknown Command` |

音频界面的键位、命令、全部 27 个参数、`.data` 音色库和测试方法见
[音频集成说明](firmware/audio/README.md)。进入 `audio` 后原终端命令不再接收；
在 audio HOME 输入 `quit`，或在 HOME、播放器、synth（含输入编辑）中按 Ctrl+C，
都会把音频停在静音，然后重建标题为 `terminal` 的普通界面和新的输入行。VGA
字符 RAM 对 CPU 只写，退出时无法读回旧画面，所以旧屏幕/回看历史会清空（已保存
的 synth 音色库和运行秒数仍在）。返回后仍可继续输入 `help`、`time`、`fib`，
也可再次进入 `audio`。`play` 自然播完一遍自动回 audio HOME；未保存的 synth
音色修改在退出时丢弃。

每条命令最多 127 个字符。Backspace 可跨自动换行删除本次输入。Page Up 和 Page Down 每次翻动最多 29 行，屏幕之前还能保留 98 行历史。回看时光标隐藏，继续输入会返回原命令行。复位会清空历史。

## 工程结构

| 路径 | 职责 |
| --- | --- |
| [board](board/) · [lab12.xdc](lab12.xdc) | 板级顶层、时钟、复位和引脚约束 |
| [rtl/cpu](rtl/cpu/) | RV32IM 五级流水线、寄存器堆、前转和暂停、DSP 乘法器与多周期除法 |
| [rtl/soc](rtl/soc/) | 指令 ROM、数据 RAM、地址译码、跨时钟同步、计时器 |
| [rtl/audio](rtl/audio/) | 8 位 PWM 音频输出与 22 050 Hz 采样节拍 |
| [rtl/keyboard](rtl/keyboard/) | PS/2 帧接收、扫描码译码、字符队列 |
| [rtl/vga](rtl/vga/) | 字符显存、字模、光标和 VGA 扫描时序 |
| [firmware](firmware/) | 启动汇编、链接脚本、终端驱动、命令解析和初始化镜像 |
| [firmware/audio](firmware/audio/) | 公共音频控制层、VGA TUI、`.data` 音色库及主机测试；最终固件同时链接下面两个引擎 |
| [firmware/audio/audio-decoder](firmware/audio/audio-decoder/) | 完整多轨乐谱播放器与 x86 参考实现，现增加歌曲标题、整曲进度和重播复位 |
| [firmware/audio/synth](firmware/audio/synth/) | 单旋律循环合成器、回声/detune 与全参数运行时音色；原独立渲染入口保留兼容默认 |
| [sim](sim/) | PS/2 键盘模型、音频与乘除法单元测试、系统级自检 |
| [build](build/) | 可直接上板的位流与 VGA 仿真截图 |

## 从源码运行

目标器件为 `xc7a100tcsg324-1`，使用 Vivado 2020.2。可直接打开 `lab12.xpr`，也可在已配置 Vivado 的终端中从仓库根目录运行以下命令。

```sh
vivado -mode batch -source run_simulation.tcl
vivado -mode batch -source run_audio_sim.tcl
vivado -mode batch -source build_board.tcl
vivado -mode batch -source run_cpu_test.tcl
```

脚本均调用 [create_project.tcl](create_project.tcl) 加载源文件。工程文件缺失时会自动创建。原终端系统仿真通过时打印 `PASS lab12_top_test`；`run_audio_sim.tcl` 用实际 RV32IM/VGA/PS2/audio MMIO 跑新键盘 TUI 的冒烟并打印 `PASS audio_top_test`。布线、位流生成和时序检查通过后打印 `LAB12_BITSTREAM_PASS`，生成 `build/lab12_top.bit`；乘除法单元测试通过时打印 `PASS rv32im_test`。

### 修改固件

工程自带 [指令镜像](firmware/program.mem) 和 [数据镜像](firmware/data.mem)。修改 C、汇编、乐谱或音色库后，使用 GNU Make、Python 和 RISC-V 裸机 GCC 重新生成两份镜像，再运行上述仿真与构建命令。`run_audio_sim.tcl` 与 `make -C firmware/audio test` 的主机音频测试互不替代。

```sh
make -C firmware
```

当前默认工具前缀为 `riscv-none-elf-`，最终音频固件用 RV32IM / ILP32、`-O2 -flto`，可用 `make -C firmware CROSS=...` 覆盖前缀。

## 软硬件接口

100 MHz 板载时钟经两级分频后产生两个时钟域：`divider[0]` 的 50 MHz 驱动 CPU、指令/数据存储器和总线译码，`divider[1]` 的 25 MHz 驱动 VGA、键盘和定时器。两个域之间由 [lab12_cdc.v](rtl/soc/lab12_cdc.v) 连接：写操作把数据压在 CPU 侧并用翻转握手交给慢域，读操作经同步器进入 CPU 域，显存则是一块写口在 50 MHz、读口在 25 MHz 的真双口 BRAM。CPU 在下降沿推进流水线，存储器和总线在上升沿采样。键盘字符进入 FIFO 后，软件依次查询、读取、确认出队，再把字符和颜色属性写入显存。

| 字节地址 | 用途 |
| --- | --- |
| `0x00000000` | 256 KiB 指令 ROM，复位入口 |
| `0x00100000` | 128 KiB 数据 RAM，存放常量、变量和栈 |
| `0x00200000` | 32 KiB 字符显存，每格 16 位，低字节为 ASCII，高字节为显示样式 |
| `0x00208000` | 当前显示的第一行，范围为 0–126 |
| `0x00208004` | 位 15 使能显示，位 14 隐藏光标，位 13–7 和 6–0 指定物理行与列 |
| `0x00300000`、`0x00300004`、`0x00300008` | 键盘就绪、队首数据和出队确认 |
| `0x00400000` | 32 位运行秒数 |
| `0x00500000` | 音频样本，写低 8 位，按 22 050 Hz 更新 |
| `0x00500004` | 音频就绪位，读位 0；写任意值清 0 |

显存每行跨距为 128 格。物理行 0–126 构成环形缓冲区，物理行 127 保存标题。VGA 每次显示 29 行正文，回看时只移动显示起点。具体实现见 [终端驱动](firmware/terminal.c) 和 [VGA 显存控制器](rtl/vga/vga_mmio.v)。

### 音频输出

`AUD_PWM`（A11）由 [audio_mmio.v](rtl/audio/audio_mmio.v) 输出 8 位 PWM。载波固定 256 个时钟（50 MHz 下 195.3 kHz），样本值只在载波周期的起点更新，所以一个 PWM 周期内的占空比不会变化。每个样本的预算是 `CPU_HZ / AUDIO_HZ` ≈ 2268 个时钟（50 MHz），DSP 必须在这个预算内算完，否则会错过采样节拍、音高被拉低。整曲播放时，控制层的取键和 VGA 刷新与 DSP 共用这份预算：进入播放器时先备好整屏，出声后只在真正有脏行时扫描，播放进度只增量更新发生变化的显示格；不能用逐样本重排整行或空转扫描 30 行来占掉实时余量。

采样节奏由模块自己产生：分数累加器按 `CPU_HZ / AUDIO_HZ` 精确得到 22 050 Hz，每个周期把 `0x00500004` 的位 0 置 1；CPU 写 `0x00500000` 后该位自动清 0，写 `0x00500004` 也能清 0。合成器子项目 [firmware/audio/audio-decoder](firmware/audio/audio-decoder/) 的板级 HAL 通过下面的接口发布样本：

```c
#define AUDIO_SAMPLE (*(volatile uint32_t *)0x00500000u)
#define AUDIO_READY  (*(volatile uint32_t *)0x00500004u)

void hal_publish(uint8_t sample)
{
    while (!(AUDIO_READY & 1u)) { }
    AUDIO_SAMPLE = sample;
    AUDIO_READY = 0;
}
```

样本是无符号 8 位，128 为静音中点。大声/小声不是软件接口：`SW[1]` 直接驱动功放的 `AUD_SD` 脚（D12），拨到 1 使能功放（大声），拨到 0 关断功放（小声），这条路径完全不经过 CPU 和 MMIO。

### 存储器容量

指令存储器与数据存储器都是 [lab12_memory.v](rtl/soc/lab12_memory.v) 里的普通寄存器数组，靠 `rom_style`、`ram_style` 属性由 Vivado 推断为块 RAM（RAMB36E1），工程中没有 IP 核。当前容量为 256 KiB 指令存储器与 128 KiB 数据存储器，布线后共占 101 块，其中指令 62、数据 32、显存 6、字模 1，约为 xc7a100t 全部 135 块的 75%。时序收敛于 50 MHz 的 CPU 域（+0.84 ns）与 25 MHz 的外设域（约 +28 ns）。块数少于按容量直接估算的 64 + 32 + 8，是因为 Vivado 把指令字里恒为 1 的第 0 位实现成常量，并裁掉了显存中显示逻辑不读的样式位。

修改容量必须同步两处，遗漏任何一处都会让镜像与阵列不匹配：

| 位置 | 内容 |
| --- | --- |
| [board/lab12_top.v](board/lab12_top.v) | `ROM_WORDS`、`RAM_WORDS`，以 32 位字为单位，必须为 2 的幂 |
| [firmware/sections.ld](firmware/sections.ld) | `ROM`、`RAM` 两个区域的 `LENGTH` |

`lab12_mmio` 的 RAM 选择位宽由 `RAM_WORDS` 推导，[make_mem.py](firmware/make_mem.py) 从 `sections.ld` 读取长度并补齐镜像，两处都不用单独修改。地址空间保持不变：指令存储器不得越过 `0x00100000`，数据 RAM 不得越过 `0x00200000` 的显存。改完容量后要重新运行 `make -C firmware`，把两份镜像补齐到新的字深。

## RV32M 扩展

`MUL/MULH/MULHSU/MULHU` 在 EX 级由一块 32×32 无符号乘法器完成，综合到 4 个 DSP48E1。三种有符号高半字不再各乘一次，而是用 `signed(a)*signed(b) = a*b - (a<0 ? 2^32*b : 0) - (b<0 ? 2^32*a : 0)`、`signed(a)*unsigned(b) = a*b - (a<0 ? 2^32*b : 0)` 修正得到。`DIV/DIVU/REM/REMU` 是 32 拍移位减法，EX 级用 `div_stall` 冻结 PC、IF/ID 和 ID/EX，结果在下一拍按普通写回结果流动；一次除法固定 33 个时钟（1 拍启动 + 32 拍迭代），连续除法也能正确衔接。

| 情况 | 结果 |
| --- | --- |
| 除数为 0 | `DIV/DIVU` 得 `0xFFFFFFFF`，`REM/REMU` 得被除数 |
| `0x80000000 / -1` | 商 `0x80000000`，余数 0 |

乘法路径是目前的最差路径（`mem_rd` 前转 → 乘法器 → EX/MEM），50 MHz 下留 +0.84 ns 裕量；要再提速就得给乘法器加一拍流水，代价是 MUL 多一个周期的气泡。

单元测试 [rv32im_test.v](sim/rv32im_test.v) 用手工编码的小程序覆盖 8 条指令的典型值、除零、有符号溢出和连续除法：

```sh
vivado -mode batch -source run_cpu_test.tcl
```

通过时打印 `PASS rv32im_test`。

## 验证范围

系统测试通过 PS/2 输入帧执行命令，检查显存内容和整帧 VGA 像素顺序，覆盖退格、连续命令、参数边界、历史覆盖、翻页后恢复输入与复位。仿真缩短了计时周期，实板每 2500 万个时钟计一秒。
