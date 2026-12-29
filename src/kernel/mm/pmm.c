// File: ./src/kernel/mm/pmm.c
// ==============================================================================
// jOS Physical Memory Manager (PMM) Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Implements a bitmap-based 4 KiB physical page frame allocator
//              (1 bit = 1 frame: 0 = free, 1 = used/reserved). Uses HHDM to
//              read/write the bitmap and zero newly allocated pages, and adopts
//              a "fail-closed" init strategy (mark everything used first, then
//              carve out verified usable RAM and re-lock all critical regions).
// Note:        Single-core safe via arch_irq_save()/arch_irq_restore().
//              Lock order (for future SMP): kheap -> vmm -> pmm.
// ==============================================================================

#include <mm/pmm.h>
#include <arch/cpu.h>
#include <lib/kprintf.h>
#include <lib/panic.h>


// ==============================================================================
// 0. CONSTANTS, LINKER SYMBOLS, AND INTERNAL STATE
// ==============================================================================

// Maximum unsigned 64-bit value, used for overflow-safe address arithmetic.
#define UINT64_MAX_VAL 0xFFFFFFFFFFFFFFFFULL

// Upper bound on tracked extra protected regions during bitmap placement.
#define MAX_PROTECTED  16U

// Standard Flattened Device Tree (DTB) magic header in big-endian byte order.
#define FDT_MAGIC_BE   0xD00DFEEDU

// Sanity cap (16 MiB) preventing a corrupt DTB header from reserving all RAM.
#define FDT_MAX_SIZE   (16ULL * 1024ULL * 1024ULL)

// Linker-exported virtual boundaries marking the loaded kernel image.
extern char _kernel_start[];
extern char _kernel_end[];

// Half-open [start, end) page-aligned physical byte interval to protect.
typedef struct {
    UINT64 start;
    UINT64 end;
} ProtectedRange;

// Virtual (HHDM) pointer to the bitmap array and its physical base/byte size.
static UINT8* g_bitmap       = 0;
static UINT64 g_bitmap_phys  = 0;
static UINT64 g_bitmap_size  = 0;

// Cached HHDM offset so PMM can touch physical pages once paging is enabled.
static UINT64 g_hhdm_offset  = 0;

// Page accounting counters and highest tracked physical boundary.
static UINT64 g_total_pages  = 0;
static UINT64 g_free_pages   = 0;
static UINT64 g_used_pages   = 0;
static UINT64 g_highest_phys = 0;

// Next-fit search cursor (page index) to avoid rescanning allocated RAM at 0.
static UINT64 g_last_index   = 0;

// Initialization guard preventing allocations or frees before pmm_init().
static int    g_initialized  = 0;


// ==============================================================================
// 1. ALIGNMENT, ENDIANNESS, AND LOW-LEVEL BITMAP HELPERS
// ==============================================================================

// Rounds 'val' down to the nearest multiple of power-of-two 'align'.
static inline UINT64 align_down(UINT64 val, UINT64 align) {
    return val & ~(align - 1ULL);
}

// Rounds 'val' up to the nearest multiple of power-of-two 'align'.
static inline UINT64 align_up(UINT64 val, UINT64 align) {
    return (val + (align - 1ULL)) & ~(align - 1ULL);
}

// Reads a 32-bit big-endian integer byte-by-byte (safe on little-endian CPUs
// and immune to strict-alignment faults when inspecting DTB headers).
static UINT32 read_be32(const UINT8* p) {
    return ((UINT32)p[0] << 24) |
           ((UINT32)p[1] << 16) |
           ((UINT32)p[2] << 8)  |
           ((UINT32)p[3]);
}

// Simple local byte fill used for initializing the bitmap and zeroing frames.
static void bytes_fill(UINT8* dst, UINT8 value, UINT64 size) {
    for (UINT64 i = 0; i < size; i++) {
        dst[i] = value;
    }
}

