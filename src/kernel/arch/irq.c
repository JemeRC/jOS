// File: ./src/kernel/arch/irq.c
// ==============================================================================
// jOS Portable Interrupt Dispatch Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Maintains the global IRQ handler table with irq_save/irq_restore
//              protection so registration, unregistration, and dispatch remain
//              consistent once hardware interrupts are enabled.
// ==============================================================================

#include <arch/irq.h>
#include <arch/cpu.h>
#include <lib/string.h>


// ==============================================================================
// 0. HANDLER TABLE
// ==============================================================================

typedef struct IrqSlot {
    irq_handler_t handler;
    void*         ctx;
    UINT64        count;
} IrqSlot;

static IrqSlot g_irq_table[IRQ_MAX_LINES];


// ==============================================================================
// 1. PUBLIC API
// ==============================================================================

void irq_init(void) {
    UINT64 flags = arch_irq_save();
    memset(g_irq_table, 0, sizeof(g_irq_table));
    arch_irq_restore(flags);
}

int irq_register(UINT32 irq, irq_handler_t handler, void* ctx) {
    if (irq >= IRQ_MAX_LINES || !handler) return 0;

    UINT64 flags = arch_irq_save();
    if (g_irq_table[irq].handler != 0) {
        arch_irq_restore(flags);
        return 0;
    }
    g_irq_table[irq].handler = handler;
    g_irq_table[irq].ctx     = ctx;
    g_irq_table[irq].count   = 0ULL;
    arch_irq_restore(flags);
    return 1;
}

int irq_unregister(UINT32 irq) {
    if (irq >= IRQ_MAX_LINES) return 0;

    UINT64 flags = arch_irq_save();
    g_irq_table[irq].handler = 0;
    g_irq_table[irq].ctx     = 0;
    g_irq_table[irq].count   = 0ULL;
    arch_irq_restore(flags);
    return 1;
}

int irq_dispatch(UINT32 irq) {
    if (irq >= IRQ_MAX_LINES) return 0;

    // Snapshot callback outside the interrupt-mask guard so handlers remain
    // decoupled from table locking even if nested IRQs are introduced later.
    UINT64 flags = arch_irq_save();
    irq_handler_t handler = g_irq_table[irq].handler;
    void*         ctx     = g_irq_table[irq].ctx;
    if (handler) {
        g_irq_table[irq].count++;
    }
    arch_irq_restore(flags);

    if (!handler) return 0;
    handler(irq, ctx);
    return 1;
}

UINT64 irq_get_count(UINT32 irq) {
    if (irq >= IRQ_MAX_LINES) return 0ULL;

    UINT64 flags = arch_irq_save();
    UINT64 cnt   = g_irq_table[irq].count;
    arch_irq_restore(flags);
    return cnt;
}