// File: ./src/kernel/mm/kheap.c
// ==============================================================================
// jOS Kernel Heap Allocator Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Implements an address-ordered doubly-linked first-fit allocator
//              with bidirectional coalescing, dual-magic corruption/double-free
//              detection, in-place krealloc() shrink/expand, on-demand PMM/VMM
//              page growth (with partial-failure rollback), and tail shrinking.
// Note:        Single-core safe via arch_irq_save()/arch_irq_restore() around
//              all allocator metadata accesses. Add an SMP spinlock when
//              multi-core support lands.
// ==============================================================================

#include <mm/kheap.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <arch/cpu.h>
#include <lib/kprintf.h>
#include <lib/panic.h>


// ==============================================================================
// 0. CONSTANTS, BLOCK HEADER, AND INTERNAL STATE
// ==============================================================================

#define UINT64_MAX_VAL     0xFFFFFFFFFFFFFFFFULL

// Distinct 64-bit magics distinguish allocated vs. free headers and detect
// header overwrites from adjacent out-of-bounds writes.
#define KHEAP_MAGIC_FREE   0x465245454B485053ULL // "FREEKHPS"
#define KHEAP_MAGIC_USED   0x555345444B485053ULL // "USEDKHPS"

// Smallest payload kept when splitting a block (avoids unusable tiny fragments).
#define KHEAP_MIN_SPLIT    KHEAP_ALIGN

// Intrusive header placed immediately before every payload pointer.
// Total size is strictly 48 bytes (3 * 16), preserving 16-byte alignment for
// every payload returned at ((UINT8*)block + sizeof(KHeapBlock)).
typedef struct KHeapBlock {
    UINT64             magic;     // KHEAP_MAGIC_USED or KHEAP_MAGIC_FREE
    UINT64             size;      // Usable payload capacity (multiple of 16)
    struct KHeapBlock* prev;      // Previous block in virtual address order
    struct KHeapBlock* next;      // Next block in virtual address order
    UINT32             is_free;   // 1 = free, 0 = allocated
    UINT32             reserved;  // Explicit padding for 8-byte alignment
    UINT64             requested; // Exact byte count requested by caller
} KHeapBlock;

#define KHEAP_HEADER_SIZE  ((UINT64)sizeof(KHeapBlock))

// Standard-independent compile-time check ensuring header preserves alignment.
typedef char kheap_hdr_align_check[(sizeof(KHeapBlock) % KHEAP_ALIGN == 0) ? 1 : -1];

// Virtual bounds of the heap window: [g_heap_start, g_heap_end) is mapped;
// [g_heap_end, g_heap_limit) is reserved address space available for growth.
static UINT64      g_heap_start  = 0;
static UINT64      g_heap_end    = 0;
static UINT64      g_heap_limit  = 0;

// Endpoints of the address-ordered block list.
static KHeapBlock* g_head        = 0;
static KHeapBlock* g_tail        = 0;

// Payload/block accounting counters. Invariant:
//   g_used_bytes + g_free_bytes + (g_used_blocks + g_free_blocks) * 48
//       == g_heap_end - g_heap_start
static UINT64      g_used_bytes  = 0;
static UINT64      g_free_bytes  = 0;
static UINT64      g_used_blocks = 0;
static UINT64      g_free_blocks = 0;

// Initialization guard.
static int         g_initialized = 0;


// ==============================================================================
// 1. ALIGNMENT AND FREESTANDING MEMORY HELPERS
// ==============================================================================

// Rounds 'v' up to the nearest multiple of power-of-two 'a'.
static inline UINT64 align_up(UINT64 v, UINT64 a) {
    return (v + (a - 1ULL)) & ~(a - 1ULL);
}

// Local byte fill/copy helpers (avoids depending on a full libc/string.h).
static void bytes_zero(UINT8* dst, UINT64 n) {
    for (UINT64 i = 0; i < n; i++) {
        dst[i] = 0;
    }
}

static void bytes_copy(UINT8* dst, const UINT8* src, UINT64 n) {
    for (UINT64 i = 0; i < n; i++) {
        dst[i] = src[i];
    }
}


// ==============================================================================
// 2. HEADER VALIDATION, MAPPING, GROWTH, AND SHRINKING
// ==============================================================================