// Tests whether physical frame 'page_idx' is marked used (bit = 1).
// Each byte packs 8 pages: byte index is (page_idx / 8), bit is (page_idx % 8).
static inline int page_is_used(UINT64 page_idx) {
    return (g_bitmap[page_idx >> 3] & (UINT8)(1U << (page_idx & 7U))) != 0;
}

// Marks one page used and updates counters only on an actual free->used change.
static inline void mark_page_used(UINT64 page_idx) {
    if (page_idx >= g_total_pages) return;
    UINT64 byte = page_idx >> 3;
    UINT8  mask = (UINT8)(1U << (page_idx & 7U));
    if ((g_bitmap[byte] & mask) == 0) {
        g_bitmap[byte] |= mask;
        g_free_pages--;
        g_used_pages++;
    }
}

// Marks one page free and updates counters only on an actual used->free change.
static inline void mark_page_free(UINT64 page_idx) {
    if (page_idx >= g_total_pages) return;
    UINT64 byte = page_idx >> 3;
    UINT8  mask = (UINT8)(1U << (page_idx & 7U));
    if ((g_bitmap[byte] & mask) != 0) {
        g_bitmap[byte] &= (UINT8)~mask;
        g_used_pages--;
        g_free_pages++;
    }
}


// ==============================================================================
// 2. RANGE ALIGNMENT AND PROTECTION HELPERS
// ==============================================================================
// Notice the asymmetric rounding rule used throughout memory managers:
//   - Reserving/protecting expands OUTWARD (floor start, ceil end) so even a
//     single protected byte locks down its entire containing 4 KiB page.
//   - Freeing/usable RAM shrinks INWARD (ceil start, floor end) so partial
//     edge pages sharing space with firmware or MMIO are never handed out.

// Expands [start, start + size) outward to full 4 KiB boundaries while guarding
// against 64-bit integer wrap-around. Returns 0 if the interval is empty.
static int range_outward(UINT64 start, UINT64 size, UINT64* out_s, UINT64* out_e) {
    if (size == 0) return 0;
    UINT64 s = align_down(start, PAGE_SIZE);
    UINT64 e;
    if (start > (UINT64_MAX_VAL - size)) {
        e = align_down(UINT64_MAX_VAL, PAGE_SIZE);
    } else {
        UINT64 raw_e = start + size;
        e = (raw_e > (UINT64_MAX_VAL - (PAGE_SIZE - 1ULL)))
            ? align_down(UINT64_MAX_VAL, PAGE_SIZE)
            : align_up(raw_e, PAGE_SIZE);
    }
    if (e <= s) return 0;
    *out_s = s;
    *out_e = e;
    return 1;
}

// Appends an outward-aligned protected physical interval to the local array.
static void add_protected(ProtectedRange* list, UINT32* count,
                          UINT64 start, UINT64 size) {
    if (*count >= MAX_PROTECTED) return;
    UINT64 s, e;
    if (!range_outward(start, size, &s, &e)) return;
    list[*count].start = s;
    list[*count].end   = e;
    (*count)++;
}

// Marks all pages overlapping [phys_start, phys_start + size) as used (outward).
static void mark_range_used_pages(UINT64 phys_start, UINT64 size) {
    UINT64 s, e;
    if (!range_outward(phys_start, size, &s, &e)) return;

    UINT64 max_bytes = g_total_pages * PAGE_SIZE;
    if (s >= max_bytes) return;
    if (e > max_bytes) e = max_bytes;

    UINT64 start_page = s >> PAGE_SHIFT;
    UINT64 end_page   = e >> PAGE_SHIFT;
    for (UINT64 p = start_page; p < end_page; p++) {
        mark_page_used(p);
    }
}

