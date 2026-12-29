// File: ./src/kernel/mm/vmm_arch.h
// ==============================================================================
// jOS Architecture VMM Backend Interface Header
// Target:      Internal (shared between vmm.c and arch/*/vmm_*.c)
// Description: Defines the hardware-specific page-table operations implemented
//              separately for x86_64 (PML4), AArch64 (TTBR1), and RISC-V 64
//              (Sv39/Sv48). Keeps policy in vmm.c completely portable.
// ==============================================================================

#ifndef VMM_ARCH_H
#define VMM_ARCH_H

#include <bootinfo.h>


// ==============================================================================
// 0. HUGE PAGE CONSTANTS
// ==============================================================================
// All three supported MMUs natively support 2 MiB leaf entries, which map large
// HHDM RAM regions with far fewer page-table pages and lower TLB pressure.

#define VMM_PAGE_2MB (2ULL * 1024ULL * 1024ULL)


// ==============================================================================
// 1. BACKEND LIFECYCLE AND PLATFORM MMIO
// ==============================================================================

// Allocates a fresh zeroed root page table (and configures paging registers/modes
// as needed) without yet switching the CPU off the bootloader's tables.
void   vmm_arch_init(UINT64 hhdm_offset);

// Maps fixed architecture-specific MMIO regions required during early boot
// (for example, the PL011 UART on ARM64 or NS16550A UART on RISC-V).
void   vmm_arch_map_platform_mmio(void);


// ==============================================================================
// 2. PAGE-TABLE MANIPULATION PRIMITIVES
// ==============================================================================

// Maps a single 4 KiB virtual page to a 4 KiB physical frame using VMM_FLAG_*.
// Automatically splits an existing 2 MiB leaf entry if necessary. Returns 1 on success.
int    vmm_arch_map_4kb(UINT64 virt, UINT64 phys, UINT64 flags);

// Maps a 2 MiB-aligned block using a single huge-page leaf entry when supported
// (falling back to 4 KiB pages if intermediate tables already exist).
int    vmm_arch_map_2mb(UINT64 virt, UINT64 phys, UINT64 flags);

// Removes the 4 KiB mapping at 'virt', flushes its TLB entry, and returns the
// previously mapped physical address (or 0 if unmapped).
UINT64 vmm_arch_unmap_4kb(UINT64 virt);

// Walks the active page table in software to translate 'virt' to its physical
// address (returns 0 if unmapped or non-canonical).
UINT64 vmm_arch_virt_to_phys(UINT64 virt);

// ==============================================================================
// 2B. ISOLATED USER ADDRESS SPACE PRIMITIVES
// ==============================================================================

// Allocates a fresh user root page table sharing the kernel's upper-half
// mappings (x86_64 PML4[256..511], RISC-V root[256..511], or empty TTBR0 L0
// on AArch64). Returns the root physical address, or 0 on OOM.
UINT64 vmm_arch_user_create(void);

// Frees all user-half leaf frames, intermediate page tables, and the user root
// itself. Must NEVER be called on the currently active address space.
void   vmm_arch_user_destroy(UINT64 user_root);

// Maps one 4 KiB page inside a user address space (enforcing lower-half bounds
// and VMM_FLAG_USER). Also synchronizes I-cache when mapping VMM_FLAG_EXEC.
int    vmm_arch_user_map_4kb(UINT64 user_root, UINT64 virt, UINT64 phys, UINT64 flags);

// Clears one user leaf and invalidates its TLB entry. The caller owns
// the returned frame. Intermediate tables stay with the address space.
UINT64 vmm_arch_user_unmap_4kb(UINT64 user_root, UINT64 virt);

// Walks 'user_root' verifying the page is present AND user-accessible (and
// reports effective write permission in *out_writable). Returns 1 on success.
int    vmm_arch_user_translate(UINT64 user_root, UINT64 virt,
                               UINT64* out_phys, int* out_writable);

// Switches hardware user/process root (CR3 / TTBR0_EL1 / satp). Passing 0
// activates the kernel-only table (and sets EPD0=1 on AArch64).
void   vmm_arch_activate_user(UINT64 user_root);

// ==============================================================================
// 3. ACTIVATION AND DIAGNOSTICS
// ==============================================================================

// Loads the new root page table into hardware (CR3 / TTBR1 / satp) and flushes
// the TLB so the kernel begins executing under strict permissions immediately.
void   vmm_arch_switch(void);

// Returns the physical address of the root page table created by vmm_arch_init().
UINT64 vmm_arch_get_root_phys(void);

// Returns a human-readable paging mode label (e.g. "RISC-V 64 Sv39").
const char* vmm_arch_mode_name(void);

#endif