// Confirms that a block header carries a valid magic/state pair (used when
// checking neighboring blocks for heap corruption).
static int is_valid_header_magic(const KHeapBlock* blk) {
    if (blk->magic == KHEAP_MAGIC_USED && blk->is_free == 0U) return 1;
    if (blk->magic == KHEAP_MAGIC_FREE && blk->is_free == 1U) return 1;
    return 0;
}

// Maps [start_virt, start_virt + size) with freshly zeroed PMM pages (RW+NX).
// Rolls back every page mapped during this call if PMM or VMM fails partway.
static int map_heap_pages(UINT64 start_virt, UINT64 size) {
    for (UINT64 off = 0; off < size; off += PAGE_SIZE) {
        UINT64 phys = pmm_alloc_page_zero();
        if (phys == 0) {
            for (UINT64 r = 0; r < off; r += PAGE_SIZE) {
                UINT64 mapped_phys = vmm_unmap_page(start_virt + r);
                if (mapped_phys != 0) pmm_free_page(mapped_phys);
            }
            return 0;
        }
        if (!vmm_map_page(start_virt + off, phys, VMM_FLAG_WRITE)) {
            pmm_free_page(phys);
            for (UINT64 r = 0; r < off; r += PAGE_SIZE) {
                UINT64 mapped_phys = vmm_unmap_page(start_virt + r);
                if (mapped_phys != 0) pmm_free_page(mapped_phys);
            }
            return 0;
        }
    }
    return 1;
}

// Grows the mapped heap region by at least 'needed_bytes' (rounded up to full
// 4 KiB pages). Prefers KHEAP_GROW_MIN chunks and falls back to exact minimum
// pages if physical RAM is nearly exhausted.
static int expand_heap(UINT64 needed_bytes) {
    if (needed_bytes == 0) return 0;
    if (g_heap_end >= g_heap_limit) return 0;

    UINT64 avail = g_heap_limit - g_heap_end;
    if (needed_bytes > avail) return 0;

    UINT64 min_bytes = align_up(needed_bytes, PAGE_SIZE);
    if (min_bytes > avail) return 0;

    UINT64 grow = (min_bytes < KHEAP_GROW_MIN) ? KHEAP_GROW_MIN : min_bytes;
    if (grow > avail) grow = avail;

    if (!map_heap_pages(g_heap_end, grow)) {
        if (grow > min_bytes && map_heap_pages(g_heap_end, min_bytes)) {
            grow = min_bytes;
        } else {
            return 0;
        }
    }

    UINT64 old_end = g_heap_end;
    g_heap_end += grow;

    // If the tail block is already free, extend it directly in place.
    if (g_tail && g_tail->is_free) {
        g_tail->size += grow;
        g_free_bytes += grow;
    } else {
        KHeapBlock* blk = (KHeapBlock*)(unsigned long)old_end;
        blk->magic     = KHEAP_MAGIC_FREE;
        blk->size      = grow - KHEAP_HEADER_SIZE;
        blk->prev      = g_tail;
        blk->next      = 0;
        blk->is_free   = 1U;
        blk->reserved  = 0U;
        blk->requested = 0ULL;

        if (g_tail) {
            g_tail->next = blk;
        } else {
            g_head = blk;
        }
        g_tail = blk;

        g_free_bytes += blk->size;
        g_free_blocks++;
    }
    return 1;
}

// Reclaims excess full 4 KiB pages at the end of the heap when the tail block
// is free and exceeds KHEAP_SHRINK_THRESHOLD above the floor, keeping a
// KHEAP_GROW_MIN cushion so subsequent allocations do not thrash PMM/VMM.
static void maybe_shrink_tail(void) {
    if (!g_tail || !g_tail->is_free) return;

    UINT64 blk_addr     = (UINT64)(unsigned long)g_tail;
    UINT64 min_keep_end = align_up(blk_addr + KHEAP_HEADER_SIZE + KHEAP_MIN_SPLIT, PAGE_SIZE);
    UINT64 init_floor   = g_heap_start + KHEAP_INITIAL_SIZE;
    if (min_keep_end < init_floor) min_keep_end = init_floor;
    if (g_heap_end <= min_keep_end) return;

    UINT64 reclaimable = g_heap_end - min_keep_end;
    if (reclaimable < KHEAP_SHRINK_THRESHOLD) return;

    UINT64 target_end = min_keep_end + KHEAP_GROW_MIN;
    if (target_end >= g_heap_end) return;

    for (UINT64 v = target_end; v < g_heap_end; v += PAGE_SIZE) {
        UINT64 phys = vmm_unmap_page(v);
        if (phys != 0) pmm_free_page(phys);
    }

    UINT64 shrunk = g_heap_end - target_end;
    g_heap_end   = target_end;
    g_tail->size -= shrunk;
    g_free_bytes -= shrunk;
}


