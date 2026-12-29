// File: ./src/kernel/arch/aarch64/vmm_aarch64.c
// ==============================================================================
// jOS AArch64 VMM Backend Implementation
// Target:      AArch64 (ARMv8-A EL1, 4-Level 4 KiB Granule, 48-bit VA)
// Description: Implements the vmm_arch.h page-table interface for TTBR1_EL1
//              (higher-half kernel space 0xFFFF000000000000..0xFFFFFFFFFFFFFFFF).
//              Configures MAIR_EL1 memory attributes, supports 2 MiB block
//              splitting into 4 KiB pages, and disables TTBR0_EL1 (EPD0=1) on
//              switch to drop the bootloader's temporary identity map.
// ==============================================================================

#include <mm/vmm.h>
#include <mm/vmm_arch.h>
#include <mm/pmm.h>
#include <lib/panic.h>


// ==============================================================================
// 0. AARCH64 DESCRIPTOR BIT DEFINITIONS & MEMORY ATTRIBUTES
// ==============================================================================
// Descriptor type bits [1:0] depend on level:
//   - 0b00: Invalid (unmapped -> Translation Fault).
//   - 0b01: Block descriptor at L1 (1 GiB) or L2 (2 MiB); invalid at L3.
//   - 0b11: Table pointer at L0/L1/L2, OR 4 KiB page leaf descriptor at L3.

// Bit 0: entry is present/valid.
#define AA64_PTE_VALID      (1ULL << 0)

// Bit 1: table descriptor (L0..L2) or 4 KiB page descriptor (L3).
#define AA64_PTE_TABLE      (1ULL << 1)

// Bits [4:2]: AttrIndx selecting one of the 8 byte slots inside MAIR_EL1.
#define AA64_PTE_ATTR(idx)  (((UINT64)(idx) & 7ULL) << 2)

// Bits [7:6]: Access Permissions (AP[2:1]) for EL1 (kernel) vs. EL0 (user).
#define AA64_PTE_AP_RW_EL1  (0ULL << 6) // EL1 Read/Write, EL0 No Access
#define AA64_PTE_AP_RW_ALL  (1ULL << 6) // EL1 Read/Write, EL0 Read/Write
#define AA64_PTE_AP_RO_EL1  (2ULL << 6) // EL1 Read-Only,  EL0 No Access
#define AA64_PTE_AP_RO_ALL  (3ULL << 6) // EL1 Read-Only,  EL0 Read-Only

// Bits [9:8]: Shareability domain across cores (SH[1:0]).
#define AA64_PTE_SH_NONE    (0ULL << 8) // Non-shareable (used for Device MMIO)
#define AA64_PTE_SH_INNER   (3ULL << 8) // Inner Shareable (coherent across cores)

// Bit 10: Access Flag — preset to 1 so hardware won't fault on first access.
#define AA64_PTE_AF         (1ULL << 10)

// Bit 53: Privileged Execute-Never (blocks instruction fetch from EL1).
#define AA64_PTE_PXN        (1ULL << 53)

// Bit 54: Unprivileged Execute-Never (blocks instruction fetch from EL0).
#define AA64_PTE_UXN        (1ULL << 54)

// Physical output address masks (bits [47:12], [47:21], and [47:30]).
#define AA64_ADDR_MASK      0x0000FFFFFFFFF000ULL
#define AA64_BLK2M_MASK     0x0000FFFFFFE00000ULL
#define AA64_BLK1G_MASK     0x0000FFFFC0000000ULL

// MAIR_EL1 attribute table (one byte per slot, indexed by AA64_PTE_ATTR(idx)):
//   Attr0 (0x00) = Device-nGnRnE (strict uncached ordering for MMIO peripherals)
//   Attr1 (0xFF) = Normal Write-Back, Inner/Outer RW-Allocate (fast RAM)
//   Attr2 (0x44) = Normal Non-Cacheable (prevents stale lines for framebuffers)
#define AA64_MAIR_VALUE     0x000000000044FF00ULL // 0=Device-nGnRnE, 1=Normal WB, 2=Normal NC