// Marks only fully contained pages inside [phys_start, phys_start + size) free
// (inward alignment prevents exposing partial pages near reserved regions).
static void mark_range_free_pages(UINT64 phys_start, UINT64 size) {
    if (size == 0 || phys_start > (UINT64_MAX_VAL - size)) return;
    UINT64 s = (phys_start > (UINT64_MAX_VAL - (PAGE_SIZE - 1ULL)))
               ? UINT64_MAX_VAL
               : align_up(phys_start, PAGE_SIZE);
    UINT64 e = align_down(phys_start + size, PAGE_SIZE);
    if (e <= s) return;

    UINT64 max_bytes = g_total_pages * PAGE_SIZE;
    if (s >= max_bytes) return;
    if (e > max_bytes) e = max_bytes;

    UINT64 start_page = s >> PAGE_SHIFT;
    UINT64 end_page   = e >> PAGE_SHIFT;
    for (UINT64 p = start_page; p < end_page; p++) {
        mark_page_free(p);
    }
}

// Inspects the Flattened Device Tree header (if present) to determine its exact
// byte size so PMM never overwrites the DTB blob. Falls back to one page.
static UINT64 get_dtb_size(UINT64 dtb_phys, UINT64 hhdm_offset) {
    if (dtb_phys == 0 || dtb_phys >= g_highest_phys) return 0;
    if ((g_highest_phys - dtb_phys) < 8ULL) return PAGE_SIZE;

    const UINT8* fdt = (const UINT8*)(hhdm_offset + dtb_phys);
    if (read_be32(fdt) == FDT_MAGIC_BE) {
        UINT32 total = read_be32(fdt + 4);
        if (total >= 40U && (UINT64)total <= FDT_MAX_SIZE) {
            return (UINT64)total;
        }
    }
    return PAGE_SIZE;
}


// ==============================================================================
// 3. BITMAP PLACEMENT AND PMM INITIALIZATION
// ==============================================================================

// Finds a contiguous MEM_USABLE block large enough to hold the bitmap itself,
// skipping over every protected region and non-usable descriptor. Whenever a
// conflict is hit, 'cand' jumps straight past the obstacle's end address.
static UINT64 find_bitmap_region(const MemoryDescriptor* mmap, UINT64 count,
                                 UINT64 needed_size,
                                 const ProtectedRange* prot, UINT32 prot_count) {
    for (UINT64 i = 0; i < count; i++) {
        if (mmap[i].Type != MEM_USABLE || mmap[i].NumberOfPages == 0) continue;
        if (mmap[i].NumberOfPages > (UINT64_MAX_VAL / PAGE_SIZE)) continue;

        UINT64 len = mmap[i].NumberOfPages * PAGE_SIZE;
        if (mmap[i].PhysicalStart > (UINT64_MAX_VAL - len)) continue;

        // Shrink usable descriptor inward to whole pages.
        UINT64 raw_start = mmap[i].PhysicalStart;
        UINT64 reg_start = (raw_start > (UINT64_MAX_VAL - (PAGE_SIZE - 1ULL)))
                           ? UINT64_MAX_VAL
                           : align_up(raw_start, PAGE_SIZE);
        UINT64 reg_end   = align_down(raw_start + len, PAGE_SIZE);

        if (reg_end <= reg_start || (reg_end - reg_start) < needed_size) continue;

        UINT64 cand = reg_start;
        while (cand <= (reg_end - needed_size)) {
            UINT64 cand_end = cand + needed_size;
            UINT64 jump_to  = 0;

            // Check overlap against explicitly protected boot/kernel ranges.
            for (UINT32 p = 0; p < prot_count; p++) {
                if (cand < prot[p].end && cand_end > prot[p].start) {
                    if (prot[p].end > jump_to) jump_to = prot[p].end;
                }
            }

            // Also check against non-usable descriptors in case firmware maps overlap.
            for (UINT64 j = 0; j < count; j++) {
                if (mmap[j].Type == MEM_USABLE || mmap[j].NumberOfPages == 0) continue;
                if (mmap[j].NumberOfPages > (UINT64_MAX_VAL / PAGE_SIZE)) continue;

                UINT64 nr_s, nr_e;
                if (!range_outward(mmap[j].PhysicalStart,
                                   mmap[j].NumberOfPages * PAGE_SIZE, &nr_s, &nr_e)) {
                    continue;
                }
                if (cand < nr_e && cand_end > nr_s) {
                    if (nr_e > jump_to) jump_to = nr_e;
                }
            }

            // No overlap found: this region is safe to hold the bitmap.
            if (jump_to == 0) {
                return cand;
            }
            if (jump_to <= cand) break;
            cand = jump_to;
        }
    }

    PANIC("PMM: no contiguous USABLE region for %llu-byte bitmap",
          (unsigned long long)needed_size);
}

