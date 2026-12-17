/* =============================================================================
 * src/hal/hal_host.c —— synth x86 独立渲染适配：样本入数组、结束落盘 txt
 * 仅在 ASY_HOST 构建中编译。写文件前不需要音频 MMIO。
 * ========================================================================== */
#if defined(ASY_HOST)
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>

#if defined(_WIN32)
#  include <direct.h>
#  define ASY_MAKE_DIR(p)  _mkdir(p)
#else
#  include <sys/stat.h>
#  define ASY_MAKE_DIR(p)  mkdir(p, 0777)
#endif

static u8  g_host_buf[MAX_SAMPLES];
static u32 g_host_n;

void asy_hal_init(void)
{
    g_host_n = 0u;
    ASY_MAKE_DIR("build");
}

void asy_hal_publish(u8 sample)
{
    if (g_host_n < MAX_SAMPLES)
        g_host_buf[g_host_n++] = sample;
}

const u8 *asy_hal_host_buffer(u32 *n_out)
{
    if (n_out)
        *n_out = g_host_n;
    return g_host_buf;
}

void asy_hal_finish(void)
{
    FILE *f = fopen("build/out.txt", "w");
    u32 i;

    if (!f) {
        fprintf(stderr, "无法创建 build/out.txt\n");
        return;
    }
    for (i = 0u; i < g_host_n; i++)
        fprintf(f, "%u\n", (unsigned)g_host_buf[i]);
    fclose(f);
    fprintf(stderr, "写入 build/out.txt：%u 样本\n", (unsigned)g_host_n);
}
#endif /* ASY_HOST */
