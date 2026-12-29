// File: ./src/kernel/arch/riscv64/vmm_riscv64.c
// ==============================================================================
// jOS RISC-V 64 VMM Backend Implementation
// Target:      RISC-V 64 (S-mode, Sv39 3-Level or Sv48 4-Level Paging)
// Description: Implements the vmm_arch.h page-table interface for RISC-V.
//              Automatically detects the active satp paging mode set by the
//              bootloader (Sv39 or Sv48), supports 2 MiB megapage splitting
//              into 4 KiB pages, and switches satp bracketed by sfence.vma to
//              activate strict permissions and drop temporary boot mappings.
// ==============================================================================

#include <mm/vmm.h>
#include <mm/vmm_arch.h>
#include <mm/pmm.h>
#include <lib/panic.h>


// ==============================================================================
// 0. RISC-V PTE BIT DEFINITIONS & SATP MODES
// ==============================================================================
// Each 64-bit Page Table Entry encodes:
//   - bits [9:0]  : flags (V, R, W, X, U, G, A, D, RSW)
//   - bits [53:10]: 44-bit Physical Page Number (PPN = phys >> 12)
//   - bits [63:54]: reserved (must be 0 in standard Sv39/Sv48)
// If V == 1 and (R | W | X) == 0, the entry points to a child page table.
// If any of R/W/X is set, the entry is a leaf mapping (4 KiB / 2 MiB / 1 GiB).

#define RV_PTE_V        (1ULL << 0) // Valid entry
#define RV_PTE_R        (1ULL << 1) // Readable
#define RV_PTE_W        (1ULL << 2) // Writable (requires R=1 in standard modes)
#define RV_PTE_X        (1ULL << 3) // Executable
#define RV_PTE_U        (1ULL << 4) // Accessible from U-mode (user space)
#define RV_PTE_A        (1ULL << 6) // Accessed (preset to avoid A/D faults)
#define RV_PTE_D        (1ULL << 7) // Dirty (preset on writable leaves)

// satp.MODE values (stored in bits [63:60]).
#define RV_SATP_SV39    8ULL        // 39-bit VA, 3 levels (L2 -> L1 -> L0)
#define RV_SATP_SV48    9ULL        // 48-bit VA, 4 levels (L3 -> L2 -> L1 -> L0)

// Extract physical base address from PTE bits [53:10] and pack it back.
#define RV_ADDR_FROM_PTE(p) ((((p) >> 10) & 0x0FFFFFFFFFFFULL) << 12)
#define RV_PTE_FROM_ADDR(a) ((((a) >> 12) & 0x0FFFFFFFFFFFULL) << 10)

// Non-zero when a PTE is a terminal mapping leaf rather than a table pointer.
#define RV_IS_LEAF(p)       (((p) & (RV_PTE_R | RV_PTE_W | RV_PTE_X)) != 0)


// ==============================================================================
// 1. INTERNAL BACKEND STATE
// ==============================================================================

// Cached HHDM base offset used to read/write page-table pages in RAM.
static UINT64 g_hhdm_offset = 0;

// Physical address of the new root page table (L2 for Sv39, L3 for Sv48).
static UINT64 g_root_phys   = 0;

// Active satp mode (8 = Sv39, 9 = Sv48) inherited from the bootloader.
static UINT64 g_satp_mode   = RV_SATP_SV39;

// Index of the root table level (2 for Sv39, 3 for Sv48).
static int    g_top_level   = 2;

// Tracks whether vmm_arch_switch() has activated our tables (gates TLB flushes).
static int    g_active      = 0;


// ==============================================================================
// 2. CANONICAL CHECKS, ATTRIBUTES, AND TLB INVALIDATION
// ==============================================================================