// ==============================================================================
// 1. INTERNAL BACKEND STATE
// ==============================================================================

// Cached HHDM base offset used to access page-table frames in RAM.
static UINT64 g_hhdm_offset = 0;

// Physical address of the new L0 root page table loaded into TTBR1_EL1.
static UINT64 g_ttbr1_phys  = 0;

// Tracks whether vmm_arch_switch() has activated our tables (gates TLB flushes).
static int    g_active      = 0;

// Cached TCR_EL1 value (EPD0=1 base)
static UINT64 g_tcr_val          = 0ULL; 

// Active TTBR0_EL1 root (0 = disabled)
static UINT64 g_active_user_root = 0ULL; 

// ==============================================================================
// 2. TLB INVALIDATION AND ATTRIBUTE HELPERS
// ==============================================================================

// Invalidates one 4 KiB translation across all inner-shareable cores:
//   dsb ishst    -> ensure the new PTE store is visible to table walkers first.
//   tlbi vaae1is -> invalidate VA across all ASIDs at EL1 (arg is VA >> 12).
//   dsb ish      -> wait for TLB invalidation to finish on every core.
//   isb          -> flush pipeline so upcoming instructions use the new mapping.
static inline void tlb_flush_page(UINT64 virt) {
    UINT64 arg = (virt >> 12) & 0x00000FFFFFFFFFFFULL;
    __asm__ __volatile__(
        "dsb ishst\n\t"
        "tlbi vaae1is, %0\n\t"
        "dsb ish\n\t"
        "isb"
        :
        : "r"(arg)
        : "memory"
    );
}

// Invalidates all EL1 TLB entries on the current core (used after block splits
// or large 2 MiB updates).
static inline void tlb_flush_all(void) {
    __asm__ __volatile__(
        "dsb ishst\n\t"
        "tlbi vmalle1\n\t"
        "dsb ish\n\t"
        "isb"
        :
        :
        : "memory"
    );
}

// Translates portable VMM_FLAG_* bits into native ARMv8-A descriptor attributes.
static UINT64 flags_to_attrs(UINT64 flags) {
    // Select caching/ordering behavior from MAIR_EL1.
    UINT64 attr;
    if (flags & VMM_FLAG_DEVICE) {
        attr = AA64_PTE_ATTR(0) | AA64_PTE_SH_NONE;
    } else if (flags & VMM_FLAG_FB) {
        attr = AA64_PTE_ATTR(2) | AA64_PTE_SH_INNER;
    } else {
        attr = AA64_PTE_ATTR(1) | AA64_PTE_SH_INNER;
    }

    // Select read/write access permissions for EL0 (user) vs. EL1 (kernel).
    UINT64 ap;
    if (flags & VMM_FLAG_USER) {
        ap = (flags & VMM_FLAG_WRITE) ? AA64_PTE_AP_RW_ALL : AA64_PTE_AP_RO_ALL;
    } else {
        ap = (flags & VMM_FLAG_WRITE) ? AA64_PTE_AP_RW_EL1 : AA64_PTE_AP_RO_EL1;
    }

    // Enforce execute isolation: non-exec pages block both modes; user-exec
    // pages still set PXN so the kernel can never execute user-supplied code.
    UINT64 xn;
    if ((flags & VMM_FLAG_EXEC) == 0) {
        xn = AA64_PTE_PXN | AA64_PTE_UXN;
    } else if (flags & VMM_FLAG_USER) {
        xn = AA64_PTE_PXN;
    } else {
        xn = AA64_PTE_UXN;
    }

    return attr | ap | AA64_PTE_AF | xn;
}


// ==============================================================================
// 3. PAGE-TABLE ALLOCATION AND HUGE-PAGE SPLITTING
// ==============================================================================

