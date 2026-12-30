/* File: ./src/kernel/arch/aarch64/kernel.ld */
/* ==============================================================================
 * jOS AArch64 Kernel Linker Script
 * Target:      AArch64 (ELF64 Little-Endian, Higher-Half TTBR1)
 * Description: Maps virtual addresses (VMA) in the top -2 GiB TTBR1 range down
 *              to physical load addresses (LMA) starting at 0x40080000 (QEMU
 *              'virt' RAM base 0x40000000 + 512 KiB offset). Aligns .text,
 *              .rodata, and .data/.bss strictly to 4 KiB pages for VMM rights.
 * ============================================================================== */

/* Entry symbol executed by the bootloader after jumping into the kernel. */
ENTRY(_start)

/* Output ELF binary format and target machine architecture. */
OUTPUT_FORMAT(elf64-littleaarch64)
OUTPUT_ARCH(aarch64)

/* Constant VMA - LMA delta: 0xFFFFFFFF80080000 - 0xFFFFFFFF40000000 = 0x40080000. */
KERNEL_VIRT_OFFSET = 0xFFFFFFFF40000000;

SECTIONS
{
    /* ==========================================================================
     * 0. KERNEL BASE ADDRESS
     * ==========================================================================
     * Higher-half virtual address (QEMU virt physical 0x40080000). */
    . = 0xFFFFFFFF80080000;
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
     * trigger a Data Abort instead of silently corrupting kernel memory. */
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
     * Strip unwind tables, build-ID notes, and compiler comment strings unused
     * in a freestanding kernel image. */
    /DISCARD/ :
    {
        *(.eh_frame)
        *(.note.gnu.build-id)
        *(.comment)
    }
}