// ==============================================================================
// 3. BLOCK COALESCING, SPLITTING, AND POINTER VERIFICATION
// ==============================================================================

// Absorbs free block blk->next into free block blk, recovering the absorbed
// header bytes back into blk's usable free payload.
static void merge_with_next(KHeapBlock* blk) {
    KHeapBlock* nxt = blk->next;
    if (!nxt) return;

    if (blk->magic != KHEAP_MAGIC_FREE || blk->is_free != 1U ||
        nxt->magic != KHEAP_MAGIC_FREE || nxt->is_free != 1U) {
        PANIC("KHEAP: attempted to coalesce corrupted/used blocks (%p, %p)", blk, nxt);
    }

    UINT64 expected_nxt = (UINT64)(unsigned long)blk + KHEAP_HEADER_SIZE + blk->size;
    if ((UINT64)(unsigned long)nxt != expected_nxt) {
        PANIC("KHEAP: broken adjacency during coalesce (expected %p, got %p)",
              (void*)(unsigned long)expected_nxt, nxt);
    }

    blk->size += KHEAP_HEADER_SIZE + nxt->size;
    blk->next  = nxt->next;
    if (nxt->next) {
        nxt->next->prev = blk;
    } else {
        g_tail = blk;
    }

    // Clear absorbed magic so accidental stale references trigger a panic.
    nxt->magic = 0ULL;

    g_free_bytes += KHEAP_HEADER_SIZE;
    g_free_blocks--;
}

// Splits trailing excess space off an ALLOCATED block into a new free block
// (merging with blk->next if free) and triggers tail shrink when applicable.
static void split_used_tail(KHeapBlock* blk, UINT64 aligned_new) {
    if (blk->size < aligned_new) return;

    UINT64 slack = blk->size - aligned_new;
    if (slack < (KHEAP_HEADER_SIZE + KHEAP_MIN_SPLIT)) return;

    KHeapBlock* rem = (KHeapBlock*)((UINT8*)blk + KHEAP_HEADER_SIZE + aligned_new);
    rem->magic     = KHEAP_MAGIC_FREE;
    rem->size      = slack - KHEAP_HEADER_SIZE;
    rem->prev      = blk;
    rem->next      = blk->next;
    rem->is_free   = 1U;
    rem->reserved  = 0U;
    rem->requested = 0ULL;

    if (rem->next) {
        rem->next->prev = rem;
    } else {
        g_tail = rem;
    }
    blk->next = rem;
    blk->size = aligned_new;

    g_used_bytes -= slack;
    g_free_bytes += rem->size;
    g_free_blocks++;

    if (rem->next && rem->next->is_free) {
        merge_with_next(rem);
    }
    maybe_shrink_tail();
}

// Validates a user-supplied heap pointer and returns its preceding KHeapBlock*.
// Halts via PANIC() on bad alignment, out-of-range addresses, double frees,
// or header/neighbor corruption.
static KHeapBlock* validate_block_ptr(void* ptr, const char* caller) {
    if (!g_initialized) {
        PANIC("KHEAP: %s called before kheap_init", caller);
    }

    UINT64 addr = (UINT64)(unsigned long)ptr;
    if ((addr & (KHEAP_ALIGN - 1ULL)) != 0 ||
        addr < (g_heap_start + KHEAP_HEADER_SIZE) ||
        addr >= g_heap_end) {
        PANIC("KHEAP: %s received invalid pointer %p", caller, ptr);
    }

    KHeapBlock* blk = (KHeapBlock*)(unsigned long)(addr - KHEAP_HEADER_SIZE);
    if (blk->magic == KHEAP_MAGIC_FREE) {
        PANIC("KHEAP: double free detected in %s at %p", caller, ptr);
    }
    if (blk->magic != KHEAP_MAGIC_USED || blk->is_free != 0U) {
        PANIC("KHEAP: corrupted header in %s at %p (magic=0x%016llx)",
              caller, ptr, (unsigned long long)blk->magic);
    }
    if (blk->size < KHEAP_MIN_SPLIT ||
        (blk->size & (KHEAP_ALIGN - 1ULL)) != 0 ||
        blk->size > (g_heap_end - addr) ||
        blk->requested > blk->size) {
        PANIC("KHEAP: corrupted block size in %s at %p (size=%llu req=%llu)",
              caller, ptr,
              (unsigned long long)blk->size,
              (unsigned long long)blk->requested);
    }
    if (blk->prev && !is_valid_header_magic(blk->prev)) {
        PANIC("KHEAP: corrupted prev neighbor detected in %s at %p", caller, ptr);
    }
    if (blk->next && !is_valid_header_magic(blk->next)) {
        PANIC("KHEAP: corrupted next neighbor detected in %s at %p", caller, ptr);
    }
    return blk;
}

