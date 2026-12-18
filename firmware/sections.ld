ENTRY(_start)
MEMORY {
    ROM (rx) : ORIGIN = 0x00000000, LENGTH = 256K
    RAM (rw) : ORIGIN = 0x00100000, LENGTH = 128K
}
SECTIONS {
    .text : { KEEP(*(.text.start)) *(.text .text.*) . = ALIGN(4); } > ROM
    .rodata : { *(.rodata .rodata.* .srodata*) . = ALIGN(4); } > RAM
    .data : { *(.data .data.* .sdata*) . = ALIGN(4); } > RAM
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.* .sbss* COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > RAM
    __stack_top = ORIGIN(RAM) + LENGTH(RAM);
    ASSERT(__bss_end + 8192 <= __stack_top, "Insufficient stack space (8 KiB reserve)")
}
