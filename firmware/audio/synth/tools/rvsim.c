/* =============================================================================
 * tools/rvsim.c —— 极简 RV32IM 指令级模拟器（只为"数周期"存在，不生成波形文件）
 *
 * 用途：把 build/board/synth.elf 跑起来，按 hal_publish 的写 MMIO 作为样本边界，
 * 统计【每个样本的 CPU 周期数】，从而给出 lab12 SoC（50 MHz / 22 050 Hz =
 * 2267.6 周期每样本）下的真实最坏情况，而不是拍脑袋估算。
 *
 * 周期模型（保守）：
 *   每条指令 1 周期
 *   div / divu / rem / remu      33 周期（题目：除法是 33 个时钟的硬件阻塞）
 *   mul / mulh / mulhsu / mulhu  1 周期（题目：乘法单周期，4 个 DSP48E1）
 *   跳转 / 取到的分支              3 周期（5 级流水、无预测，保守按 2 拍清零罚时）
 *   载入 1 周期（BRAM 单周期，不额外计 load-use 罚时）
 *
 * 内存模型：ROM 0x00000000..0x0003FFFF、RAM 0x00100000..0x0011FFFF、
 * 音频 MMIO 0x00500000（写样本）/ 0x00500004（ready，恒为 1）。
 *
 * 用法：rvsim synth.elf [--max-samples N] [--samples FILE]
 * ========================================================================== */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define ROM_BASE   0x00000000u
#define ROM_SIZE   0x00040000u
#define RAM_BASE   0x00100000u
#define RAM_SIZE   0x00020000u
#define AUDIO_SAMPLE 0x00500000u
#define AUDIO_READY  0x00500004u

static uint8_t rom[ROM_SIZE];
static uint8_t ram[RAM_SIZE];

static uint32_t x[32];
static uint32_t pc;

static uint64_t insn_count;
static uint64_t cyc_total;
static uint32_t cyc_sample;          /* 距上一次 publish 的周期数 */

static uint64_t n_samples;
static uint32_t max_cyc;
static uint32_t max_cyc_idx;
static uint32_t second_cyc[8];       /* 次大值列表（降序） */
static uint32_t second_idx[8];

static FILE *sample_out;
static FILE *cyc_out;
static long sample_cap = -1;

#define HIST_BUCKETS 80              /* 0..7999 周期，每 100 一档 */
static uint64_t hist[HIST_BUCKETS + 1];
static uint64_t n_over_1000, n_over_2268, n_over_4535;

static void print_histogram(void)
{
    int i;
    for (i = 0; i <= HIST_BUCKETS; i++) {
        if (!hist[i]) continue;
        if (i == HIST_BUCKETS) printf("HIST 8000+ %llu\n", (unsigned long long)hist[i]);
        else printf("HIST %d %llu\n", i * 100, (unsigned long long)hist[i]);
    }
    printf("OVER1000 %llu\n", (unsigned long long)n_over_1000);
    printf("OVER2268 %llu\n", (unsigned long long)n_over_2268);
    printf("OVER4535 %llu\n", (unsigned long long)n_over_4535);
}

/* 样本结束：记波形、记周期、推进计数 */
static void end_sample(void)
{
    if (cyc_out) {
        unsigned v = cyc_sample > 65535u ? 65535u : cyc_sample;
        fputc((int)(v & 0xFFu), cyc_out);
        fputc((int)(v >> 8), cyc_out);
    }
    if (n_samples > 0) {
        /* 第 0 个样本的周期里混着 synth_init() 的解析开销，不算稳态负载 */
        unsigned b = cyc_sample / 100u;
        if (b > HIST_BUCKETS) b = HIST_BUCKETS;
        hist[b]++;
        if (cyc_sample > 1000u)  n_over_1000++;
        if (cyc_sample > 2268u)  n_over_2268++;
        if (cyc_sample > 4535u)  n_over_4535++;
        if (cyc_sample > max_cyc) {
            for (int i = 7; i > 0; i--) { second_cyc[i] = second_cyc[i - 1]; second_idx[i] = second_idx[i - 1]; }
            second_cyc[0] = max_cyc; second_idx[0] = max_cyc_idx;
            max_cyc = cyc_sample;
            max_cyc_idx = (uint32_t)(n_samples - 1);
        } else {
            for (int i = 0; i < 8; i++) {
                if (cyc_sample > second_cyc[i]) {
                    for (int j = 7; j > i; j--) { second_cyc[j] = second_cyc[j - 1]; second_idx[j] = second_idx[j - 1]; }
                    second_cyc[i] = cyc_sample; second_idx[i] = (uint32_t)(n_samples - 1);
                    break;
                }
            }
        }
    }
    n_samples++;
    cyc_sample = 0;
}

