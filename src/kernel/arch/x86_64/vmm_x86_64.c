// File: ./src/kernel/arch/x86_64/vmm_x86_64.c
// ==============================================================================
// jOS x86_64 VMM Backend Implementation
// Target:      x86_64 (4-Level Paging: PML4 -> PDPT -> PD -> PT, 48-bit VA)
// Description: Implements the vmm_arch.h page-table interface for x86_64.
//              Enables CR0.WP (so ring 0 enforces read-only .rodata pages) and
//              IA32_EFER.NXE (when supported by CPUID), maps APIC/HPET MMIO,
//              supports splitting 2 MiB huge pages into 4 KiB entries, and loads
//              the new PML4 into CR3 to drop temporary boot identity mappings.
// ==============================================================================

#include <mm/vmm.h>
#include <mm/vmm_arch.h>
#include <mm/pmm.h>
#include <lib/panic.h>


// ==============================================================================
// 0. x86_64 PAGE TABLE ENTRY (PTE) FLAGS & ADDRESS MASKS
// ==============================================================================

#define X64_PTE_PRESENT   (1ULL << 0)  // Entry is present in memory
#define X64_PTE_WRITE     (1ULL << 1)  // Writable (requires CR0.WP=1 to protect ring 0)
#define X64_PTE_USER      (1ULL << 2)  // Accessible from ring 3 (must be set at all levels)
#define X64_PTE_PWT       (1ULL << 3)  // Page-level Write-Through caching
#define X64_PTE_PCD       (1ULL << 4)  // Page-level Cache Disable (used for MMIO)
#define X64_PTE_PS        (1ULL << 7)  // Page Size: 1 GiB leaf in PDPT, 2 MiB leaf in PD
#define X64_PTE_NX        (1ULL << 63) // No-Execute (valid only when IA32_EFER.NXE == 1)

// Physical address masks matching 52-bit MAXPHYADDR architectural bounds.
#define X64_ADDR_MASK     0x000FFFFFFFFFF000ULL // 4 KiB page / table base [51:12]
#define X64_PS2M_MASK     0x000FFFFFFFE00000ULL // 2 MiB huge-page base [51:21]
#define X64_PS1G_MASK     0x000FFFFFC0000000ULL // 1 GiB huge-page base [51:30]

// Attribute bits preserved when splitting a 2 MiB PDE into 512 4 KiB PTEs.
// Note: X64_PTE_PS (bit 7) is intentionally excluded because bit 7 in a 4 KiB
// leaf PTE represents PAT rather than Page Size.
#define X64_ATTR_COPY     (X64_PTE_PRESENT | X64_PTE_WRITE | X64_PTE_USER | \
                           X64_PTE_PWT | X64_PTE_PCD | X64_PTE_NX)


// ==============================================================================
// 1. INTERNAL BACKEND STATE
// ==============================================================================

// Cached HHDM base offset used to access page-table frames in RAM.
static UINT64 g_hhdm_offset  = 0;

// Physical address of the new PML4 root table loaded into CR3.
static UINT64 g_pml4_phys    = 0;

// Set to 1 if CPUID advertises NX and IA32_EFER.NXE was successfully enabled.
static int    g_nx_supported = 0;

// Tracks whether vmm_arch_switch() has activated our PML4 (gates TLB flushes).
static int    g_active       = 0;


// ==============================================================================
// 2. TLB, CPU FEATURES, AND ATTRIBUTE HELPERS
// ==============================================================================

// Invalidates cached TLB translation for a single virtual address on this core.
static inline void invlpg(UINT64 virt) {
    __asm__ __volatile__("invlpg (%0)" : : "r"(virt) : "memory");
}