// Verifies that bits [63:sign_bit] are all identical (sign-extension rule):
//   - Sv39: sign bit is 38 -> valid upper half starts at 0xFFFFFFC000000000.
//   - Sv48: sign bit is 47 -> valid upper half starts at 0xFFFF800000000000.
static int is_canonical_va(UINT64 virt) {
    UINT32 sign_bit = (g_satp_mode == RV_SATP_SV48) ? 47U : 38U;
    UINT64 top      = virt >> sign_bit;
    UINT64 all_ones = (1ULL << (64U - sign_bit)) - 1ULL;
    return (top == 0ULL || top == all_ones);
}

// Translates portable VMM_FLAG_* bits into RISC-V PTE flags.
// A (Accessed) and D (Dirty, on writable pages) are set eagerly so cores that
// do not update A/D bits in hardware will not raise spurious page faults.
// Note: standard Sv39/Sv48 carries no inline PAT/MAIR cache-type bits here.
static UINT64 flags_to_pte(UINT64 flags) {
    UINT64 pte = RV_PTE_V | RV_PTE_R | RV_PTE_A;
    if (flags & VMM_FLAG_WRITE) pte |= (RV_PTE_W | RV_PTE_D);
    if (flags & VMM_FLAG_EXEC)  pte |= RV_PTE_X;
    if (flags & VMM_FLAG_USER)  pte |= RV_PTE_U;
    return pte;
}

// Invalidates cached TLB translations for one virtual address across all ASIDs.
static inline void tlb_flush_page(UINT64 virt) {
    __asm__ __volatile__("sfence.vma %0, zero" : : "r"(virt) : "memory");
}

// Invalidates all TLB entries for all virtual addresses and ASIDs.
static inline void tlb_flush_all(void) {
    __asm__ __volatile__("sfence.vma zero, zero" : : : "memory");
}


// ==============================================================================
// 3. PAGE-TABLE ALLOCATION, Sv39/Sv48 NAVIGATION, AND SPLITTING
// ==============================================================================

// Follows table[idx] to its child table (via HHDM), allocating a fresh zeroed
// 4 KiB table if invalid. Returns NULL if the entry is already a leaf mapping
// (gigapage/megapage) or if PMM is out of memory.
static UINT64* get_or_alloc_table(UINT64* table, UINT64 idx) {
    UINT64 pte = table[idx];
    if ((pte & RV_PTE_V) == 0) {
        UINT64 next_phys = pmm_alloc_page_zero();
        if (next_phys == 0) return 0;
        // Order the zeroing stores before linking the new child table.
        if (g_active) {
            __asm__ __volatile__("fence w, w" : : : "memory");
        }
        pte = RV_PTE_FROM_ADDR(next_phys) | RV_PTE_V;
        table[idx] = pte;
    } else if (RV_IS_LEAF(pte)) {
        return 0;
    }
    return (UINT64*)(g_hhdm_offset + RV_ADDR_FROM_PTE(pte));
}

// Returns the L2 table covering 'virt'. In Sv39, the root IS L2; in Sv48,
// steps through root L3 using bits [47:39] (allocating L2 if 'alloc' is set).
static UINT64* get_l2_table(UINT64 virt, int alloc) {
    UINT64* root = (UINT64*)(g_hhdm_offset + g_root_phys);
    if (g_satp_mode == RV_SATP_SV39) {
        return root;
    }

    UINT64 l3_idx = (virt >> 39) & 0x1FFULL;
    if (alloc) {
        return get_or_alloc_table(root, l3_idx);
    }
    if ((root[l3_idx] & RV_PTE_V) == 0 || RV_IS_LEAF(root[l3_idx])) {
        return 0;
    }
    return (UINT64*)(g_hhdm_offset + RV_ADDR_FROM_PTE(root[l3_idx]));
}