static void die(const char *msg, uint32_t addr, uint32_t insn)
{
    fprintf(stderr, "TRAP: %s addr=0x%08x pc=0x%08x insn=0x%08x (第 %llu 条)\n",
            msg, addr, pc, insn, (unsigned long long)insn_count);
    exit(1);
}

static inline uint8_t *ptr_for(uint32_t addr, int write, uint32_t insn)
{
    if (addr - ROM_BASE < ROM_SIZE) {
        if (write) die("写 ROM", addr, insn);
        return &rom[addr - ROM_BASE];
    }
    if (addr - RAM_BASE < RAM_SIZE)
        return &ram[addr - RAM_BASE];
    return NULL;
}

static inline uint32_t load32(uint32_t addr, uint32_t insn)
{
    uint8_t *p = ptr_for(addr, 0, insn);
    if (!p) { if (addr == AUDIO_READY || addr == AUDIO_SAMPLE) return 1u; die("非法读", addr, insn); }
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void store32(uint32_t addr, uint32_t val, uint32_t insn)
{
    uint8_t *p;
    if (addr == AUDIO_SAMPLE) {
        /* 样本送出：结束本样本周期统计，开始下一个 */
        if (val > 255u) die("样本 > 255", val, insn);
        if (sample_out) fputc((int)val, sample_out);
        end_sample();
        if (sample_cap > 0 && (long)n_samples >= sample_cap) {
            fprintf(stderr, "达到 --max-samples %ld，停止\n", sample_cap);
            printf("SAMPLES %llu\n", (unsigned long long)n_samples);
            printf("MAXCYC %u\n", max_cyc);
            printf("MAXIDX %u\n", max_cyc_idx);
            for (int i = 0; i < 8; i++) printf("TOP%d %u %u\n", i + 1, second_cyc[i], second_idx[i]);
            printf("INSN %llu\n", (unsigned long long)insn_count);
            printf("CYCLES %llu\n", (unsigned long long)cyc_total);
            print_histogram();
            if (sample_out) fclose(sample_out);
            if (cyc_out) fclose(cyc_out);
            exit(0);
        }
        return;
    }
    if (addr == AUDIO_READY) return;            /* 写任意值清 ready，无需动作 */
    p = ptr_for(addr, 1, insn);
    if (!p) die("非法写", addr, insn);
    p[0] = (uint8_t)val; p[1] = (uint8_t)(val >> 8);
    p[2] = (uint8_t)(val >> 16); p[3] = (uint8_t)(val >> 24);
}

static inline int32_t sext(uint32_t v, int bits)
{
    uint32_t m = 1u << (bits - 1);
    v &= (bits == 32) ? 0xFFFFFFFFu : ((1u << bits) - 1u);
    return (int32_t)((v ^ m) - m);
}

/* ---------------------------------------------------------------------------
 * ELF32 小端：只把 SHF_ALLOC 的 section 按 sh_addr 落到内存模型里
 * ------------------------------------------------------------------------ */
static int load_elf(const char *path)
{
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    uint32_t shoff, shentsize, shnum;
    int i;

    if (!f) { fprintf(stderr, "打不开 %s\n", path); return 1; }
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    buf = (uint8_t *)malloc((size_t)sz);
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) { fprintf(stderr, "读失败\n"); return 1; }
    fclose(f);
    if (buf[0] != 0x7F || buf[1] != 'E' || buf[2] != 'L' || buf[3] != 'F') {
        fprintf(stderr, "%s 不是 ELF\n", path); return 1;
    }
    if (buf[4] != 1) { fprintf(stderr, "不是 ELF32\n"); return 1; }
    if (buf[5] != 1) { fprintf(stderr, "不是小端\n"); return 1; }

    memcpy(&shoff, buf + 32, 4);
    {
        /* 必须走 uint16_t 中转：直接 memcpy 2 字节进 uint32_t 会把高 16 位
         * 留成未初始化值，i=0 时偏移恰好为 0 看不出问题，i=1 立刻野指针。 */
        uint16_t v16;
        memcpy(&v16, buf + 46, 2); shentsize = v16;
        memcpy(&v16, buf + 48, 2); shnum = v16;
    }

    for (i = 0; i < (int)shnum; i++) {
        const uint8_t *s = buf + shoff + (uint32_t)i * shentsize;
        uint32_t name, type, flags, addr, off, size;
        memcpy(&name, s + 0, 4);
        memcpy(&type, s + 4, 4);
        memcpy(&flags, s + 8, 4);
        memcpy(&addr, s + 12, 4);
        memcpy(&off, s + 16, 4);
        memcpy(&size, s + 20, 4);
        (void)name;
        fprintf(stderr, "  [%d] type=%u flags=0x%x addr=0x%08x off=%u size=%u\n",
                i, type, flags, addr, off, size);
        if (!(flags & 0x2u)) continue;             /* SHF_ALLOC */
        if (type == 8u) continue;                  /* SHT_NOBITS (.bss) 已是 0 */
        if (size == 0) continue;
        if (addr < ROM_BASE + ROM_SIZE && addr + size <= ROM_BASE + ROM_SIZE) {
            memcpy(&rom[addr - ROM_BASE], buf + off, size);
        } else if (addr >= RAM_BASE && addr + size <= RAM_BASE + RAM_SIZE) {
            memcpy(&ram[addr - RAM_BASE], buf + off, size);
        } else {
            fprintf(stderr, "section 落在内存模型外：addr=0x%08x size=%u\n", addr, size);
            return 1;
        }
    }
    free(buf);
    return 0;
}

