// File: ./jLibC/src/stdlib/alloc.c
// ==============================================================================
// jLibC Dynamic Memory Allocator Implementation
// Target:      User-space (x86_64, AArch64, RISC-V 64)
// Description: Doubly-linked physical block allocator with block splitting,
//              bidirectional coalescing, overflow-checked calloc(), in-place
//              realloc() shrink/grow, and arbitrary power-of-two aligned_alloc().
//              Backed by a static .bss arena until kernel SYS_BRK/mmap lands.
// ==============================================================================

#include <stdlib.h>

#include <errno.h>
#include <stdint.h>
#include <string.h>

// ==============================================================================
// 0. ARENA CONFIGURATION & BLOCK METADATA
// ==============================================================================

#ifndef JLIBC_HEAP_ARENA_SIZE
#define JLIBC_HEAP_ARENA_SIZE (64U * 1024U)
#endif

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

static _Alignas(HEAP_ALIGN) unsigned char g_heap_arena[JLIBC_HEAP_ARENA_SIZE];
static BlockHeader* g_heap_head  = NULL;
static uintptr_t    g_arena_low  = 0U;
static uintptr_t    g_arena_high = 0U;
static int          g_heap_ready = 0;


// ==============================================================================
// 1. INTERNAL ARENA & BLOCK HELPERS
// ==============================================================================

static size_t align_up_size(size_t n) {
    if (n > SIZE_MAX - (HEAP_ALIGN - 1U)) {
        return 0U;
    }
    return (n + (HEAP_ALIGN - 1U)) & ~(size_t)(HEAP_ALIGN - 1U);
}

static void heap_init(void) {
    if (g_heap_ready) {
        return;
    }
    g_heap_ready = 1;

    uintptr_t raw_start = (uintptr_t)g_heap_arena;
    uintptr_t raw_end   = raw_start + sizeof(g_heap_arena);
    uintptr_t start     = (raw_start + (HEAP_ALIGN - 1U)) & ~(uintptr_t)(HEAP_ALIGN - 1U);
    uintptr_t end       = raw_end & ~(uintptr_t)(HEAP_ALIGN - 1U);

    if (end <= start || (end - start) <= (sizeof(BlockHeader) + HEAP_ALIGN)) {
        return;
    }

    g_arena_low       = start;
    g_arena_high      = end;
    g_heap_head       = (BlockHeader*)start;
    g_heap_head->size = (size_t)(end - start) - sizeof(BlockHeader);
    g_heap_head->prev = NULL;
    g_heap_head->next = NULL;
    g_heap_head->magic = ALLOC_MAGIC_FREE;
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
    if (ptr == NULL || !g_heap_ready || g_heap_head == NULL) {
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

    heap_init();
    size_t need = align_up_size(size);
    if (need == 0U) {
        errno = ENOMEM;
        return NULL;
    }

    for (BlockHeader* cur = g_heap_head; cur != NULL; cur = cur->next) {
        if (cur->magic != ALLOC_MAGIC_FREE || cur->size < need) {
            continue;
        }
        (void)split_block(cur, need);
        cur->magic = ALLOC_MAGIC_DIRECT;
        return (void*)(cur + 1);
    }

    errno = ENOMEM;
    return NULL;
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
    coalesce_block(hdr);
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