// Follows table[idx] to its child table (via HHDM), allocating a fresh zeroed
// 4 KiB table if invalid (0b00). Returns NULL if the slot holds a block (0b01)
// or if PMM runs out of memory.
static UINT64* get_or_alloc_table(UINT64* table, UINT64 idx) {
    UINT64 entry = table[idx];
    if ((entry & 3ULL) == 0ULL) {
        UINT64 next_phys = pmm_alloc_page_zero();
        if (next_phys == 0) return 0;
        // Order the zeroing stores before linking the new child table.
        if (g_active) {
            __asm__ __volatile__("dsb ishst" : : : "memory");
        }
        entry = next_phys | AA64_PTE_VALID | AA64_PTE_TABLE;
        table[idx] = entry;
    } else if ((entry & 3ULL) != 3ULL) {
        return 0;
    }
    return (UINT64*)(g_hhdm_offset + (entry & AA64_ADDR_MASK));
}

// Replaces a 2 MiB L2 block descriptor (0b01) with a 512-entry L3 page table
// (0b11) covering the exact same physical memory and attributes, allowing one
// individual 4 KiB page inside it to be remapped or unmapped cleanly.
static int split_2mb_l2_entry(UINT64* l2, UINT64 l2_idx) {
    UINT64 old_desc  = l2[l2_idx];
    UINT64 base_phys = old_desc & AA64_BLK2M_MASK;
    UINT64 attrs     = old_desc & ~(AA64_BLK2M_MASK | 3ULL);

    UINT64 l3_phys = pmm_alloc_page_zero();
    if (l3_phys == 0) return 0;

    UINT64* l3 = (UINT64*)(g_hhdm_offset + l3_phys);
    for (UINT64 i = 0; i < 512ULL; i++) {
        l3[i] = (base_phys + (i * PAGE_SIZE)) | attrs | AA64_PTE_VALID | AA64_PTE_TABLE;
    }
    // Ensure all 512 L3 entries are visible to hardware table walkers before
    // replacing the L2 block descriptor with the new L3 table pointer.
    __asm__ __volatile__("dsb ishst" : : : "memory");
    l2[l2_idx] = l3_phys | AA64_PTE_VALID | AA64_PTE_TABLE;
    return 1;
}


// ==============================================================================
// 4. BACKEND INITIALIZATION AND MAPPING PRIMITIVES
// ==============================================================================
// With a 4 KiB granule and 48-bit virtual addresses, each level consumes 9 bits
// (512 entries per table): L0=[47:39], L1=[38:30], L2=[29:21], L3=[20:12].

// Allocates an empty L0 root table for TTBR1_EL1 without switching yet.
void vmm_arch_init(UINT64 hhdm_offset) {
    g_hhdm_offset = hhdm_offset;
    g_active = 0;

    g_ttbr1_phys = pmm_alloc_page_zero();
    if (g_ttbr1_phys == 0) {
        PANIC("VMM (AArch64): cannot allocate root TTBR1 table");
    }
}

// Maps QEMU 'virt' GICv2 MMIO pages and PrimeCell PL011 UART0 as strongly
// ordered Device-nGnRnE memory so serial output and IRQs work after VMM switch:
//   0x08000000 -> GICv2 Distributor (GICD)
//   0x08010000 -> GICv2 CPU Interface (GICC)
//   0x09000000 -> PL011 UART0
void vmm_arch_map_platform_mmio(void) {
    static const UINT64 pages[] = {
        0x08000000ULL,
        0x08010000ULL,
        0x09000000ULL
    };
    for (UINT32 i = 0; i < sizeof(pages) / sizeof(pages[0]); i++) {
        if (!vmm_arch_map_4kb(g_hhdm_offset + pages[i], pages[i],
                              VMM_FLAG_WRITE | VMM_FLAG_DEVICE)) {
            PANIC("VMM: cannot map MMIO page 0x%llx", (unsigned long long)pages[i]);
        }
    }
}

