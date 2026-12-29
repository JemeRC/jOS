// File: ./src/kernel/mm/vmm.c
// ==============================================================================
// jOS Virtual Memory Manager (VMM) Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Orchestrates construction of the kernel's permanent page tables:
//              maps RAM and MMIO into HHDM (using 2 MiB huge pages where aligned),
//              enforces least-privilege permissions per ELF section (.text RX,
//              .rodata RO+NX, .data/.bss RW+NX), allocates a guarded kernel stack,
//              and switches the CPU onto the new address space via vmm_arch_*.
// Note:        Single-core safe via arch_irq_save()/arch_irq_restore().
//              Lock order (for future SMP): kheap -> vmm -> pmm.
// ==============================================================================

#include <mm/vmm.h>
#include <mm/vmm_arch.h>
#include <mm/pmm.h>
#include <arch/cpu.h>
#include <lib/kprintf.h>
#include <lib/panic.h>


// ==============================================================================
// 0. CONSTANTS, LINKER SYMBOLS, AND INTERNAL STATE
// ==============================================================================

// Maximum unsigned 64-bit value used for overflow checks.
#define UINT64_MAX_VAL    0xFFFFFFFFFFFFFFFFULL

// Upper physical limit mapped into HHDM (512 GiB covers QEMU and typical hosts).
#define VMM_MAX_PHYS      (512ULL * 1024ULL * 1024ULL * 1024ULL)

// Cap (4 GiB) avoiding massive page-table bloat for huge reserved firmware holes.
#define VMM_MAX_RSVD_LEN  (4ULL * 1024ULL * 1024ULL * 1024ULL)

// Standard big-endian Flattened Device Tree magic and sanity cap (16 MiB).
#define FDT_MAGIC_BE      0xD00DFEEDU
#define FDT_MAX_SIZE      (16ULL * 1024ULL * 1024ULL)

// Linker-script section boundaries (must be 4 KiB-aligned for strict permissions).
extern char _kernel_start[];
extern char _text_start[];
extern char _text_end[];
extern char _rodata_start[];
extern char _rodata_end[];
extern char _data_start[];
extern char _data_end[];
extern char _kernel_end[];

// Cached HHDM base offset and initialization guard.
static UINT64 g_hhdm_offset = 0;
static int    g_vmm_ready   = 0;


// ==============================================================================
// 1. ALIGNMENT AND MAPPING HELPERS
// ==============================================================================

// Rounds 'v' down/up to a power-of-two boundary 'a'.
static inline UINT64 align_down(UINT64 v, UINT64 a) { return v & ~(a - 1ULL); }
static inline UINT64 align_up(UINT64 v, UINT64 a)   { return (v + (a - 1ULL)) & ~(a - 1ULL); }

// Reads a big-endian 32-bit value safely byte-by-byte (for FDT header parsing).
static UINT32 read_be32(const UINT8* p) {
    return ((UINT32)p[0] << 24) |
           ((UINT32)p[1] << 16) |
           ((UINT32)p[2] << 8)  |
           ((UINT32)p[3]);
}

// Expands [start, start + size) outward to 4 KiB page boundaries. Rejects zero
// sizes and any arithmetic overflow rather than wrapping silently.
static int range_outward(UINT64 start, UINT64 size, UINT64* out_s, UINT64* out_e) {
    if (size == 0) return 0;
    UINT64 s = align_down(start, PAGE_SIZE);
    UINT64 e;
    if (start > (UINT64_MAX_VAL - size)) return 0;
    UINT64 raw_e = start + size;
    if (raw_e > (UINT64_MAX_VAL - (PAGE_SIZE - 1ULL))) return 0;
    e = align_up(raw_e, PAGE_SIZE);
    if (e <= s) return 0;
    *out_s = s;
    *out_e = e;
    return 1;
}

// Identifies memory-map types backed by normal cacheable RAM (safe to map
// without DEVICE/uncached flags so accesses stay fast).
static int is_ram_type(UINT32 type) {
    return type == MEM_USABLE ||
           type == MEM_BOOTLOADER ||
           type == MEM_KERNEL ||
           type == MEM_ACPI_RECLAIM ||
           type == MEM_ACPI_NVS;
}

