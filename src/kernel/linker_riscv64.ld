/* File: ./src/kernel/linker_riscv64.ld */
/* ============================================================================== */
/* jOS Kernel Linker Script                                                       */
/* Target:  RISC-V 64 Architecture (ELF64 Little-Endian)                          */
/* Description: Defines the higher-half Sv39 virtual layout and physical LMA      */
/*              mapping (VMA 0xFFFFFFFF80200000 -> LMA 0x80200000).               */
/* ============================================================================== */

/* ============================================================================== */
/* 1. ENTRY POINT & FORMAT                                                        */
/* ============================================================================== */

/* Specifies the main entry point of the kernel. The bootloader jumps here. */
ENTRY(_start)

/* Explicitly enforces a 64-bit Little-Endian ELF output, preventing execution errors. */
OUTPUT_FORMAT(elf64-littleriscv)
OUTPUT_ARCH(riscv)

/* ============================================================================== */
/* 2. MEMORY LAYOUT                                                               */
/* ============================================================================== */

KERNEL_VIRT_OFFSET = 0xFFFFFFFF00000000;

SECTIONS
{
    /* Sets the starting higher-half virtual address (QEMU virt RAM base + 2MB = 0x80200000). */
    . = 0xFFFFFFFF80200000;
    __kernel_start = .;

    /* Executable code section. Aligned to a standard 4KB page boundary. */
    . = ALIGN(0x1000);
    .text : AT(ADDR(.text) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        *(.text.prologue)
        *(.text)
        *(.text.*)
    }

    /* Read-only data section. */
    . = ALIGN(0x1000);
    .rodata : AT(ADDR(.rodata) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        *(.rodata)
        *(.rodata.*)
    }

    /* Initialized read/write data section. */
    . = ALIGN(0x1000);
    .data : AT(ADDR(.data) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        *(.data)
        *(.data.*)
    }

    /* Uninitialized read/write data section. */
    /* The bootloader or kernel initialization must zero this memory before use. */
    . = ALIGN(0x1000);
    .bss : AT(ADDR(.bss) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        __bss_start = .;
        *(COMMON)
        *(.bss)
        *(.bss.*)
        . = ALIGN(8);
        __bss_end = .;
    }

    /* Page-aligned end marker of the kernel image in virtual memory. */
    . = ALIGN(0x1000);
    _end = .;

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