// Maps a single 4 KiB page inside TTBR1's upper 48-bit address half.
int vmm_arch_map_4kb(UINT64 virt, UINT64 phys, UINT64 flags) {
    // Reject addresses outside TTBR1_EL1's canonical range (T1SZ = 16).
    if (virt < 0xFFFF000000000000ULL) return 0;

    UINT64 l0_idx = (virt >> 39) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l2_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l3_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l0 = (UINT64*)(g_hhdm_offset + g_ttbr1_phys);
    UINT64* l1 = get_or_alloc_table(l0, l0_idx);
    if (!l1) return 0;
    UINT64* l2 = get_or_alloc_table(l1, l1_idx);
    if (!l2) return 0;

    // Split an existing 2 MiB block entry before installing a 4 KiB override.
    if ((l2[l2_idx] & 3ULL) == 1ULL) {
        if (!split_2mb_l2_entry(l2, l2_idx)) return 0;
        if (g_active) tlb_flush_all();
    }
    UINT64* l3 = get_or_alloc_table(l2, l2_idx);
    if (!l3) return 0;

    // Note: L3 page leaf descriptors require bits [1:0] == 0b11 (VALID | TABLE).
    l3[l3_idx] = (phys & AA64_ADDR_MASK) | flags_to_attrs(flags) | AA64_PTE_VALID | AA64_PTE_TABLE;
    if (g_active) tlb_flush_page(virt);
    return 1;
}

// Maps a 2 MiB-aligned block using a single L2 block descriptor (bits [1:0] = 0b01).
// If an L3 table already occupies that slot, populates all 512 leaf entries instead.
int vmm_arch_map_2mb(UINT64 virt, UINT64 phys, UINT64 flags) {
    if (virt < 0xFFFF000000000000ULL) return 0;
    if (((virt | phys) & (VMM_PAGE_2MB - 1ULL)) != 0) return 0;

    UINT64 l0_idx = (virt >> 39) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l2_idx = (virt >> 21) & 0x1FFULL;

    UINT64* l0 = (UINT64*)(g_hhdm_offset + g_ttbr1_phys);
    UINT64* l1 = get_or_alloc_table(l0, l0_idx);
    if (!l1) return 0;
    UINT64* l2 = get_or_alloc_table(l1, l1_idx);
    if (!l2) return 0;

    if ((l2[l2_idx] & 3ULL) == 3ULL) {
        for (UINT64 i = 0; i < 512ULL; i++) {
            if (!vmm_arch_map_4kb(virt + (i * PAGE_SIZE), phys + (i * PAGE_SIZE), flags)) {
                return 0;
            }
        }
        return 1;
    }

    l2[l2_idx] = (phys & AA64_BLK2M_MASK) | flags_to_attrs(flags) | AA64_PTE_VALID;
    if (g_active) tlb_flush_all();
    return 1;
}

// Unmaps one 4 KiB leaf page (splitting a 2 MiB block first if needed), flushes
// the TLB (full flush if a 2 MiB block was split), and returns the old phys address.
UINT64 vmm_arch_unmap_4kb(UINT64 virt) {
    if (virt < 0xFFFF000000000000ULL) return 0;

    UINT64 l0_idx = (virt >> 39) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l2_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l3_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l0 = (UINT64*)(g_hhdm_offset + g_ttbr1_phys);
    if ((l0[l0_idx] & 3ULL) != 3ULL) return 0;
    UINT64* l1 = (UINT64*)(g_hhdm_offset + (l0[l0_idx] & AA64_ADDR_MASK));
    if ((l1[l1_idx] & 3ULL) != 3ULL) return 0;
    UINT64* l2 = (UINT64*)(g_hhdm_offset + (l1[l1_idx] & AA64_ADDR_MASK));
    if ((l2[l2_idx] & 3ULL) == 0ULL) return 0;

    int did_split = 0;
    if ((l2[l2_idx] & 3ULL) == 1ULL) {
        if (!split_2mb_l2_entry(l2, l2_idx)) return 0;
        did_split = 1;
    }

    UINT64* l3 = (UINT64*)(g_hhdm_offset + (l2[l2_idx] & AA64_ADDR_MASK));
    UINT64 old = l3[l3_idx];
    if ((old & 3ULL) != 3ULL) {
        if (did_split && g_active) tlb_flush_all();
        return 0;
    }

    l3[l3_idx] = 0ULL;
    if (g_active) {
        if (did_split) {
            tlb_flush_all();
        } else {
            tlb_flush_page(virt);
        }
    }
    return old & AA64_ADDR_MASK;
}

