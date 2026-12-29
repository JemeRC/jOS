// File: ./src/kernel/mm/kheap.h
// ==============================================================================
// jOS Kernel Heap Allocator Header
// Target:      Architecture-agnostic (Kernel)
// Description: Declares the dynamic kernel memory allocator API (kmalloc,
//              kzalloc, kcalloc, krealloc, kfree) backed by VMM_KHEAP_BASE and
//              on-demand 4 KiB pages from the PMM. Every returned payload
//              pointer is guaranteed to be 16-byte aligned.
// ==============================================================================

#ifndef KHEAP_H
#define KHEAP_H

#include <bootinfo.h>


// ==============================================================================
// 0. HEAP GEOMETRY AND TUNING CONSTANTS
// ==============================================================================

// Maximum virtual span reserved for the kernel heap (256 MiB starting at
// VMM_KHEAP_BASE = 0xFFFFFFFFA0000000 -> 0xFFFFFFFFB0000000, canonical across
// x86_64, AArch64 TTBR1, and RISC-V Sv39/Sv48).
#define KHEAP_MAX_SIZE          (256ULL * 1024ULL * 1024ULL)

// Initial heap size mapped during kheap_init() (16 * 4 KiB = 64 KiB).
#define KHEAP_INITIAL_SIZE      (64ULL * 1024ULL)

// Preferred minimum expansion step (and cushion kept when shrinking) to avoid
// calling PMM/VMM on every small allocation burst.
#define KHEAP_GROW_MIN          (64ULL * 1024ULL)

// Minimum reclaimable free tail space required before unmapping pages back to
// the PMM (hysteresis prevents allocate/free thrashing at page boundaries).
#define KHEAP_SHRINK_THRESHOLD  (256ULL * 1024ULL)

// Alignment guarantee for every returned payload address (required by 64-bit ABIs).
#define KHEAP_ALIGN             16ULL


// ==============================================================================
// 1. INITIALIZATION
// ==============================================================================

// Maps the initial KHEAP_INITIAL_SIZE region at VMM_KHEAP_BASE and creates the
// first free block. Must be called AFTER pmm_init() and vmm_init().
void kheap_init(void);


// ==============================================================================
// 2. ALLOCATION, REALLOCATION, AND FREEING
// ==============================================================================

// Allocates 'size' bytes (rounded up to KHEAP_ALIGN) and returns a 16-byte
// aligned pointer, or NULL (0) if size == 0 or out of memory.
void* kmalloc(UINT64 size);

// Allocates 'size' bytes and zeroes the payload before returning.
void* kzalloc(UINT64 size);

// Overflow-safe array allocation: allocates count * elem_size zeroed bytes.
// Returns NULL (0) if either operand is 0 or the product overflows UINT64.
void* kcalloc(UINT64 count, UINT64 elem_size);

// Resizes an existing heap allocation:
//   - ptr == NULL     -> behaves like kmalloc(new_size)
//   - new_size == 0   -> frees ptr and returns NULL
//   - shrink / merge  -> resizes in place when possible
//   - otherwise       -> allocates a new block, copies data, and frees ptr
// On OOM, leaves the original allocation intact and returns NULL.
void* krealloc(void* ptr, UINT64 new_size);

// Frees a previously allocated pointer (NULL is a safe no-op) and coalesces
// adjacent free blocks. Triggers PANIC() on invalid pointers, double frees,
// or corrupted headers.
void  kfree(void* ptr);


// ==============================================================================
// 3. DIAGNOSTICS AND INTEGRITY CHECKING
// ==============================================================================

// Walks the entire block list verifying magics, links, adjacency, alignment,
// coalescing invariant, and accounting counters. Returns 1 if healthy, 0 otherwise.
int    kheap_validate(void);

// Returns total bytes currently mapped into the virtual heap window.
UINT64 kheap_get_mapped_bytes(void);

// Returns total payload bytes currently allocated (excluding block headers).
UINT64 kheap_get_used_bytes(void);

// Returns total payload bytes currently available in free blocks.
UINT64 kheap_get_free_bytes(void);

// Logs heap bounds, mapped size, used/free payload totals, and header overhead.
void   kheap_dump_stats(void);

#endif