// First-fit scan across all blocks, verifying header integrity along the way.
static KHeapBlock* find_free_block(UINT64 aligned_size) {
    KHeapBlock* cur = g_head;
    while (cur) {
        if (!is_valid_header_magic(cur)) {
            PANIC("KHEAP: corruption detected during alloc scan at %p (magic=0x%016llx)",
                  cur, (unsigned long long)cur->magic);
        }
        if (cur->is_free && cur->size >= aligned_size) {
            return cur;
        }
        cur = cur->next;
    }
    return 0;
}


// ==============================================================================
// 4. INTERNAL LOCKED OPERATIONS (CALLER HOLDS IRQ-MASKED CRITICAL SECTION)
// ==============================================================================

static void* kmalloc_locked(UINT64 size) {
    if (!g_initialized) PANIC("KHEAP: kmalloc called before kheap_init");
    if (size == 0) return 0;
    if (size > (UINT64_MAX_VAL - (KHEAP_ALIGN - 1ULL))) return 0;

    UINT64 aligned = align_up(size, KHEAP_ALIGN);
    if (aligned > (KHEAP_MAX_SIZE - KHEAP_HEADER_SIZE)) return 0;

    KHeapBlock* blk = find_free_block(aligned);
    if (!blk) {
        UINT64 needed = (g_tail && g_tail->is_free)
                        ? (aligned - g_tail->size)
                        : (KHEAP_HEADER_SIZE + aligned);
        if (!expand_heap(needed)) return 0;

        blk = find_free_block(aligned);
        if (!blk) return 0;
    }

    UINT64 old_size = blk->size;
    g_free_bytes -= old_size;
    g_free_blocks--;

    // Carve off excess capacity into a trailing free block when large enough.
    if (old_size >= (aligned + KHEAP_HEADER_SIZE + KHEAP_MIN_SPLIT)) {
        KHeapBlock* rem = (KHeapBlock*)((UINT8*)blk + KHEAP_HEADER_SIZE + aligned);
        rem->magic     = KHEAP_MAGIC_FREE;
        rem->size      = old_size - aligned - KHEAP_HEADER_SIZE;
        rem->prev      = blk;
        rem->next      = blk->next;
        rem->is_free   = 1U;
        rem->reserved  = 0U;
        rem->requested = 0ULL;

        if (rem->next) {
            rem->next->prev = rem;
        } else {
            g_tail = rem;
        }
        blk->next = rem;
        blk->size = aligned;

        g_free_bytes += rem->size;
        g_free_blocks++;
    }

    blk->magic     = KHEAP_MAGIC_USED;
    blk->is_free   = 0U;
    blk->requested = size;
    g_used_bytes  += blk->size;
    g_used_blocks++;

    return (void*)((UINT8*)blk + KHEAP_HEADER_SIZE);
}

static void kfree_locked(void* ptr) {
    if (!ptr) return;

    KHeapBlock* blk = validate_block_ptr(ptr, "kfree");

    blk->magic     = KHEAP_MAGIC_FREE;
    blk->is_free   = 1U;
    blk->requested = 0ULL;

    g_used_bytes -= blk->size;
    g_used_blocks--;
    g_free_bytes += blk->size;
    g_free_blocks++;

    // Coalesce forward first, then backward (order keeps blk valid until step 2).
    if (blk->next && blk->next->is_free) {
        merge_with_next(blk);
    }
    if (blk->prev && blk->prev->is_free) {
        KHeapBlock* prev = blk->prev;
        merge_with_next(prev);
    }

    maybe_shrink_tail();
}

