// File: ./src/kernel/arch/aarch64/input_aarch64.c
// ==============================================================================
// jOS AArch64 Input Driver (PL011 UART0 RX via GICv2 SPI 1 / INTID 33)
// Target:      AArch64 (QEMU 'virt', UEFI & Bare-Metal)
// Description: Configures PrimeCell PL011 UART0 in 1-byte RX interrupt mode
//              (FEN=0, 8N1) and routes INTID 33 through GICv2 to push bytes
//              into drivers/input.c.
// ==============================================================================

#include <drivers/input.h>
#include <arch/cpu.h>
#include <arch/irq.h>
#include <arch/aarch64/gicv2.h>
#include <lib/kprintf.h>

#define PL011_PHYS_BASE   0x09000000ULL
#define PL011_INTID       33U            // QEMU 'virt' SPI 1 (32 + 1)

// Word indices (byte offset / 4) for 32-bit PL011 registers.
#define PL011_DR          (0x00U / 4U)
#define PL011_FR          (0x18U / 4U)
#define PL011_LCR_H       (0x2CU / 4U)
#define PL011_CR          (0x30U / 4U)
#define PL011_IFLS        (0x34U / 4U)
#define PL011_IMSC        (0x38U / 4U)
#define PL011_ICR         (0x44U / 4U)

#define PL011_FR_BUSY     (1U << 3)
#define PL011_FR_RXFE     (1U << 4)
#define PL011_DR_ERR_MASK 0x0700U        // FE | PE | BE (exclude OE bit 11)
#define PL011_IMSC_RXIM   (1U << 4)
#define PL011_IMSC_RTIM   (1U << 6)
#define PL011_CR_ENABLE   ((1U << 0) | (1U << 8) | (1U << 9)) // UARTEN | TXE | RXE

static volatile UINT32* g_pl011 = 0;

static void aa64_pl011_drain_rx(int push) {
    for (UINT32 i = 0U; i < 64U && ((g_pl011[PL011_FR] & PL011_FR_RXFE) == 0U); i++) {
        UINT32 dr = g_pl011[PL011_DR];
        if (push && ((dr & PL011_DR_ERR_MASK) == 0U)) {
            input_push_char((char)(dr & 0xFFU));
        }
    }
}

static void aa64_pl011_irq_handler(UINT32 irq, void* ctx) {
    (void)irq;
    (void)ctx;

    if (!g_pl011) return;

    // Acknowledge BEFORE draining. A byte that arrives after the drain then
    // raises a fresh interrupt; clearing afterwards would erase it and, with
    // the 1-byte holding register full, no further RX interrupt would follow.
    g_pl011[PL011_ICR] = PL011_IMSC_RXIM | PL011_IMSC_RTIM;
    aa64_pl011_drain_rx(1);
}

int arch_input_init(UINT64 hhdm_offset) {
    if (!gicv2_is_initialized()) {
        return 0;
    }

    g_pl011 = (volatile UINT32*)(hhdm_offset + PL011_PHYS_BASE);

    if (!irq_register(PL011_INTID, aa64_pl011_irq_handler, 0)) {
        return 0;
    }

    UINT64 flags = arch_irq_save();

    g_pl011[PL011_IMSC] = 0U;
    g_pl011[PL011_ICR]  = 0x7FFU;

    // Wait briefly for any in-flight TX byte before toggling UARTCR.
    for (UINT32 tries = 0U; tries < 100000U; tries++) {
        if ((g_pl011[PL011_FR] & PL011_FR_BUSY) == 0U) break;
    }

    g_pl011[PL011_CR]    = 0U;
    g_pl011[PL011_LCR_H] = 0x60U; // 8N1, FEN=0 (single-byte RX interrupt trigger)
    g_pl011[PL011_IFLS]  = 0U;
    g_pl011[PL011_CR]    = PL011_CR_ENABLE;

    g_pl011[PL011_ICR]  = 0x7FFU;   // Same order as the IRQ handler.
    aa64_pl011_drain_rx(0);
    g_pl011[PL011_IMSC] = PL011_IMSC_RXIM | PL011_IMSC_RTIM;

    gicv2_enable_irq(PL011_INTID);

    arch_irq_restore(flags);

    boot_trace("[OK] AArch64 PL011 RX armed (intid=%u)\n", PL011_INTID);
    return 1;
}