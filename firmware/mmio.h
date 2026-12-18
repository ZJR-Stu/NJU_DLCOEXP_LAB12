#ifndef LAB12_MMIO_H
#define LAB12_MMIO_H
#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))
#define TEXT_CELLS ((volatile uint16_t *)0x00200000u)
#define TEXT_WORDS ((volatile uint32_t *)0x00200000u)
#define VGA_FIRST_ROW REG32(0x00208000u)
#define VGA_CURSOR    REG32(0x00208004u)
#define VGA_ENABLED   (1u << 15)
#define VGA_HIDE_CURSOR (1u << 14)
#define KEY_PAGE_UP   0x80u
#define KEY_PAGE_DOWN 0x81u
#define KEY_UP        0x82u
#define KEY_DOWN      0x83u
#define KEY_BACKSPACE 0x08u
#define KEY_ENTER     0x0du
#define KEY_ESC       0x1bu
#define KEY_CTRL_C    0x03u
#define KEY_READY     REG32(0x00300000u)
#define KEY_DATA      REG32(0x00300004u)
#define KEY_POP       REG32(0x00300008u)
#define TIMER_SECONDS REG32(0x00400000u)
#endif