// Walks L0 -> L3 in software to resolve a TTBR1 virtual address to its backing
// physical address, handling 1 GiB (L1), 2 MiB (L2), and 4 KiB (L3) leaf sizes.
UINT64 vmm_arch_virt_to_phys(UINT64 virt) {
    if (virt < 0xFFFF000000000000ULL) return 0;

    UINT64 l0_idx = (virt >> 39) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l2_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l3_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l0 = (UINT64*)(g_hhdm_offset + g_ttbr1_phys);
    if ((l0[l0_idx] & 3ULL) != 3ULL) return 0;

    UINT64* l1 = (UINT64*)(g_hhdm_offset + (l0[l0_idx] & AA64_ADDR_MASK));
    UINT64 d1 = l1[l1_idx];
    if ((d1 & AA64_PTE_VALID) == 0) return 0;
    if ((d1 & 3ULL) == 1ULL) return (d1 & AA64_BLK1G_MASK) | (virt & 0x3FFFFFFFULL);

    UINT64* l2 = (UINT64*)(g_hhdm_offset + (d1 & AA64_ADDR_MASK));
    UINT64 d2 = l2[l2_idx];
    if ((d2 & AA64_PTE_VALID) == 0) return 0;
    if ((d2 & 3ULL) == 1ULL) return (d2 & AA64_BLK2M_MASK) | (virt & 0x1FFFFFULL);

    UINT64* l3 = (UINT64*)(g_hhdm_offset + (d2 & AA64_ADDR_MASK));
    UINT64 d3 = l3[l3_idx];
    if ((d3 & 3ULL) != 3ULL) return 0;
    return (d3 & AA64_ADDR_MASK) | (virt & 0xFFFULL);
}


// ==============================================================================
// 5. PAGING ACTIVATION AND DIAGNOSTICS
// ==============================================================================

// Programs MAIR_EL1, TCR_EL1, and TTBR0/TTBR1 to activate our higher-half page
// tables and immediately disable low-half TTBR0 identity translations (EPD0=1).
void vmm_arch_switch(void) {
    // Query hardware physical address range (PARange = bits [3:0]) and clamp
    // IPS to 5 (48-bit physical addressing) to match our descriptor masks.
    UINT64 mmfr0;
    __asm__ __volatile__("mrs %0, id_aa64mmfr0_el1" : "=r"(mmfr0));
    UINT64 ips = mmfr0 & 0xFULL;
    if (ips > 5ULL) ips = 5ULL;

    // Note: TG0 and TG1 use different ARM encodings for 4 KiB (0 vs. 2).
    UINT64 tcr = (16ULL << 0)  | // T0SZ = 16 (48-bit VA span for TTBR0)
                 (1ULL  << 7)  | // EPD0 = 1 (disable TTBR0_EL1 walks / drop identity map)
                 (1ULL  << 8)  | // IRGN0 = Inner Write-Back RW-Alloc
                 (1ULL  << 10) | // ORGN0 = Outer Write-Back RW-Alloc
                 (3ULL  << 12) | // SH0 = Inner Shareable
                 (0ULL  << 14) | // TG0 = 4 KiB granule
                 (16ULL << 16) | // T1SZ = 16 (48-bit VA span for TTBR1)
                 (1ULL  << 24) | // IRGN1 = Inner Write-Back RW-Alloc
                 (1ULL  << 26) | // ORGN1 = Outer Write-Back RW-Alloc
                 (3ULL  << 28) | // SH1 = Inner Shareable
                 (2ULL  << 30) | // TG1 = 4 KiB granule
                 (ips   << 32);  // IPS = Intermediate Physical Address Size

    // Push pending table writes, update system registers, clear TTBR0, then
    // synchronize and flush stale bootloader TLB entries.
    __asm__ __volatile__(
        "dsb ishst\n\t"
        "msr mair_el1, %0\n\t"
        "msr tcr_el1, %1\n\t"
        "msr ttbr0_el1, xzr\n\t"
        "msr ttbr1_el1, %2\n\t"
        "isb\n\t"
        "tlbi vmalle1\n\t"
        "dsb ish\n\t"
        "isb"
        :
        : "r"(AA64_MAIR_VALUE), "r"(tcr), "r"(g_ttbr1_phys)
        : "memory"
    );
    g_active           = 1;
    g_tcr_val          = tcr;
    g_active_user_root = 0ULL;
}