// Initializes the physical page bitmap from the bootloader's MemoryMap.
// Steps:
//   1. Determine highest usable physical address -> bitmap size.
//   2. Gather all sensitive ranges (kernel, BootInfo, ACPI/DTB, FB, boot stack).
//   3. Place the bitmap inside a clean MEM_USABLE region.
//   4. Fill bitmap with 1s (all used), free usable RAM, then re-lock everything
//      non-usable, protected, and the bitmap itself.
void pmm_init(const BootInfo* boot_info) {
    UINT64 flags = arch_irq_save();

    if (!boot_info || boot_info->MemoryMap.DescriptorCount == 0) {
        PANIC("PMM: invalid BootInfo or empty MemoryMap");
    }

    g_hhdm_offset = boot_info->HhdmOffset;
    const MemoryDescriptor* mmap =
        (const MemoryDescriptor*)(g_hhdm_offset + boot_info->MemoryMap.DescriptorsAddress);
    UINT64 count = boot_info->MemoryMap.DescriptorCount;

    // Discover the highest usable RAM address to bound the bitmap size (ignoring
    // huge MMIO gaps above actual installed memory).
    UINT64 max_usable = 0;
    for (UINT64 i = 0; i < count; i++) {
        if (mmap[i].Type != MEM_USABLE || mmap[i].NumberOfPages == 0) continue;
        if (mmap[i].NumberOfPages > (UINT64_MAX_VAL / PAGE_SIZE)) continue;

        UINT64 len = mmap[i].NumberOfPages * PAGE_SIZE;
        if (mmap[i].PhysicalStart > (UINT64_MAX_VAL - len)) continue;

        UINT64 end = align_down(mmap[i].PhysicalStart + len, PAGE_SIZE);
        if (end > max_usable) max_usable = end;
    }

    if (max_usable == 0) {
        PANIC("PMM: no MEM_USABLE memory found in MemoryMap");
    }

    // One bit per 4 KiB page -> ceil(g_total_pages / 8) bytes, rounded up to a page.
    g_highest_phys = max_usable;
    g_total_pages  = g_highest_phys >> PAGE_SHIFT;
    g_bitmap_size  = align_up((g_total_pages + 7ULL) >> 3, PAGE_SIZE);

    UINT64 k_virt_start = (UINT64)(unsigned long)_kernel_start;
    UINT64 k_virt_end   = (UINT64)(unsigned long)_kernel_end;
    if (k_virt_end <= k_virt_start) {
        PANIC("PMM: invalid linker symbols (_kernel_start/_kernel_end)");
    }
    UINT64 kernel_size = align_up(k_virt_end - k_virt_start, PAGE_SIZE);

    // Collect every range that must survive untouched while picking bitmap space
    // and freeing usable memory.
    ProtectedRange prot[MAX_PROTECTED];
    UINT32 prot_count = 0;

#if defined(__x86_64__)
    // Reserve the legacy first 1 MiB on x86_64 (IVT, BDA, VGA memory, BIOS ROM).
    add_protected(prot, &prot_count, 0ULL, 0x100000ULL);
#else
    // Always reserve physical frame 0 so returning 0 cleanly signals allocation failure.
    add_protected(prot, &prot_count, 0ULL, PAGE_SIZE);
#endif

    // Protect the kernel image itself.
    add_protected(prot, &prot_count, boot_info->KernelPhysicalBase, kernel_size);

    // Protect BootInfo (if located in HHDM below the kernel) and the MemoryMap array.
    UINT64 bi_virt = (UINT64)(unsigned long)boot_info;
    if (bi_virt >= g_hhdm_offset && bi_virt < k_virt_start) {
        add_protected(prot, &prot_count, bi_virt - g_hhdm_offset, sizeof(BootInfo));
    }
    add_protected(prot, &prot_count,
                  boot_info->MemoryMap.DescriptorsAddress,
                  count * sizeof(MemoryDescriptor));

    // Protect firmware description tables (ACPI RSDP on x86_64/UEFI, DTB on ARM/RISC-V).
    if (boot_info->RsdpAddress != 0) {
        add_protected(prot, &prot_count, boot_info->RsdpAddress, PAGE_SIZE);
    }
    UINT64 dtb_size = get_dtb_size(boot_info->DtbAddress, g_hhdm_offset);
    if (dtb_size > 0) {
        add_protected(prot, &prot_count, boot_info->DtbAddress, dtb_size);
    }

    // Protect the active video framebuffer if it happens to sit inside tracked RAM.
    if (boot_info->Framebuffer.BaseAddress != 0) {
        UINT64 fb_size = boot_info->Framebuffer.BufferSize;
        if (fb_size == 0) {
            fb_size = (UINT64)boot_info->Framebuffer.Pitch * (UINT64)boot_info->Framebuffer.Height;
        }
        add_protected(prot, &prot_count, boot_info->Framebuffer.BaseAddress, fb_size);
    }

    // Protect a generous window around the active bootloader-provided stack so
    // early allocations never overwrite our own return addresses before VMM switch.
    UINT64 cur_sp = (UINT64)(unsigned long)__builtin_frame_address(0);
    if (cur_sp >= g_hhdm_offset && cur_sp < k_virt_start) {
        UINT64 sp_phys = align_down(cur_sp - g_hhdm_offset, PAGE_SIZE);
        UINT64 win_start = (sp_phys >= (64ULL * 1024ULL)) ? (sp_phys - (64ULL * 1024ULL)) : 0ULL;
        UINT64 win_end   = sp_phys + (16ULL * 1024ULL);
        add_protected(prot, &prot_count, win_start, win_end - win_start);
    }

    // Choose a clean physical home for the bitmap and access it through HHDM.
    g_bitmap_phys = find_bitmap_region(mmap, count, g_bitmap_size, prot, prot_count);
    g_bitmap      = (UINT8*)(g_hhdm_offset + g_bitmap_phys);

    // Fail-closed baseline: mark every tracked page used (0xFF = all 8 bits set).
    bytes_fill(g_bitmap, 0xFF, g_bitmap_size);
    g_free_pages = 0;
    g_used_pages = g_total_pages;

    // Pass 1: release fully aligned MEM_USABLE regions.
    for (UINT64 i = 0; i < count; i++) {
        if (mmap[i].Type != MEM_USABLE || mmap[i].NumberOfPages == 0) continue;
        if (mmap[i].NumberOfPages > (UINT64_MAX_VAL / PAGE_SIZE)) continue;
        mark_range_free_pages(mmap[i].PhysicalStart, mmap[i].NumberOfPages * PAGE_SIZE);
    }

    // Pass 2: re-mark every non-usable entry used (handles overlapping map entries).
    for (UINT64 i = 0; i < count; i++) {
        if (mmap[i].Type == MEM_USABLE || mmap[i].NumberOfPages == 0) continue;
        if (mmap[i].NumberOfPages > (UINT64_MAX_VAL / PAGE_SIZE)) continue;
        mark_range_used_pages(mmap[i].PhysicalStart, mmap[i].NumberOfPages * PAGE_SIZE);
    }

    // Pass 3: lock down all protected structures and the bitmap pages themselves.
    for (UINT32 p = 0; p < prot_count; p++) {
        mark_range_used_pages(prot[p].start, prot[p].end - prot[p].start);
    }
    mark_range_used_pages(g_bitmap_phys, g_bitmap_size);

    g_last_index  = 0;
    g_initialized = 1;

    arch_irq_restore(flags);
}


