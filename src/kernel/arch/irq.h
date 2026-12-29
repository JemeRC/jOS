// File: ./src/kernel/arch/irq.h
// ==============================================================================
// jOS Portable Interrupt Dispatch Header
// Target:      Architecture-agnostic (Kernel)
// Description: Provides a shared table mapping numeric IRQ/interrupt IDs to
//              driver callbacks across x86_64 (vectors/GSIs), AArch64 (GIC
//              INTIDs), and RISC-V 64 (PLIC IRQs or timer slots).
// ==============================================================================

#ifndef ARCH_IRQ_H
#define ARCH_IRQ_H

#include <bootinfo.h>

// Maximum number of dispatch slots (covers x86 vectors 0..255 and GIC/PLIC IDs).
#define IRQ_MAX_LINES 256U

// Driver callback signature invoked when an interrupt fires.
typedef void (*irq_handler_t)(UINT32 irq, void* ctx);

// Clears all handler entries and counters. Call before enabling interrupts.
void   irq_init(void);

// Registers a handler for 'irq'. Fails (returns 0) if out of range, NULL, or
// already occupied (prevents silently clobbering an active driver).
int    irq_register(UINT32 irq, irq_handler_t handler, void* ctx);

// Removes the registered handler for 'irq'. Returns 1 on success, 0 if invalid.
int    irq_unregister(UINT32 irq);

// Invokes the registered handler for 'irq' and increments its dispatch counter.
// Returns 1 if handled, or 0 if no handler is registered for 'irq'.
int    irq_dispatch(UINT32 irq);

// Returns how many times 'irq' has been dispatched to a registered handler.
UINT64 irq_get_count(UINT32 irq);

#endif