/* File: ./src/kernel/linker_64.ld */
/* ============================================================================== */
/* jOS Kernel Linker Script                                                       */
/* Target:  x86_64 Architecture (ELF64)                                           */
/* Description: Defines the memory layout and entry point for the 64-bit kernel.  */
/* ============================================================================== */

/* ============================================================================== */
/* 1. ENTRY POINT & FORMAT                                                        */
/* ============================================================================== */

/* Specifies the main entry point of the kernel. The bootloader jumps here. */
ENTRY(_start)

/* Explicitly enforces a 64-bit ELF output, avoiding host compiler mismatches. */
OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)

/* ============================================================================== */
/* 2. MEMORY LAYOUT                                                               */
/* ============================================================================== */

SECTIONS
{
    /* Sets the starting physical memory address for the kernel (2 MB mark). */
    . = 0x200000;

    /* Executable code section. Aligned to a standard 4KB page boundary. */
    .text : ALIGN(0x1000)
    {
        *(.text.prologue)
        *(.text)
        *(.text.*)
    }

    /* Read-only data section. */
    .rodata : ALIGN(0x1000)
    {
        *(.rodata)
        *(.rodata.*)
    }

    /* Initialized read/write data section. */
    .data : ALIGN(0x1000)
    {
        *(.data)
        *(.data.*)
    }

    /* Uninitialized read/write data section. */
    /* The bootloader or kernel initialization must zero this memory before use. */
    .bss : ALIGN(0x1000)
    {
        *(COMMON)
        *(.bss)
        *(.bss.*)
    }

/* ============================================================================== */
/* 3. DISCARDED METADATA                                                          */
/* ============================================================================== */

    /* Removes compiler-generated metadata unnecessary for a bare-metal kernel. */
    /DISCARD/ :
    {
        *(.eh_frame)
        *(.note.gnu.build-id)
        *(.comment)
    }
}