// ==============================================================================
// 4. INTERNAL LOCKED HELPERS & SINGLE-/MULTI-PAGE ALLOCATION
// ==============================================================================

// Scans bitmap bytes [start_byte, end_byte) for the first free bit (0).
static UINT64 find_single_free_in_range(UINT64 start_byte, UINT64 end_byte) {
    for (UINT64 b = start_byte; b < end_byte; b++) {
        // Fast skip: 0xFF means all 8 pages in this byte are already occupied.
        if (g_bitmap[b] == 0xFF) continue;

        UINT64 base_page = b << 3;
        for (UINT32 bit = 0; bit < 8U; bit++) {
            UINT64 page = base_page + bit;
            if (page >= g_total_pages) return 0;
            if ((g_bitmap[b] & (UINT8)(1U << bit)) == 0) {
                mark_page_used(page);
                g_last_index = (page + 1ULL < g_total_pages) ? (page + 1ULL) : 0ULL;
                return page << PAGE_SHIFT;
            }
        }
    }
    return 0;
}

// Next-fit single-page allocator (caller holds IRQ-masked critical section).
static UINT64 pmm_alloc_page_locked(void) {
    if (!g_initialized || g_free_pages == 0) return 0;

    UINT64 total_bytes = (g_total_pages + 7ULL) >> 3;
    UINT64 start_byte  = g_last_index >> 3;
    if (start_byte >= total_bytes) start_byte = 0;

    UINT64 addr = find_single_free_in_range(start_byte, total_bytes);
    if (addr != 0) return addr;

    if (start_byte > 0) {
        return find_single_free_in_range(0, start_byte);
    }
    return 0;
}

