/* =============================================================================
 * src/board_libc.c —— 板端最小内存原语（-ffreestanding -nostdlib 下自备）
 *
 * 为什么需要：结构体整体赋值 / 数组清零会让 GCC 生成 memcpy / memset 调用，
 * 而 -nostdlib 不链 libc，链接期会报 undefined reference。
 * 只有这四个函数是实际会用到的（其余 libc 名字一律不提供，保持符号表干净）。
 * 实现是逐字节的——板端 RAM 是一次访问 4 B 的 BRAM，逐字节也够用，
 * 而且这些调用只出现在 note-start / init 路径，不在每样本的免费路径上。
 * ========================================================================== */
#include <stddef.h>

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    while (n--)
        *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;

    if (d < s) {
        while (n--)
            *d++ = *s++;
    } else {
        while (n--)
            d[n] = s[n];
    }
    return dst;
}

void *memset(void *dst, int c, size_t n)
{
    unsigned char *d = (unsigned char *)dst;

    while (n--)
        *d++ = (unsigned char)c;
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a;
    const unsigned char *q = (const unsigned char *)b;

    while (n--) {
        if (*p != *q)
            return (int)*p - (int)*q;
        p++;
        q++;
    }
    return 0;
}
