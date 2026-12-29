// File: ./src/kernel/drivers/input.c
// ==============================================================================
// jOS Portable Character Input Buffer Implementation
// Target:      Architecture-agnostic (Kernel, UP with IRQ-masked critical paths)
// Description: Power-of-two ring buffer using one sentinel slot (head == tail
//              means empty, (head + 1) & mask == tail means full) paired with
//              a WaitQueue for blocking character reads.
// ==============================================================================

#include <drivers/input.h>
#include <arch/cpu.h>
#include <sched/task.h>

#define INPUT_BUF_MASK (INPUT_BUF_SIZE - 1U)

typedef char input_buf_pow2_check[((INPUT_BUF_SIZE & INPUT_BUF_MASK) == 0U) ? 1 : -1];

static char            g_buf[INPUT_BUF_SIZE];
static UINT32          g_head        = 0U;
static UINT32          g_tail        = 0U;
static UINT64          g_dropped     = 0ULL;
static WaitQueue       g_waiters;
static volatile int    g_initialized = 0;

// Weak fallback so all architectures link cleanly before wiring RX IRQs.
__attribute__((weak))
int arch_input_init(UINT64 hhdm_offset) {
    (void)hhdm_offset;
    return 0;
}

void input_init(void) {
    UINT64 flags = arch_irq_save();
    g_head        = 0U;
    g_tail        = 0U;
    g_dropped     = 0ULL;
    wq_init(&g_waiters);
    g_initialized = 1;
    arch_irq_restore(flags);
}

int input_push_char(char c) {
    if (!g_initialized) return 0;

    UINT64 flags = arch_irq_save();
    if (c == 3 && task_interrupt_foreground()) {
        wq_wake_all_locked(&g_waiters);
        arch_irq_restore(flags);
        return 1;
    }
    UINT32 next  = (g_head + 1U) & INPUT_BUF_MASK;
    if (next == g_tail) {
        g_dropped++;
        arch_irq_restore(flags);
        return 0;
    }

    g_buf[g_head] = c;
    g_head        = next;
    wq_wake_one_locked(&g_waiters);

    arch_irq_restore(flags);
    return 1;
}

void input_wake_readers(void) {
    wq_wake_all(&g_waiters);
}

char input_getc(void) {
    UINT64 flags = arch_irq_save();
    while (g_head == g_tail && !task_current()->interrupted) {
        wq_wait_locked(&g_waiters);
    }
    if (task_current()->interrupted) {
        arch_irq_restore(flags);
        return 0;
    }

    char c = g_buf[g_tail];
    g_tail = (g_tail + 1U) & INPUT_BUF_MASK;

    arch_irq_restore(flags);
    return c;
}

int input_try_getc(char* out) {
    if (!out || !g_initialized) return 0;

    UINT64 flags = arch_irq_save();
    if (g_head == g_tail) {
        arch_irq_restore(flags);
        return 0;
    }

    *out   = g_buf[g_tail];
    g_tail = (g_tail + 1U) & INPUT_BUF_MASK;

    arch_irq_restore(flags);
    return 1;
}

UINT64 input_get_dropped(void) {
    UINT64 flags = arch_irq_save();
    UINT64 d     = g_dropped;
    arch_irq_restore(flags);
    return d;
}
