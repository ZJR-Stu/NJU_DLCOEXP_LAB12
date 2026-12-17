/* =============================================================================
 * src/hal/hal_host.c —— x86 适配：阻塞被替换成"入数组"
 *
 * docs/design.md §3.2 要求的板端语义是"写前检查外部变量，为 0 则阻塞"；
 * host 侧的等价物就是把上一轮结果推进数组（测试用），因此 hal_publish 直接
 * 写入缓冲，hal_finish 落盘为 txt（阶段 5 的 wav 工具读它）。
 * ========================================================================== */
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#  include <direct.h>
#  define MAKE_DIR(p)  _mkdir(p)
#else
#  include <sys/stat.h>
#  define MAKE_DIR(p)  mkdir(p, 0777)
#endif

static u8  g_buf[MAX_SAMPLES];
static u32 g_n;

void hal_init(void)
{
    g_n = 0;
    MAKE_DIR("build");
}

void hal_publish(u8 sample)
{
    if (g_n < MAX_SAMPLES)
        g_buf[g_n++] = sample;
}

const u8 *hal_host_buffer(u32 *n_out)
{
    if (n_out)
        *n_out = g_n;
    return g_buf;
}

void hal_finish(void)
{
    FILE *f = fopen("build/out.txt", "w");
    u32 i;
    if (!f) {
        fprintf(stderr, "无法创建 build/out.txt\n");
        return;
    }
    for (i = 0; i < g_n; i++)
        fprintf(f, "%u\n", (unsigned)g_buf[i]);
    fclose(f);
    fprintf(stderr, "写入 build/out.txt：%u 样本\n", (unsigned)g_n);
}