// Maps [phys_start, phys_start + size) into the HHDM window at (HhdmOffset + phys).
// Uses 2 MiB huge pages wherever alignment and remaining length allow to shrink
// page-table memory usage and TLB misses, falling back to 4 KiB at the edges.
static void map_hhdm_range(UINT64 phys_start, UINT64 size, UINT64 flags) {
    UINT64 s, e;
    if (!range_outward(phys_start, size, &s, &e)) return;
    if (s >= VMM_MAX_PHYS) return;
    if (e > VMM_MAX_PHYS) e = VMM_MAX_PHYS;

    UINT64 cur = s;
    while (cur < e) {
        UINT64 rem = e - cur;
        if (((cur & (VMM_PAGE_2MB - 1ULL)) == 0) && rem >= VMM_PAGE_2MB) {
            if (!vmm_arch_map_2mb(g_hhdm_offset + cur, cur, flags)) {
                PANIC("VMM: failed to map 2 MiB HHDM block at phys=0x%016llx",
                      (unsigned long long)cur);
            }
            cur += VMM_PAGE_2MB;
        } else {
            if (!vmm_arch_map_4kb(g_hhdm_offset + cur, cur, flags)) {
                PANIC("VMM: failed to map 4 KiB HHDM page at phys=0x%016llx",
                      (unsigned long long)cur);
            }
            cur += PAGE_SIZE;
        }
    }
}

// Maps one higher-half kernel ELF section page-by-page with strict permissions.
// Verifies 4 KiB alignment so a misconfigured linker script cannot accidentally
// bleed writable or executable rights across adjacent sections.
static void map_kernel_section(UINT64 v_start, UINT64 v_end,
                               UINT64 k_virt_base, UINT64 k_phys_base,
                               UINT64 flags, const char* name) {
    if (v_end < v_start) {
        PANIC("VMM: invalid section %s bounds", name);
    }
    if (v_end == v_start) return;
    if (((v_start | v_end) & (PAGE_SIZE - 1ULL)) != 0) {
        PANIC("VMM: section %s (0x%016llx..0x%016llx) is not 4 KiB aligned; update linker script!",
              name, (unsigned long long)v_start, (unsigned long long)v_end);
    }

    for (UINT64 v = v_start; v < v_end; v += PAGE_SIZE) {
        UINT64 phys = k_phys_base + (v - k_virt_base);
        if (!vmm_arch_map_4kb(v, phys, flags)) {
            PANIC("VMM: failed to map kernel section %s at virt=0x%016llx",
                  name, (unsigned long long)v);
        }
    }
}

// Reads the total size field from an FDT/DTB header (falling back to one page
// if absent or malformed) so the full blob remains readable after switching tables.
static UINT64 detect_dtb_size(UINT64 dtb_phys) {
    if (dtb_phys == 0 || dtb_phys >= VMM_MAX_PHYS) return 0;
    const UINT8* fdt = (const UINT8*)(g_hhdm_offset + dtb_phys);
    if (read_be32(fdt) == FDT_MAGIC_BE) {
        UINT32 total = read_be32(fdt + 4);
        if (total >= 40U && (UINT64)total <= FDT_MAX_SIZE) {
            return (UINT64)total;
        }
    }
    return PAGE_SIZE;
}


// ==============================================================================
// 2. VMM INITIALIZATION AND ADDRESS-SPACE SWITCH
// ==============================================================================