// Linearly scans pages [start_page, end_page) for 'count' consecutive free bits.
static UINT64 find_contiguous_in_range(UINT64 start_page, UINT64 end_page, UINT64 count) {
    UINT64 run_start = 0;
    UINT64 run_len   = 0;

    for (UINT64 p = start_page; p < end_page; p++) {
        if (!page_is_used(p)) {
            if (run_len == 0) run_start = p;
            run_len++;
            if (run_len == count) {
                for (UINT64 k = 0; k < count; k++) {
                    mark_page_used(run_start + k);
                }
                g_last_index = (run_start + count < g_total_pages)
                               ? (run_start + count) : 0ULL;
                return run_start << PAGE_SHIFT;
            }
        } else {
            run_len = 0;
        }
    }
    return 0;
}

// Releases one frame after checking safety invariants (caller holds lock).
static void pmm_free_page_locked(UINT64 phys_addr) {
    if (!g_initialized) PANIC("PMM: pmm_free_page called before pmm_init");
    if ((phys_addr & (PAGE_SIZE - 1ULL)) != 0) {
        PANIC("PMM: unaligned free address 0x%016llx", (unsigned long long)phys_addr);
    }
    if (phys_addr == 0) {
        PANIC("PMM: attempted to free physical page 0");
    }

    UINT64 page = phys_addr >> PAGE_SHIFT;
    if (page >= g_total_pages) {
        PANIC("PMM: out-of-range free address 0x%016llx (max 0x%016llx)",
              (unsigned long long)phys_addr, (unsigned long long)g_highest_phys);
    }
    if (!page_is_used(page)) {
        PANIC("PMM: double free detected at 0x%016llx", (unsigned long long)phys_addr);
    }

    mark_page_free(page);
    if (page < g_last_index) {
        g_last_index = page;
    }
}

// Next-fit single-page allocator: resumes from g_last_index and wraps around
// to byte 0 if nothing was found near the end of RAM.
UINT64 pmm_alloc_page(void) {
    UINT64 flags = arch_irq_save();
    UINT64 addr  = pmm_alloc_page_locked();
    arch_irq_restore(flags);
    return addr;
}

// Allocates one page and clears all 4096 bytes through HHDM outside the lock
// (safe because the frame is already marked used and exclusively owned).
UINT64 pmm_alloc_page_zero(void) {
    UINT64 phys = pmm_alloc_page();
    if (phys == 0) return 0;
    bytes_fill((UINT8*)(g_hhdm_offset + phys), 0x00, PAGE_SIZE);
    return phys;
}

