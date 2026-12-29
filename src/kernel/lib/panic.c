// File: ./src/kernel/lib/panic.c
// ==============================================================================
// jOS Kernel Panic Implementation
// Target:      Architecture-agnostic (Kernel)
// Description: Stops interrupts, prevents infinite fault loops caused by
//              recursive panics, prints a high-visibility banner to the console
//              and serial port, and halts the processor indefinitely.
// ==============================================================================

#include <lib/panic.h>
#include <lib/console.h>
#include <lib/kprintf.h>
#include <drivers/fb.h>
#include <arch/cpu.h>


// ==============================================================================
// 0. RE-ENTRANCY GUARD
// ==============================================================================
// If printing the panic message itself triggers another CPU fault (for example,
// a broken framebuffer mapping), re-entering panic_begin() could loop forever.
// Tracking state here ensures a nested panic halts immediately instead.

static int g_in_panic = 0;


// ==============================================================================
// 1. PANIC LIFECYCLE FUNCTIONS
// ==============================================================================

// Begins a fatal panic sequence: silences interrupts so no timer or device IRQ
// can interleave output, checks for recursion, and renders the red header bar.
int panic_begin(const char* title) {
    arch_disable_interrupts();
    if (g_in_panic) {
        arch_halt_forever();
    }
    g_in_panic = 1;

    console_set_color(FB_COLOR_RED, FB_COLOR_BLACK);
    kprintf("\n\n================ %s ================\n", title ? title : "KERNEL PANIC");
    console_set_color(FB_COLOR_WHITE, FB_COLOR_BLACK);
    return 1;
}

// Closes the panic banner and puts the processor into a permanent halt loop.
__attribute__((noreturn))
void panic_end(void) {
    console_set_color(FB_COLOR_RED, FB_COLOR_BLACK);
    kprintf("==============================================\n");
    kprintf("System halted.\n");
    arch_halt_forever();
}

// Combines panic_begin(), formatted message output, and panic_end() into one call.
__attribute__((noreturn))
void kpanic(const char* fmt, ...) {
    panic_begin("KERNEL PANIC");

    va_list ap;
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);

    console_putc('\n');
    panic_end();
}