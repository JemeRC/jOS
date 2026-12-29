// File: ./src/kernel/arch/aarch64/gicv2.h
// ==============================================================================
// jOS AArch64 GICv2 Interrupt Controller Header
// Target:      AArch64 (QEMU 'virt' default GICv2)
// Description: Declares initialization, per-INTID enable/disable/priority
//              controls, and the top-level IRQ acknowledge/dispatch/EOI entry
//              point invoked by exceptions.c on EL1 IRQ vectors.
// ==============================================================================

#ifndef AARCH64_GICV2_H
#define AARCH64_GICV2_H

#include <bootinfo.h>

// QEMU 'virt' default GICv2 physical MMIO base addresses.
#define GICV2_GICD_PHYS_BASE  0x08000000ULL
#define GICV2_GICC_PHYS_BASE  0x08010000ULL

// Initializes the GICv2 Distributor and CPU Interface via HHDM, clearing any
// stale enabled/pending/active interrupt state left over by UEFI (AAVMF).
// Requires GICD/GICC pages to be mapped as Device MMIO beforehand.
void   gicv2_init(UINT64 hhdm_offset);

// Returns 1 after gicv2_init() has completed, 0 beforehand.
int    gicv2_is_initialized(void);

// Enables or disables forwarding for a single GIC interrupt ID (SGI/PPI/SPI).
void   gicv2_enable_irq(UINT32 intid);
void   gicv2_disable_irq(UINT32 intid);

// Configures the 8-bit priority for 'intid' (0x00 = highest, 0xFF = lowest).
void   gicv2_set_priority(UINT32 intid, UINT8 priority);

// Acknowledges the active IRQ from GICC_IAR, dispatches through irq_dispatch(),
// and signals completion via GICC_EOIR (skipping EOI on spurious IDs >= 1020).
void   gicv2_handle_irq(void);

// Returns the total number of interrupt lines reported by GICD_TYPER.
UINT32 gicv2_get_num_irqs(void);

#endif