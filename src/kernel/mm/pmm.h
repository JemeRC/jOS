// File: ./src/kernel/mm/pmm.h
// ==============================================================================
// jOS Physical Memory Manager (PMM) Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the page-frame allocator API that tracks free vs. used
//              4 KiB blocks of physical RAM via a bitmap. Higher layers (such
//              as the VMM and future kernel heap) ask the PMM for raw physical
//              frames before mapping them into virtual address space.
// ==============================================================================

#ifndef PMM_H
#define PMM_H

#include <bootinfo.h>


// ==============================================================================
// 0. PHYSICAL PAGE GEOMETRY
// ==============================================================================
// All three target architectures (x86_64, AArch64, RISC-V 64) use 4 KiB as
// their base hardware page size (2^12 = 4096 bytes).

// Size of a single physical page frame in bytes.
#define PAGE_SIZE  4096ULL

// Bit shift equivalent to multiplying/dividing by PAGE_SIZE (addr >> 12).
#define PAGE_SHIFT 12U


// ==============================================================================
// 1. INITIALIZATION
// ==============================================================================

// Parses the bootloader's MemoryMap, chooses a safe location for the frame
// bitmap, marks all reserved/kernel/firmware regions used, and enables the
// allocator. Halts via PANIC() if no usable memory or bitmap space exists.
void pmm_init(const BootInfo* boot_info);


// ==============================================================================
// 2. PAGE ALLOCATION AND FREEING
// ==============================================================================
// Every allocation function returns a 4 KiB-aligned PHYSICAL address, or 0 if
// out of memory. Physical page 0 is permanently reserved so 0 can safely act
// as an unambiguous failure sentinel.

// Allocates a single free 4 KiB physical page (contents are undefined).
UINT64 pmm_alloc_page(void);

// Allocates a single free 4 KiB physical page and zeroes it via HHDM before
// returning. Essential for new page tables where stale bits could crash the MMU.
UINT64 pmm_alloc_page_zero(void);

// Allocates 'count' physically contiguous 4 KiB pages (needed for DMA buffers
// or hardware structures that require adjacent RAM frames).
UINT64 pmm_alloc_pages(UINT64 count);

// Returns a single allocated physical page back to the free pool. Triggers a
// PANIC() on misaligned addresses, page 0, out-of-range frames, or double frees.
void   pmm_free_page(UINT64 phys_addr);

// Frees 'count' contiguous physical pages starting at phys_addr.
void   pmm_free_pages(UINT64 phys_addr, UINT64 count);


// ==============================================================================
// 3. MANUAL RESERVATION AND DIAGNOSTICS
// ==============================================================================

// Marks an arbitrary physical byte range (expanded outward to page boundaries)
// as used after initialization, e.g. for newly discovered firmware tables or MMIO.
void pmm_reserve_range(UINT64 phys_start, UINT64 size);

// Returns total tracked pages up to the highest usable physical address.
UINT64 pmm_get_total_pages(void);

// Returns the number of pages currently available for allocation.
UINT64 pmm_get_free_pages(void);

// Returns the number of pages currently marked used or reserved.
UINT64 pmm_get_used_pages(void);

// Returns the page-aligned top boundary of tracked usable physical memory.
UINT64 pmm_get_highest_phys(void);

// Prints bitmap location, highest tracked address, and page usage totals.
void   pmm_dump_stats(void);

#endif