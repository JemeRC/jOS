/* Stage 1 jumps here. Only the real-mode entry and EDD thunk need 16-bit offsets. */
ENTRY(stage2_start)
SECTIONS {
    . = 0x7E00;
    .entry : { KEEP(*(.entry)) }
    ASSERT(. <= 0x10000, "Real-mode code must fit in segment zero")
    .text : { *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    ASSERT(SIZEOF(.bss) == 0, "Raw stage 2 cannot rely on cleared BSS")
    ASSERT(. <= 0x60000, "Stage 2 overlaps the EDD transfer buffer")
    /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