// Queries CPUID extended leaf 0x80000001 to verify hardware support for NX
// (bit 20 of EDX). Setting bit 63 in a PTE on a CPU without NX faults (RSVD).
static int check_nx_supported(void) {
    UINT32 eax, ebx, ecx, edx;
    __asm__ __volatile__("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000000U));
    if (eax < 0x80000001U) return 0;
    __asm__ __volatile__("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000001U));
    return (edx & (1U << 20)) != 0;
}

// Enables two critical paging enforcement bits before switching tables:
//   - CR0.WP (bit 16): forces ring-0 kernel code to obey read-only page bits
//     (without WP, writes to .rodata silently succeed in supervisor mode).
//   - IA32_EFER.NXE (MSR 0xC0000080, bit 11): turns on PTE bit 63 (NX).
static void enable_wp_and_nxe(void) {
    UINT64 cr0;
    __asm__ __volatile__("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= (1ULL << 16);
    __asm__ __volatile__("mov %0, %%cr0" : : "r"(cr0) : "memory");

    if (check_nx_supported()) {
        UINT32 lo, hi;
        __asm__ __volatile__("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080U));
        lo |= (1U << 11);
        __asm__ __volatile__("wrmsr" : : "a"(lo), "d"(hi), "c"(0xC0000080U) : "memory");
        g_nx_supported = 1;
    }
}

// Translates portable VMM_FLAG_* bits into native x86_64 PTE attributes.
// Device MMIO sets both PCD (Cache Disable) and PWT (Write-Through).
static UINT64 flags_to_pte(UINT64 flags) {
    UINT64 pte = X64_PTE_PRESENT;
    if (flags & VMM_FLAG_WRITE) pte |= X64_PTE_WRITE;
    if (flags & VMM_FLAG_USER)  pte |= X64_PTE_USER;
    if (!(flags & VMM_FLAG_EXEC) && g_nx_supported) pte |= X64_PTE_NX;
    if (flags & VMM_FLAG_DEVICE) pte |= (X64_PTE_PCD | X64_PTE_PWT);
    return pte;
}


// ==============================================================================
// 3. PAGE-TABLE ALLOCATION AND HUGE-PAGE SPLITTING
// ==============================================================================

// Follows table[idx] to its child table (via HHDM), allocating a zeroed 4 KiB
// table if absent. Intermediate entries are marked RW (final restrictions live
// on the leaf PTE); if a user-mode mapping walks through an existing kernel-only
// entry, U/S is promoted because x86_64 requires U/S=1 at every level.
static UINT64* get_or_alloc_table(UINT64* table, UINT64 idx, int user) {
    UINT64 entry = table[idx];
    if ((entry & X64_PTE_PRESENT) == 0) {
        UINT64 next_phys = pmm_alloc_page_zero();
        if (next_phys == 0) return 0;
        entry = next_phys | X64_PTE_PRESENT | X64_PTE_WRITE | (user ? X64_PTE_USER : 0ULL);
        table[idx] = entry;
    } else if (user && (entry & X64_PTE_USER) == 0) {
        table[idx] = entry | X64_PTE_USER;
    }
    return (UINT64*)(g_hhdm_offset + (entry & X64_ADDR_MASK));
}

// Replaces a 2 MiB PD huge-page entry (PS=1) with a 512-entry PT table covering
// the identical physical span and attributes, allowing individual 4 KiB pages
// inside it to be remapped or unmapped cleanly.
static int split_2mb_pd_entry(UINT64* pd, UINT64 pd_idx) {
    UINT64 old_pde   = pd[pd_idx];
    UINT64 base_phys = old_pde & X64_PS2M_MASK;
    UINT64 attrs     = old_pde & X64_ATTR_COPY;

    UINT64 pt_phys = pmm_alloc_page_zero();
    if (pt_phys == 0) return 0;

    UINT64* pt = (UINT64*)(g_hhdm_offset + pt_phys);
    for (UINT64 i = 0; i < 512ULL; i++) {
        pt[i] = (base_phys + (i * PAGE_SIZE)) | attrs;
    }
    // Compiler barrier (x86_64 TSO guarantees store-store ordering in hardware).
    __asm__ __volatile__("" : : : "memory");
    pd[pd_idx] = pt_phys | X64_PTE_PRESENT | X64_PTE_WRITE | (attrs & X64_PTE_USER);
    return 1;
}


// ==============================================================================
// 4. BACKEND INITIALIZATION AND MAPPING PRIMITIVES
// ==============================================================================
// 48-bit virtual address slice indices (9 bits = 512 entries per 4 KiB table):
//   PML4 = [47:39], PDPT = [38:30], PD = [29:21], PT = [20:12].

// Enables WP/NXE protection bits and allocates a fresh zeroed PML4 root table
// without yet replacing CR3.
void vmm_arch_init(UINT64 hhdm_offset) {
    g_hhdm_offset = hhdm_offset;
    g_active = 0;
    enable_wp_and_nxe();

    g_pml4_phys = pmm_alloc_page_zero();
    if (g_pml4_phys == 0) {
        PANIC("VMM (x86_64): cannot allocate root PML4");
    }
}

// Maps standard PC interrupt/timer MMIO pages into HHDM as uncached DEVICE memory:
//   0xFEC00000 -> I/O APIC
//   0xFED00000 -> HPET (High Precision Event Timer)
//   0xFEE00000 -> Local APIC (LAPIC)
void vmm_arch_map_platform_mmio(void) {
    static const UINT64 pages[] = {
        0xFEC00000ULL,
        0xFED00000ULL,
        0xFEE00000ULL
    };
    for (UINT32 i = 0; i < sizeof(pages) / sizeof(pages[0]); i++) {
        if (!vmm_arch_map_4kb(g_hhdm_offset + pages[i], pages[i],
                              VMM_FLAG_WRITE | VMM_FLAG_DEVICE)) {
            PANIC("VMM: cannot map MMIO page 0x%llx", (unsigned long long)pages[i]);
        }
    }
}

// Maps one 4 KiB page at 'virt' -> 'phys' in PT, splitting a covering 2 MiB
// PDE first if necessary (and refusing to split 1 GiB PDPTEs).
int vmm_arch_map_4kb(UINT64 virt, UINT64 phys, UINT64 flags) {
    UINT64 pml4_idx = (virt >> 39) & 0x1FFULL;
    UINT64 pdpt_idx = (virt >> 30) & 0x1FFULL;
    UINT64 pd_idx   = (virt >> 21) & 0x1FFULL;
    UINT64 pt_idx   = (virt >> 12) & 0x1FFULL;
    int user = (flags & VMM_FLAG_USER) != 0;

    UINT64* pml4 = (UINT64*)(g_hhdm_offset + g_pml4_phys);
    UINT64* pdpt = get_or_alloc_table(pml4, pml4_idx, user);
    if (!pdpt) return 0;

    if ((pdpt[pdpt_idx] & X64_PTE_PRESENT) && (pdpt[pdpt_idx] & X64_PTE_PS)) {
        return 0;
    }
    UINT64* pd = get_or_alloc_table(pdpt, pdpt_idx, user);
    if (!pd) return 0;

    // Split an existing 2 MiB huge page before overriding a single 4 KiB slice.
    if ((pd[pd_idx] & X64_PTE_PRESENT) && (pd[pd_idx] & X64_PTE_PS)) {
        if (!split_2mb_pd_entry(pd, pd_idx)) return 0;
        if (g_active) {
            __asm__ __volatile__("mov %0, %%cr3" : : "r"(g_pml4_phys) : "memory");
        }
    }
    UINT64* pt = get_or_alloc_table(pd, pd_idx, user);
    if (!pt) return 0;

    pt[pt_idx] = (phys & X64_ADDR_MASK) | flags_to_pte(flags);
    if (g_active) invlpg(virt);
    return 1;
}

// Maps a 2 MiB-aligned region using a single PD huge-page entry (X64_PTE_PS).
int vmm_arch_map_2mb(UINT64 virt, UINT64 phys, UINT64 flags) {
    if (((virt | phys) & (VMM_PAGE_2MB - 1ULL)) != 0) return 0;

    UINT64 pml4_idx = (virt >> 39) & 0x1FFULL;
    UINT64 pdpt_idx = (virt >> 30) & 0x1FFULL;
    UINT64 pd_idx   = (virt >> 21) & 0x1FFULL;
    int user = (flags & VMM_FLAG_USER) != 0;

    UINT64* pml4 = (UINT64*)(g_hhdm_offset + g_pml4_phys);
    UINT64* pdpt = get_or_alloc_table(pml4, pml4_idx, user);
    if (!pdpt) return 0;
    if ((pdpt[pdpt_idx] & X64_PTE_PRESENT) && (pdpt[pdpt_idx] & X64_PTE_PS)) {
        return 0;
    }
    UINT64* pd = get_or_alloc_table(pdpt, pdpt_idx, user);
    if (!pd) return 0;

    // If a 4 KiB PT table already occupies this slot, update it page by page.
    if ((pd[pd_idx] & X64_PTE_PRESENT) && (pd[pd_idx] & X64_PTE_PS) == 0) {
        for (UINT64 i = 0; i < 512ULL; i++) {
            if (!vmm_arch_map_4kb(virt + (i * PAGE_SIZE), phys + (i * PAGE_SIZE), flags)) {
                return 0;
            }
        }
        return 1;
    }

    pd[pd_idx] = (phys & X64_PS2M_MASK) | flags_to_pte(flags) | X64_PTE_PS;
    if (g_active) {
        __asm__ __volatile__("mov %0, %%cr3" : : "r"(g_pml4_phys) : "memory");
    }
    return 1;
}

// Removes one 4 KiB leaf mapping (splitting a 2 MiB PDE first if needed),
// flushes TLB (full CR3 reload if a 2 MiB page was split), and returns old phys.
UINT64 vmm_arch_unmap_4kb(UINT64 virt) {
    UINT64 pml4_idx = (virt >> 39) & 0x1FFULL;
    UINT64 pdpt_idx = (virt >> 30) & 0x1FFULL;
    UINT64 pd_idx   = (virt >> 21) & 0x1FFULL;
    UINT64 pt_idx   = (virt >> 12) & 0x1FFULL;

    UINT64* pml4 = (UINT64*)(g_hhdm_offset + g_pml4_phys);
    if ((pml4[pml4_idx] & X64_PTE_PRESENT) == 0) return 0;

    UINT64* pdpt = (UINT64*)(g_hhdm_offset + (pml4[pml4_idx] & X64_ADDR_MASK));
    if ((pdpt[pdpt_idx] & X64_PTE_PRESENT) == 0 || (pdpt[pdpt_idx] & X64_PTE_PS)) return 0;

    UINT64* pd = (UINT64*)(g_hhdm_offset + (pdpt[pdpt_idx] & X64_ADDR_MASK));
    if ((pd[pd_idx] & X64_PTE_PRESENT) == 0) return 0;

    int did_split = 0;
    if (pd[pd_idx] & X64_PTE_PS) {
        if (!split_2mb_pd_entry(pd, pd_idx)) return 0;
        did_split = 1;
    }

    UINT64* pt = (UINT64*)(g_hhdm_offset + (pd[pd_idx] & X64_ADDR_MASK));
    UINT64 old = pt[pt_idx];
    if ((old & X64_PTE_PRESENT) == 0) {
        if (did_split && g_active) {
            __asm__ __volatile__("mov %0, %%cr3" : : "r"(g_pml4_phys) : "memory");
        }
        return 0;
    }

    pt[pt_idx] = 0ULL;
    if (g_active) {
        if (did_split) {
            __asm__ __volatile__("mov %0, %%cr3" : : "r"(g_pml4_phys) : "memory");
        } else {
            invlpg(virt);
        }
    }
    return old & X64_ADDR_MASK;
}

// Walks PML4 -> PDPT -> PD -> PT in software to translate 'virt' into its
// backing physical address, handling 1 GiB, 2 MiB, and 4 KiB page sizes.
UINT64 vmm_arch_virt_to_phys(UINT64 virt) {
    UINT64 pml4_idx = (virt >> 39) & 0x1FFULL;
    UINT64 pdpt_idx = (virt >> 30) & 0x1FFULL;
    UINT64 pd_idx   = (virt >> 21) & 0x1FFULL;
    UINT64 pt_idx   = (virt >> 12) & 0x1FFULL;

    UINT64* pml4 = (UINT64*)(g_hhdm_offset + g_pml4_phys);
    if ((pml4[pml4_idx] & X64_PTE_PRESENT) == 0) return 0;

    UINT64* pdpt = (UINT64*)(g_hhdm_offset + (pml4[pml4_idx] & X64_ADDR_MASK));
    UINT64 pdpte = pdpt[pdpt_idx];
    if ((pdpte & X64_PTE_PRESENT) == 0) return 0;
    if (pdpte & X64_PTE_PS) return (pdpte & X64_PS1G_MASK) | (virt & 0x3FFFFFFFULL);

    UINT64* pd = (UINT64*)(g_hhdm_offset + (pdpte & X64_ADDR_MASK));
    UINT64 pde = pd[pd_idx];
    if ((pde & X64_PTE_PRESENT) == 0) return 0;
    if (pde & X64_PTE_PS) return (pde & X64_PS2M_MASK) | (virt & 0x1FFFFFULL);

    UINT64* pt = (UINT64*)(g_hhdm_offset + (pde & X64_ADDR_MASK));
    UINT64 pte = pt[pt_idx];
    if ((pte & X64_PTE_PRESENT) == 0) return 0;
    return (pte & X64_ADDR_MASK) | (virt & 0xFFFULL);
}


// ==============================================================================
// 5. PAGING ACTIVATION AND DIAGNOSTICS
// ==============================================================================

// Loads the new PML4 physical address into CR3, activating strict permissions,
// discarding the bootloader's identity map, and flushing all TLB entries.
void vmm_arch_switch(void) {
    __asm__ __volatile__("mov %0, %%cr3" : : "r"(g_pml4_phys) : "memory");
    g_active = 1;
}

UINT64 vmm_arch_get_root_phys(void) { return g_pml4_phys; }
const char* vmm_arch_mode_name(void) {
    return g_nx_supported ? "x86_64 4-Level (NX+WP)" : "x86_64 4-Level (WP, no NX)";
}

// ==============================================================================
// 6. ISOLATED USER ADDRESS SPACES (LOWER HALF PML4[0..255])
// ==============================================================================

static void free_user_table_x64(UINT64 table_phys, int level) {
    UINT64* table = (UINT64*)(g_hhdm_offset + table_phys);
    UINT64  limit = (level == 4) ? 256ULL : 512ULL;

    for (UINT64 i = 0; i < limit; i++) {
        UINT64 entry = table[i];
        if ((entry & X64_PTE_PRESENT) == 0ULL) continue;

        UINT64 child_phys = entry & X64_ADDR_MASK;
        if (level == 1) {
            if (child_phys != 0ULL) pmm_free_page(child_phys);
        } else if ((entry & X64_PTE_PS) == 0ULL) {
            free_user_table_x64(child_phys, level - 1);
        }
        table[i] = 0ULL;
    }
    pmm_free_page(table_phys);
}

UINT64 vmm_arch_user_create(void) {
    UINT64 user_pml4_phys = pmm_alloc_page_zero();
    if (user_pml4_phys == 0ULL) return 0ULL;

    // Share all upper-half kernel mappings (PML4 entries 256..511); keep
    // lower-half user slots 0..255 completely empty.
    UINT64* k_pml4 = (UINT64*)(g_hhdm_offset + g_pml4_phys);
    UINT64* u_pml4 = (UINT64*)(g_hhdm_offset + user_pml4_phys);
    for (UINT64 i = 256ULL; i < 512ULL; i++) {
        u_pml4[i] = k_pml4[i];
    }
    return user_pml4_phys;
}

void vmm_arch_user_destroy(UINT64 user_root) {
    if (user_root == 0ULL || user_root == g_pml4_phys) return;
    free_user_table_x64(user_root, 4);
}

int vmm_arch_user_map_4kb(UINT64 user_root, UINT64 virt, UINT64 phys, UINT64 flags) {
    if (user_root == 0ULL || user_root == g_pml4_phys) return 0;
    if (virt >= 0x0000800000000000ULL) return 0;
    if (((virt | phys) & (PAGE_SIZE - 1ULL)) != 0ULL) return 0;

    UINT64 pml4_idx = (virt >> 39) & 0x1FFULL;
    UINT64 pdpt_idx = (virt >> 30) & 0x1FFULL;
    UINT64 pd_idx   = (virt >> 21) & 0x1FFULL;
    UINT64 pt_idx   = (virt >> 12) & 0x1FFULL;

    UINT64* pml4 = (UINT64*)(g_hhdm_offset + user_root);
    UINT64* pdpt = get_or_alloc_table(pml4, pml4_idx, 1);
    if (!pdpt) return 0;
    if ((pdpt[pdpt_idx] & X64_PTE_PRESENT) && (pdpt[pdpt_idx] & X64_PTE_PS)) return 0;

    UINT64* pd = get_or_alloc_table(pdpt, pdpt_idx, 1);
    if (!pd) return 0;
    if ((pd[pd_idx] & X64_PTE_PRESENT) && (pd[pd_idx] & X64_PTE_PS)) return 0;

    UINT64* pt = get_or_alloc_table(pd, pd_idx, 1);
    if (!pt) return 0;

    pt[pt_idx] = (phys & X64_ADDR_MASK) | flags_to_pte(flags | VMM_FLAG_USER);

    UINT64 cur_cr3;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(cur_cr3));
    if (g_active && (cur_cr3 & X64_ADDR_MASK) == (user_root & X64_ADDR_MASK)) {
        invlpg(virt);
    }
    return 1;
}

static int user_walk(UINT64 user_root, UINT64 virt,
                     UINT64* out_phys, int* out_writable, UINT64** leaf) {
    if (user_root == 0ULL || virt >= 0x0000800000000000ULL) return 0;

    UINT64 pml4_idx = (virt >> 39) & 0x1FFULL;
    UINT64 pdpt_idx = (virt >> 30) & 0x1FFULL;
    UINT64 pd_idx   = (virt >> 21) & 0x1FFULL;
    UINT64 pt_idx   = (virt >> 12) & 0x1FFULL;

    UINT64 req = X64_PTE_PRESENT | X64_PTE_USER;

    UINT64* pml4 = (UINT64*)(g_hhdm_offset + user_root);
    UINT64  e4   = pml4[pml4_idx];
    if ((e4 & req) != req) return 0;

    UINT64* pdpt = (UINT64*)(g_hhdm_offset + (e4 & X64_ADDR_MASK));
    UINT64  e3   = pdpt[pdpt_idx];
    if ((e3 & req) != req || (e3 & X64_PTE_PS)) return 0;

    UINT64* pd = (UINT64*)(g_hhdm_offset + (e3 & X64_ADDR_MASK));
    UINT64  e2 = pd[pd_idx];
    if ((e2 & req) != req || (e2 & X64_PTE_PS)) return 0;

    UINT64* pt = (UINT64*)(g_hhdm_offset + (e2 & X64_ADDR_MASK));
    UINT64  e1 = pt[pt_idx];
    if ((e1 & req) != req) return 0;

    if (leaf) *leaf = &pt[pt_idx];
    if (out_phys) {
        *out_phys = (e1 & X64_ADDR_MASK) | (virt & 0xFFFULL);
    }
    if (out_writable) {
        UINT64 all_w = e4 & e3 & e2 & e1 & X64_PTE_WRITE;
        *out_writable = (all_w != 0ULL) ? 1 : 0;
    }
    return 1;
}

int vmm_arch_user_translate(UINT64 user_root, UINT64 virt,
                            UINT64* out_phys, int* out_writable) {
    return user_walk(user_root, virt, out_phys, out_writable, 0);
}

UINT64 vmm_arch_user_unmap_4kb(UINT64 user_root, UINT64 virt) {
    UINT64 phys, *leaf;
    if ((virt & (PAGE_SIZE - 1ULL)) ||
        !user_walk(user_root, virt, &phys, 0, &leaf)) return 0;
    *leaf = 0;
    if (g_active) invlpg(virt);
    return phys;
}

void vmm_arch_activate_user(UINT64 user_root) {
    UINT64 target = (user_root != 0ULL) ? user_root : g_pml4_phys;
    UINT64 cur_cr3;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(cur_cr3));
    if ((cur_cr3 & X64_ADDR_MASK) != (target & X64_ADDR_MASK)) {
        __asm__ __volatile__("mov %0, %%cr3" : : "r"(target) : "memory");
    }
}