// Builds a complete replacement page table while still running on the bootloader's
// temporary mappings, then atomically switches hardware paging over to it.
void vmm_init(const BootInfo* boot_info) {
    UINT64 flags = arch_irq_save();

    if (!boot_info || boot_info->MemoryMap.DescriptorCount == 0) {
        PANIC("VMM: invalid BootInfo");
    }

    g_hhdm_offset = boot_info->HhdmOffset;
    UINT64 k_virt_start = (UINT64)(unsigned long)_kernel_start;
    UINT64 k_virt_end   = (UINT64)(unsigned long)_kernel_end;
    UINT64 k_phys_base  = boot_info->KernelPhysicalBase;
    UINT64 k_size       = align_up(k_virt_end - k_virt_start, PAGE_SIZE);

    if (k_virt_end <= k_virt_start) {
        PANIC("VMM: invalid _kernel_start/_kernel_end symbols");
    }

    // Allocate the new root page table via PMM (still writing through old HHDM).
    vmm_arch_init(g_hhdm_offset);

    const MemoryDescriptor* mmap =
        (const MemoryDescriptor*)(g_hhdm_offset + boot_info->MemoryMap.DescriptorsAddress);
    UINT64 count = boot_info->MemoryMap.DescriptorCount;

    // Step 1: Map normal RAM into HHDM (RW+NX). On x86_64, pre-map the first
    // 4 GiB to cover legacy holes, VGA (0xB8000), and low RAM in one sweep.
#if defined(__x86_64__)
    map_hhdm_range(0ULL, 4ULL * 1024ULL * 1024ULL * 1024ULL, VMM_FLAG_WRITE);
#endif
    for (UINT64 i = 0; i < count; i++) {
        if (!is_ram_type(mmap[i].Type) || mmap[i].NumberOfPages == 0) continue;
        if (mmap[i].NumberOfPages > (UINT64_MAX_VAL / PAGE_SIZE)) continue;
        map_hhdm_range(mmap[i].PhysicalStart, mmap[i].NumberOfPages * PAGE_SIZE, VMM_FLAG_WRITE);
    }

    // Step 2: Map bounded MEM_RESERVED ranges as uncached DEVICE memory (on x86_64,
    // regions below 4 GiB were already covered by the pre-map above).
    for (UINT64 i = 0; i < count; i++) {
        if (mmap[i].Type != MEM_RESERVED || mmap[i].NumberOfPages == 0) continue;
        if (mmap[i].NumberOfPages > (UINT64_MAX_VAL / PAGE_SIZE)) continue;
        UINT64 len = mmap[i].NumberOfPages * PAGE_SIZE;
        if (len > VMM_MAX_RSVD_LEN) continue;
#if defined(__x86_64__)
        if ((mmap[i].PhysicalStart + len) <= (4ULL * 1024ULL * 1024ULL * 1024ULL)) continue;
#endif
        map_hhdm_range(mmap[i].PhysicalStart, len, VMM_FLAG_WRITE | VMM_FLAG_DEVICE);
    }

    // Step 3: Map fixed platform peripherals required for early logging (e.g. UARTs).
    vmm_arch_map_platform_mmio();

    // Step 4: Explicitly guarantee HHDM access to the kernel image, BootInfo,
    // MemoryMap descriptors, firmware tables, and active boot stack window
    // (protects against quirky memory maps that omit or misclassify any of them).
    map_hhdm_range(k_phys_base, k_size, VMM_FLAG_WRITE);

    UINT64 bi_virt = (UINT64)(unsigned long)boot_info;
    if (bi_virt >= g_hhdm_offset && bi_virt < k_virt_start) {
        map_hhdm_range(bi_virt - g_hhdm_offset, sizeof(BootInfo), VMM_FLAG_WRITE);
    }
    map_hhdm_range(boot_info->MemoryMap.DescriptorsAddress,
                   count * sizeof(MemoryDescriptor), VMM_FLAG_WRITE);

    if (boot_info->RsdpAddress != 0) {
        map_hhdm_range(boot_info->RsdpAddress, PAGE_SIZE, VMM_FLAG_WRITE);
    }
    UINT64 dtb_size = detect_dtb_size(boot_info->DtbAddress);
    if (dtb_size > 0) {
        map_hhdm_range(boot_info->DtbAddress, dtb_size, VMM_FLAG_WRITE);
    }

    // Keep the current stack mapped across vmm_arch_switch() until kernel.c
    // pivots SP onto the new guarded kernel stack.
    UINT64 cur_sp = (UINT64)(unsigned long)__builtin_frame_address(0);
    if (cur_sp >= g_hhdm_offset && cur_sp < k_virt_start) {
        UINT64 sp_phys = align_down(cur_sp - g_hhdm_offset, PAGE_SIZE);
        UINT64 win_start = (sp_phys >= (64ULL * 1024ULL)) ? (sp_phys - (64ULL * 1024ULL)) : 0ULL;
        map_hhdm_range(win_start, (sp_phys + 16ULL * 1024ULL) - win_start, VMM_FLAG_WRITE);
    }

    // Step 5: Map the linear framebuffer with framebuffer caching attributes (VMM_FLAG_FB).
    if (boot_info->Framebuffer.BaseAddress != 0) {
        UINT64 fb_size = boot_info->Framebuffer.BufferSize;
        if (fb_size == 0) {
            fb_size = (UINT64)boot_info->Framebuffer.Pitch * (UINT64)boot_info->Framebuffer.Height;
        }
        map_hhdm_range(boot_info->Framebuffer.BaseAddress, fb_size, VMM_FLAG_WRITE | VMM_FLAG_FB);
    }

    // Step 6: Map the higher-half kernel ELF with strict least-privilege permissions:
    //   .text      -> Read + Execute (prevents code tampering)
    //   .rodata    -> Read-Only + NX (catches writes to constants/strings)
    //   .data/.bss -> Read + Write + NX (prevents executing injected data)
    map_kernel_section((UINT64)(unsigned long)_text_start,
                       (UINT64)(unsigned long)_text_end,
                       k_virt_start, k_phys_base,
                       VMM_FLAG_EXEC, ".text");

    map_kernel_section((UINT64)(unsigned long)_rodata_start,
                       (UINT64)(unsigned long)_rodata_end,
                       k_virt_start, k_phys_base,
                       0ULL, ".rodata");

    map_kernel_section((UINT64)(unsigned long)_data_start,
                       (UINT64)(unsigned long)_data_end,
                       k_virt_start, k_phys_base,
                       VMM_FLAG_WRITE, ".data/.bss");

    // Step 7: Allocate and map the guarded kernel stack. VMM_KSTACK_GUARD right
    // below VMM_KSTACK_BASE is intentionally left unmapped to trap stack overflows.
    for (UINT64 i = 0; i < VMM_KSTACK_PAGES; i++) {
        UINT64 phys = pmm_alloc_page_zero();
        if (phys == 0) {
            PANIC("VMM: out of physical memory allocating kernel stack");
        }
        if (!vmm_arch_map_4kb(VMM_KSTACK_BASE + (i * PAGE_SIZE), phys, VMM_FLAG_WRITE)) {
            PANIC("VMM: failed to map kernel stack page %llu", (unsigned long long)i);
        }
    }

    // Step 8: Activate the new root page table (drops bootloader's identity map).
    vmm_arch_switch();
    g_vmm_ready = 1;

    arch_irq_restore(flags);
}


