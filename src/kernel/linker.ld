/* File: ./src/kernel/linker.ld */
/* ============================================================================== */
/* jOS Kernel Linker Script                                                       */
/* Target: x86_64 Architecture (ELF64)                                            */
/* Description: Defines the memory layout and entry point for the kernel.         */
/* ============================================================================== */

/* Specify the main entry point of the kernel defined in kernel.c */
ENTRY(_start)

/* Explicitly set the output format to 64-bit ELF for x86_64 */
OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)

SECTIONS
{
    . = 0x200000;

    /* Executable code section */
    .text : ALIGN(0x1000)
    {
        *(.text)
        *(.text.*)
    }

    /* Read-only data section (e.g., constant strings) */
    .rodata : ALIGN(0x1000)
    {
        *(.rodata)
        *(.rodata.*)
    }

    /* Initialized read/write data section (e.g., global variables) */
    .data : ALIGN(0x1000)
    {
        *(.data)
        *(.data.*)
    }

    /* Uninitialized read/write data section (Block Started by Symbol) */
    .bss : ALIGN(0x1000)
    {
        *(COMMON)
        *(.bss)
        *(.bss.*)
    }

    /* 
     * Discard unnecessary sections that the compiler might generate 
     * but are not needed for a bare-metal kernel.
     */
    /DISCARD/ :
    {
        *(.eh_frame)
        *(.note.gnu.build-id)
        *(.comment)
    }
}