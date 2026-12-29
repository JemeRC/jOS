// File: ./jLibC/src/stdlib/alloc.c
// ==============================================================================
// jLibC Dynamic Memory Allocator Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Doubly-linked physical block allocator with block splitting,
//              bidirectional coalescing, overflow-checked calloc(), in-place
//              realloc() shrink/grow, and arbitrary power-of-two aligned_alloc().
//              Uses page-backed storage requested from the per-task program break.
// ==============================================================================

#include <stdlib.h>
#include <unistd.h>
#include <internal/syscalls.h>
#include <internal/errno_internal.h>

#include <errno.h>
#include <stdint.h>
#include <string.h>

// ==============================================================================
// 0. ARENA CONFIGURATION & BLOCK METADATA
// ==============================================================================

#define HEAP_PAGE 4096U
#define HEAP_ALIGN 16U

#define ALLOC_MAGIC_FREE    0x4A46524545303000ULL
#define ALLOC_MAGIC_DIRECT  0x4A414C4449524501ULL
#define ALLOC_MAGIC_ALIGNED 0x4A414C414C494701ULL

// Kept at exactly 32 bytes (multiple of HEAP_ALIGN). The magic field sits last
// so ((const uintptr_t*)user_ptr)[-1] distinguishes direct vs aligned allocations.
typedef struct BlockHeader {
    size_t              size;   // Usable bytes immediately following this header.
    struct BlockHeader* prev;   // Previous physical block in arena (NULL if first).
    struct BlockHeader* next;   // Next physical block in arena (NULL if last).
    uintptr_t           magic;  // ALLOC_MAGIC_FREE or ALLOC_MAGIC_DIRECT.
} BlockHeader;

_Static_assert((sizeof(BlockHeader) % HEAP_ALIGN) == 0U,
               "BlockHeader size must remain a multiple of HEAP_ALIGN");
_Static_assert(sizeof(uintptr_t) >= 4U, "Unexpected pointer width");

static BlockHeader* g_heap_head  = NULL;
static uintptr_t    g_arena_low  = 0U;
static uintptr_t    g_arena_high = 0U;


// ==============================================================================
// 1. INTERNAL ARENA & BLOCK HELPERS
// ==============================================================================

static size_t align_up_size(size_t n) {
    if (n > SIZE_MAX - (HEAP_ALIGN - 1U)) {
        return 0U;
    }
    return (n + (HEAP_ALIGN - 1U)) & ~(size_t)(HEAP_ALIGN - 1U);
}

// Only the allocator may release pages containing its block list.
int brk(void* addr) {
    if (!addr || (uintptr_t)addr < g_arena_high) {
        errno = ENOMEM;
        return -1;
    }
    long rc = sys_brk((uintptr_t)addr);
    return rc < 0 ? (int)__jlibc_fail(rc) : 0;
}

void* sbrk(intptr_t increment) {
    long rc = sys_brk(0);
    if (rc < 0) {
        __jlibc_fail(rc);
        return (void*)-1;
    }
    uintptr_t old = (uintptr_t)rc;
    uintptr_t next = old + (uintptr_t)increment;
    if ((increment > 0 && next < old) || (increment < 0 && next > old)) {
        errno = ENOMEM;
        return (void*)-1;
    }
    if (increment && brk((void*)next) < 0) return (void*)-1;
    return (void*)old;
}

// Extend a free tail, or create one immediately after the final live block.
static BlockHeader* grow_heap(BlockHeader* last, size_t need) {
    uintptr_t current = (uintptr_t)sbrk(0);
    if (current == UINTPTR_MAX || (last && current != g_arena_high)) return NULL;
    int reuse = last && last->magic == ALLOC_MAGIC_FREE;
    uintptr_t start = reuse ? (uintptr_t)last : align_up_size(current);
    if (!start || start > UINTPTR_MAX - sizeof(BlockHeader) - (HEAP_PAGE - 1U) ||
        need > UINTPTR_MAX - start - sizeof(BlockHeader) - (HEAP_PAGE - 1U)) return NULL;
    uintptr_t end = (start + sizeof(BlockHeader) + need + HEAP_PAGE - 1U)
                    & ~(uintptr_t)(HEAP_PAGE - 1U);
    if (end <= current || brk((void*)end) < 0) return NULL;
    BlockHeader* block = (BlockHeader*)start;
    if (!reuse) {
        block->prev = last;
        block->next = NULL;
        block->magic = ALLOC_MAGIC_FREE;
        if (last) last->next = block;
        else {
            g_heap_head = block;
            g_arena_low = start;
        }
    }
    g_arena_high = end;
    block->size = end - start - sizeof(BlockHeader);
    return block;
}