// Splits a 2 MiB L1 megapage leaf into a 512-entry L0 table of 4 KiB pages
// preserving the original flag bits [9:0], enabling fine-grained overrides.
static int split_2mb_l1_entry(UINT64* l1, UINT64 l1_idx) {
    UINT64 old_pte   = l1[l1_idx];
    UINT64 base_phys = RV_ADDR_FROM_PTE(old_pte);
    UINT64 attrs     = old_pte & 0x3FFULL;

    UINT64 l0_phys = pmm_alloc_page_zero();
    if (l0_phys == 0) return 0;

    UINT64* l0 = (UINT64*)(g_hhdm_offset + l0_phys);
    for (UINT64 i = 0; i < 512ULL; i++) {
        l0[i] = RV_PTE_FROM_ADDR(base_phys + (i * PAGE_SIZE)) | attrs;
    }
    // Ensure all 512 L0 stores complete before linking the new table into L1.
    __asm__ __volatile__("fence w, w" : : : "memory");
    l1[l1_idx] = RV_PTE_FROM_ADDR(l0_phys) | RV_PTE_V;
    return 1;
}


// ==============================================================================
// 4. BACKEND INITIALIZATION AND MAPPING PRIMITIVES
// ==============================================================================
// Level index bit slices (9 bits = 512 entries per 4 KiB table):
//   L3 (Sv48 only) = [47:39], L2 = [38:30], L1 = [29:21], L0 = [20:12].

// Inspects the bootloader's active satp.MODE (accepting Sv39 or Sv48) and
// allocates a fresh zeroed root table without switching away from boot tables.
void vmm_arch_init(UINT64 hhdm_offset) {
    UINT64 satp;
    __asm__ __volatile__("csrr %0, satp" : "=r"(satp));
    UINT64 mode = satp >> 60;

    if (mode == RV_SATP_SV39) {
        g_satp_mode = RV_SATP_SV39;
        g_top_level = 2;
    } else if (mode == RV_SATP_SV48) {
        g_satp_mode = RV_SATP_SV48;
        g_top_level = 3;
    } else {
        PANIC("VMM (RISC-V): unsupported satp mode %llu (expected Sv39=8 or Sv48=9)",
              (unsigned long long)mode);
    }

    g_hhdm_offset = hhdm_offset;
    g_active = 0;

    g_root_phys = pmm_alloc_page_zero();
    if (g_root_phys == 0) {
        PANIC("VMM (RISC-V): cannot allocate root page table");
    }
}

// Maps QEMU 'virt' CLINT timer MMIO pages, PLIC (Hart 0 S-mode), and NS16550A UART0:
//   0x02004000 -> CLINT mtimecmp0 (hart 0 compare register)
//   0x0200B000 -> CLINT mtime     (at offset +0xFF8 inside this page)
//   0x0C000000 -> PLIC interrupt priority registers
//   0x0C002000 -> PLIC context 1 (hart 0 S-mode) enable bits (+0x80)
//   0x0C201000 -> PLIC context 1 threshold (+0x00) & claim/complete (+0x04)
//   0x10000000 -> NS16550A UART0
void vmm_arch_map_platform_mmio(void) {
    static const UINT64 pages[] = {
        0x02004000ULL,
        0x0200B000ULL,
        0x0C000000ULL,
        0x0C002000ULL,
        0x0C201000ULL,
        0x10000000ULL
    };
    for (UINT32 i = 0; i < sizeof(pages) / sizeof(pages[0]); i++) {
        if (!vmm_arch_map_4kb(g_hhdm_offset + pages[i], pages[i],
                              VMM_FLAG_WRITE | VMM_FLAG_DEVICE)) {
            PANIC("VMM: cannot map MMIO page 0x%llx", (unsigned long long)pages[i]);
        }
    }
}

