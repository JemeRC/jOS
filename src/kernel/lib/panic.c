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
#include <lib/klog.h>
#include <sched/task.h>
#include <mm/vmm.h>

extern char _text_start[], _text_end[];

// Follow only outward links inside the active kernel stack. A bootloader
// stack, IST stack or interrupted prologue may have no usable frame chain.
__attribute__((noinline))
static void panic_trace(void) {
    const Task* task = task_current();
    UINT64 low = VMM_KSTACK_BASE, high = VMM_KSTACK_TOP;
    if (task && task->stack_base) {
        low = (UINT64)task->stack_base;
        high = task->kstack_top;
    }
    UINT64 fp = (UINT64)__builtin_frame_address(0);
    kprintf("Kernel trace (return addresses):\n");
    unsigned int count = 0;
    while (count < 12 && !(fp & 7ULL)) {
#if defined(__riscv)
        // The RISC-V frame pointer addresses the caller's stack pointer.
        if (fp < 16) break;
        UINT64 record = fp - 16;
#else
        UINT64 record = fp;
#endif
        if (record < low || record >= high || high - record < 16) break;
        const UINT64* pair = (const UINT64*)record;
        UINT64 next = pair[0], pc = pair[1];
        if (pc < (UINT64)_text_start || pc >= (UINT64)_text_end) break;
        kprintf("  #%u 0x%016llx\n", count++, pc);
        if (next <= fp || next - fp < 16) break;
        fp = next;
    }
    if (!count) kprintf("  no bounded frame chain\n");
}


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
    const Task* task = task_current();
    kprintf("CPU=%s", ARCH_NAME);
    if (task) kprintf(" task=%u (%s)", task->id, task->name);
    else kprintf(" early boot");
    kprintf("\n");
    return 1;
}

// Closes the panic banner and puts the processor into a permanent halt loop.
__attribute__((noreturn))
void panic_end(void) {
    panic_trace();
    kprintf("Recent kernel log:\n");
    klog_dump(LOG_DEBUG, 8);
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