static BlockHeader* split_block(BlockHeader* blk, size_t need) {
    if (blk->size < need + sizeof(BlockHeader) + HEAP_ALIGN) {
        return NULL;
    }

    BlockHeader* tail = (BlockHeader*)((unsigned char*)(blk + 1) + need);
    tail->size  = blk->size - need - sizeof(BlockHeader);
    tail->prev  = blk;
    tail->next  = blk->next;
    tail->magic = ALLOC_MAGIC_FREE;

    if (blk->next != NULL) {
        blk->next->prev = tail;
    }
    blk->next = tail;
    blk->size = need;
    return tail;
}

static void coalesce_block(BlockHeader* blk) {
    // Merge with the next physical block if it is free.
    if (blk->next != NULL && blk->next->magic == ALLOC_MAGIC_FREE) {
        BlockHeader* nxt = blk->next;
        blk->size += sizeof(BlockHeader) + nxt->size;
        blk->next  = nxt->next;
        if (nxt->next != NULL) {
            nxt->next->prev = blk;
        }
    }

    // Merge with the previous physical block if it is free.
    if (blk->prev != NULL && blk->prev->magic == ALLOC_MAGIC_FREE) {
        BlockHeader* prv = blk->prev;
        prv->size += sizeof(BlockHeader) + blk->size;
        prv->next  = blk->next;
        if (blk->next != NULL) {
            blk->next->prev = prv;
        }
    }
}

static BlockHeader* header_from_direct_ptr(void* ptr) {
    uintptr_t addr = (uintptr_t)ptr;
    if ((addr & (HEAP_ALIGN - 1U)) != 0U) {
        return NULL;
    }
    if (addr < g_arena_low + sizeof(BlockHeader) || addr >= g_arena_high) {
        return NULL;
    }
    BlockHeader* hdr = ((BlockHeader*)ptr) - 1;
    if (hdr->magic != ALLOC_MAGIC_DIRECT) {
        return NULL;
    }
    return hdr;
}

static BlockHeader* resolve_block(void* ptr, int* out_is_aligned) {
    *out_is_aligned = 0;
    if (ptr == NULL || g_heap_head == NULL) {
        return NULL;
    }

    uintptr_t addr = (uintptr_t)ptr;
    if ((addr & (sizeof(uintptr_t) - 1U)) != 0U) {
        return NULL;
    }
    if (addr < g_arena_low + sizeof(BlockHeader) || addr >= g_arena_high) {
        return NULL;
    }

    uintptr_t tag = ((const uintptr_t*)ptr)[-1];
    if (tag == ALLOC_MAGIC_DIRECT) {
        return header_from_direct_ptr(ptr);
    }
    if (tag == ALLOC_MAGIC_ALIGNED) {
        if (addr < g_arena_low + sizeof(BlockHeader) + (2U * sizeof(uintptr_t))) {
            return NULL;
        }
        void* raw = (void*)(((const uintptr_t*)ptr)[-2]);
        BlockHeader* hdr = header_from_direct_ptr(raw);
        if (hdr != NULL) {
            *out_is_aligned = 1;
        }
        return hdr;
    }
    return NULL;
}


// ==============================================================================
// 2. PUBLIC ALLOCATION API
// ==============================================================================

void* malloc(size_t size) {
    if (size == 0U) {
        return NULL;
    }

    size_t need = align_up_size(size);
    if (need == 0U) {
        errno = ENOMEM;
        return NULL;
    }

    BlockHeader* last = NULL;
    BlockHeader* cur = g_heap_head;
    while (cur && (cur->magic != ALLOC_MAGIC_FREE || cur->size < need)) {
        last = cur;
        cur = cur->next;
    }
    if (!cur) cur = grow_heap(last, need);
    if (!cur) {
        errno = ENOMEM;
        return NULL;
    }
    (void)split_block(cur, need);
    cur->magic = ALLOC_MAGIC_DIRECT;
    return (void*)(cur + 1);
}

