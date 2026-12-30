/* File: ./src/kernel/arch/x86_64/kernel.ld */
/* ==============================================================================
 * jOS x86_64 Kernel Linker Script
 * Target:      x86_64 (ELF64, Higher-Half -mcmodel=kernel)
 * Description: Maps virtual addresses (VMA) in the top -2 GiB higher-half
 *              range down to physical load addresses (LMA) starting at 2 MiB
 *              (0x00200000). Aligns .text, .rodata, and .data/.bss strictly to
 *              4 KiB page boundaries so vmm.c can apply RX / RO+NX / RW+NX.
 * ============================================================================== */

/* Entry symbol executed by the bootloader after jumping into the kernel. */
ENTRY(_start)

/* Output ELF binary format and target machine architecture. */
OUTPUT_FORMAT(elf64-x86-64)
OUTPUT_ARCH(i386:x86-64)

/* Constant VMA - LMA delta: 0xFFFFFFFF80200000 - 0xFFFFFFFF80000000 = 0x200000. */
KERNEL_VIRT_OFFSET = 0xFFFFFFFF80000000;

SECTIONS
{
    /* ==========================================================================
     * 0. KERNEL BASE ADDRESS
     * ==========================================================================
     * Higher-half virtual address (physical 2 MiB mark, safely above the legacy
     * 1 MiB x86 BIOS/VGA/real-mode region). */
    . = 0xFFFFFFFF80200000;
    _kernel_start = .;

    /* ==========================================================================
     * 1. EXECUTABLE CODE (.text : Read + Execute)
     * ==========================================================================
     * KEEP(*(.text.prologue)) pins _start() at the exact start of the image
     * (matching KernelPhysicalBase) and prevents garbage collection. */
    . = ALIGN(0x1000);
    _text_start = .;
    .text : AT(ADDR(.text) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        KEEP(*(.text.prologue))
        *(.text)
        *(.text.*)
    }
    . = ALIGN(0x1000);
    _text_end = .;

    /* ==========================================================================
     * 2. READ-ONLY DATA (.rodata : Read-Only + NX)
     * ==========================================================================
     * Separated onto its own 4 KiB page(s) so writes to constants or strings
     * trigger a Page Fault instead of silently corrupting kernel memory. */
    _rodata_start = .;
    .rodata : AT(ADDR(.rodata) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        *(.rodata)
        *(.rodata.*)
        *(.srodata)
        *(.srodata.*)
    }
    . = ALIGN(0x1000);
    _rodata_end = .;

    /* ==========================================================================
     * 3. WRITABLE DATA & BSS (.data + .bss : Read + Write + NX)
     * ==========================================================================
     * Initialized globals (plus GOT if emitted) followed by zero-initialized
     * static storage. Both share RW+NX permissions inside [_data_start, _data_end). */
    _data_start = .;
    .data : AT(ADDR(.data) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        *(.data)
        *(.data.*)
        *(.sdata)
        *(.sdata.*)
        *(.got)
        *(.got.*)
    }

    . = ALIGN(0x1000);
    .bss : AT(ADDR(.bss) - KERNEL_VIRT_OFFSET) ALIGN(0x1000)
    {
        __bss_start = .;
        *(COMMON)
        *(.bss)
        *(.bss.*)
        *(.sbss)
        *(.sbss.*)
        . = ALIGN(8);
        __bss_end = .;
    }

    /* Final 4 KiB page boundary covering the end of writable data and the kernel. */
    . = ALIGN(0x1000);
    _data_end = .;
    _kernel_end = .;

    /* ==========================================================================
     * 4. DISCARDED METADATA
     * ==========================================================================
     * Strip C++ unwind tables, build-ID notes, and compiler comment strings
     * that serve no purpose in a freestanding kernel image. */
    /DISCARD/ :
    {
        *(.eh_frame)
        *(.note.gnu.build-id)
        *(.comment)
    }
}