static void* krealloc_locked(void* ptr, UINT64 new_size) {
    KHeapBlock* blk = validate_block_ptr(ptr, "krealloc");
    if (new_size > (UINT64_MAX_VAL - (KHEAP_ALIGN - 1ULL))) return 0;

    UINT64 aligned_new = align_up(new_size, KHEAP_ALIGN);
    if (aligned_new > (KHEAP_MAX_SIZE - KHEAP_HEADER_SIZE)) return 0;

    // Case 1: Fits inside the current block (shrink in place if slack suffices).
    if (aligned_new <= blk->size) {
        split_used_tail(blk, aligned_new);
        blk->requested = new_size;
        return ptr;
    }

    // Case 2: Adjacent next block is free and combined space satisfies new_size.
    KHeapBlock* nxt = blk->next;
    if (nxt && nxt->is_free) {
        if (nxt->magic != KHEAP_MAGIC_FREE) {
            PANIC("KHEAP: corrupted next free block in krealloc at %p", nxt);
        }
        UINT64 expected_nxt = (UINT64)(unsigned long)blk + KHEAP_HEADER_SIZE + blk->size;
        if ((UINT64)(unsigned long)nxt != expected_nxt) {
            PANIC("KHEAP: broken adjacency in krealloc (expected %p, got %p)",
                  (void*)(unsigned long)expected_nxt, nxt);
        }
        if ((blk->size + KHEAP_HEADER_SIZE + nxt->size) >= aligned_new) {
            blk->size += KHEAP_HEADER_SIZE + nxt->size;
            blk->next  = nxt->next;
            if (nxt->next) {
                nxt->next->prev = blk;
            } else {
                g_tail = blk;
            }
            nxt->magic = 0ULL;

            g_free_bytes -= nxt->size;
            g_free_blocks--;
            g_used_bytes += KHEAP_HEADER_SIZE + nxt->size;

            split_used_tail(blk, aligned_new);
            blk->requested = new_size;
            return ptr;
        }
    }

    // Case 3: Relocate to a freshly allocated block (preserve original on OOM).
    void* new_ptr = kmalloc_locked(new_size);
    if (!new_ptr) return 0;

    UINT64 copy_len = (blk->requested < new_size) ? blk->requested : new_size;
    bytes_copy((UINT8*)new_ptr, (const UINT8*)ptr, copy_len);
    kfree_locked(ptr);
    return new_ptr;
}

static int kheap_validate_locked(void) {
    if (!g_initialized) return 0;

    UINT64      addr     = g_heap_start;
    KHeapBlock* prev     = 0;
    KHeapBlock* cur      = g_head;
    UINT64      used_b   = 0;
    UINT64      free_b   = 0;
    UINT64      used_cnt = 0;
    UINT64      free_cnt = 0;

    while (cur) {
        if ((UINT64)(unsigned long)cur != addr) return 0;
        if (cur->prev != prev) return 0;
        if (cur->size < KHEAP_MIN_SPLIT) return 0;
        if ((cur->size & (KHEAP_ALIGN - 1ULL)) != 0) return 0;
        if ((addr + KHEAP_HEADER_SIZE + cur->size) > g_heap_end) return 0;

        if (cur->is_free) {
            if (cur->magic != KHEAP_MAGIC_FREE) return 0;
            if (prev && prev->is_free) return 0; // Uncoalesced neighbors
            free_b += cur->size;
            free_cnt++;
        } else {
            if (cur->magic != KHEAP_MAGIC_USED) return 0;
            if (cur->requested > cur->size) return 0;
            used_b += cur->size;
            used_cnt++;
        }

        addr += KHEAP_HEADER_SIZE + cur->size;
        prev  = cur;
        cur   = cur->next;
    }

    if (prev != g_tail) return 0;
    if (addr != g_heap_end) return 0;
    if (used_b != g_used_bytes || free_b != g_free_bytes) return 0;
    if (used_cnt != g_used_blocks || free_cnt != g_free_blocks) return 0;
    return 1;
}


// ==============================================================================
// 5. PUBLIC ALLOCATOR API
// ==============================================================================

