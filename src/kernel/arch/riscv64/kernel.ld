/* File: ./src/kernel/arch/riscv64/kernel.ld */
/* ==============================================================================
 * jOS RISC-V 64 Kernel Linker Script
 * Target:      RISC-V 64 (ELF64 Little-Endian, Higher-Half Sv39/Sv48)
 * Description: Higher-half Sv48/Sv39 virtual layout (VMA 0xFFFFFFFF80200000 ->
 *              LMA 0x80200000, leaving room below at 0x80000000 for OpenSBI on
 *              QEMU 'virt'). Aligns .text, .rodata, and .data/.bss strictly to
 *              4 KiB page boundaries so vmm.c can apply RX / RO+NX / RW+NX.
 * ============================================================================== */

/* Entry symbol executed by the bootloader after jumping into the kernel. */
ENTRY(_start)

/* Output ELF binary format and target machine architecture. */
OUTPUT_FORMAT(elf64-littleriscv)
OUTPUT_ARCH(riscv)

/* Constant VMA - LMA delta: 0xFFFFFFFF80200000 - 0xFFFFFFFF00000000 = 0x80200000. */
KERNEL_VIRT_OFFSET = 0xFFFFFFFF00000000;

SECTIONS
{
    /* ==========================================================================
     * 0. KERNEL BASE ADDRESS
     * ==========================================================================
     * Higher-half virtual address (QEMU virt RAM base 0x80000000 + 2 MiB = 0x80200000). */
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
     * Includes .srodata (RISC-V small read-only data). Separated onto its own
     * 4 KiB page(s) so writes to constants trigger a Store Page Fault. */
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
     * Includes .sdata/.sbss (RISC-V GP-relative small data) and GOT entries if
     * emitted. All share RW+NX permissions inside [_data_start, _data_end). */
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