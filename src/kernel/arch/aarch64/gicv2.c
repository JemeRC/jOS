// File: ./src/kernel/arch/aarch64/gicv2.c
// ==============================================================================
// jOS AArch64 GICv2 Interrupt Controller Implementation
// Target:      AArch64 (QEMU 'virt' default GICv2)
// Description: Configures the ARM Generic Interrupt Controller v2 Distributor
//              (GICD) and CPU Interface (GICC) using HHDM Device MMIO accesses.
//              Dispatches acknowledged interrupts into the portable arch/irq.c
//              callback table before issuing EOI (required for level-sensitive
//              sources such as the ARM Generic Timer).
// ==============================================================================

#include <arch/aarch64/gicv2.h>
#include <arch/irq.h>
#include <lib/kprintf.h>
#include <lib/panic.h>


// ==============================================================================
// 0. GICV2 REGISTER OFFSETS (ARM IHI 0048B)
// ==============================================================================

// Distributor (GICD) registers (all within the first 4 KiB page)
#define GICD_CTLR             0x000ULL
#define GICD_TYPER            0x004ULL
#define GICD_IIDR             0x008ULL
#define GICD_IGROUPR(n)       (0x080ULL + ((UINT64)(n) * 4ULL))
#define GICD_ISENABLER(n)     (0x100ULL + ((UINT64)(n) * 4ULL))
#define GICD_ICENABLER(n)     (0x180ULL + ((UINT64)(n) * 4ULL))
#define GICD_ICPENDR(n)       (0x280ULL + ((UINT64)(n) * 4ULL))
#define GICD_ICACTIVER(n)     (0x380ULL + ((UINT64)(n) * 4ULL))
#define GICD_IPRIORITYR(n)    (0x400ULL + ((UINT64)(n) * 4ULL))
#define GICD_ITARGETSR(n)     (0x800ULL + ((UINT64)(n) * 4ULL))

// CPU Interface (GICC) registers (all within the first 4 KiB page)
#define GICC_CTLR             0x000ULL
#define GICC_PMR              0x004ULL
#define GICC_BPR              0x008ULL
#define GICC_IAR              0x00CULL
#define GICC_EOIR             0x010ULL
#define GICC_IIDR             0x0FCULL

// Special INTID threshold: 1020..1023 are reserved/spurious and must NOT be EOI'd.
#define GICV2_SPURIOUS_BASE   1020U
#define GICV2_INTID_MASK      0x3FFU
#define GICV2_DEFAULT_PRIO    0xA0U


// ==============================================================================
// 1. INTERNAL STATE AND MMIO HELPERS
// ==============================================================================

static UINT64 g_gicd_base  = 0ULL;
static UINT64 g_gicc_base  = 0ULL;
static UINT32 g_num_irqs   = 0U;
static int    g_init_done  = 0;

static inline UINT32 mmio_read32(UINT64 addr) {
    return *(volatile UINT32*)addr;
}

static inline void mmio_write32(UINT64 addr, UINT32 value) {
    *(volatile UINT32*)addr = value;
}

static inline void dsb_isb(void) {
    __asm__ __volatile__("dsb sy\n\t" "isb" : : : "memory");
}


// ==============================================================================
// 2. INITIALIZATION
// ==============================================================================