UINT64 vmm_arch_get_root_phys(void) { return g_ttbr1_phys; }
const char* vmm_arch_mode_name(void) { return "AArch64 TTBR1 4-Level (EPD0=1, 48-bit)"; }

// ==============================================================================
// 6. ISOLATED USER ADDRESS SPACES (TTBR0_EL1, 48-bit)
// ==============================================================================

static void sync_icache_page_hhdm(UINT64 phys) {
    UINT64 ctr;
    __asm__ __volatile__("mrs %0, ctr_el0" : "=r"(ctr));
    UINT64 dline = 4ULL << ((ctr >> 16) & 0xFULL);
    if (dline < 4ULL || dline > PAGE_SIZE) {
        dline = 64ULL;
    }

    UINT64 start = g_hhdm_offset + phys;
    UINT64 end   = start + PAGE_SIZE;
    for (UINT64 addr = start; addr < end; addr += dline) {
        __asm__ __volatile__("dc cvau, %0" : : "r"(addr) : "memory");
    }
    __asm__ __volatile__(
        "dsb ish\n\t"
        "ic iallu\n\t"
        "dsb ish\n\t"
        "isb"
        :
        :
        : "memory"
    );
}

static void free_user_table_aa64(UINT64 table_phys, int level) {
    UINT64* table = (UINT64*)(g_hhdm_offset + table_phys);
    for (UINT64 i = 0; i < 512ULL; i++) {
        UINT64 desc = table[i];
        if ((desc & AA64_PTE_VALID) == 0ULL) continue;

        UINT64 child_phys = desc & AA64_ADDR_MASK;
        if (level == 3) {
            if ((desc & 3ULL) == 3ULL && child_phys != 0ULL) {
                pmm_free_page(child_phys);
            }
        } else if ((desc & 3ULL) == 3ULL) {
            free_user_table_aa64(child_phys, level + 1);
        }
        table[i] = 0ULL;
    }
    pmm_free_page(table_phys);
}

UINT64 vmm_arch_user_create(void) {
    // TTBR0_EL1 is completely separate from TTBR1_EL1 in hardware, so an
    // empty zeroed L0 table isolates EL0 with nothing copied from the kernel.
    return pmm_alloc_page_zero();
}

void vmm_arch_user_destroy(UINT64 user_root) {
    if (user_root == 0ULL || user_root == g_ttbr1_phys) return;
    free_user_table_aa64(user_root, 0);
}

int vmm_arch_user_map_4kb(UINT64 user_root, UINT64 virt, UINT64 phys, UINT64 flags) {
    if (user_root == 0ULL || user_root == g_ttbr1_phys) return 0;
    if (virt >= 0x0001000000000000ULL) return 0;
    if (((virt | phys) & (PAGE_SIZE - 1ULL)) != 0ULL) return 0;

    UINT64 l0_idx = (virt >> 39) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l2_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l3_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l0 = (UINT64*)(g_hhdm_offset + user_root);
    UINT64* l1 = get_or_alloc_table(l0, l0_idx);
    if (!l1) return 0;
    UINT64* l2 = get_or_alloc_table(l1, l1_idx);
    if (!l2) return 0;
    UINT64* l3 = get_or_alloc_table(l2, l2_idx);
    if (!l3) return 0;

    if (flags & VMM_FLAG_EXEC) {
        sync_icache_page_hhdm(phys);
    }

    l3[l3_idx] = (phys & AA64_ADDR_MASK) |
                 flags_to_attrs(flags | VMM_FLAG_USER) |
                 AA64_PTE_VALID | AA64_PTE_TABLE;

    if (g_active && user_root == g_active_user_root) {
        tlb_flush_page(virt);
    }
    return 1;
}

