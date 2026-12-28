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
    __bootloader_start = .;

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
    .bss (NOLOAD) : ALIGN(0x1000)
    {
        __bss_start = .;         /* Store physical RAM start address of BSS section */
        *(.bss*)                 /* Place uninitialized variables */
        *(COMMON)                /* Place uninitialized common symbols */
        . = ALIGN(8);            /* Align end boundary for 64-bit BSS clearing loop */
        __bss_end = .;           /* Store physical RAM end address of BSS section */
    }

    /* Dedicated Bootloader Stack (64 KB, 16-byte aligned for AAPCS64 SP) */
    .stack (NOLOAD) : ALIGN(16)
    {
        _stack_bottom = .;       /* Lowest stack boundary address */
        . += 0x10000;            /* Reserve 64 KB stack space */
        . = ALIGN(16);           /* Guarantee 16-byte alignment for stack top */
        _stack_top = .;          /* Initial Stack Pointer (SP) value */
    }

    /* Page-aligned end marker of the bootloader image in physical RAM */
    . = ALIGN(0x1000);
    _end = .;

    /* Guard against overwriting the kernel physical load address (0x40080000) */
    ASSERT(_end <= 0x40080000, "ARM64 bootloader exceeds kernel load address (0x40080000)")
}