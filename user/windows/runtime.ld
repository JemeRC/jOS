ENTRY(_start)
PHDRS {
    code PT_LOAD FLAGS(5);
    constants PT_LOAD FLAGS(4);
    state PT_LOAD FLAGS(6);
}
SECTIONS {
    .text 0x02800000 : { KEEP(*(.text.entry)) *(.text .text.*) } :code
    ASSERT(SIZEOF(.text) <= 4096, "Windows runtime code exceeds one page")
    .exports 0x02801000 : { KEEP(*(.exports)) *(.rodata .rodata.*) } :constants
    .data 0x02802000 : { *(.data .data.*) *(.bss .bss.*) *(COMMON) } :state
    ASSERT(. <= 0x02810000, "Windows runtime exceeds its reserved range")
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.note.*) }
}
