// File: ./src/kernel/mm/vmm.h
// ==============================================================================
// jOS Virtual Memory Manager (VMM) Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the kernel's higher-half virtual address layout, generic
//              page permission flags, and public virtual memory API used by the
//              kernel to map, unmap, and translate pages independently of CPU.
// ==============================================================================

#ifndef VMM_H
#define VMM_H

#include <bootinfo.h>


// ==============================================================================
// 0. HIGHER-HALF VIRTUAL MEMORY LAYOUT
// ==============================================================================
// Keeping these regions fixed and well separated inside the top -2 GiB range
// allows all three 64-bit targets (including RISC-V Sv39) to share one layout
// without overlapping HHDM or future low-half user processes.

// Base virtual region where the kernel ELF image resides (0xFFFFFFFF80000000+).
#define VMM_KERNEL_BASE   0xFFFFFFFF80000000ULL

// Unmapped 4 KiB guard page directly below the kernel stack. Because stacks grow
// downward, any stack overflow immediately triggers a clean Page Fault instead
// of silently corrupting adjacent memory.
#define VMM_KSTACK_GUARD  0xFFFFFFFF90000000ULL

// Lowest valid virtual page of the guarded kernel stack (just above the guard).
#define VMM_KSTACK_BASE   0xFFFFFFFF90001000ULL

// Number of 4 KiB pages allocated for the initial kernel stack (16 * 4 KiB = 64 KiB).
#define VMM_KSTACK_PAGES  16ULL

// Initial stack pointer loaded when switching to the new stack (one byte past top,
// since stacks grow downward from high addresses toward VMM_KSTACK_BASE).
#define VMM_KSTACK_TOP    (VMM_KSTACK_BASE + (VMM_KSTACK_PAGES * 4096ULL))

// Starting virtual address reserved for the upcoming kernel heap (kmalloc/kfree).
#define VMM_KHEAP_BASE    0xFFFFFFFFA0000000ULL


// ==============================================================================
// 1. PORTABLE PAGE PERMISSION FLAGS
// ==============================================================================
// Every mapped page is readable by kernel mode by default; omitting WRITE makes
// it read-only, and omitting EXEC sets No-Execute (NX/XN). Each architecture
// backend translates these bits into its native PTE attributes.

// Allow writes (Read+Write when set; Read-Only when clear).
#define VMM_FLAG_WRITE    (1ULL << 1)

// Allow instruction fetch/execution (RX/RWX when set; NX/XN when clear).
#define VMM_FLAG_EXEC     (1ULL << 2)

// Allow access from unprivileged user mode (ring 3 / EL0 / U-mode).
#define VMM_FLAG_USER     (1ULL << 3)

// Mark region as strongly ordered / uncached device MMIO (never normal RAM cache).
#define VMM_FLAG_DEVICE   (1ULL << 4)

// Hint for video framebuffer memory (e.g. write-combining / non-cacheable normal).
#define VMM_FLAG_FB       (1ULL << 5)


// ==============================================================================
// 2. PUBLIC VMM INTERFACE
// ==============================================================================

// Builds a fresh higher-half page table (HHDM + MMIO + FB + strict kernel ELF
// sections + guarded kernel stack) and activates it, dropping the bootloader's
// temporary identity mapping.
void vmm_init(const BootInfo* boot_info);

// Maps one 4 KiB page at page-aligned 'virt' to 'phys' with VMM_FLAG_* rights.
// Returns 1 on success, or 0 on alignment/allocation failure.
int    vmm_map_page(UINT64 virt, UINT64 phys, UINT64 flags);

// Unmaps the 4 KiB page at 'virt' and returns its old physical address (or 0).
UINT64 vmm_unmap_page(UINT64 virt);

// Translates virtual address 'virt' to its backing physical address (0 if unmapped).
UINT64 vmm_virt_to_phys(UINT64 virt);

// Returns VMM_KSTACK_TOP so _start() can pivot onto the guarded kernel stack.
UINT64 vmm_get_kernel_stack_top(void);

// Returns the physical address of the active root page table.
UINT64 vmm_get_root_table_phys(void);

// Prints paging mode, root table, section permissions, stack, and heap base.
void   vmm_dump_info(void);

#endif