// Maps the initial 64 KiB heap window at VMM_KHEAP_BASE.
void kheap_init(void) {
    UINT64 flags = arch_irq_save();
    if (g_initialized) {
        arch_irq_restore(flags);
        return;
    }

    g_heap_start  = VMM_KHEAP_BASE;
    g_heap_end    = VMM_KHEAP_BASE;
    g_heap_limit  = VMM_KHEAP_BASE + KHEAP_MAX_SIZE;
    g_head        = 0;
    g_tail        = 0;
    g_used_bytes  = 0;
    g_free_bytes  = 0;
    g_used_blocks = 0;
    g_free_blocks = 0;

    if (!expand_heap(KHEAP_INITIAL_SIZE)) {
        PANIC("KHEAP: failed to map initial %llu KiB heap at 0x%016llx",
              (unsigned long long)(KHEAP_INITIAL_SIZE / 1024ULL),
              (unsigned long long)VMM_KHEAP_BASE);
    }
    g_initialized = 1;
    arch_irq_restore(flags);
}

// Allocates a 16-byte aligned block using first-fit, growing the heap if needed.
void* kmalloc(UINT64 size) {
    UINT64 flags = arch_irq_save();
    void* ptr = kmalloc_locked(size);
    arch_irq_restore(flags);
    return ptr;
}

// Allocates 'size' bytes and zeroes the returned memory outside the heap lock
// (safe because the block is already marked USED and exclusively owned).
void* kzalloc(UINT64 size) {
    void* ptr = kmalloc(size);
    if (!ptr) return 0;
    bytes_zero((UINT8*)ptr, size);
    return ptr;
}

// Overflow-safe zeroed array allocation.
void* kcalloc(UINT64 count, UINT64 elem_size) {
    if (count == 0 || elem_size == 0) return 0;
    if (count > (UINT64_MAX_VAL / elem_size)) return 0;
    return kzalloc(count * elem_size);
}

// Resizes an allocation, preferring in-place shrinking or merging with a free
// successor before falling back to allocate + copy + free.
void* krealloc(void* ptr, UINT64 new_size) {
    if (!ptr) return kmalloc(new_size);
    if (new_size == 0) {
        kfree(ptr);
        return 0;
    }

    UINT64 flags = arch_irq_save();
    void* res = krealloc_locked(ptr, new_size);
    arch_irq_restore(flags);
    return res;
}

// Marks an allocation free, coalesces with free neighbors on both sides, and
// returns large excess tail regions back to the PMM.
void kfree(void* ptr) {
    if (!ptr) return;

    UINT64 flags = arch_irq_save();
    kfree_locked(ptr);
    arch_irq_restore(flags);
}


// ==============================================================================
// 6. DIAGNOSTICS AND INTEGRITY VALIDATOR
// ==============================================================================

// Verifies every structural and accounting invariant of the heap list.
int kheap_validate(void) {
    UINT64 flags = arch_irq_save();
    int ok = kheap_validate_locked();
    arch_irq_restore(flags);
    return ok;
}

UINT64 kheap_get_mapped_bytes(void) {
    UINT64 flags = arch_irq_save();
    UINT64 val = g_heap_end - g_heap_start;
    arch_irq_restore(flags);
    return val;
}

UINT64 kheap_get_used_bytes(void) {
    UINT64 flags = arch_irq_save();
    UINT64 val = g_used_bytes;
    arch_irq_restore(flags);
    return val;
}

UINT64 kheap_get_free_bytes(void) {
    UINT64 flags = arch_irq_save();
    UINT64 val = g_free_bytes;
    arch_irq_restore(flags);
    return val;
}

void kheap_dump_stats(void) {
    UINT64 flags    = arch_irq_save();
    UINT64 start    = g_heap_start;
    UINT64 end      = g_heap_end;
    UINT64 used_b   = g_used_bytes;
    UINT64 used_cnt = g_used_blocks;
    UINT64 free_b   = g_free_bytes;
    UINT64 free_cnt = g_free_blocks;
    arch_irq_restore(flags);

    UINT64 mapped   = end - start;
    UINT64 overhead = (used_cnt + free_cnt) * KHEAP_HEADER_SIZE;

    kprintf("[KHEAP] Range   : 0x%016llx - 0x%016llx (%llu KiB mapped)\n",
            (unsigned long long)start,
            (unsigned long long)end,
            (unsigned long long)(mapped / 1024ULL));
    kprintf("[KHEAP] Used    : %llu B (%llu blocks)\n",
            (unsigned long long)used_b,
            (unsigned long long)used_cnt);
    kprintf("[KHEAP] Free    : %llu B (%llu blocks) | headers=%llu B\n",
            (unsigned long long)free_b,
            (unsigned long long)free_cnt,
            (unsigned long long)overhead);
}