static int user_walk(UINT64 user_root, UINT64 virt,
                     UINT64* out_phys, int* out_writable, UINT64** leaf) {
    if (user_root == 0ULL || virt >= 0x0001000000000000ULL) return 0;

    UINT64 l0_idx = (virt >> 39) & 0x1FFULL;
    UINT64 l1_idx = (virt >> 30) & 0x1FFULL;
    UINT64 l2_idx = (virt >> 21) & 0x1FFULL;
    UINT64 l3_idx = (virt >> 12) & 0x1FFULL;

    UINT64* l0 = (UINT64*)(g_hhdm_offset + user_root);
    if ((l0[l0_idx] & 3ULL) != 3ULL) return 0;
    UINT64* l1 = (UINT64*)(g_hhdm_offset + (l0[l0_idx] & AA64_ADDR_MASK));
    if ((l1[l1_idx] & 3ULL) != 3ULL) return 0;
    UINT64* l2 = (UINT64*)(g_hhdm_offset + (l1[l1_idx] & AA64_ADDR_MASK));
    if ((l2[l2_idx] & 3ULL) != 3ULL) return 0;
    UINT64* l3 = (UINT64*)(g_hhdm_offset + (l2[l2_idx] & AA64_ADDR_MASK));
    UINT64  d3 = l3[l3_idx];
    if ((d3 & 3ULL) != 3ULL) return 0;

    // ARMv8 AP[2:1] (bits [7:6]): AP[1]==1 grants EL0 access; AP[2]==0 allows write.
    if ((d3 & (1ULL << 6)) == 0ULL) return 0;

    if (leaf) *leaf = &l3[l3_idx];
    if (out_phys) {
        *out_phys = (d3 & AA64_ADDR_MASK) | (virt & 0xFFFULL);
    }
    if (out_writable) {
        *out_writable = ((d3 & (1ULL << 7)) == 0ULL) ? 1 : 0;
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
    if (g_active) tlb_flush_page(virt);
    return phys;
}

void vmm_arch_activate_user(UINT64 user_root) {
    if (!g_active || user_root == g_active_user_root) return;

    if (user_root == 0ULL) {
        // Disable TTBR0 walks first (EPD0=1), then clear TTBR0_EL1.
        UINT64 tcr_off = g_tcr_val | (1ULL << 7);
        __asm__ __volatile__(
            "msr tcr_el1, %0\n\t"
            "isb\n\t"
            "msr ttbr0_el1, xzr\n\t"
            "tlbi vmalle1\n\t"
            "dsb ish\n\t"
            "isb"
            :
            : "r"(tcr_off)
            : "memory"
        );
    } else if (g_active_user_root == 0ULL) {
        // Load TTBR0_EL1 first, then clear EPD0=0 so walks never see TTBR0=0.
        UINT64 tcr_on = g_tcr_val & ~(1ULL << 7);
        __asm__ __volatile__(
            "dsb ishst\n\t"
            "msr ttbr0_el1, %0\n\t"
            "isb\n\t"
            "msr tcr_el1, %1\n\t"
            "isb\n\t"
            "tlbi vmalle1\n\t"
            "dsb ish\n\t"
            "isb"
            :
            : "r"(user_root), "r"(tcr_on)
            : "memory"
        );
    } else {
        __asm__ __volatile__(
            "dsb ishst\n\t"
            "msr ttbr0_el1, %0\n\t"
            "isb\n\t"
            "tlbi vmalle1\n\t"
            "dsb ish\n\t"
            "isb"
            :
            : "r"(user_root)
            : "memory"
        );
    }
    g_active_user_root = user_root;
}