void* calloc(size_t nmemb, size_t size) {
    if (nmemb == 0U || size == 0U) {
        return NULL;
    }
    if (nmemb > SIZE_MAX / size) {
        errno = ENOMEM;
        return NULL;
    }

    size_t total = nmemb * size;
    void*  ptr   = malloc(total);
    if (ptr != NULL) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void* aligned_alloc(size_t alignment, size_t size) {
    if (alignment == 0U || (alignment & (alignment - 1U)) != 0U) {
        errno = EINVAL;
        return NULL;
    }
    if ((size % alignment) != 0U) {
        errno = EINVAL;
        return NULL;
    }
    if (size == 0U) {
        return NULL;
    }
    if (alignment <= HEAP_ALIGN) {
        return malloc(size);
    }

    size_t hdr_space = 2U * sizeof(uintptr_t);
    if (alignment > SIZE_MAX - hdr_space) {
        errno = ENOMEM;
        return NULL;
    }
    size_t extra = (alignment - 1U) + hdr_space;
    if (size > SIZE_MAX - extra) {
        errno = ENOMEM;
        return NULL;
    }

    void* raw = malloc(size + extra);
    if (raw == NULL) {
        return NULL;
    }

    uintptr_t base    = (uintptr_t)raw + hdr_space;
    uintptr_t aligned = (base + (alignment - 1U)) & ~(uintptr_t)(alignment - 1U);

    ((uintptr_t*)aligned)[-2] = (uintptr_t)raw;
    ((uintptr_t*)aligned)[-1] = ALLOC_MAGIC_ALIGNED;
    return (void*)aligned;
}

void free(void* ptr) {
    if (ptr == NULL) {
        return;
    }

    int          is_aligned = 0;
    BlockHeader* hdr        = resolve_block(ptr, &is_aligned);
    (void)is_aligned;
    if (hdr == NULL) {
        return;
    }

    hdr->magic = ALLOC_MAGIC_FREE;
    BlockHeader* tail = hdr->prev && hdr->prev->magic == ALLOC_MAGIC_FREE
                      ? hdr->prev : hdr;
    coalesce_block(hdr);
    // Keep a small reusable tail. Return whole, unused pages to the kernel.
    if (!tail->next && tail->size >= HEAP_PAGE && (uintptr_t)sbrk(0) == g_arena_high) {
        size_t release = (tail->size / HEAP_PAGE) * HEAP_PAGE;
        if (sys_brk(g_arena_high - release) >= 0) {
            g_arena_high -= release;
            tail->size -= release;
        }
    }
}

void* realloc(void* ptr, size_t size) {
    if (ptr == NULL) {
        return malloc(size);
    }
    if (size == 0U) {
        free(ptr);
        return NULL;
    }

    int          is_aligned = 0;
    BlockHeader* hdr        = resolve_block(ptr, &is_aligned);
    if (hdr == NULL) {
        errno = EINVAL;
        return NULL;
    }

    if (is_aligned) {
        uintptr_t block_end  = (uintptr_t)(hdr + 1) + hdr->size;
        size_t    old_usable = (size_t)(block_end - (uintptr_t)ptr);
        size_t    copy_len   = (size < old_usable) ? size : old_usable;

        void* new_ptr = malloc(size);
        if (new_ptr == NULL) {
            return NULL;
        }
        memcpy(new_ptr, ptr, copy_len);
        free(ptr);
        return new_ptr;
    }

    size_t need = align_up_size(size);
    if (need == 0U) {
        errno = ENOMEM;
        return NULL;
    }

    // Shrink in place and release the leftover tail back to the free list.
    if (need <= hdr->size) {
        BlockHeader* tail = split_block(hdr, need);
        if (tail != NULL) {
            coalesce_block(tail);
        }
        return ptr;
    }

    // A final allocation can grow without briefly requiring two full copies.
    BlockHeader* next = hdr->next;
    if (!next || (!next->next && next->magic == ALLOC_MAGIC_FREE)) {
        size_t available = g_arena_high - (uintptr_t)ptr;
        if (available < need && need <= UINTPTR_MAX - g_arena_high - HEAP_PAGE &&
            (uintptr_t)sbrk(0) == g_arena_high) {
            uintptr_t end = ((uintptr_t)ptr + need + HEAP_PAGE - 1U)
                            & ~(uintptr_t)(HEAP_PAGE - 1U);
            if (brk((void*)end) == 0) {
                g_arena_high = end;
                hdr->next = NULL;
                hdr->size = end - (uintptr_t)ptr;
                (void)split_block(hdr, need);
                return ptr;
            }
        }
    }

    // Attempt in-place expansion by absorbing an adjacent free successor block.
    if (hdr->next != NULL && hdr->next->magic == ALLOC_MAGIC_FREE) {
        size_t combined = hdr->size + sizeof(BlockHeader) + hdr->next->size;
        if (combined >= need) {
            BlockHeader* nxt = hdr->next;
            hdr->next = nxt->next;
            if (nxt->next != NULL) {
                nxt->next->prev = hdr;
            }
            hdr->size = combined;

            BlockHeader* tail = split_block(hdr, need);
            if (tail != NULL) {
                coalesce_block(tail);
            }
            return ptr;
        }
    }

    void* new_ptr = malloc(size);
    if (new_ptr == NULL) {
        return NULL;
    }
    memcpy(new_ptr, ptr, hdr->size);
    free(ptr);
    return new_ptr;
}