// Allocates 'count' adjacent physical pages, extending the wrap-around scan by
// (count - 1) pages so a free run crossing g_last_index is not missed.
UINT64 pmm_alloc_pages(UINT64 count) {
    UINT64 flags = arch_irq_save();
    if (!g_initialized || count == 0 || count > g_free_pages) {
        arch_irq_restore(flags);
        return 0;
    }
    if (count == 1) {
        UINT64 addr = pmm_alloc_page_locked();
        arch_irq_restore(flags);
        return addr;
    }

    UINT64 start = (g_last_index < g_total_pages) ? g_last_index : 0ULL;
    UINT64 addr  = find_contiguous_in_range(start, g_total_pages, count);
    if (addr == 0 && start > 0) {
        UINT64 wrap_end = start + (count - 1ULL);
        if (wrap_end > g_total_pages) wrap_end = g_total_pages;
        addr = find_contiguous_in_range(0, wrap_end, count);
    }
    arch_irq_restore(flags);
    return addr;
}


// ==============================================================================
// 5. FREEING, RESERVATION, AND STATISTICS
// ==============================================================================

// Releases a single physical page after verifying all safety invariants.
// Pulling g_last_index backward speeds up immediate reuse of freed pages.
void pmm_free_page(UINT64 phys_addr) {
    UINT64 flags = arch_irq_save();
    pmm_free_page_locked(phys_addr);
    arch_irq_restore(flags);
}

// Frees 'count' contiguous physical pages atomically starting at phys_addr.
void pmm_free_pages(UINT64 phys_addr, UINT64 count) {
    if (count == 0) return;
    UINT64 flags = arch_irq_save();
    for (UINT64 i = 0; i < count; i++) {
        pmm_free_page_locked(phys_addr + (i << PAGE_SHIFT));
    }
    arch_irq_restore(flags);
}

// Locks down an arbitrary physical byte range post-initialization (e.g. MMIO).
void pmm_reserve_range(UINT64 phys_start, UINT64 size) {
    UINT64 flags = arch_irq_save();
    if (!g_initialized) PANIC("PMM: pmm_reserve_range called before pmm_init");
    mark_range_used_pages(phys_start, size);
    arch_irq_restore(flags);
}

// Read-only accessors for PMM accounting counters.
UINT64 pmm_get_total_pages(void) {
    UINT64 flags = arch_irq_save();
    UINT64 val   = g_total_pages;
    arch_irq_restore(flags);
    return val;
}

UINT64 pmm_get_free_pages(void) {
    UINT64 flags = arch_irq_save();
    UINT64 val   = g_free_pages;
    arch_irq_restore(flags);
    return val;
}

UINT64 pmm_get_used_pages(void) {
    UINT64 flags = arch_irq_save();
    UINT64 val   = g_used_pages;
    arch_irq_restore(flags);
    return val;
}

UINT64 pmm_get_highest_phys(void) {
    UINT64 flags = arch_irq_save();
    UINT64 val   = g_highest_phys;
    arch_irq_restore(flags);
    return val;
}

// Logs PMM geometry and usage (256 pages of 4 KiB = 1 MiB).
void pmm_dump_stats(void) {
    UINT64 flags   = arch_irq_save();
    UINT64 bm_phys = g_bitmap_phys;
    UINT64 bm_size = g_bitmap_size;
    UINT64 highest = g_highest_phys;
    UINT64 total   = g_total_pages;
    UINT64 used    = g_used_pages;
    UINT64 free_p  = g_free_pages;
    arch_irq_restore(flags);

    kprintf("[PMM] Bitmap  : phys=0x%016llx size=%llu KiB\n",
            (unsigned long long)bm_phys,
            (unsigned long long)(bm_size / 1024ULL));
    kprintf("[PMM] Highest : 0x%016llx\n", (unsigned long long)highest);
    kprintf("[PMM] Pages   : total=%llu | used=%llu | free=%llu (%llu MiB free)\n",
            (unsigned long long)total,
            (unsigned long long)used,
            (unsigned long long)free_p,
            (unsigned long long)(free_p / 256ULL));
}