int main(int argc, char **argv)
{
    uint32_t insn;
    int a;
    long trace_every = 0;

    if (argc < 2) { fprintf(stderr, "用法: rvsim synth.elf [--max-samples N] [--samples FILE]\n"); return 2; }
    setvbuf(stderr, NULL, _IONBF, 0);   /* 崩了就靠这些行定位，必须不缓冲 */
    for (a = 2; a < argc; a++) {
        if (!strcmp(argv[a], "--max-samples") && a + 1 < argc) sample_cap = atol(argv[++a]);
        else if (!strcmp(argv[a], "--trace") && a + 1 < argc) trace_every = atol(argv[++a]);
        else if (!strcmp(argv[a], "--cyc-file") && a + 1 < argc) {
            cyc_out = fopen(argv[++a], "wb");
            if (!cyc_out) { fprintf(stderr, "无法写周期文件\n"); return 1; }
        }
        else if (!strcmp(argv[a], "--samples") && a + 1 < argc) {
            sample_out = fopen(argv[++a], "wb");
            if (!sample_out) { fprintf(stderr, "无法写样本文件\n"); return 1; }
        }
    }
    if (load_elf(argv[1])) return 1;
    fprintf(stderr, "已加载 %s：ROM/RAM 就绪，从 0x%08x 开始\n", argv[1], ROM_BASE);

    x[2] = RAM_BASE + RAM_SIZE;   /* sp = __stack_top，startup.S 会重设 */
    pc = ROM_BASE;

    for (;;) {
        uint32_t op, rd, rs1, rs2;
        int32_t s1, s2;

        if (pc - ROM_BASE >= ROM_SIZE) die("PC 越出 ROM", pc, 0);
        memcpy(&insn, &rom[pc - ROM_BASE], 4);
        pc += 4;
        insn_count++;
        cyc_total++;
        cyc_sample++;
        if (trace_every && (insn_count % (uint64_t)trace_every) == 0)
            fprintf(stderr, "insn=%llu pc=0x%08x\n", (unsigned long long)insn_count, pc);

        op = insn & 0x7Fu;
        rd = (insn >> 7) & 0x1Fu;
        rs1 = (insn >> 15) & 0x1Fu;
        rs2 = (insn >> 20) & 0x1Fu;
        s1 = (int32_t)x[rs1];
        s2 = (int32_t)x[rs2];

        switch (op) {
        case 0x37: /* LUI */
            x[rd] = insn & 0xFFFFF000u; break;
        case 0x17: /* AUIPC */
            x[rd] = (pc - 4) + (insn & 0xFFFFF000u); break;
        case 0x6F: { /* JAL */
            int32_t off = sext(((insn >> 31) << 20) | (((insn >> 12) & 0xFF) << 12) |
                               (((insn >> 20) & 1) << 11) | (((insn >> 21) & 0x3FF) << 1), 21);
            x[rd] = pc;
            pc = (pc - 4) + (uint32_t)off;
            cyc_total += 2; cyc_sample += 2;
            break;
        }
        case 0x67: { /* JALR */
            int32_t off = sext(insn >> 20, 12);
            uint32_t t = (x[rs1] + (uint32_t)off) & ~1u;
            x[rd] = pc;
            pc = t;
            cyc_total += 2; cyc_sample += 2;
            break;
        }
        case 0x63: { /* BRANCH */
            int32_t off = sext(((insn >> 31) << 12) | (((insn >> 7) & 1) << 11) |
                               (((insn >> 25) & 0x3F) << 5) | (((insn >> 8) & 0xF) << 1), 13);
            uint32_t f3 = (insn >> 12) & 7u;
            int taken = 0;
            switch (f3) {
            case 0: taken = (s1 == s2); break;
            case 1: taken = (s1 != s2); break;
            case 4: taken = (s1 <  s2); break;
            case 5: taken = (s1 >= s2); break;
            case 6: taken = (x[rs1] <  x[rs2]); break;
            case 7: taken = (x[rs1] >= x[rs2]); break;
            default: die("非法分支", pc - 4, insn);
            }
            if (taken) { pc = (pc - 4) + (uint32_t)off; cyc_total += 2; cyc_sample += 2; }
            break;
        }
        case 0x03: { /* LOAD */
            int32_t off = sext(insn >> 20, 12);
            uint32_t addr = x[rs1] + (uint32_t)off;
            uint32_t f3 = (insn >> 12) & 7u;
            uint32_t v = load32(addr & ~3u, insn);
            switch (f3) {
            case 0: x[rd] = (uint32_t)sext(v >> ((addr & 3) * 8), 8); break;
            case 1: x[rd] = (uint32_t)sext(v >> ((addr & 3) * 8) & 0xFFFFu, 16); break;
            case 2: if (addr & 3) die("非对齐 LW", addr, insn); x[rd] = v; break;
            case 4: x[rd] = (v >> ((addr & 3) * 8)) & 0xFFu; break;
            case 5: x[rd] = (v >> ((addr & 3) * 8)) & 0xFFFFu; break;
            default: die("非法 LOAD", addr, insn);
            }
            if (rd) x[0] = 0;
            break;
        }
        case 0x23: { /* STORE */
            int32_t off = sext(((insn >> 25) << 5) | ((insn >> 7) & 0x1Fu), 12);
            uint32_t addr = x[rs1] + (uint32_t)off;
            uint32_t f3 = (insn >> 12) & 7u;
            if (f3 == 2) {
                if (addr & 3) die("非对齐 SW", addr, insn);
                store32(addr, x[rs2], insn);
            } else {
                uint8_t *p = ptr_for(addr, 1, insn);
                uint32_t sh = (addr & 3) * 8;
                uint32_t old;
                if (!p) { if (addr == AUDIO_SAMPLE || addr == AUDIO_READY) { store32(addr, x[rs2], insn); break; } die("非法 store", addr, insn); }
                old = load32(addr & ~3u, insn);
                if (f3 == 0)      old = (old & ~(0xFFu << sh))   | ((x[rs2] & 0xFFu) << sh);
                else if (f3 == 1) old = (old & ~(0xFFFFu << sh)) | ((x[rs2] & 0xFFFFu) << sh);
                else die("非法 STORE", addr, insn);
                store32(addr & ~3u, old, insn);
            }
            break;
        }
        case 0x13: { /* OP-IMM */
            int32_t imm12 = sext(insn >> 20, 12);
            uint32_t f3 = (insn >> 12) & 7u;
            uint32_t sh;
            switch (f3) {
            case 0: x[rd] = x[rs1] + (uint32_t)imm12; break;
            case 2: x[rd] = (s1 < imm12) ? 1u : 0u; break;
            case 3: x[rd] = (x[rs1] < (uint32_t)imm12) ? 1u : 0u; break;
            case 4: x[rd] = x[rs1] ^ (uint32_t)imm12; break;
            case 6: x[rd] = x[rs1] | (uint32_t)imm12; break;
            case 7: x[rd] = x[rs1] & (uint32_t)imm12; break;
            case 1: sh = (insn >> 20) & 0x1Fu; x[rd] = x[rs1] << sh; break;
            case 5:
                sh = (insn >> 20) & 0x1Fu;
                if (insn & 0x400u) x[rd] = (uint32_t)(s1 >> sh);
                else               x[rd] = x[rs1] >> sh;
                break;
            }
            break;
        }
        case 0x33: { /* OP */
            uint32_t f3 = (insn >> 12) & 7u;
            uint32_t f7 = (insn >> 25) & 0x7Fu;
            if (f7 == 1u) {   /* M 扩展 */
                switch (f3) {
                case 0: x[rd] = x[rs1] * x[rs2]; break;
                case 1: { int64_t p = (int64_t)s1 * (int64_t)s2; x[rd] = (uint32_t)((uint64_t)p >> 32); break; }
                case 2: { int64_t p = (int64_t)s1 * (int64_t)(uint64_t)x[rs2]; x[rd] = (uint32_t)((uint64_t)p >> 32); break; }
                case 3: { uint64_t p = (uint64_t)x[rs1] * (uint64_t)x[rs2]; x[rd] = (uint32_t)(p >> 32); break; }
                case 4:
                    cyc_total += 32; cyc_sample += 32;
                    if (s2 == 0) x[rd] = 0xFFFFFFFFu;
                    else if (s1 == (int32_t)0x80000000 && s2 == -1) x[rd] = (uint32_t)s1;
                    else x[rd] = (uint32_t)(s1 / s2);
                    break;
                case 5:
                    cyc_total += 32; cyc_sample += 32;
                    x[rd] = (x[rs2] == 0) ? 0xFFFFFFFFu : (x[rs1] / x[rs2]);
                    break;
                case 6:
                    cyc_total += 32; cyc_sample += 32;
                    if (s2 == 0) x[rd] = (uint32_t)s1;
                    else if (s1 == (int32_t)0x80000000 && s2 == -1) x[rd] = 0;
                    else x[rd] = (uint32_t)(s1 % s2);
                    break;
                default:
                    cyc_total += 32; cyc_sample += 32;
                    x[rd] = (x[rs2] == 0) ? x[rs1] : (x[rs1] % x[rs2]);
                    break;
                }
            } else {
                switch (f3) {
                case 0: x[rd] = (f7 & 0x20u) ? x[rs1] - x[rs2] : x[rs1] + x[rs2]; break;
                case 1: x[rd] = x[rs1] << (x[rs2] & 0x1Fu); break;
                case 2: x[rd] = (s1 < s2) ? 1u : 0u; break;
                case 3: x[rd] = (x[rs1] < x[rs2]) ? 1u : 0u; break;
                case 4: x[rd] = x[rs1] ^ x[rs2]; break;
                case 5: x[rd] = (f7 & 0x20u) ? (uint32_t)(s1 >> (x[rs2] & 0x1Fu)) : (x[rs1] >> (x[rs2] & 0x1Fu)); break;
                case 6: x[rd] = x[rs1] | x[rs2]; break;
                case 7: x[rd] = x[rs1] & x[rs2]; break;
                }
            }
            break;
        }
        case 0x0F: /* FENCE */
            break;
        case 0x73: /* ECALL / EBREAK：板端不应出现 */
            die("ecall/ebreak", pc - 4, insn);
            break;
        default:
            die("未知 opcode", pc - 4, insn);
        }
        x[0] = 0;
    }
    return 0;
}
