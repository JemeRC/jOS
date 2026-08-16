/* File: ./src/boot/arm64/linker.ld */
/* ==============================================================================
 * jOS Linker Script (AArch64 Stage 2)
 * Target:      ARMv8-A (64-bit Execution State)
 * Description: Defines physical memory layout and section page-alignment for
 *              ARM64 bootloader executable binary at base 0x40000000.
 * ============================================================================== */

/* Specify the initial execution entry point symbol */
ENTRY(_start)

/* Set binary output target format to 64-bit Little-Endian AArch64 ELF */
OUTPUT_FORMAT(elf64-littleaarch64)

/* Define the target instruction architecture */
OUTPUT_ARCH(aarch64)

SECTIONS
{
    /* Set location counter to physical RAM base address 0x40000000 */
    . = 0x40000000;

    /* Executable Code Section aligned on a 4KB (0x1000) page boundary */
    .text : ALIGN(0x1000)
    {
        *(.text.prologue)        /* Place assembly prologue/entry code at the absolute start */
        *(.text*)                /* Append remaining executable code sections */
    }

    /* Read-Only Data Section (constants, string literals) */
    .rodata : ALIGN(0x1000)
    {
        *(.rodata*)              /* Place all read-only data sections */
    }

    /* Read-Write Initialized Global & Static Variables Section */
    .data : ALIGN(0x1000)
    {
        *(.data*)                /* Place all initialized data sections */
    }

    /* Uninitialized Data Section (BSS) */
    .bss : ALIGN(0x1000)
    {
        __bss_start = .;         /* Store physical RAM start address of BSS section */
        *(.bss*)                 /* Place uninitialized variables */
        *(COMMON)                /* Place uninitialized common symbols */
        __bss_end = .;           /* Store physical RAM end address of BSS section */
    }

    /* Store symbol marking the end address of the loaded bootloader binary image */
    _end = .;
}