// ==============================================================================
// 3. RUNTIME MAPPING API AND DIAGNOSTICS
// ==============================================================================

// Maps a single 4 KiB page after VMM initialization, enforcing page alignment.
int vmm_map_page(UINT64 virt, UINT64 phys, UINT64 flags) {
    UINT64 irq_flags = arch_irq_save();
    if (!g_vmm_ready) PANIC("VMM: vmm_map_page called before vmm_init");
    if (((virt | phys) & (PAGE_SIZE - 1ULL)) != 0) {
        arch_irq_restore(irq_flags);
        return 0;
    }
    int ok = vmm_arch_map_4kb(virt, phys, flags);
    arch_irq_restore(irq_flags);
    return ok;
}

// Removes a 4 KiB virtual mapping and returns its backing physical frame (or 0).
UINT64 vmm_unmap_page(UINT64 virt) {
    UINT64 irq_flags = arch_irq_save();
    if (!g_vmm_ready) PANIC("VMM: vmm_unmap_page called before vmm_init");
    if ((virt & (PAGE_SIZE - 1ULL)) != 0) {
        arch_irq_restore(irq_flags);
        return 0;
    }
    UINT64 phys = vmm_arch_unmap_4kb(virt);
    arch_irq_restore(irq_flags);
    return phys;
}

// Walks the active page tables to translate 'virt' into a physical address.
UINT64 vmm_virt_to_phys(UINT64 virt) {
    UINT64 irq_flags = arch_irq_save();
    UINT64 phys = g_vmm_ready ? vmm_arch_virt_to_phys(virt) : 0;
    arch_irq_restore(irq_flags);
    return phys;
}

// Exposes the top of the guarded stack and physical address of the root table.
UINT64 vmm_get_kernel_stack_top(void) {
    return VMM_KSTACK_TOP;
}

UINT64 vmm_get_root_table_phys(void) {
    UINT64 irq_flags = arch_irq_save();
    UINT64 root      = vmm_arch_get_root_phys();
    arch_irq_restore(irq_flags);
    return root;
}

// Prints a summary of the active paging mode, section permissions, stack, and heap.
void vmm_dump_info(void) {
    UINT64 irq_flags = arch_irq_save();
    const char* mode = vmm_arch_mode_name();
    UINT64 root_phys = vmm_arch_get_root_phys();
    arch_irq_restore(irq_flags);

    kprintf("[VMM] Mode    : %s | root=0x%016llx\n",
            mode, (unsigned long long)root_phys);
    kprintf("[VMM] .text   : %p - %p (RX)\n",   _text_start,   _text_end);
    kprintf("[VMM] .rodata : %p - %p (RO+NX)\n", _rodata_start, _rodata_end);
    kprintf("[VMM] .data   : %p - %p (RW+NX)\n", _data_start,   _data_end);
    kprintf("[VMM] KStack  : 0x%016llx - 0x%016llx (guard=0x%016llx)\n",
            (unsigned long long)VMM_KSTACK_BASE,
            (unsigned long long)VMM_KSTACK_TOP,
            (unsigned long long)VMM_KSTACK_GUARD);
    kprintf("[VMM] KHeap   : reserved from 0x%016llx\n", (unsigned long long)VMM_KHEAP_BASE);
}