// Maps one 4 KiB leaf page at 'virt' -> 'phys' inside L0, splitting an
// existing 2 MiB L1 megapage first if necessary.
int vmm_arch_map_4kb(UINT64 virt, UINT64 phys, UINT64 flags) {
    if (!is_canonical_va(virt)) return 0;

    UINT64 l2_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l0_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l2 = get_l2_table(virt, 1);
    if (!l2) return 0;
    UINT64* l1 = get_or_alloc_table(l2, l2_idx);
    if (!l1) return 0;

    // Split a covering 2 MiB megapage before overriding a single 4 KiB slice.
    if ((l1[l1_idx] & RV_PTE_V) && RV_IS_LEAF(l1[l1_idx])) {
        if (!split_2mb_l1_entry(l1, l1_idx)) return 0;
        if (g_active) tlb_flush_all();
    }
    UINT64* l0 = get_or_alloc_table(l1, l1_idx);
    if (!l0) return 0;

    l0[l0_idx] = RV_PTE_FROM_ADDR(phys) | flags_to_pte(flags);
    if (g_active) tlb_flush_page(virt);
    return 1;
}

// Maps a 2 MiB-aligned region using a single L1 megapage leaf. If an L0 table
// already occupies that slot, fills all 512 4 KiB leaf entries instead.
int vmm_arch_map_2mb(UINT64 virt, UINT64 phys, UINT64 flags) {
    if (!is_canonical_va(virt)) return 0;
    if (((virt | phys) & (VMM_PAGE_2MB - 1ULL)) != 0) return 0;

    UINT64 l2_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 21) & 0x1FFULL;

    UINT64* l2 = get_l2_table(virt, 1);
    if (!l2) return 0;
    UINT64* l1 = get_or_alloc_table(l2, l2_idx);
    if (!l1) return 0;

    if ((l1[l1_idx] & RV_PTE_V) && !RV_IS_LEAF(l1[l1_idx])) {
        for (UINT64 i = 0; i < 512ULL; i++) {
            if (!vmm_arch_map_4kb(virt + (i * PAGE_SIZE), phys + (i * PAGE_SIZE), flags)) {
                return 0;
            }
        }
        return 1;
    }

    l1[l1_idx] = RV_PTE_FROM_ADDR(phys) | flags_to_pte(flags);
    if (g_active) tlb_flush_all();
    return 1;
}

// Unmaps one 4 KiB leaf entry (splitting a 2 MiB megapage first if needed),
// flushes TLB (full flush if a 2 MiB block was split), and returns old phys.
UINT64 vmm_arch_unmap_4kb(UINT64 virt) {
    if (!is_canonical_va(virt)) return 0;

    UINT64 l2_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l0_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l2 = get_l2_table(virt, 0);
    if (!l2) return 0;
    if ((l2[l2_idx] & RV_PTE_V) == 0 || RV_IS_LEAF(l2[l2_idx])) return 0;
    UINT64* l1 = (UINT64*)(g_hhdm_offset + RV_ADDR_FROM_PTE(l2[l2_idx]));
    if ((l1[l1_idx] & RV_PTE_V) == 0) return 0;

    int did_split = 0;
    if (RV_IS_LEAF(l1[l1_idx])) {
        if (!split_2mb_l1_entry(l1, l1_idx)) return 0;
        did_split = 1;
    }

    UINT64* l0 = (UINT64*)(g_hhdm_offset + RV_ADDR_FROM_PTE(l1[l1_idx]));
    UINT64 old = l0[l0_idx];
    if ((old & RV_PTE_V) == 0 || !RV_IS_LEAF(old)) {
        if (did_split && g_active) tlb_flush_all();
        return 0;
    }

    l0[l0_idx] = 0ULL;
    if (g_active) {
        if (did_split) {
            tlb_flush_all();
        } else {
            tlb_flush_page(virt);
        }
    }
    return RV_ADDR_FROM_PTE(old);
}

