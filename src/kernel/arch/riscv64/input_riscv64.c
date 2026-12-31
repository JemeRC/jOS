// File: ./src/kernel/arch/riscv64/input_riscv64.c
// ==============================================================================
// jOS RISC-V 64 Input Driver (NS16550A UART0 via PLIC Source 10 / S-mode IRQ 9)
// Target:      RISC-V 64 (QEMU 'virt', S-mode)
// Description: Configures the QEMU 'virt' PLIC for Hart 0 S-mode (context 1),
//              enables NS16550A RX interrupts (ERBFI), enables sie.SEIE, and
//              claims/completes external interrupts to feed drivers/input.c.
// ==============================================================================

#include <drivers/input.h>
#include <arch/cpu.h>
#include <arch/irq.h>
#include <lib/kprintf.h>

// Supervisor External Interrupt (scause = (1ULL << 63) | 9).
#define RV_IRQ_SEXT         9U
#define RV_SIE_SEIE         (1ULL << 9)

// QEMU 'virt' NS16550A UART0.
#define NS16550_PHYS_BASE   0x10000000ULL
#define NS16550_RBR_OFF     0U
#define NS16550_IER_OFF     1U
#define NS16550_FCR_OFF     2U
#define NS16550_LCR_OFF     3U
#define NS16550_LSR_OFF     5U
#define NS16550_LSR_DR      0x01U

// QEMU 'virt' PLIC (context 1 = Hart 0 S-mode) and UART0 source ID = 10.
#define PLIC_PHYS_BASE      0x0C000000ULL
#define PLIC_UART0_IRQ      10U
#define PLIC_PRIO_OFF(id)   (0x000000ULL + ((UINT64)(id) * 4ULL))
#define PLIC_ENABLE_S_OFF   0x002080ULL   // Context 1 enable word 0 (IRQs 0..31)
#define PLIC_THRESH_S_OFF   0x201000ULL   // Context 1 priority threshold
#define PLIC_CLAIM_S_OFF    0x201004ULL   // Context 1 claim (read) / complete (write)

static volatile UINT8* g_uart      = 0;
static UINT64          g_plic_base = 0ULL;

static inline UINT32 mmio_read32(UINT64 addr) {
    return *(volatile UINT32*)addr;
}

static inline void mmio_write32(UINT64 addr, UINT32 value) {
    *(volatile UINT32*)addr = value;
}

static inline void io_fence(void) {
    __asm__ __volatile__("fence iorw, iorw" : : : "memory");
}

static inline void enable_seie(void) {
    __asm__ __volatile__("csrs sie, %0" : : "r"(RV_SIE_SEIE) : "memory");
}

static void rv_ext_irq_handler(UINT32 irq, void* ctx) {
    (void)irq;
    (void)ctx;

    if (!g_uart || g_plic_base == 0ULL) return;

    UINT32 claim;
    while ((claim = mmio_read32(g_plic_base + PLIC_CLAIM_S_OFF)) != 0U) {
        if (claim == PLIC_UART0_IRQ) {
            for (UINT32 i = 0U; i < 64U && (g_uart[NS16550_LSR_OFF] & NS16550_LSR_DR); i++) {
                input_push_char((char)g_uart[NS16550_RBR_OFF]);
            }
        }
        io_fence();
        mmio_write32(g_plic_base + PLIC_CLAIM_S_OFF, claim);
    }
}

int arch_input_init(UINT64 hhdm_offset) {
    g_uart      = (volatile UINT8*)(hhdm_offset + NS16550_PHYS_BASE);
    g_plic_base = hhdm_offset + PLIC_PHYS_BASE;

    if (!irq_register(RV_IRQ_SEXT, rv_ext_irq_handler, 0)) {
        return 0;
    }

    UINT64 flags = arch_irq_save();

    // Put UART0 in clean 8N1 mode, 1-byte FIFO trigger, and drain stale bytes.
    g_uart[NS16550_IER_OFF] = 0x00U;
    g_uart[NS16550_LCR_OFF] = 0x03U;
    g_uart[NS16550_FCR_OFF] = 0x07U;
    for (UINT32 i = 0U; i < 64U && (g_uart[NS16550_LSR_OFF] & NS16550_LSR_DR); i++) {
        (void)g_uart[NS16550_RBR_OFF];
    }

    // Configure PLIC for Hart 0 S-mode: UART0 priority 1 > threshold 0.
    mmio_write32(g_plic_base + PLIC_PRIO_OFF(PLIC_UART0_IRQ), 1U);
    mmio_write32(g_plic_base + PLIC_THRESH_S_OFF, 0U);
    UINT32 en = mmio_read32(g_plic_base + PLIC_ENABLE_S_OFF);
    mmio_write32(g_plic_base + PLIC_ENABLE_S_OFF, en | (1U << PLIC_UART0_IRQ));
    io_fence();

    // Enable UART0 RX interrupt (ERBFI) and S-mode external interrupts (sie.SEIE).
    g_uart[NS16550_IER_OFF] = 0x01U;
    io_fence();
    enable_seie();

    arch_irq_restore(flags);

    boot_trace("[OK] RISC-V 64 NS16550A RX armed (plic_src=%u, s_irq=%u)\n",
            PLIC_UART0_IRQ, RV_IRQ_SEXT);
    return 1;
}