void gicv2_init(UINT64 hhdm_offset) {
    g_gicd_base = hhdm_offset + GICV2_GICD_PHYS_BASE;
    g_gicc_base = hhdm_offset + GICV2_GICC_PHYS_BASE;

    UINT32 gicd_iidr = mmio_read32(g_gicd_base + GICD_IIDR);
    UINT32 gicc_iidr = mmio_read32(g_gicc_base + GICC_IIDR);
    if (gicd_iidr == 0U || gicc_iidr == 0U) {
        PANIC("GICv2: controller missing at 0x%08llx/0x%08llx (gicd_iidr=0x%08x gicc_iidr=0x%08x)",
              (unsigned long long)GICV2_GICD_PHYS_BASE,
              (unsigned long long)GICV2_GICC_PHYS_BASE,
              gicd_iidr, gicc_iidr);
    }

    UINT32 typer = mmio_read32(g_gicd_base + GICD_TYPER);
    g_num_irqs = 32U * ((typer & 0x1FU) + 1U);
    if (g_num_irqs > GICV2_SPURIOUS_BASE) {
        g_num_irqs = GICV2_SPURIOUS_BASE;
    }
    UINT32 banks = (g_num_irqs + 31U) / 32U;

    // 1. Disable CPU interface and distributor before reconfiguring banks.
    mmio_write32(g_gicc_base + GICC_CTLR, 0U);
    mmio_write32(g_gicd_base + GICD_CTLR, 0U);
    dsb_isb();

    // 2. Place interrupts in Group 0 (RAZ/WI when Security Extensions are absent
    //    or in NS view), mask all lines, and clear stale pending/active states
    //    potentially left behind by UEFI firmware.
    for (UINT32 i = 0; i < banks; i++) {
        mmio_write32(g_gicd_base + GICD_IGROUPR(i),   0x00000000U);
        mmio_write32(g_gicd_base + GICD_ICENABLER(i), 0xFFFFFFFFU);
        mmio_write32(g_gicd_base + GICD_ICPENDR(i),   0xFFFFFFFFU);
        mmio_write32(g_gicd_base + GICD_ICACTIVER(i), 0xFFFFFFFFU);
    }

    // 3. Assign uniform default priority (0xA0) to every implemented line.
    UINT32 prio_words = g_num_irqs / 4U;
    UINT32 def_prio_word = (UINT32)GICV2_DEFAULT_PRIO * 0x01010101U;
    for (UINT32 i = 0; i < prio_words; i++) {
        mmio_write32(g_gicd_base + GICD_IPRIORITYR(i), def_prio_word);
    }

    // 4. Route all SPIs (INTID >= 32, starting at ITARGETSR word 8) to the boot
    //    CPU. Reading ITARGETSR0 bits [7:0] yields this core's GIC target mask.
    UINT32 cpu_mask = mmio_read32(g_gicd_base + GICD_ITARGETSR(0)) & 0xFFU;
    if (cpu_mask == 0U) {
        cpu_mask = 0x01U;
    }
    UINT32 target_word = cpu_mask * 0x01010101U;
    for (UINT32 i = 8U; i < prio_words; i++) {
        mmio_write32(g_gicd_base + GICD_ITARGETSR(i), target_word);
    }

    // 5. Unmask all priorities < 0xFF, disable subpriority grouping, and enable
    //    both CPU interface and Distributor (still globally masked by DAIF.I).
    mmio_write32(g_gicc_base + GICC_PMR,  0xFFU);
    mmio_write32(g_gicc_base + GICC_BPR,  0x00U);
    mmio_write32(g_gicc_base + GICC_CTLR, 0x01U);
    mmio_write32(g_gicd_base + GICD_CTLR, 0x01U);
    dsb_isb();

    g_init_done = 1;
    boot_trace("[OK] GICv2 initialized (lines=%u, gicd_iidr=0x%08x, gicc_iidr=0x%08x, cpu_mask=0x%02x)\n",
            g_num_irqs, gicd_iidr, gicc_iidr, cpu_mask);
}

int gicv2_is_initialized(void) {
    return g_init_done;
}

UINT32 gicv2_get_num_irqs(void) {
    return g_num_irqs;
}


// ==============================================================================
// 3. PER-IRQ CONFIGURATION AND DISPATCH
// ==============================================================================

void gicv2_enable_irq(UINT32 intid) {
    if (!g_init_done || intid >= g_num_irqs) return;
    mmio_write32(g_gicd_base + GICD_ISENABLER(intid / 32U), 1U << (intid % 32U));
    dsb_isb();
}

void gicv2_disable_irq(UINT32 intid) {
    if (!g_init_done || intid >= g_num_irqs) return;
    mmio_write32(g_gicd_base + GICD_ICENABLER(intid / 32U), 1U << (intid % 32U));
    dsb_isb();
}

void gicv2_set_priority(UINT32 intid, UINT8 priority) {
    if (!g_init_done || intid >= g_num_irqs) return;
    UINT32 reg_idx = intid / 4U;
    UINT32 shift   = (intid % 4U) * 8U;
    UINT32 val     = mmio_read32(g_gicd_base + GICD_IPRIORITYR(reg_idx));
    val &= ~(0xFFU << shift);
    val |= ((UINT32)priority << shift);
    mmio_write32(g_gicd_base + GICD_IPRIORITYR(reg_idx), val);
}

void gicv2_handle_irq(void) {
    UINT32 iar   = mmio_read32(g_gicc_base + GICC_IAR);
    UINT32 intid = iar & GICV2_INTID_MASK;

    // Spurious interrupts (1020..1023) must be ignored without writing EOIR.
    if (intid >= GICV2_SPURIOUS_BASE) {
        return;
    }

    // Dispatch BEFORE issuing EOIR so level-sensitive handlers (e.g. CNTV)
    // deassert their interrupt line before priority drop and deactivation.
    irq_dispatch(intid);

    // Write back the full IAR value (preserving CPUID bits [12:10] for SGIs).
    mmio_write32(g_gicc_base + GICC_EOIR, iar);
}