// Walks the page table generically from g_top_level (L2 or L3) down to L0,
// resolving any leaf size (1 GiB, 2 MiB, or 4 KiB) via the level's offset mask.
UINT64 vmm_arch_virt_to_phys(UINT64 virt) {
    if (!is_canonical_va(virt)) return 0;

    UINT64* table = (UINT64*)(g_hhdm_offset + g_root_phys);
    for (int level = g_top_level; level >= 0; level--) {
        UINT64 shift = 12ULL + ((UINT64)level * 9ULL);
        UINT64 idx   = (virt >> shift) & 0x1FFULL;
        UINT64 pte   = table[idx];
        if ((pte & RV_PTE_V) == 0) return 0;

        if (RV_IS_LEAF(pte)) {
            UINT64 mask = (1ULL << shift) - 1ULL;
            return (RV_ADDR_FROM_PTE(pte) & ~mask) | (virt & mask);
        }
        if (level == 0) return 0;
        table = (UINT64*)(g_hhdm_offset + RV_ADDR_FROM_PTE(pte));
    }
    return 0;
}


// ==============================================================================
// 5. PAGING ACTIVATION AND DIAGNOSTICS
// ==============================================================================

// Activates the new root page table via satp (MODE in bits [63:60], ASID = 0,
// root PPN in bits [43:0]). Surrounding sfence.vma barriers order table writes
// before the switch and discard stale bootloader TLB entries right after.
void vmm_arch_switch(void) {
    UINT64 satp = (g_satp_mode << 60) | (g_root_phys >> 12);
    __asm__ __volatile__(
        "sfence.vma zero, zero\n\t"
        "csrw satp, %0\n\t"
        "sfence.vma zero, zero"
        :
        : "r"(satp)
        : "memory"
    );
    g_active = 1;
}

UINT64 vmm_arch_get_root_phys(void) { return g_root_phys; }
const char* vmm_arch_mode_name(void) {
    return (g_satp_mode == RV_SATP_SV48) ? "RISC-V 64 Sv48" : "RISC-V 64 Sv39";
}

// ==============================================================================
// 6. ISOLATED USER ADDRESS SPACES (LOWER HALF root[0..255], Sv39/Sv48)
// ==============================================================================

static UINT64* get_l2_table_for(UINT64 root_phys, UINT64 virt, int alloc) {
    UINT64* root = (UINT64*)(g_hhdm_offset + root_phys);
    if (g_satp_mode == RV_SATP_SV39) {
        return root;
    }

    UINT64 l3_idx = (virt >> 39) & 0x1FFULL;
    if (alloc) {
        return get_or_alloc_table(root, l3_idx);
    }
    if ((root[l3_idx] & RV_PTE_V) == 0ULL || RV_IS_LEAF(root[l3_idx])) {
        return 0;
    }
    return (UINT64*)(g_hhdm_offset + RV_ADDR_FROM_PTE(root[l3_idx]));
}

static void free_user_table_rv(UINT64 table_phys, int level, int is_root) {
    UINT64* table = (UINT64*)(g_hhdm_offset + table_phys);
    UINT64  limit = is_root ? 256ULL : 512ULL;

    for (UINT64 i = 0; i < limit; i++) {
        UINT64 pte = table[i];
        if ((pte & RV_PTE_V) == 0ULL) continue;

        UINT64 child_phys = RV_ADDR_FROM_PTE(pte);
        if (RV_IS_LEAF(pte)) {
            if (child_phys != 0ULL) pmm_free_page(child_phys);
        } else if (level > 0) {
            free_user_table_rv(child_phys, level - 1, 0);
        }
        table[i] = 0ULL;
    }
    pmm_free_page(table_phys);
}

UINT64 vmm_arch_user_create(void) {
    UINT64 user_root_phys = pmm_alloc_page_zero();
    if (user_root_phys == 0ULL) return 0ULL;

    // Share upper-half kernel slots root[256..511] in both Sv39 and Sv48.
    UINT64* k_root = (UINT64*)(g_hhdm_offset + g_root_phys);
    UINT64* u_root = (UINT64*)(g_hhdm_offset + user_root_phys);
    for (UINT64 i = 256ULL; i < 512ULL; i++) {
        u_root[i] = k_root[i];
    }
    return user_root_phys;
}

