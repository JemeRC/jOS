/* File: src/kernel/legacy/linker.ld */
ENTRY(kernel_main)

SECTIONS
{
    . = 0x100000;
    
    .text : ALIGN(4K) {
        *(.text.entry)
        *(.text*)
    }
    
    .rodata : ALIGN(4K) {
        *(.rodata*)
    }
    
    .data : ALIGN(4K) {
        *(.data*)
    }
    
    .bss : ALIGN(4K) {
        *(COMMON)
        *(.bss*)
    }
    
    /DISCARD/ : {
        *(.eh_frame)
        *(.comment)
        *(.note.gnu.*)
    }
}