void vmm_arch_user_destroy(UINT64 user_root) {
    if (user_root == 0ULL || user_root == g_root_phys) return;
    free_user_table_rv(user_root, g_top_level, 1);
}

int vmm_arch_user_map_4kb(UINT64 user_root, UINT64 virt, UINT64 phys, UINT64 flags) {
    if (user_root == 0ULL || user_root == g_root_phys) return 0;

    UINT64 user_limit = (g_satp_mode == RV_SATP_SV48) ? (1ULL << 47) : (1ULL << 38);
    if (virt >= user_limit) return 0;
    if (((virt | phys) & (PAGE_SIZE - 1ULL)) != 0ULL) return 0;

    UINT64 l2_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l0_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l2 = get_l2_table_for(user_root, virt, 1);
    if (!l2) return 0;
    UINT64* l1 = get_or_alloc_table(l2, l2_idx);
    if (!l1) return 0;
    if ((l1[l1_idx] & RV_PTE_V) && RV_IS_LEAF(l1[l1_idx])) return 0;
    UINT64* l0 = get_or_alloc_table(l1, l1_idx);
    if (!l0) return 0;

    l0[l0_idx] = RV_PTE_FROM_ADDR(phys) | flags_to_pte(flags | VMM_FLAG_USER);

    if (flags & VMM_FLAG_EXEC) {
        __asm__ __volatile__("fence.i" : : : "memory");
    }

    UINT64 cur_satp;
    __asm__ __volatile__("csrr %0, satp" : "=r"(cur_satp));
    if (g_active && (cur_satp & 0x0FFFFFFFFFFFULL) == (user_root >> 12)) {
        tlb_flush_page(virt);
    }
    return 1;
}

static int user_walk(UINT64 user_root, UINT64 virt,
                     UINT64* out_phys, int* out_writable, UINT64** leaf) {
    if (user_root == 0ULL) return 0;
    UINT64 user_limit = (g_satp_mode == RV_SATP_SV48) ? (1ULL << 47) : (1ULL << 38);
    if (virt >= user_limit) return 0;

    UINT64* table = (UINT64*)(g_hhdm_offset + user_root);
    for (int level = g_top_level; level >= 0; level--) {
        UINT64 shift = 12ULL + ((UINT64)level * 9ULL);
        UINT64 idx   = (virt >> shift) & 0x1FFULL;
        UINT64 pte   = table[idx];
        if ((pte & RV_PTE_V) == 0ULL) return 0;

        if (RV_IS_LEAF(pte)) {
            if ((pte & (RV_PTE_U | RV_PTE_R)) != (RV_PTE_U | RV_PTE_R)) {
                return 0;
            }
            UINT64 mask = (1ULL << shift) - 1ULL;
            if (leaf && level != 0) return 0;
            if (leaf) *leaf = &table[idx];
            if (out_phys) {
                *out_phys = (RV_ADDR_FROM_PTE(pte) & ~mask) | (virt & mask);
            }
            if (out_writable) {
                *out_writable = ((pte & RV_PTE_W) != 0ULL) ? 1 : 0;
            }
            return 1;
        }
        if (level == 0) return 0;
        table = (UINT64*)(g_hhdm_offset + RV_ADDR_FROM_PTE(pte));
    }
    return 0;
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
    if (g_active) tlb_flush_page(virt);
    return phys;
}

void vmm_arch_activate_user(UINT64 user_root) {
    UINT64 target_root = (user_root != 0ULL) ? user_root : g_root_phys;
    UINT64 target_satp = (g_satp_mode << 60) | (target_root >> 12);
    UINT64 cur_satp;
    __asm__ __volatile__("csrr %0, satp" : "=r"(cur_satp));
    if (cur_satp != target_satp) {
        __asm__ __volatile__(
            "sfence.vma zero, zero\n\t"
            "csrw satp, %0\n\t"
            "sfence.vma zero, zero"
            :
            : "r"(target_satp)
            : "memory"
        );
    }
}
